# Stage 2.5(b) Brief — Full Modern Paradigm Refactoring of Stage 1 & Stage 2 (`modern-code-paradigm` v1.0)

## 1. Mission & Mandatory Baseline

With Stage 2 sealed at commit `b6fe7cc` and the reusable English Workspace Skill published at [`.agents/skills/modern-code-paradigm/SKILL.md`](../../../../.agents/skills/modern-code-paradigm/SKILL.md) (plus `docs/review-contract.md` §3.3), **Stage 2.5(b)** executes a **full, deep architectural & code-quality refactoring of Stage 1 and Stage 2** to eradicate imperative defensive boilerplate ("scar tissue") and elevate both C++23 (`GCC 13.3.0`) and Python (`>= 3.11`) modules to exemplar algebraic, GIPSim-inspired quality — **before** writing a single line of Stage 3.

### Mandatory Reading Before Planning
1. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md`
2. `/home/prologue/.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md`
3. `/home/prologue/.agents/skills/modern-code-paradigm/references/python311-boundaries.md`
4. `/home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md`
5. `/home/prologue/docs/review-contract.md` (§3.3)
6. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/verdict.md` & `review-debate-r5.md` (§四: mandatory `01a`, `01b`, `02a`, `02b` acceptance vectors)

---

## 2. Exact Scope of Stage 2.5(b)

### A. Step 0 — Atomic Python `>= 3.11` Floor Alignment & Core Paradigm Primitives
1. **Python `>= 3.11` Floor**: Atomically align `pyproject.toml:8,30` (`requires-python = ">=3.11"`, Ruff `target-version = "py311"`), `docker/images/sglang/pyproject.toml:8`, `src/engine/CMakeLists.txt:134` (`Python3 3.11 REQUIRED`), and update bare-host openEuler smoke policy so static C++ ELFs smoke on bare host (`glibc 2.34`) while Python CLI/tests run on the supported 3.11.15 / 3.12.3 runtimes.
2. **Foundational Primitives (Minimal, Zero Over-Engineering)**:
   - **C++23 (`src/engine/core/contracts/`)**: `collect_vector` (`ranges::to` replacement on GCC 13.3), centralized RFC 6901 `append_json_pointer`, `Overloaded`, non-throwing `JsonCursor` / closed-record field readers (deleting rvalue owner borrows, zero throwing `.child()`), `PositiveRepeat` / non-throwing checked arithmetic helpers returning `Result<std::int64_t>`, and private-constructor `Id<Tag, Rep>` + `IndexedTable<Key, T>` (`std::in_range<Rep>` verified before narrowing, `const && = delete`).
   - **Python 3.11+ (`src/python/prologue/common/schema.py`)**: Zero-dependency `@functools.cache`-compiled `parse_as(Model, raw, pointer="")` + `index_rows` + explicit `to_wire` serializer (enforcing MRO-wide `__slots__`, `frozen=True`, `kw_only=True`, `f.init` filtering, required-nullable vs. omissible fields, `type(v) is int` + `int64` `OVERFLOW`, `Discriminator` $O(1)$ tag dispatch, `StrEnum`, and direct `ContractError` emission).

### B. C++23 Full Cleanroom Refactoring (`contracts/`, `graph/`, `templates/`, `adapters/sglang/`)
1. **Eradicate Zone 2 Exceptions & Symptom-Site `try/catch` (`Law 4` + Mandatory Closure of `R5-SPLIT-01` `01a`/`01b`)**:
   - Eliminate `throw std::invalid_argument`, `throw DiagnosticError`, and `try { ... } catch (const DiagnosticError &)` control flow across `contracts/`, `graph/`, `templates/`, and `adapters/sglang/` (providing thin compatibility wrappers only if legacy Stage 3–5 callers in `serving/`/`performance/`/`tools/` still expect exceptions until Stages 3 & 5).
   - **Crucially in `selection.cpp`**: Replace exception-throwing candidate evaluation with an explicit **non-throwing candidate evaluation semilattice** (`Disqualified` / `Matched(Candidate)` / `Fault(Diagnostic)`) so definite guard disqualification within a candidate algebraically dominates arithmetic/copy `overflow` **regardless of fixed-child vs. mapped-member vs. sibling evaluation order**, closing **all four `01a` and `01b` vectors** cleanly without a single `try/catch` scar!
   - Replace `.local_document()` / `.document()` + `.members().erase(...)` round-trip equality hacks in `selection.cpp` with explicit typed projection/key structs (`FamilyKey` / `RealizationKey`), and evaluate clean typed memoization for `⑩ R3-ASTRA-06` and witness diagnostics for `U4-SI-03`.
