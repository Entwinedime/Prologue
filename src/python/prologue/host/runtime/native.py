"""Pin and run the portable engine under a bounded process-group lifetime."""

import ctypes
import errno
import fcntl
import hashlib
import json
import math
import os
import shutil
import signal
import stat
import subprocess
import time
from collections.abc import Iterator, Mapping
from contextlib import contextmanager, suppress
from dataclasses import dataclass
from pathlib import Path
from select import POLLIN, poll, select
from tempfile import TemporaryDirectory
from typing import BinaryIO, Literal

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import decode_json, read_json
from prologue.common.schema import JsonValue, NonEmptyStr, Sha256Hex, parse_as, to_wire

TERMINATION_GRACE = 5.0
VERSION_LIMIT = 16 * 1024


@dataclass(frozen=True, slots=True, kw_only=True)
class _NativeVersion:
    binary: NonEmptyStr
    abi_revision: Literal[1]
    contract_revision: Literal[2]
    build: NonEmptyStr


@dataclass(frozen=True, slots=True, kw_only=True)
class _BinaryReceipt:
    path: NonEmptyStr
    sha256: Sha256Hex
    version: Mapping[str, JsonValue] | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _BuildReceipt:
    binaries: Mapping[str, JsonValue]


def _receipt(tool: str) -> tuple[Path | None, _BinaryReceipt | None]:
    if manifest := os.environ.get("PROLOGUE_BUILD_RECEIPT"):
        path = Path(manifest).absolute()
        records = parse_as(_BuildReceipt, read_json(path), allow_extra=True)
        pointer = f"/binaries/{tool}"
        if tool not in records.binaries:
            raise ContractError(ErrorCode.INVALID_REFERENCE, f"no build receipt for {tool}", pointer)
        raw = records.binaries[tool]
        record = parse_as(_BinaryReceipt, raw, pointer, allow_extra=True)
        if record.version is None and "version" in raw:
            raise ContractError(ErrorCode.INVALID_VALUE, "expected a native version object", pointer + "/version")
        return path.parent / record.path, record
    return None, None


def configure_binary(value=None, *, tool="prologue", receipt_path=None):
    if value:
        return Path(value)
    variable = {"prologue": "PROLOGUE_BINARY", "prologue_local_graphs": "PROLOGUE_LOCAL_GRAPHS_BINARY"}[tool]
    if binary := os.environ.get(variable):
        return Path(binary)
    if path := receipt_path or _receipt(tool)[0]:
        return path
    raise ValueError(f"configure {tool} with an explicit path, {variable} or PROLOGUE_BUILD_RECEIPT")


def _subreaper():
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(36, 1, 0, 0, 0) != 0:  # PR_SET_CHILD_SUBREAPER
        code = ctypes.get_errno()
        raise OSError(code, os.strerror(code))


def _signal_group(process, sig):
    try:
        os.killpg(process.pid, sig)
    except ProcessLookupError:
        return False
    return True


class _GroupProcess(subprocess.Popen):
    """Keep the session leader waitable until group signaling is over."""

    def poll(self):
        if self.returncode is None:
            status = os.waitid(os.P_PID, self.pid, os.WEXITED | os.WNOWAIT | os.WNOHANG)
            if status is not None:
                self.returncode = status.si_status if status.si_code == os.CLD_EXITED else -status.si_status
        return self.returncode

    def _wait(self, timeout: float | None) -> int:
        # Popen's wait and communicate both use this hook, including the interrupt cleanup path.
        if self.poll() is not None:
            return self.returncode
        if timeout is None:
            os.waitid(os.P_PID, self.pid, os.WEXITED | os.WNOWAIT)
            return self.poll()
        deadline = time.monotonic() + timeout
        if hasattr(os, "pidfd_open"):
            try:
                descriptor = os.pidfd_open(self.pid)
            except OSError as error:
                if error.errno not in (errno.EINVAL, errno.ENOSYS, errno.EPERM):
                    raise
            else:
                try:
                    exited = poll()
                    exited.register(descriptor, POLLIN)
                    if exited.poll(max(0, math.ceil((deadline - time.monotonic()) * 1000))):
                        return self.poll()
                    raise subprocess.TimeoutExpired(self.args, timeout)
                finally:
                    os.close(descriptor)
        while self.poll() is None:
            delay = min(0.005, deadline - time.monotonic())
            if delay <= 0:
                raise subprocess.TimeoutExpired(self.args, timeout)
            time.sleep(delay)
        return self.returncode


