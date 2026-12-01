# Stage 2.5(b) Phase 2 — 4-Way Adversarial Cross-Critique (`critique-by-carbon`)

- **Reviewer**: `planner-carbon` (Global System Architecture Planner, `gemini-4-carbon-high`)
- **Reviewed Plans**:
  - `stages/stage-02.5b/plan-neon.md` (`46,588 B`)
  - `stages/stage-02.5b/plan-sol.md` (`95,623 B`)
  - `stages/stage-02.5b/plan-astra.md` (`66,075 B`)
  - Self-audit of `stages/stage-02.5b/plan-carbon.md` (`52,466 B`)

---

## 1. Executive Synthesis Across All 4 Plans

All four plans independently converged on the core architectural pillars of Stage 2.5(b):
1. **Step 0 Atomic Floor Upgrade**: Python `>= 3.11` across `pyproject.toml:8,30` (`target-version = "py311"`), `docker/images/sglang/pyproject.toml:8`, and `src/engine/CMakeLists.txt:134`, keeping bare-host openEuler 22.03 (`glibc 2.34`) scoped strictly to zero-dependency `-static` ELF smokes (`prologue`, `prologue_local_graphs`).
2. **Cleanroom Zero-Throw / Legacy Seam Quarantine**: Retiring `DiagnosticError` and throwing helpers from `src/engine/core/{contracts,graph,templates}` and `src/engine/adapters` into a narrow `src/engine/core/legacy/` bridge header so the mechanical cleanroom gate (`codex-guardrails-and-gates.md:27`) hits **0** matches.
3. **Two-Level Commutative Candidate Semilattice (`01a` & `01b`)**: Separating intra-candidate required conjunction ($\text{Disqualified} \succ \text{Fault} \succ \text{Matched}$) from cross-candidate alternative disjunction ($\text{Ambiguous} \succ \text{Matched} \succ \text{Fault} \succ \text{Gap}$).
4. **Zone-1 Compiled `MapMembers` + Local Dead-Branch Folding (`02a` & `02b`)**: Compiling `Expression` ASTs once in `MapMembers::parse` (`0` runtime `Expression::read` calls in `expand()`) and classifying `0`, `eq(0,1)`, `lt(x,x)` as dead before `interface.cpp` accumulates `branches` or `skipped`.
5. **Hamiltonian `serial_lanes` Chain (`U4-SI-01`), Request-Local Relative-Path Memoization (`⑩ R3-ASTRA-06`), & Python 3.11+ `schema.py` + `ExitStack`/`BaseExceptionGroup`**.

However, deep cross-examination against live repository lines exposes **8 concrete regression / latency / soundness traps** distributed across the peer plans (plus 4 self-audit refinements to `plan-carbon.md`) that `spec.md` must arbitrate explicitly before `builder-sol` writes code.

---

## 2. Adversarial Critique of `plan-neon.md`

### `[CRIT-NEON-01]` (HIGH — Hard Test Regression on `src/engine/tests/stage2.py:546–564` SGLang Historical Pointers)
- **Where**: `plan-neon.md:267` (§4.2 `common/sglang_contract.py`) & `L243` (`adapters/sglang/contract.cpp`).
- **Defect**: `plan-neon` replaces `sglang_contract.py`'s validator directly with `parse_as` + `index_rows`, claiming 100% pointer parity without accounting for the **8 locked aggregate-field pointers** asserted in `src/engine/tests/stage2.py:546–564`.
- **Exact Repo Counterexample**: At `stage2.py:547–564`, mutating `document["action_kinds"][0]["id"] = ""` asserts `(error.code.value, error.pointer) == ("invalid_value", "/action_kinds/id")` in **both** Python `parse_contract` (`L559`) and C++ `stage2_sglang_consumer` (`L564`) — and likewise for `/control_ports/id`, `/control_ports/use`, `/control_ports/payload`, `/signals/port_id`, `/resource_calls/op`, and `/resource_calls/operation`. Generic `parse_as` over `action_kinds: tuple[ActionKindSpec, ...]` emits `"/action_kinds/0/id"`, immediately breaking `stage2_sglang_contract`!
- **Required Fix in `spec.md`**: Keep `schema.py` and `JsonCursor` 100% pure ordinal RFC 6901 (`/action_kinds/0/id`), and place an explicit, small contract-boundary pointer projection in `sglang_contract.{py,cpp}` exclusively for those 8 historical aggregate table-field checks (as `plan-sol:24, 391–393` and `plan-astra:77` specified).

