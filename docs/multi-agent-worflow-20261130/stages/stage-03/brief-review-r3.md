# Stage 3 Round 3 Full-Code Retroactive Deep Review Brief (`brief-review-r3.md` — Covering Stage 1 + Stage 2 + Stage 3)

You are conducting **Stage 3 — Round 3 Independent Blind Full-Code & Retroactive Deep Engineering Review** on `/home/prologue` (`refactor/clean-architecture`).

## Why This Round Covers Stage 1 + Stage 2 + Stage 3 Together
Before sealing Stage 3, this review performs a **complete, first-principles full-code verification across 100% of the cleanroom C++23 and Python 3.11+ code built in Stage 1, Stage 2, and Stage 3**, with **full activation of `modern-cpp` and all installed engineering skills**:
1. **Skill Suite to Load & Apply**:
   - `modern-cpp/SKILL.md` + `references/{anti-patterns.md,cpp20-features.md,cpp23-features.md,compiler-hardening.md}` *(respecting our offline container GCC 13.3.0 / libstdc++ 13 boundary where `<print>` and `<flat_map>` are unavailable without experimental flags, documented in `.agents/skills/modern-code-paradigm/SKILL.md` v2.0)*
   - `.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0` Laws 1–9)
   - `codebase-design/SKILL.md`, `ponytail/SKILL.md`, `python-dev/SKILL.md`, `modern-python/SKILL.md`, `property-based-testing/SKILL.md`, `verification-before-completion/SKILL.md`
2. **Authoritative Project Contracts**:
   - `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/rulings-r2.md` & `build-receipt-r3.md`
   - `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md` & `global-blueprint.md` (Ch.3–Ch.5, §7.5)
   - `/home/prologue/docs/review-contract.md` (`Must Fix`, `Should Improve`, `Nit`; §3.3 `D4–D9`)

## Scope of Full-Code Inspection (Read-Only Workspace)
- **Do NOT modify any repository files or shared `build/` directories**, and **do NOT read `.personal/`, `docs/note.md`, or other `review-r3-*.md` reports**.
- Inspect **both**:
  1. **Complete root-cause closure of `rulings-r2.md`** (`R2-MF-01`..`06` and `R2-SI-01`) across Stage 3 (`src/engine/core/serving/**`, `src/engine/tools/**`, `src/engine/core/performance/legacy_cost_bridge.*`, `src/python/prologue/common/control_peer.py`, `src/python/prologue/integrations/frameworks/sglang/control/**`, `src/python/prologue/integrations/runtimes/pytorch/control.py`, `src/python/prologue/host/workflow/**`, `src/python/prologue/verification/**`, `src/engine/tests/{stage3_timeline.cpp,stage3.py}`); **AND**
  2. **Retroactive `modern-cpp` + 9-Skill quality & correctness audit of Stage 1 + Stage 2** (`src/engine/core/contracts/**`, `src/engine/core/graph/**`, `src/engine/core/templates/**`, `src/engine/adapters/sglang/**`, `src/python/prologue/common/**`, `src/python/prologue/integrations/frameworks/sglang/{abi,shared}/**`, `src/engine/tests/{stage1_contracts.cpp,stage2_templates.cpp,stage2_sglang.cpp,stage1.py,stage2.py}`):
     - Are there any remaining pre-C++20/23 anti-patterns (`modern-cpp` table: raw owning pointers, pointer+length instead of `std::span`, C-style casts, `#define` constants, SFINAE instead of concepts, error-code out-params instead of `Result<T>`, missing `[[nodiscard]]` on fallible/value-returning APIs, uninitialized locals, iterator/lifetime hazards, or compiler-hardening gaps)?
     - Are there any shallow pass-through wrappers, defensive re-validation inside trusted algebraic kernels, silent fallback branches, or tautological/weak test assertions (`codebase-design`, `ponytail`, `modern-code-paradigm` v2.0, `property-based-testing`)?
- **Respect Frozen Guardrails**: Keep `src/shared/sglang_contract.json` (`9cf2cd05...`) and `src/shared/cost_families.json` untouched; keep §5.1 integer ordinals (`slot: int`, `pages: [int]`) and closed `transport.wait{ticket}`; keep Stage-4/5/6 scheduled targets (`probes/`, `core/performance/` internals, `core/legacy/json_io.*`) scoped to their upcoming stages.

## Required Output Structure
1. **Overall Grade & Gate Verdict** (`Must Fix` count, `Should Improve` count, `Nit` count — **both `Must Fix == 0` AND `Should Improve == 0` are required to pass!**).
2. **Closure Verification of `rulings-r2.md`** (`R2-MF-01`..`06` and `R2-SI-01` with exact file+line proof).
3. **Retroactive Stage 1 + Stage 2 + Stage 3 `modern-cpp` & 9-Skill Audit Summary** (confirming checked subsystems and compiler hardening).
4. **Findings (`R3-<AGENT>-01`, ...)** — Exact severity (`Must Fix` | `Should Improve` | `Nit`), exact file+line anchor, concrete trace/counterexample, and minimal clean modern C++23 / Python 3.11+ fix.
