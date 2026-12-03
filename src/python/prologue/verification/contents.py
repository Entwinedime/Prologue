"""Canonical action contents and order at corresponding named boundaries."""

import json
from collections import Counter, defaultdict
from collections.abc import Iterator, Sequence
from dataclasses import dataclass
from itertools import islice
from operator import itemgetter

from .causal import CausalIndex, ContextValues, EventId, Resource
from .common import FindingLedger, JsonObject


class ActionIdentity:
    @staticmethod
    def selected(index: int, scope: JsonObject) -> bool:
        return index != 0 and (scope["role"] == "segment" or scope["bindings"].get("action", False)
                               or (scope["parent"] == 0 and scope["role"] != "invocation"))

    @staticmethod
    def work_identity(work: JsonObject) -> JsonObject:
        return {"members": [{key: value for key, value in member.items() if key != "slot"}
                            for member in work.get("members", ())],
                "context": work.get("context"), "callers": work.get("callers", []),
                "continuation": work.get("continuation"), "observation_context": work.get("observation_context")}

    @classmethod
    def record(cls, scope: JsonObject, group: str) -> JsonObject:
        return {"group": group, "action": scope["role"], "parameters": scope["parameters"],
                "work": cls.work_identity(scope["work"])}

    @staticmethod
    def logical_key(record: JsonObject, contexts: ContextValues) -> str:
        work = {name: value for name, value in record["work"].items() if name != "observation_context"}
        return json.dumps(contexts.encode({**record, "work": work}), sort_keys=True)

    @classmethod
    def request_progress(cls, value: object) -> bool:
        match value:
            case {"id": _, "generated_tokens": _, "committed_tokens": _, "extend": _}:
                return True
            case {**fields}:
                return any(cls.request_progress(item) for item in fields.values())
            case [*items]:
                return any(cls.request_progress(item) for item in items)
        return False

    @classmethod
    def occurrence_anchored(cls, record: JsonObject) -> bool:
        work = record["work"]
        return record["action"] != "query" and (bool(work["members"]) or any(
            cls.request_progress(work["context"].get(name)) for name in ("request", "members", "left", "right")
        ))

    @staticmethod
    def group(graph: JsonObject, instance: str) -> str:
        entered = next(port["event"] for port in graph["scopes"][0]["ports"] if port["name"] == "call.enter")
        return f"{instance}/{graph['resources'][graph['events'][entered]['resource']]['rank']}"


