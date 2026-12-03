"""Read SDK clocks, intervals, queue slots and event generations from native evidence."""

from __future__ import annotations

import csv
import json
import sqlite3
import struct
from bisect import bisect_left, bisect_right
from collections import defaultdict
from collections.abc import Iterable, Iterator
from contextlib import closing
from dataclasses import dataclass
from decimal import Decimal
from functools import cached_property
from itertools import pairwise
from pathlib import Path
from typing import Generic, Literal, TypeVar

from prologue.common.io import read_jsonl

from .clock import AscendClock, HostCounter


class DeviceTaskIntervals:
    """Index integer SDK task times by physical identity within one device recording."""

    filename = "device-task-times.csv"

    @classmethod
    def export(cls, database: Path, output: Path) -> None:
        uri = f"{database.resolve().as_uri()}?mode=ro&immutable=1"

        # Keep only native timing coordinates. The merged SDK trace still owns task attribution.
        with closing(sqlite3.connect(uri, uri=True)) as source, (output / cls.filename).open("w", newline="") as file:
            tasks = source.execute("SELECT streamId, taskId, contextId, startNs, endNs FROM TASK")
            csv.writer(file).writerows(tasks)

    def __init__(self, directory: Path) -> None:
        self.ends: dict[tuple[int, int, int, int], int] = {}
        with (directory / self.filename).open(newline="") as file:
            for row in csv.reader(file):
                stream, task, context, begin, end = map(int, row)
                identity = stream, task, context, begin

                # CANN can export identical rows more than once. An endpoint must still be unique.
                if begin > end or self.ends.setdefault(identity, end) != end:
                    raise ValueError(f"invalid or conflicting native device interval: {identity}")

    def interval(self, task: SdkTask) -> tuple[int, int]:
        return self.lookup(task.stream, task.task, task.subtask, task.timestamp)

    def lookup(self, stream: int, task: int, subtask: int, timestamp: Decimal) -> tuple[int, int]:
        start_ns = timestamp * 1000
        begin = int(start_ns)

        # Merged connections are attribution IDs. The physical subtask and exact SDK start identify the TASK row.
        identity = stream, task, subtask, begin
        end = self.ends.get(identity)
        if start_ns != begin or end is None:
            raise ValueError(f"device task has no native interval: {identity[:3]} at {start_ns} ns")

        return begin, end


def clock_values(path: Path) -> dict[str, int]:
    return {key.strip(): int(value.strip()) for line in path.read_text().splitlines()
            if ":" in line for key, value in [line.split(":", 1)]}


def read_ascend_clock(device: Path, samples: list[dict]) -> AscendClock:
    physical = device.name.removeprefix("device_")
    start = json.loads((device / f"start_info.{physical}").read_text())
    offset_ns = Decimal(str(start["collectionTimeBegin"])) * 1000 - int(start["clockMonotonicRaw"])
    info = json.loads((device / f"info.json.{physical}").read_text())
    frequency = Decimal(info["DeviceInfo"][0]["hwts_frequency"]) * 1_000_000
    host = clock_values(device / f"host_start.log.{physical}")
    native = clock_values(device / f"dev_start.log.{physical}")
    host_frequency = Decimal(info["CPU"][0]["Frequency"]) * 1_000_000
    host_anchor = host["clock_monotonic_raw"] + round(Decimal(host["cntvct_diff"]) * 1_000_000_000 / host_frequency)
    return AscendClock(samples, int(physical), offset_ns, frequency, host_anchor, native["cntvct"])


def read_host_counter(profile: Path) -> HostCounter:
    start, = profile.glob("PROF_*/host/start_info")
    host, = profile.glob("PROF_*/host/host_start.log")
    device, = profile.glob("PROF_*/device_*")
    info = device / f"info.json.{device.name.removeprefix('device_')}"
    start_info = json.loads(start.read_text())
    anchor = clock_values(host)
    info_fields = json.loads(info.read_text())
    frequency = Decimal(info_fields["CPU"][0]["Frequency"]) * 1_000_000
    framework = anchor["clock_monotonic_raw"]
    cann = framework + round(Decimal(anchor["cntvct_diff"]) * 1_000_000_000 / frequency)
    offset = Decimal(start_info["collectionTimeBegin"]) * 1000 - int(start_info["clockMonotonicRaw"])
    return HostCounter(frequency, anchor["cntvct"], framework, cann, offset)


