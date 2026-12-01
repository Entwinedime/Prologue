# Stage 2.5(c) Round 4 Final Sign-Off Review (`review-r4-neon.md`)

**Verdict: `Must Fix == 0` (`PASS` to seal & commit Stage 2.5)**

- **Reviewer:** `r-neon-25c4` (Stage 2.5(c) Round 4 Final Sign-Off Prosecutor)
- **Reviewed Commit / HEAD:** `1c49106d48cf0f9d080f30471ea900e8fe26d911` (working tree post-Round 3 surgical fixes)
- **Must Fix:** `0`
- **Should Improve:** `0`

---

## 1. Per-Ruling First-Principles Verification (`MF-R3-01` .. `MF-R3-05` + §1.6)

### 1.1 `MF-R3-01` — Memoization Poisoning & Root Geometry Fault Suppression (`src/engine/core/templates/selection.cpp`) — **CLOSED**
- **Memo bypass under faulting ancestor:** At `selection.cpp:1180-1181`, `PackingScope::has_packed_ancestor` is initialized to `!geometry || uses_packing(*geometry) || (parent && parent->has_packed_ancestor)`, and `FrameSelection::resolve` (`selection.cpp:1038`) bypasses both lookup and retention in `memo_` whenever `parent && parent->has_packed_ancestor` (or `caller && caller->row`).
  - First-principles soundness check: if an ancestor has `!geometry`, every descendant propagates `has_packed_ancestor == true` and cannot cache a spurious `UniqueMatch` into `memo_`. Conversely, if an ancestor has valid geometry with `uses_packing(*geometry) == false` and a depth-≥2 descendant has a `RowCall` targeting it, `qualify_row` deterministically fails on `!output || !output->packing`, preventing the intermediate family from ever returning `UniqueMatch` and therefore preventing cache insertion.
- **Geometry fault precedence over `map_ambiguity`:** At `selection.cpp:1246-1257`, `if (!geometry) minimize(eval.fault, {std::move(geometry.error()), source.site});` now runs inside `if (eval.cuts.paths.empty())` unconditionally (outside `&& !eval.map_ambiguity`), and `CandidateEval::finish` (`selection.cpp:768-775`) suppresses `child_ambiguity` / `map_ambiguity` whenever `result.fault` is set. Root geometry faults therefore surface cleanly rather than being masked behind `/map_members/body`.
- **Regressions (`stage2_templates.cpp:1579-1628`):** Verified depth-2 `RowCall` (`packing_depth = 2`) under `[cap=0, cap=1]` and `[cap=1, cap=0]` across `memoize=false`, `memoize=true`, and `query()`, plus simultaneous `cap=0` root repeat fault with overlapping `map_members` branches.

### 1.2 `MF-R3-02` — Guard Precedence Over `qualify_row` in `qualify_members` (`src/engine/core/templates/selection.cpp`) — **CLOSED**
- **Ordering:** At `selection.cpp:917-963`, `qualify_members::verify` now evaluates all non-mapped `frame.children` and `nested_members` **before** `!geometry`, `qualify_row`, and `scope.complete()`. Because `qualified.rejection` is returned ahead of `qualified.fault` (`selection.cpp:1000-1001`) and `FrameSelection::evaluate` maps `ErrorCode::invalid_reference` to `Rejection::Guard` (`selection.cpp:1237-1238`), a mapped `row_copy` whose fixed child fails its guard produces `SelectionGap` (`unmatched_conditions`) identically to a fixed `row_copy`.
- **Regressions (`stage2_templates.cpp:1561-1577`):** Verified both fixed and mapped `row_copy(elements=2) -> guard_child(0)` return `SelectionGap` in `select_result` and `unmatched_conditions` in `query`.

