---
name: modern-code-paradigm
description: >-
  Modern C++23 (GCC 13.3+) and Python 3.11+ systems engineering paradigm inspired by
  USTC-ADA/gipsim and algebraic boundary design. Activate whenever designing, implementing,
  refactoring, or reviewing C++ or Python code so external data is parsed once at narrow
  boundaries, illegal states are unrepresentable in types, domain kernels stay concise and
  invariant-driven, and iterative bug fixes never degenerate into defensive boilerplate.
---

# Modern C++23 & Python 3.11+ Code Construction Paradigm

## 1. Core Maxim: Parse Once at the Edge, Compute Over Invariants

Every module boundary separates **untrusted external inputs** from **constructed-valid domain values**:

```text
  Untrusted Wire / CLI / IPC / Hook Input
                    │
   ┌────────────────▼────────────────┐
   │  ZONE 1: Narrow Boundary Codec  │  C++: Result<T> = std::expected<T, Diagnostic>
   │  (Syntax, closed keys, bounds,  │  Py : @cache-compiled parse_as(Model, raw)
   │   table IDs, exclusiveness)     │  Returns a value that CARRIES the proof.
   └────────────────┬────────────────┘
                    │  Constructed-Valid Immutable / Owner-Scoped Value
   ┌────────────────▼────────────────┐
   │  ZONE 2: Invariant Domain Core  │  GIPSim-style const tables, std::variant / match,
   │  (Pure transformations, CSR     │  private-ctor Id<Tag, Rep>, std::span, views.
   │   spans, checked new math)      │  ZERO raw dicts/DOMs, ZERO redundant re-checks.
   └─────────────────────────────────┘
```

**Golden Rule**: Establish each structural invariant **at the first owner with enough evidence** and encode that proof in the returned type. Never pass raw wire trees (`dict[str, Any]`, `StructuredValue`) into Zone 2, and never re-validate an unchanged upstream proof downstream. Conversely, **always retain checks where genuinely new runtime facts enter** (new integer arithmetic that can overflow, topology-mutating graph passes, live authority/epoch rebinding, or live Python module/ABI replacement).

---

## 2. Pinned Toolchain Envelope (Empirically Verified)

Never guess compiler or stdlib support. Obey this exact compatibility matrix:

| Ecosystem | GREEN — Idiomatic & Verified | RED — Hard Ban (Unavailable or Bloat Trap) |
| :--- | :--- | :--- |
| **C++23** (`GCC 13.3+`, `-std=c++23`, `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`, `-static`) | `std::expected` monadic ops (`.and_then`, `.transform`, `.transform_error`), `std::variant` + `Overloaded`, `concepts`/`requires` (including method-level `requires`), `operator<=> = default`, `std::span<const T>`, `views::{iota, transform, filter, enumerate, zip}`, `ranges::{fold_left, sort, unique, all_of, any_of, none_of}`, `consteval`, `std::source_location`, `0uz`, `[[no_unique_address]]`, `std::unreachable()` | **`std::ranges::to`** (libstdc++ 14.1+; use 12-line `collect_vector`), **`<print>` / `std::println`** (libstdc++ 14.1+), **`std::flat_map`** (libstdc++ 15.1+), **range `std::format("{}", view)`** (libstdc++ 15.1+), **`deducing this`** (GCC 14+), **`#include <format>` in core headers** (`+1.52 MB` first-use static AArch64 ELF jump — measure binary delta before any `.cpp` use) |
| **Python 3.11+** (`>= 3.11`, stdlib-only runtime) | `@dataclass(frozen=True, slots=True, kw_only=True)`, `match / case` + `typing.assert_never`, `enum.StrEnum`, `typing.Self`, `typing.Protocol`, `Annotated` + `@functools.cache` schema plans, `types.MappingProxyType`, `contextlib.ExitStack`, `BaseExceptionGroup` / `except*` | **PEP 695 `type X = ...` / `def f[T]()` / `class C[T]:`** (Python 3.12-only), third-party runtime schema libraries (`pydantic`, `attrs`, `marshmallow`), `isinstance(x, int)` for wire integers (`isinstance(True, int)` is `True`!) |

---

## 3. Seven Enforceable Laws

1. **Law 1 — Ban Wire DOMs and Round-Trip Comparisons in Zone 2**:
   - `StructuredValue` and `dict[str, Any]` belong strictly to Zone 1 codecs, canonical digest preimages, or explicitly named opaque pass-through blobs that Zone 2 never inspects.
   - **Never** store raw wire expressions to re-parse inside loops, and **never** serialize a domain object back to JSON/DOM just to `.erase(...)` fields and compare equality; define a typed projection/key struct with `operator== = default`.
