# Stage 2.5(c) R1 — Retroactive 9-Skill Deep Audit, Codebase Deepening & Paradigm v2.0 Upgrade Mandate

## 1. Mission & Why This Is a Full Improvement Pass (Not a Mere Pass/Fail Check)

Stage 2.5(a) (`.agents/skills/modern-code-paradigm/` v1.0 + `docs/review-contract.md` §3.3) and Stage 2.5(b) Waves 1–2 (full refactor of Stage 1 + Stage 2 C++23 & Python code) were authored **before** the project installed the 9 global engineering skills documented in [`docs/engineering-skills.md`](../../../engineering-skills.md).

Per explicit user instruction, **Stage 2.5(c) MUST actively apply the newly installed skills to audit, prune, deepen, and upgrade BOTH the already-completed Stage 2.5(b) code/tests AND the Stage 2.5(a) paradigm skill itself** before sealing Stage 2.5 and advancing to Stage 3.

---

## 2. Task-Matched Skills to Load Before Auditing (Progressive Disclosure — Load Only Relevant Files)

Read [`docs/engineering-skills.md`](../../../engineering-skills.md) first, then load the `SKILL.md` (and only matching `references/*.md`) for your assigned lens from your global skill directory (`~/.gemini/config/skills/` for Gemini reviewers; `~/.codex/skills/` for Codex `reviewer-sol`):

1. **Architecture & Anti-Bloat (ALL 3 Reviewers MUST load)**:
   - `codebase-design/SKILL.md` + `codebase-design/DEEPENING.md`
   - `ponytail/SKILL.md`
   - Workspace `.agents/skills/modern-code-paradigm/SKILL.md`
2. **Language & Boundary Discipline**:
   - C++23 surface: `modern-cpp/SKILL.md` + `modern-cpp/references/{anti-patterns,safe-idioms,cpp20-features,cpp23-features}.md` (**strictly intersected with `.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md` GCC 13.3 `-static` capability matrix** — `<print>`, `ranges::to`, `flat_map`, deducing `this`, and header `<format>` remain banned).
   - Python 3.11+ surface: `python-dev/SKILL.md` + `python-dev/references/{patterns,external-io}.md` (and `modern-python/SKILL.md` where packaging/lint contracts apply).
3. **Algebraic Verification & Evidence**:
   - `property-based-testing/SKILL.md` + `property-based-testing/references/{generating,reviewing}.md`
   - `systematic-debugging/SKILL.md` + `verification-before-completion/SKILL.md`

---

## 3. Scope Under Full-File Retroactive Audit

Read the **actual current working tree** (do NOT limit yourself to `git diff`):
1. **Stage 2.5(a) Paradigm Artifacts**:
   - `.agents/skills/modern-code-paradigm/SKILL.md`
   - `.agents/skills/modern-code-paradigm/references/{cpp23-boundaries.md,python311-boundaries.md,codex-guardrails-and-gates.md}`
   - `docs/review-contract.md` (§3.3 and Stage 2.5 gates)
2. **Stage 2.5(b) Refactored C++23 Cleanroom & Adapter Surface**:
   - `src/engine/core/contracts/**`
   - `src/engine/core/graph/**`
   - `src/engine/core/templates/**`
   - `src/engine/adapters/**` & Stage 1–2 boundaries in `src/engine/core/legacy/**` (bridge seams only; Stage 3–6 legacy callers not yet migrated must remain green)
3. **Stage 2.5(b) Refactored Python 3.11+ Surface**:
   - `src/python/prologue/common/{schema.py,contracts.py,canonical_json.py,publication.py,errors.py,...}`
   - `src/python/prologue/sglang/{patch_4e155ecc.py,abi/*,shared/*}`
   - `src/shared/sglang_contract.json` & codegen/contract checks
4. **Stage 1 & Stage 2 Verification Suites**:
   - `tests/unit/test_contracts.cpp`, `tests/unit/test_graph_coarsening.cpp`, `tests/unit/test_templates_and_patch.cpp`, `tests/unit/test_sglang_contract.py`, and `prologue-cli self-check` Stage 1–2 paths
   - `docs/multi-agent-worflow-20261130/stages/stage-02.5b/{spec.md,build-receipt.md}`

### Forbidden / Read-Only Boundaries
- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **READ-ALLOWED, WRITE-FORBIDDEN**: `third_party/sglang` (`4e155ecc`), `src/shared/cost_families.json` (frozen until Stage 5), `docs/windows/`, `data/`.
- Reviewers are **strictly read-only on repository source files** (you MAY run offline `--network none` container builds/tests into `/tmp/...` to gather hard empirical evidence).

---

## 4. Five Mandatory Retroactive Improvement Axes (Report Concrete Findings & Actionable Redesigns)

Every reviewer MUST evaluate and propose concrete code + skill upgrades across all 5 axes:

### Axis 1 — Deep Modules vs. Shallow Ceremony (`codebase-design` + `ponytail`)
- Apply the **Deletion Test** and **One-Adapter Seam Rule** (`DEEPENING.md`) to every helper, wrapper class, conversion layer, and boundary struct created in Stage 1, Stage 2, and Stage 2.5(b):
  - Did Stage 2.5(b)'s mechanical removal of `throw`/`catch` or dict indexing introduce **shallow pass-through wrappers**, **single-caller helper functions**, **ceremony DTOs**, or **modernization-for-form's-sake indirection**?
  - Identify exact files/symbols that should be **collapsed, inlined, or deleted** so modules have **smaller interfaces hiding deeper invariants**.

