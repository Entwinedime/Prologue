# Stage 3 Round 1 Independent Blind Code & Architecture Review (`r-neon-s3r1`)

**Reviewer**: `r-neon-s3r1` (C++23 Systems, Concurrency, Memory/Lease Safety & Algebraic Kernel Reviewer)  
**Target**: `/home/prologue` (`refactor/clean-architecture`, baseline `2ff6b63` + Stage 3 Waves 1–4 working tree)  
**Contracts**: `stages/stage-03/spec.md` (`C1`–`C7`), `global-blueprint.md` (§1–§2, Ch.5, §7.5), `docs/review-contract.md` (`D1`–`D9`, §3.3, §4), `modern-code-paradigm/SKILL.md` (`v2.0` Laws 1–9)

---

## 1. Overall Grade & Gate Verdict

| Metric | Value |
| :--- | :--- |
| **Overall Grade** | **B** *(A-grade algebraic/data-structure kernels & independent PBT oracles, capped at B by 4 localized protocol/lifecycle/gap-scan defects)* |
| **Gate Verdict** | **NO-GO — Changes Required** *(fix 4 `Must Fix` items before Stage 3 acceptance)* |
| **Must Fix** | **4** (`R1-NEON-01` – `R1-NEON-04`) |
| **Should Improve** | **6** (`R1-NEON-05` – `R1-NEON-10`) |
| **Nit** | **3** (`R1-NEON-11` – `R1-NEON-13`) |

### Findings Summary

| ID | Severity | Dimension | Title | Primary Anchor(s) |
| :--- | :---: | :---: | :--- | :--- |
| `R1-NEON-01` | **Must Fix** | D5 / C3 | Escaped `hello.nonce` (`<= 64` UTF-8 bytes) overflows `max_frame = 256` and prematurely latches `client.hello = true` *(empirically verified)* | `tools/job_protocol.cpp:130-137`, `tools/serving.cpp:495-502` |
| `R1-NEON-02` | **Must Fix** | D5 / C3–C4 | Post-simulation cancellation error discards real `PollMargins` & `partial_outputs`, skips Broker retirement, and hardcodes `cleanup_confirmed: true` | `tools/serving.cpp:166-169, 232-236, 289-339, 373-378` |
| `R1-NEON-03` | **Must Fix** | D5 / C2, C4 | Coupled Worker lifecycle bug: `StructuralGap` calls `reset()` with live calls, `Broker._finish()` omits `world.awaiting` check, and `workers.py` SIGKILLs without waiting after SIGTERM | `tools/serving.cpp:309-315`, `control/broker.py:154-168, 234-246`, `control/workers.py:287-300` |
| `R1-NEON-04` | **Must Fix** | D2, D5, D9 / C6 | Production `scan_gaps` path omits deduplication, `truncated` reporting, and `state_summary["recipe"]`, while unit-tested `expand_action.cpp::scan_gaps()` is dead code | `serving/session.cpp:76-91`, `serving/sglang_session.cpp:46-70`, `tools/serving.cpp:300-324`, `serving/expand_action.cpp:119-156` |
| `R1-NEON-05` | **Should Improve** | D5, D6 / Law 4 | `ManagementReactor::conflict()` hardcodes RFC 6901 pointer `"/body/job_id"` across unrelated operations *(empirically verified)* | `tools/serving.cpp:42-44, 480, 496, 504-507, 519` |
| `R1-NEON-06` | **Should Improve** | D4 / Blueprint §1.1 | Bidirectional layer cycle between `core/templates/` and `core/serving/` | `templates/library.hpp:21`, `templates/selection.cpp:1`, `serving/expand_action.hpp:6`, `src/engine/CMakeLists.txt:51-67` |
| `R1-NEON-07` | **Should Improve** | D4, D5 / C4 | Production `sglang::simulate` sets `Timeline::legacy_retention = true`, deferring zero-lease slot recycling and triggering an `EventOrder{}` collision on `(actor=0, action_id=0)` | `serving/sglang_session.cpp:366`, `execution/timeline.cpp:309, 319, 578-581`, `serving/session.cpp:102, 130-140` |
| `R1-NEON-08` | **Should Improve** | D7 / C1 | Unbounded `std::getline` before `max_record_bytes` check in `ExecutionInputs::read` / `read_stream` | `serving/execution_inputs.cpp:130-132, 182-186` |
| `R1-NEON-09` | **Should Improve** | D5, D7 / C2–C3 | `FramedUdsPeer::connect` omits `EINTR`/`EAGAIN` retry; `wait_socket` UB on `timeout_ms < 0`; unchecked `connections_.at(id)` after `settle()` can erase client | `controller/control_peer.cpp:89-98, 157-169`, `tools/serving.cpp:442, 450, 470, 547, 553` |
| `R1-NEON-10` | **Should Improve** | D5 / C2, C4 | 1-call invalid `resource` turn skips `preflight()`/`peer_.fail()`; duplicate coalesced `query` actions can silently leak `pending_reads_` leases | `controller/native.cpp:468-479, 848-863, 1074-1094` |
| `R1-NEON-11` | **Nit** | D7 / C4 | `NativeController::receive_input` scans all remaining ingress rounds per poll (`O(R^2)` when `poll_margins` enabled) | `controller/native.cpp:642-657` |
| `R1-NEON-12` | **Nit** | D6 / Law 4 | `checked_duration.hpp` splits `ErrorCode::overflow` (`add`/`mul`/`div`) vs `ErrorCode::integer_overflow` (`sub`) | `contracts/checked_duration.hpp:10-29` |
| `R1-NEON-13` | **Nit** | D6, D7 / C3 | `Publication::open` infinite-loop risk if CWD is unlinked; redundant double `fsync` on `trace`/`inputs` normal completion | `tools/publication.cpp:111-116`, `tools/serving.cpp:334-354`, `tools/execution_trace.cpp:270`, `serving/execution_inputs.cpp:707` |

