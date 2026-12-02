# Stage 3 Round 2 Authoritative Rulings & Surgical Closure Spec (`rulings-r2.md`)

**Synthesized From**: `review-r2-{neon,carbon,sol}.md` (Round 2 full-code independent reviews).  
All 21 Round 1 items were verified closed at root cause except for the localized edge cases below (`R2-MF-01`..`06` and `R2-SI-01`). Close **100%** of these items cleanly so Round 3 3-way review achieves **unanimous `0 Must Fix, 0 Should Improve`**.

---

## 1. Mandatory Fixes (`R2-MF-01` .. `R2-MF-06`)

### `R2-MF-01` (`R2-NEON-01`, `R2-CARBON-01`, `Sol-R2#2`) — Multi-Rank (`TP > 1`, `PP > 1`) & Disaggregated (`PD`) Post-Drain Idle, Async PP Send Drain & Rank-Verified `reset`
1. **Park All Ranks on `idle(waiting=True)` When `not scheduler.calls.started` (`sglang/control/requests.py:115-126`)**:
   - When `idle` is `True` and `not scheduler.calls.started`, have **every** rank (both `(pp_rank == 0, tp_rank == 0)` and non-leader `tp_rank > 0` / `pp_rank > 0`) call `scheduler.peer.call("idle", waiting=True)` so non-leader ranks never post an unpaired post-drain `broadcast_pyobj` into `collectives_.exchanges` or post-drain `irecv` into `CpuMessages::messages_`. Keep `idle{waiting: False}` only when `scheduler.calls.started` is `True` (mid-job between arrivals).
2. **Drain Out-of-Flow Async PP `isend` Handles Before Idle Park (`pytorch/control.py`, `sglang/control/requests.py` / `scheduler.py`)**:
   - Track unfinished out-of-flow (`not execution["in_flow"]`) async `MetadataWork` sender handles in `CpuPointToPoint` (`pytorch/control.py`), and call `work.wait()` on them when `idle` and `not scheduler.calls.started` before parking on `idle(waiting=True)` (completing the sender side of the final PP microbatch whose receiver already consumed the payload; `MetadataWork.wait()` is idempotent via `self.finished = True`).
3. **Drain PD `"consumed"` Packets & Confirm Rank-Local PP/PD Drain Before `reset` (`sglang/control/{pd,requests,scheduler,workers,broker}.py`)**:
   - Call `if scheduler.pd is not None: scheduler.pd.exchange()` in `NativeRequestReceiver.recv_requests()` / `NativeScheduler.on_idle()` before parking on `idle(waiting=True)` and upon waking so `Prefill` consumes `Decode`'s `"consumed"` packet (`world.messages` and `pd.published` empty).
   - When `stop_ranks()` stops parked ranks during `prepare_reset()`, require each rank's explicit `"stopped"` reply (awaited with bounded deadline before marking stopped!) to confirm that rank-local PP/PD state (`disagg_prefill_inflight_queue`, `pd.published` / pending transfers, pending PP comm handles) is empty — rejecting `reset` with `control_reset_failed` in the old epoch if any rank fails to confirm clean stop!

### `R2-MF-02` (`R2-NEON-02`, `R2-CARBON-02`, `Sol-R2#3`) — `PollMargins` Already-Committed Late-Same-ns Candidate Handling, `PollGate::completed` Query Action/Sample & PD Candidate Registration Bound
1. **`PollMargins::poll()` Already-Committed Invariant (`core/serving/execution/poll_margins.cpp:42-73`)**:
   - When `!ready && target`: if `target->committed` is ALREADY populated, do **NOT** insert into `pending_[index]` (and erase any stale entry if present)! If `target->committed->ns > at.ns`, compute `checked_sub(at.ns, target->committed->ns, ...)` and update `summary.miss_max_negative`; if `target->committed->ns == at.ns` (`target->committed->microstep > at.microstep`), exclude its arithmetic `0` without retaining in `pending_[index]` so `terminal_pending_count` is never inflated!
2. **`PollGate::completed` Uses Originating `query` Action & Sample (`core/serving/controller/native.cpp:1053-1060`)**:
   - In `NativeController::handle_message` (`kind == "completed"`), pass `wire_ordinal(pending.action)` and `pending.sample` (`const auto & pending = pending_reads_.at(name);`) to `margins->poll(PollGate::completed, PollMode::all, ...)` instead of `wire_ordinal(identity)` and `{now_ns, timeline_.microstep()}`.
