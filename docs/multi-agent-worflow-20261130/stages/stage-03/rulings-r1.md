# Stage 3 Round 1 Authoritative Rulings & Surgical Remediation Spec (`rulings-r1.md`)

**Synthesized From**: `review-r1-{neon,carbon,sol}.md` and `debate-r1-{neon,carbon,sol}.md` (adjudicating all 47 raw findings across all 3 independent reviewers against `global-blueprint.md`, `stages/stage-03/spec.md`, and frozen `src/shared/sglang_contract.json`).

Every item in **Section 1 (Must Fix)** and **Section 2 (Should Improve & Nits)** MUST be resolved cleanly in this round, while strictly obeying **Section 3 (Frozen Contract Guardrails — Rejected Overreaches)** so Round 2 3-way review achieves **`0 Must Fix, 0 Should Improve`**.

---

## 1. Mandatory Fixes (`Must Fix` — 14 Unified Root-Cause Clusters)

### `R1-MF-01` (`NEON-01`, `CODEX-01`) — `hello.nonce` Escaped Byte Bound & Atomic Handshake Commit
- **Defect**: `tools/job_protocol.cpp:130-137` checks decoded UTF-8 byte length (`<= 64`), allowing control characters (e.g. `"\x01" * 64` -> `384` JSON-escaped bytes -> `543`–`561` B reply) to exceed `max_frame = 256`. Worse, `tools/serving.cpp:495-502` mutates `client.hello = true`, `client.max_frame`, and `client.peer.set_limit(...)` *before* verifying that the `hello` reply fits `hello->max_frame`.
- **Required Fix**:
  1. Amend C2/C3 nonce validation in `tools/job_protocol.cpp`: require `hello.nonce` to be non-empty UTF-8 (`1..64` decoded bytes) whose **JSON-escaped string content** (excluding surrounding quotes) is ALSO `<= 64` bytes, guaranteeing every valid `hello` response (`<= 241` B even at `id = INT64_MAX`) fits `max_frame >= 256` while preserving UTF-8 and exact echo.
  2. In `ManagementReactor::handle` (`tools/serving.cpp`), serialize and size-check the `hello` response against `hello->max_frame` **before** committing `client.hello = true`, `client.max_frame`, and `client.peer.set_limit(...)` so a failed `hello` never latches handshake state.

### `R1-MF-02` (`CODEX-02`, `CODEX-03`, `NEON-09`) — Management Correlation, Independent Read/Write Backpressure & UDS Edge Safety
- **Defects**:
  1. `serving.cpp:430-436` polls `client.peer.writing() ? POLLOUT : POLLIN`, suppressing owner `cancel_job` / `shutdown` / half-close EOF whenever outbound bytes are queued, with unbounded `output_` growth (`control_peer.cpp:136`).
  2. `ResidentClient._read_body` (`common/control_peer.py:262-306`) does not strictly validate `simulate` `outputs` as a list of closed receipts, `gaps` list, or `poll_margins` against the pending request's kind/flags, and `control_peer.py:183` rejects valid server-clamped `MIN_FRAME_BYTES <= hello["max_frame"] <= max_frame`.
  3. On syntactically valid JSON frames where `yyjson` succeeds at syntax level with an unambiguous positive root `id` (`1..INT64_MAX`) and no duplicate root `id`, inner duplicate keys or out-of-range integers in `body` fail DOM conversion (`contracts/json.cpp:18, 61`) before `serving.cpp` can return a correlated `Diagnostic`.
  4. `FramedUdsPeer::connect` (`control_peer.cpp:89-98`) omits `EINTR` and nonblocking `EAGAIN`/`EINPROGRESS` (`POLLOUT` + `SO_ERROR`) handling; `wait_socket` (`L161`) has `std::clamp` UB if `timeout_ms < 0`; `ManagementReactor::run` (`serving.cpp:450`) must check `connections_.contains(id)` after `settle()`.
