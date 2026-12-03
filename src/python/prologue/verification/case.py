"""Load native action, ingress, and cross-worker causal evidence."""

from collections import defaultdict
from collections.abc import Iterator
from dataclasses import dataclass
from itertools import count
from pathlib import Path
from typing import Self, TypeAlias

from prologue.common.capture import CapturedWorkers
from prologue.common.io import read_json
from prologue.common.timing import DeviceCalibration
from prologue.host.acquisition.recording import PublishedCapture
from prologue.integrations.runtimes.pytorch.shared import CpuTransfer

from .causal import CausalIndex, EventId, Relation
from .common import JsonObject, RecordedSubmissions, ReferenceRecording
from .contents import ActionIdentity, GraphContents

Address: TypeAlias = tuple[int, int]
CpuKey: TypeAlias = tuple[str, int, int, int, int]
Dependency: TypeAlias = tuple[EventId, EventId, Relation]


@dataclass(frozen=True, slots=True)
class NativeCpuCall:
    key: CpuKey
    phase: str
    entered: Address
    posted: Address | None
    returned: Address
    execution: JsonObject

    def identity(self) -> JsonObject:
        work = self.execution["work"]
        context = work["context"]
        normalized = {**context, "cpu_transfer": CpuTransfer.identity(context["cpu_transfer"])}
        return {"operation": self.execution["operation"],
                "work": ActionIdentity.work_identity({**work, "context": normalized})}

    def source(self) -> JsonObject:
        return {"post": list(self.key), "phase": self.phase}


@dataclass(frozen=True, slots=True)
class CpuEndpoint:
    posted: Address
    consumed: Address | None
    completion: tuple[int, int] | None


@dataclass(frozen=True, slots=True)
class MeasuredInput:
    identity: JsonObject
    begin: int
    end: int


@dataclass(frozen=True, slots=True)
class NativeRank:
    contents: GraphContents
    identities: dict[int, JsonObject]
    dependencies: CausalIndex


def port_event(scope: JsonObject, name: str) -> int:
    return next(port["event"] for port in scope["ports"] if port["name"] == name)


