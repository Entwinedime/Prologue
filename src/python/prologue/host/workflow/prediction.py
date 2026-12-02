"""Submit a prediction to the resident native engine with an isolated Worker broker."""

import math
import os
import subprocess
import time
from contextlib import ExitStack, suppress
from pathlib import Path
from select import select
from tempfile import TemporaryDirectory
from uuid import uuid4

from prologue.common.control_peer import ManagementOp, ResidentClient
from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import DigestDomain, content_id, decode_json, read_json, write_json
from prologue.host.runtime.docker import (
    STARTUP_TIMEOUT,
    TERM_GRACE,
    DockerImage,
    OwnedContainers,
    finish_container,
    start_container,
)
from prologue.host.runtime.limits import AllowanceExhausted, OperationLimit, ram_scratch_root
from prologue.host.runtime.native import NativeEngineRunner
from prologue.host.workflow.options import PredictionOptions

_COST_DIAGNOSTICS = frozenset({ErrorCode.UNMODELED, ErrorCode.OUTSIDE_SAMPLE_RANGES})
_MAX_I64 = (1 << 63) - 1


class PredictionSession(ExitStack):
    """Own a resident engine and the compatible Broker for one prediction worker."""

    def __init__(self, container_ledger: Path | None = None) -> None:
        super().__init__()
        self.container_ledger = container_ledger
        self.engine_resources = ExitStack()
        self.broker_resources = ExitStack()
        self.callback(self.retire_broker)
        self.callback(self.engine_resources.close)
        self.engine: subprocess.Popen | None = None
        self.client: ResidentClient | None = None
        self.binary: Path | None = None
        self.broker: Path | None = None
        self.broker_key: tuple[str, tuple[str, ...], bool] | None = None
        self.broker_output: Path | None = None

    def retire_broker(self) -> None:
        self.broker = None
        self.broker_key = None
        self.broker_output = None
        self.broker_resources.close()

    def connect(self, prediction: "ResidentPrediction", output: Path, deadline: float) -> ResidentClient:
        binary = prediction.arguments.binary
        if (self.engine is not None and self.engine.poll() is None and self.client is not None
                and self.client.connected and self.binary == binary):
            return self.client
        self.engine_resources.close()
        self.retire_broker()
        self.engine, self.client = None, None
        with ExitStack() as resources:
            scratch = ram_scratch_root() if prediction.zero_quota else None
            directory = Path(resources.enter_context(TemporaryDirectory(dir=scratch, prefix="plg-")))
            socket_path = directory / "engine.sock"
            runner = NativeEngineRunner(binary, remaining(deadline))
            engine = resources.enter_context(runner.start(
                "serve", "--socket", socket_path, cached=True, stdin=subprocess.DEVNULL,
                stdout=subprocess.PIPE, stderr=prediction.log(resources, output, "core"),
            ))
            if not select([engine.stdout], [], [], remaining(deadline))[0]:
                raise TimeoutError("resident engine startup timed out")
            if engine.stdout.readline(6) != b"ready\n":
                raise RuntimeError("resident engine exited before opening its management socket")
            client = resources.enter_context(
                ResidentClient.connect(socket_path, runner.sha256, timeout=remaining(deadline)),
            )
            resources.callback(self.shutdown, client, engine)
            self.engine_resources.enter_context(resources.pop_all())
        self.engine, self.client, self.binary = engine, client, binary
        return client

    @staticmethod
    def shutdown(client: ResidentClient, engine: subprocess.Popen) -> None:
        with suppress(TimeoutError, subprocess.TimeoutExpired, ContractError, OSError, EOFError):
            client.request(ManagementOp.SHUTDOWN, {}, timeout=0.5)
            if engine.wait(timeout=1):
                raise RuntimeError("resident engine exited with an error")

    def worker(self, prediction: "ResidentPrediction", output: Path, deadline: float, *, persistent: bool) -> Path:
        image = DockerImage.inspect(prediction.arguments.control_image, timeout=remaining(deadline))
        image_id = prediction.task.require_control(image)
        control_command = tuple(prediction.task.control_command)
        key = (image_id, control_command, prediction.zero_quota)
        if self.broker is not None and self.broker_key == key:
            return self.broker
        self.retire_broker()
        with ExitStack() as resources:
            root = ram_scratch_root() if prediction.zero_quota else None
            scratch = Path(resources.enter_context(TemporaryDirectory(dir=root, prefix="plg-")))
            broker = prediction.start_broker(
                scratch, output, deadline, resources, image_id=image_id, control_command=control_command,
                persistent=persistent, ledger=self.container_ledger,
            )
            self.broker_resources.enter_context(resources.pop_all())
        self.broker, self.broker_key, self.broker_output = broker, key, output
        return broker


