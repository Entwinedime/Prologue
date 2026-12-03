"""Load the canonical performance vocabulary and serialize its model forms."""

from dataclasses import dataclass
from enum import StrEnum
from functools import cache
from math import isfinite
from typing import TypeAlias, assert_never

from prologue.common.catalog import load_catalog_document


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
class Primitive:
    name: str
    tier: ShareTier
    form: ModelForm
    axes: tuple[str, ...]
    partition_keys: tuple[str, ...]
    regime_axis: str | None
    phase_axes: dict[str, tuple[str, ...]]
    diagnostic_axes: tuple[str, ...]
    dynamic_axes: bool

    def partition(self, source: Wire) -> Partition:
        if source.keys() != set(self.partition_keys):
            raise ValueError(f"invalid partition keys for {self.name}: {list(source)}")
        values = tuple(source[key] for key in self.partition_keys)
        for value in values:
            match value:
                case float() if isfinite(value):
                    continue
                case str() | bool() | int():
                    continue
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


@cache
def load_catalog() -> PerformanceCatalog:
    document = load_catalog_document()
    primitives = {}

    for name, row in document["primitives"].items():
        primitives[name] = Primitive(
            name,
            ShareTier(row["tier"]),
            ModelForm(row["form"]),
            tuple(row["axes"]),
            tuple(row["partition_keys"]),
            row.get("regime_axis"),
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
