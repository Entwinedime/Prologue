# Stage 2.5(c) Round 5 Final Unanimous Sign-Off Review (`review-r5-neon.md`)

**Verdict: `PASS` — `Must Fix == 0` (Ready to seal & commit Stage 2.5).**

Both Round 4 items (`MF-R4-01` and `SI-R4-01`) from [`rulings-r4.md`](rulings-r4.md) are cleanly closed from first principles with zero defensive scars, full `select_result` / `query` / `instantiate` / Python parity, and zero regressions.

---

## 1. Ruling Closure Audit (First-Principles + Modern Code Paradigm)

### 1.1 `MF-R4-01` — Row-Writer Coverage Obligation on Zero-Write Packed Outputs — **CLOSED**

- **Design & Proof Ownership (`D4` / `D5` / `D6`)**:
  - Single source of truth in [`TemplateLibrary::has_row_writers`](file:///home/prologue/src/engine/core/templates/validation.cpp#L301-L313): walks the selected `TemplateFrame` subtree (both fixed and mapped child slots, including unexpanded `map_members` branches) and checks exact depth and port identity (`row && row->packing_depth == depth && row->parent_port == packed_port`).
    - Exact depth matching guarantees a child's own packed output with the same port name (`packing_depth == 1` at `depth == 2`) never falsely obligates an ancestor's monolithic packed output.
    - Non-output ports and non-packed ports are excluded; monolithic packed outputs (zero declared `row_call` descendants targeting `(owner, port)`) remain valid without row writers.
  - **Selection (`select_result` / `select` / `query`)**: [`PackingScope::complete`](file:///home/prologue/src/engine/core/templates/selection.cpp#L812-L837) pre-populates `tables` via `tables.try_emplace(port)` for every concrete packed output port with `library.has_row_writers(selected, boundary.name)` before folding emitted `RowWrite`s. Thus:
    - `0` emitted writers against `slices.size() > 0` fails with `ErrorCode::invalid_value` at `""` (`"packed output has a member without a row writer"`), setting `eval.fault` and preventing `UniqueMatch` construction so a valid sibling wins cleanly in either entry order (`FrameChoice::merge` commutativity preserved).
    - `0` emitted writers against `slices.size() == 0` satisfies `0 == 0` and succeeds cleanly.
    - Symbolic selection (`work = nullptr`, `slices == std::nullopt`) and memoization bypass (`has_packed_ancestor`, `proof_bytes` refusing `packing_input`) remain sound and consistent.
  - **Instantiation & Graph Validation**: [`GraphInstantiation::body`](file:///home/prologue/src/engine/core/templates/instance.cpp#L422-L427) computes the identical `requires_row_writers` flag into [`PackedRows`](file:///home/prologue/src/engine/core/graph/types.hpp#L172-L176) (in-memory only; wire JSON schema of `CoarseGraph` is untouched), and [`GraphBuilder::validate_ports`](file:///home/prologue/src/engine/core/graph/graph.cpp#L819-L824) + [`graph.cpp#L845-L846`](file:///home/prologue/src/engine/core/graph/graph.cpp#L845-L846) + [`graph.cpp#L884-L889`](file:///home/prologue/src/engine/core/graph/graph.cpp#L884-L889) pre-populate `row_writers.try_emplace({scope, port.name})` while still initializing `writes.source_storage` on `writes.members.empty()`. Result is 100% diagnostic parity across `select_result`, `query`, and `instantiate`.
- **Regression Coverage (`D9`)**:
  - Native C++ ([`stage2_templates.cpp#L1587-L1627`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1587-L1627)): verifies 2-slice mapped zero-writer (`prebuilt_members = []`) alone (`select_result`, `query`, `instantiate` diagnostic parity) and paired with a valid sibling in both entry orders, plus positive coverage for zero-slice declared row-written outputs (`empty_mapped`) and two-slice monolithic packed outputs (`monolithic_root`).
  - Python CLI ([`stage2.py#L1722-L1768`](file:///home/prologue/src/engine/tests/stage2.py#L1722-L1768)): verifies `"duplicate"`, `"missing"`, and `"zero"` writers on a 2-slice nested `row_call` (`packing_depth == 2`) through both `query-template` and `instantiate`, plus valid-sibling victory in both entry orders for `"zero"`.

### 1.2 `SI-R4-01` — Addressed `child_slots` Causality Precedence Before `missing_definition` — **CLOSED**

- **Design (`D5` / `D6`)**:
  - [`TemplateLibrary::read_result`](file:///home/prologue/src/engine/core/templates/library.cpp#L815-L839) decodes `objects.definitions.<id>.child_slots[*].contract` through [`TemplateInterface::read`](file:///home/prologue/src/engine/core/templates/library.cpp#L338-L355) **after** `decode(projection->value(), ...)` returns a `SelectionOutcome` (so `SelectionGap` is not short-circuited) and **before** `if (!library) return result;` returns `missing_definition`.
  - All `JsonCursor` accesses are bounds-proven (`index < (**children).size()` and `(**pair).size() == 2`), emitting `ErrorCode::invalid_value` at the exact RFC 6901 pointer `/objects/definitions/<id>/child_slots/<slot>/contract/causality/<row>`, matching Python [`_parse_library`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L643-L651).
- **Regression Coverage (`D9`)**:
  - Native C++ ([`stage2_templates.cpp#L1402-L1418`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L1402-L1418)) asserts both `[0]` and `[0, 1, 567]` standalone (`read`) and combined with an undefined definition in `legacy_projection` (`read_result`).
  - Python ([`stage2.py#L1707-L1720`](file:///home/prologue/src/engine/tests/stage2.py#L1707-L1720)) asserts `[0]` and `[0, 1, 567]` standalone plus the combined fault via `template_projection`.

---

## 2. Independent Empirical Verification (Strictly Read-Only, `0` NPU Card-Seconds)

All container commands executed with `docker run --rm --runtime runc --network none -v /home/prologue:/workspace/prologue:ro` (no writes to repository or host `/tmp`).

1. **Git, Frozen Assets, and Hygiene**:
   - `git rev-parse HEAD`: `1c49106d48cf0f9d080f30471ea900e8fe26d911` (unchanged).
   - `third_party/sglang`: clean at `4e155ecc31af486c2878af4943a41c8378f69525`.
   - Frozen asset SHA-256 digests match receipt:
     - `src/shared/cost_families.json`: `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`
     - `src/shared/sglang_contract.json`: `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`
   - `git diff --check -- ':!.personal' ':!docs/note.md'`: exit `0`.
   - `/root/.local/bin/ruff check --no-cache src example`: exit `0` (`All checks passed!`).
   - `find src example -name '__pycache__' -o -name '*.pyc' | wc -l`: `0`.
2. **Static AArch64 ELFs & Bare-Host Smoke**:
   - `build/clean-stage2/prologue`: mode `0555`, `6,622,968` bytes, SHA-256 `b1f578559b34f3eb292624047d5b8ac87fb7a8e80040e3e7092bee1c4288f5e3`, `0` `PT_INTERP`, `0` `DT_NEEDED`.
   - `build/clean-stage2/prologue_local_graphs`: mode `0555`, `5,196,816` bytes, SHA-256 `c8c148f0fc55f9924799ddc6da258839763654ca40a50b739cdeb53f045b0582`, `0` `PT_INTERP`, `0` `DT_NEEDED`.
   - Raw embedded declaration counts: `(1, 1, 1, 0)`.
   - Bare-host `--version-json` on both static binaries: exit `0`, ABI revision `1`, contract revision `2`, build ID `Linux-aarch64-GNU-13.3.0-Release-551bc05608bd70ce6d60248a071b00851093918b2bd59dc6feaa32a1fb20df3e`.
3. **Native Consumers & 3x Parallel CTest (Python 3.12.3, `prologue-modeling:ubuntu24.04`, tmpfs-staged read-only build copy)**:
   - `stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`: all exit `0`.
   - `ctest --test-dir /tmp/b --output-on-failure --parallel 5` (3 consecutive runs, `PYTHONDONTWRITEBYTECODE=1`):
     - Run 1: exit `0`, **5/5 PASS**, wall **`1.472744 s`** (CTest real `1.46 s`; Codec `1.08 s`, Runner `1.16 s`, Graph `1.29 s`, SGLang `1.32 s`, Templates `1.45 s`).
     - Run 2: exit `0`, **5/5 PASS**, wall **`1.495523 s`** (CTest real `1.48 s`; Codec `1.14 s`, Runner `1.15 s`, Graph `1.25 s`, SGLang `1.34 s`, Templates `1.48 s`).
     - Run 3: exit `0`, **5/5 PASS**, wall **`1.524059 s`** (CTest real `1.51 s`; Codec `1.16 s`, Runner `1.18 s`, Graph `1.25 s`, SGLang `1.32 s`, Templates `1.51 s`).
   - All three runs clear both the `1.65 s` guideline and the authoritative `< 2.0 s` ceiling (`>= 475 ms` headroom).
4. **Independent Adversarial CLI + Python Probes (10/10 PASS against static `prologue`)**:
   - `A1` (`MF-R4-01`, `empty_members_no_effects=True`, `prebuilt_members=[]`, 2 slices): `query-template` & `instantiate` both return `invalid_value` at `""` with `"packed output has a member without a row writer"`.
   - `A2` (`MF-R4-01`, `empty_members_no_effects=False`, `prebuilt_members=[]`, 2 slices): `query-template` & `instantiate` both return identical `invalid_value`.
   - `A3` (`MF-R4-01`, non-empty `prebuilt_members`, all members take `child_slot: null` skip branch while row-writer branch has `guard: 0`, 2 slices): `query-template` & `instantiate` both return identical `invalid_value`.
   - `A4` (`MF-R4-01`, `A3` skip-branch candidate paired with valid sibling in both entry orders): valid sibling wins cleanly (`covered`, 2 `row_copy` scopes) in both orders.
   - `A5` (`MF-R4-01`, 0 slices + declared row writers): `covered` and `instantiate` exit `0` (0 `row_copy` scopes).
   - `A6` (`MF-R4-01`, 2-slice monolithic packed output with no declared `row_call` children): `covered` and `instantiate` exit `0`.
   - `A7` (`MF-R4-01`, mixed root with 1 row-written packed output + 1 monolithic packed output): passes with 2 writes (`covered` + `instantiate` exit `0`), rejects with 0 writes (`invalid_value` `"packed output has a member without a row writer"`).
   - `SI-R4-01` combined fault (`len1 = [0]` and `len3 = [0, 1, 567]` at `/objects/definitions/<id>/child_slots/0/contract/causality/0` + undefined definition in `legacy_projection`): native CLI `prologue query-template` and Python `template_projection` both reject with `invalid_value` at the exact addressed causality pointer.
   - `SI-R4-01` control (intact `objects.definitions` + undefined definition in `legacy_projection`): native CLI `prologue query-template` still reports `SelectionGap` (`status == "missing_definition"`).
5. **Scope Not Independently Re-run**:
   - Full `-Werror` cold rebuild, Python 3.11.15 dual-interpreter CTest series (`1.668–1.703 s` pinned / `1.627–1.662 s` unpinned, all clearing the authoritative `< 2.0 s` ceiling by `>= 297 ms`), and offline wheel `prologue-cli self-check` (`2.41 s` / `2.42 s` vs `< 5.0 s`) are evidenced by [`build-receipt-r4.md`](build-receipt-r4.md) against the exact SHA-256-verified static ELFs above.

---

## 3. Issue Disposition Summary

### Must Fix
- None (`0`).

### Should Improve
- None (`0`).

### Note (Leave Alone)
- **Simultaneous dual-syntax-fault pointer precedence**: In [`TemplateLibrary::read_result`](file:///home/prologue/src/engine/core/templates/library.cpp#L817-L837), `decode(projection->value(), ...)` runs before validating `objects.definitions.<id>.child_slots[*].contract`. This cleanly resolves `SI-R4-01` (all single-fault and combined causality + `missing_definition` cases match Python), while leaving only the contrived dual-syntax-fault case (both `legacy_projection` and `objects.definitions` syntactically malformed at once) ordered differently from Python's `_AddressedLibrary` field order (`objects` before `bindings`). Not worth changing before Stage 2.5 seal.
- **Python 3.11.15 timing headroom**: `build-receipt-r4.md` transparently documents that Python 3.11.15 CTest runs (`1.668–1.703 s` pinned; `1.627–1.662 s` unpinned) clear the authoritative `< 2.0 s` hard ceiling (`docs/review-contract.md`) with `>= 297 ms` headroom while sitting slightly above the `1.65 s` internal optimization guideline; Python 3.12.3 clears both (`1.473–1.524 s` independently verified).