---

## 2. Findings

### `R1-NEON-01` — [Must Fix] Escaped `hello.nonce` (`<= 64` UTF-8 bytes) overflows `max_frame = 256` and prematurely latches `client.hello = true`

- **Anchors**:
  - `src/engine/tools/job_protocol.cpp:130-137` (`parse_management` `hello` validation)
  - `src/engine/tools/job_protocol.cpp:173-181` (`management_response` sizing fallback)
  - `src/engine/tools/serving.cpp:495-502` (`ManagementReactor::handle` `HelloRequest`)
- **Contract Violation & Empirical Failure Trace** *(empirically reproduced against `/home/prologue/build/engine-rel/prologue`)*:
  - Spec C3 guarantees `kMinNegotiatedFrameBytes = 256` suffices for every valid `hello` response (`<= 241` bytes) because `nonce` is bounded to `<= 64` bytes. However, `job_protocol.cpp:132` checks decoded UTF-8 byte length (`nonce->size() > 64`), not JSON-encoded length. Control bytes (`0x00`–`0x1F`) expand 6× to `\u00xx` and `"` / `\` expand 2× when re-serialized in `management_response()` (`job_protocol.cpp:177`). A valid 64-byte UTF-8 `nonce = "\x01" * 64` serializes to a ~543-byte `hello` reply (and even `'"' * 34 + 'a' * 30` at `id=1` serializes to 257 bytes), exceeding `max_frame = 256`.
  - Worse, `ManagementReactor::handle()` (`serving.cpp:497-501`) mutates connection handshake state **before** verifying that the reply fits `hello->max_frame`:
    ```cpp
    client.hello = true;
    client.max_frame = hello->max_frame;
    client.peer.set_limit(hello->max_frame);
    return reply(client, request, Json{...});
    ```
  - **Empirical reproduction** against `/home/prologue/build/engine-rel/prologue serve --socket /tmp/...`:
    1. Request `id=1`: `hello` with `role="host"`, `nonce="\x01"*64` (`len == 64` UTF-8 bytes), `max_frame=256` →
       `{'v': 2, 'id': 1, 'ok': False, 'error': {'code': 'frame_too_large', 'pointer': '', 'detail': 'response exceeds negotiated max_frame'}}`
    2. Request `id=2`: retry valid `hello` (`nonce="ok"`, `max_frame=256`) →
       `{'v': 2, 'id': 2, 'ok': False, 'error': {'code': 'conflict', 'detail': 'hello already negotiated', 'pointer': '/body/job_id'}}`
    3. Request `id=3`: `shutdown` (despite `hello` returning `ok: false` and never delivering `engine_sha256`!) →
       `{'v': 2, 'id': 3, 'ok': True, 'body': {'state': 'closed'}}`
  - This violates handshake atomicity (Paradigm Law 2 / D5 state-machine soundness) and Spec C3's `max_frame >= 256` guarantee.
- **Minimal Clean Fix**:
  1. In `job_protocol.cpp:130-132`, bound the **JSON-encoded** `nonce` length `<= 64` bytes (or restrict `nonce` to unescaped printable ASCII token bytes `[0x21..0x7E]` excluding `"` and `\`), guaranteeing the `hello` reply is strictly `<= 241 <= 256` bytes for all valid inputs including `id = INT64_MAX`.
  2. In `serving.cpp:495-502`, build and size-check the serialized `hello` response against `hello->max_frame` **before** committing `client.hello = true`, `client.max_frame`, and `client.peer.set_limit(...)` so a failed `hello` never latches handshake state.

---

### `R1-NEON-02` — [Must Fix] Post-simulation cancellation error discards real `PollMargins` & `partial_outputs`, skips Broker retirement, and hardcodes `cleanup_confirmed: true`

- **Anchors**:
  - `src/engine/tools/serving.cpp:166-169` (`ResidentAssets::retire`)
  - `src/engine/tools/serving.cpp:232-236` (`interrupted`)
  - `src/engine/tools/serving.cpp:289-339` (`run_simulation` post-simulation staging & `partial_outcome`)
  - `src/engine/tools/serving.cpp:373-378` (`run_job` fallback cancellation wrapper)