- **Required Fix**:
  1. Poll `POLLIN` (whenever inbound buffer permits) **independently** of `POLLOUT` (`POLLIN | (writing ? POLLOUT : 0)`), cap queued outbound bytes per Management client (disconnecting + cancelling owned job on overflow), recheck `connections_.contains(id)` before `service()`, clamp `timeout_ms = std::max(0, timeout_ms)` in `wait_socket()`, and handle `EINTR` + `EAGAIN`/`EINPROGRESS` in `FramedUdsPeer::connect()`.
  2. In Management frame decoding (`job_protocol.cpp` / `json.cpp`), when raw `yyjson_read` succeeds and root is an object with a single unambiguous positive `int64` `"id"`, preserve that `id` if full `JsonDocument` conversion fails on inner duplicate keys / integer overflow so Management replies with a correlated `{v:2, id, ok:false, error:Diagnostic}` (while still closing immediately on malformed framing, invalid UTF-8/JSON syntax, missing/non-positive/duplicate root `id`, or non-increasing `id` reuse that aliases an active request).
  3. Tighten Python `ResidentClient` validation of `hello["max_frame"]` and operation-specific `run_job` response bodies (`outputs` list, receipt keys/types, `poll_margins` presence iff requested, `gaps` schema).

### `R1-MF-03` (`CODEX-04`, `NEON-02`, `CARBON-02`, `NEON-13`) — Atomic Multi-Output `Publication` Sealing, Parent Cleanup & Honest `cleanup_confirmed`
- **Defects**:
  1. `ExecutionTrace::prepare()` (`execution_trace.hpp:47`) and `ExecutionInputsWriter::prepare()` (`execution_inputs.hpp:94`) ignore latched `failure_`, and `finish()` appends terminal `"end"` records + reserves quota + triggers a second `fsync` **after** `begin_publication(phase)` and after `result.json` was already renamed onto disk (`serving.cpp:325-354`).
  2. Post-simulation errors while `phase == JobPhase::cancelling` (`serving.cpp:314, 329-335`) bypass `partial_outcome()`, falling into `run_job()` (`L373-378`) which fabricates empty `PollMargins{}`, drops `partial_outputs`, and skips `assets.retire()`.
  3. `ResidentAssets::retire()` (`serving.cpp:166-169`) discards `worker_->teardown(reason)` and `interrupted()` (`L233`) hardcodes `"cleanup_confirmed": true`.
  4. `Publication::~Publication()` (`publication.cpp:94-101`) leaves newly created `created_parents_` directories on disk when staging fails/rolls back, and `Publication::open` (`L111-116`) lacks `if (next == ancestor) break;`.
- **Required Fix**:
  1. Make `ExecutionTrace::prepare(bool complete = true)` and `ExecutionInputsWriter::prepare(bool complete = true)` check `failure_` first, write the terminal `"end"` record (`complete`), re-check `failure_`, and `fsync` **before** `begin_publication(phase)` — so `finish()` performs **zero** record writes, **zero** quota reservations, and **zero** extra file `fsync`s (only `renameat2(RENAME_NOREPLACE)` + parent dir `fsync`). Publish `trace` and `execution_inputs` **before** `result.json` / `gaps.json` (and track renamed outputs created by this attempt so if a later rename/dir-sync fails before terminal return, newly created outputs & empty `created_parents_` unwind cleanly without touching pre-existing identical files).
  2. Unify terminal settlement (`done` / `gap` / `stalled` / `cancelled` / `error`) through one atomic state decision: if `cancelling` won (including during post-sim staging/reset or pre-sim startup), preserve the real pre-revocation `PollMargins` snapshot and publish valid `complete: false` partial streams (`partial_outputs`).
  3. Make `ResidentAssets::retire(reason)` return `bool` (`true` iff no Worker was attached or `teardown` succeeded; `false` after closing/quarantining `worker_` when teardown fails/times out), and set `"cleanup_confirmed"` from actual logical revocation + Worker retirement confirmation.
  4. Unwind empty newly created `created_parents_` bottom-up in `Publication::~Publication()` when `!visible_`, and guard `if (next == ancestor) break;` in `Publication::open()`.

