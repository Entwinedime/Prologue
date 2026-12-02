# Stage 3 Phase 2 Cross-Critique & Architecture Reconciliation (`critique-by-carbon.md`)

**Reviewer**: `p-carb-s3` (Protocol, Invariant & Verification Planner)  
**Inputs Audited**: `plan-neon.md`, `plan-carbon.md`, `plan-sol.md` verified directly against `global-blueprint.md` (Ch.5 §5.1–§5.5, §2.1, §2.2, §7.5), `src/shared/sglang_contract.json`, and repository source at `2ff6b63`.

---

## Executive Summary of Plan Strengths & Caught Defects

| Plan | Key Unique Catches to Preserve in Final Master Plan | Must-Fix Divergences / Bugs Caught Against Spec & Repo |
| :--- | :--- | :--- |
| **`plan-sol.md`** | 1. Exact `global-blueprint.md` §5.1 wire field names (`hello`, `simulate.result.outputs` array with `role`, `turn`/`reply` Worker envelope).<br>2. Worker startup/epoch bootstrap via frozen `rank_call` opcode `ready` (preserving `sglang_contract.json` 100% untouched).<br>3. `256 B` management `max_frame` floor enabling natural `N` vs `N-1` inline overflow tests.<br>4. Late same-ns microstep visibility-miss exclusion from `miss_max_negative` and `exact_ties`.<br>5. Nested `{kind, action_id, reason, body}` `EvidenceGap` shape (§5.5 L816) + `prologue.execution_inputs.v2` streaming JSONL witness + `/dev/shm` scratch for high-level `--storage-bytes 0`.<br>6. `service_model.cpp:56` dependency on `read_nonnegative_integer` in `core/legacy/serving_io.cpp` + 4-Wave always-green CTest sequence. | 1. Uses `std::jthread` + cross-thread wakeup/locking where a multi-FD single-threaded `poll()` mux achieves identical multi-client `hello` & non-owner `cancel_job` handling with zero race surface.<br>2. Uses `--management-socket` instead of Prologue's `--socket` listener flag convention (`sglang/control/entry.py`).<br>3. Encodes single-op `resource.args.operation` as string `"unit"` instead of §5.1's strict `{"type":"unit","value":null}`.<br>4. Declares lane tails "never pin an event" without recording `trace_event_id` for `verification/structure/stream_queues.py:82` after `EventSlot` recycling.<br>5. Proposes switching `verification/structure/local_graphs.py` in Stage 3 (scheduled for Stage 6 in §2.2 L508). |
| **`plan-neon.md`** | 1. Concrete RAII `FramedUdsPeer` (works identically on named UDS and `socketpair` in C++ unit/PBT tests; eliminates single-adapter virtual `ControlPeer` shell per Law 7).<br>2. Compiler hardening flags (`-fstack-protector-strong -ftrivial-auto-var-init=zero`) + exception-ban check inside `header_audit.cmake`.<br>3. Clean `prologue_serving` vs `prologue_performance_legacy` CMake split.<br>4. Explicit 9-kind `LeaseRegistry` covering dual `PendingReturn` leases (`returned` & `caller_returned`) and `UnconsumedObservation` + `ObservationProducer`. | 1. Invents CLI verb `prologue daemon` + `prologue simulate` + `prologue expand-action` instead of keeping `prologue serve` + `instantiate` + `execute` (§2.1 L177, §5.1 L759).<br>2. Single-client `poll_with_control(int control_fd)` misses `listener_fd`, blocking multi-client `hello` and non-owner `cancel_job` checks while a job runs (§5.1 L745).<br>3. `simulate.input` adds non-spec `timeout_ms` and `null`-valued `outputs` keys; `simulate.result` uses a map for `outputs` and omits `now_ns` & `gap_count` (§5.1 L756).<br>4. Flattens `StructuralGap` fields (missing `body: {...}`, §5.5 L816) and emits `status: "gap", gaps: []` on modeled cost misses instead of §7.5's `Diagnostic` error.<br>5. `StreamFrontier` lease never releases when a stream goes idle after completion; Wave 3 breaks Stage 1/2 CTests until Wave 4. |
| **`plan-carbon.md`** | 1. `CompletedFrontier{completed_ns, trace_event_id}` scalar tail replacement: releases `EventSlot` leases immediately upon event completion (`O(in-flight)` memory) while preserving exact `trace_event_id` signal edges for `stream_queues.py:82–88`.<br>2. Non-root Docker `--user uid:gid` (`-e HOME=/tmp`) alignment in `prediction.py` so `SO_PEERCRED` (`cred.uid == geteuid()`) holds strictly under rootful Docker.<br>3. $O(1)$-per-target deferred miss algebra $\max_i(t_{\text{poll},i} - t_{\text{ready}}) = (\max_i t_{\text{poll},i}) - t_{\text{ready}}$.<br>4. Preserves legacy `WorkCosts` gap JSON for `Replenishment` / `CostRequirements.gap()` without fabricating Stage 5 `CostGap` wire objects. | 1. **Major wire drift in Phase 1**: Management `hello` used `{client, abi_id}` / `"result"` instead of §5.1 L745–749 `{role, nonce, max_frame}` / `"body"` + `engine_sha256`; `Diagnostic` used `"message"` instead of `"detail"`; Worker envelope put opcodes in `kind` instead of `kind ∈ {"turn", "reply"}`.<br>2. Simplified `PollMargins` extrema to `int \| null` scalars instead of §5.4 L809's `by_gate` + 7-field `MarginWitness` object.<br>3. Flattened `StructuralGap` (`body` wrapper missing) and omitted `outputs.execution_inputs_path`.<br>4. Returned `std::span<const T>` on `CoarseGraph` accessors—which breaks existing `.at()` call sites (`templates.cpp:81`, `commands.cpp:197`) under GCC 13 `-std=c++23` (`span::at` is C++26-only!)—and missed `service_model.cpp:56`'s call to `read_nonnegative_integer` in `serving_io.cpp`. |