### `[CRIT-NEON-02]` (HIGH — Canonical Digest Drift (`D3`) from Dropping `MapMembers` Raw Preimage in `plan-neon.md:171`)
- **Where**: `plan-neon.md:171` (*"Drop `StructuredValue source_` completely"*).
- **Defect**: Re-emitting `MapMembers::document()` from `Expression::document()` alters `TemplateDefinition::document()` $\to$ `definition_preimage()` $\to$ `DigestDomain::definition` SHA-256 whenever a `map_members` guard or result expression in an existing fixture uses a non-normalized spelling!
- **Exact Repo Counterexample**: `Expression` (`src/engine/core/contracts/expression.cpp:128, 182–195`) strips additive `0` / multiplicative `1` identities and commutes binary `add` / `mul` / `eq` operands into canonical order (e.g., `["eq", "index", 0]` re-serializes as `["eq", 0, "index"]`), whereas sealed `MapMembers::document()` (`src/engine/core/templates/member_map.hpp:24`) preserved the original validated `StructuredValue`.
- **Required Fix in `spec.md`**: Retain an immutable `StructuredValue wire_preimage_` inside `MapMembers` **solely** for `MapMembers::document()` / digest serialization; forbid Zone 2 (`expand`, `interface.cpp`, `selection.cpp`, `validation.cpp`) from ever reading `wire_preimage_`.

### `[CRIT-NEON-03]` (MEDIUM-HIGH — Incomplete Child-Local Disqualification When Fixed `call.try_bind` Overflows in `plan-neon.md:211`)
- **Where**: `plan-neon.md:211` (*"run `call.try_bind(parameters, members)` (overflow $\to$ record `local_fault` and `continue` to remaining siblings/map!)"*).
- **Defect**: When a fixed child call has two arguments — `bad_arg = width + 1` (overflows at `INT64_MAX`) and `ok_arg = mode` (`= 0`) — and that child's own guard requires `mode == 1` (or its `state_input` mismatches) with **no** sibling or `map_members` on the parent to rescue it, skipping `resolve(...)` completely leaves the candidate as `EvalFault("/expression/add")` instead of `EvalRejected`!
- **Required Fix in `spec.md`**: On partial `call.bind` failure, record the argument `Fault` **and** still check child `state_input` plus any child guard conjuncts whose variables all bound cleanly (from succeeded arguments + `frame.constants`); if any evaluable guard/state obligation is `false`, that child evaluates to `Disqualified` (`EvalRejected`), absorbing its own argument `Fault` (`plan-carbon` §4.1.1b, `plan-astra:175`).

### `[CRIT-NEON-04]` (MEDIUM — Frozen `PipelineSlot` Stale-Snapshot & Missing `.has_batch`/`.is_empty_sync` Projection in `plan-neon.md:273`)
- **Where**: `plan-neon.md:273` vs `src/python/prologue/integrations/frameworks/sglang/{abi/native_callbacks.py:78–109, shared/pipeline_calls.py:152,163}`.
- **Defect**:
  1. `pipeline_calls.py:152, 163` reads `slot.has_batch` and `slot.is_empty_sync` directly on the `PipelineSlot` returned by `current_slot(scheduler)`. Replacing those fields with `selection: Selection` without `@property` accessors (or updating `pipeline_calls.py` + external callback consumers) breaks attribute access.
  2. If `PipelineSlot` is `frozen=True` (mutated via `dataclasses.replace` into `_active_slot`) AND `pp_slot` pushes `stack.callback(callbacks.slot_end, initial_state)` before `slot_begin`, then `slot_end` receives the stale initial `Pending()` object instead of the updated `SelectedBatch` / `retired_slot` state, and any callback that cached the `state` reference passed to `slot_begin(state)` never sees `selection` or `retired_slot` updates!
