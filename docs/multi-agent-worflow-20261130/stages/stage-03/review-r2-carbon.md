# Stage 3 Round 2 Review Report — `r-carb-s3r2` (Carbon)

- **Reviewer**: `r-carb-s3r2` (Protocol, Python Broker/Exploration Reuse, Verifiers & PBT + Full-Code C++23 / Python 3.11+ Audit)
- **Stage / Round**: Stage 3, Round 2 (Independent Blind Full-Code Review)
- **Frozen Guardrails Verified**:
  - `src/shared/sglang_contract.json`: untouched (`sha256 = 9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`)
  - `src/shared/cost_families.json`: untouched (`sha256 = 671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`)
  - Resource RPC wire ordinals (`slot: int`, `pages: [int]`), closed `transport.wait{ticket}`, offline `prologue execute` separation, and clean-room C++23 header/paradigm hygiene (`header_audit.cmake`, zero `__pycache__`/`.pyc` in `src/`): all intact.

---

## 1. Overall Grade & Gate Verdict

- **Gate Verdict**: **`FAIL`** (`Must Fix > 0`)
- **Overall Grade**: **A- / Conditional Pass Pending 2 Localized Must-Fix Repairs**
- **Exact Finding Counts**:
  - **`Must Fix`**: **2** (`R2-CARBON-01`, `R2-CARBON-02`)
  - **`Should Improve`**: **2** (`R2-CARBON-03`, `R2-CARBON-04`)
  - **`Nit`**: **1** (`R2-CARBON-05`)

**Executive Summary**:
R2a and R2b resolved 18 of the 21 `rulings-r1.md` items cleanly and completely — the Management/Worker framing & `SO_PEERCRED` hardening, whole-turn C++ & Python transactional preflight, server-side `ResourceService` authority, zero-`legacy_retention` `LeaseId` timeline, v2 `ExecutionInputs` JSONL streaming, unified deduplicating `scan_gaps`, and Stage 3 C++/Python PBT suites are all well-engineered and paradigm-compliant.

Two genuine `Must Fix` defects remain before Stage 3 can close:
1. **`R2-CARBON-01` (`Must Fix` — `R1-MF-05` / `R1-MF-08` regression on real multi-rank `TP > 1`, `PP > 1`, and `PD` SGLang control worlds)**: When Stage 3 moved `collective_post` to C++ `NativeController::collectives_` and tightened `CpuMessages::shutdown_ready()` (`messages_.empty()`) and `Broker.prepare_reset()`, `sglang/control/{requests,scheduler,pd}.py` were left on their pre-Stage-3 post-drain idle behavior. As a result, non-leader `TP > 1` ranks post an unpaired post-drain `broadcast_pyobj` into `collectives_.exchanges`, `PP > 1` stages hold unwaited `async_send` handles (`self.send_req_work`, etc.) and post-drain `irecv`s in `CpuMessages::messages_`, and `PD` `Prefill` leaves `Decode`'s `"consumed"` acknowledgement unread in `world.messages` — causing every `TP > 1` / `PP > 1` simulation to terminate with `status: "stalled"` (`no_progress_cycle`) and `TP > 1` / `PP > 1` / `PD` `reset` turns to fail with `control_reset_failed`.
2. **`R2-CARBON-02` (`Must Fix` — incomplete `R1-MF-11` fix on `PollGate::completed`)**: `NativeController::handle_message` (`native.cpp:1058-1059`) was not updated alongside `track_pd_poll` (`native.cpp:1380`), so `PollGate::completed` still records the `"completed"` Worker RPC call ID (`identity`) instead of `pending_reads_.at(name).action` and evaluates visibility at `{now_ns, timeline_.microstep()}` instead of `pending.sample`, corrupting `poll_action_id` and misclassifying intervening same-nanosecond completions as visible exact ties.

Both `Must Fix` items have small, localized fixes (~25 lines total) requiring zero changes to frozen contracts or wire schemas.

---

## 2. Item-by-Item Closure Verification of `rulings-r1.md`

