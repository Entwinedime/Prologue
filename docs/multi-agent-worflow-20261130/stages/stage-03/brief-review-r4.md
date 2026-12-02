# Stage 3 Round 4 Final Full-Code & Container-Verified Review Brief (`brief-review-r4.md` — Covering Stage 1 + Stage 2 + Stage 3)

You are conducting **Stage 3 — Round 4 Independent Blind Full-Code & Container-Verified Review** on `/home/prologue` (`refactor/clean-architecture`).

## Authoritative Inputs & Skills
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/rulings-r3.md` & `build-receipt-r4.md` (All 17 Round 3 rulings `R3-MF-01`..`12` + `R3-SI-01`..`05` across Stage 1–3 + ASan/UBSan pass).
2. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`Revision: 2.1`) and `modern-cpp/SKILL.md` + `references/{anti-patterns.md,cpp20-features.md,cpp23-features.md,compiler-hardening.md}`, `codebase-design/SKILL.md`, `ponytail/SKILL.md`, `python-dev/SKILL.md`, `property-based-testing/SKILL.md`, `verification-before-completion/SKILL.md`.
3. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md`, `global-blueprint.md` (Ch.3–Ch.5, §7.5), and `docs/review-contract.md`.

## Strict Workspace & Concurrent Container Rules
- **DO NOT modify, create, or delete any repository source or `build/` files** (ONLY write your own review report `review-r4-{neon,carbon,sol}.md`!). Do NOT read `.personal/`, `docs/note.md`, or other `review-r4-*.md` files.
- **Full Independent Container Verification Authority (`charter.md` §3.1.4)**:
  When running container tests/probes concurrently with the other two reviewers, mount `/home/prologue` **read-only (`:ro`)** with `--tmpfs /tmp:exec,mode=1777 -e PYTHONDONTWRITEBYTECODE=1 --network none` so `CTestCostData.txt` / `Testing/Temporary` in `/home/prologue/build/*` is never concurrently mutated! For example:
  ```bash
  docker run --rm --runtime runc --network none --tmpfs /tmp:exec,mode=1777 -e PYTHONDONTWRITEBYTECODE=1 \
    -v /home/prologue:/workspace:ro -w /workspace \
    prologue-modeling:ubuntu24.04 bash -lc '
      PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir /workspace/build/engine-rel &&
      /workspace/build/engine-rel/stage1_contracts_test &&
      /workspace/build/engine-rel/stage2_templates_consumer &&
      /workspace/build/engine-rel/stage2_sglang_consumer &&
      /workspace/build/engine-rel/stage3_timeline
    '
  ```
  (And similarly in `prologue-sglang-env:ubuntu22.04` and/or against `/workspace/build/engine-asan` with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1:detect_stack_use_after_return=0`!)

## Review Mandate
1. Verify **100% root-cause closure** of all 17 items in `rulings-r3.md` (`R3-MF-01`..`12` and `R3-SI-01`..`05`) across Stage 1, Stage 2, and Stage 3, plus the `Revision: 2.1` upgrade in `.agents/skills/modern-code-paradigm/SKILL.md`.
2. Perform an **unrestricted full-code check** across Stage 1–3 (`src/engine/{core,adapters,tools}/`, `src/python/prologue/`, `src/engine/tests/`) for any newly introduced regression or genuine remaining defect (`Must Fix == 0` AND `Should Improve == 0` required to seal Stage 3!).
3. Output:
   - **Overall Grade & Gate Verdict** (`Must Fix` count, `Should Improve` count, `Nit` count),
   - **Item-by-Item Closure Table for `rulings-r3.md`** (`R3-MF-01`..`12` and `R3-SI-01`..`05`),
   - **Independent Container & Artifact Verification Evidence**,
   - **Any Remaining Findings** (if any).
