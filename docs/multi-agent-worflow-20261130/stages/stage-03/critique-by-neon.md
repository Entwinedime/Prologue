# Stage 3 Phase 2 Cross-Critique Report (`critique-by-neon.md`)

**Reviewer**: `p-neon-s3` (Architecture & Deep-Module Planner)  
**Scope**: Cross-critique of `plan-neon.md`, `plan-carbon.md`, and `plan-sol.md` against `global-blueprint.md` (Ch.5 §5.1–§5.5, §2.1, §2.2, §7.5), frozen `src/shared/sglang_contract.json`, and baseline repository `2ff6b63`.

---

## Summary Verdict Table (C1–C7)

| ID | Topic | Winning / Synthesized Decision | Critical Bugs Caught |
|---|---|---|---|
| **C1** | Daemon concurrency & CLI verb | **1 `poll()` management reactor + 1 `std::jthread` job worker** (`cancel_eventfd` + `job_done_eventfd`, zero locks inside simulation kernel) + **`prologue serve --management-socket <path>`** (`p-sol`) | `p-neon`/`p-carb` single-thread `poll` blocks multi-client `hello`/non-owner `cancel_job` during pure-CPU drains, asset loads & `fsync`; `p-neon`'s `prologue daemon` invents an unnecessary verb name. |
| **C2** | Exact v2 wire schemas & frozen contract | **Strict blueprint §5.1 verbatim schemas** (`p-sol` wire tables) + **`ready(bootstrap)` -> `rank_plan` -> `ready(initialized)`** (`p-sol` L350) + **Docker non-root `--user` UID alignment** (`p-carb` L154) + **`--storage-bytes 0` RAM scratch** (`p-sol` L323) | `p-carb` violated §5.1 L745/749/761/763/756/757 on 6 wire shapes (`result` vs `body`, `message` vs `detail`, `hello` requiring `abi_id`, outer Worker `kind`, `poll_margins=true` default, inline `expand_action`); `p-neon` added extra `time_ns`/`wait_ms`/`timeout_ms` keys and map-shaped `outputs`. |
| **C3** | Min negotiated `max_frame` | **`kMinNegotiatedFrameBytes = 512u`** (`kHardMaxFrameBytes = 8,388,608u`) | `p-sol`'s `256 B` can overflow real Diagnostics with 36B pointers + 80B detail (~258 B); `p-neon`/`p-carb`'s `4096 B` forces artificial padding for small `N` vs `N-1` inline response tests. |
| **C4** | `PollMargins` witness & microstep rule | **Exact L809 `by_gate` witness object** (`p-neon`/`p-sol`), **omitted when disabled**, **late same-ns microstep resolution excluded from both extrema & `exact_ties`** (`p-sol` L213), pre-cleanup `terminal_pending_count` snapshot | `p-carb` L398 collapsed witness objects to bare `int | null` scalars, invented non-spec keys, and emitted `"poll_margins": null` when disabled; `p-neon` did not explicitly specify the late same-ns (`ready_ns == poll_ns` in microstep `k+1`) exclusion from both extrema & `exact_ties`. |
| **C5** | `EvidenceGap` wire shape & host closure | **Nested `{kind, action_id, reason, body}`** (`p-sol`, verbatim L816/818) with `int64` `action_id`; pre-Stage-5 `modeled` cost misses terminate with legacy diagnostic (**zero** forged physical `CostGap`); `nominal` uses `1 ns * repeat_count`; host `replenishment.py` / `envelope.py` cleanly separate structural vs legacy cost diagnostics | `p-neon` & `p-carb` flattened `StructuralGap.body` to top-level keys (violating L816); `p-carb` used string `action_id` mismatching `poll_action_id` / `EventOrder`. |
| **C6** | `LeaseId` + `CompletedFrontier` & streaming `ExecutionInputs` | **All 9 `LeaseOwner` kinds** (`p-sol`/`p-neon`) + **scalar `CompletedFrontier{completed_ns, trace_event_id}` zero-lease tails** (`p-carb` L341–345); **`prologue.execution_inputs.v2` JSONL streaming output** + existing single-JSON `ExecutionInputs::read` import (`p-sol` L233–234) | Without `CompletedFrontier`, `tails_` either leaks leases (violating L801) or breaks `verification/structure/stream_queues.py:83,108` `source` edge verification; without `p-sol`'s dual reader/streamer split, resident `execution_inputs_path` breaks L759's $O(1)$ writer RAM rule or breaks `verification/structure/execution_inputs.py`. |
| **C7** | `CoarseGraph` return types, `serving_io.cpp` & Wave plan | **`const std::vector<T>&` (`const & noexcept`, `const && = delete`)** (`p-neon`/`p-sol`); **retain `core/legacy/serving_io.cpp` (`read_nonnegative_integer`)** in `prologue_performance_legacy` (`p-sol` L49); **4-Wave green-at-every-wave plan** (`p-sol`) | `p-carb` L107's deletion of `core/legacy/serving_io.cpp` breaks linking `core/performance/service_model.cpp:56`! `p-carb`'s `std::span<const T>` drops `.at()` and `const vector&` compatibility unnecessarily; `p-neon`/`p-carb`'s 5–7 wave splits broke Stage 1/2 CTests across intermediate cutover waves. |

