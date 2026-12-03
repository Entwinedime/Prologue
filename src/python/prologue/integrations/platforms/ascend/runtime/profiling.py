"""Record native markers, thread activity and calibrated host service windows."""

from __future__ import annotations

import ctypes
import os
import re
import threading
import time
from collections import Counter
from collections.abc import Callable, Iterable
from contextlib import ExitStack, contextmanager, nullcontext
from contextvars import ContextVar
from dataclasses import asdict, dataclass
from inspect import signature
from pathlib import Path
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns
from typing import Any

import torch
import torch_npu

from prologue.common.io import read_jsonl, write_json
from prologue.integrations.platforms.ascend.clock import HostClockCalibration, HostClockSample
from prologue.integrations.platforms.ascend.placement import WorkerPlacement, read_cpu_list


def native_function(library, symbol, result, *operands):
    function = getattr(library, symbol)
    function.argtypes, function.restype = operands, result
    return function


class WorkerThread(ctypes.Structure):
    _fields_ = [("local", ctypes.c_int), ("kernel", ctypes.c_uint32)]


class TraceLayout(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("id", "first", "second")]


class WakeLayout(ctypes.Structure):
    _fields_ = [(name, ctypes.c_uint32) for name in ("id", "recipient", "producer", "flags")]


class AscendThreadActivity:
    trace_events = Path("/opt/prologue/trace-events")
    host_tasks = Path("/opt/prologue/host-proc/self/task")
    kernel_fields = (
        ("sched/sched_switch", (("prev_pid", 4), ("prev_state", 8))),
        ("syscalls/sys_enter_futex", (("uaddr", 8), ("op", 8))),
        ("syscalls/sys_exit_futex", (("ret", 8),)),
    )

    def __init__(self):
        bridge = ctypes.PyDLL(None)
        self.open = native_function(
            bridge, "prologue_thread_activity_start", ctypes.c_void_p,
            ctypes.POINTER(WorkerThread), ctypes.c_size_t, ctypes.POINTER(TraceLayout), ctypes.POINTER(WakeLayout),
            ctypes.POINTER(ctypes.c_int), ctypes.c_size_t,
        )
        self.close = native_function(
            bridge, "prologue_thread_activity_stop", ctypes.c_int,
            ctypes.c_void_p, ctypes.c_char_p,
        )

    @classmethod
    def layout(cls, event, layout_type, fields):
        source = cls.trace_events / event
        observed = {name: (int(offset), int(size)) for name, offset, size in re.findall(
            r"field:[^;]*?\b(\w+);\s+offset:(\d+);\s+size:(\d+);", (source / "format").read_text(),
        )}
        if observed.get("common_type") != (0, 2) or any(observed.get(name, (0, 0))[1] != size for name, size in fields):
            raise ValueError(f"unsupported worker tracepoint layout: {event}")
        return layout_type(int((source / "id").read_text()), *(observed[name][0] for name, _ in fields))

    @classmethod
    def owned_threads(cls):
        threads = []
        for task in cls.host_tasks.iterdir():
            try:
                status = (task / "status").read_text()
            except FileNotFoundError:
                continue
            namespace, = (line for line in status.splitlines() if line.startswith("NSpid:"))
            values = namespace.split()
            threads.append(WorkerThread(int(values[-1]), int(values[1])))
        return threads

    @staticmethod
    def online_cpus():
        cpus = read_cpu_list(WorkerPlacement.online_cpus)
        return (ctypes.c_int * len(cpus))(*cpus)

    def start(self, *, detailed=False):
        layouts, wake, cpus = None, None, ()
        if detailed:

            # The host proc view is used only for this worker's kernel thread identities.
            selected = self.owned_threads()
            layouts = (TraceLayout * len(self.kernel_fields))(
                *(self.layout(event, TraceLayout, fields) for event, fields in self.kernel_fields),
            )
            wake = self.layout("sched/sched_waking", WakeLayout, (("pid", 4), ("common_pid", 4), ("common_flags", 1)))
            cpus = self.online_cpus()
        else:
            selected = [WorkerThread(int(task.name), 0) for task in Path("/proc/self/task").iterdir()]

        threads = (WorkerThread * len(selected))(*selected)
        self.handle = self.open(threads, len(threads), layouts, ctypes.byref(wake) if wake is not None else None,
                                cpus if detailed else None, len(cpus))
        if not self.handle:
            raise RuntimeError("cannot open CPU activity observation for the native worker")

    def finish(self, output):
        if self.close(self.handle, os.fsencode(output)):
            raise RuntimeError("cannot publish native CPU activity evidence")

    @contextmanager
    def record(self, output):
        self.start(detailed=True)
        try:
            yield
        finally:
            self.finish(output)


