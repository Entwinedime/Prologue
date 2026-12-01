# Stage 2.5(c) Improvement Build — Wave 1 Task Specification (`C++23 Deepening, Algebraic Fixes & C++ Seeded PBTs`)

## 0. Context, Ground Rules & Skill Activation

You are executing **Wave 1 of 2** of the Stage 2.5(c) retroactive 9-skill improvement build on `/home/prologue` (`refactor/clean-architecture`).
Before editing code, load the matching global skills from `/root/.codex/skills/` (`codebase-design` + `DEEPENING.md`, `ponytail`, `modern-cpp`, `property-based-testing`, `systematic-debugging`, `verification-before-completion`) alongside `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md`, and read:
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-debate-r1.md`
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-sol.md` (Q1–Q3 & Q5 C++ PBT table)
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-carbon.md` (Q1–Q3 & Q5 C++ PBT table)
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-neon.md` (Q1–Q3)

### Strict Boundaries
- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **READ-ALLOWED, WRITE-FORBIDDEN**: `third_party/sglang` (`4e155ecc`), `src/shared/cost_families.json`, `docs/windows/`, `data/`.
- **NEVER run `git commit` or `git push`**, and use **0 NPU card-seconds** (`--runtime runc --network none` on `prologue-modeling:ubuntu24.04`).
- **Scope of Wave 1**: C++23 engine (`src/engine/**` and `CMakeLists.txt` if needed) + C++ test binaries (`stage1_contracts.cpp`, `stage2_templates.cpp`, `stage2_sglang.cpp`, `pbt_seed.hpp`). Leave `src/python/**`, `.agents/skills/**`, and `docs/review-contract.md` untouched for Wave 2 (unless a tiny CLI flag compatibility hook in `stage2_sglang_consumer` is added backward-compatibly so existing `stage2.py` still passes!).

---

## 1. Mandatory C++23 Implementations (`MF-25C-01` through `MF-25C-05` + C++ Half of `MF-25C-10`)

### 1.1 `MF-25C-01` — Delete Zero-Caller Ceremony Headers (`codebase-design` + `ponytail`)
1. Physically delete `src/engine/core/contracts/indexed_table.hpp` and `src/engine/core/contracts/collect_vector.hpp`.
2. Place the 4-line `Overloaded` helper directly in `src/engine/core/contracts/diagnostic.hpp`, update `#include`s in `library.cpp`, `interface.cpp`, `instance.cpp`, `src/engine/CMakeLists.txt`, and `stage1_headers.hpp`, and remove the orphaned `IndexedTable`/`collect_vector` self-test from `src/engine/tests/stage1_contracts.cpp`.

### 1.2 `MF-25C-02` — Cold-Boxed `8 B` Copyable `Diagnostic`, Clean `SelectionGap` Separation & Code-Size De-Bloating
1. **Box `Diagnostic` (`src/engine/core/contracts/diagnostic.hpp` + new `diagnostic.cpp` in `prologue_contracts`)**:
   - Store a cold `Payload { ErrorCode code; std::string pointer; std::string detail; }` inside `std::unique_ptr<const Payload>` with out-of-line ctor, dtor, and cold-path deep-copy ctor/copy-assignment (plus `noexcept` move ctor/move-assignment; if moved-from, handle safely).
   - Provide clean inline/out-of-line accessors (`.code()`, `.pointer()`, `.detail()` — or keep const methods and update the ~37 read sites across `src/engine/`), while keeping `Result<T> = std::expected<T, Diagnostic>` copyable so all ~592 `std::unexpected(x.error())` sites compile cleanly!
   - Assert `static_assert(sizeof(Diagnostic) == sizeof(void *));` and `static_assert(sizeof(Result<std::int64_t>) <= 16);`.
2. **Remove `template_gap` from `Diagnostic`**:
   - Route `SelectionGap` strictly in the value domain via `SelectionResult = std::variant<TemplateEntry, SelectionGap>` (and an equivalent value sum type in `NativeActionGraphs::select/build/outputs` / `local_graphs.cpp` / `sglang_session.cpp`), translating `SelectionGap` to legacy `TemplateGap` ONLY at `core/legacy/result_bridge.hpp` / `sglang_session.cpp` / `local_graphs.cpp` boundaries with zero loss of gap payload!