---

## Detailed Resolution of C1–C7

### C1 — Resident Daemon Execution Model & CLI Verb

#### 1. Concurrency Model: `p-sol`'s 1-Reactor + 1-`std::jthread` Job Worker Wins
- **Blueprint evidence (`global-blueprint.md §5.1 L745–752, L759`)**: Management must reject non-owner `cancel_job`/`shutdown` (`L745`), accept idempotent `cancel_job` while a job runs (`L751`), treat owner EOF as cancellation (`L759`), and respond promptly even while the active job is busy.
- **Critique of `p-neon` / `p-carb` single-threaded `poll({worker_fd, mgmt_fd})`**:
  - Fails responsiveness during pure-CPU `measured`/`nominal` fixed-point drains, `expand_action` instantiation, `TemplateLibrary::read` asset loads, or blocking `fsync()` in `Publication::commit()`.
  - Cannot concurrently accept a second connection on `listen_fd` for `hello` + non-owner `cancel_job` rejection without complicating every simulation call site with a multi-fd reactor callback.
- **Adopted architecture (`p-sol` refined with explicit Linux `eventfd`)**:
  - **Management reactor thread** owns `listen_fd`, all accepted management `ControlPeer` fds, connection-local `last_seen_id`, engine-lifetime `job_id -> owner_conn` registry, and `job_done_eventfd` (`EFD_NONBLOCK | EFD_CLOEXEC`). It NEVER touches `Timeline`, `KvPool`, or `WorkerPeer`.
  - **Single `std::jthread` job worker** has **100% exclusive ownership** of `Timeline`, `LeaseRegistry`, `ResourceService`, `WorkerPeer`, and `Publication` (zero locks inside the simulation kernel!).
  - **Minimal sync boundary**: a tiny `JobControlState` (`JobPhase::{running, cancelling, finished}` + `std::stop_source` + `cancel_eventfd`). On `cancel_job` / `shutdown` / owner EOF, the reactor transitions `running -> cancelling`, calls `stop_source.request_stop()`, writes `1` to `cancel_eventfd` (immediately waking `WorkerPeer::poll({worker_fd, cancel_eventfd})`), and replies `{job_id, state: "cancelling"}` immediately without blocking.
  - When the job thread finishes/cancels, it marks `finished`, stores the single `JobTerminal`, writes `1` to `job_done_eventfd`, and exits; the reactor joins the `jthread` once and sends the single serialized `run_job` terminal response. (Note `src/engine/CMakeLists.txt:98` already links `-static -pthread`.)

#### 2. Canonical CLI Verb: `prologue serve --management-socket <path>` (`p-sol`)
- **Baseline evidence (`src/engine/tools/commands.cpp:408-410`, `blueprint §7.5 L967`)**: Baseline CLI already defines `serve` and `serve-batch`; §7.5 deletes `serve-batch` and upgrades `serve` to the single resident daemon.
- **Critique**:
  - `p-neon`'s `prologue daemon --socket <path>` introduces an unnecessary new verb name.
  - `p-carb`'s `prologue serve --socket <path> [--max-frame-bytes N] [--storage-bytes B]` collides visually with the Broker's `--socket` (`prediction.py:141`) and duplicates wire-negotiated `hello.max_frame` / per-job `limits.storage_bytes` on the CLI.
- **Decision**: **`prologue serve --management-socket <path>`** — unambiguous against both legacy `--control-socket` and Broker `--socket`, single closed flag, zero daemon-global quota/frame duplication. Retain offline `instantiate`, `execute`, `replay`, `work-identities`, `work-costs`, `cost-points`, `--version-json` (`host/runtime/native.py:259`), and `prologue_local_graphs`.

---

### C2 — Exact Wire Schemas vs `global-blueprint.md §5.1` & Frozen `src/shared/sglang_contract.json`

