"""Index native calls and associate device work with recorded service executions."""

import struct
from collections import defaultdict
from collections.abc import Callable, Iterable
from dataclasses import dataclass
from decimal import Decimal
from itertools import chain
from math import prod
from operator import attrgetter
from pathlib import Path
from typing import TYPE_CHECKING, TypeVar

from prologue.common.io import read_jsonl
from prologue.integrations.platforms.ascend.trace_store import (
    HOST_WAITS,
    STREAM_WAITS,
    ApiInterval,
    DeviceTaskIntervals,
    HostMarker,
    Interval,
    NativeCall,
    NativeInterval,
    QueueSlots,
    SdkNotification,
    SdkQueue,
    SdkTask,
    ThreadIntervals,
    device_streams,
    event_records,
    native_interval,
    read_ascend_clock,
    read_host_counter,
    read_sdk_trace,
    task_flips,
)

if TYPE_CHECKING:
    from .commands import StreamCommand

_SDK_HOST_TIME = object()
Record = TypeVar("Record")


class HcclNotifications:
    def __init__(self, rows: list[SdkNotification]) -> None:
        self.tasks: dict[tuple[int, int, int, Decimal], SdkNotification | None] = {}
        for row in rows:
            # Duplicate annotations are ambiguous even when they agree.
            self.tasks[row.task] = None if row.task in self.tasks else row

    def observed(
        self, commands: Iterable["StreamCommand"], interval: Callable[[SdkTask], tuple[int, int]],
    ) -> list[list[int | str]]:
        signals = []
        for command in commands:
            row = command.source.record
            key = row.stream, row.task, row.subtask, row.timestamp
            if key not in self.tasks:
                continue
            endpoint = self.tasks[key]
            if endpoint is None:
                return []

            # A record can signal after it starts. A wait can finish only after the signal has arrived.
            start, finish = interval(row)
            signals.append([endpoint.side, endpoint.source, endpoint.destination, endpoint.notify_id,
                            start if endpoint.side == "record" else finish])

        return signals


def uses_peer_service(scope: dict) -> bool:
    exchange = scope.get("communication")

    # Variable row exchanges keep their transport service as the active peers change.
    return exchange is not None and ("peer_rows" in scope or exchange["required"] == exchange["members"])


class SynchronousCopy:
    directions = {"host_to_device": 1, "device_to_host": 2}  # aclrtMemcpyKind

    @classmethod
    def matches(cls, native: NativeCall, address: str, size: int, direction: str) -> bool:
        return (native.direction == cls.directions[direction] and native.source == address
                and native.bytes == size)

    @classmethod
    def operand(cls, native: NativeCall, scope: dict) -> dict | None:
        if native.direction not in cls.directions.values() or native.result != 0:
            return None
        inputs = ((port["name"], port["tensor"]) for port in scope["ports"]
                  if port["direction"] == "input" and port["tensor"] is not None)
        operands = []

        for name, tensor in chain(inputs, scope.get("local_copies", {}).items()):
            source = tensor.get("copy_source")
            if source and cls.matches(
                native, source["address"], source["element_bytes"] * prod(tensor["shape"]), source["direction"]
            ):
                operands.append({
                    "operand": name, "tensor": {"dtype": tensor["dtype"], "shape": tensor["shape_rule"]},
                    "element_bytes": source["element_bytes"],
                    "caller": source["caller"], "implementation": native.api, "direction": source["direction"],
                })

        # A coincident size, a slice or ambiguous aliases cannot bind the service to a target port.
        return operands[0] if len(operands) == 1 else None


@dataclass(frozen=True, slots=True)
class ServiceExecution:
    scope: int
    thread: int
    begin: int
    end: int