class GraphContents:
    def __init__(self, graph: JsonObject) -> None:
        self.graph = graph
        self.children: dict[int | None, list[int]] = defaultdict(list)
        self.work: dict[int, list[JsonObject]] = defaultdict(list)
        self.events: list[JsonObject] = graph["events"]
        self.placements: dict[int, JsonObject] = {}
        self.pools: dict[str, str] = {}
        self.source_ids = {origins[0]: index for index, scope in enumerate(graph["scopes"])
                           if (origins := scope["bindings"].get("source_scopes"))}
        for index, scope in enumerate(graph["scopes"]):
            self.children[scope["parent"]].append(index)
        for piece in graph["work"]:
            self.work[piece["scope"]].append(piece)

    def bind_pipeline_placements(self, raw: JsonObject) -> None:
        contexts = {}
        queries = {row["scope"]: row["point"] for row in raw["state_queries"] if row["kind"] == "event"}
        for scope in raw["scopes"]:
            producer = scope["work"].get("context", {}).get("producer", {})
            if "pipeline" in producer:
                if scope["id"] in queries:
                    contexts[queries[scope["id"]]] = producer["pipeline"]
                contexts.update({port["point"]: producer["pipeline"] for port in scope["ports"]
                                 if port["use"] == "signal" and port["direction"] == "input" and "point" in port})

        # A completion retains its producer's pipeline position across subsequent waits.
        for scope in raw["scopes"]:
            if scope["role"] not in {"launch", "output_skip"}:
                continue
            for port in scope["ports"]:
                if port["name"] == "completion" and port["direction"] == "output" and port.get("point") in contexts:
                    self.placements[self.source_ids[scope["id"]]] = contexts[port["point"]]

        scopes = self.graph["scopes"]
        for index, scope in enumerate(scopes):
            if scope["role"] not in {"output_prepare", "host_read"}:
                continue
            for port in scope["ports"]:
                if (port["name"], port["direction"]) != ("next_token_ids", "input"):
                    continue
                writer = port["tensor"]["writer"]
                while writer is not None:
                    owner = scopes[writer]
                    placement = self.placements.get(writer, owner["work"].get("context", {}).get("pipeline"))
                    if placement is not None:
                        self.placements[index] = placement
                        if scope["role"] == "host_read":
                            self.placements[scope["parent"]] = placement
                        break
                    writer = owner["parent"]

    def observed_pools(self, raw: JsonObject, registered_ranks: dict[str, int], groups: dict[int, str]) -> None:
        targets = sorted({registered_ranks[scope["native_transfer"]["session"]]
                          for scope in raw["scopes"] if "native_transfer" in scope})
        self.pools = {f"destination/{index}": groups[rank] for index, rank in enumerate(targets)}

    def record(self, index: int, group: str) -> JsonObject:
        record = ActionIdentity.record(self.graph["scopes"][index], group)
        owner: int | None = index
        work = record["work"]
        while work["observation_context"] is None and owner is not None:
            if owner in self.placements:
                work["observation_context"] = {"pipeline": self.placements[owner]}
            owner = self.graph["scopes"][owner]["parent"]
        return record

    def paths(self, root: int) -> dict[int, str]:
        paths, pending = {root: "root"}, [root]
        for index in pending:
            children = self.children[index]
            paths.update((scope, f"{paths[index]}/{child}") for child, scope in enumerate(children))
            pending.extend(children)
        return paths

    def resource(self, index: int) -> JsonObject:
        return {name: self.graph["resources"][index][name] for name in ("kind", "role", "rank", "serial")}

    @staticmethod
    def ports(scope: JsonObject) -> list[JsonObject]:
        return sorted((port for port in scope["ports"] if not port["name"].startswith(
            ("resource.enter/", "resource.exit/"))), key=itemgetter("name", "direction"))

    def snapshot(self, root: int, group: str) -> dict[str, JsonObject]:
        graph, paths = self.graph, self.paths(root)
        versions, channel_origins = {}, {}
        for index in paths:
            scope = graph["scopes"][index]
            for port in self.ports(scope):
                if port["use"] == "data" and (tensor := port.get("tensor")):
                    storage, version = tensor["storage"], tensor["version"]
                    versions[storage] = min(versions.get(storage, version), version)
            if comm := scope.get("communication"):
                channel, order = comm["channel"], comm["order"]
                channel_origins[channel] = min(channel_origins.get(channel, order), order)

        storages, resources, channels, result = {}, {}, {}, {}
        for index, path in paths.items():
            scope = graph["scopes"][index]
            contents = {name: scope[name] for name in ("role", "site", "implementation", "parameters")}
            contents["weights"] = scope["bindings"].get("weights")
            if index != root and (row := scope.get("row_call")):
                contents["row_call"] = {**row, "request": scope["work"]["members"][0]["id"]}
            ports = contents["ports"] = {}
            for port in self.ports(scope):
                lane = self.events[port["event"]]["resource"]
                boundary = {"use": port["use"], "relation": port["relation"], "rendezvous": "rendezvous" in port}
                boundary["resource"] = self.resource(lane) | {"alias": resources.setdefault(lane, len(resources))}
                if wait := port.get("wait"):
                    lane = wait["resource"]
                    alias = resources.setdefault(lane, len(resources))
                    boundary["wait_resource"] = self.resource(lane) | {"alias": alias}
                if tensor := port.get("tensor"):
                    geometry = boundary["tensor"] = {"dtype": tensor["dtype"], "shape": tensor["shape"]}
                    if packing := tensor.get("packing"):
                        geometry["packing"] = {key: packing[key] for key in ("table", "slices")}
                    if port["use"] == "data":
                        storage = tensor["storage"]
                        geometry.update(storage_alias=storages.setdefault(storage, len(storages)),
                                        version=tensor["version"] - versions[storage], buffer=tensor["buffer"],
                                        writer=paths.get(tensor["writer"], "external"),
                                        allocation=paths.get(tensor["allocation"], "external"))
                ports[f"{port['direction']}:{port['name']}"] = boundary

            for field in ("kv_accesses", "slot_accesses"):
                accesses = contents[field] = []
                for access in scope[field]:
                    pool = access["pool"]
                    value = {key: val for key, val in access.items() if key not in {"start", "finish", "rule", "pool"}}
                    accesses.append(value | {"pool": group if pool == "local" else self.pools.get(pool, pool)})

            comm = scope.get("communication")
            if comm:
                channel = comm["channel"]
                comm = {key: value for key, value in comm.items() if key not in {"agreements", "ordered_service"}}
                comm["channel"] = channels.setdefault(channel, len(channels))
                comm["order"] -= channel_origins[channel]
            contents["communication"] = comm

            services = ({"kind": item["kind"], "resource": self.resource(item["resource"])}
                        | {key: item[key] for key in item.keys() & {"copy"}} for item in self.work[index])
            contents["work"] = dict(Counter(json.dumps(service, sort_keys=True) for service in services))
            result[path] = contents
        return result

    @classmethod
    def value_differences(cls, native: object, predicted: object, path: str = "") -> Iterator[JsonObject]:
        if isinstance(native, dict) and isinstance(predicted, dict):
            for key in sorted(native.keys() | predicted.keys()):
                if key in native and key in predicted:
                    yield from cls.value_differences(native[key], predicted[key], f"{path}/{key}")
                else:
                    yield {"field": f"{path}/{key}", "native": native.get(key), "predicted": predicted.get(key)}
        elif native != predicted:
            yield {"field": path, "native": native, "predicted": predicted}

    @classmethod
    def differences(cls, native: dict[str, JsonObject], predicted: dict[str, JsonObject],
                    limit: int = 3) -> Iterator[tuple[str, JsonObject]]:
        for path in sorted(native.keys() ^ predicted.keys()):
            yield "scope_tree", {"scope": path, "native": path in native, "predicted": path in predicted}
        for path in sorted(native.keys() & predicted.keys()):
            for field in sorted(native[path].keys() | predicted[path].keys()):
                expected, actual = native[path].get(field), predicted[path].get(field)
                if expected != actual:
                    changes = cls.value_differences(expected, actual)
                    yield field, {"scope": path, "changes": list(islice(changes, limit))}


