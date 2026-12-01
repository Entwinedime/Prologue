# Stage 2.5(c) Round 3 Final Surgical Rulings (`rulings-r3.md`)

## 0. Context & Ground Rules

Round 3 verification (`review-r3-carbon.md`: `0 Must Fix`; `review-r3-neon.md`: `2 Must Fix`; `review-r3-sol.md`: `3 Must Fix`) confirmed 8 of 9 Round 2 items cleanly closed and isolated **5 small, self-contained edge cases** centered on the new `MF-R2-03` `PackingScope`/`qualify_row` logic, addressed child-slot causality decoding, and `to_wire()` mapping key order.

- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **READ-ALLOWED, WRITE-FORBIDDEN**: `third_party/sglang` (`4e155ecc`), `src/shared/cost_families.json`, `docs/windows/`, `data/`.
- **NEVER run `git commit` or `git push`**, and use **0 NPU card-seconds** (`--runtime runc --network none`).

---

## 1. Five Surgical Fixes (`MF-R3-01` .. `MF-R3-05`) + 4-Line Polish

### 1.1 `MF-R3-01` (`r-neon` `MF-25C-R3-01` + `r-carb` `SI-25C-R3-01`) — Prevent Memoization Poisoning & Geometry Fault Suppression Under Faulting Ancestor (`src/engine/core/templates/selection.cpp`)
1. At `selection.cpp:1112-1113`, set `has_packed_ancestor` (memo bypass) whenever `!geometry || uses_packing(*geometry) || (parent && parent->has_packed_ancestor)` so a descendant family with `RowCall` evaluated under a faulting ancestor (`!geometry`) NEVER caches a spurious `UniqueMatch` into `memo_`.
2. At `selection.cpp:1177-1182`, lift `if (!geometry) minimize(eval.fault, {std::move(geometry.error()), source.site});` outside `&& !eval.map_ambiguity` (inside `if (eval.cuts.paths.empty())`) so a root geometry fault is never suppressed behind `eval.map_ambiguity`.
3. Add regression tests in `stage2_templates.cpp` covering `[cap=0, cap=1]` and `[cap=1, cap=0]` depth-2 `RowCall` under `memoize=true` / `memoize=false` / `query()`.

### 1.2 `MF-R3-02` (`r-neon` `MF-25C-R3-02`) — Visit `frame.children` Before `qualify_row` in `qualify_members` (`src/engine/core/templates/selection.cpp`)
1. In `qualify_members` (`selection.cpp:856-896`), move the `if (context && row_call)` check **below** the `frame.children` / `nested_members` evaluation (alongside `if (!geometry)`), so a mapped `row_copy` whose fixed child fails its guard returns `SelectionGap` (`unmatched_conditions`) identically to a fixed `row_copy` instead of aborting early with `invalid_value`.
2. Add a regression test in `stage2_templates.cpp` verifying both fixed and mapped `row_copy(elements=2) -> guard_child(0)` return `SelectionGap` in `select_result` and `query`.

### 1.3 `MF-R3-03` (`r-sol` `MF-R3-01` + `r-neon` `SI-25C-R3-01`) — Complete Packed-Row Writer/Storage/Duplicate/Full-Coverage Qualification in `selection.cpp` Matching `graph.cpp:816, 882`
1. In `src/engine/core/templates/selection.cpp` (`qualify_row`, `qualify_members`, `FrameSelection::evaluate`), complete the packed-row ownership checks available from selected frames, port/link wiring, and concrete `work` members so selection matches `GraphBuilder::validate_ports` (`src/engine/core/graph/graph.cpp:816-825, 882-887`):
   - Verify destination storage/port and writer identity (`[0]` vs `[]` or wrong writer), shared source storage where applicable, **no duplicate row writers** targeting the same packed member slice, and **full coverage** of every packed output slice across emitted row writers (`packed output has a member without a row writer`).
   - Record any violation as a `CandidateFault` (`ErrorCode::invalid_value`) before selecting/merging candidates so `select_result`, `query`, and `instantiate` agree 100% and a valid sibling wins cleanly instead of triggering `ambiguous_template /selection`!
