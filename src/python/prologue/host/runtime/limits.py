"""Bound one external operation and monitor storage owned by its collection."""

import os
import subprocess
import time
from collections.abc import Callable, Iterable
from concurrent.futures import CancelledError
from dataclasses import dataclass
from pathlib import Path
from threading import Event, Lock
from typing import IO, Self


class AllowanceExhausted(RuntimeError):
    pass


@dataclass(frozen=True, slots=True)
class Usage:
    native_ns: int = 0
    attempts: int = 0
    processing_ns: int = 0

    @classmethod
    def total(cls, records: Iterable[Self]) -> Self:
        native_ns = attempts = processing_ns = 0
        for record in records:
            native_ns += record.native_ns
            attempts += record.attempts
            processing_ns += record.processing_ns
        return cls(native_ns, attempts, processing_ns)

    def document(self) -> dict[str, int]:
        return {
            "native_charged_ns": self.native_ns,
            "native_attempts": self.attempts,
            "postprocessing_ns": self.processing_ns,
        }


def retained_bytes(root: Path) -> int:
    total = 0
    for directory, _, files in os.walk(root):
        for name in files:
            try:
                total += os.lstat(os.path.join(directory, name)).st_size
            except FileNotFoundError:
                # Atomic publication and SDK cleanup can remove a listed file before stat.
                continue
    return total


class OperationLimit:
    def __init__(
        self,
        root: Path | None = None,
        storage_bytes: int | None = None,
        published_bytes: Callable[[], int] | None = None,
    ) -> None:
        self.root, self.storage_bytes = root, storage_bytes
        self.published_bytes = published_bytes
        self.sampled_peak_bytes = None
        self._peak_lock = Lock()

    def sample(self) -> int | None:
        if self.root is None:
            return None
        size = retained_bytes(self.root)
        if self.published_bytes:
            size += self.published_bytes()
        with self._peak_lock:
            self.sampled_peak_bytes = max(size, self.sampled_peak_bytes or 0)
        return size

    def check(self, *, additional_bytes: int = 0) -> None:
        size = self.sample()
        if size is not None and self.storage_bytes is not None and size + additional_bytes > self.storage_bytes:
            raise AllowanceExhausted("storage allowance exhausted")

    def wait(self, process: subprocess.Popen, deadline: float, cancelled: Event | None = None) -> int:
        timeout = max(0, deadline - time.monotonic())
        while True:
            if cancelled is not None and cancelled.is_set():
                raise CancelledError()
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise subprocess.TimeoutExpired(process.args, timeout)
            try:
                monitored = self.root is not None or cancelled is not None
                return process.wait(timeout=min(1, remaining) if monitored else remaining)
            except subprocess.TimeoutExpired:
                self.check()

    def run(self, command: list[str], log: IO, timeout: float, *, cancelled: Event | None = None) -> int:
        self.check()
        deadline = time.monotonic() + timeout
        process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
        try:
            return self.wait(process, deadline, cancelled)
        finally:
            if process.poll() is None:
                process.kill()
            process.wait()
