"""Run native workers and broker their core and point-to-point exchanges."""

import json
import os
import sys
from collections.abc import Sequence
from contextlib import ExitStack
from functools import partial
from multiprocessing import Pipe
from multiprocessing.connection import Connection
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import active_count
from typing import TYPE_CHECKING, Any, BinaryIO

import torch
import torch.multiprocessing as multiprocessing

from prologue.integrations.frameworks.sglang.abi.hooks import HookMode, HookSpec, HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, image_revision, resolve
from prologue.integrations.runtimes.pytorch.control import (
    CpuCollectives,
    CpuPointToPoint,
)

from ..shared.transport import MetadataCollectives, MetadataTransfers
from .broker import NativeCalls, NativeStopped, SessionReset
from .entry import ControlPeer, CpuDeclarations
from .pipeline import PipelineTransfers

if TYPE_CHECKING:
    from .pd import WorkerSpec


class WorkerPeer:
    def __init__(self, connection: Connection) -> None:
        self.connection = connection

    def exchange(self, operation: str, message: Any = None) -> Any:
        self.connection.send((operation, message))
        result = self.connection.recv()
        if isinstance(result, NativeStopped):
            raise result
        return result

    def send(self, message: Any) -> None:
        self.exchange("send", message)

    def call(self, kind: str, **parameters: Any) -> Any:
        return self.exchange("call", {"kind": kind, **parameters})


