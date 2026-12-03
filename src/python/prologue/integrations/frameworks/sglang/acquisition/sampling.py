"""Choose targeted sampling windows from the original training graph."""

from collections import defaultdict
from collections.abc import Callable, Iterable, Iterator, Mapping, Sequence
from contextlib import AbstractContextManager
from dataclasses import replace
from pathlib import Path
from typing import TYPE_CHECKING

from prologue.common.capture import JsonObject
from prologue.common.cost import WorkCatalog, cost_identity
from prologue.common.io import read_json
from prologue.host.acquisition.capture import NativeAttempt
from prologue.host.acquisition.options import HostSampleOptions, LocalAcquisitionOptions
from prologue.host.acquisition.recording import PublishedCapture
from prologue.host.performance.requirements import CostRequirements, WorkPoint
from prologue.host.runtime.limits import OperationLimit
from prologue.integrations.platforms.ascend.spec import ASCEND

from .host_samples import HostCostSamples

if TYPE_CHECKING:
    from prologue.host.acquisition.costs import CostAcquisition, CostSource

    from .bindings import SGLangLaunch


class HostWindow:
    native_attempts = staticmethod(NativeAttempt.attempts)

    def __init__(self, owner: "SGLangSampling", name: str, job: JsonObject, points: set[WorkPoint]) -> None:
        self.owner, self.name, self.job = owner, name, job
        self.points = points
        self.ready = cost_identity(job) not in owner.measured_host

    def collect(
        self, arguments: LocalAcquisitionOptions, requested: set[WorkPoint], limit: OperationLimit,
        processing: Callable[..., AbstractContextManager[float]],
    ) -> None:
        source = self.owner.source
        launch = type(self.owner.launch)(self.job, source.deployment)
        arguments = replace(arguments, source_image=source.recording.inputs["image"])
        launch.capture(arguments, limit, host_timing=True).run()

    def samples(self, output: Path, acquisition: "CostAcquisition") -> Iterator[tuple[Path, JsonObject]]:
        source, work = self.owner.source, self.owner.source.projection / "work"
        for rank in source.ranks:
            path = source.output / f"{self.name}-{rank}-host.json"
            options = HostSampleOptions(detailed=source.recording.directory, host=output,
                        facts=work / f"{rank}-facts.json", trace=work / f"{rank}-sdk/trace.json",
                        graph=work / f"{rank}-graph.json", work_identities=source.identities(rank), output=path)
            acquisition.sample(path, acquisition.sample_adapter.host_samples, options)
            yield path, read_json(path)


class SGLangSampling:
    def __init__(self, launch: "SGLangLaunch", source: "CostSource") -> None:
        self.launch, self.source = launch, source
        self.host_points = set()
        self.single_request_host_points = set()
        self.protocol_services = set()
        self.measured_host = set()
        self.external = HostCostSamples.external_work(source.recording.source)

    @staticmethod
    def cohort_widths(scopes: Sequence[JsonObject]) -> list[int]:
        widths = []
        for scope in scopes:
            work = scope["work"]
            context = work.get("context") or {}
            width = max(len(work.get("members", ())), len(context.get("poll_requests", ())))
            parent = scope["parent"]

            # A nested call can have local cost features and still require its enclosing native batch to be present.
            widths.append(width if parent is None else max(width, widths[parent]))
        return widths

    def observe(self, rank: int, target: str, catalog: WorkCatalog, demand: CostRequirements) -> None:
        widths = self.cohort_widths(catalog.graph["scopes"])
        for work, point in demand.observe_graph(target, catalog):
            definition = demand.definitions[point.definition]
            interval = definition["work"][point.interval]
            if HostCostSamples.supports(interval, definition["resources"][interval["resource"]]):
                self.host_points.add(point)
                if widths[work["scope"]] <= 1:
                    self.single_request_host_points.add(point)

        for identity, kind, features in self.external[rank]:
            point = demand.external(target, catalog.domain, identity, kind, features)
            self.host_points.add(point)
            self.protocol_services.add((point.domain, point.definition, point.interval, point.phase))

    def windows(self, demand: CostRequirements, samples: Iterable[JsonObject]) -> Iterator[HostWindow]:
        training = str(self.source.recording.directory)
        observations = (s.get("observation", {}) for s in samples)
        receipts = {Path(o["host"]) for o in observations if o.get("detailed") == training and "host" in o}

        # An imported sample can outlive its native session.
        self.measured_host.update(cost_identity(PublishedCapture(p).inputs["job"]) for p in receipts
                                  if (p / "result.json").is_file())

        job, serving = self.launch.job, self.launch.serving
        yield HostWindow(self, "observed-submission", job, self.host_points)
        if self.single_request_host_points and any(len(group) != 1 for group in serving.submission_groups):
            groups = [[request["id"]] for request in serving.workload["requests"]]
            separate = {**job, "submission_groups": groups}
            yield HostWindow(self, "individual-requests", separate, self.single_request_host_points)

        if len(serving.submission_groups) > 1:

            # A training split can hide the larger envelopes created by the normal serving ingress.
            unseen = {point for point in demand.points if point not in self.host_points
                      and (point.domain, point.definition, point.interval, point.phase) in self.protocol_services}
            if unseen:
                normal = {key: value for key, value in job.items() if key != "submission_groups"}
                yield HostWindow(self, "default-cohorts", normal, unseen)


