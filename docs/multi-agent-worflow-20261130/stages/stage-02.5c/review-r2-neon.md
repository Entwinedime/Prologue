# Stage 2.5(c) Round 2 Independent Full-Depth Audit (`r-neon-25c2`)

- **Reviewer**: `r-neon-25c2` (Principle, Deep-Module & Paradigm Prosecutor)
- **Branch / Commit**: `refactor/clean-architecture` (`HEAD` `1c49106` + Wave 1 & Wave 2 working tree)
- **Date**: 2026-12-02
- **Primary Depth Ownership**: `MF-25C-01..05` (C++23 module depth, 8 B `Diagnostic` + `SelectionGap`, cleanroom safety/narrowing/projections, `MapMembers` AST + concrete-prefix witness, `TemplateSelection` qualification/lattice/semilattice/memo) and `MF-25C-11` (`modern-code-paradigm` v2.0 + `docs/review-contract.md` §3.3), plus full-tree verification of `MF-25C-06..10`.

## Top-Line Verdict

**`HOLD` — `Must Fix: 2`** (`Should Improve: 2`, `Note: 2`).

10 of 11 Round 1 rulings (`MF-25C-01..04`, `MF-25C-06..11`) are genuinely closed from first principles with clean architecture, strong invariants, and solid verification. **`MF-25C-05` is PARTIAL**: two concrete, empirically reproduced correctness bugs (`D5`, Broken) remain in `src/engine/core/templates/selection.cpp` where (1) a rejected candidate leaks `map_ambiguity` and kills valid matching siblings, and (2) a frame's own guard `Fault` is not gated before descending into children, `map_members`, and geometry — silently erasing bound guard faults, fabricating `QualifiedCaller` cuts, overwriting diagnostics, and leaking `map_ambiguity`. Both are confirmed on 100% `TemplateLibrary::read`-validated libraries via read-only probes against the built Release static archives and admit minimal, surgical (~8-line) fixes plus regression tests.

---

## 1. Round 1 Ruling Closure Matrix (`MF-25C-01` .. `MF-25C-11`)

