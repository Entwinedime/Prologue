"""Project the recorded rank into work, ports and qualified causal dependencies."""

from __future__ import annotations

import json
from bisect import bisect_left, bisect_right
from collections import Counter, defaultdict
from pathlib import Path
from typing import Any

from prologue.common.observation import ThreadService
from prologue.integrations.platforms.ascend.analysis.trace import (
    AscendTrace,
)

from .call_ports import ObservedPorts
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


class AscendObservation:
    """Compose device measurements and semantic capture into facts for the C++ graph projection."""

    def __init__(self, directory: Path, rank: int, raw: dict, trace: Path, *, evidence: bool) -> None:
        self.evidence = evidence
        if raw["environment"]["parallel"]["rank"] != rank:
            raise ValueError("worker recording differs from the requested rank")

        activity = raw["host_observation"].get("activity")
        if activity is not None and activity != f"rank-{rank}-thread-activity.jsonl":
            raise ValueError("CPU activity file differs from the observed rank")
        self.activity_path = None if activity is None else directory / activity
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

    def host_service_positions(self, coordinates):
        trace = self.graph.trace

        excluded = [trace.host_interval(interval) for interval in trace.excluded]
        excluded.extend(trace.reserved_host_intervals(self.queues.repeated_host_waits))
        dequeues = []
        for interval, observer_owned in trace.dequeued_intervals():
            (excluded if observer_owned else dequeues).append(interval)

        with self.activity_path.open() as lines:
            service = ThreadService((json.loads(line) for line in lines), dequeues, excluded)
        positions = defaultdict(list)
        for row in coordinates:
            lane = row["resource"]
            resource = self.graph.resources[lane]
            if resource.kind != "thread":
                continue

            thread = int(resource.identity.split("/")[1])
            observed = service.activity.get(thread)
            if observed is not None and observed[0] <= row["time_ns"] <= observed[1]:
                positions[lane, thread].append((row["order"], row["time_ns"]))

        # Differences of the prefix give the occupied service at any retained cut on the same thread.
        result = []
        for (lane, thread), cuts in positions.items():
            before = cuts[0][1]
            running, excluded = service.occupied(thread, thread not in self.graph.control_threads)
            base = running.before(before) - excluded.before(before)
            for order, timestamp in cuts:
                if timestamp < before:
                    raise ValueError("raw host cuts reverse execution order")

                result.append([lane, order, running.before(timestamp) - excluded.before(timestamp) - base])
                before = timestamp

        return result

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
            if self.queues.repeated_host_waits:
                result["measurements"]["repeated_host_waits"] = sorted(self.queues.repeated_host_waits)

            if self.activity_path is not None:
                result["measurements"]["host_service_positions"] = self.host_service_positions(
                    result["measurements"]["coordinates"]
                )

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
            result["native_effects"] = self.graph.streams.evidence(self.graph.resource_ids)

        return result
