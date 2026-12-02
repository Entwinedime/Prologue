# Stage 3 — Round 1 Independent Blind Deep Code & Architecture Review (`r-carb-s3r1`)

- **Reviewer**: `r-carb-s3r1` (Wire Protocol, Python Broker/Host Closure, History Removal & PBT Verification)
- **Target**: `/home/prologue` (`refactor/clean-architecture`, baseline `2ff6b63` + Stage 3 Waves 1–4 working tree)
- **Authoritative Contracts**: `stages/stage-03/spec.md` (`C1–C7`), `global-blueprint.md` (Ch. 2, Ch. 5 §5.1–§5.5, Ch. 6 §6.3, Ch. 7 §7.5 `L968`), `docs/review-contract.md`, `src/shared/sglang_contract.json` (`9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`), `modern-code-paradigm` v2.0.

---

## 1. Overall Grade & Gate Verdict

| Metric | Verdict |
| :--- | :--- |
| **Overall Gate Grade (`S–F`)** | **`C` (Gate Hold — 4 `Must Fix` defects block Round 1 sign-off; `A`-grade architectural core once closed)** |
| **`Must Fix` Count** | **4** (`R1-CARBON-01` .. `R1-CARBON-04`) |
| **`Should Improve` Count** | **4** (`R1-CARBON-05` .. `R1-CARBON-08`) |
| **`Nit` Count** | **1** (`R1-CARBON-09`) |

### Nine-Dimension Summary (`docs/review-contract.md` §2)
- **`D1` Purpose & `D3` Methodology (`A+`)**: Stage 3's architectural direction — replacing 1-shot `serve-batch` / `StreamPeer` NDJSON and `$O(T)$` scheduler replay history with a single-socket framed UDS v2 `ManagementReactor`, epoch-isolated `WorkerProtocol` / `Broker`, 7-owner generational `LeaseId` + zero-lease `CompletedFrontier`, $O(1)$-per-candidate `PollMargins`, nested $O(\text{active\_batch})$ `StructuralGap`, and pre-Stage-5 diagnostic `modeled` cost termination — attacks essential complexity directly with zero edits to `sglang_contract.json`.
- **`D2` Capability & `D4` Architecture (`B`)**: Core C++23 cleanroom modules (`core/serving/**`, `tools/**`) are 100% enrolled in `header_audit.cmake` (`0` `nlohmann`, `0` `core/legacy`, `0` `throw` outside `LegacyCostBridge`), `CoarseGraph` is a 16-byte immutable value handle, and `serve-batch` / `StreamPeer` / `PredictionPeers` / `$O(T)$` `retain` histories are cleanly deleted. Shortfalls are localized to `ExplorationTask` still spawning 1 daemon + 1 Docker Broker container per target rather than reusing a resident session across targets (`R1-CARBON-05`) and residual `without_fields` / `.members().erase()` boundary leaks (`R1-CARBON-06`).
- **`D5` Semantic Correctness & `D6` Implementation (`C` — Capping Dimension)**: Four confirmed correctness/transactionality bugs exist on error and crash boundaries:
  1. Post-priming Python worker crashes / premature pipe `EOFError` are misclassified as `"quiescent"` and surfaced as `ok: true, status: "stalled"` (`R1-CARBON-01`);
  2. Multi-output publication swallows `ExecutionTrace` / `ExecutionInputsWriter` `failure_` inside `prepare()`, allowing `result_path` to be permanently renamed onto disk before returning `ok: false` (`allowance_exhausted`), writes terminal `end` records after `begin_publication()`, and leaks newly created parent directories on failed non-zero-quota opens (`R1-CARBON-02`);
  3. `NativeController` only runs `resources.preflight` when `turn->calls.size() > 1`, defers non-resource/collective/transport checks to `handle_message()` after committing earlier calls in the same `WorkerTurn` (even delivering `ok: true` replies into the live worker pipe during `teardown`), and leaves `splits.receive` unchecked for `int64` overflow (`R1-CARBON-03`);
  4. `ContractError` (inheriting from `Exception`, not `ValueError`) bypasses cleanup `except` blocks in `ResidentClient.__init__` / `submit` (leaking sockets, daemon threads, and `_pending` entries) and crashes `ExplorationTarget` / `AutonomousVerification`, alongside a `KeyError: 'result'` on `cost_diagnostic` (`R1-CARBON-04`).
- **`D7` Non-Functional & `D8` Evolvability (`A-`)**: `--storage-bytes 0` stages scratch strictly in mode-`0700` `tmpfs` (`/dev/shm`), `SO_PEERCRED` + `--user uid:gid` enforces peer UID equality, `0` `__pycache__` / `.pyc` exist under `src/`, and dual static ELFs (`prologue` 7.10 MB, `prologue_local_graphs` 4.65 MB) stay well under the 16 MiB cap.
- **`D9` Verification & Trustworthiness (`A-`)**: All 6 required seeded PBT families are genuinely non-tautological with independent reference models (`PROLOGUE_PBT_SEED` replayable). Two blind spots in `stage3.py` (`invalid_turns` always prepending a dummy call so `len(calls) == 2` and testing only `resource`/`collective`/`transport.wait`, plus no post-priming worker crash test) explain why `R1-CARBON-01` and `R1-CARBON-03` escaped CI.

