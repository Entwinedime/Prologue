# Phase 10 Authoritative Independent Review — Round 1 (`review-r1.md`)

- **Arbitrator**: `p10-rev-merge-r1` (Independent Review Arbitrator, Round 1)
- **Branch / Baseline**: `physics-modeling-and-modernization` vs `HEAD = 699d9d3089c8c433ef71c826b69f564a4f08d034`
- **Scope Audited**: Uncommitted Phase 10 (S01 / S02 / S03 / WP-5) changes across `src/`, `tests/`, and `docs/design/` (28 modified files + untracked `tests/python/test_acquisition_workflow.py`)
- **Synthesized From**: Independent Draft Reviews A (`p10-rev-a-r1`) & B (`p10-rev-b-r1`), with every consensus and divergence finding re-verified directly against live source code and container CTest/lint gates

---

## 1. Overall Verdict

**`REDO`** (4 `Must Fix` blockers)

The core S01/S02/S03/WP-5 architectural and physics work is strong and physically honest: the four-stage orthogonal acquisition pipeline (`LocalWorkerBinding` with config-driven `bootstrap_episodes`, batched paired `LocalSchedulerBatch` + `SchedulerRunner._record_batches`, same-origin `TemplatePublication` fragments, `NativeRendezvous` + 90 s init-hang watchdog), pure-kernel FA3 `SplitFuse::FAInfer` hardware profiling (purging `fa3_api_envelope` and the constant `paged_attention.timing_basis` partition key), the C++23 `NativeController`/`ServingSession` async-tail shutdown fix, and the S01 timing/scope/page-accounting fixes are all clean and well-structured.

However, four concrete, verified blockers must be resolved before Phase 10 sign-off:
1. **MF-1 (Layer 1 — Existing CTest Regression)**: `src/probes/ascend/native_calls.cpp` fails `tests/probes/native_calls_test` because `read_runtime_directory()` deduplicates by raw path string instead of physical directory identity `(st_dev, st_ino)`, duplicating `halSqCqAllocate` lifecycle records on path aliases (`dir` → `dir/.`).
2. **MF-2 (Layer 1 — Honest Publication Contract)**: `bootstrap_library()` in `src/python/prologue/host/cli.py` passes `expected=release` to `LibraryStore.publish()` without checking CAS rejection (silently discarding captured evidence while reporting success under concurrent store updates) and fails to reject immutable fixed releases before launching NPU capture.
3. **MF-3 (Layer 2 — Dead Pre-S02 Residue)**: ~65 lines of unreachable single-cut / deleted-rule code remain in `evidence.py`, `local_recipes.py` (`LocalSchedulerBatch.select`), `contracts.py` (`scheduler_batch_rule`), and `rules.py` (`template_recording`).
4. **MF-4 (Layer 1/2 — Stale Public Contract Docs)**: `docs/design/development.md` (still `5 域 12 命令`) and `docs/design/user_contract.md` omit the new public `library bootstrap` CLI command exposed in `host/cli.py`.

All four are pure CPU/probe-side fixes (rebuilding the Ascend probe `.so` in the worker/control images for MF-1) and do not invalidate the empirical 910B3 S02/S03 artifacts.

---

## 2. Four-Layer Quality Audit Summary

