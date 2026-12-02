# Stage 3 Authoritative Engineering Specification (`spec.md`)

**Stage**: Stage 3 — Cardless Resident Control Runtime, Transactional Resource State Machines, Same-Nanosecond Fixed-Point Timeline, Poll Margins & Tagged Gap Handoff  
**Baseline Commit**: `2ff6b63131c84cdf6a318b83c48b4ee3d605df93` (`refactor/clean-architecture`)  
**Synthesized From**: `global-blueprint.md` (Ch.5 §5.1–§5.5, §2.1, §2.2, §7.5 `L968`), `src/shared/sglang_contract.json` (`sha256 = 9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`), `.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`), `docs/review-contract.md`, `plan-{neon,carbon,sol}.md`, and `critique-by-{neon,carbon,sol}.md`.

---

## 1. Authoritative Rulings on C1–C7

### C1 — Resident Daemon Execution Model & Canonical CLI Verb

1. **Canonical CLI Surface**:
   - **Resident Daemon**: `prologue serve --socket <path>`
     - Replaces positional socketless `serve` and **deletes `serve-batch` completely**.
     - Matches Prologue's `--socket <path>` convention across `sglang/control/entry.py` and `workers/control.py`.
   - **Offline Wrappers**: Retain `prologue instantiate` and `prologue execute` as thin cleanroom CLI wrappers over shared typed core runners (`instantiate_graph` shared with `expand_action`, and `execute_fixed_graph` over `Timeline` for pre-instantiated fixed `CoarseGraph` + `GraphTiming` inputs; zero stdio/microstep/pagination backdoors).
   - **Preserved Cross-Stage Subcommands**:
     - `--version-json` (used by `NativeEngineRunner`, emits SHA-256 of `/proc/self/exe` + build ID + contract digests).
     - `replay` and `work-costs` (retained until Stage 4 deletes `verification/fixed/*`).
     - `work-identities` and `cost-points` (retained until Stage 5 atomic `cost_families.json` v2 cutover).
     - Separate binary `prologue_local_graphs` (`tools/local_graphs.cpp`, cleanroom-migrated to `yyjson`/`Result<T>`, retained until Stage 6 deletes `verification/structure/local_graphs.py`).

2. **Two-Owner Daemon Concurrency (`ManagementReactor` + Single `std::jthread` Job Owner)**:
   - **Management Reactor (Main Thread)**:
     - Owns `listener_fd` (`AF_UNIX/SOCK_STREAM` in a verified `0700` owner-only directory), bounded `ClientConnection` table (`SO_PEERCRED` verified on `accept`), per-connection non-blocking frame reader/writer cursors, strictly increasing request `id` state, job admission, and `job_done_eventfd`.
     - Remains continuously responsive (`0 ms` blocking) to new client `accept` + `hello`, concurrent `run_job` rejection (`ErrorCode::conflict`), foreign non-owner `cancel_job` / `shutdown` rejection (`ErrorCode::conflict`, keyed by `conn_id != active_job.owner_conn_id` even when peers share the same UID), and owner `cancel_job` / `shutdown` / EOF **even while the job thread is inside asset loading, `expand_action` template expansion, pure-CPU timeline loops, JSON encoding, or `fsync`**.
   - **Job Owner (`std::jthread`, at most 1 active job)**:
     - Exclusively owns `Timeline`, `KvPool`, `PrefixIndex`, `SlotPool`, `ResourceService`, `WorkerPeer` (`worker_fd`), and `Publication` (**zero locks** inside any domain state machine or timeline kernel).
     - Polls `{worker_fd, cancel_eventfd}` during Worker waits and checks `stop_token` / `cancel_requested` (atomic acquire) before admitting graph/action commits, every `<= 64` timeline events in pure-CPU `measured`/`nominal` loops, within template expansion, and at complete `Publication` record boundaries.
     - Holds read-only `ResidentAssets` (`std::shared_ptr<const LoadedTemplates>`, `std::shared_ptr<const LegacyCostModel>`) keyed by verified SHA-256 digest across jobs on the same resident daemon.
   - **Cancellation & Shutdown State Machine**:
     - Owner `cancel_job` on an active job transitions `running -> cancelling`, signals `cancel_eventfd`, and immediately replies `{job_id, state: "cancelling"}`. Subsequent `cancel_job` for the same `job_id` by its owner is idempotent (`"cancelling"` while settling, `"already_finished"` once settled).
     - At the next interruptible boundary, the job thread snapshots `poll_margins` (if requested) **before** revoking all job `LeaseId`s, readiness entries, and generations, flushes/settles only allowed partial outputs (`complete: false`), runs bounded Worker `teardown` (or closes/quarantines the Worker connection on timeout), and posts a single immutable terminal `run_job` outcome (`status: "cancelled"`, `cleanup_confirmed: true`) via `job_done_eventfd`.
     - Owner connection EOF triggers the exact same cancellation path (without enqueueing a dead terminal frame).
     - `shutdown` on an idle handshaken connection closes admission and returns `{state: "closed"}`; by the active job's owner connection, cancels/settles the active job + Worker teardown first and then returns `{state: "closed"}` after enqueueing the `run_job` terminal; by a non-owner while a job is active, returns `ErrorCode::conflict`.

---

### C2 — Exact Wire Schemas (`global-blueprint.md` §5.1) & Frozen `sglang_contract.json`

`src/shared/sglang_contract.json` (`sha256 = 9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`) MUST remain **100% byte-identical**. All wire objects are strictly closed (unknown keys, duplicate keys, booleans in integer slots, floats, out-of-range `int64`, or mixed `ok:true`/`error` fields fail closed).