2. **Zone 1 AST Retention, Algebraic Sum Types & GIPSim-Style Immutable Tables (`Law 1, 2, 3` + Mandatory Closure of `R5-SPLIT-02` `02a`/`02b` & `U4-SI-01`)**:
   - **`MapMembers` (`member_map.{hpp,cpp}`)**: Retain compiled `Expression` ASTs and resolved reducer/branch metadata once in `MapMembers::read` (zero per-member `Expression::read` re-parsing during `expand`, while preserving `document()` wire serialization), **and** fold closed constant comparisons & scalar self-contradictions (`0`, `eq(0,1)`, `lt(x,x)`) at Zone 1 / frontier construction so dead emit/skip branches never pollute `interface.cpp`'s `O(|B|)` position masks — closing **all `02a` and `02b` vectors** without any general SMT solver!
   - **Sum Types**: Upgrade `TemplateReference` (`LocalEventRef | ImportedSlotRef | ChildExportRef`, preserving mapped-child edge-role qualification), `RepeatSpec` (`FixedRepeat | SymbolicRepeat`, rejecting wire records that specify both), and multi-flag structs into closed `std::variant`s with exhaustive `Overloaded` visitors.
   - **Strong IDs & Contiguous CSR Reuse**: Reuse/extend `EventAdjacency` (`core/graph/dependency_order.hpp`) and owner-scoped `EventId`/`ResourceId`/`ScopeId` across `graph/` (`reachability.cpp`, `graph.cpp`, `projection.cpp`) and `templates/` (`interface.cpp`, `validation.cpp`, `bindings.cpp`, `instance.cpp`), including clean serial-lane internal chain validation (`U4-SI-01`), eliminating per-child `*parent.work` deep copies in `instance.cpp`, and parsing `adapters/sglang/contract.{hpp,cpp}` into immutable sorted tables without retaining raw `StructuredValue` DOMs.

### C. Python 3.11+ Full Refactoring (`common/`, `host/libraries/`, `host/runtime/`, `sglang/{abi,shared}/`)
1. **`common/` (`sglang_contract.py`, `observation.py`, `diagnostic.py`, `io.py`)**:
   - Migrate `sglang_contract.py` onto `schema.py` (`parse_as` + `StrEnum` + `index_rows`), eliminating ad-hoc `_fields`/`_require`/`_index` dict soup while keeping 100% diagnostic code & RFC 6901 pointer parity with C++. Fix `isinstance(expression, int)` bool-acceptance in `observation.py`.
2. **`host/libraries/` (`release.py`, `store.py`, `templates.py`) & `host/runtime/native.py`**:
   - Replace `release.py`'s 250-line raw-`dict` validator and banned `except (KeyError, IndexError, AttributeError, TypeError):` wrapper with `parse_as` frozen `slots` dataclasses while keeping C++ `sglang::read_library` as the sole overlap semantic authority and preserving canonical content digests.
   - Upgrade `store.py` transactional publication cleanup to `ExitStack` + `BaseExceptionGroup` wrapping lock-held, journal-aware `recover()` (never unconditional `rmtree(candidate)` after pointer swap!).
3. **`integrations/frameworks/sglang/{abi,shared}/` (`native_callbacks.py`, `native_patch.py`, `hooks.py`, `calls.py`)**:
   - Refactor `PipelineSlot` (`native_callbacks.py`) to separate the `Selection = Pending | NoBatch | SelectedBatch` sum type (`match / case` + `assert_never`) from orthogonal `retired_slot: int | None`, preserving exact `slot_end` / `ContextVar` unwind ordering when `slot_begin` raises.
   - Encapsulate `native_patch.py` verifier state cleanly while preserving the process-wide fail-closed ABI latch and `O(1)` callable/default/signature snapshot semantics.

---

## 3. Hard Non-Negotiable Constraints
- **Frozen Assets**: `src/shared/cost_families.json` (`521 B`, SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`) and `third_party/sglang` (`4e155ecc31af486c2878af4943a41c8378f69525`) MUST remain 100% untouched.
- **Stage Boundaries**: Do NOT start Stage 3 (`serving/` resident protocol), Stage 4 (`probes/`), Stage 5 (`performance/` cost fitting), or Stage 6 (`verification/` rewrite); keep compatibility shims narrow and explicit at Stage 2 $\leftrightarrow$ Stage 3/5 boundaries.
- **Gates**: GCC 13.3 `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` zero warnings, standalone header & cleanroom TU isolation (`0 <nlohmann/`, `0 core/legacy/`, `0 <print>`, `0 <format>` in headers), dual `0555` `-static` AArch64 ELFs (`(1,1,1,0)` byte occurrences, measured binary delta), 5/5 CTests `< 2.0 s`, `prologue-cli self-check` `< 5.0 s`, Ruff `py311` clean, portable entry-point zero-Torch import check green, `0` NPU card-seconds.

---

## 4. Two-Phase Planning Protocol for the 4 Planners
1. **Phase 1 (Blind Independent Architecture & Slice Plans)**:
   - Write concrete, file-by-file refactoring plans (`stages/stage-02.5b/plan-{neon,carbon,sol,astra}.md`) specifying exact C++23 & Python 3.11+ type signatures, compatibility seams with untouched Stage 3/5 TUs, slice ordering, and test oracles for `01a/01b/02a/02b`.
   - The 4th finisher wakes all 4 planners (`@planner-neon @planner-carbon @planner-sol @planner-astra`) for Phase 2.
2. **Phase 2 (4-Way Cross-Critique)**:
   - Cross-check all 4 plans for subtle ABI/digest/lifetime/diagnostic regressions or hidden defensive bloat, writing `stages/stage-02.5b/critique-by-{neon,carbon,sol,astra}.md`.
   - The 4th finisher wakes `@coordinator` (`[stage-2.5b-plans-ready]`) to issue authoritative `stages/stage-02.5b/spec.md` for `builder-sol`!
