# Stage 2.5(b) Build Task Brief (`task-build-r1.md` — Ephemeral Codex Execution)

## 1. Authoritative Specification & Mandatory Paradigm References

Execute **Stage 2.5(b)** in full (`Slices 0 → 5`) in `/home/prologue` on branch `refactor/clean-architecture` (baseline commit `1c49106` / Stage 2 functional baseline `b6fe7cc`).

Before editing any file, read in full:
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/spec.md` (**sole authoritative specification — obey every ruling in §一 and §二.1–9!**)
2. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md`
3. `/home/prologue/.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md`
4. `/home/prologue/.agents/skills/modern-code-paradigm/references/python311-boundaries.md`
5. `/home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md`
6. `/home/prologue/docs/review-contract.md` (§3.3)
7. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md` (§四: exact `01a`, `01b`, `02a`, `02b` acceptance vectors)

---

## 2. Execution Requirements (`Slices 0 → 5`)

Implement all six linkable slices (`Slice 0` through `Slice 5`) defined in `stages/stage-02.5b/spec.md` §二.9:
- **Slice 0 (Floor & Core Primitives)**:
  - Atomically align Python `>= 3.11` across `pyproject.toml:8,30` (`target-version = "py311"`), `docker/images/sglang/pyproject.toml:8`, `src/engine/CMakeLists.txt:134` (`Python3 3.11 REQUIRED`), and `README.md:7`.
  - Harden `src/engine/tests/header_audit.cmake` with `-Werror` and per-line leaf matching for `/(format|print)$` alongside `nlohmann/` and `core/legacy/`.
  - Land `src/engine/core/contracts/` C++23 boundary primitives (`collect_vector`, centralized RFC 6901 `append_json_pointer`, `Overloaded`, `JsonCursor` deleting `const StructuredValue&&` rvalue construction and exposing zero throwing `.child()`, non-throwing checked arithmetic preserving `floor_div`/`mod`/`INT64_MIN/-1`/zero-divisor & exact pointers `/repeat_count`, `/work_ns`, `/expression/divisor`, `/copy/operand_bytes`, and private-ctor `Id<Tag, Rep>` + `IndexedTable` handling empty tables safely and checking `std::in_range<Rep>` before narrowing with `const && = delete`).
  - Land consumer-only `src/engine/core/legacy/result_bridge.hpp` (`DiagnosticError`, `TemplateGap` exception wrapper, `unwrap_or_throw`).
  - Land stdlib `src/python/prologue/common/schema.py` (`@functools.cache` plan compiler verifying MRO-wide `__slots__` **and** absence of `"__dict__"` slot/descriptor, `frozen=True`, `kw_only=True` on all `f.init` fields, omitting absent defaulted fields so `default_factory` runs once, required-nullable vs. omissible distinction, exact `int`/`bool`/`Literal`/`StrEnum` + signed `int64` `OVERFLOW`, `Discriminator` $O(1)$ dispatch, duplicate set/row second-ordinal `CONFLICT`, lazy error-only RFC 6901 pointers, `index_rows`, and deterministic `to_wire`). Keep `common/io.py` single-pass fast path untouched and keep public `ErrorCode(str, Enum)` `str(...)` behavior unchanged!
- **Slice 1 (`Expression`, `MapMembers`, `02a/02b`, Sum Types)**:
  - Convert `Expression` to `Result` error channel; compile `MapMembers` ASTs & reducers once at Zone 1 (`0` `Expression::read` calls in `expand()`, returning full `MemberExpansion`), retaining immutable `MapWirePreimage` for **both** lossless `MapMembers::document()` (`DigestDomain::definition` SHA-256 invariance) **and** `same_realization` comparison (`"row.new_tokens"` vs. `["add","row.new_tokens",0]`).
  - Separate `declared_child_slots()` from proof-only `PositionMask` (`0`, closed constant comparisons, `lt(x,x)`/`eq(x,x)` folded after grammar validation while runtime `expand()` still evaluates `branch.guard`), **and distinguish `i >= 1` vs. `i >= 2` prefix holes** (`i=0->A, i>=2->B` does NOT report false `cycle`), closing all **`02a`** and **`02b`** vectors!
  - Migrate `TemplateReference` to `std::variant<LocalEventRef, ImportedSlotRef, ChildExportRef>` (`{event, child: null, imported: true}` $\to$ `ImportedSlotRef`, rejecting `child != null && imported`) and `RepeatSpec` (`FixedRepeat | SymbolicRepeat`, rejecting both keys present even if `repeat_count == 1`; `PositiveRepeat` on instantiated graphs).
- **Slice 2 (`graph/` & `selection.cpp` — `01a/01b`, `U4-SI-01`, `U4-SI-03`, `⑩ R3-ASTRA-06`)**:
  - Enforce frozen graph topology (migrating `cpu_messages.cpp` to builder) and shared CSR-backed `qualify_serial_lane` verifying consecutive same-lane `Order`/work links **and** `work_finish[order[k]] == order[k+1]` + cross-member `tail -> head` (`U4-SI-01`).
  - Implement the 2-level commutative `CandidateEval` semilattice in `selection.cpp`: intra-candidate `Disqualified > Fault > Matched(viable_alternatives)` (never promoting child ambiguity before required sibling checks [`2×0=0`], continuing partial-bind child guard/state checks when an unrelated arg overflows, preserving independent propagation of `MapMembers` dual-match `ambiguous_template /map_members/body`), inter-candidate `Ambiguous > Matched > Fault > TemplateGap` with canonical minimum `(error_name(code), pointer, detail, stable_site_key)` fault tie-break and associative `cut` reduction — closing all **`01a`** and **`01b`** vectors!
  - Keep `FamilyKey` and `RealizationKey` strictly distinct; require a shared concrete `WitnessInput{parameters, work}` (with valid unique `id`s) through `RowPacking::bind` on both sides before reporting `ambiguous_template /guard` (`U4-SI-03`); add bounded (entry + byte cap) request-local `resolve(...)` memoization (`⑩ R3-ASTRA-06`) verified by hit/miss counters and memo-on/off field-by-field parity.
- **Slice 3 (`adapters/sglang/` & Consumer Bridges — Zero Cleanroom Scars)**:
  - Migrate `adapters/sglang/`, `adapters/registry.{hpp,cpp}`, `sha256.cpp`, `contracts/serving.cpp`, and `DefinitionLoader` to `Result<T>`; wrap cleanroom `sglang::NativeActionGraphs` in a local `ActionGraphs` adapter inside `core/serving/sglang_session.cpp`; preserve row-level per-action error output in `tools/local_graphs.cpp` ("one bad, one good" writes `error` + second `graph` + `local_summary`, `rc=1`) and constructive `expert_traffic`-omitted projection in `WorkerBindings::bind`.
  - Achieve **0** cleanroom hits for `#include <(print|format)>`, `ranges::to`, `flat_map`, `throw`, `catch`, `.local_document()`, and `.members().erase` across `src/engine/core/{contracts,graph,templates}` and `src/engine/adapters`!