### `R1-MF-04` (`CODEX-05`, `CODEX-20`) — Immutable Snapshot `ResidentAssets` & Dense Pool Capacity Bounds
- **Defects**:
  1. `ResidentAssets` (`serving.cpp:58-143`) hashes a path and reopens it separately (TOCTOU), and `ServiceCosts` (`service_times.cpp:18`) retains Job 1's filesystem path for lazy domain binding (breaking Job 2 when Job 1's scratch file is deleted even though bytes match!).
  2. `ServingSettings::make()` (`contracts/serving.cpp:58-64`), `KvPool::declare_resources()` (`kv_pool.cpp:22, 75`), and `SlotPool::declare()` (`slot_pool.cpp:8-15`) accept `INT64_MAX`-scale token/slot counts with `1`-token pages, aborting the `-fno-exceptions` daemon during vector allocation.
- **Required Fix**:
  1. Read asset bytes into memory **once**, compute SHA-256 on those exact bytes, parse from that immutable buffer, and retain the parsed `JsonDocument` snapshot inside `ResidentAssets` / `ServiceCosts` so lazy domain binding never reopens a filesystem path.
  2. Enforce explicit checked dense-container capacity bounds (e.g., max pages / max request slots / max state-slot pool capacity within safe representable & memory limits such as `<= 16,777,216` units per dense pool) in `ServingSettings::make`, `KvPool::declare_resources`, and `SlotPool::declare`, returning structured `ErrorCode::limit` with exact field pointer before allocating vectors.

### `R1-MF-05` (`CODEX-06`, `CODEX-07`, `CARBON-03`, `CARBON-08`, `NEON-03`, `NEON-10`) — Whole-Turn Preflight/Commit Atomicity & `StructuralGap` Retirement
- **Defects**:
  1. C++ `NativeController` (`native.cpp:468`) skips `resources.preflight` when `turn->calls.size() == 1` (omitting `peer_.fail`), and in multi-call turns commits `collectives_`, mutates pools/transport/trace, and queues `ok: true` replies before validating later calls (`action` typed `parameters`, `wake`, `completed`, `stopped`, `read_result`, duplicate `query` `pending_reads_`). On failure, `teardown` sends queued `ok: true` replies which `broker.py:237-240` delivers to live workers!
  2. On `StructuralGap` (`serving.cpp:309-315`), C++ calls `assets.reset()` while `running_calls_` / `Broker.world.awaiting` still hold live calls; Python `Broker._finish()` (`broker.py:158-163`) checks only `self.bootstrap` (missing `world.awaiting`, `collectives.pending`, `transfers.pending`), `_advance` wakes ranks before validating the whole reply batch, and `reset`/`teardown` replies run outside `_finish()`'s `try/except` without duplicate/ownership checks.
- **Required Fix**:
  1. **C++ Whole-Turn Prepare/Commit**: Run 1-call and multi-call turns through one uniform prepare/commit pipeline. Validate all call schemas, typed `action` parameters, `wake`/`completed`/`stopped`/`read_result` preconditions, `pending_reads_` uniqueness (reserving query slot at admission so duplicate coalesced queries cannot leak leases), `collective` / `transport` preflight, and staged `ResourceService` preparation **before** committing domain state, trace records, or `peer_.replies_`. Stage turn replies locally; on any turn error, discard uncommitted state and `ok: true` replies and emit `peer_.fail(...)`.
  2. **`StructuralGap` Retires Broker**: In `serving.cpp`, call `assets.reset()` **only** on quiescent `done`; on `StructuralGap` (`status == "gap"`), call `assets.retire("template_gap")` while preserving and returning the `gap` result.
  3. **Python `Broker` Whole-Turn Reply Validation & Strict `reset`**: Preflight the entire `turn.replies` list (unique `call_id`s, live membership in `bootstrap` / `world.awaiting`, expected `result["type"]`, bootstrap plan agreement) before waking any rank or mutating state, inside `_finish()`'s `try/except` for `reset`/`teardown`. Never deliver `ok: true` replies to `world` during `teardown`. On `reset` (after settling legitimate terminal idle/input parks via bounded stop), reject with `control_reset_failed` in the **old** epoch and retire if `bootstrap`, `world.awaiting`, `collectives.pending`, `transfers.pending`, or unfinished PP/PD state remains non-empty.