#### 1. Framing (Management & Worker)
- Transport: `AF_UNIX` / `SOCK_STREAM`, private `0700` parent directory owned by `geteuid()`, `SO_PEERCRED` verified on both `connect` and `accept` (`peer.uid == geteuid()`).
- Wire frame: `uint32_be payload_bytes` + `payload_bytes` of UTF-8 JSON (`1 <= payload_bytes <= max_frame <= 8,388,608`).
- Full `EINTR`, short-read, and short-write resumption via explicit byte cursors; never block assuming atomic socket reads/writes.
- Inbound `payload_bytes == 0`, `payload_bytes > max_frame`, invalid UTF-8/JSON, truncated mid-frame EOF, or uncorrelatable envelope closes the connection immediately (and cancels any owned job). Valid JSON frames with a valid positive `id` that fail schema validation receive a correlated `{v:2, id, ok:false, error:Diagnostic}` response.

#### 2. Management Channel v2 (`engine` listens, `host` connects)
- **Envelopes**:
  - Request: `{"v": 2, "id": <pos i64 strictly increasing per conn>, "op": "hello"|"run_job"|"cancel_job"|"shutdown", "body": <Object>}`
  - Success: `{"v": 2, "id": <id>, "ok": true, "body": <Object>}`
  - Failure: `{"v": 2, "id": <id>, "ok": false, "error": {"code": <str>, "pointer": <str>, "detail": <str>}}`
