# Stage 2.5(a) Brief — Independent GIPSim Study & Modern C++23 / Python 3.11+ Engineering Paradigm Synthesis

## 1. Mission & Context

Before advancing to Stage 3, we are executing a three-part architectural elevation (**Stage 2.5(a) → Stage 2.5(b) → Stage 2.5(c)**) to eliminate imperative defensive-programming bloat ("scar tissue") across Prologue and establish an ultra-clean, reusable **Modern C++23 & Python 3.11+ Engineering Paradigm Skill** (written in **English** so it can be reused as a portable workspace skill across stages and projects).

- **Reference C++23 Codebase on Local Disk (Read Every File)**:
  - `/tmp/gipsim-study` — complete checkout of `https://github.com/USTC-ADA/gipsim` (31 files: `CMakeLists.txt`, `src/gipsim.cpp`, `include/common/*`, `include/interface/*`, `include/gipsim/*`, `include/modules/*`).
- **Target Codebase Under Audit (Read-Only Inspection)**:
  - Prologue's Stage 1 & Stage 2 C++23 modules: `/home/prologue/src/engine/core/{contracts,graph,templates}/`, `/home/prologue/src/engine/adapters/sglang/` (compiled with `GCC 13.3.0 -std=c++23` into `-static` AArch64 ELFs; note that GCC 13 supports `std::expected` monadic ops, `std::variant`, `concepts`/`requires`, `operator<=>`, `std::span`, `views::enumerate`/`views::zip`/`ranges::to`, `consteval`, `source_location`, `std::unreachable()`, `0uz`, `std::println`/`std::format`, while C++23 `deducing this` requires GCC 14 and must NOT be assumed).
  - Prologue's Python modules: `/home/prologue/src/python/prologue/{common,host,workers,integrations}/` (runtime baseline being elevated to **Python >= 3.11**: `3.11.15` in SGLang/Control/Collector images and `3.12.3` in Modeling/Host image — unlocking `@dataclass(frozen=True, slots=True, kw_only=True)`, `match / case`, `typing.assert_never`, `typing.Self`, `enum.StrEnum`, `Annotated`, `Protocol`, `contextlib.ExitStack`, `ExceptionGroup` / `except*`; do NOT require Python 3.12-only `type X = ...` syntax).

---

## 2. Two-Step Execution Protocol for the 4 Heterogeneous Planners

### Phase 1: Blind Independent Study & English Treatise (No Cross-Reading)
Each planner (`planner-neon`, `planner-carbon`, `planner-sol`, `planner-astra`) independently studies all files in `/tmp/gipsim-study` AND audits concrete defensive anti-patterns in Prologue's current Stage 1/2 C++ & Python code, then writes a **100% English** engineering paradigm document:
- `planner-neon` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5a/paradigm-neon.md`
- `planner-carbon` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5a/paradigm-carbon.md`
- `planner-sol` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5a/paradigm-sol.md`
- `planner-astra` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5a/paradigm-astra.md`

Each `paradigm-*.md` MUST cover five concrete pillars (with exact `file:line` citations from both `gipsim` and `prologue`, plus compilable/runnable Before vs. After idioms):
1. **Distilling GIPSim's C++23 Design Essence**:
   - How `gipsim` achieves zero defensive clutter in its hot simulation/domain kernels: IIFE + Ranges pipelines (`views::iota` / `enumerate` / `zip` / `transform` / `ranges::fold_left` / `ranges::to`) initializing **`const` immutable members** once at construction (`o3.hpp`, `input.hpp`, `lru_cache.hpp`);
   - Compile-time interface & capability gating via `concept` and `requires` clauses (`trace_like` in `interface/trace.hpp`, order-gated methods & integral/FP specialization in `common/moment_accumulator.hpp`, pointer/alignment constraints in `common/pointer.hpp`);
   - Cache-friendly flat/arena memory layout + trailing arrays exposed as `std::span<const T> noexcept` (`common/ir.hpp`) instead of nested heap-allocated `std::vector<std::vector<...>>` / `std::map`;
   - Compile-time checked `consteval` format strings + `std::source_location` (`common/log.hpp`), fold-expression + CTAD declarative parsers (`common/argument_parser.hpp`), `0uz` & domain literals (`common/literal.hpp`), `[[likely]]`/`[[unlikely]]`, `noexcept`, and `std::unreachable()`.