- **Required Fix in `spec.md`**: Keep `PipelineSlot` as `@dataclass(slots=True)` holding immutable `selection: Selection = Pending()` (`Pending | NoBatch | SelectedBatch(empty_sync: bool)`, each `frozen=True, slots=True`) + `retired_slot: int | None = None`, expose `@property def has_batch` and `@property def is_empty_sync` via exhaustive `match self.selection:` + `assert_never` (`(None, None) | (False, False) | (True, empty_sync)`), and push `slot_end` onto `ExitStack` **before** `slot_begin` reading the live slot before `_active_slot.reset(token)` (`plan-astra:262, 274`, `plan-sol:424–450`).

### `[CRIT-NEON-05]` (MEDIUM — Missing Charged-Work Unsplit Serial-Boundary Check in `U4-SI-01` at `plan-neon.md:193–195` & Runtime Guard Evaluation Rule in `02a/02b`)
- **Where**: `plan-neon.md:193–195` vs `src/engine/core/graph/graph.cpp:785–786`; `plan-neon.md:156`.
- **Defect**:
  1. In `graph.cpp:785–786`, a serial lane also rejects `work_finish[*frontiers[resource]] != event` (*"coarse work crosses an unsplit serial resource boundary"*, e.g., `Order` edges `e0 -> e1 -> e2` plus a charged `Work` interval `[e0, e2]` spanning across `e1`). Checking only consecutive adjacency in `lane_adj` accepts `[e0, e2]` in `interface.cpp` even though `CoarseGraph` rejects every instantiation of it!
  2. In `02a/02b`, `classify_member_guard` marks `lt(row.x, row.x)` as `Unsatisfiable` for `interface.cpp` reachability, which is sound **only** if `MapMembers::expand()` still evaluates `branch.guard` on runtime rows that reach that branch (so missing `row.x` or overflowing sub-expressions are never silently erased at runtime).

---

## 3. Adversarial Critique of `plan-sol.md`

### `[CRIT-SOL-01]` (HIGH — `< 2.0 s` CTest Budget Blowup & Stage 1 Drift Risk from Two-Pass `common/io.py` Lexer Rewrite in `plan-sol.md:395`)
- **Where**: `plan-sol.md:395` (§4.1 Python JSON lexer hooks).
- **Defect**: `plan-sol` proposes modifying `src/python/prologue/common/io.py`'s `json.loads` hooks to allocate wrapper tokens/ordered-pair lists for **every** JSON number and object during parsing, followed by a second full-tree Python normalization + copy pass before schema decoding.
- **Concrete Latency & Scope Counterexample**:
  1. As `plan-sol:28, 478` itself notes, sealed `b6fe7cc` runs the 5 parallel CTests in **`1.929 s` against the `< 2.0 s` hard gate (`71 ms` headroom!)**. `common/io.py:decode_json` runs on every JSON artifact across all 5 Python test drivers (`stage1.py`, `stage2.py`). Adding an extra pure-Python full-AST allocation & normalization walk on every `decode_json` call directly threatens the `71 ms` CTest margin!
  2. Stage 1 (`stage1_codec_digest`) already locked `io.py`'s single-pass byte/UTF-8/duplicate-key/float/int64 contract, and `stages/stage-02.5b/brief.md` does not ask to rewrite `io.py`'s JSON lexer.
- **Required Fix in `spec.md`**: Keep `common/io.py`'s single-pass `decode_json` and `canonical_utf8` fast-paths untouched! Construct path-aware RFC 6901 `ContractError` pointers **solely** inside `@cache`-compiled `schema.py` (`parse_as`), and construct error pointers lazily **only when a validation check fails** (zero string concatenation on the happy path!).

