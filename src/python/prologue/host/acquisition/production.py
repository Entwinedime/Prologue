"""Project a closed native capture, optionally compiling representative templates."""

import subprocess
from collections.abc import Callable, Sequence
from concurrent.futures import CancelledError, ThreadPoolExecutor, as_completed
from pathlib import Path
from threading import Event, Lock
from time import monotonic_ns
from typing import IO
from uuid import uuid4

from prologue.common.capture import CapturedWorkers
from prologue.common.io import discard_path, write_json
from prologue.host.acquisition.options import ProductionOptions
from prologue.host.acquisition.recording import PublishedCapture
from prologue.host.runtime.docker import DockerImage, OwnedContainers
from prologue.host.runtime.limits import AllowanceExhausted, OperationLimit
from prologue.host.runtime.workspace import claim_workspace, file_digest, file_lock, reserve_budget


class CaptureProduction:
    """Project immutable raw attempts into either reusable templates or comparison graphs. Device exports run
    against private source copies.
    """

    def __init__(
        self,
        arguments: ProductionOptions,
        recording: PublishedCapture,
        *,
        export_profile: Callable[[int, str], list[str]],
        interpret: Callable[[int, str, str], list[str]],
        image_revision: Callable[[dict], str],
    ) -> None:
        self.arguments = arguments
        self.export_profile, self.interpret = export_profile, interpret
        self.operation_limit = OperationLimit()
        self.output = arguments.output.resolve()
        self.capture = recording.source
        self.binary = arguments.binary.resolve(strict=True)
        self.lock, self.cancelled = Lock(), Event()

        if self.output.is_relative_to(recording.directory):
            raise ValueError("production must not write inside its immutable native task")
        self.limit_ns = int(arguments.budget_seconds * 1_000_000_000)
        if self.limit_ns <= 0:
            raise ValueError("postprocessing budget must be positive")

        capture = recording.manifest
        self.ranks = CapturedWorkers(capture["instances"]).observed
        if recording.inputs.get("latency_only") or not self.ranks:
            raise ValueError("source production requires a detailed native recording with a profiled worker")
        images = {}
        for role, image in (("source", arguments.source_image), ("modeling", arguments.modeling_image)):
            images[role] = DockerImage.inspect(image)

        if image_revision(images["source"]) != capture["framework_revision"]:
            raise ValueError("source postprocessing image differs from the captured framework revision")
        self.inputs = {
            "capture_path": str(self.capture),
            "capture": capture,
            "native_image": recording.inputs["image"],
            "recording": recording.attempt_id,
            "deployment": recording.inputs["deployment"],
            "binary": file_digest(self.binary),
            "images": {role: image["Id"] for role, image in images.items()},
            "product": arguments.product,
            "keep_intermediates": arguments.keep_intermediates,
        }

    def publish_state(self) -> None:
        write_json(self.output / "production.json", self.state, indent=2)

    @classmethod
    def release_work(cls, output: Path, graph_ranks: Sequence[int] = ()) -> None:
        work = output / "work"
        if not graph_ranks:
            discard_path(work)
            return

        published = {f"{rank}-graph.json" for rank in graph_ranks}
        for path in work.iterdir():
            if path.name not in published:
                discard_path(path)

    def prepare(self) -> None:
        self.state = claim_workspace(
            self.output,
            "production.json",
            {"inputs": self.inputs, "spent_ns": 0, "attempts": 0, "completed": [], "running": {}, "error": None},
            identity_key="inputs",
        )
        (self.output / "logs").mkdir(exist_ok=True)
        if not (self.output / "result.json").is_file():
            (self.output / "work").mkdir(exist_ok=True)
        if self.arguments.product == "templates":
            path = self.output / "inputs/templates.json"
            if not path.exists():
                write_json(path, [f"/production/work/{rank}-templates.json" for rank in self.ranks])

        running = self.state["running"]
        if running:
            OwnedContainers(step["container"] for step in running.values()).close()
            for step in running.values():
                discard_path(self.output / step["output"])

            self.state.update(running={}, error="interrupted production charged its reserved remaining budget")
            self.publish_state()

    def completed(self, name: str) -> bool:
        with self.lock:
            return name in self.state["completed"]

    def remaining(self) -> float:
        if self.cancelled.is_set():
            raise CancelledError()

        remaining = self.deadline - monotonic_ns()
        if remaining <= 0:
            raise AllowanceExhausted("cumulative postprocessing budget exhausted")
        return remaining / 1_000_000_000

    def create(self, container: str, image: str, command: list[str], log: IO) -> None:
        # Creation completes before the cancellable attach so cleanup can find the owned container.
        docker = ["docker", "create", "--rm", "--init", "--runtime", "runc", "--network", "none"]
        mounts = [
            "--mount",
            f"type=bind,src={self.capture},dst=/source,readonly",
            "--mount",
            f"type=bind,src={self.output},dst=/production",
        ]
        if image == "modeling":
            mounts.extend(("--mount", f"type=bind,src={self.binary},dst=/app/prologue,readonly"))

        invocation = [
            *docker,
            "--name",
            container,
            "--entrypoint",
            "/usr/bin/timeout",
            "-e",
            "LD_PRELOAD=",
            *mounts,
            self.inputs["images"][image],
            "--signal=KILL",
            f"{self.remaining()}s",
            *command,
        ]
        subprocess.run(invocation, stdout=subprocess.DEVNULL, stderr=log, check=True, timeout=self.remaining())

    def step(self, name: str, output: str, image: str, command: list[str]) -> None:
        path = self.output / output
        with self.lock:
            if name in self.state["completed"]:
                return

            self.remaining()
            container = f"prologue-produce-{uuid4().hex}"
            self.state["attempts"] += 1
            log = self.output / "logs" / f"{self.state['attempts']:03d}-{name}.log"
            self.state["running"][name] = {"container": container, "output": output}
            self.publish_state()

        succeeded = False
        try:
            self.operation_limit.check()
            with log.open("x", encoding="utf-8") as stream:
                self.create(container, image, command, stream)
                attach = ["docker", "start", "--attach", container]
                code = self.operation_limit.run(attach, stream, self.remaining(), cancelled=self.cancelled)
                subprocess.CompletedProcess(attach, code).check_returncode()

            succeeded = True
        finally:
            OwnedContainers([container]).close()
            if not succeeded:
                discard_path(path)

            with self.lock:
                if succeeded:
                    self.state["completed"].append(name)
                del self.state["running"][name]
                self.publish_state()

    def project_rank(self, rank: int, *, templates: bool, evidence: bool) -> None:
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
                self.export_profile(rank, f"/production/{exported}"),
            )
            command = self.interpret(rank, f"/production/{exported}/trace.json", f"/production/{facts}")
            self.step(f"{rank}-interpret", facts, "source", command)

        self.step(
            f"{rank}-project",
            graph,
            "modeling",
            [
                "/app/prologue",
                "project",
                f"/production/{facts}",
                f"/production/{graph}",
                *(["--evidence"] if evidence else []),
            ],
        )

        if templates:
            self.step(
                f"{rank}-templates",
                template,
                "modeling",
                [
                    "/app/prologue",
                    "templates",
                    f"/production/{graph}",
                    f"/production/{template}",
                ],
            )

    def project_ranks(self, *, templates: bool) -> None:
        evidence = self.arguments.keep_intermediates
        with ThreadPoolExecutor(max_workers=min(len(self.ranks), 8)) as pool:
            futures = []
            try:
                for rank in self.ranks:
                    futures.append(pool.submit(self.project_rank, rank, templates=templates, evidence=evidence))
                for future in as_completed(futures):
                    future.result()
            finally:
                self.cancelled.set()
                for future in futures:
                    future.cancel()
            self.cancelled.clear()

    def produce(self, templates: bool) -> None:
        if self.completed("link-templates"):
            return

        self.project_ranks(templates=templates)
        if templates:
            self.step(
                "link-templates",
                "assets",
                "modeling",
                [
                    "/app/prologue",
                    "link-templates",
                    "/production/inputs/templates.json",
                    "/production/assets",
                ],
            )

    def publish(self, templates: bool) -> None:
        write_json(
            self.output / "result.json",
            {
                self.arguments.product: [
                    f"assets/{rank}.json" if templates else f"work/{rank}-graph.json" for rank in self.ranks
                ],
                "observed_roles": self.ranks,
                "postprocessing_ns": self.state["spent_ns"],
                "qualification": "compiled_source_templates" if templates else "observed_coarse_graphs",
            },
            indent=2,
        )

    def run(self) -> None:
        with file_lock(self.output / ".lock"):
            self.prepare()
            templates = self.arguments.product == "templates"
            if (self.output / "result.json").is_file():
                if not self.arguments.keep_intermediates:
                    self.release_work(self.output, () if templates else self.ranks)
                return

            remaining = self.limit_ns - self.state["spent_ns"]
            self.state["error"] = None

            # All workers draw on one wall-clock reservation. Recovery can reuse only sealed steps.
            with reserve_budget(
                self.state, "spent_ns", remaining, self.publish_state, settled=lambda: not self.state["running"]
            ) as deadline:
                self.deadline = deadline
                try:
                    self.produce(templates)
                except BaseException as error:
                    self.state["error"] = f"{type(error).__name__}: {error}"
                    self.publish_state()
                    raise

            self.publish(templates)
            if not self.arguments.keep_intermediates:
                self.release_work(self.output, () if templates else self.ranks)

        print(f"Created {self.output / 'result.json'}")
