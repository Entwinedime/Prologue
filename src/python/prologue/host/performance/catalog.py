"""Load the canonical performance vocabulary and evaluate its model forms."""

import json
import sys
from bisect import bisect_left
from dataclasses import dataclass
from enum import StrEnum
from math import isfinite
from pathlib import Path
from typing import TypeAlias, assert_never


class ShareTier(StrEnum):
    HARDWARE_GLOBAL = "hardware_global"
    TOPOLOGY_LINK = "topology_link"
    CONFIG_PRIVATE = "config_private"


class ModelForm(StrEnum):
    CONSTANT = "constant"
    AFFINE = "affine"
    PIECEWISE_AFFINE = "piecewise_affine"
    BOUNDED_CURVE = "bounded_curve"


PartitionValue: TypeAlias = str | int | float | bool
Partition: TypeAlias = tuple[PartitionValue, ...]
Axes: TypeAlias = dict[str, float]
Wire: TypeAlias = dict


@dataclass(frozen=True, slots=True)
class ByteRule:
    source: str
    divisor: str
    operation: str = ""
    traffic_factor: int = 1


@dataclass(frozen=True, slots=True)
class Primitive:
    name: str
    tier: ShareTier
    form: ModelForm
    axes: tuple[str, ...]
    partition_keys: tuple[str, ...]
    regime_axis: str | None
    byte_rule: ByteRule | None
    phase_axes: dict[str, tuple[str, ...]]
    diagnostic_axes: tuple[str, ...]
    dynamic_axes: bool

    def partition(self, source: Wire) -> Partition:
        if source.keys() != set(self.partition_keys):
            raise ValueError(f"invalid partition keys for {self.name}: {list(source)}")
        values = tuple(source[key] for key in self.partition_keys)
        if any(
            type(value) not in (str, bool, int, float) or (isinstance(value, float) and not isfinite(value))
            for value in values
        ):
            raise ValueError(f"invalid partition value for {self.name}")
        return values

    def candidates(self, partition: Partition) -> tuple[str, ...]:
        if self.phase_axes:
            phase = partition[self.partition_keys.index("phase")]
            return self.phase_axes[str(phase)]
        return self.axes


@dataclass(frozen=True, slots=True)
class PerformanceCatalog:
    version: int
    primitives: dict[str, Primitive]
    dtype_bytes: dict[str, int]

    def payload(self, primitive: str, rank_bytes: int, group_size: int = 1) -> tuple[str, float]:
        spec = self.primitives[primitive]
        rule = spec.byte_rule
        (axis,) = spec.axes
        return axis, rank_bytes / group_size if rule and rule.divisor == "group_size" else float(rank_bytes)


def load_catalog(path: Path | None = None) -> PerformanceCatalog:
    if path is None:
        module = Path(__file__).resolve()
        asset = Path("share/prologue/performance_catalog.json")
        candidates = (
            module.parents[4] / "shared" / asset.name,
            *(root / asset for root in module.parents),
            Path(sys.prefix) / asset,
        )
        path = next((candidate for candidate in candidates if candidate.is_file()), None)
        if path is None:
            raise FileNotFoundError(asset)
    with path.open(encoding="utf-8") as source:
        document = json.load(source)
    if (
        document["schema_version"] != 2
        or set(document["tiers"]) != set(ShareTier)
        or set(document["forms"]) != set(ModelForm)
    ):
        raise ValueError("invalid performance catalog version or model vocabulary")
    primitives = {}
    for name, row in document["primitives"].items():
        if set(
            (*row["axes"], *row.get("diagnostic_axes", ()), *([row["regime_axis"]] if "regime_axis" in row else ()))
        ) - set(document["axes"]):
            raise ValueError(f"unknown catalog axis for {name}")
        primitives[name] = Primitive(
            name,
            ShareTier(row["tier"]),
            ModelForm(row["form"]),
            tuple(row["axes"]),
            tuple(row["partition_keys"]),
            row.get("regime_axis"),
            ByteRule(**row["bytes"]) if "bytes" in row else None,
            {phase: tuple(axes) for phase, axes in row.get("phase_axes", {}).items()},
            tuple(row.get("diagnostic_axes", ())),
            row.get("dynamic_axes", False),
        )
    return PerformanceCatalog(document["schema_version"], primitives, document["dtype_bytes"])


@dataclass(frozen=True, slots=True)
class SupportRange:
    lo: float
    hi: float

    def document(self) -> list[float]:
        return [self.lo, self.hi]


@dataclass(frozen=True, slots=True)
class ConstantModel:
    startup_ns: float
    observed_support: tuple[tuple[str, SupportRange], ...]


@dataclass(frozen=True, slots=True)
class AffineTerm:
    axis: str
    rate: float
    support: SupportRange


@dataclass(frozen=True, slots=True)
class AffineModel:
    startup_ns: float
    terms: tuple[AffineTerm, ...]


