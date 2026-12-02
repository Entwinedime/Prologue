"""Bound one external operation and monitor storage owned by its collection."""

import os
import subprocess
import time
from concurrent.futures import CancelledError
from dataclasses import dataclass
from multiprocessing import get_context
from pathlib import Path
from threading import Lock


class AllowanceExhausted(RuntimeError):
    pass


def _sample_in_worker(operation, options, log_path):
    with log_path.open("a") as log:
        os.dup2(log.fileno(), 1)
        os.dup2(log.fileno(), 2)
        operation(options)


@dataclass(frozen=True, slots=True)
class Usage:
    native_ns: int = 0
    attempts: int = 0
    processing_ns: int = 0

    @classmethod
    def total(cls, records):
        native_ns = attempts = processing_ns = 0
        for record in records:
            native_ns += record.native_ns
            attempts += record.attempts
            processing_ns += record.processing_ns
        return cls(native_ns, attempts, processing_ns)

    def available_to(self, owner, spent):

        # A child resumes on its original charges plus the parent's unused allowance.
        return Usage(owner.native_ns + max(0, self.native_ns - spent.native_ns),
                     owner.attempts + max(0, self.attempts - spent.attempts),
                     owner.processing_ns + max(0, self.processing_ns - spent.processing_ns))

    def document(self):
        return {
            "native_charged_ns": self.native_ns,
            "native_attempts": self.attempts,
            "postprocessing_ns": self.processing_ns,
        }


def retained_bytes(root):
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
    def __init__(self, root=None, storage_bytes=None, published_bytes=None):
        self.root, self.storage_bytes = root, storage_bytes
        self.published_bytes = published_bytes
        self.sampled_peak_bytes = None
        self._peak_lock = Lock()

    def sample(self):
        if self.root is None:
            return None
        size = retained_bytes(self.root)
        if self.published_bytes:
            size += self.published_bytes()
        with self._peak_lock:
            self.sampled_peak_bytes = max(size, self.sampled_peak_bytes or 0)
        return size

    def check(self):
        size = self.sample()
        if size is not None and self.storage_bytes is not None and size > self.storage_bytes:
            raise AllowanceExhausted("storage allowance exhausted")

    def wait(self, process, deadline, cancelled=None):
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

    def run(self, command, log, timeout, *, cancelled=None):
        self.check()
        deadline = time.monotonic() + timeout
        process = subprocess.Popen(command, stdout=log, stderr=subprocess.STDOUT)
        try:
            return self.wait(process, deadline, cancelled)
        finally:
            if process.poll() is None:
                process.kill()
            process.wait()

    def run_worker(self, operation, options, log_path, timeout):
        """Bound an offline adapter call by the same wall clock and storage limits as an external tool."""
        self.check()
        deadline = time.monotonic() + timeout
        worker = get_context("spawn").Process(target=_sample_in_worker, args=(operation, options, log_path))
        worker.start()

        try:
            while worker.exitcode is None:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise subprocess.TimeoutExpired(operation.__qualname__, timeout)

                worker.join(min(remaining, 1) if self.root is not None else remaining)
                self.check()

            if worker.exitcode:
                raise subprocess.CalledProcessError(worker.exitcode, operation.__qualname__)
        finally:
            if worker.is_alive():
                worker.kill()
            worker.join()
            worker.close()


def ram_scratch_root() -> Path:
    """Verify the actual mount that owns /dev/shm before staging a zero-quota job."""
    root = Path("/dev/shm")
    resolved = root.resolve(strict=True)
    device = resolved.stat().st_dev
    identity = f"{os.major(device)}:{os.minor(device)}"
    with Path("/proc/self/mountinfo").open(encoding="utf-8") as mounts:
        for line in mounts:
            mount, filesystem = line.rstrip("\n").split(" - ", 1)
            fields = mount.split()
            if fields[2] == identity and fields[4] == str(resolved) and filesystem.split()[0] == "tmpfs":
                return resolved
    raise AllowanceExhausted("zero-quota prediction requires /dev/shm on tmpfs")
