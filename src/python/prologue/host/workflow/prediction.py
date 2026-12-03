"""Own one prediction process and its isolated core/control lifecycle."""

import json
import os
import subprocess
import time
from collections.abc import Callable, Iterable, Sequence
from contextlib import ExitStack
from dataclasses import replace
from hashlib import sha256
from pathlib import Path
from select import select
from tempfile import TemporaryDirectory
from types import TracebackType
from typing import Protocol, Self
from uuid import uuid4

from prologue.common.io import content_id, read_json, write_json
from prologue.common.workload import is_nonnegative_int64
from prologue.host.libraries.release import BoundTemplates, LibraryRelease, TemplateCatalog
from prologue.host.runtime.docker import DockerImage, OwnedContainers
from prologue.host.runtime.limits import OperationLimit
from prologue.host.workflow.options import PredictionOptions


class ServingTask(Protocol):
    binding: BoundTemplates | None
    domain: dict
    control_command: tuple[str, ...]

    def bind_gap(self, action: dict, domain: dict) -> bool: ...
    def execution_domains(self) -> Iterable[dict]: ...
    def require_control(self, image: dict) -> None: ...
    def missing_workers(self) -> dict: ...
    def document(self) -> dict: ...


PredictionAdapter = Callable[[dict, TemplateCatalog], ServingTask]
CommandOperand = str | Path


