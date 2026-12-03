"""Lower physical queue posts and signal waits to graph dependencies."""

from bisect import bisect_right
from collections import defaultdict
from collections.abc import Collection, Iterable, Iterator, Sequence
from dataclasses import dataclass

from prologue.integrations.platforms.ascend.analysis.commands import (
    NativeStreamCall,
    StreamCommand,
    span_references,
)
from prologue.integrations.platforms.ascend.trace_store import HOST_WAITS, Interval, NativeInterval

from .spans import AnchorRef, ObservedSpans, ResourceSlot, SpanDraft


@dataclass(frozen=True, slots=True)
class _ResolvedWait:
    owner: int
    native: NativeInterval
    stream_wait: bool
    event_wait: bool
    stream: int | None
    signal: int | None
    completion: dict
    tasks: list[StreamCommand]


def resource_positions(
    resources: Sequence[ResourceSlot], spans: Sequence[SpanDraft], anchors: Iterable[AnchorRef], kind: str,
) -> dict[int, list[int]]:
    """Index positions that can separate adjacent observations on one native lane."""

    cuts = defaultdict(set)
    for span in spans:
        if resources[span.resource].kind == kind:
            cuts[span.resource].update((span.begin, span.end))

    for anchor in anchors:
        resource = spans[anchor["span"]].resource
        if resource in cuts:
            cuts[resource].add(anchor["order"])

    return {resource: sorted(positions) for resource, positions in cuts.items()}


