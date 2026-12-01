# Stage 2.5(c) Round 4 Single-Item Closure Ruling (`rulings-r4.md`)

Round 4 achieved **`Must Fix == 0`** from both `r-neon-25c4` and `r-carb-25c4`, and isolated **1 single remaining edge case (`MF-R4-01`)** + 1 small diagnostic-precedence polish in `r-sol-25c4` (`review-r4-sol.md`).

- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **READ-ALLOWED, WRITE-FORBIDDEN**: `third_party/sglang` (`4e155ecc`), `src/shared/cost_families.json`, `docs/windows/`, `data/`.
- **NEVER run `git commit` or `git push`**, and use **0 NPU card-seconds** (`--runtime runc --network none`).

---

## 1. Mandatory Fix (`MF-R4-01`) + Diagnostic Precedence Polish (`SI-R4-01`)

### 1.1 `MF-R4-01` — Enforce Coverage When a Row-Written Packed Output Receives Zero Emitted Writes (`src/engine/core/templates/selection.cpp` & `src/engine/core/templates/instance.cpp` / `src/engine/core/graph/graph.cpp`)
- **Defect**: `PackingScope::complete()` (`selection.cpp:812`) and `GraphBuilder::validate_ports` (`graph.cpp:819, 882`) create a row-writer coverage entry lazily only after observing at least one emitted `RowWrite`. When a template declares `row_call` children targeting a packed output port (e.g., `map_members.input = "prebuilt_members"` is `[]` while `work.members` has 2 rows -> 2 packed slices and `0` emitted row writes), qualification and graph validation leave the coverage table empty and allow `0 != 2` slices to pass — causing `ambiguous_template /selection` when paired with a valid sibling that maps `"members"`.
- **Crucial Constraint (`r-carb-25c4` `Note-25C-R4-02`)**: Monolithic packed outputs that have **NO declared `row_call` children** targeting them MUST remain valid without row writers, and valid zero-slice (`slices.size() == 0`) cases MUST continue to pass!
- **Fix**:
  1. Establish the row-writer coverage obligation upfront for every packed output port targeted by any **declared** fixed or mapped `row_call` descendant of that packing scope (both in `TemplateSelection` before `PackingScope::complete()` and in `GraphInstantiation` / `GraphBuilder::validate_ports` so `select_result`, `query`, and `instantiate` remain 100% consistent!).
  2. When concrete slices are non-empty (`slices.size() > 0`) and `0` row writes were emitted for such a row-written packed output, reject with `ErrorCode::invalid_value` (`"packed output has a member without a row writer"`) in selection, query, and instantiation alike! When `slices.size() == 0` and `0` row writes were emitted, `0 == 0` succeeds cleanly.
  3. Extend the regression suite (`stage2_templates.cpp` and `stage2.py:1717`) with `zero` emitted writers on a non-empty (2-slice) row-written packed output — both alone (`invalid_value`) and paired with a valid sibling in both entry orders (valid sibling wins!) — while retaining valid monolithic packed outputs and valid zero-slice cases.

### 1.2 `SI-R4-01` — Decode Addressed `objects.definitions.<id>.child_slots` Causality Before Returning `missing_definition` (`src/engine/core/templates/library.cpp:815`)
- Validate addressed `objects.definitions.<id>.child_slots[*].contract` shape/causality pairs before returning `missing_definition` on `legacy_projection` references so a combined fault (malformed addressed causality row + undefined definition in `legacy_projection`) reports `invalid_value` at `/objects/definitions/<id>/child_slots/0/contract/causality/<row>` matching Python (`release.py:643`), and add a combined-fault test.

---

## 2. Verification & Receipt (`stages/stage-02.5c/build-receipt-r4.md`)

1. Rebuild `/workspace/prologue/build/clean-stage2` in `prologue-modeling:ubuntu24.04` (`--runtime runc --network none`, `-Werror` -> `0` warnings, `stage1_header_check` PASS, static AArch64 ELFs `0555` `(1,1,1,0)`).
2. Run **3 consecutive `ctest --output-on-failure --parallel 5` runs on Python 3.12.3** AND **3 consecutive runs on Python 3.11.15** -> confirm **5/5 PASS and `< 1.65 s` target (`< 2.0 s` hard ceiling)**, `prologue-cli self-check < 5.0 s`, bare-host smoke, `ruff check --no-cache src example` (`0` issues), `git diff --check`, and `0` `.pyc`/`__pycache__`.
3. Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/build-receipt-r4.md` and clean all `/tmp/` scratch files.
