"""Compile immutable wire schemas once and report errors at their source."""

import math
from collections.abc import Callable, Mapping
from dataclasses import MISSING, dataclass, fields, is_dataclass
from enum import Enum, StrEnum
from functools import cache
from re import Pattern, compile
from types import MappingProxyType, UnionType
from typing import Annotated, Any, Literal, Never, TypeAlias, TypeVar, Union, get_args, get_origin, get_type_hints

from prologue.common._canonical import MAX_JSON_DEPTH, MAX_JSON_NODES, canonical_utf8
from prologue.common.diagnostic import ContractError, ErrorCode

T = TypeVar("T")
K = TypeVar("K")
_INT64_MIN = -(1 << 63)
_INT64_MAX = (1 << 63) - 1
_NONE = type(None)
class _JsonPlan:
    pass


JsonValue: TypeAlias = Annotated[
    None | bool | int | float | str | tuple["JsonValue", ...] | Mapping[str, "JsonValue"], _JsonPlan,
]


@dataclass(frozen=True, slots=True)
class BoundedInt:
    lo: int = _INT64_MIN
    hi: int = _INT64_MAX

    def __call__(self, value: int) -> bool:
        return self.lo <= value <= self.hi


@dataclass(frozen=True, slots=True)
class RegexFullMatch:
    pattern: Pattern[str]

    @classmethod
    def of(cls, expression: str) -> "RegexFullMatch":
        return cls(compile(expression))

    def __call__(self, value: str) -> bool:
        return self.pattern.fullmatch(value) is not None


@dataclass(frozen=True, slots=True)
class Discriminator:
    key: str = "kind"


NonNegInt = Annotated[int, BoundedInt(0)]
PosInt = Annotated[int, BoundedInt(1)]
NonEmptyStr = Annotated[str, bool]
Sha256Hex = Annotated[str, RegexFullMatch.of(r"[0-9a-f]{64}")]


def child_pointer(pointer: str, token: str | int) -> str:
    return pointer + "/" + str(token).replace("~", "~0").replace("/", "~1")


class _Path:
    __slots__ = ("allow_extra", "base", "tokens")

    def __init__(self, base: str, allow_extra: bool = False) -> None:
        self.base = base
        self.allow_extra = allow_extra
        self.tokens: list[str | int] = []

    def fail(self, detail: str, code: ErrorCode = ErrorCode.INVALID_VALUE) -> Never:
        at = self.base
        for token in self.tokens:
            at = child_pointer(at, token)
        raise ContractError(code, detail, at)

    def visit(self, token: str | int, plan: Callable[[Any, "_Path"], T], raw: object) -> T:
        self.tokens.append(token)
        value = plan(raw, self)
        self.tokens.pop()
        return value

    def reject(self, token: str | int, detail: str, code: ErrorCode = ErrorCode.INVALID_VALUE) -> Never:
        self.tokens.append(token)
        self.fail(detail, code)


def _object(raw: Any, path: _Path) -> Mapping[str, Any]:
    if type(raw) not in (dict, MappingProxyType) or any(type(key) is not str for key in raw):
        path.fail("expected a JSON object")
    return raw


def _checked_integer(raw: object, path: _Path) -> None:
    if type(raw) is int and not _INT64_MIN <= raw <= _INT64_MAX:
        path.fail("integer exceeds signed int64", ErrorCode.OVERFLOW)


def _json_string(value: str, path: _Path) -> str:
    if "\0" in value:
        path.fail("NUL in JSON string")
    if not value.isascii():
        try:
            value.encode("utf-8", "strict")
        except UnicodeError:
            path.fail("invalid UTF-8 string")
    return value


def _json_value(raw: Any, path: _Path) -> JsonValue:
    kind = type(raw)
    if kind is str:
        return _json_string(raw, path)
    if kind is _NONE or kind is bool:
        return raw
    if kind is int:
        _checked_integer(raw, path)
        return raw
    if kind is float and math.isfinite(raw):
        return raw
    remaining = MAX_JSON_NODES
    start = len(path.tokens)

    def visit(value: Any, at: _Path) -> JsonValue:
        nonlocal remaining
        depth = len(at.tokens) - start
        remaining -= 1
        if depth > MAX_JSON_DEPTH or remaining < 0:
            at.fail("JSON exceeds depth or node budget", ErrorCode.LIMIT)
        kind = type(value)
        if kind is _NONE or kind is bool:
            return value
        if kind is int:
            _checked_integer(value, at)
            return value
        if kind is float and math.isfinite(value):
            return value
        if kind is str:
            return _json_string(value, at)
        if kind in (list, tuple):
            return tuple(at.visit(index, visit, item) for index, item in enumerate(value))
        if kind in (dict, MappingProxyType):
            result = {}
            for key, item in _object(value, at).items():
                remaining -= 1  # JSON keys also count toward the node and depth limits.
                if depth >= MAX_JSON_DEPTH or remaining < 0:
                    at.reject(key, "JSON exceeds depth or node budget", ErrorCode.LIMIT)
                at.visit(key, _json_string, key)
                result[key] = at.visit(key, visit, item)
            return MappingProxyType(result)
        at.fail("expected a JSON value")

    return visit(raw, path)


