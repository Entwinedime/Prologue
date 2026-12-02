# Stage 3 Round 1 Cross-Debate & Adjudication Brief (`brief-debate-r1.md`)

All three Stage 3 Round 1 blind reviews are on disk:
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/review-r1-neon.md` (`4 Must Fix / 6 Should Improve / 3 Nit`)
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/review-r1-carbon.md` (`4 Must Fix / 4 Should Improve / 1 Nit`)
- `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/review-r1-sol.md` (`20 Must Fix / 5 Should Improve / 0 Nit`)

Read all three Round 1 review reports in full and verify every disputed or nuanced claim directly against:
1. `/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md` (Ch.5 §5.1–§5.5, §2.1, §2.2, §7.5)
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md`
3. `/home/prologue/src/shared/sglang_contract.json` (frozen)
4. Actual repository source code in `/home/prologue/src/` (read-only — DO NOT modify any repo files!).

## Key Cross-Examination Questions to Resolve Explicitly
1. **Deduplicate & Confirm True Findings**: Group overlapping findings across `R1-NEON-*`, `R1-CARBON-*`, and `R1-CODEX-*` into unified root-cause clusters, confirming which are genuine `Must Fix` / `Should Improve` / `False Positive or Spec-Change Overreach`.
2. **Scrutinize Wire-Affecting or Architectural Claims**:
   - **`R1-CODEX-11` (Resource ordinals vs §5.1 wire schema)**: `global-blueprint.md` §5.1 L770 and `spec.md` §1 C2 specify `state_slots` `bind{field,request,slot}` / `release{field,slot}` (`slot: int`) and `release_pages{pages: [int, ...]}`. Verify what authority checks `ResourceService` ALREADY enforces or SHOULD enforce server-side (e.g., request-ownership / reserved-vs-bound state / single-use eviction-grant consumption per rank/epoch) **without breaking §5.1's closed wire schema**!
   - **`R1-CODEX-08` (`transport.wait` context vs `sglang_contract.json` & §5.1 `wait{ticket}`)**: Verify `global-blueprint.md` §5.1 L772 (`wait 为 {ticket}`) and `execution_inputs.py` / `cpu_messages.cpp` — how does measured wait identity matching work in baseline vs Stage 3, and what is the exact clean fix consistent with §5.1?
   - **`R1-CODEX-19` (Offline `prologue execute` vs `simulate`)**: `prologue execute` takes an already-instantiated fixed `CoarseGraph` + timing JSON (no SGLang task/templates/Broker), whereas `simulate` runs a multi-action SGLang workload. Verify whether `commands.cpp` `execute` has any real defect or whether `R1-CODEX-19` conflates fixed-graph execution with session simulation.
   - **`R1-CODEX-13` & `R1-CODEX-14` / `R1-NEON-07` (`ServingSession` fixed-point reply order & `Timeline::legacy_retention = true` + `EventOrder{}` collision)**: Confirm the exact clean architecture to eliminate `legacy_retention = true` (`GraphDependencies`, `CpuMessages`, `NativeController` owning `LeaseId`s directly) and ensure external Worker replies are published strictly after draining same-timestamp internal completions to a fixed point.
   - **`R1-CODEX-06` + `R1-CODEX-07` + `R1-CARBON-03` + `R1-NEON-03` + `R1-CARBON-01` (Whole-turn preflight/commit atomicity across C++ `NativeController` & Python `Broker`, `StructuralGap` `retire` vs `reset`, rank crash `EOFError` vs `quiescent`)**: Confirm the unified design so partial turns never commit or leak `ok: true` replies on `teardown` and abnormal rank exits never masquerade as `quiescent`/`stalled`.
   - **`R1-CODEX-04` + `R1-NEON-02` + `R1-CARBON-02` (Multi-output `Publication` `prepare()` sealing before `begin_publication`, `failure_` propagation, `created_parents_` cleanup, `cleanup_confirmed` accuracy, post-sim cancel `PollMargins` & `partial_outputs`)**: Confirm the unified commit protocol.
   - **`R1-CARBON-05` / `R1-CODEX-22` (`ExplorationTask` multi-target resident daemon + multi-epoch Broker reuse + `cached=True`)**: Confirm exact scope so `ExplorationTask` genuinely reuses resident engine + Broker across compatible targets per worker slot without breaking isolation on dirty reset/gap.

## Output Format
Write your concise, high-precision cross-debate report (`debate-r1-neon.md` / `debate-r1-carbon.md` / `debate-r1-sol.md`) listing:
1. Unified Deduplicated Issue Table (`Confirmed Must Fix`, `Confirmed Should Improve`, `Rejected / Reframed to Spec-Preserving Fix`),
2. Exact spec-preserving design rulings on the 7 questions above.