### `R1-MF-06` (`CARBON-01`, `NEON-03c`, `CARBON-09a`) — Post-Priming Rank Crash Detection & Graceful `SIGTERM -> SIGKILL` Reaping
- **Defects**: `NativeCalls._collect()` (`broker.py:408-420`) adds raw pipe `EOFError` channels to `self.stopped` even when `"stopped"` was never sent, causing crashed workers to report `"quiescent"` -> Management `ok: true, status: "stalled"`; `context.join(timeout=0)` can raise uncaught `ProcessRaisedException`/`ProcessExitedException`; `workers.py:287-300` ignores `process.exitcode` and calls `kill()` immediately after `terminate()` with zero wait.
- **Required Fix**:
  1. Only mark a rank channel `stopped` upon receiving its explicit `{"kind": "stopped"}` handshake (or after explicit `stop_ranks()` halt). Treat unexpected pipe `EOFError`, sentinel wakeup for an unstopped rank, `ProcessRaisedException`/`ProcessExitedException`, or non-zero `process.exitcode` (when not intentionally force-killed on cancel/teardown) as a structured rank failure (`ProtocolError` / `RuntimeError` propagated cleanly to Worker/Management error diagnostic, and `control_reset_failed` if detected at `reset`).
  2. In `NativeWorkers.serve_job` (`workers.py:291-298`), insert a bounded `join` grace window (e.g. `0.25 s` shared deadline across live children) between `process.terminate()` and `process.kill()`.

### `R1-MF-07` (`CODEX-08`) — Measured `transport.wait` Execution Context via Frozen `protocol` Opcode
- **Defect**: `pytorch/control.py:25` (`MetadataWork.wait`) dropped `self.context.get()`, and `cpu_messages.cpp:263-280` copies the post's `work` and `in_flow`, breaking measured CPU wait identity matching when `wait()` executes in a different scheduler/serving context than `isend`/`irecv`.
- **Required Spec-Preserving Fix** (**zero** edits to `sglang_contract.json`, keeping `transport.wait` strictly closed `{"ticket": ...}` per §5.1 L772!):
  1. Restore `{"key": self.handle, "execution": self.context.get()}` in `pytorch/control.py:25` (`MetadataWork.wait`).
  2. In `Broker` (`broker.py:345`), when `execution` is present, coalesce a frozen `protocol` call `{"record": {"kind": "transport.wait_context", "ticket": ticket, "execution": execution}}` immediately before `transport.wait{"ticket": ticket}` in the same turn.
  3. Validate that closed `protocol` record in `NativeController` (matching same rank, epoch, ticket, `operation == post_op + "_wait"`, single-use consumption paired with `transport.wait` in that turn) and use its wait-site `in_flow` and `work` in `CpuMessages::wait` (falling back to post-derived context only when bare `transport.wait{ticket}` is sent by raw protocol fixtures).

### `R1-MF-08` (`CODEX-09`, `CODEX-10`, `CARBON-03c`) — Communication Group Authority, Split Receive Checked Arithmetic & Unpaired Drain Check
- **Defects**:
  1. `CpuMessages::shutdown_ready()` (`cpu_messages.cpp:417-425`) ignores unpaired async `messages_` entries once `post` returned and no `wait` is pending, letting orphaned routes exit `status: "done"`.
  2. `NativeController::collective` (`native.cpp:353-428`) allows cross-instance rank mixes, lacks declared group/operation authorization, omits endpoint-direction validation on paired `transfer` (`group: [src, dst]`), and omits `checked_add` / `checked_mul` byte-closure checks on `splits.receive`. `transport.post` (`native.cpp:259-263, 317`) drops `group` from its pairing descriptor.