- **Contract Violation & Concrete Failure Trace** *(static analysis)*:
  1. **Silent loss of real `PollMargins`, `partial_outputs`, and Broker teardown on post-simulation error during cancellation**:
     - Once `sglang::simulate(...)` completes (`serving.cpp:283-287`), `snapshot` holds the real pre-revocation `PollMargins` (`poll_count`, witnesses, `terminal_pending_count`), and `trace`/`inputs` hold staged records.
     - While the worker thread executes `assets.reset()` (`line 314`), `Publication::open()` (`line 329`), `staged->append/prepare()` (`lines 331-332`), `trace->prepare()` (`line 334`), or `inputs->prepare()` (`line 335` — note that `stage3_io_barrier.c` explicitly targets blocking `fsync()` inside `prepare()`), the owner sends `cancel_job` (`ActiveJob::stop()` CASes `phase` from `running` to `cancelling`).
     - If any of lines `314, 329, 331, 332, 334, 335` returns an error (e.g., `control_reset_failed`, `allowance_exhausted`, `io`), `run_simulation` returns `std::unexpected(...)` directly, completely bypassing `partial_outcome()`.
     - `run_job()` (`lines 373-378`) then catches `!completed && phase.load() == JobPhase::cancelling`, fabricates a **brand-new empty `PollMargins{}.document()`** (overwriting real poll history with `poll_count: 0`), passes an empty `Json::array()` for `partial_outputs` (unlinking staged `trace`/`inputs` in their destructors instead of finishing them with `complete: false`), never calls `assets.retire("cancelled")` (if `worker_` is still attached), and still claims `"cleanup_confirmed": true`.
     - Similarly, if cancellation fires after `assets.broker(job.broker)` (`line 274`) connects/reuses `worker_` and before `sglang::simulate`, or during `run_simulation` lines `251-275`, `run_job` lines `373-378` never retires `assets`.
  2. **Unconditional `"cleanup_confirmed": true` ignoring teardown outcome**:
     - `ResidentAssets::retire()` (`serving.cpp:166-169`) explicitly throws away `worker_->teardown(reason)` via `static_cast<void>(worker_->teardown(reason))`.
     - `interrupted()` (`serving.cpp:233`) hardcodes `"cleanup_confirmed": true`. Even if the Broker hangs (`control_timeout`) or rejects teardown (`control_teardown_failed`), the engine falsely attests `cleanup_confirmed: true`, violating Spec C3/C4 and Review Contract D5 ("errors must never be silently swallowed or disguised as confirmed success").
- **Minimal Clean Fix**:
  1. Make `ResidentAssets::retire(std::string_view reason)` return `bool` (or `Result<void>`): `true` when `!worker_` or `worker_->teardown(reason)` succeeds, `false` (after dropping `worker_`) when teardown fails/times out; pass that result into `interrupted(..., bool cleanup_confirmed)`.
  2. Inside `run_simulation`, introduce a single post-simulation error helper (or RAII/check before returning `std::unexpected`) so that whenever `phase.load() == JobPhase::cancelling` after `sglang::simulate` returns, all errors on lines `314–335` route through `partial_outcome(cancelled().error())` preserving real `snapshot`, real `partial_outputs`, and real `assets.retire("cancelled")`. In `run_job()` lines `373-378`, also call `assets.retire("cancelled")` before synthesizing `interrupted(...)` for pre-simulation cancellation.

---

### `R1-NEON-03` — [Must Fix] Coupled Worker lifecycle defect: `StructuralGap` calls `reset()` with live pending calls, `Broker._finish()` omits `world.awaiting` check, and `NativeWorkers.serve_job` SIGKILLs without waiting after SIGTERM

- **Anchors**:
  - `src/engine/tools/serving.cpp:309-315` (`run_simulation` post-gap reset)
  - `src/python/prologue/integrations/frameworks/sglang/control/broker.py:154-168, 234-246` (`Broker._finish` and `Broker.run`)
  - `src/python/prologue/integrations/frameworks/sglang/control/workers.py:287-300` (`NativeWorkers.serve_job` cleanup)
- **Contract Violation & Concrete Failure Trace** *(static analysis across C++ & Python)*:
  This is a three-part coupled defect where two opposite bugs mask each other in tests:
  1. **C++ sends `reset` with live unreplied calls on `StructuralGap`** (`serving.cpp:309-315`): When `sglang::simulate` stops early with `ErrorCode::template_gap`, the rank worker that issued the triggering `action` is still blocked waiting for its reply (`NativeController::running_calls_` and `Broker.world.awaiting` are non-empty!). Because `gaps` is non-empty, line `309` (`if (!result && gaps.empty())`) is skipped, and line `314` calls `assets.reset()`. Worse, if the Broker properly rejects `reset` with `control_reset_failed`, line `314` returns `std::unexpected(reset.error())`, **discarding the `StructuralGap` evidence** and failing the job with `control_reset_failed`!
  2. **Python `Broker._finish()` fails to check `self.world` live calls on `reset`** (`broker.py:158-163`): Spec C2 requires: *"`reset` returns `control_reset_failed` if live pending calls remain."* Yet `broker.py:161-162` checks only `if self.bootstrap: raise ProtocolError("live pending reply")`, completely omitting `self.world.awaiting` (and `self.world.collectives.pending` / `self.world.transfers.pending`)! That omission is the only reason `StructuralGap` did not already fail with `control_reset_failed`. Additionally, `broker.py:235-244` processes `turn.replies` for `reset`/`teardown` **outside** `_finish()`'s `try/except`, so a malformed/unknown reply during `reset`/`teardown` raises an uncaught `ProtocolError` that kills the Broker without sending the required `control_reset_failed` / `control_teardown_failed` ack frame.
  3. **Python `NativeWorkers.serve_job` never gives `SIGTERM` a wait window before `SIGKILL`** (`workers.py:291-298`):
     ```python
     for process in context.processes:
         if process.is_alive():
             process.terminate()
     for process in context.processes:
         if process.is_alive():
             process.kill()
         process.join(timeout=0.5)
     ```
     There is zero `process.join(timeout=...)` between `process.terminate()` (`line 293`) and `process.kill()` (`line 296`). Any rank still blocked in an unreplied call after the initial 150 ms `stop_ranks()` grace period receives `SIGTERM` and is immediately `SIGKILL`ed microseconds later, defeating clean worker teardown.
