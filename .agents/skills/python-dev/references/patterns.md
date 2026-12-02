# Python 3.11 Pattern Snippets (Prologue)

Stdlib-first idioms compatible with both Python 3.11 (`sglang` / `control`) and Python 3.12 (`modeling`).

## 1. Parse Once at External Edge → Frozen Dataclasses Inside

```python
from dataclasses import dataclass
from enum import StrEnum
from typing import Any


class Phase(StrEnum):
    PREFILL = "prefill"
    DECODE = "decode"


@dataclass(frozen=True, slots=True)
class RequestSpec:
    request_id: str
    arrival_ns: int
    prompt_tokens: int
    output_tokens: int
    prefix_id: str | None = None


def parse_request(raw: dict[str, Any]) -> RequestSpec:
    """External user-workload boundary: validate once here, nowhere downstream."""
    req = RequestSpec(
        request_id=str(raw["id"]),
        arrival_ns=int(raw["arrival_ns"]),
        prompt_tokens=int(raw["prompt_tokens"]),
        output_tokens=int(raw["output_tokens"]),
        prefix_id=raw.get("prefix_id"),
    )
    if not req.request_id or req.arrival_ns < 0 or req.prompt_tokens <= 0 or req.output_tokens <= 0:
        raise ValueError(f"invalid request specification: {req.request_id!r}")
    return req
```

Downstream functions accept `RequestSpec` directly — zero `isinstance`, zero `.get(...)`, zero re-checking.

## 2. Closed Unions + Exhaustive `match` + `assert_never`

```python
from typing import TypeAlias, assert_never


@dataclass(frozen=True, slots=True)
class ConstantCost:
    duration_ns: int


@dataclass(frozen=True, slots=True)
class LinearCost:
    startup_ns: float
    coefficients: tuple[tuple[str, float], ...]


CostModel: TypeAlias = ConstantCost | LinearCost


def predict_ns(model: CostModel, features: dict[str, float]) -> int:
    match model:
        case ConstantCost(duration_ns=ns):
            return ns
        case LinearCost(startup_ns=startup, coefficients=coeffs):
            return round(startup + sum(features[axis] * rate for axis, rate in coeffs))
        case _:
            assert_never(model)
```

## 3. Explicit Composition Over Ambient Globals & Dynamic Imports

```python
from collections.abc import Callable
from typing import TypeAlias

FitFn: TypeAlias = Callable[[list[Sample]], CostModel | None]

FITTERS: dict[str, FitFn] = {
    "linear": fit_linear,
    "constant": fit_constant,
}
```

## 4. Pure Core, Thin Shell

```python
from pathlib import Path


# Pure core: takes data, returns data — trivial to test offline in < 1ms
def rebuild_domain_models(samples: list[Sample], policy: FitPolicy) -> DomainModels:
    ...


# Thin shell: only layer that touches Path / JSON / atomic writes
def rebuild_library_dir(source_dir: Path, target_dir: Path, policy: FitPolicy) -> None:
    samples = load_samples(source_dir)
    models = rebuild_domain_models(samples, policy)
    write_models(target_dir, models)
```

## 5. Smells to Eliminate

- Passing `dict[str, Any]` across 3+ internal functions → replace with a frozen dataclass.
- `if type(x) is not int:` or `assert isinstance(...)` on internal data → tighten the upstream type instead.
- `x == "prefill"` string comparisons over a closed set → use a `StrEnum` member.
- `ABC` + factory for 1 concrete class → delete the ABC until a second variant actually exists.
- Import-time disk I/O or global mutable registries → load explicitly at the entrypoint and pass in.