HOST_WAITS = frozenset({
    "aclrtSynchronizeStream", "aclrtSynchronizeStreamWithTimeout", "aclrtSynchronizeEvent",
    "aclrtSynchronizeEventWithTimeout", "aclrtSynchronizeDeviceWithTimeout",
})
_SDK_HOST_TIME = object()


Record = TypeVar("Record")


@dataclass(frozen=True, slots=True)
class Interval(Generic[Record]):
    begin: int
    end: int
    thread: int
    record: Record

    def contains(self, other: Interval) -> bool:
        return self.thread == other.thread and self.begin <= other.begin and other.end <= self.end


@dataclass(frozen=True, slots=True)
class SdkTask:
    stream: int
    batch: int
    task: int
    subtask: int
    task_type: str
    connection_id: int | None
    name: str
    timestamp: Decimal

    @classmethod
    def read(cls, row: dict) -> SdkTask:
        args = row["args"]
        return cls(
            int(args["Physic Stream Id"]), int(args["Batch Id"]), int(args["Task Id"]), int(args["Subtask Id"]),
            args["Task Type"], args.get("connection_id"), row["name"], Decimal(row["ts"]),
        )

    @property
    def position(self) -> tuple[Decimal, int, int, int]:
        return self.timestamp, self.batch, self.task, self.subtask

    @property
    def identity(self) -> tuple[int | None, int, int, int]:
        return self.connection_id, self.batch, self.task, self.subtask


@dataclass(frozen=True, slots=True)
class SdkApi:
    connection_id: int
    api_id: str


@dataclass(frozen=True, slots=True)
class SdkQueue:
    correlation_id: int
    name: str


@dataclass(frozen=True, slots=True)
class SdkNotification:
    task: tuple[int, int, int, Decimal]
    side: Literal["record", "wait"]
    source: int
    destination: int
    notify_id: int


ApiInterval = Interval[SdkApi]
QueueInterval = Interval[SdkQueue]


@dataclass(frozen=True, slots=True)
class SdkTrace:
    tasks: list[SdkTask]
    apis: list[ApiInterval]
    enqueue: list[QueueInterval]
    dequeue: list[QueueInterval]
    samples: list[Interval[str]]
    notifications: list[SdkNotification]


@dataclass(frozen=True, slots=True)
class HostMarker:
    name: str
    begin_raw_ns: int
    end_raw_ns: int


@dataclass(frozen=True, slots=True)
class NativeCall:
    api: str
    result: int
    thread: int
    begin_counter: int
    end_counter: int
    begin_raw_ns: int
    end_raw_ns: int
    device: int = -1
    task_system: int = -1
    queue: int = -1
    stream: int = -1
    stream_status: int = -1
    tasks: int = 0
    bytes: int = 0
    direction: int = -1
    source: str | None = None
    destination: str | None = None
    event: str | None = None
    service: int = -1

    @classmethod
    def read(cls, row: dict) -> NativeCall:
        api = row["api"]
        tasks = row["tasks"] if api == "halSqTaskSend" else row.get("tasks", 0)
        if type(tasks) is not int or tasks < 0:
            raise ValueError("driver queue posting requires an observed nonnegative SQE count")
        return cls(
            api, row["result"], row["thread"], row.get("begin_counter", 0), row.get("end_counter", 0),
            row["begin_raw_ns"], row["end_raw_ns"], row.get("device", -1), row.get("task_system", -1),
            row.get("queue", -1), row.get("stream", -1), row.get("stream_status", -1), tasks, row.get("bytes", 0),
            row.get("direction", -1), row.get("source"), row.get("destination"), row.get("event"),
            row.get("service", -1),
        )

    @property
    def buffer_range(self) -> tuple[str | None, str | None, int]:
        return self.source, self.destination, self.bytes


NativeInterval = Interval[NativeCall]


@dataclass(frozen=True, slots=True)
class ThreadIndex(Generic[Record]):
    starts: list[int]
    intervals: list[Interval[Record]]
    parents: list[int]
    furthest: list[int]


