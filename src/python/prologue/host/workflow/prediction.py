"""Own one prediction process and its isolated core/control lifecycle."""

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

from prologue.common.io import MAX_JSON_BYTES, DigestDomain, content_id, decode_json, encode_json, read_json, write_json
from prologue.host.runtime.docker import (
    STARTUP_TIMEOUT,
    TERM_GRACE,
    DockerImage,
    OwnedContainers,
    container_deadline,
    finish_container,
    start_container,
)
from prologue.host.runtime.limits import OperationLimit
from prologue.host.runtime.native import NativeEngineRunner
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
            OwnedContainers(read_json(path)).close()

    @staticmethod
    def basis(source, release, adapter):
        task = adapter(source, release.templates)
        if task.binding is None:
            return content_id(DigestDomain.WORK, ["missing_workers", task.domain])

        workers = {content_id(DigestDomain.WORK, domain) for domain in task.execution_domains()}
        costs = {worker: release.cost_identities.get(worker) for worker in workers}
        return content_id(DigestDomain.WORK, [release.templates.program_identity(task.binding), costs])

    def gap(self):
        output = self.arguments.output
        for status, name in (("template_gap", "template-gap.json"), ("cost_gap", "cost-gap.json")):
            evidence = output / name
            if evidence.is_file():
                detail = read_json(evidence)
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

    def launch(self, task, output, link, deadline, *, batch=False):
        args = self.arguments
        description = DockerImage.inspect(args.control_image, timeout=remaining(deadline))
        self.task.require_control(description)
        name = f"prologue-serve-{uuid4().hex}-control"
        write_json(output / "containers.json", [name], replace=False)

        soft_timeout = remaining(deadline)
        control = [
            "docker", "create", "--init", "--runtime", "runc", "--network", "none",
            "--shm-size", "512m", "--name", name, *mount(link, "/link", writable=True),
            "--entrypoint", "/usr/bin/timeout", description["Id"],
            f"--kill-after={TERM_GRACE:g}s", "--signal=TERM", f"{soft_timeout}s",
            *self.task.control_command, "--socket", "/link/control.sock",
        ]
        if batch:
            control.append("--batch")

        templates = output / "templates"
        templates.mkdir()
        binding = self.task.binding
        for index, source in enumerate(binding.paths):
            (templates / f"{index}.json").symlink_to(source)
        if binding.definitions:
            (templates / "definitions").symlink_to(binding.definitions, target_is_directory=True)

        core = [
            "serve-batch" if batch else "serve", templates, task,
            output / ("jobs" if batch else ".result.json"), "--control-socket", link / "control.sock",
        ]
        if args.execution_trace:
            core.extend(("--trace", output / "execution.partial.jsonl"))

        if self.given_work_ns is None:
            timing = (args.execution_inputs or self.release.costs).resolve(strict=True)
            core.extend(("--execution-inputs" if args.execution_inputs else "--costs", timing))
        engine = NativeEngineRunner(args.binary, remaining(deadline))
        return PredictionPeers(engine, core, control, name, output, link, self.limit, deadline, batch, soft_timeout)


def remaining(deadline):
    seconds = deadline - time.monotonic()
    if seconds <= 0:
        raise TimeoutError("Prediction deadline expired")
    return seconds


def mount(source, destination, *, writable=False):
    return "--mount", f"type=bind,src={source},dst={destination}" + ("" if writable else ",readonly")


class PredictionPeers:
    """Own core and control processes and their private, data-free socket directory."""

    def __init__(self, engine, core, control, name, output, link, limit, deadline, batch, soft_timeout):
        self.engine, self.core_command, self.control_command = engine, core, control
        self.name, self.output, self.link = name, output, link
        self.limit, self.deadline, self.batch = limit, deadline, batch
        self.resources = ExitStack()
        self.control = None
        self.soft_timeout = soft_timeout

    def log(self, role, command):
        log = self.resources.enter_context((self.output / f"{role}.log").open("x"))
        log.write(encode_json(list(map(str, command))) + "\n")
        log.flush()
        return log

    def __enter__(self):
        try:
            log = self.log("control", self.control_command)
            subprocess.run(
                self.control_command, stdout=subprocess.DEVNULL, stderr=log, check=True, timeout=STARTUP_TIMEOUT,
            )
            self.control = start_container(self.name, log, stdout=subprocess.DEVNULL)
            self.control_deadline = container_deadline(self.soft_timeout)
            while not (self.link / "control.sock").is_socket():
                if self.control.poll() is not None:
                    raise RuntimeError(f"control exited with {self.control.returncode}; inspect {self.output}")
                time.sleep(min(0.01, remaining(self.deadline)))

            io = subprocess.PIPE if self.batch else subprocess.DEVNULL
            self.core = self.resources.enter_context(self.engine.start(
                *self.core_command, stdin=io, stdout=io,
                stderr=self.log("core", [self.engine.binary, *self.core_command]),
            ))
            if self.batch:
                self.resources.callback(self.core.stdin.close)
                self.resources.callback(self.core.stdout.close)
            return self
        except BaseException:
            self.close()
            raise

    def wait(self):
        core_code = self.limit.wait(self.core, self.deadline)
        control_code = self.wait_control()
        if core_code:
            raise RuntimeError(f"core exited with {core_code}; inspect {self.output}")
        if control_code:
            raise RuntimeError(f"control exited with {control_code}; inspect {self.output}")

    def wait_control(self):
        code = self.limit.wait(self.control, self.control_deadline)
        return code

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
            if len(buffer) > MAX_JSON_BYTES:
                raise ValueError("batch response exceeds its byte budget")
        result = decode_json(buffer)
        if result["run"] != ordinal:
            raise RuntimeError("Batch engine returned an out-of-order workload")
        return result

    def close(self):
        try:
            self.resources.close()
        finally:
            try:
                if self.control is not None:
                    finish_container(self.name, self.control)
            finally:
                OwnedContainers([self.name]).close()

    def __exit__(self, *error):
        self.close()


class PredictionSession:
    """Reuse a single release and deployment across serial, independent workload predictions."""

    def __init__(self, arguments, release, source, adapter):
        if arguments.execution_inputs or arguments.execution_trace:
            raise ValueError("A resident prediction session requires autonomous or uniform work timing")
        self.prediction = PredictionProcess(arguments, release, source, adapter)
        self.release, self.adapter = release, adapter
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
                program, self.output, link, self.deadline, batch=True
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
