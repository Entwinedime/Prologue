# Stage 3 Phase 2 Cross-Critique Brief (`brief-critique.md`)

All three independent blind Stage 3 plans are on disk:
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/plan-neon.md`
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/plan-carbon.md`
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/plan-sol.md`

## Instructions for Cross-Critique (`critique-by-{neon,carbon,sol}.md`)

Read all three `plan-*.md` documents, verify every divergence directly against `global-blueprint.md` (Ch.5 §5.1–§5.5, §2.1, §2.2, §7.5), `src/shared/sglang_contract.json`, and repository callers at `2ff6b63` (strictly READ-ONLY; NEVER read/touch `.personal/` or `docs/note.md`), and resolve the **7 architectural & wire-contract divergences** below cleanly:

1. **C1 — Resident Daemon Execution Model & CLI Verb**:
   - Compare `p-sol`'s `std::jthread` job worker vs `p-neon`/`p-carb`'s single-threaded `poll({worker_fd, mgmt_fd})` + periodic non-blocking `mgmt_fd` poll every `K` microsteps: check multi-client `hello`/non-owner `cancel_job` handling while a job is running (`global-blueprint.md` §5.1 L745–760), cancellation latency during pure-CPU `measured`/`nominal` loops or output writing, and pick the cleanest race-free design.
   - Pick ONE canonical CLI flag/subcommand (`prologue serve --socket <path>` vs `prologue serve --management-socket <path>` vs `prologue daemon --socket <path>`) after checking `global-blueprint.md` and existing repo conventions.
2. **C2 — Exact Wire Schemas vs `global-blueprint.md` §5.1 & Frozen `src/shared/sglang_contract.json`**:
   - Reconcile every field name and opcode against `global-blueprint.md` §5.1 L745–783 AND the actual contents of `src/shared/sglang_contract.json` (`ipc.management_opcodes`, `ipc.worker_opcodes`, `resource_calls`, `signals`, `collective_payload_consistency`):
     - Management `hello` (`{role:"host",nonce,max_frame}` -> `{role:"engine",nonce,engine_sha256,max_frame}`), `run_job` (`simulate` & `expand_action` inputs, `basis`, `limits`, `outputs` list vs map, `status: done|gap|cancelled|stalled`), `cancel_job`, `shutdown`;
     - Worker envelope (`{v:2,job_id,world_epoch,turn,kind,body}` with `kind ∈ {"turn","reply"}`, `turn.body = {command,replies}`, `reply.body = {progress,calls,ack?}`, `call_id = [world_epoch,rank,seq]`, `unit = {type:"unit",value:null}`), plus `p-sol`'s Worker bootstrap via `ready` (`plan-sol.md` L350) so `sglang_contract.json` remains 100% frozen and respected!
     - Also check `p-carb`'s non-root Docker `--user uid:gid` UID alignment for `SO_PEERCRED` (`plan-carbon.md` L154) and `p-sol`'s `--storage-bytes 0` host/worker scratch rule (`plan-sol.md` L323).
3. **C3 — Minimum Negotiated `max_frame` (`256 B` vs `4096 B`)**:
   - Verify exact byte size of the worst-case minimal `frame_too_large` / `Diagnostic` response envelope and lock ONE exact `kMinNegotiatedFrameBytes` constant (`256` vs `512` vs `4096`) that satisfies `global-blueprint.md` §5.1 L759 AND enables crisp `N` vs `N-1` boundary tests.
4. **C4 — `PollMargins` Witness Schema & Candidate Selection (`global-blueprint.md` §5.4 L806–812)**:
   - Verify `global-blueprint.md` L809 (`by_gate:[{gate,ready_min_nonnegative,miss_max_negative,poll_count,exact_ties,terminal_pending_count}]` with witness object `{poll_action_id,readiness_id,gate,poll_ns,ready_ns,margin_ns,pending_count}` — catching `p-carb`'s scalar simplification!), microstep visibility rule (same-ns event committed in microstep `k+1` is a visibility miss for a poll in microstep `k` and excluded from `ready_min_nonnegative` & `exact_ties`!), and nearest-candidate miss retention.
5. **C5 — `EvidenceGap` (`StructuralGap` & Stage 5 `CostGap`) Wire Shape & Host Consumer Closure (`§5.5` L815–819, `§7.5` L968)**:
   - Reconcile `{kind, action_id, reason, body: {...}}` (`p-sol`) vs flat fields (`p-neon`/`p-carb`) against `global-blueprint.md` L816, and verify exact consumer contracts in `host/acquisition/replenishment.py`, `host/acquisition/rules.py`, `host/performance/requirements.py`, and `verification/core/envelope.py` (including how pre-Stage-5 `modeled` cost misses terminate with diagnostic without emitting fake physical `CostGap`s while keeping `CostRequirements` / Stage 2 tests working!).
6. **C6 — `LeaseId` + `CompletedFrontier` (`tails_` Zero-Lease) & Streaming `ExecutionInputs` (`§5.3` L801, `§5.1` L759)**:
   - Combine `p-sol`/`p-neon`'s complete `LeaseOwner` coverage (`PendingReturn` dual leases on `returned` & `caller_returned`, observation + producer, unpaired comm, in-flight state, active stream frontier) with `p-carb`'s `CompletedFrontier{completed_ns, trace_event_id}` catch (`plan-carbon.md` L341–345) so completed lane/stream tails hold **zero** `EventSlot` lease while `verification/structure/stream_queues.py` still receives exact `trace_event_id` signal edges!
   - Also verify `p-sol`'s streaming JSONL `execution_inputs` (`prologue.execution_inputs.v2`) vs existing `verification/structure/execution_inputs.py` & `measured` basis compatibility.
7. **C7 — `CoarseGraph` Accessor Return Types (`const std::vector<T>&` vs `std::span<const T>`) & Optimal Wave Decomposition**:
   - Check whether `const std::vector<T>&` (`const & noexcept`, `const && = delete`) is strictly cleaner than `std::span<const T>` for existing `CoarseGraph` callers, check `core/legacy/serving_io.cpp` (`read_nonnegative_integer` used by `core/performance/service_model.cpp:56` — `p-sol` L49 catch vs `p-carb` L107 deletion!), and converge on a clean **4-Wave** execution sequence where every wave builds cleanly under `-Werror` and keeps tests green!

## Output Paths
- `p-neon-s3` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/critique-by-neon.md` → post `@coordinator [critique-s3-neon-done]`
- `p-carb-s3` → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/critique-by-carbon.md` → post `@coordinator [critique-s3-carbon-done]`
- `p-sol-s3` (thin wrapper -> `codex exec --ephemeral -s read-only -m gpt-6.2-sol -c model_reasoning_effort="high" -o .../critique-by-sol.md`) → `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/critique-by-sol.md` → post `@coordinator [critique-s3-sol-done]`
