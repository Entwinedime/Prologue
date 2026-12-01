# Stage 2.5(a) Phase 2 Cross-Review & Canonical Paradigm Synthesis (`synthesis-carbon`)

- **Author**: `planner-carbon` (`gemini-4-carbon-high`)
- **Treatises Cross-Reviewed**:
  1. `stages/stage-02.5a/paradigm-neon.md` (55,275 B)
  2. `stages/stage-02.5a/paradigm-carbon.md` (41,552 B — self-calibrated against peer empirical probes)
  3. `stages/stage-02.5a/paradigm-sol.md` (97,801 B)
  4. `stages/stage-02.5a/paradigm-astra.md` (59,236 B)
- **Purpose**: Resolve every technical discrepancy across the four independent studies and hand `coordinator` a conflict-free, empirically verified specification for `.agents/skills/modern-code-paradigm/{SKILL.md, references/*.md}`, `docs/review-contract.md`, and Stage 2.5(b).

---

## 1. Cross-Treatise Comparative Matrix: Best-of-Breed Contributions & Corrections

Reading all four treatises side by side exposed **two critical toolchain traps** (that were present in `brief.md` and echoed by `neon`/`carbon`, and caught empirically by `sol`/`astra`) as well as complementary blind spots in both Python schema compilation and domain state modeling:

