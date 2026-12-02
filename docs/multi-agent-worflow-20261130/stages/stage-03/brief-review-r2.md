# Stage 3 Round 2 Independent Blind Full-Code Review Brief (`brief-review-r2.md`)

You are conducting **Stage 3 — Round 2 Independent Blind Deep Code & Architecture Review** on `/home/prologue` (`refactor/clean-architecture`).

## Authoritative Inputs
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/rulings-r1.md` (All 14 `Must Fix` clusters + 7 `Should Improve` items from Round 1).
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-r2a.md` and `build-receipt-r2b.md`.
3. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md` & `global-blueprint.md` (Ch.5 §5.1–§5.5, §2.1, §2.2, §7.5 `L968`).
4. `/home/prologue/docs/review-contract.md` and `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`) *(Note for Codex reviewer: do NOT read `modern-cpp/SKILL.md`)*.

## Strict Review Rules
- **Full-Code Deep Audit (Not Incremental-Only!)**: Per `charter.md` §I.2, verify **both** (a) complete, genuine root-cause closure of every `R1-MF-01`..`14` and `R1-SI-01`..`07` in `rulings-r1.md` (no superficial patches!) **AND** (b) full-file correctness across all Stage 3 C++23 and Python 3.11+ code, opening new findings if any real defect exists.
- **Strictly Read-Only Workspace**: Do NOT modify any repo source or shared `build/` directory, and do NOT read `.personal/`, `docs/note.md`, or other reviewers' `review-r2-*.md` reports.
- **Respect Section 3 Guardrails in `rulings-r1.md`**: Do not re-open rejected spec-violating proposals (keep `sglang_contract.json` untouched, keep §5.1 integer ordinals `slot: int` / `pages: [int]` with server-side authority, keep `transport.wait{ticket}` closed with coalesced `protocol{record}`, and keep fixed-graph `prologue execute` free of fake `ServingSession` scaffolding).

## Output Format
1. **Overall Grade & Gate Verdict** (`Must Fix` count, `Should Improve` count, `Nit` count).
2. **Item-by-Item Closure Verification of `rulings-r1.md`** (`R1-MF-01`..`14` and `R1-SI-01`..`07`: `CLOSED` vs `STILL OPEN` with exact file+line proof).
3. **Any Remaining or Newly Discovered Findings** (`R2-<AGENT>-01`, ... with exact severity, file+line anchor, concrete counterexample/trace, and minimal clean fix).
