# Stage 3 Round 2 Independent Blind Full-Code Review (`review-r2-neon.md`)

**Reviewer**: `r-neon-s3r2` (C++23 Systems, Concurrency, Lease/Timeline & Publication Reviewer)  
**Branch / Target**: `/home/prologue` (`refactor/clean-architecture`, Stage 3 uncommitted worktree over `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`)  
**Mode**: Strictly Read-Only Blind Deep Audit (100% of `rulings-r1.md` + full-file Stage 3 C++23 & Python 3.11+ audit)

---

## 1. Overall Grade & Gate Verdict

- **Overall Grade**: **`B-`**
- **Gate Verdict**: **`BLOCK / REMEDIATE`**
- **Exact Counts**:
  - **`Must Fix`**: **3** (`R2-NEON-01`, `R2-NEON-02`, `R2-NEON-03`)
  - **`Should Improve`**: **2** (`R2-NEON-04`, `R2-NEON-05`)
  - **`Nit`**: **0**

**Executive Assessment**:  
Every single one of the 21 Round 1 rulings (`R1-MF-01`..`14` and `R1-SI-01`..`07`) was genuinely engineered at root cause with zero guardrail violations (`sglang_contract.json` SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da` and `cost_families.json` SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199` untouched; §5.1 integer ordinals preserved; closed `transport.wait{ticket}` preserved; static AArch64 ELF `build/engine-rel/prologue` SHA-256 `684bdff2caba084fcc90843e1755bb194482a90cec0262dbe7379d75f7a4960c` verified; clean `-fno-exceptions`, zero `nlohmann`, zero `core/legacy/`, zero `core/templates -> core/serving` cycle, zero `__pycache__`/`.pyc`, zero `from __future__ import annotations` in Stage-3 Python files; read-only `stage3_timeline` PASS on default seed `91621337548083` and `0x33A1`).

However, full-code audit uncovered **3 concrete, reproducible `Must Fix` defects** and **2 `Should Improve` defects**:
1. **`R2-NEON-01` (`Must Fix`)**: Hardening `try_shutdown()` (`R1-MF-08`) and `prepare_reset()` (`R1-MF-05`) without updating real SGLang `NativeRequestReceiver` (`requests.py:115-140`) and PP async idle sends (`scheduler_pp_mixin.py:103-109, 318-327`) causes **every real TP ≥ 2 and PP ≥ 2 SGLang simulation** to deadlock at shutdown (`ErrorCode::timeline_stalled`, `"no_progress_cycle"`) and fail `Broker.prepare_reset()` (`control_reset_failed`). (Missed by `stage3.py:973-974` because `condition_round_trip` mocks both ranks parking on `idle{waiting: True}` directly.)
2. **`R2-NEON-02` (`Must Fix`)**: `PollMargins::poll()` (`poll_margins.cpp:42-70`) retains already-committed late-same-ns candidates (`committed = {t, k' > k}`) in `pending_`. When `NativeController::track_pd_poll()` (`native.cpp:1375-1380`) queries `Timeline::readiness()` (`timeline.cpp:180`) after a zero-delay `completion_notice` already completed at `{t, k' > k}`, `watch()` is never called and `commit()` never fires again — permanently trapping the candidate in `terminal_pending_count` (violating Spec C4 Late Same-Nanosecond Callback Exclusion).
3. **`R2-NEON-03` (`Must Fix`)**: `tools/serving.cpp:292` connects `assets.broker(...)` before `sglang::simulate` validates the task or sends `hello`. Any pre-`hello` cancellation/validation error on Epoch 1 (or `instances: []` with non-empty `broker_socket`) calls `assets.retire()` / `assets.reset()` with `job_ == ""` while `Broker.epoch is None`, crashing the fresh `Broker` with unhandled `ProtocolError` (`broker.py:69, 352-354`) and falsely reporting `cleanup_confirmed: false` (or `ErrorCode::io`).

---

## 2. Item-by-Item Closure Verification of `rulings-r1.md`

### Mandatory Fixes (`R1-MF-01`..`14`)

