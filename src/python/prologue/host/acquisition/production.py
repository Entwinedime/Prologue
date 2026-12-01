"""Project a closed native capture, optionally compiling representative templates."""

import subprocess
from concurrent.futures import CancelledError, ThreadPoolExecutor, as_completed
from threading import Event, Lock
from time import monotonic_ns
from uuid import uuid4

from prologue.common.io import discard_path, read_json, write_json
from prologue.common.observation import CapturedWorkers
from prologue.host.acquisition.adapters import ProductionAdapter
from prologue.host.acquisition.options import ProductionOptions
from prologue.host.runtime.docker import STARTUP_TIMEOUT, TERM_GRACE, DockerImage, OwnedContainers, run_container
from prologue.host.runtime.limits import AllowanceExhausted, OperationLimit, Usage
from prologue.host.runtime.native import NativeEngineRunner, configure_binary
from prologue.host.runtime.workspace import TaskWorkspace, file_lock


class CaptureProduction:
    """Project immutable raw attempts into either reusable templates or comparison graphs. Device exports run
    against private source copies.
    """

    @staticmethod
    def usage(directory):
        state = directory / "production.json"
        return Usage(processing_ns=read_json(state)["spent_ns"]) if state.is_file() else Usage()

    def __init__(self, arguments: ProductionOptions, recording, adapter: type[ProductionAdapter], limit=None) -> None:
        self.arguments, self.adapter = arguments, adapter
        self.operation_limit = limit if limit is not None else OperationLimit()
        self.output = arguments.output.resolve()
        self.capture = recording.source
        self.binary = configure_binary(arguments.binary).absolute()
        self.lock, self.cancelled = Lock(), Event()

        if self.output.is_relative_to(recording.directory):
            raise ValueError("production must not write inside its immutable native task")
        self.limit_ns = int(arguments.budget_seconds * 1_000_000_000)
        if self.limit_ns <= 0:
            raise ValueError("postprocessing budget must be positive")

        if recording.inputs.get("latency_only"):
            raise ValueError("source production requires a detailed native recording")
        capture = recording.manifest
        self.ranks = CapturedWorkers(capture["instances"]).observed
        self.sampling_input = (
            adapter.sampling_input(recording.inputs["job"]) if arguments.product == "templates" else None
        )

        if not self.ranks:
            raise ValueError("source production requires at least one profiled worker")
        image = DockerImage.inspect(arguments.source_image)

        if adapter.image_revision(image) != capture["framework_revision"]:
            raise ValueError("source postprocessing image differs from the captured framework revision")
        self.inputs = {"capture_path": str(self.capture), "capture": capture, "native_image": recording.inputs["image"],
                       "images": {"source": image["Id"]},
                       "engine_sha256": NativeEngineRunner(self.binary, 30).sha256,
                       "product": arguments.product, "keep_intermediates": arguments.keep_intermediates}

    def publish_state(self) -> None:
        write_json(self.output / "production.json", self.state, indent=2)

    @classmethod
    def release_work(cls, output, graph_ranks=()):
        work = output / "work"
        if not graph_ranks:
            discard_path(work)
            return

        published = {f"{rank}-graph.json" for rank in graph_ranks}
        for path in work.iterdir():
            if path.name not in published:
                discard_path(path)

    @classmethod
    def retire_projection(cls, output):

        # The cost task has consumed its private projection. Its original processing charge stays auditable.
        if output.is_dir():
            for path in output.iterdir():
                if path.name not in {"production.json", ".lock"}:
                    discard_path(path)

    def prepare(self) -> None:
        with TaskWorkspace(self.output).initialize("production.json") as draft:
            if draft is not None:
                for name in ("inputs", "work", "logs"):
                    (draft / name).mkdir()

                if self.arguments.product == "templates":
                    templates = [str(self.output / f"work/{rank}-templates.json") for rank in self.ranks]
                    write_json(draft / "inputs/templates.json", templates)
                if self.sampling_input:
                    write_json(draft / "inputs/sampling.json", self.sampling_input)

                self.state = {"inputs": self.inputs, "spent_ns": 0, "attempts": 0,
                              "completed": [], "running": {}, "error": None}
                write_json(draft / "production.json", self.state, indent=2)
                return

        self.state = read_json(self.output / "production.json")
        if self.state["inputs"] != self.inputs:
            raise ValueError("production inputs changed; use a new output directory")

        running = self.state["running"] or {}
        if "container" in running:
            running = {running["step"]: running}

        if running:
            OwnedContainers(step["container"] for step in running.values() if step["container"]).close()
            for step in running.values():
                discard_path(self.output / step["output"])

            self.state.update(running={}, error="interrupted production charged its reserved remaining budget")
            self.publish_state()
        else:
            self.state["running"] = {}

    def completed(self, name):
        with self.lock:
            return name in self.state["completed"]

    def remaining(self) -> float:
        if self.cancelled.is_set():
            raise CancelledError()

        remaining = self.deadline - monotonic_ns()
        if remaining <= 0:
            raise AllowanceExhausted("cumulative postprocessing budget exhausted")
        return remaining / 1_000_000_000

    def create(self, container, image, command, log, soft_timeout):
        # Creation completes before the cancellable attach so cleanup can find the owned container.
        subprocess.run([
            "docker", "create", "--init", "--runtime", "runc", "--network", "none",
            "--name", container, "--entrypoint", "/usr/bin/timeout", "-e", "LD_PRELOAD=",
            "--mount", f"type=bind,src={self.capture},dst=/source,readonly",
            "--mount", f"type=bind,src={self.output},dst=/production",
            self.inputs["images"][image], f"--kill-after={TERM_GRACE:g}s", "--signal=TERM",
            f"{soft_timeout}s", *command,
        ], stdout=subprocess.DEVNULL, stderr=log, check=True, timeout=STARTUP_TIMEOUT)

    def step(self, name: str, output: str, image: str, command: list[str]) -> None:
        path = self.output / output
        with self.lock:
            if name in self.state["completed"]:
                if not path.exists():
                    raise FileNotFoundError(f"completed production step lost its output: {output}")
                return

            self.remaining()
            container = f"prologue-produce-{uuid4().hex}" if image == "source" else None
            self.state["attempts"] += 1
            log = self.output / "logs" / f"{self.state['attempts']:03d}-{name}.log"
            self.state["running"][name] = {"container": container, "output": output}
            self.publish_state()

        succeeded = False
        try:
            self.operation_limit.check()
            with log.open("x") as stream:
                if container is None:
                    runner = NativeEngineRunner(
                        self.binary, self.remaining(), expected_sha256=self.inputs["engine_sha256"],
                    )
                    with runner.start(*command, stdout=stream, stderr=subprocess.STDOUT) as process:
                        code = self.operation_limit.wait(process, runner.deadline, self.cancelled)
                else:
                    soft_timeout = self.remaining()
                    self.create(container, image, command, stream, soft_timeout)
                    code = run_container(
                        container, self.operation_limit, stream, soft_timeout, cancelled=self.cancelled,
                    )
                if code:
                    raise subprocess.CalledProcessError(code, command)

            if not path.exists():
                raise FileNotFoundError(f"production command did not publish {output}")
            succeeded = True
        finally:
            if container is not None:
                OwnedContainers([container]).close()
            if not succeeded:
                discard_path(path)

            with self.lock:
                if succeeded:
                    self.state["completed"].append(name)
                del self.state["running"][name]
                self.publish_state()

    def project_rank(self, rank, *, templates, evidence):
        facts, graph, template = (
            f"work/{rank}-facts.json",
            f"work/{rank}-graph.json",
            f"work/{rank}-templates.json",
        )
        exported = f"work/{rank}-sdk"
        terminal = f"{rank}-templates" if templates else f"{rank}-project"

        if not self.completed(terminal):
            self.step(
                f"{rank}-export",
                exported,
                "source",
                self.adapter.export_profile(rank, f"/production/{exported}"),
            )
            command = self.adapter.interpret(rank, f"/production/{exported}/trace.json", f"/production/{facts}",
                                             evidence=evidence)
            self.step(f"{rank}-interpret", facts, "source", command)

        self.step(f"{rank}-project", graph, "native", [
            "project", self.output / facts, self.output / graph,
            *(["--evidence"] if evidence else []),
        ])

        if templates:
            self.step(f"{rank}-templates", template, "native", [
                "compile-templates", self.output / graph, self.output / template,
            ])

        if self.sampling_input:
            identities = f"work/{rank}-identities.json"
            self.step(
                f"{rank}-work",
                identities,
                "native",
                [
                    "work-identities",
                    self.output / graph,
                    self.output / identities,
                ],
            )
            cuts = f"sampling/{rank}.json"
            command = self.adapter.sampling_cuts(rank, f"/production/{identities}", f"/production/{cuts}")
            self.step(f"{rank}-cuts", cuts, "source", command)

    def project_ranks(self, *, templates):
        evidence = self.arguments.keep_intermediates or self.sampling_input is not None
        with ThreadPoolExecutor(max_workers=min(len(self.ranks), 8)) as pool:
            futures = []
            try:
                for rank in self.ranks:
                    futures.append(pool.submit(self.project_rank, rank, templates=templates, evidence=evidence))
                for future in as_completed(futures):
                    future.result()
            except BaseException:
                self.cancelled.set()
                for future in futures:
                    future.cancel()
                raise

    def produce(self, templates):
        if self.completed("link-templates"):
            if not (self.output / "assets").is_dir():
                raise FileNotFoundError("completed production lost its linked templates")
            return

        self.project_ranks(templates=templates)
        if templates:
            self.step("link-templates", "assets", "native", [
                "link-templates",
                self.output / "inputs/templates.json", self.output / "assets",
            ])

    def publish(self, templates):
        if not self.arguments.keep_intermediates:
            self.release_work(self.output, () if templates else self.ranks)

        write_json(self.output / "result.json", {
            self.arguments.product: [
                f"assets/{rank}.json" if templates else f"work/{rank}-graph.json" for rank in self.ranks
            ],
            **({"sampling": {str(rank): f"sampling/{rank}.json" for rank in self.ranks}}
               if self.sampling_input else {}),
            "observed_roles": self.ranks,
            "postprocessing_ns": self.state["spent_ns"],
            "qualification": "compiled_source_templates" if templates else "observed_coarse_graphs",
        }, indent=2)

    def run(self) -> None:
        with file_lock(self.output / ".lock"):
            self.prepare()
            if (self.output / "result.json").is_file():
                return

            templates = self.arguments.product == "templates"
            remaining = self.limit_ns - self.state["spent_ns"]
            self.state["error"] = None

            # All workers draw on one wall-clock reservation. Recovery can reuse only sealed steps.
            with TaskWorkspace.reserve(self.state, "spent_ns", remaining, self.publish_state,
                                       settled=lambda: not self.state["running"]) as deadline:
                self.deadline = deadline
                try:
                    self.produce(templates)
                except BaseException as error:
                    self.state["error"] = f"{type(error).__name__}: {error}"
                    self.publish_state()
                    raise

            self.publish(templates)

        print(f"Created {self.output / 'result.json'}")