class AscendSpecializations:
    def __init__(self) -> None:
        from triton.runtime.jit import JITFunction

        self.runtime = JITFunction
        self.started = False
        self.loads = []

    def start(self) -> None:
        self.previous_hook = self.runtime.cache_hook
        self.runtime.cache_hook = self.loaded
        self.started = True

    def loaded(self, **event):
        function = event["fn"]
        self.loads.append({
            "kernel": f"{function.module}.{function.name}",
            "specialization": str(event["key"]),
            "raw_ns": clock_gettime_ns(CLOCK_MONOTONIC_RAW),
        })
        return self.previous_hook(**event) if self.previous_hook is not None else False

    def finish(self) -> list[dict]:
        self.runtime.cache_hook = self.previous_hook
        return self.loads


class NativeBridge:
    def __init__(self) -> None:
        bridge = ctypes.PyDLL(None)
        self.timing_start = native_function(bridge, "prologue_runtime_timing_start", ctypes.c_int)
        self.timing_stop = native_function(
            bridge, "prologue_runtime_timing_stop", ctypes.c_int, ctypes.c_char_p, ctypes.c_char_p,
        )
        self.host_clock = native_function(
            bridge, "prologue_sample_host_clock", ctypes.c_int, ctypes.POINTER(ctypes.c_uint64),
        )
        self.runtime_enabled = native_function(bridge, "prologue_set_runtime_enabled", ctypes.c_int, ctypes.c_int)
        self.host_sample = native_function(
            bridge, "prologue_sample_host", ctypes.c_int, ctypes.POINTER(ctypes.c_uint64),
        )
        self.service_scope = native_function(bridge, "prologue_set_service_scope", ctypes.c_int64, ctypes.c_int64)

    def enable_structure(self, enabled: int) -> None:
        if self.runtime_enabled(enabled):
            raise RuntimeError("native runtime structure recording failed")

    def sample_host_clock(self) -> HostClockSample:
        values = (ctypes.c_uint64 * 3)()
        if self.host_clock(values):
            raise RuntimeError("cannot sample the native host clock")
        return HostClockSample(*values)


class ClockCheckpoints:
    def __init__(self, host: Callable[[], HostClockSample], device: Callable[[], dict] | None = None) -> None:
        self.host = host
        self.device = device
        self.host_samples: list[HostClockSample] = []
        self.device_samples: list[dict] = []
        self.done = threading.Event()
        self.error: Exception | None = None

    def sample(self) -> None:
        self.host_samples.append(self.host())
        if self.device is not None:
            self.device_samples.append(self.device())

    def run(self) -> None:
        try:
            while not self.done.wait(2.0):
                self.sample()
        except Exception as error:
            self.error = error

    def start(self) -> None:
        self.sample()
        self.thread = threading.Thread(target=self.run, name="prologue-clock", daemon=True)
        self.thread.start()

    def stop(self) -> None:
        self.done.set()
        self.thread.join()
        if self.error is not None:
            raise self.error
        self.sample()

    def document(self) -> dict:
        calibration = HostClockCalibration(self.host_samples)
        return {
            "host_clock": [asdict(sample) for sample in self.host_samples],
            "host_calibration": calibration.diagnostics(),
            "device_clock": self.device_samples,
        }


@dataclass(frozen=True, slots=True)
class QueueMark:
    thread: int
    correlation: int
    name: str
    coordinate: int
    enqueue: bool
    start: bool


@dataclass(frozen=True, slots=True)
class QueueInterval:
    thread: int
    name: str
    begin: int
    finish: int


def pair_queue_marks(marks: Iterable[QueueMark]) -> tuple[dict[int, QueueInterval], dict[int, QueueInterval]]:
    starts: dict[tuple[bool, int, str], int] = {}
    enqueues: dict[int, QueueInterval] = {}
    dequeues: dict[int, QueueInterval] = {}

    # SDK pairing consumes the latest start for each direction, thread and name, then clears older starts.
    for mark in sorted(marks, key=lambda item: item.coordinate):
        key = mark.enqueue, mark.thread, mark.name
        if mark.start:
            starts[key] = mark.coordinate
        elif (begin := starts.pop(key, None)) is not None:
            intervals = enqueues if mark.enqueue else dequeues
            if mark.correlation in intervals:
                raise ValueError("host queue evidence repeats a native correlation")
            intervals[mark.correlation] = QueueInterval(mark.thread, mark.name, begin, mark.coordinate)
    return enqueues, dequeues