- **Required Fix**:
  1. Require `messages_` (unpaired posts) to be empty before `CpuMessages::shutdown_ready()` returns `true` (reporting unresolved routes via stalled/error diagnostic instead of `done`).
  2. Require all ranks in `collective.group` and `transport.post.group` to belong to the **same** declared native instance and support the declared operation/channel; include canonical `group` in `transport.post`'s pairing key; preserve declared `group` order where order encodes split positions or `transfer` `[src, dst]` endpoints (verifying distinct `[src, dst]` direction roles on `transfer` and canonicalizing/checking group agreement across participants); and check `checked_add` + `checked_mul(recv_rows, row_stride_bytes)` + transpose compatibility on `splits.receive` alongside `splits.send`.

### `R1-MF-09` (`CODEX-11`, `CODEX-12`) — Server-Side Issued Resource Authority & Pinned Prefix Residence Guard (Preserving §5.1 Integer Ordinals)
- **Defects**:
  1. `ResourceService` (`service.cpp:108, 144, 307`) reconstructs `SlotLease` / `PageReturn` from current occupancy (`slots.current(*slot)`, `pool_.return_handle(id)`) rather than tracking issued reservation/grant authority per rank/epoch.
  2. `KvPool::prefix_pages()` (`kv_pool.cpp:96-118`) accepts cached non-empty prefix nodes even when `borrow_refs == 0` (unpinned/evictable at bind time!).