### 1.3 `MF-R3-03` — Complete Packed-Row Ownership, Shared Source, Duplicate, and Full-Coverage Qualification (`src/engine/core/templates/selection.cpp`) — **CLOSED**
- **Parity with `instance.cpp:402-460` & `graph.cpp:798-825, 882-887`:**
  - **Fixed writer/storage check (`selection.cpp:860-866`):** When `scope.member_instance == 0` (fixed call tree, matching `!node.member_root` in `instance.cpp:432`), verifies `destination_binding.external == packed_binding.external`, `destination_binding.storage == packed_binding.storage`, `destination_binding.writer.has_value()`, and `*destination_binding.writer == writer_path` (`path_`). When `scope.member_instance != 0` (inside mapped member, matching `node.member_root` in `instance.cpp:432-443`), defers to instantiation's destination redirect and self-writer binding.
  - **Shared source storage (`selection.cpp:818-823, 874-876`):** Encodes source identity as `{source_binding.external ? std::nullopt : std::optional(scope.member_instance), source_binding.storage}`, matching `instance.cpp:402-412` where external storage is shared globally across mapped members while non-external storage is prefixed by `member/<member_root>/`. Fixed children inside the same mapped member share `member_instance`, and distinct mapped members receive distinct monotonic `++next_member` IDs (`≥ 1`).
  - **Duplicate writer & full coverage (`selection.cpp:812-829`):** `PackingScope::complete()` aggregates writes targeting `owner == this` per `output_slot`, rejects duplicate `write.member` or mismatched `write.source` with `"row call does not own the declared member and destination slice"`, rejects incomplete coverage (`table.members.size() != geometry->ports[port]->packing->slices->size()`) with `"packed output has a member without a row writer"`, and preserves writes destined for higher ancestors (`write.owner != this`) for multi-level `packing_depth`.
  - **Pointer/lifetime/nullopt safety:** `complete()` only runs when `geometry` is valid and `eval.fault` / `qualified.fault` is empty; `writes` only contains entries added after verifying `output && output->packing && output->packing->slices`; `&write` stored in `TableWrites::first` remains stable throughout the scan loop before `std::erase_if`.
  - **Candidate isolation & sibling victory:** Each candidate owns its own `PackingScope`, so violations record `CandidateFault` (`ErrorCode::invalid_value`) before `FrameChoice::merge`, allowing a valid sibling to win cleanly without `ambiguous_template /selection`.
- **Regressions (`stage2_templates.cpp:1509-1559`, `stage2.py:1717-1757`):** Verified absent/empty/wrong writer path, wrong destination storage, duplicate writer, missing writer, and split source storage (both alone—confirming exact `select_result`/`query`/`instantiate` diagnostic parity—and paired with a valid sibling), plus mapped depth-2 duplicate and missing writers through the CLI.

### 1.4 `MF-R3-04` — Exact 2-Ordinal Causality Decoder on Native Addressed `objects.definitions.<id>.child_slots` (`src/engine/core/templates/library.cpp`) — **CLOSED**
- **Implementation (`library.cpp:821-839`):** Before whole-document projection equality (`*normalized != source`), validates `objects.definitions` as an object table and decodes every `objects.definitions.<id>.child_slots[<i>].contract` via `TemplateInterface::read(*contract)` rooted at `append_json_pointer("/objects/definitions", id) + "/child_slots/<i>/contract"`. Malformed rows `[0]` and `[0, 1, 567]` fail at `/objects/definitions/<id>/child_slots/0/contract/causality/<row>` with `ErrorCode::invalid_value`, matching Python `_ChildInterface` (`tuple[tuple[NonNegInt, NonNegInt], ...]`).
- **Regressions & Independent CLI Probe:** Verified in `stage2_templates.cpp:1402-1413` and `stage2.py:1707-1715`, plus an independent CLI `prologue query-template` probe on mutated `objects.definitions.<id>.child_slots[0].contract.causality` (`[0]` and `[0, 1, 567]`), confirming `invalid_value` at `/objects/definitions/<id>/child_slots/0/contract/causality/0`.

### 1.5 `MF-R3-05` — Preserve Mapping Insertion Order in `to_wire()` & Normalize `sampling` (`src/python/prologue/common/schema.py`, `src/python/prologue/host/libraries/release.py`) — **CLOSED**
- **Implementation:**
  - `schema.py:381-382`: `to_wire()` preserves mapping insertion order (`{to_wire(key): to_wire(item) for key, item in value.items()}`) while `frozenset` (`schema.py:385-386`) retains deterministic `canonical_utf8` sorting and `canonical_utf8` (`_canonical.py:89`) continues sorting object keys independently for canonical digests.
  - Audited all callers of `to_wire()` across `src/` and `example/` (`native.py:199` explicitly passes `sort_keys=True`; all digest paths go through `canonical_utf8` / `content_id`; no caller depends on `to_wire()` sorting dict keys).
  - `release.py:844`: `TemplateCatalog._write_shard()` normalizes `sampling` with `to_wire(sampling)` when `sampling is not None`.
