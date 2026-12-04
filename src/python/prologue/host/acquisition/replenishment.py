"""Resolve concrete prediction gaps within the caller's placement and cumulative allowances."""

from collections import defaultdict
from collections.abc import Callable
from itertools import groupby
from pathlib import Path
from typing import TYPE_CHECKING

from prologue.common.io import content_id, read_json, write_json
from prologue.host.acquisition.budget import AcquisitionBudget
from prologue.host.acquisition.capture import NativeAttempt
from prologue.host.acquisition.options import LocalAcquisitionOptions, QualificationOptions, ReplenishmentOptions
from prologue.host.acquisition.recording import LocalSession, SessionCapture
from prologue.host.acquisition.rules import EvidenceGap, LocalAcquisition
from prologue.host.libraries.increment import LocalLibraryIncrement, ResidualMeasurements
from prologue.host.libraries.release import LibraryRelease, asset_path
from prologue.host.libraries.store import LibraryStore
from prologue.host.performance.catalog import load_catalog
from prologue.host.performance.requirements import (
    CostRequirements,
    MeasuredWork,
    WorkPoint,
    plan_tiered_gaps,
    select_residual_frontier,
)
from prologue.host.runtime.docker import DockerImage, ModelingProcess
from prologue.host.runtime.limits import AllowanceExhausted

if TYPE_CHECKING:
    from prologue.host.workflow.exploration import ExplorationTask

AcquisitionFactory = Callable[[LibraryRelease | None, LocalAcquisitionOptions | QualificationOptions], LocalAcquisition]


