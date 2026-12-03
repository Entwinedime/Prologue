"""Own the native serving process, observation window and scheduler rendezvous."""

import multiprocessing
import os
import signal
import socket
import time
import traceback
from collections.abc import Iterator, Sequence
from contextlib import contextmanager
from dataclasses import asdict, dataclass
from multiprocessing.connection import Connection, wait
from multiprocessing.context import BaseContext
from multiprocessing.process import BaseProcess
from multiprocessing.synchronize import Barrier
from pathlib import Path
from typing import Any

from prologue.common.capture import JsonObject
from prologue.common.io import read_json, write_json
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, image_revision, resolve
from prologue.integrations.frameworks.sglang.observation.primitives import ObservationMode
from prologue.integrations.frameworks.sglang.observation.window import (
    EngineSubmissions,
    NativeProfiles,
    ObservationWindow,
)
from prologue.integrations.frameworks.sglang.shared.batches import RequestSubmissions
from prologue.integrations.frameworks.sglang.shared.configuration import (
    CaptureInput,
    InstanceConfiguration,
)
from prologue.integrations.platforms.ascend.placement import WorkerPlacement
from prologue.integrations.platforms.ascend.spec import ASCEND


def run_native_scheduler(server_args: Any, port_args: Any, gpu_id: int, *args: Any) -> None:
    WorkerPlacement.bind_worker(gpu_id)
    resolve(SYMBOLS.run_scheduler_process)(server_args, port_args, gpu_id, *args)


@dataclass(frozen=True, slots=True)
class ServingObservation:
    """Hold the same observation policy across spawned processes and the native plugin boundary."""

    observe_all_workers: bool
    local_shards: bool
    observation_mode: ObservationMode

    def document(self) -> JsonObject:
        return asdict(self)