class BatchHostReuse:
    @staticmethod
    def environment(domain: JsonObject) -> str:
        implementation = dict(domain["implementation"])
        implementation.pop("disaggregation_mode")
        if implementation["load_format"] == "dummy":
            implementation["model"] = dict(implementation["model"])
            implementation["model"].pop("_name_or_path", None)
        return cost_identity([domain[k] for k in ("device", "torch", ASCEND.runtime_domain_key)]
                             + [implementation])

    @staticmethod
    def local(definition: JsonObject, interval: int) -> bool:
        edges = ("children", "imports", "exports", "kv_accesses", "slot_accesses")
        return (definition.get("role") == "batch_transform" and definition["work"][interval]["kind"] == "host"
                and not any(definition[field] for field in edges))

    @classmethod
    def match(
        cls, demand: CostRequirements, missing: Iterable[WorkPoint], sources: Mapping[Path, JsonObject],
    ) -> list[JsonObject]:
        environments = {key: cls.environment(domain) for key, domain in demand.domains.items()
                        if domain["framework"] == "sglang"}
        needed = defaultdict(list)

        for point in missing:
            if point.domain in environments and cls.local(demand.definitions[point.definition], point.interval):
                key = replace(point, domain=environments[point.domain])
                needed[key].append(point)

        if not needed:
            return []
        groups, selected = {}, set()
        for path, source in sources.items():
            domain = source["domain"]
            if domain["framework"] != "sglang" or "qualification" not in source:
                continue

            environment = cls.environment(domain)
            native_domain = cost_identity(domain)
            definitions = {index: cost_identity(definition) for index, definition in enumerate(source["definitions"])
                           if definition.get("role") == "batch_transform"}

            for index, row in enumerate(source["samples"]):
                definition = definitions.get(row["definition"])
                if definition is None or not row["observations_ns"] or "copy" in row or "collective" in row:
                    continue

                key = WorkPoint.at(environment, definition, row["interval"], row["features"])
                for point in needed.get(key, ()):
                    if point in selected or point.domain == native_domain:
                        continue

                    # Keep the observed duration on its host interval even when the same call has device work.
                    ordinals, samples = groups.setdefault(point.domain, ({}, []))
                    ordinal = ordinals.setdefault(definition, len(ordinals))
                    samples.append(row | {"definition": ordinal, "observation": {"source": str(path), "row": index}})
                    selected.add(point)

        return [{"domain": demand.domains[key], "definitions": [demand.definitions[d] for d in defs],
                 "samples": samples, "unmeasured": {}} for key, (defs, samples) in groups.items()]
