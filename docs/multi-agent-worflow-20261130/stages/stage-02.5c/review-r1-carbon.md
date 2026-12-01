# Stage 2.5(c) Round 1 Independent Blind Review — `r-carb-25c1`

- **Reviewer**: `r-carb-25c1` (Semantic Soundness, Property-Based Testing & Empirical Verification Prosecutor)
- **Primary Depth**: Axis 4 (`property-based-testing` zero-dependency seeded domain generators, non-tautological oracles, tautology/vacuity audit & CTest `< 2.0 s` wall-clock engineering) + Axis 5 (Stage 2 carry-forward semantic closure, `sglang-patched` offline Docker compatibility, and `.agents/skills/modern-code-paradigm/` v1.0 → v2.0 + `docs/review-contract.md` §3.3 upgrades), with full coverage across Axes 1–5.
- **Verdict**: **HOLD Stage 2.5 sealing pending Stage 2.5(c) improvement build** (`9 Must Fix`, `4 Should Improve`, `2 Note`).

---

## 1. Independent Air-Gapped Empirical Verification Receipt (`verification-before-completion`)

All repository paths were mounted strictly read-only (`-v /home/prologue:/workspace/prologue:ro`) inside `--network none` containers (`prologue-modeling:ubuntu24.04` and `prologue-sglang-env:ubuntu22.04`), writing scratch harnesses and temporary CTest state exclusively under `/tmp/r-carb-25c1/`.