class ThreadIntervals(Generic[Record]):
    """Index independently nested caller intervals with thread-local lookup coordinates."""

    def __init__(self, intervals: Iterable[Interval[Record]]) -> None:
        self.threads: dict[int, ThreadIndex[Record]] = {}
        grouped: dict[int, list[Interval[Record]]] = defaultdict(list)
        for interval in intervals:
            grouped[interval.thread].append(interval)

        for thread, values in grouped.items():
            values.sort(key=lambda value: (value.begin, -value.end))
            parents = []
            furthest = []
            active = []

            for index, value in enumerate(values):
                while active and values[active[-1]].end < value.end:
                    active.pop()
                parents.append(active[-1] if active else -1)
                active.append(index)
                furthest.append(max(value.end, furthest[-1] if furthest else value.end))

            self.threads[thread] = ThreadIndex([value.begin for value in values], values, parents, furthest)

    def enclosing(self, interval: Interval) -> Interval[Record] | None:
        indexed = self.threads.get(interval.thread)
        if indexed is None:
            return None
        starts, values, parents = indexed.starts, indexed.intervals, indexed.parents
        index = bisect_right(starts, interval.begin) - 1
        while index >= 0:
            if interval.end <= values[index].end:
                return values[index]
            index = parents[index]
        return None

    def inside(self, interval: Interval) -> list[Interval[Record]]:
        if interval.thread not in self.threads:
            return []
        indexed = self.threads[interval.thread]
        starts, values = indexed.starts, indexed.intervals
        begin = bisect_right(starts, interval.begin - 1)
        end = bisect_right(starts, interval.end)
        return [value for value in values[begin:end] if value.end <= interval.end]

    def overlapping(self, interval: Interval) -> list[Interval[Record]]:
        if interval.thread not in self.threads:
            return []
        indexed = self.threads[interval.thread]
        starts, values, furthest = indexed.starts, indexed.intervals, indexed.furthest
        index = bisect_right(starts, interval.end) - 1
        result = []
        while index >= 0 and furthest[index] >= interval.begin:
            if values[index].end >= interval.begin:
                result.append(values[index])
            index -= 1
        return result


def task_flips(profile: Path) -> set[tuple[int, int, int]]:
    directory, = profile.glob("PROF_*/device_*/data")
    files = [path for path in directory.glob("ts_track.data.*.slice_*") if path.name.rsplit("_", 1)[1].isdigit()]
    files.sort(key=lambda path: int(path.name.rsplit("_", 1)[1]))
    data = b"".join(path.read_bytes() for path in files)
    record = struct.Struct("=BBHLQHHHH16B")

    # Match the SDK TsTrack parser's aged-prefix alignment and TS_TASK_FLIP layout.
    records = [row for row in record.iter_unpack(data[len(data) % record.size:]) if row[1] == 14]
    batches: dict[int, int] = defaultdict(int)
    flips = set()
    for row in sorted(records, key=lambda row: row[4]):
        stream, flip, task = row[5], row[6], row[8]

        # DeviceTaskCollector increments the epoch for every flip, including stream destruction (65535).
        batches[stream] += 1
        if flip != 65535:
            flips.add((stream, task, batches[stream]))

    return flips


def queue_marker(task: SdkTask, flips: set[tuple[int, int, int]]) -> bool:
    return task.task_type == "PLACE_HOLDER_SQE" and (task.stream, task.task, task.batch) in flips


def driver_submissions(runtime: Iterable[NativeInterval]) -> Iterator[tuple[int, NativeInterval]]:
    queues: dict[tuple[int, int, int], int] = {}
    for native in sorted(runtime, key=lambda value: value.begin):
        row = native.record
        if not row.api.startswith("halSq"):
            continue

        key = row.device, row.task_system, row.queue
        if row.api == "halSqCqAllocate":
            queues[key] = row.stream
        elif row.api == "halSqCqFree":
            del queues[key]
        elif row.api == "halSqTaskSend":
            yield queues[key], native


STREAM_WAITS = frozenset({"aclrtStreamWaitEvent", "aclrtStreamWaitEventWithTimeout"})
EVENT_WAITS = STREAM_WAITS | {"aclrtSynchronizeEvent", "aclrtSynchronizeEventWithTimeout"}


