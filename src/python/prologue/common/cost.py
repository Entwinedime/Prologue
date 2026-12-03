"""Identify normalized work and associate measured services with its intervals."""

import json
from collections.abc import Iterable, Iterator, Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Self


def _identity_value(value: Any) -> Any:
    match value:
        case dict():
            return {key: _identity_value(item) for key, item in value.items()}
        case list() | tuple():
            return [_identity_value(item) for item in value]
        case float() if value.is_integer():
            return int(value)
        case _:
            return value


def cost_identity(value: Any) -> str:
    return json.dumps(_identity_value(value), sort_keys=True, separators=(",", ":"), allow_nan=False)


def cost_features(axes: dict[str, Any], *, phase: str = "", transport: Any = None) -> dict[str, Any]:
    result = {"phase": phase, "axes": axes}
    if transport is not None:
        result["transport"] = transport
    return result


@dataclass(frozen=True, slots=True)
class RendezvousService:
    lower_ns: int
    upper_ns: int

    @classmethod
    def after_peers(cls, spans: Iterable[tuple[int, int]]) -> Self | None:
        # Starting at the last ready endpoint gives the shortest of the measured finish-minus-ready spans.
        lower = min(first for first, _ in spans)
        upper = min(last for _, last in spans)
        if lower > 0 or lower == upper == 0:
            return cls(lower, upper)
        return None

    @property
    def duration_ns(self) -> int:
        return (self.lower_ns + self.upper_ns) // 2


class WorkCatalog:
    def __init__(self, graph_path: Path, identities_path: Path) -> None:
        self.graph = json.loads(graph_path.read_text(encoding="utf-8"))
        identities = json.loads(identities_path.read_text(encoding="utf-8"))
        self.domain, self.definitions = identities["domain"], identities["definitions"]
        self.features = identities["features"]
        self.window = self.graph["evidence"]["window_ns"]

        self.positions = {
            (start, finish): (definition, interval, point)
            for start, finish, definition, interval, point in identities["intervals"]
        }

    def __iter__(self) -> Iterator[tuple[dict, int, int, dict]]:
        for piece in self.graph["work"]:
            definition, interval, point = self.positions[piece["start"], piece["finish"]]
            yield piece, definition, interval, self.features[point]


class ServiceSamples:
    def __init__(self, domain: dict, definitions: Iterable[dict] = ()) -> None:
        self.domain = domain
        self.definitions = list(definitions)
        self.rows = {}
        self.external = {}

    def add(
        self, definition: int, interval: int, features: dict, duration_ns: int | RendezvousService,
        copy: tuple[int, str | int] | None = None, collective: Sequence[int] | None = None,
        *, direct_native_call: bool = False,
    ) -> None:
        key = definition, interval, cost_identity([features, copy, collective]), direct_native_call
        row = self.rows.setdefault(key, {
            "definition": definition, "interval": interval, "features": features, "observations_ns": [],
        })

        if direct_native_call:
            row["direct_native_call"] = True
        if copy is not None:
            row["copy"] = {"bytes": copy[0], "direction": copy[1]}
        if collective is not None:
            payload = row.setdefault("collective", {"dtype": collective[0], "algorithm": collective[1],
                                                      "elements": collective[2], "max_clock_radius_ns": 0})
            radius = duration_ns.upper_ns - duration_ns.duration_ns
            payload["max_clock_radius_ns"] = max(payload["max_clock_radius_ns"], radius)
            duration_ns = duration_ns.duration_ns

        row["observations_ns"].append(duration_ns)

    def add_external(
        self, identity: dict, kind: str, features: dict, duration_ns: int | RendezvousService,
        *, collective: Sequence[int] | None = None,
    ) -> None:
        key = cost_identity(identity)
        if key not in self.external:
            self.external[key] = len(self.definitions)
            self.definitions.append({"external": identity, "work": [{"kind": kind}]})
        self.add(self.external[key], 0, features, duration_ns, collective=collective)

    @staticmethod
    def state_transfer(definition: dict, interval: int) -> bool:
        work = definition["work"][interval]
        if work["kind"] != "transfer" or "resource" not in work:
            return False
        resource = definition["resources"][work["resource"]]
        if resource["kind"] != "service":
            return False

        # The service owns both state accesses on the same measured interval.
        return {row["access"] for row in definition["kv_accesses"] + definition["slot_accesses"]
                if (row["start"], row["finish"]) == (work["start"], work["finish"])} == {"read", "write"}

    def document(self, unmeasured: dict[str, int]) -> dict:
        return {
            "domain": self.domain, "definitions": self.definitions,
            "samples": list(self.rows.values()), "unmeasured": dict(unmeasured),
        }