2. Add parity regression tests (`wrong/empty writer`, `duplicate writer`, and `missing writer`, each alone and paired with a valid sibling) in `stage2_templates.cpp` / `stage2.py`.

### 1.4 `MF-R3-04` (`r-sol` `MF-R3-02`) — Enforce Exact 2-Ordinal Causality Pair Decoder on Native Addressed `objects.definitions.<id>.child_slots` (`src/engine/core/templates/library.cpp`)
1. In `src/engine/core/templates/library.cpp` (around line `815`, addressed object-table `definitions` reader), validate `child_slots[*].contract` through the same 2-ordinal causality pair decoder (`TemplateInterface::read`) rooted at `/objects/definitions/<id>/child_slots/<i>/contract` **before** whole-document projection equality, so `[0]` or `[0, 1, 567]` inside `objects.definitions.<id>.child_slots` reports `ErrorCode::invalid_value` at `/objects/definitions/<id>/child_slots/0/contract/causality/<row>` matching Python `_ChildInterface` (instead of generic `invalid_reference /objects`).
2. Add negative tests in `stage2_templates.cpp` and `stage2.py` mutating `objects.definitions.<id>.child_slots[0].contract.causality` to `[0]` and `[0, 1, 567]`.

### 1.5 `MF-R3-05` (`r-sol` `MF-R3-03` + `r-neon` `SI-25C-R3-02`) — Preserve Mapping Insertion Order When Normalizing Immutable Wire Containers for Publication (`src/python/prologue/common/schema.py` & `src/python/prologue/host/libraries/release.py`)
1. **Root Cause**: `to_wire()` (`schema.py:381`) sorted mapping keys recursively, whereas `TemplateCatalog.publish()` can write existing definitions/manifests in their original key order; reusing an already-published unsorted definition shard via `write_shard()` then raised `FileExistsError` because immutable publication compares stored bytes!
2. **Fix**:
   - Preserve mapping key insertion order when converting `Mapping` / `MappingProxyType` in `to_wire()` (note: `canonical_utf8` ALREADY sorts object keys independently whenever canonical bytes/digests are computed; check that no caller of `to_wire()` relies on `to_wire()` sorting dict keys — `frozenset` still sorts deterministically by canonical bytes!).
   - Also normalize `sampling` via `to_wire(sampling)` when `sampling is not None` in `TemplateCatalog.write_shard()` (`release.py:844`).
   - Add a regression test in `stage2.py` publishing/reusing an existing definition with unsorted object keys through `write_shard()` (both mutable `dict` and `MappingProxyType`) and asserting zero `FileExistsError` and byte-identical reuse!

### 1.6 Two 2-Line Test Assertion Tightenings (`r-sol` `Should Improve`)
1. `src/engine/tests/stage1_contracts.cpp:313`: Assert the independent expected arithmetic results `0`, `7`, and `12` alongside canonical swap/reparse agreement for binary `eq`, `add`, and `mul`.
2. `src/engine/tests/stage2_sglang.cpp:78`: Include one interior junction protected **solely** by a `state` dependency edge (without a port on that junction) and assert that the state edge alone preserves the cut against coarsening!

---

## 2. Verification & Receipt (`stages/stage-02.5c/build-receipt-r3.md`)

1. Rebuild `/workspace/prologue/build/clean-stage2` in `prologue-modeling:ubuntu24.04` (`--runtime runc --network none`, `-Werror` -> `0` warnings, `stage1_header_check` PASS, static AArch64 ELFs `0555` `(1,1,1,0)`).
2. Run **3 consecutive `ctest --output-on-failure --parallel 5` runs on Python 3.12.3** AND **3 consecutive runs on Python 3.11.15** -> confirm **5/5 PASS and `< 1.65 s` target (`< 2.0 s` hard ceiling)**, `prologue-cli self-check < 5.0 s`, bare-host smoke, `ruff check --no-cache src example` (`0` issues), `git diff --check`, and `0` `.pyc`/`__pycache__`.
3. Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/build-receipt-r3.md` and clean all `/tmp/` scratch files.