### Layer 1 — Top-Level Architecture & Physical / Business Mainline Correctness
- **Verified sound**:
  - **WP-5 C++23 Serving Async-Tail Shutdown** (`src/engine/core/serving/controller/native.cpp:146-153`, `src/engine/core/serving/session.cpp:100`, `tests/engine/serving_test.cpp:327-380`): Root-cause 5-line fix at the exact state-machine owners. Restoring `peer_waiting_ = true` when `try_shutdown()` defers and re-arming `plan = true` on `timeline_.done()` closes async device tails cleanly with zero extra wire turns.
  - **S03 Pure FA3 Device Kernel Timing** (`src/shared/performance_catalog.json:286`, `src/python/prologue/integrations/frameworks/sglang/observation/{primitives.py,primitive_probes.py}`, `docs/design/performance.md:32`): Cleanly separates pure `_ZN9SplitFuse7FAInfer*` hardware kernel execution under 512 MiB cold-L2 eviction via NPU-only `torch_npu.profiler` DB + MSTX range markers (`device_kernel_profiler`), eliminating CPU/device double-counting without fudging and keeping pure extraction (`extract_fa3_kernel_durations`) cleanly decoupled from SQLite/NPU I/O.
  - **S02 Four-Stage Orthogonal Acquisition** (`local_recipes.py`, `local_runners.py`, `replenishment.py`, `templates.py`, `increment.py`, `common/capture.py`, `communications.py`, `profiling.py`, `pytorch/capture.py`): Atomic worker-binding + regular-episode bootstrap, per-`(config, deployment)` batching with `drain_and_flush` KV/slot invariants, multi-rank `peers` host pairing, primitive filtering in `CostSamples.local_samples`, and `NativeRendezvous` + 90 s hang watchdog (`SIGUSR1` `faulthandler` + `/proc` + socket snapshot) form a cohesive single-owner pipeline.
  - **S01 Single-Owner Producer Fixes** (`common/timing.py:148-165`, `shared/resources.py:161-164`, `observation/model.py`, `observation/timing.py`): Zero-switch active windows, live-dict `released_pages` accounting, and leaf/embedding-local host scope alignment are fixed at their single owners.
- **Blockers**: `native_calls.cpp` fails `tests/probes/native_calls_test` (**MF-1**); `cli.py:bootstrap_library` silently drops concurrent publications and rejects fixed releases only after capture (**MF-2**); static CLI contract docs omit `library bootstrap` (**MF-4**).

### Layer 2 — Functional Redundancy & High-Bar Necessity (Zero Backward Compatibility)
- **Cleanly purged (0 occurrences across `src/`, `tests/`, `docs/design/`)**: `calibration_cuts`, `calibration_products`, `WorkerProbes.calibration`, `entry.py`'s `calibration` branch, `LocalHostWork`, `PairedHostService`, `LocalDeviceWork`, `LocalSchedulerWork`, `--structure-session` / `structure_session`, `fa3_api_envelope`, and `paged_attention`'s constant `timing_basis` partition key. `local_recipes.py` shrank cleanly across the rewrite.
- **Confirmed still active (must keep)**: `CostSamples.device_support()` (`local_recipes.py:242`, used by `LocalPrebuiltHost`), `CostSamples.product`/`extract` `"collective"` branch + `LocalSchedulerBatch.single_job` + `SchedulerRunner._record_window`/`_write_record` (used by `LocalPeerWork`).
- **Blocker**: ~65 lines of unreachable pre-S02 single-cut and deleted-rule code remain in `evidence.py`, `local_recipes.py`, `contracts.py`, and `rules.py` (**MF-3**).

### Layer 3 — Code Leanness & Engineering Cleanliness (Defensive Noise Audit)
- **Sibling-distrust runtime checks** (`isinstance` / redundant internal re-validation / field whitelists): **0** across all modified C++ and Python files.
- **Fake-counterexample / impossible-input negative tests**: **0**.
- **Boundary checks verified appropriate**:
  - `native_calls.cpp`: `PreserveErrno`, `try/catch (...)` at `extern "C"`, and buffer bounds sit strictly at C-ABI/POSIX edges.
  - `primitive_probes.py:150-205` (`extract_fa3_kernel_durations`): 6 `RuntimeError` guards validate the external CANN/SQLite hardware profiler boundary (repeat count, non-overlap, no straddling, non-empty `SplitFuse::FAInfer` kernel).
  - `local_runners.py:320, 360, 369, 777, 970`: verify real SGLang KV/slot pool invariants and distributed init watchdog timeouts at the framework/OS boundary.
- **Minor non-blocking polish**: 1 type-narrowing `assert` (`local_recipes.py:476`), redundant `timed.read("host")` when `peers` is passed (`host_samples.py:43`), and minor single-caller checks / 2-line dead branches in `local_recipes.py` & `local_runners.py` (captured in Suggestions **S-3**, **S-4**).

