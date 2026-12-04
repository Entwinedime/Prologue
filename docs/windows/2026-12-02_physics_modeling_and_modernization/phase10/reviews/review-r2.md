# Phase 10 Authoritative Independent Review — Round 2 (`review-r2.md`)

- **Arbitrator**: `p10-rev-merge-r2` (Independent Review Arbitrator, Round 2)
- **Branch / Baseline**: `physics-modeling-and-modernization` vs `HEAD = 699d9d3089c8c433ef71c826b69f564a4f08d034`
- **Scope Audited**: Full uncommitted Phase 10 diff (`S01` / `S02` / `S03` / `WP-5` + Round 2 remediation) across `src/`, `tests/`, and `docs/design/` (33 modified files, `+1953 / -618`, plus untracked `tests/python/test_acquisition_workflow.py`) and rebuilt local images (`prologue-sglang:ubuntu22.04`, `prologue-control:ubuntu22.04`)
- **Synthesized From**: Independent Draft Reviews A (`p10-rev-a-r2`) & B (`p10-rev-b-r2`), with all four Round 1 blockers (`MF-1`..`MF-4`), all four Round 1 suggestions (`S-1`..`S-4`), and Draft B's minor suggestion spot-checked directly against live source, host lint, and hygiene checks

---

## 1. Overall Verdict

**`PASS`** (`0` `Must Fix` blockers)

Both independent Round 2 reviewers unanimously reached **`PASS` (`0` blockers)**, and live-source arbitration confirms that all four Round 1 blockers (**MF-1**..**MF-4**) and all four Round 1 suggestions (**S-1**..**S-4**) have been cleanly closed at their single owners with matching unit/CTest coverage and rebuilt worker/control images. No regressions, dead backward-compatibility tracks, sibling-distrust defenses, or four-layer violations remain across the full uncommitted Phase 10 diff against `HEAD = 699d9d3`.

---

## 2. Four-Layer Quality Audit Summary

### Layer 1 — Top-Level Architecture & Physical / Business Mainline Correctness
- **Ascend Probe Physical-Directory Deduplication & Multi-Cut Replay (MF-1 closed)**: `src/probes/ascend/native_calls.cpp:24, 70-89, 450-469` canonicalizes `PROLOGUE_NATIVE_RUNTIME_DIR` by physical `(st_dev, st_ino)` via `::stat()` inside `PreserveErrno` and pointer-stable `std::list<DirectoryEntry>`, serialized under `directory_mutex` by both callers (`recording_directory` and `prologue_set_runtime_enabled`). Path aliases (`dir` vs `dir/.`) return the identical interned pointer, eliminating duplicate `halSqCqAllocate` replay while replaying cached allocations once into each distinct cut directory. Both `tests/probes` CTest binaries pass (Release & ASan/UBSan), and both `prologue-sglang:ubuntu22.04` (`1d174a649345`) and `prologue-control:ubuntu22.04` (`542a75fc6533`) carry the rebuilt `/opt/prologue/lib/libprologue_ascend_observer.so` (`stat@GLIBC_2.33`).
- **Honest Publication Contract for `library bootstrap` (MF-2 closed)**: `src/python/prologue/host/cli.py:204-207, 239` fails fast on immutable fixed releases (`(store.root / "release.json").exists()`) before launching `ModelingProcess` or NPU capture, and publishes via atomic lock-serialized `store.publish(increment)` (without `expected=release`) so concurrent updates merge rather than silently dropping captured evidence. Covered by `tests/python/test_host_orchestration.py:772-849`.
- **Public CLI Contract Docs Synced (MF-4 closed)**: `docs/design/development.md:27, 32` (`5 域 13 命令`, `library: inspect、acquire、bootstrap、publish`) and `docs/design/user_contract.md:15` (`library bootstrap` row) now match `src/python/prologue/host/cli.py` and `tests/python/test_host_orchestration.py:681`.
- **Core Phase 10 Mainline Verified Intact**: WP-5 C++23 async-tail shutdown (`native.cpp:146-153`, `session.cpp:100`), S03 pure `_ZN9SplitFuse7FAInfer*` cold-L2 device kernel profiling (`performance_catalog.json:286`, `primitives.py`, `primitive_probes.py`, `docs/design/performance.md:32`), S02 four-stage orthogonal acquisition + 90 s init-hang watchdog (`local_recipes.py`, `local_runners.py`, `replenishment.py`, `templates.py`, `increment.py`), and S01 producer fixes (`common/timing.py`, `shared/resources.py`, `observation/model.py`, `observation/timing.py`) remain physically honest and single-owner.

