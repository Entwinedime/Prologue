# Stage 2.5(c) Round 2 Surgical Closure Rulings (`rulings-r2.md`)

## 0. Context & Ground Rules

Round 2 full-depth review (`review-r2-neon.md`, `review-r2-carbon.md`, `review-r2-sol.md`) verified **10 of 11 R1 rulings 100% closed** (`r-carb-25c2`: `0 Must Fix`, `6/6` dual-interpreter CTest `< 1.65 s`), isolating **6 small, orthogonal edge-case defects** (`r-neon-25c2`: 2 items in `selection.cpp`; `r-sol-25c2`: 4 items across `selection.cpp`, `expression.cpp`, `library.cpp`/`release.py`, `increment.py`) plus **3 tiny polish items**.

- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **READ-ALLOWED, WRITE-FORBIDDEN**: `third_party/sglang` (`4e155ecc`), `src/shared/cost_families.json`, `docs/windows/`, `data/`.
- **NEVER run `git commit` or `git push`**, and use **0 NPU card-seconds** (`--runtime runc --network none`).

---

## 1. Mandatory Surgical Fixes (`MF-R2-01` through `MF-R2-06` + `SI-R2-01..03`)

### 1.1 `MF-R2-01` (`r-neon` `MF-25C-R2-01`) — Suppress `map_ambiguity` on Rejected Candidates (`src/engine/core/templates/selection.cpp`)
- **Defect**: `CandidateEval::finish` (`selection.cpp:759-770`) exports `result.map_ambiguity` outside `if (!cuts.paths.empty())`, and `FrameSelection::evaluate` (`selection.cpp:1107`) calls `qualify_members` even when fixed children already rejected the candidate (`!eval.cuts.paths.empty()`), allowing a rejected candidate's overlapping `map_members` to kill valid matching siblings (`ambiguous_template /map_members/body`).
- **Fix**:
  1. At `selection.cpp:1107`, gate `qualify_members` on `if (body.map_members && eval.cuts.paths.empty())`.
  2. In `CandidateEval::finish` (`selection.cpp:759-770`), move `result.map_ambiguity = std::move(map_ambiguity);` inside the `else` (`cuts.paths.empty()`) branch alongside `child_ambiguity` (gated on `!result.fault`), and gate `UniqueMatch` on `!result.fault && !result.child_ambiguity && !result.map_ambiguity && proof`.
  3. Add regression tests in `stage2_templates.cpp` (rejected fixed child `C0` + overlapping `map_members` alone -> `SelectionGap`; with valid sibling `P2` -> selects `P2` in both `select_result` and `query`).

### 1.2 `MF-R2-02` (`r-neon` `MF-25C-R2-02`) — Gate Candidate & Mapped-Member Body Entry on Own Guard `!Fault` (`src/engine/core/templates/selection.cpp`)
- **Defect**: `FrameSelection::evaluate` (`selection.cpp:1059`) checks `if (eval.cuts.paths.empty() && !arguments.fault)` without checking `!eval.fault` (so a frame whose own guard returned `!guard` / `ErrorCode::overflow` enters fixed children, pushes itself as a `QualifiedCaller`, runs `map_members`, and runs `qualify_geometry`, erasing or overwriting its own guard fault). Similarly, `qualify_members` (`selection.cpp:810-814`) fails to `return {};` when `!guard`.
- **Fix**:
  1. At `selection.cpp:1059`, change condition to `if (eval.cuts.paths.empty() && !eval.fault)`.
  2. In `qualify_members` (`selection.cpp:810-814`):
     ```cpp
     if (!guard) minimize(qualified.fault, {guard.error(), frame.site});
     if (arguments.fault) minimize(qualified.fault, *arguments.fault);
     if (!guard || arguments.fault) return {};
     ```
  3. Add regression tests in `stage2_templates.cpp` covering all 4 probes (root guard `Fault` + child `False` preserves `overflow` without `SelectionGap`; root guard `Fault` + body `SymbolicRepeat(0)` preserves `overflow`; mapped member guard `Fault` + child `False` preserves `overflow`; root guard `Fault` + overlapping `map_members` + valid sibling selects valid sibling).

### 1.3 `MF-R2-03` (`r-sol` `MF-1`) — Qualify Row-Call Child Tensor Geometry Against Ancestor Packed Slice (`src/engine/core/templates/selection.cpp`)
- **Defect**: `selection.cpp:315, 844` qualifies parent packing (`RowPacking::bind`) and mapped/row-call child tensor shapes independently. When a row-call child specifies e.g. `elements = ["add", "new_tokens", 1]` (2 elements against a 1-element packed member slice), `TemplateSelection` selects the candidate while `GraphInstantiation` (`graph.cpp:825`) rejects it with `row call does not own the declared member and destination slice`.
- **Fix**:
  - When concrete geometries/packing slices are available during candidate/mapped-child qualification in `selection.cpp`, verify the row-call child's resolved tensor/port ownership against the ancestor's bound `RowPacking` member/destination slice using the exact same ownership invariant enforced by `graph.cpp:825` (`GraphInstantiation`), recording any mismatch as a `CandidateFault` before selecting the candidate and carrying the proof cleanly so `select_result`, `query`, and `instantiate` agree 100% (and a valid sibling survives!).
  - Add a regression test in `stage2_templates.cpp` / `stage2.py` (`elements = ["add", "new_tokens", 1]` on a 1-row packed call) verifying `select_result`, `query`, and `instantiate` agree and a valid sibling wins.