2. **Law 2 — Make Exclusive States Unrepresentable; Keep Orthogonal States Separate**:
   - Replace correlated `bool` + `optional` or multi-nullable flags (`imported` + `child`, `repeat_count` + `repeat`, `has_batch` + `empty_sync`) with algebraic sums (`std::variant` + `Overloaded`; union of frozen `slots` dataclasses + `match / case` + `assert_never`).
   - Do **not** force genuinely independent dimensions (e.g., an orthogonal `retired_slot` alongside batch `Selection`) into a Cartesian product of variants; keep independent facts as separate fields updated via `dataclasses.replace`.
3. **Law 3 — Constructed-Valid Aggregates & Owner-Scoped Strong IDs**:
   - Domain aggregates enforce invariants in `static Result<T> parse(...)` / `freeze(...)` factories with private constructors (or GIPSim-style IIFE initialization of `const` members), never mutable structs validated post-hoc by a separate `.validate()` ritual.
   - Represent dense table references with private-constructor `Id<Tag, Rep>` minted after `std::in_range<Rep>` and bounds checks. Guard borrowed `std::span` accessors with `const && = delete` **and** bind `Result<Owner>` to a named lvalue before borrowing (`make()->lookup()` dangles at the semicolon!). Do not pass raw `Id` across distinct owner instances without re-verification.
4. **Law 4 — Uniform Non-Throwing C++ Error Channel & Narrow Python Codec Errors**:
   - In cleanroom C++, return `Result<T>` for all expected input, reference, capacity, authority, cycle, and arithmetic-overflow failures. Never use `throw` / `try-catch` as validation or arithmetic control flow.
   - In Python, raise structured `ContractError(code, detail, pointer)` with exact RFC 6901 pointers (`""` at root, `~0`/`~1` escaped tokens, array ordinal on duplicate set/row entries). **Never** wrap decoders in bug-swallowing `except (KeyError, IndexError, AttributeError, TypeError):` blocks.
5. **Law 5 — Pure Stateless Views & Verified Zip Cardinality**:
   - Lambdas inside `std::views::transform` / `filter` must be pure and stateless (mutating captured counters inside lazy views breaks on re-traversal and risks narrow-integer wrap).
   - Prove equal lengths before `std::views::zip` whenever trailing unmatched elements would silently drop work.
6. **Law 6 — Commit-Aware Resource & Transaction Cleanup**:
   - Use `std::jthread` / RAII in C++ and `contextlib.ExitStack` + `BaseExceptionGroup` in Python so secondary cleanup failures never mask primary exceptions.
   - Register teardown callbacks *before* fallible setup steps if teardown is unconditionally expected by peers, and make filesystem rollback conditional on post-crash/commit truth (never register unconditional `rmtree(candidate)` across an atomic pointer swap!).
7. **Law 7 — Minimality & Reuse Before Invention**:
   - Reuse existing domain primitives (`Result<T>`, `Expression`, CSR adjacency, `ExitStack`) before introducing new wrappers. Every new helper or type must eliminate a concrete class of invalid state or repeated work at a real call site.

---

## 4. Six-Step Adversarial Fix Protocol (Anti-Defensive-Scar Discipline)

When a test, fuzzer, or reviewer exposes an edge-case failure, **STOP** before adding a local `if` / `isinstance` / `throw` guard inside an algorithmic function:

1. **Reproduce at the Public Boundary**: Name the exact malformed input or state transition.
2. **Locate the Earliest Complete Owner**: Find the first boundary or factory where all facts needed to decide validity are simultaneously present.
3. **Strengthen the Output Type / Schema**: Encode the missing constraint in that owner's schema, sum type, `PositiveRepeat` / `BoundedInt` wrapper, or private-ctor factory so downstream code receives the proof by construction.
4. **Verify Proof Lifetime**: Check whether any later mutation, arithmetic operation, or cross-owner hop can invalidate the proof; keep runtime checks *only* at those genuine invalidation points.
5. **Delete Redundant Downstream Scars**: Remove interior defensive checks made unreachable by Step 3.
6. **Prove Parity & Budgets**: Add positive/negative boundary fixtures, verify C++/Python diagnostic parity (`code` + RFC 6901 `pointer`), and measure binary size and deterministic test wall time.

---

## 5. Progressive Reference Guides

Load the specific reference matching your current task:

- **Writing or reviewing C++23 codecs, sum types, strong IDs, CSR tables, or GIPSim-style kernels** → Read [`references/cpp23-boundaries.md`](./references/cpp23-boundaries.md)
- **Writing or reviewing Python 3.11+ schemas, `parse_as`, `match/case` state models, or `ExitStack` recovery** → Read [`references/python311-boundaries.md`](./references/python311-boundaries.md)
- **Auditing diffs for Codex defensive scars, running mechanical pre-review checks, or gating builds** → Read [`references/codex-guardrails-and-gates.md`](./references/codex-guardrails-and-gates.md)