Direct comparison against `global-blueprint.md §5.1 L745–783` and `src/shared/sglang_contract.json` (`9cf2cd05...`, frozen in Stage 3) exposes concrete wire drift in both `plan-carbon.md` and `plan-neon.md`, while `plan-sol.md` matches the blueprint virtually key-for-key:

1. **Management Channel v2 (`L745–758`, `sglang_contract.json:621-626`)**:
   - **Envelope**: Request `{v:2, id, op, body}`; Success `{v:2, id, ok:true, body}`; Failure `{v:2, id, ok:false, error:{code, pointer, detail}}`.
     - *Reject `p-carb` L166/169/192*: used `"result"` instead of `"body"` and `"message"` instead of `"detail"`.
   - **`hello` (`L749`)**: `{role:"host", nonce, max_frame}` -> `{role:"engine", nonce, engine_sha256, max_frame}` (SHA-256 of `/proc/self/exe`).
     - *Reject `p-carb` L191–192*: invented `{client, max_frame, abi_id}` -> `{engine_build_id, abi_id, supported_ops, max_frame}`, directly violating L749 (*"管理语义无需 SGLang profile"*).
   - **`run_job` (`L750–758`)**:
     - `simulate.input`: `{task_path, structure_path, broker_socket, basis, limits:{storage_bytes, max_same_ns_events}, scan_gaps, poll_margins, outputs:{result_path?, trace_path?, execution_inputs_path?, gaps_path?}}`.
       - *Reject `p-carb` L195*: drifted keys (`template_library_dir`, `cost_mode`, `limits.poll_margins=true` — wrong nesting AND wrong default!).
       - *Reject `p-neon` §3.2*: remove non-spec `timeout_ms` from `simulate.input` (real monotonic deadlines stay host/session-side or in worker `await_progress` internal bound, not an extra key in the closed `simulate.input` schema!).
     - `simulate.result`:
       - `done` / continuable `gap`: `{now_ns, summary, outputs:[{role, path, sha256, bytes, complete}], gap_count, poll_margins?, gaps?}` (fix `p-neon`'s map-shaped `outputs` to L756's array of `{role, path, sha256, bytes, complete}`!).
       - `cancelled`: `{diagnostic, cleanup_confirmed, partial_outputs:[{role, path, sha256, bytes, complete}], poll_margins?}`.
       - `stalled`: `{diagnostic, cleanup_confirmed, partial_outputs:[...], t_ns, consumed_budget, frontier, poll_margins?}` (satisfies both L750 and L803).
     - `expand_action.input`: `{structure_path, action_path, storage_bytes, result_path?}` -> `{layout_id, graph}` or `{layout_id, output:{path, sha256, bytes, complete}}` (on gap -> management `ok:false, error:Diagnostic` per L750).
       - *Reject `p-carb` L196*: drifted to raw inline `action/condition/parameters`.

2. **Worker Channel v2 (`L761–774`, `sglang_contract.json:627-758`)**:
   - **Envelope**: `{v:2, job_id, world_epoch, turn, kind:"turn"|"reply", body}` (positive `world_epoch >= 1`, positive strictly increasing `turn >= 1`).
     - *Reject `p-carb` L218–227*: placed `hello`/`advance`/`await_progress`/`reset`/`teardown` in outer `kind` instead of `turn.body.command.op` & `reply.body.ack.op`, violating L761–765.
   - **`turn.body`**: `{command, replies}` where `command` is strictly one of the 5 `engine_to_broker` ops in `sglang_contract.json:628-652`:
     - `{op:"advance"}`, `{op:"await_progress"}` (*fix `p-neon`*: remove extra `time_ns` / `wait_ms` keys per L763!),
     - `{op:"hello", abi_id, sglang_contract_digest, rank_roles, plan_nonce}`,
     - `{op:"reset", next_epoch}`,
     - `{op:"teardown", reason}`.
   - **`reply.body`**: `{progress:"ready"|"waiting"|"quiescent", calls:[...], ack?}` where `ack.op` is one of the 3 `broker_to_engine` ops in `sglang_contract.json:653-667` (`hello`, `reset`, `teardown`). Non-empty `calls` <=> `progress == "ready"`; `reset`/`teardown` acks require `progress == "quiescent"` and `calls == []`.
   - **Calls & Replies**: `call = {call_id:[world_epoch, rank, seq], rank, seq, op, args}` (18 `rank_call` ops in `sglang_contract.json:668-757`); `reply_item = {call_id, ok:true, result:{type, value}}` | `{call_id, ok:false, error:Diagnostic}`; `unit = {type:"unit", value:null}`.
   - **`resource` `operation` qualifier (`L767`, `sglang_contract.json:296-397`)**: Adopt `p-sol` L352 — `args = {call, operation, args}` with string `"unit"` mapped to `null` in `sglang_contract.json`'s 20 `resource_calls` entries (keeps `operation` cleanly typed as a closed string enum rather than a string|object union).