| ID | Status | Exact File + Line Verification Proof |
|---|---|---|
| **`R1-MF-01`** | **CLOSED** | `src/engine/tools/job_protocol.cpp:130-135` enforces both `1..64` decoded UTF-8 bytes AND `wire_json(Json(*nonce))->size() <= 66` (≤ 64 JSON-escaped inner bytes). `src/engine/tools/serving.cpp:544-558` serializes the `hello` reply, checks `payload->size() <= hello->max_frame`, and calls `client.enqueue(...)` **before** committing `client.hello = true`, `client.max_frame`, and `client.peer.set_limit(...)`. Verified by `stage3.py:258-264`. |
| **`R1-MF-02`** | **CLOSED** | `src/engine/tools/serving.cpp:479` polls `POLLIN \| (client.peer.writing() ? POLLOUT : 0)` independently; `serving.cpp:494` rechecks `connections_.contains(clients[index])`; `src/engine/core/serving/controller/control_peer.cpp:162-164` caps outbound queue at `2 * (8 MiB + 4)`; `control_peer.cpp:95-117` handles `EINTR`/`EAGAIN`/`EINPROGRESS`/`EALREADY`/`EISCONN` + `SO_ERROR`; `control_peer.cpp:190` clamps `timeout_ms = std::max(0, timeout_ms)`. `src/engine/core/contracts/json.cpp:296-313` extracts an unambiguous positive `int64` root `"id"` on raw `yyjson` objects (rejecting duplicate root `"id"`), and `serving.cpp:522-530` replies with correlated `Diagnostic` on inner duplicate keys / integer overflow while closing on missing/duplicate/aliased root `"id"`. `src/python/prologue/common/control_peer.py:187, 290-405` accepts server-clamped `MIN_FRAME_BYTES <= hello["max_frame"] <= min(max_frame, MAX_FRAME_BYTES)` and strictly validates operation-specific bodies, closed receipt lists, `gaps`, and `poll_margins`. |
| **`R1-MF-03`** | **CLOSED** *(see `R2-NEON-03` for pre-`hello` Epoch-1 edge case)* | `src/engine/tools/execution_trace.cpp:268-280`, `src/engine/core/serving/execution_inputs.cpp:817-829`, and `src/engine/tools/publication.cpp:188-248`: `prepare(bool complete)` checks latched `failure_`, appends terminal `"end"` (`complete`), re-checks `failure_`, and `fsync`s **before** `begin_publication(phase)`. `finish(transactional=true)` performs only `renameat2(RENAME_NOREPLACE)` + `sync_parents` with zero extra writes/reservations/file-`fsync`s. `tools/serving.cpp:345-362` publishes `trace` and `inputs` before `staged` (`result`/`gaps`), and `Publication::~Publication()` (`publication.cpp:96-116`) unwinds only files created by this attempt (verified via `st_dev`/`st_ino`) and empty `created_parents_` bottom-up; `publication.cpp:131` guards `if (next == ancestor) break;`. `serving.cpp:375-393` unifies terminal settlement, preserves real pre-revocation `PollMargins` snapshots (`sglang_session.cpp:403-411` `~TerminalState()`), resets `staged`, reseals streams via `Publication::seal()` (`ftruncate` + `before_footer_`), and computes `cleanup_confirmed` from `assets.retire(...) && retired`. |
| **`R1-MF-04`** | **CLOSED** | `src/engine/tools/serving.cpp:58-68, 79-113, 143-153` reads asset bytes once into memory, hashes exact bytes, and parses from that buffer; `src/engine/core/serving/service_times.hpp:18-24` & `service_times.cpp:18-26` retain the immutable `JsonDocument` snapshot for lazy `LegacyCostModel::load(..., *asset_)`. `src/engine/core/contracts/serving.hpp:17` defines `max_dense_pool_units = 16'777'216`, checked before allocation in `contracts/serving.cpp:63-66`, `kv_pool.cpp:82-83, 187-188, 256-257`, and `slot_pool.cpp:15-16` (tested at `stage3_timeline.cpp:1422-1424`). |
| **`R1-MF-05`** | **CLOSED** *(see `R2-NEON-01` & `R2-NEON-05`)* | `src/engine/core/serving/controller/native.cpp:650-738` runs 1-call and multi-call turns through one uniform preflight/commit pipeline (`decode_call`, `qualify_call`, staged `collectives` copy, `transport.wait_context` pairing, `cpu_.preflight`, `ResourceService::prepare` with atomic commit order, `query_admissions_` reservation, local `replies_`, and whole-batch `peer_.fail` on rejection). `tools/serving.cpp:314-321` calls `assets.reset()` only on `done` and `assets.retire("template_gap")` on `gap`. `src/engine/core/serving/controller/worker_protocol.cpp:245` strips `ok: true` replies on `teardown`. `src/python/prologue/integrations/frameworks/sglang/control/broker.py:261-328, 419-425` preflights the whole reply batch before waking ranks, runs `_finish()` inside `try/except`, never delivers `ok: true` replies during `teardown`, and checks `bootstrap`, `ready`, `awaiting`, `collectives.pending`, `transfers.pending`, `messages`, and `stopped` in `prepare_reset()`. |
| **`R1-MF-06`** | **CLOSED** | `src/python/prologue/integrations/frameworks/sglang/control/broker.py:540-568` marks a channel `stopped` only on explicit `"stopped"` or `stop_ranks()`, raising `ProtocolError` on unexpected pipe EOF, sentinel wakeup for an unstopped rank, or non-zero `exitcode` (tested by `stage3.py:564-592`). `src/python/prologue/integrations/frameworks/sglang/control/workers.py:287-315` applies `0.15 s` post-`stop_ranks` grace, `terminate()`, shared `0.25 s` grace, `kill()`, `0.5 s` reap, and raises `RuntimeError` on unexpected non-zero `exitcode` or hung ranks. |
| **`R1-MF-07`** | **CLOSED** | `src/python/prologue/integrations/runtimes/pytorch/control.py:24-26, 156` captures `self.context.get()` for async `isend`/`irecv` waits (while blocking `send`/`recv` consume the post interval). `broker.py:478-482, 587-591` coalesces frozen `protocol{"record":{"kind":"transport.wait_context","ticket":...,"execution":...}}` immediately before closed `transport.wait{"ticket":...}`. `native.cpp:282-295, 686-695` and `cpu_messages.cpp:303-341, 374-380` validate owner/epoch/same-turn adjacency/`operation == post_op + "_wait"` and apply wait-site `execution` (tested in `stage3_timeline.cpp:1224-1273` and `stage3.py:921-1003`). `sglang_contract.json` untouched. |
| **`R1-MF-08`** | **CLOSED** *(regression in real TP ≥ 2 / PP ≥ 2 shutdown tracked as `R2-NEON-01`)* | `src/engine/core/serving/controller/cpu_messages.cpp:459-461` requires `completions_.empty() && messages_.empty()` for `shutdown_ready()`, and `native.cpp:894, 1417` requires `collectives_.exchanges.empty()`. `native.cpp:64-84, 327-389, 411-533, 675-683` enforces same native instance, declared `native_groups_`, consistent `channel_groups_`, `group` members in transport pairing key (`key[5]`) & `transport_route` (while trace preserves 5-field `observed_transport_key`), `transfer` `[src, dst]` direction & ordered group agreement, and `checked_add`/`checked_mul` + transpose validation on `splits.receive`. |
| **`R1-MF-09`** | **CLOSED** | §5.1 integer ordinals preserved. `src/engine/core/serving/resources/service.hpp:76-77` & `service.cpp:56-80, 106-140, 198, 411-435` track server-side `issued_slots_` and single-use `pending_evictions_` grants (pre-validated across the entire `release_pages` batch before consuming any grant) without reconstructing from `slots.current(*slot)`. `src/engine/core/serving/resources/kv_pool.cpp:111-112` requires `prefixes_.borrow_refs(prefix.node) > 0` for non-empty cached prefixes in `prefix_pages()` (returning `ErrorCode::conflict` if unpinned) without implicit pinning. |
| **`R1-MF-10`** | **CLOSED** | `src/engine/core/serving/session.cpp:157-205` + `native.cpp:792` (`if (calls_.empty() && timeline_.ready_now()) return std::nullopt;`) drain all ready same-`t` events and zero-delay descendants to fixed point before publishing `replies_`; `native.cpp:641` charges `timeline_.next_microstep()` on reply-driven turns. `src/engine/core/serving/execution/timeline.hpp/.cpp` completely removes `legacy_retention_` / `legacy_completed_` / `Timeline::retain()`, replaces sentinel `EventOrder{}` with `std::optional<EventOrder>`, and uses explicit `LeaseId`s across `GraphDependencies`, `CpuMessages`, and `NativeController::notices_`. |
| **`R1-MF-11`** | **CLOSED** *(late-same-ns already-committed `pending_` leak tracked as `R2-NEON-02`)* | `src/engine/core/serving/controller/native.cpp:19, 1031-1036, 1336-1351, 1362-1382` verifies `kv_waiting_for_input = 2` (matches `third_party/sglang/python/sglang/srt/disaggregation/base/conn.py:79` `KVPoll.WaitingForInput = 2`), tracks `pd_sending_` transitions to qualify `kv_ready` vs `kv_success` by role and request, and records originating `query` `read.action` + `read.sample` on `PendingRead`. |
| **`R1-MF-12`** | **CLOSED** | `src/engine/core/serving/session.cpp:72-106`, `src/engine/core/templates/expand_action.cpp:119-180`, and `tools/serving.cpp:323-332` route production and tests through one unified deduplicating `scan_gaps` with `requests`, `completed_requests`, `scan_basis`, `scan_visit_bound`, `scan_truncated`, and `remaining_frontier`. `src/engine/core/serving/sglang_session.cpp:39-142` shares `qualify_gap` + `qualify_geometry` across `build()` and `probe()`, failing closed when extent exceeds `allocated_tokens` or required slot/request is missing, and preserving bounded current-cut `context`/`callers`/`continuation` (≤ 1 MiB) in `state_summary["recipe"]`. |
| **`R1-MF-13`** | **CLOSED** | `src/engine/core/serving/execution_inputs.cpp:108-141, 175-201, 232-268, 767-799` replaces `std::getline` with `RecordReader` enforcing `8 MiB` per-record and `256 MiB` aggregate stream caps prior to unbounded allocation, and emits bounded `context_value` and `layout` dictionary records in `prologue.execution_inputs.v2` (tested at `stage3_timeline.cpp:1414-1421` and `stage3.py:985-994`). |
| **`R1-MF-14`** | **CLOSED** | `src/python/prologue/host/workflow/targets.py:56-63, 85-89`, `verification/autonomous/autonomous.py:74-81`, `verification/structure/structure.py:91-102`, and `execution_inputs.cpp:605-629` handle `cost_diagnostic`, `ContractError` (`ALLOWANCE_EXHAUSTED`, `CONTROL_TIMEOUT`), and bounded `rejected_layout` witnesses (verified at `stage3.py:1005-1032`). `host/workflow/prediction.py:32-102, 169-192` and `host/workflow/exploration.py:109-137` launch `prologue serve` with `cached=True` always and maintain a reusable `PredictionSession` per `prediction_worker` slot with LIFO `ExitStack` cleanup and Broker reuse across `done` epochs / retirement on non-`done` (verified at `stage3.py:798-862`). |