### Layer 4 — Modern C++23 / Python 3.11 Design, Visual Breathing Room & `tests/` Hygiene
- **C++23 (GCC 13.3 / libstdc++)**: Clean idioms (`std::scoped_lock`, `std::holds_alternative`, `std::get_if`, `std::jthread`, `constinit`, designated initializers); 0 project warnings under `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`; `clang-format --dry-run --Werror` passes on all 4 modified C++ files.
- **Python 3.11**: Stdlib-first (`sqlite3`, `bisect`, `faulthandler`, `@dataclass(frozen=True, slots=True)`), `match`/`case`, `X | Y` unions, explicit UTF-8 `Path` I/O, clean pure-core / thin-shell seams. `ruff check --target-version py311` and `ruff format --check` pass with 0 issues.
- **Visual breathing room**: Good paragraph separation in `bootstrap_episodes`, `LocalWorkerBinding.qualify`, `extract_fa3_kernel_durations`, `SchedulerBatch.drain_and_flush`, `_collect_init_hang_diagnostics`, and `test_acquisition_workflow.py`; minor density in `LocalSchedulerBatch.qualify` and `SchedulerRunner._record_batches` noted in **S-4**.
- **`tests/` hygiene**: **0** test files under `src/`; all new/updated tests reside under root `tests/` (`tests/engine/serving_test.cpp`, `tests/python/test_acquisition_workflow.py`, `tests/python/test_host_orchestration.py`, `tests/python/test_sglang_primitives.py`), domain-named with no temporary phase scripts.

---

## 3. Must Fix

### MF-1 [Layer 1 — Existing CTest Regression]: `native_calls.cpp` duplicates `halSqCqAllocate` records on equivalent directory paths (`tests/probes/native_calls_test` fails)
- **Location**: `src/probes/ascend/native_calls.cpp:69-79, 94-100, 198-216, 440-454`
- **Impact**: Running `tests/probes` CTest in `prologue-sglang:ubuntu22.04` fails `native_calls_test` with `posted work must resolve to the recorded allocation`. Because `read_runtime_directory()` compares raw path strings (`entry == value`), changing `PROLOGUE_NATIVE_RUNTIME_DIR` from `directory` to `directory / "."` (or any trailing-slash / symlink alias of the same physical directory, as exercised by `tests/probes/native_calls_test.cpp:60-63`) interns a second `const char *` pointer. `prologue_set_runtime_enabled(1)` then sees `next != previous`, inserts the alias pointer into `state.replayed`, and replays cached `halSqCqAllocate` records a second time into the exact same `<pid>.jsonl` file. `append_record()` (`current != directory` at line 211) has the same alias bug.
- **Minimal Fix**:
  1. Include `<sys/stat.h>` and preserve `errno` around `::stat()` inside `read_runtime_directory()` (`const PreserveErrno preserve;` — also ensures `prologue_set_runtime_enabled()` never clobbers caller `errno`).
  2. Store `{ bool has_id; dev_t dev; ino_t ino; std::string path; }` entries in `std::list` inside `read_runtime_directory()`. Call `::stat(value, &st)` and match an existing entry when `(has_id && entry.has_id && entry.dev == st.st_dev && entry.ino == st.st_ino) || entry.path == value`, returning `entry.path.c_str()`.
  3. Re-run `tests/probes` CTest (`-DPROLOGUE_ASCEND_INCLUDE_DIR=...`) until both `runtime_timing_test` and `native_calls_test` pass, and rebuild the probe shared library in `prologue-sglang` / `prologue-control` images.

### MF-2 [Layer 1 — Honest Publication Contract]: `library bootstrap` silently drops concurrent publications and fails late on immutable fixed releases
- **Location**: `src/python/prologue/host/cli.py:204-239` (`bootstrap_library`)
- **Impact**:
  1. Line 237 calls `release = store.publish(increment, expected=release)` and then unconditionally executes `bootstrapped.append(config_id)` and exits `0`. Per `LibraryStore.publish()` (`src/python/prologue/host/libraries/store.py:42-44`), when `before.identity != expected.identity` (any concurrent publication during the multi-minute NPU capture), `publish()` silently returns `before` **without applying `increment`**, discarding the captured evidence while reporting success.
  2. Unlike `Replenishment.__init__` (`src/python/prologue/host/acquisition/replenishment.py:43-44`), `bootstrap_library()` does not check `(store.root / "release.json").exists()` before calling `acquisition.run()`, so passing an immutable fixed release wastes a full NPU capture before `store.publish()` raises `ValueError`.
- **Minimal Fix**:
  1. Right after `store = LibraryStore(args.libraries)` (`cli.py:204`), reject immutable releases upfront:
     ```python
     if (store.root / "release.json").exists():
         raise ValueError("a fixed release is immutable; bootstrap requires a library store")
     ```
  2. Change line 237 to `release = store.publish(increment)` (matching `publish_library` at `cli.py:270`) so `.library.lock` atomically merges the bootstrap increment onto the latest store release.