class PredictionProcess:
    """Run the native control peer and the C++ engine under one deadline."""

    def __init__(
        self,
        arguments: PredictionOptions,
        release: LibraryRelease,
        source: dict,
        adapter: PredictionAdapter,
        limit: OperationLimit | None = None,
    ) -> None:
        self.arguments = arguments
        self.release = release
        self.limit = limit if limit is not None else OperationLimit()

        self.given_work_ns = source.get("given_work_ns")
        if "given_work_ns" in source and (
            not is_nonnegative_int64(self.given_work_ns)
            or arguments.execution_inputs is not None
            or arguments.collect_gaps
        ):
            raise ValueError("given_work_ns requires nonnegative nanoseconds and no gap scan or measured input")

        self.source = {key: value for key, value in source.items() if key != "given_work_ns"}
        self.task = adapter(self.source, release.templates)
        if arguments.collect_gaps and release.costs is None:
            raise ValueError("--collect-gaps requires a release with costs")

    @staticmethod
    def recover(output: Path) -> None:
        path = output / "containers.json"
        if path.exists():
            OwnedContainers(read_json(path)).close()

    @staticmethod
    def basis(
        source: dict,
        release: LibraryRelease,
        adapter: PredictionAdapter,
        options: PredictionOptions | None = None,
    ) -> str:
        task = adapter({key: value for key, value in source.items() if key != "given_work_ns"}, release.templates)
        if task.binding is None:
            return content_id(["missing_workers", task.domain])

        workers = {content_id(domain) for domain in task.execution_domains()}
        costs = {worker: release.cost_identities.get(worker) for worker in workers}
        config_id, topology_digest = None, None
        strategy = None
        if options is not None:
            if options.topology_context is not None:
                topology = options.topology_context.read_bytes()
                config_id = json.loads(topology).get("attributes", {}).get("config_id")
                topology_digest = sha256(topology).hexdigest()
            strategy = (
                options.extrapolation,
                options.max_extrapolation_ratio,
                topology_digest,
                options.collect_gaps,
                options.gap_fallback_ns,
                options.execution_trace,
            )

        return content_id(
            [
                release.templates.program_identity(task.binding),
                costs,
                release.routed_cost_identity(config_id),
                strategy,
            ]
        )

    def gap(self) -> tuple[str, Path] | None:
        output = self.arguments.output
        for status, name in (("template_gap", "template-gap.json"), ("cost_gap", "cost-gap.json")):
            evidence = output / name
            if evidence.is_file():
                detail = read_json(evidence)
                action = detail.get("invocation", detail)
                if "native_inputs" not in action and self.task.bind_gap(action, detail["domain"]):
                    write_json(evidence, detail)
                return status, evidence

        evidence = output / "cost-gaps.json"
        if evidence.is_file():
            detail = read_json(evidence)
            if detail["status"] == "gaps_found":
                changed = False
                for row in detail["gaps"]:
                    action = row.get("invocation")
                    if action is not None and "native_inputs" not in action:
                        changed |= self.task.bind_gap(action, detail["domains"][row["domain_index"]])
                if changed:
                    write_json(evidence, detail)
                return "cost_gap", evidence
        return None

    def output(self) -> Path:
        output = self.arguments.output.resolve()
        if output.is_relative_to(self.release.root):
            raise ValueError("prediction output must be outside the published libraries")
        return output

    def deadline(self) -> float:
        self.limit.check()
        return time.monotonic() + self.arguments.timeout

    def document(self) -> dict:
        document = self.task.document()
        if self.given_work_ns is not None:
            document["given_work_ns"] = self.given_work_ns
        return document

    def run(self) -> bool:
        deadline = self.deadline()
        output = self.output()
        output.mkdir(parents=True)
        if self.task.binding is None:
            write_json(output / "template-gap.json", self.task.missing_workers(), replace=False)
            return False

        task = output / ".task.json"
        try:
            write_json(task, self.document(), replace=False)
            with TemporaryDirectory(dir=output, prefix=".link-") as directory:
                try:
                    with self.launch(task, output, Path(directory), deadline) as peers:
                        peers.wait()
                except RuntimeError:
                    if self.gap():
                        return False
                    raise

            # Both peers must close before the output becomes consumable.
            self.limit.check()
            if not (output / ".result.json").is_file() and (gap := self.gap()):
                print(f"Created {gap[1]}")
                return False

            if self.arguments.execution_trace:
                os.link(output / "execution.partial.jsonl", output / "execution.jsonl")
                (output / "execution.partial.jsonl").unlink()
            os.link(output / ".result.json", output / "result.json")
        finally:
            (output / ".result.json").unlink(missing_ok=True)
            task.unlink(missing_ok=True)

        print(f"Created {output / 'result.json'}")
        return True

    def launch(
        self,
        task: Path,
        output: Path,
        link: Path,
        deadline: float,
        *,
        batch: bool = False,
    ) -> "PredictionPeers":
        args = self.arguments
        roles = {"control": args.control_image, "modeling": args.modeling_image}
        descriptions = {role: DockerImage.inspect(image, timeout=remaining(deadline)) for role, image in roles.items()}
        self.task.require_control(descriptions["control"])
        images = {role: image["Id"] for role, image in descriptions.items()}

        stem = f"prologue-serve-{uuid4().hex}"
        names = (f"{stem}-core", f"{stem}-control")
        write_json(output / "containers.json", names, replace=False)
        commands = self.launch_arguments(task, output, link, names, images, remaining(deadline), batch=batch)
        return PredictionPeers(commands, names, output, link, self.limit, deadline, batch)

    def launch_arguments(
        self,
        task: Path,
        output: Path,
        link: Path,
        names: tuple[str, str],
        images: dict[str, str],
        timeout: float,
        *,
        batch: bool,
    ) -> tuple[list[CommandOperand], list[CommandOperand]]:
        docker = ["docker", "run", "--rm", "--init", "--runtime", "runc", "--network", "none"]
        entry = ["--entrypoint", "/usr/bin/timeout"]
        allowance = ["--signal=KILL", f"{timeout}s"]
        link_mount = mount(link, "/link", writable=True)

        control = [
            *docker,
            "--shm-size",
            "512m",
            "--name",
            names[1],
            *link_mount,
            *entry,
            images["control"],
            *allowance,
            *self.task.control_command,
            "--socket",
            "/link/control.sock",
        ]

        if batch:
            control.append("--batch")

        executable, arguments, mounts = self.core_arguments(task, output, batch)
        core = [
            *docker,
            *(["-i"] if batch else []),
            "--name",
            names[0],
            *entry,
            *link_mount,
            *mounts,
            images["modeling"],
            *allowance,
            executable,
            *arguments,
        ]
        return core, control

    def core_arguments(
        self,
        task: Path,
        output: Path,
        batch: bool,
    ) -> tuple[str, list[CommandOperand], list[str]]:
        args = self.arguments
        binary = args.binary.resolve(strict=True)
        templates = Path("/inputs/templates")
        mounts = self.template_inputs(templates)
        executable, task_path = "/app/prologue", "/inputs/task.json"
        destination, socket = Path("/output"), "/link/control.sock"
        mounts.extend((*mount(binary, executable), *mount(task, task_path), *mount(output, destination, writable=True)))

        arguments: list[CommandOperand] = [
            "serve-batch" if batch else "serve",
            templates,
            task_path,
            destination / ("jobs" if batch else ".result.json"),
            "--control-socket",
            socket,
        ]
        if args.execution_trace:
            arguments.extend(("--trace", destination / "execution.partial.jsonl"))
        if args.collect_gaps:
            arguments.append("--collect-gaps")
            if not batch:
                arguments.append("/output/cost-gaps.json")
            if args.gap_fallback_ns is not None:
                arguments.extend(("--gap-fallback-ns", str(args.gap_fallback_ns)))

        if self.given_work_ns is None:
            timing = args.execution_inputs or self.release.costs
            assert timing is not None
            option = "--execution-inputs" if args.execution_inputs else "--costs"
            timing_path = f"/inputs/{option[2:]}.json"
            mounts.extend(mount(timing.resolve(strict=True), timing_path))
            arguments.extend((option, timing_path))
            if not args.execution_inputs:
                self.cost_arguments(arguments, mounts)
        return executable, arguments, mounts

    def cost_arguments(self, arguments: list[CommandOperand], mounts: list[str]) -> None:
        args = self.arguments
        if args.extrapolation is not None:
            arguments.extend(("--extrapolation", args.extrapolation))
        if args.max_extrapolation_ratio is not None:
            arguments.extend(("--max-extrapolation-ratio", str(args.max_extrapolation_ratio)))
        if args.topology_context is not None:
            topology = args.topology_context.resolve(strict=True)
            topology_path = "/inputs/topology.json"
            mounts.extend(mount(topology, topology_path))
            arguments.extend(("--topology-context", topology_path))

    def template_inputs(self, templates: Path) -> list[str]:
        binding = self.task.binding
        assert binding is not None
        mounts = []
        for index, source in enumerate(binding.paths):
            mounts.extend(mount(source, templates / f"{index}.json"))
        if binding.definitions is not None:
            mounts.extend(mount(binding.definitions, templates / "definitions"))
        return mounts