@dataclass(frozen=True, slots=True)
class RankedBoundaries:
    events: dict[str, EventId]
    work: list[tuple[tuple[str, str, int], EventId, EventId]]
    resources: dict[int, Resource]


class ActionBoundaries:
    def __init__(self, contents: GraphContents, root: int, event_ids: Sequence[int] | None = None) -> None:
        graph, paths = contents.graph, contents.paths(root)
        self.ids = range(len(graph["events"])) if event_ids is None else event_ids
        self.events: dict[str, int] = {}
        aliases: dict[int, int] = {}
        for index, path in paths.items():
            scope = graph["scopes"][index]
            for port in contents.ports(scope):
                name = f"{path}/{port['direction']}:{port['name']}"
                self.events[name] = event = port["event"]
                resource = contents.events[event]["resource"]
                aliases.setdefault(resource, len(aliases))
                if wait := port.get("wait"):
                    self.events[name + "/wait.begin"] = wait["begin"]
                    aliases.setdefault(wait["resource"], len(aliases))
                if "rendezvous" in port:
                    self.events[name + "/rendezvous"] = port["rendezvous"]
            self.events.update({f"{path}/{field}/{position}/{side}": access[side]
                                for field in ("kv_accesses", "slot_accesses")
                                for position, access in enumerate(scope[field]) for side in ("start", "finish")})

        self.work = [((path, work["kind"], work["resource"]), work["start"], work["finish"])
                     for index, path in paths.items() for work in contents.work[index]]
        self.resources = {
            lane: (*itemgetter("kind", "role", "rank", "serial")(graph["resources"][lane]), aliases.get(lane))
            for lane in {key[2] for key, _, _ in self.work}
        }

    def ranked(self, rank: int | None = None) -> RankedBoundaries:
        def address(event: int) -> EventId:
            return self.ids[event] if rank is None else (rank, self.ids[event])
        return RankedBoundaries({name: address(event) for name, event in self.events.items()},
                                [(key, address(start), address(finish)) for key, start, finish in self.work],
                                self.resources)


def compare_boundary_order(actual: CausalIndex, predicted: CausalIndex,
                           actions: list[tuple[JsonObject, RankedBoundaries, RankedBoundaries]],
                           contexts: ContextValues, ledger: FindingLedger) -> dict[str, int]:
    labels: dict[tuple[EventId, EventId], tuple[JsonObject, str]] = {}
    counts: Counter[str] = Counter()
    for identity, native, estimate in actions:
        if native.events.keys() != estimate.events.keys():
            ledger.add("ordering_evidence", identity, {"reason": "action boundary sets differ"})
            continue
        for name, source in native.events.items():
            labels.setdefault((source, estimate.events[name]), (identity, name))
        counts["boundaries_compared"] += len(native.events)

    pairs, names = list(labels), list(labels.values())
    counts["paired_events"] = len(pairs)
    left: set[EventId] = set()
    right: set[EventId] = set()
    for (source, target), (identity, name) in labels.items():
        if source in left or target in right:
            ledger.add("action_order_alias", identity, {"boundary": name, "native": source, "predicted": target})
        left.add(source)
        right.add(target)
    if ledger.counts["action_order_alias"] or ledger.counts["ordering_evidence"]:
        return dict(counts)

    graphs = actual, predicted
    projections = [graph.projected([pair[side] for pair in pairs]) for side, graph in enumerate(graphs)]
    for side, kind in enumerate(("missing_order", "extra_order")):
        graph, other = projections[side], projections[1 - side]
        for start, targets in graph.next.items():
            for end in targets:
                if other.reaches(start, end):
                    continue
                source, target = int(start), int(end)
                identity, name = names[target]
                source_identity, source_name = names[source]
                detail = {"source": {"work": source_identity, "boundary": source_name}, "boundary": name,
                          "opposite_order_reversed": other.reaches(end, start)}
                if not counts[kind]:
                    detail["witness"] = graphs[side].witness(pairs[source][side], pairs[target][side])
                ledger.add(kind, identity, detail)
                counts[kind] += 1
    return dict(counts)