3. **Adopt `p-sol` L350 Worker Bootstrap via Frozen `ready` Opcode**:
   - Baseline `workers.py:229-269` required legacy `"source"` and `"configure"` messages before spawning workers, neither of which exists in frozen `sglang_contract.json`.
   - `p-sol` L350 solves startup with **zero edits to `sglang_contract.json`**:
     1. Engine sends `command = {op:"hello", ...}` -> Broker returns `{progress:"quiescent", calls:[], ack:{op:"hello", ok:true, plan_nonce}}`.
     2. Engine sends `command = {op:"advance"}` -> Broker registers `ready{phase:"bootstrap"}` for every declared rank in `rank_roles` (`progress:"ready"`).
     3. Engine validates and replies `{call_id, ok:true, result:{type:"rank_plan", value:{source, settings, workload}}}` for each rank.
     4. Broker launches/initializes children from `rank_plan`; children emit `ready{phase:"initialized"}` -> Engine replies `{type:"unit", value:null}`.
   - Works uniformly for initial launch AND post-`reset` epoch reuse, while keeping `sglang_contract.json` 100% frozen!

4. **Adopt BOTH `p-carb` L154 (Docker UID) & `p-sol` L323 (`--storage-bytes 0` Scratch)**:
   - **Docker `SO_PEERCRED` alignment (`p-carb` L154)**: Baseline `host/workflow/prediction.py:136-142` runs rootful Docker containers as `uid=0`, which would fail `SO_PEERCRED` (`cred.uid == geteuid()`) whenever the host user is non-root. Adding `*(() if os.geteuid() == 0 else ("--user", f"{os.geteuid()}:{os.getegid()}", "-e", "HOME=/tmp"))` preserves strict `SO_PEERCRED` enforcement on both root and non-root hosts.
   - **`--storage-bytes 0` RAM scratch (`p-sol` L323)**: Baseline `workers.py:245-258` writes `model/config.json` to `TemporaryDirectory` and `prediction.py:103,146` writes `.task.json`/`containers.json`/`*.log` to `output`. Under `--storage-bytes 0`, the engine writes 0 bytes (pre-`.tmp` guard), AND high-level host probes / `NativeWorkers.serve_job` MUST place transient config/rendezvous scratch strictly on RAM-backed tmpfs (`/dev/shm`), suppress retained logs/receipts/binary copies, fail closed if RAM scratch is unavailable, and leave the persistent workspace byte-for-byte unchanged.

---

### C3 — Minimum Negotiated `max_frame` (`256 B` vs `512 B` vs `4096 B`)

Exact UTF-8 byte arithmetic on compact JSON:
- Worst-case minimal `frame_too_large` envelope (`id = INT64_MAX = 9223372036854775807`):
  `{"v":2,"id":9223372036854775807,"ok":false,"error":{"code":"frame_too_large","pointer":"/result","detail":"response exceeds max_frame"}}` = **136 bytes**.
- Realistic `hello` response (`INT64_MAX` + 64B nonce + 64B `engine_sha256`): **222 bytes** (with 128B nonce: **286 bytes**).
- Realistic `Diagnostic` error (e.g., `control_teardown_failed` + pointer `/input/outputs/execution_inputs_path` + 80B detail): **~258 bytes**.
- **Critique**:
  - `p-sol`'s `256 B` is too tight: realistic non-`frame_too_large` Diagnostics and >90-byte `hello` nonces exceed `256 B`.
  - `p-neon`/`p-carb`'s `4096 B` is unnecessarily large for clean `N` vs `N-1` boundary tests on compact real `expand_action` graphs (~600–1200 B).
- **Decision**: Lock **`kMinNegotiatedFrameBytes = 512u`** (`kHardMaxFrameBytes = 8u * 1024u * 1024u = 8,388,608u`). Guarantees >220 B headroom for every `hello` and `Diagnostic` envelope (with constant short `detail` on `frame_too_large` at 136 B) while keeping `N` vs `N-1` boundary tests crisp on small real payloads.

---

### C4 — `PollMargins` Witness Schema & Candidate Selection (`global-blueprint.md §5.4 L806–812`)

- **Blueprint L809 verbatim**:
  `simulate.result.poll_margins = {by_gate: [{gate, ready_min_nonnegative, miss_max_negative, poll_count, exact_ties, terminal_pending_count}]}` where each extremum is `null` or `{poll_action_id, readiness_id, gate, poll_ns, ready_ns, margin_ns, pending_count}`.
