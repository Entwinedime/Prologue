"""Error codes shared by native diagnostics and Python contract readers."""

from enum import Enum


class ErrorCode(str, Enum):  # noqa: UP042 - preserve the public qualified string form.
    INVALID_JSON = "invalid_json"
    LIMIT = "limit"
    INVALID_VALUE = "invalid_value"
    INVALID_REFERENCE = "invalid_reference"
    OVERFLOW = "overflow"
    CONFLICT = "conflict"
    IO = "io"
    INTERNAL = "internal"
    UNSUPPORTED_ABI = "unsupported_abi"
    UNSUPPORTED_VERSION = "unsupported_version"
    AMBIGUOUS_TEMPLATE = "ambiguous_template"
    UNAUTHORIZED_REBINDING = "unauthorized_rebinding"
    CYCLE = "cycle"
    UNPROVEN_TEMPLATE = "unproven_template"
    INTEGER_OVERFLOW = "integer_overflow"
    FRAME_TOO_LARGE = "frame_too_large"
    ALLOWANCE_EXHAUSTED = "allowance_exhausted"
    UNAUTHORIZED_PEER = "unauthorized_peer"
    STALE_GENERATION = "stale_generation"
    TIMELINE_STALLED = "timeline_stalled"
    CONTROL_RESET_FAILED = "control_reset_failed"
    CONTROL_TEARDOWN_FAILED = "control_teardown_failed"
    CONTROL_TIMEOUT = "control_timeout"
    UNMODELED = "unmodeled"
    OUTSIDE_SAMPLE_RANGES = "outside_sample_ranges"
    CANCELLED = "cancelled"
    TEMPLATE_GAP = "template_gap"


class ContractError(ValueError):
    def __init__(self, code: ErrorCode, detail: str, pointer: str = "") -> None:
        super().__init__(detail)
        self.code = code
        self.pointer = pointer

    def document(self) -> dict[str, str]:
        return {"code": self.code.value, "pointer": self.pointer, "detail": str(self)}