- **Minimal Clean Fix**:
  1. In `serving.cpp:313-315`, only call `assets.reset()` when `result` succeeded (`result.has_value()`, i.e. quiescent completion); on `!result` with `!gaps.empty()` (`StructuralGap`), call `assets.retire("template_gap")` (retiring the non-quiescent Broker cleanly while preserving and returning `status: "gap"`).
  2. In `broker.py`, move `turn.replies` processing for `reset`/`teardown` inside `_finish()`'s `try/except`, and on `op == "reset"` reject with `control_reset_failed` if `self.bootstrap` OR (`self.world is not None` and `(self.world.awaiting or self.world.collectives.pending or self.world.transfers.pending)`).
  3. In `workers.py:291-297`, insert a bounded `term_grace` join loop (e.g., 0.25 s) between `process.terminate()` and `process.kill()`.

---

### `R1-NEON-04` — [Must Fix] Production `scan_gaps` path omits deduplication, `truncated` reporting, and `state_summary["recipe"]`, while unit-tested `expand_action.cpp::scan_gaps()` is unwired dead code

- **Anchors**:
  - `src/engine/core/serving/session.cpp:76-91` (`ServingSession::run` gap probing loop)
  - `src/engine/core/serving/sglang_session.cpp:43-55, 65-70` (`SessionActionGraphs::build` vs `probe`)
  - `src/engine/tools/serving.cpp:300-308, 320-324` (`gaps` assembly and `summary` metadata)
  - `src/engine/core/serving/controller/native.cpp:1137-1151` (`NativeController::frontier`)
  - `src/engine/core/serving/expand_action.cpp:119-156` (standalone `scan_gaps`)
  - `src/python/prologue/host/workflow/prediction.py:148-156` (consumer expecting `state_summary["recipe"]`)
- **Contract Violation & Concrete Failure Trace** *(static analysis)*:
  1. **No deduplication**: In a TP=2 simulation with `scan_gaps: true`, rank 0 and rank 1 emit identical coalesced `action` calls for a missing template. Rank 0's call fails `build()` and produces the triggering `StructuralGap` (`serving.cpp:301-307`); `session.cpp:78-88` then probes `control_.frontier(1024)` (containing rank 1's queued `action`) and blindly pushes rank 1's identical gap into `scan->gaps` without deduplicating against the triggering gap or against other probed frontier actions.
  2. **`truncated` never computed or reported**: `GapScan` (`expand_action.hpp:33`) declares `bool truncated = false;`, and `global-blueprint.md §5.5 L818` requires bounded frontier scans to report `scan_basis`, truncation, and remaining frontier. Yet `NativeController::frontier(1024)` (`native.cpp:1142`) silently breaks at `limit` without signaling truncation, `session.cpp:78-88` never sets `scan->truncated`, and `serving.cpp:320-324` omits `"truncated"` from `summary`.
  3. **`SessionActionGraphs::probe()` omits `state_summary["recipe"]`**: Compare `sglang_session.cpp:46-53` (`build()`) vs `sglang_session.cpp:65-70` (`probe()`). `build()` injects `gap->structural->state_summary["recipe"]` (`status`, `action`, `condition`, `parameters`, `domain`, `members`, `prebuilt_members`, `cut`), which `prediction.py:152` reads (`gap["body"]["state_summary"].get("recipe")`) to generate capture recipes. `probe()` never populates `"recipe"`, yielding incomplete gap records for every frontier-probed gap.
  4. **Unwired tested helper (Paradigm Law 7 / Review Contract D9)**: `expand_action.cpp::scan_gaps()` (`lines 119-156`) implements both qualification-key deduplication and `result.truncated = true` and is tested in `stage3_timeline.cpp`, but production `ServingSession::run` bypasses it entirely—creating a classic D9 seam where unit tests pass on an implementation production never runs.
