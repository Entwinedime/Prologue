# Python 3.11+ declarative boundaries, sum types and safe recovery

## 1. Decode once

Use frozen keyword-only slots records, strict integer bounds, and closed `StrEnum` domains. Preserve `ErrorCode(str, Enum)` where the public qualified string form is part of the interface. Quote genuine forward references with module-resolvable names. Load annotations with `get_type_hints(..., include_extras=True)`.

```python
from dataclasses import dataclass
from enum import StrEnum

from prologue.common.schema import NonEmptyStr, NonNegInt, OpaqueJson, parse_as


class Mode(StrEnum):
    WORKER = "worker"
    SCHEDULER = "scheduler"


@dataclass(frozen=True, slots=True, kw_only=True)
class Declaration:
    name: NonEmptyStr
    rank: NonNegInt
    mode: Mode
    native_payload: OpaqueJson


def read_declaration(raw: object) -> Declaration:
    return parse_as(Declaration, raw)
```

Exact dictionaries and `MappingProxyType` are valid object inputs. Check unknown keys, then missing required keys in declaration order, then values. RFC 6901 pointers escape each token and identify duplicate rows by ordinal. `allow_extra=True` is local to the root of a documented additive envelope. Nested records stay closed.

A recursive `JsonValue` accepts the closed set of JSON values with exact scalar types, int64, finite binary64, validated strings, immutable tuple arrays and read-only owned mappings. Wrap a validated tree in `OpaqueJson` only if the receiver never interprets its fields. Model consumer-owned fields with concrete types.

`to_wire` unwraps enums before handling string-like values, rejects class objects, and serializes only dataclass instances. Recurse through lists, tuples and maps. Order a frozenset by canonical encoded bytes from the shared leaf helper. Canonical encoding validates and encodes in one recursive pass, charging keys and values to the depth and node budgets. Check NUL, use strict UTF-8 to reject surrogates, preserve binary64 formatting and int64 constraints, and enforce the final byte budget.

## 2. Stable lifecycle identity

```python
from dataclasses import dataclass, field
from typing import assert_never


@dataclass(frozen=True, slots=True)
class Pending:
    pass


@dataclass(frozen=True, slots=True)
class NoBatch:
    pass


@dataclass(frozen=True, slots=True)
class Selected:
    batch_id: int


@dataclass(frozen=True, slots=True)
class EmptySync:
    batch_id: int


Selection = Pending | NoBatch | Selected | EmptySync


@dataclass(slots=True)
class PipelineSlot:
    slot_id: int
    selection: Selection = field(default_factory=Pending)
    retired_slot: int | None = None

    def selected_batch(self) -> int | None:
        match self.selection:
            case Pending() | NoBatch():
                return None
            case Selected(batch_id) | EmptySync(batch_id):
                return batch_id
            case _ as unreachable:
                assert_never(unreachable)
```

Listeners observe the same slot across selection and retirement. Keep retirement independent of selection. Use a direct callable for the varying operation and register its cleanup in LIFO order.

## 3. Activation and publication

At a foreign operation, translate documented missing modules, missing symbols, unsupported signatures and expected I/O failures into the declared contract error. Missing transitive dependencies and programming failures propagate. A containing activation catches for latching only and uses bare `raise` to preserve the original traceback. Re-entry distinguishes a known unsupported ABI from an unexpected latched failure. Group primary and cleanup errors in that order if both fail.

Build publication assets under the writer lock. Sync file contents, then staged directories bottom-up through the generation and its parent. Commit the selected pointer atomically, then sync its parent. For a fixed release, sync the rename destination parent and the source parent. On recovery, read the visible pointer under the lock, retain the selected generation and retry its durability barrier before unlinking and syncing the journal.