### 1.4 `MF-R2-04` (`r-sol` `MF-2`) — Canonical Operand Order Preserves Diagnostic Under Serialization (`src/engine/core/contracts/expression.cpp`)
- **Defect**: `Expression::compare()` (`expression.cpp:103`) and `document()` (`expression.cpp:224`) canonicalize binary `eq`, `add`, and `mul` operand order, whereas `evaluate_checked()` (`expression.cpp:139`) evaluates operands in original parse order and returns the first fault — so `["eq", ["mul", "x", INT64_MAX], ["add", "x", INT64_MAX]]` vs its swapped form (or `parse(expr.document())`) compare equal and serialize identically yet return different error pointers (`/expression/mul` vs `/expression/add`).
- **Fix**:
  - Canonicalize binary `eq`, `add`, and `mul` operand order at construction (or evaluate binary canonical `eq`/`add`/`mul` in their canonical operand order while preserving left-to-right fold order for 3+-operand arithmetic expressions, where `document()` preserves full multi-operand order).
  - Add a unit/property check in `stage1_contracts.cpp` verifying that for binary `eq`/`add`/`mul` (including dual-overflowing operands), `expr` and `Expression::parse(expr.document())` (and swapped binary `eq`/`add`/`mul` forms that compare equal) produce identical values AND identical `(code, pointer, detail)` diagnostics!

### 1.5 `MF-R2-05` (`r-sol` `MF-3`) — Require Exact 2-Ordinal Pair in Child Causality Rows (`src/engine/core/templates/library.cpp` & `src/python/prologue/host/libraries/release.py`)
- **Defect**: Native `library.cpp:339` reads positions `0` and `1` of a child contract causality row and ignores trailing elements (`[0, 1, 567]` passes and serializes back as `[0, 1]`), and Python `release.py:172` accepts a tuple of arbitrary length (`tuple[int, ...]`).
- **Fix**:
  - Enforce exact length `== 2` (`[source_ordinal, target_ordinal]`) in both C++ (`library.cpp:339`) and Python (`release.py:172`, `tuple[int, int]`), rejecting any causality row of length `!= 2` at its exact indexed RFC 6901 pointer in legacy, split, and addressed inputs. Add negative tests in C++ and Python (`[0]`, `[0, 1, 567]`).

### 1.6 `MF-R2-06` (`r-sol` `MF-4`) — Requalify Per-Query `(asset, supports)` Association in Digestless Receipt Replay (`src/python/prologue/host/libraries/increment.py`)
- **Defect**: In the legacy digestless receipt path (`increment.py:124, 170, 227`), `LocalLibraryIncrement.products()` checks answer count/status and the aggregate product-name set rather than each query's own `(primary_asset, support_set)` association, allowing a replay that swaps answers (`A -> b, B -> a` instead of `A -> a, B -> b`) to pass while `apply()` records the original unswapped associations.
- **Fix**:
  - In `LocalLibraryIncrement.products()`, compare each replayed query's primary asset and support set directly against the recorded answer for that query ordinal/key before accepting products. Add a unit test in `stage2.py` verifying that swapping two queries' answers while preserving the overall product set is rejected!

### 1.7 High-Leverage 5-Line Polish Items (`SI-R2-01..03`)
1. **`SI-R2-01` (`stage2_sglang.cpp:51-146` — Non-Vacuous Coarsening in Seeded DAG PBT)**: Update `projection_properties()` so generated traces include contiguous touching same-`work_point` host runs and shared-`Submission` device stream runs (leaving some interior junctions unpinned by ports so `GraphCoarsening::apply` produces genuine `repeat_count > 1` merges, while keeping ports/state cuts on others), and assert `any_coarsened && any_cut_preserved` alongside `edges ∪ work` reachability and conserved `∑ repeat_count.value()`!
2. **`SI-R2-02` (`selection.cpp:354-360` & `diagnostic.cpp:26`)**: In `FrameProof::applies`, require `work.find(input) != nullptr` when `packing_input` was present (`return false;` if missing so `instantiate` with `{}` behaves identically with or without `proof`); in `diagnostic.cpp:26`, use a function-local `static const std::string empty;` inside an accessor helper to avoid file-scope SIOF.
3. **`SI-R2-03` (`release.py:818`)**: In `TemplateCatalog.write_shard()`, pass `to_wire(...)` (or normalized wire dict) to `write_json()` so `MappingProxyType` inputs accepted by `_parse_library()` round-trip through `write_shard()` identically to mutable `dict` inputs; add a round-trip test in `stage2.py`.

---

## 2. Verification & Receipt (`stages/stage-02.5c/build-receipt-r2.md`)

1. Rebuild `/workspace/prologue/build/clean-stage2` in `prologue-modeling:ubuntu24.04` (`--runtime runc --network none`, `-Werror` -> `0` warnings, `stage1_header_check` PASS, static AArch64 ELFs `0555` `(1,1,1,0)`).
2. Run **3 consecutive `ctest --output-on-failure --parallel 5` runs on Python 3.12.3** AND **3 consecutive runs on Python 3.11.15** -> confirm **5/5 PASS and `< 1.65 s` target (`< 2.0 s` hard ceiling)** on all 6 runs, plus `prologue-cli self-check` (`< 5.0 s`), bare-host smoke, `ruff check --no-cache src example` (`0` issues), `git diff --check`, and `0` `.pyc`/`__pycache__`.
3. Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/build-receipt-r2.md` and clean all `/tmp/` scratch files.