def _group_children(leader):
    # After leader exit, the subreaper owns any remaining branch of the group.
    for thread in Path("/proc/self/task").iterdir():
        with suppress(FileNotFoundError):
            children = (thread / "children").read_text().split()
            for child in map(int, children):
                if child == leader:
                    continue
                with suppress(ProcessLookupError, ChildProcessError):
                    if os.getpgid(child) == leader and not os.waitpid(child, os.WNOHANG)[0]:
                        return True
    return False


def reap_process_group(process, grace=TERMINATION_GRACE):
    # The unreaped leader pins this PGID even after its last running member exits.
    flags = os.WEXITED | os.WNOWAIT | os.WNOHANG
    kill = True
    try:
        os.waitid(os.P_PID, process.pid, flags)
        _signal_group(process, signal.SIGTERM)
        end = time.monotonic() + grace
        while process.poll() is None or _group_children(process.pid):
            remaining = end - time.monotonic()
            if remaining <= 0:
                break
            time.sleep(min(0.01, remaining))
        else:
            kill = False
    except ChildProcessError:
        kill = False
    finally:
        with suppress(ChildProcessError):
            if kill:
                os.waitid(os.P_PID, process.pid, flags)
                _signal_group(process, signal.SIGKILL)
            process.returncode = os.waitstatus_to_exitcode(os.waitpid(process.pid, 0)[1])
        while True:
            try:
                os.waitpid(-process.pid, 0)
            except ChildProcessError:
                break


def _open_binary(path: Path) -> BinaryIO:
    descriptor = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK)
    stream = os.fdopen(descriptor, "rb")
    mode = os.fstat(descriptor).st_mode
    if not stat.S_ISREG(mode) or not mode & 0o111 or mode & 0o7222:
        stream.close()
        raise ValueError(f"native engine must be a read-only regular executable: {path}")
    return stream


def _identity(stream: BinaryIO) -> tuple[tuple[int, int], str]:
    metadata = os.fstat(stream.fileno())
    stream.seek(0)
    digest = hashlib.file_digest(stream, "sha256")
    return (metadata.st_dev, metadata.st_ino), digest.hexdigest()