### Mandatory Quality & Hygiene Improvements (`R1-SI-01`..`07`)

| ID | Status | Exact File + Line Verification Proof |
|---|---|---|
| **`R1-SI-01`** | **CLOSED** | `src/engine/tools/serving.cpp:39, 199, 251, 527, 545, 559-563, 575` parameterizes `conflict(pointer, detail)` (`"/id"`, `"/op"`, `"/body/job_id"`) and exact quota pointers (`"/body/input/storage_bytes"`, `"/body/input/limits/storage_bytes"`). |
| **`R1-SI-02`** | **CLOSED** | `src/engine/CMakeLists.txt:51-67` & `src/engine/tests/header_audit.cmake:15-17`: `evidence_gaps.{hpp,cpp}` and `expand_action.{hpp,cpp}` live in `core/templates/`; `grep -rn 'core/serving' src/engine/core/templates/` returns 0 matches. |
| **`R1-SI-03`** | **CLOSED** | `grep` across all cleanroom C++ directories returns 0 `without_fields` and 0 `.members().erase(` (`header_audit.cmake:12` enforces mechanically); `src/engine/core/serving/resources/service.cpp:210-289` and `native.cpp:698-728` implement staged typed `ResourceService::prepare` + infallible commit. |
| **`R1-SI-04`** | **CLOSED** | `src/engine/core/serving/controller/native.cpp:52-63, 907-926` maintains precomputed `ingress_ties` suffix minima + `committed_ingress_rounds` cursor for O(1) amortized ingress `PollMargins` evaluation. |
| **`R1-SI-05`** | **CLOSED** | `src/engine/core/contracts/checked_duration.hpp:10-11` documents `ErrorCode::overflow` vs `ErrorCode::integer_overflow`. |
| **`R1-SI-06`** | **CLOSED** | `src/engine/tests/stage3_timeline.cpp:996-1034` exercises randomized multi-page radix splits (`page_size` 2..4, `original_pages` 2..4) against an oracle asserting `split_count > 0 && split_count == expected_splits` (observed `splits=156` default seed, `splits=152` on `PROLOGUE_PBT_SEED=0x33A1`). |
| **`R1-SI-07`** | **CLOSED** | All 6 vectors (a–f) verified in `src/engine/tests/stage3.py`: (a) `L258-264`, (b) `L453-516`, (c) `L564-625`, (d) `L774-786`, (e) `L628-709`, (f) `L864-1033`, `L798-862`, `L407-450`. |