class NativeServingInstance:
    """Own one Engine and its preparation, observation, and native cleanup for a single serving instance."""

    def __init__(
        self,
        source: CaptureInput,
        instance: InstanceConfiguration,
        output: Path,
        index: int,
        options: ServingObservation,
    ) -> None:
        self.model = source.model
        self.options = options
        self.local_shards = options.local_shards
        self.output = output.resolve()
        self.instance = instance
        self.instance_count, self.worker_count = len(source.instances), source.worker_count
        self.directory = self.output / "instances" / str(index)
        self.rank_offset = instance.ranks.start
        configuration = instance.configuration
        self.configuration = configuration.values
        self.workload = source.workload
        self.submission_groups = source.submission_groups
        self.tp, self.pp, self.ep = configuration.tp, configuration.pp, configuration.ep
        self.roles = tuple(instance.ranks)
        self.delivery = {}

    def generate(self, engine: Any, phase: str, submissions: EngineSubmissions, clock: Any, barrier: Any) -> None:
        submissions.ingress.content.check_vocabulary(engine.tokenizer_manager.model_config.vocab_size)
        print(f"prologue: native {phase} begin", flush=True)
        try:
            engine.loop.run_until_complete(submissions.run(engine, clock, barrier, self.output, self.roles))
        finally:

            # Delivery records explain actual ingress delay; declared arrival_ns is never rewritten.
            self.delivery[phase] = submissions.delivery
            write_json(self.directory / "request-delivery.json", self.delivery)

        print(f"prologue: native {phase} complete", flush=True)
        measured = submissions.prefix == RequestSubmissions.observed
        self.reset(engine, "source" if measured else phase)

    def reset(self, engine: Any, phase: str) -> None:

        # End observed serving at native idle before sending the driver's administrative reset.
        ObservationWindow.wait(self.output, self.roles, phase, "drained")
        result = engine.loop.run_until_complete(engine.tokenizer_manager.flush_cache(timeout_s=30))
        if not result.success:
            raise RuntimeError(f"native cache reset failed: {result.message}")
        ObservationWindow.wait(self.output, self.roles, phase, "complete")

    def timing_metrics(self) -> JsonObject:
        records = {str(rank): self.directory / "timing" / f"rank-{rank}" / "record.json" for rank in self.roles}
        published = {}
        if self.options.observation_mode == ObservationMode.HOST_TIMING:
            published["host_samples"] = {rank: str(path.relative_to(self.output)) for rank, path in records.items()}
        if self.options.observation_mode.structural:
            phases = (phase for phase in self.delivery if phase == "capture" or phase.startswith("capture/"))
            windows = []
            for index, _ in enumerate(phases):
                paths = [self.directory / f"request-timing-{index}-{rank}.json" for rank in self.roles]
                measurements = [read_json(path) for path in paths]
                windows.append(self.publish_latency(measurements, f"latency-window-{index}.json"))
            published.update(latency=windows[0], latency_windows=windows)
            return published

        measurements = [read_json(path) for path in records.values()]
        published["latency"] = self.publish_latency(measurements, "latency.json")
        if self.options.observation_mode == ObservationMode.PERFORMANCE_TIMING:
            published["performance_profiles"] = {
                str(record["rank"]): {
                    key: str((records[str(record["rank"])].parent / value).relative_to(self.output))
                    for key, value in record["performance_profile"].items()
                }
                for record in measurements
            }
            published["batch_timing"] = {rank: str(record.relative_to(self.output)) for rank, record in records.items()}
        return published

    def publish_latency(self, measurements: list[JsonObject], filename: str) -> str:
        requests = {request["id"]: {"id": request["id"]} for request in self.workload["requests"]}
        for record in measurements:
            for row in record["requests"]:
                combined = requests[row["id"]]
                values = {name: value for name, value in row.items() if name != "id"}

                combined.update(values)

        loads = [
            {"rank": record["rank"], **event}
            for record in measurements for event in record.get("specialization_loads", ())
        ]
        path = self.directory / filename
        write_json(
            path,
            {"clock": "monotonic_raw_ns", "requests": list(requests.values()), "specialization_loads": loads},
            replace=False,
        )
        return str(path.relative_to(self.output))

    def observe(
        self, engine: Any, capture: EngineSubmissions, clock: "ArrivalClock", barrier: Barrier,
    ) -> tuple[list[int], list[tuple[int, ...]]]:
        windows = None
        round_index = 0
        while True:
            engine.start_profile(
                output_dir=str(self.output / "native"), activities=["CPU", "GPU"], record_shapes=False, with_stack=False
            )

            try:
                ObservationWindow.wait(self.output, self.roles, "profiler", "complete")
                if windows is None:
                    plan = read_json(self.directory / "role-plan.json")
                    windows = NativeProfiles.windows(
                        self.output, plan["observed_roles"], self.local_shards, self.instance_count
                    )

                window = windows[round_index]
                barrier.wait()
                phase = f"capture/{window.observed[0]}" if window.replay else "capture"
                self.generate(engine, phase, capture, clock, barrier)
                barrier.wait()
            finally:
                engine.stop_profile()

            participants = range(self.worker_count) if window.replay else self.roles
            NativeProfiles.wait(self.output, window.observed, participants, window.protocol_directory(self.output))
            round_index += 1
            if round_index == len(windows):
                replays = [item.observed for item in windows if item.replay and item.observed[0] in self.roles]
                return plan["observed_roles"], replays

    def session_document(
        self, mode: str, passes: dict[str, EngineSubmissions], rendezvous: dict[str, str],
        capture: EngineSubmissions, count: int,
    ) -> JsonObject:
        session = {
            "output": str(self.output),
            "instance_directory": str(self.directory),
            "mode": mode,
            "rendezvous": {"host": rendezvous["MASTER_ADDR"], "port": int(rendezvous["MASTER_PORT"])},
            "rank_offset": self.rank_offset,

            "native_participants": self.roles,
            "pp_size": self.pp,
            "ep_size": self.ep,
            **self.options.document(),
            "instance_count": self.instance_count,
            "worker_count": self.worker_count,
            **{
                f"{phase}_requests": [RequestSubmissions.native_id(submissions.prefix, index) for index in range(count)]
                for phase, submissions in passes.items()
            },

            "representative_warmup": True,
            "protocol_requests": capture.protocol_requests,
            "content": self.workload,
            "request_groups": {phase: submissions.request_groups() for phase, submissions in passes.items()},
            "serving_input": {"configuration": self.configuration, **self.workload},
        }
        return session

    def engine_configuration(
        self, mode: str, bootstrap: JsonObject | None, rendezvous: dict[str, str],
    ) -> tuple[type, Any]:
        """Check native topology before allowing the serving engine to start."""

        scheduler = run_native_scheduler
        if self.local_shards:
            from prologue.integrations.frameworks.sglang.observation.staging import run_staged_scheduler

            scheduler = run_staged_scheduler

        class Engine(resolve(SYMBOLS.engine)):
            run_scheduler_process_func = staticmethod(scheduler)

        options = self.instance.configuration.runner_options(self.model)
        options.update(
            base_gpu_id=0 if self.local_shards else self.rank_offset, nccl_port=int(rendezvous["MASTER_PORT"])
        )

        if mode != "null":
            options.update(
                disaggregation_mode=mode,
                disaggregation_transfer_backend=ASCEND.pd_transfer,
                disaggregation_bootstrap_port=bootstrap["port"],
                disaggregation_decode_enable_radix_cache=mode == "decode" and self.configuration["prefix_cache"],
            )

        # Native argument normalization can change EP size; reject that change before loading weights or
        # launching workers.
        resolve(SYMBOLS.load_plugins)()
        args = Engine.server_args_class(**options)

        return Engine, args

    def _prepare_session(
        self, bootstrap: JsonObject | None, rendezvous: dict[str, str],
    ) -> tuple[dict[str, EngineSubmissions], EngineSubmissions]:
        self.directory.mkdir()
        description = self.directory / "session.json"
        mode = self.instance.mode
        capture = EngineSubmissions(self.workload, mode, self.submission_groups)

        # A paced workload primes compilation before the uniform warmup and the measured pass.
        phases = ("prime", "warmup") if any(len(arrivals) > 1 for arrivals in capture.groups) else ("warmup",)
        preparation = {phase: EngineSubmissions(self.workload, mode, self.submission_groups) for phase in phases}
        passes = {**preparation, "source": capture}
        count = len(self.workload["requests"])

        # PD bootstrap rooms must stay distinct across the drain and logical cache reset.
        for ordinal, (phase, submissions) in enumerate(passes.items()):
            submissions.prepare(
                RequestSubmissions.observed if phase == "source" else phase, bootstrap, 1 + ordinal * count
            )
        session = self.session_document(mode, passes, rendezvous, capture, count)
        write_json(description, session)
        os.environ.update(rendezvous)
        os.environ["PROLOGUE_GRAPH_SESSION"] = str(description)
        if not self.options.observation_mode.structural:
            os.environ.pop("PROLOGUE_NATIVE_RUNTIME_DIR", None)
        else:
            os.environ["PROLOGUE_NATIVE_RUNTIME_DIR"] = str(self.output / "runtime")
        os.environ["SGLANG_PLUGINS"] = "prologue"

        if self.ep > 1:
            os.environ.update(ASCEND.expert_environment)

        return preparation, capture

    def run(self, barrier: Any, clock: "ArrivalClock", bootstrap: JsonObject | None,
            rendezvous: dict[str, str]) -> JsonObject:
        preparation, capture = self._prepare_session(bootstrap, rendezvous)
        engine_class, args = self.engine_configuration(self.instance.mode, bootstrap, rendezvous)

        started_ns = time.monotonic_ns()
        engine = engine_class(server_args=args)
        try:
            initialized_ns = time.monotonic_ns()
            for phase, submissions in preparation.items():
                barrier.wait()
                self.generate(engine, phase, submissions, clock, barrier)

            warmed_ns = time.monotonic_ns()

            barrier.wait()
            selected, metrics = self._run_source(engine, capture, clock, barrier)
            captured_ns = time.monotonic_ns()
        finally:
            try:
                engine.shutdown()
            finally:

                # Engine stops its workers but leaves the Prefill bootstrap thread to its owner.
                if engine.tokenizer_manager.bootstrap_server is not None:
                    engine.tokenizer_manager.bootstrap_server.close()

        return self._publish_result(selected, metrics, started_ns, initialized_ns, warmed_ns, captured_ns)

    def _run_source(
        self, engine: Any, capture: EngineSubmissions, clock: "ArrivalClock", barrier: Any,
    ) -> tuple[tuple[int, ...] | list[int], JsonObject]:
        if not self.options.observation_mode.structural:
            self.generate(engine, "capture", capture, clock, barrier)
            return (), self.timing_metrics()

        selected, windows = self.observe(engine, capture, clock, barrier)
        metrics = self.timing_metrics()
        if self.local_shards:
            metrics["profile_windows"] = windows
        return selected, metrics

    def _publish_result(
        self, selected: tuple[int, ...] | list[int], metrics: JsonObject,
        started_ns: int, initialized_ns: int, warmed_ns: int, captured_ns: int,
    ) -> JsonObject:
        return {
            "id": self.instance.identity,
            "mode": self.instance.mode,
            "rank_offset": self.rank_offset,
            "observed_roles": selected,
            "native_participants": self.roles,
            **({"placement": "single_device"} if self.local_shards else {}),
            "initialization_ns": initialized_ns - started_ns,
            "warmup_ns": warmed_ns - initialized_ns,
            "capture_ns": captured_ns - warmed_ns,
            **metrics,
        }