def decode_queue_marks(profile: Path) -> tuple[bool, list[QueueMark]]:
    from torch_npu.profiler.analysis._profiler_config import ProfilerConfig
    from torch_npu.profiler.analysis.prof_bean._op_mark_bean import OpMarkEnum
    from torch_npu.profiler.analysis.prof_common_func._file_tag import FileTag
    from torch_npu.profiler.analysis.prof_parse._fwk_file_parser import FwkFileParser

    configuration = ProfilerConfig()
    configuration.load_info(str(profile))
    marks = [
        QueueMark(bean.tid, bean.corr_id, bean.origin_name, bean._constant_data[OpMarkEnum.TIME_NS.value],
                  bean.is_enqueue, bean.is_enqueue_start or bean.is_dequeue_start)
        for bean in FwkFileParser(str(profile)).get_file_data_by_tag(FileTag.OP_MARK)
    ]
    return configuration._syscnt_enable, marks


class AscendHostProfile:
    def __init__(self, directory: Path) -> None:
        self.directory = directory
        self.specializations = AscendSpecializations()
        self.activity = AscendThreadActivity()
        self.bridge = NativeBridge()
        self.checkpoints = ClockCheckpoints(self.bridge.sample_host_clock)

    def start(self) -> None:
        from torch.autograd import _enable_record_function
        from torch_npu import profiler

        self.profiler = profiler.profile(
            activities=[profiler.ProfilerActivity.CPU],
            on_trace_ready=profiler.tensorboard_trace_handler(str(self.directory / "host-profile"), analyse_flag=False),
        )
        with ExitStack() as cleanup:
            self.checkpoints.start()
            cleanup.callback(self.checkpoints.stop)
            if self.bridge.timing_start():
                raise RuntimeError("cannot start native host timing")
            cleanup.callback(self.stop_runtime)
            self.profiler.start()
            cleanup.callback(self.profiler.stop)

            # Queue marks originate in the native worker even with ATen range callbacks disabled.
            _enable_record_function(False)
            cleanup.callback(_enable_record_function, True)
            self.activity.start()
            cleanup.callback(self.activity.finish, self.directory / "thread-activity.jsonl")
            self.specializations.start()
            cleanup.callback(self.specializations.finish)
            self.cleanup = cleanup.pop_all()

    def stop_runtime(self) -> None:
        if self.bridge.timing_stop(os.fsencode(self.directory / "runtime-timing.jsonl"),
                                   os.fsencode(self.directory / "queue-mark-spans.jsonl")):
            raise RuntimeError("cannot publish native runtime timing evidence")

    def finish(self) -> dict:
        self.cleanup.close()
        clocks = self.directory / "host-clock.json"
        write_json(clocks, self.checkpoints.document(), replace=False)
        profile, = (self.directory / "host-profile").glob("*_ascend_pt")
        queues = self.directory / "host-queues.json"
        marks = self.directory / "queue-mark-spans.jsonl"
        measured = self.queue_intervals(profile, self.checkpoints.host_samples, marks)
        write_json(queues, measured, replace=False)
        return {
            "profile": str(profile.relative_to(self.directory)), "queues": queues.name, "clocks": clocks.name,
            "activity": "thread-activity.jsonl", "runtime": "runtime-timing.jsonl", "queue_marks": marks.name,
            "specialization_loads": self.specializations.loads,
        }

    @staticmethod
    def queue_intervals(profile: Path, samples: list[HostClockSample], mark_path: Path) -> dict:
        counter_enabled, raw_marks = decode_queue_marks(profile)
        enqueues, dequeues = pair_queue_marks(raw_marks)
        marks = read_jsonl(mark_path)
        clock = HostClockCalibration(samples)
        if counter_enabled:
            timestamp = clock.timestamp
            radius = max((sample.end_raw_ns - sample.begin_raw_ns + 1) // 2 for sample in samples)
            correction = [-radius, radius]
        else:
            # This SDK's GetClockTime fallback is CLOCK_MONOTONIC_RAW in integer nanoseconds.
            lower = samples[0].begin_raw_ns - (samples[1].begin_raw_ns - samples[0].begin_raw_ns)
            upper = samples[-1].end_raw_ns + (samples[-1].end_raw_ns - samples[-2].end_raw_ns)
            if any(not lower <= mark.coordinate <= upper for mark in raw_marks):
                raise ValueError("SDK host timestamps are outside the sampled monotonic RAW clock")
            timestamp = int
            correction = [0, 0]
        del raw_marks

        expected = Counter(
            (interval.thread, endpoint)
            for intervals in (enqueues, dequeues)
            for interval in intervals.values()
            for endpoint in (interval.begin, interval.finish)
        )
        recorder = []
        for thread, start, end in marks:
            key = thread, start
            if (remaining := expected.get(key, 0)) == 1:
                del expected[key]
            elif remaining:
                expected[key] = remaining - 1
            if counter_enabled:
                _, begin = clock.bounds(start)
            else:
                begin = start
                if not lower <= begin <= end <= upper:
                    raise ValueError("SDK recorder timestamps are outside the sampled monotonic RAW clock")
            if begin < end:
                recorder.append((thread, begin, end))
        if expected:
            raise ValueError("host queue evidence is missing recorder boundaries")

        def interval(item: QueueInterval) -> list[int]:
            return [item.thread, timestamp(item.begin), timestamp(item.finish)]

        return {
            "clock": "monotonic_raw_ns",
            "sdk_clock": "counter" if counter_enabled else "monotonic_raw_ns",
            "clock_samples": [asdict(sample) for sample in samples],
            "clock_calibration": clock.diagnostics() if counter_enabled else None,
            "raw_correction_ns": correction,
            "unpaired": len(enqueues.keys() ^ dequeues.keys()),
            "observer_intervals": recorder,
            "commands": [
                [command.name, interval(enqueues[key]), interval(command)]
                for key, command in dequeues.items() if key in enqueues
            ],
        }


class AscendLightweightProfile:
    """Collect NPU task timing and clock references with the native structure recorder disabled."""

    def __init__(self, directory: Path) -> None:
        self.directory = directory
        self.bridge = NativeBridge()
        device = torch_npu.npu.current_device()
        self.checkpoints = ClockCheckpoints(self.bridge.sample_host_clock, lambda: AscendMarkers.sample_clock(device))

    def start(self) -> None:
        from torch_npu import profiler

        self.bridge.enable_structure(0)
        self.profiler = profiler.profile(
            activities=[profiler.ProfilerActivity.NPU],
            experimental_config=profiler._ExperimentalConfig(
                profiler_level=profiler.ProfilerLevel.Level0, aic_metrics=profiler.AiCMetrics.AiCoreNone,
            ),
            on_trace_ready=profiler.tensorboard_trace_handler(
                str(self.directory / "device-profile"), analyse_flag=False,
            ),
        )
        self.checkpoints.start()
        try:
            self.profiler.start()
        except Exception:
            self.checkpoints.stop()
            raise

    def finish(self) -> dict[str, str]:
        try:
            torch_npu.npu.synchronize()
        finally:
            try:
                self.profiler.stop()
            finally:
                self.checkpoints.stop()
        profile, = (self.directory / "device-profile").glob("*_ascend_pt")
        clock = self.directory / "clocks.json"
        write_json(clock, self.checkpoints.document(), replace=False)
        return {"profile": str(profile.relative_to(self.directory)), "clocks": clock.name}


class AscendMarkers:
    @staticmethod
    def sample_clock(user_device: int) -> dict:
        acl = ctypes.CDLL("libascendcl.so")
        device_id = native_function(
            acl, "aclrtGetLogicDevIdByUserDevId", ctypes.c_int,
            ctypes.c_int32, ctypes.POINTER(ctypes.c_int32),
        )
        device = ctypes.c_int32()
        status = device_id(user_device, ctypes.byref(device))

        if status:
            raise RuntimeError(f"Ascend clock device mapping failed: {status}")

        sample = native_function(
            ctypes.CDLL(None), "prologue_sample_device", ctypes.c_int,
            ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint64),
        )
        values = (ctypes.c_uint64 * 3)()

        # The native helper brackets only the actual queries; Python releases the GIL outside that interval.
        status = sample(device.value, values)
        if status:
            raise RuntimeError(f"Ascend native clock acquisition failed: {status}")
        counter, begin, end = values
        return {"device": device.value, "counter": counter, "begin_raw_ns": begin, "end_raw_ns": end}

    def __init__(self, *, detailed_timing: bool) -> None:
        self.points: list[dict[str, Any]] = []
        self.stream_events: dict[Any, Any] = {}
        self.lock = threading.Lock()
        self.recording = ContextVar("observer_point", default=False)
        self.clock_samples = []
        self.observing = False
        self.intervals = []
        self.activity = None
        self.specializations = AscendSpecializations() if detailed_timing else None

        bridge = NativeBridge()
        self.enable_native = bridge.enable_structure
        self.enable_native(0)
        self.host_sample = bridge.host_sample
        self.native_service = bridge.service_scope

    @contextmanager
    def window(self, activity=None):
        observer = nullcontext() if activity is None else AscendThreadActivity().record(activity)
        if self.specializations is not None:
            self.specializations.start()

        try:
            with observer:
                self.clock_samples.append(self.sample_clock(torch_npu.npu.current_device()))
                self.observing = True
                try:
                    with self.scope("prologue.window"):
                        self.enable_native(1)
                        try:
                            yield
                        finally:
                            self.enable_native(0)
                finally:
                    self.observing = False
                    self.clock_samples.append(self.sample_clock(torch_npu.npu.current_device()))
        finally:
            if self.specializations is not None:
                self.specializations.finish()

        self.activity = activity

    @staticmethod
    def synchronize():
        torch_npu.npu.synchronize()

    @staticmethod
    def environment():
        return {"torch": torch.__version__, "torch_npu": torch_npu.__version__,
                "device": torch_npu.npu.get_device_name(), "device_index": torch_npu.npu.current_device()}

    def timing_evidence(self):

        # A submitted operation can finish after the host window closes. Every caller exports after its device fence.
        drained = self.sample_clock(torch_npu.npu.current_device())
        result = {"device_clock": [*self.clock_samples, drained], "host_observation": self.host_observation()}
        if self.specializations is not None:
            result["specialization_loads"] = self.specializations.loads
        return result

    def checkpoint(self) -> None:
        if not self.observing:
            return
        elapsed_ns = time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW) - self.clock_samples[-1]["end_raw_ns"]
        if elapsed_ns < 1_000_000_000:
            return

        # Sampling cadence controls observation overhead; the actual independent snapshots define the clock segments.
        with self.scope("prologue.observer"):
            self.clock_samples.append(self.sample_clock(torch_npu.npu.current_device()))

    def timestamp(self, record, side):
        sample = (ctypes.c_uint64 * 2)()
        if self.host_sample(sample):
            raise RuntimeError("cannot sample native marker time")
        record[f"{side}_counter"], record[f"{side}_raw_ns"] = sample

    def host_observation(self):
        result = {"process": os.getpid(), "intervals": self.intervals}
        if self.activity is not None:
            result["activity"] = self.activity.name
        return result

    @contextmanager
    def scope(self, name: str):
        if not self.observing:
            yield
            return
        record = {"name": name, "thread": threading.get_native_id()}
        self.intervals.append(record)
        with self.service_scope(record):
            yield

    @contextmanager
    def service_scope(self, interval):

        # Ordering uses the same CPU counter as SDK enqueue/API records; measurements stay in RAW time.
        self.timestamp(interval, "begin")
        try:
            yield
        finally:
            self.timestamp(interval, "end")

    @contextmanager
    def service_execution(self, scope: int, execution: dict):

        # Driver submissions carry the caller identity even on native executor threads without Torch callbacks.
        previous = self.native_service(scope)
        execution["thread"] = threading.get_native_id()
        try:
            with self.service_scope(execution):
                yield
        finally:
            self.native_service(previous)

    @contextmanager
    def native_point(self, scope: int, side: str):
        with self.lock:
            identity = len(self.points)
            self.points.append({"scope": scope, "side": side})
        token = self.recording.set(True)
        try:
            with self.scope(f"prologue.point/{identity}"):
                yield identity
        finally:
            self.recording.reset(token)

    def point(self, scope: int, side: str, stream=None) -> int:
        stream = torch_npu.npu.current_stream() if stream is None else stream

        # Nobody waits on observer handles; each repeated record has its own SDK measurement and point identity.
        with self.native_point(scope, side) as identity, self.lock:
            event = self.stream_events.get(stream)
            if event is None:
                event = torch_npu.npu.Event()
                self.stream_events[stream] = event
            event.record(stream)
        return identity

    def release(self) -> None:
        with self.scope("prologue.observer"), self.lock:
            self.stream_events.clear()


class AscendProfiling:
    @staticmethod
    def configuration(original, configuration, *args, **kwargs):
        arguments = signature(original).bind(configuration, *args, **kwargs)

        # Keep the native trace level and HCCL/API data; no structural consumer reads AI Core counters.
        arguments.arguments["aic_metrics"] = torch_npu.profiler.AiCMetrics.AiCoreNone
        return original(*arguments.args, **arguments.kwargs)

    @staticmethod
    def handler(original, directory, *args, **kwargs):

        # Native recording must close before CPU-only SDK export and graph production begin.
        kwargs["analyse_flag"] = False
        return original(directory, *args, **kwargs)

    @classmethod
    def hooks(cls):
        return {
            "torch_npu.profiler._ExperimentalConfig.__init__": cls.configuration,
            "torch_npu.profiler.tensorboard_trace_handler": cls.handler,
        }
