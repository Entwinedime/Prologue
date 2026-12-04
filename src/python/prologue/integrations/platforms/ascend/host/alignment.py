"""Pair external and native host intervals without granting timing to an unmatched cut."""

from collections import Counter, defaultdict
from collections.abc import Iterable, Sequence
from dataclasses import dataclass

from prologue.common.timing import ThreadActivity, ThreadService
from prologue.integrations.platforms.ascend.trace_store import (
    HOST_WAITS,
    Interval,
    NativeCall,
    NativeInterval,
    ThreadIntervals,
)

from ..analysis.trace import AscendTrace


@dataclass(frozen=True, slots=True)
class HostCutAnchor:
    thread: int
    position: int


class HostCuts:
    def __init__(self, service: ThreadService) -> None:
        self.service = service
        self.points: dict[tuple[int, int], HostCutAnchor | None] = {}
        self.copies = {}
        self.direct_reads = set()
        self.misses = Counter()
        self.scopes = {}

    def own(self, scope: int, intervals: Iterable[Interval]) -> None:
        windows = self.scopes.setdefault(scope, {})
        for item in intervals:
            begin, end = windows.get(item.thread, (item.begin, item.end))
            windows[item.thread] = min(begin, item.begin), max(end, item.end)

    def owns(self, scope: int, thread: int, begin: int, end: int) -> bool:
        window = self.scopes.get(scope, {}).get(thread)
        if window is not None and window[0] <= begin <= end <= window[1]:
            return True

        self.misses["unowned_host_interval"] += 1
        return False

    def point(self, thread: int, position: int, target_thread: int, target_position: int) -> None:
        key, mapped = (thread, position), HostCutAnchor(target_thread, target_position)
        if self.points.setdefault(key, mapped) != mapped:
            self.points[key] = None

    def anchors(self, source: Interval, target: Interval) -> None:
        self.point(source.thread, source.begin, target.thread, target.begin)
        self.point(source.thread, source.end, target.thread, target.end)

    def runtime_call(self, source: NativeInterval, target: NativeInterval) -> None:
        self.anchors(source, target)
        native = target.record
        if native.api == "aclrtMemcpy" and native.bytes and source.record.result == 0:
            key = source.thread, source.begin, source.end
            if self.copies.setdefault(key, target) != target:
                self.copies[key] = None

    def duration(
        self, scope: int, thread: int, begin: int, end: int, submission: bool, *,
        sub_intervals: Sequence[tuple[int, int]] | None = None,
    ) -> int | None:
        total = 0
        target_thread = None
        for start, finish in ((begin, end),) if sub_intervals is None else sub_intervals:
            first = self.points.get((thread, start))
            last = self.points.get((thread, finish))
            if first is None or last is None or first.thread != last.thread:
                return None
            if target_thread is not None and first.thread != target_thread:
                return None
            target_thread = first.thread
            if not self.owns(scope, target_thread, first.position, last.position):
                return None
            measured = self.service.duration(target_thread, first.position, last.position, submission)
            if measured is None:
                return None
            total += measured
        return total

    def synchronous_copy(self, scope: int, thread: int, begin: int, end: int) -> tuple[int, list[int]] | None:
        measured = self.copies.get((thread, begin, end))
        if measured is None or self.service.within(
            self.service.unavailable.get(measured.thread, ()), measured.begin, measured.end
        ):
            return None
        if not self.owns(scope, measured.thread, measured.begin, measured.end):
            return None

        native = measured.record
        return measured.end - measured.begin, [native.bytes, native.direction]


