# Stage 3 Planning Mandate — Resident Control Protocol v2, Resource State Machines & Fixed-Point Simulation Engine (`mandate.md`)

## 1. Stage 3 Authoritative Scope & Governing Contracts

Stage 2.5(b/c) is sealed and committed at `2ff6b63` (`Must Fix == 0, Should Improve == 0`). Stage 3 executes the clean-slate first-principles refactoring of the **accelerator-free resident control runtime, resource state machines, and nanosecond fixed-point timeline simulation engine**, strictly governed by:
- [`docs/multi-agent-worflow-20261130/global-blueprint.md`](../../global-blueprint.md): **Chapter 5 (§5.1–§5.5)**, **§2.1** (`src/engine/core/serving/**`, `src/engine/tools/**`, `common/control_peer.py`, `host/workflow/{prediction,exploration,targets}.py`, `sglang/control/**`, `sglang/shared/{selection,calls,batches}.py`, `pytorch/control.py`), **§2.2** (`stdio 与两轨预测` + `历史调度载荷`), and **§7.5 (`L967–968`)**.
- [`.agents/skills/modern-code-paradigm/SKILL.md`](../../../../.agents/skills/modern-code-paradigm/SKILL.md) (**Revision 2.0**, Laws 1–9 + `references/{cpp23-boundaries,python311-boundaries,codex-guardrails-and-gates,algebraic-verification}.md`) and [`docs/review-contract.md`](../../../review-contract.md) (§3.3 `D4–D9`).
- Task-matched global skills (`writing-plans`, `codebase-design` + `DEEPENING.md` + `DESIGN-IT-TWICE.md`, `ponytail`, `python-dev`, `property-based-testing`).

### Strict Boundaries
- **NEVER read or touch**: `.personal/`, `docs/note.md`.
- **READ-ALLOWED, WRITE-FORBIDDEN**: `third_party/sglang` (`4e155ecc`), `src/shared/cost_families.json` (frozen until Stage 5), `src/shared/sglang_contract.json` (unless a proven Stage 3 requirement exists — check §4.2/§5.1 carefully: Stage 3 reads the existing contract!), `docs/windows/`, `data/`.
- Planners are **100% READ-ONLY** on repository source files and **MUST NOT read peer `plan-*.md` files** during Phase 1 blind planning (`0` NPU card-seconds).

---

## 2. Core Technical Requirements to Specify in Full Detail

Your implementation plan MUST specify exact file lists (Create / Modify / Delete), exact C++23 & Python 3.11+ types/signatures, wave boundaries (each leaving a compiling, green tree), and exact unit + seeded PBT acceptance tests across all 6 subsystems:

### 2.1 Unified v2 Management & Worker UDS Protocol (`§5.1`)
1. **Framing & Transport (`core/serving/controller/control_peer.hpp/.cpp` + `common/control_peer.py`)**:
   - Private `AF_UNIX/SOCK_STREAM` sockets (`0700` parent directory + peer UID/ownership check); 4-byte big-endian `u32` length + UTF-8 JSON (`1..negotiated max_frame`, hard ceiling `8 MiB`); full `EINTR`, short-read, short-write, and EOF handling; loss of frame sync closes socket and cancels owning job; exceeding `max_frame` on inline response emits structured `frame_too_large` (never silently truncates or switches to file).
2. **Management Channel v2 (`{v:2, id, op, body}` -> `{v:2, id, ok:true, body}` | `{v:2, id, ok:false, error:Diagnostic}`)**:
   - Strictly increasing positive `int64` `id`; **4 operations ONLY**: `hello`, `run_job` (`simulate` | `expand_action`), `cancel_job` (idempotent `cancelling` / `already_finished`), `shutdown`.
   - Exact `simulate` (`basis: modeled | measured | nominal`, `limits: {storage_bytes, max_same_ns_events}`, `scan_gaps`, `poll_margins`, `outputs`) and `expand_action` (`structure_path`, `action_path`, `storage_bytes`, `result_path?`) input/output contracts, `--storage-bytes 0` zero-disk-write invariant (`allowance_exhausted` before writing when budget exceeded), and streaming `O(1)` memory writers for `trace` & `execution_inputs` with `partial_outputs` (`complete: false`) on `cancelled`/`stalled`.
