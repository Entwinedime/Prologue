"""Publish complete immutable releases under one store lock."""

import os
from collections.abc import Callable
from pathlib import Path
from shutil import copytree, ignore_patterns, rmtree
from typing import Protocol
from uuid import uuid4

from prologue.common.io import read_json, write_json
from prologue.host.libraries.release import LibraryRelease
from prologue.host.performance.fitting import FittedCosts
from prologue.host.runtime.workspace import file_lock


class LibraryIncrement(Protocol):
    def applied(self, receipts: dict) -> bool: ...
    def apply(self, candidate: Path, receipts: dict) -> None: ...


class LibraryStore:
    def __init__(self, root: Path) -> None:
        self.root = root.resolve()

    def open(self) -> LibraryRelease:
        return LibraryRelease(self.root)

    def publish(
        self,
        increment: LibraryIncrement,
        before_commit: Callable[[Path, str], None] | None = None,
        *,
        expected: LibraryRelease | None = None,
    ) -> LibraryRelease:
        if (self.root / "release.json").exists():
            raise ValueError("a fixed release is immutable; publish increments to a library store")
        with file_lock(self.root / ".library.lock", blocking=True):
            releases = self.root / "releases"
            for stale in releases.glob(".staging-*"):
                rmtree(stale)

            before = self.open()
            if expected is not None and before.identity != expected.identity:
                return before
            receipts = read_json(before.directory / "evidence.json") if before.identity else {}
            if increment.applied(receipts):
                return before

            identity = uuid4().hex
            staged, final = releases / f".staging-{identity}", releases / identity
            pointer = {"release": f"releases/{identity}"}
            try:
                if before.identity:
                    copytree(before.directory, staged, copy_function=os.link, ignore=ignore_patterns("release.json"))
                else:
                    write_json(staged / "templates/index.json", {"bindings": [], "observations": {}})
                    FittedCosts.publish(staged / "performance", None)

                increment.apply(staged, receipts)
                write_json(staged / "evidence.json", receipts)
                write_json(
                    staged / "release.json",
                    {
                        "id": identity,
                        "templates": "templates/index.json",
                        "costs": "performance/costs.json",
                    },
                )

                if before_commit is not None:
                    before_commit(staged, identity)
                staged.rename(final)
                write_json(self.root / "current.json", pointer)
            finally:
                if staged.exists():
                    rmtree(staged)

            return self.open()