---

## Resolution of C1–C7

### C1 — Resident Daemon Execution Model & Canonical CLI Verb

1. **Execution Model — Single-Threaded Multi-FD `poll()` Multiplexer (`ManagementMux`)**:
   - **Comparison**:
     - `p-neon` and `p-carb` polled only `[worker_fd, active_mgmt_fd]`, leaving `listener_fd` unpolled while a job ran—which fails `global-blueprint.md` §5.1 L745 (*"非所有者操作拒绝"*: a second client must be able to connect, complete `hello`, and have non-owner `cancel_job` / `shutdown` or concurrent `run_job` deterministically rejected while Job A is active).
     - `p-sol` solved multi-client responsiveness via a `std::jthread` job worker + `std::stop_token` + wakeup pipe, at the cost of cross-thread synchronization around `ResidentAssets`, `Broker` socket handoff, and `running -> cancelling -> finished` transitions. Note also that even a `std::jthread` only halts pure-CPU execution at cooperative commit boundaries (`plan-sol.md` L192).
   - **Locked Design**: Extend the **single-threaded `poll()` multiplexer** into a concrete `ManagementMux` owning `listener_fd` + bounded `std::vector<ClientConnection> clients_` (tracking `conn_id`, `hello_done`, `last_request_id`, partial non-blocking frame buffer).
     - During Worker waits (`advance` / `await_progress` / `reset` / `teardown`), `poll()` watches `{worker_fd, listener_fd, clients_[i].fd...}` simultaneously (`0 ms` wakeup latency).
     - During pure-CPU `Timeline::drain` (`measured`/`nominal` loops), `expand_action`, and `Publication` writes, a lightweight `mux.poll_nonblocking()` (`poll(..., /*timeout=*/0)`) runs every `K = 64` committed events (`~20 µs` interval) and before every `Publication` chunk/commit.
     - New clients are `accept4`'d (`SO_PEERCRED` checked), their `hello` is answered immediately, concurrent `run_job` returns `Diagnostic{ErrorCode::conflict}`, non-owner `cancel_job` / `shutdown` (`client.conn_id != active_job.owner_conn_id`) returns `Diagnostic{ErrorCode::conflict}`, and owner `cancel_job` / `shutdown` / `EOF` sets `active_job.cancel_requested = true` immediately—with **zero threads, zero mutexes, zero `eventfd`, and 100% deterministic test execution**.

