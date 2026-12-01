# Stage 2.5(c) Round 3 Final Closure Review (`review-r3-neon.md`)

- **Reviewer**: `r-neon-25c3`
- **Verdict**: **`HOLD` (`Must Fix: 2`, `Should Improve: 2`, `Note: 1`)**
- **Target**: Round 2 surgical closure (`rulings-r2.md` / `build-receipt-r2.md`, HEAD `1c49106d48cf0f9d080f30471ea900e8fe26d911`)
- **Verification mode**: First-principles full-file audit + read-only `--runtime runc --network none` container verification (`:ro` workspace mount, `0` NPU card-seconds, `0` host `/tmp/` residue)

---

## 1. Executive Summary

- **8 of 9 Round 2 items are cleanly closed**: `MF-R2-01`, `MF-R2-02`, `MF-R2-04`, `MF-R2-05`, `MF-R2-06`, `SI-R2-01`, `SI-R2-02`, and `SI-R2-03` all pass first-principles review with zero regressions.
- **`MF-R2-03` closes the original 1-row/2-element slice mismatch, but its new `PackingScope` / `qualify_row` logic in `src/engine/core/templates/selection.cpp` introduces two surgical `Must Fix` defects**, both empirically reproduced against the Release `/home/prologue/build/clean-stage2/prologue` binary:
  1. **`MF-25C-R3-01` (Critical — Memoization Poisoning & Order-Dependence via Faulting Ancestor)**: `selection.cpp:1112-1113` sets `has_packed_ancestor = false` whenever `!geometry`, while `qualify_row` (`selection.cpp:797`) returns `{}` when `!owner->geometry`. A descendant family containing a `RowCall` (`packing_depth = 2`) evaluated under a faulting ancestor (`cap = 0`, `!geometry`) caches a spurious `UniqueMatch` into `memo_`, which a valid unpacked sibling (`cap = 1`) then hits—breaking permutation commutativity, `memoize=true` vs `memoize=false` equivalence, and `query`/`instantiate` parity (`prologue query-template` returns `rc=0 {"status": "covered"}` while `prologue instantiate` fails `rc=1` and reversing entry order flips `query-template` to `rc=1`). **Fix**: 1 line at `selection.cpp:1113`.
  2. **`MF-25C-R3-02` (High — `qualify_members` Short-Circuits Child Guard Cuts on `qualify_row` Failure)**: `selection.cpp:856-861` calls `qualify_row` and returns early **before** visiting `frame.children` (`selection.cpp:864-883`), contradicting both `FrameSelection::evaluate` (`selection.cpp:1118-1176`) and `qualify_members`'s own `!geometry` check (`selection.cpp:893-896`). A mapped `row_copy` with a `False`-guarded child aborts with `invalid_value` instead of returning `SelectionGap` (`unmatched_conditions`), whereas the equivalent fixed `row_copy` returns `SelectionGap`. **Fix**: move lines `856-861` below line `896` (0 net LOC).

---

## 2. Ruling-by-Ruling Closure Matrix