@dataclass(frozen=True, slots=True, init=False)
class OpaqueJson:
    """Own a validated JSON subtree whose fields the receiving module never interprets."""

    value: JsonValue

    def __init__(self, raw: object, *, _path: _Path | None = None) -> None:
        object.__setattr__(self, "value", _json_value(raw, _Path("") if _path is None else _path))


@cache
def _record_fields(model: type) -> tuple:
    if not isinstance(model, type) or not is_dataclass(model) or not model.__dataclass_params__.frozen:
        raise TypeError(f"{model!r} must be a frozen dataclass")
    wire_fields = tuple(field for field in fields(model) if field.init)
    if any(not field.kw_only for field in wire_fields):
        raise TypeError(f"{model.__qualname__} must use keyword-only fields")
    for base in model.__mro__[:-1]:
        slots = vars(base).get("__slots__")
        slot_names = (slots,) if isinstance(slots, str) else slots
        if slot_names is None or "__dict__" in vars(base) or "__dict__" in slot_names:
            raise TypeError(f"{model.__qualname__} must have slots throughout its MRO and no instance dictionary")
    return wire_fields


@cache
def _record_shape(model: type) -> tuple[frozenset[str], tuple[str, ...]]:
    fields = _record_fields(model)
    return (frozenset(field.name for field in fields),
            tuple(field.name for field in fields if field.default is MISSING and field.default_factory is MISSING))


def _shape(raw: object, path: _Path, allowed: frozenset[str], required: tuple[str, ...]) -> Mapping[str, Any]:
    obj = _object(raw, path)
    if not (path.allow_extra and not path.tokens) and (unknown := obj.keys() - allowed):
        path.reject(min(unknown), "unknown field")
    for name in required:
        if name not in obj:
            path.reject(name, "missing required field")
    return obj


def check_record(model: type | tuple[str, ...], raw: object, pointer: str = "") -> Mapping[str, Any]:
    """Check record shape before a boundary that interleaves decoding and reference checks."""
    allowed, required = (frozenset(model), model) if isinstance(model, tuple) else _record_shape(model)
    return _shape(raw, _Path(pointer), allowed, required)


_Plan = Callable[[Any, _Path], Any]


def _tagged_plan(schema: Any, key: str) -> _Plan:
    if get_origin(schema) not in (Union, UnionType):
        raise TypeError("a discriminator requires a union")
    dispatch = {}
    for arm in get_args(schema):
        tag = get_type_hints(arm, include_extras=True).get(key)
        labels = get_args(tag)
        if get_origin(tag) is not Literal or len(labels) != 1 or type(labels[0]) is not str:
            raise TypeError(f"{arm!r}.{key} must be a single string Literal")
        label, = labels
        if label in dispatch:
            raise TypeError(f"duplicate discriminator label {label!r}")
        dispatch[label] = _compile_plan(arm)

    def decode(raw: object, path: _Path) -> Any:
        obj = _object(raw, path)
        if key not in obj:
            path.reject(key, "missing discriminator")
        tag = obj[key]
        if type(tag) is not str or tag not in dispatch:
            path.reject(key, "unknown discriminator")
        return dispatch[tag](obj, path)

    return decode