---

## 3. Newly Discovered Findings (`R2-NEON-01`..`05`)

### `R2-NEON-01` (`Must Fix`) — Real Multi-Rank SGLang (`TP >= 2` and `PP >= 2`) Deadlocks at Shutdown (`timeline_stalled`) and Fails `Broker.prepare_reset()` (`control_reset_failed`)

- **Anchors**:
  - `src/python/prologue/integrations/frameworks/sglang/control/requests.py:115-140`
  - `src/python/prologue/integrations/frameworks/sglang/control/broker.py:410-424, 533-538`
  - `src/engine/core/serving/controller/native.cpp:640-649, 865-902, 1102-1106`
  - `src/engine/core/serving/controller/cpu_messages.cpp:444-461`
  - `src/engine/core/serving/session.cpp:166-167`
  - Upstream reference: `third_party/sglang/python/sglang/srt/managers/scheduler_components/request_receiver.py:85-135, 189-196`; `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:103-109, 318-327`
- **Root Cause & Concrete Counterexample**:
  In `R1-MF-08` and `R1-MF-05`, C++ hardened `NativeController::try_shutdown()` (`native.cpp:894`: `if (!cpu_.shutdown_ready() || !collectives_.exchanges.empty()) return false;`) and `CpuMessages::shutdown_ready()` (`cpu_messages.cpp:460`: `return completions_.empty() && messages_.empty();`), while Python hardened `NativeCalls.prepare_reset()` (`broker.py:422-424`: rejects any non-empty `awaiting`, `collectives.pending`, `transfers.pending`, or `len(self.stopped) != len(self.connections)`, with `stop_ranks()` at `L410-417` stopping ONLY ranks in `self.awaiting` on `idle`/`input` with `waiting is True`). However, `NativeRequestReceiver.recv_requests()` (`requests.py:115-140`) was never updated to match, causing **every real TP ≥ 2 and PP ≥ 2 SGLang simulation** to fail at drained shutdown:
  1. **Trace A — TP = 2 (`tp_size = 2, pp_size = 1`)**:
     - After all requests complete and `on_idle()` runs (`scheduler.py:374`, `flow.py:57-61` sets `calls.started = False` on both ranks), the next `NativeRequestReceiver.recv_requests()` runs:
       - Rank 0 (`pp_rank=0, tp_rank=0`) executes `requests.py:123`: `scheduler.peer.call("idle", waiting=True)` and blocks.
       - Rank 1 (`pp_rank=0, tp_rank=1`) executes `requests.py:125`: `scheduler.peer.send({"kind": "idle", "waiting": False})`.
     - C++ `handle_message()` (`native.cpp:1102-1106`) calls `reach_idle("instance/1", id, false)` and `reply(id, nullptr)`. `receive_call()` (`native.cpp:640-648`) flushes `reply(id, unit)` to Broker, which wakes Rank 1 (`broker.py:529`). Because Rank 1 is running, `quiescent()` (`broker.py:533-538`) is `False`, so Broker returns `progress="waiting"`, causing C++ (`native.cpp:647-648`) to loop in `await_progress` rather than calling `try_shutdown()`.
     - Woken Rank 1 enters `requests.py:140` (`self.receiver.recv_requests()`) → `request_receiver.py:190` (`broadcast_pyobj`) → `common.py:1476` (`dist.broadcast`) → `CpuCollectives.broadcast` (`pytorch/control.py:105-117`), sending `collective_post` (`op="collective"`, `operation="broadcast"`, `group=[0, 1]`) to C++ and blocking in `collective_wait` (`world.collectives.pending`). Rank 0 is parked on `idle{waiting: True}` and will never broadcast.
     - Broker now reports `quiescent`. C++ enters `try_shutdown()` (`native.cpp:894`): `!collectives_.exchanges.empty()` is **true** → returns `false` → `ServingSession::run()` (`session.cpp:166-167`) terminates with **`ErrorCode::timeline_stalled` (`"no_progress_cycle"`)**.
     - Even if `try_shutdown()` returned `true`, `NativeCalls.prepare_reset()` (`broker.py:410-424`) does not stop Rank 1 (parked in `self.collectives.pending`, not `self.awaiting`), failing with `ProtocolError` → **`control_reset_failed`**.
  2. **Trace B — PP = 2 (`tp_size = 1, pp_size = 2`, regular or PD)**:
     - First, non-ingress Rank 1 (`pp_rank=1, tp_rank=0`) executes `requests.py:125` (`idle{waiting: False}`), wakes, and enters `request_receiver.py:125` (`point_to_point_pyobj` → `common.py:1536` `dist.irecv` + `work.wait()`, `in_flow=False`), inserting an unpaired receiver into `cpu_.messages_` and `world.transfers.pending` → `cpu_.shutdown_ready()` returns `false` (`timeline_stalled`), and `prepare_reset()` fails (`control_reset_failed`).
     - Second, even if Rank 1 parked on `idle{waiting: True}`, upstream `event_loop_pp` (`scheduler_pp_mixin.py:103-109`) and `event_loop_pp_disagg_{prefill,decode}` (`scheduler_pp_mixin.py:318-327, 359-364`) post `async_send=True` `isend` handles (`self.send_req_work`, plus local variables `send_bootstrapped_work`, `send_transfer_work`, `send_retract_work`, `send_prealloc_work`) on the last slot `mb_id = pp_loop_size - 1` of the idle round and do **not** call `_pp_commit_comm_work(...)` until the **next** round *after* `recv_requests()`. Thus when `pp_rank == 0` parks on `idle{waiting: True}`, its sender `endpoint->consumed` is still `false` in `cpu_.messages_` (`cpu_messages.cpp:446`) and `world.transfers.pending` (`control_calls.py:124`) even though `pp_rank == 1` already received and consumed the payload → `cpu_.shutdown_ready()` still returns `false` (`timeline_stalled`) and `prepare_reset()` still fails on `transfers.pending` (`control_reset_failed`)!
  - *(Why `stage3.py` missed this: the only multi-rank test, `condition_round_trip` at `stage3.py:953-975`, is a synthetic `rank_pipes` fixture where both ranks directly loop on `idle{waiting: True}` without running `NativeRequestReceiver` or `event_loop_pp`.)*