class QueueDependencies:
    """Resolve synchronization edges from recorded command positions and event generations."""

    def __init__(self, graph: ObservedSpans) -> None:
        self.graph = graph

    def submission(self, task: StreamCommand) -> None:
        api, post = self.graph.streams.posting(task)
        origin = self.graph.trace.origin(api)
        source = task.source
        side = (
            "end"
            if isinstance(source, NativeStreamCall) or source.record.task_type == "EVENT_RECORD"
            else "begin"
        )

        # Queue entry follows any CPU preparation inside the API; its outer entry is not a launch witness.
        launched = self.graph.host_anchor(Interval(post.begin, post.begin, post.thread, {}))
        if origin is not api:
            # A separate enqueue is visible before the worker submits. A direct call enters the queue at the driver
            # boundary.
            self.graph.edge(self.graph.host_anchor(origin), launched, "submission")

        self.graph.edge(launched, self.graph.task_anchor(task, side), "submission")

    def submission_tail(self, task: StreamCommand) -> None:
        at = self.graph.task_anchor(task)
        span = self.graph.spans[at["span"]]

        # Charge up to native payload completion, excluding the next command's queue residence.
        self.graph.span(span.scope, span.resource, task.end, task.end, "boundary")

    def submissions(self) -> None:
        graph = self.graph
        anchors = span_references({"scopes": graph.scopes, "dependencies": graph.dependencies})
        ordered = resource_positions(graph.resources, graph.spans, anchors, "stream")

        prior, last = None, None
        for task in self.graph.payload:
            enclosing = self.graph.device_index.enclosing(Interval(task.begin, task.end, task.stream, {}))
            owner = enclosing.record
            span = self.graph.spans[owner]
            resource = span.resource
            region = bisect_right(ordered[resource], task.begin) - 1

            # Closed collectives own their internal progress. Other work can start only at its actual queue post.
            if span.kind == "collective" or span.primitives:
                release = ("closed", owner)
            else:
                _, post = self.graph.streams.posting(task)
                release = ("driver", post.thread, post.begin)

            key = resource, region, release
            if key != prior:
                if last is not None:
                    self.submission_tail(last)
                self.submission(task)
                prior = key

            last = task

        if last is not None:
            self.submission_tail(last)

    def _resolve_waits(self, regions: dict[int, list[int]]) -> Iterator[_ResolvedWait]:
        waits = self.graph.trace.stream_waits
        previous_wait = None

        for native, recorded in self.graph.trace.synchronizations:
            row = native.record
            stream_wait = row.api in waits
            api = self.graph.trace.native_api(native)
            origin = self.graph.trace.origin(api)
            owner = self.graph.trace.active_owner(origin)
            if owner is None:
                continue

            if stream_wait:
                waiting = self.graph.streams.stream_calls[api.record.connection_id]
                completion = self.graph.task_anchor(waiting)
                self.submission(waiting)
            else:
                completion = self.graph.host_anchor(native, "end")

            if "Event" in row.api:
                previous_wait = None
                if recorded is None:
                    raise ValueError("required event wait has no observed recording")

                call = self.graph.trace.native_api(recorded)
                tasks = [self.graph.streams.task(task) for task in self.graph.trace.tasks[call.record.connection_id]]
                yield _ResolvedWait(
                    owner, native, stream_wait, True, None, call.record.connection_id, completion, tasks
                )
                continue

            stream = None if row.api == "aclrtSynchronizeDeviceWithTimeout" else row.stream
            if stream is not None and row.stream_status != 0:
                raise ValueError("required stream synchronization has no native stream identity")

            tasks = self.graph.streams.submitted(native.begin, stream)

            # Keep the first target-frontier wait; repeated fences without new work add only CPU overhead.
            resource = self.graph.spans[completion["span"]].resource
            frontier = tuple(sorted((task.stream, task.end) for task in tasks))
            caller = self.graph.host_anchor(origin)
            caller_resource = self.graph.spans[caller["span"]].resource
            region = (
                bisect_right(regions[resource], native.begin),
                bisect_right(regions[caller_resource], origin.begin),
            )
            key = owner, completion["span"], caller["span"], stream, region, frontier
            if key == previous_wait:
                continue
            previous_wait = key
            yield _ResolvedWait(owner, native, stream_wait, False, stream, None, completion, tasks)

    def synchronization(self, signal_inputs: dict[tuple[int, int], str]) -> None:
        syncs, waits = HOST_WAITS, self.graph.trace.stream_waits
        self.graph.streams.submission_frontiers(self.graph.staged_boundaries)
        self.validate_wait_sources(syncs | waits)

        # A child call or exposed endpoint starts a new region, even if its source run submits no device work.
        graph = self.graph
        anchors = [port["at"] for scope in graph.scopes for port in scope["ports"]]
        anchors.extend(edge[side] for edge in graph.dependencies for side in ("source", "target"))
        regions = resource_positions(graph.resources, graph.spans, anchors, "thread")

        wait_names: dict[int, int] = defaultdict(int)
        for wait in self._resolve_waits(regions):
            if not wait.event_wait:
                # The source edge proves this run; the port preserves the operation for a different target frontier.
                peers = (
                    [graph.resource("stream", wait.stream, "execution")]
                    if wait.stream is not None
                    else [identity for identity, resource in enumerate(graph.resources) if resource.kind == "stream"]
                )
                for peer in peers:
                    graph.scopes[wait.owner]["ports"].append(
                        {
                            "name": f"stream.wait/{wait_names[wait.owner]}",
                            "direction": "input",
                            "use": "control",
                            "relation": "signal",
                            "at": wait.completion,
                            "wait": {"resource": peer, "begin": graph.host_anchor(wait.native)},
                        }
                    )
                    wait_names[wait.owner] += 1

            if not wait.stream_wait:
                resource = graph.spans[wait.completion["span"]].resource
                graph.span(wait.owner, resource, wait.native.begin, wait.native.end, "wait")

            self.completion_edges(
                wait.owner,
                wait.signal,
                wait.completion,
                wait.tasks,
                event_wait=wait.event_wait,
                signal_inputs=signal_inputs,
            )

        if signal_inputs:
            raise ValueError(f"declared event waits have no native synchronization evidence: {signal_inputs}")

    def validate_wait_sources(self, api_names: Collection[str]) -> None:
        for api in self.graph.trace.apis.values():
            if api.record.api_id not in api_names:
                continue
            if self.graph.trace.active_owner(self.graph.trace.origin(api)) is None:
                continue

            native = [
                call for call in self.graph.trace.runtime_ranges.overlapping(api) if call.record.api in api_names
            ]
            if not native:
                raise ValueError(f"required synchronization lacks native resource identity: {api.record.api_id}")

    def completion_edges(
        self, owner: int, signal: int | None, completion: dict, tasks: list[StreamCommand], *, event_wait: bool,
        signal_inputs: dict[tuple[int, int], str],
    ) -> None:
        if (owner, signal) in signal_inputs:
            self.graph.scopes[owner]["ports"].append(
                {
                    "name": signal_inputs.pop((owner, signal)),
                    "direction": "input",
                    "use": "signal",
                    "relation": "signal",
                    "signal": f"event/{signal}",
                    "at": completion,
                }
            )

        tails = {}
        for task in tasks:
            stream = task.stream
            if stream not in tails or task.end > tails[stream].end:
                tails[stream] = task

        for task in tails.values():
            # Payload submission belongs to its coarse interval, not to the fence's last internal kernel.
            if event_wait:
                self.submission(task)
            self.graph.edge(self.graph.task_anchor(task), completion, "signal")
