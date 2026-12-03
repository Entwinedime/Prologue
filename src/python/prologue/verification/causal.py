"""Causal order, trace decoding, and bounded clock realization."""

import json
from collections import Counter, defaultdict
from collections.abc import Callable, Iterable, Iterator, Sequence
from dataclasses import dataclass
from enum import StrEnum
from itertools import chain
from math import inf
from pathlib import Path
from typing import TYPE_CHECKING, Self, TypeAlias, cast

from prologue.common.observation import DeviceCalibration

from .common import JsonObject

if TYPE_CHECKING:
    from .contents import RankedBoundaries


EventId: TypeAlias = int | tuple[int, int]
Placement: TypeAlias = tuple[str, str, int, int, int, int]
Resource: TypeAlias = tuple[str, str, int, bool, int | None]


class Relation(StrEnum):
    ORDER = "order"
    SUBMISSION = "submission"
    DATA = "data"
    SIGNAL = "signal"
    CONTROL = "control"
    STATE = "state"
    COMMUNICATION = "communication"
    OBSERVATION = "observation"


@dataclass(frozen=True, slots=True)
class BoundarySignature:
    names: tuple[str, ...]
    predecessors: dict[str, int]
    work: Counter[tuple[Resource, frozenset[tuple[Placement, int]]]]

    def differences(self, predicted: "BoundarySignature") -> Iterator[tuple[str, JsonObject]]:
        if self.names != predicted.names:
            native, estimate = set(self.names), set(predicted.names)
            yield "boundary_set", {"native_only": sorted(native - estimate),
                                   "predicted_only": sorted(estimate - native)}
            return
        for name, native in self.predecessors.items():
            if native != (estimate := predicted.predecessors[name]):
                yield "boundary_order", {"target": name, "missing_predecessors": (native & ~estimate).bit_count(),
                                         "extra_predecessors": (estimate & ~native).bit_count()}
        if self.work != predicted.work:
            yield "work_placement", {"native_resource_groups": (self.work - predicted.work).total(),
                                     "predicted_resource_groups": (predicted.work - self.work).total()}