3. **PD Candidate Registration Bound & Explicit Transition (`native.cpp:1021, 1336-1382`, `sglang/control/pd.py:262`)**:
   - Record each notice's registration `PollPosition` (`{now_ns, timeline_.microstep()}`) when registered in `notices_`, and exclude any notice with `registered_at > read.sample` from `track_pd_poll`'s candidate list (`spec.md` §1 C4: events registered after the poll sample are outside its candidate set!). Also ensure the native PD poll explicitly identifies or unambiguously binds the transition tested (`kv_ready` vs `kv_success`) rather than fragile inference from prior results.

### `R2-MF-03` (`R2-NEON-03`, `R2-NEON-04`) — Pre-`hello` Epoch-1 `WorkerProtocol` Guard & `expand_action` Cancel Isolation
1. Track `bool handshaked_ = false` in `WorkerProtocol` (`worker_protocol.hpp/.cpp`, set `true` on `hello()`, preserved across `reset()`). When `!handshaked_`, `teardown()` and `reset()` return `{}` without sending a `job_id: ""` turn, letting `worker_.reset()` close the idle pre-`hello` socket cleanly (`cleanup_confirmed == true`, Broker exits `0`). Defer `assets.broker(...)` until after task validation when `task.instances` is non-empty.
2. In `tools/serving.cpp:400-404`, when cancelling a stateless `expand_action` job, pass `true` for `cleanup_confirmed` **without** calling `assets.retire("cancelled")` so an unrelated warm simulation Broker is never torn down!

### `R2-MF-04` (`Sol-R2#1`, `R2-NEON-05`, `Sol-R2` `R1-MF-10`) — Complete Whole-Turn Qualification (Adapter Condition, Non-Self Observation, Priming Allowlist & Priming Same-ns Budget)
1. **Action Condition & Observation Preflight (`native.cpp`, `adapters/sglang/templates.cpp`)**:
   - Validate SGLang action `condition` / work / parameter schema (`sglang` adapter action qualification) AND `completed` non-self-observation (`producer != boundary`) **inside `qualify_call()` during whole-turn preflight** before committing any `ResourceService`, `collectives_`, or trace state!
2. **Explicit Priming Allowlist (`native.cpp:549-555`)**:
   - Replace the priming blocklist with an explicit allowlist matching `initialize()` (`ready`, `idle`, `input`, `clock`, `protocol`, `collective`, `transport.post`, `transport.wait`, and `call.operation == "resource"` — rejecting `wake`, `action`, `describe`, `stopped`, `completion_notice`, `action_values`, `read_result`, `completed`, `observed_completion` during priming before any pool commit!).
3. **Priming Same-ns RPC Budget (`native.cpp:638`)**:
   - Remove the `!priming_` exemption on `timeline_.next_microstep()` so unbounded same-timestamp `clock` / RPC loops during priming also charge `max_same_ns_events` and terminate cleanly with `timeline_stalled`!

### `R2-MF-05` (`Sol-R2` `R1-MF-08`, `Sol-R2#4`, `Sol-R2#5`) — Declared Group/Operation Authority, Strict `qualify_geometry` + Measured Scanner Bindings, & Full-Range `ExecutionInputs` Round-Trip
1. **Declared Communication Group & Operation Authority (`native.cpp`)**:
   - Validate `collective` `(group, operation)` and `transport.post` `(channel, group, source, target)` against the instance's declared parallel groups / roles (`tp`, `pp`, `dp`, `ep`, `world`, PD transfer routes) from the task/environment & `sglang_contract.json`, rejecting undeclared rank subsets or unauthorized operations/channels for that group!
2. **Strict `qualify_geometry` & Measured Scanner Bindings (`sglang_session.cpp:70-120`, `session.cpp:64-106`)**:
   - Never skip live pool validation when `page_table_geometry` is already non-empty: always verify every referenced request, exact `slot == resident.slot->slot` ordinal, and `allocated_tokens` extent against live `KvPool` state!
   - When `scan_gaps` probes queued frontier candidates in `measured` mode, supply the candidate's measured bindings consistently (matching `build()`), or restrict measured-mode frontier probing to candidates whose measured step bindings are uniquely aligned without mutating the live cursor.
3. **`ExecutionInputs` Dictionary Record Bound & Escaped Monolithic Key Detection (`execution_inputs.cpp:108, 232, 270, 777`)**:
   - Allow `context_value` and `layout` dictionary JSONL records up to `max_json_bytes` (`64 MiB`, keeping non-dictionary step records at `<= 8 MiB` and total stream at `<= 256 MiB`) so every valid `<= 64 MiB` monolithic measured input round-trips through `prologue.execution_inputs.v2`.
   - Detect monolithic JSON vs `prologue.execution_inputs.v2` JSONL via parsed `yyjson` root fields (`schema_version` / `"kind"` vs `"actors"`), even when the first line exceeds `8 MiB` or uses escaped JSON keys like `"act\u006frs"`.

