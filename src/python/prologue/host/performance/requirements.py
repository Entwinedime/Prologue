"""Collect the same work coordinates from projected graphs and prediction gaps."""

import json
from collections import ChainMap, Counter, defaultdict
from collections.abc import Callable, Collection, Iterable, Iterator, Mapping, Sequence
from contextlib import AbstractContextManager, nullcontext
from dataclasses import dataclass, replace
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Protocol, TypeAlias, TypeVar

from prologue.common.cost import WorkCatalog, cost_features, cost_identity
from prologue.common.io import read_json, write_json

from .catalog import ModelForm, PerformanceCatalog, ShareTier, Wire, load_catalog
from .fitting import FittedCosts, normalize_features, residual_kind


class ModelRunner(Protocol):
    def run_model(self, operation: str, output: Path, *inputs: Path, options: Sequence[str] = ()) -> None: ...


Accounting = Callable[[], AbstractContextManager[object]]


@dataclass(frozen=True, slots=True)
class PointEstimate:
    status: str
    service_ns: int | None


def require_work_interval(query: Wire) -> None:
    work, interval = query["definition"]["work"], query["interval"]
    if not 0 <= interval < len(work) or work[interval]["kind"] != query["work"]:
        raise ValueError("work query must identify a declared interval of the requested kind")


@dataclass(frozen=True, slots=True)
class WorkPoint:
    domain: str
    definition: str
    interval: int
    phase: str
    axes: tuple[tuple[str, float], ...]
    transport: str | None = None
    steps: str | None = None

    @classmethod
    def at(cls, domain: str, definition: str, interval: int, features: Wire) -> "WorkPoint":
        features = normalize_features(features)
        transport = cost_identity(features["transport"]) if "transport" in features else None
        steps = cost_identity(features["steps"]) if "steps" in features else None
        return cls(
            domain, definition, interval, features["phase"], tuple(sorted(features["axes"].items())), transport, steps
        )

    def features(self) -> Wire:
        transport = json.loads(self.transport) if self.transport is not None else None
        result = cost_features(dict(self.axes), phase=self.phase, transport=transport)
        if self.steps is not None:
            result["steps"] = json.loads(self.steps)
        return result


@dataclass(frozen=True, slots=True)
class PrimitiveGap:
    tier: ShareTier
    primitive: str
    partition: Wire
    features: Wire
    query: Wire
    hits: int
    targets: tuple[str, ...]


@dataclass(frozen=True, slots=True)
class ResidualGap:
    primitive: str
    query: Wire
    hits: int
    targets: tuple[str, ...]


@dataclass(frozen=True, slots=True)
class UnplannedGap:
    primitive: str
    reason: str
    query: Wire
    hits: int
    targets: tuple[str, ...]


@dataclass(frozen=True, slots=True)
class TieredGapPlan:
    primitives: tuple[PrimitiveGap, ...]
    residuals: tuple[ResidualGap, ...]
    unplanned: tuple[UnplannedGap, ...]


def unpack_gap_report(document: Wire) -> list[tuple[Wire, int]]:
    if not {"gaps", "domains", "definitions"} <= document.keys():
        return [(document, 1)]

    result = []
    for row in document["gaps"]:
        query = {k: v for k, v in row.items() if k not in {"domain_index", "definition_index", "count"}}
        query["domain"] = document["domains"][row["domain_index"]]
        query["definition"] = document["definitions"][row["definition_index"]]
        result.append((query, row["count"]))
    return result


def iter_gap_records(document: Wire) -> list[Wire]:
    return [query for query, _ in unpack_gap_report(document)]


