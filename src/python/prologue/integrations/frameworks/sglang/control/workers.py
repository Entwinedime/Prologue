"""Run native workers and broker their core and point-to-point exchanges."""

import json
import os
import sys
from contextlib import ExitStack
from functools import partial
from importlib import import_module
from multiprocessing import Pipe
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import active_count

import torch
import torch.multiprocessing as multiprocessing

from prologue.common.control_peer import ControlPeer
from prologue.integrations.bindings import route
from prologue.integrations.frameworks.sglang.abi.hooks import HookSpec, HookTable
from prologue.integrations.frameworks.sglang.abi.registry import resolve, symbols
from prologue.integrations.frameworks.sglang.shared.configuration import NativeConfiguration, ParallelGroups
from prologue.integrations.frameworks.sglang.shared.pipeline_calls import PipelineABI
from prologue.integrations.runtimes.pytorch.control import (
    CpuCollectives,
    CpuPointToPoint,
)

from .broker import NativeCalls, NativeStopped, SessionReset
from .native_declarations import CpuDeclarations


class TransferWork:
    def __init__(self, scheduler, direction, context) -> None:
        self.scheduler = scheduler
        self.direction = direction
        self.context = context
        self.completion = scheduler.signals.publish(self, context)

    def wait(self):
        work = self.scheduler.pipeline_messages.wait_work(self.context, device=False)
        work["signals"] = {"completion": self.completion}
        self.scheduler.action(f"transfer_{self.direction}_wait", {}, work)
        return True


class PipelineTransfers(CpuPointToPoint):
    def __init__(self, scheduler, world, ranks) -> None:
        super().__init__(scheduler.peer, world, scheduler.calls.communicating)
        self.scheduler = scheduler
        self.groups = ParallelGroups()
        self.ranks = dict(zip(world, ranks, strict=True))
        self.consensus = {}

    def post(self, tensor, group, tag, endpoint, group_endpoint, receiving):
        if not tensor.is_meta:
            return super().post(tensor, group, tag, endpoint, group_endpoint, receiving)
        message = self.describe(tensor, group, tag, endpoint, group_endpoint, receiving)
        members = [self.ranks[message["source"]], self.ranks[message["target"]]]
        direction = "receive" if receiving else "send"
        work = self.scheduler.pipeline_messages.work()
        handle = TransferWork(self.scheduler, direction, work["context"])
        work["signals"] = {"completion": handle.completion}
        work["transfer"] = {
            "channel": f"{self.scheduler.instance_id}/{message['group']}/{members[0]}>{members[1]}/{tag}",
            "members": members,
        }
        parameters = PipelineABI.tensor_parameters(tensor)
        payload = {"payload": tensor}

        # Posting releases the native actor at CPU return; Work.wait and data readers retain device dependencies.
        self.scheduler.action(
            f"transfer_{direction}", parameters, work,
            condition={"dtype": str(tensor.dtype)},
            tensor_inputs={} if receiving else payload,
            tensor_outputs=payload if receiving else {},
            allocations=payload if receiving else {},
        )

        return handle

    def gather(self, original, group, input_, dim=-1, output_tensor_list=None):
        if not input_.is_meta or group.world_size == 1:
            return original(group, input_, dim, output_tensor_list)
        if output_tensor_list is not None:
            raise ValueError("pipeline gather requires a single returned tensor")

        condition = {"collective": PipelineABI.gather_condition(input_, dim, self.groups.name(group.device_group))}
        parameters = PipelineABI.tensor_parameters(input_)
        layouts = self.scheduler.peer.call(
            "describe",
            action="gather",
            condition={"phase": "idle", "state_accesses": [], **condition},
            parameters=parameters,
        )
        layout = layouts["output"]
        result = torch.empty(
            layout["shape"], dtype=getattr(torch, layout["dtype"].removeprefix("torch.")), device="meta"
        )

        # The template owns gather geometry; native recv_tensor_dict keeps its final reshape and message lifecycle.
        self.scheduler.action(
            "gather", parameters, self.scheduler.pipeline_messages.work(), condition=condition,
            tensor_inputs={"input": input_}, tensor_outputs={"output": result},
        )
        return result

    def send_dict(self, original, scheduler, tensor_dict, *args, **kwargs):
        transported = dict(tensor_dict)
        for name, tensor in tensor_dict.items():
            if not isinstance(tensor, torch.Tensor) or tensor.is_meta:
                continue

            # Logical token values stay on CPU for request bookkeeping; their PP payload uses a device view.
            view = torch.empty_like(tensor, device="meta")
            scheduler.values.alias(tensor, view)
            transported[name] = view
        return original(scheduler, transported, *args, **kwargs)

    def send_consensus(self, original, scheduler, batches, *args, **kwargs):
        works, data = original(scheduler, batches, *args, **kwargs)

        # Each native slot buffer owns one consensus channel for the lifetime of this event loop.
        if works and scheduler.pp_group.is_last_rank:
            channel = id(batches)
            payload = tuple(tuple(part) if isinstance(part, list) else part for part in data)
            previous = self.consensus.get(channel)
            self.consensus[channel] = payload

            # Queue before waking; an unchanged ready set cannot unblock failed resource admission.
            if payload != previous and any(payload):
                scheduler.peer.send({"kind": "wake", "groups": [scheduler.group]})

        return works, data

    def install(self):
        super().install()
        self.scheduler.pipeline_messages.install()
        HookTable.around(symbols().pp_send_dict_to_next_stage, self.send_dict)
        for name in ("_pp_pd_send_consensus_bootstrapped_ids", "_pp_pd_send_consensus_release_ids"):
            HookTable.around(symbols().scheduler + "." + name, self.send_consensus)
        HookTable.around(symbols().group_coordinator_all_gather, self.gather)