| Ruling ID | Status | File + Line Proof & Verification Notes |
| :--- | :--- | :--- |
| **`R1-MF-01`** | **CLOSED** | `src/engine/tools/job_protocol.cpp:130-135` enforces `nonce.size() <= 64` and `wire_json(nonce)->size() <= 66` (rejecting control-escaped expansion); `src/engine/tools/serving.cpp:544-557` serializes and checks `response->size() > offered` before mutating `client.hello`, `client.max_frame`, or `peer.set_limit`, returning `frame_too_large` (`<= 140` B) on overflow while keeping session state untouched. Covered by `src/engine/tests/stage3.py:258-313`. |
| **`R1-MF-02`** | **CLOSED** | `src/engine/tools/serving.cpp:479, 494, 518-535` rejects duplicate in-flight `id`s, enforces `id > client.last_id` across rejected requests, and closes on malformed outer envelopes; `src/engine/core/serving/controller/control_peer.cpp:90-120, 162-168, 189-201` bounds `poll()` deadlines and enforces `SO_PEERCRED` (`cred.uid == ::geteuid()`) on both `accept` and `connect`; `src/engine/core/contracts/json.cpp:296-313` reports exact offending child RFC 6901 pointers on duplicate keys; `src/python/prologue/common/control_peer.py:185-190, 280-405` enforces `SO_PEERCRED`, negotiated `max_frame`, and strict closed response schemas. Covered by `src/engine/tests/stage3.py:173-218, 265-281, 367-405`. |
| **`R1-MF-03`** | **CLOSED** | `src/engine/tools/serving.cpp:176-180, 243-247, 340-393` rejects requested output files upfront when `storage_bytes == 0` before `mkdir`, surfaces latched trace/inputs errors via `prepare()` (`src/engine/tools/execution_trace.cpp:268-280`, `src/engine/core/serving/execution_inputs.cpp:817-829`), stages all outputs via `Publication::prepare()` before `finish()`/`commit()` (`src/engine/tools/publication.cpp:96-116, 131, 202-248`), and reseals partial streams (`complete: false`) on post-`prepare()` cancellation. Covered by `src/engine/tests/stage3.py:314-342, 702-706, 774-786`. (Minor internal `prepared_ = false` ordering noted in `R2-CARBON-05`.) |
| **`R1-MF-04`** | **CLOSED** | `src/engine/tools/serving.cpp:57-88, 141-153` keys resident `TemplateLibrary` and `LegacyServiceEvaluator` caches by `(canonical_path, content_sha256)` with eviction on mismatch; `src/engine/core/serving/service_times.hpp:31` and `service_times.cpp:18-26` share `std::shared_ptr<const ServiceEvaluator>` across jobs; `src/engine/core/contracts/serving.hpp:17` and `serving.cpp:63-66` cap `max_dense_pool_units = 1'048'576`, enforced in `kv_pool.cpp:82-83, 187-188, 256-257` and `slot_pool.cpp:15-16`. Covered by `src/engine/tests/stage1.py:1404-1419` and `stage3_timeline.cpp:1422-1424`. |
| **`R1-MF-05`** | **PARTIALLY CLOSED** | C++ whole-turn prepare/commit (`src/engine/core/serving/controller/native.cpp:650-738`), `assets.retire("template_gap")` on `StructuralGap` (`src/engine/tools/serving.cpp:320`), and Python `Broker` whole-turn reply preflight + `teardown` reply withholding + old-epoch `control_reset_failed` reporting (`src/python/prologue/integrations/frameworks/sglang/control/broker.py:261-325`) are all closed and verified (`tests/stage3.py:145-159, 453-516, 604-626, 855-861`). **Reopened for multi-rank/PD SGLang worlds**: `Broker.stop_ranks()` / `prepare_reset()` (`broker.py:410-425`) + `sglang/control/{requests,scheduler,pd}.py` fail `reset` (`control_reset_failed`) on `TP > 1`, `PP > 1`, and `PD` worlds — see **`R2-CARBON-01`**. |
| **`R1-MF-06`** | **CLOSED** | `src/python/prologue/integrations/frameworks/sglang/control/broker.py:540-568` marks ranks stopped only upon `{"kind": "stopped"}` or `stop_ranks()`, turning unexpected pipe `EOF` or dead/non-zero process sentinels into `ProtocolError`; `src/python/prologue/integrations/frameworks/sglang/control/workers.py:287-315` applies a shared `0.25 s` `SIGTERM -> join -> SIGKILL` grace window and checks `exitcode` on normal shutdown. Covered by `src/engine/tests/stage3.py:564-592`. |
| **`R1-MF-07`** | **CLOSED** | `src/python/prologue/integrations/runtimes/pytorch/control.py:24-27, 156` forwards wait-site `self.context.get()`; `src/python/prologue/integrations/frameworks/sglang/control/broker.py:587-591` coalesces `protocol{"record": {"kind": "transport.wait_context", ...}}` immediately before closed `transport.wait{ticket}`; `src/engine/core/serving/controller/native.cpp:286-294, 686-695` validates single-use same-turn pairing and `cpu_messages.cpp:304-329, 374-380` consumes wait-site `in_flow` and `work`. Covered by `src/engine/tests/stage3_timeline.cpp:1224-1273` and `stage3.py:981-1004`. |
| **`R1-MF-08`** | **PARTIALLY CLOSED** | Instance/group/operation/channel authority, `transfer` `[src, dst]` direction checks, `splits.receive` `checked_add`/`checked_mul` & transpose checks (`src/engine/core/serving/controller/native.cpp:327-389, 411-533`), `transport.post` canonical `group` pairing key (`native.cpp:304-319`, `cpu_messages.cpp:11-18`), and `CpuMessages::shutdown_ready()` `messages_.empty()` (`cpu_messages.cpp:460`) are implemented. **Reopened for multi-rank SGLang worlds**: post-drain out-of-flow `TP > 1` `broadcast_pyobj` (`collectives_.exchanges`) and `PP > 1` deferred `async_send` / post-drain `irecv` (`messages_`) cause `NativeController::try_shutdown()` (`native.cpp:894`) to return `false` -> `status: "stalled"` on every real `TP > 1` and `PP > 1` SGLang run — see **`R2-CARBON-01`**. |
| **`R1-MF-09`** | **CLOSED** | `src/engine/core/serving/resources/service.hpp:76-77` and `service.cpp:56-80, 106-140, 198, 217-228, 259-277, 417-434` enforce server-side issued `SlotLease` reservation/binding authority and whole-batch single-use `EvictionGrant` validation while keeping integer wire ordinals intact; `src/engine/core/serving/resources/kv_pool.cpp:111-112` rejects unpinned cached nodes (`borrow_refs == 0`) with `ErrorCode::conflict`. Covered by `src/engine/tests/stage3_timeline.cpp:162-165, 194-225`. |
| **`R1-MF-10`** | **CLOSED** | `src/engine/core/serving/session.cpp:157-205` drains all zero-delay completions at `now_ns` to a fixed point before publishing Worker replies and charges `timeline_.next_microstep()` (`native.cpp:641`) on same-`t` reply batches; `legacy_retention` is deleted from `Timeline` (`timeline.hpp`, `timeline.cpp`), `EventOrder` is `std::optional<EventOrder>`, and `LeaseId`s own all retained events across `dependencies.cpp`, `cpu_messages.cpp`, and `native.cpp`. Covered by `src/engine/tests/stage3_timeline.cpp:1071-1141, 1493-1666`. |
| **`R1-MF-11`** | **PARTIALLY CLOSED** | `PollGate::pd_ready` in `src/engine/core/serving/controller/native.cpp:1031-1036, 1336-1381` now qualifies `kv_ready` vs `kv_success` via `pd_sending_` and passes `wire_ordinal(read.action)` and `read.sample`. **Incomplete on `PollGate::completed`**: `native.cpp:1058-1059` still passes `wire_ordinal(identity)` and `{now_ns, timeline_.microstep()}` instead of `wire_ordinal(pending.action)` and `pending.sample` — see **`R2-CARBON-02`**. |
| **`R1-MF-12`** | **CLOSED** | `src/engine/core/serving/session.cpp:72-106`, `src/engine/core/templates/expand_action.cpp:39-180`, `src/engine/core/serving/sglang_session.cpp:70-142`, and `src/engine/tools/serving.cpp:323-332` unify deduplicating `scan_gaps`, preserve `requests`/`completed_requests`/`scan_truncated`/`remaining_frontier`, compute `member_lengths_vector` and `page_table_geometry` independently (`evidence_gaps.cpp:75-120`), and keep `state_summary.recipe` `O(1)` (`actions.cpp:178-219`, `scheduler_samples.py:92-97`). Covered by `src/engine/tests/stage3.py:1077-1107` and `stage3_timeline.cpp:1323-1363`. |
| **`R1-MF-13`** | **CLOSED** | `src/engine/core/serving/execution_inputs.cpp:108-268, 727-829` enforces strict `prologue.execution_inputs.v2` JSONL validation (1st-record `header` with `basis == "measured"` and `actors`, `8 MiB` line cap, dense `context_value` / `layout` IDs, required `{"kind": "end", "complete": true}` with no trailing records) and emits complete self-contained replayable streams in measured mode. Covered by `src/engine/tests/stage3.py:981-1004` and `stage3_timeline.cpp:1382-1421`. |
| **`R1-MF-14`** | **CLOSED** | `PredictionSession` (`src/python/prologue/host/workflow/prediction.py:32-102, 169-192`) reuses one `ResidentClient` + `Broker` per worker slot across compatible `ExplorationTask` targets (`exploration.py:109-137`, `targets.py:21-73`), retiring the `Broker` on non-`done` outcomes; `AutonomousVerification` (`autonomous.py:66-87`), `StructureVerification` (`structure.py:84-154`), and `Replenishment` (`replenishment.py:209-214`, `rules.py:72-73`) cleanly handle `stalled`, `cancelled`, `gap`/`structural_gap`, and `cost_diagnostic`. Covered by `src/engine/tests/stage3.py:798-862, 1005-1033`. (Cross-target crash-recovery container cleanup noted in `R2-CARBON-03`.) |
| **`R1-SI-01`** | **CLOSED** | `src/engine/tools/serving.cpp:10-20` drops `<format>` and `<print>`; enforced mechanically in `src/engine/tests/header_audit.cmake:12`. |
| **`R1-SI-02`** | **CLOSED** | `evidence_gaps.{hpp,cpp}` and `expand_action.{hpp,cpp}` live in `src/engine/core/templates/` (`prologue_templates` in `src/engine/CMakeLists.txt:51-67`) with zero `core/serving/*` `#include`s; enforced by `src/engine/tests/header_audit.cmake:15-17`. |
| **`R1-SI-03`** | **CLOSED** | Zero `without_fields` or `.members().erase(` remain anywhere in `src/engine/`; enforced by `src/engine/tests/header_audit.cmake:12`. |
| **`R1-SI-04`** | **CLOSED** | `src/engine/core/serving/controller/native.cpp:907-925` parses `poll_deadline_ns` via `JsonCursor::read<std::optional<std::int64_t>>("poll_deadline_ns")`, rejecting non-integer/boolean/malformed values with `ErrorCode::invalid_value`. |
| **`R1-SI-05`** | **CLOSED** | `src/engine/core/contracts/checked_duration.hpp:10-11` rejects negative operands (`left < 0 || right < 0`) in both `checked_add` and `checked_mul`. |
| **`R1-SI-06`** | **CLOSED** | `src/engine/tests/stage3_timeline.cpp:996-1030, 1034` drives seeded randomized multi-page (`page_size ∈ [2, 4]`, `original_pages ∈ [2, 4]`) interior `PrefixIndex` splits on every trace and asserts `split_count > 0 && split_count == expected_splits`. |
| **`R1-SI-07`** | **CLOSED** | `src/engine/tests/stage3.py` implements all six required R1 test groups (`credential_vectors` L367-405, `max_frame` boundary L282-314, `invalid_turns` rollback L453-516, multi-output trace quota failure L774-786, `libstage3_io_barrier.so` streaming/post-sim cancellation L628-710, and full `prologue.execution_inputs.v2` round-trip + `exploration_reuse` + `zero_quota_host` L407-451, L798-1033). (Multi-rank SGLang control / `PollGate::completed` integration coverage noted in `R2-CARBON-04`.) |

