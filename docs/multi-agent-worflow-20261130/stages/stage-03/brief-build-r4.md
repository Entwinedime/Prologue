# Stage 3 Round 4 Closure Build Brief (`brief-build-r4.md` — `xhigh` + Full `modern-cpp` Stage 1–3 Closure & ASan/UBSan Verification)

You are executing **Stage 3 — Round 4 Complete Closure** (`rulings-r3.md`: `R3-MF-01`..`12` + `R3-SI-01`..`05`) in `/home/prologue` on branch `refactor/clean-architecture`.

## Mandatory Reading Before Writing Code
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/rulings-r3.md` (read **every item** in full!).
2. `/root/.codex/skills/modern-cpp/SKILL.md` + `references/{anti-patterns.md,cpp20-features.md,cpp23-features.md,compiler-hardening.md}`.
3. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`), `/root/.codex/skills/python-dev/SKILL.md`, `/root/.codex/skills/ponytail/SKILL.md`, and `/root/.codex/skills/verification-before-completion/SKILL.md`.

## Hard Boundaries & Constraints
- **Forbidden Paths**: NEVER read or touch `.personal/` or `docs/note.md`. NEVER modify `docs/windows/`, `data/`, `third_party/sglang`, `src/shared/sglang_contract.json`, or `src/shared/cost_families.json`.
- **No `git commit` or `git push`**.
- **Cleanroom Hygiene**: Keep 100% of `header_audit.cmake` green (`0` `nlohmann`, `0` `core/legacy/`, `0` `throw`/`try`/`catch`, `0` `without_fields`/`.members().erase()`, `0` raw `new`/`delete`, `0` `core/serving/` includes in `core/templates/`), `0` `from __future__ import annotations` across Stage 1–3 Python files, Ruff clean on all touched `src/python/` and `src/engine/tests/*.py` files, and `0` `__pycache__`/`.pyc` under `src/`.

## Mandatory Verification Gates Before Writing Receipt
1. **Release Build, Header Audit & 3-Seed 7/7 CTest + `self-check` in BOTH Containers** (`prologue-modeling:ubuntu24.04` Python 3.12.3 & `prologue-sglang-env:ubuntu22.04` Python 3.11.15, `--network none -e PYTHONDONTWRITEBYTECODE=1`):
   - `cmake --build "$B" --target prologue prologue_static prologue_local_graphs_static stage1_contracts_test stage2_templates_consumer stage2_sglang_consumer stage3_timeline stage1_header_check -j 24` (`0` warnings)
   - Run `./$B/stage1_contracts_test`, `./$B/stage2_templates_consumer`, `./$B/stage2_sglang_consumer`, and `./$B/stage3_timeline` (3 seeds, `< 1.0 s`)
   - Run **3 consecutive parallel CTest runs** (`ctest --test-dir "$B" --output-on-failure --parallel 7` across default seed, `0x33A1`, `0x33B2`) — **7/7 PASS in `< 2.0 s`**!
   - Run `PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir "$B"` — **7/7 PASS in `< 5.0 s`**!
2. **ASan + UBSan Sanitizer Verification Pass** (`prologue-modeling:ubuntu24.04`):
   - Configure a separate dynamic sanitizer build `build/engine-asan` (adding a CMake option like `-DPROLOGUE_SANITIZE=ON` if `-static` targets need to be skipped or linked dynamically when sanitizers are active, while default `OFF` keeps canonical `-static` `prologue` & `prologue_local_graphs` in `build/engine-rel`!) with `-fsanitize=address,undefined -fno-omit-frame-pointer` and `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` + `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1`, and run all 4 C++ test binaries (`stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`, `stage3_timeline`) + 7/7 CTests confirming **zero** sanitizer errors!
3. Verify canonical static ELFs in `build/engine-rel` (`PT_INTERP == 0`, `DT_NEEDED == 0`, `(1,1,1,0)` catalog copies), fortified `*_chk@GLIBC` symbols in dynamic `prologue`, unchanged `sglang_contract.json` SHA-256 (`9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`), Ruff clean across `src/python/` and `src/engine/tests/{stage1,stage2,stage3}.py`, `0` `__pycache__`/`.pyc` under `src/`, and `git diff --check`.

Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-r4.md` directly on disk and output ONLY a concise 3-line summary as your final message.
