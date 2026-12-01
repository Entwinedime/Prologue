# Python 3.11+ Declarative Boundaries, Sum Types & Safe Recovery

## 1. Zero-Dependency `@cache`-Compiled Schema Codec (`parse_as`)

Never pass raw `dict[str, Any]` payloads across Python module boundaries, and never hand-write repetitive `isinstance` / `type(x) is not int` / `row.keys() != ...` chains. Decode JSON payloads once at ingress into `@dataclass(frozen=True, slots=True, kw_only=True)` domain objects using a single compiled stdlib codec (~120 LOC):

```python
from __future__ import annotations

import re
from collections.abc import Callable, Mapping
from dataclasses import MISSING, dataclass, fields, is_dataclass
from enum import StrEnum
from functools import cache
from types import MappingProxyType, UnionType
from typing import Annotated, Any, Literal, TypeVar, Union, cast, get_args, get_origin, get_type_hints

from prologue.common.diagnostic import ContractError, ErrorCode

T = TypeVar("T")
K = TypeVar("K")
_NONE_TYPE = type(None)
_INT64_MIN = -(1 << 63)
_INT64_MAX = (1 << 63) - 1


@dataclass(frozen=True, slots=True)
class BoundedInt:
    lo: int = _INT64_MIN
    hi: int = _INT64_MAX

    def __call__(self, value: int) -> bool:
        return self.lo <= value <= self.hi


@dataclass(frozen=True, slots=True)
class RegexFullMatch:
    pattern: re.Pattern[str]

    @classmethod
    def of(cls, expr: str) -> RegexFullMatch:
        return cls(re.compile(expr))

    def __call__(self, value: str) -> bool:
        return self.pattern.fullmatch(value) is not None


@dataclass(frozen=True, slots=True)
class Discriminator:
    key: str = "kind"


StrictInt = Annotated[int, BoundedInt()]
NonNegInt = Annotated[int, BoundedInt(0, _INT64_MAX)]
PosInt = Annotated[int, BoundedInt(1, _INT64_MAX)]
NonEmptyStr = Annotated[str, bool]
Sha256Hex = Annotated[str, RegexFullMatch.of(r"[0-9a-f]{64}")]


def child_pointer(pointer: str, token: str | int) -> str:
    escaped = str(token).replace("~", "~0").replace("/", "~1")
    return f"{pointer}/{escaped}"


def _require_object(raw: object, pointer: str) -> dict[str, Any]:
    if type(raw) is not dict or any(type(k) is not str for k in raw):
        raise ContractError(ErrorCode.INVALID_VALUE, "expected a JSON object", pointer)
    return raw


def _verify_wire_dataclass(cls: type[Any]) -> None:
    params = getattr(cls, "__dataclass_params__", None)
    slotted = all("__slots__" in base.__dict__ for base in cls.__mro__ if base is not object)
    init_fields = [f for f in fields(cls) if f.init]
    if not (params and params.frozen and slotted and all(f.kw_only for f in init_fields)):
        raise TypeError(f"{cls.__qualname__} must use @dataclass(frozen=True, slots=True, kw_only=True)")


@cache
def _compile_plan(schema: Any) -> Callable[[object, str], Any]:
    origin, args = get_origin(schema), get_args(schema)

    if origin is Annotated:
        base, *meta = args
        if len(meta) == 1 and isinstance(meta[0], Discriminator):
            tag_key = meta[0].key
            arms = get_args(base)
            dispatch_table: dict[str, Callable[[object, str], Any]] = {}
            for arm in arms:
                _verify_wire_dataclass(arm)
                tag_hint = get_type_hints(arm, include_extras=True).get(tag_key)
                labels = get_args(tag_hint)
                if get_origin(tag_hint) is not Literal or len(labels) != 1 or type(labels[0]) is not str:
                    raise TypeError(f"{arm.__qualname__}.{tag_key} must be a single string Literal")
                if labels[0] in dispatch_table:
                    raise TypeError(f"duplicate discriminator tag {labels[0]!r}")
                dispatch_table[labels[0]] = _compile_plan(arm)

            def decode_tagged(raw: object, pointer: str) -> Any:
                obj = _require_object(raw, pointer)
                tag_ptr = child_pointer(pointer, tag_key)
                if tag_key not in obj:
                    raise ContractError(ErrorCode.INVALID_VALUE, f"missing {tag_key}", tag_ptr)
                tag = obj[tag_key]
                if type(tag) is not str or tag not in dispatch_table:
                    raise ContractError(ErrorCode.INVALID_VALUE, f"unknown {tag_key}", tag_ptr)
                return dispatch_table[tag](obj, pointer)

            return decode_tagged

        inner = _compile_plan(base)

        def decode_annotated(raw: object, pointer: str) -> Any:
            val = inner(raw, pointer)
            for rule in meta:
                if isinstance(rule, BoundedInt) and not (_INT64_MIN <= val <= _INT64_MAX):
                    raise ContractError(ErrorCode.OVERFLOW, "integer exceeds signed int64", pointer)
                if not rule(val):
                    raise ContractError(ErrorCode.INVALID_VALUE, "constraint check failed", pointer)
            return val

        return decode_annotated

    if origin in (Union, UnionType):
        non_null = [a for a in args if a is not _NONE_TYPE]
        if _NONE_TYPE in args and len(non_null) == 1:
            inner = _compile_plan(non_null[0])
            return lambda raw, ptr: None if raw is None else inner(raw, ptr)
        raise TypeError(f"untagged Union {schema!r} is banned; wrap with Annotated[..., Discriminator(...)]")

    if origin is Literal:
        def decode_literal(raw: object, pointer: str) -> Any:
            if type(raw) is int and not (_INT64_MIN <= raw <= _INT64_MAX):
                raise ContractError(ErrorCode.OVERFLOW, "integer exceeds signed int64", pointer)
            if any(type(raw) is type(choice) and raw == choice for choice in args):
                return raw
            raise ContractError(ErrorCode.INVALID_VALUE, "unexpected literal value", pointer)

        return decode_literal

    if isinstance(schema, type) and issubclass(schema, StrEnum):
        members = {m.value: m for m in schema}

        def decode_enum(raw: object, pointer: str) -> Any:
            if type(raw) is str and raw in members:
                return members[raw]
            raise ContractError(ErrorCode.INVALID_VALUE, f"unknown {schema.__name__}", pointer)

        return decode_enum

    if (origin is tuple and len(args) == 2 and args[1] is Ellipsis) or origin is frozenset:
        elem_plan = _compile_plan(args[0])

        def decode_seq(raw: object, pointer: str) -> Any:
            if type(raw) is not list:
                raise ContractError(ErrorCode.INVALID_VALUE, "expected an array", pointer)
            if origin is tuple:
                return tuple(elem_plan(item, child_pointer(pointer, i)) for i, item in enumerate(raw))
            seen: set[Any] = set()
            for i, item in enumerate(raw):
                at = child_pointer(pointer, i)
                parsed = elem_plan(item, at)
                if parsed in seen:
                    raise ContractError(ErrorCode.CONFLICT, "duplicate set element", at)
                seen.add(parsed)
            return frozenset(seen)

        return decode_seq

    if origin is Mapping and len(args) == 2:
        key_plan, val_plan = _compile_plan(args[0]), _compile_plan(args[1])
        return lambda raw, ptr: MappingProxyType(
            {
                key_plan(k, child_pointer(ptr, k)): val_plan(v, child_pointer(ptr, k))
                for k, v in _require_object(raw, ptr).items()
            }
        )

    if isinstance(schema, type) and is_dataclass(schema):
        _verify_wire_dataclass(schema)
        hints = get_type_hints(schema, include_extras=True)
        spec = [
            (f.name, _compile_plan(hints[f.name]), f.default is MISSING and f.default_factory is MISSING)
            for f in fields(schema)
            if f.init
        ]
        allowed = {name for name, _, _ in spec}

        def decode_record(raw: object, pointer: str) -> Any:
            obj = _require_object(raw, pointer)
            if unknown := obj.keys() - allowed:
                bad = min(unknown)
                raise ContractError(ErrorCode.INVALID_VALUE, "unknown field", child_pointer(pointer, bad))
            kwargs: dict[str, Any] = {}
            for name, field_plan, required in spec:
                if name in obj:
                    kwargs[name] = field_plan(obj[name], child_pointer(pointer, name))
                elif required:
                    raise ContractError(ErrorCode.INVALID_VALUE, "missing required field", child_pointer(pointer, name))
            return schema(**kwargs)

        return decode_record

    if schema in (str, int, bool, _NONE_TYPE):
        def decode_scalar(raw: object, pointer: str) -> Any:
            if type(raw) is not schema:
                raise ContractError(ErrorCode.INVALID_VALUE, f"expected {schema.__name__}", pointer)
            if schema is int and not (_INT64_MIN <= cast(int, raw) <= _INT64_MAX):
                raise ContractError(ErrorCode.OVERFLOW, "integer exceeds signed int64", pointer)
            return raw

        return decode_scalar

    raise TypeError(f"unsupported schema annotation: {schema!r}")


def parse_as(model: type[T], raw: object, pointer: str = "") -> T:
    """Decode `raw` (output of duplicate-key-rejecting JSON reader) into immutable `model`."""
    return cast(T, _compile_plan(model)(raw, pointer))


def index_rows(
    rows: tuple[T, ...], key_fn: Callable[[T], K], pointer: str
) -> MappingProxyType[K, T]:
    """Build an immutable keyed table while reporting duplicate keys at the offending row ordinal."""
    table: dict[K, T] = {}
    for idx, row in enumerate(rows):
        key = key_fn(row)
        if key in table:
            raise ContractError(ErrorCode.CONFLICT, f"duplicate key {key!r}", child_pointer(pointer, idx))
        table[key] = row
    return MappingProxyType(table)
```

