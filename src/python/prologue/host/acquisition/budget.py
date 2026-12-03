"""Account for the sessions and library additions owned by one exploration."""

import math
import subprocess
import time
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path

from prologue.common.io import read_json, write_json
from prologue.host.acquisition.options import ReplenishmentOptions
from prologue.host.acquisition.recording import LocalSession
from prologue.host.libraries.store import LibraryStore
from prologue.host.runtime.limits import AllowanceExhausted, OperationLimit, Usage
from prologue.host.runtime.workspace import reserve_budget


class AcquisitionBudget:
    def __init__(self, root: Path, store: LibraryStore, arguments: ReplenishmentOptions) -> None:
        seconds = arguments.card_budget_seconds, arguments.postprocessing_budget_seconds
        if (
            any(x is None or not math.isfinite(x) or x < 0 for x in seconds)
            or arguments.attempt_limit is None
            or arguments.attempt_limit < 0
            or arguments.storage_bytes is None
            or arguments.storage_bytes < 0
        ):
            raise ValueError(
                "on-demand acquisition requires nonnegative card, processing, attempt and storage allowances"
            )

        self.cards, self.processing_ns = (int(x * 1e9) for x in seconds)
        self.attempts = arguments.attempt_limit
        self.root, self.store = root, store
        self.account = root / "acquisition/account.json"
        self.limit = OperationLimit(root / "acquisition", arguments.storage_bytes, self.published_bytes)

    def open(self) -> None:
        self.state = read_json(self.account) if self.account.is_file() else {"processing_ns": 0, "published": {}}
        self.state["published"] = {name: size for name, size in self.state["published"].items() if self.published(name)}
        self.deadline = None

    def published(self, name: str) -> bool:
        return (self.store.root / "releases" / name).is_dir()

    def published_bytes(self) -> int:
        return sum(size for name, size in self.state["published"].items() if self.published(name))

    def before_commit(self, candidate: Path, release_id: str) -> None:

        # An unchanged file has another link in a previous release. Charge only the additions owned by this writer.
        size = sum(stat.st_size for p in candidate.rglob("*") if p.is_file() and (stat := p.stat()).st_nlink == 1)
        self.state["published"][release_id] = size
        self.save()
        self.check(additional_bytes=size)

    def usage(self) -> tuple[Usage, int]:
        native, cards = [], 0
        for directory in self.root.glob("acquisition/sessions/*/session"):
            usage, card_ns = LocalSession(directory).charges()
            native.append(usage)
            cards += card_ns
        return Usage.total(native), cards

    def remaining(self, directory: Path) -> tuple[int, int]:
        used, card_ns = self.usage()
        own, own_cards = LocalSession(directory).charges()

        # A resumed child receives its own historical charges plus the unused task allowance.
        return own.attempts + max(0, self.attempts - used.attempts), own_cards + max(0, self.cards - card_ns)

    def check(self, *, additional_bytes: int = 0) -> None:
        self.limit.check(additional_bytes=additional_bytes)
        if self.deadline is not None and time.monotonic_ns() >= self.deadline:
            raise AllowanceExhausted("cumulative postprocessing allowance exhausted")

    def save(self) -> None:
        write_json(self.account, self.state)

    @contextmanager
    def processing(self) -> Iterator[float]:
        remaining = self.processing_ns - self.state["processing_ns"]
        with reserve_budget(self.state, "processing_ns", remaining, self.save) as deadline:
            self.deadline = deadline
            try:
                self.check()
                yield remaining / 1e9
                self.check()
            except (TimeoutError, subprocess.SubprocessError):
                self.check()
                raise
            finally:
                self.state["published"] = {
                    name: size for name, size in self.state["published"].items() if self.published(name)
                }
                self.deadline = None

    def document(self) -> dict:
        native, cards = self.usage()
        return {
            **native.document(),
            "card_ns": cards,
            "postprocessing_ns": self.state["processing_ns"],
            "retained_bytes": self.limit.sample(),
            "published_bytes": self.published_bytes(),
        }