- **Minimal Clean Fix (preserves `R1-MF-08` and `R1-MF-05` 100% strictly)**:
  1. In `src/python/prologue/integrations/runtimes/pytorch/control.py` (`CpuPointToPoint.post`), record async (`isend`) `MetadataWork` handles posted while `not execution["in_flow"]` in a lightweight pending list on `CpuPointToPoint` (dropping entries once `work.finished` becomes `True`). Note that `MetadataWork.wait()` (`pytorch/control.py:22`) is **already idempotent** (`if self.handle is not None and not self.finished: ... self.finished = True`).
  2. In `src/python/prologue/integrations/frameworks/sglang/control/requests.py:115-126`, when `idle` and `not scheduler.calls.started`:
     - Drain any recorded `in_flow=False` pending `isend` `MetadataWork` handles (`work.wait()`, completing the sender side of the idle round's already-received PP forwards so `cpu_.messages_` and `world.transfers.pending` become completely empty; upstream's later `_pp_commit_comm_work` is a safe no-op via `work.finished`).
     - Park **every** rank (both ingress and non-ingress `tp_rank > 0` / `pp_rank > 0`) on `scheduler.peer.call("idle", waiting=True)` instead of `idle{waiting: False}`! (`NativeController::release_idle` at `native.cpp:772-786` already wakes every rank in `instance` parked on `idle{waiting: True}` when a future arrival arrives, and `try_shutdown()` at `native.cpp:885-891` already releases early-idle ranks if another peer needs an extra draining round.)
  3. Keep `inbox.waiting = True` / non-ingress `idle{waiting: False}` only while `scheduler.calls.started` is `True` (between arrivals when `completed_ < requests_`).
  4. Add deterministic multi-rank TP=2 and PP=2 shutdown + `reset` regression vectors in `stage3.py` exercising real `NativeRequestReceiver` / `CpuCollectives` / `CpuPointToPoint`!