| Ruling | Status | First-Principles Assessment & Evidence |
| :--- | :---: | :--- |
| **`MF-25C-01`** | **CLOSED** | `indexed_table.hpp` and `collect_vector.hpp` deleted; 4-line `Overloaded` relocated to `src/engine/core/contracts/diagnostic.hpp:54-57`; orphaned self-test removed from `stage1_contracts.cpp`. Full-tree scan confirms all 6 remaining `core/contracts/*.hpp` headers have production consumers (`checked_duration.hpp`: 16, `diagnostic.hpp`: 7, `expression.hpp`: 8, `json.hpp`: 47, `serving.hpp`: 13, `sha256.hpp`: 5). |
| **`MF-25C-02`** | **CLOSED** | `Diagnostic` boxed into `std::unique_ptr<const Payload>` (`diagnostic.hpp` + `diagnostic.cpp`) with `static_assert(sizeof(Diagnostic) == sizeof(void *))` and `static_assert(sizeof(Result<std::int64_t>) <= 16)`, out-of-line cloning copy ctor/assign, `noexcept` moves, safe moved-from accessors. `ErrorCode::template_gap` deleted; `SelectionGap` routed strictly in the value domain (`SelectionOutcome<T> = std::variant<T, SelectionGap>`) across `selection`, `library`, `sglang::templates/actions`, bridged to `TemplateGap` only at `core/legacy/result_bridge.hpp`, `local_graphs.cpp`, `sglang_session.cpp`, `commands.cpp`. `read_record` deleted; `JsonCursor::read<T>` has `extern template` declarations (`json.hpp:280-299`) + explicit instantiations (`json.cpp:373-393`) for 10 types × 2 overloads; giant recursive generic lambdas in `bindings.cpp:144` and `interface.cpp:166` replaced by local structs with private methods. |
| **`MF-25C-03`** | **CLOSED** | Cleanroom scan shows **0** `throw`/`try`/`catch`, **0** `<format>`/`<print>`/`nlohmann`/`core/legacy` leaks, **0** `.local_document()`/`.members().erase`. Every remaining `.at()`/`.get<`/`std::get<` in `core/` and `adapters/` was audited in context and is guarded by prior validation (`WireIds::read`, `require_fields`, `GraphInstantiation::initialize`, `PackingSlices::read`, or internal table invariants). `StructuredValue` constrains implicit integer ctor to `digits <= 63`, `= delete`s unsigned `> 63`, adds `checked_integer`, and constrains `get<T>()` to non-integral / `bool` / `int64_t`. All `__builtin_*_overflow` destinations are initialized (`checked_duration.hpp`, `member_map.cpp`, `guard.cpp`). `adapters/sglang/contract.cpp` caches `raw_sha256`, `shared_digest`, `identity` in `loaded()`. Domain serialize-then-strip `without_fields` replaced by `StateSlot::slot_document()`, `CommunicationGroup::document(bool)`, `TemplateDefinition::graph_document()`, `target == lane` (`local.cpp:71`), direct `agreements` (`local.cpp:260`), and `StateBindings::operator<=> = default` (`validation.cpp:346`). Remaining 14 `without_fields` calls operate solely on raw wire/passthrough JSON maps (`library.cpp`, `production.cpp`, `adapters/sglang/{templates,workers,actions}.cpp`). |
| **`MF-25C-04`** | **CLOSED** | All 12 wire-JSON pattern checks deleted from `member_map.cpp`. `classify_positions` (`member_map.cpp:30-56`) + `Expression::{index_threshold_predicate,never_true}` (`expression.cpp:201-222`) are mathematically sound: constant guards evaluate checked; pure threshold predicates over `index` sample `{0, 1, 2, 3} ∪ {c-1, c, c+1 | c >= 2}` (overflow-safe at `INT64_MAX`) and set `exact = (possible & excluded) == 0`; any `row.*`, non-threshold expression, or fault conservatively sets `exact = false`. Cold-path `concrete_cycle` (`interface.cpp:454-539`) is bounded (`limit = 64`), replays length-`1..3` concrete admitted prefixes through `library_.witness_members` (binding, guard, child recursion, geometry, unique `expand`, serial lanes) + `append` cycle check, emitting `ErrorCode::cycle /causality` only on a concrete admitted witness and degrading conservatively to `ErrorCode::unproven_template /map_members/body` otherwise. Verified by `stage2_templates.cpp:521-536` (`[skip@0, 1@1, 0@>=2]` → `cycle`; `[1@1, 0@>=2]` and `MF-04` overlapping fixture → `unproven_template`). |
| **`MF-25C-05`** | **PARTIAL** | Dynamic repeat/copy/packing qualification (`qualify_geometry`, `FrameProof`), strict bound-fault guard lattice (`Expression::evaluate_conjuncts` + `join_guard` shared by `evaluate_checked` and `TemplateGuard`), unified `query()` / `evaluate_request()`, orthogonal `FrameChoice` (`MatchState` + `child_ambiguity` + `fault` + `map_ambiguity` + full semantic `Cuts`), and pointer-elided lazy-growing `MemoSite` (`128` entries / `512 KiB`, `retained_bytes == 0` when empty) are largely well built — **HOWEVER, two confirmed `Must Fix` defects remain in `selection.cpp`** (`MF-25C-R2-01` and `MF-25C-R2-02` below). |
| **`MF-25C-06`** | **CLOSED** | `schema.py` deletes `schema is object`, adds closed recursive `JsonValue` (exact types, int64, finite binary64, NUL/surrogate/depth/node checks, immutable tuples + `MappingProxyType`) and `OpaqueJson`, enforces unknown → required (declaration order) → values, restricts `allow_extra` to root envelopes, fixes `to_wire`, and preserves `ErrorCode(str, Enum)`. `_canonical.py` performs single-pass leaf encoding cleanly breaking circular import. `sglang_contract.py` freezes `bytes(raw)`, caches `raw_sha256`/`shared_digest`/`identity`, uses `StrEnum` + typed dataclasses with per-row `check_record` precedence matching C++ across all 14 negative vectors + valid declaration. |
| **`MF-25C-07`** | **CLOSED** | `native_patch.py:activation()` latches `remember_failure(error)` and bare-`raise`s preserving original traceback; `raise_if_failed()` separates latched `UNSUPPORTED_ABI` from unexpected `ActivationFailed`; expected foreign failures translated only at owning ops (`import_native`, `origin_path`, `patched_source_root`, `native_function`). `hooks.py` groups teardown errors with `BaseExceptionGroup`, checks read-only property descriptor before `setattr`, and restricts `except Exception` strictly to foreign third-party hooks (`hooks.py:104`, never Prologue targets). `patch_4e155ecc.py` stages atomically in `path.parent` (`fchmod`, `fsync`, `os.replace`, parent `fsync`) with `timeout=10` on `git`. All 9 broad catches in `verification/` narrowed to `(OSError, ValueError)` with owned ingress validation (`require_graph`, `read_facts`, `TraceReader.worker`, `_read_layouts`, `PredictionSeal.read`). |
| **`MF-25C-08`** | **CLOSED** | `io.py` adds `fsync_directory` and bottom-up `fsync_tree`. `store.py` syncs created ancestors, runs `fsync_tree(candidate)` before swapping `current.json`, syncs root after swap, and under lock in `recover()` retains selected generation, retries `fsync_directory(self.root)`, and syncs parent after `rmtree` and `journal.unlink()`. `release.py:LibraryRelease.publish` syncs staged tree, renames, and syncs destination and source parents; typed schemas cover legacy, split, and addressed publication formats without double round-trips. `templates.py` deletes `_Initialization` no-op. `increment.py` rejects duplicate query digests (`CONFLICT /queries/<i>`) and strictly validates `_UntriggeredAnswer` (including rejecting explicit `"detail": null` while allowing omitted `detail`). |
| **`MF-25C-09`** | **CLOSED** | `native.py:_slot()` uses `os.lstat` + `os.link(follow_symlinks=False)` + single post-link `LOCK_SH` + `_identity(pinned)` check (retaining full copy fallback on `EXDEV`/`EACCES`/`EPERM`), deletes dead Python 3.10 `_digest`. Single-pass `_canonical.py`, batched multi-file `stage2_sglang_consumer`, and independent fixture parallelism bring read-only Python 3.12 suite timings to `1.148s` (`codec_digest`), `1.291s` (`graph_trace`), `1.163s` (`native_runner`), `1.389s` (`template_closure`), `1.303s` (`sglang_contract`), well under the `<1.65s` target and `<2.0s` ceiling. |
| **`MF-25C-10`** | **CLOSED** | Zero-dependency seeded PBTs (`pbt_seed.hpp`, `PROLOGUE_PBT_SEED`, independent oracles) verified in `stage1_contracts.cpp`, `stage2_templates.cpp`, `stage1.py`, `stage2.py`: JSON/SHA chunk splits + Release narrowing (`stage1_contracts_test`: `0.031s`), 48 seeded 3-candidate selection triples × 6 permutations + duplicates + groupings (`stage2_templates_consumer`: `0.440s`), DAG reachability vs Floyd–Warshall + coarsening conservation over `edges ∪ work`, 48 specializations + malformed native boundary tests, 80 cross-language codec trees + all 11 digest domains (`stage1.py`), 24 slot/schema/receipt/durability fault-injection cases (`stage2.py`). *(Note: PBT-2's candidate generator did not combine fixed-child rejection or root guard fault with `map_members` on the same candidate, which is why `MF-25C-R2-01` and `MF-25C-R2-02` escaped detection.)* |
| **`MF-25C-11`** | **CLOSED** | `modern-code-paradigm/SKILL.md` (`Revision: 2.0`, Laws 1–9), all 4 `references/` (`cpp23-boundaries.md`, `python311-boundaries.md`, `codex-guardrails-and-gates.md`, `algebraic-verification.md`), and `docs/review-contract.md` §3.3 (4 clauses mapped strictly to `D4`, `D5/D6`, `D7/D8`, `D9`, zero `D10`) are internally coherent, accurate against GCC 13.3 + Python 3.11+ empirical behavior, free of `from __future__ import annotations` / single-adapter `Protocol` contradictions, and directly actionable. |

---

## 2. `Must Fix` Findings (`2`)

### `MF-25C-R2-01` (`D5` Broken · `MF-25C-05`) — Rejected candidate leaks `map_ambiguity` and defeats valid matching siblings

- **Locations**:
  - `src/engine/core/templates/selection.cpp:757-772` (`CandidateEval::finish`)
  - `src/engine/core/templates/selection.cpp:1107-1117` (`FrameSelection::evaluate`)
- **Root Cause**:
  In `CandidateEval::finish` (`selection.cpp:759-770`):
  ```cpp
  FrameChoice result;
  result.map_ambiguity = std::move(map_ambiguity);
  if (!cuts.paths.empty()) result.cuts = std::move(cuts);
  else {
      result.fault = std::move(fault);
      if (!result.fault) result.child_ambiguity = std::move(ambiguity);
      ...
  }
  ```
  `result.map_ambiguity` is exported **outside** `if (!cuts.paths.empty())`, unlike `fault` and `child_ambiguity` which are properly suppressed whenever the candidate is rejected (`!cuts.paths.empty()`). Simultaneously, `FrameSelection::evaluate` (`selection.cpp:1107`) calls `qualify_members(...)` unconditionally even after fixed children (`selection.cpp:1064-1105`) have already rejected the candidate (`!eval.cuts.paths.empty()`).

  Because `validation.cpp:174-176` permits a root definition with `empty_members_no_effects == false` to hold both fixed children and `map_members` (exercised in `stage2_templates.cpp:831`), and `member_map.cpp:37-38` permits overlapping `row.*` branch guards (`exact = false`) whose runtime ambiguity is resolved by `expand()`, a **non-matching** candidate `P1` whose fixed child `C0` fails its guard still evaluates `map_members`, populates `eval.map_ambiguity`, exports it onto `FrameChoice`, and at `selection.cpp:1196` aborts the entire `select_result` / `query` call with `ErrorCode::ambiguous_template /map_members/body` — **killing a valid matching sibling `P2`** (or turning a `SelectionGap` into a spurious `ambiguous_template` error).

- **Empirical Reproduction** (compiled against read-only `build/clean-stage2/src/engine/libprologue_{templates,graph,contracts}.a` + `libyyjson.a` inside `--runtime runc --network none` `prologue-modeling:ubuntu24.04`; every fixture passed `TemplateLibrary::read(lib.document())` with `ok=1`):
  - **Fixture**: Root `P1` has fixed child `C0` (guard `["eq", "width", 999]`, `False` at `width = 4`) + `map_members` with two overlapping `row.*` skip branches (`["eq", "row.new_tokens", 1]` and `["le", 1, "row.new_tokens"]`); sibling root `P2` is a clean leaf matching `width = 4`. Input `work = {"members": [{"id": "r0", "context_tokens": 0, "new_tokens": 1}]}`.
  - **Probe 1a (`P1` alone)**:
    `[Probe 1a (P1 alone, C0 guard=False + overlapping map_members)] ERROR code=ambiguous_template pointer=/map_members/body detail=multiple member branches apply`
    *(Expected: `SelectionGap` with `status="unmatched_conditions"` and cut at child `C0`.)*
  - **Probe 1b (`P1` + valid sibling `P2`)**:
    `[Probe 1b (P1 rejected via C0 + valid sibling P2)] ERROR code=ambiguous_template pointer=/map_members/body detail=multiple member branches apply`
    `[Probe 1b query] ok=0 ambiguous_template /map_members/body multiple member branches apply`
    *(Expected: `MATCH` selecting valid sibling `P2` / `query` returning `{"status":"covered"}`.)*
  - **Probe 1c (Control — identical `["eq", "width", 999]` guard moved from `C0` to `P1` root)**:
    `[Probe 1c Control (P1 rejected at root + valid sibling P2)] MATCH def=0 site=valid_sibling`
    *(Demonstrates the direct semantic inconsistency between rejecting a candidate at its root guard vs. its fixed child guard.)*

- **Minimal Clean Fix**:
  1. At `selection.cpp:1107`, gate `map_members` evaluation on the candidate still being non-rejected:
     `if (body.map_members && eval.cuts.paths.empty())`
  2. In `CandidateEval::finish` (`selection.cpp:759-770`), move `map_ambiguity` inside the `else` (`cuts.paths.empty()`) branch alongside `child_ambiguity` (and gate `UniqueMatch` on `!result.map_ambiguity`):
     ```cpp
     FrameChoice result;
     if (!cuts.paths.empty()) result.cuts = std::move(cuts);
     else {
         result.fault = std::move(fault);
         if (!result.fault) {
             result.child_ambiguity = std::move(ambiguity);
             result.map_ambiguity = std::move(map_ambiguity);
         }
         if (!result.fault && !result.child_ambiguity && !result.map_ambiguity && proof) {
             ...
         }
     }
     ```
     *(Preserves `stage2_templates.cpp:1305` triple #5 `{plain, map, overflow}`, where `map` is a separate non-rejected, non-faulting root candidate whose `map_ambiguity` merges independently via `FrameChoice::merge`.)*
  3. Add regression tests in `stage2_templates.cpp` covering Probes 1a and 1b.

---

### `MF-25C-R2-02` (`D5` Broken · `MF-25C-05`) — Frame's own guard `Fault` is not gated before entering body/children/geometry, erasing bound guard faults, fabricating `QualifiedCaller` cuts, overwriting diagnostics, and leaking `map_ambiguity`

- **Locations**:
  - `src/engine/core/templates/selection.cpp:1047-1059` (`FrameSelection::evaluate`)
  - `src/engine/core/templates/selection.cpp:805-814` (`qualify_members`)
- **Root Cause**:
  In `FrameSelection::evaluate` (`selection.cpp:1047-1059`):
  ```cpp
  const auto guard = candidate.guard->evaluate_partial(*parameters, arguments.unavailable);
  if (guard == GuardTruth::False)
      reject(eval.cuts, Rejection::Guard, *parameters, {{"guard", candidate.guard->document()}});
  else if (!guard) minimize(eval.fault, {guard.error(), source.site});
  if (arguments.fault) minimize(eval.fault, *arguments.fault);
  ...
  if (eval.cuts.paths.empty() && !arguments.fault) {
  ```
  Line 1059 guards entry into the candidate's body with `!arguments.fault` but omits `&& !eval.fault` (i.e. `&& guard`). Under `MF-25C-05`'s strict bound-fault lattice (`Fault > False > Suspended > True`), a valid linear guard accepted by `require_linear_guard` and `TemplateLibrary::read` — such as `["and", 0, ["le", 0, ["mul", "width", INT64_MAX]]]` or `["le", 0, ["mul", "width", INT64_MAX]]` — returns `!guard` (`ErrorCode::overflow /expression/mul`), setting `eval.fault` while leaving `eval.cuts` empty and `arguments.fault` unset. `evaluate()` then erroneously enters the candidate body, evaluates its fixed children, pushes the faulting parent onto child cuts as a **`QualifiedCaller`** (`selection.cpp:1104`), runs `qualify_members`, and runs `qualify_geometry` (`selection.cpp:1118`).

  The identical omission occurs in `qualify_members` (`selection.cpp:805-814`):
  ```cpp
  if (!guard) minimize(qualified.fault, {guard.error(), frame.site});
  if (arguments.fault) {
      minimize(qualified.fault, *arguments.fault);
      return {};
  }
  ```
  When `!guard` holds on a mapped member frame, `verify` fails to return, descends into the mapped member's children and geometry, and allows any child rejection to set `qualified.rejection`, which at line 883 returns `ErrorCode::invalid_reference` (converted at line 1114 to `Rejection::Guard` → `SelectionGap`), erasing the mapped member's own guard `Fault`.

- **Empirical Reproduction** (compiled against read-only `build/clean-stage2/src/engine/libprologue_*.a`; all four libraries passed `TemplateLibrary::read(lib.document())` with `ok=1`; `params = {"width": 4}`):
  - **Probe 2a (`P` own guard `["and", 0, ["le", 0, ["mul", "width", INT64_MAX]]]` → `Fault(overflow)` + fixed child `C0` guard `width == 999` → `False`)**:
    - Actual `select_result` and `query`:
      `GAP {"action":"query",...,"cut":{"binding":"/entries/0/frame/children/0","callers":[{"binding":"/entries/0/frame","definition":1,"parameters":{"width":4}}],"cause":"guard","guard":{"branches":[],"extents":["eq","width",999]},...,"path":[0],...},"status":"unmatched_conditions"}`
    - Control (identical `P` guard, no child):
      `ERROR code=overflow pointer=/expression/mul detail=multiplication exceeds int64`
    - **Impact**: Silently erases the bound guard `overflow` fault AND fabricates `cut.callers` claiming `P` was a qualified caller!
  - **Probe 2b (`P` own guard `["le", 0, ["mul", "width", INT64_MAX]]` → `overflow /expression/mul` + `P` body `SymbolicRepeat(width - 4)` → `invalid_value /repeat_count`)**:
    - Actual: `ERROR code=invalid_value pointer=/repeat_count detail=repeat_count must be positive`
    - **Impact**: Body geometry runs despite `!guard` and overwrites the guard `overflow` diagnostic because `"invalid_value" < "overflow"`.
  - **Probe 2c (`qualify_members` line 810: mapped member `M` own guard `["and", 0, ["le", 0, ["mul", "width", INT64_MAX]]]` + `M`'s child `MC` guard `width == 999`, `work = {"members": [{"id":"r0","context_tokens":0,"new_tokens":2}]}`)**:
    - Actual: `GAP {..., "cause":"guard", "map_input":"members", ..., "status":"unmatched_conditions"}`
    - **Impact**: Silently erases `M`'s own guard `overflow` fault into a `SelectionGap`.
  - **Probe 2d (`P1` own guard `["le", 0, ["mul", "width", INT64_MAX]]` + overlapping `map_members` + valid sibling `P2`)**:
    - Actual: `ERROR code=ambiguous_template pointer=/map_members/body detail=multiple member branches apply`
    - **Impact**: Entering `P1`'s body despite `!guard` runs `map_members` and kills valid sibling `P2`, violating `MF-25C-05`'s rule that a qualified sibling defeats a guard fault (`stage2_templates.cpp:1426`).

- **Minimal Clean Fix**:
  1. At `selection.cpp:1059`: change `if (eval.cuts.paths.empty() && !arguments.fault)` to `if (eval.cuts.paths.empty() && !eval.fault)`. *(Before line 1059, `eval.fault` is set iff `!guard || arguments.fault`, so `guard == GuardTruth::False` with `arguments.fault` still populates `eval.cuts` via `evaluate_partial` as intended.)*
  2. At `selection.cpp:810-814`:
     ```cpp
     if (!guard) minimize(qualified.fault, {guard.error(), frame.site});
     if (arguments.fault) minimize(qualified.fault, *arguments.fault);
     if (!guard || arguments.fault) return {};
     ```
     *(Preserves canonical `min(guard_fault, argument_fault)` tie-breaking while halting child and geometry evaluation when `!guard`.)*
  3. Add regression tests in `stage2_templates.cpp` covering Probes 2a–2d.

---

## 3. `Should Improve` Findings (`2`, Non-Blocking / Deferrable)

1. **`SI-25C-R2-01` (`src/engine/core/templates/selection.cpp:354-360`) — `FrameProof::applies` accepts a missing `"members"` key when `packing_input` is empty**:
   - Empirically confirmed via Probe 3: selecting a zero-extent packed port with `work = {"members": []}` and calling `lib.instantiate(entry, ...)` with `work = {}` (missing `"members"`) succeeds when `entry.proof` is present (`with_proof=1`) but returns `invalid_value` (`missing required field`) when `entry.proof` is absent (`without_proof=0`), because `selection.cpp:359` returns `packing_input->is_array() && packing_input->empty()` when `work.find("members") == nullptr`.
   - Low risk on normal `select_result` → `instantiate` flows using the same `work`, and trivial 1-line fix (`return false;` when `work.find("members") == nullptr`) if touched alongside the R2 fix.

2. **`SI-25C-R2-02` — Static ELF size budget & Stage 3–6 Python migration backlog**:
   - Static AArch64 ELFs grew slightly net over Wave 1–2 (`prologue`: `6,545,368 B` → `6,553,936 B`, `+8,568 B` / `+0.13%`; `prologue_local_graphs`: `5,116,536 B` → `5,194,128 B`, `+77,592 B` / `+1.52%`) as `FrameProof`, concrete-prefix witnesses, and orthogonal semilattice logic slightly exceeded the savings from 8 B boxed `Diagnostic` and out-of-line `JsonCursor::read<T>`. No `<format>`/`<print>`/dynamic-link regression exists (`0 PT_INTERP`, `0 DT_NEEDED`); continue tracking per-slice ELF deltas in Stages 3–6.
   - 31 occurrences of `from __future__ import annotations` remain in `src/python/prologue/`, all strictly in out-of-scope Stage 3–6 modules (`sglang/observation/*`, `ascend/*`, `sglang/shared/{batches,configuration,kv_layout,expert_layout,metadata_calls}.py`, `verification/core/{resource_effects,state_lifetime,state}.py`). Migrate them as each module enters Stages 3–6. `CoarseGraph` field renaming remains deferred to Stage 3 per Q3.

---

## 4. `Note` Findings (`2`, Cosmetic / Non-Blocking)

1. **`N-25C-R2-01` (`src/engine/core/contracts/diagnostic.cpp:26`)**: File-scope `const std::string empty;` used as fallback reference for moved-from `Diagnostic::{pointer,detail}()` can be wrapped in a function-local `static const std::string & empty_string()` helper to eliminate static initialization order fiasco (SIOF) exposure in principle.
2. **`N-25C-R2-02` (`MF-25C-11` minor editorial polish)**: `SKILL.md:74` writes `sizeof(Diagnostic) <= 8` while `cpp23-boundaries.md:25` and `diagnostic.hpp:62` enforce `== 8` (`sizeof(void *)`); `SKILL.md:72,75,78` omit trailing colons on Laws 7–9 vs. Laws 1–6 and line 104 has an extra blank line. Purely cosmetic; no semantic conflict.

---

## 5. `MF-25C-11` Paradigm v2.0 & `docs/review-contract.md` §3.3 Coherence Audit

- **`.agents/skills/modern-code-paradigm/SKILL.md` (`Revision: 2.0`, 105 lines)**: All 9 Laws (`Law 1`–`Law 9`), the GCC 13.3+ / Python 3.11+ GREEN/RED toolchain matrix, the 6-step Anti-Defensive-Scar protocol, and all 4 progressive reference links align accurately with the actual codebase and empirically verified toolchain constraints.
- **`references/cpp23-boundaries.md` (144 lines)**: Accurately documents 8 B boxed `Diagnostic`, `std::variant<TemplateEntry, SelectionGap>`, sequential dependent reads, Release-safe narrowing, initialized `__builtin_mul_overflow` output, `expected::operator->` borrow lifetime hazard, dynamic geometry witnesses, and cold-path concrete-prefix cycle certification.
- **`references/python311-boundaries.md` (89 lines)**: Removes `from __future__ import annotations` and single-adapter `Protocol`; accurately documents closed `JsonValue` + `OpaqueJson`, `MappingProxyType`, key-check precedence, root-only `allow_extra`, single-pass canonical encoding, mutable-identity `PipelineSlot` + frozen `Selection` union + `assert_never`, activation latching/bare-`raise`, and bottom-up directory durability + recovery.
- **`references/codex-guardrails-and-gates.md` (26 lines)** & **`references/algebraic-verification.md` (15 lines)**: Directly runnable review scans (explicitly naming legacy hits outside migration), complete offline receipt protocol, and non-circular independent oracle table across all 5 kernel families (`edges ∪ work` explicitly preserved).
- **`docs/review-contract.md` §3.3 (lines 239–247)**: Concise 4-clause gate strictly aligned to `D4`, `D5/D6`, `D7/D8`, `D9` with zero `D10` distortion and clean relative link to `../.agents/skills/modern-code-paradigm/SKILL.md`.

---

## 6. Independent Read-Only Verification Evidence

All commands below were executed freshly during this audit with **0 edits to `/home/prologue` source/build files**, **0 NPU card-seconds**, **0 git commits/pushes**, and container bind mount `/home/prologue:/workspace/prologue:ro` under `--runtime runc --network none` on `prologue-modeling:ubuntu24.04`.

| Check | Command / Scope | Result & Measurement |
| :--- | :--- | :--- |
| Frozen asset digests & `third_party/sglang` | `sha256sum src/shared/{cost_families,sglang_contract}.json`; `git -C third_party/sglang rev-parse HEAD` & `status --short` | `cost_families.json` = `671453e4...` (match); `sglang_contract.json` = `9cf2cd05...` (match); `third_party/sglang` = `4e155ecc31af486c2878af4943a41c8378f69525` (clean) |
| Orphan contract headers | Count non-test consumers of each `src/engine/core/contracts/*.hpp` | All 6 headers consumed (`5..47` files each); `0` orphans |
| Cleanroom C++ boundary & accessor audit | `grep -rnE` over `src/engine/core/{contracts,graph,templates}` & `src/engine/adapters` | `0` `throw`/`try`/`catch`/`<format>`/`<print>`/`nlohmann`/`core/legacy`/`local_document()`/`.members().erase`/`read_record`; `14` raw-JSON `without_fields`; all remaining `.at()`/`.get<` audited safe |
| Python boundary & hygiene audit | `grep -rnE` over `src/python/prologue`; `ruff check --no-cache src example`; `git diff --check`; `find src example` for `.pyc`/`__pycache__` | `0` `schema is object`, `0` PEP 695 `type`, `0` `isinstance(..., int)`, `31` `from __future__` (all Stage 3–6 out-of-scope); `ruff` exit `0`; `git diff --check` exit `0`; `0` `.pyc`/`__pycache__` |
| Static AArch64 ELF check | `readelf -h -l -d`, `stat`, `sha256sum` on `build/clean-stage2/{prologue,prologue_local_graphs}` | Both `AArch64`, `0 PT_INTERP`, `0 DT_NEEDED`; `prologue` `6,553,936 B` (`06fd410b...`), `prologue_local_graphs` `5,194,128 B` (`10e19621...`) |
| C++ Release test binaries (`:ro`) | Direct execution in `prologue-modeling:ubuntu24.04` | `stage1_contracts_test`: PASS (`0.031s`); `stage2_templates_consumer`: PASS (`0.440s`); `stage2_sglang_consumer`: PASS (`0.048s`) |
| Python 3.12.3 full suites (`:ro` + `/tmp/ro-build`) | `stage1.py {codec_digest,graph_trace,native_runner}` & `stage2.py {template_closure,sglang_contract}` | All 5 PASS: `1.148s`, `1.291s`, `1.163s`, `1.389s`, `1.303s` |
| Python 3.12 edge probe (`:ro`) | `JsonValue`, `OpaqueJson`, `_UntriggeredAnswer`, depth=135, NUL/surrogate/NaN/int64 | All rejected cleanly with exact `ContractError` codes & pointers |
| C++ `selection.cpp` repro probe (`:ro` link) | Ephemeral `/tmp/probe.cpp` linked against `libprologue_{templates,graph,contracts}.a` + `libyyjson.a` | Confirmed `MF-25C-R2-01` (Probes 1a/1b vs 1c), `MF-25C-R2-02` (Probes 2a/2b/2c/2d vs 2a Control), and `SI-25C-R2-01` (Probe 3) |
| Python 3.11.15 dual-interpreter CTest | *(Not directly re-run in this read-only audit because host Python is 3.9.9 and the SGLang 3.11 interpreter is in a separate image; verified in `build-receipt-r1.md` at `1.58–1.64s`, and audited all Python changes strictly for 3.11 compatibility — zero 3.12-only constructs.)* | Audited statically clean; runtime 3.11 leg relies on Wave 2 receipt |