def sdk_evidence(row: dict) -> bool:
    if row.get("ph") != "X":
        return False
    args = row.get("args", {})
    name = row["name"]

    # Keep executable commands, queue ownership, collective notifications, and scoped samples.
    return ("Task Type" in args or "connection_id" in args or row.get("cat") in {"enqueue", "dequeue"}
            or name in {"Notify_Record", "Notify_Wait"} or name.startswith("prologue.sample/"))


def _sdk_rows(path: Path) -> list[dict]:
    data = path.read_bytes()
    if data.lstrip().startswith(b"["):
        return [row for row in json.loads(data, parse_float=Decimal) if sdk_evidence(row)]

    # Match timestamps formerly decoded as SDK floats and published as their shortest decimal representation.
    packet = json.loads(data, parse_float=lambda value: Decimal(str(float(value))))
    prune = tuple(packet["prune"])
    rows = [row for row in packet["framework"] if sdk_evidence(row)]
    for part in packet["device"]:
        rows.extend(row for row in part if sdk_evidence(row) and not row["name"].startswith(prune)
                    and row.get("args", {}).get("name") not in prune)
    return rows


def read_sdk_trace(path: Path, counter: HostCounter) -> SdkTrace:
    trace = SdkTrace([], [], [], [], [], [])
    for row in _sdk_rows(path):
        args = row.get("args", {})
        category, name = row.get("cat"), row["name"]
        if "Task Type" in args:
            trace.tasks.append(SdkTask.read(row))
        if name in {"Notify_Record", "Notify_Wait"}:
            trace.notifications.append(SdkNotification(
                (args["stream id"], args["task id"], args["context id"], Decimal(row["ts"])),
                "record" if name == "Notify_Record" else "wait", args["src rank"], args["dst rank"], args["notify_id"],
            ))
        if "Task Type" in args:
            continue
        if category in {"enqueue", "dequeue"}:
            begin, end = counter.interval(row)
            intervals = trace.enqueue if category == "enqueue" else trace.dequeue
            intervals.append(Interval(begin, end, int(row["tid"]), SdkQueue(args["correlation_id"], name)))
        elif "Thread Id" in args and "connection_id" in args:
            begin, end = counter.interval(row)
            trace.apis.append(Interval(begin, end, int(row["tid"]), SdkApi(args["connection_id"], args["id"])))
        if name.startswith("prologue.sample/"):
            begin, end = counter.interval(row)
            trace.samples.append(Interval(begin, end, int(row["tid"]), name))
    return trace


def native_interval(call: NativeCall) -> NativeInterval:
    return Interval(call.begin_counter, call.end_counter, call.thread, call)


def event_records(
    intervals: Iterable[NativeInterval], waits: frozenset[str],
) -> Iterator[tuple[NativeInterval, NativeInterval | None]]:
    records: dict[str | None, NativeInterval] = {}
    for native in sorted(intervals, key=lambda interval: interval.begin):
        row = native.record
        if row.api == "aclrtRecordEvent":
            records[row.event] = native
        elif row.api == "aclrtDestroyEvent":
            records.pop(row.event, None)
        elif row.api in waits:
            # Handles can be recorded again or destroyed between waits. Bind at the observation's native counter.
            yield native, records.get(row.event)


def device_streams(
    tasks: Iterable[SdkTask], task_times: DeviceTaskIntervals, flips: set[tuple[int, int, int]],
) -> dict[int, list[SdkTask]]:
    streams: dict[int, list[SdkTask]] = defaultdict(list)
    for task in tasks:
        if not queue_marker(task, flips):
            streams[task.stream].append(task)

    # A stream can reuse task numbers after a flip. Order by calibrated time, then the SDK's physical identity.
    for values in streams.values():
        values.sort(key=lambda task: (task_times.interval(task)[0], task.batch, task.task, task.subtask))
    return streams


