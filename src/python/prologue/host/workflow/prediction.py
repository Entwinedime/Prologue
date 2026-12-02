"""Own one prediction process and its isolated core/control lifecycle."""

import json
import math
import os
import subprocess
import time
from contextlib import ExitStack
from dataclasses import replace
from pathlib import Path
from select import select
from tempfile import TemporaryDirectory
from uuid import uuid4

from prologue.common.io import content_id, write_json
from prologue.host.runtime.docker import DockerImage, OwnedContainers
from prologue.host.runtime.limits import OperationLimit
from prologue.host.workflow.options import PredictionOptions


class PredictionProcess:
    """Run the native control peer and the C++ engine under one deadline."""

    def __init__(self, arguments: PredictionOptions, release, source, adapter, limit=None) -> None:
        self.arguments = arguments
        self.release = release
        self.limit = limit if limit is not None else OperationLimit()

        self.given_work_ns = source.get("given_work_ns")
        if "given_work_ns" in source and (
            type(self.given_work_ns) is not int or not 0 <= self.given_work_ns < 1 << 63 or arguments.execution_inputs
        ):
            raise ValueError(
                "given_work_ns requires nonnegative signed 64-bit nanoseconds and no measured timing input"
            )

        self.source = {key: value for key, value in source.items() if key != "given_work_ns"}
        self.task = adapter(self.source, release.templates)

    @staticmethod
    def recover(output):
        path = output / "containers.json"
        if path.exists():
            OwnedContainers(json.loads(path.read_text())).close()

    @staticmethod
    def basis(source, release, adapter):
        task = adapter(source, release.templates)
        if task.binding is None:
            return content_id(["missing_workers", task.domain])

        workers = {content_id(domain) for domain in task.execution_domains()}
        costs = {worker: release.cost_identities.get(worker) for worker in workers}
        return content_id([release.templates.program_identity(task.binding), costs, release.shared_cost_identity])

    def gap(self):
        output = self.arguments.output
        for status, name in (("template_gap", "template-gap.json"), ("cost_gap", "cost-gap.json")):
            evidence = output / name
            if evidence.is_file():
                detail = json.loads(evidence.read_bytes())
                action = detail.get("invocation", detail)
                if "native_inputs" not in action and self.task.bind_gap(action, detail["domain"]):
                    write_json(evidence, detail)
                return status, evidence
        return None

    def output(self):
        output = self.arguments.output.resolve()
        if output.is_relative_to(self.release.root):
            raise ValueError("prediction output must be outside the published libraries")
        return output

    def deadline(self):
        timeout = self.arguments.timeout
        if not math.isfinite(timeout) or timeout <= 0:
            raise ValueError("Prediction timeout must be positive")
        self.limit.check()
        return time.monotonic() + timeout

    def document(self):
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

            # Both peers must close before the existing standalone result becomes consumable.
            self.limit.check()
            if self.arguments.execution_trace:
                os.link(output / "execution.partial.jsonl", output / "execution.jsonl")
                (output / "execution.partial.jsonl").unlink()
            os.link(output / ".result.json", output / "result.json")
        finally:
            (output / ".result.json").unlink(missing_ok=True)
            task.unlink(missing_ok=True)

        print(f"Created {output / 'result.json'}")
        return True

    def launch(self, task, output, link, deadline, *, batch=False, local_core=False):
        args = self.arguments
        roles = {"control": args.control_image}
        if not local_core:
            roles["modeling"] = args.modeling_image
        descriptions = {role: DockerImage.inspect(image, timeout=remaining(deadline)) for role, image in roles.items()}
        self.task.require_control(descriptions["control"])
        images = {role: image["Id"] for role, image in descriptions.items()}

        stem = f"prologue-serve-{uuid4().hex}"
        names = [f"{stem}-core", f"{stem}-control"]
        write_json(output / "containers.json", names[1:] if local_core else names, replace=False)
        commands = self.launch_arguments(task, output, link, names, images, remaining(deadline),
                                         batch=batch, local_core=local_core)
        return PredictionPeers(commands, names, output, link, self.limit, deadline, batch, local_core)

    def launch_arguments(self, task, output, link, names, images, timeout, *, batch, local_core):
        docker = ["docker", "run", "--rm", "--init", "--runtime", "runc", "--network", "none"]
        entry = ["--entrypoint", "/usr/bin/timeout"]
        allowance = ["--signal=KILL", f"{timeout}s"]
        link_mount = mount(link, "/link", writable=True)
        control = [
            *docker, "--shm-size", "512m", "--name", names[1], *link_mount, *entry,
            images["control"], *allowance, *self.task.control_command, "--socket", "/link/control.sock",
        ]
        if batch:
            control.append("--batch")

        executable, arguments, mounts = self.core_arguments(task, output, link, batch, local_core)
        if local_core:
            return [executable, *arguments], control

        core = [*docker, *(["-i"] if batch else []), "--name", names[0], *entry, *link_mount,
                *mounts, images["modeling"], *allowance, executable, *arguments]
        return core, control

    def core_arguments(self, task, output, link, batch, local_core):
        args = self.arguments
        binary = args.binary.resolve(strict=True)
        templates = output / "local-templates" if local_core else "/inputs/templates"
        mounts = self.template_inputs(templates, local_core)
        if local_core:
            executable, task_path, destination, socket = binary, task, output, "control.sock"
        else:
            executable, task_path = "/app/prologue", "/inputs/task.json"
            destination, socket = Path("/output"), "/link/control.sock"
            mounts.extend((*mount(binary, executable), *mount(task, task_path),
                           *mount(output, destination, writable=True)))

        arguments = [
            "serve-batch" if batch else "serve", templates, task_path,
            destination / ("jobs" if batch else ".result.json"), "--control-socket", socket,
        ]
        if args.execution_trace:
            arguments.extend(("--trace", destination / "execution.partial.jsonl"))

        if self.given_work_ns is None:
            timing = (args.execution_inputs or self.release.costs).resolve(strict=True)
            option = "--execution-inputs" if args.execution_inputs else "--costs"
            timing_path = timing if local_core else f"/inputs/{option[2:]}.json"
            if not local_core:
                mounts.extend(mount(timing, timing_path))
            arguments.extend((option, timing_path))
            if not args.execution_inputs:
                if args.extrapolation is not None:
                    arguments.extend(("--extrapolation", args.extrapolation))
                if args.max_extrapolation_ratio is not None:
                    arguments.extend(("--max-extrapolation-ratio", str(args.max_extrapolation_ratio)))
                if args.topology_context is not None:
                    topology = args.topology_context.resolve(strict=True)
                    topology_path = topology if local_core else "/inputs/topology.json"
                    if not local_core:
                        mounts.extend(mount(topology, topology_path))
                    arguments.extend(("--topology-context", topology_path))
        return executable, arguments, mounts

    def template_inputs(self, templates, local_core):
        binding = self.task.binding
        mounts = []
        if local_core:
            templates.mkdir()
        for index, source in enumerate(binding.paths):
            path = Path(templates) / f"{index}.json"
            if local_core:
                path.symlink_to(source)
            else:
                mounts.extend(mount(source, path))

        if binding.definitions:
            path = Path(templates) / "definitions"
            if local_core:
                path.symlink_to(binding.definitions, target_is_directory=True)
            else:
                mounts.extend(mount(binding.definitions, path))
        return mounts


