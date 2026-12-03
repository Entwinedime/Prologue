"""Read an immutable native task together with the conditions that produced its evidence."""

from collections.abc import Iterator
from dataclasses import dataclass
from pathlib import Path
from typing import Self

from prologue.common.io import read_json
from prologue.host.acquisition.capture import NativeAttempt
from prologue.host.libraries.release import asset_path
from prologue.host.runtime.limits import Usage


class PublishedCapture:
    """Read the successful attempt and verify that its immutable inputs own the publication."""

    @classmethod
    def from_source(cls, source: Path) -> Self:
        source = source.resolve(strict=True)
        recording = cls(source.parents[2])
        if recording.source != source:
            raise ValueError(f"native source is not the published attempt: {source}")
        return recording

    def __init__(self, directory: Path, job: dict | None = None, *, conditions: dict | None = None) -> None:
        self.directory = directory.resolve(strict=True)
        state = read_json(self.directory / "execution.json")
        self.inputs = state["inputs"]

        expected = {**(conditions or {}), **({"job": job} if job is not None else {})}
        if any(self.inputs.get(key) != value for key, value in expected.items()):
            raise ValueError(f"published capture differs from the requested recording conditions: {self.directory}")

        attempts = state["attempts"]
        if not attempts or attempts[-1]["status"] != "exited" or attempts[-1]["exit_code"] != 0:
            raise ValueError(f"published capture has no successful terminal attempt: {self.directory}")

        # The native launcher gives each attempt a unique container name that survives copying or moving its artifacts.
        self.attempt_id = attempts[-1]["container"]
        publication = read_json(self.directory / "result.json")
        self.source = asset_path(self.directory, publication["source"])
        self.manifest = read_json(self.source / "capture.json")


class SessionCapture(PublishedCapture):
    """Bind a qualified session receipt to the native attempt that supplied its assets."""

    def __init__(self, session: Path, receipt: dict | None = None) -> None:
        self.session = session.resolve(strict=True)
        receipt = read_json(self.session / "result.json") if receipt is None else receipt
        super().__init__(asset_path(self.session, receipt.get("recording", "native")))

        if receipt["status"] not in {"qualified", "incomplete"}:
            raise ValueError(f"session has no qualified native evidence: {self.session}")
        self.receipt = receipt


@dataclass(frozen=True, slots=True)
class LocalSession:
    """Locate native attempts and account for failed or superseded candidates as well as the winner."""

    directory: Path

    def native(self, name: str, primary: bool) -> Path:
        parent = self.directory if primary else self.directory / "fallback" / name
        return parent / "native"

    def executions(self) -> Iterator[Path]:
        primary = self.directory / "native/execution.json"
        if primary.is_file():
            yield primary
        yield from sorted(self.directory.glob("fallback/*/native/execution.json"))

    def charges(self, *, excluding: Path | None = None) -> tuple[Usage, int]:
        charges, card_ns = [], 0
        for path in self.executions():
            if path.parent == excluding:
                continue
            execution = read_json(path)
            usage = NativeAttempt.charges(execution["attempts"])
            charges.append(usage)
            card_ns += len(execution["inputs"]["physical_devices"]) * usage.native_ns
        return Usage.total(charges), card_ns
