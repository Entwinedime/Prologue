"""Host inputs for a single prediction and a configuration/workload exploration."""

from dataclasses import dataclass
from math import isfinite
from pathlib import Path


def valid_ns(value: object) -> bool:
    match value:
        case bool():
            return False
        case int():
            return 0 <= value < 2**63
        case _:
            return False


@dataclass(frozen=True, slots=True, kw_only=True)
class PredictionOptions:
    output: Path
    binary: Path
    control_image: str
    modeling_image: str
    timeout: float
    execution_trace: bool = False
    execution_inputs: Path | None = None
    extrapolation: str | None = None
    max_extrapolation_ratio: float | None = None
    topology_context: Path | None = None
    collect_gaps: bool = False
    gap_fallback_ns: int | None = None

    def __post_init__(self) -> None:
        if not isfinite(self.timeout) or self.timeout <= 0:
            raise ValueError("prediction timeout must be positive")
        if self.collect_gaps and (self.execution_trace or self.execution_inputs is not None):
            raise ValueError("--collect-gaps is incompatible with execution traces or inputs")
        if self.gap_fallback_ns is not None and (not self.collect_gaps or not valid_ns(self.gap_fallback_ns)):
            raise ValueError("--gap-fallback-ns requires --collect-gaps and nonnegative signed 64-bit nanoseconds")


@dataclass(frozen=True, slots=True, kw_only=True)
class ExplorationOptions:
    input: Path
    output: Path | None
    libraries: Path
    binary: Path
    control_image: str
    modeling_image: str
    timeout: float
    details: bool
    prediction_workers: int
    storage_bytes: int | None
    deployment: Path | None
    extrapolation: str | None = None
    max_extrapolation_ratio: float | None = None
    topology_context: Path | None = None
    collect_gaps: bool = False
    gap_fallback_ns: int | None = None