### Axis 2 — C++23 Idiomatic Safety & Zero-Scar Purity (`modern-cpp` + `modern-code-paradigm`)
- Verify `0` `throw`/`catch` in cleanroom `contracts/`, `graph/`, `templates/`, `0` `.local_document()`, `0` `.members().erase`, `0` `<format>` in cleanroom headers, and clean `-Wall -Wextra -Wpedantic -Werror`.
- Check against `modern-cpp` (`anti-patterns.md`, `safe-idioms.md`): value semantics, `std::span` over pointer/container over-constraining, `constexpr`/`[[nodiscard]]`, `<=>`, narrow `Result<T>` error propagation without repetitive boilerplate macros or defensive double-revalidation inside already-parsed domain kernels.

### Axis 3 — Python 3.11+ Engineering Quality (`python-dev` + `modern-python`)
- Check `schema.py`, `contracts.py`, `publication.py`, `patch_4e155ecc.py`, and Stage 1–2 `common/` modules against `python-dev`:
  - Are closed value sets `StrEnum` rather than raw string literals? Are domain records immutable `dataclass(frozen=True, slots=True)` parsed once at the I/O edge?
  - Are ABCs used **only** where `>=2` real variants exist (eliminating hypothetical `Protocol`/ABC ceremony)?
  - **Containment vs. Masking**: Do `try/except` blocks at I/O/boundary seams catch *only* expected boundary exceptions, NEVER swallowing programmer bugs (`KeyError`, `TypeError`, `AttributeError`, `AssertionError`) into generic error returns?
  - Are subprocesses, tempdirs, and file publications resource-safe and atomic?

### Axis 4 — Zero-Dependency Property-Based Test Upgrade (`property-based-testing`)
- Offline air-gapped containers (`prologue-modeling:ubuntu24.04` & `prologue-sglang-env:ubuntu22.04`) have `hypothesis = False` (verified empirically), so per `ponytail` ("never add a dependency for a few lines") + `property-based-testing` (`generating.md`, `reviewing.md`), specify **exact zero-dependency, deterministic seeded domain-generator property tests** (`std::mt19937_64` in C++23; `random.Random(seed)` in Python, keeping CTest `<2.0 s` and `self-check <5.0 s`) to replace/augment point-example tests where genuine algebraic structure exists:
  1. **Canonical JSON & SHA-256**: roundtrip `decode(encode(x)) == x`, idempotence `canonical(canonical(s)) == canonical(s)`, and dict key-order permutation invariance across nested structures/floats/escapes;
  2. **`ReleaseCompatibility` & `GraphCoarsening`**: semilattice commutativity/associativity/idempotence + **non-tautological DAG coarsening oracle** (preserving causal reachability and conserved atomic `GraphWork` across generated valid multi-rank/multi-stream DAGs);
  3. **`TemplateLibrary` / `ParamBinding`**: specialization determinism, structural digest invariance under non-structural metadata changes, and exact rejection of out-of-domain bindings.
- Audit existing Stage 1–2 tests for **tautology** (restating the implementation) or **vacuity**.

### Axis 5 — Stage 2 Carry-Forward Closure + `modern-code-paradigm` v2.0 Upgrade
- Verify real semantic closure of Stage 2 carry-forwards (`R5-SPLIT-01a/01b`, `R5-SPLIT-02a/02b`, `U4-SI-01`, `U4-SI-03`, `⑩ R3-ASTRA-06`) and `sglang-patched` offline cold Docker build compatibility.
- Propose exact diffs/additions to **`.agents/skills/modern-code-paradigm/{SKILL.md, references/*}` (`v1.0 → v2.0`)** and **`docs/review-contract.md` §3.3** so the paradigm skill permanently incorporates `codebase-design` depth rules, `ponytail` anti-ceremony pruning, `python-dev` containment discipline, and `property-based-testing` algebraic verification gates for Stages 3–6!

---

## 5. Role-Specific Deliverables (Round 1 Independent Blind Review)

- **`r-neon-25c1`** (`gemini-4-neon-xhigh`): Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-neon.md` (Primary depth on Axis 1 `codebase-design`+`ponytail` module deepening/pruning + Axis 2 C++23 algebraic purity + Axis 5 `modern-code-paradigm` v2.0 synthesis; full coverage of Axes 1–5).
- **`r-carb-25c1`** (`gemini-4-carbon-high`): Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-carbon.md` (Primary depth on Axis 4 `property-based-testing` non-tautological invariants + Axis 5 semantic carry-forwards & independent offline container/Docker verification `verification-before-completion`; full coverage of Axes 1–5).
- **`r-sol-25c1`** (`gemini-4-hydrogen-low` thin wrapper invoking `codex exec --ephemeral -m gpt-6.2-sol -c model_reasoning_effort=xhigh`): Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r1-sol.md` (Primary depth on line-by-line C++23 `modern-cpp` + Python `python-dev` bug/ceremony/boundary-masking penetration across all modified Stage 1/2/2.5b files + independent container test verification; full coverage of Axes 1–5).

Classify every finding strictly as:
- **`Must Fix` (Blocking Defect / Bloat / Missing Algebraic Property Gate / Paradigm v1.0 Gap — MUST be executed in Stage 2.5(c) improvement build before commit)**
- **`Should Improve` (High-leverage Stage 3–6 interface alignment)**
- **`Note`**