- **Minimal Clean Fix**:
  1. Factor the `qualify_geometry` + `state_summary["recipe"]` enrichment into one helper in `SessionActionGraphs` called by both `build()` and `probe()`.
  2. Deduplicate probed gaps in `ServingSession::run` (seeding the visited qualification set with the triggering action, or routing through a unified `scan_gaps` helper), detect truncation when eligible frontier actions exceed `1024` (e.g., query `frontier(1024 + 1)`), set `scan->truncated`, and emit `"scan_truncated": scan.truncated` in `serving.cpp:320-324`. Delete or wire `expand_action.cpp::scan_gaps()` so production and tests execute the same logic.

---

### `R1-NEON-05` — [Should Improve] `ManagementReactor::conflict()` hardcodes RFC 6901 pointer `"/body/job_id"` across unrelated operations

- **Anchors**: `src/engine/tools/serving.cpp:42-44, 480, 496, 504, 506, 507, 519`
- **Issue & Empirical Verification**:
  - `serving.cpp:42-44` defines `conflict(std::string detail)` with a hardcoded pointer `"/body/job_id"`, then reuses it for:
    - Non-monotonic request `id` (`line 480`) → should point to `"/id"`
    - Duplicate `hello` (`line 496`) → should point to `"/op"`
    - Operation while `closing_` (`line 504`) → should point to `"/op"`
    - Non-owner `shutdown` with `body: {}` (`line 519`) → points to nonexistent `"/body/job_id"`!
  - Empirically confirmed against `/home/prologue/build/engine-rel/prologue`: duplicate `id=2` returned `{'error': {'code': 'conflict', 'detail': 'request id must strictly increase', 'pointer': '/body/job_id'}, ...}`; duplicate `hello` returned `pointer: '/body/job_id'`. Violates Modern Code Paradigm Law 4 (machine-readable RFC 6901 error pointers).
- **Minimal Clean Fix**: Change `conflict(std::string detail, std::string pointer)` to take an explicit RFC 6901 pointer at each call site (`"/id"`, `"/op"`, `"/body/job_id"`).

---

### `R1-NEON-06` — [Should Improve] Bidirectional layer cycle between `core/templates/` and `core/serving/`

- **Anchors**:
  - `src/engine/core/templates/library.hpp:21` (`#include "core/serving/evidence_gaps.hpp"`)
  - `src/engine/core/templates/selection.cpp:1` (`#include "core/serving/expand_action.hpp"`)
  - `src/engine/core/serving/expand_action.hpp:6` (`#include "core/templates/selection.hpp"`)
  - `src/engine/CMakeLists.txt:51-67` (`prologue_templates` compiles `core/serving/{evidence_gaps,expand_action}.cpp`)
- **Issue**:
  - `global-blueprint.md §1.1` defines a strict upward DAG (`templates -> graph -> contracts`, with `serving` strictly above `templates`). Currently `core/templates/` includes `core/serving/` headers while `core/serving/expand_action.hpp` includes `core/templates/selection.hpp`, creating a directory-level cycle and forcing `prologue_templates` to build two `core/serving/` translation units.
- **Minimal Clean Fix**: Move `evidence_gaps.{hpp,cpp}` (pure value contract depending only on `core/contracts/json.hpp`) into `core/contracts/`, and move `qualify_structural_gap` into `core/templates/` (or invert the dependency so `core/templates/selection.cpp` never includes `core/serving/`).

---

### `R1-NEON-07` — [Should Improve] Production `sglang::simulate` sets `Timeline::legacy_retention = true`, deferring zero-lease slot recycling and colliding on `EventOrder{}` at `(actor=0, action_id=0)`

- **Anchors**:
  - `src/engine/core/serving/sglang_session.cpp:366` (`Timeline timeline(..., /*legacy_retention=*/true, ...)`)
  - `src/engine/core/serving/execution/timeline.cpp:309, 319, 578-581` (`legacy_ordinals`, `legacy_completed_`, `++event.queue_refs`)
  - `src/engine/core/serving/session.cpp:102, 130-140` (`EventOrder{.actor=participant.actor, .action_id=wire_ordinal(action->task.sequence)}` and `timeline_.retain(retained)`)
- **Issue**:
  1. Because `GraphDependencies` (`values_`, `signals_`, `observations_`), `CpuMessages`, and `NativeController::notices_` still store raw `std::size_t` trace IDs instead of `LeaseId`s, `sglang_session.cpp:366` runs with `legacy_retention = true`. Every completed event increments `event.queue_refs` (`timeline.cpp:580`) and is retained in `legacy_completed_` until the next `plan == true` tick invokes `timeline_.retain()`. Thus the immediate zero-lease `EventSlot` reclamation path verified in `stage3_timeline.cpp` (`legacy_retention = false`) does not recycle slots immediately during live serving stretches with sustained device tails.
  2. Independently, `timeline.cpp:309` detects legacy callers via `const auto legacy_ordinals = legacy_retention_ && order == EventOrder{};`. Because `ServingSession::run` initializes `participant.actor = 0` (`session.cpp:33-35`) and `NativeController::next_action_ = 0`, the very first action (`actor=0, action_id=0, lane_order=0`) satisfies `order == EventOrder{}`, setting `legacy_ordinals = true` and stamping `lane_order = next_event_` for action 0 while stamping `0..k` for every subsequent action (`action_id >= 1`).