class WorkerPeer:
    def __init__(self, connection) -> None:
        self.connection = connection

    def exchange(self, operation, message=None):
        self.connection.send((operation, message))
        result = self.connection.recv()
        if isinstance(result, NativeStopped):
            raise result
        return result

    def send(self, message) -> None:
        self.exchange("send", message)

    def call(self, kind: str, **parameters):
        return self.exchange("call", {"kind": kind, **parameters})


class NativeWorkers:
    @staticmethod
    def limit_threads():
        torch.set_num_threads(1)
        torch.set_num_interop_threads(1)

    @staticmethod
    def fork_blocker():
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
    def preload(cls):
        reason = cls.fork_blocker()
        if reason is None:
            try:
                cls.limit_threads()
            except RuntimeError as error:
                reason = f"parent Torch thread limits are unavailable: {error}"

        if reason is None:
            # Resolve declarations before forking. Workers alone install hooks and initialize their worlds.
            import_module(f"{__package__}.scheduler")
            import_module("prologue.integrations.frameworks.sglang.shared.metadata_calls")
            resolve(symbols().model_registry)
        return reason

    @staticmethod
    def start_method(reason):
        if reason is not None:
            print(f"Prologue native workers use spawn: {reason}", file=sys.stderr, flush=True)
            return "spawn"
        print("Prologue native workers use fork", file=sys.stderr, flush=True)
        return "fork"

    @classmethod
    def run(cls, peer: ControlPeer, kernel_python: Path, *, batch=False) -> None:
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
    def serve_job(cls, peer, kernel_python, fork_blocker, source):
        configuration = peer.receive()
        if configuration["kind"] == "reset":
            raise SessionReset()
        if source["kind"] != "source" or configuration["kind"] != "configure":
            raise ValueError("Native control requires template metadata and core configuration first")

        runtime = {
            "framework_revision": NativeConfiguration.upstream_revision(route().revision),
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
                (model / "config.json").write_text(json.dumps(instance["model_config"]))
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
            topology = tuple(resolve(symbols().cpu_topology)())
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
    def worker(index, workers, workload, kernel_python, connections, inherited, topology) -> None:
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

        parallel_state = resolve(symbols().parallel_state)

        from prologue.integrations.frameworks.sglang.control.scheduler import NativeScheduler
        from prologue.integrations.frameworks.sglang.shared.metadata_calls import MetadataCollectives, MetadataTransfers

        peer = WorkerPeer(connections[index])
        try:
            module, census = symbols().cpu_topology.rsplit(".", 1)
            with HookTable.scoped(resolve(module), HookSpec(census, partial(list, topology), "replace")):
                scheduler = NativeScheduler(peer, settings, directory, source, rank, workload, workers, index)
            world = tuple(position for position, worker in enumerate(workers) if worker[0]["id"] == source["id"])
            CpuCollectives.install(peer, world)

            # Wrap the installed CPU transport, otherwise its replacement would discard the graph boundary hook.
            MetadataCollectives(scheduler.calls).install()
            if source["pp"] > 1:
                PipelineTransfers(scheduler, world, [worker["rank"] for worker in source["workers"]]).install()
            else:
                CpuPointToPoint(peer, world, scheduler.calls.communicating).install()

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