---

### `R2-NEON-02` (`Must Fix`) — `PollMargins::poll()` Traps Already-Committed Late-Same-ns Candidates in `pending_`, Corrupting `terminal_pending_count`

- **Anchors**:
  - `src/engine/core/serving/execution/poll_margins.cpp:42-73`
  - `src/engine/core/serving/execution/timeline.cpp:176-183`
  - `src/engine/core/serving/controller/native.cpp:1336-1382`
- **Root Cause & Concrete Counterexample**:
  Spec C4 (*Late Same-Nanosecond Callback Exclusion*) requires:
  > *"If a poll misses at `(t, microstep k)` and its retained candidate later commits at `(t, microstep k' > k)`, remove it from unresolved retained candidates (so it is NOT counted in `terminal_pending_count`), and exclude its arithmetic `0` from `ready_min_nonnegative`, `miss_max_negative`, and `exact_ties`."*

  Trace the real PD serving path:
  1. At `(t = 100, microstep = 0)`, a PD `query` action completes on `prefill/0`. `NativeController::finish()` (`native.cpp:1336`) stores `PendingRead{..., sample = PollPosition{100, 0}, ...}` and buffers the `query` reply.
  2. Flushing that reply increments `timeline_.microstep()` to `1` (`native.cpp:641`).
  3. Before `prefill/0`'s `read_result` arrives (still at `t = 100, microstep = 1`), the peer resolves the zero-delay `completion_notice` (`kv_ready` or `kv_success`), which `Timeline::advance()` completes at `PollPosition{100, 1}` (calling `poll_margins_->complete(event, {100, 1})`, which is a no-op because `event` has no watch yet).
  4. When `prefill/0`'s `read_result` arrives at `(t = 100, microstep = 2)`:
     - `read_boundary()` succeeds (`timeline_.now_ns() == read.sample.ns == 100`).
     - `track_pd_poll()` (`native.cpp:1375-1380`) calls `timeline_.readiness(event, PollGate::pd_ready, key)`.
     - `Timeline::readiness()` (`timeline.cpp:180`) sees `slot->event->completed_ns` is **already populated**, so it returns `PollPosition{100, 1}` **without** calling `poll_margins_->watch(...)`.
     - `margins->poll(PollGate::pd_ready, PollMode::any, action_id, /*at=*/{100, 0}, candidates)` runs:
       - `poll_margins.cpp:43`: `*candidate.committed <= at` (`{100, 1} <= {100, 0}`) is `false`.
       - `poll_margins.cpp:49-52`: selects `target = &candidate` (`protocol_next == true`).
       - `poll_margins.cpp:64-70`: inserts `target->readiness_id` into **`pending_[pd_ready]`** even though `target->committed` is ALREADY committed!
  5. Because `event` already completed at step 3 and `watch()` was never registered, `PollMargins::commit()` will **never** be called for `key`. The already-committed candidate remains permanently trapped in `pending_[pd_ready]`, inflating `terminal_pending_count` by 1 in the terminal `poll_margins` snapshot.
  - *(Why `stage3_timeline.cpp:1297-1301, 1760-1762` missed this: both tests passed a future `PollPosition{at.ns, > at.microstep}` and then manually called `margins.commit(...)` afterward, which `Timeline::readiness()` never does for an already-completed event!)*