| Ruling | Status | Verification Evidence |
| :--- | :--- | :--- |
| `MF-R2-01` | **CLOSED** | `selection.cpp:1162` gates `qualify_members` on `eval.cuts.paths.empty()`; `CandidateEval::finish` (`selection.cpp:756-768`) exports `map_ambiguity` only when `cuts.paths.empty() && !result.fault` and gates `UniqueMatch` on `!result.map_ambiguity`. Covered by `stage2_templates.cpp:1327-1355`. |
| `MF-R2-02` | **CLOSED** | `selection.cpp:1109` gates body entry on `eval.cuts.paths.empty() && !eval.fault`; `qualify_members` (`selection.cpp:850-852`) minimizes guard & argument faults and returns `{}` before entering children/geometry. All 4 probes verified in `stage2_templates.cpp:1356-1380`. |
| `MF-R2-03` | **HOLD (2 `Must Fix`)** | Shared `qualify_row_slice` (`types.cpp:14-42`) cleanly unifies per-slice geometry checks between `selection.cpp:819` and `graph.cpp:816`, and `stage2_templates.cpp:1433-1478` + `stage2.py:1648-1683` pass. However, two new defects exist in `selection.cpp`: **`MF-25C-R3-01`** (`selection.cpp:797, 971, 1112-1113`) and **`MF-25C-R3-02`** (`selection.cpp:856-861`). |
| `MF-R2-04` | **CLOSED** | `Expression::make_operation` (`expression.cpp:124-125`) canonicalizes binary `eq`/`add`/`mul` operand order at construction (used by `parse`, `conjunction`, `substitute`), preserving left-to-right fold order for 3+-operand `add`/`mul`. `compare()`, `document()`, and `evaluate_checked()` share the exact AST order. Verified in `stage1_contracts.cpp:312-347`. |
| `MF-R2-05` | **CLOSED** | `library.cpp:344-352` enforces `pair && (**pair).size() == 2` with exact indexed pointer `row->pointer()` across legacy, split, and addressed paths. `release.py:182` enforces `tuple[tuple[NonNegInt, NonNegInt], ...]` via `schema.py:306-314` (also covering `_AddressedDefinition.child_slots[*].contract`). Verified in `stage2_templates.cpp:1381-1397` and `stage2.py:1684-1698`. |
| `MF-R2-06` | **CLOSED** | `increment.py:126, 138, 183-192` compares `answer.asset != recorded.asset or set(answer.support) != set(recorded.support)` per replayed query alongside `products.keys() != self.identities.keys()`. Verified in `stage2.py:647-664` (reorder passes; full answer swap and support-only swap fail). |
| `SI-R2-01` | **CLOSED** | `stage2_sglang.cpp:51-178` generates contiguous touching same-`work_point` host runs (lane 0) and shared-`Submission` device stream runs (lane 1) with unpinned interior junctions and port+`state` cuts, asserting `any_coarsened && any_cut_preserved && events[3] == events[4]`, exact coarsened interval multisets, per-lane `repeat_count` sums, and bidirectional `edges ∪ work` reachability on both `projected` and `extracted`. |
| `SI-R2-02` | **CLOSED** | `FrameProof::applies` (`selection.cpp:349-355`) returns `false` when `uses_packing(geometry)` and `"members"` is absent from `work`, yielding identical `/work/members` diagnostics with or without `proof` (`stage2_templates.cpp:1400-1431`). `diagnostic.cpp:25-33` initializes `empty` inside function-local `empty_text() noexcept` (SIOF-free). |
| `SI-R2-03` | **CLOSED** | `TemplateCatalog.write_shard()` (`release.py:813-817`) normalizes `template` via `to_wire(template)` and preserves legacy vs addressed projection identity. Verified in `stage2.py:2175-2182` (deeply immutable `parse_as(JsonValue, document)` matches mutable publication byte-for-byte). |

---

## 3. Must Fix Findings

### `MF-25C-R3-01` — Memoization Poisoning Under Faulting Ancestor Breaks Order-Invariance, Memo Equivalence, and `query`/`instantiate` Parity (`src/engine/core/templates/selection.cpp:797, 971, 1112-1113`)

- **Defect**:
  In `FrameSelection::evaluate` (`selection.cpp:1111-1113`):
  ```cpp
  auto geometry = qualify_geometry(body, *parameters, concrete);
  const PackingScope scope{body, geometry ? &*geometry : nullptr, work, parent,
      (geometry && uses_packing(*geometry)) || (parent && parent->has_packed_ancestor)};
  ```
  When `qualify_geometry` fails (`!geometry`, e.g., `SymbolicRepeat(0)` or invalid `RowPacking::bind`), `scope.geometry` is `nullptr`, so `qualify_row` (`selection.cpp:797`: `if (!owner->geometry) return {};`) intentionally suppresses row-ownership faults under that ancestor. However, line 1113 computes `(geometry && uses_packing(*geometry))` as **`false`**.
  Consequently, at `selection.cpp:971`:
  ```cpp
  if (!memoize_ || arguments.fault || (caller && caller->row) || (parent && parent->has_packed_ancestor))
  ```
  a child family `mid` (whose child `row_copy` declares `row_call` with `packing_depth = 2` targeting the grandparent) runs with memoization **enabled** under the faulting root `e0`, succeeds spuriously because `!owner->geometry` short-circuits `qualify_row`, and **caches that `UniqueMatch` into `memo_`**. When a sibling root `e1` (same root definition with valid `geometry` and no packed port, so `has_packed_ancestor == false`) resolves the exact same child family `mid`, it hits `memo_`, skips `qualify_row` completely, and is selected as `UniqueMatch` / `"covered"`—even though `e1` has no packed port and `instantiate` rejects it.