def plan_tiered_gaps(reports: Mapping[str, Wire], catalog: PerformanceCatalog) -> TieredGapPlan:
    primitives: dict[tuple, PrimitiveGap] = {}
    residuals: dict[WorkPoint, ResidualGap] = {}
    unplanned: dict[str, UnplannedGap] = {}

    for target, report in sorted(reports.items()):
        if report.get("status") == "complete":
            continue
        for query, hits in unpack_gap_report(report):
            failure = query.get("failure", {})
            reason = failure.get("reason")
            value = query["features"]
            primitive = failure.get("primitive") or residual_kind(query["definition"], query["interval"])

            if reason in {"duration_overflow", "missing_axis"}:
                key = cost_identity(query)
                previous = unplanned.get(key)
                row = UnplannedGap(primitive, reason, query, hits, (target,))
                unplanned[key] = _add_hits(previous, row)
            elif primitive in {"host_interval", "config_residual"}:
                point = WorkPoint.at(
                    cost_identity(query["domain"]), cost_identity(query["definition"]), query["interval"], value
                )
                residuals[point] = _add_hits(residuals.get(point), ResidualGap(primitive, query, hits, (target,)))
            else:
                tier = catalog.primitives[primitive].tier
                partition, features = failure["partition"], value["steps"][failure.get("step", 0)]["features"]
                members = (
                    tuple(value.get("transport", {}).get("members", ())) if tier == ShareTier.TOPOLOGY_LINK else ()
                )
                key = list(ShareTier).index(tier), primitive, cost_identity(partition), cost_identity(features), members
                row = PrimitiveGap(tier, primitive, partition, features, query, hits, (target,))
                primitives[key] = _add_hits(primitives.get(key), row)

    return TieredGapPlan(
        tuple(primitives[key] for key in sorted(primitives)), tuple(residuals.values()), tuple(unplanned.values())
    )


FrontierSlot: TypeAlias = tuple[tuple[int, str], str, str]


def select_residual_frontier(
    residuals: Mapping[str, Wire],
    excluded: Collection[str] = (),
) -> tuple[dict[str, Wire], tuple[str, ...]]:
    """Select unseen residual partitions and multi-axis support-box extrema, deferring interior points."""
    active = {key: query for key, query in residuals.items() if key not in excluded}
    slots: dict[FrontierSlot, tuple[float, dict[str, str]]] = {}
    selected: set[str] = set()

    for query_key, query in active.items():
        failure = query.get("failure", {})
        bounds = query.get("sample_bounds") or {}
        if query.get("status") != "outside_sample_ranges" or "model_ref" not in failure or not bounds:
            selected.add(query_key)
            continue

        axes = query["features"]["axes"]
        violated = [
            (axis, "low" if axes[axis] < lo else "high", axes[axis])
            for axis, (lo, hi) in bounds.items()
            if axis in axes and (axes[axis] < lo or axes[axis] > hi)
        ]
        if not violated:
            selected.add(query_key)
            continue

        # Include cost_identity(bounds) to distinguish PiecewiseAffineModel segment support boxes.
        group = (failure["model_ref"], cost_identity(bounds))
        invocation = cost_identity(query["invocation"]) if "invocation" in query else query_key
        for axis, side, value in violated:
            slot = (group, axis, side)
            current = slots.get(slot)
            if current is None or (side == "low" and value < current[0]) or (side == "high" and value > current[0]):
                slots[slot] = (value, {invocation: query_key})
            elif value == current[0]:
                previous = current[1].get(invocation)
                if previous is None or query_key < previous:
                    current[1][invocation] = query_key

    uncovered = set(slots)
    while uncovered:
        by_invocation: dict[str, list[FrontierSlot]] = defaultdict(list)
        for slot in uncovered:
            for invocation in slots[slot][1]:
                by_invocation[invocation].append(slot)

        winner = min(by_invocation, key=lambda invocation: (-len(by_invocation[invocation]), invocation))
        for slot in by_invocation[winner]:
            selected.add(slots[slot][1][winner])
            uncovered.remove(slot)

    return (
        {key: query for key, query in active.items() if key in selected},
        tuple(key for key in active if key not in selected),
    )


Gap = TypeVar("Gap", PrimitiveGap, ResidualGap, UnplannedGap)


def _add_hits(previous: Gap | None, row: Gap) -> Gap:
    if previous is None:
        return row
    return replace(
        previous, hits=previous.hits + row.hits, targets=tuple(dict.fromkeys((*previous.targets, *row.targets)))
    )