- **Minimal Clean Fix**:
  1. In `src/engine/core/serving/execution/poll_margins.cpp:64-70`, enforce the `PollCandidate::committed` invariant directly: when `!ready && target`:
     - If `!target->committed`, retain in `pending_[index]` as today.
     - If `target->committed` is already populated, do **not** insert into `pending_[index]` (and erase any stale entry if present): if `target->committed->ns > at.ns`, compute `checked_sub(at.ns, target->committed->ns, "/poll_margins/margin_ns")` and update `summary.miss_max_negative`; if `target->committed->ns == at.ns`, exclude its arithmetic `0` without retaining it.
  2. Update `stage3_timeline.cpp:1758-1762` (`poll_oracle`) so `observed` only carries `commit_times[gate][id]` (truly committed positions), and add a deterministic vector in `poll_vectors()` that completes `event` at `{0, 1}`, calls `timeline.readiness(event, PollGate::pd_ready, "late_pd")` followed by `margins.poll(..., {0, 0}, ...)`, and asserts `margins.snapshot()[2] == GateMargins{.poll_count = 1}` (`terminal_pending_count == 0`).

---

### `R2-NEON-03` (`Must Fix`) — Pre-`hello` Epoch-1 `assets.retire()` / `assets.reset()` Sends Malformed `job_id: ""` Turn, Crashing Fresh `Broker` and Reporting False `cleanup_confirmed: false`

- **Anchors**:
  - `src/engine/tools/serving.cpp:155-180, 292-301, 315, 379`
  - `src/engine/core/serving/controller/worker_protocol.cpp:160-178, 231-247`
  - `src/python/prologue/integrations/frameworks/sglang/control/broker.py:69, 352-354`