- **Empirical Reproduction** (read-only container against `/home/prologue/build/clean-stage2/prologue`, depth-2 `root(cap) -> mid -> row_copy(packing_depth=2)` with `e0.constants = {"cap": 0}` and `e1.constants = {"cap": 1}`, no `packed` port):
  ```text
  [PROBE A fwd [cap=0, cap=1]] query: rc=0 out={'status': 'covered'}
  [PROBE A fwd [cap=0, cap=1]] inst : rc=1 err={'code': 'invalid_value', 'detail': 'scope has no required port: packed', 'pointer': ''}
  [PROBE A rev [cap=1, cap=0]] query: rc=1 out=None err={'code': 'invalid_value', 'detail': 'row call has no required tensor port', 'pointer': ''}
  [PROBE A rev [cap=1, cap=0]] inst : rc=1 err={'code': 'invalid_value', 'detail': 'row call has no required tensor port', 'pointer': ''}
  ```
  Reversing entry order flips `query-template` from `rc=0 covered` to `rc=1 invalid_value`, `select_result(..., memoize=true)` diverges from `select_result(..., memoize=false)`, and `query-template` says `covered` while `instantiate` fails.
- **Required Fix**:
  1. At `selection.cpp:1112-1113`, propagate memo bypass whenever an ancestor has either a geometry fault (`!geometry`) or packing (`uses_packing(*geometry)`):
     ```cpp
     const PackingScope scope{body, geometry ? &*geometry : nullptr, work, parent,
         !geometry || uses_packing(*geometry) || (parent && parent->has_packed_ancestor)};
     ```
     (Proof of sufficiency: when `bypass_memo` is `false`, every ancestor in the chain has non-null `geometry` with `!uses_packing(*geometry)`, so any descendant `RowCall` whose `packing_depth` reaches an ancestor or beyond root deterministically fails `qualify_row` regardless of which non-faulting unpacked ancestor called it, preventing any ancestor-dependent `UniqueMatch` from entering `memo_`.)
  2. Add a regression test in `stage2_templates.cpp` exercising `[e0, e1]` and `[e1, e0]` with both `memoize=true` and `memoize=false` and `query()`, verifying identical `invalid_value` diagnostics in all combinations.

### `MF-25C-R3-02` — `qualify_members` Returns Early on `qualify_row` Failure Before Visiting Fixed Children (`src/engine/core/templates/selection.cpp:856-861`)

- **Defect**:
  Inside `qualify_members`'s `verify` lambda (`selection.cpp:853-896`):
  - `qualify_row` runs at lines `856-861` and immediately executes `return {};` on failure—**before** the `frame.children` loop at lines `864-883`.
  - In contrast, `FrameSelection::evaluate` (`selection.cpp:1118-1176`) evaluates all fixed children first and gates `qualify_row` on `eval.cuts.paths.empty()`, AND `qualify_members` itself defers `if (!geometry) { ... return {}; }` to lines `893-896` (after `frame.children`) specifically so a child guard cut (`qualified.reject`) overrides a geometry fault (`copy_candidate_selection` invariant).
  - When a mapped row-call frame (`root(map_members) -> member -> row_copy(elements=2) -> guard_child(guard=0)`) has a fixed child whose guard is `False`, the early return at line `859` skips `guard_child`, suppressing `qualified.rejection` and turning a cleanly rejected candidate (`SelectionGap` / `unmatched_conditions`) into a hard `ErrorCode::invalid_value` fault.
