"""Resolve concrete prediction gaps within the caller's placement and cumulative allowances."""

from collections import defaultdict

from prologue.common.io import DigestDomain, content_id, read_json, write_json
from prologue.host.acquisition.budget import AcquisitionBudget
from prologue.host.acquisition.capture import NativeAttempt
from prologue.host.acquisition.options import LocalAcquisitionOptions, QualificationOptions, ReplenishmentOptions
from prologue.host.acquisition.recording import LocalSession, SessionCapture
from prologue.host.acquisition.rules import EvidenceGap
from prologue.host.libraries.increment import LocalLibraryIncrement
from prologue.host.libraries.release import LibraryRelease, asset_path
from prologue.host.libraries.store import LibraryStore
from prologue.host.performance.requirements import CostRequirements, MeasuredWork
from prologue.host.runtime.docker import DockerImage
from prologue.host.runtime.limits import AllowanceExhausted
from prologue.host.runtime.native import NativeEngineRunner


class Replenishment:
    """Group predicted gaps by a compatible local session and carry each qualified contribution to the next
    library release.
    """

    def __init__(self, task, args: ReplenishmentOptions, rules, source_costs):
        self.root, self.rules, self.source_costs = task.root, rules, source_costs
        self.store = LibraryStore(task.release.root)
        if (self.store.root / "release.json").exists():
            raise ValueError("on-demand acquisition needs a library store, not an immutable release")

        self.sessions = self.root / "acquisition/sessions"
        self.deployment = read_json(args.deployment)
        self.source_image = DockerImage.id(args.source_image)
        self.budget = AcquisitionBudget(self.root, self.store, args)
        self.qualification = QualificationOptions(timeout=args.timeout, binary=task.binary)
        self.failed = {}
        self.measured = {}
        self.unresolved_services = {}

    def model(self, seconds):
        options = self.qualification
        return NativeEngineRunner(options.binary, min(seconds, options.timeout))

    def open(self):
        release = self.store.open()
        self.budget.open()
        for directory in self.sessions.glob("*/session"):
            for path in LocalSession(directory).executions():
                NativeAttempt.recover_pending(path.parent)
        return release

    def groups(self, queries, release, answers):
        acquisition = self.rules(release, self.qualification)
        origin = str(release.directory.relative_to(self.store.root)) if release.identity else None
        pending = {}

        for path in sorted(self.sessions.glob("*/demand.json")):
            original = read_json(path)
            keys = {content_id(DigestDomain.WORK, q) for q in original["queries"]}
            began = next(LocalSession(path.parent / "session").executions(), None) is not None

            if (began or original["origin"] == origin) and keys.intersection(queries) - answers.keys():
                pending[path.parent.name] = original

        # Recover the original batch even if another publication resolved some of its siblings.
        covered = {content_id(DigestDomain.WORK, q) for group in pending.values() for q in group["queries"]}
        compatible = defaultdict(list)
        for key, query in queries.items():
            if key in covered or key in answers:
                continue
            try:
                compatible[acquisition.session_key(query, self.deployment)].append(query)
            except EvidenceGap as gap:
                answers[key] = gap.report

        for (rule, _), group in compatible.items():
            group.sort(key=lambda query: content_id(DigestDomain.WORK, query))
            key = content_id(DigestDomain.WORK, [rule, origin, [content_id(DigestDomain.WORK, q) for q in group]])
            pending[key] = {"queries": group, "rule": rule, "origin": origin}

        return pending

    def measure(self, folder, demand, release):
        directory = folder / "session"
        attempts, card_ns = self.budget.remaining(directory)
        remaining = self.budget.processing_ns - self.budget.state["processing_ns"]

        if self.budget.limit.storage_bytes == 0:
            raise AllowanceExhausted("acquisition storage allowance exhausted")
        resumed = next(LocalSession(directory).executions(), None) is not None
        if remaining <= 0 or ((attempts == 0 or card_ns == 0) and not resumed):
            raise AllowanceExhausted("cumulative attempt, card time or postprocessing allowance exhausted")

        self.budget.check()
        path = folder / "demand.json"
        if not path.exists():
            write_json(path, demand, replace=False)

        sources = [path.parent for path in sorted(self.sessions.glob("*/session/result.json"))]
        args = LocalAcquisitionOptions(
            binary=self.qualification.binary,
            timeout=self.qualification.timeout,
            source_image=self.source_image,
            storage_bytes=self.budget.limit.storage_bytes,
            output=directory,
            structure_session=sources,
            budget_seconds=card_ns / 1e9,
            card_budget_ns=card_ns,
            attempt_limit=attempts,
        )
        origin = LibraryRelease(asset_path(self.store.root, demand["origin"])) if demand["origin"] else None
        acquisition = self.rules(origin, args)
        queries = demand["queries"]
        receipt = acquisition.run(args, queries, self.deployment, self.budget.limit, self.budget.processing)

        if receipt["status"] not in {"qualified", "incomplete"}:
            return receipt, None

        qualified = [
            q for q, answer in zip(queries, receipt["answers"], strict=True) if answer["status"] == "qualified"
        ]

        with self.budget.processing() as seconds:
            model = self.model(seconds)
            increment = LocalLibraryIncrement(
                SessionCapture(directory, receipt), qualified, acquisition, model, self.source_costs
            )
            published = self.store.publish(increment, self.budget.before_commit, expected=release)

        return receipt, published

    def reuse_measurements(self, queries, release):
        requirements = CostRequirements()
        points = {
            key: requirements.gap(key, q)
            for key, q in queries.items()
            if q.get("work") in {"device", "transfer", "collective"}
        }

        if not points:
            return None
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

                        return self.store.publish(increment, self.budget.before_commit, expected=release)

        return None

    def required_services(self, release):
        demand = CostRequirements()
        for path in self.sessions.glob("*/session/result.json"):
            receipt = read_json(path)
            if receipt["status"] not in {"qualified", "incomplete"}:
                continue

            for asset, points in receipt.get("required_work", {}).items():
                source = read_json(asset_path(path.parent, asset))
                if content_id(DigestDomain.BUILD_STEP, source) != receipt["assets"][asset]:
                    raise ValueError("required work refers to a changed native sample table")

                for index, interval, features in points:
                    definition = source["definitions"][index]
                    demand.gap("training", {"domain": source["domain"], "definition": definition, "interval": interval,
                                            "features": features, "work": definition["work"][interval]["kind"]})

        if not demand.points:
            return {}
        with self.budget.processing() as seconds:
            model = self.model(seconds)
            domains = read_json(release.costs)["domains"]
            _, missing, _ = demand.check(model, domains, self.sessions)

        queries = [demand.work_query(point) for point in missing]
        return {content_id(DigestDomain.WORK, query): query for query in queries}

    def advance(self, targets, release):
        queries, users = {}, defaultdict(list)
        for target in targets:
            if target["status"] in {"template_gap"}:
                query = read_json(self.root / target["evidence"])
                if query.get("status") == "structural_gap":
                    target["qualification"] = "independent_scheduler_state_required"
                    continue
                key = content_id(DigestDomain.WORK, query)
                queries[key] = query
                users[key].append(target)

        # The store may have advanced while the targets were being predicted.
        current = LibraryRelease(self.store.root)
        if current.identity != release.identity:
            return current
        self.unresolved_services = {}
        extra = {}

        if all(target["status"] == "predicted" for target in targets):
            try:
                extra = self.required_services(release)
            except AllowanceExhausted as failure:
                self.unresolved_services = {"qualification": {"status": "allowance_exhausted", "detail": str(failure)}}
                return None

            queries.update(extra)

        if not queries:
            return None
        answers = dict(self.failed)
        if current.identity:
            for product in read_json(current.directory / "evidence.json").values():
                if product["deployment"] == self.deployment:
                    for key in queries.keys() & set(product["queries"]):
                        answers[key] = {
                            "status": "published_evidence_did_not_resolve_query",
                            "product": product["product"],
                        }

        if self.budget.limit.storage_bytes and self.budget.state["processing_ns"] < self.budget.processing_ns:
            try:
                published = self.reuse_measurements(
                    {key: q for key, q in queries.items() if key not in answers}, release
                )

                if published and published.identity != release.identity:
                    return published
            except AllowanceExhausted as failure:
                for key in queries.keys() - answers.keys():
                    answers[key] = {"status": "allowance_exhausted", "detail": str(failure)}

        pending = self.groups(queries, current, answers)
        while pending:
            key = next(iter(pending))
            demand = pending.pop(key)
            folder = self.sessions / key
            group = demand["queries"]

            identities = {content_id(DigestDomain.WORK, query) for query in group}
            if not (identities & queries.keys()) - answers.keys():
                continue
            try:
                receipt, published = self.measure(folder, demand, release)
            except AllowanceExhausted as failure:
                receipt, published = {"status": "allowance_exhausted", "detail": str(failure)}, None

            if receipt["status"] == "different_sessions_required" and len(group) > 1:

                # A PD receiver can share its pool only while every admitted member fits simultaneously.
                middle = len(group) // 2
                for part in (group[:middle], group[middle:]):
                    keys = [content_id(DigestDomain.WORK, query) for query in part]
                    pending[content_id(DigestDomain.WORK, [key, keys])] = {**demand, "queries": part}
                continue

            for i, query in enumerate(group):
                detail = dict(receipt["answers"][i]) if "answers" in receipt else {"status": receipt["status"]}
                if "detail" in receipt:
                    detail["detail"] = receipt["detail"]

                if folder.exists():
                    detail["session"] = str(folder.relative_to(self.root))
                answers[content_id(DigestDomain.WORK, query)] = detail
                if receipt["status"] in {"native_failed", "untriggered"}:
                    self.failed[content_id(DigestDomain.WORK, query)] = detail

            if published and published.identity != release.identity:
                return published

        current = LibraryRelease(self.store.root)
        if current.identity != release.identity:
            return current
        for key, rows in users.items():
            for row in rows:
                row["acquisition"] = answers[key]

        self.unresolved_services = {key: answers[key] for key in extra}
        return None
