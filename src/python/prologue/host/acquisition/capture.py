"""Capture one native job with cumulative accounting and explicit invocation-by-invocation retries."""

import json
import math
import subprocess
from pathlib import Path
from uuid import uuid4

from prologue.common.io import read_json, write_json
from prologue.host.acquisition.options import CaptureOptions
from prologue.host.runtime.docker import OwnedContainers
from prologue.host.runtime.limits import AllowanceExhausted, OperationLimit, Usage
from prologue.host.runtime.workspace import claim_workspace, file_lock, reserve_budget
from prologue.integrations.platforms.ascend.host.deployment import AscendDeployment


class NativeAttempt:
    """Own a single container execution and its durable budget receipt. Later requalification can read the
    recording without acquiring more device time.
    """

    @staticmethod
    def attempts(directory: Path) -> list[dict]:
        state = directory / "execution.json"
        return read_json(state)["attempts"] if state.is_file() else []

    @staticmethod
    def charges(attempts: list[dict]) -> Usage:
        return Usage(sum(row["charged_ns"] for row in attempts), len(attempts))

    def __init__(
        self,
        arguments: CaptureOptions,
        inputs: dict,
        options: list[str],
        worker_options: list[str],
        mounts: list[str],
        runtime: type[AscendDeployment],
        limit: OperationLimit | None = None,
    ) -> None:
        self.entrypoint = runtime.capture_entrypoint()
        self.arguments, self.inputs = arguments, inputs
        self.options, self.worker_options, self.mounts = options, worker_options, mounts
        self.output = arguments.output.resolve()
        self.operation_limit = limit if limit is not None else OperationLimit()

        if (
            not math.isfinite(arguments.timeout)
            or arguments.timeout < 1e-9
            or not math.isfinite(arguments.budget_seconds)
            or arguments.budget_seconds < 0
            or arguments.attempt_limit < 0
        ):
            raise ValueError("native capture requires a positive timeout and nonnegative finite allowances")

        self.limit_ns = int(arguments.budget_seconds * 1_000_000_000)
        self.timeout_ns = int(arguments.timeout * 1_000_000_000)

    def save(self) -> None:
        write_json(self.output / "execution.json", self.state, indent=2)

    def prepare(self) -> None:
        self.state = claim_workspace(
            self.output, "execution.json", {"inputs": self.inputs, "attempts": []}, identity_key="inputs"
        )
        path = self.output / "input.json"
        if not path.exists():
            write_json(path, self.inputs["job"], indent=2, replace=False)

    @staticmethod
    def recover(directory: Path, state: dict) -> None:
        attempt = state["attempts"][-1]
        owned = OwnedContainers([attempt["container"]])
        if attempt["exit_code"] is None and owned.remaining():
            status = json.loads(
                subprocess.check_output(
                    [
                        "docker",
                        "inspect",
                        attempt["container"],
                        "--format",
                        "{{json .State}}",
                    ],
                    text=True,
                )
            )

            if status["Status"] == "exited":
                attempt["exit_code"] = status["ExitCode"]

        # A retained container supplies exit evidence after client interruption; a raw manifest alone does not.
        owned.close()
        attempt["status"] = "exited" if attempt["exit_code"] == 0 else "failed"
        attempt["error"] = (
            None if attempt["status"] == "exited" else "interrupted native attempt; reserved time remains charged"
        )
        write_json(directory / "execution.json", state, indent=2)

    @classmethod
    def recover_pending(cls, directory: Path) -> None:
        if not (attempts := cls.attempts(directory)) or attempts[-1]["status"] != "running":
            return
        with file_lock(directory / ".lock"):
            state = read_json(directory / "execution.json")
            if state["attempts"][-1]["status"] == "running":
                cls.recover(directory, state)

    def capture(self, allowance_ns: int) -> None:
        number = len(self.state["attempts"]) + 1
        output = self.output / "attempts" / str(number)
        container = f"prologue-capture-{uuid4().hex}"

        docker = ["docker", "run", "--init", "--name", container, *self.options]
        mounts = [
            *self.mounts,
            "--mount",
            f"type=bind,src={self.output / 'input.json'},dst=/input.json,readonly",
            "--mount",
            f"type=bind,src={output},dst=/capture",
        ]
        worker = [self.entrypoint, "--input", "/input.json", "--output", "/capture/source", *self.worker_options]
        command = [
            *docker,
            "--workdir",
            str(Path.cwd()),
            "--entrypoint",
            "/usr/bin/timeout",
            *mounts,
            self.inputs["image"],
            "--signal=KILL",
            f"{allowance_ns / 1_000_000_000}s",
            *worker,
        ]

        attempt = {
            "number": number,
            "container": container,
            "command": command,
            "timeout_ns": allowance_ns,
            "charged_ns": 0,
            "elapsed_ns": None,
            "exit_code": None,
            "status": "running",
            "error": None,
        }

        # Reserve before launch; the container's own deadline also survives a killed coordinator.
        self.state["attempts"].append(attempt)
        with reserve_budget(
            attempt,
            "charged_ns",
            allowance_ns,
            self.save,
            elapsed_field="elapsed_ns",
            settled=lambda: attempt["status"] != "running",
        ):
            try:
                output.mkdir(parents=True)
                with (output / "capture.log").open("x", encoding="utf-8") as log:
                    attempt["exit_code"] = self.operation_limit.run(command, log, allowance_ns / 1_000_000_000)

                self.save()
                subprocess.CompletedProcess(command, attempt["exit_code"]).check_returncode()
            except BaseException as error:
                attempt["error"] = f"{type(error).__name__}: {error}"
                raise
            finally:
                OwnedContainers([container]).close()
                attempt["status"] = "exited" if attempt["exit_code"] == 0 else "failed"
                if self.operation_limit.sample() is not None:
                    attempt["sampled_collection_peak_bytes"] = self.operation_limit.sampled_peak_bytes

    def run(self) -> None:
        with file_lock(self.output / ".lock"):
            self.prepare()
            attempts = self.state["attempts"]
            if attempts and attempts[-1]["status"] == "running":
                self.recover(self.output, self.state)

            spent_ns = sum(attempt["charged_ns"] for attempt in attempts)
            if not attempts or attempts[-1]["status"] != "exited":
                if len(attempts) >= self.arguments.attempt_limit or spent_ns >= self.limit_ns:
                    raise AllowanceExhausted("cumulative native time or attempt allowance exhausted")
                self.operation_limit.check()
                self.capture(min(self.timeout_ns, self.limit_ns - spent_ns))

            # Publish from the successful attempt even if the coordinator stopped after the worker exited.
            source = self.output / "attempts" / str(attempts[-1]["number"]) / "source"
            capture = read_json(source / "capture.json")
            write_json(
                self.output / "result.json",
                {
                    "source": str(source.relative_to(self.output)),
                    **capture,
                    "native_charged_ns": sum(attempt["charged_ns"] for attempt in attempts),
                    "attempts": len(attempts),
                },
                indent=2,
            )

        print(f"Created {self.output / 'result.json'}")
