# Stage 2 Step 4 — Round 1 Independent Blind Review (`reviewer-carbon`)

- **Reviewer**: `reviewer-carbon` (Semantic Soundness & Verification Prosecutor — `D5` Logic & Semantic Correctness, `D6` Code Implementation Quality, `D7` Non-functional Quality, `D9` Verification & Trustworthiness `L1–L8`)
- **Baseline**: `refactor/clean-architecture` @ `f201084f3a7b192400c4d9ccda715006491735f3` (`third_party/sglang` @ `4e155ecc31af486c2878af4943a41c8378f69525`)
- **Verdict**: **Changes Required (`4 Must Fix`, `2 Should Improve`, `1 Nice to Have`)**

---

## Executive Summary

`builder-sol` delivered a large, cleanly compiling Stage 2 implementation that passes all 5 registered CTest suites (`0.011s` C++ test binaries `< 2.0s`, `2.49s` full `self-check < 5.0s`), bare-metal `openEuler 22.03 (aarch64)` static ELF checks (`0555`, `0` `INTERP`, `0` `NEEDED`), clean-room header/link isolation (`0` `nlohmann/`, `0` `core/legacy/` across 29 files in `core/templates/` and `adapters/`), frozen `cost_families.json` (`521` B), and `/root/.local/bin/ruff check --no-cache src example`.

However, independent adversarial probing against the Release binary `/home/prologue/build/clean-stage2/prologue` and Python runtime uncovered **four `Broken` (`Must Fix`) contract/soundness violations** (masked by narrow test fixtures) and **two `Fragile` (`Should Improve`) gaps**:

1. **`[C-01 / Must Fix / Broken / D5+D9]`** `TemplateLibrary::verify_rebindings` (`bindings.cpp:166–204`) uses an open-world permission map and never seeds ancestor `state_slots`, allowing multi-hop state permission laundering (`{}` or `{"read"}` escalated to `{"write"}`) across 4 empirically reproduced vectors (`spec.md` Clause 6).
2. **`[C-02 / Must Fix / Broken / D5]`** `TemplateLibrary::overlap_qualifications` (`selection.cpp:575–584`) forges **false `"disjoint"` proofs** whenever candidate definitions differ in bound `fixed`/`constants` parameters (`a.parameters != b.parameters` or differing `constants`), even though both entries match the same caller query and crash at runtime with `ErrorCode::ambiguous_template` (`spec.md` Clause 5).
3. **`[C-03 / Must Fix / Broken / D5+D6]`** Runtime patch/ABI verification `verify_loaded()` (`native_patch.py:45–83`, `hooks.py:61–67`) is **never called** on the primary SGLang plugin path (`workers/plugin.py` -> `observation/plugin.py` -> upstream `HookRegistry.apply_hooks()`) nor on single-device `model_samples.py` (`world == 1`), and skips unloaded modules/aliases via `if module is not None:` when called early (`spec.md` Clause 9).
4. **`[C-04 / Must Fix / Broken / D6+D7]`** `patch_4e155ecc.py:161–164` hardcodes `allowed_roots = ("/tmp/prologue-codex", ".../build/clean-stage2")`, leaking an agent scratch path into `docker/images/sglang/Dockerfile:12–15` and rejecting legitimate offline build copies outside Stage 2 paths (`spec.md` Clause 9).
5. **`[C-05 / Should Improve / Fragile / D5+D6]`** `link-templates` (`commands.cpp:290`) writes legacy unaddressed `library.document()` instead of five-layer `library.addressed_document(digest)`, causing `production.py:263–275` -> `release.py:25,99` to skip writing `manifests/<digest>.json` and skip `overlap_qualifications`.
6. **`[C-06 / Should Improve / Fragile / D5]`** `overlap_qualifications` (`selection.cpp:585–602`) disables `same_realization` whenever any tensor port, `state_slot`, communication, or child exists (`comparable == false`), failing to reject `ambiguous_template` overlaps at import/compile time for virtually all real SGLang actions.

---

## Detailed Findings

### `[C-01]` `Must Fix` (`Broken` — `D5` Logic & Semantic Correctness / `D9` Anti-Circular Verification)
**`TemplateLibrary::verify_rebindings` open-world map inversion and unseeded parent `state_slots` allow multi-hop state write laundering (`spec.md` Clause 6)**