### `[CRIT-SOL-02]` (MEDIUM-HIGH — Unnecessary Churn Across ~16 Untouched Stage 3/5 Files in `plan-sol.md:358–367`)
- **Where**: `plan-sol.md:360–366` (§3.6 Stage 3/5 dependency closure).
- **Defect**: By changing `CoarseGraph`'s public row accessors right now, `plan-sol` forces edits across `timeline.cpp`, `timing.cpp`, `communication.cpp`, `dependencies.cpp`, `execution_inputs.cpp`, `service_times.cpp`, `session.cpp`, `cpu_messages.cpp`, `native.cpp`, `service.cpp`, `work_costs.cpp`, `work_features.cpp`, and `service_model.cpp`.
- **Required Fix in `spec.md`**: Combine the best of `plan-neon:17` and `plan-sol:360`:
  1. Keep `CoarseGraph`'s public data vectors (`scopes`, `resources`, `events`, `work`, `edges`) intact as annotated Stage 3/5 compatibility storage until Stage 3/5 refactor them natively, so `timeline.cpp`, `dependencies.cpp`, `communication.cpp`, `timing.cpp`, and `execution_inputs.cpp` require **zero edits**!
  2. Adopt `plan-sol:360`'s brilliant `ActionGraphs` seam: make `sglang::NativeActionGraphs` in `adapters/sglang/actions.{hpp,cpp}` a cleanroom non-throwing class returning `Result<SelectionOutcome_Graph>`, and wrap it in a tiny legacy `ActionGraphs` adapter inside `core/serving/sglang_session.cpp` so `core/serving/session.cpp` and `controller/native.cpp` also require **zero control-flow edits**!

### `[CRIT-SOL-03]` (LOW-MEDIUM — Complete `.local_document()` / `.members().erase(...)` Elimination Must Cover All 45 Baseline Sites)
- **Where**: `plan-sol.md:476` vs `codex-guardrails-and-gates.md:27`.
- **Detail**: `git grep -n '\.members()\.erase\|local_document' -- src/engine` hits **45 lines**, including 14 in `adapters/sglang/{templates,workers,actions}.cpp` (`templates.cpp:353–404`, `workers.cpp:27,124`, `actions.cpp:131`), `graph.cpp:333`, `bindings.cpp:94`, `local.cpp:236`, `library.cpp:58,65,501`, and `production.cpp:260,455,459,561,563`. `spec.md` must replace all 14 adapter map-erosions with constructive `project_object_excluding(...)` (and pass `const StructuredValue & work` to `WorkerBindings::bind` instead of mutating `work.members().erase("expert_traffic")`) so the mechanical `rg` gate returns **0 matches** across all of `core/{contracts,graph,templates}` and `adapters/`.

---

## 4. Adversarial Critique of `plan-astra.md`

### `[CRIT-ASTRA-01]` (HIGH — Same `common/io.py` Two-Pass Token-Stashing Latency Risk in `plan-astra.md:256`)
- **Where**: `plan-astra.md:256` (*"可让标准库解析回调暂存 number token 和有序键对，第一次有 parent pointer 的树遍历完成旧预算、重复键及数值处理"*).
- **Defect**: Identical to `[CRIT-SOL-01]`: stashing raw number tokens and key-value pair lists in `io.py:decode_json` and adding a Python post-pass threatens the `71 ms` headroom under `< 2.0 s` CTest and alters Stage 1's sealed `io.py` byte decoder. Keep `io.py` single-pass and keep path-aware record validation strictly in `schema.py`.