class NativeWorkers:
    @staticmethod
    def limit_threads() -> None:
        torch.set_num_threads(1)
        torch.set_num_interop_threads(1)

    @staticmethod
    def fork_blocker() -> str | None:
        if active_count() != 1:
            return "parent has multiple Python threads"
        if "fork" not in multiprocessing.get_all_start_methods() or not Path("/proc/self/task").is_dir():
            return "native thread count cannot be verified for fork"
        if len(os.listdir("/proc/self/task")) != 1:
            return "parent has multiple native threads"
        if (os.environ.get("SGLANG_USE_CPU_ENGINE") != "1" or torch.cuda.is_initialized()
                or torch.distributed.is_initialized()):
            return "parent is not an uninitialized CPU control process"
        return None

    @classmethod
    def preload(cls) -> str | None:
        reason = cls.fork_blocker()
        if reason is None:
            try:
                cls.limit_threads()
            except RuntimeError as error:
                reason = f"parent Torch thread limits are unavailable: {error}"

        if reason is None:
            # Resolve declarations before forking. Workers alone install hooks and initialize their worlds.
            from .scheduler import scheduler_type

            scheduler_type()
            resolve(SYMBOLS.model_registry)
        return reason

    @staticmethod
    def start_method(reason: str | None) -> str:
        if reason is not None:
            print(f"Prologue native workers use spawn: {reason}", file=sys.stderr, flush=True)
            return "spawn"
        print("Prologue native workers use fork", file=sys.stderr, flush=True)
        return "fork"

    @classmethod
    def run(cls, peer: ControlPeer, kernel_python: Path, *, batch: bool = False) -> None:
        # Overlap the read-only imports with the core's library preparation.
        fork_blocker = cls.preload()
        if not batch:
            cls.serve_job(peer, kernel_python, fork_blocker, peer.receive())
            return

        while (source := peer.receive())["kind"] != "close":
            if source["kind"] != "reset":
                try:
                    cls.serve_job(peer, kernel_python, fork_blocker, source)
                except SessionReset:
                    peer.send({"kind": "reset_done"})
                    continue
                except Exception as error:
                    peer.send({"kind": "control_failure", "error": f"{type(error).__name__}: {error}"})

                # Discard turns already sent for a failed workload before accepting another source.
                while peer.receive()["kind"] != "reset":
                    pass
            peer.send({"kind": "reset_done"})

    @classmethod
    def serve_job(cls, peer: ControlPeer, kernel_python: Path, fork_blocker: str | None, source: dict) -> None:
        configuration = peer.receive()
        if configuration["kind"] == "reset":
            raise SessionReset()
        runtime = {
            "framework_revision": image_revision(),
            "torch": str(torch.__version__),
        }

        for instance in source["instances"]:
            if instance["runtime"] != runtime:
                raise ValueError(f"native control runtime {runtime} differs from source {instance['runtime']}")

        with TemporaryDirectory(prefix="prologue-control-") as directory, ExitStack() as resources:
            configurations = {item["id"]: item for item in configuration["instances"]}
            timing = {key: configuration[key] for key in ("observe", "clock_epoch_ns")}
            workers, groups = [], []

            for instance in source["instances"]:
                configured = configurations[instance["id"]]
                settings = configured["settings"] | timing

                model = Path(directory, f"instance-{len(workers)}")
                model.mkdir()

                # Each native world reads its own metadata and rendezvous; no model weights are loaded.
                (model / "config.json").write_text(json.dumps(instance["model_config"]), encoding="utf-8")
                first = len(workers)
                for rank in range(instance["tp"] * instance["pp"]):
                    workers.append((instance, settings, str(model), rank))

                ranks = [worker["rank"] for worker in instance["workers"]]
                for group in configured["groups"]:
                    local = ranks.index(group["rank"])
                    groups.append(
                        {**group, "instance": instance["id"], "members": (first + local,), "ingress": local == 0}
                    )

            connections, children = [], []
            for _ in workers:
                parent, child = Pipe()
                connections.append(resources.enter_context(parent))
                children.append(resources.enter_context(child))

            # The CPU inventory is shared; each worker still measures its own affinity and available memory.
            topology = tuple(resolve(SYMBOLS.cpu_topology)())
            method = cls.start_method(fork_blocker or cls.fork_blocker())
            inherited = (connections, (peer.reader, peer.writer)) if method == "fork" else None
            context = multiprocessing.start_processes(
                cls.worker,
                args=(workers, configuration["workload"], kernel_python, children, inherited, topology),
                nprocs=len(workers),
                start_method=method,
                join=False,
            )

            for child in children:
                child.close()
            try:
                NativeCalls(peer, connections, context, groups, observe=configuration["observe"]).run()
            finally:
                for process in context.processes:
                    if process.is_alive():
                        process.terminate()

                for process in context.processes:
                    process.join(timeout=5)
                    if process.is_alive():
                        process.kill()
                        process.join()

    @staticmethod
    def worker(
        index: int, workers: Sequence["WorkerSpec"], workload: dict, kernel_python: Path,
        connections: Sequence[Connection],
        inherited: tuple[Sequence[Connection], tuple[BinaryIO, BinaryIO]] | None, topology: Sequence[Any],
    ) -> None:
        source, settings, directory, rank = workers[index]
        for position, connection in enumerate(connections):
            if position != index:
                connection.close()

        if inherited is None:
            NativeWorkers.limit_threads()
            CpuDeclarations.install(kernel_python)
        else:
            parents, streams = inherited
            for connection in parents:
                connection.close()
            for stream in streams:
                stream.close()

        parallel_state = resolve(SYMBOLS.parallel_state)

        from prologue.integrations.frameworks.sglang.control.scheduler import scheduler_type

        peer = WorkerPeer(connections[index])
        try:
            module, census = SYMBOLS.cpu_topology.rsplit(".", 1)
            with HookTable.scoped(resolve(module), HookSpec(census, partial(list, topology), HookMode.REPLACE)):
                scheduler = scheduler_type()(peer, settings, directory, source, rank, workload, workers, index)
            world = tuple(position for position, worker in enumerate(workers) if worker[0]["id"] == source["id"])
            CpuCollectives.install(peer.exchange, world)

            # Wrap the installed CPU transport, otherwise its replacement would discard the graph boundary hook.
            MetadataCollectives(scheduler.calls).install()
            if source["pp"] > 1:
                PipelineTransfers(scheduler, world, [worker["rank"] for worker in source["workers"]]).install()
            else:
                CpuPointToPoint(peer.exchange, world, scheduler.calls.communicating).install()

            MetadataTransfers(scheduler.calls).install()

            # Apply once after every serving adapter registers; early application silently skips later hooks.
            HookTable.apply(indexed=True)
            peer.send({"kind": "ready"})
            try:
                scheduler.run_event_loop()
            except NativeStopped:
                pass

            peer.send({"kind": "stopped"})
        finally:
            parallel_state.destroy_model_parallel()
            parallel_state.destroy_distributed_environment()
            connections[index].close()