def remaining(deadline):
    seconds = deadline - time.monotonic()
    if seconds <= 0:
        raise TimeoutError("Prediction deadline expired")
    return seconds


def mount(source, destination, *, writable=False):
    return "--mount", f"type=bind,src={source},dst={destination}" + ("" if writable else ",readonly")


class PredictionPeers:
    """Own core and control processes and their private, data-free socket directory."""

    def __init__(self, commands, names, output, link, limit, deadline, batch, local_core):
        self.commands, self.names, self.output, self.link = commands, names, output, link
        self.limit, self.deadline, self.batch, self.local_core = limit, deadline, batch, local_core
        self.resources = ExitStack()
        self.processes = []

    def start(self, command, role, **options):
        log = self.resources.enter_context((self.output / f"{role}.log").open("x"))
        command = [str(argument) for argument in command]
        log.write(json.dumps(command) + "\n")
        log.flush()
        process = subprocess.Popen(command, stderr=log, **options)
        self.processes.append((role, process))
        return process

    def __enter__(self):
        try:
            control = self.start(self.commands[1], "control", stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL)
            while not (self.link / "control.sock").is_socket():
                if control.poll() is not None:
                    raise RuntimeError(f"control exited with {control.returncode}; inspect {self.output}")
                time.sleep(min(0.01, remaining(self.deadline)))

            io = subprocess.PIPE if self.batch else subprocess.DEVNULL
            self.core = self.start(self.commands[0], "core", stdin=io, stdout=io,
                                   cwd=self.link if self.local_core else None)
            if self.batch:
                self.resources.callback(self.core.stdin.close)
                self.resources.callback(self.core.stdout.close)
            return self
        except BaseException:
            self.close()
            raise

    def wait(self):
        for role, process in reversed(self.processes):
            code = self.limit.wait(process, self.deadline)
            if code:
                raise RuntimeError(f"{role} exited with {code}; inspect {self.output}")

    def job(self, ordinal):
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

    def close(self):
        try:
            OwnedContainers(self.names).close()
        finally:
            for _, process in self.processes:
                if process.poll() is None:
                    process.kill()
                process.wait()
            self.resources.close()

    def __exit__(self, *error):
        self.close()


class PredictionSession:
    """Reuse a single release and deployment across serial, independent workload predictions."""

    def __init__(self, arguments, release, source, adapter, *, local_core=False):
        if arguments.execution_inputs or arguments.execution_trace:
            raise ValueError("A resident prediction session requires autonomous or uniform work timing")
        self.prediction = PredictionProcess(arguments, release, source, adapter)
        self.release, self.adapter, self.local_core = release, adapter, local_core
        self.source = source
        self.resources = ExitStack()
        self.closed = False
        self.ordinal = 0

    def __enter__(self):
        self.deadline = self.prediction.deadline()
        self.output = self.prediction.output()
        self.output.mkdir(parents=True)
        (self.output / "jobs").mkdir()
        binding = self.prediction.task.binding
        if binding is None:
            raise ValueError("A resident prediction session requires a published worker binding")

        program = self.output / "program.json"
        write_json(program, {"template_sources": binding.headers}, replace=False)
        try:
            link = Path(self.resources.enter_context(TemporaryDirectory(dir=self.output, prefix=".link-")))
            self.peers = self.resources.enter_context(self.prediction.launch(
                program, self.output, link, self.deadline, batch=True, local_core=self.local_core
            ))
            return self
        except BaseException:
            self.resources.close()
            raise

    def run(self, workload):
        if self.closed:
            raise RuntimeError("Prediction session is closed")
        output = self.output / "jobs" / str(self.ordinal)
        job = PredictionProcess(replace(self.prediction.arguments, output=output), self.release,
                                self.source | {"workload": workload}, self.adapter)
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
        if job.gap():
            return None
        raise RuntimeError(receipt["error"])

    def __exit__(self, exception, *_):
        try:
            if not self.closed and exception is None:
                self.peers.core.stdin.close()
                self.peers.wait()
        finally:
            self.closed = True
            self.resources.close()
