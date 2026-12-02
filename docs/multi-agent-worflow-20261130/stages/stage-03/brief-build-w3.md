# Stage 3 Wave 3 Build Task Brief (`brief-build-w3.md`)

You are executing **Stage 3 — Wave 3** (`LeaseId + CompletedFrontier`, Same-Nanosecond Fixed-Point `Timeline`, `CommunicationLinks`, `PollMargins`, Nested `StructuralGap` & `scan_gaps`, Shared `expand_action`, Dual-Mode `ExecutionInputs`, and Seeded PBT Families #2, #3, #4) in `/home/prologue` on branch `refactor/clean-architecture` (building directly atop completed Waves 1 and 2).

## Mandatory Reading Before Writing Code
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md` (read §1 C4, §1 C5, §1 C6, and §2 Wave 3 in full).
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-w2.md` (Wave 2 baseline).
3. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`), `/root/.codex/skills/property-based-testing/SKILL.md`, and `/root/.codex/skills/ponytail/SKILL.md` (Do NOT read `modern-cpp/SKILL.md`).
4. Current files in `/home/prologue/src/engine/core/serving/*`, `src/engine/core/serving/execution/*`, `src/engine/core/templates/selection.cpp`, `src/engine/adapters/sglang/actions.{hpp,cpp}`, `src/python/prologue/verification/structure/stream_queues.py`, `src/engine/tests/stage3_timeline.cpp`, and `src/engine/tests/header_audit.cmake`.

## Hard Boundaries & Constraints
- **Forbidden Paths**: NEVER read or touch `.personal/` or `docs/note.md`. NEVER modify `docs/windows/`, `data/`, `third_party/sglang`, `src/shared/sglang_contract.json`, or `src/shared/cost_families.json`.
- **No `git commit` or `git push`**.
- **Cleanroom C++23 Discipline**: Zero `nlohmann`, zero `core/legacy/`, and zero `throw`/`try`/`catch` in every Wave 3 purified/added header and `.cpp` file (`execution/{observer,communication,timeline,timing,poll_margins}.*`, `evidence_gaps.*`, `execution_inputs.*`, `service_times.*`, etc.). Enroll every purified Wave 3 header and `.cpp` file in `src/engine/tests/header_audit.cmake`!
- **Always-Green CTest Invariant**: Keep existing `controller/native.cpp`, `session.cpp`, `sglang_session.cpp`, and `tools/serving.cpp` wired cleanly so all 5 registered Stage 1–2 CTests continue to pass 100% until Wave 4's atomic wire/Python switch! Keep `Timeline::replay` operational for Stage 4 (`verification/fixed/fixed_graph.py`).

## Exact Wave 3 Scope

1. **Explicit `LeaseId` Registry + Scalar `CompletedFrontier` (`src/engine/core/serving/execution/timeline.{hpp,cpp}`)**:
   - Define `LeaseId{uint32_t event_index, uint32_t generation, LeaseOwnerKind owner_kind, uint64_t owner_key}` covering all 7 live owner classes (`pending_return`, `caller_return` — two distinct leases even when `returned == caller_returned`, `unconsumed_observation`, `observation_producer`, `unpaired_communication`, `active_stream_frontier`, `in_flight_state`).
   - Validate `(event_index < slots.size() && slots[event_index].generation == generation)` and matching owner on every access/release; reject stale generations with `ErrorCode::stale_generation`.
   - Reclaim a completed `EventSlot` iff `completed && queue_refs == 0 && active_leases == 0`, incrementing `generation`.
   - **Zero-Lease Completed Tails (`CompletedFrontier{Nanoseconds completed_ns, uint64_t trace_event_id}`)**:
     - Completed serial-lane tails (`tails_`) and completed stream-command tails (`stream_last_completed_`) MUST hold **zero** `EventSlot` leases!
     - When an active lane/stream tail event completes, record `{completed_ns, trace_event_id}` (where `trace_event_id` is monotonic and distinct from recyclable `event_index`) and immediately release its `active_stream_frontier` lease so the `EventSlot` can be reclaimed and reused immediately (`O(in-flight)` memory).
     - Subsequent serial-lane heads enforce `Order` from `completed_ns` and emit trace `Order` edges with `source = trace_event_id`; subsequent stream-waits emit zero-delay `Signal` trace edges with exact `(activation, source = trace_event_id, target)` compatible with `src/python/prologue/verification/structure/stream_queues.py:68-88` even after the source `EventSlot` was reclaimed and reused by unrelated events!
   - Job cancellation/revocation entry point: snapshot `poll_margins` (if enabled) **first**, then atomically revoke all job `LeaseId`s, readiness entries, and active generations (`active_leases == 0`).

2. **Same-Nanosecond Fixed-Point Drain & Shared `max_same_ns_events` Budget (`timeline.{hpp,cpp}`, `timing.{hpp,cpp}`)**:
   - Drain earliest virtual time `t` in strict 7-tuple order `(stage, kind, epoch, actor, action_id, lane_order, event_slot)`, independent of hash-map/insertion order, exhausting all zero-delay internal descendants to a fixed point before publishing external replies for that microstep.
   - Same-`t` actions spawned by replies start microstep `k + 1` at `t` and share a single monotonic budget counter against `max_same_ns_events` (default `1,000,000`, positive `int64`), charging every event registration, notification commit, and microstep advance (preventing fresh-ID zero-delay ring bypass!). Reset the counter **only** when virtual `t` strictly advances (`t_next > t`).
   - On budget exhaustion or repeated state with zero progress, return structured `StallOutcome` (`t`, `consumed_budget`, `reason`, deterministic sorted `frontier`) mapped to `ErrorCode::timeline_stalled`.

3. **5-Tuple `CommunicationLinks` (`src/engine/core/serving/execution/communication.{hpp,cpp}`)**:
   - Purify `CommunicationLinks` to cleanroom C++23 (`Result<T>`, zero exceptions), keying collective & point-to-point rendezvous strictly by `(world, epoch, channel, sequence, operation)` (detecting incompatible operations at the same `(world, epoch, channel, sequence)` before pairing!), holding `unpaired_communication` `LeaseId`s while waiting, and checking all 14 frozen `collective_payload_consistency` rules (`8` uniform, `3` split `all_to_all*` including transpose & byte closure, `2` expert `dispatch`/`combine`, `1` `p2p` `transfer`).

4. **`PollMargins` Exact Witness Tracker (`src/engine/core/serving/execution/poll_margins.{hpp,cpp}` or inside `execution/`)**:
   - Implement exact §1 C4 `PollMargins` (`by_gate` in canonical order `["input", "completed", "pd_ready"]`, 7-field `MarginWitness{poll_action_id, readiness_id, gate, poll_ns, ready_ns, margin_ns, pending_count}`, `poll_count`, `exact_ties`, `terminal_pending_count`, `yyjson` serializer).
   - Enforce microstep visibility (`committed && (ready_ns < poll_ns || (ready_ns == poll_ns && committed_microstep <= poll_microstep))`), `all` (`max`) vs `any` (`min`) gates, late same-ns microstep `k' > k` exclusion from `ready_min_nonnegative`, `miss_max_negative`, `exact_ties`, AND `terminal_pending_count`, `O(1)` latest-poll retention per `(gate, readiness_id)` preserving original `pending_count`, `checked_sub(poll_ns, ready_ns)` overflow check, pre-revocation snapshot on cancel/stall/done, and zero-allocation `nullptr` fast path when disabled.

5. **Nested `EvidenceGap` (`StructuralGap` & Stage-5 `CostGap` Codec), `scan_gaps`, `ServiceTimes` & Shared `expand_action`**:
   - Implement cleanroom `EvidenceGap` (`{kind, action_id, reason, body}`) codec per `spec.md` §1 C5:
     - `StructuralGap` (`kind: "structural"`, `reason: "no_declared_candidates" | "unmatched_conditions"`, 9-key `body: {abi_id, action_kind, branch_tag_hint, role, topology, member_lengths_vector, page_table_geometry, mask_kind, state_summary}` with **zero** `work_key`/`primitive_signature`, distinguishing `[4,4]` vs `[1,7]` and equal-length different-fragment page tables).
     - `CostGap` (`kind: "cost"`) codec defined for Stage 5 wire completeness, **never emitted at runtime in Stage 3**.
   - Purify `core/serving/service_times.{hpp,cpp}`:
     - `modeled` routes through `LegacyCostBridge` and terminates before committing the failing action with `ErrorCode::unmodeled` or `ErrorCode::outside_sample_ranges` (`pointer: "/basis/performance_path"`, canonical legacy point JSON in `detail`) — **while keeping a compatibility toggle only if needed by Wave 1–3's legacy `stage2.py:1826` test until Wave 4 migrates `stage2.py`**.
     - `nominal` charges `checked_mul(repeat_count, 1 ns)` per work occurrence (`0 ns` on `Order` edges) and optionally tallies legacy cost misses when `performance_path` is supplied.
   - Implement bounded `scan_gaps` frontier qualification (deduplicated by qualified input + gap identity without committing later dependent work) and cleanroom shared `expand_action` helper (callable by both `prologue instantiate` and Wave 4's `run_job(kind="expand_action")`).

6. **Dual-Mode Cleanroom `ExecutionInputs` (`src/engine/core/serving/execution_inputs.{hpp,cpp}`)**:
   - Purify `ExecutionInputs::read` (`yyjson` + `Result<T>`, zero `nlohmann` / exceptions) to accept **both**:
     1. The monolithic JSON object produced by `verification/structure/execution_inputs.py` (keeping `verify structure` and Stage 1–2 measured tests 100% green), AND
     2. Complete `"prologue.execution_inputs.v2"` JSONL files whose header has `"basis": "measured"` (rejecting `"modeled"`, `"nominal"`, or incomplete/truncated streams as independent measured truth).
   - Implement streaming $O(1)$-RAM `ExecutionInputsWriter` (`prologue.execution_inputs.v2` JSONL: `header`, `ingress`, `step`, `notification`, `transfer`, `end`) atop Wave 1's `Publication` + `StorageBudget`.

7. **Extend `tests/stage3_timeline.cpp` with Deterministic Golden Vectors + Seeded PBT Families #2, #3, #4**:
   - Keep Wave 2's PBT #1 (`Resource & Hazard Oracle`), and add:
     - **Deterministic Vectors**:
       - `LeaseId` dual `PendingReturn` (`returned == caller_returned` releasing one keeps slot alive; releasing second reclaims slot & bumps generation; stale lease rejected); observation + producer; unpaired comm; cancel revocation clearing 100% of leases.
       - `CompletedFrontier` zero-lease tail: complete stream command A -> verify slot reclaimed & reused by unrelated event B -> issue stream wait -> verify emitted trace `Signal` edge still carries A's exact `trace_event_id` (and verify the JSON trace directly against the exact logic of `stream_queues.py`!).
       - Fixed-point & Stall: out-of-order insertion yielding identical 7-key trace; zero-delay fresh-ID loop hitting `max_same_ns_events` -> `timeline_stalled` with exact `(t, consumed_budget, frontier)`.
       - `PollMargins`: blueprint 3-unready-candidates vector (`poll=8`, `ready=9` -> `miss=-1, pending_count=3`; cancel before `ready=9` -> `by_gate[0].terminal_pending_count == 1`); visible same-ns `poll=ready=9` -> `margin=0, exact_ties=1`; late same-ns microstep `k+1` callback excluded from `ready_min_nonnegative`, `miss_max_negative`, `exact_ties`, AND `terminal_pending_count`; `INT64` subtraction overflow rejected.
       - `StructuralGap` & `ExecutionInputs`: `[4,4]` vs `[1,7]` and fragment-geometry distinction; `prologue.execution_inputs.v2` round-trip (`measured` accepted, `modeled`/`nominal`/truncated rejected).
     - **Seeded PBT Family #2 (`Fixed-Point & Budget Oracle`)**: `>= 200` random multi-actor zero-delay + positive-delay DAGs & zero-delay cycles compared against an independent naive list-scan reference simulator (verifying permutation-invariant event trace and exact stall budget accounting).
     - **Seeded PBT Family #3 (`Lease & Generational Slot Recycling Oracle`)**: `>= 200` random sequences across all 7 `LeaseOwnerKind`s + slot completions + cancellations + stream tail waits compared against a naive reference map of live owners & monotonic `trace_event_id`s (verifying zero use-after-reclaim, `O(in-flight)` peak slots even over thousands of sequential stream commands, and 100% lease clearance on cancel).
     - **Seeded PBT Family #4 (`PollMargins Arbitrary-Precision Truth-Table Oracle`)**: `>= 250` random `(poll_ns, poll_microstep)` vs `(ready_ns, committed_microstep)` traces across `input`/`completed`/`pd_ready` (`all` & `any` gates, late same-ns commits, cancellations) compared against an independent brute-force full-history oracle.

## Mandatory Verification Before Writing Receipt
1. Build and run in `prologue-modeling:ubuntu24.04` (`--network none -e PYTHONDONTWRITEBYTECODE=1`):
   - `cmake --build build/engine-rel -j` (`prologue`, `prologue_static`, `prologue_local_graphs_static`, `stage1_header_check`, `stage3_timeline`)
   - `./build/engine-rel/stage3_timeline` across default seed and two explicit seeds (`0x33A1`, `0x33B2`) — verify fast execution (`< 1.0 s`)!
   - `ctest --test-dir build/engine-rel --output-on-failure --parallel 5` (5/5 PASS `< 2.0 s`)
2. Verify in `prologue-sglang-env:ubuntu22.04` (Python 3.11.15):
   - `./build/engine-rel-py311/stage3_timeline` (or static binary) across seeds + `ctest --test-dir build/engine-rel-py311 --output-on-failure --parallel 5` (5/5 PASS `< 2.0 s`).
3. Verify `0` `nlohmann` / `core/legacy` / `throw` in all Wave 1–3 purified files, `sha256sum src/shared/sglang_contract.json` == `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`, and `0` `__pycache__` / `.pyc` under `src/`.

## Required Receipt File
Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-w3.md` directly on disk summarizing modified/added files, `header_audit.cmake` count, `stage3_timeline` deterministic + 4 PBT family results & wall times, dual-container 5/5 CTest wall times, and static ELF verification. Output ONLY a concise 3-line summary as your final message.