3. **Worker Channel v2 (`{v:2, job_id, world_epoch, turn, kind, body}` with `kind ∈ {"turn", "reply"}`)**:
   - Merged `turn` (`{command, replies}` with `command.op ∈ {"advance", "await_progress", "hello", "reset", "teardown"}`) and `reply` (`{progress, calls, ack?}` with `progress ∈ {"ready", "waiting", "quiescent"}`), strict `waiting` vs `quiescent` distinction (`waiting` NEVER advances virtual time!), `call_id = [world_epoch, rank, seq]`, strict `unit` (`{type:"unit", value:null}`), closed `resource` / `transport.post` / `transport.wait` / `collective` schemas, and `reset` (`next_epoch`) / `teardown` Broker world reuse & failure isolation (`control_reset_failed`, `control_teardown_failed`, `control_timeout`).

### 2.2 Cleanroom C++23 Migration of `serving/` & `tools/` + Deletion of `stdio` / `serve-batch` / $O(T)$ History (`§5.2`, `§2.2`)
1. **Purge `nlohmann::json`, `throw`/`try`/`catch`, and `core/legacy/` from ALL of `src/engine/core/serving/**` and `src/engine/tools/**`**:
   - Migrate `serving/` and `tools/` (`main.cpp`, `commands.cpp`, `serving.cpp`, `execution_trace.cpp`, `local_graphs.cpp` until Stage 6) onto `Result<T>` (8 B boxed `Diagnostic`), `StructuredValue`/`JsonCursor`, and enroll `serving/` + `tools/` headers in `header_audit.cmake`! (Verify exact narrow bridge to `core/performance/` which stays until Stage 5, AND verify whether `CoarseGraph`'s 6 `const T&` reference members can now cleanly become inline `const` accessors across `graph/`, `templates/`, `serving/`, `tools/`, and the 3 `performance/` files!)
2. **Atomic Deletions & Consumer Cutover (`§2.2` L504–505, `§7.5` L967–968)**:
   - Delete `StreamPeer` / `stdio` job mode, `serve-batch` CLI, socketless / batch mode in `sglang/control/entry.py`, dual-track `PredictionSession`/`PredictionProcess`, and **physically delete `example/coarse_graph/benchmark_speedup.py` and `example/coarse_graph/benchmark_stage2.py`**.
   - Migrate `host/workflow/{prediction,exploration,targets}.py`, `host/cli/commands/predict.py`, `verification/autonomous/autonomous.py`, `verification/structure/structure.py`, and `example/coarse_graph/{run,holdout,matrix}.py` onto the unified v2 resident job client; retain `prologue instantiate` and `prologue execute` as thin public CLI wrappers over the unified core.
   - Strip $O(T)$ retained control history / `preparation` / `replay` payloads across `sglang/control/flow.py`, `sglang/shared/{selection,calls,batches}.py`, `sglang/acquisition/recipes/scheduler.py`, `sglang/observation/scheduler_samples.py` (while checking carefully whether C++ `timeline` fixed-graph replay hook for `verification/fixed/fixed_graph.py` is still needed until Stage 4 deletes `verification/fixed/*`, or how Stage 3 keeps existing CLI/tests green without breaking Stage 4's scope!).
   - Strip `from __future__ import annotations` from all Stage 3 touched Python modules (`sglang/shared/{batches,configuration,expert_layout,kv_layout,metadata_calls}.py`, `sglang/control/**`, `pytorch/control.py`, etc.).

### 2.3 `KvPool` Bitmap + `DeferredSorted`, `PrefixIndex`, `SlotPool` & `GraphDependencies` (`§5.3`)
- `KvPool`: `O(pages)` bitmap (`FreeOrdered / FreeDeferred / Owned / Cached`) + owner/prefix/generation + cache borrow `refs`; pre-check entire batch before mutating; `Prepend` vs `DeferredSorted` transactional merge-on-demand (`ordered=[4], deferred=[2,8], need=2 -> [2,4,8] -> [2,4]`; `need=4 -> atomic failure without sorting/partial alloc`) and explicit `flush`.
- `PrefixIndex` split/evict consistency (`refs == 0`), `SlotPool` (`Free / Reserved / Bound` + generation), `GraphDependencies` (`RAW / WAR / WAW` across address domains/pages/slots/offsets; logical release never revokes in-flight causal dependencies), and `Communication` (`world/epoch/channel/sequence/operation` pairing).

### 2.4 Explicit `LeaseId` & Same-Nanosecond Multi-Event Fixed-Point Timeline (`§5.3`)
- Explicit `LeaseId = (event_index, generation, owner_kind, owner_key)` covering `PendingReturn` (`returned`/`caller_returned`), unconsumed observation/producer, unpaired communication, stream frontier, and in-flight state (`tails_` does NOT keep events alive); immediate lease/readiness revocation on `cancel_job` and stale-generation rejection.
- Same-ns fixed-point drain ordered deterministically by `(stage, kind, epoch, actor, action_id, lane_order, event_slot)` with shared per-`t` `max_same_ns_events` budget (default `1,000,000`, reset only when `t` advances), cycle/new-ID-churn `stalled` termination with `{t, consumed_budget, frontier}`, and checked `int64` arithmetic.

### 2.5 Unified Signed Poll Exit Distance (`§5.4`) & Tagged `EvidenceGap` (`§5.5`)
- `margin_ns = checked_sub(poll_ns, ready_ns)` across `input`, `completed`, `pd_ready` (`all` vs `any`, `margin >= 0` ready only when committed in the current or earlier microstep fixed point, `ready_min_nonnegative`, `miss_max_negative`, `poll_count`, `exact_ties`, `pending_count` vs pre-cleanup snapshot `terminal_pending_count`; zero allocation/overhead when `poll_margins == false`).
- `EvidenceGap = StructuralGap | CostGap`: emit tagged `StructuralGap` (`{kind:"structural", action_id, reason, ...}` without `WorkKey`/`PrimitiveSignature`) on template miss; before Stage 5's physical cost cutover (`§7.5 L968`), unmodeled costs in `modeled` mode terminate with diagnostic via the existing cost module (**never** emit fake physical `CostGap`s!), while `nominal` uses `1 ns` and records cost gap summaries cleanly.

### 2.6 Stage 3 CTest Acceptance (`stage3_resident_jobs`, `stage3_timeline_and_gaps`) & Zero-Dep Seeded PBTs
- Register `stage3_resident_jobs` and `stage3_timeline_and_gaps` alongside the 5 Stage 1–2 suites (**7/7 CTests PASS** in **`< 2.0 s`** and `prologue-cli self-check` **`< 5.0 s`** on **both** Python 3.12.3 and Python 3.11.15, using real `AF_UNIX` sockets, zero boundary mocks!).
- Specify non-tautological zero-dependency seeded PBTs (`std::mt19937_64` / `random.Random`) for `KvPool` (`Prepend`/`DeferredSorted`/radix invariants), UDS framing/chunk splits, same-ns fixed-point determinism & `max_same_ns_events` stall detection, `LeaseId` lifecycle/cancellation, and signed `margin_ns`.

---

## 3. Role Deliverables (Phase 1 Blind Planning)

- **`p-neon-s3`** (`gemini-4-neon-xhigh`): `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/plan-neon.md` (Primary focus: deep-module decomposition, `serving/`+`tools/` cleanroom C++23 architecture, `CoarseGraph` accessor cutover assessment, and `ponytail` deletion of ceremony/legacy seams; full coverage of §2.1–2.6).
- **`p-carb-s3`** (`gemini-4-carbon-high`): `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/plan-carbon.md` (Primary focus: UDS v2 wire state machines, cross-stage consumer migration safety with Stage 4 `fixed_graph` & Stage 5 `CostGap`, `LeaseId`/fixed-point/`margin_ns` mathematical invariants, and `<2.0s` dual-Python CTest + PBT design; full coverage of §2.1–2.6).
- **`p-sol-s3`** (`gemini-4-hydrogen-low` thin wrapper -> `codex exec --ephemeral -s read-only`): `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/plan-sol.md` (Primary focus: exact file-by-file C++23 & Python 3.11+ signatures, call-site inventory across all touched files, wave split, and concrete golden/negative test vectors; full coverage of §2.1–2.6).