### `R2-MF-06` (`Sol-R2` `R1-MF-02`, `R1-MF-06`, `Sol-R2#6`, `R2-CARBON-03`, `R2-CARBON-05`) — Strict Python `ResidentClient` Schema, Warm Broker `require_control`, Orphan Container Sweep, Crash Detail & `Publication::seal`
1. **Python `ResidentClient` Strict Decoder (`common/control_peer.py:280-405`)**:
   - Enforce strictly increasing canonical role order `("result", "trace", "execution_inputs", "gaps")` on `simulate.outputs` (and `("trace", "execution_inputs")` on `partial_outputs`), exact canonical gate order `["input", "completed", "pd_ready"]` on `poll_margins.by_gate`, `pending_count >= 1` on non-null `miss_max_negative`, 64-lowercase-hex `layout_id` on `expand_action`, and exact closed 9-key `StructuralGap.body` (`{abi_id, action_kind, branch_tag_hint, role, topology, member_lengths_vector, page_table_geometry, mask_kind, state_summary}`) / 4-key `CostGap.body`!
2. **Rank Crash Detail Propagation (`sglang/control/broker.py`)**:
   - When a rank crashes post-priming (`EOFError` / non-zero `exitcode`) during an active Worker turn (`advance` / `await_progress`), propagate the rank crash detail via a structured Worker failure / diagnostic frame (or stderr/detail bridge) before closing so Management's diagnostic preserves rank crash context rather than an opaque socket EOF when possible.
3. **Warm Broker `require_control` Check (`host/workflow/prediction.py:90`) & Orphan Container Sweep (`host/workflow/exploration.py:103`)**:
   - Call `self.task.require_control(image)` **before** reusing a warm `session.broker` in `PredictionSession` (so a target with incompatible observed worker revisions fails closed just like cold launch!).
   - At the start of `ExplorationTask.explore()` (inside `file_lock(self.root / ".lock")` before creating `PredictionSession`s), sweep `for ledger in self.root.glob("targets/*/attempts/*/containers.json"): ResidentPrediction.recover(ledger.parent)` and also record/clean session-level persistent container names so crashed multi-target runs never orphan Docker containers!
4. **`Publication::seal` State Reset (`tools/publication.cpp:202`)**:
   - Set `prepared_ = false;` before `::ftruncate` in `Publication::seal`.

---

## 2. Mandatory Regression Coverage (`R2-SI-01`)

Add fast, deterministic CPU-only tests in `tests/stage3_timeline.cpp` and `tests/stage3.py` (keeping 7/7 parallel CTest `< 2.0 s` on both Python 3.12.3 and Python 3.11.15!):
1. **Multi-Rank & PD Drain + Reset (`stage3.py`)**: `TP=2`, `PP=2` (with out-of-flow async `MetadataWork` `isend`), and `PD` (`consumed` ack) post-drain idle -> `done` -> `reset(next_epoch=2)` -> second job `done`!
2. **`PollMargins` Already-Committed Late-Same-ns & `PollGate::completed` (`stage3_timeline.cpp` & `stage3.py`)**:
   - Complete event at `{0, 1}`, query `timeline.readiness` + `margins.poll` at `{0, 0}`, assert `terminal_pending_count == 0` and `exact_ties == 0`;
   - Drive `NativeController` `"action": "query"` -> `"completed"` with `poll_margins=True`, asserting `by_gate[1]["ready_min_nonnegative"]["poll_action_id"] == query_action_id` (not Worker call `seq`) and late intervening-microstep completion excluded.
3. **Pre-`hello` Cancel & `expand_action` Cancel Broker Isolation (`stage3.py`)**: Cancel/fail pre-`hello` `simulate` (`cleanup_confirmed == True`, fresh Broker stays healthy) and cancel `expand_action` while warm simulation Broker stays alive for next `simulate` epoch.
4. **Whole-Turn Action Condition / Priming `wake` Rollback & Remaining-Quota Check (`stage3.py`)**: `[resource(allocate/declare), action(missing condition.owner)]` and priming `[resource, wake]` leave pool state 100% unchanged; multi-output quota test verifies `result_bytes <= budget.remaining()` after early trace writes before a final trace write exceeds quota (`not result_path.exists()`).
5. **Strict `ResidentClient` Rejections (`stage3.py`)**: Reject out-of-order `outputs`, out-of-order `by_gate`, `miss_max_negative.pending_count == 0`, non-hex `layout_id`, and `StructuralGap` with `body: {}`.
