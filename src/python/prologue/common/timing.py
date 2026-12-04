"""Calibrate device timestamps and measure occupied host intervals."""

import gc
from bisect import bisect_right
from collections import defaultdict
from collections.abc import Iterable, Iterator, Sequence
from fractions import Fraction
from itertools import pairwise
from math import ceil, floor
from typing import Self, TypedDict


class GcIsolation:
    """Disable cyclic GC across a live observation window and restore its prior state on exit."""

    def __init__(self) -> None:
        self._active = False
        self._was_enabled = False

    def enter(self) -> None:
        if self._active:
            return
        self._was_enabled = gc.isenabled()
        gc.collect()
        gc.disable()
        self._active = True

    def exit(self) -> None:
        if not self._active:
            return
        self._active = False
        if self._was_enabled:
            gc.enable()

    def __enter__(self) -> Self:
        self.enter()
        return self

    def __exit__(self, *_: object) -> None:
        self.exit()


class DeviceClockSample(TypedDict):
    device: int
    counter: int
    begin_raw_ns: int
    end_raw_ns: int


class ThreadActivity(TypedDict):
    thread: int
    switches: list[tuple[int, bool]]
    lost: bool
    window_ns: tuple[int, int]


NanosecondRange = tuple[int, int]
ThreadRange = tuple[int, int, int]