3. **Eliminate Eager `read_record` Precedence/Stack Bloat & Out-of-Line Hot Templates**:
   - Replace order-sensitive or multi-field `read_record<T>` calls with sequential short-circuit `Result` checks (or remove `read_record` completely if cleaner).
   - Add `extern template` declarations in `json.hpp` + explicit instantiations in `json.cpp` for common `JsonCursor::read<T>` types (`bool`, `int64_t`, `size_t`, `double`, `string`, `vector<string>`, `vector<size_t>`, `set<string>`, `set<size_t>`, `map<string, int64_t>`), and replace giant recursive generic `auto` lambdas (`verify_rebindings` in `bindings.cpp`, `serial_lanes` in `interface.cpp`) with private member methods on local structs.

### 1.3 `MF-25C-03` — Cleanroom Accessor Safety, Checked Integer Narrowing & Direct Projections
1. **Zero Reachable Wire Accessor Exceptions**:
   - Audit and replace all untrusted wire `.at(...)`, `.get<T>()`, `.get_or(...)`, `std::get<...>`, and `.value()` calls inside cleanroom `Result<T>` paths across:
     - `src/engine/adapters/sglang/templates.cpp` (decode framework/environment/domain and each consumed SGLang role's `bindings`/`work` fields via `JsonCursor` rooted at `/environment/...` or `/scopes/<i>/...`, e.g., `signal_wait` missing `device_wait`, `continuation`, `segment`, `streams`, `collective`, `dtype`, `parent`);
     - `src/engine/core/templates/production.cpp` (`L244, 254, 280, 306-308, 472, 480, 483`);
     - `src/engine/core/templates/bindings.cpp` (`L17`, `L215-225` runtime route/parallel/rank/members/channel);
     - `src/engine/core/templates/library.cpp` (`L57-60`), `src/engine/core/templates/instance.cpp` (`L398` `storage.find(...)`), `src/engine/core/contracts/json.cpp` (`validate_release`), and `src/engine/core/graph/wire_ids.hpp` (`L72`).
2. **Eliminate Release `-DNDEBUG` Silent Integer Narrowing (`src/engine/core/contracts/json.hpp:122-172`)**:
   - Constrain implicit `StructuredValue(Integer)` construction to integral types whose entire domain fits signed `std::int64_t` (`bool` separate; `int8..int64`, `uint8..uint32`), and provide an explicit checked conversion (`Result<StructuredValue>`) for `std::size_t` / `std::uint64_t` where runtime values could exceed `INT64_MAX`.
   - Remove or restrict `assert`-only unsigned/narrowing `StructuredValue::get<T>()` in cleanroom code in favor of `JsonCursor::read<T>()`.
   - Also initialize all `__builtin_*_overflow` destination locals (`checked_duration.hpp`, `member_map.cpp`, `guard.cpp`).
3. **Cache `sglang::contract_identity()` & Replace Domain `without_fields` Serialize-Then-Strip**:
   - Cache `raw_sha256`, `shared_digest`, and `identity` once in `sglang::Contract` (`adapters/sglang/contract.cpp`), avoiding repeated SHA-256 and `.value()`.
   - Replace `without_fields(x.document(), ...)` on typed structs (`StateSlot` in `graph.cpp:463`, `CommunicationGroup` in `bindings.cpp:111`, `TemplateDefinition` in `identity.cpp:42`) with direct projection encoders preserving byte-identical wire/digest preimages; replace `local.cpp:71` with `target == lane`, `local.cpp:260` with direct `agreements` encoding, and `validation.cpp:348` with `StateBindings::operator<=> = default`; collapse multi-pass `without_fields` chains on raw maps (`production.cpp`, `adapters/sglang/templates.cpp`) into single-pass filtered builds.
   - **Do NOT rename `CoarseGraph`'s 6 field members in Wave 1** (deferred to Stage 3 per Q3 ruling).

### 1.4 `MF-25C-04` — Sound `MapMembers` AST Position Classification & Concrete-Prefix Cycle Proof
1. **`src/engine/core/templates/member_map.cpp` (`positions()` + shared branch chooser)**:
   - Delete all 12 hardcoded `Json::array` wire pattern checks.
   - Analyze the already-parsed `Expression` AST:
     - `variables.empty()`: evaluate with checked arithmetic (`0 -> none`, non-zero -> `all`, `exact = true` if fault-free).
     - `variables == {index}`: evaluate over non-negative `i` using literal thresholds `k ∈ {0, 1, 2, 3} ∪ {c - 1, c, c + 1 | c >= 2 in AST}` (carefully distinguishing `tail` universality vs partial possibility so `i == 3` or `i >= 3` gives `tail` possibility with `exact = false`, whereas `i >= 2` gives `tail` with `exact = true`!).
     - Any `row.*` variable or possible checked fault: compute conservative `PositionMask` and set `exact = false` (never mark `row.*` guards `exact = true` merely because `index` is absent!).
2. **`src/engine/core/templates/interface.cpp` (Cold-path concrete-prefix witness certification)**:
   - Keep the fast 3-phase abstract frontier walk on the acyclic hot path.
   - Only when `append(...)` detects a candidate cycle: synthesize a bounded set of concrete admitted `work = {"members": [...]}` prefixes of length `1..3` (using stored observations + non-negative threshold values `{0, 1, 2} ∪ {c - 1, c, c + 1}` for referenced `row.*` variables, capped at `<= 64` evaluations) and replay through `body.map_members->expand(work)` + child argument/guard/serial-lane qualification:
     - Emit definite `ErrorCode::cycle /causality` ONLY when a concrete prefix uniquely emits the cyclic child sequence without ambiguity or fault!
     - Otherwise degrade conservatively to `ErrorCode::unproven_template /map_members/body`.
   - Update `stage2_templates.cpp:517-519` (`[skip@0, 1@1, 0@>=2]` is a genuine 3-row cycle -> `ErrorCode::cycle`) and add both `[1@1, 0@>=2]` (missing `i==0` -> `ErrorCode::unproven_template`) and `r-sol`'s `MF-04` fixture (`[emit(0, eq(row.new_tokens, 0)), skip(eq(row.new_tokens, 0)), skip(le(1, row.new_tokens))]` -> `ErrorCode::unproven_template`, positive row expands to 0 children, zero row expands to `ambiguous_template`).

### 1.5 `MF-25C-05` — Unified `TemplateSelection` Viability, Guard Lattice, Semilattice & Memoization
1. **Dynamic Geometry Inside Candidate Viability (`MF-01`)**:
   - In `selection.cpp`, qualify dynamic repeat (`bind_repeat`), copy bytes & layout (`work.copy->bytes`, `resolve_tensor`), and port packing (`RowPacking::bind` when concrete `work_` is present, `resolve_tensor` otherwise) **before** constructing a viable candidate frame (respecting `empty_members_no_effects` on empty mapped input, while still qualifying ports materialized by instantiation). Retain the qualified proof for comparison/instantiation so invalid dynamic geometry (`SymbolicRepeat(0)`) becomes an ordinary `CandidateFault` defeated by any valid sibling and never reports `"covered"`.
2. **Single Strict Bound-Fault Guard Lattice & Unified `query()` (`CARB-MF-03`)**:
   - Implement one canonical conjunction evaluator (`Fault > False > Suspended > True`, tie-breaking faults by canonical `(code, pointer, detail)`) across `Expression` top-level `"and"` spines and `TemplateGuard` (`extents` + `branches`), suspending *only* conjuncts referencing `unavailable` parameters from partial child binding. Bound `false ∧ overflow` and `false ∧ zero_div` MUST return `Fault` in every clause order and in both full and partial modes.
   - Make `TemplateSelection::query` share the single request evaluation and inspect observation coverage only over qualified candidates matching the selected realization (never re-evaluating and aborting on a rejected/faulting sibling's guard!).
3. **Orthogonal `FrameChoice` + Full Semantic `Cuts` Semilattice (`A5-MF-01/02`, `CARB-MF-06`, `MF-02`)**:
   - Model `FrameChoice` via orthogonal commutative/associative/idempotent components: `MatchState = std::variant<NoMatch, UniqueMatch, ParentConflict>`, `min_child_ambiguity`, `min_fault`, `min_map_ambiguity`, and `Cuts` (merging `child_ambiguity` never erases `UniqueMatch`, so `[F1, ChildAmbig, F2]` and `[F1, F2, ChildAmbig]` both yield `min(parent_site, child_ambiguity)`).
   - At each ordinal child `path` in `Cuts`, join by `State > Guard > Parameters`; at equal cause, compare the complete canonical semantic rejection witness (`site`, `role`, `implementation`, `arguments`, `bool(caller)` + `caller->contract`, `detail`, semantic frame/body identity, and normalized `callers` chain). Distinct witnesses yield absorbing `competing_calls`; resolve `/entries/N/frame/...` wire ordinals only when emitting a unique witness.
4. **Pointer-Elided `MemoSite` (`A5-MF-03`, `CARB-MF-08`, `⑩ R3-ASTRA-06`)**:
   - Drop `const TemplateCall *` from `MemoSite`, keying on `(numeric family, sorted owned (param_name, param_value) pairs, members.data(), members.size())` (plus effective work view if distinct within a request).
   - Grow `memo_` lazily (do NOT `reserve(128)` upfront; empty queries report `retained_bytes == 0`), account for owned key + body vector capacity against the `128`-entry / `512 KiB` caps, and cache ONLY unambiguous `UniqueMatch` (`!child_ambiguity && !map_ambiguity && !bodies.empty()`).

### 1.6 C++ Half of `MF-25C-10` + Multi-File `stage2_sglang_consumer` Support
1. Add backward-compatible multi-file batch support to `src/engine/tests/stage2_sglang.cpp` (`stage2_sglang_consumer` accepting `1..N` JSON paths or `--batch` while keeping existing 1-arg invocations 100% unchanged so `stage2.py` can batch all 14 contract vectors in 1 process spawn in Wave 2!).
2. Create `src/engine/tests/pbt_seed.hpp` (`std::mt19937_64` with optional `PROLOGUE_PBT_SEED` env override, printing `(seed, case_index, law)` on failure) and implement the C++ deterministic seeded property suites inside existing registered test binaries (`stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`):
   - **C++ PBT-1 (`stage1_contracts.cpp`)**: 128–256 seeded JSON trees (`depth <= 4`, extreme `int64`, exact binary64 regimes incl. `-0.0`/subnormals, control bytes `\x01..\x1f`, UTF-8, `~`/`/`, shuffled keys + whitespace wire forms) verifying roundtrip, canonical byte idempotence, key-permutation invariance, Release narrowing rejections (`-1 -> size_t`, `UINT64_MAX`), and incremental `Sha256::update` chunk splits (`0,1,55,56,63,64,65,127,128,129` + 32 seeded lengths up to `4096`).
   - **C++ PBT-2 (`stage2_templates.cpp`)**: 48 seeded 3-candidate triples at `0x25C011` across all `6` permutations + duplicate + groupings covering `UniqueMatch`, `SameRealization`, `ParentConflict`, distinct guard cuts, `BoundOverflow`, `ChildAmbiguity`, `SymbolicRepeat(0)`, `PackingFault`, and `MapAmbiguity`, verifying `select_result` == `query` parity, semilattice laws, and `memoize=true == memoize=false` (including `share_observed_bodies` cross-definition hits + `512 KiB` cap).
   - **C++ PBT-3 (`stage1_contracts.cpp` or `stage2_sglang.cpp`)**: 128 random DAGs verifying `visible_reachability` against an independent all-pairs BFS/Floyd–Warshall oracle + 32–48 seeded multi-rank/multi-stream `NativeObservation` DAGs at `0x25C020` verifying `CoarseProjection::project` & `EntryExtraction::extract` bidirectional anchor reachability over **`edges ∪ work`** and exact multiset/sum conservation of atomic `GraphWork` (`∑ repeat_count.value()`), wire-shuffle invariance, and serial-lane diamond/unsplit-skip rejection.
   - **C++ PBT-4 (`stage2_templates.cpp`)**: 48 seeded specializations at `0x25C030` verifying geometry formula oracle, content-addressed `objects.{definitions,interfaces,frames}` invariance under observation/order changes + sensitivity to structural changes, `MapMembers` AST `positions()` soundness + concrete cycle controls (`MF-04`), and **no-throw malformed `StructuredValue` mutation checks** on `TemplateLibrary::read`, `verify_rebindings`, and `sglang::NativeTemplates::describe`.

---

## 2. Wave 1 Verification & Receipt (`stages/stage-02.5c/build-receipt-r1-wave1.md`)

Inside `--runtime runc --network none` `prologue-modeling:ubuntu24.04`, configure/build `/workspace/prologue/build/clean-stage2` in Release with `-std=c++23 -O3 -DNDEBUG -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`:
1. Confirm **0 warnings**, `stage1_header_check` PASS (`0` `<format>`/`<print>`/`nlohmann`/`legacy` leaks, `0` orphan headers in `core/contracts/`), and cleanroom grep `0` `throw`/`try`/`catch`/`.local_document()`/`.members().erase`.
2. Run all 3 compiled C++ test binaries (`stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`) and `ctest --test-dir build/clean-stage2 --output-on-failure --parallel 5` -> confirm **100% PASS** and record measured wall times + before/after static ELF byte sizes of `prologue` and `prologue_local_graphs` (`6,545,368 B` & `5,116,536 B` baseline)!
3. Write concise factual receipt `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/build-receipt-r1-wave1.md`.