### `[CRIT-ASTRA-02]` (MEDIUM — 9-Slice Plan Re-Edits `selection.cpp` / `validation.cpp` / `instance.cpp` Three Separate Times in `plan-astra.md:280–291`)
- **Where**: `plan-astra.md:285–287` (Slices 3, 4, and 5).
- **Defect**: Touching `selection.cpp`, `validation.cpp`, `instance.cpp`, and `library.cpp` across three consecutive slices (Slice 3 template types $\to$ Slice 4 `MapMembers` $\to$ Slice 5 `CandidateEval`) causes repeated intermediate signature churn and 9 full static-ELF relink cycles. Consolidating into **5 topological slices** (`0: Floor & Contracts` $\to$ `1: Graph` $\to$ `2: Templates (AST + MapMembers + CandidateEval)` $\to$ `3: SGLang Adapter & Legacy Seam` $\to$ `4: Python 3.11+ & Closeout`) edits each C++ target once cleanly.

### `[CRIT-ASTRA-03]` (LOW-MEDIUM — `kw_only=True` Rule in `schema.py` Must Match Actual Dataclass Call Sites)
- **Where**: `plan-astra.md:74` & `plan-sol.md:218` vs `SKILL.md` Law 2.
- **Detail**: Enforcing `kw_only=True` on wire-decoded dataclasses compiled by `schema.py:_compile_plan` is clean because only `schema.py` (via `cls(**kwargs)`) instantiates wire schemas; however, internal non-wire dataclasses like `HookSpec("target", cb)` (`hooks.py:39, 84, 88`: `HookSpec(target, callback, "replace")`) or 1-field sum arms (`SelectedBatch(empty_sync)`) are constructed positionally across existing code and tests (`tests/stage2.py`). `spec.md` must keep positional construction on `HookSpec` (3 fields, `<= 3` per `SKILL.md` Law 2!) and 1-field internal sum variants so existing positional callers in `hooks.py` and `tests/stage2.py` do not break!

---

## 5. Self-Audit & Refinements to `plan-carbon.md` for Unified `spec.md`

Cross-checking `plan-carbon.md` against `plan-neon`, `plan-sol`, `plan-astra`, and live repo lines identifies four concrete improvements where peer designs were sharper and should govern `spec.md`:

1. **Preserve the 8 SGLang Historical Pointers (`stage2.py:546–564`)**: Adopt `plan-sol` / `plan-astra`'s narrow SGLang-boundary pointer mapping so `schema.py` and `JsonCursor` stay 100% ordinal RFC 6901 while `stage2_sglang_contract` passes verbatim.
2. **Retain Immutable `MapMembers::wire_preimage_` for `document()` (`D3`) + Runtime Guard Evaluation**: Adopt `plan-sol:231` / `plan-astra:229, 236` so `MapMembers::document()` preserves un-commuted expression spellings for bit-identical `definition_id` digests while Zone 2 consumes only compiled `MapProgram`, and runtime `expand()` still evaluates `branch.guard` on reached branches so missing row fields or arithmetic overflows are never silently dropped.
3. **Full `U4-SI-01` & `U4-SI-03` Conditions**:
   - In `U4-SI-01`, share `qualify_serial_lane` checking **both** consecutive `(order[k], order[k+1])` serial links **and** `work_finish[order[k]] == order[k+1]` (`graph.cpp:785–786`).
   - In `U4-SI-03`, go beyond typing `resolve_tensor` (`plan-carbon` §4.3.2): verify a **common concrete `WitnessInput{parameters, work}`** through `RowPacking::bind` on both candidates (`plan-sol:305`, `plan-astra:199`) so incompatible member-range requirements (`{16}` vs `{17}` under `16 <= 1 * 32`) yield `unproven_template` rather than false `ambiguous_template /guard`.
