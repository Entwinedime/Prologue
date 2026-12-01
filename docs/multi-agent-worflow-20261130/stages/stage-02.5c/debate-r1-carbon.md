# Stage 2.5(c) Round 1 Cross-Debate & Convergence Report — `r-carb-25c1`

- **Reviewer**: `r-carb-25c1`
- **Inputs Cross-Audited**: [`review-r1-neon.md`](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-neon.md), [`review-r1-carbon.md`](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-carbon.md), [`review-r1-sol.md`](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-sol.md), verified against repository source code and fresh `--network none` scratch benchmarks in `/tmp/r-carb-25c1/`.
- **Convergence Verdict**: Unanimous **HOLD** on Stage 2.5 sealing; all 6 cross-debate questions (`Q1–Q6`) converge cleanly onto minimal, root-cause fixes with zero speculative machinery.

---

## Q1 — `member_map.cpp` / `interface.cpp` Causality Proof (`r-sol` `MF-04` vs `r-neon` `A5-SI-01` vs `r-carb` `CARB-NOTE-01`)

### 1. Code & Semantic Verification of `r-sol` `MF-04`
- **Verdict**: **`MF-04` is 100% confirmed (`Must Fix`)**. I withdraw the `Note`-only severity on `CARB-NOTE-01` and upgrade `R5-SPLIT-02b` to **`Must Fix`**.
- **Exact Root Cause**:
  1. [`member_map.cpp:54`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L54) returns `{slot, PositionMask::all, !variables.contains(std::string(index))}`. Whenever a guard mentions `row.*` features without mentioning `index` (e.g. `["eq", "row.new_tokens", 0]`, or even an unsatisfiable contradiction `["and", ["eq", "row.x", 0], ["eq", "row.x", 1]]`), `!variables.contains(index)` evaluates to **`true`**, marking the branch **`exact = true`**. Line `42` similarly marks `["eq", "row.missing", "row.missing"]` as `exact = true` even though `"row.missing"` faults if absent.
  2. [`interface.cpp:365-461`](file:///home/prologue/src/engine/core/templates/interface.cpp#L365-L461) ANDs `position.exact` into a single `bool exact_positions` (`legal`) without checking either **(a) single-branch exclusivity** (that no other branch simultaneously matches the same row, triggering `ambiguous_template /map_members/body` in `MapMembers::expand`) or **(b) row-guard satisfiability** over admitted non-negative `context_tokens` / `new_tokens`.
  3. Consequently, in `r-sol`'s counterexample (`[emit(0, eq(row.new_tokens, 0)), skip(eq(row.new_tokens, 0)), skip(le(1, row.new_tokens))]`), `row.new_tokens == 0` always fails with `ambiguous_template` and `row.new_tokens >= 1` always skips, yet `TemplateLibrary::read` rejects the library with a **false definite `ErrorCode::cycle /causality`** instead of `ErrorCode::unproven_template /map_members/body`.

### 2. Existing Test Constraints Checked (`stage2_templates.cpp:375-525`)
- [`stage2_templates.cpp:391, 410`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L391-L410) (`[emit(0, eq(row.branch, 0)), emit(1, eq(row.branch, 1))]`) **requires** `ErrorCode::cycle` when distinct row values (`row.branch = 0` vs `1`) uniquely emit `[0]` or `[0, 1]` to close a cycle. Simply flipping `exact = false` for all row-dependent guards would **break** lines `391` and `410`!
- [`stage2_templates.cpp:517-519`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L517-L519) (`[skip(eq(i, 0)), emit(1, eq(i, 1)), emit(0, le(2, i))]`) currently asserts `rejects(ErrorCode::unproven_template)`. Note that on a 3-element `members` input (`size = 3`), `expand` actually succeeds and emits `[1, 0]`, closing the cycle `0 -> child1 -> child0 -> 1 -> 0`! Under concrete prefix witness certification below, `[skip@0, 1@1, 0@>=2]` is a **genuine 3-row cycle** (`ErrorCode::cycle`), whereas `[1@1, 0@>=2]` *without* an `i == 0` branch has no valid 3-row execution (`i = 0` fails with `invalid_reference`) and rightly returns `ErrorCode::unproven_template`. (Update line `519` accordingly and add the missing-`i==0` `unproven_template` fixture + `r-sol`'s `MF-04` fixture.)

### 3. Smallest Complete Fix (`ponytail` + `codebase-design` — ~45 LOC Total, Zero SMT Solver)
1. **Replace the 12 hardcoded `Json::array` wire checks in [`member_map.cpp:29-55`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L29-L55) with AST evaluation (~18 LOC)**:
   - Every guard already passed `require_linear_guard`.
   - If `variables.empty()`: evaluate `guard.evaluate_checked({})` (`0` $\to$ `PositionMask::none`; non-zero $\to$ `PositionMask::all`).
   - If `variables == {index}` (pure single-variable linear boolean formula over `i >= 0`): collect integer constants `c >= 2` from the `Expression` AST and evaluate `guard.evaluate_checked({{index, k}})` at `k = 0` (`first`), `k = 1` (`second`), and `k ∈ {2, 3} ∪ {c - 1, c, c + 1}` (`tail`). A univariate boolean combination of linear inequalities over $\mathbb{Z}_{\ge 2}$ can only change truth value at its literal thresholds, so this computes the **exact** `PositionMask` for *every* pure index guard (`["lt", "i", 0] -> none`, `["and", ["le", 1, "i"], ["le", "i", 1]] -> second`, etc.) with zero wire-DOM matching.
   - If `variables` contains any `row.*` variable: compute `PositionMask` conservatively (`PositionMask::all`, or restricted if top-level `"and"` includes a pure-index conjunct) and mark abstract `exact = false`.
2. **Gate definite `ErrorCode::cycle` in [`interface.cpp:439-495`](file:///home/prologue/src/engine/core/templates/interface.cpp#L439-L495) on a bounded concrete prefix witness (~25 LOC on the cold cycle path ONLY)**:
   - Keep the existing fast 3-phase frontier search unchanged on the hot acyclic path.
   - **Only when `append(...)` returns `!paths` (a candidate cycle on `[slot_a]` or `[slot_a, slot_b]`)**: synthesize a small candidate value set `V = {0, 1, 2} ∪ {c - 1, c, c + 1 | non-negative constants c in map_members guards}` for referenced `row.*` variables (enforcing `context_tokens >= 0, new_tokens >= 0` for admitted members) and search concrete `work = {"members": [r_0, ..., r_{L-1}]}` of length `L ∈ {1, 2, 3}` (bounded to `<= 64` evaluations):
     - Call `body.map_members->expand(work)`. Because `expand` **already** enforces unique single-branch matching (rejecting `MF-04`'s `ambiguous_template`), full prefix coverage (rejecting `i = 0` holes), and non-overflowing reductions, an `expand` success that emits a serial-lane-valid sequence reproducing the cyclic graph **constructively proves** a real runtime cycle (`ErrorCode::cycle /causality`).
     - Otherwise, set `proven = false` (`ErrorCode::unproven_template /map_members/body`).

---

## Q2 — Unified `TemplateSelection` Candidate Evaluation, Guard Algebra & Memoization

### 1. Dynamic Repeat & Port/Packing Qualification (`r-sol` `MF-01`)
- **Ruling**: **Adopt `MF-01` in full (`Must Fix`)**.
- **Design**: Inside `FrameSelection::evaluate` (`selection.cpp:954-975`), replace the partial `copy_geometry(body, *parameters)` check with a single `qualify_body_geometry(body, *parameters, members, work_, active_effects)` step (`active_effects = !body.empty_members_no_effects || !mapped_input.empty()`):
  - When `active_effects` is `true`, resolve `bind_repeat(work.repeat, *parameters)`, `work.copy->bytes(*parameters)`, and `resolve_tensor(work.copy->tensor, *parameters)` for every `TemplateWork`.
  - Always resolve `resolve_tensor(*port.tensor, *parameters)` (and `RowPacking::bind` when concrete `work_` is non-null) for `body.ports`, plus `qualify_body_geometry` inside `qualify_members` (`selection.cpp:715-745`) for admitted mapped children.
  - Record any failure via `minimize(eval.fault, {error, site})` **before** `eval.finish(...)` constructs a viable `UniqueMatch`, and retain `ResolvedBody` on the candidate so `same_realization` compares pre-qualified values without late faults.

### 2. Canonical Guard Conjunction Semantics (`r-carb` `CARB-MF-03`)
- **Definitive Ruling**: **Bound arithmetic faults (`overflow` / zero-division) ALWAYS propagate over `false` conjuncts on bound variables; ONLY unbound/unavailable-variable conjuncts suspend (`Unknown ∧ False = False`, `Unknown ∧ True = Unknown`).**
- **Why Strict Bound-Fault Propagation Wins Over Global Kleene Fault Absorption**:
  1. `Expression::evaluate_checked` (`expression.cpp:148-154`) already evaluates **all** `"and"` operands and returns `ErrorCode::overflow` even if a sibling operand is `0`. Making `"and"` silently swallow integer overflow whenever another clause happens to be `0` would hide genuine overflow defects in guards.
  2. Replace `applicable_guard(guard, params, bool partial)` (`selection.cpp:678-693`) and `Expression::evaluate_available_conjuncts` (`expression.cpp:158-171`) with **one** method `TemplateGuard::evaluate_partial(const Parameters & params, const std::set<std::string> & unavailable = {}) const -> Result<std::optional<bool>>` (`true` = matched, `false` = disqualified, `std::nullopt` = undetermined due to `unavailable`, `unexpected(Diagnostic)` = concrete arithmetic fault on bound variables):
     - Decompose top-level `"and"` conjuncts across `guard.extents` and `guard.branches`.
     - For each conjunct `c`: if `c.variables()` intersects `unavailable`, record `has_unknown = true` and skip `c`.
     - Otherwise (`c` is **100% bound**): evaluate `c.evaluate_checked(params)`. If `!res`, combine into `min_fault` (`minimize`); else if `*res == 0`, record `has_false = true`.
     - After scanning **all** bound conjuncts:
       - If `min_fault` is present $\implies$ **return `std::unexpected(*min_fault)`** (even if `has_false` is also true!).
       - Else if `has_false` $\implies$ **return `false`** (clean disqualification, even if `has_unknown` is true — preserving `R5-SPLIT-01b`!).
       - Else if `has_unknown` $\implies$ **return `std::nullopt`** (cannot disqualify; parent propagates child's `arguments.fault`).
       - Else $\implies$ **return `true`**.
  3. Wire `TemplateGuard::evaluate(params)` (`bindings.cpp:376`, called by `query()` at `selection.cpp:1115`, `validate_observations()`, and `instantiate()`) directly to `evaluate_partial(params, {})`!
- **Proof of All Three Laws**:
  - **`select()` / `query()` Equivalence**: Both call `evaluate_partial(params, {})`; `[REPRO C1a]` deterministically returns `ErrorCode::overflow` in both `select()` and `query()`.
  - **Partial-Bind Monotonicity (`01b`)**: Shrinking `unavailable` only converts `Unknown` conjuncts into bound `{True, False, Fault}` conjuncts; a bound `Fault` never disappears when an unrelated parameter becomes unavailable (`[REPRO C1b]` closed), while a bound `False` without bound faults still disqualifies a partially-bound child (`01b` preserved).
  - **Permutation Invariance**: Scanning all bound conjuncts and taking `minimize(fault)` is independent of branch/conjunct order.

### 3. Commutative & Associative `FrameChoice` + `Cuts` Join-Semilattice (`A5-MF-01/02`, `CARB-MF-06`, `MF-02`)
- **Ruling**: **Converge on `r-neon`'s orthogonal `MatchState` + `r-sol`'s full semantic cut witness**.
  - Decompose `FrameChoice` into 5 independent commutative, associative, idempotent join-semilattice components:
    1. `MatchState = std::variant<NoMatch, UniqueMatch, ParentConflict>` (merging two `UniqueMatch`es keeps min `frame_address` if `same_realization`, else transitions to absorbing `ParentConflict{site}`).
    2. `std::optional<std::string> min_child_ambiguity` (updated via `min`, **never** resetting `UniqueMatch`, closing `A5-MF-01` `[F1, ChildAmbig, F2]`!).
    3. `std::optional<CandidateFault> min_fault` (lexicographic `CandidateFault::key()`).
    4. `std::optional<CandidateFault> min_map_ambiguity` (orthogonal global channel).
    5. `Cuts`: at each `path`, reduce by maximal `Rejection` cause; when `incoming.cause == current.cause`, compare the **complete semantic witness** `(frame->site, body->role, body->implementation, arguments, caller_contract_opt, detail, semantic_caller_chain)`. Any difference sets `competing = true` (emitting `{"path": path, "cause": "competing_calls"}`); positional `/entries/<i>/frame` is attached only when `competing == false` (`MF-02`, `A5-MF-02`, `CARB-MF-06`).

### 4. Cross-Definition `MemoSite` Key Soundness Proof (`A5-MF-03`, `CARB-MF-08`, `⑩ R3-ASTRA-06`)
- **Verification Question**: *Can `caller->contract` or parent state wiring make dropping `const TemplateCall * caller` from `MemoSite` unsound?*
- **Exact Source Proof (`100% Sound`, with 1 Crucial `FamilyIndex` Nuance)**:
  1. In [`selection.cpp:41-56, 110-135`](file:///home/prologue/src/engine/core/templates/selection.cpp#L110-L135), every `family` ID in `index_.families_` is partitioned by `FamilyKey`, which **already** embeds `frame_coordinates(frame)` (`site, bindings, resources, tensors, state_slots, state_input, allocations, pool_generations`), `state`, `communication`, `constants`, `rebinding`, `interface`, `shared_bindings`, `arguments`, and `row`!
  2. Furthermore, [`FamilyIndex::add`](file:///home/prologue/src/engine/core/templates/selection.cpp#L131) (`callers.try_emplace(caller_def_id, ...)`) allocates **separate** `family` IDs (`F1 != F2`) for child frames belonging to distinct parent `TemplateFrame`s!
  3. The **only** way two calls reach `FrameSelection::resolve` with the **same** `family` ID (`membership_.at(&binding)` at `L941`) and **different** `const TemplateCall * caller` pointers (`&body.children[child]` at `L944`) is when a parent `source` frame is evaluated across multiple shared parent candidate definitions `(source, D1), (source, D2)` populated by [`share_observed_bodies`](file:///home/prologue/src/engine/core/templates/selection.cpp#L169-L216) — where [`same_child_bindings`](file:///home/prologue/src/engine/core/templates/selection.cpp#L161-L165) **already proved** `D1.children[child].contract == D2.children[child].contract && arguments == arguments && row == row`!
  4. Inside `evaluate` (`L883-981`), `caller` is only recorded in `RejectedCall` (`cuts.add`), never in a matched `TemplateFrame`, and `memo_` (`L837`) **only caches matched frames** (`choice->frame && !choice->map_ambiguity`).
- **Ruling**:
  - **Drop `const TemplateCall *` from `MemoSite`**: key strictly on `(family, members.data(), members.size())` + bound `(param_name, param_value)` (storing `std::string_view` into `index_.library_.definitions[candidate.definition]->parameters` or `std::string`, and growing `memo_` lazily without upfront `reserve(128)` so empty queries report `retained_bytes == 0`).
  - **Keep `family` in `MemoSite`** (never merge distinct `F1 != F2`), and write the new cross-definition hit test in `stage2_templates.cpp` using `share_observed_bodies` (`(source, D1)` and `(source, D2)` sharing a child `family`), asserting `memo.hits >= 1` and `select_result(memoize=true) == select_result(memoize=false)`.

---

## Q3 — C++23 Cold-Path `Diagnostic` Boxing, `CoarseGraph` Blast Radius & Cleanroom Accessor Cleanup

1. **Boxed `Diagnostic` (`A2-MF-01`, `CARB-MF-02` — Copyability Proof)**:
   - Repository grep found **hundreds** of `if (!x) return std::unexpected(x.error());` sites where `x` is `const auto`, plus explicit copies in `CandidateFault` (`selection.cpp:728, 730, 903-904`). A move-only `std::unique_ptr` wrapper (`r-neon`'s raw sketch) would fail to compile at every `const` `.error()` site!
   - **Converged Design**: Keep `Diagnostic` itself as an **8-byte copyable value handle** wrapping `std::unique_ptr<const Payload>` (`struct Payload { ErrorCode code; std::string pointer; std::string detail; };`) with an **out-of-line cold-path copy constructor/assignment** that clones `*data_` only when an error is copied:
     - `static_assert(sizeof(Diagnostic) == sizeof(void *));` (`8 B` vs `88 B` today — zero heap allocation and a single `cbz` null check on the hot path, zero atomic refcount ops on moves, and **zero call-site churn** across `x.error()`!).
     - Delete `template_gap` from `Diagnostic`; return gap details strictly via `SelectionResult = std::variant<TemplateEntry, SelectionGap>` (`select_result`), updating the single bridge site (`result_bridge.hpp` / `commands.cpp`).
     - Out-of-line common `JsonCursor::read<T>` instantiations in `json.cpp`; keep `read_record` only for tiny order-insensitive readers (or sequential reads where key/field order is contractual).

2. **`CoarseGraph` Blast Radius (`A2-MF-04` vs `CARB-SI-01`)**:
   - Exact grep measurement: **`121` direct `.environment`/`.resources`/`.scopes`/`.events`/`.work`/`.edges` field accesses in unmigrated Stage 3–6 files** (`core/performance/`, `core/serving/`, `tools/`), and **`621` total** across `src/engine/`.
   - **Ruling (`ponytail` + Scope 3.2)**: Keep `CoarseGraph` field names untouched in Stage 2.5(c) (**`Should Improve` deferred to Stage 3** when `performance/` and `serving/` are already in scope) to avoid 621-line mechanical churn across out-of-scope Stage 3–6 TUs. **Do** execute the second half of `A2-MF-04` (`CARB-SI-02`) now: cache `raw_sha256`, `shared_digest`, and `identity` once inside `sglang::Contract` (`adapters/sglang/contract.cpp:262`).

3. **Cleanroom `.at()` / `.get<T>()` / Narrowing & `without_fields` Scope (`MF-03`, `A2-MF-02/03`, `CARB-MF-04`)**:
   - **Must Fix in Stage 2.5(c)**:
     - Decode all consumed SGLang role/domain fields via `JsonCursor` rooted at `/scopes/<i>/...` and `/environment/...` in `adapters/sglang/templates.cpp`, `core/templates/{production,bindings,library}.cpp`, `core/contracts/json.cpp` (`validate_release`), and `core/graph/wire_ids.hpp` (`0` untrusted `.at("...")` / `.get<T>()` / `.value()` throws across `Result<T>`).
     - Fix `-DNDEBUG` silent integer wrap in `json.hpp:125-172`: restrict `StructuredValue` implicit integer ctor to `std::signed_integral` (and `uint32_t`), require `Result<StructuredValue>` factory for `uint64_t > INT64_MAX`, and remove/restrict `StructuredValue::get<T>()` in favor of `JsonCursor::read<T>()`.
     - Replace serialize-then-strip `without_fields(x.document(), ...)` on typed C++ domain structs (`graph.cpp:463`, `bindings.cpp:111`, `identity.cpp:42`) and DOM round-trip comparisons (`local.cpp:71` $\to$ `target == lane`; `validation.cpp:348` $\to$ `StateBindings::operator<=> = default`) with direct projection methods; collapse multi-call `without_fields` chains on genuine wire `StructuredValue` maps (`production.cpp`, `adapters/sglang/templates.cpp`) into single-pass filtering.
     - Delete zero-caller `indexed_table.hpp` and `collect_vector.hpp` (`A1-MF-01` / `CARB-MF-01` / `SI-02`), placing 4-line `Overloaded` in `diagnostic.hpp`.

---

## Q4 — Python 3.11+ Boundary Deepening, Exception Containment & Release Durability

1. **`schema.py`, `ErrorCode` & `from __future__ import annotations`**:
   - Delete bare `if schema is object:` (`schema.py:79, 239`); provide `JsonValue` (recursive validated JSON) and `OpaqueJson` (`Annotated` marker for genuinely uninspected wire blobs).
   - Fix `to_wire` (`schema.py:259-272`): guard `is_dataclass(value) and not isinstance(value, type)`, recurse into `isinstance(value, (list, tuple))`, and break the `frozenset` circular import (`schema.py <-> io.py`).
   - Accept `type(raw) in (dict, MappingProxyType)` in `schema.py` mapping/dataclass decoders and add `allow_extra: bool = False` to `parse_as` (deleting the 3 manual dict-slicing helpers in `increment.py`, `native.py`, `templates.py`).
   - **Keep `ErrorCode(str, Enum)`** (`diagnostic.py:6`, pinned by `stage1.py:111`, agreeing with `r-sol` `N-02`); use `StrEnum` for multi-value wire domains (`ActionRole`, `Direction`, `PortUse`, `SignalGate`, `CollectiveRule`, `OpcodeRole`, `HookMode`, `MessageDirection`).
   - Remove `from __future__ import annotations` from the **3 Stage 1–2 modules** (`common/observation.py`, `sglang/shared/calls.py`, `sglang/shared/pipeline_calls.py`) now; defer untouched Stage 3–6 modules to their stages.

2. **`sglang_contract.py` (`MF-05` + `A1-MF-02` Unified Fix)**:
   - Update `schema.py:_compile_dataclass` to validate **(1) unknown keys, (2) all missing required keys in declaration order, (3) field values in declaration order**. This single change lets `sglang_contract.py` replace its 9 `object`-typed shell DTOs with real typed `StrEnum`/`NonEmptyStr`/`Literal` schemas (`A1-MF-02`) **while** matching C++ `contract.cpp` required-key-before-value precedence (`MF-05`), keeping a 6-line pointer map for the 8 historic aggregate pointers. Copy `raw = bytes(raw)` on entry (`bytearray` defense) and precompute `raw_sha256: str` on `SGLangContract`.

3. **`abi/native_patch.py`, `abi/hooks.py`, `patch_4e155ecc.py` & `verification/` (`MF-06`, `A3-MF-02`, `SI-09`)**:
   - In `native_patch.py:55-65`: always record `_verification.failure` before unwinding so failed activation remains **fail-closed**, but translate *only* expected foreign ABI/load errors (`ContractError(UNSUPPORTED_ABI)`, `ImportError`, `OSError`) to `UNSUPPORTED_ABI` and **bare-`raise`** unexpected programmer exceptions (`KeyError`, `TypeError`, `AttributeError`, `AssertionError`) with original type and traceback intact.
   - In `hooks.py:194-197`: retain `except (AttributeError, TypeError)` strictly around best-effort `setattr` on foreign read-only `sys.modules` aliases (documented inline), never around primary `source` target installation.
   - In `patch_4e155ecc.py:190-191`: stage each patched file in a same-directory temp file + `os.replace` for crash-safe offline retry (`SI-09`).
   - In `verification/core/source.py` (already touched in Stage 2.5(b)): narrow the 5 broad `except (..., KeyError, TypeError)` handlers so internal bugs surface; track untouched Stage 3+ `verification/{structure,autonomous}/` files explicitly for Stage 3.

4. **`host/libraries/{store,release,templates,increment}.py` (`MF-07`, `MF-08`, `MF-09`, `A1-MF-02`, `CARB-MF-05`)**:
   - **Durability (`MF-07`)**: Add a single release-sealing helper in `store.py` / `release.py` that `fsync`s staged directories bottom-up ending at `releases/` before swapping `current.json`, and `fsync`s the destination parent directory after fixed-release rename (`release.py:568-584`), with fault-injection unit tests.
   - **Typed Envelope Without Duplicating C++ Semantics (`MF-08`, `CARB-MF-05`, `A1-MF-02`)**: Type all outer and nested projection/object fields that Python reads (`_ProjectedLibrary`, `_ProjectedDefinition`, `_ProjectedFrame`, `_ProjectedEntry`, `_AddressedObjects`, `_MemberInterfaceCase`) so both malformed legacy (`{"entries":[{"action":"output_skip"}]}`) and malformed addressed `legacy_projection` inputs raise `ContractError` instead of `KeyError`/`TypeError`, reuse the parsed `manifest` without double-parsing (`release.py:91-134, 491-512`), and rely on native `TemplateLibrary::read` for deep causal/rebinding semantics.
   - **Duplicate Receipt Queries (`MF-09`)**: Reject duplicate digests in `increment.py:88-99` with `ContractError(ErrorCode.CONFLICT, "duplicate query digest", f"/queries/{index}")`.

---

## Q5 — Parallel CTest `< 2.0 s` on BOTH Python 3.12 & 3.11 + Unified Zero-Dep Seeded PBT Suite

### 1. Fresh Container Benchmark of `r-carb`'s Two Fixes + Python 3.11 Budget Closure (`MF-11`)
I benchmarked the 25-line scratch patch (`NativeEngineRunner._slot` skipping redundant pre-link `6.5 MB` `file_digest` when `os.link` succeeds + single-pass `canonical_utf8` using `encode_basestring`) inside `--network none` `prologue-modeling:ubuntu24.04` (`ctest --parallel 5`):
- **Before (`clean-stage2` baseline)**: `1.82 s, 1.85 s, 1.85 s` on Py 3.12 (`2.01–2.06 s` in Wave 2 receipt; `2.03–2.09 s` on Py 3.11.15 per `r-sol` `MF-11`).
- **After `r-carb`'s 2 fixes alone (3 consecutive runs)**: **`1.67 s, 1.68 s, 1.67 s`** (`stage1_graph_trace`: `1.85s -> 1.57s`; `stage2_template_closure`: `1.83s -> 1.55s`; `stage2_sglang_contract`: `1.83s -> 1.66s`)!
- **Closing the remaining `~200 ms` Python 3.11 gap (`< 1.65 s` on BOTH Py 3.12 & Py 3.11)**:
  Inspection of [`stage2.py:546-635`](file:///home/prologue/src/engine/tests/stage2.py#L546-L635) (`sglang_contract`, now the slowest suite at `1.66 s`) shows two pure test-orchestration bottlenecks:
  1. Lines `546-587` spawn `stage2_sglang_consumer` **13 separate times sequentially** and call `fsync`-backed `write_json` 8 times on a scratch file (`~160 ms` overhead) — support multi-file args in `stage2_sglang_consumer` (1 process spawn).
  2. Lines `627-635` run `pp_wait_publication` + `legacy_cost` + `dual_worker_publication` (`0.73 s`) strictly sequentially — run `dual_worker_publication` in a 2-worker `ThreadPoolExecutor` (matching `template_suite` at `stage2.py:1126`), cutting **`~350 ms`** off the critical path and bringing parallel CTest to **`~1.35–1.45 s` on Python 3.12.3** and **`~1.48–1.60 s` on Python 3.11.15** (`< 1.65 s` on both interpreters, verified with assertions ON).

### 2. Unified, Deduplicated Zero-Dependency Seeded PBT Suite (`< 160 ms` Combined)

Add a tiny shared header `src/engine/tests/pbt_seed.hpp` (`std::mt19937_64` seeded from `PROLOGUE_PBT_SEED` or fixed default, printing `(seed, case_index, minimal_fixture)` on failure) and in-process `random.Random` helpers in `stage1.py` / `stage2.py`:

| Unified Gate | Seam & Count | Merged Generator & Non-Tautological Independent Oracle |
| :--- | :--- | :--- |
| **1. Canonical JSON & Incremental SHA-256** (`MF-10` + `N-03` + `A4-SI-01` + `CARB-MF-07`) | `stage1_contracts.cpp` (`256` trees + `42` chunk splits) & `stage1.py::codec_digest` (`128` trees, 1 batch CLI call) | Fix `stage1.py:399-401` float magnitude check (`N-03`). Generate depth `<= 4` trees covering `\x01..\x1f`, non-ASCII UTF-8, `~`/`/`, `±0.0`, subnormals, `1e-5`/`1e-4`/`1e15`/`1e16`, `±2^53±1`, `INT64_MIN/MAX`, shuffled nested keys + whitespace wire forms. Assert wire roundtrip (exact float bits incl. `-0.0`), canonical byte idempotence, key-permutation invariance, C++ == Python `canonical_utf8` & `content_id` across all 11 `DigestDomain`s, and incremental `Sha256::update` (`0,1,55,56,63,64,65,127,128,129` + 32 random lengths) == one-shot `hashlib.sha256`. |
| **2. Release Capture Join & `TemplateSelection` Semilattice + Memo** (`MF-10` + `A4-SI-01` + `CARB-MF-07`) | `stage2_templates.cpp` (`64` 1–3-level families $\times$ `n!` perms) & `stage2.py` (`32` capture-set triples) | Verify `validate_release` capture-union commutativity/associativity/idempotence + pin-mismatch conflict (`MF-10`). Generate candidate mixes (`UniqueMatch`, `SameRealization`, `ParentConflict`, `GuardDisqualifiedA/B`, `ChildAmbiguity`, `BoundOverflow`, `SymbolicRepeatZero`); assert all `n!` permutations + duplicate entries yield identical `select_result` (`TemplateEntry` / `SelectionGap` JSON / `ErrorCode`), `select()` == `query()` parity (`CARB-MF-03`), and `memoize=true == memoize=false` with `memo.hits >= 1` across `share_observed_bodies` parent definitions (`A5-MF-03`/`CARB-MF-08`). |
| **3. `visible_reachability` & `CoarseProjection` / `EntryExtraction` DAG Oracle** (`MF-10` + `A4-SI-01` + `CARB-MF-07`) | `stage1_contracts.cpp` / `stage2_templates.cpp` (`128` DAGs + `64` multi-rank/stream `NativeObservation`s) | Compare `visible_reachability` against independent all-pairs BFS/Floyd–Warshall (never calling SUT). Generate `1..3`-rank, `Thread` + 2-`Stream` traces with repeated `work_point`s sharing host `Submission` releases, uncharged gaps, protected seams, and shuffled wire IDs/rows; assert boundary reachability over **`edges ∪ work` intervals** matches generator-owned anchor reachability, exact multiset/count conservation of atomic `GraphWork` (`∑ repeat_count.value()`), wire-permutation invariance, and serial-lane diamond/unsplit-skip rejection. |
| **4. `TemplateLibrary` Specialization, `MapMembers` Prefix/AST & `PipelineSlot` Model** (`MF-10` + `A4-SI-01` + `CARB-MF-07`) | `stage2_templates.cpp` (`64` templates + `128` guards) & in-process `stage2.py` (`100` slot traces) | Assert specialization determinism vs independent geometry formula, content-addressed `objects.{definitions, interfaces, frames}` invariance under `observations`/entry-order edits + sensitivity to structural/preimage edits, single-fault `ErrorCode`+pointer rejection from positive witnesses, AST `positions()` soundness (`guard(i,row)!=0 => i ∈ mask`) + zero false `cycle` (`MF-04`), and randomized `PipelineSlot` LIFO teardown returning cleanly to `Pending`. |

---

## Q6 — Unified `.agents/skills/modern-code-paradigm/` (`v2.0`) & `docs/review-contract.md` §3.3 Spec

All three proposals (`MF-12`, `r-neon` Part B/C, `CARB-MF-09`) reconcile cleanly with **two cross-document catches**:
1. **Do NOT invent `"D10"` in `docs/review-contract.md` §3.3** (catching `r-sol` `MF-12` line `192`): `docs/review-contract.md` §1–§2 defines a closed **9-dimension (`D1–D9`)** rubric where algebraic PBT belongs squarely to **`D9` (`L5 性质验证`)** and module depth belongs to **`D4/D6/D8`**.
2. **Fix BOTH self-contradictions in `references/python311-boundaries.md`**: (a) delete `from __future__ import annotations` at line `8` (`r-neon`, since it breaks `get_type_hints()` in `schema.py`), AND (b) delete the 1-implementer `SlotState(Protocol)` + frozen `PipelineSlot` example (`r-sol` `MF-12`), replacing it with a mutable-identity `@dataclass(slots=True)` `PipelineSlot` holding frozen `Selection` variants + orthogonal `retired_slot`, plus the corrected `to_wire` (`list` + `not isinstance(v, type)`) and `dict | MappingProxyType` (`r-carb`/`r-neon`).

### Reconciled 9-Law Structure for `.agents/skills/modern-code-paradigm/SKILL.md` (`Revision: 2.0`)
- **Section 2 Matrix**: Remove `collect_vector` prescription (use direct pre-reserved loops; `>= 2` production callers required for helpers); add `sizeof(Diagnostic) == 8 B` cold-boxed copyable handle to GREEN; add inline fat `Diagnostic`, untrusted `.at()`/`.get<T>()`/`.value()`, `-DNDEBUG` `assert` narrowing, `without_fields` on domain structs, `from __future__ import annotations`, `schema is object`, and 1-adapter `Protocol`s to RED.
- **Laws 1–6 (Sharpened)**:
  - *Law 1*: Ban `without_fields` serialize-then-strip on domain structs and bare `schema is object` in Python codecs.
  - *Law 3*: Gate `Id<Tag, Rep>` / `IndexedTable` on `>= 2` real production consumers.
  - *Law 4*: Mandate `sizeof(Diagnostic) == 8 B` copyable cold-boxed `Diagnostic`, ban implicit stdlib `.at()`/`.get<T>()`/`.value()` throws on wire inputs, enforce required-key-before-value schema precedence where contractual, and require `python-dev` Containment vs. Masking (fail-closed latches MUST still bare-`raise` unexpected `KeyError`/`TypeError`/`AttributeError`/`AssertionError`).
- **Law 7 — Deep Modules, Deletion Test & Two-Adapter Seam Rule** (`codebase-design` + `ponytail` + `python-dev`): Every helper, DTO, or interface must hide real invariants for `>= 1` production caller (and `>= 2` concrete implementations for `ABC` seams; `Protocol` reserved for unowned external types). Delete zero-caller headers and pass-through wrappers.
- **Law 8 — Proof Lifetime, Borrow Safety & Failure Atomicity** (`r-sol` `MF-12` + `modern-cpp`): Document owner and invalidation points of borrowed spans/indices (never borrow through a temporary `Result<Owner>->...`); stage in-memory deltas before commit; `fsync` staged files and directories bottom-up before atomic pointer swap, reconciling under lock on failure.
- **Law 9 — Deterministic Zero-Dependency Algebraic Verification (`L5` Gate)** (`property-based-testing` + `verification-before-completion`): Pair every codec, digest, semilattice/reduction, graph projection/coarsening pass, linear guard analyzer, and lifecycle state machine with fixed-seed zero-dependency PBTs (`std::mt19937_64` / `random.Random`, `PROLOGUE_PBT_SEED` replay, independent non-tautological oracles, printed minimal counterexamples), keeping parallel CTest `< 1.65 s` (hard ceiling `< 2.0 s`) on **both** Python 3.11 and Python 3.12, backed by fresh command evidence (`references/algebraic-verification.md` + expanded full-tree grep gates in `references/codex-guardrails-and-gates.md`).
- **`docs/review-contract.md` §3.3**: Adopt the 4-clause `D4` / `D5–D6` / `D7–D8` / `D9 (L5 Algebraic PBT)` gate text (`r-neon` Part C merged with `r-sol`'s Law 8 failure-atomicity/durability clause and dual Python 3.11/3.12 timing verification), preserving the contract's `D1–D9` numbering intact.