class NativeCase:
    @classmethod
    def load(cls, capture: Path, graphs: Path) -> Self:
        capture = PublishedCapture(capture).source if (capture / "execution.json").is_file() else capture
        return cls(capture, graphs, read_json(capture / "capture.json")["instances"])

    def __init__(self, capture: Path, graphs: Path, instances: list[JsonObject]) -> None:
        self.capture, self.graphs, self.instances = capture, graphs, instances
        workers = CapturedWorkers(instances)
        if not workers.joint_execution:
            raise ValueError("structure verification requires a joint native capture")
        self.groups = {rank: f"{owner}/{rank}" for rank, owner in workers.owners.items()}
        self.sessions = ReferenceRecording.sessions(capture, instances)
        submissions = RecordedSubmissions.read(capture, self.sessions)
        self.origin_ns, = {entry.origin_ns for entry in submissions}
        raw_by_rank = {rank: read_json(capture / f"rank-{rank}.json") for rank in workers.observed}
        self.clocks = {rank: DeviceCalibration(raw["device_clock"]) for rank, raw in raw_by_rank.items()}
        self.sources: dict[int, NativeRank] = {}
        self.native_outputs: dict[tuple[str, int], JsonObject] = {}
        self.native_queries: dict[tuple[str, int], object] = {}
        self.ingress_rounds: dict[str, list[JsonObject]] = {}
        self.native_input_reads: dict[str, list[MeasuredInput]] = defaultdict(list)
        self.cpu_calls: dict[int, list[NativeCpuCall]] = defaultdict(list)
        self.cpu_messages: dict[CpuKey, dict[int, CpuEndpoint]] = defaultdict(dict)
        self.cpu_times: dict[Address, int] = {}
        self.pd_notifications: list[MeasuredInput] = []

        for instance, delivery in zip(instances, submissions, strict=True):
            for rank in instance["observed_roles"]:
                raw, graph = raw_by_rank[rank], read_json(graphs / f"{rank}-graph.json")
                contents, group = GraphContents(graph), self.groups[rank]
                contents.bind_pipeline_placements(raw)
                identities = {index: contents.record(index, group) for index, scope in enumerate(graph["scopes"])
                              if ActionIdentity.selected(index, scope)}
                self.sources[rank] = NativeRank(contents, identities, CausalIndex.observed(graph))
                self.record_values(raw, contents, group, instance["mode"])

                if raw["request_ingress"]:
                    self.ingress_rounds[instance["id"]] = delivery.receives(raw["request_ingress"])
                    received: set[str] = set()
                    for row in raw["request_input_attempts"]:
                        identity = {"instance": instance["id"], "context": row["context"], "received": sorted(received)}
                        self.native_input_reads[group].append(
                            MeasuredInput(identity, row["begin_raw_ns"], row["received_raw_ns"]))
                        received.update(delivery.aliases[name] for name in row["requests"])

        links = [*self.communication_links(workers.owners), *self.pd_links(raw_by_rank)]
        for rank, evidence in self.sources.items():
            protocol = capture / f"protocol/rank-{rank}.json"
            if protocol.is_file():
                links.extend(self.cpu_links(rank, evidence.contents.graph, read_json(protocol)["posts"]))
        links.extend((sender.posted, receiver.consumed, Relation.COMMUNICATION)
                     for peers in self.cpu_messages.values() if len(peers) == 2
                     for sender in peers.values() for receiver in peers.values()
                     if receiver.consumed is not None and sender.posted != receiver.consumed)
        graphs_by_rank = {rank: entry.dependencies for rank, entry in self.sources.items()}
        self.joint_graph = CausalIndex.joined(graphs_by_rank, links, self.cpu_times)

    def record_values(self, raw: JsonObject, contents: GraphContents, group: str, mode: str) -> None:
        self.native_outputs.update({
            (group, contents.source_ids[index]): {"progress": scope.get("effects", []),
                "publication": [] if mode == "prefill" else scope.get("publication", [])}
            for index, scope in enumerate(raw["scopes"]) if ActionIdentity.selected(index, scope)
        })
        self.native_queries.update({(group, contents.source_ids[q["scope"]]): q["result"]
                                    for q in raw["state_queries"] if q["kind"] != "clock"})

    def input_difference(self, source: JsonObject) -> str | None:
        for entry in self.sources.values():
            native = entry.contents.graph["environment"]["implementation"]
            if source["model"] != {"path": native["model"]["_name_or_path"],
                                   "dtype": native["dtype"].removeprefix("torch.")}:
                return "model"
        return ReferenceRecording.session_difference(source, self.instances, self.sessions)

    def communication_links(self, owners: dict[int, str]) -> Iterator[Dependency]:
        channels: dict[tuple[str, str], dict[int, list[int]]] = defaultdict(lambda: defaultdict(list))
        for rank, entry in self.sources.items():
            for index, scope in enumerate(entry.contents.graph["scopes"]):
                if comm := scope.get("communication"):
                    channels[owners[rank], comm["channel"]][rank].append(index)

        for peers in channels.values():
            ordered = {}
            for rank, indices in peers.items():
                entry = self.sources[rank]
                scopes = entry.contents.graph["scopes"]
                indices.sort(key=lambda i: (entry.dependencies.positions[port_event(scopes[i], "call.enter")],
                                            scopes[i]["communication"]["order"]))
                ordered[rank] = [self.communication_ports(entry.contents, i) for i in indices]

            for exchange in zip(*ordered.values(), strict=True):
                endpoints = dict(zip(ordered, exchange, strict=True))
                for rank, (_, complete, required) in endpoints.items():
                    for source in required:
                        yield (source, endpoints[source][0]), (rank, complete), Relation.COMMUNICATION

    @staticmethod
    def communication_ports(contents: GraphContents, index: int) -> tuple[int, int, list[int]]:
        scope = contents.graph["scopes"][index]
        required = scope["communication"]["required"]
        for work in contents.work[index]:
            if work["kind"] == "collective":
                return work["start"], work["finish"], required
        port = next(port for port in scope["ports"] if "rendezvous" in port)
        return port["rendezvous"], port["event"], required

    def pd_links(self, raw_by_rank: dict[int, JsonObject]) -> Iterator[Dependency]:
        entries = {row["parallel"]["rank"]: row["registration"]
                   for row in map(read_json, (self.capture / "kv-pools").glob("*.json"))}
        entries.update({rank: {"session": raw["kv_session"], "control_endpoint": raw["kv_endpoint"]}
                        for rank, raw in raw_by_rank.items() if raw["kv_session"] is not None})
        if not entries:
            return
        ranks = {row["session"]: rank for rank, row in entries.items()}
        addresses = {tuple(row["control_endpoint"]): rank for rank, row in entries.items()}
        services, required, reservations = defaultdict(set), defaultdict(set), defaultdict(set)

        for rank, raw in raw_by_rank.items():
            contents, group = self.sources[rank].contents, self.groups[rank]
            contents.observed_pools(raw, ranks, self.groups)
            for observed in raw["scopes"]:
                transfer, publication = observed.get("native_transfer"), observed.get("reservation_publication")
                if transfer or publication:
                    scope = contents.graph["scopes"][contents.source_ids[observed["id"]]]
                    if transfer:
                        member, = raw["scopes"][observed["submitted_by"]]["work"]["members"]
                        request = member["id"]
                        services[rank, request].add((rank, port_event(scope, "service.complete")))
                        required[ranks[transfer["session"]], request].add(rank)
                    else:
                        key = addresses[tuple(publication["target"])], publication["request"]
                        reservations[key].add((rank, port_event(scope, "reservation.ready")))

            windows: dict[tuple[str, int], tuple[int, int]] = {}
            for row in raw["protocol_states"]:
                for state in (2, 4):
                    if (row["before"] or 0) < state <= row["after"]:
                        begin, end = row["begin_raw_ns"], row["end_raw_ns"]
                        key = row["request"], state
                        lo, hi = windows.get(key, (begin, end))
                        windows[key] = max(lo, begin), min(hi, end)
            for (request, state), (begin, end) in sorted(windows.items()):
                if state == 4 or (rank, request) in services:
                    identity = {"group": group, "name": "kv_ready" if state == 2 else "kv_success",
                                "work": {"request": request}}
                    self.pd_notifications.append(MeasuredInput(identity, begin, end))
            for row in raw["reservation_receipts"]:
                identity = {"group": group, "name": "kv_reservation_received",
                            "work": {"request": row["request"], "publisher": self.groups[ranks[row["session"]]]}}
                self.pd_notifications.append(MeasuredInput(identity, row["received_raw_ns"], row["received_raw_ns"]))

        for rank, raw in raw_by_rank.items():
            contents = self.sources[rank].contents
            for query in raw["state_queries"]:
                if query["kind"] == "transport" and query["result"] >= 2:
                    observed = raw["scopes"][query["scope"]]
                    request = observed["work"]["context"]["request"]["id"]
                    scope = contents.graph["scopes"][contents.source_ids[query["scope"]]]
                    target = rank, port_event(scope, "call.return")
                    yield from ((source, target, Relation.OBSERVATION) for source in reservations[rank, request])
                    if query["result"] == 4:
                        sources = required[rank, request] | {rank}
                        yield from ((source, target, Relation.OBSERVATION)
                                    for sender in sources for source in services[sender, request])

    def cpu_links(self, rank: int, graph: JsonObject, posts: list[JsonObject]) -> Iterator[Dependency]:
        threads: dict[int, dict[int, list[Address]]] = defaultdict(lambda: defaultdict(list))
        edges: list[Dependency] = []
        ordinals = count(-1, -1)

        def point(time_ns: int) -> Address:
            address = rank, next(ordinals)
            self.cpu_times[address] = time_ns
            return address

        def call(key: CpuKey, phase: str, interval: JsonObject, transport: JsonObject | None = None) -> NativeCpuCall:
            thread = threads[interval["thread"]]
            entered, returned = (point(interval[f"{side}_raw_ns"]) for side in ("begin", "end"))
            for side, event in (("begin", entered), ("end", returned)):
                thread[interval[f"{side}_counter"]].append(event)
            posted = None if transport is None else point(transport["post_raw_ns"])
            edges.append((entered, posted or returned, Relation.CONTROL))
            if posted is not None:
                edges.append((posted, returned, Relation.CONTROL))
            result = NativeCpuCall(key, phase, entered, posted, returned, interval["execution"])
            if result.execution["in_flow"]:
                self.cpu_calls[rank].append(result)
            return result

        for event, node in enumerate(graph["events"]):
            resource = graph["resources"][node["resource"]]
            if resource["kind"] == "thread":
                thread = int(resource["identity"].removeprefix("thread/"))
                threads[thread][graph["evidence"]["events"][event]["order"]].append((rank, event))

        for post in posts:
            channel, sender, receiver, tag, position = post["key"]
            key = channel, sender, receiver, tag, position
            transport = post.get("transport")
            posting = call(key, "post", post["interval"], transport)
            returned = None
            if consumed := post["consumed"]:
                returned = posting.returned
                if post["operation"] in {"isend", "irecv"}:
                    wait = call(key, "wait", consumed)
                    edges.append((returned, wait.entered, Relation.CONTROL))
                    returned = wait.returned
            completion = transport["completion_raw_ns"] if transport is not None else None
            self.cpu_messages[key][rank] = CpuEndpoint(posting.posted or posting.entered, returned, completion)

        yield from edges
        for thread in threads.values():
            previous: list[Address] = []
            for _, current in sorted(thread.items()):
                yield from ((source, target, Relation.CONTROL) for source in previous for target in current)
                previous = current
