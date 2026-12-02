"""Collect the same work coordinates from projected graphs and prediction gaps."""

import json
from collections import ChainMap, Counter, defaultdict
from collections.abc import Callable, Iterable, Iterator
from contextlib import AbstractContextManager, nullcontext
from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Protocol

from prologue.common.cost import WorkCatalog, cost_features, cost_identity
from prologue.common.io import write_json

from .catalog import ModelForm, Wire, load_catalog
from .fitting import FittedCosts, normalize_features, residual_kind


class ModelRunner(Protocol):
    def run_model(self, operation: str, output: Path, *inputs: Path) -> None: ...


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
        self.targets[target] = "first_prediction_gap"
        domain = self.intern(self.domains, gap["domain"])
        definition = self.intern(self.definitions, gap["definition"])
        return self.add(target, domain, definition, gap["interval"], gap["features"])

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
        model: ModelRunner,
        costs: Wire,
        directory: Path,
        accounting: Accounting,
        held_out: "CostRequirements | None",
    ) -> dict[WorkPoint, PointEstimate]:
        requests = (self, held_out) if held_out is not None else (self,)
        if not any(request.points for request in requests):
            return {}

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

            model.run_model("cost-points", result_path, points_path, asset_path)
            with accounting():
                estimates = json.loads(result_path.read_text(encoding="utf-8"))["groups"]
                return {
                    point: PointEstimate(estimate["status"], estimate["service_ns"])
                    for points, results in zip(groups.values(), estimates, strict=True)
                    for point, estimate in zip(points, results, strict=True)
                }

    def check(
        self,
        model: ModelRunner,
        costs: Wire,
        directory: Path,
        accounting: Accounting = nullcontext,
        *,
        held_out: "CostRequirements | None" = None,
    ) -> tuple[dict[str, Counter[str]], dict[WorkPoint, str], dict[WorkPoint, PointEstimate]]:
        estimates = self.query(model, costs, directory, accounting, held_out)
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
                "Recorded graph and protocol work and each supplied first cost gap. Work on unreached "
                "control paths is unknown."
            ),
        }

    @staticmethod
    def reported_reasons(report: Wire) -> dict[WorkPoint, str]:
        reasons = {}
        for group in report["uncovered"]:
            domain = cost_identity(group["domain"])
            definitions = [cost_identity(definition) for definition in group["definitions"]]
            for work in group["work"]:
                identity = definitions[work["definition"]]
                for row in work["points"]:
                    point = WorkPoint.at(domain, identity, work["interval"], {**row, "phase": work["phase"]})
                    reasons[point] = row["reason"]
        return reasons


class MeasuredWork:
    """Qualify an interval by direct observation, or by a fitted physical peer operand."""

    def __init__(self, table: Wire) -> None:
        self.table = table
        self.exact = (
            None
            if "transport_profile" in table
            else set(CostRequirements().samples("probe", table, basis="native_measurement"))
        )

    def uncovered(self, queries: Iterable[Wire], model: ModelRunner, directory: Path) -> dict[int, str]:
        demand = CostRequirements()
        points = [demand.gap("query", query) for query in queries]
        if self.exact is not None:
            return {i: "requested_work_interval_was_not_measured" for i, p in enumerate(points) if p not in self.exact}

        # A staged collective and its physical sample can use different local graph definitions.
        costs = FittedCosts({"physical": self.table}, []).document()
        _, missing, _ = demand.check(model, costs, directory)
        return {i: missing[p] for i, p in enumerate(points) if p in missing}