- **Required Spec-Preserving Fix** (**keep §5.1 integer ordinals `slot: int` and `pages: [int]` 100% unchanged!**):
  1. Track issued `SlotLease` reservations/bindings and single-use `EvictionGrant`s inside `ResourceService` (scoped to the rank/epoch pool, cleared on reset): `state_slots.bind` requires a live issued reservation (or idempotent bind for the exact same delivered request & generation); `state_slots.release` verifies the issued reservation/bound generation; `release_pages` resolves each page strictly against either a single-use `pending_evictions_` grant (validated across the whole batch before consuming any grant) or a live `Owned` page belonging to a delivered request.
  2. In `KvPool::prefix_pages()`, require any non-empty cached prefix node (`!binding->empty()`) to be currently pinned (`prefixes_.borrow_refs(prefix.node) > 0` / protected from eviction at bind time), returning `ErrorCode::conflict` if `borrow_refs == 0`! *(Do NOT add an implicit pin inside `bind_prefix` itself — SGLang's explicit `prefix.lock(node, true/false)` continues to own pin counts, keeping `stage3_timeline.cpp:183-195` and `cache_unfinished_req` 100% intact!)*

### `R1-MF-10` (`CODEX-13`, `CODEX-14`, `NEON-07`) — Strict Fixed-Point Reply Publication & Zero-`legacy_retention` `LeaseId` Ownership
- **Defects**:
  1. `ServingSession::run()` (`session.cpp:57-142`) loops back into `control_.plan()` and flushes external Worker replies while zero-delay completions at `now_ns` remain queued, and pure-RPC same-`t` control exchanges bypass `next_microstep()` budget charging.
  2. `sglang_session.cpp:364-366` constructs `Timeline` with `legacy_retention = true` (adding synthetic `++queue_refs` to every completed slot until a later `retain()` sweep), and `timeline.cpp:309` (`order == EventOrder{}`) collides on valid `(actor=0, action_id=0, lane_order=0)`.
- **Required Fix**:
  1. Make `ServingSession::run()` drain all ready work and zero-delay internal descendants at `t = timeline_.now_ns()` in 7-key order to a **complete fixed point** (accumulating outgoing replies locally) **before** publishing an external Worker reply batch; charge `timeline_.next_microstep()` once per same-`t` reply-driven microstep so pure-RPC ping-pongs share `max_same_ns_events` until `t` strictly advances.
  2. Replace `order == EventOrder{}` with `std::optional<EventOrder>` (so `(0, 0, 0)` never triggers legacy lane numbering), migrate `GraphDependencies` (`values_`, `signals_`, `observations_`), `CpuMessages`, and `NativeController::notices_` from raw `std::size_t` retention to explicit `LeaseId`s, set `legacy_retention = false` in production `sglang_session.cpp` (and delete `legacy_retention_` / `legacy_completed_` / `Timeline::retain()` completely if `Timeline::replay` also needs zero synthetic retention!).

### `R1-MF-11` (`CODEX-15`) — PD `PollMargins` Transition Qualification & True Query `poll_action_id`
- **Defect**: `NativeController::track_pd_poll` (`native.cpp:752-765, 1074-1123`) lumps `kv_ready` and `kv_success` for the same request into one `PollMode::any` gate (allowing an earlier `kv_ready` reservation to produce a false nonnegative ready hit when polling sender `kv_success`!) and records `read_result`'s Worker call ordinal instead of the originating `query` action ID.
- **Required Fix**: Preserve the originating `query` action ID and sampling timestamp on `PendingRead`, qualify the exact PD readiness transition (`kv_ready` vs `kv_success`, role, request, generation) actually polled by the native PD adapter (`control/pd.py`), and evaluate `PollGate::pd_ready` strictly against candidates for that polled transition.

### `R1-MF-12` (`NEON-04`, `CODEX-16`, `CODEX-17`) — Unified Deduplicating `scan_gaps`, Exact Physical Geometry & Bounded Recipe Operands
- **Defects**:
  1. `ServingSession::run` (`session.cpp:75-91`) bypasses `expand_action.cpp::scan_gaps()` (no deduplication against triggering gap or across ranks, `truncated` never computed/emitted in `summary`, `serving.cpp:300-324` drops `requests`/`completed_requests` counters on `gap`).
  2. `SessionActionGraphs::probe()` (`sglang_session.cpp:65-70`) omits `state_summary["recipe"]`; `build()` (`L46-53`) strips current-cut `context`, `callers`, and `continuation` needed by `BatchOperands.cut()` (`batches.py:252-290`); `qualify_geometry` (`L85-101`) silently skips missing requests/slots and clamps `tokens` to `resident->allocated_tokens`.
- **Required Fix**:
  1. Route production `ServingSession::run` and tests through **one unified deduplicating frontier scanner** over actions whose prerequisites are genuinely committed, deduplicating against the triggering gap by qualified input + gap identity, setting and reporting `scan_truncated` + `scan_basis` + `scan_visit_bound` + `remaining_frontier` + accumulated `requests`/`completed_requests` in `summary`.
  2. Share one `qualify_geometry` + `state_summary["recipe"]` helper across `build()` and `probe()`: fail qualification (rather than silently skipping/clamping!) when applicable physical extent exceeds `allocated_tokens` or lacks required slot/request bindings, and preserve bounded current-cut `context`, `callers`, and `continuation` required by `BatchOperands.cut()` (with zero `$O(T)$` prior-step history).

### `R1-MF-13` (`CODEX-18`, `NEON-08`) — `ExecutionInputs` Bounded Line Reader & Bounded Dictionary Records
- **Defects**: `ExecutionInputs::read` / `read_stream` (`execution_inputs.cpp:130, 183`) calls unbounded `std::getline` before checking `max_record_bytes`, and `ExecutionInputsWriter` packs all `context_values` and `layouts` into a single `header` record that can exceed the `8 MiB` JSONL record cap on valid `<= 64 MiB` monolithic measured inputs.
- **Required Fix**: Replace `std::getline` with a chunk-bounded line reader enforcing `max_record_bytes` *before* unbounded allocation, and emit bounded `context_value` / `layout` dictionary records in `prologue.execution_inputs.v2` (with stable IDs reconstructed on `ExecutionInputs::read`) so memory and record sizes stay strictly bounded regardless of dictionary count.

### `R1-MF-14` (`CARBON-04` subset, `CARBON-05`, `CODEX-22`, `CODEX-23`) — Host Workflow Error Closure, Rejected-Layout Witness & Worker-Slot Resident Reuse
- **Defects**:
  1. `targets.py:79` & `autonomous.py:73` raise `KeyError: 'result'` on `status == "cost_diagnostic"` under `zero_quota=True`; `autonomous.py:75` and `structure.py:90` fail to catch `ContractError` (`ValueError`), losing `rejected_layout` divergence witnesses in `StructureVerification`; `targets.py:52-56` misclassifies `ContractError(ALLOWANCE_EXHAUSTED)` / `ContractError(CONTROL_TIMEOUT)` as generic `prediction_failed`.
  2. `ExplorationTask.explore()` (`exploration.py:108-126`, `prediction.py:95-141`) spawns a fresh `prologue serve` process and fresh Docker Broker container per target (and copies the 7.1 MB binary when `zero_quota=False` via `cached=self.zero_quota`), leaving resident asset caching and multi-epoch `Broker` `reset` unused in exploration (`global-blueprint.md` §2.1 `L256`, §6.3 `L911`).
- **Required Fix**:
  1. Handle `cost_diagnostic` (`outcome["error"]`) cleanly in `targets.py` and `autonomous.py`; catch `ContractError` explicitly in `targets.py` (`ALLOWANCE_EXHAUSTED -> AllowanceExhausted`, `CONTROL_TIMEOUT -> prediction_timeout`), `autonomous.py`, and `structure.py` (carrying a bounded `rejected_layout` witness in structured `Diagnostic.detail` so `StructureVerification` reports the exact layout divergence!).
  2. Always launch resident `prologue serve` with `cached=True` (zero per-job 7.1 MB binary copies), and own a reusable `(ResidentEngine + ResidentClient + compatible Broker)` session per `prediction_worker` slot in `ExplorationTask.explore()` — reusing the warm engine + Broker (`reset` to `epoch + 1`) across `done` targets with compatible launch config, replacing only the Broker world after `retire` (`gap` / `cost_diagnostic` / error / dirty reset) while keeping the healthy resident engine alive, and closing all worker-slot sessions idempotently on exit.

---

## 2. Mandatory Quality & Hygiene Improvements (`Should Improve` & `Nit` — All 8 Items Included)

1. **`R1-SI-01` (`NEON-05`, `CARBON-07`) — Exact RFC 6901 `Diagnostic.pointer`s**:
   - Parameterize `conflict(pointer, detail)` in `tools/serving.cpp` (`"/id"` for non-increasing ID, `"/op"` for duplicate `hello` / `closing_` / foreign `shutdown`, `"/body/job_id"` where `job_id` is in `body`) and pass exact quota pointer (`"/body/input/storage_bytes"` on `expand_action` vs `"/body/input/limits/storage_bytes"` on `simulate` / `"/limits/storage_bytes"` offline).
2. **`R1-SI-02` (`NEON-06`) — Break `core/templates/` <-> `core/serving/` Layer Cycle**:
   - Move `evidence_gaps.{hpp,cpp}` (and selection-owned structural gap qualification if needed) below `core/serving/` (into `core/contracts/` / `core/templates/`) so `core/templates/` has **zero** `#include "core/serving/..."` and `prologue_templates` compiles zero `core/serving/` files (`global-blueprint.md` §1.1 upward DAG).
3. **`R1-SI-03` (`CARBON-06`, `CODEX-21`) — Zero `without_fields`/`.erase()` & Staged `ResourceService` Preparation**:
   - Eliminate all remaining `without_fields` and `.members().erase()` in `core/serving/controller/native.cpp` (carry `group` as a typed struct field rather than injecting/stripping it in JSON!), `core/serving/execution_inputs.cpp:345`, and `tools/commands.cpp:298`.
   - Give `ResourceService` a single typed staged preparation/commit path (or lightweight touched-state transaction) avoiding double-parsing and unnecessary full-pool deep copies on small turns.
4. **`R1-SI-04` (`NEON-11`) — $O(1)$ Amortized Ingress `PollMargins` Scan**:
   - In `NativeController::receive_input` (`native.cpp:642-657`), use the sorted ingress cursor (ready rounds + earliest unready round + `O(1)` remaining unready count) instead of allocating/scanning the entire remaining `rounds` suffix on every poll.
5. **`R1-SI-05` (`NEON-12`) — Document Checked Arithmetic Error Codes**:
   - Add a concise 2-line comment in `core/contracts/checked_duration.hpp` documenting `ErrorCode::overflow` (`checked_add`/`mul`/`div`, Stage 1–2 contract) vs `ErrorCode::integer_overflow` (`checked_sub`, Stage 3 `PollMargins` contract).
6. **`R1-SI-06` (`CARBON-09b`) — Multi-Page Prefix Splits in `stage3_timeline.cpp` PBT Family #1**:
   - Extend `randomized_traces()` in `tests/stage3_timeline.cpp` to also generate multi-token / multi-page prefixes (`page_size = 2` or 2–4 token keys sharing 1-page prefixes) with matching reference-model split tracking so PBT Family #1 exercises interior radix splits randomly (`split_count > 0` asserted!).
7. **`R1-SI-07` (`CODEX-24`, `CODEX-25`) — Strengthen `tests/stage3.py` Production-Path Assertions**:
   - Add deterministic vectors in `tests/stage3.py` covering:
     a. `hello.nonce` with 64-byte control escapes (`"\x01" * 64`) rejected cleanly without latching `client.hello = true` (followed by valid `hello` succeeding on the same connection!);
     b. 1-call invalid `resource` turn and multi-call mixed (`resource` + invalid `action`/`wake`) turn asserting exact `TerminalReply` (`ok: false`), zero partial pool/trace mutation, and zero `ok: true` delivery to live ranks during `teardown`;
     c. Post-priming rank crash (`os._exit(1)` / uncaught `RuntimeError` before `"stopped"`) returning a structured failure Diagnostic (NEVER `ok: true, status: "stalled"`!) and rejecting dirty `reset`;
     d. Multi-output quota failure where `result.json` fits remaining `storage_bytes` while `trace.jsonl` latched `allowance_exhausted` (or fails footer quota), asserting `ok: false` AND `not result_path.exists()`;
     e. Cancellation during trace/inputs streaming + post-sim `prepare()` preserving real `poll_margins` witnesses and `complete: false` `partial_outputs`, plus `cleanup_confirmed: false` when Broker `teardown` fails/times out;
     f. Full multi-condition (`action`, `input`, `cpu` async `isend`/`irecv` + cross-context `wait`, `notification`, `transfer`) `prologue.execution_inputs.v2` round-trip, `ExplorationTask` multi-target resident engine + Broker epoch reuse test, and cardless `--storage-bytes 0` scratch cleanup verification through the production launcher path.

---

## 3. Frozen Contract Guardrails (Rejected Overreaches — Do NOT Do These!)
1. **Do NOT alter `src/shared/sglang_contract.json`** (`sha256 == 9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`) or `src/shared/cost_families.json`.
2. **Do NOT change §5.1 resource RPC fields (`slot: int`, `pages: [int]`) to object handles** (`R1-MF-09` enforces authority server-side in `ResourceService`).
3. **Do NOT add extra keys to `transport.wait{ticket}`** (`R1-MF-07` carries wait-site execution context via coalesced `protocol{record}`).
4. **Do NOT wrap offline `prologue execute` in a fake `ServingSession`** (`execute` remains a clean fixed-graph driver over `Timeline` + `ExecutionTrace` + `Publication`).
5. **Keep 7/7 parallel CTest `< 2.0 s` (target `< 1.65 s` on Python 3.12.3) and `prologue-cli self-check < 5.0 s` across BOTH containers!**