2. **Adapting GIPSim to Long-Lived Daemon & Multi-Boundary Systems (The C++23 Architecture)**:
   - Unlike batch-only `gipsim` (`logger.fatal() -> abort()`), Prologue runs resident servers and structured CLI tools that must return `Diagnostic` errors on malformed external input without crashing.
   - Define the exact two-zone C++23 architecture:
     - **Zone 1 — Narrow Monadic Codec Boundary (`Result<T> = std::expected<T, Diagnostic>`)**: Declarative field/table extraction using `.and_then()` / `.transform()` / `.transform_error()`, zero exceptions for expected input errors, producing **Constructed-Valid** domain types via private constructors + static `parse(...) -> Result<T>` factories.
     - **Zone 2 — Pure GIPSim-Style Invariant Core (`const`, `noexcept`, Algebraic Types)**: Zero `throw`, zero redundant bounds checks; illegal states made unrepresentable at compile time via **`std::variant` + `overloaded`**, **strong opaque IDs (`Id<Tag, uint32_t>`)**, and **`IndexedTable<Id, T>` / `std::span<const T>`**.
3. **The Modern Python 3.11+ Counterpart (Eradicating Raw-`dict` Defensive Soup)**:
   - Concrete design of a lightweight (~80–120 LOC, zero external dependency) declarative type-annotation schema codec (`parse_as(Model, raw)`) leveraging `@dataclass(frozen=True, slots=True, kw_only=True)`, `Annotated` validators (`StrictInt` rejecting `bool`, `NonNegInt`, `NonEmptyStr`, `Sha256Hex`), `Literal`, `frozenset`/`tuple`, and `enum.StrEnum`;
   - Algebraic sum types via unions of frozen `slots` dataclasses dispatched with **`match / case` + `typing.assert_never`**;
   - Structural interfaces via `typing.Protocol` + `Self`, deterministic transactional rollback via `contextlib.ExitStack`, and structured concurrency cleanup via `ExceptionGroup` / `except*`.
4. **Codex Behavioral Guardrails ("Channeling Codex's Rigor Without Its Defensive Scars")**:
   - Diagnose the exact failure mode observed in Codex-authored iterative patches: when adversarial tests expose an edge case, Codex tends to keep loose data structures (raw `dict`s, multi-boolean/optional structs, raw `size_t` indices) and spray imperative `if not isinstance(...)` / `if type(x) is not int` / `if (...) throw` guards deep inside algorithmic functions.
   - Formulate **explicit, enforceable rules & smell triggers** (e.g., banning raw `dict` domain passing, banning `bool`+`optional` pseudo-unions, banning ad-hoc deep-function type guards when a boundary codec or sum type solves the root cause) so Codex's exceptional thoroughness is forced into **type-level & boundary-level solutions**.
5. **Concrete Rewrite Mapping for Prologue Stage 1 & Stage 2 (Preview for Stage 2.5(b))**:
   - Pinpoint the top high-leverage transformation targets in `core/contracts/`, `core/graph/`, `core/templates/` (`validation.cpp`, `selection.cpp`, `interface.cpp`, `bindings.cpp`, `instance.cpp`), `adapters/sglang/`, `common/sglang_contract.py`, `host/libraries/release.py`, and `sglang/abi/`.

### Phase 2: Cross-Review & Synthesis Notes
- The 4th planner to finish Phase 1 wakes all 4 planners (`@planner-neon @planner-carbon @planner-sol @planner-astra`) to cross-read all 4 `paradigm-*.md` files and write concise English synthesis/critique notes (`stages/stage-02.5a/synthesis-{neon,carbon,sol,astra}.md`) identifying the strongest idioms from each peer and resolving any tension (e.g., GCC 13.3 support boundaries, `<2.0s` / `<5.0s` CTest speed, binary size, zero external Python runtime dependencies).
- The 4th planner to finish Phase 2 wakes `@coordinator` (`[stage-2.5a-ready]`) so `coordinator` merges the best of all 4 into the canonical reusable English Workspace Skill (`.agents/skills/modern-code-paradigm/SKILL.md` + `references/*.md`) and updates `docs/review-contract.md`.

## 3. Strict Non-Interference Rules
- **Read-Only on Production Source**: Do NOT edit any file under `src/`, `docker/`, `example/`, `CMakeLists.txt`, or `pyproject.toml` during Stage 2.5(a) (Stage 2 R3 review/closeout is completing concurrently).
- **Off-Limits**: Never read or touch `.personal/`, `docs/note.md`, `docs/windows/`, `third_party/sglang` working tree, or `data/`.
- **Board Hygiene**: Do NOT prefix `coordinator`, `builder-sol`, or `reviewer-*` with `@` in intermediate posts; only wake `@coordinator` once all 4 `paradigm-*.md` AND all 4 `synthesis-*.md` are on disk.