| Verification Gate | Command / Environment | Empirical Measurement | Status |
| :--- | :--- | :--- | :--- |
| **Frozen Assets** | Host `sha256sum` & `git -C third_party/sglang` | [`cost_families.json`](file:///home/prologue/src/shared/cost_families.json) = `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199` (`521 B`); `third_party/sglang` = `4e155ecc31af486c2878af4943a41c8378f69525` (`git status --short` empty) | **PASS** |
| **Toolchain & `hypothesis` Absence** | `--network none` `prologue-modeling:ubuntu24.04` & `prologue-sglang-env:ubuntu22.04` | `g++ 13.3.0`, `Python 3.12.3` (`find_spec("hypothesis") == None`), `Python 3.11.15` (`find_spec("hypothesis") == None`), `ruff 0.15.20` (`All checks passed!`) | **PASS** |
| **Static ELF Purity & Binary Growth** | `file`, `readelf -d`, `stat -c "%s"` on `build/clean-stage2` vs `f201084-build` | `prologue` (`6,545,368 B`, up `+590,664 B` from `5,954,704 B` at `f201084` / `+315,360 B` in Wave 2) & `prologue_local_graphs` (`5,116,536 B`): static AArch64 ELF, *"There is no dynamic section in this file."* | **WARN (`CARB-MF-02`)** |
| **Cleanroom Literal Grep Gates** | Host/container `grep` on `core/{contracts,graph,templates}` & `adapters` | `0` `\bthrow\b|\bcatch\s*\(`, `0` `.local_document()`, `0` `.members().erase`, `0` `#include <format>` in `.hpp` — **BUT hidden `.at()` / `.get<T>()` / `.value()` throws remain (reproduced below)** | **FAIL (`CARB-MF-04`)** |
| **Compiled C++ Unit Binaries** | `--network none` `prologue-modeling:ubuntu24.04` | `stage1_contracts_test`: `2.17 ms`; `stage2_templates_consumer`: `45.55 ms`; `stage2_sglang_consumer`: `4.03 ms` (`51.75 ms` combined) | **PASS** |
| **Parallel CTest (`< 2.0 s` Gate)** | 3 consecutive `ctest -j $(nproc)` runs in `prologue-modeling:ubuntu24.04` | Run 1: `1.82 s` (`graph_trace 1.82s`, `sglang_contract 1.81s`, `template_closure 1.80s`, `codec_digest 1.56s`, `native_runner 1.38s`); Run 2: `1.85 s`; Run 3: `1.85 s`. Note [`build-receipt.md`](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/build-receipt.md#L23) recorded `2.009 s`, `2.024 s`, `2.061 s` on 3/4 runs! | **FRAGILE (`CARB-MF-02`)** |
| **Portable CLI & Import Isolation** | `prologue-cli self-check` & `sys.modules` audit | `self-check` wrapper overhead + 5-way CTest passes `< 2.5 s` (`0.573 s` direct runner check); `0` eager `torch`/`torch_npu`/`sglang`/`acl` imports in `common.io`, `common.schema`, `host.cli.cli`, `workers.plugin` | **PASS** |
| **`sglang-patched` & Collector Wheel** | `--network none` `prologue-sglang-env:ubuntu22.04` (Py 3.11.15) | [`patch_4e155ecc.py`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py) hash-verified + idempotent across all 6 SGLang files (`9.60 ms`); simulated [`Dockerfile`](file:///home/prologue/docker/images/sglang/Dockerfile#L46-L70) staging + `pip install --no-deps --no-build-isolation` built `prologue_collection-0.0.0-py3-none-any.whl` and imported `workers.plugin`, `common.schema`, `abi.hooks`, `shared.calls` offline | **PASS** |

---

## 2. Summary of Findings

| ID | Severity | Axis | Location | Summary |
| :--- | :---: | :---: | :--- | :--- |
| **`CARB-MF-01`** | `Must Fix` | Axis 1 | [`indexed_table.hpp`](file:///home/prologue/src/engine/core/contracts/indexed_table.hpp), [`collect_vector.hpp`](file:///home/prologue/src/engine/core/contracts/collect_vector.hpp) | Zero-caller production ceremony: `IndexedTable` / `Id` and `collect_vector` have `0` production call sites (fails `codebase-design` Deletion Test + `ponytail`). |
| **`CARB-MF-02`** | `Must Fix` | Axis 1 / 2 | [`diagnostic.hpp`](file:///home/prologue/src/engine/core/contracts/diagnostic.hpp#L50-L55), [`native.py`](file:///home/prologue/src/python/prologue/host/runtime/native.py#L217-L239), [`io.py`](file:///home/prologue/src/python/prologue/common/io.py#L160-L175) | `+590 KB` static binary bloat (`88 B` inline `Diagnostic` inside every `Result<T>`) + flaky CTest `< 2.0 s` margin caused by duplicate 6.3 MB SHA-256 pinning (`465 ms`) and two-pass pure-Python `canonical_utf8` (`591 ms`). |
| **`CARB-MF-03`** | `Must Fix` | Axis 2 / 5 | [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L678-L693), [`bindings.cpp`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L376-L386), [`expression.cpp`](file:///home/prologue/src/engine/core/contracts/expression.cpp#L148-L171) | **Empirically reproduced**: Triple divergent guard evaluators break `select()`/`query()` equivalence (`select` succeeds while `query` fails with `ErrorCode::overflow`) and violate partial-bind monotonicity. |
| **`CARB-MF-04`** | `Must Fix` | Axis 2 | [`adapters/sglang/templates.cpp`](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L227-L364), [`production.cpp`](file:///home/prologue/src/engine/core/templates/production.cpp#L244-L483), [`bindings.cpp`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L17), [`json.hpp`](file:///home/prologue/src/engine/core/contracts/json.hpp#L122-L172) | **Empirically reproduced**: Cleanroom `Result<T>` functions throw uncaught `std::out_of_range` / `std::bad_variant_access` / `std::bad_optional_access` via `.at()` / `.get<T>()` / `.value()` on unvalidated wire `StructuredValue`s; `json.hpp` uses debug-only `assert` for integer narrowing. |
| **`CARB-MF-05`** | `Must Fix` | Axis 3 | [`release.py`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L31-L47), [`schema.py`](file:///home/prologue/src/python/prologue/common/schema.py#L79-L83) | **Empirically reproduced**: Incomplete `_Object` schema typing in `release.py` leaks raw `KeyError`/`TypeError` on malformed addressed manifests; `schema.py:to_wire` omits `list` recursion, turns `@dataclass(slots=True)` classes into corrupt `member_descriptor` dicts, and `parse_as` rejects `MappingProxyType` / allows bare `object` escape hatches. |
| **`CARB-MF-06`** | `Must Fix` | Axis 4 / 5 | [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L545-L623) | **Empirically reproduced**: Candidate-selection semilattice violates commutativity/associativity in both `Cuts::add` (order-dependent `SelectionGap` guard diagnostics) and `FrameChoice::merge` (3-candidate `[F1, ChildAmbig, F2]` vs `[F1, F2, ChildAmbig]` site order dependence). |
| **`CARB-MF-07`** | `Must Fix` | Axis 4 | [`stage1_contracts.cpp`](file:///home/prologue/src/engine/tests/stage1_contracts.cpp), [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp), [`stage1.py`](file:///home/prologue/src/engine/tests/stage1.py), [`stage2.py`](file:///home/prologue/src/engine/tests/stage2.py) | Missing zero-dependency seeded property-based tests (`L5` verification gap) for Canonical JSON/SHA-256 trees, semilattice laws, non-tautological DAG coarsening/projection reachability + atomic work conservation, and template specialization/digest invariance. |
| **`CARB-MF-08`** | `Must Fix` | Axis 5 | [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L820-L865) | Carry-forward `⑩ R3-ASTRA-06` incomplete: `MemoSite` keys on raw pointer `const TemplateCall * caller`, causing 100% cache misses across distinct parent definitions calling the same child interface family with identical bound arguments/members. |
| **`CARB-MF-09`** | `Must Fix` | Axis 5 | [`SKILL.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/SKILL.md), [`references/*`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md), [`review-contract.md`](file:///home/prologue/docs/review-contract.md#L239-L252) | Upgrade `.agents/skills/modern-code-paradigm/` (`v1.0 → v2.0`) and `docs/review-contract.md` §3.3 to permanently codify `codebase-design` depth, `ponytail` deletion rules, boxed `Diagnostic`, `python-dev` containment, and zero-dependency PBT gates. |
| **`CARB-SI-01`** | `Should Improve` | Axis 1 / 2 | [`graph.hpp`](file:///home/prologue/src/engine/core/graph/graph.hpp#L127-L154), [`library.cpp`](file:///home/prologue/src/engine/core/templates/library.cpp#L35-L45) | `CoarseGraph` stores `topology_` plus 6 redundant `const T&` reference members (`64 B` object, deleted move-assignment); `without_fields` DOM-cloning helpers remain at 21 sites. |
| **`CARB-SI-02`** | `Should Improve` | Axis 2 | [`adapters/sglang/contract.cpp`](file:///home/prologue/src/engine/adapters/sglang/contract.cpp#L262-L265) | `contract_identity()` recomputes `sha256` and `content_id` over the static embedded contract JSON on every invocation instead of caching via `static const`. |
| **`CARB-SI-03`** | `Should Improve` | Axis 3 | [`src/python/prologue/verification/`](file:///home/prologue/src/python/prologue/verification/core/source.py) | Extend `python-dev` Containment vs. Masking audit beyond `common/` & `host/libraries/` to narrow broad `except` handlers in `verification/`. |
| **`CARB-SI-04`** | `Should Improve` | Axis 5 | [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L430-L448) | `U4-SI-03` witness synthesis (`packing_witnesses`) only proposes `context_tokens = 0`, missing overlap witnesses whose `RowPacking` extent depends on positive `context_tokens` when `observations` is empty (degrades safely to `unproven_template`). |
| **`CARB-NOTE-01`** | `Note` | Axis 5 | [`member_map.cpp`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L36-L55) | `MapMembers::positions()` conservatively maps `["lt", "i", 0]` / `["le", "i", -1]` on non-negative member index `i` to `PositionMask::all, exact=false` (`unproven_template`); sound (no false cycle), optional constant-bound folding. |
| **`CARB-NOTE-02`** | `Note` | Axis 5 | [`docker/images/sglang/Dockerfile`](file:///home/prologue/docker/images/sglang/Dockerfile#L64-L70) | Offline `sglang-patched` stage and collector wheel install verified compatible with Python 3.11.15 and new `common/schema.py`. |

---

## 3. Detailed Retroactive Audit by Axis

### Axis 1 — Deep Modules vs. Shallow Ceremony (`codebase-design` + `ponytail`)

#### `CARB-MF-01` (`Must Fix`): Delete Zero-Caller Production Headers `indexed_table.hpp` and `collect_vector`
- **Evidence**: Full-repository grep across `src/` confirms **zero production call sites** for [`indexed_table.hpp`](file:///home/prologue/src/engine/core/contracts/indexed_table.hpp#L16-L59) (`Id<Tag, Rep>`, `IndexedTable<Key, T>`) and **zero production call sites** for `collect_vector(...)` in [`collect_vector.hpp`](file:///home/prologue/src/engine/core/contracts/collect_vector.hpp#L10-L20):
  - `indexed_table.hpp` is included exclusively in [`stage1_contracts.cpp`](file:///home/prologue/src/engine/tests/stage1_contracts.cpp#L15-L25) (`L103`) to test itself.
  - `collect_vector.hpp` is included in [`library.cpp`](file:///home/prologue/src/engine/core/templates/library.cpp#L2), [`interface.cpp`](file:///home/prologue/src/engine/core/templates/interface.cpp#L2), and [`instance.cpp`](file:///home/prologue/src/engine/core/templates/instance.cpp#L3) **solely** for the 4-line `Overloaded` deduction guide (`L22-L26`); none of those files calls `collect_vector`.
- **Root Cause**: Paradigm v1.0 (`SKILL.md` Table 2 & Law 3) prescribed `collect_vector` and `IndexedTable<Id<Tag, Rep>, T>` ahead of real Stage 1–2 adoption, creating speculative scaffolding that violates the `codebase-design` **Deletion Test** and `ponytail` (*"No abstraction, wrapper, config knob, or 'for later' code nobody asked for. Deletion beats addition"*).
- **Actionable Fix**:
  1. Delete `src/engine/core/contracts/indexed_table.hpp` and `src/engine/core/contracts/collect_vector.hpp` (plus their self-test in `stage1_contracts.cpp:24-25, 102-112` and header list entries in `src/engine/CMakeLists.txt`).
  2. Place the 4-line `Overloaded` helper directly in [`diagnostic.hpp`](file:///home/prologue/src/engine/core/contracts/diagnostic.hpp) (or a tiny `variant.hpp` if preferred, though `diagnostic.hpp` is already universal across cleanroom TUs).

#### `CARB-MF-02` (`Must Fix`): Eliminate CTest Wall-Clock Bottlenecks (`1.85–2.06 s`) and Box Fat `Diagnostic` (`+590 KB` Binary Growth)
- **Empirical Evidence**:
  1. **CTest `< 2.0 s` Gate Fragility**: In [`build-receipt.md`](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/build-receipt.md#L23), 3 of 4 CTest runs (`2.009 s`, `2.024 s`, `2.061 s`) **exceeded** the `< 2.0 s` hard gate before passing on attempt 4 (`1.974 s`). Our `cProfile` breakdown inside `prologue-modeling:ubuntu24.04` pinpointed two exact pure-Python bottlenecks:
     - [`NativeEngineRunner._slot()`](file:///home/prologue/src/python/prologue/host/runtime/native.py#L217-L239) computes full SHA-256 (`hashlib.file_digest`) of the `6.5 MB` static `prologue` binary **twice on every subprocess call** (`_identity(source)` at `L218` before `os.link`, and `_identity(pinned)` at `L236` after `os.link` on the **exact same inode**, plus a third time in `__init__` at `L196`) — burning **`465 ms` across `73` `file_digest` calls (~475 MB hashed!)** in `stage1_graph_trace` alone.
     - [`canonical_utf8()`](file:///home/prologue/src/python/prologue/common/io.py#L160-L175) traverses every JSON tree **twice** in pure Python (`_validate` = `203,724` `visit()` calls + `encode` = `68,099` calls invoking `json.dumps()` on every scalar string/int leaf) — burning **`591 ms`** in `stage2_sglang_contract`.
  2. **Static Binary Growth**: `prologue` grew from `5,954,704 B` (`f201084`) to `6,545,368 B` (`+590,664 B` total; `+315,360 B` in Wave 2) despite `0` `<format>` symbols. Inspection of [`diagnostic.hpp`](file:///home/prologue/src/engine/core/contracts/diagnostic.hpp#L50-L55) shows `Diagnostic` embeds `ErrorCode` + `std::string pointer` (`32 B`) + `std::string detail` (`32 B`) + `std::shared_ptr<const StructuredValue> template_gap` (`16 B`) = **`88 B` inline** inside every `Result<T> = std::expected<T, Diagnostic>`, inflating move/destroy epilogues at hundreds of cleanroom call sites even on the hot success path (`template_gap` is populated at only **one** call site in the entire codebase: `selection.cpp:1003`!).
- **Actionable Fix**:
  1. In [`native.py`](file:///home/prologue/src/python/prologue/host/runtime/native.py#L217-L239): When `os.link(self.binary, path, follow_symlinks=False)` succeeds (`copied == False`), skip the redundant pre-link `_identity(source)` read at `L218` — `L235-238` immediately locks `pinned` (`LOCK_SH`) and verifies both `identity == self.inode` and `digest == self.sha256` on that exact linked inode, preserving 100% of TOCTOU guarantees while cutting `file_digest` I/O in half (~`220 ms` saved).
  2. In [`io.py`](file:///home/prologue/src/python/prologue/common/io.py#L160-L175): Fuse `_validate` + `encode` inside `canonical_utf8` into a **single recursive pass** (tracking `depth <= MAX_JSON_DEPTH`, rejecting `NUL` / lone surrogates via `json.encoder.encode_basestring`, formatting `bool` / `int` via `"true"`/`"false"`/`str(item)`, and `_canonical_real` for finite `float`). This eliminates `200k+` duplicate Python function calls and per-leaf `json.dumps` overhead (~`300 ms` saved), bringing parallel CTest down to **`~1.3–1.4 s`** with `> 500 ms` safety margin even after adding all Axis 4 PBTs.
  3. In [`diagnostic.hpp`](file:///home/prologue/src/engine/core/contracts/diagnostic.hpp#L50-L55): Box `Diagnostic` cold state behind a `std::unique_ptr<const Payload>` (or `std::shared_ptr<const Payload>` if copyable `Diagnostic` is desired, making `sizeof(Diagnostic) == 8` or `16` bytes with inline `code()` accessor) so `Result<T>` success paths stop paying 88-byte stack frames and destructor ladders.

#### `CARB-SI-01` (`Should Improve`): Remove Redundant `const T&` Alias Members on `CoarseGraph` (`graph.hpp:148-154`)
- [`CoarseGraph`](file:///home/prologue/src/engine/core/graph/graph.hpp#L127-L154) holds `const std::shared_ptr<const GraphBuilder> topology_;` alongside 6 public `const T&` reference data members (`environment`, `resources`, `scopes`, `events`, `work`, `edges`). Reference members implicitly delete move-assignment (`CoarseGraph& operator=(CoarseGraph&&)`) and bloat `sizeof(CoarseGraph)` from `16 B` to `64 B`. Replacing them with inline `const auto & scopes() const noexcept` accessors (or `operator->()`) restores normal C++ value semantics.

---

### Axis 2 — C++23 Idiomatic Safety & Zero-Scar Purity (`modern-cpp` + `modern-code-paradigm`)

#### `CARB-MF-03` (`Must Fix`): Divergent Guard Evaluators Break `select()`/`query()` Equivalence and Partial-Bind Monotonicity
- **Locations**:
  - [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L678-L693) (`applicable_guard`) & [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1115) (`TemplateSelection::query`)
  - [`bindings.cpp`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L376-L386) (`TemplateGuard::evaluate`)
  - [`expression.cpp`](file:///home/prologue/src/engine/core/contracts/expression.cpp#L148-L171) (`Expression::evaluate_checked` vs `Expression::evaluate_available_conjuncts`)
- **Empirical Reproduction (`[REPRO C1a]` & `[REPRO C1b]` in `/tmp/r-carb-25c1/repro_and_pbt.cpp`)**:
  1. **`select()` Succeeds While `query()` Fails With `ErrorCode::overflow` (`[REPRO C1a]`)**:
     - Construct a valid 2-entry `TemplateLibrary` (passing `validate_observations()`) for action `"act"`:
       - Entry 0 (`obs = {y: 0}`): `guard.branches = [["le", 0, ["add", "y", INT64_MAX - 5]], ["eq", "y", 0]]`
       - Entry 1 (`obs = {y: 10}`): `guard.branches = [["eq", "y", 10]]`
     - At runtime input `y = 10`:
       - `sel.select("act", {}, {{"y", 10}})` calls `applicable_guard(..., partial=false)`, which evaluates `branches[0]` (`ErrorCode::overflow`, saved in `fault`), continues to `branches[1]` (`["eq", "y", 0]` $\to$ `false`), **discards `fault` because `all_of` returned `false` (`L690`)**, disqualifies Entry 0, and **returns `OK (definition = 1)`**!
       - `sel.query(demand)` (`selection.cpp:1093, 1115`) first calls `select_result` (which succeeds), then loops over `library_.entries` calling `entry.frame.guard.evaluate(*bound)` (`bindings.cpp:376`) to check observation coverage. `TemplateGuard::evaluate` evaluates `branches[0]` first and **immediately aborts the entire `query()` with `ErrorCode::overflow ("addition exceeds int64")`**!
  2. **Non-Monotonic Partial Guard Evaluation (`[REPRO C1b]`)**:
     - For `expr = ["and", ["add", "y", INT64_MAX], ["eq", "y", 0]]` with bound `y = 10`:
       - `expr.evaluate_checked({{"y", 10}})` evaluates both sides and returns **`ErrorCode::overflow`**.
       - `expr.evaluate_available_conjuncts({{"y", 10}})` (`expression.cpp:158-171`, called only when an *unrelated* sibling argument `x` failed to bind so `partial == true`) ignores `left` error, sees `right == false`, and returns **`Result<bool>(false)`**! Thus a child frame whose guard faults on bound `y` turns from **Fault** into **Clean Disqualification** merely because an unrelated parameter `x` became unavailable.
- **Root Cause**: Guard conjunction semantics were split across three separate implementations (`Expression::evaluate_checked`, `Expression::evaluate_available_conjuncts`, `applicable_guard` vs `TemplateGuard::evaluate`) with contradictory rules for `(Fault ∧ False)`.
- **Actionable Fix**:
  - Establish **one** canonical guard evaluation method on `TemplateGuard` (backed by one `Expression` helper) used identically by `FrameSelection`, `qualify_members`, `TemplateGuard::evaluate`, and `TemplateSelection::query`:
    - Distinguish **unavailable-parameter suspension** (from `unavailable` set during partial child binding: `Unknown ∧ False = False`, `Unknown ∧ True = Unknown`) from **concrete arithmetic faults** (`ErrorCode::overflow` / division-by-zero on already-bound variables, which MUST propagate as `std::unexpected(Diagnostic)` rather than being silently masked by clause order or unrelated missing parameters — OR if 3-valued Kleene symmetric absorption `False ∧ Overflow = False` is intentionally chosen, implement it identically in `Expression` `"and"`, `TemplateGuard::evaluate`, and `applicable_guard` so `select()`, `query()`, `partial=false`, and `partial=true` are 100% consistent and order-independent).

#### `CARB-MF-04` (`Must Fix`): Uncaught Exceptions From `.at()` / `.get<T>()` / `.value()` Across Cleanroom `Result<T>` Boundaries + Release `-DNDEBUG` Integer Narrowing
- **Empirical Reproduction (`[REPRO C2]` in `/tmp/r-carb-25c1/repro_and_pbt.cpp`)**:
  - Constructing a valid `CoarseGraph` via `GraphBuilder::freeze()` with `environment = {}` and calling `sglang::NativeTemplates::describe(std::move(graph))` (declared `Result<TemplateDeclarations>`) **throws an uncaught `std::out_of_range("map::at")`** at [`adapters/sglang/templates.cpp:227`](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L227) (`graph.environment->at("framework")`)!
- **Complete High-Risk Throwing Call Sites on Wire/External `StructuredValue`s**:
  1. [`src/engine/adapters/sglang/templates.cpp`](file:///home/prologue/src/engine/adapters/sglang/templates.cpp): `L51-53` (`entry.condition.at("transformation").at(...)`), `L128-148` (`continuation.at(...)`, `segment.at("owner")`, `std::get<std::string>`), `L189-190` (`condition.at(...)`), `L227` (`graph.environment->at("framework")`), `L237-238` (`observed.info.parent.value()`, `owner.bindings.at("local_implementation")`), `L265` (`info.parent.value()`), `L284-296` (`bindings.at("segment")`, `bindings.at("device_wait").get<bool>()`, `info.work->at("context").at("wait_stream").get<std::string>()`, `bindings.at("streams"|"collective"|"dtype")`), `L347, L360-364` (`environment.at(...)`, `implementation.at(...)`, `environment.at("parallel").at(...)`), `L439` (`library.domain.at("implementation")`).
  2. [`src/engine/core/templates/production.cpp`](file:///home/prologue/src/engine/core/templates/production.cpp): `L244` (`declaration.at("input").get<std::string>()`), `L254` (`info.work->at(input).elements()`), `L280` (`local.at("tensors").at(index)`), `L306-308` (`member->get<std::size_t>()`, `sample.at(branch_field).get<std::int64_t>()`), `L472` (`frame.bindings.at("state_input").get<std::string>()`), `L480` (`epochs->at(slot.state_domain).get<std::int64_t>()`), `L483` (`observed.info.work->at(...).get<std::vector<std::string>>()`).
  3. [`src/engine/core/templates/bindings.cpp`](file:///home/prologue/src/engine/core/templates/bindings.cpp): `L17` (`fields.at("context_tokens")`, `fields.at("new_tokens")`), `L216, L223` (`parallel->at("rank")`, `actual->at("members")`, `actual->at("channel")` on runtime invocation environment!).
  4. [`src/engine/core/contracts/json.cpp`](file:///home/prologue/src/engine/core/contracts/json.cpp#L333-L338) (`validate_release` uses `release.at("preimage")`, `preimage.at("capture_ids").get<...>()` — safe only if preceded by complete key/type checks, should use `JsonCursor`) and [`src/engine/core/contracts/json.hpp`](file:///home/prologue/src/engine/core/contracts/json.hpp#L122-L172): `StructuredValue::get<T>()` (`L128, L132`) and `StructuredValue(T count)` (`L168-172`) guard signed/unsigned narrowing **only with `assert(...)`**, which disappears completely under Release `-DCMAKE_BUILD_TYPE=Release` (`-DNDEBUG`), silently wrapping `UINT64_MAX` to `-1`!
- **Actionable Fix**: Replace all wire-facing `.at("...")` / `.get<T>()` / `.value()` lookups in `templates/`, `adapters/sglang/`, and `validate_release` with `JsonCursor` (`Result<T>`) reads, and make `StructuredValue(std::unsigned_integral)` either constrained to `std::uint32_t` or constructed via a `Result<StructuredValue>` factory for `uint64_t` values `> INT64_MAX`.

#### `CARB-SI-02` (`Should Improve`): Cache `sglang::contract_identity()` (`adapters/sglang/contract.cpp:262-265`)
- [`contract_identity()`](file:///home/prologue/src/engine/adapters/sglang/contract.cpp#L262-L265) re-hashes `contract_bytes()` and `contract()` on every call (`L252`). Store the `StructuredValue` in a function-local `static const` initialized once.

---

### Axis 3 — Python 3.11+ Engineering Quality (`python-dev` + `modern-python`)

#### `CARB-MF-05` (`Must Fix`): Incomplete `parse_as` Migration in `release.py` Leaks Raw `KeyError`/`TypeError`, Plus `schema.py` `to_wire` & `MappingProxyType` Bugs
- **Empirical Reproduction (`[REPRO C3a-1/2]` & `[REPRO C3b-1/2]` on Python 3.12.3 & Python 3.11.15)**:
  1. **`release.py` Uncaught `KeyError` & `TypeError`**:
     - [`release.py`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L28-L47) defines `_Object = Mapping[str, object]` for `legacy_projection`, `objects.{definitions,interfaces,frames,entries}`, `member_interfaces`, and `sources`, then indexes deep untyped dictionaries across [`_check_definition`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L163-L208) and [`_check_projection`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L210-L285).
     - Passing an addressed manifest (`schema_version: 2`) whose `projection_digest` matches a malformed `legacy_projection` (the exact threat model tested at `stage2.py:1683-1695`!) immediately crashes with raw **`KeyError('definitions')`** (when `"definitions"` is omitted) or **`TypeError("string indices must be integers, not 'str'")`** (when `domain.implementation` is `"not-a-dict"`) instead of raising `ContractError` / `ValueError`!
  2. **`schema.py:to_wire` Bugs (`schema.py:259-272`)**:
     - **Missing `list` branch**: [`to_wire()`](file:///home/prologue/src/python/prologue/common/schema.py#L259-L272) recurses into `Mapping` (`L264`) and `tuple` (`L266`), **but omits `list`**! Calling `canonical_utf8(to_wire({"items": [MappingProxyType({"err": ErrorCode.IO})]}))` leaks `MappingProxyType` inside the list and crashes with `TypeError('unsupported JSON type mappingproxy')`.
     - **Unfiltered `is_dataclass(cls)`**: `is_dataclass(_SampleRecord)` returns `True` on dataclass **types** as well as instances! On `@dataclass(frozen=True, slots=True)`, `to_wire(_SampleRecord)` silently returns a corrupt dict `{'code': <member 'code' of '_SampleRecord' objects>}`! Fix: `if is_dataclass(value) and not isinstance(value, type):`.
  3. **`schema.py` `MappingProxyType` Input Rejection & `object` Escape Hatch**:
     - [`schema.py:165`](file:///home/prologue/src/python/prologue/common/schema.py#L165) checks `if type(raw) is not dict:`, rejecting `MappingProxyType` objects produced by an earlier `parse_as` pass when re-validated (accept `type(raw) in (dict, MappingProxyType)`).
     - [`schema.py:79-80`](file:///home/prologue/src/python/prologue/common/schema.py#L79-L80) (`if schema is object: return lambda raw, _pointer: raw`) silently disables validation for `20+` fields typed as `object` across `sglang_contract.py` and `templates.py`; replace `object` with a closed recursive `JsonValue` validator (or explicit `OpaqueJson` `Annotated` marker where intentional).
- **Actionable Fix**: Define typed frozen `slots` wire schemas in `release.py` for `_ProjectedLibrary`, `_ProjectedDefinition`, `_ProjectedFrame`, `_ProjectedEntry`, `_AddressedDefinition`, `_AddressedFrame`, `_AddressedEntry`, and `_MemberInterfaceCase` so `parse_as` validates all structural keys/types once at the Zone 1 boundary with exact RFC 6901 pointers before `_check_projection` runs cross-table semantic equality checks; fix `to_wire` (`isinstance(value, (list, tuple))` + `not isinstance(value, type)`) and `MappingProxyType` acceptance in `schema.py`.

#### `CARB-SI-03` (`Should Improve`): Narrow Broad Exception Catches in `src/python/prologue/verification/`
- Stage 2.5(b)'s grep check scoped `except (... KeyError ...)` primarily to Stage 1–2 `common/` and `host/libraries/`. Apply `python-dev` Containment vs. Masking to remaining broad `except` blocks in `src/python/prologue/verification/` so only expected domain/codec exceptions (`ContractError`, `ValueError`, `OSError`) are caught at verification seams.

---

### Axis 4 — Zero-Dependency Property-Based Test Upgrade (`property-based-testing` — Primary Depth)

#### 4.1 Audit of Existing Stage 1–2 Tests for Tautology, Vacuity & Point-Example Fragility
1. **Point-Example Reachability Only (`stage2_templates.cpp:57-80`)**: `four_way` tests `visible_reachability` on a **single 4-node chain** `edges{{1}, {2}, {3}, {}}` plus 3 negative checks. Multi-branch diamond DAGs, disconnected components, dense transitive shortcuts, and sparse `visible` subsets are completely untested at the unit level.
2. **Flat Scalar Randomness Without Tree / Key-Order / Escape Composition (`stage1.py:382-385`)**: `stage1.py` tests 96 random `float64` bit patterns in isolation, plus hand-picked control-byte strings, **never** composing nested dicts/arrays, RFC 6901 `~`/`/` keys, multi-byte UTF-8, integral `float64`s (`-0.0`, `1e15`, `2^53`), and recursive key-order permutations under `canonical_utf8` + `content_id` parity between C++ and Python.
3. **Zero Algebraic Semilattice Tests (`selection.cpp` — Caught Real Bugs `CARB-MF-03` & `CARB-MF-06`!)**: Existing tests in `stage2_templates.cpp` construct fixed entry lists `[entry_0, entry_1]` in a single order and assert one expected output, **never permuting `library.entries`!** The moment we applied the `property-based-testing` commutativity/associativity lens to `TemplateSelection`:
   - **`CARB-MF-06` Part 1 (`[REPRO C1c]` — Empirically Reproduced)**: In [`Cuts::add`](file:///home/prologue/src/engine/core/templates/selection.cpp#L545-L554), when two rejected candidates at the same `path` have equal `(cause, site, implementation, arguments, contract)` but distinct `detail` (e.g., Entry A guard `["eq", "x", 1]` vs Entry B guard `["eq", "x", 2]`), `competing` stays `false` and `current` retains whichever candidate appeared **first**! At `x = 3`:
     - `[e1, e2]` emits `{"cause":"guard","guard":{"branches":[["eq","x",1]],"extents":1},...}`
     - `[e2, e1]` emits `{"cause":"guard","guard":{"branches":[["eq","x",2]],"extents":1},...}`
   - **`CARB-MF-06` Part 2 (`FrameChoice::merge` 3-Candidate Order Sensitivity — `selection.cpp:599-622`)**:
     - Look at lines `599–611` of [`selection.cpp`](file:///home/prologue/src/engine/core/templates/selection.cpp#L599-L622):
       ```cpp
       if (candidate.ambiguity) {
           frame.reset();
           bodies.clear();
           if (!ambiguity || *candidate.ambiguity < *ambiguity) ambiguity = std::move(candidate.ambiguity);
       } else if (candidate.frame && !ambiguity) {
           if (frame) { /* checks same_realization; if false, sets ambiguity = std::string(site); */ }
           ...
       }
       ```
     - Suppose root site is `"a_root"`, Entry 1 (`F1`) and Entry 3 (`F2`) are two competing valid root realizations (`same_realization(F1, F2) == false`), and Entry 2 (`ChildAmbig`) fails with child ambiguity at `"z_child"` (`"a_root" < "z_child"`):
       - Order `[F1, F2, ChildAmbig]`: `merge(F1, F2)` sets `ambiguity = "a_root"`; merging `ChildAmbig` sees `"z_child" < "a_root"` is `false` $\implies$ final `ambiguity == "a_root"`!
       - Order `[F1, ChildAmbig, F2]`: `F1` sets `frame = F1`; merging `ChildAmbig` **wipes `frame.reset()`** and sets `ambiguity = "z_child"`; merging `F2` skips `else if (candidate.frame && !ambiguity)` completely because `ambiguity` is already set $\implies$ final `ambiguity == "z_child"`!
     - **Fix for `CARB-MF-06`**:
       1. In `Cuts::add` (`selection.cpp:550-554`), include `current.detail != incoming.detail` in the `current.competing |= ...` disjunction!
       2. In `FrameChoice`, keep a representative valid `witness_frame` even after `ambiguity` is set so a later `candidate.frame` with `same_realization(*witness_frame, *candidate.frame) == false` still minimizes `ambiguity` with `std::string(site)` regardless of arrival order!

#### 4.2 Mandatory Zero-Dependency Seeded PBT Specifications (`Must Fix` — `CARB-MF-07`)

Per `ponytail` (*"never add a dependency for a few lines"*) and empirically confirmed `hypothesis = None` in both air-gapped containers, implement deterministic seeded generators using `std::mt19937_64` in C++23 and `random.Random(seed)` in Python (printing the fixed hex seed on assertion failure for instant reproduction).

All 3 C++ suites and 2 Python suites were prototyped and timed inside `--network none` containers (`/tmp/r-carb-25c1/repro_and_pbt.{cpp,py}`):

| Proposed PBT Suite | Target Test File | Cases | Measured Container Runtime |
| :--- | :--- | :---: | :---: |
| **PBT-1A (C++ Canonical JSON & SHA-256)** | [`stage1_contracts.cpp`](file:///home/prologue/src/engine/tests/stage1_contracts.cpp) | `300` nested trees | **`2.39 ms`** |
| **PBT-1B (Py + Cross-Lang JSON & SHA-256)** | [`stage1.py`](file:///home/prologue/src/engine/tests/stage1.py) (`codec_digest`) | `300` nested trees | **`36.77 ms`** (Py 3.12) / **`44.85 ms`** (Py 3.11) |
| **PBT-2 (DAG Reachability + `CoarseProjection` / `EntryExtraction` Oracle + Semilattice Laws)** | [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp) & [`stage1.py`](file:///home/prologue/src/engine/tests/stage1.py) | `200` DAGs + `120` multi-stream traces + `200` semilattice triples | **`8.02 ms`** (C++) + **`4.93 ms`** (Py) |
| **PBT-3 (`TemplateLibrary` / `ParamBinding` / `Selection` Determinism, Digest Invariance & Rejection)** | [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp) | `64` multi-entry libraries $\times$ permutations | **`~135 ms`** (`422 ms` at `200` libraries) |
| **Total Added Wall-Clock** | Across C++ & Python suites | **1,184 generated cases** | **`< 195 ms` total** (CTest stays `< 1.55 s` after `CARB-MF-02` fix!) |

##### Specification 1 — Canonical JSON & SHA-256 (`stage1_contracts.cpp` + `stage1.py`)
- **Generator (`std::mt19937_64(0x50524F4C4F475545ULL)` & `random.Random(0x50524F4C)`)**:
  - Recursive depth `0..4` generating `null`, `bool`, boundary `int64` (`0, ±1, INT64_MIN, INT64_MAX, ±2^53, ±(2^53±1)` + random `int64`), boundary + random `memcpy` finite `double` (`±0.0`, `5e-324`, `DBL_MIN`, `1e-5`, `1e-4`, `9.999999999999999e-5`, `1e15`, `1e16`, `0.1/0.2/0.3`), UTF-8 strings combining the 31 valid control bytes `\x01..\x1f`, quotes/backslashes, RFC 6901 `~`/`/`/`~0`/`~1`, and 2/3/4-byte UTF-8 (`é`, `中`, `🚀`), arrays, and nested objects.
- **Non-Tautological Laws**:
  1. **Idempotence & Normalized Roundtrip**: `c1 = canonical_utf8(v); d1 = parse(c1); c2 = canonical_utf8(d1); d2 = parse(c2); assert(c1 == c2 && d1 == d2)` (accounting for canonical normalization of integral binary64 within `[-2^63, 2^63)` to `int64`).
  2. **Key-Order & Whitespace Permutation Invariance**: Serialize `d1` with recursively shuffled object keys and injected whitespace; assert `parse(shuffled) == d1`, `canonical_utf8(parse(shuffled)) == c1`, and `content_id(DigestDomain::work, parse(shuffled)) == content_id(DigestDomain::work, d1)`.
  3. **Cross-Language Batch Digest Parity**: Batch-hash `100` generated trees in Python `content_id` and C++ `prologue` CLI/test binary, asserting exact 64-hex SHA-256 equality.

##### Specification 2 — Semilattice Laws & Non-Tautological DAG Coarsening Oracle (`stage2_templates.cpp` + `stage2.py`)
- **Part A — Candidate-Selection & Evidence-Receipt Semilattice Laws**:
  - Generate random 3-tuples `(e1, e2, e3)` of `TemplateEntry` candidates drawn from `{Valid(impl_0), ValidSameRealization(impl_0_alt_guard), ValidCompeting(impl_1), GuardDisqualified(clause_a), GuardDisqualified(clause_b), ChildAmbiguous, ArithmeticFault}`:
    - Assert **Commutativity** (`select_result([a, b]) == select_result([b, a])` on both `TemplateEntry` and `SelectionGap` canonical JSON + `Diagnostic` error), **Associativity** (all 6 permutations of `[a, b, c]` yield identical `select_result` and `query` outcomes), **Idempotence** (`[a, a]` matches `[a]` on non-competing realization), and **`select()`/`query()` Parity** (`select` faults iff `query` faults with the exact same `ErrorCode`).
  - In Python (`stage2.py`), assert commutativity, associativity, and idempotence of `_EvidenceContribution` receipt joins (`queries | prior.queries`, `supports | prior.supports`) and `LocalLibraryIncrement.applied()`.
- **Part B — Non-Tautological DAG Coarsening & Projection Oracle (`visible_reachability`, `CoarseProjection::project`, `EntryExtraction::extract`)**:
  - **CRITICAL ANTI-TAUTOLOGY RULE**: Never call `visible_reachability` inside the test oracle! Compute reference reachability via an independent all-pairs BFS over `0..N-1`.
  - **CRITICAL DOMAIN INVARIANT (Caught Empirically During Prototyping)**: In `CoarseGraph`, causal arcs consist of **BOTH `graph.edges` (`edge.source -> edge.target`) AND `graph.work` intervals (`w.start -> w.finish`)**! Any reachability oracle on a projected or extracted `CoarseGraph` MUST insert both `edges` and `work` intervals into its BFS adjacency list:
    ```cpp
    std::vector<std::vector<std::size_t>> adj(graph.events.size());
    for (const auto & e : graph.edges) adj[e.source].push_back(e.target);
    for (const auto & w : graph.work)  adj[w.start].push_back(w.finish);
    ```
  - **Properties Verified (`200` random DAGs + `120` multi-rank/multi-stream `NativeObservation` traces)**:
    1. `visible_reachability(adj, visible)` contains no duplicates and satisfies `(visible[i], visible[j]) ∈ got ⟺ oracle_bfs[visible[i]][visible[j]]` for all `i != j`.
    2. Across generated multi-stream (`Thread` + multiple `Stream`s) `NativeObservation`s with consecutive repeated device `work_point`s sharing a host `Relation::Submission` launch anchor (triggering genuine `repeat_count > 1` coarsening in `CoarseProjection::project`):
       - Projected `CoarseGraph` and `EntryExtraction::extract(action_scope)` both pass `GraphBuilder::validate()`.
       - Boundary port causal reachability (`enter -> exit`, `!exit -> enter`, plus cross-stream causal ordering) matches the pre-coarsening `NativeObservation` anchor DAG.
       - **Conserved Atomic `GraphWork`**: `∑ w.repeat_count.value()` partitioned by `(scope, resource, kind)` on device streams equals the exact count of input `NativeSpan`s, and `EntryExtraction::extract(scope)` strictly conserves `∑ w.repeat_count.value()` across **both** `Host` and `Device` work!

##### Specification 3 — `TemplateLibrary` / `ParamBinding` Specialization Determinism, Digest Invariance & Domain Rejection (`stage2_templates.cpp`)
- Generate `64` random multi-entry `TemplateLibrary` instances partitioning `tokens ∈ [0, 40)` into `2..4` guarded intervals with symbolic `TemplateWork::repeat` (`["max", 1, ["mul", "tokens", "scale"]]`) and fixed constants (`fixed = {"scale"}`):
  1. **Entry-Order & Observation-Metadata Digest Invariance**: Permute `library.entries` randomly and inject extra valid `ObservedArguments` points into `entry.observations`; assert `addressed_document(contract_digest).at("objects")` produces byte-identical content-addressed `definitions`, `interfaces`, and `frames` tables.
  2. **Specialization Determinism**: Assert `instantiate(select(lib_a, params), inv)` and `instantiate(select(lib_b, params), inv)` produce identical canonical `CoarseGraph` UTF-8 and `content_id(DigestDomain::layout, ...)`.
  3. **Exact Out-of-Domain Rejection**: Assert `select` rejects out-of-guard `tokens = 99` and unknown parameter `"bogus"`, `TemplateDefinition::bind` rejects missing parameters and fixed-constant overrides, and `SymbolicRepeat` overflow (`tokens = INT64_MAX, scale = 2`) returns `ErrorCode::overflow`.

---

### Axis 5 — Stage 2 Carry-Forward Closure + `modern-code-paradigm` v2.0 Upgrade (Primary Depth)

#### 5.1 Stage 2 Carry-Forward Closure Matrix

| Carry-Forward ID | Target Invariant | Verification Verdict | Detailed Evidence |
| :--- | :--- | :---: | :--- |
| **`R5-SPLIT-01a/01b`** | Two-level candidate evaluation: sibling ambiguity never masked (`01a`); partial-bind child guard disqualifies without poisoning sibling (`01b`) | **REOPENED (`CARB-MF-03`, `CARB-MF-06`)** | 2-entry valid/partial cases in `stage2_templates.cpp` pass, **but** (1) `applicable_guard` vs `TemplateGuard::evaluate` vs `evaluate_available_conjuncts` diverge on `[overflow, false]` (`select` succeeds while `query` returns `ErrorCode::overflow`, and `partial=true` turns bound overflow into `false`), and (2) `FrameChoice::merge` (`selection.cpp:599-622`) & `Cuts::add` (`L545-554`) are order-dependent on 3-entry `(F1, ChildAmbig, F2)` and competing guard cuts. |
| **`R5-SPLIT-02a/02b`** | Zone 1 AST compilation (`0` `Expression::parse` in `expand()`), preserved wire preimage, separated `declared_child_slots()` vs `positions()`, 3-phase prefix cycle check | **CLOSED (`Sound`, `CARB-NOTE-01`)** | Verified in [`member_map.cpp`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L29-L175) & [`interface.cpp`](file:///home/prologue/src/engine/core/templates/interface.cpp#L361-L496): `0` runtime `Expression::parse` calls; `skipped[0..2]` accurately tracks `[first, second, tail]` so `[i==0 -> A, i>=2 -> B]` has `skipped[1] == false` and blocks `phase 0 -> phase 2` false cycles (`CARB-NOTE-01`: `i < 0` over-approximates safely to `unproven_template`). |
| **`U4-SI-01`** | Shared `qualify_serial_lane` across `GraphBuilder::validate_edges` (including `cpu_messages.cpp`) and `InterfaceConstruction::serial_lanes` | **CLOSED (`Sound`)** | Verified in [`serial_lane.hpp`](file:///home/prologue/src/engine/core/graph/serial_lane.hpp), [`graph.cpp:939`](file:///home/prologue/src/engine/core/graph/graph.cpp#L939), [`cpu_messages.cpp:95`](file:///home/prologue/src/engine/core/serving/controller/cpu_messages.cpp#L95) (`builder.freeze()`), and [`interface.cpp:214`](file:///home/prologue/src/engine/core/templates/interface.cpp#L214). |
| **`U4-SI-03`** | `prove_overlap` requires concrete `RowPacking::bind` witnesses on both entries before reporting `ambiguous_template /guard` | **CLOSED (`Sound`, `CARB-SI-04`)** | Verified in [`selection.cpp:396-450, 1210-1238`](file:///home/prologue/src/engine/core/templates/selection.cpp#L396-L450). `CARB-SI-04`: `packing_witnesses` (`L439-441`) only synthesizes `context_tokens = 0`; adding a non-zero split (e.g. `context_tokens = extent / (2 * count)`) improves witness discovery when `observations` is empty. |
| **`⑩ R3-ASTRA-06`** | Per-request bounded `(family, callsite, bound_args)` memoization in `TemplateSelection` (`<= 128` entries / `<= 512 KiB`) | **REOPENED (`CARB-MF-08`)** | Entry/byte caps (`128` / `512 KiB`) and `SelectionMemoStats` in [`selection.cpp:821-876`](file:///home/prologue/src/engine/core/templates/selection.cpp#L821-L876) are clean, **HOWEVER** `MemoSite` (`L820, 860`) keys on raw `const TemplateCall * caller`! Two distinct parent `TemplateDefinition`s calling the **exact same** child `family` with identical bound `Parameters` and `members` span have different `TemplateCall*` addresses and suffer **100% cross-definition cache misses**. Key `MemoKey` on `(family, parameters_map_or_sorted_vec, members.data(), members.size())` (owning `std::string` parameter keys inside `MemoKey` so lifetime never depends on `caller`!). |
| **`sglang-patched` Offline Build** | Cold `--network none` compatibility of `patch_4e155ecc.py` & `docker/images/sglang/Dockerfile` | **CLOSED (`CARB-NOTE-02`)** | Empirically verified on `prologue-sglang-env:ubuntu22.04` (`Python 3.11.15`, `--network none`): `patch_4e155ecc.apply()` is hash-checked and idempotent across all 6 files (`9.60 ms`), and collector wheel staging + `pip install --no-deps --no-build-isolation` succeeds cleanly with `common/schema.py`. |

---

#### 5.2 Mandatory Paradigm v1.0 → v2.0 & `docs/review-contract.md` §3.3 Upgrade Specification (`CARB-MF-09` — `Must Fix`)

Apply the following concrete upgrades in Stage 2.5(c) so Stages 3–6 permanently inherit the 9 engineering skills:

##### 1. [`.agents/skills/modern-code-paradigm/SKILL.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/SKILL.md) (`v1.0 → v2.0`)
- **Table 2 (`L43`)**: Remove `(use 12-line collect_vector)` — replace with `(materialize into pre-reserved std::vector loops or range-ctor; never add zero-caller range adaptors)`. Add `sizeof(Error) > 16 B` inline inside `std::expected<T, Error>` to the RED column (`box cold diagnostic strings/DOMs behind unique_ptr/shared_ptr`).
- **Law 3 (`L58`)**: Qualify `Id<Tag, Rep>` / `IndexedTable` with the **Two-Caller Rule**: *"Introduce `Id<Tag, Rep>` or table wrappers ONLY when backed by `>= 2` real production consumers or cross-table index confusion risks; delete zero-caller headers."*
- **Law 4 (`L59-61`)**: Explicitly ban **hidden C++ exceptions** (`.at()`, `.get<T>()`, `std::get<T>()`, `std::optional::value()`) on unvalidated wire `StructuredValue`s inside `Result<T>` functions, ban Release-elided `assert(...)` as the sole narrowing check on external integers, and codify **`python-dev` Containment vs. Masking** (*"Catch only expected boundary exceptions at I/O seams; never swallow `KeyError`, `TypeError`, `AttributeError`, or `AssertionError`, and never leave wire dicts typed as `Mapping[str, object]` where downstream code indexes fixed keys"*).
- **Append Law 8 — Deep Modules & Deletion Test (`codebase-design` + `ponytail`)**:
  > 8. **Law 8 — Deep Modules, Narrow Interfaces & Deletion Test**:
  >    - Every module, helper, wrapper struct, and protocol must hide nontrivial invariants or state behind a simpler interface than its implementation (`codebase-design`). Apply the **Deletion Test** (`DEEPENING.md`) and `ponytail` discipline before committing: delete any zero-caller header, single-caller pass-through wrapper, ceremony `Protocol`/ABC with `< 2` real implementations, or `const T&` alias member duplicating an owned handle.
- **Append Law 9 — Zero-Dependency Algebraic & Property-Based Verification (`property-based-testing`)**:
  > 9. **Law 9 — Zero-Dependency Seeded Property-Based Verification**:
  >    - Point-example tests (`L2–L3`) are insufficient wherever a module implements a codec, canonicalizer/digest, semilattice/join (`merge`, `Cuts`, `LocalLibraryIncrement`), graph coarsening/projection pass, or parameterized specialization rule. Pair every such module with deterministic seeded zero-dependency property tests (`std::mt19937_64(seed)` in C++23; `random.Random(seed)` in Python — zero third-party `hypothesis` dependency) asserting roundtrip, idempotence, permutation/commutativity/associativity invariance, and **non-tautological independent oracles** (never calling the function under test inside its own oracle), keeping parallel CTest `< 1.6 s` (hard ceiling `< 2.0 s`) and `self-check < 5.0 s`.

##### 2. [`.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md)
- Update **§1 (`Result<T>`)**: Specify **boxed cold `Diagnostic` (`sizeof(Diagnostic) <= 16 B`)** so `std::expected<T, Diagnostic>` never copies `88 B` strings/shared_ptrs on value-returning hot paths.
- Update **§1 / Anti-Patterns**: Ban debug-only `assert` narrowing in Release builds (`use std::in_range<T> returning Result<T>`) and ban public `const T&` reference members on handle classes (`CoarseGraph`).
- Update **§4 (`IndexedTable`)**: Mark `IndexedTable` as an opt-in pattern for multi-table kernels with `>= 2` production callers, never a mandatory standalone header when unused.

##### 3. [`.agents/skills/modern-code-paradigm/references/python311-boundaries.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/python311-boundaries.md)
- Fix **§1 (`parse_as` & `to_wire`)**:
  - Reject bare `object` field annotations in wire dataclasses (`raise TypeError("use explicit JsonValue or OpaqueJson instead of bare object")`).
  - Accept `isinstance(raw, (dict, MappingProxyType))` (excluding subclasses if strict, via `type(raw) in (dict, MappingProxyType)`) in dataclass/mapping decoders so frozen parsed models compose cleanly.
  - Provide the exact safe `to_wire(value)` reference implementation handling `is_dataclass(value) and not isinstance(value, type)`, `Mapping`, `list | tuple` (both converted recursively!), `frozenset`, and `StrEnum`.
- Add **§4 (`python-dev` Containment vs. Masking & Single-Pass Hot Codecs)**: Document single-pass validation + serialization for hot functions (`canonical_utf8`) and strict boundary exception narrowing.

##### 4. [`.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md)
- Expand **§2 Fast `< 1s` Inspection Commands**:
  ```bash
  # 1b. Hidden throwing accessors on wire DOMs in cleanroom & adapters (audit every hit!)
  rg -n '\.at\("[A-Za-z0-9_]+"\)|\.get<|std::get<|\.value\(\)' \
    src/engine/core/{contracts,graph,templates} src/engine/adapters

  # 2b. Python bare `object` schema escape hatches & unguarded dataclass-type checks
  rg -n ':\s*object\b|Mapping\[[^]]*,\s*object\]|\bis_dataclass\(' src/python/prologue

  # 4. Deletion Test: every header in core/contracts & core/graph must have >=1 production caller in src/engine/
  ```
- Expand **§3 Per-Slice Verification Checklist** with **Item 6 (Algebraic Property Gate & `< 1.6 s` CTest Target Margin)**: require seeded zero-dependency PBT coverage on every new Stage 3–6 codec, semilattice/join, graph pass, and cost/scheduling law, with 3 consecutive parallel CTest runs averaging `< 1.6 s` (hard ceiling `< 2.0 s`).

##### 5. [`docs/review-contract.md`](file:///home/prologue/docs/review-contract.md#L239-L252) (§3.3 Upgrade)
- Tighten **§3.3 Item 2 (`L248`)**: Explicitly forbid hidden throwing C++ accessors (`.at()`, `.get<T>()`, `std::get<T>()`, `.value()`) on unvalidated wire values inside `Result<T>` functions, Release-elided `assert` integer narrowing, and partial Python `_Object = Mapping[str, object]` schemas that leak `KeyError`/`TypeError` downstream.
- Add **§3.3 Item 4 (`D4/D6 · 深模块最小性与反仪式抽象 — Deep Module & Deletion Gate`)**: Mandate `codebase-design` Deletion Test + `ponytail` anti-ceremony pruning (zero dead headers, zero single-caller pass-through wrappers, zero `<2`-implementation `Protocol`/ABC scaffolding, cold-boxed `Diagnostic` keeping `Result<T>` compact).
- Add **§3.3 Item 5 (`D5/D9 · 零依赖代数性质验证门禁 — Zero-Dependency Seeded PBT Gate`)**: Mandate deterministic seeded `std::mt19937_64` / `random.Random` property tests (`L5`) with non-tautological independent oracles for all codecs, digests, semilattices/merges, DAG transformations, and template/cost specialization kernels, within the `< 2.0 s` CTest and `< 5.0 s` `self-check` deterministic budgets.