---

## 3. Remaining & Newly Discovered Findings

### `R2-CARBON-01` (`Must Fix`) — Multi-Rank (`TP > 1`, `PP > 1`) & Disaggregated (`PD`) SGLang Post-Drain Idle Leaves Unpaired Collectives, PP Async Transfers, and Unread `"consumed"` Messages (`status: "stalled"` & `control_reset_failed`)

- **Anchors**:
  - `src/python/prologue/integrations/frameworks/sglang/control/requests.py:113-126` (`NativeRequestReceiver.recv_requests`)
  - `src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:374-380` (`NativeScheduler.on_idle`)
  - `src/python/prologue/integrations/frameworks/sglang/control/pd.py:108-139, 344-358, 453-459` (`NativePdBackend.exchange`, `NativeKvSender`, `NativeKvReceiver._poll`)
  - `src/python/prologue/integrations/frameworks/sglang/control/broker.py:410-425` (`NativeCalls.stop_ranks`, `NativeCalls.prepare_reset`)
  - `src/engine/core/serving/controller/native.cpp:865-902` (`NativeController::try_shutdown`)
  - `src/engine/core/serving/controller/cpu_messages.cpp:459-461` (`CpuMessages::shutdown_ready`)
  - Upstream SGLang schedule loops: `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:104-109, 238-247, 318-327, 384-398`