class DeviceCalibration:
    """Map device counter ticks between independently bracketed RAW snapshots."""

    def __init__(self, samples: Sequence[DeviceClockSample]) -> None:
        if len(samples) < 2 or any(
            sample["device"] != samples[0]["device"] or sample["begin_raw_ns"] > sample["end_raw_ns"]
            for sample in samples
        ) or any(
            left["counter"] >= right["counter"] or left["end_raw_ns"] >= right["begin_raw_ns"]
            for left, right in pairwise(samples)
        ):
            raise ValueError("device clock requires independent, advancing calibration intervals from one device")

        self.device_id = samples[0]["device"]
        self.samples = samples
        self.counters = [sample["counter"] for sample in samples]
        self.midpoints = [(sample["begin_raw_ns"] + sample["end_raw_ns"]) // 2 for sample in samples]

    def counter_segment(self, counter: int) -> int:
        return min(max(bisect_right(self.counters, counter) - 1, 0), len(self.counters) - 2)

    def raw_timestamp(self, counter: int) -> int:
        index = self.counter_segment(counter)
        begin, end = self.counters[index:index + 2]
        start, finish = self.midpoints[index:index + 2]
        return start + (counter - begin) * (finish - start) // (end - begin)

    def counter_at(self, timestamp: int) -> tuple[int, int]:
        index = min(max(bisect_right(self.midpoints, timestamp) - 1, 0), len(self.midpoints) - 2)
        start, finish = self.midpoints[index:index + 2]
        begin, end = self.counters[index:index + 2]
        counts, duration = end - begin, finish - start

        # Invert the integer floor exactly so a recorded endpoint identifies one physical tick.
        first = -((start - timestamp) * counts // duration)
        last = -((start - timestamp - 1) * counts // duration) - 1
        if first != last or not 0 <= first <= counts:
            raise ValueError("device timestamp does not identify one counter inside its sampled clock segment")

        return index, begin + first

    def bounds(self, timestamp: int) -> tuple[int, int]:
        index, counter = self.counter_at(timestamp)
        first, last = self.samples[index:index + 2]
        offset, counts = counter - first["counter"], last["counter"] - first["counter"]
        start, finish = first["begin_raw_ns"], last["begin_raw_ns"]
        lower = start + offset * (finish - start) // counts
        start, finish = first["end_raw_ns"], last["end_raw_ns"]
        upper = start - (offset * (start - finish) // counts)
        return lower, upper

    def elapsed_bounds(self, start: int, finish: int) -> tuple[int, int]:
        weights: dict[int, Fraction] = {}
        for time, sign in ((start, -1), (finish, 1)):
            index, counter = self.counter_at(time)
            first, last = self.counters[index:index + 2]
            part = Fraction(counter - first, last - first)

            for knot, weight in ((index, 1 - part), (index + 1, part)):
                weights[knot] = weights.get(knot, 0) + sign * weight

        # The two endpoints share clock knots. Their common offset cancels in a local duration.
        lower = upper = 0
        for knot, weight in weights.items():
            sample = self.samples[knot]
            a, b = weight * sample["begin_raw_ns"], weight * sample["end_raw_ns"]
            lower += min(a, b)
            upper += max(a, b)

        return floor(lower), ceil(upper)


def merged(ranges: Iterable[NanosecondRange]) -> list[NanosecondRange]:
    result = []
    for begin, end in sorted(ranges):
        if begin >= end:
            continue
        if result and begin <= result[-1][1]:
            result[-1] = result[-1][0], max(end, result[-1][1])
        else:
            result.append((begin, end))
    return result


class OccupiedIntervals:
    def __init__(self, intervals: Iterable[NanosecondRange]) -> None:
        self.starts, self.ends, self.elapsed = [], [], [0]
        for begin, end in intervals:
            self.starts.append(begin)
            self.ends.append(end)
            self.elapsed.append(self.elapsed[-1] + end - begin)

    def before(self, timestamp: int) -> int:
        index = bisect_right(self.starts, timestamp) - 1
        if index < 0:
            return 0
        return self.elapsed[index] + min(timestamp, self.ends[index]) - self.starts[index]


class ThreadService:
    def __init__(
        self, rows: Iterable[ThreadActivity], dequeues: Iterable[ThreadRange],
        excluded: Iterable[ThreadRange], unavailable: Iterable[ThreadRange] = (),
    ) -> None:
        self.activity = {}
        self.excluded = self.by_thread(excluded)
        self.unavailable = self.by_thread(unavailable)
        self.dequeues = self.by_thread(dequeues)
        self.occupancy = {}
        self.loss = []

        for row in rows:
            thread = row["thread"]
            switches = row["switches"]
            if row["lost"] or any(left[0] > right[0] or left[1] == right[1] for left, right in pairwise(switches)):
                self.loss.append(thread)
                continue

            begin, end = row["window_ns"]
            running = not switches or not switches[0][1]
            cursor = begin
            intervals = []

            for stamp, next_state in switches:
                if stamp > end:
                    break
                if stamp >= begin:
                    if running:
                        intervals.append((cursor, stamp))
                    cursor = stamp

                running = next_state

            if running and cursor < end:
                intervals.append((cursor, end))
            self.activity[thread] = (begin, end, intervals)

    @staticmethod
    def by_thread(intervals: Iterable[ThreadRange]) -> dict[int, list[NanosecondRange]]:
        ranges = defaultdict(list)
        for thread, begin, end in intervals:
            ranges[thread].append((begin, end))
        return {thread: merged(values) for thread, values in ranges.items()}

    @staticmethod
    def intersect(first: Iterable[NanosecondRange], second: Iterable[NanosecondRange]) -> Iterator[NanosecondRange]:
        left, right = iter(first), iter(second)
        a, b = next(left, None), next(right, None)
        while a is not None and b is not None:
            begin, end = max(a[0], b[0]), min(a[1], b[1])
            if begin < end:
                yield begin, end
            if a[1] <= b[1]:
                a = next(left, None)
            else:
                b = next(right, None)

    @staticmethod
    def within(intervals: Sequence[NanosecondRange], begin: int, end: int) -> Sequence[NanosecondRange]:
        first = bisect_right(intervals, begin, key=lambda interval: interval[1])
        last = bisect_right(intervals, end - 1, lo=first, key=lambda interval: interval[0])
        return intervals[first:last]

    def duration(self, thread: int, begin: int, end: int, submission: bool) -> int | None:
        observation = self.activity.get(thread)
        if observation is None or not observation[0] <= begin < end <= observation[1]:
            return None
        if (unavailable := self.unavailable.get(thread)) and self.within(unavailable, begin, end):
            return None

        running, excluded = self.occupied(thread, submission)
        return running.before(end) - running.before(begin) - (excluded.before(end) - excluded.before(begin))

    def occupied(self, thread: int, submission: bool) -> tuple[OccupiedIntervals, OccupiedIntervals]:
        key = thread, submission
        if (intervals := self.occupancy.get(key)) is None:
            running = self.activity[thread][2]
            if submission:
                running = list(self.intersect(running, self.dequeues.get(thread, ())))

            # Clip occupancy once per lane. Every measured interval is a difference of two prefixes.
            excluded = self.intersect(running, self.excluded.get(thread, ()))
            intervals = OccupiedIntervals(running), OccupiedIntervals(excluded)
            self.occupancy[key] = intervals

        return intervals