class ServiceExecutions:
    def __init__(self, scopes: list[dict], queues: QueueSlots) -> None:
        owners = {scope["id"]: scope for scope in scopes}
        self.executions = [
            ServiceExecution(scope["id"], call["thread"], call["begin_counter"], call["end_counter"])
            for scope in scopes for call in scope["service"]["executions"]
        ]
        by_owner = defaultdict(list)

        for index, call in enumerate(self.executions):
            by_owner[call.scope, call.thread].append((index, call))

        self.submissions = {}
        queue_owners = {}
        for stream, native in queues.submissions:
            row = native.record
            if row.service < 0:
                continue

            matches = [
                (index, call) for index, call in by_owner[row.service, native.thread]
                if call.begin <= native.begin and native.end <= call.end
            ]

            (index, call), = matches

            # Shared queues must remain ordered by the caller thread retained in the coarse graph.
            owner = owners[call.scope]["thread"]
            if queue_owners.setdefault(stream, owner) != owner:
                raise ValueError("transport queue crosses service callers; its ordering requires an explicit interface")
            self.submissions.setdefault(stream, []).append((native, index))

        self.streams = set(self.submissions)
        if any(stream in self.streams and native.record.service < 0 for stream, native in queues.submissions):
            raise ValueError("a transport queue also carries work outside its declared services")

    def assign(self, tasks: list["DeviceTask"]) -> None:
        grouped = {stream: [] for stream in self.streams}
        for task in tasks:
            if task.stream in grouped:
                grouped[task.stream].append(task)

        for stream, submissions in self.submissions.items():
            if any(left[0].end > right[0].begin for left, right in zip(submissions, submissions[1:], strict=False)):
                raise ValueError("concurrent private-queue submissions have no established order")

            # Driver submission sizes define correspondence, independently of CPU/device clock calibration.
            payload = sorted(grouped[stream], key=lambda task: task.begin)
            expected = sum(native.record.tasks for native, _ in submissions)
            if len(payload) != expected:
                raise ValueError(f"private queue {stream} submission/task coverage differs: {expected}/{len(payload)}")

            position = 0
            for native, execution in submissions:
                count = native.record.tasks
                for task in payload[position:position + count]:
                    task.service = self.executions[execution].scope

                position += count


@dataclass(slots=True)
class DeviceTask:
    begin: int
    end: int
    record: SdkTask
    service: int | None = None

    @property
    def stream(self) -> int:
        return self.record.stream


@dataclass(frozen=True, slots=True)
class DevicePoint:
    host: Interval[HostMarker]
    api: ApiInterval
    task: DeviceTask
    stream: int