- **Critique**:
  - **`p-carb` L398 violated L809**: replaced witness objects with scalar `int | null`, added non-spec keys (`hit_count`, `miss_count`, `max_pending_at_poll`, `last_pending_at_poll`, `same_ns_unready_polls`), and emitted `"poll_margins": null` when disabled (violating L756 `poll_margins?` omission).
  - **`p-sol` L213 + `p-neon` W2-T4 agree on L809**, and **`p-sol` L213 caught a vital subtle edge case** that `p-neon` under-specified:
    - **Late same-ns resolution**: If a poll at `(t, microstep k)` misses because a candidate is not yet committed, and that candidate later commits at `(t, microstep k+1)`, arithmetic distance `checked_sub(t, t) == 0` is neither negative nor a visible hit at poll time. The tracker MUST resolve and remove the candidate from retained unresolved candidates (so it does NOT remain in `terminal_pending_count`) while keeping it **strictly out of `ready_min_nonnegative`, `miss_max_negative`, and `exact_ties`**!
- **Adopted contract**:
  - Disabled (`poll_margins == false`): `PollMargins * == nullptr` — zero allocations, zero extra clock reads, zero queue scans, omit `poll_margins` key on wire.
  - Enabled: `margin_ns = checked_sub(poll_ns, ready_ns)` (`overflow` -> structured error, never truncate). `all` = `max(member.ready_ns)`, `any` = `min(member.ready_ns)`. Visibility requires commit in current or earlier fixed-point microstep.
  - Miss selects ONE nearest candidate per poll round (earliest registered ready lower bound, tie-break by stable `readiness_id`; else protocol-defined next candidate; else `no_candidate`, never fabricate). Per candidate, retain ONLY latest unresolved poll (`poll_ns`, tie-break by `poll_action_id`), storing `pending_count` = total registered unready candidates at *that* poll. Snapshot `terminal_pending_count` (distinct retained unresolved candidates per gate) immediately **BEFORE** `LeaseRegistry` cleanup on job end/cancel.

---

### C5 — `EvidenceGap` Wire Shape & Host Consumer Closure (`§5.5 L815–819`, `§7.5 L968`)

- **Wire shape (`L816`, `L818`)**:
  - Blueprint explicitly specifies a **nested `body`**: `{kind, action_id, reason, body}`.
  - *Self-critique*: Both `p-neon` and `p-carb` flattened `body` fields to top-level keys; **adopt `p-sol` L229–230's exact nested `{kind, action_id, reason, body}` schema** with `int64` `action_id` (consistent with `poll_action_id` and `EventOrder.action_id`):
    - `StructuralGap`: `kind: "structural"`, `body: {abi_id, action_kind, branch_tag_hint, role, topology, member_lengths_vector, page_table_geometry, mask_kind, state_summary}` (NO `work_key` / `primitive_signature`; `branch_tag_hint` null iff indeterminable; `mask_kind` null iff no mask; `{}` for inapplicable geometry/state, fail qualification if applicable-but-missing; `[4,4]` vs `[1,7]` and distinct page fragments preserved).
    - `CostGap` schema reserved for Stage 5 (`kind: "cost"`, `reason: "unmodeled"|"outside_sample_ranges"`, `body: {work_key, primitive_signature, dynamic_axes_point, bounded_member_operand_vectors}`). Stage 3's live encoder/decoder **MUST NOT** emit `kind: "cost"` with forged fields (`§7.5 L968`).
- **Verified host consumer closure (`2ff6b63`)**:
  - Inspected `host/acquisition/replenishment.py:134–138, 208–213`, `host/acquisition/rules.py:50–54, 71–79`, `host/performance/requirements.py:15–18, 81–89`, and `verification/core/envelope.py:22–23`.
  - `CostRequirements.gap()` and `EnvelopeVerification` expect legacy work-interval dicts (`{domain, definition, interval, features, work, legacy_origin?}`), while `LocalAcquisition` dispatches structural gaps vs `"work" in query` cost queries.
  - **Clean closure for Stage 3 -> Stage 5**:
    1. `StructuralGap` is emitted on template misses in `simulate.result.gaps` / `gaps_path`; `replenishment.py` projects eligible `StructuralGap`s into current local acquisition queries (and emits `EvidenceGap("requires_direct_state_probe")` if historical replay state would have been required, keeping the whole-microflow route intact).
    2. In `modeled` mode, legacy cost misses from `LegacyCostBridge` terminate before action commit with a structured diagnostic (`ErrorCode::cost_gap` / `ErrorCode::outside_sample_ranges` at `/basis/performance_path`, carrying useful legacy work identity in `detail`) and **zero** forged physical `CostGap` wire objects. `replenishment.py`, `targets.py`, and `envelope.py` explicitly distinguish `StructuralGap`s from terminal legacy price diagnostics and offline `work-identities`/`work-costs`/`cost-points` queries (all preserved through Stage 5 via `LegacyCostBridge`).
    3. In `nominal` mode, `ServiceTimes` charges `repeated_duration(work.repeat_count, 1)` (`1 ns * repeat_count`), continues across missing cost models (recording legacy miss count in summary if an optional `performance_path` was supplied), and stops only on `StructuralGap`.