- **Concrete Counterexample Traces (3 Failing Sub-Paths)**:
  1. **`TP > 1` (`stalled` on job drain + `control_reset_failed` on reset)**:
     - After the final request drains, `NativeScheduler.on_idle()` (`scheduler.py:375-377`) calls `self.calls.drained()`, setting `scheduler.calls.started = False`.
     - On the next scheduler loop iteration, `NativeRequestReceiver.recv_requests()` (`requests.py:115-125`) sees `idle == True` and `not scheduler.calls.started`:
       - `(pp_rank == 0, tp_rank == 0)` calls `scheduler.peer.call("idle", waiting=True)` and sleeps.
       - Every `tp_rank > 0` calls `scheduler.peer.send({"kind": "idle", "waiting": False})`, receives an immediate `unit` reply (`native.cpp:1105`, flushed by `plan()`'s `!replies_.empty()` loop), and proceeds into `self.receiver.recv_requests()` -> `_broadcast_reqs_across_ranks` -> `broadcast_pyobj(..., src=0)` (`CpuCollectives.broadcast`, `pytorch/control.py:119-122`).
     - Because Stage 3 forwards `collective_post` to C++ (`broker.py:450-460` -> `NativeController::collective` at `native.cpp:513-531`), `tp_rank > 0` inserts an incomplete `CollectiveExchange` into `collectives_.exchanges` and blocks in `Broker.collectives.waiting` while `tp_rank == 0` stays parked in `idle(waiting=True)`.
     - On the resulting quiescent turn, `NativeController::try_shutdown()` (`native.cpp:894`) sees `!collectives_.exchanges.empty()`, returns `false`, and `ServingSession::run()` (`session.cpp:166-167`) terminates the job with `status: "stalled"` (`reason: "no_progress_cycle"`). Even if `reset` were reached, `Broker.stop_ranks()` (`broker.py:410-418`) only stops ranks parked in `{"idle", "input"}` (`waiting=True`), leaving `tp_rank > 0` in `self.collectives.pending` and raising `ProtocolError` -> `control_reset_failed`.
  2. **`PP > 1` (`stalled` on job drain + `control_reset_failed` on reset)**:
     - In `SchedulerPPMixin` (`scheduler_pp_mixin.py:104-109, 318-327, 384-398`), non-last PP stages (`pp_rank < pp_size - 1`) issue `async_send=True` (`dist.isend`, returning `MetadataWork` stored in `self.send_req_work` and, in PP+PD loops, local variables `send_bootstrapped_work`, `send_transfer_work`, `send_retract_work`, `send_prealloc_work`) at the end of each microbatch and only call `_pp_commit_comm_work(work)` (`work.wait()`) *after* `recv_requests()` returns on the next round (`lines 104, 239-246, 385-398`). Meanwhile, `pp_rank > 0` advances past `send({"kind": "idle", "waiting": False})` into `_pull_raw_reqs` -> `point_to_point_pyobj` (`dist.irecv` + `work.wait()`, `in_flow = False`).
     - In baseline, `CpuMessages::shutdown_ready()` ignored out-of-flow (`in_flow == false`) entries and `Broker.shutdown()` cancelled private CPU waits. Under `R1-MF-08`, `CpuMessages::shutdown_ready()` (`cpu_messages.cpp:460`) checks `messages_.empty()`. Both the sender's unwaited `MetadataWork` handle from `mb_id = pp_loop_size - 1` (already consumed by the downstream receiver in that `mb_id`) and `pp_rank > 0`'s post-drain `irecv` keep `CpuMessages::messages_` and `Broker.transfers.pending` / `Broker.awaiting` non-empty -> `status: "stalled"` and `control_reset_failed`.
  3. **`PD` (`control_reset_failed` on epoch reuse)**:
     - On `Prefill`, `kv_success` has `after=[]` (`pd.py:344-358`) and delivers `"sender_visible"` locally alongside `"transfer"` to `Decode`. `Prefill` polls `"sender_visible"`, retires its last `NativeKvSender` (`disagg_prefill_inflight_queue` becomes empty), and sleeps at `idle(waiting=True)`.
     - When `Decode` subsequently completes its KV transfer and runs `NativeKvReceiver._poll()` (`pd.py:453-459`), it sends `{"kind": "consumed"}` to `Prefill`. `Broker.deliver` (`broker.py:489-497`) appends `"consumed"` to `world.messages[prefill_rank]` and emits `wake` to `Prefill`.
     - `Prefill` wakes from `idle(waiting=True)`, runs one empty scheduler iteration (`inflight_queue` is empty, so neither `_poll` nor `NativeScheduler.on_idle()` at `scheduler.py:374-380` calls `self.pd.exchange()`), and parks back at `idle(waiting=True)` with `"consumed"` still unread in `world.messages[prefill_rank]` and `self.pd.published` non-empty. When `Decode` finishes and the engine issues `reset`, `Broker.prepare_reset()` (`any(self.messages.values())`, `broker.py:423`) raises `ProtocolError` -> `control_reset_failed`.

- **Minimal Clean Fix**:
  1. **Park all ranks on `idle(waiting=True)` when `not scheduler.calls.started`**: In `NativeRequestReceiver.recv_requests()` (`requests.py:115-126`), when `idle` is `True`:
     - If `not scheduler.calls.started` (both pre-first-arrival when `arrival_ns > 0` and post-drain when `calls.drained()` has run), have **every** rank call `scheduler.peer.call("idle", waiting=True)` (instead of only `(pp_rank == 0, tp_rank == 0)`). When an arrival or wake occurs, `NativeController::release_idle(instance)` (`native.cpp:772-786`) already wakes every sleeping rank of `instance` simultaneously; at post-drain `reset`, `Broker.stop_ranks()` (`broker.py:410-418`) stops every rank cleanly before any post-drain `broadcast_pyobj` or `irecv` can execute.
     - Keep `else: scheduler.peer.send({"kind": "idle", "waiting": False})` for non-leader ranks when `scheduler.calls.started` is `True` (mid-job idle between arrivals, where `(0, 0)` sets `inbox.waiting = True` and enters `input(waiting=True)`).
  2. **Flush already-paired out-of-flow PP `isend` handles before parking idle**: Track unfinished `MetadataWork` sender handles in `CpuPointToPoint` (`pytorch/control.py:133-171`) or via `NativeScheduler._pp_send_pyobj_to_next_stage`, and call `work.wait()` on them when `idle` is `True` in `NativeScheduler.on_idle()` (`scheduler.py:374-380`) *after* `self.calls.drained()` (since downstream stages already consumed the matching `irecv` in that PP round, and `MetadataWork.wait()` at `pytorch/control.py:21-31` sets `self.finished = True` idempotently so any later `_pp_commit_comm_work(work)` on wake is a no-op). This makes `CpuMessages::messages_` and `Broker.transfers.pending` genuinely empty without weakening `R1-MF-08`'s `messages_.empty()` check.
  3. **Drain PD `"consumed"` messages across idle parks**: In `NativeRequestReceiver.recv_requests()` (`requests.py:115-126`) (around `peer.call("idle", waiting=True)`) and/or `NativeScheduler.on_idle()` (`scheduler.py:374-380`), call `if scheduler.pd is not None: scheduler.pd.exchange()` before parking on `idle(waiting=True)` and upon waking from it, so `Prefill` consumes `Decode`'s `"consumed"` message (`world.messages[prefill_rank]` and `self.pd.published` both empty before `reset`).

---

### `R2-CARBON-02` (`Must Fix`) — `NativeController` Passes `"completed"` Worker RPC Call ID & Late Microstep Instead of Originating `query` `PendingRead` to `PollGate::completed`

- **Anchor**: `src/engine/core/serving/controller/native.cpp:1053-1060` (compare `native.cpp:1336-1337, 1380` and `src/python/prologue/integrations/frameworks/sglang/control/pipeline_signals.py:79-82`).

- **Defect & Concrete Counterexample**:
  In `PipelineSignals.query` (`pipeline_signals.py:79-82`), `peer.call("completed", signal=..., boundary=query["boundary"])` executes inside `calls.read("event", ...)`, which first submits `action("query")` and stores `PendingRead{returned_event, {completed_ns, timeline_.microstep()}, ..., action.task.sequence}` in `pending_reads_.at(name)` (`native.cpp:1336-1337`).
  While `R1-MF-11` updated `track_pd_poll` (`native.cpp:1380`) to use `wire_ordinal(read.action), read.sample`, `native.cpp:1058-1059` (`kind == "completed"`) still executes:
  ```cpp
  auto poll_result = margins->poll(PollGate::completed, PollMode::all, wire_ordinal(identity),
      {now_ns, timeline_.microstep()}, std::span<const PollCandidate, 1>(&candidate, 1));
  ```
  Two concrete errors occur whenever `poll_margins` is enabled on a pipeline-signal completion poll:
  1. **Wrong `poll_action_id`**: `identity` is the internal `next_call_` Worker RPC counter of `"completed"` (e.g., `14`, incremented across `ready`, `idle`, `input`, `describe`, resource calls, and actions) rather than `pending_reads_.at(name).action` (the originating `query` `ActionId`, e.g., `3`), violating `spec.md` §5.4 (`C4`) and `R1-MF-11`.
  2. **False visible exact tie on intervening microstep**: Publishing the `query` action's reply in `NativeController::receive_call()` (`native.cpp:641`) calls `timeline_.next_microstep()`, advancing `timeline_.microstep()` from `k` to `k + 1` before the Worker's `"completed"` RPC arrives. If the polled signal commits at `{t, k + 1}` during that boundary, `pending.sample` is `{t, k}` (strictly before `{t, k + 1}` -> unready / late same-ns zero, excluded from witnesses per `spec.md` L227), whereas `{now_ns, timeline_.microstep()}` is `{t, k + 1}`, causing `committed <= at` (`{t, k + 1} <= {t, k + 1}`) to falsely record `margin_ns = 0` and increment `exact_ties`.

- **Minimal Clean Fix**:
  At `src/engine/core/serving/controller/native.cpp:1053-1060` (`read_boundary(name, message)` at line 1042 has already verified `pending_reads_.contains(name)` and `now_ns == pending.sample.ns`), look up `const auto & pending = pending_reads_.at(name);` and pass `wire_ordinal(pending.action), pending.sample` to `margins->poll(PollGate::completed, PollMode::all, ...)`.

---

### `R2-CARBON-03` (`Should Improve`) — `ExplorationTarget.predict` Crash Recovery Misses Persistent `PredictionSession` Broker Containers Spawned on Earlier Targets or Attempts

- **Anchors**:
  - `src/python/prologue/host/workflow/prediction.py:90-101, 258-269` (`PredictionSession.worker`, `ResidentPrediction.start_broker`)
  - `src/python/prologue/host/workflow/targets.py:21-42` (`ExplorationTarget.predict`)
  - `src/python/prologue/host/workflow/exploration.py:109-137` (`ExplorationTask.explore`)

- **Concrete Trace**:
  In `ExplorationTask.explore`, `PredictionSession` spawns the persistent Broker container (`persistent=True`, which intentionally omits `--rm` and `/usr/bin/timeout` at `prediction.py:265-276`) during Target 0 (`targets/0/attempts/0`), writing `[name]` only to `targets/0/attempts/0/containers.json` (`prediction.py:259-260`).
  1. Target 0 finishes `done` and writes `targets/0/outcome.json`.
  2. Target 1 in the same worker slot reuses `session.broker` (`prediction.py:92-93`) and writes `targets/1/attempt.json` (`attempts/0`), without writing `targets/1/attempts/0/containers.json`.
  3. If the host coordinator receives `SIGKILL` / unhandled `SIGTERM` during Target 1 and the user resumes `prologue predict explore --output <root>`:
     - Target 0 sees `outcome.is_file()` with matching `basis` and returns early at `targets.py:23-26` without calling `ResidentPrediction.recover`.
     - Target 1 calls `ResidentPrediction.recover(targets/1/attempts/0)` (`targets.py:38`), where no `containers.json` exists.
     - Result: the persistent Broker container from `targets/0/attempts/0` remains running indefinitely as an orphan on the host Docker daemon. (The same leak occurs on single-target multi-round replenishment if `attempts/0` created the Broker, `attempts/1` reused it, and the process died during `attempts/1`, since `previous["number"]` is `1`.)

- **Minimal Clean Fix**:
  At the top of `ExplorationTask.explore` (`src/python/prologue/host/workflow/exploration.py:103`, already under `file_lock(self.root / ".lock")` before any `PredictionSession` is created), sweep all previously recorded attempt ledgers once:
  ```python
  for ledger in self.root.glob("targets/*/attempts/*/containers.json"):
      ResidentPrediction.recover(ledger.parent)
  ```

---

### `R2-CARBON-04` (`Should Improve`) — `tests/stage3.py` Lacks Real Multi-Rank/PD Control Drain-and-Reset & End-to-End `NativeController` `PollGate::completed` Regression Coverage

- **Anchors**:
  - `src/engine/tests/stage3.py:953-975` (`condition_round_trip`)
  - `src/engine/tests/stage3_timeline.cpp:1297-1301` (`poll_vectors`)

- **Detail**:
  1. Every multi-rank fixture in `tests/stage3.py` (`condition_round_trip` L953-975) uses a hand-written `program(rank, exchange)` loop where both ranks explicitly call `exchange("call", {"kind": "idle", "waiting": True})` with no post-drain `broadcast_pyobj`, deferred PP `async_send`, or PD `"consumed"` acknowledgement — allowing `R2-CARBON-01` to pass undetected.
  2. `stage3_timeline.cpp:1297-1301` unit-tests `PollMargins::poll(PollGate::completed, ...)` directly with synthetic arguments, while `tests/stage3.py` never drives `"action": "query"` -> `"completed"` through `NativeController` (`native.cpp:1058`), allowing `R2-CARBON-02` to pass undetected.

- **Minimal Clean Fix**:
  Add fast CPU-only regression checks in `tests/stage3.py` exercising:
  1. `NativeController` `"action": "query"` -> `"completed"` with `poll_margins=True`, asserting `by_gate[1]["ready_min_nonnegative"]["poll_action_id"]` equals the `query` action ordinal (distinct from the Worker `call_id` sequence) and that a completion committed in the microstep between `query` reply and `"completed"` is excluded as a late zero.
  2. Multi-rank (`TP=2`, `PP=2`) and `PD` post-drain idle + `reset` across two consecutive epochs through the real `NativeRequestReceiver` / `NativeScheduler` / `NativePdBackend` control path (or a faithful protocol harness mirroring them).

---

### `R2-CARBON-05` (`Nit`) — `Publication::seal` Leaves `prepared_ = true` Across `ftruncate` If Resealing `append(footer)` Exhausts `StorageBudget`

- **Anchor**: `src/engine/tools/publication.cpp:202-214` (`Publication::seal`).

- **Detail**:
  When resealing an already-prepared JSONL stream (`before_footer_` present, e.g., resealing `{"kind":"end","complete":true}` to 1-byte-longer `{"kind":"end","complete":false}`), `Publication::seal` resets `before_footer_` via `std::exchange` and calls `::ftruncate` before `append(footer)`. If `append(footer)` fails `budget_->reserve(bytes)` (`ErrorCode::allowance_exhausted`), the staged file has no footer while `prepared_` remains `true`. Current callers (`serving.cpp:385-390`) check `if (trace && trace->prepare(false))` before calling `finish()`, so no bad publication occurs today, but clearing `prepared_ = false;` before `if (const auto offset = std::exchange(before_footer_, std::nullopt))` makes `Publication`'s internal state invariant self-contained.