4. **Commit-Aware `store.py` Recovery, `PipelineSlot` `SelectedBatch(empty_sync: bool)`, & `TemplateReference` / Private `Id` Polish**:
   - In `host/libraries/store.py`, never unconditionally delete `candidate` on post-swap `fsync` error; invoke `self.recover(LibraryRelease(self.root))` under `.library.lock` via `ExitStack.push`, combining `[primary, cleanup]` in `BaseExceptionGroup` (`plan-sol:408–415`, `plan-astra:266–273`).
   - In `sglang/abi/native_callbacks.py`, model `Selection = Pending | NoBatch | SelectedBatch(empty_sync: bool)` with `@property` projections `has_batch` / `is_empty_sync` for `pipeline_calls.py:152, 163`, and register `slot_end` on `ExitStack` **before** `slot_begin` so `slot_begin` exceptions still unwind `slot_end` $\to$ `_active_slot.reset` in order.
   - In `core/templates/library.hpp` & `core/contracts/ids.hpp`, adopt `plan-neon:46, 100–105` / `plan-sol:178–180, 309`: `TemplateReference = std::variant<LocalEventRef, ImportedSlotRef, ChildExportRef>` (since `imported == true` indexes the parent's `imports` table with `child == null`, rejecting `imported && child.has_value()` at Zone 1), and friend `Id`'s private constructor exclusively to `IndexedTable` rather than exposing a public `from_index`.

---

## 6. Recommended Arbitration Decisions for `stages/stage-02.5b/spec.md`

| Decision Point | Recommended `spec.md` Ruling |
| :--- | :--- |
| **C++ Legacy Seam** | Place `DiagnosticError`, `TemplateGap` exception wrapper, and `unwrap_or_throw` in `core/legacy/stage25_bridge.hpp`; wrap cleanroom `NativeActionGraphs` in a thin `ActionGraphs` adapter inside `core/serving/sglang_session.cpp`; keep `CoarseGraph` public vectors readable for Stage 3/5 so untouched `core/serving/execution/*` requires **0 edits** and cleanroom `rg` (`throw\|try\|catch\|DiagnosticError\|.local_document()\|.members().erase`) returns **0 hits**. |
| **`01a` & `01b` Semilattice** | 2-level non-throwing `CandidateEval`: intra-candidate `Disqualified > Fault > Matched` (evaluating partial-bind child guards/state when one sibling/arg overflows, deterministic canonical tie-break on multiple `Fault`s); cross-candidate `Ambiguous > Matched > Fault > TemplateGap`. |
| **`02a` & `02b` `MapMembers`** | Compile `MapProgram` once at Zone 1 (`0` `Expression::read` in `expand()`); retain immutable `wire_preimage_` strictly for `document()` (`D3` digest conservation); fold `0`, closed constant comparisons, `lt(x,x)` / `2*x==1` / `index` intervals to `PositionMask::Dead` in `interface.cpp` while keeping runtime AST evaluation in `expand()`. |
| **`U4-SI-01`, `U4-SI-03`, `⑩`** | Shared $O(V+E)$ `qualify_serial_lane` (consecutive link + `work_finish` boundary); common concrete `WitnessInput` via `RowPacking::bind` in overlap checks; request-local bounded relative-path `FrameSelection` memoization over typed keys (`0` DOM serialization). |
| **Python `io.py` & `schema.py`** | Keep `common/io.py` single-pass `decode_json` untouched to protect the `< 2.0 s` CTest gate (`71 ms` headroom); build `@cache`-compiled stdlib `schema.py` with lazy error-only RFC 6901 pointer formatting, plus the 8-entry SGLang aggregate-pointer compatibility map at `sglang_contract.{py,cpp}` for `tests/stage2.py:546–564`. |
| **Python `store.py` & `native_callbacks.py`** | Lock-held `ExitStack.push` journal-aware `recover()` + `BaseExceptionGroup` in `store.py`; `@dataclass(slots=True) PipelineSlot` with `Selection = Pending \| NoBatch \| SelectedBatch(empty_sync: bool)`, `@property` `has_batch`/`is_empty_sync`, and pre-`slot_begin` `ExitStack` unwind. |
| **Execution Slices** | **5 topological slices** (`0: Floor & Contracts` $\to$ `1: Graph` $\to$ `2: Templates + 01a/01b/02a/02b/U4/⑩` $\to$ `3: SGLang Adapter & Legacy Bridge` $\to$ `4: Python 3.11+ & Full Gate Receipt`). |