def physical_slots(
    tasks: Iterable[SdkTask], flips: set[tuple[int, int, int]],
) -> dict[int, tuple[list[tuple[tuple[int, int], set[int | None]]], dict[int | None, list[int]]]]:
    streams = defaultdict(lambda: defaultdict(set))
    for task in tasks:
        slot = task.batch, task.task
        owner = None if queue_marker(task, flips) else task.connection_id
        streams[task.stream][slot].add(owner)

    # Physical slots include flips and may contain multiple SDK subtasks. Ownership proof belongs to the consumer.
    indexed = {}
    for stream, slots in streams.items():
        ordered = sorted(slots.items())
        positions = defaultdict(list)
        for index, (_, owners) in enumerate(ordered):
            for owner in owners:
                positions[owner].append(index)

        indexed[stream] = ordered, positions

    return indexed


class QueueSlots:
    """Prove release from one recording. Memoized groups depend only on its physical slots and driver posts."""

    def __init__(
        self, runtime: list[NativeInterval], apis: dict[int, ApiInterval], tasks: list[SdkTask],
        flips: set[tuple[int, int, int]],
    ) -> None:
        self.apis, self.flips = apis, flips
        self.tasks = tasks
        self.submissions = list(driver_submissions(runtime))
        by_caller, self.issued, self.post_index = defaultdict(list), defaultdict(list), {}

        for stream, post in self.submissions:
            by_caller[post.thread, stream].append(post)
            if post.record.tasks:
                self.post_index[id(post)] = len(self.issued[stream])
                self.issued[stream].append(post)

        self.by_caller = {key: ([p.begin for p in posts], posts) for key, posts in by_caller.items()}
        self.resolved = {}

    def inside(self, api: Interval, stream: int) -> list[NativeInterval]:
        starts, posts = self.by_caller.get((api.thread, stream), ((), []))
        contained = posts[bisect_left(starts, api.begin):bisect_right(starts, api.end)]
        if any(post.end > api.end for post in contained):
            raise ValueError("driver post escapes its recorded API interval")
        return contained

    @cached_property
    def slots(self):
        return physical_slots(self.tasks, self.flips)

    def posts(self, connection: int, stream: int) -> list[NativeInterval]:
        return [post for post in self.inside(self.apis[connection], stream) if post.record.tasks]

    def successive_posts(self, posts: list[NativeInterval]) -> bool:
        return all(self.post_index[id(right)] == self.post_index[id(left)] + 1 and left.end <= right.begin
                   for left, right in pairwise(posts))

    @staticmethod
    def consecutive(slots):
        return all(
            (batch == following and successor == task + 1) or (following == batch + 1 and owners == {None})
            for ((batch, task), _), ((following, successor), owners) in pairwise(slots)
        )

    def neighbor(self, stream: int, position: int, post: NativeInterval, side: int) -> bool:
        issued = self.issued[stream]
        index = self.post_index[id(post)] + side
        slots, owners = self.slots[stream]

        if not 0 <= index < len(issued) or not 0 <= position < len(slots):
            return False
        tag = slots[position][1]
        if len(tag) != 1:
            return False

        connection, = tag
        if connection not in self.apis:
            return False
        group = self.posts(connection, stream)
        boundary = -1 if side < 0 else 0
        neighbor = issued[index]

        if not group or group[boundary] is not neighbor:
            return False
        if not self.successive_posts([neighbor, post] if side < 0 else [post, neighbor]):
            return False
        if len(group) == 1:
            return True

        tagged = owners[connection]
        block = slots[tagged[0]:tagged[-1] + 1]
        return (position == tagged[boundary] and len(block) == sum(p.record.tasks for p in group)
                and all(tags == tag for _, tags in block) and self.consecutive(block) and self.successive_posts(group))

    def prove_group(
        self, connection: int, stream: int, posts: list[NativeInterval],
    ) -> dict[tuple[int, int], NativeInterval]:

        # Each candidate interval consumes exactly the recorded SQE count, including proven batch flips.
        slots, by_owner = self.slots[stream]
        tagged = by_owner[connection]
        width = sum(post.record.tasks for post in posts)
        starts = []

        if posts and tagged and self.successive_posts(posts):
            for start in range(max(0, tagged[-1] - width + 1), min(tagged[0], len(slots) - width) + 1):
                end = start + width
                block = slots[start:end]
                if any(tags not in ({connection}, {None}) for _, tags in block) or not self.consecutive(block):
                    continue
                if width != len(tagged) and not (
                    self.neighbor(stream, start - 1, posts[0], -1)
                    and self.neighbor(stream, end, posts[-1], 1)
                    and self.consecutive(slots[start - 1:end + 1])
                ):
                    continue

                starts.append(start)

        if len(starts) != 1:
            raise ValueError(
                f"driver evidence cannot identify one release on stream {stream} for connection {connection}"
            )

        cursor, = starts
        releases = {}
        for post in posts:
            end = cursor + post.record.tasks
            for slot, tags in slots[cursor:end]:
                if connection in tags:
                    releases[slot] = post

            cursor = end

        return releases

    def release(self, task: SdkTask) -> NativeInterval:
        stream, connection = task.stream, task.connection_id
        key = stream, connection
        if key not in self.resolved:
            posts = self.posts(connection, stream)
            if len(posts) == 1:
                return posts[0]
            self.resolved[key] = self.prove_group(connection, stream, posts)
        return self.resolved[key][task.batch, task.task]