class ArrivalClock:
    """Publish a common start time at the readiness barrier used by the native workload submitters."""

    def __init__(self, context: BaseContext) -> None:
        self.origin = context.Value("q", 0)

    def __call__(self) -> None:

        # Worker receipts and profiler host anchors use the same machine's unadjusted monotonic clock.
        self.origin.value = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)


class NativeRendezvous:
    """Reserve each distributed store independently while keeping its port owned until the workers finish."""

    host = "127.0.0.1"

    @classmethod
    @contextmanager
    def loopback_listener(cls) -> Iterator[socket.socket]:

        # Port zero excludes other listeners but can still select a host NAT destination.
        for _ in range(4):
            with socket.socket() as listener:
                listener.bind((cls.host, 0))
                listener.listen(1)
                listener.settimeout(0.25)

                try:
                    with socket.create_connection(listener.getsockname(), timeout=0.25) as probe:
                        accepted, peer = listener.accept()
                        with accepted:
                            if peer != probe.getsockname():
                                continue

                            # The client closes first so the native server can rebind the checked port.
                            probe.shutdown(socket.SHUT_WR)
                            accepted.settimeout(0.25)
                            accepted.recv(1)
                except (ConnectionError, TimeoutError):
                    continue

                listener.settimeout(None)
                yield listener
                return
        raise RuntimeError("no reachable owned loopback listener for the native session")

    def __init__(self) -> None:
        from torch.distributed import TCPStore

        # TCPStore takes ownership of the checked socket until every Engine worker exits.
        with self.loopback_listener() as listener:
            self.store = TCPStore(
                self.host,
                listener.getsockname()[1],
                is_master=True,
                wait_for_workers=False,
                master_listen_fd=listener.detach(),
            )

        self.environment = {
            "MASTER_ADDR": self.host,
            "MASTER_PORT": str(self.store.port),
            "TORCHELASTIC_USE_AGENT_STORE": "True",
            "SGLANG_DISTRIBUTED_INIT_METHOD_OVERRIDE": "env://",
        }