class NativeEngineRunner:
    def __init__(self, binary, allowance, *, expected_sha256=None, grace=TERMINATION_GRACE, tool="prologue"):
        receipt_path, record = _receipt(tool)
        self.binary = configure_binary(binary, tool=tool, receipt_path=receipt_path).absolute()
        self.expected_version = (
            json.dumps(to_wire(record.version), sort_keys=True) if record is not None and record.version is not None
            else None
        )
        self.verified_version = None
        self.grace = grace
        self.tool = tool
        if not math.isfinite(allowance) or allowance <= 0 or not math.isfinite(grace) or grace < 0:
            raise ValueError("native execution requires a finite positive allowance and nonnegative grace")
        self.deadline = time.monotonic() + allowance
        with _open_binary(self.binary) as stream:
            self.inode, self.sha256 = _identity(stream)
        expected = [expected_sha256]
        if record:
            expected.append(record.sha256)
        if any(value is not None and self.sha256 != value for value in expected):
            raise ValueError("native engine SHA-256 does not match the build receipt")

    def remaining(self):
        seconds = self.deadline - time.monotonic()
        if seconds <= 0:
            raise TimeoutError("native execution allowance exhausted")
        return seconds

    @contextmanager
    def _slot(self) -> Iterator[Path]:
        try:
            slot = TemporaryDirectory(prefix=".prologue-native-", dir=self.binary.parent)
        except OSError as error:
            if error.errno not in {errno.EACCES, errno.EPERM, errno.EROFS}:
                raise
            slot = TemporaryDirectory(prefix="prologue-native-")
        with slot as directory:
            selected = os.lstat(self.binary)
            if not stat.S_ISREG(selected.st_mode) or (selected.st_dev, selected.st_ino) != self.inode:
                raise ValueError("native engine changed since selection")
            path = Path(directory) / self.tool
            copied = False
            try:
                os.link(self.binary, path, follow_symlinks=False)
            except OSError as error:
                if error.errno not in {errno.EXDEV, errno.EACCES, errno.EPERM}:
                    raise
                copied = True
                with _open_binary(self.binary) as source:
                    if _identity(source) != (self.inode, self.sha256):
                        raise ValueError("native engine changed since selection") from None
                    source.seek(0)
                    with path.open("xb") as staged:
                        shutil.copyfileobj(source, staged)
                        staged.flush()
                        os.fchmod(staged.fileno(), 0o500)
                        os.fsync(staged.fileno())
            with _open_binary(path) as pinned:
                fcntl.flock(pinned.fileno(), fcntl.LOCK_SH | fcntl.LOCK_NB)
                identity, digest = _identity(pinned)
                if digest != self.sha256 or (not copied and identity != self.inode):
                    raise ValueError("native engine changed during pinning")
                yield path

    def _version(self, path: Path) -> dict[str, JsonValue]:
        with _GroupProcess([path, "--version-json"], start_new_session=True, close_fds=True,
                              stdin=subprocess.DEVNULL, stdout=subprocess.PIPE) as probe:
            try:
                output = bytearray()
                while select([probe.stdout], [], [], self.remaining())[0]:
                    part = os.read(probe.stdout.fileno(), VERSION_LIMIT + 1 - len(output))
                    if not part:
                        break
                    output.extend(part)
                    if len(output) > VERSION_LIMIT:
                        raise ValueError("native engine version exceeds byte budget")
                else:
                    raise TimeoutError("native engine version probe timed out")
                if probe.wait(timeout=self.remaining()):
                    raise ValueError("native engine version probe failed")
            finally:
                reap_process_group(probe, self.grace)
        version = decode_json(output, limit=VERSION_LIMIT)
        if type(version) is not dict:
            raise ValueError("unexpected native engine version fingerprint")
        required = parse_as(_NativeVersion, version, allow_extra=True)
        if required.binary != self.tool:
            raise ValueError("unexpected native engine version fingerprint")
        if self.expected_version is not None and json.dumps(version, sort_keys=True) != self.expected_version:
            raise ValueError("native engine version does not match the build receipt")
        return version

    @contextmanager
    def start(self, *arguments, cached=False, **options):
        _subreaper()
        if cached:
            with _open_binary(self.binary) as pinned:
                descriptor = pinned.fileno()
                fcntl.flock(descriptor, fcntl.LOCK_SH | fcntl.LOCK_NB)
                if _identity(pinned) != (self.inode, self.sha256):
                    raise ValueError("native engine changed during pinning")
                path = Path(f"/proc/{os.getpid()}/fd/{descriptor}")
                with self._start(path, arguments, options) as process:
                    yield process
        else:
            with self._slot() as path, self._start(path, arguments, options) as process:
                yield process

    @contextmanager
    def _start(self, path, arguments, options):
        identity = (*self.inode, self.sha256)
        if self.verified_version != identity:
            self._version(path)
            self.verified_version = identity
        self.remaining()
        process = _GroupProcess([path, *map(str, arguments)], start_new_session=True,
                                close_fds=True, **options)
        try:
            yield process
        finally:
            reap_process_group(process, self.grace)

    def run(self, *arguments, **options):
        with self.start(*arguments, **options) as process:
            code = process.wait(timeout=self.remaining())
            if code:
                raise subprocess.CalledProcessError(code, [self.binary, *arguments])

    def run_model(self, operation, output, *inputs, options=()):
        self.run(operation, *inputs, output, *options)