- **Minimal Clean Fix**: Replace the `order == EventOrder{}` sentinel with an explicit `std::optional<EventOrder>` (so valid `(0, 0, 0)` never aliases "unspecified"), and migrate the remaining three raw-ID holders (`GraphDependencies`, `CpuMessages`, `NativeController::notices_`) to `LeaseId` so production `sglang::simulate` runs with `legacy_retention = false` (removing `legacy_retention_` and `legacy_completed_` entirely).

---

### `R1-NEON-08` — [Should Improve] Unbounded `std::getline` before `max_record_bytes` check in `ExecutionInputs::read` / `read_stream`

- **Anchors**: `src/engine/core/serving/execution_inputs.cpp:130-132, 182-186`
- **Issue**:
  - Unlike `JsonDocument::read()` (which enforces its ceiling in 8 KiB bounded chunks), both `ExecutionInputs::read()` (`line 183`) and `read_stream()` (`line 130`) invoke unbounded `std::getline(stream, line)` *before* checking `line.size() > max_record_bytes`. A corrupt or adversarial single-line file without `\n` allocates unbounded memory in `line` before the byte budget diagnostic can fire, weakening Spec C1's bounded-I/O guarantee.
- **Minimal Clean Fix**: Replace `std::getline` with a bounded line reader helper reading chunks up to `max_record_bytes + 1` bytes and returning `Diagnostic{ErrorCode::limit, ...}` immediately once `max_record_bytes` is exceeded without a newline.

---

### `R1-NEON-09` — [Should Improve] `FramedUdsPeer::connect` omits `EINTR`/`EAGAIN` retry; `wait_socket` UB on negative `timeout_ms`; unchecked `connections_.at(id)` after `settle()`

- **Anchors**:
  - `src/engine/core/serving/controller/control_peer.cpp:89-98` (`FramedUdsPeer::connect`)
  - `src/engine/core/serving/controller/control_peer.cpp:157-169` (`wait_socket`)
  - `src/engine/tools/serving.cpp:442, 450, 470, 547, 553` (`ManagementReactor::run` / `service` / `settle`)
- **Issue**:
  1. `FramedUdsPeer::connect()` opens `SOCK_NONBLOCK` and calls `::connect()` once (`control_peer.cpp:94`) without retrying `EINTR` or waiting on `POLLOUT` + `SO_ERROR` when `errno == EAGAIN || errno == EINPROGRESS` (transient backlog pressure on nonblocking Linux `AF_UNIX`), inconsistent with Spec C2's full `EINTR` handling.
  2. `wait_socket()` (`control_peer.cpp:161`) executes `std::clamp<std::int64_t>(deadline - monotonic_ms(), 0, timeout_ms)`. If any caller ever passes `timeout_ms < 0`, `lo > hi` triggers undefined behavior (`std::clamp` precondition).
  3. In `ManagementReactor::run()` (`serving.cpp:442-451`), `settle()` runs before the client dispatch loop and can call `disconnect(job.owner)` / `disconnect(shutdown_->first)` (`lines 547, 553`), erasing entries from `connections_`. The subsequent loop immediately calls `service(clients[index], events)` → `connections_.at(id)` (`line 470`), which under `-fno-exceptions` calls `std::abort()` if that client also had `revents != 0` in the same `poll()` wakeup. *(Note: currently `job.outcome` is guaranteed non-empty and `<= limit` so `queue()` succeeds, making this latent rather than immediately reachable today, but fragile under any future change.)*
- **Minimal Clean Fix**: Retry `EINTR` (and poll `POLLOUT` + `SO_ERROR` on `EAGAIN`/`EINPROGRESS`) in `FramedUdsPeer::connect()`; clamp `timeout_ms = std::max(0, timeout_ms)` at the entry of `wait_socket()`; guard `serving.cpp:450` with `if (events && connections_.contains(clients[index]) && !service(...))`.

---

### `R1-NEON-10` — [Should Improve] Single-call invalid `resource` turn skips `preflight()`/`peer_.fail()`; duplicate coalesced `query` actions can leak `pending_reads_` leases

- **Anchors**: `src/engine/core/serving/controller/native.cpp:468-479, 848-863, 1074-1094`
- **Issue**:
  1. `native.cpp:468` guards `ResourceService::preflight()` with `if (turn->calls.size() > 1 && call.operation == "resource")`. A single-call invalid `resource` turn therefore skips `preflight()` and fails later in `handle_message()` (`lines 865-866`) without invoking `peer_.fail(call, error)`, diverging from multi-call turns and single-call `transport`/`collective` turns.
  2. `NativeController::finish()` (`line 1093`) calls `pending_reads_.emplace(action.task.group, std::move(pending))` without checking `.second`. Because `handle_message()` (`line 848`) only checks `pending_reads_.contains(name)` (populated on `finish()`, not at `action` submission), two `query` actions for the same group in a single coalesced Broker turn would both pass `line 848`; on completion of the second, `emplace()` would silently fail and leak its `observation` and `caller` `LeaseId`s until `timeline_.revoke()`.
