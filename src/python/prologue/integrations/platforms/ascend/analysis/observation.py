"""Project the recorded rank into work, ports and qualified causal dependencies."""

from bisect import bisect_left, bisect_right
from collections import Counter, defaultdict
from pathlib import Path
from typing import Any

from prologue.integrations.platforms.ascend.analysis.trace import (
    AscendTrace,
)

from .commands import span_references
from .queue_dependencies import QueueDependencies
from .spans import ObservedSpans


def trim_device_boundaries(result: dict, device_spans: dict[int, int]) -> None:
    """Retain actual work and referenced fences inside the observed device markers."""

    spans, resources, scopes = (result[key] for key in ("spans", "resources", "scopes"))
    anchors = list(span_references(result))
    references = Counter(anchor["span"] for anchor in anchors)
    device = set(device_spans.values())
    points = defaultdict(set)

    for identity, span in enumerate(spans):
        if identity not in device and resources[span["resource"]]["kind"] == "stream":
            points[span["resource"]].update((span["begin"], span["end"]))

    by_span = defaultdict(list)
    for anchor in {id(anchor): anchor for anchor in anchors}.values():
        identity, position = anchor["span"], anchor["order"]
        span = spans[identity]
        by_span[identity].append(anchor)

        # Interval endpoints come from observer records; interior native dependencies and explicit points remain.
        if resources[span["resource"]]["kind"] == "stream" and (
            identity not in device or span["begin"] < position < span["end"]
        ):
            points[span["resource"]].add(position)

    points = {resource: sorted(values) for resource, values in points.items()}
    for scope, span in device_spans.items():
        references[span] -= sum(
            port["name"] in {"device.enter", "device.complete"} for port in scopes[scope]["ports"]
        )

    discarded = set()
    for identity in device:
        span = spans[identity]
        begin, end = span["begin"], span["end"]
        positions = points.get(span["resource"], ())
        left, right = bisect_left(positions, begin), bisect_right(positions, end)
        bounds = [positions[left], positions[right - 1]] if left < right else []
        payload = resources[span["resource"]]["payload"]
        first = bisect_right(payload, begin, key=lambda interval: interval[1])
        last = bisect_left(payload, end, key=lambda interval: interval[0])

        if first < last:
            bounds.extend((max(begin, payload[first][0]), min(end, payload[last - 1][1])))
        if not bounds:
            if references[identity] == 0:
                discarded.add(identity)
            continue

        # Semantic device lifetime covers native work and required fences, not the observer's enclosing markers.
        span["begin"], span["end"] = min(bounds), max(bounds)
        if span["begin"] == span["end"]:
            span["kind"] = "boundary"
        for anchor in by_span[identity]:
            if anchor["order"] == begin:
                anchor["order"] = span["begin"]
            elif anchor["order"] == end:
                anchor["order"] = span["end"]

    if not discarded:
        return

    for scope in scopes:
        scope["ports"][:] = [port for port in scope["ports"] if port["at"]["span"] not in discarded]

    # Publication ends interpretation: remap every surviving reference, including shared anchor objects, once.
    positions = {
        old: new for new, old in enumerate(index for index in range(len(spans)) if index not in discarded)
    }
    anchors = {id(anchor): anchor for anchor in span_references(result)}

    for anchor in anchors.values():
        anchor["span"] = positions[anchor["span"]]
    result["spans"] = [span for index, span in enumerate(spans) if index not in discarded]