- **Empirical Reproduction** (read-only container against `/home/prologue/build/clean-stage2/prologue`, identical `row_copy(elements=["add","new_tokens",1]) -> guard_child(guard=0)` against a 1-element packed output):
  ```text
  [PROBE B1 fixed]  query: rc=0 status=unmatched_conditions
  [PROBE B2 mapped] query: rc=1 status=None err={'code': 'invalid_value', 'detail': 'row call does not own the declared member and destination slice', 'pointer': ''}
  ```
- **Required Fix**:
  1. Move `if (context && row_call)` (`selection.cpp:856-861`) immediately below `if (!geometry) { ... return {}; }` (`selection.cpp:893-896`), after visiting `frame.children` and `nested_members` (0 net LOC).
  2. Add a regression test in `stage2_templates.cpp` verifying both fixed and mapped `row_copy(elements=2) -> guard_child(0)` return `SelectionGap` (`unmatched_conditions`) in `select_result` and `query`.

---

## 4. Should Improve Findings

### `SI-25C-R3-01` — Cross-Row Packed Output Writer Coverage & Uniqueness in `qualify_members` (`selection.cpp:823-936`)
- `GraphBuilder::validate_ports` (`graph.cpp:819-823, 882-887`) additionally enforces that across all row writers targeting a packed output, no packed member position is written twice (`!writes.members.insert(*position).second`) and every packed slice receives a writer (`writers.members.size() == tensor.packing->slices.size()`).
- Real compiled `prebuilt_prepare` templates emit `map_members.input = "members"` with an unconditional row writer per member (so every row is written once). However, on a hand-authored legacy template where `map_members.input = "prebuilt_members"` differs from `"members"`, probes with `members=[r0, r1], prebuilt_members=[r0]` (missing writer) or `prebuilt_members=[r0, r0]` (duplicate writer) currently report `covered` in `query-template` and fail in `instantiate`. Tracking visited packed positions across `qualify_members` / `FrameSelection::evaluate` (if desired in a follow-up) would close this remaining cross-row gap.

### `SI-25C-R3-02` — Normalize Immutable `sampling: JsonValue` in `TemplateCatalog.write_shard()` (`src/python/prologue/host/libraries/release.py:813, 844`)
- `TemplateCatalog.write_shard()` annotates `sampling: JsonValue = None` and passes `sampling` directly to `write_json()` (`release.py:844`), which rejects `MappingProxyType`. Passing `to_wire(sampling)` when `sampling is not None` makes the `sampling` parameter consistent with `template` normalization from `SI-R2-03`.

---

## 5. Independent Read-Only Verification Summary (`Note`)

All independent checks ran in `--runtime runc --network none` against `/home/prologue` mounted `:ro` (0 NPU card-seconds, 0 host `/tmp/` files created):
- **ELF integrity & digests**:
  - `build/clean-stage2/prologue`: `0555`, `6,554,912` B, SHA-256 `58b9483c97ce7949cb15528795d9f6790e0bc907f676e4143fa23a33b57a25fa`, AArch64 static (`0` `PT_INTERP`, `0` `DT_NEEDED`).
  - `build/clean-stage2/prologue_local_graphs`: `0555`, `5,194,848` B, SHA-256 `3cbb64ae00352706ad0942f73e22eb87d386da45daf5d45a4ea035b5ee728067`, AArch64 static (`0` `PT_INTERP`, `0` `DT_NEEDED`).
  - Embedded raw payload counts: `(1, 1, 1, 0)`.
  - `src/shared/cost_families.json` SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`.
- **Test suites & hygiene**:
  - `stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`: all PASS directly.
  - Read-only container `ctest --output-on-failure --parallel 5` (Python 3.12.3): `5/5` PASS in `1.55 s` (`stage1_codec_digest` 1.13 s, `stage1_native_runner` 1.21 s, `stage1_graph_trace` 1.29 s, `stage2_sglang_contract` 1.40 s, `stage2_template_closure` 1.55 s).
  - `ruff check --no-cache src example`: PASS (`0` issues).
  - `git diff --check`: PASS; `src/` and `example/` contain `0` `.pyc` / `__pycache__`.