### MF-3 [Layer 2 — Dead Pre-S02 Residue]: Unreachable single-cut and deleted-rule paths remain in `evidence.py`, `local_recipes.py`, `contracts.py`, and `rules.py`
- **Locations**:
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py:13, 22, 27, 78-93, 110-134, 286-288`
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py:33, 261`
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py:25, 338, 566-569, 607-639`
  - `src/python/prologue/host/acquisition/rules.py:152-154`
- **Impact**:
  1. In `evidence.py`, `CostSamples.structural_rank()` requires `job["batch"]` together with `"probes"` in manifest or `rule == "sglang.ascend.scheduler_batch"`. After S02 migrated `LocalWorkerBinding` and `LocalSchedulerBatch` to `job["batches"]` and deleted `LocalDeviceWork` / `LocalHostWork` / `PairedHostService`, **no rule in the codebase can produce such a recording** (`LocalPrebuilt*`, `LocalWorkerBinding`, and `LocalSchedulerBatch` all emit `job["batches"]`; `LocalPeerWork` uses `rule == "sglang.ascend.peer_service"` without `"probes"`). This leaves `batch_rule`, `structural_rank()`, the `device`/`transfer` branch in `product()`, the non-collective branch in `extract()`, `batch()` (plus its sole `SessionCapture` import), `worker_services()`, and `BatchReadback.observed_asset()` 100% unreachable (~50 lines).
  2. In `local_recipes.py:607-639`, `LocalSchedulerBatch.select()` retains `include_device: bool = True`, `worker.catalog()`, `LocalRule.asset()`, and `CostSamples.device_support()`, even though its sole production caller (`qualify()`, L566) unconditionally passes `include_device=False` and discards the first return value (`_, tpl_answers = ...`), and its sole test caller (`tests/python/test_sglang_primitives.py:484`) passes `facts = {"spans": [{"kind": "host"}]}`.
  3. In `rules.py:152`, `sources = [recording.inputs["template_recording"]] if "template_recording" in recording.inputs else []` is dead residue from deleted `LocalHostWork` (zero producers write `"template_recording"` into `recording.inputs`).
- **Minimal Fix**:
  1. In `evidence.py`, delete `batch_rule`, `structural_rank()`, `batch()`, `worker_services()`, `BatchReadback.observed_asset()`, and unused `SessionCapture` / `scheduler_batch_rule` imports; narrow `product()` and `extract()` to the active `"collective"` peer-recording path (keep `CostSamples.device_support()`, still used by `LocalPrebuiltHost` at `local_recipes.py:242`).
  2. Inline `name = "sglang.ascend.scheduler_batch"` on `LocalSchedulerBatch` (`local_recipes.py:338`) and remove `scheduler_batch_rule` from `contracts.py:33, 261`.
  3. In `local_recipes.py:607-639`, remove `include_device`, `worker.catalog()`, `LocalRule.asset()`, and `CostSamples.device_support()` from `LocalSchedulerBatch.select()`, returning `list[JsonObject]` answers directly (updating `qualify()` at L566 and `tests/python/test_sglang_primitives.py:484-486`).
  4. In `rules.py:152-154`, simplify to `product.update(acquisition_rule=rule.name, native_recordings=[recording.attempt_id])`.

### MF-4 [Layer 1/2 — Stale Public Contract Docs]: Static design docs omit the new public `library bootstrap` CLI command
- **Locations**:
  - `docs/design/development.md:27, 32`
  - `docs/design/user_contract.md:13-15`
- **Impact**: `src/python/prologue/host/cli.py:150-160` and `tests/python/test_host_orchestration.py:681` expose `library bootstrap` as a public CLI command (13 commands across 5 domains), while `docs/design/development.md` still states `5 域 12 命令` (`library: inspect、acquire、publish`) and `docs/design/user_contract.md` omits `library bootstrap` from the public command table.
- **Minimal Fix**: Update `docs/design/development.md:27, 32` to `5 域 13 命令` and list `bootstrap` under `library`, and add a `library bootstrap` row to the public command table in `docs/design/user_contract.md`.

---

## 4. Suggestions (Non-Blocking)

1. **S-1 — Exact SQL prefix match & `itertools.pairwise` in `primitive_probes.py:164, 232`**:
   - Line 232: `FA3_KERNEL_PREFIX = "_ZN9SplitFuse7FAInfer"` begins with `_`, which SQLite `LIKE` treats as a single-character wildcard (currently benign because `extract_fa3_kernel_durations` L170 re-checks `startswith`). Use `WHERE s.value GLOB ?` with `(f"{FA3_KERNEL_PREFIX}*",)` for exact, case-sensitive prefix matching.
   - Line 164: replace `zip(stream_windows, stream_windows[1:], strict=False)` with `itertools.pairwise(stream_windows)`.
2. **S-2 — Multi-cut replay test coverage in `tests/probes/native_calls_test.cpp`**:
   - Alongside MF-1, add a test step switching `PROLOGUE_NATIVE_RUNTIME_DIR` to a second distinct cut directory and calling `prologue_set_runtime_enabled(1)` to assert that the cached `halSqCqAllocate` record replays once into the new directory without duplicating in the original one.
3. **S-3 — Avoid redundant `host.json` read in `src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py:43-48`**:
   - Replace `probe = timed.read("host")` + `records = peers if peers is not None else {rank: probe}` with `records = peers if peers is not None else {rank: timed.read("host")}` so multi-rank qualification does not parse `host.json` twice per rank.
4. **S-4 — Minor polish & tiny unreachable branches in `local_runners.py` and `local_recipes.py`**:
   - `local_runners.py:589-598`: hoist inner `decode()` out of the `for row` loop in `_format_tcp_sockets()`.
   - `local_runners.py:494-495` & `632-633`: remove the two unreachable 2-line pre-S02 branches (`if phase == "idle":` in `SchedulerBatch.observe_host()` and `if self.batch["cut"] == "episode":` in `SchedulerRunner._hook_mode()`).
   - `local_recipes.py:447-459` & `476`: `LocalSchedulerBatch.single_job()` is called only by `LocalPeerWork.cut(queries[:1], ...)` (always 1 pre-matched query), so the `keys[1:]` and `supports()` re-checks can be trimmed; replace `assert configuration is not None` (L476) by initializing `configuration` directly.
   - Add 1–2 blank lines between logical phases inside `LocalSchedulerBatch.qualify()` (`local_recipes.py:537-595`) and `SchedulerRunner._record_batches()` (`local_runners.py:770-813`) for visual breathing room.

---

## 5. Verification & Draft A/B Arbitration Disposition

### 5.1 Independent Verification Matrix

All container commands used read-only mounts (`--runtime runc --network none`, `-v /home/prologue:/repo:ro`) with zero workspace or `data/` mutation:

| Gate | Verified By | Result | Details |
| :--- | :---: | :---: | :--- |
| **Probe CTest (`tests/probes` with Ascend HAL headers)** | Arbitrator & Draft B | **FAIL** | `runtime_timing_test` passed (`0.16 s`); **`native_calls_test` FAILED** (`posted work must resolve to the recorded allocation`) → **MF-1** |
| **`ruff check --target-version py311`** (`src/python`, `tests/python`) | Arbitrator, A, B | **PASS** | 0 lint issues |
| **`ruff format --check`** (`src/python/prologue/host`, `tests/python`) | Arbitrator, A, B | **PASS** | 34 files already formatted |
| **Source tree test hygiene (`find src/ -iname '*test*'`)** | Arbitrator, A, B | **PASS** | 0 test files in `src/` |
| **Deleted S02/S03 symbol & dead-caller cross-repo grep** | Arbitrator, A, B | **PASS** | 0 occurrences of purged symbols; confirmed dead residue (**MF-3**) and active `LocalPrebuiltHost` / `LocalPeerWork` callers |
| **`clang-format --dry-run --Werror`** (4 modified C++ files) | Draft A & B | **PASS** | `native.cpp`, `session.cpp`, `native_calls.cpp`, `serving_test.cpp` clean |
| **C++23 Release + ASan/UBSan + CTest** (`prologue-modeling:ubuntu24.04`) | Draft A & B | **PASS** | 0 warnings, **5/5** CTest passed (including `shutdown_after_async_device_tail`) |
| **Ascend probe strict compile** (`-Wall -Wextra -Wpedantic -Wconversion -Wshadow`) | Draft A & B | **PASS** | 0 warnings in Prologue source |
| **Python 3.12 (`prologue-modeling`) & Python 3.11 (`prologue-sglang`) `unittest`** | Draft A & B | **PASS** | **55/55** tests (0 failed in both runtimes) |
| **Container installed `.py` parity** (`prologue-sglang`, `prologue-control`) | Draft A | **PASS** | 0 diffs vs workspace (note: images must be rebuilt after MF-1/MF-3 fixes) |

### 5.2 Draft A / Draft B Arbitration Disposition Table

| Finding | Draft A | Draft B | Live-Code Verification & Arbitration Disposition | Final ID |
| :--- | :---: | :---: | :--- | :---: |
| `native_calls.cpp` directory alias duplicates `halSqCqAllocate`; `native_calls_test` fails | Missed (compile-only) | **MF-1** | **Confirmed live** via `tests/probes` CTest failure. Real C++ regression caused by raw-string path interning. **Kept as Must Fix.** | **MF-1** |
| `cli.py:237` `bootstrap_library` silent dropped publish on `expected=release` | **MF-1 (pt 1)** | **MF-3** | **Confirmed live** in `cli.py:237` & `store.py:42-44`. Consensus real contract bug. **Kept as Must Fix.** | **MF-2** |
| `cli.py:204` `bootstrap_library` late immutable fixed-release rejection | **MF-1 (pt 2)** | Missed | **Confirmed live** vs `replenishment.py:43-44`. Real CLI-boundary fail-fast preventing wasted NPU capture (2-line fix). **Kept as Must Fix (merged into MF-2).** | **MF-2** |
| Dead pre-S02 single-cut/rule code in `evidence.py`, `local_recipes.py:select`, `contracts.py`, `rules.py:152` | **MF-2** | **MF-2** | **Confirmed live** by full-repo caller trace (~65 unreachable lines; verified `CostSamples.device_support` stays for `LocalPrebuiltHost`, and `test_sglang_primitives.py:484` updates with `select()`). **Kept as Must Fix.** | **MF-3** |
| Stale CLI docs omitting `library bootstrap` (`development.md:27,32`, `user_contract.md:13-15`) | Suggestion #1 (`user_contract.md` only) | **MF-4** | **Confirmed live**: `development.md:27` factually contradicts `cli.py` (`5 域 12 命令` vs 13 commands, tested at `test_host_orchestration.py:681`). Per §4.2, stale S02/S03 public contract docs are **Kept as Must Fix.** | **MF-4** |
| SQLite `LIKE` leading `_` wildcard & `pairwise` (`primitive_probes.py:164, 232`) | Suggestion #3 | Suggestion #1 | **Confirmed live** (benign due to Python `startswith` filter). **Kept as Suggestion.** | **S-1** |
| Add multi-cut distinct-directory replay test (`tests/probes/native_calls_test.cpp`) | — | Suggestion #2 | **Confirmed useful** coverage alongside MF-1. **Kept as Suggestion.** | **S-2** |
| Redundant `timed.read("host")` when `peers` supplied (`host_samples.py:43`) | Suggestion #2 | — | **Confirmed live** redundant disk/JSON read. **Kept as Suggestion.** | **S-3** |
| Minor polish (`_format_tcp_sockets` `decode`, `single_job` checks, `assert` at `local_recipes.py:476`, 2-line dead `idle`/`episode` branches in `local_runners.py`, paragraph spacing) | Suggestion #4 (partial) | Suggestion #3 (partial) | **Confirmed live** minor Layer 3/4 polish. **Kept as Suggestion.** | **S-4** |
| Share projected graph between `original.measure()` and `self.select()` (`local_recipes.py:547/566`) | Suggestion #4 (pt 2) | — | **Dismissed**: `original.measure()` runs `project --evidence` on `observed_facts(evidence=True)`, whereas `select()` runs plain `project` on published `facts.json` (matching `TemplatePublication.compile`); not identical inputs. | Dismissed |
| `SchedulerRunner.init_timeout_seconds = 90.0` covering weight load for future larger models | — | Suggestion #3 (pt 4) | **Dismissed (deferred)**: speculative future-phase scaling concern; current 8B models initialize well within 90 s. | Dismissed |