class ObservedPorts:
    """Project semantic ports onto the independently located invocation and completion boundaries."""

    def __init__(self, graph: ObservedSpans, queues: QueueDependencies) -> None:
        self.graph, self.queues = graph, queues
        self.signal_inputs = {}

    def call_ports(self) -> None:
        observed = []
        for scope, raw in enumerate(self.graph.raw["scopes"]):
            if scope == 0:
                continue
            host = self.graph.host.get(scope) if raw.get("device_only", False) else self.graph.host[scope]
            ports = self.graph.scopes[scope]["ports"]
            boundaries = (
                ("call.enter", host, "begin"),
                ("call.return", host, "end"),
                ("caller.return", self.graph.callers.get(scope), "end"),
                ("service.complete", self.graph.services.get(scope), "end"),
                ("device.enter", self.graph.device.get(scope), "begin"),
                ("device.complete", self.graph.device.get(scope), "end"),
            )

            for name, span, side in boundaries:
                if span is not None:
                    direction = "input" if side == "begin" else "output"
                    ports.append({
                        "name": name,
                        "direction": direction,
                        "use": "control",
                        "relation": "control",
                        "at": self.graph.endpoint(span, side),
                    })

            if "communication" in raw:
                span = self.graph.device[scope] if "device_entry" in raw else host
                completion = (
                    self.graph.work_end(scope) if raw.get("asynchronous", False) else self.graph.endpoint(span, "end")
                )
                ports.append({
                    "name": "communication.complete",
                    "direction": "output",
                    "use": "control",
                    "relation": "communication",
                    "at": completion,
                    "rendezvous": self.graph.endpoint(span, "begin"),
                })

            for port in raw["ports"]:
                if port["use"] == "signal":
                    self.signal_port(scope, raw, port, ports, host)
                    continue

                side, converted = self.tensor_port(scope, raw, port, host)
                ports.append(converted)
                if port["tensor"] is not None and port["use"] not in {"state", "metadata"}:
                    observed.append((getattr(self.graph.trace.scopes[scope], side), scope, converted))

        self.data_dependencies(observed)

    def signal_port(self, scope: int, raw: dict, port: dict, ports: list[dict], host: int) -> None:
        graph = self.graph
        direction = port["direction"]
        if "boundary" in port:
            boundary = port["boundary"]
            interval, owner, side = (boundary[key] for key in ("interval", "scope", "side"))
            span = {"call": graph.host, "device": graph.device, "service": graph.services}[interval][owner]
            signal, at = f"scope/{owner}/{interval}/{side}", graph.endpoint(span, side)
        elif (producer := port.get("producer")) in graph.peer_services:
            signal = f"work/{producer}"
            at = completed = graph.work_end(producer)
            if direction == "input":
                entered, returned = (graph.trace.device_points[raw[f"device_{side}"]] for side in ("entry", "return"))

                # Only the return marker joins work submitted before this host call.
                graph.staged_boundary(scope, entered)
                at = graph.staged_boundary(scope, returned)
                graph.edge(graph.endpoint(host, "begin"), at, "control")
                graph.edge(completed, at, "signal")
        else:
            task = (graph.work_completions[producer] if "producer" in port
                    else graph.streams.task(graph.trace.device_points[port["point"]].task))
            connection = task.source.record.connection_id
            if direction == "input":
                self.signal_inputs[scope, connection] = port["name"]
                return
            signal, at = f"event/{connection}", graph.task_anchor(task)
            self.queues.submission(task)

        ports.append({"name": port["name"], "direction": direction, "use": "signal", "relation": "signal",
                      "signal": signal, "at": at})

    def tensor_port(self, scope: int, raw: dict, port: dict, host: int) -> tuple[str, dict]:
        side = "end" if port["direction"] == "output" or port.get("at_return", False) else "begin"
        span = self.graph.device[scope] if port["use"] in {"device", "state"} else host
        tensor = port["tensor"]
        use = port["use"]

        if use in {"host", "device"}:
            use = "data" if tensor is not None else "control"
        elif use == "state":
            # Persistent buffer ports describe layout; state_accesses owns the actual read/write intervals.
            use = "metadata"

        relation = "data" if use == "data" else "control"
        converted = {
            "name": port["name"],
            "direction": port["direction"],
            "use": use,
            "relation": relation,
            "at": self.graph.endpoint(span, side),
        }

        if raw.get("asynchronous", False) and port["use"] == "device" and port["direction"] == "output":
            converted["at"] = self.graph.work_end(scope)
        if tensor is not None:
            converted["tensor"] = {
                name: tensor[name]
                for name in ("value", "storage", "version", "dtype", "shape", "writer", "allocation", "buffer")
            }
            converted["tensor"].update(
                (name, tensor[name]) for name in ("shape_rule", "packing") if name in tensor
            )
        return side, converted

    def data_dependencies(self, observed: list) -> None:
        # Only an already published version can feed another call; an enclosing writer's return is in the future.
        producers = {}
        for _, scope, port in sorted(observed, key=lambda item: item[0]):
            tensor = port["tensor"]
            key = tensor["storage"], tensor["version"]
            if port["direction"] == "output":
                producer, at = producers.setdefault(key, (scope, port["at"]))

                # A parent re-exports the child's ready value, not its own later completion. Siblings keep local ports.
                owner = producer
                while owner is not None and owner != scope:
                    owner = self.graph.scopes[owner]["parent"]
                if owner == scope:
                    port["at"] = at
            elif key in producers:
                self.graph.edge(producers[key][1], port["at"], "data")

    def state_accesses(self) -> None:
        for scope, raw in enumerate(self.graph.raw["scopes"]):
            for access in raw.get("state_accesses", []):
                spans = {"device": self.graph.device, "call": self.graph.host, "service": self.graph.services}[
                    access["interval"]
                ]
                field = {"kv": "kv_accesses", "slot": "slot_accesses"}[access["space"]]
                self.graph.scopes[scope][field].append(
                    {
                        **{name: value for name, value in access.items() if name != "interval"},
                        "start": self.graph.endpoint(spans[scope], "begin"),
                        "finish": self.graph.endpoint(spans[scope], "end"),
                    }
                )