def remaining(deadline: float) -> float:
    seconds = deadline - time.monotonic()
    if seconds <= 0:
        raise TimeoutError("Prediction deadline expired")
    return seconds


def mount(source: CommandOperand, destination: CommandOperand, *, writable: bool = False) -> tuple[str, str]:
    return "--mount", f"type=bind,src={source},dst={destination}" + ("" if writable else ",readonly")


class PredictionPeers:
    """Own core and control processes and their private, data-free socket directory."""

    def __init__(
        self,
        commands: tuple[list[CommandOperand], list[CommandOperand]],
        names: tuple[str, str],
        output: Path,
        link: Path,
        limit: OperationLimit,
        deadline: float,
        batch: bool,
    ) -> None:
        self.commands, self.names, self.output, self.link = commands, names, output, link
        self.limit, self.deadline, self.batch = limit, deadline, batch
        self.resources = ExitStack()
        self.processes = []

    def start(self, command: Sequence[CommandOperand], role: str, **options: int) -> subprocess.Popen[bytes]:
        log = self.resources.enter_context((self.output / f"{role}.log").open("x", encoding="utf-8"))
        command = [str(argument) for argument in command]
        log.write(json.dumps(command) + "\n")
        log.flush()
        process = subprocess.Popen(command, stderr=log, **options)
        self.processes.append((role, process))
        return process

    def __enter__(self) -> Self:
        try:
            control = self.start(self.commands[1], "control", stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
            while not (self.link / "control.sock").is_socket():
                if control.poll() is not None:
                    raise RuntimeError(f"control exited with {control.returncode}; inspect {self.output}")
                time.sleep(min(0.01, remaining(self.deadline)))

            io = subprocess.PIPE if self.batch else subprocess.DEVNULL
            self.core = self.start(self.commands[0], "core", stdin=io, stdout=io)
            if self.batch:
                self.resources.callback(self.core.stdin.close)
                self.resources.callback(self.core.stdout.close)
            return self
        except BaseException:
            self.close()
            raise

    def wait(self) -> None:
        for role, process in reversed(self.processes):
            code = self.limit.wait(process, self.deadline)
            if code:
                raise RuntimeError(f"{role} exited with {code}; inspect {self.output}")

    def job(self, ordinal: int) -> dict:
        self.core.stdin.write(f"{ordinal}\n".encode())
        self.core.stdin.flush()
        buffer = bytearray()
        while b"\n" not in buffer:
            if not select([self.core.stdout], [], [], remaining(self.deadline))[0]:
                raise TimeoutError("Timed out waiting for batch result")
            block = os.read(self.core.stdout.fileno(), 65536)
            if not block:
                raise RuntimeError(f"Batch engine exited during workload {ordinal}; inspect {self.output}")
            buffer.extend(block)
        result = json.loads(buffer)
        if result["run"] != ordinal:
            raise RuntimeError("Batch engine returned an out-of-order workload")
        return result

    def close(self) -> None:
        try:
            OwnedContainers(self.names).close()
        finally:
            for _, process in self.processes:
                if process.poll() is None:
                    process.kill()
                process.wait()
            self.resources.close()

    def __exit__(self, *error: object) -> None:
        self.close()


class PredictionSession:
    """Reuse a single release and deployment across serial, independent workload predictions."""

    def __init__(
        self, arguments: PredictionOptions, release: LibraryRelease, source: dict, adapter: PredictionAdapter
    ) -> None:
        if arguments.execution_inputs or arguments.execution_trace:
            raise ValueError("A resident prediction session requires autonomous or uniform work timing")
        self.prediction = PredictionProcess(arguments, release, source, adapter)
        self.release, self.adapter = release, adapter
        self.source = source
        self.closed = False
        self.ordinal = 0

    def __enter__(self) -> Self:
        self.deadline = self.prediction.deadline()
        self.output = self.prediction.output()
        self.output.mkdir(parents=True)
        (self.output / "jobs").mkdir()
        binding = self.prediction.task.binding
        if binding is None:
            raise ValueError("A resident prediction session requires a published worker binding")

        program = self.output / "program.json"
        write_json(program, {"template_sources": binding.headers}, replace=False)
        with ExitStack() as resources:
            link = Path(resources.enter_context(TemporaryDirectory(dir=self.output, prefix=".link-")))
            self.peers = resources.enter_context(
                self.prediction.launch(program, self.output, link, self.deadline, batch=True)
            )
            self.resources = resources.pop_all()
        return self

    def run(self, workload: dict) -> Path | None:
        if self.closed:
            raise RuntimeError("Prediction session is closed")
        output = self.output / "jobs" / str(self.ordinal)
        job = PredictionProcess(
            replace(self.prediction.arguments, output=output),
            self.release,
            self.source | {"workload": workload},
            self.adapter,
        )
        document = job.document()
        del document["template_sources"]
        write_json(output / "task.json", document, replace=False)

        try:
            receipt = self.peers.job(self.ordinal)
        except BaseException:
            self.closed = True
            self.resources.close()
            raise

        self.ordinal += 1
        write_json(output / "receipt.json", receipt, replace=False)
        if receipt["status"] == "complete":
            return output / "result.json"
        if receipt["status"] == "gaps_collected":
            job.gap()
            return None
        if job.gap():
            return None
        raise RuntimeError(receipt["error"])

    def __exit__(
        self, exception: type[BaseException] | None, error: BaseException | None, traceback: TracebackType | None
    ) -> None:
        try:
            if not self.closed and exception is None:
                self.peers.core.stdin.close()
                self.peers.wait()
        finally:
            self.closed = True
            self.resources.close()
