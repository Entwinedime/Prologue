# Stage 2.5(c) Round 2 Full-Depth Verification Mandate (`brief-review-r2.md`)

## 1. Mission & Full-Codebase Scope (No Incremental-Only Shortcut)

Waves 1 and 2 of the Stage 2.5(c) 9-skill retroactive improvement build have completed (`MF-25C-01` through `MF-25C-11`, documented in [`build-receipt-r1-wave1.md`](build-receipt-r1-wave1.md) and [`build-receipt-r1.md`](build-receipt-r1.md)).

Per `charter.md` §3.1, **Round 2 is a full-depth audit, NOT a diff-only rubber stamp**:
1. Read the **actual full files** across:
   - Upgraded Stage 2.5(a) paradigm & review contract: `.agents/skills/modern-code-paradigm/{SKILL.md, references/*}` (`v2.0`, including `algebraic-verification.md`) and `docs/review-contract.md` §3.3;
   - Refactored C++23 cleanroom & adapters: `src/engine/core/{contracts,graph,templates}/**`, `src/engine/adapters/**`, `src/engine/core/legacy/result_bridge.hpp`, `src/engine/tests/{pbt_seed.hpp,stage1_contracts.cpp,stage2_templates.cpp,stage2_sglang.cpp}`;
   - Refactored Python 3.11+ surface & tests: `src/python/prologue/common/**`, `src/python/prologue/host/{libraries,runtime}/**`, `src/python/prologue/integrations/frameworks/sglang/{abi,shared}/**`, `src/python/prologue/verification/**`, `src/engine/tests/{stage1.py,stage2.py}`.
2. Verify whether **every single ruling `MF-25C-01` through `MF-25C-11`** in [`review-debate-r1.md`](review-debate-r1.md) is genuinely closed from first principles (zero superficial workarounds, zero tautological/vacuous property tests, zero new shallow ceremony, zero hidden exception leaks, genuine `< 1.65 s` target / `< 2.0 s` hard ceiling on both Python 3.12.3 and Python 3.11.15).
3. You retain full authority to open **new** `Must Fix` findings if you uncover any genuine semantic bug, safety hole, or contract violation anywhere in the Stage 1–2 / 2.5 surface.

### Strict Read-Only & Boundary Rules
- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **STRICTLY READ-ONLY on all `/home/prologue` source/doc files** (write ONLY your assigned `review-r2-*.md` report; run any independent `--runtime runc --network none` container builds/probes strictly in `/tmp/` and clean up `/tmp/` scratch files before finishing).
- Do NOT read peer `review-r2-*.md` reports during blind R2 review.

---

## 2. Role Deliverables & Severity Criteria

- **`r-neon-25c2`** (`gemini-4-neon-xhigh`): `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r2-neon.md` (Primary depth: `MF-25C-01..05` C++23 module depth, 8 B `Diagnostic` + `SelectionGap` separation, `TemplateSelection` semilattice/memo/guard algebra, `MapMembers` witness proof, and `MF-25C-11` Paradigm v2.0 + `review-contract.md` §3.3 coherence).
- **`r-carb-25c2`** (`gemini-4-carbon-high`): `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r2-carbon.md` (Primary depth: `MF-25C-09..10` non-tautological/non-vacuous audit of all 4 C++/Python seeded PBT suites + independent air-gapped dual-interpreter CTest / `self-check` / frozen-asset verification + `MF-25C-06..08` Python durability & schema soundness).
- **`r-sol-25c2`** (`gemini-4-hydrogen-low` thin wrapper invoking `codex exec --ephemeral -m gpt-6.2-sol -c model_reasoning_effort="xhigh"`): `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5c/review-r2-sol.md` (Primary depth: thorough line-by-line C++23 and Python 3.11+ code review and boundary-case verification across all Wave 1 + Wave 2 changes, checking whether all R1 rulings are cleanly resolved + independent container test verification).

Classify findings strictly as `Must Fix` (genuine blocking defect / invariant violation before Stage 2.5 commit), `Should Improve` (deferred cleanly to Stage 3–6), or `Note`. State clearly at the top whether `Must Fix == 0` (PASS to seal Stage 2.5) or `HOLD`.