2. **Canonical CLI Verb — `prologue serve --socket <path>`**:
   - `global-blueprint.md` §2.1 L177 retains `tools/serving.cpp`, §5.1 L759 retains offline `execute` and `instantiate` as thin wrappers over the shared typed runner (ruling out `p-neon`'s invented `daemon` / `simulate` / `expand-action` subcommands), and Prologue's listener CLI flag convention (`sglang/control/entry.py`, `workers/control.py`) is `--socket <path>`.
   - **Locked CLI**: `prologue serve --socket <path>` for the resident Management v2 listener; delete `serve-batch` and positional socketless `serve`; retain `instantiate`, `execute`, `--version-json`, Stage-4-bound `replay`/`work-costs`, Stage-5-bound `work-identities`/`cost-points`, and Stage-6-bound `prologue_local_graphs`.

---

### C2 — Exact Wire Schemas vs `global-blueprint.md` §5.1 & `src/shared/sglang_contract.json`

Adopt `global-blueprint.md` §5.1 L745–L783 verbatim across C++ and Python (fixing all Phase 1 drifts in `p-carb` and `p-neon`):

1. **Management Channel v2 (`sglang_contract.json` `ipc.management_opcodes = ["hello", "run_job", "cancel_job", "shutdown"]`)**:
   - **Envelopes**:
     - Request: `{"v": 2, "id": <strictly increasing pos i64 per conn>, "op": <op>, "body": <Object>}`
     - Success: `{"v": 2, "id": <id>, "ok": true, "body": <Object>}` *(key is `"body"`, never `"result"`)*
     - Error: `{"v": 2, "id": <id>, "ok": false, "error": {"code": <ErrorCode>, "pointer": <str>, "detail": <str>}}` *(key is `"detail"`, never `"message"`)*
   - **4 Operations**:
     - `hello`: `{"role": "host", "nonce": NonEmptyStr, "max_frame": int}` $\to$ `{"role": "engine", "nonce": NonEmptyStr, "engine_sha256": Sha256Hex, "max_frame": int}`.
     - `run_job`: `{"job_id": NonEmptyStr, "kind": "simulate" | "expand_action", "input": Object}` $\to$ `{"job_id": str, "status": "done" | "gap" | "cancelled" | "stalled", "result": Object}` (un-instantiable `expand_action` gaps use the `ok: false, error: Diagnostic` branch per §5.1 L750).
       - `simulate.input` (closed keys, no `timeout_ms`; disabled `outputs` keys **omitted**, not `null`):
         `{ "task_path": str, "structure_path": str, "broker_socket": str, "basis": {"mode":"modeled","performance_path":str} | {"mode":"measured","measured_input_path":str} | {"mode":"nominal","performance_path"?:str}, "limits": {"storage_bytes": NonNegInt, "max_same_ns_events": PosInt}, "scan_gaps": bool, "poll_margins": bool, "outputs": {"result_path"?: str, "trace_path"?: str, "execution_inputs_path"?: str, "gaps_path"?: str} }`.
       - `simulate.result` (`done` | continuable/structural `gap`, §5.1 L756):
         `{ "now_ns": NonNegInt, "summary": Object, "outputs": [{"role": str, "path": str, "sha256": Sha256Hex, "bytes": NonNegInt, "complete": bool}, ...], "gap_count": NonNegInt, "poll_margins"?: PollMargins, "gaps"?: [EvidenceGap, ...] }`.
       - `simulate.result` (`cancelled` | `stalled`, §5.1 L750, §5.3 L803):
         - `cancelled`: `{"diagnostic": Diagnostic, "cleanup_confirmed": bool, "partial_outputs": [OutputReceipt, ...], "poll_margins"?: PollMargins}`.
         - `stalled`: `{"diagnostic": Diagnostic, "t": NonNegInt, "consumed_budget": PosInt, "frontier": Object, "cleanup_confirmed": bool, "partial_outputs": [OutputReceipt, ...], "poll_margins"?: PollMargins}`.
       - `expand_action.input`: `{"structure_path": str, "action_path": str, "storage_bytes": NonNegInt, "result_path"?: str}` $\to$ `result`: `{"layout_id": Sha256Hex, "graph": Object}` or `{"layout_id": Sha256Hex, "output": {"path": str, "sha256": Sha256Hex, "bytes": NonNegInt, "complete": true}}`.
     - `cancel_job`: `{"job_id": str}` $\to$ `{"job_id": str, "state": "cancelling" | "already_finished"}`.
     - `shutdown`: `{}` $\to$ `{"state": "closed"}`.

2. **Worker Channel v2 (`sglang_contract.json` `ipc.worker_opcodes`, `resource_calls`, `collective_payload_consistency`)**:
   - **Envelope**: `{"v": 2, "job_id": str, "world_epoch": PosInt, "turn": PosInt, "kind": "turn" | "reply", "body": Object}`.
   - **`turn.body`**: `{"command": Command, "replies": [TerminalReply, ...]}` where `Command` is strictly one of the 5 `engine_to_broker` opcodes (`{"op":"advance"}`, `{"op":"await_progress"}`, `{"op":"hello","abi_id":str,"sglang_contract_digest":Sha256Hex,"rank_roles":[{"rank":int,"role":str},...],"plan_nonce":str}`, `{"op":"reset","next_epoch":PosInt}`, `{"op":"teardown","reason":str}`).
   - **`reply.body`**: `{"progress": "ready" | "waiting" | "quiescent", "calls": [WorkerCall, ...], "ack"?: BrokerAck}` where `BrokerAck` matches `broker_to_engine.{hello,reset,teardown}` (`{"op":"hello","ok":true,"plan_nonce":str}`, `{"op":"reset","ok":true,"next_epoch":PosInt}`, `{"op":"teardown","ok":true}`, or `{"op":...,"ok":false,"error":Diagnostic}`).
   - **`WorkerCall` & `TerminalReply`**:
     - `{"call_id": [world_epoch, rank, seq], "rank": NonNegInt, "seq": NonNegInt, "op": RankCallOp, "args": Object}`.
     - `{"call_id": [world_epoch, rank, seq], "ok": true, "result": {"type": str, "value": JsonValue}}` or `{"call_id": [...], "ok": false, "error": Diagnostic}`.
     - **Uniform `unit` Rule**: Wherever §5.1 specifies `unit`—both in `TerminalReply.result` and in single-operation `resource.args = {"call": ..., "operation": {"type": "unit", "value": null}, "args": {...}}` (mapping to `"operation": null` in `sglang_contract.json`'s 20 `resource_calls`)—encode `unit` strictly as `{"type": "unit", "value": null}` (eliminating any string `"unit"` vs object split).
   - **Worker Bootstrap via `ready` (`p-sol` Catch Verified Against `native.cpp:107` & `workers.py:344`)**:
     - Codebase inspection confirms `rank_call.ready` is already the worker startup handshake (PD readiness uses `completed` with `signal="reservation.ready"` + `protocol`).
     - After `hello` ack on a cold Broker, ranks emit `ready{"phase": "bootstrap"}` $\to$ Engine replies `result: {"type": "rank_plan", "value": {"source": ..., "settings": ..., "workload": ...}}`, then ranks emit `ready{"phase": "initialized"}` $\to$ `unit`. On a warm `reset`-reused epoch, after the new job's `hello` ack, ranks emit `ready{"phase": "epoch_start"}` (or `bootstrap` against existing workers) $\to$ Engine replies `{"type": "epoch_plan", "value": {"workload": ...}}` after verifying world-plan digest compatibility, reusing live Python/SGLang workers without respawn.
   - **Docker `SO_PEERCRED` & Zero-Quota Scratch**:
     - Combine `p-carb`'s Docker `--user f"{os.geteuid()}:{os.getegid()}"` (`-e HOME=/tmp` when `os.geteuid() != 0`) so container Broker UID equals host `geteuid()` for `SO_PEERCRED`, **and** `p-sol`'s RAM-backed `/dev/shm` scratch (`0700`, `ExitStack`-cleaned, logs/receipts suppressed) when `predict run --storage-bytes 0` runs on high-level source inputs.

---

### C3 — Minimum Negotiated `max_frame` (`256 B` Locked)

- **Exact Byte Accounting**:
  - Worst-case `frame_too_large` error frame (`id = INT64_MAX`, fixed bounded detail):
    `{"v":2,"id":9223372036854775807,"ok":false,"error":{"code":"frame_too_large","pointer":"","detail":"response exceeds max_frame"}}` = **129 UTF-8 bytes**.
  - `hello` response (`id = 1`, `nonce` capped at `<= 64` bytes, 64-hex `engine_sha256`, `max_frame = 256`): **215 UTF-8 bytes**.
- **Why `256` Beats `4096`**: A minimal valid `simulate` or `expand_action` response on Stage 1/3 fixtures is `~300–900` bytes. Setting `kMinNegotiatedFrameBytes = 4096` would prevent testing exact `max_frame = N` (pass) vs `max_frame = N - 1` (`frame_too_large`) on natural unpadded responses (`plan-sol.md` L389).
- **Locked Constant**: `kMinNegotiatedFrameBytes = 256`, `kMaxFrameCeilingBytes = 8 * 1024 * 1024` (`8,388,608`), `hello.nonce` validated `1 <= len <= 64`. If any general schema `Diagnostic` with a pathologically long caller pointer would exceed a tiny negotiated `max_frame` near `256`, clamp serialized `detail`/`pointer` cleanly or ensure error serialization always fits `<= 256 B`.

---

### C4 — `PollMargins` Witness Schema & Candidate Selection (`§5.4` L806–812)

1. **Exact Wire Schema** (fixing `p-carb`'s scalar simplification):
   ```json
   {
     "by_gate": [
       {
         "gate": "input" | "completed" | "pd_ready",
         "ready_min_nonnegative": null | {
           "poll_action_id": 10, "readiness_id": "req:r0:input", "gate": "input",
           "poll_ns": 9, "ready_ns": 9, "margin_ns": 0, "pending_count": 0
         },
         "miss_max_negative": null | {
           "poll_action_id": 11, "readiness_id": "req:r1:input", "gate": "input",
           "poll_ns": 8, "ready_ns": 9, "margin_ns": -1, "pending_count": 3
         },
         "poll_count": 2,
         "exact_ties": 1,
         "terminal_pending_count": 1
       }
     ]
   }
   ```
   Emit `by_gate` in canonical gate order `["input", "completed", "pd_ready"]` (satisfies §5.4 L811 `poll_margins.by_gate[0].terminal_pending_count == 1` on `input`).
2. **Microstep Visibility & Late-Same-Nanosecond Rule (`p-sol` Catch Locked)**:
   - Each readiness commit records `(ready_ns, committed_microstep)`.
   - At `(poll_ns, poll_microstep)`: a candidate is **visible-ready** iff `committed && ready_ns <= poll_ns && (ready_ns < poll_ns || committed_microstep <= poll_microstep)`.
   - `all` uses `max(member.ready_ns)` (ready iff all required members visible-ready); `any` uses `min(member.ready_ns)` (ready iff at least one member visible-ready).
   - **Late Same-Nanosecond Callback**: If a poll misses at `(t, microstep k)` and its selected candidate later commits at `(t, microstep k' > k)`, arithmetic `poll_ns - ready_ns == 0`, **but it was not visible at poll time**:
     - Resolve and remove the candidate from unresolved pending state (so it does NOT inflate `terminal_pending_count`);
     - **Exclude** it from `ready_min_nonnegative`, `exact_ties`, AND `miss_max_negative` (`miss_max_negative` strictly records negative margins `margin_ns < 0`, i.e. `ready_ns > poll_ns`).
3. **Nearest Miss Candidate & $O(1)$ Retention**:
   - On a miss, record `pending_count` = total registered unready candidates on that gate at that poll instant; select **one** candidate by earliest declared `ready_lower_bound` (tie-break by `readiness_id`), else protocol-defined next candidate, else `no_candidate`.
   - Per unresolved candidate, retain only the latest poll `(poll_ns, poll_action_id)` (since $\max_i(t_{\text{poll},i} - t_{\text{ready}}) = (\max_i t_{\text{poll},i}) - t_{\text{ready}}$ for `ready_ns > poll_ns`).
   - Capture `terminal_pending_count` (count of distinct retained miss candidates still lacking `ready_ns`) **before** `Timeline` lease revocation on completion, stall, or cancellation.
   - Disabled path (`poll_margins == false`): `PollMargins * == nullptr`, zero allocations, `poll_margins` key omitted from `simulate.result`.

---

### C5 — `EvidenceGap` Wire Shape & Pre-Stage-5 Consumer Closure (`§5.5` L815–819, `§7.5` L968)

1. **Wire Shape (`{kind, action_id, reason, body}` Locked)**:
   - Per `global-blueprint.md` §5.5 L816 & L818, both variants share `{ "kind": "structural" | "cost", "action_id": ..., "reason": ..., "body": { ... } }`:
     - `StructuralGap` (`kind == "structural"`): `reason ∈ {"no_declared_candidates", "unmatched_conditions", "missing_worker_binding"}`, closed `body = { "abi_id", "action_kind", "branch_tag_hint", "role", "topology", "member_lengths_vector", "page_table_geometry", "mask_kind", "state_summary" }` (plus typed `current_cut` / host projection inputs when needed by active current-operand recipes, with **zero** `work_key`, `primitive_signature`, or `preparation` history).
     - `CostGap` (`kind == "cost"`): schema defined (`reason ∈ {"unmodeled", "outside_sample_ranges"}`, `body = {"work_key", "primitive_signature", "dynamic_axes_point", "bounded_member_operand_vectors"}`), **never emitted by Stage 3 runtime**.
2. **Pre-Stage-5 Modeled Cost Misses & Host Consumers (`replenishment.py`, `rules.py`, `requirements.py`, `envelope.py`)**:
   - In `basis.mode == "modeled"`, an unmodeled or out-of-range interval in `LegacyCostBridge` terminates `run_job(simulate)` via Management's **Diagnostic error branch**:
     `{"v": 2, "id": req_id, "ok": false, "error": {"code": "cost_gap" | "outside_sample_ranges", "pointer": "/basis/performance_path", "detail": "<canonical JSON of legacy WorkCosts gap>"}}` — **zero** `status: "gap"` with empty `gaps: []` and **zero** forged `kind: "cost"` objects.
   - In `host/workflow/prediction.py` (`ResidentPrediction`), when `mode == "modeled"` receives `error.code in {"cost_gap", "outside_sample_ranges"}` and persistent output is configured, the host writes the decoded legacy `WorkCosts` gap JSON to `cost-gap.json` (`target["status"] = "cost_gap"`), keeping `Replenishment.advance` $\to$ `CostRequirements.gap()` (`requirements.py:81`), `EnvelopeVerification` (`envelope.py:23`), and `stage2.py:serving_cost_gap` 100% functional until Stage 5's atomic cost cutover.
   - For `status == "gap"` (`StructuralGap`), `ResidentPrediction` writes `gaps.json` / projects current-operand structural misses (`missing_root`, current batch/PD cuts) for `Replenishment` while `LocalAcquisition` reports explicit `EvidenceGap("requires_direct_state_probe")` for stateful cuts whose `replay` history was deleted in §5.2.
   - In `basis.mode == "nominal"`, every work interval uses `repeated_duration(work.repeat_count, 1)` (`Order` edges stay `0 ns`), continuing past unmodeled works (optionally tallying legacy misses if `basis.performance_path` was supplied) and stopping only on `StructuralGap`.

---

### C6 — `LeaseId` + `CompletedFrontier` (`tails_` Zero-Lease) & Dual-Reader / Streaming `ExecutionInputs`

1. **Unified `LeaseId` + Scalar `CompletedFrontier`**:
   - **7 Explicit `LeaseOwnerKind`s** (combining `p-sol` & `p-neon`):
     `pending_return`, `caller_return` (acquired separately even when `returned == caller_returned`), `unconsumed_observation`, `observation_producer`, `unpaired_communication`, `in_flight_state` (physical KV/slot RAW/WAR/WAW hazards surviving logical pool release until device completion), and `active_stream_frontier` (in-flight serial-lane/stream events only).
   - **Scalar `CompletedFrontier{Nanoseconds completed_ns, std::uint64_t trace_event_id}`** (`p-carb`):
     - An `EventSlot` is reclaimed iff `completed && queue_refs == 0 && active_leases == 0` (incrementing `slot.generation`).
     - The instant a lane/stream's tail event completes at `now_ns`, `Timeline` **releases its `active_stream_frontier` `LeaseId`** (so idle streams hold **zero** `EventSlot` leases and `slots_` memory is strictly $O(\text{in-flight})$) and stores `CompletedFrontier{now_ns, trace_event_id}` (16 bytes of scalars).
     - Subsequent serial-lane insertions enforce `earliest_ns >= completed_ns` and emit `Order` trace edges from `trace_event_id`; subsequent host stream-waits on an empty queue emit `Signal` trace edges from `stream_last_completed_[stream].trace_event_id`, keeping `verification/structure/stream_queues.py:82–88` 100% green!
2. **Streaming `ExecutionInputs` (`outputs.execution_inputs_path`) & `measured` Reader (`p-sol` Locked)**:
   - **Writer**: Streams $O(1)$-memory JSONL via `Publication` under `StorageBudget` starting with `{"kind":"header","schema_version":"prologue.execution_inputs.v2","basis":...}`, followed by self-contained `ingress`, `step`, `notification`, `transfer` lines, and `{"kind":"end","complete":true}` (or partial flush with receipt `complete: false` on cancel/stall).
   - **Reader (`ExecutionInputs::read`)**: Accepts both the existing monolithic JSON object produced by `verification/structure/execution_inputs.py` (preserving independent `verify structure` unmodified) and complete `"prologue.execution_inputs.v2"` JSONL streams with `basis == "measured"` (rejecting `nominal`/`modeled` streams as independent measured truth).

---

### C7 — `CoarseGraph` Accessor Return Types, `serving_io.cpp` Migration & Optimal 4-Wave Sequence

1. **`CoarseGraph` Accessors — `const T& (...) const & noexcept` + `const && = delete`**:
   - Adopt `p-neon`/`p-sol`'s exact pointee reference return types (`const std::vector<Resource>&`, `const std::vector<GraphScope>&`, `const std::vector<GraphEvent>&`, `const std::vector<GraphWork>&`, `const std::vector<GraphEdge>&`, `const std::shared_ptr<const StructuredValue>&`) with deleted `const &&` overloads.
   - Unlike `std::span<const T>`, `const std::vector<T>&` supports C++23 `.at(i)` (`templates.cpp:81,84,88,91`, `commands.cpp:197,291`), direct `std::vector` copy construction (`local_graphs.cpp:43`), and implicit conversion to `std::span<const T>`, while shrinking `sizeof(CoarseGraph)` from `64 B` to `16 B` and restoring copy/move assignment.
2. **`core/legacy/serving_io.cpp` Resolution (`p-sol` Catch + Full File Elimination)**:
   - `core/performance/service_model.cpp:56` calls `read_nonnegative_integer` and `core/legacy/json_io.cpp:139` calls `read_integer` (both currently defined in `core/legacy/serving_io.cpp` and declared in `core/legacy/json_io.hpp:90–91`).
   - Move the 10-line `read_integer` and `read_nonnegative_integer` definitions directly into `core/legacy/json_io.cpp` (quarantined inside `prologue_performance_legacy`), port `read_requests` to cleanroom `core/contracts/serving.{hpp,cpp}`, and **delete `core/legacy/serving_io.cpp` and `core/legacy/context_values.hpp` completely** in Wave 4.
3. **`verification/structure/local_graphs.py` Boundary**:
   - Keep `prologue_local_graphs` (`tools/local_graphs.cpp`, cleanroom-migrated) as the producer for `verify.py:133` / `local_graphs.py` until Stage 6 (§2.2 L508), while `run_job(kind="expand_action")` and `prologue instantiate` share the exact same cleanroom `expand_action()` C++ implementation and are verified against `prologue_local_graphs` in `stage3_resident_jobs`.
4. **Converged 4-Wave Execution Sequence (100% Buildable & All Registered CTests Green at Every Wave)**:
   - **Wave 1 — `CoarseGraph` 16B Value Accessors, Cleanroom Contracts, `LegacyCostBridge`, & Offline `tools/` Purification**:
     `CoarseGraph` accessors; Stage 3 `ErrorCode`s + `checked_sub` + `Publication`/`StorageBudget` + cleanroom `ContextValues` + `contracts/serving` `read_requests`; `prologue_performance_legacy` + `legacy_cost_bridge.{hpp,cpp}` (moving `read_integer`/`read_nonnegative_integer` into `legacy/json_io.cpp`); cleanroom `tools/{main,commands,execution_trace,local_graphs}.cpp` (retaining legacy `serving.cpp` until Wave 4). *Exit Gate*: `-Werror` + `stage1_header_check` + **5/5 Stage 1–2 CTests PASS**.
   - **Wave 2 — Transactional Resource State Machines & Physical-vs-Logical `GraphDependencies` (`§5.3`)**:
     Cleanroom `KvPool` (2-bit/dense state + `Prepend`/`DeferredSorted` `[4]+[2,8]` atomic merge/failure), compressed `PrefixIndex` (split/pin/evict at `refs == 0`), generational `SlotPool`, batch-preflight `ResourceService`, and `GraphDependencies` (RAW/WAR/WAW surviving logical pool release); build `stage3_timeline` C++ test binary with deterministic resource/hazard vectors + **PBT #1**. *Exit Gate*: `stage3_timeline` PASS + **5/5 Stage 1–2 CTests PASS**.
   - **Wave 3 — `LeaseId` + `CompletedFrontier`, Fixed-Point `Timeline`, `CommunicationLinks`, `PollMargins`, `EvidenceGap`, Streaming `ExecutionInputs`, & `$O(T)$` History Stripping (`§5.2–§5.5`)**:
     7-owner `LeaseId` + scalar `CompletedFrontier` zero-lease tails, 7-key `EventOrder` fixed-point drain + shared `max_same_ns_events` budget + Stage 4 `Timeline::replay`, 5-tuple `CommunicationLinks`, `PollMargins` (`by_gate` + 7-field `MarginWitness` + late-same-ns exclusion), `{kind, action_id, reason, body}` `StructuralGap` + `scan_gaps`, dual-reader / JSONL-streaming `ExecutionInputs`, shared `expand_action`, Python `$O(T)$` `preparation`/`replay` removal + `from __future__ import annotations` stripping, and **PBTs #3, #4, #5** in `stage3_timeline`. *Exit Gate*: `stage3_timeline` PASS + **5/5 Stage 1–2 CTests PASS**.
   - **Wave 4 — Atomic UDS v2 Protocol, Resident `prologue serve --socket`, Multi-Epoch Broker, Unified Host Client & 7/7 Dual-Python Gate (`§5.1`, `§2.2`, `§2.6`)**:
     Atomic v2 switch across C++ `FramedUdsPeer` + `ManagementMux` + `NativeController` + `tools/serving.cpp` (`prologue serve --socket`), Python `common/control_peer.py`, `sglang/control/**` + `pytorch/control.py` (`ready` bootstrap, `reset`/`teardown`), unified `host/workflow/prediction.py` (Docker `--user` UID alignment + `/dev/shm` zero-quota scratch + `Replenishment`/`EnvelopeVerification` closure), deletion of `serve-batch` / `StreamPeer` / `PredictionProcess` / `benchmark_{speedup,stage2}.py` / `core/legacy/{serving_io.cpp,context_values.hpp}`, 100% `serving/` + `tools/` enrollment in `header_audit.cmake` (with exception & `nlohmann` ban + `-fstack-protector-strong -ftrivial-auto-var-init=zero`), `stage1.py` & `stage2.py` v2 cutover, `stage3.py` (`stage3_resident_jobs` with **PBT #2** + `stage3_timeline_and_gaps`), and `self_check.py`. *Exit Gate*: **7/7 CTests `< 1.65 s` (`< 2.0 s` limit)** and `prologue-cli self-check` **`< 5.0 s`** on **both** Python 3.12.3 and Python 3.11.15, static ELF verified, `0` NPU card-seconds.