class Replenishment:
    """Group predicted gaps by a compatible local session and carry each qualified contribution to the next
    library release.
    """

    def __init__(
        self,
        task: "ExplorationTask",
        args: ReplenishmentOptions,
        rules: AcquisitionFactory,
        source_costs: ResidualMeasurements,
    ) -> None:
        self.root, self.rules, self.source_costs = task.root, rules, source_costs
        self.store = LibraryStore(task.release.root)
        if args.storage_bytes != 0 and (self.store.root / "release.json").exists():
            raise ValueError("on-demand acquisition needs a library store, not an immutable release")

        self.sessions = self.root / "acquisition/sessions"
        self.deployment = read_json(args.deployment)
        self.source_image = args.source_image if args.storage_bytes == 0 else DockerImage.id(args.source_image)
        self.budget = AcquisitionBudget(self.root, self.store, args)
        self.qualification = QualificationOptions(
            timeout=args.timeout, modeling_image=task.runtime["modeling_image"], binary=task.binary
        )
        self.failed = {}
        self.measured = {}

    def model(self, seconds: float) -> ModelingProcess:
        options = self.qualification
        return ModelingProcess(options.binary, options.modeling_image, min(seconds, options.timeout))

    def open(self) -> LibraryRelease:
        release = self.store.open()
        self.budget.open()
        if self.budget.limit.storage_bytes != 0:
            for directory in self.sessions.glob("*/session"):
                for path in LocalSession(directory).executions():
                    NativeAttempt.recover_pending(path.parent)
        return release

    def groups(self, queries: dict[str, dict], release: LibraryRelease, answers: dict[str, dict]) -> dict[str, dict]:
        acquisition = self.rules(release, self.qualification)
        origin = str(release.directory.relative_to(self.store.root)) if release.identity else None
        pending = {}

        for path in sorted(self.sessions.glob("*/demand.json")):
            original = read_json(path)
            keys = {content_id(q) for q in original["queries"]}
            began = next(LocalSession(path.parent / "session").executions(), None) is not None

            if (began or original["origin"] == origin) and keys.intersection(queries) - answers.keys():
                pending[path.parent.name] = original

        # Recover the original batch even if another publication resolved some of its siblings.
        covered = {content_id(q) for group in pending.values() for q in group["queries"]}
        compatible = defaultdict(list)
        for key, query in queries.items():
            if key in covered or key in answers:
                continue
            try:
                compatible[acquisition.session_key(query, self.deployment)].append(query)
            except EvidenceGap as gap:
                answers[key] = gap.report

        for (rule, _), group in compatible.items():
            group.sort(key=content_id)
            key = content_id([rule, origin, [content_id(q) for q in group]])
            pending[key] = {"queries": group, "rule": rule, "origin": origin}

        return pending

    def measure(self, folder: Path, demand: dict, release: LibraryRelease) -> tuple[dict, LibraryRelease, bool]:
        directory = folder / "session"
        attempts, card_ns = self.budget.remaining(directory)
        remaining = self.budget.processing_ns - self.budget.state["processing_ns"]

        resumed = next(LocalSession(directory).executions(), None) is not None
        if remaining <= 0 or ((attempts == 0 or card_ns == 0) and not resumed):
            return (
                {
                    "status": "allowance_exhausted",
                    "detail": "cumulative attempt, card time or postprocessing allowance exhausted",
                },
                release,
                False,
            )

        self.budget.check()
        path = folder / "demand.json"
        if not path.exists():
            write_json(path, demand, replace=False)

        args = LocalAcquisitionOptions(
            binary=self.qualification.binary,
            timeout=self.qualification.timeout,
            modeling_image=self.qualification.modeling_image,
            source_image=self.source_image,
            storage_bytes=self.budget.limit.storage_bytes,
            output=directory,
            budget_seconds=card_ns / 1e9,
            card_budget_ns=card_ns,
            attempt_limit=attempts,
        )
        origin = LibraryRelease(asset_path(self.store.root, demand["origin"])) if demand["origin"] else None
        acquisition = self.rules(origin, args)
        queries = demand["queries"]
        receipt = acquisition.run(args, queries, self.deployment, self.budget.limit, self.budget.processing)

        if receipt["status"] not in {"qualified", "incomplete"}:
            return receipt, release, False

        qualified = [
            q for q, answer in zip(queries, receipt["answers"], strict=True) if answer["status"] == "qualified"
        ]

        with self.budget.processing() as seconds:
            model = self.model(seconds)
            increment = LocalLibraryIncrement(
                SessionCapture(directory, receipt), qualified, acquisition, model, self.source_costs
            )
            published, concurrent = self.publish(increment, release)

        return receipt, published, concurrent

    def reuse_measurements(self, queries: dict[str, dict], release: LibraryRelease) -> tuple[LibraryRelease, bool]:
        requirements = CostRequirements()
        points = {
            key: requirements.gap(key, q)
            for key, q in queries.items()
            if q.get("work") in {"device", "transfer", "collective"}
        }

        if not points:
            return release, False
        for path in sorted(self.sessions.glob("*/session/result.json")):
            receipt = read_json(path)
            if receipt["status"] not in {"qualified", "incomplete"}:
                continue

            directory = path.parent
            native = SessionCapture(directory, receipt)
            products = defaultdict(list)
            for key in points:
                if product := self.source_costs.product(native, queries[key]):
                    products[product].append(key)

            for product, keys in products.items():
                source = native.attempt_id, product
                previous = self.measured.get(source)
                if previous and previous.exact is not None and previous.exact.isdisjoint(points[key] for key in keys):
                    continue

                with self.budget.processing() as seconds:
                    model = self.model(seconds)
                    group = [queries[key] for key in keys]
                    if previous is None:
                        table = self.source_costs.extract(directory, native, group, model, self.sessions)
                        previous = self.measured[source] = MeasuredWork(table)

                    missing = previous.uncovered(group, model, self.sessions)
                    qualified = [query for i, query in enumerate(group) if i not in missing]
                    if qualified:
                        qualifier = self.rules(release, self.qualification)
                        increment = LocalLibraryIncrement(
                            native, qualified, qualifier, model, self.source_costs, measured=previous.table
                        )

                        updated, concurrent = self.publish(increment, release)
                        if concurrent:
                            return updated, True
                        release = updated
                        for query in qualified:
                            del points[content_id(query)]

        return release, False

    def publish(self, increment: LocalLibraryIncrement, release: LibraryRelease) -> tuple[LibraryRelease, bool]:
        identity = None

        def charge(candidate: Path, release_id: str) -> None:
            nonlocal identity
            self.budget.before_commit(candidate, release_id)
            identity = release_id

        published = self.store.publish(increment, charge, expected=release)
        concurrent = published.identity not in (identity, release.identity)
        return published, concurrent

    @classmethod
    def _prune_covered(
        cls,
        work_points: dict[str, WorkPoint],
        previous: LibraryRelease,
        published: LibraryRelease,
        answers: dict[str, dict],
    ) -> None:
        if not work_points or published.identity == previous.identity or published.costs is None:
            return
        prior = set(read_json(previous.costs)["sources"]) if previous.costs is not None else set()
        covered: set[WorkPoint] = set()
        for path in set(read_json(published.costs)["sources"]) - prior:
            if (exact := MeasuredWork(read_json(asset_path(published.costs.parent, path))).exact) is not None:
                covered |= exact
        for query_id, point in work_points.items():
            if query_id not in answers and point in covered:
                answers[query_id] = {"status": "qualified"}

    def wave(
        self,
        queries: dict[str, dict],
        release: LibraryRelease,
        answers: dict[str, dict],
    ) -> tuple[LibraryRelease, bool]:
        requirements = CostRequirements()
        work_points = {
            k: requirements.gap(k, q)
            for k, q in queries.items()
            if "work" in q and "steps" not in q.get("features", {})
        }
        pending = self.groups(queries, release, answers)

        while pending:
            key = next(iter(pending))
            demand = pending.pop(key)
            folder = self.sessions / key
            group = demand["queries"]
            remaining = [q for q in group if content_id(q) in queries and content_id(q) not in answers]

            if not remaining:
                continue
            if len(remaining) != len(group) and not (folder / "demand.json").exists():
                group = remaining
                demand = {**demand, "queries": group}

            try:
                receipt, published, concurrent = self.measure(folder, demand, release)
            except AllowanceExhausted as failure:
                receipt = {"status": "allowance_exhausted", "detail": str(failure)}
                published, concurrent = release, False

            if concurrent:
                return published, True
            if receipt["status"] == "different_sessions_required" and len(group) > 1:
                # A PD receiver can share its pool only while every admitted member fits simultaneously.
                middle = len(group) // 2
                for part in (group[:middle], group[middle:]):
                    pending[content_id([key, [content_id(q) for q in part]])] = {**demand, "queries": part}
                continue

            for i, query in enumerate(group):
                detail = dict(receipt["answers"][i]) if "answers" in receipt else {"status": receipt["status"]}
                if "detail" in receipt:
                    detail["detail"] = receipt["detail"]
                if folder.exists():
                    detail["session"] = str(folder.relative_to(self.root))

                query_id = content_id(query)
                answers[query_id] = detail
                if detail["status"] not in {"allowance_exhausted", "qualified"}:
                    self.failed[query_id] = detail

            self._prune_covered(work_points, release, published, answers)
            release = published

        return release, False

    def advance(self, targets: list[dict], release: LibraryRelease) -> LibraryRelease | None:
        current = self.store.open()
        if current.identity != release.identity:
            return current

        gaps = {row["evidence"]: row for row in targets if row["status"] in {"template_gap", "cost_gap"}}
        if not gaps:
            return None
        if self.budget.limit.storage_bytes == 0:
            for row in gaps.values():
                row["acquisition"] = {
                    "status": "allowance_exhausted",
                    "detail": "acquisition storage allowance exhausted",
                }
            return None

        templates, reports = {}, {}
        users = defaultdict(list)
        for path, row in gaps.items():
            query = read_json(self.root / path)
            if row["status"] == "template_gap":
                key = content_id(query)
                templates[key] = query
                users[key].append(row)
            else:
                reports[path] = query

        answers = dict(self.failed)
        if current.identity:
            for product in read_json(current.directory / "evidence.json").values():
                if product["deployment"] == self.deployment:
                    for key in product["queries"]:
                        answers[key] = {
                            "status": "published_evidence_did_not_resolve_query",
                            "product": product["product"],
                        }

        if templates:
            # Stage 1: bootstrap uninitialized configs atomically before filling remaining template gaps.
            bootstrap = {k: q for k, q in templates.items() if q.get("status") == "missing_worker_binding"}
            if bootstrap:
                current, concurrent = self.wave(bootstrap, current, answers)
                if concurrent or current.identity != release.identity:
                    return current

            remaining_templates = {k: q for k, q in templates.items() if k not in bootstrap}
            if remaining_templates:
                current, concurrent = self.wave(remaining_templates, current, answers)
                if concurrent or current.identity != release.identity:
                    return current

        plan = plan_tiered_gaps(reports, load_catalog())
        for gap in (*plan.primitives, *plan.residuals, *plan.unplanned):
            key = content_id(gap.query)
            users[key].extend(gaps[target] for target in gap.targets)
        for gap in plan.unplanned:
            answers[content_id(gap.query)] = {"status": "unplanned", "reason": gap.reason, "hits": gap.hits}

        for _, group in groupby(plan.primitives, key=lambda gap: gap.tier):
            queries = {content_id(gap.query): gap.query for gap in group}
            current, concurrent = self.wave(queries, current, answers)
            if concurrent:
                return current

        residuals = {content_id(gap.query): gap.query for gap in plan.residuals}
        while residuals:
            frontier, deferred = select_residual_frontier(residuals, answers)
            if not frontier:
                break

            before = current.identity
            current, concurrent = self.residual_wave(frontier, current, answers)
            if concurrent:
                return current
            if current.identity != before:
                break

            exhausted = next(
                (answers[key] for key in frontier if answers[key]["status"] == "allowance_exhausted"),
                None,
            )
            if exhausted is not None:
                for key in deferred:
                    answers.setdefault(key, exhausted)
                break

        latest = self.store.open()
        if latest.identity != release.identity:
            return latest

        by_target = defaultdict(list)
        for key, rows in users.items():
            for row in rows:
                by_target[row["evidence"]].append(answers[key])
        for path, details in by_target.items():
            gaps[path]["acquisition"] = (
                details[0]
                if len(details) == 1
                else {
                    "status": "unresolved",
                    "gaps": details,
                }
            )
        return None

    def residual_wave(
        self,
        queries: dict[str, dict],
        release: LibraryRelease,
        answers: dict[str, dict],
    ) -> tuple[LibraryRelease, bool]:
        pending = {key: query for key, query in queries.items() if key not in answers}
        try:
            updated, concurrent = self.reuse_measurements(pending, release)
        except AllowanceExhausted as failure:
            detail = str(failure)
            answers.update({key: {"status": "allowance_exhausted", "detail": detail} for key in pending})
            return self.store.open(), False

        if concurrent:
            return updated, True
        if updated.identity != release.identity:
            for product in read_json(updated.directory / "evidence.json").values():
                if product["deployment"] == self.deployment:
                    answers.update({key: {"status": "qualified"} for key in pending.keys() & set(product["queries"])})

        return self.wave(queries, updated, answers)
