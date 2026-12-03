"""Coordinate durable host task inputs, single writers and cumulative time reservations."""

import fcntl
import time
from collections.abc import Callable, Iterator
from contextlib import contextmanager
from hashlib import sha256
from pathlib import Path

from prologue.common.io import read_json, write_json
from prologue.host.runtime.limits import AllowanceExhausted


@contextmanager
def file_lock(path: Path, *, blocking: bool = False) -> Iterator[None]:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("a", encoding="utf-8") as handle:
        flags = fcntl.LOCK_EX if blocking else fcntl.LOCK_EX | fcntl.LOCK_NB
        fcntl.flock(handle, flags)
        yield


def file_digest(path: Path) -> str:
    checksum = sha256()
    with path.open("rb") as stream:
        while block := stream.read(1 << 20):
            checksum.update(block)
    return checksum.hexdigest()


def claim_workspace(root: Path, marker: str, document: dict, *, identity_key: str | None = None) -> dict:
    """Claim the workspace under its lock with a single atomic identity marker."""
    path = root / marker
    for interrupted in path.parent.glob(f".{path.name}.*.tmp"):
        interrupted.unlink()
    if path.is_file():
        current = read_json(path)
        if (current if identity_key is None else current[identity_key]) != (
            document if identity_key is None else document[identity_key]
        ):
            raise ValueError(f"workspace inputs changed: {root}")
        return current

    for entry in root.iterdir():
        if entry.name == ".lock":
            continue
        # The marker's parent may exist after an interrupted atomic write.
        if entry == path.parent and not any(entry.iterdir()):
            continue
        raise ValueError(f"new task requires an empty directory: {root}")

    write_json(path, document, replace=False)
    return document


@contextmanager
def reserve_budget(
    state: dict,
    field: str,
    remaining_ns: int,
    save: Callable[[], None],
    *,
    elapsed_field: str | None = None,
    settled: Callable[[], bool] | None = None,
) -> Iterator[int]:
    if remaining_ns <= 0:
        raise AllowanceExhausted("cumulative time allowance exhausted")
    previous = state[field]
    state[field] = previous + remaining_ns
    save()

    # An interrupted coordinator leaves the entire reservation charged.
    start = time.monotonic_ns()
    try:
        yield start + remaining_ns
    finally:
        if settled is None or settled():
            elapsed = time.monotonic_ns() - start
            state[field] = previous + elapsed
            if elapsed_field is not None:
                state[elapsed_field] = elapsed
            save()