- **Slice 4 & Slice 5 (Python 3.11+ Full Reshape & All Gates)**:
  - Migrate `common/sglang_contract.py` (preserving the 8 historical aggregate pointers at `stage2.py:545–564` + multi-fault first-error parity and contract-scoped lexical error pointers), `common/observation.py` (rejecting booleans across literals, terms, constants, and bindings), `host/libraries/{release,store,templates,increment}.py` (`parse_as` frozen `slots` models in `release.py`, `base: str | None` + pre-journal lock-held `ExitStack` `recover()` + `BaseExceptionGroup` in `store.py` preserving post-swap selected releases, C++ sole overlap authority), `host/runtime/native.py` (`--version-json` 4 required fields + additive field tolerance when unpinned), and `sglang/{abi,shared}/` (stable `PipelineSlot` holding immutable `Pending | NoBatch | SelectedBatch(empty_sync)` + orthogonal `retired_slot` + `@property` `has_batch`/`is_empty_sync`, `reset -> slot_end -> slot_begin` `ExitStack` order, and fail-closed `native_patch.py` snapshot including mutable `kwdefaults` entries).

---

## 3. Hard Non-Negotiable Gates & Deliverable

1. **Absolute Off-Limits**: NEVER read/touch `.personal/`, `docs/note.md`, `docs/windows/`, `data/`, `third_party/sglang` working tree (`4e155ecc31af486c2878af4943a41c8378f69525`), or `src/shared/cost_families.json` (`521 B`, SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`). NEVER run `git commit` or `git push`. `0` NPU card-seconds. Always set `PYTHONDONTWRITEBYTECODE=1` (`0` `.pyc`/`__pycache__`).
2. **Verification & Receipt**:
   - Build Release in `/home/prologue/build/clean-stage2` inside offline `prologue-modeling:ubuntu24.04` (`--network none`) with GCC 13.3 `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` (0 warnings).
   - Pass per-header & per-TU cleanroom audits, standalone consumer links, UID `65534` link-failure preservation, real repo-root `--network none --target sglang-patched` check if Docker files touched, `0555` `-static` AArch64 ELFs (`0 PT_INTERP / 0 DT_NEEDED`, `(1,1,1,0)` asset byte occurrences, exact byte deltas vs. v5 `6,230,008 B` / `4,943,120 B`), compiled C++ tests `< 2.0 s`, `ctest --parallel 5` **`5/5 < 2.0 s`** (keep combinatorial micro-vectors inside fast C++ test binaries / in-process Python to protect the `< 2.0 s` wall clock!), installed `prologue-cli self-check < 5.0 s`, Python `3.11.15` & `3.12.3` verification, bare-host openEuler 22.03 static ELF smoke, Ruff `py311`, portable zero-Torch import check, and cleanroom `rg` smell scan.
   - Write full measured evidence to `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/build-receipt.md`.