class AscendTrace:
    stream_waits = STREAM_WAITS

    def __init__(self, profile: Path, runtime: Path, raw: dict, trace: Path, *, evidence: bool = False) -> None:
        flips = task_flips(profile)
        (self.cann,) = profile.glob("PROF_*")
        (device,) = self.cann.glob("device_*")
        self.clock = read_ascend_clock(device, raw["device_clock"])
        self.task_times = DeviceTaskIntervals(trace.parent)
        self._host_times = defaultdict(dict)
        self.origins: dict[tuple[int, int, int], Interval[SdkQueue] | None] = {}
        self.host_counter = read_host_counter(profile)
        self.sdk_trace = read_sdk_trace(trace, self.host_counter)

        for interval in (*self.sdk_trace.apis, *self.sdk_trace.enqueue, *self.sdk_trace.dequeue):
            times = self._host_times[f"thread/{interval.thread}"]
            times[interval.begin] = _SDK_HOST_TIME
            times[interval.end] = _SDK_HOST_TIME
        self.apis = self.index_by(self.sdk_trace.apis, attrgetter("connection_id"))

        self.enqueue = self.queue_index(self.sdk_trace.enqueue)
        self.dequeue = self.queue_index(self.sdk_trace.dequeue)
        self.enqueue_ranges = ThreadIntervals(self.sdk_trace.enqueue)
        self.dequeue_ranges = ThreadIntervals(self.sdk_trace.dequeue)
        self.api_ranges = ThreadIntervals(self.sdk_trace.apis)

        markers = self._index_markers(raw)
        self._load_runtime(runtime / f"{markers['process']}.jsonl", flips)
        self.notifications = HcclNotifications(self.sdk_trace.notifications) if evidence else None
        self._bind_device_tasks(raw["scopes"], flips)

    def _index_markers(self, raw: dict) -> dict:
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
                index[identity] = interval
                if index is self.points and identity not in self.signals:
                    self.excluded.append(interval)
            elif name in {"prologue.observer", "prologue.auxiliary"}:
                self.excluded.append(interval)

        (self.window,) = windows

        # A closed service contributes its own host interval, outside the physical marker owner index.
        self.closed_scopes = set()
        for scope in raw["scopes"]:
            identity = scope["id"]
            if "service" in scope:
                self.scopes[identity] = self.native_interval(
                    {
                        **scope["host_interval"],
                        "thread": scope["thread"],
                        "name": f"prologue.scope/{identity}",
                    }
                )
            if "service" in scope or scope["parent"] in self.closed_scopes:
                self.closed_scopes.add(identity)

        self.scope_ranges = ThreadIntervals(list(self.scopes.values()))
        self.excluded_ranges = ThreadIntervals(self.excluded)
        return markers

    def _load_runtime(self, path: Path, flips: dict) -> None:
        self.runtime: list[NativeInterval] = []
        for row in read_jsonl(path):
            call = NativeCall.read(row)
            if call.result != 0:
                raise RuntimeError(f"native runtime call failed: {call.api} ({call.result})")
            interval = native_interval(call)
            self.index_native_times(interval, call.begin_raw_ns, call.end_raw_ns)
            self.runtime.append(interval)

        self.runtime_ranges = ThreadIntervals(self.runtime)
        self.queues = QueueSlots(self.runtime, self.apis, self.sdk_trace.tasks, flips)

    def _bind_device_tasks(self, scopes: list[dict], flips: dict) -> None:
        self.tasks: dict[int, list[DeviceTask]] = defaultdict(list)
        self.device_tasks = []

        # The ordinal separates native entry and completion even when both share a timestamp.
        for tasks in device_streams(self.sdk_trace.tasks, self.task_times, flips).values():
            for order, row in enumerate(tasks):
                task = DeviceTask(2 * order, 2 * order + 1, row)
                self.tasks[task.record.connection_id].append(task)
                self.device_tasks.append(task)

        services = [scope for scope in scopes if "service" in scope]
        self.services = ServiceExecutions(services, self.queues)
        for native in self.runtime:
            row = native.record
            if row.api.startswith("aclrt") and row.stream_status == 0 and row.stream in self.services.streams:
                raise ValueError(
                    "a private transport queue has external runtime operations; explicit ports are required"
                )

        self.services.assign(self.device_tasks)
        self.synchronizations = list(event_records(self.runtime, HOST_WAITS | self.stream_waits))
        self.device_points = {identity: self.device_point(identity) for identity in self.points}
        self.observer_connections = {
            point.api.record.connection_id
            for identity, point in self.device_points.items()
            if identity not in self.signals
        }

    def device_interval(self, row: SdkTask) -> tuple[int, int]:
        return self.clock.interval(self.task_times.interval(row))

    def collective_payloads(self, queues: dict[int, Interval]) -> dict[int, list[int]]:
        if not queues:
            return {}
        calls = ThreadIntervals([Interval(queue.begin, queue.end, queue.thread, {"scope": scope})
                                 for scope, queue in queues.items()])
        records = defaultdict(list)

        # Match the SDK compact HCCL op record to its own worker-thread dequeue interval.
        layout = struct.Struct("=HHIIIQBBQQQ14x")
        for family in ("aging", "unaging"):
            paths = (self.cann / "host/data").glob(f"{family}.compact.hccl_op_info.slice_*")
            slices = sorted((path for path in paths if path.name.rsplit("_", 1)[-1].isdigit()),
                            key=lambda path: int(path.name.rsplit("_", 1)[1]))
            data = b"".join(path.read_bytes() for path in slices)

            for magic, _, _, thread, _, stamp, _, dtype, algorithm, count, _ in layout.iter_unpack(
                data[len(data) % layout.size :]
            ):
                if magic != 0x5A5A:
                    raise ValueError("invalid SDK HCCL op record")
                owner = calls.enclosing(Interval(stamp, stamp, thread, {}))

                if owner is not None:
                    records[owner.record["scope"]].append([dtype, algorithm, count])

        return {scope: rows[0] for scope, rows in records.items() if len(rows) == 1}

    def owner(self, interval: Interval) -> int | None:
        scope = self.scope_ranges.enclosing(interval)
        return None if scope is None else int(scope.record.name.split("/")[1])

    def active_owner(self, interval: Interval) -> int | None:
        if self.excluded_ranges.enclosing(interval) is not None:
            return None
        owner = self.owner(interval)
        return None if owner is None or owner in self.closed_scopes else owner

    def device_point(self, identity: int) -> DevicePoint:
        marker = self.points[identity]
        api = self.point_api(identity)
        native = self.runtime_call(api)

        tasks = self.tasks[api.record.connection_id]
        if (native is None or len(tasks) != 1 or tasks[0].record.task_type != "EVENT_RECORD"
                or native.record.stream_status != 0 or native.record.stream != tasks[0].stream):
            raise ValueError(f"device point {identity} lacks one matching native event on its stream")
        return DevicePoint(marker, api, tasks[0], tasks[0].stream)

    def runtime_call(self, api: ApiInterval) -> NativeInterval | None:
        # Both recordings now use the same counter; the interposer encloses the actual SDK API.
        calls = [native for native in self.runtime_ranges.overlapping(api)
                 if native.contains(api) and native.record.api == api.record.api_id]
        if len(calls) > 1:
            raise ValueError(f"ambiguous native API instance: {api.record.api_id}")
        return calls[0] if calls else None

    def auxiliary(self, task: DeviceTask) -> bool:
        api = self.apis.get(task.record.connection_id)
        return api is not None and self.excluded_ranges.enclosing(self.origin(api)) is not None

    def outside_window(self, task: DeviceTask) -> bool:
        api = self.apis.get(task.record.connection_id)
        if api is None:
            return False
        origin = self.origin(api)
        return origin.end <= self.window.begin or self.window.end <= origin.begin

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
    def index_by(intervals: Iterable[Interval[Record]], key: Callable[[Record], int]) -> dict[int, Interval[Record]]:
        result: dict[int, Interval[Record]] = {}
        for interval in intervals:
            identity = key(interval.record)
            if identity in result:
                raise ValueError(f"SDK intervals repeat identity {identity}: {interval.record}")
            result[identity] = interval
        return result

    @classmethod
    def queue_index(cls, intervals: Iterable[Interval[SdkQueue]]) -> dict[int, Interval[SdkQueue]]:
        return cls.index_by(intervals, attrgetter("correlation_id"))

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
        call, = calls
        return call

    def point_api(self, identity: int) -> ApiInterval:
        marker = self.points[identity]
        enqueue, = self.enqueue_ranges.inside(marker)
        dequeue = self.dequeue[enqueue.record.correlation_id]
        api, = (api for api in self.api_ranges.inside(dequeue) if api.record.api_id == "aclrtRecordEvent")
        return api

    def host_time(self, resource: str, position: int) -> int:
        times = self._host_times[resource]
        measured = times[position]

        # SDK boundaries retain their counter keys. Convert only the coordinates a consumer actually uses.
        if measured is _SDK_HOST_TIME:
            measured = self.host_counter.timestamp(position)
            times[position] = measured
        return measured