---

### C6 — `LeaseId` + `CompletedFrontier` (`tails_` Zero-Lease) & Streaming `ExecutionInputs`

1. **`LeaseId` + `CompletedFrontier` Synthesis (`p-sol`/`p-neon` + `p-carb` L341–345)**:
   - Verified `src/python/prologue/verification/structure/stream_queues.py:81–108`: `StreamSynchronization` checks that every stream wait emits a zero-delay `signal` edge from `self.last[stream]` (the `trace_event_id` of the stream's most recently completed command).
   - Verified `global-blueprint.md §5.3 L801`: *"tails_ 不承担保活"* — completed events MUST NOT remain pinned in `slots_`.
   - **Optimal combined design**:
     - Explicit `LeaseId{EventRef{index, generation}, LeaseOwnerKind, owner_key}` covering all owner roles: `PendingReturn` (dual leases on BOTH `returned_event` AND `caller_returned_event`, even if identical!), `UnconsumedObservation`, `ObservationProducer`, `UnpairedCommunication`, `StreamFrontier` (in-flight ONLY), `InFlightState` (RAW/WAR/WAW hazards), `DeferredNotice`, `CpuMessage`, `PollDiagnostic`.
     - **Adopt `p-carb`'s `CompletedFrontier{int64_t completed_ns, uint64_t trace_event_id}`**: while a lane/stream's latest event is `Pending`/`Ready`, `lane_active_tail_` holds a `StreamFrontier` lease; the instant it completes, `Timeline` releases that lease and records the 16-byte scalar `CompletedFrontier`. Subsequent waits get exact `trace_event_id` signal edges for `stream_queues.py` while `EventSlot` retires immediately (`state == Completed && queue_refs == 0 && active_leases == 0`)!
     - On cancel: snapshot `PollMargins` FIRST, then `Timeline::cancel_all()` revokes all active leases, clears queues/readiness registries, increments slot generations (so stale `EventRef`/`LeaseId` returns `ErrorCode::invalid_reference`), and confirms `total_active_leases() == 0` before setting `cleanup_confirmed: true`.

2. **Streaming `ExecutionInputs` (`prologue.execution_inputs.v2`) vs Observed Input Compatibility (`p-sol` L233–234)**:
   - Verified `src/python/prologue/verification/structure/execution_inputs.py:405–427`: `NativeInputs.run()` emits a single JSON document `{context_values, actors, ingress, notifications, transfers, layouts?}` consumed by `basis: {mode:"measured", measured_input_path}`.
   - Verified `global-blueprint.md §5.1 L759`: *"trace 与 execution_inputs 以有界记录、O(1) writer 内存直接写目标暂存，按需发布"*.
   - **Adopt `p-sol` L233–234**:
     - Keep `ExecutionInputs::read` importing the existing single-JSON observed document (typed `JsonCursor`, zero `nlohmann`) for `measured` basis compatibility.
     - Stream resident `outputs.execution_inputs_path` as $O(1)$-RAM JSONL (`header` with `"schema_version": "prologue.execution_inputs.v2"` and explicit `basis`, followed by `ingress`/`step`/`notification`/`transfer` records with bounded inline/generation-retired context, ending with `{"kind":"end","complete":true}` when space permits). Reject `modeled`/`nominal`-provenance streams as independent measured truth.

---

### C7 — `CoarseGraph` Accessors, `serving_io.cpp` Trap & 4-Wave Convergence

1. **`CoarseGraph` Accessors: `const std::vector<T>&` (`p-neon`/`p-sol`) Beats `std::span<const T>` (`p-carb`)**:
   - Returning `const std::vector<T>&` (`const & noexcept`, `const && = delete`) for `resources()`, `scopes()`, `events()`, `work()`, `edges()` (and `const std::shared_ptr<const StructuredValue>&` for `environment()`):
     - Shrinks `CoarseGraph` from 64 B to 16 B (`static_assert(sizeof(CoarseGraph) == sizeof(std::shared_ptr<const GraphBuilder>))`) and restores `std::copyable<CoarseGraph> && std::movable<CoarseGraph>`.
     - Implicitly converts to `std::span<const T>` at every span call site **while also preserving `.at()` and `const std::vector<T>&` parameter compatibility** with minimal diff!
   - `GraphBuilder` retains its six plain mutable public fields.

2. **`core/legacy/serving_io.cpp` Link Trap Caught (`p-sol` L49 vs `p-carb` L107)**:
   - Verified in `src/engine/core/performance/service_model.cpp:56`: `BoundedCurve` calls `read_nonnegative_integer(values[1], "service knot")`, defined in `src/engine/core/legacy/serving_io.cpp:17`!
   - **`p-carb` L107's deletion of `core/legacy/serving_io.cpp` would fail to link `prologue_performance`!**
   - **Decision**: Move `read_requests` to cleanroom `core/contracts/serving.{hpp,cpp}`, delete only `read_requests` from `core/legacy/serving_io.cpp`, and keep `read_integer`/`read_nonnegative_integer` inside quarantined `prologue_performance_legacy` until Stage 5 deletes `core/legacy/` cleanly. (`core/legacy/context_values.hpp` can be deleted in Wave 4 once all serving/tools callers migrate to `core/contracts/context_values.hpp`.)

3. **Converged 4-Wave Execution Plan (Every Wave Compiles Under `-Werror` & Keeps Tests Green)**:
   - Both `p-neon` (Waves 0–6) and `p-carb` (Waves 1–5) suffered an intermediate broken-CTest window between their C++ protocol cutover wave and their Python/test cutover wave. **`p-sol`'s 4-Wave sequencing eliminates that window completely**:
   - **Wave 1 (Contracts, `CoarseGraph` 16B Accessors, `LegacyCostBridge`, Cleanroom Offline `tools/` & `Publication`)**:
     - `CoarseGraph` accessors, Stage 3 `ErrorCode`s (`diagnostic.hpp` + `common/diagnostic.py`), `checked_sub`, `Publication`/`StorageBudget` (pre-`.tmp` zero-quota check), cleanroom `ContextValues`, `read_requests`/`read_parameters`, `LegacyCostBridge` (`prologue_performance_legacy` with `PRIVATE nlohmann_json` & retained `serving_io.cpp`), cleanroom `tools/{main,commands,execution_trace,local_graphs}.*`, GCC hardening flags (`-fstack-protector-strong -ftrivial-auto-var-init=zero`), preserve `--version-json` (`tools/version.hpp` + `-DPROLOGUE_BUILD_ID="audit"`). Keep legacy `tools/serving.cpp` compiling through Wave 3.
     - *Gate*: Release build + `stage1_header_check` + **5/5 CTests PASS**.
   - **Wave 2 (Transactional Resource State Machines & Physical-vs-Logical `GraphDependencies`)**:
     - Cleanroom `KvPool` (4-state bitmap, 2-phase `plan`/`commit`, `Prepend` vs `DeferredSorted` atomic merge/failure + `[4] + [2,8]` golden), `PrefixIndex` (split/pin/zero-ref evict), generational `SlotPool`, batch-atomic `ResourceService`, physical-vs-logical `GraphDependencies` (RAW/WAR/WAW preserved across logical pool free).
     - Create `tests/stage3_timeline.cpp` with **PBT #1** (`KvPool`/`PrefixIndex`/`SlotPool` oracle) and **PBT #2** (`GraphDependencies` RAW/WAR/WAW oracle).
     - *Gate*: Release build + `stage3_timeline` PASS + **5/5 CTests PASS**.
   - **Wave 3 (`LeaseId` + `CompletedFrontier`, Fixed-Point `Timeline`, `PollMargins`, Tagged `EvidenceGap`, Streaming `ExecutionInputs` & `$O(T)$` History Deletion)**:
     - Cleanroom `Timeline` (`LeaseId` + scalar `CompletedFrontier` zero-lease tails + 7-key same-ns fixed point + shared `max_same_ns_events` default `1,000,000` + `cancel_all()` + cleanroom `replay`), 5-tuple `CommKey` `CommunicationLinks` (frozen `sglang_contract.json` `PayloadRule`), `PollMargins` (exact L809 witness + late same-ns exclusion + pre-cleanup snapshot + zero-overhead disabled mode), nested `StructuralGap` (`selection.cpp` + strip `without_fields("preparation")` in `adapters/sglang/actions.cpp`), `nominal` `1 ns` / legacy `modeled` cost diagnostic / `scan_gaps`, shared `expand_action`, streaming `prologue.execution_inputs.v2`.
     - Strip `$O(T)$` history (`retain_preparation`, `admissions`, `steps`, `work["preparation"]`, `replay`, `prior_requests`) across `sglang/control/flow.py`, `sglang/shared/{selection,calls,batches}.py`, `sglang/acquisition/recipes/scheduler.py`, `sglang/observation/scheduler_samples.py`, and remove `from __future__ import annotations` across all touched Python files.
     - Expand `tests/stage3_timeline.cpp` with **PBT #3** (fixed-point determinism + stall budget), **PBT #4** (`LeaseId` + cancel), and **PBT #5** (`PollMargins` oracle).
     - *Gate*: Release build + `stage3_timeline` PASS + **5/5 CTests PASS**.
   - **Wave 4 (Atomic Resident UDS v2 Protocol, Broker, Host Client, Full `header_audit.cmake` Enrollment & 7/7 Dual-Python Gates)**:
     - C++: Concrete `ControlPeer` (`AF_UNIX`, `0700` `lstat`, `SO_PEERCRED`, 4B BE `u32`, `min=512 B`, `max=8 MiB`, `EINTR`/short-IO/`MSG_NOSIGNAL`), closed v2 Management & Worker codecs, `prologue serve --management-socket <path>` (1-reactor + 1-`std::jthread` worker + `eventfd`), content-addressed immutable asset cache, delete `serve-batch`/v1 `serve`/`StreamPeer`/`core/legacy/context_values.hpp`, split `prologue_serving` / `prologue_performance_legacy`, enroll 100% of `core/serving/**`, `core/performance/legacy_cost_bridge.hpp`, and `tools/**` in `header_audit.cmake` (+ zero `throw`/`try`/`catch` scan).
     - Python: Rewrite `common/control_peer.py` (delete `StreamPeer`), `sglang/control/**` + `pytorch/control.py` (delete stdio & `--batch`, Worker v2 + `ready(bootstrap)` -> `rank_plan` -> `ready(initialized)`, `waiting` zero-clock-advance, `reset(next_epoch)` + dirty retirement, `teardown`), unified `ResidentClient` + `ResidentPrediction` in `host/workflow/prediction.py` (delete `PredictionProcess`/`PredictionPeers`/`PredictionSession`, Docker non-root `--user` UID alignment, `--storage-bytes 0` RAM scratch), update `exploration.py`, `targets.py`, `options.py`, `predict.py`, `replenishment.py`, `verification/{autonomous,structure,local_graphs,envelope}.py`, `example/coarse_graph/{run,holdout,matrix}.py`, physically delete `example/coarse_graph/benchmark_{speedup,stage2}.py`.
     - Tests & Gates: Migrate `stage1.py` & `stage2.py` to v2, create `stage3.py` + `worker_fixture.py` (including **PBT #6**: real-socket UDS v2 chunking/backpressure/cross-language framing), register `stage3_resident_jobs` & `stage3_timeline_and_gaps` in `CMakeLists.txt` and `host/cli/self_check.py` (7 suites).
     - *Gate*: Release build + `stage1_header_check` + static ELF `readelf` + Codex guardrail scan + **7/7 CTests `< 1.65 s` (hard `< 2.0 s`)** & `prologue-cli self-check < 5.0 s` on **both** Python 3.12.3 and Python 3.11.15 (`0` NPU card-seconds).

---

## Residual Edge Cases to Pin in `plan-final.md`

1. **`eventfd` + `std::jthread` shutdown ordering**: Management reactor must NOT close an owner fd before flushing its final `run_job` terminal response (except on owner EOF, where cleanup still drains `jthread` before accepting a new job).
2. **`PROLOGUE_BUILD_ID` in `header_audit.cmake`**: `src/engine/tools/version.hpp:12` expands `PROLOGUE_BUILD_ID` unconditionally; `header_audit.cmake` MUST pass `-DPROLOGUE_BUILD_ID="audit"` (or `version.hpp` guards with `#ifndef`) so standalone header auditing of `tools/version.hpp` passes under `-Werror`.
3. **6 Constructive Seeded PBT Families (zero-dep `pbt_seed.hpp` + `PROLOGUE_PBT_SEED`)**: Keep ALL 6 independent-oracle PBT families from the 3 plans combined (KvPool/PrefixIndex/SlotPool, GraphDependencies RAW/WAR/WAW across logical release, Timeline fixed-point + stall budget, LeaseId lifecycle + `CompletedFrontier` + cancel, PollMargins signed oracle incl. late same-ns visibility miss, and real-socket UDS v2 framing chunking + backpressure).
