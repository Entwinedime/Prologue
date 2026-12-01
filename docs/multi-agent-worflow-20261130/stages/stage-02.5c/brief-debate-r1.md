# Stage 2.5(c) Round 1 Cross-Debate Brief (`brief-debate-r1.md`)

All three independent blind audit reports are on disk:
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-neon.md`
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-carbon.md`
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-sol.md`

## Instructions for Cross-Debate (`debate-r1-{neon,carbon,sol}.md`)

Read all three `review-r1-*.md` reports (and verify against repository source code or `--network none` scratch probes in `/tmp/` wherever peers disagree; **NEVER modify repository source files** and **NEVER read/touch `.personal/` or `docs/note.md`**). Produce your focused adversarial cross-debate and convergence rulings on the **6 key synthesis questions** below:

### Q1 — `member_map.cpp` / `interface.cpp` Causality Proof (`r-sol` `MF-04` vs `r-neon` `A5-SI-01` vs `r-carb` `CARB-NOTE-01`)
- Verify `r-sol-25c1`'s `MF-04` counterexample (parent with branch 0 emitting on `eq(row.new_tokens, 0)`, branch 1 skipping on `eq(row.new_tokens, 0)`, branch 2 skipping on `row.new_tokens >= 1` -> `TemplateLibrary::read` reports definite `cycle /causality` even though `0` gives `ambiguous_template` and `>=1` skips!).
- What is the **smallest complete fix** (`ponytail` + `codebase-design`) that eliminates false definite `cycle /causality` on overlapping/row-dependent guards AND replaces `member_map.cpp:29-55` hardcoded wire matching cleanly without building an over-engineered SMT solver?

### Q2 — Unified `TemplateSelection` Candidate Evaluation, Guard Algebra & Memoization (`r-sol` `MF-01/02`, `r-carb` `CARB-MF-03/06/08`, `r-neon` `A5-MF-01/02/03`)
- Converge on ONE exact design for `selection.cpp` + `bindings.cpp` + `expression.cpp`:
  1. **Dynamic repeat & port/packing qualification (`MF-01`)**: qualifying dynamic geometry *inside* candidate viability before recording a viable frame, while respecting empty-member no-effect paths.
  2. **Canonical guard conjunction semantics (`CARB-MF-03`)**: decide definitively whether concrete arithmetic faults (`overflow` / zero-div) on bound variables propagate over `false` conjuncts everywhere (`select`, `query`, `partial=false`, and `partial=true` on bound conjuncts while suspending *only* unbound conjuncts) OR Kleene-absorb symmetrically — verify that whichever rule is chosen preserves `select()`/`query()` equivalence, partial-bind monotonicity, and candidate permutation invariance!
  3. **Commutative/associative `FrameChoice` + `Cuts` join-semilattice (`A5-MF-01/02`, `CARB-MF-06`, `MF-02`)**: orthogonal `MatchState` (`NoMatch | UniqueMatch | ParentConflict`) + `min_child_ambiguity` + full semantic witness comparison in `Cuts::add`.
  4. **Cross-definition `MemoSite` key (`A5-MF-03`, `CARB-MF-08`, `⑩ R3-ASTRA-06`)**: verify whether dropping `const TemplateCall *` (keying on `(family, bound_parameters, members.data(), members.size())` with owned/stable parameter keys and lazy growth) is 100% sound when two distinct parent definitions call the same child family with different `caller->contract` / state wiring! (Check carefully: can `caller->contract` affect a *matched* child frame or only parent link/state checks?)

### Q3 — C++23 Cold-Path `Diagnostic` Boxing, Cleanroom `.at()`/`.get<T>()` Elimination, and `CoarseGraph` Blast Radius
- **Boxed `Diagnostic` (`A2-MF-01`, `CARB-MF-02`)**: Compare `std::unique_ptr<const Diagnostic>` vs `std::shared_ptr<const Diagnostic>` (note: check whether `Result<T>` or `CandidateFault` requires copyability!) and moving `template_gap` out of `Diagnostic` into `SelectionResult = std::variant<TemplateEntry, SelectionGap>`.
- **`CoarseGraph` (`A2-MF-04`, `CARB-SI-01`)**: Check exact caller count of `graph.events` / `graph.scopes` / `graph.work` / `graph.edges` across Stage 3–6 files before choosing `const` accessors vs keeping value/move-assignable handle semantics without breaking unmigrated Stage 3–6 TUs.
- **Cleanroom accessor & narrowing cleanup (`MF-03`, `A2-MF-02/03`, `CARB-MF-04`)**: Agree on the exact scope of `JsonCursor` replacements in `adapters/sglang/templates.cpp`, `production.cpp`, `bindings.cpp`, `json.hpp` narrowing casts, and replacing `without_fields` serialize-then-strip chains.

### Q4 — Python 3.11+ Boundary Deepening, Exception Containment & Release Durability
- Converge on:
  1. `schema.py`: removing bare `schema is object` escape hatch (using explicit `JsonValue` / `OpaqueJson` only where genuinely opaque), fixing `to_wire` (`list` recursion + `not isinstance(value, type)` + cycle-free `frozenset`), accepting `dict | MappingProxyType`, and checking `from __future__ import annotations` removal scope + `ErrorCode` string representation (`stage1.py:111` vs external wire compatibility).
  2. `sglang_contract.py` (`MF-05`, `A1-MF-02`): exact C++/Python required-key vs field-value diagnostic precedence + `bytes(raw)` defensive copy on `bytearray` + `StrEnum` closed sets.
  3. `abi/native_patch.py`, `abi/hooks.py`, and `verification/` (`MF-06`, `A3-MF-02`): fail-closed latching WITHOUT disguising `KeyError`/`TypeError`/`AttributeError`/`AssertionError` as `UNSUPPORTED_ABI` or unverified evidence, plus atomic staging in `patch_4e155ecc.py` (`SI-09`).
  4. `host/libraries/{store,release,templates,increment}.py` (`MF-07`, `MF-08`, `MF-09`, `A1-MF-02`, `CARB-MF-05`): bottom-up directory `fsync` before `current.json` swap, complete typed schema validation in `release.py` without double-parse churn, and `conflict /queries/i` on duplicate qualification receipt queries in `increment.py`.

### Q5 — Parallel CTest `< 2.0 s` on BOTH Python 3.12 & 3.11 + Unified Zero-Dep Seeded PBT Suite
- Verify `r-carb-25c1`'s two `cProfile` fixes (`NativeEngineRunner._slot` avoiding redundant pre-link `6.5 MB` `file_digest` when `os.link` succeeds + single-pass `canonical_utf8`) plus `r-sol-25c1`'s `MF-11` Python 3.11 budget requirement, and merge all three reviewers' PBT tables (`MF-10` + `N-03` float magnitude fix, `A4-SI-01`, `CARB-MF-07`) into **one deduplicated, non-tautological C++ + in-process Python PBT suite** keeping parallel CTest `< 1.65 s` on **both** Python 3.12.3 and Python 3.11.15!

### Q6 — Unified `.agents/skills/modern-code-paradigm/` (`v2.0`) & `docs/review-contract.md` §3.3 Spec
- Reconcile the three proposed `v2.0` specs (`MF-12`, `r-neon` Part B/C, `CARB-MF-09`) into one clean, non-duplicative upgrade (including fixing `python311-boundaries.md`'s `from __future__ import annotations` and single-implementer `SlotState(Protocol)` example).

---

## Output Paths & Receipts
- `r-neon-25c1` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-neon.md` → post `@coordinator [debate-25c-r1-neon-done]`
- `r-carb-25c1` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-carbon.md` → post `@coordinator [debate-25c-r1-carbon-done]`
- `r-sol-25c1` (ULTRA-THIN WRAPPER: run ONE `codex exec --ephemeral` command, never `read_file` large Markdowns into AGY context) → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/debate-r1-sol.md` → post 3-line receipt `@coordinator [debate-25c-r1-sol-done]`