- **Root Cause & Concrete Counterexample**:
  1. `run_simulation()` (`tools/serving.cpp:292`) calls `assets.broker(job.broker, cancel_fd)` **before** `sglang::simulate()` validates the task (`sglang_session.cpp:167-380`), checks `stop.stop_requested()` (`sglang_session.cpp:211`), or issues `peer_.hello(...)`. On a fresh connection, `WorkerProtocol` holds `job_ == ""`, `epoch_ == 1`, `turn_ == 0`, while the newly accepted Python `Broker` has `self.epoch is None`.
  2. If `sglang::simulate()` is cancelled at `sglang_session.cpp:211` or fails task/cost/measured validation before `hello()`, terminal settlement (`serving.cpp:379`) calls `assets.retire(reason)` → `worker_->teardown(reason)` (`worker_protocol.cpp:244-246`), which sends:
     ```json
     {"v":2,"job_id":"","world_epoch":1,"turn":1,"kind":"turn","body":{"command":{"op":"teardown","reason":"cancelled"},"replies":[]}}
     ```
  3. Python `Broker.run()` rejects `text("")` at `broker.py:69` (`ProtocolError("expected non-empty string")`) AND would also reject `op != "hello"` at `broker.py:352-354` (`self.epoch is None`). The Broker exits non-zero with an unhandled `ProtocolError` and drops the socket without acknowledging `teardown`.
  4. `WorkerProtocol::teardown()` returns `ErrorCode::io`, so `assets.retire()` returns `false`, causing `run_simulation()` to report `status: "cancelled", cleanup_confirmed: false` even though no Worker world was ever started — while crashing a healthy Broker process.
  5. Likewise, if a zero-participant task (`instances: []`) supplies a non-empty `broker_socket`, `sglang::simulate()` succeeds without calling `hello()`, and `serving.cpp:315` calls `assets.reset()` with `job_ == ""`, crashing the Broker identically and failing the valid job with `ErrorCode::io`.
- **Minimal Clean Fix**:
  1. In `WorkerProtocol` (`worker_protocol.hpp/.cpp`), track `bool handshaked_ = false;` (set `true` inside `hello()` before sending the `hello` frame; stays `true` across `reset()`). If `!handshaked_`, `teardown()` and `reset()` return `{}` immediately without sending a frame — letting `worker_.reset()` close the idle pre-`hello` UDS cleanly so `Broker.run()` hits `except (EOFError, ConnectionError): return` (`broker.py:370-371`) and exits 0, yielding honest `cleanup_confirmed: true`.
  2. In `tools/serving.cpp:292`, avoid connecting `assets.broker(...)` when the task's `instances` array is empty (or defer broker connection until after `sglang::simulate` parses/validates the task). Add a deterministic test in `stage3.py` cancelling/failing a `simulate` job pre-`hello` and verifying Broker exits cleanly with `cleanup_confirmed: true`.

---

### `R2-NEON-04` (`Should Improve`) — Cancelled `expand_action` Retires an Unrelated Warm Idle Simulation `Broker`

- **Anchors**: `src/engine/tools/serving.cpp:400-404`
- **Trace**:
  If a resident engine holds a warm idle `Broker` (`assets.worker_`, `epoch = 2`) from a prior completed `simulate` job and a subsequent stateless `expand_action` job is cancelled during library loading/instantiation, `run_job()` (`serving.cpp:403`) executes:
  ```cpp
  completed = interrupted(cancelled().error(), Json::array(), std::nullopt, assets.retire("cancelled"));
  ```
  Because `expand_action` never touches `assets.worker_`, this gratuitously tears down the unrelated warm simulation Broker, adds up to 1 s teardown latency to `expand_action` cancellation, and can falsely report `cleanup_confirmed: false` for a stateless expansion job.
- **Minimal Clean Fix**: Pass `true` directly for `cleanup_confirmed` at `tools/serving.cpp:403` without calling `assets.retire("cancelled")`.

---

### `R2-NEON-05` (`Should Improve`) — `NativeController::qualify_call()` Omits `wake` During `priming_`, Allowing Partial Pool Mutation Before Failure

- **Anchors**: `src/engine/core/serving/controller/native.cpp:170-194, 549-551, 1138`
- **Trace**:
  During `priming_ == true`, `qualify_call()` (`native.cpp:550`) rejects `action`, `describe`, `stopped`, and `completion_notice`, but omits `wake` (which only checks `instances_.contains(...)` at `L576-580`). A coalesced priming turn `[resource(state_slots.declare), wake({groups: ["instance/0"]})]` therefore passes `qualify_call()`, commits the `resource` call into `KvPool`/`SlotPool` at `L706-718`, and only fails later when `initialize()` (`L190`) dispatches `wake` to `resource_call()` (`L1138`, `!call.resource`). While job failure aborts priming immediately, this violates whole-turn preflight purity (`R1-MF-05`).
- **Minimal Clean Fix**: Add `|| kind == "wake"` to `native.cpp:550` (or replace the blocklist with an explicit priming allowlist matching `initialize()` lines `170-194`: `ready`, `idle`, `input`, `clock`, `protocol`, `collective`, `transport.post`, `transport.wait`, `transport.wait_context`, and `call.operation == "resource"`).