class CausalIndex:
    def __init__(self) -> None:
        self.next: dict[EventId, dict[EventId, Relation]] = {}
        self.positions: dict[EventId, int] = {}
        self.successors: list[list[int]] = []

    @classmethod
    def observed(cls, graph: JsonObject) -> Self:
        index = cls()
        index.add_events(range(len(graph["events"])))
        for edge in graph["edges"]:
            index.connect(edge["source"], edge["target"], Relation(edge["kind"]))
        for work in graph["work"]:
            index.connect(work["start"], work["finish"], Relation.ORDER)
        index.prepare()
        return index

    @classmethod
    def joined(cls, graphs: dict[int, "CausalIndex"],
               dependencies: Iterable[tuple[EventId, EventId, Relation]],
               extra_events: Iterable[EventId] = ()) -> Self:
        index = cls()
        index.next = {(rank, cast(int, event)): {(rank, cast(int, dest)): kind for dest, kind in targets.items()}
                      for rank, graph in graphs.items() for event, targets in graph.next.items()}
        index.add_events(extra_events)
        for source, target, relation in dependencies:
            index.connect(source, target, relation)
        index.prepare()
        return index

    def add_events(self, events: Iterable[EventId]) -> None:
        self.next.update((event, {}) for event in events)

    def connect(self, source: EventId, target: EventId, relation: Relation) -> None:
        self.next[source].setdefault(target, relation)

    def prepare(self) -> None:
        pending = Counter(chain.from_iterable(self.next.values()))
        ordered = [event for event in self.next if not pending[event]]
        for event in ordered:
            for target in self.next[event]:
                pending[target] -= 1
                if not pending[target]:
                    ordered.append(target)
        if len(ordered) != len(self.next):
            raise ValueError("dependency graph contains a cycle")
        self.positions = {event: index for index, event in enumerate(ordered)}
        self.successors = [[self.positions[target] for target in self.next[event]] for event in ordered]

    def reaches(self, source: EventId, target: EventId) -> bool:
        return source == target or target in self.next[source] or target in self.parents(source, target)

    def parents(self, source: EventId, target: EventId) -> dict[EventId, EventId | None]:
        parents: dict[EventId, EventId | None] = {source: None}
        finish = self.positions[target]
        pending = [source]
        for event in pending:
            if self.positions[event] >= finish:
                break
            for successor in self.next[event]:
                if self.positions[successor] <= finish and successor not in parents:
                    parents[successor] = event
                    pending.append(successor)
        return parents

    def witness(self, source: EventId, target: EventId) -> JsonObject:
        parents = self.parents(source, target)
        path = []
        while (previous := parents[target]) is not None:
            path.append({"source": previous, "target": target, "relations": [self.next[previous][target]]})
            target = previous
        path.reverse()
        return {"edges": len(path), "first_edges": path[:3], "last_edges": path[-3:]}

    def propagate(self, anchors: Iterable[int], begin: int, end: int, *, reverse: bool = False) -> list[int]:
        bits = [0] * (end - begin)
        for index, position in enumerate(anchors):
            bits[position - begin] |= 1 << index
        positions = range(begin, end)
        for source in reversed(positions) if reverse else positions:
            mask = bits[source - begin]
            for target in self.successors[source]:
                if target < end:
                    if reverse:
                        bits[source - begin] |= bits[target - begin]
                    else:
                        bits[target - begin] |= mask
        return bits

    def signature(self, action: "RankedBoundaries") -> BoundarySignature:
        names = tuple(sorted(action.events))
        anchors = [self.positions[action.events[name]] for name in names]
        work = [(key, self.positions[start], self.positions[finish]) for key, start, finish in action.work]
        positions = anchors + [event for _, start, finish in work for event in (start, finish)]
        begin, end = min(positions), max(positions) + 1

        # Paths may leave the scope tree, so search the entire enclosing topological interval.
        before = self.propagate(anchors, begin, end)
        after = self.propagate(anchors, begin, end, reverse=True)
        boundaries = {name: before[position - begin] for name, position in zip(names, anchors, strict=True)}
        placement: dict[int, Counter[Placement]] = defaultdict(Counter)
        for (scope, kind, resource), start, finish in work:
            placement[resource][(scope, kind, before[start - begin], before[finish - begin],
                                 after[start - begin], after[finish - begin])] += 1
        groups = Counter((action.resources[lane], frozenset(items.items())) for lane, items in placement.items())
        return BoundarySignature(names, boundaries, groups)

    def projected(self, anchors: Sequence[EventId]) -> "CausalIndex":
        return GraphProjection(self, anchors).run()


class GraphProjection:
    def __init__(self, graph: CausalIndex, anchors: Sequence[EventId]) -> None:
        self.graph = graph
        self.anchors = {event: index for index, event in enumerate(anchors)}

    def run(self) -> CausalIndex:
        result = CausalIndex()
        result.add_events(range(len(self.anchors)))
        pending: dict[int, tuple[set[int], set[int]]] = {}
        live: Counter[int] = Counter()

        def release(labels: set[int]) -> None:
            for label in labels:
                live[label] -= 1
                if not live[label]:
                    del live[label]

        for event, position in self.graph.positions.items():
            previous, closure = pending.pop(position, (set(), set()))
            maximal = previous
            if (anchor := self.anchors.get(event)) is not None:
                for source in sorted(previous):
                    result.connect(source, anchor, Relation.ORDER)
                maximal = {anchor}
                live.update(maximal)
                closure.add(anchor)

            # Keep each incoming anchor live until the successor frontiers have acquired it.
            if maximal:
                for target in self.graph.successors[position]:
                    other, known = pending.get(target, (set(), set()))
                    current, known = closure & live.keys(), known & live.keys()
                    merged = (maximal - known) | (other - current) | (maximal & other)
                    live.update(merged)
                    release(other)
                    pending[target] = merged, current | known
            release(previous)
            if anchor is not None:
                release(maximal)
        result.prepare()
        return result


