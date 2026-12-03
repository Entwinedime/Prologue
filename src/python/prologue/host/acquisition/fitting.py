"""Qualify training samples against required work before publishing fitted costs."""

from collections import Counter, defaultdict
from collections.abc import Callable, Iterable, Mapping
from contextlib import nullcontext
from pathlib import Path
from statistics import median

from prologue.common.cost import WorkCatalog
from prologue.common.io import read_json, write_json
from prologue.host.acquisition.options import FitCostsOptions
from prologue.host.performance.catalog import PerformanceCatalog, load_catalog
from prologue.host.performance.fitting import FittedCosts, PrimitiveRecord, load_primitive_records, load_shared_models
from prologue.host.performance.requirements import Accounting, CostRequirements, ModelRunner, PointEstimate, WorkPoint
from prologue.host.runtime.docker import ModelingProcess

ReuseSamples = Callable[[CostRequirements, Iterable[WorkPoint], Mapping[Path, dict]], list[dict]]


class FitCosts:
    def __init__(self, arguments: FitCostsOptions, reuse_samples: ReuseSamples | None) -> None:
        self.arguments = arguments
        self.reuse_samples = reuse_samples

    @staticmethod
    def qualify(
        sources: Mapping[Path, dict],
        demand: CostRequirements,
        model: ModelRunner | None,
        directory: Path,
        reuse_samples: ReuseSamples | None,
        accounting: Accounting = nullcontext,
        *,
        held_out: CostRequirements | None = None,
        records: Iterable[PrimitiveRecord] = (),
        shared: Iterable[dict] = (),
        catalog: PerformanceCatalog | None = None,
        extrapolation: str | None = None,
        max_extrapolation_ratio: float | None = None,
    ) -> tuple[FittedCosts, dict[str, Counter[str]], dict[WorkPoint, str], dict[WorkPoint, PointEstimate]]:
        policy = {"extrapolation": extrapolation, "max_extrapolation_ratio": max_extrapolation_ratio}

        with accounting():
            fitted = FittedCosts(sources, [], records=records, shared=shared, catalog=catalog)
        counts, missing, estimates = demand.check(
            model, fitted.document(), directory, accounting, held_out=held_out, **policy
        )
        with accounting():
            reused = reuse_samples(demand, missing, sources) if reuse_samples is not None and missing else []
            if reused:
                fitted = FittedCosts(sources, reused, records=records, shared=shared, catalog=catalog)
        if reused:
            counts, missing, estimates = demand.check(
                model, fitted.document(), directory, accounting, held_out=held_out, **policy
            )
        return fitted, counts, missing, estimates

    @staticmethod
    def assess(source: dict, estimates: Iterable[PointEstimate]) -> dict:
        counts, errors = defaultdict(Counter), defaultdict(list)
        for row, result in zip(source["samples"], estimates, strict=True):
            status, estimate = result.status, result.service_ns
            kind = source["definitions"][row["definition"]]["work"][row["interval"]]["kind"]
            observations = row["observations_ns"]
            counts[kind][status] += len(observations)

            if estimate is not None and (actual := median(observations)) > 0:
                errors[kind].append(abs(estimate - actual) / actual)

        return {
            "counts": counts,
            "median_point_relative_error": {kind: median(values) for kind, values in sorted(errors.items())},
            "unmeasured": source["unmeasured"],
        }

    def run(self) -> None:
        sources = self.arguments.samples
        demand = CostRequirements()
        for graph_path, identities_path in self.arguments.demand:
            demand.graph(str(graph_path.resolve()), WorkCatalog(graph_path, identities_path))

        for path in self.arguments.gap:
            demand.gap_report(str(path.resolve()), read_json(path))

        checks = CostRequirements()
        check_sources = []
        for path in self.arguments.check:
            source = read_json(path)
            name = str(path.resolve())
            check_sources.append((name, source, checks.samples(name, source, basis="held_out_samples")))

        directory = self.arguments.output.parent.resolve()
        model = None
        if demand.points or checks.points:
            if self.arguments.binary is None:
                raise ValueError("cost demand and sample checks require --binary")
            directory.mkdir(parents=True, exist_ok=True)
            model = ModelingProcess(self.arguments.binary, self.arguments.modeling_image, self.arguments.timeout)

        catalog = load_catalog()
        records = load_primitive_records(self.arguments.primitive_samples, catalog)
        shared = load_shared_models(self.arguments.shared)
        fitted, counts, missing, estimates = self.qualify(
            sources,
            demand,
            model,
            directory,
            self.reuse_samples,
            held_out=checks,
            records=records,
            shared=shared,
            catalog=catalog,
            extrapolation=self.arguments.extrapolation,
            max_extrapolation_ratio=self.arguments.max_extrapolation_ratio,
        )
        evaluations = [
            {"source": name, **self.assess(source, (estimates[point] for point in points))}
            for name, source, points in check_sources
        ]

        write_json(
            self.arguments.output,
            {
                **fitted.document(),
                "source_gaps": [source["unmeasured"] for source in sources.values()],
                "checks": evaluations,
                "demand": demand.report(counts, missing),
            },
            replace=False,
        )