class AscendHostAlignment:
    def __init__(
        self, trace: AscendTrace, source_scopes: list[dict], scopes: list[dict],
        commands: Sequence[tuple[str, tuple[int, int, int], tuple[int, int, int]]], runtime: Sequence[dict],
        activity: Sequence[ThreadActivity], auxiliary: Sequence[tuple[int, int, int]],
        cold: Iterable[tuple[int, int, int]], *, observer_intervals: Iterable[tuple[int, int, int]] = (),
    ) -> None:
        self.trace = trace
        self.posts = {scope["id"]: scope["local_exchanges"] for scope in source_scopes if scope.get("local_exchanges")}
        self.observed = {scope["id"]: Interval(*scope["raw_interval"], scope["thread"], scope) for scope in scopes[1:]}

        # Unmatched children still own their records; they cannot transfer queue work to a matched parent.
        self.owners = ThreadIntervals(list(self.observed.values()))
        auxiliary = [Interval(begin, end, thread, {}) for thread, begin, end in auxiliary]
        excluded = ThreadIntervals(auxiliary)
        unavailable = list(cold)
        by_thread = ThreadService.by_thread(unavailable)
        filtered = []

        for command in commands:
            _, enqueue, dequeue = command
            entered = Interval(enqueue[1], enqueue[2], enqueue[0], {})
            if excluded.enclosing(entered) is not None:
                auxiliary.append(Interval(dequeue[1], dequeue[2], dequeue[0], {}))
            else:
                filtered.append(command)
                if ThreadService.within(by_thread.get(entered.thread, ()), entered.begin, entered.end):
                    unavailable.append(dequeue)

        excluded_time = [(row.thread, row.begin, row.end) for row in auxiliary]

        # Recorder work is excluded from service but still identifies the genuine queue command.
        excluded_time.extend(observer_intervals)
        for row in runtime:
            thread = row["thread"]
            before, after = row["before_raw_ns"], row["after_raw_ns"]
            if row["api"] in HOST_WAITS or (row["api"] == "aclrtMemcpy" and row["bytes"]):
                excluded_time.append((thread, before, after))
            else:
                excluded_time.extend(((thread, before, row["begin_raw_ns"]), (thread, row["end_raw_ns"], after)))

        self.service = ThreadService(activity, (dequeue for _, _, dequeue in filtered), excluded_time, unavailable)
        runtime_intervals = []
        for row in runtime:
            native = NativeCall.read(row)
            call = Interval(native.begin_raw_ns, native.end_raw_ns, native.thread, native)
            if native.result == 0 and excluded.enclosing(call) is None:
                runtime_intervals.append(call)

        self.runtime = ThreadIntervals(runtime_intervals)
        self.apis = HOST_WAITS | trace.stream_waits | {
            "aclrtMemcpy", "aclrtMemcpyAsync", "drvMemcpy", "halMemcpy", "halSqTaskSend",
        }
        self.previous, self.current = self.queues(filtered)

    @staticmethod
    def signature(call: NativeInterval) -> tuple[str, int, int, int]:
        row = call.record
        return row.api, row.tasks, row.bytes, row.direction

    def calls(self, values: Sequence[NativeInterval]) -> list[NativeInterval]:
        return [row for row in values if row.record.api in self.apis]

    def submission_cuts(self, cuts: HostCuts, declared: Sequence[dict], measured: Interval[dict]) -> None:
        timed = measured.record.get("local_submissions", ())
        operands = [(row["operation"], row["dtype"], row["bytes"]) for row in declared]
        if (operands != [(row["operation"], row["dtype"], row["bytes"]) for row in timed]
                or len(set(operands)) != len(operands)):
            cuts.misses["unpaired_local_submissions"] += len(declared)
            return

        # Both clocks locate the caller handing off the same operand. Peer staging itself stays excluded.
        for source, actual in zip(declared, timed, strict=True):
            origin = self.trace.device_points[source["begin"]].host
            stamp = actual["submitted_raw_ns"]
            if actual["thread"] != measured.thread or not measured.begin <= stamp <= measured.end:
                raise ValueError("local submission lies outside its timed native caller")

            cuts.point(origin.thread, origin.begin, measured.thread, stamp)

    def runtime_matches(self, cuts: HostCuts, old: Sequence[NativeInterval], new: Sequence[NativeInterval], strict: bool
    ) -> Iterable[tuple[NativeInterval, NativeInterval]] | None:
        original = [self.signature(row) for row in old]
        measured = [self.signature(row) for row in new]
        if original != measured:
            cuts.misses["runtime_sequence"] += 1
            if strict:
                return None

            left, right = Counter(original), Counter(measured)
            shared = {key for key, count in left.items() if count == right[key]}

            # A transient runtime call can disappear after warmup. Pair only cuts with equal multiplicity and
            # preserved order.
            if [key for key in original if key in shared] != [key for key in measured if key in shared]:
                return ()
            old = [row for row, key in zip(old, original, strict=True) if key in shared]
            new = [row for row, key in zip(new, measured, strict=True) if key in shared]

        return zip(old, new, strict=True)

    def queues(
        self, commands: Sequence[tuple[str, tuple[int, int, int], tuple[int, int, int]]],
    ) -> tuple[dict[int, list[tuple[str, Interval, Interval]]], dict[int, list[tuple[str, Interval, Interval]]]]:
        previous, current = defaultdict(list), defaultdict(list)
        for key, enqueue in sorted(self.trace.enqueue.items(), key=lambda row: row[1].begin):
            scope = self.trace.owner(enqueue)
            if scope is None or self.trace.excluded_ranges.enclosing(enqueue) is not None:
                continue

            dequeue = self.trace.dequeue[key]
            name = dequeue.record.name.removeprefix("Dequeue@")
            previous[scope].append((name, enqueue, dequeue))

        for name, enqueue, dequeue in sorted(commands, key=lambda row: row[1][1]):
            entered = Interval(enqueue[1], enqueue[2], enqueue[0], {})
            owner = self.owners.enclosing(entered)
            if owner is not None:
                finished = Interval(dequeue[1], dequeue[2], dequeue[0], {})
                current[owner.record["id"]].append((name, entered, finished))

        return previous, current

    def cuts(self, pairs: dict[int, int], queries: Sequence[dict], *, strict_runtime: bool = False) -> HostCuts:
        result = HostCuts(self.service)
        for scope, target in pairs.items():
            old_scope = self.trace.scopes[scope]
            measured = self.observed[target]
            old, new = self.previous[scope], self.current[target]

            if [row[0] for row in old] != [row[0] for row in new]:
                result.misses["queue_sequence"] += 1
                continue
            old_runtime = [row for row in self.calls(self.trace.runtime_ranges.inside(old_scope))
                           if self.trace.owner(row) == scope and self.trace.excluded_ranges.enclosing(row) is None]
            new_runtime = [
                row for row in self.calls(self.runtime.inside(measured)) if self.owners.enclosing(row) is measured
            ]
            ranges = [(old_runtime, new_runtime)]
            enqueues = []

            for (_, entered, finished), (_, produced, consumed) in zip(old, new, strict=True):
                enqueues.extend(((entered, produced), (finished, consumed)))
                ranges.append((self.calls(self.trace.runtime_ranges.inside(finished)),
                               self.calls(self.runtime.inside(consumed))))

            runtime = [self.runtime_matches(result, before, after, strict_runtime) for before, after in ranges]
            if None in runtime:
                continue

            result.own(scope, (measured, *(consumed for _, _, consumed in new)))
            result.anchors(old_scope, measured)
            if scope in self.posts:
                self.submission_cuts(result, self.posts[scope], measured)

            for source, matched in enqueues:
                result.anchors(source, matched)
            for matches in runtime:
                for source, matched in matches:
                    result.runtime_call(source, matched)

        for query in queries:
            scope = query["scope"]
            if scope in pairs and (not strict_runtime or scope in result.scopes):
                previous = self.trace.scopes[scope]
                measured = self.observed[pairs[scope]]
                begin, end = query["begin_counter"], query["end_counter"]
                result.own(scope, (measured,))
                result.anchors(Interval(begin, end, previous.thread, {}), measured)
                if measured.record.get("direct_native_call"):
                    result.direct_reads.add((previous.thread, begin, end))

        return result
