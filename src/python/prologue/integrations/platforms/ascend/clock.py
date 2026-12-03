"""Relate native counter coordinates to independently sampled host RAW time."""

from bisect import bisect_right
from collections.abc import Iterable, Sequence
from dataclasses import dataclass
from decimal import Decimal
from fractions import Fraction
from itertools import pairwise
from math import ceil

from prologue.common.observation import DeviceCalibration


@dataclass(frozen=True, slots=True)
class HostClockSample:
    counter: int
    begin_raw_ns: int
    end_raw_ns: int

    @property
    def midpoint(self) -> Fraction:
        return Fraction(self.begin_raw_ns + self.end_raw_ns, 2)


class HostClockCalibration:
    """Interpolate measured brackets. Between knots the model assumes locally affine drift."""

    def __init__(self, samples: Sequence[HostClockSample]) -> None:
        if len(samples) < 2 or any(s.begin_raw_ns > s.end_raw_ns for s in samples) or any(
            a.counter >= b.counter or a.end_raw_ns >= b.begin_raw_ns for a, b in pairwise(samples)
        ):
            raise ValueError("host clock requires advancing, separated counter brackets")
        self.samples = tuple(samples)
        self.counters = tuple(sample.counter for sample in samples)
        first, second = self.counters[:2]
        penultimate, last = self.counters[-2:]
        self.counter_range = (first - (second - first), last + (last - penultimate))

    @staticmethod
    def weight(counter: int, left: HostClockSample, right: HostClockSample) -> Fraction:
        return Fraction(counter - left.counter, right.counter - left.counter)

    def weighted_bounds(self, counter: int) -> tuple[int, int, int]:
        if not self.counter_range[0] <= counter <= self.counter_range[1]:
            raise ValueError(f"host counter {counter} exceeds the calibrated extrapolation range")
        index = min(max(bisect_right(self.counters, counter) - 1, 0), len(self.samples) - 2)
        left, right = self.samples[index], self.samples[index + 1]
        a, b = right.counter - counter, counter - left.counter

        # Keep a shared denominator. In exterior segments a negative weight reverses that anchor's bracket.
        a1, a2 = a * left.begin_raw_ns, a * left.end_raw_ns
        b1, b2 = b * right.begin_raw_ns, b * right.end_raw_ns
        return min(a1, a2) + min(b1, b2), max(a1, a2) + max(b1, b2), right.counter - left.counter

    def bracket(self, counter: int) -> tuple[Fraction, Fraction]:
        lower, upper, ticks = self.weighted_bounds(counter)
        return Fraction(lower, ticks), Fraction(upper, ticks)

    def bounds(self, counter: int) -> tuple[int, int]:
        lower, upper, ticks = self.weighted_bounds(counter)
        return lower // ticks, -(-upper // ticks)

    def timestamp(self, counter: int) -> int:
        lower, upper, ticks = self.weighted_bounds(counter)
        quotient, remainder = divmod(lower + upper, 2 * ticks)
        return quotient + int(remainder > ticks or (remainder == ticks and quotient % 2 == 1))

    def recorder_intervals(self, marks: Iterable[tuple[int, int, int]]) -> list[tuple[int, int, int]]:
        intervals = []
        for thread, counter, end in marks:
            # Exclude only time known to belong to the recorder.
            _, begin = self.bounds(counter)
            if begin < end:
                intervals.append((thread, begin, end))
        return intervals

    def diagnostics(self) -> dict:
        slopes = [
            (right.midpoint - left.midpoint) / (right.counter - left.counter)
            for left, right in pairwise(self.samples)
        ]
        residuals = []
        for left, center, right in zip(self.samples[:-2], self.samples[1:-1], self.samples[2:], strict=True):
            weight = self.weight(center.counter, left, right)
            residuals.append(abs(center.midpoint - ((1 - weight) * left.midpoint + weight * right.midpoint)))
        return {
            "segments": len(slopes),
            "slopes_ns_per_tick": [float(slope) for slope in slopes],
            "max_checkpoint_residual_ns": ceil(max(residuals, default=0)),
            "counter_range": self.counter_range,
        }


@dataclass(frozen=True, slots=True)
class HostCounter:
    """Invert the SDK startup-clock transform onto the original structural counter grid."""

    frequency: Decimal
    anchor: int
    framework_raw: int
    cann_raw: int
    offset: Decimal

    def timestamp(self, counter: int) -> int:
        return self.framework_raw + round(Decimal(counter - self.anchor) * 1_000_000_000 / self.frequency)

    def interval(self, record: dict) -> tuple[int, int]:
        anchor = self.framework_raw if record.get("cat") in {"cpu_op", "enqueue", "dequeue"} else self.cann_raw
        begin = Decimal(record["ts"]) * 1000
        end = begin + Decimal(record["dur"]) * 1000
        scale = self.frequency.scaleb(-9)
        return (
            self.anchor + round((begin - self.offset - anchor) * scale),
            self.anchor + round((end - self.offset - anchor) * scale),
        )


class AscendClock(DeviceCalibration):
    def __init__(self, samples: list[dict], physical: int, offset_ns: Decimal,
                 frequency: Decimal, host_anchor: int, counter_anchor: int) -> None:
        super().__init__(samples)
        if self.device_id != physical:
            raise ValueError("device clock calibration has a different device from the SDK profile")
        self.begin_ns, self.end_ns = self.midpoints[0], self.midpoints[-1]
        self.offset_ns = offset_ns
        self.frequency = frequency
        self.host_anchor = host_anchor
        self.counter_anchor = counter_anchor

    def timestamp(self, sdk_ns: int) -> int:
        raw = sdk_ns - self.offset_ns
        counter = self.counter_anchor + round((raw - self.host_anchor) * self.frequency / 1_000_000_000)
        return self.raw_timestamp(counter)

    def interval(self, task: tuple[int, int]) -> tuple[int, int]:
        return self.timestamp(task[0]), self.timestamp(task[1])
