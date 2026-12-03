"""Extract device and transport services with their original physical observation coverage."""

from collections import Counter
from collections.abc import Iterator, Sequence
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Self

from prologue.common.capture import CapturedWorkers, JsonObject
from prologue.common.cost import ServiceSamples, WorkCatalog, cost_features
from prologue.common.io import read_json, write_json
from prologue.host.acquisition.options import DeviceSampleOptions
from prologue.host.acquisition.recording import PublishedCapture, SessionCapture
from prologue.host.libraries.release import asset_path
from prologue.host.runtime.docker import ModelingProcess
from prologue.integrations.frameworks.sglang.shared.lowering import SourceLayout
from prologue.integrations.platforms.ascend.analysis.commands import tensor_layouts
from prologue.integrations.platforms.ascend.analysis.observation import AscendObservation
from prologue.integrations.platforms.ascend.host.collectives import CollectiveServices
from prologue.integrations.platforms.ascend.host.services import AscendTransportProfile, ObservedServices

from .contracts import WorkerDomain, scheduler_batch_rule
from .host_calls import PdNotificationSamples


class CostSamples:
    batch_rule = scheduler_batch_rule

    def __init__(self, production: Path, projection: Path | None, ranks: Sequence[int]) -> None:
        self.production = production.resolve()
        root = projection or production
        inputs = read_json(root / "production.json")["inputs"]
        self.recording = PublishedCapture.from_source(Path(inputs["capture_path"]))

        workers = CapturedWorkers(inputs["capture"]["instances"])
        observed = workers.observed

        self.work = root / "work"
        self.joint = workers.joint_execution
        self.facts = {rank: self.read_facts(rank) for rank in ranks} if self.joint else {}
        self.collectives = self.notifications = None

        if self.joint:
            measured = [body["measurements"] for body in self.facts.values()]
            collective = any(row["collectives"] for row in measured)
            pd = any("pd_protocol" in row for row in measured)

            # A measurement between workers needs its peers from the same execution.
            if collective or pd:
                self.facts.update((rank, self.read_facts(rank)) for rank in observed if rank not in self.facts)
            self.sources = dict.fromkeys(self.facts, self.recording.source)
            if collective:
                self.collectives = CollectiveServices(self.facts, self.sources, ranks)

            if pd:
                peers = {rank: body["measurements"]["pd_protocol"] for rank, body in self.facts.items()}
                self.notifications = PdNotificationSamples(peers)

    def read_facts(self, rank: int) -> JsonObject:
        return read_json(self.work / f"{rank}-facts.json")

    @classmethod
    def export(cls, arguments: DeviceSampleOptions) -> None:
        jobs = tuple(zip(arguments.rank, arguments.work_identities, arguments.output, strict=True))
        ranks = arguments.rank
        if len(set(ranks)) != len(jobs) or len({path.resolve() for _, _, path in jobs}) != len(jobs):
            raise ValueError("cost sample exports require distinct ranks and output paths")

        source = cls(arguments.production, arguments.projection, ranks)
        if arguments.transport_only and source.collectives is None and source.notifications is None:
            raise ValueError("transport export requires a joint physical observation of the peer group")

        for rank, identities, path in jobs:
            catalog = WorkCatalog(source.work / f"{rank}-graph.json", identities)
            report = source.measure(rank, catalog, transport_only=arguments.transport_only)
            write_json(path, report, replace=False)

    @classmethod
    def structural_rank(cls, recording: PublishedCapture) -> int | None:
        batch = recording.inputs["job"].get("batch")

        # A paired CPU probe also contains one independently observed device cut at this shape.
        if batch is not None and ("probes" in recording.manifest or recording.inputs["rule"] == cls.batch_rule):
            return batch.get("rank", 0)
        return None

    @classmethod
    def product(cls, recording: PublishedCapture, query: JsonObject) -> str | None:
        rank = WorkerDomain.rank(query["domain"])
        if query["work"] in {"device", "transfer"}:
            if cls.structural_rank(recording) == rank:
                return "derived/device-services"
            return None

        observed = {int(actor) for actor in recording.manifest.get("workers", {"0": "."})}
        peers = query["features"].get("transport", {}).get("members", ())
        physical = recording.inputs["deployment"].get("acquisition_mode", "full") == "full"
        peer_run = "peer_ranks" in recording.inputs["job"].get("batch", {})

        if (query["work"] == "collective" and physical and peer_run and rank in observed
                and len(peers) > 1 and observed.issuperset(peers)):
            return f"derived/peer-service-{rank}"
        return None

    @classmethod
    def extract(
        cls, session: Path, recording: PublishedCapture, queries: Sequence[JsonObject], model: ModelingProcess,
        workspace: Path,
    ) -> JsonObject:
        if queries[0]["work"] != "collective":
            return cls.batch(session, model, workspace, recording=recording)

        with TemporaryDirectory(dir=workspace) as scratch:
            (_, report), = cls.transport(recording, queries, model, Path(scratch))
        return report | {"acquisition_rule": recording.inputs["rule"], "native_recordings": [recording.attempt_id]}

    @classmethod
    def batch(
        cls, session: Path, model: ModelingProcess, workspace: Path, *, recording: PublishedCapture | None = None,
    ) -> JsonObject:
        recording = recording or SessionCapture(session)
        rank = cls.structural_rank(recording)
        worker = WorkerCapture(recording, rank, "structure" if "probes" in recording.manifest else None)
        services, _ = cls.worker_services(worker, model, workspace)
        return services | {"acquisition_rule": recording.inputs["rule"], "native_recordings": [recording.attempt_id]}

    @classmethod
    def worker_services(
        cls, worker: "WorkerCapture", model: ModelingProcess, workspace: Path,
    ) -> tuple[JsonObject, str]:

        # Timing and the graph have one source. A staged rank cannot measure service between peers.
        facts, catalog = worker.measure(model, workspace)
        asset = BatchReadback.observed_asset(worker.read("boundary"))
        return cls.worker_table(facts, catalog), asset

    @classmethod
    def worker_table(cls, facts: JsonObject, catalog: WorkCatalog) -> JsonObject:
        services = ObservedServices(catalog.graph, facts, {}, physical_peers=False)
        samples, absent = cls.local_samples(catalog, services)
        return samples.document(absent)

    @classmethod
    def device_support(cls, facts: JsonObject, catalog: WorkCatalog) -> dict[str, JsonObject]:
        table = cls.worker_table(facts, catalog)
        return {"samples/device.json": table} if table["samples"] else {}

    @classmethod
    def transport(
        cls, recording: PublishedCapture, queries: Sequence[JsonObject], model: ModelingProcess, directory: Path,
    ) -> Iterator[tuple[int, JsonObject]]:
        sources = {worker.rank: worker.source for worker in WorkerCapture.observed(recording)}
        traces = {rank: path / "sdk/trace.json" for rank, path in sources.items()}
        ranks = {WorkerDomain.rank(query["domain"]) for query in queries}
        peers = {actor: WorkerCapture.observed_facts(source, actor, traces[actor]) for actor, source in sources.items()}
        clocks = CollectiveServices(peers, sources, sorted(ranks))

        for rank in sorted(ranks):
            worker = directory / str(rank)
            worker.mkdir()
            catalog = WorkerCapture.project_work(peers[rank], model, worker)
            services = ObservedServices(catalog.graph, peers[rank], clocks.samples[rank], physical_peers=True)
            origin = {"native_recording": recording.attempt_id, "rank": rank}
            profile = AscendTransportProfile(sources, peers, traces[rank], origin,
                                                recording.inputs["image"], recording.inputs["deployment"])
            samples, absent = profile.samples(catalog, services)
            report = samples.document(absent) | {"transport_profile": profile.qualification}

            if conflicts := clocks.notification_conflicts[rank]:
                report["collective_notification_conflicts"] = conflicts
            yield rank, report

    def measure(self, rank: int, catalog: WorkCatalog, *, transport_only: bool = False) -> JsonObject:
        observation = {"production": str(self.production), "rank": rank}
        facts = self.facts[rank] if self.joint else self.read_facts(rank)
        collective_services = self.collectives.samples[rank] if self.collectives is not None else {}
        services = ObservedServices(
            catalog.graph, facts, collective_services, physical_peers=self.joint
        )
        notifications = list(self.notifications.intervals(rank)) if self.notifications is not None else []

        if transport_only:
            profile = AscendTransportProfile(self.sources, self.facts,
                        self.work / f"{rank}-sdk/trace.json", observation,
                        self.recording.inputs["image"], self.recording.inputs["deployment"])

            samples, absent = profile.samples(catalog, services)
            provenance = {"transport_profile": profile.qualification}
        else:
            samples, absent = self.local_samples(catalog, services)
            provenance = {"observation": observation}

        for measured in notifications:
            span = measured["duration_bounds_ns"]
            if span is None:
                absent["notification"] += 1
                continue

            features = cost_features({"parameter.dependencies": measured["dependencies"]})
            samples.add_external({"operation": measured["operation"]}, "transfer", features, sum(span) // 2)

        report = {**samples.document(absent), **provenance, "native_recordings": [self.recording.attempt_id]}
        if notifications:
            report["notification_measurements"] = notifications
        if self.collectives is not None and (conflicts := self.collectives.notification_conflicts[rank]):
            report["collective_notification_conflicts"] = conflicts

        return report

    @staticmethod
    def local_samples(catalog: WorkCatalog, services: ObservedServices) -> tuple[ServiceSamples, Counter[str]]:
        samples, absent = ServiceSamples(catalog.domain, catalog.definitions), Counter()
        for piece, definition, interval, features in catalog:
            duration, copy, collective = services.service(piece)
            if duration is None:
                absent[piece["kind"]] += 1
            elif collective is not None and "transport" not in features:
                absent["undeclared_peer_operand"] += 1
            elif "copy" in piece:
                # Operand-ready timing comes from the isolated copy probe.
                absent["requires_ready_operand_timing"] += 1
            else:
                samples.add(definition, interval, features, duration, copy, collective)

        return samples, absent


class WorkerCapture:
    def __init__(
        self, recording: PublishedCapture, rank: int, part: str | None = None, *, cut: str | None = None,
    ) -> None:
        self.recording, self.rank = recording, rank
        self.job = recording.inputs["job"]
        self.source, self.manifest = recording.source, recording.manifest
        if cut is not None:
            self.descend("calibration", cut)
            self.job = self.job.copy()
            self.job["batch"] = self.job.pop("calibration")[cut]
        if part is not None:
            self.descend("probes", part)
        if "workers" in self.manifest:
            self.descend("workers", str(rank))

    def descend(self, group: str, key: str) -> None:
        self.source = asset_path(self.source, self.manifest[group][key])
        self.manifest = read_json(self.source / "capture.json")

    @classmethod
    def observed(cls, recording: PublishedCapture) -> list[Self]:
        return [cls(recording, int(rank)) for rank in recording.manifest.get("workers", {"0": "."})]

    def read(self, part: str) -> JsonObject:
        return read_json(asset_path(self.source, self.manifest[part]))

    @staticmethod
    def observed_facts(source: Path, rank: int, trace: Path) -> JsonObject:
        raw = read_json(source / f"rank-{rank}.json")
        raw["scopes"] = SourceLayout(raw["environment"], tensor_layouts).lower(raw["scopes"])
        return AscendObservation(source, rank, raw, trace, evidence=True).document()

    @staticmethod
    def project_work(facts: JsonObject, model: ModelingProcess, directory: Path) -> WorkCatalog:
        native, graph, work = (directory / name for name in ("facts.json", "graph.json", "work.json"))
        write_json(native, facts)
        model.run_model("project", graph, native, options=("--evidence",))
        model.run_model("work-identities", work, graph)
        return WorkCatalog(graph, work)

    def catalog(self, model: ModelingProcess, directory: Path) -> tuple[JsonObject, WorkCatalog]:
        facts = self.observed_facts(self.source, self.rank, self.source / "sdk/trace.json")
        return facts, self.project_work(facts, model, directory)

    def measure(self, model: ModelingProcess, workspace: Path) -> tuple[JsonObject, WorkCatalog]:
        with TemporaryDirectory(dir=workspace) as scratch:
            return self.catalog(model, Path(scratch))


class BatchReadback:
    @staticmethod
    def observed_asset(boundary: JsonObject) -> str:
        return "structure/model.json" if "output" in boundary else "structure/host.json"

    @staticmethod
    def geometry(members: list[JsonObject]) -> list[JsonObject]:
        return [{key: member[key] for key in ("id", "phase", "context_tokens", "new_tokens")} for member in members]