- **Location**:
  - [bindings.cpp](file:///home/prologue/src/engine/core/templates/bindings.cpp#L166-L204) (`TemplateLibrary::verify_rebindings`)
  - [instance.cpp](file:///home/prologue/src/engine/core/templates/instance.cpp#L259) (`state_slots` copied verbatim into instantiated `CoarseGraph`)
  - Narrow test fixtures that masked this: [stage2_templates.cpp](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L355-L366), [stage2.py](file:///home/prologue/src/engine/tests/stage2.py#L681-L701), [stage2.py](file:///home/prologue/src/engine/tests/stage2.py#L738-L745)
- **Root Cause**:
  1. **Open-world map inside certified subtrees (`bindings.cpp:168–178, 195–197`)**: `effective` is populated *only* with `StateKey` entries explicitly listed in `cert->states`. When middle frame `B` carries a `RebindingCertificate` that omits `"slot:token"` (e.g. `state_permissions: []`, granting **zero** permissions on `"slot:token"`), `effective` has no key for `"slot:token"`:
     - **(Vector 1A — Uncertified descendant `C`)**: When `C` (`!C.rebinding`) writes `"slot:token"`, line 195–196 executes `const auto limit = effective.find(state_key(slot)); if (limit == effective.end()) continue;` — **skipping permission enforcement completely**.
     - **(Vector 1B — Certified descendant `C`)**: When `C` (`C.rebinding` claiming `["write"]`) writes `"slot:token"`, line 175–176 executes `const auto from_parent = inherited.find(key); if (from_parent != inherited.end()) { ... }` — because `B` omitted `"slot:token"`, `from_parent == inherited.end()`, **skipping parent attenuation and laundering `{}` into `{"write"}`**.
  2. **Unseeded ancestor `state_slots` (`bindings.cpp:193, 201`)**: When root/parent `A` has no `rebinding` and declares read-only `A.state_slots = [{"slot_name": "slot:token", "permissions": ["read"]}]`, `A` passes `effective = inherited` (`{}`) to child `B`. **(Vector 1C)**: `B.rebinding` can claim `["read", "write"]` and write `"slot:token"` without `verify_rebindings` noticing `A` only held `"read"`.
  3. **Declared `slot.permissions` unchecked against `limit` (`bindings.cpp:197`)**: Line 197 checks `includes(limit->second.permissions, frame.state_need(body, slot))` instead of `includes(limit->second.permissions, slot.permissions)`. **(Vector 1D)**: When `B` certifies only `["read"]` and `C` (`!C.rebinding`) only reads `"slot:token"` (`state_need = {"read"}`) while declaring `C.state_slots = [{"permissions": ["read", "write"]}]`, `instantiate` emits `C`'s scope with unauthorized `"permissions": ["read", "write"]`.
- **Empirical Counterexample (Reproduced on `build/clean-stage2/prologue`)**:
  Starting from `delegated_observation(stage1.observation(), "read")` (`A -> B -> C` on `request-pool` / `slot:token`):
  - **1A**: Set `B.rebinding.state_permissions = []`, `B.state_slots = []`, remove `C.rebinding`, set `C`'s `slot_accesses[0].access = "write"`. Both `prologue link-templates` and `prologue instantiate` **succeed (`rc=0`)** and emit `scopes[-1].slot_accesses[0].access == "write"`.
  - **1B**: Same `B.rebinding.state_permissions = []`, keep `C.rebinding` with `grant.permissions = ["write"]`, set `C`'s `slot_accesses[0].access = "write"`. Both `link-templates` and `instantiate` **succeed (`rc=0`)** and emit `"write"`.
  - **1C**: Set `A.state_slots = [{"slot_name": "slot:token", "permissions": ["read"]}]`, set `B` & `C` certificates to `["read", "write"]`, set `C` access to `"write"`. Both `link-templates` and `instantiate` **succeed (`rc=0`)** and emit `"write"`.
  - **1D**: Keep `B` certifying `["read"]`, remove `C.rebinding` (leaving `C.state_slots` as `["read", "write"]` and `C` reading). `instantiate` emits `scopes[-1].state_slots = [{'permissions': ['read', 'write'], ...}]`.
- **Minimal Fix**:
  Pass `bool under_certificate` alongside `inherited` in `verify_rebindings`:
  1. Seed/attenuate ceiling permissions from `frame.state_slots` on uncertified ancestors so children cannot exceed an ancestor's declared `state_slots` when `frame.state_slots` declares that key (or require any child state access to be bounded by ancestor ceiling when `under_certificate`).
  2. Once `frame.rebinding.has_value()` (`under_certificate = true`), switch `effective` to **closed-world**: if a parent already had `under_certificate` (or ancestor ceiling), any `key` in `cert->states` absent from `inherited` MUST fail with `ErrorCode::unauthorized_rebinding` (`{}` grant); and for every `slot` in `frame.state_slots` inside `under_certificate`, `effective.find(state_key(slot))` MUST exist and satisfy `std::ranges::includes(limit->second.permissions, slot.permissions)` (while `validation.cpp:73` enforces `state_need <= slot.permissions`).
  3. Add negative regression cases 1A–1D to `stage2_templates.cpp` and `stage2.py`.

---

### `[C-02]` `Must Fix` (`Broken` — `D5` Logic & Semantic Correctness)
**`TemplateLibrary::overlap_qualifications` forges false `"disjoint"` proofs when `fixed`/`constants` differ (`spec.md` Clause 5)**

- **Location**:
  - [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L573-L606) (`TemplateLibrary::overlap_qualifications`)
  - [bindings.cpp](file:///home/prologue/src/engine/core/templates/bindings.cpp#L221-L235) (`TemplateDefinition::bind`)
- **Root Cause**:
  In `TemplateDefinition::bind` (`bindings.cpp:222–223`), `arguments.try_emplace(name, value)` automatically supplies `frame.constants` whenever the caller omits `fixed` parameters. Thus an entry's caller-visible parameter signature is the free set `definition.parameters - definition.fixed`, **not** `definition.parameters`.
  However, `overlap_qualifications` (`selection.cpp:575–584`) makes two unsound assumptions:
  1. Line 575–576 defaults `auto status = "disjoint";` and only runs `prove_overlap` `if (a.parameters == b.parameters)`. If Entry 0 has `parameters = {"c", "x"}, fixed = {"c"}, constants = {{"c", 7}}` and Entry 1 has `parameters = {"x"}, fixed = {}`, `a.parameters != b.parameters` stamps `"status": "disjoint"` without checking!
  2. Even when `a.parameters == b.parameters` (`{"c", "x"}` on both), lines 579–584 intersect `left.constants["c"]` (`1`) with `right.constants["c"]` (`2`) in a single shared `bounds["c"]`, yielding `[2, 1]` (empty) and again stamping `"status": "disjoint"`, even though a caller passing `{"x": 1}` (omitting `"c"`) matches **both** entries!
- **Empirical Counterexample (Reproduced on `build/clean-stage2/prologue`)**:
  Construct a 2-entry library on `output_skip`:
  - Entry 0: `parameters = ["c", "x"]`, `fixed = ["c"]`, `constants = {"c": 7}`, `guard = 0 <= x <= 2`, `observations = [{"x": 0}]`, `repeat_count = 1`.
  - Entry 1: `parameters = ["x"]`, `fixed = []`, `constants = {}`, `guard = 1 <= x <= 3`, `observations = [{"x": 3}]`, `repeat_count = 2`.
  Running `prologue import-templates` succeeds (`rc=0`) and writes into `bindings.overlaps`:
  ```json
  [{"first": "960086f0...", "second": "a31f2e10...", "status": "disjoint"}]
  ```
  Immediately running `prologue query-template` at `parameters = {"x": 1}` fails with `rc=1`:
  ```json
  {"code":"ambiguous_template","detail":"different templates apply at output_skip","pointer":"/selection"}
  ```
- **Minimal Fix**:
  Compare caller-visible free parameter sets `(a.parameters - a.fixed)` vs `(b.parameters - b.fixed)` (if even free parameter sets differ and neither can bind the same caller map, only then are they disjoint; otherwise never default to `"disjoint"` without proof — use `"unproven_template"` if outside solver scope). When free sets match, substitute or alpha-rename `left.constants` into `predicate(left)` and `right.constants` into `predicate(right)` independently before running `prove_overlap` over the shared free parameters `free_params`, passing bound parameter maps (`left.bind(a, point)` / `right.bind(b, point)`) into `same_realization`.

---

### `[C-03]` `Must Fix` (`Broken` — `D5` Logic & Semantic Correctness / `D6` Implementation Quality)
**Runtime native ABI/patch verification (`verify_loaded`) is never invoked on the primary SGLang plugin path and skips unloaded modules/aliases (`spec.md` Clause 9)**

- **Location**:
  - [plugin.py](file:///home/prologue/src/python/prologue/workers/plugin.py#L10-L19) & [observation/plugin.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/plugin.py#L10-L50) & [observers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/observers.py#L244-L285)
  - [model_samples.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/model_samples.py#L341-L345)
  - [hooks.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py#L40-L77) & [native_patch.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py#L45-L83)
- **Root Cause**:
  `spec.md` Clause 9 mandates: *"运行期首个业务 hook 前强制校验完整 revision、补丁 ID、已加载模块来源、owner/alias（含 `schedule_batch.py:88,2051` 与 `allocator_npu.py:7,84`）与函数签名，失配立报 `unsupported_abi`"*.
  Currently `verify_loaded()` is called **exclusively** inside `HookTable.apply()` (`hooks.py:62`):
  1. **Uncalled on primary plugin & `world==1` paths**: In SGLang's general plugin startup (`sglang/srt/plugins/__init__.py:129–141`), `prologue.workers.plugin:install` -> `observation/plugin.py:install` only calls `HookTable(...).install()`, and SGLang itself calls `HookRegistry.apply_hooks()` directly (`__init__.py:141`). Thus `HookTable.apply()` — and `verify_loaded()` — **never executes** across serving capture, host timing, attention timing, or latency runs! (Moreover, `sglang/srt/plugins/__init__.py:135–136` catches and logs `Exception` from `func()`, so verification must also guard the first business hook execution rather than relying solely on `plugin.install()`.) Similarly, `model_samples.py:341–345` only calls `HookTable.apply()` inside `if staged:` (`world > 1`), skipping `world == 1`.
  2. **Vacuous `sys.modules.get` checks before target imports**: Even when `HookTable.apply()` *is* called (`control/workers.py:343`, `scheduler_samples.py:462`), line 62 calls `verify_loaded()` **before** `registry.apply_hooks()` resolves target modules (`L66/74`) and before `Scheduler(...)` imports `allocator_npu` or `scheduler_pp_mixin`. Because `native_patch.py:47–83` guards every check with `if module is not None:` / `if common is not None:` / `if paged is not None:` and never re-verifies when modules load before the first business hook, tampered/unpatched modules or broken aliases (`schedule_batch.alloc_for_extend` when `common` is unloaded) pass silently.
- **Empirical Counterexample (Reproduced in offline container)**:
  1. With `PROLOGUE_SGLANG_REVISION = "0" * 40`, registering a hook via `HookTable.around(...)`, running `HookRegistry.apply_hooks()`, and invoking the hooked SGLang function succeeds (`41 -> 42`) without raising `ContractError(ErrorCode.UNSUPPORTED_ABI, ...)`.
  2. With `schedule_batch` in `sys.modules` holding a non-shared `alloc_for_extend = lambda batch: "TAMPERED"` while `sglang.srt.mem_cache.common` is not yet in `sys.modules`, calling `native_patch.verify_loaded()` returns `None` without error.
- **Minimal Fix**:
  1. Wrap callbacks registered in `HookTable.install()` (and `native_callbacks` entrypoints) with a lightweight gate that runs `verify_loaded()` before the **first business hook** executes (and re-runs `verify_loaded()` whenever `len(sys.modules)` has grown since the last check until all expected loaded owners/aliases in the active mode are verified, or imports/resolves `common` whenever `schedule_batch` is loaded and `paged` whenever `allocator_npu` is loaded).
  2. In `HookTable.apply()`, also run `verify_loaded()` *after* `registry.apply_hooks()` (not only before).
  3. Add unit tests in `stage2.py` verifying that both plugin-applied hooks and broken `schedule_batch` / `allocator_npu` aliases raise `ContractError` with `ErrorCode.UNSUPPORTED_ABI` on first hook invocation.

---

### `[C-04]` `Must Fix` (`Broken` — `D6` Code Implementation Quality / `D7` Non-functional Maintainability)
**`patch_4e155ecc.py` hardcodes Stage-2 and agent-specific paths (`build/clean-stage2`, `/tmp/prologue-codex`) (`spec.md` Clause 9)**

- **Location**:
  - [patch_4e155ecc.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py#L159-L165)
  - [Dockerfile](file:///home/prologue/docker/images/sglang/Dockerfile#L12-L15)
- **Root Cause**:
  `patch_4e155ecc.apply()` enforces:
  ```python
  allowed_roots = (Path("/tmp/prologue-codex"), Path("/workspace/prologue/build/clean-stage2"),
                   Path("/home/prologue/build/clean-stage2"))
  if not any(tree.is_relative_to(root) and tree != root for root in allowed_roots):
      raise ValueError("SGLang patch target must be a Stage 2 build copy")
  ```
  This overfits a production ABI tool and `docker/images/sglang/Dockerfile` to Stage 2 (`clean-stage2`) and an agent scratch path (`/tmp/prologue-codex`), breaking offline patching in any Stage 3+ build directory, external `/tmp/...` staging directory, or non-`/home/prologue` checkout.
- **Empirical Counterexample**:
  Calling `patch_4e155ecc.apply(Path("/tmp/<tmpdir>/sglang"), revision=REVISION)` immediately fails with `ValueError: SGLang patch target must be a Stage 2 build copy`.
- **Minimal Fix**:
  Enforce the actual structural invariant instead of hardcoded directory names: reject `tree` if `(tree / ".git").exists()` (git repo/submodule worktree marker) or if `--repository` is given and `tree` overlaps `(repository / "third_party/sglang").resolve()` (or if `git -C tree rev-parse --is-inside-work-tree` succeeds when `.git` is present in ancestors of the repo's `third_party/sglang`). Update `docker/images/sglang/Dockerfile:12–15` from `/tmp/prologue-codex` to `/tmp/prologue-sglang-build`.

---

### `[C-05]` `Should Improve` (`Fragile` — `D5` / `D6`)
**`link-templates` outputs legacy unaddressed `library.document()` instead of five-layer `addressed_document`, skipping manifests and `overlap_qualifications` in `production.py`**

- **Location**:
  - [commands.cpp](file:///home/prologue/src/engine/tools/commands.cpp#L289-L290) (`link_templates`)
  - [production.py](file:///home/prologue/src/python/prologue/host/acquisition/production.py#L263-L275)
  - [release.py](file:///home/prologue/src/python/prologue/host/libraries/release.py#L24-L26), [release.py](file:///home/prologue/src/python/prologue/host/libraries/release.py#L98-L105)
- **Detail**:
  `compile-templates` (`commands.cpp:210`) and `import-templates` (`commands.cpp:311`) both serialize `addressed_document(digest)` (`schema_version: 2`, `objects`, `entry_index`, `bindings.overlaps`, `import_receipts`). By contrast, `link-templates` (`commands.cpp:290`) writes `library.document()`. Because `template_projection` (`release.py:25`) silently returns legacy documents when `"schema_version"` is absent, multi-rank template assets emitted by `production.py`'s `link-templates` step skip writing `manifests/<key>.json` and never run `overlap_qualifications`.
- **Recommendation**:
  Compute `const auto digest = sglang::contract_identity().at("shared_digest").get<std::string>();` in `link_templates` (`commands.cpp:289–290`) and write `library.addressed_document(digest)`, then assert `"schema_version": 2` on `linked / "0.json"` in `stage2.py:803`.

---

### `[C-06]` `Should Improve` (`Fragile` — `D5`)
**`overlap_qualifications` disables `same_realization` whenever any tensor port, `state_slot`, communication, or child call is present**

- **Location**:
  - [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L585-L602) (`concrete_leaf` / `comparable`)
  - [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L204-L232) (`same_realization`)
- **Detail**:
  `concrete_leaf` sets `comparable = false` whenever a frame has any `children`, `state_slots`, `communication`, or `port.tensor`. When `comparable == false`, line 593 (`return !comparable || same_realization(...)`) unconditionally returns `true`, preventing `prove_overlap` from ever returning `GuardOverlap::ambiguous_template` (`L599–600`) on non-observed shared points for almost every real SGLang action. Empirically, adding one `state_slot` to two conflicting entries (`repeat_count=1` vs `2` on `x in [1,2]`, observed at `x=0` and `x=3`) causes `import-templates` to pass (`"unproven_template"`) instead of rejecting `ambiguous_template` (`rc=1` on `pure_leaf`). Yet `same_realization` (`L204–232`) already compares `local_document()`, `resolved_body()`, and fixed `children` purely from `parameters` without needing runtime tensor buffers or state pools.
- **Recommendation**:
  Allow `comparable = true` for all frames whose `same_realization(*this, left, right, parameters, {})` is independent of runtime `members` and `state_inputs` (i.e., exclude only subtrees containing `map_members`, `row_call`, or `state_input`).

---

### `[C-07]` `Nice to Have` (`D6`)
**`read_frame` does not guard optional object fields against explicit JSON `null`**

- **Location**: [library.cpp](file:///home/prologue/src/engine/core/templates/library.cpp#L334-L345) (compare `L351`)
- **Detail**: While line 351 checks `if (!source.at("state_input").is_null())`, lines 334 and 339–345 check `contains` / `find` on `communication`, `allocations`, `pool_generations`, and `rebinding` without checking `!value->is_null()`, causing explicit JSON `null` to surface raw C++ `"std::get: wrong index for variant"` instead of `std::nullopt` or a pointer-anchored schema diagnostic.

---

## Verified `Sound` (`Leave Alone`)

The following Stage 2 deliverables were independently audited and empirically verified as **`Sound`**:

- **Package A Clean-Room DAG & Static ELFs (`Clauses 1, 2`)**: Strict `prologue_contracts <- prologue_graph <- prologue_templates <- prologue_sglang` chain; `0` `nlohmann/` and `0` `core/legacy/` across all 29 clean-room files and `stage1_headers.hpp.includes` (`18,652` trace lines); all 55 C++ TUs compiled with `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` (`-ffp-contract=off` on `service_model.cpp`, `0` OpenSSL); standalone consumers link without `libprologue_core.a`; both `0555` AArch64 static ELFs (`prologue` `6,086,448` B, `prologue_local_graphs` `4,799,760` B) have `0` `INTERP` and no dynamic section, execute cleanly on bare-metal `openEuler 22.03`, and reject all 3 retired CLI commands (`supplement-template`, `template-evidence`, `join-observation`) with `unknown command`.
- **`InterfaceId` Co-Anchored Dedup & 4-Way Causality (`Clause 4`)**: `interface.cpp:123–247` deduplicates co-anchored `EventId`s prior to `visible_reachability`, projects all 4 port direction combinations, rejects positive-length causal cycles (`ErrorCode::cycle`), and rejects unmapped child boundaries (`ErrorCode::invalid_reference`), verified against an independent BFS oracle (`stage2_templates.cpp:54–105`).
- **Linear `Guard` Arithmetic & Producer Migrations (`Clause 5`)**: `guard.cpp:121–166` truncated-division remainder sign adjustment, `INT64_MIN` overflow checks, GCD + 2-variable equality elimination, `pytorch/shared.py:12–29` `gather_copy_predicate` stride linearization, and `sglang/shared/resources.py:34–43, 270–280` checked page alignment are algebraically exact.
- **Legacy Cost Projection & Atomic Store Rollback (`Clauses 3, 6`)**: `work_costs.cpp` hits frozen `f201084` `stage2_legacy_cost.json` (`3bb88540...`) across distinct intervals (`20`, `17`) without sorting heuristics; `LibraryStore.publish` (`store.py:48–92`) preserves hardlinked definition inodes and `current.json` byte-for-byte on cost failure and stale `expected` base.
- **`map_members` & `K = 0` Invariant (`Clause 7`)**: `member_map.cpp` + `instance.cpp:178–246` satisfy `count=0, sum=0, all=true, any=false, min=null, max=null`, checked `int64` left-fold overflow (`[INT64_MAX, 1, -1]` -> `ErrorCode::overflow`), heterogeneous `prebuilt_*` branches without per-`K` guards, and zero synthetic `entry -> exit` edge at `K = 0`.
- **Package B `sglang_contract.json` & Frozen `cost_families.json` (`Clause 8`)**: 9-key closed schema (`14,150` B, raw SHA `1bd289b4...`, `shared` digest `120cb3f7...`), 8/3/2/1 collective payload rules (`transfer` uniquely `p2p`), `reservation.ready` (`call`/`begin`) & `transfer.complete` (`service`/`end`), C++/Python/packaging byte parity, and untouched `src/shared/cost_families.json` (`521` B, SHA `671453e4...`).
- **Package C Zero Runtime Black-Magic, 3-Phase PP State Machine & Wall-Clock Gates (`Clauses 9, 10`)**: Zero `ast`/`compile`/`exec`/`settrace`/`_getframe` in `src/python/` and `example/`; 3-phase PP callbacks (`slot_begin` -> `slot_selected` strictly after `maybe_prepare_mlp_sync_batch` -> `slot_end` with `retired_slot` + `_pp_launch_batch` check) and `release_target_empty` removal verified; C++ test wall-clock `0.011s < 2.0s`, 5-suite `self-check` `2.49s < 5.0s`, `ruff` clean, `0` `.pyc`, `third_party/sglang` clean.
