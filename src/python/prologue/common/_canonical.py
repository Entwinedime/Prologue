"""Canonical JSON bytes shared by hashing and immutable wire serialization."""

import math
from collections.abc import Mapping
from json.encoder import encode_basestring
from types import MappingProxyType
from typing import Any

MAX_JSON_BYTES = 64 * 1024 * 1024
MAX_JSON_DEPTH = 128
MAX_JSON_NODES = 1_000_000
I64_LIMIT = 1 << 63


def _canonical_real(value: float) -> str:
    if value.is_integer() and -I64_LIMIT <= value < I64_LIMIT:
        return str(int(value))
    sign = "-" if value < 0 else ""
    mantissa, _, exponent = repr(abs(value)).partition("e")
    whole, _, fraction = mantissa.partition(".")
    digits = (whole + fraction).lstrip("0")
    point = len(digits) - len(fraction) + int(exponent or "0")
    digits = digits.rstrip("0")
    scientific_exponent = point - 1
    if -4 <= scientific_exponent < 16:
        if point <= 0:
            return sign + "0." + "0" * -point + digits
        if point >= len(digits):
            return sign + digits + "0" * (point - len(digits))
        return sign + digits[:point] + "." + digits[point:]
    coefficient = digits[0] + ("." + digits[1:] if len(digits) > 1 else "")
    return f"{sign}{coefficient}e{scientific_exponent}"


def canonical_utf8(value: Any) -> bytes:
    remaining = MAX_JSON_NODES

    def string(item: str) -> str:
        if "\0" in item:
            raise ValueError("NUL in JSON string")
        return encode_basestring(item)

    def encode(item: Any, depth: int) -> str:
        nonlocal remaining
        remaining -= 1
        if depth > MAX_JSON_DEPTH or remaining < 0:
            raise ValueError("JSON exceeds depth or node budget")
        kind = type(item)
        if kind is str:
            return string(item)
        if kind is int:
            if not -I64_LIMIT <= item < I64_LIMIT:
                raise ValueError("JSON integer is outside int64")
            return str(item)
        if kind is dict or kind is MappingProxyType:
            return record(item, depth)
        if kind is list or kind is tuple:
            return "[" + ",".join(encode(child, depth + 1) for child in item) + "]"
        if item is None:
            return "null"
        if kind is bool:
            return "true" if item else "false"
        if isinstance(item, float):
            if not math.isfinite(item):
                raise ValueError("nonfinite JSON number")
            return _canonical_real(item)
        if isinstance(item, str):
            return string(item)
        if issubclass(kind, int):
            return encode_int(item)
        if isinstance(item, dict):
            return record(item, depth)
        if isinstance(item, (list, tuple)):
            return "[" + ",".join(encode(child, depth + 1) for child in item) + "]"
        raise TypeError(f"unsupported JSON type {kind.__name__}")

    def encode_int(item: int) -> str:
        if not -I64_LIMIT <= item < I64_LIMIT:
            raise ValueError("JSON integer is outside int64")
        return int.__repr__(item)

    def record(item: Mapping[str, Any], depth: int) -> str:
        nonlocal remaining
        if any(not isinstance(key, str) for key in item):
            raise ValueError("JSON object key must be a string")
        remaining -= len(item)
        if remaining < 0 or (depth == MAX_JSON_DEPTH and item):
            raise ValueError("JSON exceeds depth or node budget")
        return "{" + ",".join(string(key) + ":" + encode(item[key], depth + 1) for key in sorted(item)) + "}"

    encoded = encode(value, 0).encode("utf-8", "strict")
    if len(encoded) > MAX_JSON_BYTES:
        raise ValueError("canonical JSON exceeds byte budget")
    return encoded