- **Regressions & Independent Addressed Probe:** Verified in `stage2.py:2220-2258` (unsorted definitions + unsorted sampling, mutable `dict` and immutable `MappingProxyType`, byte-identical reuse with zero `FileExistsError`), plus an independent probe confirming byte-identical reuse for an **addressed** manifest with reversed object keys and unsorted sampling across mutable `dict` and deeply immutable `MappingProxyType` + `tuple`.

### 1.6 Two Test Assertion Tightenings (`src/engine/tests/stage1_contracts.cpp`, `src/engine/tests/stage2_sglang.cpp`) — **CLOSED**
- `stage1_contracts.cpp:313-326`: Independently asserts `0`, `7`, and `12` for binary `eq`, `add`, and `mul` on `(mul(3,1)=3, add(3,1)=4)` alongside canonical swap/reparse agreement.
- `stage2_sglang.cpp:78-162`: Leaves interior junction `(3, 4)` without any port (`ordinal == 3 || ordinal == 4` skipped at line 105), anchors it solely with `connect(0, 4, "state")` (line 110), and asserts across all 36 seeded cases (`0x25C020`) in both `projected` and `extracted` graphs that `state->source == events[0]`, `any_coarsened && any_cut_preserved`, and exact coarsened work multiset + per-lane repeat sums match.

---

## 2. Independent Read-Only Verification Summary

All checks were performed strictly read-only against `/home/prologue` (container bind-mounted `:ro` with ephemeral `--tmpfs`, `--runtime runc --network none`, `0` NPU card-seconds, `0` `/tmp/` scratch left behind):

- **Hygiene & Protected Assets:**
  - `git rev-parse HEAD`: `1c49106d48cf0f9d080f30471ea900e8fe26d911`
  - `git diff --check -- . ':!.personal' ':!docs/note.md'`: exit `0` (clean)
  - `ruff check --no-cache src example`: exit `0` (`All checks passed!`)
  - `find src example -name '*.pyc' -o -name '__pycache__'`: `0` hits
  - `src/shared/cost_families.json`: `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199` (unchanged)
  - `src/shared/sglang_contract.json`: `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da` (unchanged)
  - `third_party/sglang`: clean at `4e155ecc31af486c2878af4943a41c8378f69525`
- **Release Binaries & Bare-Host Smoke:**
  - `build/clean-stage2/prologue`: `0555`, `6,555,680` bytes, SHA-256 `e7dbc8f13fc2d1bebfa8555eac775724b535f7d1187b03cac7c7beb5a561e4b6`, `0` `PT_INTERP`, `0` `DT_NEEDED`, newer than all modified C++ sources.
  - `build/clean-stage2/prologue_local_graphs`: `0555`, `5,195,320` bytes, SHA-256 `c6350807a0c0859ca3ef221dcd98da004404790ba04477a87bda11e844d1053b`, `0` `PT_INTERP`, `0` `DT_NEEDED`, newer than all modified C++ sources.
  - Embedded asset counts `(prologue × cost_families, prologue × sglang, local_graphs × sglang, local_graphs × cost_families)`: `(1, 1, 1, 0)`.
  - Both `--version-json` calls succeeded on bare host with `abi_revision: 1`, `contract_revision: 2`, build ID `Linux-aarch64-GNU-13.3.0-Release-f8cdcde178df52770dad389ddc46df71357fec54b23fbd2eb86152499d4ea3fa`.
- **Container Test Execution (`prologue-modeling:ubuntu24.04`, Python 3.12.3, `:ro` workspace):**
  - Direct native tests (`stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`): all exited `0`.
  - `ctest --output-on-failure --parallel 5`: Run 1 `5/5 PASS` (`1.595 s` wall / `1.58 s` CTest real), Run 2 `5/5 PASS` (`1.498 s` wall / `1.48 s` CTest real).
  - Independent extra adversarial probes for `MF-R3-04` (CLI `query-template` on mutated addressed `objects.definitions.<id>.child_slots[0].contract.causality`) and `MF-R3-05` (`TemplateCatalog.write_shard` reusing an addressed unsorted manifest + definitions + sampling via `MappingProxyType`): both `PASS`.

---

## 3. Sign-Off

All 5 `MF-R3-01..05` surgical items and both §1.6 assertion tightenings are cleanly verified from first principles and read-only execution with zero regressions. **`Must Fix == 0` — `PASS` to seal & commit Stage 2.5.**