- **Minimal Clean Fix**: Remove the `turn->calls.size() > 1` guard on `native.cpp:468` so 1-call `resource` turns are preflighted uniformly with `peer_.fail()`, and check `!pending_reads_.emplace(...).second` in `finish()` (releasing the newly acquired leases and returning `invalid_value`, or rejecting duplicate in-flight `query` actions per group in `handle_message()`).

---

### `R1-NEON-11` — [Nit] `NativeController::receive_input` scans all remaining ingress rounds per poll (`O(R^2)` when `poll_margins` enabled)

- **Anchors**: `src/engine/core/serving/controller/native.cpp:642-657`
- **Issue**: When `poll_margins == false`, the disabled path has zero allocations and zero overhead. When `poll_margins == true`, `receive_input()` allocates `keys` and `candidates` across the entire remaining `rounds` suffix on every input poll. Across `R` ingress rounds this scales as `O(R^2)` allocations/comparisons, even though `rounds` are sorted by `time_ns` and only ready rounds plus the earliest unready round can determine the minimum margin or earliest pending witness (with total pending count available in `O(1)`).
- **Minimal Clean Fix**: Iterate only through ready rounds plus the first unready round (or pass an explicit `unready_count` if `PollMargins` needs exact future candidate cardinality), keeping enabled polling `O(1)` amortized.

---

### `R1-NEON-12` — [Nit] `checked_duration.hpp` splits `ErrorCode::overflow` vs `ErrorCode::integer_overflow`

- **Anchors**: `src/engine/core/contracts/checked_duration.hpp:10-29`
- **Issue**: `checked_add`, `checked_mul`, and `check_divisor` return `ErrorCode::overflow`, while `checked_sub` returns `ErrorCode::integer_overflow`. Having two distinct overflow error codes inside the same checked-arithmetic header invites downstream schema drift (currently `stage3_timeline.cpp` asserts `ErrorCode::integer_overflow` specifically for `PollMargins` subtractions).
- **Minimal Clean Fix**: Standardize on one code across checked arithmetic (or explicitly document why `checked_sub` uses `integer_overflow` while `add`/`mul`/`div` retain `overflow` for Stage 1–2 compatibility).

---

### `R1-NEON-13` — [Nit] `Publication::open` infinite-loop risk on deleted CWD & double `fsync` on `trace`/`inputs` normal completion

- **Anchors**: `src/engine/tools/publication.cpp:111-116`, `src/engine/tools/serving.cpp:334-354`, `src/engine/tools/execution_trace.cpp:270`, `src/engine/core/serving/execution_inputs.cpp:707`
- **Issue**:
  1. In `publication.cpp:111-116`, if the process CWD was unlinked so `std::filesystem::exists(".")` is `false`, `ancestor = ancestor.parent_path(); if (ancestor.empty()) ancestor = ".";` loops forever. Add `if (next == ancestor) break;`.
  2. On normal simulation completion (`serving.cpp:334-354`), `trace->prepare()` and `inputs->prepare()` call `Publication::prepare()` (`fsync`), and then `trace->finish()` / `inputs->finish()` append the `"end"` JSONL line (which clears `prepared_ = false`), causing `Publication::finish()` to issue a second `fsync` per file. Staging the `"end"` line before `prepare()` (falling back to partial trailer only on cancellation) halves normal-path `fsync` calls.

---

## 3. Verified Strengths & Algebraic/PBT Evidence Audit

### 3.1 Independent Audit of All 6 Stage 3 PBT Families (`L5` Gate)

All 6 PBT families were audited line-by-line against `src/engine/tests/stage3_timeline.cpp` and `src/engine/tests/stage3.py`, and `/home/prologue/build/engine-rel/stage3_timeline` was executed directly (read-only) confirming all 4 C++23 oracle families pass (`seed=91621337548083`, exit code `0`):