class RawTraceIndex:
    """Index the SDK and native recorder independently for each projection or reference reader."""

    def __init__(
        self, profile: Path, runtime: Path, raw: dict, trace: Path, flips: set[tuple[int, int, int]],
    ) -> None:
        self.cann, = profile.glob("PROF_*")
        device, = self.cann.glob("device_*")
        self.clock = read_ascend_clock(device, raw["device_clock"])
        self.task_times = DeviceTaskIntervals(trace.parent)
        self._host_times = defaultdict(dict)
        self.apis: dict[int, ApiInterval] = {}
        self.origins: dict[tuple[int, int, int], QueueInterval | None] = {}
        self.host_counter = read_host_counter(profile)
        self.sdk_trace = read_sdk_trace(trace, self.host_counter)

        for interval in (*self.sdk_trace.apis, *self.sdk_trace.enqueue, *self.sdk_trace.dequeue):
            times = self._host_times[f"thread/{interval.thread}"]
            times[interval.begin] = _SDK_HOST_TIME
            times[interval.end] = _SDK_HOST_TIME
        for interval in self.sdk_trace.apis:
            key = interval.record.connection_id
            if key in self.apis:
                raise ValueError(f"duplicate native API connection: {key}")
            self.apis[key] = interval

        self.enqueue = self.queue_index(self.sdk_trace.enqueue)
        self.dequeue = self.queue_index(self.sdk_trace.dequeue)
        self.enqueue_ranges = ThreadIntervals(self.sdk_trace.enqueue)
        self.dequeue_ranges = ThreadIntervals(self.sdk_trace.dequeue)
        self.api_ranges = ThreadIntervals(self.sdk_trace.apis)

        # Native samples override the SDK clock conversion at their own counter coordinates.
        markers, windows = raw["host_observation"], []
        self.signals = {i for i, point in enumerate(raw["points"]) if point["side"] == "signal"}
        self.scopes, self.points, self.excluded = {}, {}, []
        for row in markers["intervals"]:
            interval = self.native_interval(row)
            name = row["name"]
            if name == "prologue.window":
                windows.append(interval)
            elif name.startswith(("prologue.scope/", "prologue.point/")):
                prefix, number = name.split("/")
                identity = int(number)
                index = self.scopes if prefix == "prologue.scope" else self.points

                if identity in index:
                    raise ValueError(f"duplicate native marker: {name}")
                index[identity] = interval
                if index is self.points and identity not in self.signals:
                    self.excluded.append(interval)
            elif name in {"prologue.observer", "prologue.auxiliary"}:
                self.excluded.append(interval)

        if len(windows) != 1:
            raise ValueError("native recording requires one closed observation window")
        self.window, = windows

        # A closed service contributes its own host interval, outside the physical marker owner index.
        self.marker_ranges = ThreadIntervals(list(self.scopes.values()))
        self.closed_scopes = set()
        for scope in raw["scopes"]:
            identity = scope["id"]
            if "service" in scope:
                if identity in self.scopes:
                    raise ValueError(f"service has two competing host observations: {identity}")
                self.scopes[identity] = self.native_interval({
                    **scope["host_interval"], "thread": scope["thread"], "name": f"prologue.scope/{identity}",
                })

            if "service" in scope or scope["parent"] in self.closed_scopes:
                self.closed_scopes.add(identity)

        if set(self.scopes) != set(range(1, len(raw["scopes"]))):
            raise ValueError("native scope metadata and recorded CPU markers differ")
        self.scope_ranges = ThreadIntervals(list(self.scopes.values()))
        self.excluded_ranges = ThreadIntervals(self.excluded)

        self.runtime: list[NativeInterval] = []
        for row in read_jsonl(runtime / f"{markers['process']}.jsonl"):
            call = NativeCall.read(row)
            if call.result != 0:
                raise RuntimeError(f"native runtime call failed: {call.api} ({call.result})")
            interval = native_interval(call)
            self.index_native_times(interval, call.begin_raw_ns, call.end_raw_ns)
            self.runtime.append(interval)

        self.runtime_ranges = ThreadIntervals(self.runtime)
        self.queues = QueueSlots(self.runtime, self.apis, self.sdk_trace.tasks, flips)

    def native_interval(self, row: dict) -> Interval[HostMarker]:
        marker = HostMarker(row.get("name", ""), row["begin_raw_ns"], row["end_raw_ns"])
        interval = Interval(row["begin_counter"], row["end_counter"], row["thread"], marker)
        self.index_native_times(interval, marker.begin_raw_ns, marker.end_raw_ns)
        return interval

    def index_native_times(self, interval: Interval, begin: int, end: int) -> None:
        for resource in (f"thread/{interval.thread}", f"service/{interval.thread}"):
            times = self._host_times[resource]
            times[interval.begin] = begin
            times[interval.end] = end

    @staticmethod
    def queue_index(intervals: Iterable[QueueInterval]) -> dict[int, QueueInterval]:
        result = {}
        for interval in intervals:
            correlation = interval.record.correlation_id
            if correlation in result:
                raise ValueError(f"duplicate native queue correlation: {correlation}")
            result[correlation] = interval
        return result

    def origin(self, interval: Interval) -> Interval:
        # Both SDK and interposer records use this queue index on the same counter grid.
        key = interval.thread, interval.begin, interval.end
        if key not in self.origins:
            dequeue = self.dequeue_ranges.enclosing(interval)
            self.origins[key] = None if dequeue is None else self.enqueue[dequeue.record.correlation_id]
        origin = self.origins[key]
        return interval if origin is None else origin

    def native_api(self, native: NativeInterval) -> ApiInterval:
        calls = [api for api in self.api_ranges.inside(native) if api.record.api_id == native.record.api]
        if len(calls) != 1:
            raise ValueError(f"native call does not identify one profiler API: {native.record.api}")
        return calls[0]

    def reserved_host_intervals(self, repeated_host_waits: set[tuple[int, int]]) -> Iterator[tuple[int, int, int]]:
        for interval in self.runtime:
            call = interval.record
            identity = call.thread, call.begin_counter
            if identity in repeated_host_waits:
                continue
            if call.api in HOST_WAITS or (call.api == "aclrtMemcpy" and call.bytes):
                yield call.thread, call.begin_raw_ns, call.end_raw_ns

    def point_api(self, identity: int) -> ApiInterval:
        marker = self.points[identity]
        queues = self.enqueue_ranges.inside(marker)
        if len(queues) != 1:
            raise ValueError(f"device point {identity} does not have one native enqueue")
        dequeue = self.dequeue[queues[0].record.correlation_id]
        calls = [api for api in self.api_ranges.inside(dequeue) if api.record.api_id == "aclrtRecordEvent"]
        if len(calls) != 1:
            raise ValueError(f"device point {identity} does not identify one record API")
        return calls[0]

    def host_interval(self, interval):
        resource = f"thread/{interval.thread}"
        return interval.thread, self.host_time(resource, interval.begin), self.host_time(resource, interval.end)

    def host_time(self, resource, position):
        times = self._host_times[resource]
        measured = times[position]

        # SDK boundaries retain their counter keys. Convert only the coordinates a consumer actually uses.
        if measured is _SDK_HOST_TIME:
            measured = self.host_counter.timestamp(position)
            times[position] = measured
        return measured

    def dequeued_intervals(self):
        for identity, dequeue in self.dequeue.items():
            observer_owned = self.excluded_ranges.enclosing(self.enqueue[identity]) is not None
            yield self.host_interval(dequeue), observer_owned
