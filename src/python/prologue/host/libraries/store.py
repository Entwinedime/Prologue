"""Publish both libraries together while readers keep their selected release."""

import os
from collections.abc import Callable
from contextlib import ExitStack
from dataclasses import dataclass
from pathlib import Path
from shutil import copytree, ignore_patterns, rmtree
from types import TracebackType
from typing import TYPE_CHECKING
from uuid import uuid4

from prologue.common.io import fsync_directory, fsync_tree, read_json, write_json
from prologue.common.schema import parse_as
from prologue.host.libraries.release import LibraryRelease, ReleasePointer, asset_path
from prologue.host.runtime.workspace import file_lock

if TYPE_CHECKING:
    from prologue.host.libraries.increment import LocalLibraryIncrement


@dataclass(frozen=True, slots=True, kw_only=True)
class _PendingRelease(ReleasePointer):
    base: str | None


class LibraryStore:
    """Publish immutable releases under the store lock and advance the current pointer only after the assets are
    complete.
    """

    def __init__(self, root: Path) -> None:
        self.root = root.resolve()

    def recover(self) -> None:
        journal = self.root / ".pending.json"
        if journal.is_file():
            pending = parse_as(_PendingRelease, read_json(journal))
            relative = Path(pending.release)
            if (
                relative.parent != Path("releases")
                or len(relative.name) != 32
                or not all(c in "0123456789abcdef" for c in relative.name)
            ):
                raise ValueError("invalid pending library release")

            candidate = asset_path(self.root, relative)
            if candidate != self.root / relative:
                raise ValueError("pending library release must have its own directory")
            release = LibraryRelease(self.root)
            if release.directory != candidate and release.identity != pending.base:
                raise ValueError("pending update does not descend from the selected release")
            if candidate == release.directory:
                # A previous current.json swap may still need its root durability barrier.
                fsync_directory(self.root)
            elif candidate.exists():
                rmtree(candidate)
                fsync_directory(candidate.parent)

            journal.unlink()
            fsync_directory(self.root)

    def _recover_after_publish(self, _exc_type: type[BaseException] | None, primary: BaseException | None,
                               _traceback: TracebackType | None) -> bool:
        try:
            self.recover()
        except BaseException as recovery:
            if primary is None:
                raise
            raise BaseExceptionGroup("library publication and recovery failed", [primary, recovery]) from None
        return False

    def open(self) -> LibraryRelease:
        if (self.root / ".pending.json").is_file():
            with file_lock(self.root / ".library.lock", blocking=True):
                self.recover()
        return LibraryRelease(self.root)

    def publish(self, increment: "LocalLibraryIncrement", before_commit: Callable[[Path], None] | None = None, *,
                expected: LibraryRelease | None = None) -> LibraryRelease:
        missing = [path for path in (self.root, *self.root.parents) if not path.exists()]
        self.root.mkdir(parents=True, exist_ok=True)
        for path in missing:
            fsync_directory(path.parent)
        if (self.root / "release.json").exists():
            raise ValueError("a fixed release is immutable; publish increments to a library store")

        with file_lock(self.root / ".library.lock", blocking=True):
            self.recover()
            before = LibraryRelease(self.root)

            # A concurrent release may already cover the demand. The predictor rechecks it before another
            # purchase or merge.
            if expected is not None and before.identity != expected.identity:
                return before
            receipts = read_json(before.directory / "evidence.json") if before.identity else {}
            if increment.applied(receipts):
                return before

            # Only the writer follows the journal. A reader pins the pair selected by current.json once.
            identity = uuid4().hex
            pointer = {"release": f"releases/{identity}"}
            journal = self.root / ".pending.json"
            candidate = self.root / pointer["release"]

            with ExitStack() as recovery:
                recovery.push(self._recover_after_publish)
                write_json(journal, pointer | {"base": before.identity}, replace=False)
                if before.identity:
                    copytree(before.directory, candidate, copy_function=os.link, ignore=ignore_patterns("release.json"))
                else:
                    from prologue.host.performance.fitting import FittedCosts

                    write_json(candidate / "templates/index.json", {"bindings": [], "observations": {}})
                    FittedCosts.publish(candidate / "performance", None)

                # All changes replace files atomically. Unmodified bodies and samples share their old inodes.
                increment.apply(candidate, receipts)
                write_json(candidate / "evidence.json", receipts)
                write_json(candidate / "release.json", {
                    "id": identity, "templates": "templates/index.json", "costs": "performance/costs.json",
                })

                if before_commit:
                    before_commit(candidate)
                fsync_tree(candidate)
                write_json(self.root / "current.json", pointer)
                recovery.pop_all()

            journal.unlink()
            fsync_directory(self.root)
            return LibraryRelease(self.root)
