# Stage 2.5(c) Round 5 Final Soundness & Empirical Verification (`review-r5-carbon.md`)

**Reviewer**: `r-carb-25c5` (Final Soundness & Empirical Verification Prosecutor)  
**Target Commit / Build**: Git HEAD `1c49106d48cf0f9d080f30471ea900e8fe26d911`, `/home/prologue/build/clean-stage2`  
**Verdict**: **`PASS` (`Must Fix == 0` — ready to seal & commit Stage 2.5)**  
**Counts**: `Must Fix: 0` | `Should Improve: 0` | `Note: 1`

---

## 1. First-Principles Verification of `rulings-r4.md` (`MF-R4-01` & `SI-R4-01`)

| Item | Files & Lines | Soundness & Parity Proof | Status |
| :--- | :--- | :--- | :--- |
| **`MF-R4-01`** | [`validation.cpp`](file:///home/prologue/src/engine/core/templates/validation.cpp#L301-L313), [`library.hpp`](file:///home/prologue/src/engine/core/templates/library.hpp#L430), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L818-L835), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L966), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1257), [`instance.cpp`](file:///home/prologue/src/engine/core/templates/instance.cpp#L422-L427), [`types.hpp`](file:///home/prologue/src/engine/core/graph/types.hpp#L172-L176), [`graph.cpp`](file:///home/prologue/src/engine/core/graph/graph.cpp#L845-L846), [`graph.cpp`](file:///home/prologue/src/engine/core/graph/graph.cpp#L884-L889); [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1587-L1628); [`stage2.py`](file:///home/prologue/src/engine/tests/stage2.py#L1722-L1768) | `TemplateLibrary::has_row_writers(owner, packed_port)` walks the selected `TemplateFrame` subtree starting at `depth = 1` and returns `true` iff some declared fixed or mapped child slot at ancestor distance `depth` carries `row && row->packing_depth == depth && row->parent_port == packed_port`. Because both fixed children (`selection.cpp:1227`, `instance.cpp:106`) and mapped children (`selection.cpp:988`, `instance.cpp:149`) attach directly under their enclosing scope (`+1` parent hop per `frame.children[child]` edge), `row->packing_depth == depth` matches `qualify_row` (`selection.cpp:843-846`) and `GraphBuilder::packed_row_owner` (`graph.cpp:778-782`) 1-to-1 at every nesting depth without false positives when an inner scope defines a same-named packed port (`packing_depth == 1 != depth`). `PackingScope::complete()` (`selection.cpp:818-824`) pre-populates `tables` for every concrete packed output port with `has_row_writers(selected, boundary.name)`, and `GraphInstantiation::body()` (`instance.cpp:423-426`) sets `PackedRows::requires_row_writers` so `GraphBuilder::validate_ports` (`graph.cpp:845-846`) pre-populates `row_writers`. Consequently: (1) `0` emitted writes against `slices.size() > 0` deterministically fails with `ErrorCode::invalid_value` (`""`, `"packed output has a member without a row writer"`) across `select_result`, `query`, and direct `instantiate`, preventing an invalid candidate from making a valid sibling ambiguous in either candidate order; (2) monolithic packed outputs (`has_row_writers == false`, `requires_row_writers == false`) remain valid with `0` row writers and `slices.size() > 0`; (3) zero-slice packed outputs (`slices.size() == 0`, `0` writers) satisfy `0 == 0` cleanly; (4) serialized `CoarseGraph` documents read via `TensorObservation::bind_rows` default `requires_row_writers = false`, preserving standalone monolithic graph deserialization while retaining `row_writers` checks whenever `>= 1` `row_call` scope is present. | **CLOSED** |
| **`SI-R4-01`** | [`library.cpp`](file:///home/prologue/src/engine/core/templates/library.cpp#L817-L839); [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1402-L1418); [`stage2.py`](file:///home/prologue/src/engine/tests/stage2.py#L1707-L1720) | In `TemplateLibrary::read_result`, when `source` carries `schema_version == 2`, `decode(projection->value(), ...)` returns `Diagnostic` on projection syntax/schema faults (preserving `/bindings/legacy_projection/...` pointers even when `objects` is absent, `stage2_templates.cpp:1393-1396`), whereas an undefined definition in `entries` (`library.cpp:695`) or `implementations` (`library.cpp:939`) yields a value-channel `SelectionGap` (`status = "missing_definition"`). Validating `objects.definitions.<id>.child_slots[*].contract` via `TemplateInterface::read(*contract)` (`library.cpp:819-837`) **before** `if (!library) return result;` (`library.cpp:838-839`) guarantees that malformed addressed causality rows (`[0]`, `[0, 1, 567]`) fail with `ErrorCode::invalid_value` at `/objects/definitions/<id>/child_slots/0/contract/causality/<row>` ahead of any projection `missing_definition` gap, matching Python `_parse_library` (`release.py:646-651`). | **CLOSED** |

---

## 2. Independent Read-Only Empirical Verification

All container checks executed under `--runtime runc --network none` (`0` NPU card-seconds) with `/home/prologue:/workspace/prologue:ro` and `/home/prologue/build/clean-stage2:/host_build:ro` (`cmp -s` verified across all 5 compiled executables in tmpfs).

### 2.1 Static AArch64 Binaries, Digests & Bare-Host Smoke
- `prologue`: mode `0555`, `6,622,968` B, `PT_INTERP = 0`, `DT_NEEDED = 0`, SHA-256 `b1f578559b34f3eb292624047d5b8ac87fb7a8e80040e3e7092bee1c4288f5e3`.
- `prologue_local_graphs`: mode `0555`, `5,196,816` B, `PT_INTERP = 0`, `DT_NEEDED = 0`, SHA-256 `c8c148f0fc55f9924799ddc6da258839763654ca40a50b739cdeb53f045b0582`.
- Embedded raw payload counts `(prologue × cost_families, prologue × sglang_contract, prologue_local_graphs × sglang_contract, prologue_local_graphs × cost_families)` = `(1, 1, 1, 0)`.
- Bare-host `openEuler 22.03 LTS aarch64` (`glibc 2.34`): both `--version-json` calls exited `0` (`abi_revision=1, contract_revision=2, build=Linux-aarch64-GNU-13.3.0-Release-551bc05608bd70ce6d60248a071b00851093918b2bd59dc6feaa32a1fb20df3e`).

### 2.2 Dual-Interpreter CTest (`ctest --output-on-failure --parallel 5`, `__debug__ == True`, `< 2.0 s` redline)

| Interpreter | Run | Exit | Passed | Subprocess Wall (s) | CTest Real (s) | `codec` (s) | `graph` (s) | `runner` (s) | `templates` (s) | `sglang` (s) |
| :--- | ---: | ---: | :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Python 3.12.3 | 1 | `0` | `5/5` | `1.501531` | `1.49` | `1.16` | `1.21` | `1.15` | `1.49` | `1.30` |
| Python 3.12.3 | 2 | `0` | `5/5` | `1.502286` | `1.49` | `1.15` | `1.19` | `1.15` | `1.49` | `1.29` |
| Python 3.12.3 | 3 | `0` | `5/5` | `1.528014` | `1.52` | `1.15` | `1.20` | `1.15` | `1.51` | `1.28` |
| Python 3.11.15 | 1 | `0` | `5/5` | `1.729729` | `1.72` | `1.16` | `1.29` | `1.19` | `1.71` | `1.43` |
| Python 3.11.15 | 2 | `0` | `5/5` | `1.674664` | `1.66` | `1.16` | `1.29` | `1.19` | `1.66` | `1.45` |
| Python 3.11.15 | 3 | `0` | `5/5` | `1.671986` | `1.66` | `1.16` | `1.28` | `1.20` | `1.66` | `1.44` |

*(Unpinned Python 3.11.15 series also passed `5/5` at `1.637235 s`, `1.819383 s`, and `1.651597 s`.)*

### 2.3 Adversarial Probes, Multi-Seed PBT, Offline Wheel `self-check` & Hygiene
- **Adversarial CLI & Python Probes (`ADVERSARIAL_PROBES_PASS=ALL`)**:
  1. `SI-R4-01`: Static CLI `prologue query-template` & `prologue instantiate` plus Python `template_projection` on addressed libraries combining malformed `child_slots[0].contract.causality` (`[0]` and `[0, 1, 567]`) with undefined definitions in both `entries[0].frame.definition` and `implementations[0].definition` -> all 12 invocations rejected with `invalid_value` at `/objects/definitions/<id>/child_slots/0/contract/causality/0` (`"expected an array of length 2"`).
  2. `MF-R4-01` (branch-guard zero-writer): `map_members` over `"members"` with literal-false branch guard (`0` emitted writers for `2` slices) -> rejected alone (`invalid_value`, `"packed output has a member without a row writer"`) and selected the valid sibling in both entry orders across `query-template` and `instantiate`.
  3. `MF-R4-01` (mixed scope ports): single root scope owning both `"monolithic_packed"` (`has_row_writers == false`) and `"cache_locations"` (`has_row_writers == true`) -> `covered` / `2` `row_copy` scopes when `prebuilt_members` supplies 2 writers, and `invalid_value` when `prebuilt_members` is empty.
- **5-seed `PROLOGUE_PBT_SEED` sweep** (`1`, `42`, `20261202`, `987654321`, `18446744073709551615`): **`20/20 PASS`**.
- **Offline wheel & `prologue-cli self-check`** (`652,110` B): Python 3.12.3 `rc=0`, `2.209635 s`; Python 3.11.15 `rc=0`, `2.422629 s` (both `< 5.0 s`); `0` leaked modules from `{"torch", "torch_npu", "sglang", "acl"}`.
- **Lint, Guardrail Scans & Hygiene**: `ruff 0.15.20` `0` issues; `0` banned C++23/Python constructs; `0` orphan contract headers; `git diff --check` clean; `0` `.pyc`/`__pycache__`; frozen `cost_families.json` (`671453e4...`), `sglang_contract.json` (`9cf2cd05...`), and `third_party/sglang` (`4e155ecc...`) intact; `/tmp/carb-r5*` scratch directories cleaned (`zero_carb_r5_tmp`).

---

## 3. Findings

### `Must Fix` (0)
None.

### `Should Improve` (0)
None.

### `Note` (1)
1. **`Note-25C-R5-01` — CTest Wall-Time Headroom Relative to `docs/review-contract.md` (`< 2.0 s`)**: Adding the extra multi-process CLI subtests in `packed_row_coverage` (`stage2.py:1748-1768`) moved `stage2_template_closure` on Python 3.11.15 from `~1.64 s` (R3) to `1.66–1.72 s` (`1.49–1.52 s` on Python 3.12.3), maintaining `270–500 ms` of headroom beneath the authoritative `< 2.0 s` CTest ceiling.