class ResidentPrediction:
    def __init__(self, arguments: PredictionOptions, release, source, adapter, limit=None) -> None:
        self.arguments = arguments
        self.release = release
        self.limit = limit if limit is not None else OperationLimit()
        self.task = adapter(source, release.templates)
        self.outcome = None
        quota = arguments.storage_bytes if arguments.storage_bytes is not None else self.limit.storage_bytes
        if quota is not None and (type(quota) is not int or not 0 <= quota <= _MAX_I64):
            raise ValueError("storage_bytes must be a nonnegative int64")
        self.zero_quota = quota == 0

    @staticmethod
    def recover(output: Path) -> None:
        path = output / "containers.json"
        if path.exists():
            OwnedContainers(read_json(path)).close()

    @staticmethod
    def basis(source, release, adapter) -> str:
        task = adapter(source, release.templates)
        if task.binding is None:
            return content_id(DigestDomain.WORK, ["missing_workers", task.domain])
        workers = {content_id(DigestDomain.WORK, domain) for domain in task.execution_domains()}
        costs = {worker: release.cost_identities.get(worker) for worker in workers}
        return content_id(DigestDomain.WORK, [release.templates.program_identity(task.binding), costs])

    def gap(self):
        output = self.arguments.output
        for status, name in (("template_gap", "template-gap.json"), ("cost_diagnostic", "diagnostic.json")):
            evidence = output / name
            if evidence.is_file():
                return status, evidence
        return None

    def output(self) -> Path:
        output = self.arguments.output.resolve()
        if output.is_relative_to(self.release.root):
            raise ValueError("prediction output must be outside the published libraries")
        return output

    def deadline(self) -> float:
        timeout = self.arguments.timeout
        if not math.isfinite(timeout) or timeout <= 0:
            raise ValueError("prediction timeout must be finite and positive")
        self.limit.check()
        return time.monotonic() + timeout

    def run(self, session: PredictionSession | None = None) -> bool:
        deadline = self.deadline()
        output = self.output()
        options = self.arguments
        if self.zero_quota and options.execution_trace:
            raise AllowanceExhausted("trace output requires a storage allowance")
        scratch_root = ram_scratch_root() if self.zero_quota else output
        if not self.zero_quota:
            output.mkdir(parents=True)
        if self.task.binding is None:
            if session is not None:
                session.retire_broker()
            self.outcome = {"status": "template_gap", "result": self.task.missing_workers()}
            if not self.zero_quota:
                write_json(output / "template-gap.json", self.outcome["result"], replace=False)
            return False

        persistent = session is not None
        with ExitStack() as resources:
            if session is None:
                session = resources.enter_context(PredictionSession())
            scratch = Path(resources.enter_context(TemporaryDirectory(dir=scratch_root, prefix="plg-")))
            task = scratch / "task.json"
            document = self.task.document()
            write_json(task, document, replace=False)
            structure = scratch / "structure"
            structure.mkdir()
            binding = self.task.binding
            for index, source in enumerate(binding.paths):
                (structure / f"{index}.json").symlink_to(source)
            if binding.definitions:
                (structure / "definitions").symlink_to(binding.definitions, target_is_directory=True)

            try:
                client = session.connect(self, output, deadline)
                broker = session.worker(self, output, deadline, persistent=persistent)
                self.simulate(client, self.job_input(task, structure, broker, output), deadline)
            finally:
                if self.outcome is None or self.outcome["status"] != "done":
                    session.retire_broker()

        self.limit.check()
        if self.outcome["status"] == "done":
            if not self.zero_quota:
                print(f"Created {output / 'result.json'}")
            return True
        if self.outcome["status"] == "gap" and not self.zero_quota:
            gaps = self.outcome["result"]["gaps"]
            evidence = {"status": "structural_gap", "gaps": gaps}
            for gap in gaps:
                query = gap["body"]["state_summary"].get("recipe")
                if query is not None and self.task.bind_gap(query, query["domain"]):
                    evidence = query
                    break
            write_json(output / "template-gap.json", evidence, replace=False)
        if self.outcome["status"] == "cost_diagnostic" and not self.zero_quota:
            write_json(output / "diagnostic.json", self.outcome, replace=False)
        return False

    def simulate(self, client: ResidentClient, inputs: dict, deadline: float) -> None:
        identity = uuid4().hex
        future = client.submit(ManagementOp.RUN_JOB, {"job_id": identity, "kind": "simulate", "input": inputs})
        try:
            self.outcome = future.result(timeout=remaining(deadline))
        except TimeoutError:
            with suppress(TimeoutError, ContractError, OSError, EOFError):
                client.request(ManagementOp.CANCEL_JOB, {"job_id": identity}, timeout=0.5)
                future.result(timeout=1.0)
            raise
        except ContractError as error:
            if error.code not in _COST_DIAGNOSTICS:
                raise
            self.outcome = {"status": "cost_diagnostic", "error": {
                "code": error.code.value, "pointer": error.pointer, "detail": decode_json(str(error)),
            }}

    def job_input(self, task: Path, structure: Path, broker: Path, output: Path) -> dict:
        options = self.arguments
        if options.execution_inputs is not None:
            basis = {"mode": "measured", "measured_input_path": str(options.execution_inputs.resolve(strict=True))}
        elif options.nominal:
            basis = {"mode": "nominal"}
        else:
            if self.release.costs is None:
                raise ValueError("modeled prediction requires a performance asset in the release")
            basis = {"mode": "modeled", "performance_path": str(self.release.costs.resolve(strict=True))}
        storage_bytes = options.storage_bytes
        if storage_bytes is None:
            storage_bytes = self.limit.storage_bytes
        if storage_bytes is None:
            storage_bytes = _MAX_I64
        outputs = {} if self.zero_quota else {"result_path": str(output / "result.json")}
        if options.execution_trace:
            outputs["trace_path"] = str(output / "execution.jsonl")
        return {"task_path": str(task), "structure_path": str(structure), "broker_socket": str(broker),
                "basis": basis, "limits": {"storage_bytes": storage_bytes, "max_same_ns_events": 1_000_000},
                "scan_gaps": options.scan_gaps, "poll_margins": options.poll_margins, "outputs": outputs}

    def log(self, resources: ExitStack, output: Path, role: str):
        return (subprocess.DEVNULL if self.zero_quota
                else resources.enter_context((output / f"{role}.log").open("x", encoding="utf-8")))

    def start_broker(self, scratch: Path, output: Path, deadline: float, resources: ExitStack, *,
                     image_id: str, control_command: tuple[str, ...], persistent: bool,
                     ledger: Path | None = None) -> Path:
        name = f"prologue-serve-{uuid4().hex}-control"
        owned = OwnedContainers([name])

        def remove_container() -> None:
            owned.close()
            if ledger is not None and not self.zero_quota:
                ledger.unlink(missing_ok=True)

        if not self.zero_quota:
            write_json(ledger or output / "containers.json", [name], replace=False)
        resources.callback(remove_container)
        log = self.log(resources, output, "control")
        startup_timeout = remaining(deadline)
        entrypoint, arguments = control_command[0], control_command[1:]
        if not persistent:
            entrypoint = "/usr/bin/timeout"
            arguments = (f"--kill-after={TERM_GRACE:g}s", "--signal=TERM", f"{startup_timeout}s",
                         *control_command)
        command = [
            "docker", "create", "--init", "--runtime", "runc", "--network", "none",
            "--shm-size", "512m", "--name", name, "--user", f"{os.geteuid()}:{os.getegid()}",
            *(("--log-driver", "none") if self.zero_quota else ()),
            "-e", "HOME=/tmp", "-e", "TMPDIR=/link", "-e", "PYTHONDONTWRITEBYTECODE=1",
            "--mount", f"type=bind,src={scratch},dst=/link",
            "--entrypoint", entrypoint, image_id, *arguments, "--socket", "/link/control.sock",
        ]
        subprocess.run(command, stdout=subprocess.DEVNULL, stderr=log, check=True,
                       timeout=min(STARTUP_TIMEOUT, remaining(deadline)))
        process = start_container(name, log, stdout=subprocess.DEVNULL)
        resources.callback(finish_container, name, process)
        path = scratch / "control.sock"
        while not path.is_socket():
            if process.poll() is not None:
                raise RuntimeError(f"Worker broker exited before listening ({process.returncode})")
            time.sleep(min(0.01, remaining(deadline)))
        return path


def remaining(deadline: float) -> float:
    seconds = deadline - time.monotonic()
    if seconds <= 0:
        raise TimeoutError("prediction deadline expired")
    return seconds
