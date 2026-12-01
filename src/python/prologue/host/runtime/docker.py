"""Identify and clean up owned runtime containers."""

import json
import math
import subprocess
import time
from concurrent.futures import CancelledError
from contextlib import suppress

STARTUP_TIMEOUT = 10.0
COMMAND_TIMEOUT = 5.0
TERM_GRACE = 5.0
OUTPUT_FLUSH = 2.0


def container_deadline(soft_timeout):
    return time.monotonic() + soft_timeout + TERM_GRACE + OUTPUT_FLUSH


def start_container(name, log, *, stdout=None, cancelled=None):
    """Attach and observe the start within a separate, bounded daemon window."""
    if cancelled is not None and cancelled.is_set():
        raise CancelledError()
    command = ["docker", "start", "--attach", name]
    process = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=log if stdout is None else stdout, stderr=log)
    deadline = time.monotonic() + STARTUP_TIMEOUT
    try:
        while process.poll() is None:
            if cancelled is not None and cancelled.is_set():
                raise CancelledError()
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise subprocess.TimeoutExpired(command, STARTUP_TIMEOUT)
            status = subprocess.check_output(
                ["docker", "inspect", "--format", "{{.State.Status}}", name],
                text=True, timeout=min(COMMAND_TIMEOUT, remaining),
            ).strip()
            if status in {"running", "exited"}:
                break
            time.sleep(min(0.01, remaining))
        return process
    except BaseException:
        finish_container(name, process)
        raise


def run_container(name, limit, log, soft_timeout, *, cancelled=None):
    limit.check()
    process = start_container(name, log, cancelled=cancelled)
    try:
        return limit.wait(process, container_deadline(soft_timeout), cancelled)
    finally:
        finish_container(name, process)


def finish_container(name, process):
    try:
        if OwnedContainers([name]).stop() and process.poll() is None:
            with suppress(subprocess.TimeoutExpired):
                process.wait(timeout=OUTPUT_FLUSH)
    finally:
        if process.poll() is None:
            process.kill()
        process.wait()


class DockerImage:
    @staticmethod
    def inspect(name: str, *, timeout: float | None = None) -> dict:
        result = subprocess.check_output(["docker", "image", "inspect", name], timeout=timeout)
        return json.loads(result)[0]

    @classmethod
    def id(cls, name: str) -> str:
        return cls.inspect(name)["Id"]


class OwnedContainers:
    def __init__(self, names) -> None:
        self.names = set(names)

    def _list(self, *options) -> set[str]:
        if not self.names:
            return set()
        names = subprocess.check_output(["docker", "ps", *options, "--format", "{{.Names}}"], text=True,
                                        timeout=COMMAND_TIMEOUT)
        return self.names.intersection(names.splitlines())

    def remaining(self) -> set[str]:
        return self._list("--all")

    def running(self) -> set[str]:
        return self._list()

    def stop(self) -> bool:
        names = self.running()
        if not names:
            return False
        seconds = math.ceil(TERM_GRACE + OUTPUT_FLUSH)
        for _ in range(2):
            result = subprocess.run(["docker", "stop", "--time", str(seconds), *sorted(names)],
                                    capture_output=True, text=True, timeout=seconds + COMMAND_TIMEOUT)
            if result.returncode == 0:
                return True
            names = self.running()
            if not names:
                return False
        raise RuntimeError(f"failed to stop owned containers {sorted(names)}: {result.stderr.strip()}")

    def close(self) -> None:
        remaining = self.remaining()
        if not remaining:
            return
        result = subprocess.run(["docker", "rm", "--force", *sorted(remaining)], capture_output=True,
                                text=True, timeout=COMMAND_TIMEOUT)
        if result.returncode:

            # An --rm container may disappear between listing and removal; daemon failures must remain failures.
            remaining = self.remaining()
            if remaining:
                raise RuntimeError(f"failed to remove owned containers {sorted(remaining)}: {result.stderr.strip()}")