@dataclass(frozen=True, slots=True)
class ClockRealizationSummary:
    events: int
    measured: int
    logical_boundaries: int
    nudged: int
    max_nudge_ns: int


class TimingUnavailable(ValueError):
    """Native evidence cannot bound a measured execution condition."""


def realize_clocks(clocks: dict[int, DeviceCalibration], graphs: dict[int, JsonObject], joint_graph: CausalIndex,
                   cpu_times: dict[tuple[int, int], int] | None = None
                   ) -> tuple[dict[tuple[int, int], int], ClockRealizationSummary]:
    nominal, lower, upper = [], [], []
    fixed = cpu_times or {}
    for rank, event in cast(Iterable[tuple[int, int]], joint_graph.positions):
        graph = graphs[rank]
        stamp = fixed[rank, event] if event < 0 else graph["evidence"]["events"][event]["time_ns"]
        device = event >= 0 and graph["resources"][graph["events"][event]["resource"]]["kind"] == "stream"
        lo, hi = (0, inf) if stamp is None else clocks[rank].bounds(stamp) if device else (stamp, stamp)
        nominal.append(stamp)
        lower.append(lo)
        upper.append(hi)

    for source in reversed(range(len(upper))):
        for target in joint_graph.successors[source]:
            upper[source] = min(upper[source], upper[target])

    assigned, nudged, max_nudge = {}, 0, 0
    for address, source in joint_graph.positions.items():
        bound = lower[source]
        if bound > upper[source]:
            raise TimingUnavailable(f"causal time at {address} exceeds its calibration bounds")
        if (stamp := nominal[source]) is not None:
            bound = int(min(max(stamp, bound), upper[source]))
            assigned[cast(tuple[int, int], address)] = bound
            nudged += bound != stamp
            max_nudge = max(max_nudge, abs(bound - stamp))

        for target in joint_graph.successors[source]:
            lower[target] = max(lower[target], bound)

    events, measured = len(nominal), len(assigned)
    return assigned, ClockRealizationSummary(events, measured, events - measured, nudged, max_nudge)


class ContextValues:
    snapshots = {"context", "entry_context", "exit_context", "observation_context"}

    def __init__(self) -> None:
        self.values: list[object] = []
        self.indices: dict[str, int] = {}

    @classmethod
    def transform(cls, frame: JsonObject, convert: Callable[..., object]) -> JsonObject:
        mapped = frame.copy()
        for name in cls.snapshots & frame.keys():
            if fields := frame[name]:
                mapped[name] = {key: convert(field) for key, field in fields.items()}
        if "callers" in frame:
            mapped["callers"] = [cls.transform(caller, convert) for caller in frame["callers"]]
        for name in ("work", "continuation"):
            if nested := frame.get(name):
                mapped[name] = cls.transform(nested, convert)
        return mapped

    def intern(self, value: object) -> int:
        key = json.dumps(value, sort_keys=True, separators=(",", ":"), allow_nan=False)
        if key not in self.indices:
            self.indices[key] = len(self.values)
            self.values.append(value)
        return self.indices[key]

    def encode(self, frame: JsonObject) -> JsonObject:
        return self.transform(frame, self.intern)

    def decode(self, frame: JsonObject) -> JsonObject:
        return self.transform(frame, self.values.__getitem__)


class TraceReader:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.complete, self.terminal_records = False, 0

    def __iter__(self) -> Iterator[JsonObject]:
        contexts = ContextValues()
        with self.path.open("rb") as stream:
            for line in stream:
                if not line.endswith(b"\n"):
                    self.complete = False
                    return
                row = json.loads(line)
                self.complete = row["kind"] == "end"
                self.terminal_records += self.complete
                match row["kind"]:
                    case "context_value":
                        contexts.values.append(row["value"])
                        continue
                    case "graph":
                        for scope in row["graph"]["scopes"]:
                            scope["work"] = contexts.decode(scope["work"])
                    case "input_read":
                        row["identity"] = contexts.decode(row["identity"])
                yield row
