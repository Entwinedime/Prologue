# Stage 3 Round 1 Blind Deep Code Review Brief (`brief-review-r1.md`)

You are conducting **Stage 3 — Round 1 Independent Blind Deep Code & Architecture Review** on `/home/prologue` (`refactor/clean-architecture`, baseline `2ff6b63` + Stage 3 Waves 1–4 working tree).

## Authoritative Contracts & Skills to Check Against
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md` (Stage 3 Authoritative Spec C1–C7, 4 Waves, Acceptance Matrix).
2. `/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md` (Ch.5 §5.1–§5.5, §2.1, §2.2, §7.5 `L968`).
3. `/home/prologue/docs/review-contract.md` (Severity Rubric: `Must Fix`, `Should Improve`, `Nit`; §3.3 `D4–D9`).
4. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0` Laws 1–9), `codebase-design`, `ponytail`, `python-dev`, `property-based-testing`, and `verification-before-completion` *(Note for Codex reviewer: do NOT read `modern-cpp/SKILL.md`; rely on `modern-code-paradigm/SKILL.md` v2.0 and `review-contract.md`)*.
5. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-w4.md`.

## Strict Read-Only Workspace Rule
- **DO NOT modify, create, or delete any tracked or untracked source/build files in `/home/prologue`** (except `r-neon-s3r1` writing `review-r1-neon.md` and `r-carb-s3r1` writing `review-r1-carbon.md`; `r-sol-s3r1` outputs its report via `-o review-r1-sol.md`).
- **NEVER read `.personal/` or `docs/note.md`**.
- Do NOT read any other reviewer's `review-r1-*.md` (this is an independent blind review).
- If you run verification commands inside containers, always pass `--network none -e PYTHONDONTWRITEBYTECODE=1` and write any temporary test outputs strictly inside `/tmp` inside the container, never mutating `build/engine-rel` or `build/engine-rel-py311` concurrently with other reviewers!

## Deep Review Focus Areas (Full-Code Audit)
1. **Wire & Protocol Exactness (`C1`, `C2`, `C3`)**:
   - Management v2 (`hello`, `run_job` for `simulate` & `expand_action`, `cancel_job`, `shutdown`), exact closed keys, `outputs` array vs map, `cancelled`/`stalled` 3+1-key schema, `kMinNegotiatedFrameBytes = 256` & `<= 8 MiB` ceiling, constant `frame_too_large` fallback across both large success and large diagnostic responses, `ManagementReactor` + `std::jthread` job owner race-freedom, multi-client ownership (`conn_id`, non-owner `cancel_job`/`shutdown` rejection), owner EOF cancellation, `ResidentAssets` cache soundness, `--storage-bytes 0` end-to-end (`0` disk bytes + `/dev/shm` cleanup), Docker `--user uid:gid` & `SO_PEERCRED` verification.
   - Worker v2 (`turn`/`reply`, `advance`/`await_progress`/`hello`/`reset`/`teardown`, `progress: ready|waiting|quiescent`, `ready + []` rejection, `unit = {"type":"unit","value":null}` everywhere including single-op `resource.args.operation`, `ready` two-phase rank bootstrap, old-epoch `reset` ack vs `control_reset_failed` Broker retirement, fork single-thread check + FD hygiene, 20 `resource` calls, `transport.post`/`wait`, 14 `collective` rules, whole-turn transactional rollback).
2. **Resource State Machines, Hazards, Timeline, Leases & `PollMargins` (`C4`, `C6`)**:
   - `KvPool` 2-bit bitmap, `Prepend` vs `DeferredSorted` `[4]+[2,8]` atomic merge & failure rollback, eviction grant lifecycle, `PrefixIndex` split/pin/evict (`refs == 0`), `SlotPool` generations, `GraphDependencies` generational logical initialization vs physical `RAW`/`WAR`/`WAW` surviving logical release, checked arithmetic (`checked_sub`, interval bounds).
   - 7-kind `LeaseId` registry (dual `PendingReturn`, observation + producer, unpaired comm, active stream frontier, in-flight state), `CompletedFrontier{completed_ns, trace_event_id}` zero-lease tails (`O(in-flight)` memory + exact `stream_queues.py` signal edge after slot reuse), 7-key fixed-point drain & shared `max_same_ns_events` budget (fresh-ID cycle proof), `PollMargins` (`by_gate`, 7-field `MarginWitness`, microstep visibility, late same-ns microstep `k' > k` exclusion, pre-revocation terminal snapshot, zero-allocation disabled path).
3. **`EvidenceGap`, Pre-Stage-5 Cost Rule, `$O(T)$` History Removal & Modern Code Paradigm v2.0 (`C5`, `C7`)**:
   - Nested `{kind, action_id, reason, body}` `StructuralGap` (`[4,4]` vs `[1,7]`, page fragment geometry, `0` `work_key`/`primitive_signature`), `modeled` cost miss terminating via Management `Diagnostic` before action/file commit (`0` `cost-gap.json` sidecar, `0` forged `CostGap`), `nominal` `1 ns * repeat_count`, complete `$O(T)$` `preparation`/`replay` history removal across Python & C++, dual-mode `ExecutionInputs` (`measured` monolithic + `prologue.execution_inputs.v2` JSONL streaming).
   - Paradigm v2.0 & Ponytail audit: deep modules without pass-through ceremony or dead helpers, `CoarseGraph` 16B value semantics, 100% `serving/` + `tools/` enrollment in `header_audit.cmake` (`0` `nlohmann`/`core/legacy`/`throw`), Python 3.11+ (`0` `from __future__ import annotations`, narrow `except`, `slots=True, frozen=True`), and non-tautological PBT oracles in `stage3_timeline.cpp` and `stage3.py`.

## Required Output Format
Structure your report with:
1. **Overall Grade & Gate Verdict** (`Must Fix` count, `Should Improve` count, `Nit` count).
2. **Findings** — Each finding MUST carry an ID (`R1-<AGENT>-01`, ...), severity (`Must Fix` | `Should Improve` | `Nit`), exact file + line anchor(s), concrete failure trace / counterexample / contract violation, and minimal clean architectural fix.
3. **Verified Strengths & Algebraic/PBT Evidence Audit** (confirming whether the 6 PBT families are genuinely non-tautological and whether any cross-stage preservation seam broke).
