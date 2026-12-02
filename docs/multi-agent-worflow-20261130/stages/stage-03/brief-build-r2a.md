# Stage 3 Round 2 Remediation — Sub-Wave 2A (`brief-build-r2a.md`: C++ Engine, Daemon, Publication, Resources, Timeline & Gaps)

You are executing **Stage 3 Round 2 Remediation — Sub-Wave 2A (C++ Engine & `stage3_timeline.cpp`)** in `/home/prologue` on branch `refactor/clean-architecture`.

## Mandatory Reading Before Writing Code
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/rulings-r1.md` (Authoritative Round 1 Rulings — read **in full**!).
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md`.
3. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`) and `/root/.codex/skills/ponytail/SKILL.md` (Do NOT read `modern-cpp/SKILL.md`).

## Hard Boundaries & Constraints
- **Forbidden Paths**: NEVER read or touch `.personal/` or `docs/note.md`. NEVER modify `docs/windows/`, `data/`, `third_party/sglang`, `src/shared/sglang_contract.json`, or `src/shared/cost_families.json`.
- **No `git commit` or `git push`**.
- **Cleanroom C++23 Discipline**: Maintain **100% standalone `-Werror` audit** in `src/engine/tests/header_audit.cmake` across all `contracts`, `graph`, `templates`, `adapters/sglang`, `serving`, and `tools` headers & `.cpp` files (`0` `nlohmann`, `0` `core/legacy/`, `0` `throw`/`try`/`catch`, `0` `without_fields` or post-hoc `.members().erase()`!).

## Exact Sub-Wave 2A Scope (All C++ Items in `rulings-r1.md` + `stage3_timeline.cpp`)

1. **`R1-MF-01` (`hello.nonce` Escaped Byte Bound & Atomic Handshake)**:
   - In `tools/job_protocol.cpp`, enforce `hello.nonce` `1..64` decoded UTF-8 bytes AND `<= 64` JSON-escaped content bytes (excluding surrounding quotes).
   - In `tools/serving.cpp` (`ManagementReactor::handle`), serialize and verify the `hello` reply fits `hello->max_frame` **before** setting `client.hello = true`, `client.max_frame`, and `client.peer.set_limit(...)`.

2. **`R1-MF-02` (C++ Half — Management Correlation, Independent `POLLIN | POLLOUT` Backpressure & UDS Edge Safety) + `R1-SI-01` (Exact RFC 6901 Pointers)**:
   - Poll `POLLIN` independently of `POLLOUT` (`POLLIN | (writing ? POLLOUT : 0)` when inbound buffer allows) in `ManagementReactor` (`tools/serving.cpp`), enforce a bounded outbound byte queue per client (closing + cancelling owned job on overflow), recheck `connections_.contains(id)` after `settle()`, clamp `timeout_ms = std::max(0, timeout_ms)` in `wait_socket()`, and retry `EINTR` + handle `EAGAIN`/`EINPROGRESS` (`POLLOUT` + `SO_ERROR`) in `FramedUdsPeer::connect()` (`control_peer.cpp`).
   - Preserve unambiguous positive root `"id"` when `yyjson_read` succeeds on syntactically valid JSON that fails `JsonDocument` conversion due to inner duplicate keys or `int64` overflow in `body`, returning a correlated `{v:2, id, ok:false, error:Diagnostic}` (while still closing immediately on malformed framing, invalid JSON syntax, missing/duplicate/non-positive root `id`, or non-increasing `id` reuse that aliases an outstanding request).
   - Fix all hardcoded `Diagnostic.pointer` values (`R1-SI-01`): parameterize `conflict(pointer, detail)` (`"/id"`, `"/op"`, `"/body/job_id"`) and pass exact quota pointer (`"/body/input/storage_bytes"` on `expand_action`, `"/body/input/limits/storage_bytes"` on `simulate`, `"/limits/storage_bytes"` offline).

3. **`R1-MF-03` (`Publication` Pre-Commit Sealing, `failure_` Propagation, Parent Unwind & Honest `cleanup_confirmed`)**:
   - In `ExecutionTrace::prepare(bool complete = true)` and `ExecutionInputsWriter::prepare(bool complete = true)`, check `failure_` first, write the terminal `"end"` record (`complete`), re-check `failure_`, and `fsync` **before** `begin_publication(phase)` so `finish()` performs **zero** writes, **zero** quota reservations, and **zero** extra file `fsync`s (only `renameat2(RENAME_NOREPLACE)` + parent dir `fsync`).
   - Publish `trace` and `execution_inputs` **before** `result.json` / `gaps.json`, and unwind newly created destination files + empty `created_parents_` bottom-up on rollback (guarding `if (next == ancestor) break;` in `Publication::open()`).
   - Unify terminal state settlement so any post-simulation or pre-simulation cancellation preserves real `PollMargins` snapshot and `complete: false` `partial_outputs`, and `ResidentAssets::retire(reason)` returns `bool` reflecting actual `teardown` confirmation (`cleanup_confirmed: retired`).

4. **`R1-MF-04` (Immutable In-Memory `ResidentAssets` & Dense Pool Capacity Bounds)**:
   - Read template and performance files into memory **once**, compute SHA-256 on that buffer, parse from memory, and keep the parsed `JsonDocument` snapshot inside `ResidentAssets` / `ServiceCosts` / `LegacyCostBridge` so lazy domain binding never reopens a potentially deleted path.
   - Enforce checked dense-container capacity bounds (e.g. `<= 16,777,216` units per dense pool) in `ServingSettings::make`, `KvPool::declare_resources`, and `SlotPool::declare`, returning `ErrorCode::limit` with exact pointer before vector allocation.

5. **`R1-MF-05` (C++ Half) + `R1-MF-07` (C++ Half) + `R1-MF-08` + `R1-SI-03` + `R1-SI-04`**:
   - **Whole-Turn Prepare/Commit in `NativeController`**: Run 1-call and multi-call turns through one uniform prepare/commit path (removing `turn->calls.size() > 1` guard!). Validate all call schemas, typed `action` parameters, `wake`/`completed`/`stopped`/`read_result` preconditions, `pending_reads_` uniqueness (reserved at admission), `collective` / `transport` preflight, and staged `ResourceService` preparation **before** committing domain state, trace records, or `peer_.replies_`. On any error, discard uncommitted state and `ok: true` replies and emit `peer_.fail(...)`.
   - **`StructuralGap` Retires Broker**: In `tools/serving.cpp`, call `assets.reset()` **only** when `result.has_value()` (`status == "done"`); on `StructuralGap` (`!gaps.empty()`), call `assets.retire("template_gap")` while preserving `status == "gap"`.
   - **`transport.wait` Wait-Site Context (`R1-MF-07` C++ Half)**: Accept closed `protocol` call `{"record": {"kind": "transport.wait_context", "ticket": ticket, "execution": {"in_flow": bool, "operation": str, "work": obj}}}` coalesced before `transport.wait{"ticket": ticket}` in the same turn (validating same rank, epoch, ticket, `operation == post_op + "_wait"`, single-use consumption) and pass that wait-site `execution` into `CpuMessages::wait` (keeping bare `transport.wait{"ticket": ...}` working as fallback!).
   - **Communication Authority, Split Receive Checked Arithmetic & Unpaired Drain (`R1-MF-08`)**: Require `CpuMessages` `messages_` (unpaired posts) to be empty before `shutdown_ready()` returns `true`; enforce same-instance declared group & operation authority on `collective` and `transport.post` (including `group` in `transport.post`'s pairing key, endpoint-direction proof on `transfer` `[src, dst]`, and `checked_add` + `checked_mul` + transpose checks on `splits.receive`).
   - **Zero `without_fields`/`.erase()` (`R1-SI-03`) & $O(1)$ Ingress Poll Scan (`R1-SI-04`)**: Eliminate `without_fields` / `.members().erase()` in `native.cpp`, `execution_inputs.cpp`, and `commands.cpp` (carry `group` in a typed C++ struct and stage `ResourceService` touched-state deltas cleanly), and use the sorted ingress cursor in `NativeController::receive_input` instead of scanning the full `rounds` suffix.

6. **`R1-MF-09` (Server-Side Issued Resource Authority & Pinned Prefix Guard)**:
   - Keep §5.1 wire ordinals (`slot: int`, `pages: [int]`) unchanged. Track issued `SlotLease` reservations/bindings and single-use `EvictionGrant`s (`pending_evictions_`) per rank/epoch inside `ResourceService` (validating the entire `release_pages` batch before consuming grants), and require `prefixes_.borrow_refs(prefix.node) > 0` for non-empty cached prefixes in `KvPool::prefix_pages()` (`ErrorCode::conflict` if `borrow_refs == 0`, without adding an implicit pin).

7. **`R1-MF-10` (Strict Fixed-Point Reply Publication & Zero-`legacy_retention` `LeaseId`s) + `R1-MF-11` (PD `PollMargins`)**:
   - Drain all ready work and zero-delay internal descendants at `t = timeline_.now_ns()` in 7-key order to a fixed point (staging outgoing replies locally) **before** publishing an external Worker reply batch, charging `timeline_.next_microstep()` once per same-`t` reply-driven microstep.
   - Replace `order == EventOrder{}` with `std::optional<EventOrder>`, migrate `GraphDependencies`, `CpuMessages`, and `NativeController::notices_` to explicit `LeaseId`s, set `legacy_retention = false` in `sglang_session.cpp`, and remove synthetic `legacy_retention_` / `legacy_completed_` / `Timeline::retain()`.
   - Fix `NativeController::track_pd_poll` (`R1-MF-11`): store originating `query` action ID + polled PD transition (`kv_ready` vs `kv_success`) on `PendingRead` (inspecting what the native PD adapter polled) so an earlier `kv_ready` never masks a sender `kv_success` miss!

8. **`R1-MF-12` (Unified `scan_gaps`, Exact Geometry & Recipe Operands) + `R1-MF-13` (`ExecutionInputs` Bounds) + `R1-SI-02` (Layer Cycle) + `R1-SI-05` + `R1-SI-06`**:
   - Break `core/templates/` <-> `core/serving/` cycle (`R1-SI-02`) by moving `evidence_gaps.{hpp,cpp}` (and template-level gap qualification) into `core/contracts/` / `core/templates/` so `core/templates/` has **zero** `#include "core/serving/..."` and `prologue_templates` compiles zero `core/serving/` files; update `header_audit.cmake` & `CMakeLists.txt`.
   - Wire one unified deduplicating frontier scanner into `ServingSession::run` (`R1-MF-12`), reporting `scan_truncated`, `scan_basis`, `scan_visit_bound`, `remaining_frontier`, and accumulated `requests`/`completed_requests` in `summary`; share `qualify_geometry` + `state_summary["recipe"]` across `build()` and `probe()` (failing qualification rather than clamping when `tokens > allocated_tokens`, and preserving bounded current-cut `context`, `callers`, `continuation` for `BatchOperands.cut()`).
   - Carry a bounded `rejected_layout` witness in structured `Diagnostic.detail` (`R1-MF-14` C++ half) when measured `ExecutionInputs` rejects a layout.
   - Replace unbounded `std::getline` in `ExecutionInputs` (`R1-MF-13`) with a chunk-bounded line reader (`max_record_bytes`), and stream bounded per-entry `context_value` / `layout` records in `prologue.execution_inputs.v2`.
   - Document `overflow` vs `integer_overflow` in `checked_duration.hpp` (`R1-SI-05`), and extend `stage3_timeline.cpp` PBT Family #1 (`R1-SI-06`) to exercise multi-token/multi-page prefix interior splits (`split_count > 0` asserted!) + unit tests for bounded `ExecutionInputs` & `KvPool` unpinned-bind rejection.

## Mandatory Sub-Wave 2A Verification Before Writing Receipt
Run inside `prologue-modeling:ubuntu24.04` (and `prologue-sglang-env:ubuntu22.04` for CTest):
1. `cmake --build build/engine-rel -j 24` (`prologue`, `prologue_static`, `prologue_local_graphs_static`, `stage1_header_check`, `stage3_timeline`)
2. `./build/engine-rel/stage3_timeline` across default seed + `0x33A1` + `0x33B2` (`< 1.0 s`)
3. `ctest --test-dir build/engine-rel --output-on-failure --parallel 7` (7/7 PASS `< 2.0 s`; update any `stage3.py` expectation if an old buggy pointer like `"/body/job_id"` was asserted)
4. Verify zero `nlohmann` / `core/legacy` / `throw` / `without_fields` in `serving/` & `tools/`, zero `core/serving/` includes inside `core/templates/`, unchanged `sglang_contract.json` SHA-256, and `0` `__pycache__`/`.pyc` under `src/`.

Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-r2a.md` on disk and output ONLY a concise 3-line summary as your final message.
