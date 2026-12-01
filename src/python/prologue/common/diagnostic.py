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


class ContractError(ValueError):
    def __init__(self, code: ErrorCode, detail: str, pointer: str = "") -> None:
        super().__init__(detail)
        self.code = code
        self.pointer = pointer