class CostRequirements:
    """Share identical observed points while retaining the targets that need them."""

    def __init__(self) -> None:
        self.domains: dict[str, Wire] = {}
        self.definitions: dict[str, Wire] = {}
        self.targets: dict[str, str] = {}
        self.points: dict[WorkPoint, Counter[str]] = defaultdict(Counter)

    @staticmethod
    def intern(table: dict[str, Wire], value: Wire) -> str:
        identity = cost_identity(value)
        table.setdefault(identity, value)
        return identity

    def add(self, target: str, domain: str, definition: str, interval: int, features: Wire) -> WorkPoint:
        point = WorkPoint.at(domain, definition, interval, features)
        self.points[point][target] += 1
        return point

    def work_query(self, point: WorkPoint) -> Wire:
        definition = self.definitions[point.definition]
        return {
            "domain": self.domains[point.domain],
            "definition": definition,
            "interval": point.interval,
            "work": definition["work"][point.interval]["kind"],
            "features": point.features(),
        }

    def graph(self, target: str, catalog: WorkCatalog) -> None:
        for _ in self.observe_graph(target, catalog):
            pass

    def observe_graph(self, target: str, catalog: WorkCatalog) -> Iterator[tuple[Wire, WorkPoint]]:
        self.targets[target] = "observed_graph"
        domain = self.intern(self.domains, catalog.domain)
        identities = [self.intern(self.definitions, value) for value in catalog.definitions]
        for work, definition, interval, features in catalog:
            yield work, self.add(target, domain, identities[definition], interval, features)

    def external(self, target: str, domain: Wire, identity: Wire, kind: str, features: Wire) -> WorkPoint:
        domain = self.intern(self.domains, domain)
        definition = self.intern(self.definitions, {"external": identity, "work": [{"kind": kind}]})
        return self.add(target, domain, definition, 0, features)

    def gap(self, target: str, gap: Wire) -> WorkPoint:
        require_work_interval(gap)
        self.targets[target] = "prediction_gap"
        domain = self.intern(self.domains, gap["domain"])
        definition = self.intern(self.definitions, gap["definition"])
        return self.add(target, domain, definition, gap["interval"], gap["features"])

    def gap_report(self, target: str, document: Wire) -> list[WorkPoint]:
        self.targets[target] = "prediction_gap"
        points = []
        for query, hits in unpack_gap_report(document):
            point = self.gap(target, query)
            self.points[point][target] += hits - 1
            points.append(point)
        return points

    def samples(self, target: str, source: Wire, *, basis: str) -> list[WorkPoint]:
        self.targets[target] = basis
        domain = self.intern(self.domains, source["domain"])
        definitions = [self.intern(self.definitions, value) for value in source["definitions"]]
        return [
            self.add(target, domain, definitions[row["definition"]], row["interval"], row["features"])
            for row in source["samples"]
        ]

    def query(
        self,
        model: ModelRunner | None,
        costs: Wire,
        directory: Path,
        accounting: Accounting,
        held_out: "CostRequirements | None",
        *,
        extrapolation: str | None = None,
        max_extrapolation_ratio: float | None = None,
    ) -> dict[WorkPoint, PointEstimate]:
        requests = (self, held_out) if held_out is not None else (self,)
        if not any(request.points for request in requests):
            return {}

        assert model is not None
        with TemporaryDirectory(prefix=".cost-points-", dir=directory) as scratch:
            scratch = Path(scratch)
            points_path, asset_path, result_path = (
                scratch / name for name in ("points.json", "costs.json", "estimates.json")
            )

            with accounting():
                groups = defaultdict(dict)
                for request in requests:
                    for point in request.points:
                        groups[point.domain][point] = None

                source_domains = ChainMap(*(request.domains for request in requests))
                declared = ChainMap(*(request.definitions for request in requests))

                queries = []
                for domain, points in groups.items():
                    definitions = {}
                    rows = [
                        [definitions.setdefault(point.definition, len(definitions)), point.interval, point.features()]
                        for point in points
                    ]
                    queries.append(
                        {
                            "domain": source_domains[domain],
                            "definitions": [declared[key] for key in definitions],
                            "points": rows,
                        }
                    )

                write_json(points_path, queries)
                write_json(asset_path, costs)

            options = []
            if extrapolation is not None:
                options.extend(("--extrapolation", extrapolation))
            if max_extrapolation_ratio is not None:
                options.extend(("--max-extrapolation-ratio", str(max_extrapolation_ratio)))
            model.run_model("cost-points", result_path, points_path, asset_path, options=options)

            with accounting():
                estimates = read_json(result_path)["groups"]
                return {
                    point: PointEstimate(estimate["status"], estimate["service_ns"])
                    for points, results in zip(groups.values(), estimates, strict=True)
                    for point, estimate in zip(points, results, strict=True)
                }

    def check(
        self,
        model: ModelRunner | None,
        costs: Wire,
        directory: Path,
        accounting: Accounting = nullcontext,
        *,
        held_out: "CostRequirements | None" = None,
        extrapolation: str | None = None,
        max_extrapolation_ratio: float | None = None,
    ) -> tuple[dict[str, Counter[str]], dict[WorkPoint, str], dict[WorkPoint, PointEstimate]]:
        estimates = self.query(
            model,
            costs,
            directory,
            accounting,
            held_out,
            extrapolation=extrapolation,
            max_extrapolation_ratio=max_extrapolation_ratio,
        )

        with accounting():
            # Held-out points share the evaluator. Only training demand can trigger reuse or a native measurement.
            counts = {target: Counter() for target in self.targets}
            missing = {}
            for point, targets in self.points.items():
                status = estimates[point].status
                for target, number in targets.items():
                    counts[target][status] += number

                if status != "covered":
                    missing[point] = status

            return counts, missing, estimates if held_out is not None and held_out.points else {}

    def report(
        self,
        counts: dict[str, Counter[str]],
        missing: dict[WorkPoint, str],
        reasons: dict[WorkPoint, str] | None = None,
    ) -> Wire:
        domains = {}
        catalog = load_catalog() if missing else None

        for point, status in missing.items():
            domain = domains.setdefault(point.domain, {"definitions": {}, "work": {}})
            definitions = domain["definitions"]
            index = definitions.setdefault(point.definition, len(definitions))
            query = self.work_query(point)
            value = query["features"]
            assert catalog is not None
            if point.steps:
                candidates = tuple(dict.fromkeys(catalog.primitives[step["primitive"]].form for step in value["steps"]))
            else:
                spec = catalog.primitives[residual_kind(query["definition"], point.interval)]
                candidates = (spec.form, ModelForm.CONSTANT, ModelForm.BOUNDED_CURVE)
            key = index, point.interval, point.phase, status, candidates

            row = domain["work"].setdefault(
                key,
                {
                    "definition": index,
                    "interval": point.interval,
                    "phase": point.phase,
                    "status": status,
                    "kind": query["work"],
                    "points": [],
                    "candidate_models": list(candidates),
                },
            )
            del value["phase"]
            value["targets"] = dict(self.points[point])

            if reasons is not None:
                value["reason"] = reasons[point]
            row["points"].append(value)

        return {
            "targets": {
                target: {"basis": basis, "counts": dict(counts[target])} for target, basis in self.targets.items()
            },
            "uncovered": [
                {
                    "domain": self.domains[domain],
                    "definitions": [self.definitions[name] for name in group["definitions"]],
                    "work": list(group["work"].values()),
                }
                for domain, group in domains.items()
            ],
            "scope": (
                "Recorded graph and protocol work and each supplied cost gap. Work on unreached "
                "control paths is unknown."
            ),
        }


class MeasuredWork:
    """Qualify an interval by direct observation, or by a fitted physical peer operand."""

    def __init__(self, table: Wire) -> None:
        self.table = table
        self.exact = (
            None
            if "transport_profile" in table
            else set(CostRequirements().samples("probe", table, basis="native_measurement"))
        )

    def uncovered(
        self, queries: Iterable[Wire], model: ModelRunner | None = None, directory: Path | None = None
    ) -> dict[int, str]:
        demand = CostRequirements()
        points = [demand.gap("query", query) for query in queries]
        if self.exact is not None:
            return {i: "requested_work_interval_was_not_measured" for i, p in enumerate(points) if p not in self.exact}

        # A staged collective and its physical sample can use different local graph definitions.
        assert model is not None and directory is not None
        costs = FittedCosts({"physical": self.table}, []).document()
        _, missing, _ = demand.check(model, costs, directory)
        return {i: missing[p] for i, p in enumerate(points) if p in missing}
