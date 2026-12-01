# Stage 2.5(c) Round 4 Final Sign-Off Verification (`review-r4-carbon.md`)

**Reviewer**: `r-carb-25c4` (Final Soundness & Empirical Verification Prosecutor)  
**Target Commit / Build**: Git HEAD `1c49106d48cf0f9d080f30471ea900e8fe26d911`, `/home/prologue/build/clean-stage2`  
**Verdict**: **`PASS` (`Must Fix == 0` — ready to seal & commit Stage 2.5)**  
**Counts**: `Must Fix: 0` | `Should Improve: 0` | `Note: 2`

---

## 1. First-Principles Verification of `rulings-r3.md` (`MF-R3-01` .. `MF-R3-05` & §1.6)

| Item | Files & Lines | Soundness & Parity Proof | Status |
| :--- | :--- | :--- | :--- |
| **`MF-R3-01`** | [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1038), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1180-L1181), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1246-L1247); [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1579-L1628) | `PackingScope::has_packed_ancestor` is now `!geometry \|\| uses_packing(*geometry) \|\| (parent && parent->has_packed_ancestor)`. By induction over strict ancestors of any non-row family `B`, memo lookup/retention at `B` (`selection.cpp:1038, 1058`) is reachable iff every strict ancestor `A` has an engaged `geometry` with `!uses_packing(*geometry)`: no descendant `RowCall` under a faulting ancestor (`!owner->geometry` early return at `selection.cpp:839`) can cache a spurious `UniqueMatch` (with empty `writes`) into `memo_`, and any descendant `RowCall` targeting a non-packing ancestor deterministically faults at `selection.cpp:858`. At `selection.cpp:1247`, lifting `if (!geometry) minimize(eval.fault, ...)` outside `!eval.map_ambiguity` (paired with `CandidateEval::finish` at `selection.cpp:770-774`) prevents a candidate's own root geometry/repeat fault from being masked by overlapping `map_members` branches while preserving genuine map ambiguity on viable candidates (`stage2_templates.cpp:1759-1760`). Regressions verify `[cap=0, cap=1]` and `[cap=1, cap=0]` depth-2 `RowCall` across `memoize=false`, `memoize=true`, and `query()`, plus root `cap=0` + overlapping map branches. | **CLOSED** |
| **`MF-R3-02`** | [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L912-L966), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1000-L1002); [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1561-L1578) | `qualify_members` visits `frame.children` (`selection.cpp:917-936`) and `nested_members` (`selection.cpp:938-944`) prior to `!geometry` (`946`) and `qualify_row` (`951-956`), and `qualified.rejection` takes precedence over `qualified.fault` (`957, 1000-1001`). A mapped `row_copy` whose fixed child fails its guard yields `ErrorCode::invalid_reference` at `/work/map_members`, which `FrameSelection::evaluate` (`selection.cpp:1237-1238`) records as `Rejection::Guard` (`SelectionGap` / `"unmatched_conditions"`), matching fixed `FrameSelection::evaluate` identically. Verified for both fixed and mapped `row_copy(elements=2) -> guard_child(0)`. | **CLOSED** |
| **`MF-R3-03`** | [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L667-L672), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L807-L878), [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1242-L1255); [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1509-L1560); [`stage2.py`](file:///home/prologue/src/engine/tests/stage2.py#L1717-L1756) | Verified full parity across `selection.cpp`, [`instance.cpp`](file:///home/prologue/src/engine/core/templates/instance.cpp#L400-L460), and [`graph.cpp`](file:///home/prologue/src/engine/core/graph/graph.cpp#L798-L888): (1) for fixed row calls (`scope.member_instance == 0` <-> `!node.member_root`), `selection.cpp:863-866` enforces `destination_binding.{external, storage}` equality with `packed_binding` and exact `writer_path` equality (`destination.tensor->writer == scope`); (2) for mapped row calls (`scope.member_instance > 0` <-> `node.member_root`), `instance.cpp:432-443` redirects `destination` to `packed.storage` and `writer = scope`; (3) `RowWrite::source` (`{external ? nullopt : optional(member_instance), storage}` at `selection.cpp:875-876`) captures both fixed storage splits and distinct `member/<root>/...` prefixes across mapped member instances (`instance.cpp:248-250, 402`); (4) `PackingScope::complete` (`selection.cpp:812-829`) rejects duplicate slice writes and incomplete slice coverage with the exact `ErrorCode::invalid_value` messages of `graph.cpp:823, 886` before candidate selection/merge. Every optional dereference at `selection.cpp:825` is constructively proven by `selection.cpp:858, 867`. Native and CLI tests cover absent/empty/wrong writer paths, wrong destination storage, split source storage, duplicate writers, and missing writers, each alone and paired with a valid sibling. | **CLOSED** |
| **`MF-R3-04`** | [`library.cpp`](file:///home/prologue/src/engine/core/templates/library.cpp#L821-L839); [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1402-L1413); [`stage2.py`](file:///home/prologue/src/engine/tests/stage2.py#L1707-L1715) | `TemplateLibrary::read_result` validates every addressed `objects.definitions.<id>.child_slots[i].contract` through `TemplateInterface::read(*contract)` rooted at `/objects/definitions/<id>/child_slots/<i>/contract` (using RFC 6901 `append_json_pointer`) before `validate_observations()`, `selection_problem()`, and whole-document `*normalized != source` comparison. Malformed causality rows `[0]` and `[0, 1, 567]` fail with `ErrorCode::invalid_value` (`"expected an array of length 2"`) at `/objects/definitions/<id>/child_slots/0/contract/causality/0`, matching Python `_ChildInterface` (`release.py:182`). | **CLOSED** |
| **`MF-R3-05`** | [`schema.py`](file:///home/prologue/src/python/prologue/common/schema.py#L381-L382), [`release.py`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L844); [`stage2.py`](file:///home/prologue/src/engine/tests/stage2.py#L2223-L2258) | `to_wire()` preserves mapping insertion order (`{to_wire(key): to_wire(item) for key, item in value.items()}`) while `frozenset` still sorts by `canonical_utf8` and `_canonical.py:89` independently sorts object keys for all content digests. Audited all 18 `to_wire()` call sites across `src/python/` — none depend on key sorting in `to_wire()`. `TemplateCatalog._write_shard` normalizes `sampling` via `to_wire(sampling)`, and `publication_formats` verifies byte-identical reuse of unsorted definitions, shard bodies, and sampling recipes across both mutable `dict` and deeply immutable `parse_as(JsonValue, ...)` (`MappingProxyType`/`tuple`) inputs with zero `FileExistsError`. | **CLOSED** |
| **`§1.6`** | [`stage1_contracts.cpp`](file:///home/prologue/src/engine/tests/stage1_contracts.cpp#L313-L326), [`stage2_sglang.cpp`](file:///home/prologue/src/engine/tests/stage2_sglang.cpp#L78-L162) | `stage1_contracts.cpp:313, 326` asserts independent arithmetic ground-truth results `0`, `7`, and `12` at `x = 3` (`3 == 4`, `3 + 4`, `3 * 4`) alongside canonical swap/reparse agreement and dual-overflow precedence. `stage2_sglang.cpp:105, 110, 137-162` leaves interior serial junction ordinals `3` and `4` without ports, attaches only `connect(0, 4, "state")`, and verifies across all 36 seeded cases (`0x25C020`) in both `projected` and `extracted` graphs that `Relation::State` alone preserves the `[0..3]` (`repeat_count == 2`) vs `[4..5]` (`repeat_count == 1`) cut against `HostRepeat` coarsening. | **CLOSED** |

---

## 2. Independent Read-Only Empirical Verification

All container checks ran with `--runtime runc --network none --cpuset-cpus=72-95 --cpuset-mems=3` (0 NPU card-seconds) against read-only repo mount `/home/prologue:/workspace/prologue:ro` and `/home/prologue/build/clean-stage2:/host_build:ro` (`cmp -s` verified on all 5 executables copied into tmpfs).

### 2.1 Static AArch64 Binaries, Embedded Contracts & Guardrail Scans
- `prologue`: mode `0555`, `6,555,680` B, `PT_INTERP = 0`, `DT_NEEDED = 0`, SHA-256 `e7dbc8f13fc2d1bebfa8555eac775724b535f7d1187b03cac7c7beb5a561e4b6`, `--version-json` `abi_revision=1, contract_revision=2, build=Linux-aarch64-GNU-13.3.0-Release-f8cdcde178df52770dad389ddc46df71357fec54b23fbd2eb86152499d4ea3fa`.
- `prologue_local_graphs`: mode `0555`, `5,195,320` B, `PT_INTERP = 0`, `DT_NEEDED = 0`, SHA-256 `c6350807a0c0859ca3ef221dcd98da004404790ba04477a87bda11e844d1053b`, matching `--version-json` build ID.
- Embedded raw payload counts `(prologue × cost_families, prologue × sglang_contract, prologue_local_graphs × sglang_contract, prologue_local_graphs × cost_families)` = `(1, 1, 1, 0)`.
- Bare-host smoke on `Linux 5.10.0-60.18.0.50.oe2203.aarch64` (`glibc 2.34`): both `--version-json` calls exited `0`.
- Mechanical scans (`modern-code-paradigm`): `0` banned C++23 headers/APIs (`<print>`, `<format>`, `ranges::to`, `flat_map`, `.local_document()`, `.members().erase`), `0` orphan headers in `src/engine/core/contracts/*.hpp`, `0` banned Python constructs in `schema.py` / `release.py`.

### 2.2 Dual-Interpreter CTest (`ctest --output-on-failure --parallel 5`, `__debug__ == True`)

| Interpreter | Run | Exit | Passed | Subprocess Wall (s) | CTest Real (s) | `codec` (s) | `graph` (s) | `runner` (s) | `templates` (s) | `sglang` (s) |
| :--- | ---: | ---: | :---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Python 3.12.3 | 1 | `0` | `5/5` | `1.499126` | `1.49` | `1.16` | `1.20` | `1.15` | `1.48` | `1.29` |
| Python 3.12.3 | 2 | `0` | `5/5` | `1.531207` | `1.52` | `1.22` | `1.21` | `1.15` | `1.52` | `1.31` |
| Python 3.12.3 | 3 | `0` | `5/5` | `1.504825` | `1.49` | `1.20` | `1.20` | `1.16` | `1.49` | `1.29` |
| Python 3.11.15 | 1 | `0` | `5/5` | `1.656159` | `1.64` | `1.16` | `1.27` | `1.19` | `1.64` | `1.42` |
| Python 3.11.15 | 2 | `0` | `5/5` | `1.657299` | `1.65` | `1.18` | `1.28` | `1.20` | `1.64` | `1.46` |
| Python 3.11.15 | 3 | `0` | `5/5` | `1.648846` | `1.64` | `1.15` | `1.27` | `1.19` | `1.64` | `1.43` |

### 2.3 Multi-Seed PBT Sweep, Offline Wheel `self-check` & Repository Hygiene
- **5-seed `PROLOGUE_PBT_SEED` sweep** (`1`, `42`, `20261202`, `987654321`, `18446744073709551615`) across `stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`, and `stage1.py codec_digest`: **`20/20 PASS`**.
- **Offline wheel & `prologue-cli self-check`** (`pip wheel --no-index --no-deps --no-build-isolation --no-cache-dir`, `652,110` B):
  - Python 3.12.3 venv: `rc=0`, `5/5 PASS`, wall `2.205867 s` (`< 5.0 s`).
  - Python 3.11.15 venv: `rc=0`, `5/5 PASS`, wall `2.233570 s` (`< 5.0 s`).
  - Portable imports (`prologue.common.schema`, `prologue.host.libraries.release`, `prologue.common.sglang_contract`): `0` leaked modules from `{"torch", "torch_npu", "sglang", "acl"}`.
- **Lint & Hygiene**: `ruff 0.15.20` `ruff check --no-cache src example` -> `All checks passed!` (`0` issues); `git diff --check` clean; `0` `.pyc`/`__pycache__` in `src/` and `example/`; `cost_families.json` (`671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`), `sglang_contract.json` (`9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`), and `third_party/sglang` (`4e155ecc31af486c2878af4943a41c8378f69525`, clean) unchanged; all `/tmp/carb-r4.*` scratch directories removed (`zero_carb_r4_tmp`).

---

## 3. Findings

### `Must Fix` (0)
None.

### `Should Improve` (0)
None.

### `Note` (2)
1. **`Note-25C-R4-01` — Python 3.11.15 Outer Subprocess Jitter Under Concurrent Swarm Verification**: CTest's internal real time on Python 3.11.15 was `1.64 s / 1.65 s / 1.64 s`, while outer subprocess wrapper wall time measured `1.648846–1.657299 s` (`+6–7 ms` subprocess spawn overhead during concurrent peer container activity, vs `1.636620–1.646592 s` uncontended in `build-receipt-r3.md`), well inside the `< 2.0 s` hard ceiling (`Python 3.12.3`: `1.499126–1.531207 s`).
2. **`Note-25C-R4-02` — Monolithic Packed-Port Passthrough Parity (`selection.cpp:824-826` vs `graph.cpp:882-887`)**: `PackingScope::complete()` checks slice-count coverage across `tables` (packed output ports receiving `>= 1` `RowWrite`), matching `GraphBuilder::validate_ports` (`row_writers`) so monolithic packed outputs without `row_call` children and zero-member `empty_members_no_effects` expansions remain 100% consistent across `select_result`, `query`, and `instantiate`.