class AscendObservation:
    """Compose device measurements and semantic capture into facts for the C++ graph projection."""

    def __init__(self, directory: Path, rank: int, raw: dict, trace: Path, *, evidence: bool) -> None:
        self.evidence = evidence
        (profile,) = (directory / "native" / f"rank-{rank}").glob("*_ascend_pt")
        native_trace = AscendTrace(profile, directory / "runtime", raw, trace, evidence=evidence)
        self.graph = ObservedSpans(rank, raw, native_trace, evidence=evidence)
        self.queues = QueueDependencies(self.graph)

    def name_streams(self, points: dict[int, str], waits: dict[int, dict[str, str]]) -> None:
        if not points and not waits:
            return
        trace = self.graph.trace
        declarations = [(trace.device_points[point].stream, role) for point, role in points.items()]
        observed = set()

        for native, recorded in trace.synchronizations:
            if native.record.api not in trace.stream_waits:
                continue
            owner = trace.owner(trace.origin(trace.native_api(native)))

            if owner not in waits:
                continue
            if recorded is None:
                raise ValueError("named stream wait has no native event generation")

            (task,) = trace.tasks[trace.native_api(recorded).record.connection_id]
            if (
                task.record.task_type != "EVENT_RECORD"
                or recorded.record.stream_status != 0
                or recorded.record.stream != task.stream
                or native.record.stream_status != 0
            ):
                raise ValueError("named stream wait changes its recorded producer stream")

            declarations.extend(
                ((task.stream, waits[owner]["source"]), (native.record.stream, waits[owner]["target"]))
            )
            observed.add(owner)

        if observed != waits.keys():
            raise ValueError("logical stream wait has no observed native wait")

        # The framework's canonical names must identify the same lanes throughout this worker's observation.
        named = {}
        for stream, role in declarations:
            if self.graph.stream_names.setdefault(stream, role) != role or named.setdefault(role, stream) != stream:
                raise ValueError("native logical streams have conflicting resource bindings")

    def document(self) -> dict[str, Any]:
        self.graph.host_spans()
        self.graph.service_spans()
        self.graph.device_spans()
        self.graph.collective_spans()
        self.graph.resolve_work_completions()
        ports = ObservedPorts(self.graph, self.queues)
        ports.call_ports()
        ports.state_accesses()
        self.queues.synchronization(ports.signal_inputs)

        # A true read observes completion without waiting; false reads add no producer dependency.
        for query in self.graph.raw["state_queries"]:
            if query["kind"] == "event" and query["result"]:
                task = self.graph.streams.task(self.graph.trace.device_points[query["point"]].task)
                self.graph.edge(
                    self.graph.task_anchor(task),
                    self.graph.endpoint(self.graph.host[query["scope"]], "end"),
                    "observation",
                )

        self.queues.submissions()

        result = {
            "environment": self.graph.raw["environment"],
            "resources": [resource.document() for resource in self.graph.resources],
            "scopes": self.graph.scopes,
            "spans": [span.document() for span in self.graph.spans],
            "dependencies": self.graph.dependencies,
        }
        trim_device_boundaries(result, self.graph.device)

        if self.evidence:
            result["measurements"] = self.graph.streams.measurements(result)
            payloads = self.graph.trace.collective_payloads(
                {scope: row[-1] for scope, row in self.graph.collectives.items()}
            )
            collectives = []

            for scope, (resource, begin, end, _) in self.graph.collectives.items():
                payload = payloads.get(scope)

                # An observed variable exchange can report zero sent elements and still complete a peer service.
                if payload is not None and not payload[2]:
                    rows = self.graph.scopes[scope]["communication"].get("peer_rows")
                    if rows is None or any(rows["send"]):
                        payload = None

                collectives.append([scope, resource, begin, end, payload])

            result["measurements"]["collectives"] = collectives
            if self.graph.collective_notifications:
                result["measurements"]["collective_notifications"] = self.graph.collective_notifications
            result["measurements"]["synchronous_transfers"] = self.graph.transfer_times()

        return result