SegmentBody: TypeAlias = ConstantModel | AffineModel


@dataclass(frozen=True, slots=True)
class Segment:
    max_value: float | None
    regime_support: SupportRange
    body: SegmentBody


@dataclass(frozen=True, slots=True)
class PiecewiseAffineModel:
    regime_axis: str
    segments: tuple[Segment, ...]


@dataclass(frozen=True, slots=True)
class BoundedCurveModel:
    axis: str
    knots: tuple[tuple[float, int], ...]


ServiceModel: TypeAlias = SegmentBody | PiecewiseAffineModel | BoundedCurveModel


def model_document(model: ServiceModel) -> Wire:
    match model:
        case ConstantModel(startup, support):
            coverage = (
                {"observed_support": {axis: bounds.document() for axis, bounds in support}}
                if support
                else {"axis_free": True}
            )
            return {"form": ModelForm.CONSTANT, "startup_ns": startup, **coverage}
        case AffineModel(startup, terms):
            return {
                "form": ModelForm.AFFINE,
                "startup_ns": startup,
                "terms": [{"axis": term.axis, "rate": term.rate, "support": term.support.document()} for term in terms],
            }
        case PiecewiseAffineModel(axis, segments):
            return {
                "form": ModelForm.PIECEWISE_AFFINE,
                "regime_axis": axis,
                "segments": [
                    {
                        "max_value": segment.max_value,
                        "regime_support": segment.regime_support.document(),
                        "body": model_document(segment.body),
                    }
                    for segment in segments
                ],
            }
        case BoundedCurveModel(axis, knots):
            return {"form": ModelForm.BOUNDED_CURVE, "axis": axis, "knots": knots}
        case _:
            assert_never(model)


def service_ns(value: float) -> int | None:
    if not isfinite(value) or not 0 <= value < 2**63:
        return None
    return round(value)


@dataclass(frozen=True, slots=True)
class ExtrapolationPolicy:
    controlled: bool = False
    max_ratio: float | None = None


@dataclass(frozen=True, slots=True)
class AxisExtrapolation:
    axis: str
    support: SupportRange
    value: float
    ratio: float


@dataclass(frozen=True, slots=True)
class ModelEvaluation:
    ns: int
    axes: tuple[AxisExtrapolation, ...]
    constant_assumption: bool
    transition_band: bool


def evaluate_model(
    model: ServiceModel, axes: Axes, policy: ExtrapolationPolicy | None = None
) -> ModelEvaluation | None:
    if policy is None:
        policy = ExtrapolationPolicy()
    exceeded: dict[tuple[str, SupportRange], AxisExtrapolation] = {}

    def supported(axis: str, span: SupportRange, *, bounded: bool = False) -> bool:
        value = axes.get(axis)
        if value is None or not isfinite(value) or value < 0:
            return False
        if span.lo <= value <= span.hi:
            return True
        if bounded or not policy.controlled:
            return False
        anchor = value if value < span.lo else span.hi
        if not anchor:
            return False
        ratio = (span.lo if value < span.lo else value) / anchor
        if not isfinite(ratio) or (policy.max_ratio is not None and ratio > policy.max_ratio):
            return False
        exceeded[axis, span] = AxisExtrapolation(axis, span, value, ratio)
        return True

    transition = False
    if isinstance(model, PiecewiseAffineModel):
        axis = model.regime_axis
        if axis not in axes:
            return None
        coordinate = axes[axis]
        index, segment = next(
            (i, row) for i, row in enumerate(model.segments) if row.max_value is None or coordinate <= row.max_value
        )
        span = segment.regime_support
        transition = (
            coordinate < span.lo and index > 0 and coordinate > model.segments[index - 1].regime_support.hi
        ) or (
            coordinate > span.hi
            and index + 1 < len(model.segments)
            and coordinate < model.segments[index + 1].regime_support.lo
        )
        if not supported(axis, span):
            return None
        model = segment.body

    match model:
        case ConstantModel(value, support):
            if not all(supported(axis, span) for axis, span in support):
                return None
        case AffineModel(value, terms):
            for term in terms:
                if not supported(term.axis, term.support):
                    return None
                value += axes[term.axis] * term.rate
        case BoundedCurveModel(axis, knots):
            if not supported(axis, SupportRange(knots[0][0], knots[-1][0]), bounded=True):
                return None
            x = axes[axis]
            right = bisect_left(knots, x, key=lambda knot: knot[0])
            x2, y2 = knots[right]
            if x2 == x:
                return ModelEvaluation(y2, (), False, False)
            x1, y1 = knots[right - 1]
            value = y1 + (y2 - y1) * (x - x1) / (x2 - x1)
        case _:
            assert_never(model)
    ns = service_ns(value)
    return (
        None
        if ns is None
        else ModelEvaluation(
            ns, tuple(exceeded.values()), isinstance(model, ConstantModel) and bool(exceeded), transition
        )
    )
