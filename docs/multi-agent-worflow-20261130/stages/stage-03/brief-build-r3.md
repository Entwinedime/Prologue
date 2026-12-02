# Stage 3 Round 3 Remediation Build Brief (`brief-build-r3.md`)

You are executing **Stage 3 — Round 3 Surgical Closure** (`rulings-r2.md`: `R2-MF-01`..`06` + `R2-SI-01`) in `/home/prologue` on branch `refactor/clean-architecture`.

## Mandatory Reading
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/rulings-r2.md` (read **every single item** in full!).
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md`.
3. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`) and `/root/.codex/skills/ponytail/SKILL.md` (Do NOT read `modern-cpp/SKILL.md`).

## Hard Constraints
- **Forbidden Paths**: NEVER read or touch `.personal/` or `docs/note.md`. NEVER modify `docs/windows/`, `data/`, `third_party/sglang`, `src/shared/sglang_contract.json`, or `src/shared/cost_families.json`.
- **No `git commit` or `git push`**.
- **Cleanroom Hygiene**: Keep 100% of `header_audit.cmake` green (`0` `nlohmann`, `0` `core/legacy/`, `0` `throw`/`try`/`catch`, `0` `without_fields`/`.members().erase()`, `0` `core/serving/` includes in `core/templates/`), `0` `from __future__ import annotations` in Stage-3 Python files, and `0` `__pycache__`/`.pyc` under `src/`.

## Verification Before Writing Receipt
Run inside **BOTH** `prologue-modeling:ubuntu24.04` (Python 3.12.3) AND `prologue-sglang-env:ubuntu22.04` (Python 3.11.15) with `--network none -e PYTHONDONTWRITEBYTECODE=1`:
1. Rebuild Release targets (`prologue`, `prologue_static`, `prologue_local_graphs_static`, `stage3_timeline`, `stage1_header_check`) with `0` warnings.
2. Run `./$B/stage3_timeline` across default seed + `0x33A1` + `0x33B2` (`< 1.0 s`).
3. Run **3 consecutive parallel CTest runs** (`ctest --test-dir "$B" --output-on-failure --parallel 7` across default seed, `0x33A1`, `0x33B2`) — **7/7 PASS in `< 2.0 s` (target `< 1.65 s` on Python 3.12.3)**!
4. Run `PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir "$B"` — **7/7 PASS in `< 5.0 s`**!
5. Verify static ELFs, unchanged `sglang_contract.json` SHA-256 (`9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`), Ruff checks on touched Python files, `0` `__pycache__`/`.pyc` under `src/`, and `git diff --check`.

Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-r3.md` directly on disk and output ONLY a concise 3-line summary as your final message.