class NativeServingSession:
    """Supervise all native instances so a child failure reaches the owner before the rest are torn down."""

    def __init__(self, job: JsonObject, output: Path, mode: ObservationMode, local_shards: bool) -> None:
        self.framework_revision = image_revision()
        serving = CaptureInput(job)
        self.output = output.resolve()
        if local_shards and mode.physical_timing:
            raise ValueError("--local-shards requires structure or host timing")
        if mode.physical_timing:
            if len(serving.submission_groups) != 1:
                raise ValueError("latency measurement requires one submission group")

        options = ServingObservation(serving.observe_all_workers, local_shards, mode)
        self.instances = [
            NativeServingInstance(serving, instance, self.output, index, options)
            for index, instance in enumerate(serving.instances)
        ]

    @staticmethod
    def execute(
        instance: NativeServingInstance, barrier: Barrier, clock: ArrivalClock, bootstrap: JsonObject | None,
        rendezvous: dict[str, str], connection: Connection,
    ) -> None:

        # Each Engine owns descendants; cancellation must also stop that instance's native workers.
        try:
            os.setsid()
            connection.send((True, instance.run(barrier, clock, bootstrap, rendezvous)))
        except BaseException:

            # Keep the traceback available before EOF lets the owner cancel this process group.
            connection.send((False, traceback.format_exc()))
            raise
        finally:
            connection.close()

    def collect_results(
        self, pending: dict[Connection, int], processes: Sequence[BaseProcess], results: dict[int, JsonObject],
    ) -> None:
        """Drain child pipes before joining so a pending traceback can still reach the parent."""

        while pending:
            for connection in wait(pending):
                index = pending[connection]
                try:
                    success, result = connection.recv()
                except EOFError as error:
                    raise RuntimeError(
                        f"native capture instance {index} exited without reporting a result"
                    ) from error

                if not success:
                    raise RuntimeError(f"native capture instance {index} failed:\n{result}")
                results[index] = result
                del pending[connection]
                connection.close()

        for process in processes:
            process.join()
            if process.exitcode != 0:
                raise RuntimeError(f"native capture worker exited with {process.exitcode}")

    def _start_instances(
        self, context: BaseContext, clock: ArrivalClock, barrier: Barrier, rendezvous: Sequence[NativeRendezvous],
        processes: list[BaseProcess], pending: dict[Connection, int],
    ) -> None:
        # Select the native HTTP bootstrap only after all store ports are already occupied.
        bootstrap = None
        if len(self.instances) > 1:
            with NativeRendezvous.loopback_listener() as reservation:
                host, port = reservation.getsockname()
                bootstrap = {"host": host, "port": port}

        for index, (instance, store) in enumerate(zip(self.instances, rendezvous, strict=True)):
            reader, writer = context.Pipe(duplex=False)
            process = context.Process(
                target=self.execute, args=(instance, barrier, clock, bootstrap, store.environment, writer),
            )

            try:
                process.start()
            except BaseException:
                reader.close()
                raise
            finally:
                writer.close()

            processes.append(process)
            pending[reader] = index

    def run(self) -> None:
        self.output.mkdir(parents=True)
        (self.output / "instances").mkdir()
        (self.output / "runtime").mkdir()
        context = multiprocessing.get_context("spawn")
        clock = ArrivalClock(context)
        barrier = context.Barrier(len(self.instances), action=clock)
        processes, pending, results, rendezvous = [], {}, {}, []

        try:
            rendezvous.extend(NativeRendezvous() for _ in self.instances)
            self._start_instances(context, clock, barrier, rendezvous, processes, pending)
            self.collect_results(pending, processes, results)

            write_json(
                self.output / "capture.json",
                {
                    "framework_revision": self.framework_revision,
                    "instances": [results[index] for index in range(len(results))],
                },
                indent=2,
                replace=False,
            )
        finally:
            for connection in pending:
                connection.close()
            for process in processes:
                if process.exitcode != 0:
                    try:
                        os.killpg(process.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        if process.is_alive():
                            process.kill()

                process.join()

            rendezvous.clear()