---

## 2. Findings

### `R1-CARBON-01` — `[Must Fix]` Post-Priming Python Worker Crash / Premature Pipe `EOFError` Misclassified as `"quiescent"` $\rightarrow$ `ok: true, status: "stalled"`

- **Anchors**:
  - [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L396-L420) (`NativeCalls.reply`, `quiescent`, `_collect`)
  - [workers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py#L287-L300) and [workers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py#L343-L352) (`NativeWorkers.serve_job` & `NativeWorkers.worker`)
  - [session.cpp](file:///home/prologue/src/engine/core/serving/session.cpp#L145-L146) (`ServingSession::run`)
- **Failure Trace / Counterexample**:
  1. After a worker subprocess sends `{"kind": "ready"}` ([workers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py#L343)) and enters `scheduler.run_event_loop()` (`L345`), suppose it raises any uncaught exception (`ValueError`, `RuntimeError`, `KeyError`, `AssertionError`) or crashes (`SIGSEGV` / `os._exit(1)`) **before** sending `{"kind": "stopped"}` (`L348`).
  2. In [workers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py#L349-L352), `finally: connections[index].close()` closes the worker's control pipe **while the child Python process is still alive** unwinding and formatting its traceback (and even on `SIGSEGV` / `_exit(1)`, Linux `do_exit()` closes FDs in `exit_files()` before waking `process.sentinel` in `exit_notify()`).
  3. In [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L408-L420), `self.selector.select(timeout)` wakes on `reader` (`Connection`) *before* `process.sentinel` (`self.live`) is readable. `reader.recv()` raises `EOFError` (`L417`), and `_collect()` unconditionally executes `self.stopped.add(reader)` (`L419`) — treating an abnormal pipe EOF identically to a completed `{"kind": "stopped"}` handshake (`L396-L397`).
  4. `NativeCalls.quiescent()` (`L400-L405`) sees `len(blocked) == len(self.connections)` and reports `progress: "quiescent", calls: []` to the Engine.
  5. When all workload requests have already arrived (`!control_.next_wakeup_ns(...)`) and `timeline_.done()` holds, `ServingSession::run()` ([session.cpp](file:///home/prologue/src/engine/core/serving/session.cpp#L145-L146)) classifies the empty quiescent turn as `timeline_.stall("no_progress_cycle")`, returning Management **`ok: true, body: {"status": "stalled", "result": {"diagnostic": {"code": "timeline_stalled", ...}}}`**!
  6. Furthermore, when the Engine subsequently retires or resets the Broker, `NativeWorkers.serve_job`'s `finally:` block ([workers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py#L287-L300)) reaps and `.close()`s every `process` **without checking `process.exitcode`**, so even `reset` succeeds (`ok: true, next_epoch: E + 1`) and completely swallows the worker crash! Conversely, if `process.sentinel` *does* fire first (`L410-L413`), `self.context.join(timeout=0)` raises `torch.multiprocessing.ProcessRaisedException` / `ProcessExitedException` (a subclass of `Exception`, not caught by `(OSError, RuntimeError, ProtocolError)` in [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L164)), crashing the resident Broker daemon abruptly instead of returning a structured Worker failure.
- **Minimal Clean Architectural Fix**:
  - Keep `self.stopped` strictly for channels that completed the `{"kind": "stopped"}` reply handshake (`L396-L397`) or were explicitly halted by `stop_ranks()` (`self.halted = True`).
  - In `NativeCalls._collect()` (`L410-L420`), if `reader.recv()` raises `EOFError` while `reader not in self.stopped` (and not `self.halted`), or when a sentinel in `self.live` fires for an unstopped rank, join `self.context` (translating `ProcessExitedException` / `ProcessRaisedException` into a `ProtocolError` / `RuntimeError` with rank exit details) so abnormal worker exit is never reported as `"quiescent"`.
  - In `NativeWorkers.serve_job` (`L287-L300`), when ranks were not force-stopped by `stop_ranks()`, verify `process.exitcode == 0` before acknowledging `reset` `ok: true`.

---

### `R1-CARBON-02` — `[Must Fix]` Non-Atomic Multi-Output Publication, Swallowed `ExecutionTrace` / `ExecutionInputsWriter` Quota Failures in `prepare()`, and Leaked Staging Parent Directories

- **Anchors**:
  - [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L325-L359) (`run_simulation` staged publication commit)
  - [execution_trace.hpp](file:///home/prologue/src/engine/tools/execution_trace.hpp#L47) & [execution_trace.cpp](file:///home/prologue/src/engine/tools/execution_trace.cpp#L14-L17), [execution_trace.cpp](file:///home/prologue/src/engine/tools/execution_trace.cpp#L45-L49), [execution_trace.cpp](file:///home/prologue/src/engine/tools/execution_trace.cpp#L268-L274)
  - [execution_inputs.hpp](file:///home/prologue/src/engine/core/serving/execution_inputs.hpp#L94) & [execution_inputs.cpp](file:///home/prologue/src/engine/core/serving/execution_inputs.cpp#L680-L685), [execution_inputs.cpp](file:///home/prologue/src/engine/core/serving/execution_inputs.cpp#L704-L712)
  - [publication.cpp](file:///home/prologue/src/engine/tools/publication.cpp#L94-L118) & [publication.cpp](file:///home/prologue/src/engine/tools/publication.cpp#L151-L165)
- **Failure Trace / Counterexample**:
  1. **Swallowed `failure_` in `prepare()` breaks multi-output transactionality**:
     - In `Publication::append_encoded_line()` ([publication.cpp](file:///home/prologue/src/engine/tools/publication.cpp#L154-L158)), `limit`, `overflow`, and `budget_->reserve(bytes)` (`allowance_exhausted`) return early **without setting `Publication::write_error_`**. `ExecutionTrace::record()` (`execution_trace.cpp:16`, plus `encode_contexts` at `L47`) and `ExecutionInputsWriter::append()` (`execution_inputs.cpp:684`) latch that error in their own `failure_` field.
     - Yet `ExecutionTrace::prepare()` ([execution_trace.hpp](file:///home/prologue/src/engine/tools/execution_trace.hpp#L47)) and `ExecutionInputsWriter::prepare()` ([execution_inputs.hpp](file:///home/prologue/src/engine/core/serving/execution_inputs.hpp#L94)) delegate straight to `records_.prepare()` / `output_.prepare()`, **completely ignoring `failure_`**!
     - Trace: With `storage_bytes = 2048` and `outputs = {"result_path": ".../result.json", "trace_path": ".../trace.jsonl"}`, suppose a 1500-byte graph trace line fails `budget.reserve(1501)` when `budget.remaining() == 1200`. `trace->failure_` becomes `allowance_exhausted`, while `budget.remaining()` stays `1200`. At job end (`serving.cpp:326-349`):
       1) `staged` (`result.json`, ~300 B) opens, writes, and `prepare()`s cleanly (`budget.remaining() == 900`);
       2) `trace->prepare()` (`L334`) ignores `trace->failure_` and returns `{}`;
       3) `begin_publication(phase)` (`L336`) commits the phase to `publishing`;
       4) `staged->finish()` (`L341`) **permanently renames `result.json` onto disk**;
       5) `trace->finish()` (`L346`) finally checks `if (failure_)` (`execution_trace.cpp:272`) and fails with `allowance_exhausted` — returning Management `ok: false` **after `result.json` is already live on disk**!
  2. **Post-`begin_publication()` writes, quota reservations, and blocking `fsync`s**:
     - Both `ExecutionTrace::finish(true)` (`execution_trace.cpp:270`: `record({{"kind", "end"}})`) and `ExecutionInputsWriter::finish(true)` (`execution_inputs.cpp:707`: `append({{"kind", "end"}, {"complete", complete}})`) append their terminal `end` records **inside `finish()` (after `begin_publication(phase)`)**. That terminal write can exhaust `StorageBudget` *after* earlier outputs were already renamed into place, and resets `Publication::prepared_ = false` (`publication.cpp:159`), forcing a second blocking `fsync` inside `finish()` after `cancel_job` has already been locked out (`"already_finished"`).
  3. **Leaked newly created parent directories on failed non-zero-quota staging**:
     - When `0 < storage_bytes < output_bytes` (e.g., `expand_action` with `storage_bytes = 64` and `result_path = "new-dir/graph.json"` of 500 B), `Publication::open()` (`publication.cpp:104, 111-118`) passes `budget.remaining() == 0`, creates `new-dir/` (`created_parents_ = 1`), and fails in `append()` (`allowance_exhausted`); `Publication::~Publication()` (`L94-L101`) unlinks the `.tmp` file but leaves `new-dir/` on disk (violating `spec.md` §2.2 / §3 zero-artifact rollback on failed jobs).
- **Minimal Clean Architectural Fix**:
  - Seal streams (`completeness_` / `complete_` + terminal `end` record) and check `failure_` inside `ExecutionTrace::prepare(bool complete = true)` and `ExecutionInputsWriter::prepare(bool complete = true)` **before** `begin_publication(phase)` (`serving.cpp:334-336`), so `finish()` performs only `renameat2` + parent `fsync` with zero quota reservations or writes.
  - In `Publication::~Publication()`, when `!visible_ && created_parents_ > 0`, remove empty newly created ancestor directories bottom-up before closing `parent_`.

---

### `R1-CARBON-03` — `[Must Fix]` Incomplete Whole-Turn Transactional Rollback, Missing 1-Call Resource Error `TerminalReply`, and Unchecked `splits.receive` Overflow in `NativeController`

- **Anchors**:
  - [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L353-L444) (`NativeController::collective`)
  - [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L446-L490), [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L524-L540), and [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L716-L869) (`receive_call`, `plan`, `handle_message`)
  - [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L234-L245) (`Broker.run` `teardown` reply dispatch)
- **Failure Trace / Counterexample**:
  1. **Partial state mutation & `ok: true` delivery to live worker on multi-call `WorkerTurn` failure (`global-blueprint.md` §5.1 `L779`, `spec.md` §3 `L330`)**:
     - `NativeController::receive_call()` (`L461-L485`) preflights only `decode_call`, `collective`, `cpu_.preflight`, and `resources.preflight`, while deferring validation of `wake` (`L730`), `completion_notice` (`L689-L708`), `action_values` (`L746`), `read_result` (`L901`), `completed` (`L777`), `observed_completion` (`L814`), `describe` (`L822`), `stopped` (`L836`), and `action` (`L848` / `ServingSession::run()`) to `handle_message()`.
     - Counterexample: Rank 0 and Rank 1 submit a 2-call `WorkerTurn`: `call_0` is a valid `resource` (`allocate`), `collective`, or `transport.post` call; `call_1` is `wake({"groups": ["undeclared"]})` (`L730`) or `stopped` with unfinished requests (`L836`) or an invalid `action`.
       1) `collectives_` is committed at `L480` before `call_1` is validated;
       2) `plan()` (`L528-L537`) pops and executes `call_0`, mutating `KvPool` / `SlotPool` / `GraphDependencies` / `CpuMessages` and queuing `{"call_id": call_0, "ok": true, "result": ...}` into `peer_.replies_`;
       3) `call_1` fails in `handle_message()` **without calling `peer_.fail(call_1, error)`**;
       4) `assets.retire("job failed")` sends `teardown` carrying `replies: [{"call_id": call_0, "ok": true, ...}]` (and omitting `call_1`!). In [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L237-L240), `teardown` only skips `ContractError` replies (`L237`), so **`Broker` executes `self.world.reply(call_0, ok_result)` (`L240`), delivering the half-committed `ok: true` result over the pipe to Rank 0 during teardown!**
  2. **1-call invalid `resource` turn omits error `TerminalReply` (`native.cpp:468`)**:
     - `if (turn->calls.size() > 1 && call.operation == "resource")` skips `resources.preflight()` for every single-call `resource` turn! When a 1-call `release_pages([999])` fails in `resource_call()` (`L882`), `reject()` was bypassed and `peer_.fail()` is never called, sending `teardown` with `replies: []` instead of `ok: false, error: Diagnostic` (`stage3.py:351` masked this by prepending a dummy `state_slots.declare` call so every test vector had `turn->calls.size() == 2`).
  3. **Unchecked `int64` overflow on `splits.receive` & uncanonicalized `group` key in `collective` (`native.cpp:356-428`)**:
     - `L408-L416` checks `checked_add` on `*out` (`splits.send`) against `shape->front()`, but **never checks `checked_add` or byte-width `checked_mul` on `*in` (`splits.receive`)** — accepting `splits: {"send": [1, 0], "receive": [1, INT64_MAX]}` without `ErrorCode::integer_overflow`.
     - `L356, L424, L428` keys `next_by_rank` and `exchanges` by raw `std::vector<std::int64_t>` (`*members`) without requiring sorted rank order (`std::ranges::is_sorted(*members)`), so `[0, 1]` vs `[1, 0]` silently creates two unmatched exchanges instead of rejecting or pairing.
- **Minimal Clean Architectural Fix**:
  - Remove `turn->calls.size() > 1` at `native.cpp:468` so `resources.preflight` runs uniformly on 1-call and multi-call turns; validate turn-level controller preconditions before committing `collectives_`, `resources`, or `peer_.reply`, and on any call error ensure uncommitted turn replies are replaced by `peer_.fail(...)` (and in `broker.py:237`, never forward `ok: true` replies to `self.world` during `teardown`).
  - In `NativeController::collective()`, require `std::ranges::is_sorted(*members)` and validate `splits.receive` with `checked_add` + `checked_mul(recv_rows, row_stride_bytes)`.

---

### `R1-CARBON-04` — `[Must Fix]` `ContractError` Socket/Thread/`_pending` Leaks in `ResidentClient` and Uncaught `ContractError` / `KeyError: 'result'` in Host Workflows

- **Anchors**:
  - [control_peer.py](file:///home/prologue/src/python/prologue/common/control_peer.py#L176-L188) and [control_peer.py](file:///home/prologue/src/python/prologue/common/control_peer.py#L217-L224) (`ResidentClient.__init__` & `submit`)
  - [targets.py](file:///home/prologue/src/python/prologue/host/workflow/targets.py#L52-L57) and [targets.py](file:///home/prologue/src/python/prologue/host/workflow/targets.py#L78-L80) (`ExplorationTarget.predict` & `evidence`)
  - [autonomous.py](file:///home/prologue/src/python/prologue/verification/autonomous/autonomous.py#L68-L77) (`AutonomousVerification.predict`)
  - [exploration.py](file:///home/prologue/src/python/prologue/host/workflow/exploration.py#L39-L64) (`ExplorationTask.__init__`)
- **Failure Trace / Counterexample**:
  1. `ContractError` ([diagnostic.py](file:///home/prologue/src/python/prologue/common/diagnostic.py#L31)) subclasses `Exception` directly — **not** `ValueError` or `OSError`.
  2. **Socket + reader-thread leak on rejected `hello` (`control_peer.py:176-188`)**: `ResidentClient.__init__` starts `self._reader` (`L177`) *before* `self.request(ManagementOp.HELLO, ...)` (`L180`). When `hello` returns `ok: false` (e.g., `max_frame = 255` $\rightarrow$ `ContractError(ErrorCode.INVALID_VALUE)`), `except (OSError, EOFError, ValueError, TimeoutError):` (`L186`) misses `ContractError`, skipping `self.close()` and leaking the open Unix socket and background `prologue-management` thread. Also, `L183` rejects any valid server-clamped `MIN_FRAME_BYTES <= hello["max_frame"] < max_frame`.
  3. **Leaked `_pending` entry on oversized request (`control_peer.py:217-223`)**: When `self._peer.send(...)` raises `ContractError(ErrorCode.FRAME_TOO_LARGE)` (`L146`), `except (OSError, ValueError):` (`L220`) misses `ContractError`, leaving `self._pending[identity]` permanently orphaned.
  4. **Uncaught `ContractError` aborts `ExplorationTask` & `AutonomousVerification` (`targets.py:54`, `autonomous.py:75`)**: `ResidentPrediction.run()` (`prediction.py:131-133`) re-raises every `ContractError` outside `{UNMODELED, OUTSIDE_SAMPLE_RANGES}` (`ALLOWANCE_EXHAUSTED`, `OVERFLOW`, `LIMIT`, `CONTROL_RESET_FAILED`, `CONTROL_TIMEOUT`, `IO`, etc.). Because neither `targets.py:54` nor `autonomous.py:75` catches `ContractError`, an engine `ALLOWANCE_EXHAUSTED` or `CONTROL_TIMEOUT` or `OVERFLOW` crashes the entire exploration/verification run instead of mapping `ALLOWANCE_EXHAUSTED` / `CONTROL_TIMEOUT` / `prediction_failed` cleanly.
  5. **`KeyError: 'result'` on `cost_diagnostic` / `zero_quota` (`targets.py:79`, `autonomous.py:73`) & dropped `storage_bytes` (`exploration.py:50-64`)**:
     - On `modeled` cost misses, `ResidentPrediction.run()` sets `self.outcome = {"status": "cost_diagnostic", "error": {...}}` (`prediction.py:134-136` — **no `"result"` key**!). When `zero_quota = True` (so `diagnostic.json` is not written and `process.gap()` returns `None`), both `targets.py:79` (`process.outcome["result"]`) and `autonomous.py:73` (`process.outcome["result"].get("diagnostic")`) raise `KeyError: 'result'`.
     - `exploration.py:39` allows `args.storage_bytes == 0` when `args.deployment` is set, yet `L50-54` sets `self.limit = OperationLimit()` when `args.deployment` is truthy and `L58-64` omits `storage_bytes=args.storage_bytes` from `PredictionOptions`, silently dropping `storage_bytes=0` back to `_MAX_I64`!
- **Minimal Clean Architectural Fix**:
  - Catch `ContractError` in `ResidentClient.__init__` (`L186`) and `ResidentClient.submit` (`L220`), and validate `MIN_FRAME_BYTES <= hello["max_frame"] <= min(max_frame, MAX_FRAME_BYTES)` before setting `peer.max_frame = hello["max_frame"]`.
  - Handle `ContractError` explicitly in `ExplorationTarget.predict` (`ALLOWANCE_EXHAUSTED` $\rightarrow$ `AllowanceExhausted`, `CONTROL_TIMEOUT` $\rightarrow$ `prediction_timeout`, others $\rightarrow$ `prediction_failed`) and `AutonomousVerification.predict`.
  - Read `process.outcome.get("error")` on `status == "cost_diagnostic"` (instead of `process.outcome["result"]`) in `targets.py:78-80` and `autonomous.py:73`, and forward `storage_bytes=args.storage_bytes` into `ExplorationTask.run_options`.

---

### `R1-CARBON-05` — `[Should Improve]` `ExplorationTask` Spawns Fresh Daemon & Docker Broker Per Target and Copies Binary on Non-Zero-Quota Runs

- **Anchors**:
  - [exploration.py](file:///home/prologue/src/python/prologue/host/workflow/exploration.py#L108-L126) (`ExplorationTask.explore`)
  - [targets.py](file:///home/prologue/src/python/prologue/host/workflow/targets.py#L49-L50) (`ExplorationTarget.predict`)
  - [prediction.py](file:///home/prologue/src/python/prologue/host/workflow/prediction.py#L108-L141) (`ResidentPrediction.run`)
  - [entry.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/entry.py#L35-L48) (`main` single-accept `return`)
- **Analysis**:
  - `global-blueprint.md` §2.1 `L256` (*`exploration.py`: 跨目标按实际固定输入复用引擎与控制世界*) and §6.3 `L911` (*重写 `prediction.py` / `exploration.py` 为常驻引擎 + 容器内 Broker + epoch reset 工作流，移除二进制物理复制*) motivate Stage 3's `ResidentAssets` and `Broker` multi-epoch `reset`.
  - Currently, `ExplorationTarget.predict()` creates a standalone `ResidentPrediction` per target, spawning $K$ separate `prologue serve` processes and $K$ Docker Broker containers across $K$ targets, running 1 job, and immediately sending `SHUTDOWN` — leaving `ResidentAssets` template/cost caching and `Broker` multi-epoch `reset` completely unused in production exploration. Moreover, `ResidentPrediction.run()` passes `cached=self.zero_quota` (`prediction.py:113`), so non-zero-quota runs still invoke `NativeEngineRunner._slot()` (`native.py:223-256`) to hardlink/copy and re-hash the 7.1 MB binary per job, and `entry.py:48` exits after a single `FramedUdsPeer` connection closes.
- **Minimal Clean Architectural Fix**:
  - Pass `cached=True` (closing the pinned `/proc/self/fd/{fd}` in the child on exec or pinning once per runner) for resident `serve` launches, and scope a worker-owned resident `(engine, broker)` session across targets sharing a `prediction_worker` slot in `ExplorationTask.explore()`.

---

### `R1-CARBON-06` — `[Should Improve]` Hard-Banned `without_fields` and Post-Hoc `.members().erase()` in Cleanroom `serving/` & `tools/`

- **Anchors**:
  - [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L214), [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L470), and [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L880-L894)
  - [execution_inputs.cpp](file:///home/prologue/src/engine/core/serving/execution_inputs.cpp#L345)
  - [commands.cpp](file:///home/prologue/src/engine/tools/commands.cpp#L298)
- **Analysis**:
  - `modern-code-paradigm` v2.0 Law 1 (`SKILL.md` `L45, L55`; `codex-guardrails-and-gates.md` `L8`) explicitly bans `without_fields` and post-serialization JSON field erasure in cleanroom modules.
  - In `native.cpp`, `decode_call()` (`L214`) injects `"group"` into the resource `StructuredValue`, `receive_call()` (`L470`) clones and strips it via `without_fields(*message, {"group"})` for `preflight`, and `resource_call()` (`L881, L893`) clones `message` again to `.members().extract("group")` and re-insert it for `observer_`. Carrying `group` as a struct field alongside the immutable payload removes all three copies and mutations.
  - Likewise, replace `member.members().erase("slot")` (`execution_inputs.cpp:345`) and `without_fields(member, {"slot"})` (`commands.cpp:298`) with direct projection at boundary construction.

---

### `R1-CARBON-07` — `[Should Improve]` Misleading Hardcoded RFC 6901 `Diagnostic.pointer` Values in Management Reactor & `expand_action` Quota Checks

- **Anchors**:
  - [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L38-L44), [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L188), [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L480), [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L496), [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L504), and [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L519)
  - [publication.cpp](file:///home/prologue/src/engine/tools/publication.cpp#L22-L24)
- **Analysis**:
  - `conflict(detail)` (`serving.cpp:42-44`) hardcodes `pointer = "/body/job_id"` even when reporting:
    - non-increasing request `/id` (`L480`);
    - duplicate `hello` (`L496`, where `/op` is `"hello"` and `/body/job_id` does not exist);
    - commands after `closing_` (`L504`, `/op`);
    - foreign `shutdown` while another client owns an active job (`L519`, where `body` is `{}`).
  - Similarly, `quota()` (`serving.cpp:39`) and `exhausted()` (`publication.cpp:23`) hardcode `"/limits/storage_bytes"`, which does not match `expand_action` (`serving.cpp:188, 208`), whose input schema places `storage_bytes` at `"/body/input/storage_bytes"` (`spec.md` §2.2 `L115-L120`).
- **Minimal Clean Architectural Fix**:
  - Parameterize `conflict(pointer, detail)` (`"/id"`, `"/op"`, `"/body/job_id"`) and pass the quota pointer (`"/body/input/limits/storage_bytes"` vs `"/body/input/storage_bytes"`) into `StorageBudget` / `quota()`.

---

### `R1-CARBON-08` — `[Should Improve]` Python `Broker` Skips Duplicate & Outstanding-Call Validation on `reset` / `teardown` Terminal Replies

- **Anchors**:
  - [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L234-L245) vs [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L181-L199)
- **Analysis**:
  - Unlike `_advance()` (`L182-L183`), the `reset` / `teardown` branch (`L235-L244`) omits the duplicate `call_id` check (`len({id for id, _ in replies}) != len(replies)`).
  - On `teardown` (`L237-L238`), `isinstance(result, ContractError)` is ignored without checking whether `identity` belongs to `self.world.awaiting` or `self.bootstrap`.
  - On `reset` while `self.world is None` (`L241-L244`), `self.bootstrap.remove(identity)` clears `self.bootstrap` without checking `isinstance(result, ContractError)` or `result["type"] == "rank_plan"`, allowing `_finish()` (`L161`) to acknowledge `reset` `ok: true` on an invalid bootstrap reply.
- **Minimal Clean Architectural Fix**:
  - Enforce unique `call_id`s across `turn.replies` uniformly before branching on `op`, verify `identity` membership in `self.world.awaiting` / `self.bootstrap` on `teardown`, and reject `ContractError` or non-`"rank_plan"` bootstrap replies on `reset`.

---

### `R1-CARBON-09` — `[Nit]` Zero-Grace `SIGTERM` Before `SIGKILL` in `NativeWorkers.serve_job` & 1-Page Prefix Generator Scope in `stage3_timeline.cpp`

- **Anchors**:
  - [workers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py#L291-L297)
  - [stage3_timeline.cpp](file:///home/prologue/src/engine/tests/stage3_timeline.cpp#L903-L917)
- **Analysis**:
  - In `workers.py:291-297`, `process.terminate()` (`SIGTERM`) is immediately followed in the next loop by `if process.is_alive(): process.kill()` (`SIGKILL`) with zero `join()` wait in between, making `SIGTERM` a dead no-op.
  - In `stage3_timeline.cpp:903-917`, `randomized_traces()` (PBT Family #1) only generates 1-token, 1-page prefix inserts/matches (`split == [0, 0]`); interior radix-tree splits (`split != [0, 0]`) are exercised only by deterministic `prefix_and_batch_vectors()` (`L150-L231`).

---

## 3. Verified Strengths & Algebraic / PBT Evidence Audit

### 3.1 Verified Architectural & Contract Strengths
1. **Frozen Shared Contract & Cleanroom C++23 Discipline**:
   - `src/shared/sglang_contract.json` SHA-256 (`9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`) and `cost_families.json` SHA-256 (`671453e4faad5240c268606666fd61295527c3386cf5cf01165b8c94900298199`) are untouched; rank bootstrap cleanly reuses frozen `ready{"phase": "bootstrap" | "initialized"}`.
   - 100% of `core/serving/**` and `tools/**` pass standalone `-Werror -Wall -Wextra -Wpedantic -Wconversion -Wshadow -fstack-protector-strong -ftrivial-auto-var-init=zero` header self-sufficiency audit with `0` `nlohmann`, `0` `core/legacy`, and `0` C++ exceptions outside `LegacyCostBridge`.
   - Mechanical Paradigm v2.0 scan across all 144 touched/added files confirms `0` `from __future__ import annotations`, `0` `schema is object`, `0` PEP 695 `type X =` statements (Python 3.11 compatible), `0` `<print>` / `<format>` / `ranges::to` / `flat_map`, `0` leftover `serve-batch` / `StreamPeer` / `PredictionPeers` / `cost-gap.json` references, and `0` `__pycache__` / `.pyc` artifacts.
2. **Exact Resource, Hazard, Lease, Timeline & Gap Semantics**:
   - `KvPool`, `PrefixIndex`, `SlotPool`, and `GraphDependencies` cleanly separate generational logical bindings from physical `RAW`/`WAR`/`WAW` byte-interval hazards that survive logical pool release until device completion.
   - `Timeline` enforces the 7-key `EventOrder`, shares `max_same_ns_events` across `defer` + completion + `next_microstep` (preventing fresh-ID zero-delay cycles from resetting the budget), and reclaims completed stream tails to `0` active leases via scalar `CompletedFrontier{completed_ns, trace_event_id}` verified end-to-end through `StreamSynchronization`.
   - `StructuralGap` emits the exact closed 9-key nested `body` (`0` `work_key` / `primitive_signature`), distinguishes `[4,4]` vs `[1,7]` and page-fragment coordinates, and maintains constant byte size across steps `1`, `32`, and `512` (`$O(T)$` admission/replay history completely removed).
   - Pre-Stage-5 `modeled` cost misses terminate before action commit via Management `Diagnostic` (`unmodeled` / `outside_sample_ranges`, `pointer = "/basis/performance_path"`), writing `0` `cost-gap.json` sidecars and forging `0` `CostGap`s.
3. **Cross-Stage Preservation Audit**:
   - Verified intact across `--version-json`, `project`, `compile-templates`, `link-templates`, `query-template`, `instantiate`, `action-layouts`, `execute`, `replay`, `work-identities`, `work-costs`, `cost-points`, `prologue_local_graphs`, `Replenishment.required_services()`, `EnvelopeVerification`, `StructureVerification`, and `example/coarse_graph/{run,holdout,matrix}.py` (subject to the `ContractError` / `cost_diagnostic` handling fixes in `R1-CARBON-04`).

### 3.2 Six-Family Seeded PBT Audit (`PROLOGUE_PBT_SEED` Replayable)

| PBT Family | Location | Volume | Independent Oracle Audit | Verdict |
| :--- | :--- | :--- | :--- | :--- |
| **#1 Resource & Physical Hazard Oracle** | [stage3_timeline.cpp](file:///home/prologue/src/engine/tests/stage3_timeline.cpp#L404-L988) | 256 traces × 96 steps | `reference::State` + cell-per-byte `HazardOracle` (`std::map<(domain, physical, byte_offset), Byte>`, zero interval-splitting code shared with `GraphDependencies`), guarded by non-vacuity assertions (`checked_reuse >= 256`, `failures > 256`, `grants > 0`, `automatic_merges > 0`). *(1-page prefix generator noted in `R1-CARBON-09`.)* | **Non-Tautological (Genuine L5/L6)** |
| **#2 Fixed-Point Permutation & Shared Budget** | [stage3_timeline.cpp](file:///home/prologue/src/engine/tests/stage3_timeline.cpp#L1319-L1448) | 240 DAGs + 240 rings | $O(V^2)$ list-scan `reference_schedule()` with no priority queue, asserting identical `(logical_id, time_ns)` trace under shuffled `defer`/`resolve` permutations + exact `budget_exceeded` accounting across `defer`/`drain`/`next_microstep`. | **Non-Tautological (Genuine L5/L6)** |
| **#3 `LeaseId` Reclamation & `CompletedFrontier`** | [stage3_timeline.cpp](file:///home/prologue/src/engine/tests/stage3_timeline.cpp#L1450-L1549) | 224 traces × 140 steps + 3,000 serial ops | Independent `ReferenceSlot` owner map across all 7 `LeaseOwnerKind`s (`coverage >= 224` each), checking `stale_generation` on revoked leases and constant `slot_count() == 4`, `live_slots() == 0` over 3,000 sequential stream commands. | **Non-Tautological (Genuine L5/L6)** |
| **#4 `PollMargins` Truth Table & Wide Overflow** | [stage3_timeline.cpp](file:///home/prologue/src/engine/tests/stage3_timeline.cpp#L1551-L1694) | 280 traces × up to 48 steps + wide `i64` | Full-history `std::vector<HistoryPoll>` oracle + string-decimal `exact_difference()` (independent of `__builtin_sub_overflow` and $O(1)$ retention), verifying witnesses, ties, late same-ns microstep exclusion, and pre-revocation snapshots. | **Non-Tautological (Genuine L5/L6)** |
| **#5 Framed UDS Chunking & `max_frame` Bounds** | [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L82-L116) | 224 cases (1–11 B chunks) | Raw `AF_UNIX` byte-slicing across 7 valid/invalid framing, UTF-8, truncation, and `max_frame` variants (`256`, `512`, `8 MiB`, `255`, `8 MiB + 1`), plus exact `frame_too_large` fallback at `exact - 1` (`L211-L230`). | **Non-Tautological (Genuine L5/L7)** |
| **#6 Daemon Ownership & Multi-Epoch Isolation** | [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L260-L280), [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L473-L495) | 88 foreign races + 6 epochs × 2 peers | Explicit per-connection `known[caller]` set oracle verifying `CONFLICT` on foreign `run_job`/`cancel_job`/`shutdown`, `INVALID_REFERENCE` vs `already_finished` isolation, and bit-identical results across reused epochs vs fresh daemon. *(Extend `invalid_turns` to 1-call resource & mixed-call `handle_message` rollback per `R1-CARBON-03`, plus post-priming rank crash per `R1-CARBON-01`.)* | **Non-Tautological (Extend Coverage for `01`/`03`)** |