- **Operations**:
  1. `hello` (must be first and once per connection; `nonce` non-empty UTF-8 string `1..64` decoded bytes AND `<= 64` JSON-escaped content bytes with no `U+0000` per Stage 1's shared JSON string contract; `256 <= max_frame <= 8388608`):
     - Request `body`: `{"role": "host", "nonce": <str>, "max_frame": <int>}`
     - Response `body`: `{"role": "engine", "nonce": <str>, "engine_sha256": <64-hex>, "max_frame": <negotiated int>}`
     - Host `ResidentClient` MUST verify `nonce` echo and `engine_sha256 == expected_binary_sha256`.
  2. `run_job`:
     - Request `body`: `{"job_id": <non-empty str>, "kind": "simulate" | "expand_action", "input": <Object>}`
     - Response `body`: `{"job_id": <str>, "status": "done" | "gap" | "cancelled" | "stalled", "result": <Object>}`
     - **`kind == "simulate"` `input`** (optional keys omitted when disabled, never `null`):
       ```json
       {
         "task_path": "<str>",
         "structure_path": "<str>",
         "broker_socket": "<str>",
         "basis": {"mode": "modeled", "performance_path": "<str>"}
                | {"mode": "measured", "measured_input_path": "<str>"}
                | {"mode": "nominal", "performance_path"?: "<str>"},
         "limits": {"storage_bytes": <non-neg i64>, "max_same_ns_events": <pos i64>},
         "scan_gaps": <bool>,
         "poll_margins": <bool>,
         "outputs": {
           "result_path"?: "<str>",
           "trace_path"?: "<str>",
           "execution_inputs_path"?: "<str>",
           "gaps_path"?: "<str>"
         }
       }
       ```
       *(Note: offline/self-contained deterministic `simulate` runs with zero external SGLang workers pass `broker_socket: ""` only when `task` declares zero external control-socket participants, or connect to the real Broker socket whenever rank participants exist; reject missing/unusable `broker_socket` when participants require Broker RPC.)*
     - **`kind == "simulate"` `result` on `status ∈ {"done", "gap"}`**:
       ```json
       {
         "now_ns": <non-neg i64>,
         "summary": <Object>,
         "outputs": [
           {"role": "result"|"trace"|"execution_inputs"|"gaps", "path": "<str>", "sha256": "<64-hex>", "bytes": <non-neg i64>, "complete": true}
         ],
         "gap_count": <non-neg i64>,
         "poll_margins"?: <PollMargins>,
         "gaps"?: [<EvidenceGap>, ...]
       }
       ```
       - `outputs` is a **list** in canonical role order (`result`, `trace`, `execution_inputs`, `gaps`) containing only requested & published files.
       - `poll_margins` is present iff `input.poll_margins == true`.
       - When `status == "gap"` and `outputs.gaps_path` is omitted, `gaps` is present inline with the **complete** untrimmed list of `EvidenceGap`s (subject to negotiated `max_frame`; overflow returns `frame_too_large`).
       - `summary` preserves simulation summary fields required by latency/verification callers (`basis_mode`, `requests`, `completed_requests`, `scan_basis`/`scan_visit_bound`/`remaining_frontier` when `scan_gaps` is used, and optional nominal legacy price-miss count when `nominal` runs with `performance_path`).
     - **`result` on `status ∈ {"cancelled", "stalled"}`** (closed 3+1-key object per §5.1 L750):
       ```json
       {
         "diagnostic": {"code": "<str>", "pointer": "<str>", "detail": "<str>"},
         "cleanup_confirmed": <bool>,
         "partial_outputs": [
           {"role": "trace"|"execution_inputs", "path": "<str>", "sha256": "<64-hex>", "bytes": <non-neg i64>, "complete": false}
         ],
         "poll_margins"?: <PollMargins>
       }
       ```
       - For `stalled` (§5.3 L803), `diagnostic.code = "timeline_stalled"`, `diagnostic.pointer = "/limits/max_same_ns_events"`, and `diagnostic.detail` encodes canonical JSON `{"t": <now_ns>, "consumed_budget": <i64>, "reason": "budget_exceeded"|"no_progress_cycle", "frontier": [...]}`.
     - **`kind == "expand_action"` `input`**:
       ```json
       {
         "structure_path": "<str>",
         "action_path": "<str>",
         "storage_bytes": <non-neg i64>,
         "result_path"?: "<str>"
       }
       ```
     - **`kind == "expand_action"` `result` on `status == "done"`**:
       - Inline (`result_path` omitted): `{"layout_id": "<64-hex>", "graph": <Object>}`
       - File (`result_path` provided): `{"layout_id": "<64-hex>", "output": {"path": "<str>", "sha256": "<64-hex>", "bytes": <non-neg i64>, "complete": true}}`
       - Un-instantiable selection gaps in `expand_action` return the Management **error envelope** (`ok: false, error: Diagnostic`) per §5.1 L750.
  3. `cancel_job`:
     - Request `body`: `{"job_id": "<str>"}` -> Response `body`: `{"job_id": "<str>", "state": "cancelling" | "already_finished"}`.
  4. `shutdown`:
     - Request `body`: `{}` -> Response `body`: `{"state": "closed"}`.

#### 3. Worker Channel v2 (`Broker` listens, `engine` connects; Hard Cap `8,388,608` B)
- **Envelope**:
  `{"v": 2, "job_id": "<str>", "world_epoch": <pos i64>, "turn": <pos i64>, "kind": "turn" | "reply", "body": <Object>}`
  - Single outstanding turn per epoch; `turn` strictly increases (`1, 2, ...`) within `world_epoch`; `reply` must echo exact `(job_id, world_epoch, turn)`.
- **`turn.body` (`engine -> broker`)**:
  `{"command": <Command>, "replies": [<TerminalReply>, ...]}`
  - `Command` (matches the 5 frozen `ipc.worker_opcodes.engine_to_broker` in `sglang_contract.json`):
    - `{"op": "hello", "abi_id": "<str>", "sglang_contract_digest": "<64-hex>", "rank_roles": [{"rank": <non-neg i64>, "role": "<str>"}, ...], "plan_nonce": "<str>"}`
    - `{"op": "advance"}`
    - `{"op": "await_progress"}`
    - `{"op": "reset", "next_epoch": <pos i64>}`
    - `{"op": "teardown", "reason": "<str>"}`
  - `TerminalReply`:
    - `{"call_id": [world_epoch, rank, seq], "ok": true, "result": {"type": "<str>", "value": <Json>}}`
    - `{"call_id": [world_epoch, rank, seq], "ok": false, "error": <Diagnostic>}`
    - **Uniform `unit` Value**: `{"type": "unit", "value": null}` (strictly reject non-null `value` or wrong `type` wherever `unit` is expected).
- **`reply.body` (`broker -> engine`)**:
  `{"progress": "ready" | "waiting" | "quiescent", "calls": [<WorkerCall>, ...], "ack"?: <BrokerAck>}`
  - Non-empty `calls` requires `progress == "ready"` and no `ack`.
  - Empty `calls` with no `ack` requires `progress ∈ {"waiting", "quiescent"}` (`ready` + `[]` without `ack` is rejected!).
    - `waiting`: native producer/child activity still in progress; engine MUST NOT advance virtual time and issues `await_progress` (while keeping `cancel_eventfd` and Management Reactor live).
    - `quiescent`: all participants parked at engine-visible boundaries or stopped; engine may advance virtual time to next scheduled event (or report `stalled` if unstopped with no future events).
  - `BrokerAck` (matches the 3 frozen `ipc.worker_opcodes.broker_to_engine` in `sglang_contract.json`, requires `calls: []` and `progress: "quiescent"`):
    - `{"op": "hello", "ok": true, "plan_nonce": "<str>"}`
    - `{"op": "reset", "ok": true, "next_epoch": <pos i64>}` (acknowledged in the **old** `world_epoch` envelope only after all old-epoch ranks/queues/pending replies/tickets/PP/PD states are cleared; failure returns `{"op": "reset", "ok": false, "error": {"code": "control_reset_failed", ...}}` and closes/retires the Broker).
    - `{"op": "teardown", "ok": true}` (or `ok: false` with `control_teardown_failed` / `control_timeout`).
- **`WorkerCall` (`calls` item)**:
  `{"call_id": [world_epoch, rank, seq], "rank": <non-neg i64>, "seq": <non-neg i64>, "op": "<18 frozen rank_call ops>", "args": <Object>}`
  - `call_id` tuple elements `[0], [1], [2]` must equal `(envelope.world_epoch, call.rank, call.seq)`; `seq` strictly increases `0, 1, 2, ...` per `(world_epoch, rank)`; duplicate `call_id`s are rejected.
  - **Rank Bootstrap via Frozen `ready` (`0` edits to `sglang_contract.json`)**:
    - After `hello` ack, Broker submits `ready{"phase": "bootstrap"}` per declared rank -> Engine validates shared settings and replies `{"type": "rank_plan", "value": {"source": ..., "settings": ..., "workload": ...}}`.
    - Once actual rank workers initialize (or reset cleanly on epoch reuse), each rank submits `ready{"phase": "initialized"}` -> Engine replies `{"type": "unit", "value": null}` and opens workload/priming gates.
  - **`resource` Calls (20 frozen `resource_calls` entries)**:
    - `args = {"call": "<op>", "operation": <UnitOrEnumStr>, "args": <ClosedPayload>}`
    - Single-operation calls (`declare_resources`, `free_slots`, `capacity`, `slots`, `allocate`, `bind_prefix`, `release_request`, `release_pages`) encode `operation` strictly as `{"type": "unit", "value": null}` (mapping to `operation: null` in `sglang_contract.json`; string `"unit"` is rejected).
    - Multi-operation calls encode `operation` as the exact string enum (`state_slots`: `"declare"|"available"|"allocate"|"bind"|"release"`; `prefix`: `"match"|"insert"|"lock"|"evict"`).
  - **Signals, `transport.post`/`transport.wait`, and `collective`**:
    - Validate frozen `signals` (`completion` -> `device.complete`/`completed`, `reservation.ready` -> `reservation.ready`/`pd_ready`, `transfer.complete` -> `transfer.complete`/`completed`).
    - `transport.post`: `{"channel", "sequence", "group", "peer", "tag", "direction": "send"|"recv", "operand": {"dtype", "shape", "bytes", "binding"}}` -> returns epoch+owner-qualified `ticket`; `transport.wait`: `{"ticket"}` -> `unit`. Migrate baseline `cpu_post`/`cpu_wait` producers/consumers cleanly onto typed calls.
    - `collective`: `{"operation", "group", "sequence", "operand", "splits"?}` validated against all 14 frozen `collective_payload_consistency` rules in `sglang_contract.json` (`8` uniform, `3` split `all_to_all*`, `2` expert `dispatch`/`combine`, `1` paired `transfer`), rejecting incompatible operations at the same `(group, sequence)` before pairing.

#### 4. Non-Root Docker `SO_PEERCRED` & `--storage-bytes 0` Zero-Quota Path
- **Docker `SO_PEERCRED`**: In `host/workflow/prediction.py` container creation, pass `--user f"{os.geteuid()}:{os.getegid()}"` (and `-e HOME=/tmp` + writable `/tmp` runtime env when non-root) so the containerized Broker runs under the exact host EUID required by `SO_PEERCRED`, and verify both matching-UID success and mismatched-UID rejection in tests.
- **`--storage-bytes 0` Zero-Quota End-to-End**:
  - Engine `StorageBudget(0)` rejects any requested persistent file output (`result_path`, `trace_path`, `execution_inputs_path`, `gaps_path`) **before** creating staging directories or files with `ErrorCode::allowance_exhausted` (`0` disk bytes written).
  - High-level host probes (`predict run --storage-bytes 0`) stage transient UDS sockets, assembled task JSON, and Broker `config.json`/rendezvous scratch exclusively in verified RAM-backed `tmpfs` (`/dev/shm` `0700` private dir cleaned via `ExitStack`, failing closed before launch if unavailable), reuse cached native binary without per-job disk copy in `NativeEngineRunner`, and suppress persistent session logs, task copies, and container receipts.

---

### C3 — Negotiated `max_frame` Floor (`256` B) & Constant Overflow Fallback

- `kMinNegotiatedFrameBytes = 256` (`hello` offers `< 256` or `> 8,388,608` fail closed).
- `kMaxFrameCeilingBytes = 8,388,608` (`8 MiB`, enforced pre-`hello` on Management and unconditionally on Worker).
- `hello.nonce` length bounded to `1..64` UTF-8 bytes and `<= 64` JSON-escaped content bytes so a valid `hello` response (`<= 241` bytes at `id = INT64_MAX`) always fits `max_frame >= 256`; serialize and size-check the `hello` reply before committing `client.hello = true` / `max_frame`.
- Size the complete UTF-8 response buffer **before** writing the 4-byte length prefix. If *any* Management response (whether a large `done`/`gap`/`poll_margins` success payload OR a verbose schema/runtime `Diagnostic`) exceeds the connection's negotiated `max_frame`, replace it with the exact constant fallback envelope:
  ```json
  {"v":2,"id":<req_id>,"ok":false,"error":{"code":"frame_too_large","pointer":"","detail":"response exceeds negotiated max_frame"}}
  ```
  (`<= 140` UTF-8 bytes at `id = INT64_MAX`, always `<= 256` B), never auto-spilling inline results to disk and keeping the Management connection synchronized and usable.

---

### C4 — `PollMargins` Exact Witness Schema & Microstep Visibility (`§5.4`)

1. **Exact Wire Shape**:
   `simulate.result.poll_margins = {"by_gate": [<GateSummary> × 3]}` in canonical gate order `["input", "completed", "pd_ready"]`:
   ```json
   {
     "gate": "input" | "completed" | "pd_ready",
     "ready_min_nonnegative": null | {
       "poll_action_id": <i64>,
       "readiness_id": "<str>",
       "gate": "input" | "completed" | "pd_ready",
       "poll_ns": <i64>,
       "ready_ns": <i64>,
       "margin_ns": <non-neg i64>,
       "pending_count": <non-neg i64>
     },
     "miss_max_negative": null | {
       "poll_action_id": <i64>,
       "readiness_id": "<str>",
       "gate": "input" | "completed" | "pd_ready",
       "poll_ns": <i64>,
       "ready_ns": <i64>,
       "margin_ns": <neg i64>,
       "pending_count": <pos i64>
     },
     "poll_count": <non-neg i64>,
     "exact_ties": <non-neg i64>,
     "terminal_pending_count": <non-neg i64>
   }
   ```
2. **Visibility & Algebraic Rules**:
   - `margin_ns = checked_sub(poll_ns, ready_ns)` (overflow returns structured arithmetic `Diagnostic`, never wraps/clamps).
   - At `(poll_ns, poll_microstep)` after draining the current microstep's fixed point: a registered candidate is **visible-ready** iff `committed && (ready_ns < poll_ns || (ready_ns == poll_ns && committed_microstep <= poll_microstep))`.
   - `all` gates take `max` `ready_ns` across required members; `any` gates take `min` `ready_ns` across eligible visible-ready members. Visible `margin_ns == 0` increments `exact_ties` and updates `ready_min_nonnegative`.
   - **Late Same-Nanosecond Callback Exclusion**: If a poll misses at `(t, microstep k)` and its retained candidate later commits at `(t, microstep k' > k)`, remove it from unresolved retained candidates (so it is NOT counted in `terminal_pending_count`), and **exclude** its arithmetic `0` from `ready_min_nonnegative`, `miss_max_negative`, and `exact_ties`. Events first registered after the poll are never retroactively added to that poll's candidate set.
   - **Miss Candidate Selection & $O(1)$ Retention**: Count `pending_count` = number of registered unready candidates at that poll. Select **one** target candidate by earliest declared `ready_lower_bound` (tie-break: lexicographically smallest `readiness_id`), else protocol-defined next candidate, else `no_candidate` (increments `poll_count` only). Retain one pending poll witness per `(gate, readiness_id)` keeping latest `poll_ns` (tie-break: smallest `poll_action_id`), preserving that winning poll's original `pending_count`.
   - **`terminal_pending_count`**: Distinct retained miss candidates on `gate` still lacking `ready_ns` captured **immediately before** lease/readiness cleanup on `done`, `gap`, `stalled`, or `cancelled`.
   - **Zero-Overhead Disabled Path**: When `poll_margins == false`, pass `nullptr`, perform zero allocations/scans/clock reads, and omit `"poll_margins"` from JSON.

---

### C5 — Nested `EvidenceGap` Schema, Pre-Stage-5 Cost Rule & `$O(T)$` History Deletion (`§5.2`, `§5.5`, `§7.5`)

1. **Tagged `EvidenceGap` Wire Schema**:
   Common envelope `{ "kind": "structural" | "cost", "action_id": <i64>, "reason": "<enum>", "body": <ClosedObject> }`:
   - `kind == "structural"` (Stage 3 active producer in `TemplateSelection` miss path):
     - `reason ∈ {"no_declared_candidates", "unmatched_conditions"}` (ambiguous/malformed/arithmetic faults remain `Diagnostic` errors!).
     - `body` (exact 9 keys per §5.5 L816, **zero** `work_key` or `primitive_signature`):
       ```json
       {
         "abi_id": "<str>",
         "action_kind": "<str>",
         "branch_tag_hint": null | "<str>",
         "role": "<str>",
         "topology": <Object>,
         "member_lengths_vector": [<Object>, ...],
         "page_table_geometry": [<Object>, ...],
         "mask_kind": null | "<str>",
         "state_summary": <Object>
       }
       ```
       Preserves ordered members (`[4,4]` vs `[1,7]` distinct) and exact page IDs/fragment geometry (equal-length different-fragment distinct).
   - `kind == "cost"` (schema codec defined for Stage 5 `{"work_key", "primitive_signature", "dynamic_axes_point", "bounded_member_operand_vectors"}`, **never emitted at runtime in Stage 3**).

2. **Pre-Stage-5 Modeled Cost Miss Rule (`global-blueprint.md` L968 Strictly Enforced)**:
   - In `basis.mode == "modeled"`, an unmodeled or out-of-range work interval in `LegacyCostBridge` terminates **before** committing the failing action via the Management **Diagnostic error envelope** (`ok: false`, `error.code = "unmodeled"` or `"outside_sample_ranges"`, `error.pointer = "/basis/performance_path"`, `error.detail = <canonical JSON of legacy work-point diagnostic>`).
   - **Zero** `status: "gap"` on cost misses, **zero** forged `CostGap`s, and **zero** runtime `cost-gap.json` replenishment sidecars (`ResidentPrediction` reports diagnostic failure on `modeled` cost misses per L968 *"定价缺口仍只允许诊断性终止，禁止启用物理 CostGap 补采"*).
   - Independently acquired `Replenishment.required_services()`, `CostRequirements.gap()` / `cost-points`, and `EnvelopeVerification` remain intact on their declared legacy work coordinates until Stage 5.
   - `stage2.py:serving_cost_gap` migrates to resident v2 `modeled` simulation, asserting Management `ok: false`, `error.code == "unmodeled"`, zero business result publication, and decoding `error.detail` to verify `site`, `definition`, and `CostRequirements().gap("runtime", detail) == ["unseen_work", None]`.
   - `basis.mode == "nominal"` charges `checked_mul(repeat_count, 1 ns)` per work occurrence (`0 ns` on `Order` edges), optionally tallies legacy misses in `summary` when `performance_path` is provided, and stops only at `StructuralGap`.

3. **`$O(T)$` Control History Removal (`§5.2`)**:
   - Remove historical admission trees, `retain` step histories, recursive `preparation` history injection, and scheduler replay consumers across `sglang/control/flow.py`, `sglang/shared/{selection,calls,batches}.py`, `sglang/acquisition/recipes/scheduler.py`, `sglang/observation/scheduler_samples.py`, `adapters/sglang/actions.cpp`, `core/templates/selection.cpp`, and `core/serving/service_times.cpp`.
   - Preserve live native scheduler state, physical `preparation` actions, observation-side `BatchSelection`, independently initializable / PD prebuilt recipe projections, and whole-microflow acquisition (reporting explicit qualification gap when projection would require deleted replay history until Stage 6's direct probes replace `recipes/scheduler.py`).
   - Bound every `StructuralGap` and recipe payload strictly by active batch members and current operands (`O(active_batch)`, invariant across step `1`, `32`, and `512`).

---

### C6 — `LeaseId` + Scalar `CompletedFrontier` & Streaming `ExecutionInputs` (`§5.3`, `§5.1`)

1. **`LeaseId` & Generational `EventSlot` Reclamation**:
   - `LeaseId{uint32_t event_index, uint32_t generation, LeaseOwnerKind owner_kind, uint64_t owner_key}` covering all live owners:
     `pending_return`, `caller_return` (two distinct leases even when `PendingReturn.returned == PendingReturn.caller_returned`), `unconsumed_observation`, `observation_producer`, `unpaired_communication`, `active_stream_frontier`, and `in_flight_state` (physical RAW/WAR/WAW hazards surviving logical pool release until device completion).
   - Every use checks `(event_index < slots.size() && slots[event_index].generation == generation)` and matching owner; stale generations fail closed with `ErrorCode::stale_generation`.
   - An `EventSlot` is recycled iff `completed && queue_refs == 0 && active_leases == 0`, incrementing `generation`.

2. **Scalar `CompletedFrontier{Nanoseconds completed_ns, uint64_t trace_event_id}` (Zero-Lease Tails)**:
   - Completed serial-lane tails (`tails_`) and completed stream-command tails (`stream_last_completed_`) hold **zero** `EventSlot` leases.
   - Upon completion of the last active event on a lane/stream, `Timeline` copies `{completed_ns, trace_event_id}` into `CompletedFrontier` and immediately releases its `active_stream_frontier` lease so the `EventSlot` can be reclaimed and reused immediately (`O(in-flight)` memory).
   - Subsequent serial-lane heads enforce `Order` from `completed_ns` and emit trace `Order` edges referencing `trace_event_id` (distinct from recyclable `event_index`!). Subsequent stream-waits emit zero-delay `Signal` trace edges with exact `(activation, source = trace_event_id, target)` verified end-to-end through `verification/structure/stream_queues.py` **after** source slot reclamation and reuse.

3. **Same-Nanosecond Fixed-Point Drain & Shared Budget**:
   - Drain earliest virtual time `t` in strict 7-tuple order `(stage, kind, epoch, actor, action_id, lane_order, event_slot)`, exhausting all zero-delay internal descendants to a fixed point before publishing that microstep's external replies.
   - Same-`t` actions spawned by replies open microstep `k + 1` and share a single monotonic counter against `limits.max_same_ns_events` (default `1,000,000`), charging every event registration, notification commit, and microstep advance (preventing fresh-ID zero-delay loop bypass), resetting **only** when virtual `t` strictly increases.

4. **Dual-Mode `ExecutionInputs` (Monolithic Measured Import + $O(1)$-RAM Streaming Output)**:
   - **Resident Output (`outputs.execution_inputs_path`)**: Streams `prologue.execution_inputs.v2` JSONL via `Publication` + `StorageBudget` in $O(1)$ writer memory (`{"kind":"header","schema_version":"prologue.execution_inputs.v2","basis":...}`, bounded `ingress`/`step`/`notification`/`transfer` records, `{"kind":"end","complete":true}`).
   - **Measured Input (`ExecutionInputs::read`)**: Accepts both the existing monolithic JSON object produced by `verification/structure/execution_inputs.py` (keeping `verify structure` unmodified) and complete `prologue.execution_inputs.v2` JSONL streams whose header proves `basis == "measured"` (rejecting `modeled`, `nominal`, or incomplete streams as measured truth).

---

### C7 — `CoarseGraph` 16B Value Accessors, `core/legacy/` Isolation & 4-Wave Execution Plan

1. **`CoarseGraph` Value Semantics (`sizeof(CoarseGraph) == 16`)**:
   - Replace the 6 reference data members on `CoarseGraph` (`core/graph/graph.hpp`) with `const & noexcept` accessors returning exact pointee const references (`const std::vector<Resource>&`, `const std::vector<GraphScope>&`, `const std::vector<GraphEvent>&`, `const std::vector<GraphWork>&`, `const std::vector<GraphEdge>&`, `const std::shared_ptr<const StructuredValue>&`) and **`const && = delete`** rvalue overloads.
   - Preserves `.at()` call sites (`dependencies.cpp`, `templates.cpp`, `commands.cpp`), restores copy/move assignment (`static_assert(std::regular<...>)` / copy+move assignable), shrinks `sizeof(CoarseGraph)` from `64 B` to `16 B`, and preserves 100% graph/layout digest byte parity.

2. **`core/legacy/` Quarantine & File Deletion**:
   - Move the 10-line `read_integer` and `read_nonnegative_integer` definitions (required by `core/performance/service_model.cpp:56` and `core/legacy/json_io.cpp:139`) into `core/legacy/json_io.cpp`, isolate `nlohmann_json` strictly inside private CMake target `prologue_performance_legacy` (keeping `-ffp-contract=off` on `service_model.cpp`), expose only cleanroom `core/performance/legacy_cost_bridge.{hpp,cpp}` (`Result<T>`, zero `nlohmann` / legacy types in header), and **physically delete `src/engine/core/legacy/serving_io.cpp` and `src/engine/core/legacy/context_values.hpp`** in Wave 4.

3. **Modern Code Paradigm v2.0 & Hardening Enforcement**:
   - Enroll **all** `src/engine/core/serving/**` and `src/engine/tools/**` headers and `.cpp` files in `src/engine/tests/header_audit.cmake` (passing `-DPROLOGUE_BUILD_ID="audit"` for `tools/version.hpp`), enforcing standalone `-Werror` compilation, zero `nlohmann`, zero `core/legacy/`, and zero `throw`/`try`/`catch` across `contracts`, `graph`, `templates`, `adapters/sglang`, `serving`, and `tools`.
   - Enable `-fstack-protector-strong -ftrivial-auto-var-init=zero` on cleanroom C++ targets (verifying clean link on both dynamic Release and `-static` `prologue_static` / `prologue_local_graphs_static`).
   - Strip `from __future__ import annotations` from every Stage-3-touched Python module, use `@dataclass(slots=True, frozen=True)` + `StrEnum` + `TypeAlias` unions, narrow all exception handlers (`json.JSONDecodeError`, `UnicodeDecodeError`, `OSError`), and enforce bottom-up `fsync` durability via `Publication`.

---

## 2. Four-Wave Buildable Execution Plan (Always-Green CTest Invariant)

Every wave MUST compile with `0` warnings under `-Werror` and pass `stage1_header_check` plus all registered CTests before closing.

| Wave | Scope & Key Files | Mandatory Wave Exit Verification |
| :--- | :--- | :--- |
| **Wave 1: `CoarseGraph` 16B Accessors, Cleanroom Contracts, `Publication`, `LegacyCostBridge` & Offline `tools/`** | 1. Refactor `CoarseGraph` in `core/graph/{graph.hpp,graph.cpp,projection.cpp}` and migrate all `.resources`/`.scopes`/`.events`/`.work`/`.edges`/`.environment` call sites across `core/`, `adapters/sglang/`, `tools/`, and `tests/`.<br>2. Add Stage 3 `ErrorCode`s, `checked_sub` (`checked_duration.hpp`), cleanroom `ContextValues`, `contracts/serving.{hpp,cpp}`, `tools/publication.{hpp,cpp}` (`StorageBudget` + atomic staging/JSONL streaming + `fsync`).<br>3. Split `prologue_performance_legacy` + `core/performance/legacy_cost_bridge.{hpp,cpp}` (moving `read_integer`/`read_nonnegative_integer` into `legacy/json_io.cpp`).<br>4. Purify `tools/{main,commands,execution_trace,local_graphs}.cpp` to `yyjson`/`Result<T>` while keeping legacy `serving.cpp` operational until Wave 4. | `-Werror` build (`prologue`, `prologue_static`, `prologue_local_graphs_static`), `stage1_header_check`, `sizeof(CoarseGraph) == 16` `static_assert`, and **5/5 Stage 1–2 CTests PASS**. |
| **Wave 2: Transactional Resource State Machines & Physical-vs-Logical `GraphDependencies`** | 1. Cleanroom `core/serving/resources/{changes.hpp,observer.hpp,kv_pool.hpp,kv_pool.cpp,prefix_index.hpp,prefix_index.cpp,slot_pool.hpp,slot_pool.cpp,service.hpp,service.cpp}`: 2-bit/dense page bitmap (`FreeOrdered`, `FreeDeferred`, `Owned`, `Cached`), `Prepend` vs `DeferredSorted` `[4]+[2,8]->[2,4,8]` atomic merge & whole-batch preflight rollback, compressed `PrefixIndex` split/pin/evict (`refs == 0`), generational `SlotPool`, qualified eviction-to-release grant.<br>2. Cleanroom `core/serving/execution/dependencies.{hpp,cpp}` separating generational logical initialization from physical RAW/WAR/WAW interval hazards that survive logical pool release.<br>3. Add `src/engine/tests/stage3_timeline.cpp` with deterministic resource/hazard vectors + **Seeded PBT Family #1 (Resource & Hazard Oracle)**. | `-Werror` build, `./stage3_timeline` PASS (`PROLOGUE_PBT_SEED` replayable), and **5/5 Stage 1–2 CTests PASS**. |
| **Wave 3: `LeaseId` + `CompletedFrontier`, Fixed-Point `Timeline`, `PollMargins`, `StructuralGap` & `ExecutionInputs`** | 1. Cleanroom `LeaseId` registry (7 owner kinds incl. dual `PendingReturn` & observation/producer) + scalar `CompletedFrontier{completed_ns, trace_event_id}` zero-lease tails (`stream_queues.py` exact signal edge preservation) + 7-key fixed-point `Timeline` drain & shared `max_same_ns_events` budget + Stage-4-preserved `Timeline::replay`.<br>2. Cleanroom 5-tuple `CommunicationLinks` (`world, epoch, channel, sequence, operation`), `PollMargins` (`by_gate` + 7-field `MarginWitness` + late-same-ns exclusion), nested `EvidenceGap` (`StructuralGap` + `scan_gaps`), shared `expand_action`, and dual-mode `ExecutionInputs` (monolithic measured reader + $O(1)$-RAM `prologue.execution_inputs.v2` JSONL writer).<br>3. Extend `stage3_timeline.cpp` with **Seeded PBT Families #2 (Fixed-Point & Budget), #3 (Lease & Slot Recycling + Stream Signal Edge), #4 (`PollMargins` Witness & Late-Zero Oracle)**. | `-Werror` build, `./stage3_timeline` PASS across default & alternate seeds, and **5/5 Stage 1–2 CTests PASS**. |
| **Wave 4: Atomic UDS v2 Protocol, Resident `prologue serve --socket`, Multi-Epoch Broker, Host Cutover & 7/7 Gate** | 1. Atomic v2 switch across C++ `FramedUdsPeer`, `ManagementReactor` + `std::jthread` job owner (`tools/{job_protocol,serving}.{hpp,cpp}`), `WorkerProtocol` (`core/serving/controller/**`, `session.cpp`, `sglang_session.cpp`).<br>2. Python `common/control_peer.py`, `sglang/control/**` + `pytorch/control.py` + `workers/control.py` (`ready` bootstrap, `waiting` vs `quiescent`, `reset`/`teardown`, 20 `resource` calls, `transport.*`, 14 `collective` rules), `$O(T)$` history removal across `sglang/{control,shared,acquisition,observation}` & C++ `adapters/sglang/actions.cpp` + `templates/selection.cpp`.<br>3. Unified `host/workflow/prediction.py` + `host/runtime/{native,limits}.py` + `host/acquisition/{replenishment,rules}.py` + `verification/**` + `example/coarse_graph/**` (Docker `--user uid:gid`, `/dev/shm` `--storage-bytes 0` scratch, modeled diagnostic termination).<br>4. Delete `serve-batch`, `StreamPeer`, `PredictionProcess`/`PredictionPeers`/`PredictionSession`, `benchmark_speedup.py`, `benchmark_stage2.py`, `core/legacy/{serving_io.cpp,context_values.hpp}`.<br>5. Enroll 100% of `core/serving/**` and `tools/**` in `header_audit.cmake` (standalone `-Werror` + `nlohmann`/`legacy`/exception ban).<br>6. Migrate `tests/{stage1,stage2,stage_fixtures}.py` to v2, add `tests/stage3.py` (`stage3_resident_jobs` + `stage3_timeline_and_gaps` + **Seeded PBT Families #5 [UDS Framing/Chunking] & #6 [Multi-Client Ownership & Epoch Isolation]**), update `self_check.py`. | **7/7 CTests PASS `< 2.0 s` (target `< 1.65 s`)** and `prologue-cli self-check < 5.0 s` on **both** Python 3.12.3 and Python 3.11.15; dual static ELFs `(1,1,1,0)`; `sglang_contract.json` SHA-256 unchanged; `0` NPU card-seconds. |

---

## 3. Mandatory Acceptance & Verification Gates

1. **Exact 7 Registered CTest Suites**:
   - `stage1_codec_digest`, `stage1_graph_trace`, `stage1_native_runner`, `stage2_template_closure`, `stage2_sglang_contract`, `stage3_resident_jobs`, `stage3_timeline_and_gaps`.
2. **Blueprint Golden Vectors (100% Covered)**:
   - Management `hello` (`engine_sha256`, `nonce` echo, `max_frame = 256` pass vs `255` reject, `8,388,608` pass vs `8,388,609` reject), `N` pass vs `N - 1` constant `frame_too_large` fallback with `0` disk bytes and intact connection.
   - Multi-client concurrency: Client B completes `hello` and has foreign `cancel_job` / `shutdown` / concurrent `run_job` deterministically rejected (`conflict`) while Client A's job is parked in Worker `waiting`, pure-CPU execution, and output staging; owner `cancel_job` (`cancelling` -> single `cancelled` terminal -> repeat `already_finished`) and owner EOF cancellation.
   - Worker `waiting` (holds virtual time, `await_progress`) vs `quiescent` (advances virtual time), `ready + []` rejected; `reset(next_epoch=4)` acknowledged in epoch `3` vs dirty reset `control_reset_failed` retiring Broker; `unit` `{"type":"unit","value":null}` vs error `Diagnostic` exclusivity; full-turn rollback on invalid last `resource` / `collective` / `transport` item; non-root UID match & UID mismatch rejection.
   - `--storage-bytes 0`: inline `expand_action` & output-free `simulate` succeed with `0` disk bytes (including high-level `/dev/shm` probe); adding `result_path` fails pre-write with `allowance_exhausted` (`0` bytes created).
   - `KvPool` `[4] + [2,8]` demand `2 -> [2,4]` + remaining `[8]` vs demand `4` atomic failure with queues untouched; `Prepend` vs `DeferredSorted` release; `PrefixIndex` split/pin/evict (`refs == 0`); RAW/WAR/WAW surviving logical release.
   - `LeaseId` dual `PendingReturn` (`returned == caller_returned`), observation + producer, unpaired comm, `CompletedFrontier` zero-lease tail slot reuse + `StreamSynchronization` exact `trace_event_id` verification, zero-delay fresh-ID ring hitting `max_same_ns_events` -> `stalled`.
   - `PollMargins`: 3 unready candidates at `poll=8`, `ready=9` -> `miss_max_negative = -1` with `pending_count = 3`; cancelled before resolution -> `by_gate[0].terminal_pending_count == 1`, `cleanup_confirmed == true`, `0` disk bytes; visible same-ns `ready=poll=9` -> `0` & `exact_ties == 1`; late microstep `k+1` same-ns callback excluded from `ready_min_nonnegative`, `miss_max_negative`, and `exact_ties` and cleared from `terminal_pending_count`.
   - `StructuralGap` nested `body` (`[4,4]` vs `[1,7]` and fragment geometry distinct; constant `O(active_batch)` size across steps `1`, `32`, `512`); `modeled` cost miss terminating via Management `Diagnostic` (`unmodeled` / `outside_sample_ranges`) before output commit; `nominal` charging `1 ns * repeat_count`.
3. **Performance, Hygiene & Binary Integrity**:
   - Full `ctest --output-on-failure` `< 2.0 s` and `prologue-cli self-check` `< 5.0 s` in both `prologue-modeling:ubuntu24.04` (Python 3.12.3) and `prologue-sglang-env:ubuntu22.04` (Python 3.11.15).
   - `PYTHONDONTWRITEBYTECODE=1` (`0` `__pycache__` / `.pyc`), `0` `nlohmann`/`core/legacy`/`throw` in `serving/` & `tools/`, `sglang_contract.json` SHA-256 unchanged, `0` NPU card-seconds.
