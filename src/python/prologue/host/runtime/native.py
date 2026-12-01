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
from contextlib import contextmanager, suppress
from pathlib import Path
from select import select
from tempfile import TemporaryDirectory

from prologue.common.io import decode_json, read_json

TERMINATION_GRACE = 5.0
VERSION_LIMIT = 16 * 1024


def _receipt(tool):
    if manifest := os.environ.get("PROLOGUE_BUILD_RECEIPT"):
        path = Path(manifest).absolute()
        record = read_json(path)["binaries"][tool]
        return path.parent / record["path"], record
    return None, {}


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

    def _wait(self, timeout):
        # Popen's wait and communicate both use this hook, including the interrupt cleanup path.
        deadline = None if timeout is None else time.monotonic() + timeout
        while self.poll() is None:
            delay = 0.005 if deadline is None else min(0.005, deadline - time.monotonic())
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


def _open_binary(path):
    descriptor = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_CLOEXEC | os.O_NONBLOCK)
    stream = os.fdopen(descriptor, "rb")
    mode = os.fstat(descriptor).st_mode
    if not stat.S_ISREG(mode) or not mode & 0o111 or mode & 0o7222:
        stream.close()
        raise ValueError(f"native engine must be a read-only regular executable: {path}")
    return stream


def _identity(stream):
    metadata = os.fstat(stream.fileno())
    stream.seek(0)
    digest = hashlib.file_digest(stream, "sha256") if hasattr(hashlib, "file_digest") else _digest(stream)
    return (metadata.st_dev, metadata.st_ino), digest.hexdigest()


def _digest(stream):
    digest = hashlib.sha256()
    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(chunk)
    return digest


class NativeEngineRunner:
    def __init__(self, binary, allowance, *, expected_sha256=None, grace=TERMINATION_GRACE, tool="prologue"):
        receipt_path, record = _receipt(tool)
        self.binary = configure_binary(binary, tool=tool, receipt_path=receipt_path).absolute()
        self.expected_version = json.dumps(record["version"], sort_keys=True) if "version" in record else None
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
            expected.append(record["sha256"])
        if any(value is not None and self.sha256 != value for value in expected):
            raise ValueError("native engine SHA-256 does not match the build receipt")

    def remaining(self):
        seconds = self.deadline - time.monotonic()
        if seconds <= 0:
            raise TimeoutError("native execution allowance exhausted")
        return seconds

    @contextmanager
    def _slot(self):
        try:
            slot = TemporaryDirectory(prefix=".prologue-native-", dir=self.binary.parent)
        except OSError as error:
            if error.errno not in {errno.EACCES, errno.EPERM, errno.EROFS}:
                raise
            slot = TemporaryDirectory(prefix="prologue-native-")
        with slot as directory, _open_binary(self.binary) as source:
            if _identity(source) != (self.inode, self.sha256):
                raise ValueError("native engine changed since selection")
            path = Path(directory) / self.tool
            copied = False
            try:
                os.link(self.binary, path, follow_symlinks=False)
            except OSError as error:
                if error.errno not in {errno.EXDEV, errno.EACCES, errno.EPERM}:
                    raise
                copied = True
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

    def _version(self, path):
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
        if (not isinstance(version, dict) or version.get("binary") != self.tool
                or type(version.get("abi_revision")) is not int or version["abi_revision"] != 1
                or type(version.get("contract_revision")) is not int or version["contract_revision"] != 2
                or not isinstance(version.get("build"), str) or not version["build"]):
            raise ValueError("unexpected native engine version fingerprint")
        if self.expected_version is not None and json.dumps(version, sort_keys=True) != self.expected_version:
            raise ValueError("native engine version does not match the build receipt")
        return version

    @contextmanager
    def start(self, *arguments, **options):
        _subreaper()
        with self._slot() as path:
            identity = (*self.inode, self.sha256)
            if self.verified_version != identity:
                self._version(path)
                self.verified_version = identity
            self.remaining()
            process = _GroupProcess([path, *map(str, arguments)], start_new_session=True, close_fds=True, **options)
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