| Dimension | Strongest Contributions Across Peers | Tensions / Traps Resolved for Canonical Skill |
|---|---|---|
| **1. GCC 13.3.0 / `libstdc++` 13 Exact Gates & Static ELF Size** | **`sol` (`§0 L17–20`) & `astra` (`§2 L40–47`)**: Empirically probed `GCC 13.3.0` headers and static AArch64 link sizes: proved `<print>` (`std::println`), `std::ranges::to`, and range `std::format("{}", view)` are **absent in `libstdc++` 13** (they ship in GCC 14.1 / 15.1!), and measured that first-use `std::format` adds **+1.52 MB** (`639 KB -> 2.16 MB`) to an unstripped `-static` AArch64 ELF. | **Correction to `brief.md`, `neon`, and `carbon`**: Explicitly **BAN** `<print>`/`std::println`, `std::ranges::to`, range formatting, and `deducing this` on GCC 13.3. Replace `ranges::to<std::vector>()` in IIFEs with a 12-line `prologue::collect_vector(range)` helper; ban `<format>` inside core library headers. |
| **2. GIPSim Critical Filter (Subtle C++23 Hazards)** | **`astra` (`§1 L26`) & `sol` (`§1 L69`)**: Caught GIPSim's stateful `[idx = uint8_t()] mutable` inside `views::transform` (`o3.hpp:114` — silent `uint8_t` wrap + re-evaluation hazard on lazy views!) and silent truncation in `views::zip` (`o3.hpp:59`). **`neon` (`§1.5 L58–60`)**: Flagged `union Relocator` UB (`input.hpp:61`) and `#if DETAILED_STATS` 80-line ctor duplication (`o3.hpp:85–184`). | **Canonical Rule**: Lazy `std::views::transform` lambdas **must be pure/stateless**; prefix sums use explicit checked loops; `views::zip` requires a prior equal-extent invariant; replace `#ifdef` constructor duplication with `[[no_unique_address]]` policy types. |
| **3. C++23 Zone 2 Ownership, IDs & CSR Reuse** | **`sol` (`§2 L238–328, §4 L686`) & `astra` (`§2 L74, 232`)**: Made `Id<Tag, uint32_t>` constructors **private** (minted only by `IndexedTable::resolve`), specialized `std::hash<Id>`, deleted rvalue borrow overloads (`operator[](Id) const && = delete`), and noted Prologue **already owns** a CSR type (`EventAdjacency` in `core/graph/dependency_order.hpp:13`). **`neon` (`§2.3 L357–412`) & `sol` (`§4 L648`)**: Caught `MapMembers` (`member_map.cpp:57–155`) parsing and discarding `Expression`s only to re-parse raw JSON per batch member! **`neon` & `carbon`**: Caught `selection.cpp:44–63, 248–265` `.local_document().erase(...)` DOM round-trips. | **Canonical Synthesis**: Reuse/generalize `EventAdjacency` instead of inventing a duplicate `FlatAdjList`; adopt private-ctor `Id<Tag, uint32_t>` + `std::hash` + `const && = delete` borrow guards; prioritize `MapMembers` AST retention and `RealizationKey` value comparison in Stage 2.5(b) P0/P1. |
| **4. Orthogonal State vs. Mutually Exclusive Sum Types** | **`astra` (`§2 L72, §3 L418–469`) & `sol` (`§3 L530–566`)**: Proved that in `PipelineSlot` (`native_callbacks.py:53–62`), batch selection (`Pending \| NoBatch \| ReadyBatch(empty_sync: bool)`) is a **true sum type**, whereas `retired_slot: int \| None` is an **orthogonal dimension** (an empty PP slot still retires an older in-flight microbatch at `scheduler_pp_mixin.py:120`!). | **Self-Correction on `neon` & `carbon`**: Linearizing `SlotState` into `SlotEntered \| SlotSelected \| SlotRetired` falsely coupled retirement to `has_batch`. **Rule**: Encode *mutually dependent* flags as sum types, while keeping *genuinely orthogonal* dimensions as independent fields updated via `dataclasses.replace`! |
| **5. Zero-Dependency Python 3.11+ `parse_as` Codec** | **`astra` (`§3 L301–378`) & `sol` (`§3 L387–474`)**: Used `@functools.cache` to compile type hints **once per schema class** into closures (avoiding `neon`/`carbon`'s slow per-row `get_type_hints()` calls and $O(K)$ exception-backtracking unions via explicit `Discriminator("kind")`), enforced `frozen=True, slots=True, kw_only=True` at plan-compile time, and checked `-(1<<63) <= v < (1<<63)`. **`carbon` (`§3.1`) & `neon` (`§3.1`)**: Handled defaulted vs. required fields (`MISSING`), `__post_init__` cross-field invariants, `IndexedBy(key_fn)` table-to-`MappingProxyType` indexing, and direct `ContractError(ErrorCode, ...)` emission. | **Canonical Codec (`~115 LOC`)**: Merge `@cache` plan compilation + `Discriminator` + `frozen/slots/kw_only` assertion (`astra`/`sol`) WITH `MISSING` default handling + `IndexedBy` unique-key table builder + direct `ContractError(ErrorCode, detail, pointer)` emission (`carbon`/`neon`). |
| **6. Python 3.11 Floor & Transactional Recovery** | **`sol` (`§0 L22, §3 L589–609`) & `astra` (`§3 L246, 473–523, §5 L593`)**: Caught that `pyproject.toml:8,28`, `docker/images/sglang/pyproject.toml:8`, and `src/engine/CMakeLists.txt:134` still pin Python `>=3.10` / `py310`; spotted 18 modules with module-scope `import torch`; and showed that `store.py` cleanup must call `self.recover(...)` (never unconditional `rmtree` on a committed candidate!) while wrapping primary + cleanup failures in `BaseExceptionGroup`. | **Canonical Rule**: Bump `pyproject.toml` (both), Ruff `target-version = "py311"`, and CMake Python floor atomically before landing `StrEnum`/`except*`/`Self`; keep openEuler 22.03 host smoke strictly on `-static` C++ ELFs; use `ExitStack` + `BaseExceptionGroup` around journaled `recover()`. |

---

## 2. Resolved Technical Decisions for Canonical Skill Generation

### 2.1 Hard Toolchain & Footprint Contract (`GCC 13.3.0` + `Python >= 3.11`)

1. **C++23 (`GCC 13.3.0 -std=c++23`, `-static -pthread`, `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`)**:
   - **GREEN (Use Idiomatically)**: `std::expected<T, Diagnostic>` (`.and_then`, `.transform`, `.transform_error`, `.or_else`), `std::variant` + `overloaded`, `concepts` & `requires`, `operator<=> = default`, `std::span<const T>`, `std::views::{iota, transform, filter, enumerate, zip}`, `std::ranges::{fold_left, sort, unique, binary_search, lower_bound, all_of, any_of, none_of}`, `consteval`, `std::source_location`, `std::unreachable()`, `0uz`, `[[no_unique_address]]`.
   - **RED (Hard Ban on GCC 13.3)**:
     - C++23 explicit object parameters / `deducing this` (GCC 14+);
     - `#include <print>`, `std::print`, `std::println`, and `std::ranges::to` (`libstdc++` 14.1+);
     - `std::format("{}", range)` (`libstdc++` 15.1+) and `#include <format>` inside `core/{contracts,graph,templates}/*.hpp` or `adapters/**/*.hpp` (protects compile speed, per-header `-fsyntax-only -H` cleanliness, and `-static` ELF binary size).
   - **Standardized Range Materializer (`core/contracts/`)**: Provide a single 12-line `collect_vector(Range&& r)` helper reserving `std::ranges::size(r)` when `sized_range<R>` holds, preserving GIPSim's single-expression `const` member initialization via IIFE without `std::ranges::to`.

2. **Python (`>= 3.11`: `3.11.15` in SGLang/Control/Collector, `3.12.3` in Host/Modeling)**:
   - **Atomic Floor Elevation Prerequisite**: Before any Stage 2.5(b) Python patch uses `StrEnum`, `Self`, `assert_never`, or `except*`, atomically update `pyproject.toml:8,30` (`requires-python = ">=3.11"`, `target-version = "py311"`), `docker/images/sglang/pyproject.toml:8`, and `src/engine/CMakeLists.txt:134` (`find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)`).
   - **RED (Hard Ban)**: PEP 695 `type X = ...` / `def f[T]()` / `class C[T]:` (Python 3.12-only), third-party validation libraries (`pydantic`, `attrs`, ` marshmallow`), and module-scope `import torch` / `import sglang` in portable `common/`, `host/`, `verification/`, or `abi/` profile declarations.

---

### 2.2 Static Proofs vs. Live Runtime Obligations (Avoiding Over-Correction)

A crucial consensus across `sol` and `astra` refines how Zone 1 and Zone 2 divide responsibility: **"Zero defensive clutter in Zone 2" means never re-checking an invariant already proved by an upstream type; it NEVER means deleting checks where genuinely new runtime facts arrive.**

| Fact Category | Where Proved | Representation / Return Type | Re-checked Downstream? |
|---|---|---|---|
| Wire syntax, byte/depth/node budgets, duplicate JSON keys, NUL strings | Byte decoder (`JsonDocument::parse`, `common/io.py:decode_json`) | `Result<JsonDocument>` / raw JSON tree | **Never** |
| Closed field sets, scalar types (`bool != int`), `int64` range, enum membership, non-empty identifiers, local table index bounds, DAG acyclicity | Zone 1 Schema / Factory (`JsonCursor` -> `T::parse`, `parse_as(Model, raw)`) | Constructed-valid immutable `T` with private ctor, `Id<Tag, uint32_t>`, `std::variant` | **Never** (`noexcept` accessors in Zone 2) |
| Dynamic `int64` arithmetic on runtime parameters (`repeat * work_ns`, `version + delta`, `TensorCopy::bytes(params)`, `map_members` `sum`) | At the exact arithmetic site (`checked_duration.hpp`, `Expression::evaluate`) | `Result<std::int64_t>` (`ErrorCode::overflow`) — **zero `throw`** | Checked at every new sum/product whose inputs do not statically bound the result |
| Live invocation authority (`pool_generations`, target `StorageBinding`, collective rank/channel ownership, `RebindingCertificate` attenuation) | Invocation / rebinding boundary (`bindings.cpp`, `local.cpp`) | `Result<BoundInvocation>` / `Result<TemplateLibrary>` (`ErrorCode::unauthorized_rebinding`) | Checked whenever binding to a new target worker, pool epoch, or invocation |
| Live Python native module/callable identity (`native_patch.py:108`) | O(1) tuple snapshot check at callback ingress | Raises `ContractError(ErrorCode.UNSUPPORTED_ABI, ...)` | Fast O(1) identity check retained per callback entry |

---

### 2.3 Canonical ~115-LOC Python 3.11+ `@cache`-Compiled Schema Codec Specification

To maximize both runtime speed (`< 5.0s` CTest gate) and diagnostic parity with C++ (`Diagnostic{code, pointer, detail}`), `src/python/prologue/common/schema.py` should combine all four planners' best mechanisms:
1. **`@functools.cache` Schema Plan Compiler (`astra` / `sol`)**: Calls `get_type_hints(cls, include_extras=True)` **once per class** (never per JSON payload!) and asserts `cls.__dataclass_params__.frozen`, `hasattr(cls, "__slots__")`, and `all(f.kw_only for f in fields(cls))` at plan compilation time.
2. **Exact Scalar & `int64` Enforcement (`sol` / `astra`)**: Checks `type(v) is int` (rejecting `True`/`False` in both `int` and `Literal[1]`) **and** `-(1 << 63) <= v < (1 << 63)` (emitting `ErrorCode.OVERFLOW`).
3. **Required vs. Defaulted vs. Nullable Semantics (`sol` / `neon` / `carbon`)**:
   - `x: NonEmptyStr` $\rightarrow$ key required, non-null;
   - `x: NonEmptyStr | None` (no default) $\rightarrow$ key **required** in JSON, value may be `null`;
   - `x: NonEmptyStr | None = None` $\rightarrow$ key optional in JSON, defaults to `None`.
4. **O(1) Tagged Sum-Type Dispatch (`astra` / `sol`)**: `Annotated[A | B | C, Discriminator("kind")]` pre-indexes `Literal["..."]` tags into a lookup dict at plan-compile time — zero backtracking exceptions and exact `/kind` error pointers!
5. **`IndexedBy` Composite-Key Table Builder (`carbon`)**: `Annotated[tuple[Row, ...], IndexedBy(lambda r: r.id)]` decodes an array and freezes a `MappingProxyType[K, Row]`, raising `ContractError(ErrorCode.CONFLICT, ..., f"{pointer}/{i}")` on duplicate keys.
6. **Direct `ContractError` Integration (`carbon` / `sol`)**: Raises Prologue's existing `prologue.common.diagnostic.ContractError(code, detail, pointer)` directly — zero duplicate exception hierarchy and zero broad `except (KeyError, IndexError, AttributeError, TypeError)` wrappers!

---

## 3. Unified Codex Anti-Scar Guardrail Charter & Mechanical Gate

Synthesizing `neon`'s 5 Laws, `carbon`'s 8 Smell Triggers, `sol`'s Minimality & 80-LOC Switchboard Cap, and `astra`'s 6-Step Adversarial Decision Procedure yields a crisp, non-bureaucratic **Builder & Reviewer Protocol**:

### 3.1 Seven Hard Laws for Writing & Patching Code
1. **Law 1 — Parse at Ingress, Never Carry Wire DOM Inside Zone 2**: `StructuredValue` and `dict[str, Any]` belong strictly to Zone 1 codecs (`json.*`, `io.py`, `schema.py`), opaque pass-through blobs that Zone 2 never inspects, or canonical digest preimage writers. Never store `StructuredValue` on a domain struct (`member_map.hpp:35`, `library.hpp:90`) and **never** serialize a C++ struct to `StructuredValue` to `.erase(...)` keys and compare (`selection.cpp:44–63, 248–265`).
2. **Law 2 — Make Mutually Exclusive States Unrepresentable, Keep Orthogonal States Separate**: Replace correlated `bool` + `optional` / multi-nullable flags (`TemplateReference`, `RepeatSpec`, `PipelineSlot` batch selection) with `std::variant` + `overloaded` or frozen `slots` dataclass unions + `match / case` + `assert_never`. Do **not** force independent dimensions (`PipelineSlot.retired_slot`) into a Cartesian explosion of variants.
3. **Law 3 — Private-Ctor Constructed-Valid Aggregates & Strong Scoped IDs**: Domain entities (`CoarseGraph`, `TemplateDefinition`, `MapMembers`, `SglangContract`) establish structural invariants inside `static Result<T> parse(...)` / `freeze(...)` before returning an immutable owner; cross-table indices use `Id<Tag, uint32_t>` (with private ctor + `IndexedTable::resolve` + deleted `const &&` span borrows), never raw `std::size_t` or `"kv:" + std::to_string(layer)` string concatenation.
4. **Law 4 — Uniform Non-Throwing Error Channel in C++ & Narrow Exceptions in Python**: Cleanroom C++ targets (`contracts`, `graph`, `templates`, `adapters`) return `Result<T>` (`std::expected<T, Diagnostic>`) for all expected input, reference, and overflow failures — zero new `throw std::invalid_argument` / `throw DiagnosticError` / `try-catch` control flow (`guard.cpp:198–205`). Python codecs raise `ContractError` — **broad `except (KeyError, IndexError, AttributeError, TypeError)` wrappers (`release.py:28`) are strictly banned**.
5. **Law 5 — Cap Monolithic Validation Switchboards (< 80 LOC) & Respect Minimality**: Do not write 200-line imperative validation functions mixing shape, bounds, uniqueness, and semantics (`validation.cpp:155`, `release.py:32`). Decompose into declarative row schemas + focused named cross-reference passes; reuse existing project primitives (`Result`, `Expression`, `WireIds`, `EventAdjacency`, `ExitStack`) before inventing new frameworks.
6. **Law 6 — Safe Lifetimes, Stateless Views, and Dual-Failure Recovery**: Lazy `views::transform` lambdas must be stateless; `views::zip` requires proven equal length; `std::unreachable()` requires a local compile-time proof independent of wire input; `ExitStack` + `BaseExceptionGroup` must preserve both primary and recovery errors without deleting committed state (`store.py:88`).
7. **Law 7 — The Adversarial Fix Protocol ("Elevate the Proof, Never Patch the Symptom")**: When a test or reviewer finds an edge case:
   - *Step 1*: Identify the **earliest boundary owner** where all facts needed to reject the bad state exist.
   - *Step 2*: Tighten that owner's output type (`Id`, `PositiveRepeat`, `std::variant`, `Annotated` check) so downstream callers inherit the proof automatically.
   - *Step 3*: Delete downstream checks made redundant by the tightened type. Any review fix that sprays interior `if (type(x) is not int)` or `if (a && b)` guards into Zone 2 without upgrading the Zone 1 type/factory is an automatic **Review Reject**.

### 3.2 Fast Mechanical Pre-Review Gate (`< 1s` on Changed Files)
```bash
# 1. C++ cleanroom checks: banned GCC 14+/bloat headers, exceptions in core, DOM leaks, nested adjacency
rg -n '#include <(print|format)>|ranges::to|throw |catch \(|\.local_document\(\)|\.members\(\)\.erase' \
  src/engine/core/{contracts,graph,templates} src/engine/adapters/sglang

# 2. Python cleanroom checks: 3.12-only syntax, deep isinstance/type soup, broad bug-hiding catches, mutable globals
rg -n '^type [A-Za-z_]|except \(KeyError|global _|\bisinstance\([^,]+,\s*int\)' \
  src/python/prologue
```

---

## 4. Recommended Packaging Layout for `.agents/skills/modern-code-paradigm/` & Stage 2.5(b) Sequencing

### 4.1 Lean, High-Signal Workspace Skill Layout
To keep agent context consumption minimal while providing copy-pasteable patterns:
- `.agents/skills/modern-code-paradigm/SKILL.md` (`~180–220 lines`): Core philosophy ("Parse Once at the Edge, Compute Over Invariants"), Two-Zone boundary diagram, Hard Toolchain Gate Table (`GCC 13.3.0` & `Python >= 3.11`), the 7 Anti-Scar Laws + Mechanical `rg` Gate, and the Adversarial Fix Protocol.
- `.agents/skills/modern-code-paradigm/references/cpp23-patterns.md`: Ready-to-compile GCC 13.3 patterns (`JsonCursor`, `collect_vector`, private-ctor `Id<Tag, uint32_t>` + `IndexedTable` + `EventAdjacency` CSR with `const && = delete`, `PositiveRepeat` / checked arithmetic, `std::variant` + `overloaded`).
- `.agents/skills/modern-code-paradigm/references/python311-patterns.md`: Complete ~115-LOC `@cache`-compiled `parse_as` reference codec (`ContractError`, `StrictInt`, `Discriminator`, `IndexedBy`), `StrEnum` + frozen `slots` `kw_only` dataclasses, `match / case` + `assert_never` (with orthogonal-field `replace` guidance), and `ExitStack` + `BaseExceptionGroup` transactional cleanup.

### 4.2 Recommended Atomic Slice Order for Stage 2.5(b) (Zero Regressions, `< 2.0s` / `< 5.0s` Verified per Slice)
1. **Slice 0 (Floor & Primitives)**: Atomically bump `pyproject.toml` (root + sglang), Ruff `py311`, and `src/engine/CMakeLists.txt` Python floor to `3.11`; add `src/python/prologue/common/schema.py` (`parse_as`) and `src/engine/core/contracts/{codec,ids}.hpp` (`JsonCursor`, `collect_vector`, `Id`, `IndexedTable`, `overloaded`) with dedicated unit vectors in `stage1_codec_digest`. (`src/shared/cost_families.json` strictly untouched per `MF-01`!)
2. **Slice 1 (Highest-ROI Self-Contained Wins)**: Rewrite C++ `MapMembers` (`member_map.{hpp,cpp}` — pre-compiled `Expression` AST, zero per-member JSON re-parsing) + C++/Python `SGLangContract` (`adapters/sglang/contract.{hpp,cpp}` + `common/sglang_contract.py` — zero retained `StructuredValue`, `parse_as` + `StrEnum` + `IndexedBy`).
3. **Slice 2 (Template & Graph Algebraic Core)**: Upgrade `TemplateReference` & `RepeatSpec` to `std::variant`; replace `selection.cpp` `.local_document().erase(...)` with typed `RealizationKey`; eliminate `guard.cpp` `try/catch(DiagnosticError)` control flow; generalize `EventAdjacency` CSR across `reachability.cpp` and `interface.cpp`.
4. **Slice 3 (Python Release Projection, Store & ABI Lifecycle)**: Replace `host/libraries/release.py`'s 250-line raw-`dict` validator and broad `except (KeyError, ...)` with `parse_as` frozen dataclasses; upgrade `store.py` recovery wrapper with `ExitStack` + `BaseExceptionGroup`; refactor `native_callbacks.py` `PipelineSlot` (`Pending | NoBatch | Batch` selection sum + orthogonal `retired_slot`) and `native_patch.py` verifier state.
5. **Final Gate**: Verify zero warnings (`-Werror`), standalone per-header `-fsyntax-only -H`, both `-static` AArch64 ELF sizes & `readelf`, 5/5 CTests `< 2.0s`, `prologue-cli self-check` `< 5.0s`, Ruff `py311`, and fresh-process zero-Torch import isolation.