@cache
def _compile_plan(schema: Any) -> _Plan:
    if schema is OpaqueJson:
        return lambda raw, path: OpaqueJson(raw, _path=path)
    origin, args = get_origin(schema), get_args(schema)

    if origin is Annotated:
        base, *rules = args
        json_value = _JsonPlan in rules
        if json_value:
            rules.remove(_JsonPlan)
            if not rules:
                return _json_value
        if len(rules) == 1 and isinstance(rules[0], Discriminator):
            return _tagged_plan(base, rules[0].key)
        if not all(callable(rule) for rule in rules):
            raise TypeError(f"unsupported schema constraint: {schema!r}")
        inner = _json_value if json_value else _compile_plan(base)

        def decode(raw: object, path: _Path) -> Any:
            value = inner(raw, path)
            for rule in rules:
                if not rule(value):
                    path.fail("constraint check failed")
            return value

        return decode

    if origin in (Union, UnionType):
        if len(args) != 2 or _NONE not in args:
            raise TypeError(f"union requires a Discriminator: {schema!r}")
        inner = _compile_plan(next(arm for arm in args if arm is not _NONE))
        return lambda raw, path: None if raw is None else inner(raw, path)

    if origin is Literal:
        def decode(raw: object, path: _Path) -> Any:
            _checked_integer(raw, path)
            if any(type(raw) is type(choice) and raw == choice for choice in args):
                return raw
            path.fail("unexpected literal value")

        return decode

    if isinstance(schema, type) and issubclass(schema, StrEnum):
        members = {member.value: member for member in schema}

        def decode(raw: Any, path: _Path) -> StrEnum:
            if type(raw) is str and raw in members:
                return members[raw]
            path.fail(f"unknown {schema.__name__}")

        return decode

    if origin is frozenset or (origin is tuple and len(args) == 2 and args[1] is Ellipsis):
        item_plan = _compile_plan(args[0])

        def decode(raw: Any, path: _Path) -> tuple | frozenset:
            if type(raw) not in (list, tuple):
                path.fail("expected an array")
            if origin is tuple:
                return tuple(path.visit(i, item_plan, item) for i, item in enumerate(raw))
            items = set()
            for i, item in enumerate(raw):
                value = path.visit(i, item_plan, item)
                if value in items:
                    path.reject(i, "duplicate set element", ErrorCode.CONFLICT)
                items.add(value)
            return frozenset(items)

        return decode

    if origin is tuple:
        plans = tuple(map(_compile_plan, args))

        def decode(raw: Any, path: _Path) -> tuple:
            if type(raw) not in (list, tuple) or len(raw) != len(plans):
                path.fail(f"expected an array of length {len(plans)}")
            return tuple(path.visit(i, plan, item) for i, (plan, item) in enumerate(zip(plans, raw, strict=True)))

        return decode

    if origin is Mapping:
        key_plan, value_plan = map(_compile_plan, args)

        def decode(raw: object, path: _Path) -> Mapping:
            result = {}
            for key, value in _object(raw, path).items():
                parsed = path.visit(key, key_plan, key)
                if parsed in result:
                    path.reject(key, "duplicate mapping key", ErrorCode.CONFLICT)
                result[parsed] = path.visit(key, value_plan, value)
            return MappingProxyType(result)

        return decode

    if isinstance(schema, type) and is_dataclass(schema):
        wire_fields = _record_fields(schema)
        hints = get_type_hints(schema, include_extras=True)
        allowed, required = _record_shape(schema)

        @cache
        def plans() -> tuple[tuple[str, _Plan], ...]:
            return tuple((field.name, _compile_plan(hints[field.name])) for field in wire_fields)

        def decode(raw: object, path: _Path) -> Any:
            obj = _shape(raw, path, allowed, required)
            values = {name: path.visit(name, field_plan, obj[name]) for name, field_plan in plans() if name in obj}
            return schema(**values)

        return decode

    if schema in (str, int, bool, float, _NONE):
        def decode(raw: Any, path: _Path) -> Any:
            if type(raw) is not schema:
                path.fail(f"expected {schema.__name__}")
            _checked_integer(raw, path)
            return raw

        return decode

    raise TypeError(f"unsupported schema annotation: {schema!r}")


def parse_as(model: type[T], raw: object, pointer: str = "", *, allow_extra: bool = False) -> T:
    return _compile_plan(model)(raw, _Path(pointer, allow_extra))


def index_rows(rows: tuple[T, ...], key_fn: Callable[[T], K], pointer: str) -> Mapping[K, T]:
    table = {}
    for ordinal, row in enumerate(rows):
        key = key_fn(row)
        if key in table:
            raise ContractError(ErrorCode.CONFLICT, f"duplicate key {key!r}", child_pointer(pointer, ordinal))
        table[key] = row
    return MappingProxyType(table)


def to_wire(value: Any) -> Any:
    if isinstance(value, Enum):
        return to_wire(value.value)
    if isinstance(value, OpaqueJson):
        return to_wire(value.value)
    if isinstance(value, type):
        raise TypeError("wire serialization requires a value")
    if is_dataclass(value) and not isinstance(value, type):
        return {field.name: to_wire(getattr(value, field.name)) for field in fields(value) if field.init}
    if isinstance(value, Mapping):
        return {to_wire(key): to_wire(item) for key, item in value.items()}
    if isinstance(value, (list, tuple)):
        return [to_wire(item) for item in value]
    if isinstance(value, frozenset):
        return sorted(map(to_wire, value), key=canonical_utf8)
    return value