### Layer 2 — Functional Redundancy & High-Bar Necessity (Zero Backward Compatibility)
- **Dead Pre-S02 Residue Purged (MF-3 closed)**:
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py` (252 lines): removed `batch_rule`, `structural_rank()`, `batch()`, `worker_services()`, `BatchReadback.observed_asset()`, and unused `SessionCapture`/`scheduler_batch_rule` imports; narrowed `CostSamples.product()` (L77-89) and `extract()` (L92-98) to the active `"collective"` peer path while retaining `CostSamples.device_support()` (L107-109, used by `LocalPrebuiltHost`).
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py`: removed `scheduler_batch_rule` (inlined on `LocalSchedulerBatch.name`).
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py:597-620`: stripped dead `include_device`, `worker.catalog()`, `LocalRule.asset()`, `CostSamples.device_support()`, and unused `facts` from `LocalSchedulerBatch.select()`, returning `list[JsonObject]` directly (callers in `qualify()` L559 and `tests/python/test_sglang_primitives.py:484` updated).
  - `src/python/prologue/host/acquisition/rules.py:152-154`: removed dead `"template_recording"` input lookup from `LocalAcquisition.products()`.
- **Purged Symbol Hygiene**: 0 remaining production/design-doc references to any purged pre-S02/S03 symbol (`calibration_cuts`, `calibration_products`, `LocalHostWork`, `PairedHostService`, `LocalDeviceWork`, `LocalSchedulerWork`, `structure_session`, `fa3_api_envelope`, `scheduler_batch_rule`, `structural_rank`, `worker_services`, `observed_asset`, `batch_rule`, `include_device`).

### Layer 3 — Code Leanness & Engineering Cleanliness
- **0** sibling-distrust runtime checks (`isinstance` chains, internal type re-validation, field whitelists) and **0** contrived negative tests across the full diff.
- All Round 1 Layer 3 suggestions (**S-1**, **S-3**, **S-4**) landed cleanly: exact case-sensitive SQLite `WHERE s.value GLOB ?` + `itertools.pairwise` (`primitive_probes.py:164, 232-234`), lazy `timed.read("host")` (`host_samples.py:47`), hoisted `decode()` + removal of dead `idle`/`episode` branches (`local_runners.py:479-504, 583-599, 624-634`), and trimmed `single_job()` + removal of `assert configuration is not None` (`local_recipes.py:447-462`).
- Remaining boundary guards sit strictly at genuine external boundaries (C-ABI/POSIX edges in `native_calls.cpp`, CANN SQLite profiler invariants in `primitive_probes.py`, SGLang KV/slot pools & init watchdog in `local_runners.py`, CLI fixed-release check in `cli.py`).

### Layer 4 — Modern C++23 / Python 3.11 Design, Visual Breathing Room & `tests/` Hygiene
- **C++23**: Idiomatic RAII (`PreserveErrno`, `UniqueFd`, `std::scoped_lock`), `std::jthread`, `std::barrier`, `constinit`, designated initializers; 0 Prologue warnings under `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` (Release & ASan/UBSan); `clang-format --dry-run --Werror` clean on all 5 modified C++ files; `.clang-format` untouched.
- **Python 3.11**: Stdlib-first (`sqlite3` read-only URI, `bisect`, `itertools.pairwise`, `faulthandler`, `@dataclass(frozen=True, slots=True)`), `match`/`case`, `X | Y` unions; `ruff check --target-version py311` and `ruff format --check` pass with 0 issues.
- **Visual breathing room**: Clean blank-line paragraph separation across modified functions, including `LocalSchedulerBatch.qualify()` (`local_recipes.py:500-595`) and `SchedulerRunner._record_batches()` (`local_runners.py:746-813`).
- **`tests/` hygiene**: **0** test files under `src/`; all maintained tests live under root `tests/` (`tests/engine/`, `tests/probes/`, `tests/python/`), domain-named, including multi-cut replay coverage (**S-2**) in `tests/probes/native_calls_test.cpp:63-66, 103-111` and bootstrap contract tests in `tests/python/test_host_orchestration.py:772-849`.

---

## 3. Must Fix

None (`0` blocking issues).

---

## 4. Suggestions (Non-Blocking)

1. **Optional future-touch micro-cleanup (`local_runners.py:532, 540, 542` & `evidence.py:249-252`)**:
   - In `SchedulerBatch.observe()`, all active callers (`_record_batches` and `_record_window`) now pass a non-`None` `batch_input`; when next touching this file, `batch_input: JsonObject` can be made required (dropping the `"idle"` fallback and `if batch_input is not None:` nesting).
   - `BatchReadback` (`evidence.py:249-252`) now holds a single `@staticmethod` (`geometry`) after removing `observed_asset()` and can be flattened into a module-level function if touched later. Neither warrants extra churn in Phase 10.

---

## 5. Verification & Draft A/B Arbitration Summary

### 5.1 Independent Verification Matrix

All container checks used strictly read-only CPU-isolated runs (`--runtime runc --network none`, `-v /home/prologue:/repo:ro`) with zero mutation to workspace or `data/`:

| Gate | Verified By | Result | Details |
| :--- | :---: | :---: | :--- |
| **Probe CTest — Release** (`tests/probes`, Ascend HAL headers) | Draft A & B | **PASS** | **2/2** (`runtime_timing_test`, `native_calls_test` incl. alias dedup & multi-cut replay), 0 Prologue warnings under strict flags |
| **Probe CTest — ASan/UBSan** (`tests/probes`) | Draft B | **PASS** | **2/2** passed, 0 warnings / 0 sanitizer errors |
| **`clang-format --dry-run --Werror`** (5 modified C++ files) | Draft A & B | **PASS** | `native.cpp`, `session.cpp`, `native_calls.cpp`, `serving_test.cpp`, `native_calls_test.cpp` clean |
| **Engine C++23 Release + ASan/UBSan + CTest** (`prologue-modeling`) | Draft A & B | **PASS** | **5/5** passed in both Release & ASan/UBSan, 0 warnings |
| **`ruff check --target-version py311` & `ruff format --check`** | Arbitrator, A, B | **PASS** | 0 lint issues; 34 files already formatted |
| **Python 3.12 `unittest` + `PROLOGUE_BINARY`** (`prologue-modeling`) | Draft A & B | **PASS** | **56** discovered (`49 ok`, `7 skipped` needing worker `torch`/`zmq`, `0 failed`; all 5 engine roundtrip tests passed) |
| **Python 3.11 `unittest`** (`prologue-sglang`, w/ `torch` + `zmq`) | Draft A & B | **PASS** | **56** discovered (`51 ok`, `5 skipped` needing `PROLOGUE_BINARY`, `0 failed`; union covers **56/56** tests) |
| **Container `.py`, catalog & `.so` parity** (`sglang` `1d174a649345`, `control` `542a75fc6533`) | Draft A & B | **PASS** | 0 diffs across 65 (`sglang`) & 36 (`control`) `.py` files, `performance_catalog.json` exact match, rebuilt `libprologue_ascend_observer.so` (`stat@GLIBC_2.33`) |
| **`tests/` hygiene & purged-symbol cross-repo grep** | Arbitrator, A, B | **PASS** | **0** test files in `src/`; **0** live references to purged pre-S02/S03 symbols in `src/` & `docs/design/` |

### 5.2 Round 1 Blocker & Suggestion Closure Verification

| R1 ID | Severity | Live-Source Verification | Status |
| :--- | :---: | :--- | :---: |
| **MF-1** | Must Fix | `src/probes/ascend/native_calls.cpp:24, 70-89, 450-469` (`(st_dev, st_ino)` dedup + `PreserveErrno`); `tests/probes` CTest **2/2 PASS**; `.so` rebuilt in both images | **CLOSED** |
| **MF-2** | Must Fix | `src/python/prologue/host/cli.py:204-207, 239` (upfront fixed-release rejection + atomic `store.publish(increment)`); covered by `test_host_orchestration.py:772-849` | **CLOSED** |
| **MF-3** | Must Fix | Purged dead pre-S02 code in `evidence.py`, `contracts.py`, `local_recipes.py:597-620`, `rules.py:152-154`, updated `test_sglang_primitives.py:484`; active `device_support` & `"collective"` paths preserved | **CLOSED** |
| **MF-4** | Must Fix | `docs/design/development.md:27, 32` (`5 域 13 命令`, `bootstrap`) & `docs/design/user_contract.md:15` (`library bootstrap` row) synced with `host/cli.py` | **CLOSED** |
| **S-1** | Suggestion | `primitive_probes.py:164, 232-234` (`itertools.pairwise` + SQLite `GLOB`) | **CLOSED** |
| **S-2** | Suggestion | `tests/probes/native_calls_test.cpp:63-66, 103-111` (distinct `second-cut` replay + alias idempotency) | **CLOSED** |
| **S-3** | Suggestion | `host_samples.py:47` (lazy `timed.read("host")` only when `peers is None`) | **CLOSED** |
| **S-4** | Suggestion | `local_runners.py:479-504, 583-599, 624-634, 746-813` & `local_recipes.py:447-462, 500-595` (hoisted `decode`, dead branches removed, trimmed `single_job`/`cut`, paragraph spacing) | **CLOSED** |

### 5.3 Draft A / Draft B Arbitration Disposition

| Item | Draft A | Draft B | Arbitrator Disposition |
| :--- | :---: | :---: | :--- |
| Overall Verdict & Blocker Count | `PASS` (0) | `PASS` (0) | **Unanimous consensus — `PASS` (`0` Must Fix).** |
| Closure of `MF-1`..`MF-4` & `S-1`..`S-4` | All 8 CLOSED | All 8 CLOSED | **Verified live** against source, tests, docs, and lint. |
| Optional cleanup: `SchedulerBatch.observe()` non-`None` `batch_input` (`local_runners.py:532-542`) & single-method `BatchReadback` (`evidence.py:249-252`) | — | Non-blocking Suggestion #1 | **Confirmed accurate in live source; kept as single non-blocking future-touch Suggestion (#1).** |
