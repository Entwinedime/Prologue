# Stage 3 Round 2 Remediation — Sub-Wave 2B (`brief-build-r2b.md`: Python Protocol/Broker/Host Closure, Resident Exploration Reuse & Full `stage3.py` Acceptance Vectors)

You are executing **Stage 3 Round 2 Remediation — Sub-Wave 2B (Python Control/Host/Verification + `tests/stage3.py` Acceptance Vectors)** in `/home/prologue` on branch `refactor/clean-architecture` (building directly atop completed Sub-Wave 2A).

## Mandatory Reading Before Writing Code
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/rulings-r1.md` (Authoritative Round 1 Rulings — read **in full**, verifying both C++ interfaces landed in 2A and every Python/test item!).
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-r2a.md` (Sub-Wave 2A baseline).
3. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`), `/root/.codex/skills/python-dev/SKILL.md`, `/root/.codex/skills/ponytail/SKILL.md`, and `/root/.codex/skills/verification-before-completion/SKILL.md` (Do NOT read `modern-cpp/SKILL.md`).

## Hard Boundaries & Constraints
- **Forbidden Paths**: NEVER read or touch `.personal/` or `docs/note.md`. NEVER modify `docs/windows/`, `data/`, `third_party/sglang`, `src/shared/sglang_contract.json`, or `src/shared/cost_families.json`.
- **No `git commit` or `git push`**.
- **Cleanroom Python 3.11+ & C++23 Discipline**: Zero `from __future__ import annotations` in Stage-3-touched Python files; narrow exceptions; `@dataclass(slots=True, frozen=True)`; `PYTHONDONTWRITEBYTECODE=1` (`0` `__pycache__`/`.pyc`); if any tiny C++ glue adjustment is needed for Python alignment, keep 100% of `header_audit.cmake` green (`0` `nlohmann`/`core/legacy`/`throw`/`without_fields`).

## Exact Sub-Wave 2B Scope (All Python & End-to-End Acceptance Items in `rulings-r1.md`)

1. **`R1-MF-02` (Python Half — `common/control_peer.py` Strict Response Validation)**:
   - In `ResidentClient.__init__` (`src/python/prologue/common/control_peer.py`), accept valid server-negotiated `MIN_FRAME_BYTES <= hello["max_frame"] <= min(max_frame, MAX_FRAME_BYTES)` before assigning `peer.max_frame = hello["max_frame"]`.
   - In `ResidentClient` (`run_job` / `_read_body`), strictly validate operation-specific response schemas against the pending request (`kind == "simulate"` vs `"expand_action"`, `outputs` as a list of closed `{role, path, sha256, bytes, complete}` receipts matching requested outputs, `poll_margins` present iff `input.poll_margins == True` with closed `by_gate` + 7-field witnesses, `gaps` list of closed `{kind, action_id, reason, body}` objects, `cancelled`/`stalled` 3+1-key schema with `partial_outputs` list).

2. **`R1-MF-05` (Python Half) + `R1-MF-06` + `R1-MF-07` (Python Half) — Python `Broker`, `workers.py` & `pytorch/control.py`**:
   - **Whole-Turn Reply Preflight & Strict `reset` (`sglang/control/broker.py`)**:
     - Preflight the **entire** `turn.replies` list (unique `call_id`s, live ownership in `self.bootstrap` / `self.world.awaiting`, expected `result["type"]` & payload shape, bootstrap `rank_plan` agreement) **before** popping any entry, mutating bootstrap state, sending on a rank pipe, or delivering PD packets.
     - Move `reset` and `teardown` `turn.replies` validation inside `_finish()`'s `try/except`: on `teardown`, validate error replies against known calls and **never** forward `ok: true` replies into `self.world` channels; on `reset`, after settling legitimate terminal idle/input parks via bounded stop, reject with `control_reset_failed` in the **old** epoch and close/retire if `self.bootstrap`, `self.world.awaiting`, `self.world.collectives.pending`, `self.world.transfers.pending`, or unfinished PP/PD state remains non-empty!
   - **Post-Priming Rank Crash Detection & Graceful `SIGTERM -> SIGKILL` (`broker.py` + `workers.py`)**:
     - In `NativeCalls._collect()` (`broker.py`), mark a rank channel `stopped` **only** when it completed the explicit `{"kind": "stopped"}` reply handshake (or `stop_ranks()` explicitly halted the world). If `reader.recv()` raises `EOFError` or a process sentinel wakes for an unstopped rank, join/inspect `self.context` (catching `ProcessRaisedException` / `ProcessExitedException` as well as standard exceptions) and raise a structured `ProtocolError` / `RuntimeError` carrying rank & exit details so crashed workers NEVER masquerade as `"quiescent"` -> `"stalled"`!
     - In `NativeWorkers.serve_job` (`workers.py`), insert a bounded `join` grace window (e.g. `0.25 s` shared deadline) between `process.terminate()` and `process.kill()`, and verify `process.exitcode == 0` for non-force-stopped ranks before allowing `reset` `ok: true`.
   - **Measured `transport.wait` Execution Context (`pytorch/control.py` + `broker.py`, `R1-MF-07`)**:
     - Restore `{"key": self.handle, "execution": self.context.get()}` in `src/python/prologue/integrations/runtimes/pytorch/control.py` (`MetadataWork.wait`).
     - In `broker.py`, when `execution` is present on a rank wait call, coalesce a frozen `protocol` call `{"record": {"kind": "transport.wait_context", "ticket": ticket, "execution": execution}}` immediately before `transport.wait{"ticket": ticket}` in the same turn, matching Sub-Wave 2A's C++ `NativeController` handler!
   - Also check `sglang/control/pd.py` + `broker.py` to ensure the native PD poll phase/transition expected by Sub-Wave 2A's `R1-MF-11` (`track_pd_poll`) matches end-to-end across Python and C++!

3. **`R1-MF-14` (`targets.py`, `exploration.py`, `prediction.py`, `autonomous.py`, `structure.py`) — Host Error Closure, Rejected-Layout Witness & Per-Worker-Slot Resident Reuse**:
   - **Host Outcome & Verifier Closure**:
     - Fix `cost_diagnostic` handling (`outcome["error"]`, no `KeyError: 'result'` when `zero_quota=True`) in `host/workflow/targets.py` and `verification/autonomous/autonomous.py`.
     - Explicitly catch and classify `ContractError` in `targets.py` (`ALLOWANCE_EXHAUSTED -> AllowanceExhausted`, `CONTROL_TIMEOUT -> prediction_timeout`, others -> `prediction_failed`), `autonomous.py`, and `verification/structure/structure.py` (consuming the bounded `rejected_layout` witness from `ContractError` / `Diagnostic.detail` produced in Sub-Wave 2A so `StructureVerification` reports layout divergence cleanly!).
   - **Always `cached=True` & Per-Worker-Slot Resident Reuse (`prediction.py` + `exploration.py`)**:
     - Launch resident `prologue serve --socket` with `cached=True` regardless of quota (eliminating per-job 7.1 MB binary copies/re-hashing).
     - Own a reusable `(ResidentEngine + ResidentClient + compatible Broker)` session per `prediction_worker` slot in `ExplorationTask.explore()`: reuse the warm `prologue serve` (`ResidentAssets` cache) and warm Broker (`reset` to `epoch + 1`) across compatible `done` targets; on `gap` / `cost_diagnostic` / error / dirty reset (`retire`), keep the healthy resident `prologue serve` alive and replace only the Broker world (either re-accepting in `sglang/control/entry.py` if clean or launching a fresh Broker process/container), closing all slot sessions idempotently in `ExitStack`.

4. **`R1-SI-07` (`src/engine/tests/stage3.py`) — Full Production-Path Acceptance Vectors**:
   Ensure `tests/stage3.py` explicitly verifies all 7 production-path vectors from `rulings-r1.md` §2.7 (keeping total suite runtime fast, `~1.0–1.3 s`, with zero `time.sleep` polling!):
   - **(a)** `hello.nonce = "\x01" * 64` rejected without latching `client.hello = true`, followed by valid `hello` succeeding on the same connection;
   - **(b)** 1-call invalid `resource` turn AND multi-call mixed (`resource` + invalid `action`/`wake`) turn asserting exact `TerminalReply` (`ok: false`), zero partial pool/trace mutation, and zero `ok: true` delivery to live ranks during `teardown`;
   - **(c)** Post-priming rank crash (`os._exit(1)` or uncaught `RuntimeError` before `"stopped"`) returning a structured error Diagnostic (NEVER `ok: true, status: "stalled"`) and rejecting dirty `reset`;
   - **(d)** Multi-output quota failure (`result_path` fits remaining `storage_bytes` while `trace_path` fails quota) asserting `ok: false` (`allowance_exhausted`) AND `not result_path.exists()` AND zero leaked staging parent dirs;
   - **(e)** Cancellation during trace/inputs streaming + post-sim `prepare()` preserving real `poll_margins` witnesses and `complete: false` `partial_outputs`, plus `cleanup_confirmed == False` when Broker `teardown` fails/times out;
   - **(f)** Full multi-condition (`action`, `input`, `cpu` async `isend`/`irecv` + cross-context `wait`, `notification`, `transfer`) `prologue.execution_inputs.v2` round-trip, `StructureVerification` `rejected_layout` witness propagation, `ExplorationTask` multi-target resident engine + Broker epoch reuse verification (same engine PID + Broker epoch `1 -> 2` across two `done` targets, clean Broker replacement after `gap`/retirement), and cardless `--storage-bytes 0` scratch & cleanup check through the production host path.

## Mandatory Verification Gates Before Writing Receipt
Run in **BOTH** `prologue-modeling:ubuntu24.04` (Python 3.12.3) AND `prologue-sglang-env:ubuntu22.04` (Python 3.11.15) with `--network none -e PYTHONDONTWRITEBYTECODE=1`:
1. Rebuild Release targets & run `stage1_header_check` (`0` warnings, `0` banned constructs).
2. Run **3 consecutive parallel CTest runs** (`ctest --test-dir "$B" --output-on-failure --parallel 7` across default seed, `0x33A1`, `0x33B2`) — **every run MUST pass 7/7 in `< 2.0 s` (target `< 1.65 s` on Python 3.12.3)**!
3. Run `PYTHONPATH=/workspace/src/python python3 -m prologue self-check --build-dir "$B"` in both containers — **7/7 PASS in `< 5.0 s`**!
4. Run Ruff / syntax / `from __future__ import annotations` check on all touched Python files, verify `0` `__pycache__`/`.pyc` under `src/`, verify `sglang_contract.json` SHA-256 == `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`, and run `git diff --check`.

Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-r2b.md` directly on disk and output ONLY a concise 3-line summary as your final message.