### Crucial Codec Invariants (Do Not Break!)
1. **Module-Scope Schemas Only**: Define wire dataclasses at module scope so `get_type_hints(..., include_extras=True)` resolves postponed annotations reliably and `@cache` compiles bounded class objects (never cache payloads!).
2. **Required-Nullable vs. Omissible**:
   - `operation: NonEmptyStr | None` (no default) $\implies$ JSON key `"operation"` **must be present**, value may be `null` or non-empty `str`.
   - `tag: NonEmptyStr | None = None` $\implies$ JSON key `"tag"` may be omitted or `null`.
3. **Explicit Wire Serialization**: `MappingProxyType`, `frozenset`, and `dataclass` instances are not directly accepted by strict canonical JSON encoders; provide an explicit `to_wire(obj)` projection when serializing back to canonical UTF-8.

---

## 2. Sum Types (`match / case` + `assert_never`) vs. Orthogonal Fields

Model mutually dependent flags as a closed union of frozen `slots` dataclasses, while keeping independent lifecycle facts separate:

```python
from dataclasses import dataclass, replace
from typing import Literal, Protocol, Self, assert_never


@dataclass(frozen=True, slots=True, kw_only=True)
class Pending:
    kind: Literal["pending"] = "pending"


@dataclass(frozen=True, slots=True, kw_only=True)
class NoBatch:
    kind: Literal["none"] = "none"


@dataclass(frozen=True, slots=True, kw_only=True)
class SelectedBatch:
    kind: Literal["batch"] = "batch"
    empty_sync: bool


Selection = Pending | NoBatch | SelectedBatch


def selection_mode(choice: Selection) -> str:
    match choice:
        case Pending():
            return "pending"
        case NoBatch():
            return "idle"
        case SelectedBatch(empty_sync=is_sync):
            return "sync" if is_sync else "compute"
    assert_never(choice)


class SlotState(Protocol):
    def with_selection(self, choice: Selection) -> Self: ...


@dataclass(frozen=True, slots=True, kw_only=True)
class PipelineSlot:
    selection: Selection = Pending()
    retired_slot: int | None = None  # Orthogonal: empty slots can still retire an older batch!

    def with_selection(self, choice: Selection) -> Self:
        return replace(self, selection=choice)
```

---

## 3. Commit-Aware `ExitStack` + `BaseExceptionGroup` Recovery

1. **Callback Ordering**: If an `end` hook or `ContextVar` reset must run even when `begin` raises, push `end` / `reset` onto the `ExitStack` **before** invoking `begin`.
2. **Post-Commit Safety**: Never push unconditional `rmtree(candidate_dir)` across an atomic `current.json` swap — if a post-swap `fsync` raises, unconditional `rmtree` destroys the live release! Instead, invoke journal-aware `recover()` that re-reads the currently selected release under the writer lock, and group dual failures cleanly:

```python
from collections.abc import Callable, Iterator
from contextlib import ExitStack, contextmanager


@contextmanager
def recovering(recover_fn: Callable[[], None]) -> Iterator[None]:
    def _unwind(_exc_type: object, primary: BaseException | None, _tb: object) -> bool:
        try:
            recover_fn()
        except BaseException as secondary:
            if primary is None:
                raise
            raise BaseExceptionGroup("operation and recovery both failed", [primary, secondary]) from None
        return False

    with ExitStack() as stack:
        stack.push(_unwind)
        yield
```