| Family | File & Lines | Oracle Design | Verdict | Caveat / Coverage Note |
| :--- | :--- | :--- | :---: | :--- |
| **1. Resource & Hazard Oracle** | `stage3_timeline.cpp:404-988` | Independent reference `State` + byte-granular `HazardOracle` (one cell per byte, zero interval splitting/merging) verifying full `Snapshot` parity (pages, 2-bit bitmap states, generations, queues, prefixes, slots, aux slots, changes) across 256 traces × 96 steps (`10,236` rejected ops, `219` grants, `169` merges, `261` reuse conflicts). | **Genuinely non-tautological** | Random traces use `page_size = 1` with 1-page prefixes; multi-page prefix splits and `[4]+[2,8]` atomic merge rollback are covered by deterministic vectors (`lines 150-250`). |
| **2. Fixed-Point & Shared Budget** | `stage3_timeline.cpp:1328-1448` | Independent `O(N^2)` list-scan DAG scheduler `reference_schedule()` compared against `Timeline` under both ordered and randomly shuffled insertions (240 traces), plus fresh-ID cycle hitting `max_same_ns_events` and cyclic stall frontier. | **Genuinely non-tautological** | Strongly proves insertion-order invariance and fresh-ID termination. |
| **3. Lease & Slot Recycling + Stream Signal** | `stage3_timeline.cpp:1450-1549`, `stage3.py:508-520` | Independent `ReferenceSlot` + `history` generation map covering all 7 `LeaseOwnerKind`s (224 traces × 140 steps), stale-generation rejection, bulk revocation, 3,000 sequential stream commands asserting `slot_count() == 4, live_slots() == 0, active_leases() == 0`, plus `stage3.py` piping trace output into real `StreamSynchronization` (`verification/structure/stream_queues.py`). | **Genuinely non-tautological** | Exercises `Timeline` with `legacy_retention = false`; production `sglang_session.cpp:366` still enables `legacy_retention = true` (see `R1-NEON-07`). |
| **4. `PollMargins` Witness & Late-Zero** | `stage3_timeline.cpp:1552-1694` | Independent arbitrary-precision string-decimal `exact_difference()` + full-history `HistoryPoll` reference checking all 3 gates, `all`/`any` modes, late same-ns microstep (`k' > k`) exclusion, tie-breaking, pre-revocation snapshot, and signed int64 overflow across 280 traces × 48 steps. | **Genuinely non-tautological** | High-rigor independent arithmetic oracle. |
| **5. Framed UDS Chunking & Malformed Wire** | `stage3.py:82-116` | Raw `AF_UNIX` byte-stream driver injecting random 1–11 byte chunks, UTF-8 multibyte nonces, invalid `max_frame`, unknown keys, truncation, zero/oversize prefixes, and invalid UTF-8 across 224 cases against real `prologue serve --socket`. | **Genuinely non-tautological** | Missed `R1-NEON-01` because randomized nonces did not generate 64-byte control/escape-heavy UTF-8 strings at `max_frame = 256`. |
| **6. Ownership & Multi-Epoch Isolation** | `stage3.py:260-281, 473-490`, `stage3_io_barrier.c` | 90 randomized foreign same-UID operations while an owner job runs + 6 multi-epoch jobs across 2 connections verifying per-connection `cancel_job` ownership, plus `LD_PRELOAD` `stage3_io_barrier.c` blocking real `clock_gettime` and `fsync` phases. | **Genuinely non-tautological** | Missed `R1-NEON-02` (error during post-sim `prepare()` while cancelling) and `R1-NEON-03` (coupled `reset` live-call omission). |

*(Additional D9 note: `expand_action.cpp::scan_gaps()` is tested in `stage3_timeline.cpp`, but production `ServingSession::run` does not call it — tracked in `R1-NEON-04`.)*

### 3.2 Verified Strengths & Cross-Stage Preservation Seams

- **Cross-Stage Frozen Contracts Preserved Byte-Identically**:
  - `src/shared/sglang_contract.json` SHA-256 = `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da` (exact).
  - `src/shared/cost_families.json` SHA-256 = `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199` (exact).
- **Zero `$O(T)$` Control History & Pre-Stage-5 Cost Rule**: Complete removal of `preparation`/`replay` control history across Python and C++; zero references to `serve-batch`, `PredictionProcess`, `PredictionPeers`, `PredictionSession`, `StreamPeer`, or `cost-gap.json` in `src/` or `example/`; modeled cost misses cleanly terminate via Management `Diagnostic` (`ErrorCode::unmodeled` / `outside_sample_ranges`) through `LegacyCostBridge` before any action or file commit (`0` forged `CostGap`s, `0` sidecars).
- **Algebraic & Systems Engineering Quality**:
  - `CoarseGraph` cleanly reduced to 16 B (`static_assert(sizeof(CoarseGraph) == sizeof(std::shared_ptr<const void>))`) with `const && = delete` accessors and value copy/move semantics.
  - `KvPool` 2-bit dense bitmap, reverse-order `ordered_` vector for `O(1)` prepend + pop, atomic `DeferredSorted` `[4]+[2,8] -> [2,4,8]` merge with zero mutation on failed allocation, and compressed `PrefixIndex` split/pin/evict preserving `borrow_refs`.
  - `Publication` atomic `renameat2(RENAME_NOREPLACE)` + `same_output` idempotency + bottom-up `sync_parents` + commit-aware destructor rollback.
  - `header_audit.cmake` enrolls all 62 standalone cleanroom headers and 56 cleanroom `.cpp` sources (100% of `core/serving/` and `tools/`) with `-Werror -fstack-protector-strong -ftrivial-auto-var-init=zero`, zero `nlohmann`, zero `core/legacy`, and zero C++ exceptions.
  - Static ELF inspection (`readelf -W -h -l -d -s /home/prologue/build/engine-rel/prologue`) confirms statically linked binary (zero dynamic `DT_NEEDED` dependencies, compatible with zero-disk `/proc/self/fd` execution), non-executable `GNU_STACK (RW)`, `GNU_RELRO`, and `__stack_chk_fail` / `__stack_chk_guard` stack protector symbols present.
  - Python 3.11+ hygiene: zero `from __future__ import annotations` in Stage-3-touched files, zero `__pycache__`/`.pyc` artifacts under `src/`, Docker `--user uid:gid` + `/dev/shm` `tmpfs` mount verification via `/proc/self/mountinfo`.
