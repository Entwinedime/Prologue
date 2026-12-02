---
name: python-dev
description: Guides Python 3.11+ implementation, refactoring, and review in Prologue. Prioritizes typed domain contracts, pure logic separated from I/O, explicit dependencies, and zero redundant internal defense.
---

# Python Engineering (Prologue — Python 3.11 Stdlib-First)

Write clear, strongly typed, low-indirection **Python 3.11** code that runs identically across `prologue-sglang` / `prologue-control` (Python 3.11) and `prologue-modeling` (Python 3.12). Stay stdlib-first (plus installed scientific libs like `scipy`/`numpy` where modeling needs them; no web frameworks, no Pydantic).

## Language & Runtime Ground Truth (Python 3.11)

- **Available and preferred**: built-in generics (`list[T]`, `dict[K, V]`, `tuple[T, ...]`), `X | Y` unions, `match` / `case`, `@dataclass(frozen=True, slots=True)`, `enum.StrEnum`, `typing.Self`, `typing.assert_never`, `typing.TypeAlias`, `tomllib`.
- **Do NOT use (Python 3.12+ only)**: PEP 695 `type Alias = ...` / `def f[T](...)`, `typing.override`, PEP 701 nested same-quote or backslash f-strings, `itertools.batched`, `Path.walk`.
- Avoid unnecessary `from __future__ import annotations`; quote an occasional forward reference or use `Self`.

## Core Principles

### 1. Logical Responsibility Boundaries (Not Sibling Distrust)
- **Parse once at external boundaries** (CLI args, user workload/config files, external tool output) into precise immutable domain types.
- **Trust sibling modules inside Prologue**: each invariant has **one owner**. Do not re-check `isinstance`, `type(x) is int`, field whitelists, or sorting/uniqueness in downstream internal functions. If a sibling produces bad data, fix the producer — never armor the consumer.
- Internal programmer errors (`KeyError`, `TypeError`, `AssertionError`) should propagate and fail fast; never catch and hide them.

### 2. Typed Contracts Over Raw `dict` Passing
- Annotate all changed/new functions and public contracts; keep `Any` narrow and at I/O edges only.
- Represent internal records as `@dataclass(frozen=True, slots=True)`, closed sets as `Enum` / `StrEnum`, and closed variants as unions exhausted via `match` + `assert_never` — **not** `dict[str, Any]` or positional tuples.
- Serialize/deserialize at the I/O edge, keeping inner algorithms free of JSON key lookups and `.get(...)` probing.

### 3. Pure Core, Thin Shell — Explicit Dependencies
- Keep algorithmic modules (coarsening, feature extraction, fitting, gap analysis, metrics) pure: take typed in-memory values, return typed values, zero Docker/filesystem/global state.
- Pass dependencies explicitly as arguments. Avoid ambient `ContextVar` globals, `os.environ` lookups inside domain logic, import-time disk I/O, or string-interpolated `import_module` plugin discovery.
- **No hypothetical abstractions**: do not add an `ABC` or plugin seam for a single implementation. Introduce an `ABC` or `Protocol` only when at least two concrete variants exist; compose them explicitly via a plain `dict` or sequence.

### 4. Fewer, Deeper Modules
- Keep cohesive logic together in a few readable functions or deep modules rather than scattering 50-line forwarding files across deep directory trees.
- Extract a helper for genuine reuse or to isolate side effects — never one-line wrappers or single-use indirection.
- Names should state domain meaning directly. Comments/docstrings explain *why* (non-obvious physics, constraints, invariants) in one line — delete narration.

### 5. Clean Error & Resource Semantics
- Return explicit typed outcomes (`T | None`, `FitResult`, `GapReport`) for expected business branches (e.g., `cost_gap`, unidentifiable fit) instead of raising exceptions for control flow.
- Catch only specific exceptions where real recovery or user-facing reporting happens.
- Own resources via context managers (`with`); clean up partial acquisitions cleanly. Use `pathlib.Path` and explicit UTF-8 encoding.

## Verification

- Run `ruff check` (`target-version = "py311"`) on touched files and keep type annotations accurate across changed interfaces.
- Add concise, fast (`< 5s`) tests for core invariants, math, and fixed regressions — never inflate tests to assert defensive error prose on impossible internal inputs.
- Read the whole diff before finishing: check what can be deleted, simplified, or merged.

## Reference

- [patterns.md](./references/patterns.md) — Python 3.11 idioms for typed records, `StrEnum`, `match` + `assert_never`, explicit composition, and pure-core seams.
