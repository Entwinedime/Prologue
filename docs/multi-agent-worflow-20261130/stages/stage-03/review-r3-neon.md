# Stage 3 Round 3 Independent Blind Review (`r-neon-s3r3`)

**Reviewer Persona**: `r-neon-s3r3` — C++23 `modern-cpp`, Systems Concurrency & Algebraic Kernel Reviewer  
**Scope**: Complete root-cause closure of `rulings-r2.md` (`R2-MF-01`..`06`, `R2-SI-01`) + full-code retroactive `modern-cpp` & 9-skill audit across Stage 1 (`core/contracts/`, `core/graph/`, `common/`), Stage 2 (`core/templates/`, `adapters/`, `sglang/{abi,shared}/`), and Stage 3 (`core/serving/`, `tools/`, `core/performance/legacy_cost_bridge.*`, `sglang/control/`, `runtimes/pytorch/control.py`, `host/workflow/`, `verification/`, `tests/`).

---

## 1. Overall Grade & Gate Verdict

- **Overall Grade**: **B+ (Strong cleanroom architecture; 4 concrete correctness/protocol bugs and 3 hardening/modern-C++ gaps remain before sealing)**
- **Gate Verdict**: **NO-GO (FAIL)** — Round 3 requires `Must Fix == 0` **and** `Should Improve == 0`.
- **Exact Finding Counts**:
  - **Must Fix**: `4` (`R3-NEON-01`..`R3-NEON-04`)
  - **Should Improve**: `3` (`R3-NEON-05`..`R3-NEON-07`)
  - **Nit**: `3` (`R3-NEON-08`..`R3-NEON-10`)

---

## 2. Closure Verification of `rulings-r2.md`

| Ruling | Verdict | Exact File + Line Proof |
|---|---|---|
| **`R2-MF-01`** (Multi-Rank TP/PP & PD Post-Drain Idle, Async PP Send Drain & Rank-Verified Reset) | **CLOSED** | Every rank calls `idle(waiting=True)` on `not calls.started` ([requests.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/requests.py#L113-L128)), drains `outside_flow_sends` ([pytorch/control.py](file:///home/prologue/src/python/prologue/integrations/runtimes/pytorch/control.py#L138-L174)), exchanges PD packets before and after idle park ([pd.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/pd.py#L108-L140), [pd.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/pd.py#L373-L382)) paired with level-triggered `input.woken` ([native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L898-L905)), and `prepare_reset()` awaits explicit `("stopped", drain_failure())` with a 500 ms deadline and rejects with `control_reset_failed` if any rank or queue/PD/transfer state fails to drain cleanly ([scheduler.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/scheduler.py#L374-L389), [workers.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/workers.py#L310-L367), [broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L428-L476)). |
| **`R2-MF-02`** (`PollMargins` Already-Committed Late-Same-ns, `PollGate::completed` Action/Sample & PD Candidate Bound) | **CLOSED** | `PollMargins::miss` skips `pending_` for already-committed events, ignores same-ns later-microstep `0` without retaining, and records negative witness when `committed->ns > at.ns` ([poll_margins.cpp](file:///home/prologue/src/engine/core/serving/execution/poll_margins.cpp#L71-L86)). `PollGate::completed` attributes `pending.action` and `pending.sample` ([native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L1127-L1135)). PD polls emit explicit `pd_transition` (`kv_ready`/`kv_success`), validated in `NativeTemplates::qualify_action`, and `track_pd_poll` bounds candidates by `notice.registered_at <= read.sample` ([pd.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/pd.py#L258-L299), [templates.cpp](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L491-L499), [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L1409-L1449)). |
| **`R2-MF-03`** (Pre-`hello` `WorkerProtocol` Guard & `expand_action` Cancel Isolation) | **PARTIAL — REOPENED (`R3-NEON-01`)** | Task validation precedes `connect_worker()` ([sglang_session.cpp](file:///home/prologue/src/engine/core/serving/sglang_session.cpp#L170-L405), [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L198)) and `expand_action` cancel returns `cleanup_confirmed: true` without retiring a warm broker ([serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L403-L407)). **However**, `WorkerProtocol::teardown()` and `reset()` check `if (!handshaked_) return {};` **before** checking `!settled_` or `turn_ > 0` ([worker_protocol.cpp](file:///home/prologue/src/engine/core/serving/controller/worker_protocol.cpp#L248-L266)), falsely reporting `cleanup_confirmed: true` when Epoch-1 `hello` is cancelled/timed out in flight or fails post-ack nonce validation (`R3-NEON-01`). |
| **`R2-MF-04`** (Whole-Turn Qualification, Priming Allowlist & Priming Same-ns Budget) | **CLOSED** | Explicit priming allowlist (`ready`, `idle`, `input`, `cpu_*`, `protocol`, `transport.*`, `collective`), `NativeTemplates::qualify_action` and non-self `completed` check in `qualify_call` before commit ([native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L631-L689), [templates.cpp](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L450-L501)), and `!priming_` exemption removed from `timeline_.next_microstep()` ([native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L729)). |
| **`R2-MF-05`** (Declared Group/Op Authority, Strict `qualify_geometry`, Measured Scanner Bindings & Full-Range `ExecutionInputs`) | **PARTIAL — REOPENED (`R3-NEON-03`)** | `qualify_geometry` clears caller geometry, validates request ID/slot/allocated tokens, and recomputes from live `KvPool::ranges` ([sglang_session.cpp](file:///home/prologue/src/engine/core/serving/sglang_session.cpp#L90-L144)). Measured scanner passes `next_action()` bindings without mutating `actor.next` and marks `scan->truncated` on skips ([session.cpp](file:///home/prologue/src/engine/core/serving/session.cpp#L92-L113)). `ExecutionInputs` detects JSONL vs monolithic via parsed `yyjson` fields, admits `context_value`/`layout` records up to `64 MiB`, others up to `8 MiB`, stream up to `256 MiB` ([execution_inputs.cpp](file:///home/prologue/src/engine/core/serving/execution_inputs.cpp#L171-L264), [execution_inputs.cpp](file:///home/prologue/src/engine/core/serving/execution_inputs.cpp#L794-L808)). **However**, `NativeController::collective()` keys directed `p2p` transfers by undirected sorted `canonical` group instead of directed `*members` ([native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L588-L612)), causing full-duplex PP=2 transfers to collide (`R3-NEON-03`). |
| **`R2-MF-06`** (Strict Python `ResidentClient`, Crash Detail, Warm Broker `require_control`, Orphan Container Sweep & `Publication::seal`) | **PARTIAL — REOPENED (`R3-NEON-02`)** | Python `ResidentClient` checks strict frame fields, surfaces resident stderr/exit detail, preserves `ContractError`, and `ExplorationTask` sweeps orphan containers and passes `require_control` for warm broker reuse ([control_peer.py](file:///home/prologue/src/python/prologue/common/control_peer.py#L220-L380), [prediction.py](file:///home/prologue/src/python/prologue/host/workflow/prediction.py#L245-L330), [exploration.py](file:///home/prologue/src/python/prologue/host/workflow/exploration.py#L100-L145)). **However**, `Publication::seal()` truncates `file_` and releases budget **before** checking `file_ < 0 || visible_ || renamed_` or `write_error_` ([publication.cpp](file:///home/prologue/src/engine/tools/publication.cpp#L202-L215)), allowing in-place truncation of an already-published/renamed file (`R3-NEON-02`). |
| **`R2-SI-01`** (Regression Coverage) | **CLOSED** | Concrete regressions added in [stage3_timeline.cpp](file:///home/prologue/src/engine/tests/stage3_timeline.cpp#L1319-L1327) and [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L174-L238), [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L473-L693), [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L779-L924), [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L1235-L1495), [stage3.py](file:///home/prologue/src/engine/tests/stage3.py#L1567-L1606). (New regressions should also cover `R3-NEON-01`..`04` once fixed.) |

---

## 3. Retroactive Stage 1 + Stage 2 + Stage 3 `modern-cpp` & 9-Skill Audit Summary

### Frozen Guardrails & Toolchain Envelope
- `src/shared/sglang_contract.json`: SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da` (**untouched**).
- `src/shared/cost_families.json`: SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199` (**untouched**).
- Zero `__pycache__` or `.pyc` files under `src/`. Zero `from __future__ import annotations` in any Stage-3-modified Python module.
- GCC 13.3.0 / libstdc++ 13 red-ban scan across `src/engine/`: **0** `<print>`, **0** `<format>`, **0** `std::ranges::to`, **0** `<flat_map>`, **0** `std::enable_if`, **0** plain `enum`, **0** C-style casts, **0** `std::thread` (uses `std::jthread`), **0** `union`, **0** `volatile`, **0** `malloc`/`free`/`printf`/`sprintf`.

### Checked Subsystems
- **Stage 1 (`core/contracts/`, `core/graph/`, `common/`, `tests/stage1*`)**:
  - `Result<T>` (`std::expected<T, Diagnostic>`), boxed `Diagnostic`, `sizeof(CoarseGraph) == 16`, deleted rvalue borrow overloads (`const && = delete`), 100% `[[nodiscard]]` coverage on fallible APIs, checked arithmetic (`checked_duration.hpp`), and non-tautological seeded PBTs (canonical JSON vs Python `Fraction` oracle, Floyd-Warshall DAG reachability oracle, chunk-invariant SHA-256) are exemplary.
- **Stage 2 (`core/templates/`, `adapters/`, `sglang/{abi,shared}/`, `tests/stage2*`)**:
  - Algebraic sum types (`TemplateReference`, `RepeatSpec`, `SelectionOutcome`, `EvidenceGap`), 100% `[[nodiscard]]` coverage on fallible APIs, sound signed integer math in `guard.cpp:122-144` (verified across all 4 sign quadrants + `INT64_MIN`), and strong Stage 2 PBTs (`stage2_templates.cpp`, `stage2_sglang.cpp`, `stage2.py`).
  - **Retroactive finding**: `link_templates` (`tools/commands.cpp:358`) assumes `!library.resources.empty()` even though `TemplateLibrary::validate_observations()` permits empty `resources`, causing an uncaught `std::out_of_range` (`SIGABRT`) and skipping output directory rollback (`R3-NEON-04`). Minor pre-Stage-3 Python hygiene items (`R3-NEON-08`) and standalone `require_linear_guard` arity-0 check (`R3-NEON-10`).
- **Stage 3 (`core/serving/`, `tools/`, `core/performance/legacy_cost_bridge.*`, `sglang/control/`, `runtimes/pytorch/control.py`, `host/workflow/`, `verification/`, `tests/stage3*`)**:
  - Strong overall architecture: non-blocking `FramedUdsPeer`, RAII `UniqueFd`, `std::jthread` + `std::stop_token`, `Timeline` event-lease reclamation, `PollMargins`, transactional `Publication`.
  - **Findings**: `R3-NEON-01` (`WorkerProtocol` teardown/reset guard order), `R3-NEON-02` (`Publication::seal` closed/renamed/error guard), `R3-NEON-03` (`p2p` collective keying), `R3-NEON-05` (`std::strerror` MT-Unsafe in `control_peer.cpp`), `R3-NEON-06` (sole raw `new` in `service.cpp:255`, pointer+length/`reinterpret_cast` in `control_peer.cpp`, 44 missing `[[nodiscard]]` on Stage 3 `Result<T>` APIs).
- **Compiler & Linker Hardening (`src/engine/CMakeLists.txt`, `build/engine-rel/`)**:
  - Verified ELF artifacts: static `prologue` / `prologue_local_graphs` have `GNU_RELRO`, `GNU_STACK RW`, `__stack_chk_fail`; dynamic `prologue` has `PIE`, `BIND_NOW`, `GNU_RELRO`, `GNU_STACK RW`, `__stack_chk_fail`.
  - **Gaps (`R3-NEON-07`)**: `yyjson` C parser compiled without `-fstack-protector-strong -ftrivial-auto-var-init=zero`; `stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer` omit those flags; Release builds omit `-D_FORTIFY_SOURCE=2` (0 `*_chk@GLIBC` symbols in dynamic `prologue`) and `-fstack-clash-protection` / explicit `-Wl,-z,relro,-z,now,-z,noexecstack`.

---

## 4. Findings

### `R3-NEON-01` (`Must Fix`) — `WorkerProtocol::teardown()` / `reset()` Checks `!handshaked_` Before `!settled_`, Falsely Confirming Cleanup After Interrupted or Failed Epoch-1 `hello`

- **Anchor**: [worker_protocol.cpp](file:///home/prologue/src/engine/core/serving/controller/worker_protocol.cpp#L90-L102), [worker_protocol.cpp](file:///home/prologue/src/engine/core/serving/controller/worker_protocol.cpp#L176-L195), [worker_protocol.cpp](file:///home/prologue/src/engine/core/serving/controller/worker_protocol.cpp#L248-L266), interacting with [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L176-L180), [serving.cpp](file:///home/prologue/src/engine/tools/serving.cpp#L382).
- **Trace / Counterexample**:
  1. **Interrupted Epoch-1 `hello`**: `WorkerProtocol::hello()` calls `acknowledgement()` -> `turn()`, which increments `turn_` to `1`, sets `settled_ = false` (`worker_protocol.cpp:96-97`), writes the `hello` frame to the Broker, and blocks in `peer_.exchange(...)`. While the Broker is executing `start_ranks()` ([broker.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/broker.py#L349)), the owner sends `cancel_job` (or the 60 s timeout fires). `peer_.exchange()` returns `ErrorCode::cancelled` (`settled_` remains `false`, `handshaked_` remains `false`). `run_simulation` catches the failure (`serving.cpp:382`) and calls `assets.retire("cancelled")` -> `worker_->teardown("cancelled")`. Line 263 (`if (!handshaked_) return {};`) short-circuits **before** `turn()`'s `!settled_` guard (line 91), returning success. The resident job emits `cleanup_confirmed: true` even though a `hello` turn was left unsettled on the wire and rank threads may still be starting/running in the Broker.
  2. **Post-ack `hello` validation failure**: If the Broker accepts `hello` (spawning ranks in Epoch 1) and replies with a mismatched `plan_nonce`, `turn()` sets `settled_ = true` (`turn_ == 1`), `hello()` fails at line 192 before setting `handshaked_ = true`, and `teardown()` again returns `{}` (`cleanup_confirmed: true`) without sending `teardown` to shut down the spawned ranks.
  3. **Epoch asymmetry**: Because `reset()` never clears `handshaked_`, the exact same mid-`hello` cancel on Epoch 2 *does* fail closed with `control_teardown_failed` (`cleanup_confirmed: false`), while Epoch 1 silently reports `cleanup_confirmed: true`.
- **Minimal Clean Fix**:
  In both `WorkerProtocol::reset()` and `WorkerProtocol::teardown()`, check `!settled_` **first**:
  ```cpp
  if (!settled_)
      return std::unexpected(Diagnostic{ErrorCode::control_teardown_failed, "", "worker turn did not settle"});
  if (!handshaked_ && epoch_ == 1 && turn_ == 0) return {};
  ```
  If `!handshaked_ && turn_ > 0`, fail closed (or still send `teardown` so the Broker shuts down any spawned ranks rather than returning `{}`). Clear `handshaked_ = false` in `reset()` (note: keeping `epoch_ > 1` ensures Epoch-2 pre-`hello` teardown still sends `teardown` to the warm Broker, which `broker.py:368-377` already accepts at `turn=1` when `self.job is None`). Add a regression in `stage3.py` cancelling a job while Epoch-1 `hello` is blocked on the Broker and asserting `cleanup_confirmed is False`.

---

### `R3-NEON-02` (`Must Fix`) — `Publication::seal()` Truncates Already-Published/Renamed or Write-Failed Files Before Checking Closed/Error State

- **Anchor**: [publication.cpp](file:///home/prologue/src/engine/tools/publication.cpp#L172-L215), [execution_trace.cpp](file:///home/prologue/src/engine/tools/execution_trace.cpp#L268-L274).
- **Trace / Counterexample**:
  `Publication::seal()` does not check `file_ < 0 || visible_ || renamed_` or `write_error_` before executing the `if (before_footer_)` truncation block:
  1. Call `trace.prepare(true)` (`seal` writes footer and populates `before_footer_`), then `trace.finish(false)` (renames file to destination and sets `visible_ = true`; `file_` remains open until `~Publication()`). Calling `trace.prepare(false)` (or `Publication::seal(...)` directly) passes `completeness_ == complete` (`execution_trace.cpp:270`) and executes `::ftruncate(file_, static_cast<off_t>(size))` on the **already-published visible file on disk** before `append(footer)` returns `"publication is closed"` at line 173, permanently corrupting the published file!
  2. The same in-place truncation occurs if `seal()` is invoked after transactional `finish(..., true)` has already `renameat2`'d the file (`renamed_ == true`, `visible_ == false`), or if a previous `seal()` failed inside `write_all()` (`write_error_` set) — line 206 truncates `file_` and releases budget before `append()` returns `*write_error_`.
  3. Furthermore, if `append()` is called directly after `seal()`, `before_footer_` still holds the stale pre-footer offset so a subsequent `seal()` silently truncates away records appended after the first `seal()`.
- **Minimal Clean Fix**:
  - Guard the top of `Publication::seal()` with:
    ```cpp
    if (file_ < 0 || visible_ || renamed_) return invalid_value("publication is closed");
    if (write_error_) return std::unexpected(*write_error_);
    ```
  - Extend `append_encoded_line()` (`line 173`) and `prepare()` (`line 189`) to also reject when `renamed_` is true (`if (file_ < 0 || visible_ || renamed_)`), and clear `before_footer_.reset()` on non-seal `append_encoded_line()` calls (using a private `append_line_raw()` shared by `append_encoded_line()` and `seal()`).
  - Add a unit test in `stage1_contracts.cpp` verifying `seal()` after `finish()` returns an error without modifying the published file or its SHA-256.

---

### `R3-NEON-03` (`Must Fix`) — `NativeController::collective()` Keys Directed `p2p` Transfers by Undirected Sorted `canonical` Group, Rejecting Full-Duplex PP=2 Transfers

- **Anchor**: [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L496-L497), [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L511-L516), [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L588-L612).
- **Trace / Counterexample**:
  In `NativeController::collective()`, `canonical` is always sorted `*members` (`line 496-497`). For `rule == sglang::PayloadRule::p2p` (`operation == "transfer"`), line 512 validates directed routes `(src, dst)` against `pipeline_routes_` / `pd_routes_` and line 588 intentionally keeps `*members` ordered (`[0, 1]` vs `[1, 0]`). Yet lines 591 and 595 key both `state.next_by_rank` and `state.exchanges` on the **undirected** `canonical`:
  - On a 2-stage pipeline (`PP=2`), both `(0, 1)` (forward proxy tensors) and `(1, 0)` (output tensors) are valid directed entries in `pipeline_routes_`.
  - Rank 0 issues a forward transfer `group=[0, 1], binding="send", sequence=0` -> creates `state.exchanges[{"transfer", [0, 1], 0}]` with `exchange.members = [0, 1]` and advances `next_by_rank[{"transfer", [0, 1], 0}]` to `1`.
  - Before Rank 1 issues its `recv` for `[0, 1]`, Rank 1 issues a reverse transfer `group=[1, 0], binding="send", sequence=0` -> looks up `next_by_rank[{"transfer", [0, 1], 1}] == 0` and collides on `state.exchanges[{"transfer", [0, 1], 0}]`. Line 598 (`exchange.members != *members`) rejects valid full-duplex traffic with `invalid_value("collective endpoints disagree on ordered membership", "/args/group")`.
  - Even sequentially, Rank 0's `send` on `[0, 1]` and `recv` on `[1, 0]` share one `next_by_rank[{"transfer", [0, 1], 0}]` sequence counter instead of independent per-route sequences.
- **Minimal Clean Fix**:
  Key both maps by directed `*members` for `p2p` and sorted `canonical` for group collectives:
  ```cpp
  const auto & key_group = rule == sglang::PayloadRule::p2p ? *members : canonical;
  auto & next = state.next_by_rank[{channel, key_group, call.rank}];
  ...
  auto [where, inserted] = state.exchanges.try_emplace({channel, key_group, sequence},
      CollectiveExchange{operation, *dtype, *shape, *members, {}});
  ```

---

### `R3-NEON-04` (`Must Fix`) — `link_templates` Dereferences `library.resources.at(0)` Unchecked, Causing Uncaught `std::out_of_range` (`SIGABRT`) and Skipping Output Directory Rollback

- **Anchor**: [commands.cpp](file:///home/prologue/src/engine/tools/commands.cpp#L330-L366), [main.cpp](file:///home/prologue/src/engine/tools/main.cpp#L8-L15), [validation.cpp](file:///home/prologue/src/engine/core/templates/validation.cpp#L315-L346).
- **Trace / Counterexample**:
  `TemplateLibrary::validate_observations()` (`validation.cpp:315-346`) and `TemplateLibrary::link_local_implementations()` (`local.cpp:279-321`) both accept a valid library with `resources: []` (whenever its entries reference zero resources). When `prologue link-templates paths.json out_dir` runs on such a library:
  1. `read_template_library` and `link_local_implementations` succeed.
  2. `std::filesystem::create_directory(directory, error)` (`commands.cpp:351`) creates `out_dir` on disk (and earlier iterations of the loop may have already written `<rank>.json` files into `out_dir`).
  3. Line 358 evaluates `library.resources.at(0).rank`, throwing `std::out_of_range`.
  4. Because `tools/main.cpp:8-15` has no `try/catch`, the process terminates via `std::terminate()` (`SIGABRT`), emits no structured JSON diagnostic, and skips line 361 `std::filesystem::remove_all(directory, error)`, leaving an empty or partially published `out_dir` on disk.
- **Minimal Clean Fix**:
  Before calling `std::filesystem::create_directory(directory, error)` at `commands.cpp:349`, validate every linked library:
  ```cpp
  for (const auto & library : libraries) {
      if (library.resources.empty())
          return invalid_value("linked template library requires a worker resource", "/resources");
  }
  ```

---

### `R3-NEON-05` (`Should Improve`) — Non-Thread-Safe `std::strerror(error)` in Resident Multi-Threaded `FramedUdsPeer`

- **Anchor**: [control_peer.cpp](file:///home/prologue/src/engine/core/serving/controller/control_peer.cpp#L61-L64), [control_peer.cpp](file:///home/prologue/src/engine/core/serving/controller/control_peer.cpp#L110-L113).
- **Detail**:
  `prologue serve` runs two concurrent threads — the owner management loop thread and the `std::jthread` job worker thread — both of which use `FramedUdsPeer` and call `socket_error()` on socket errors. POSIX classifies `std::strerror()` as MT-Unsafe (`race:strerror`), and line 111 additionally mutates `errno = pending;` before invoking `socket_error()`. Elsewhere in the same binary ([publication.cpp](file:///home/prologue/src/engine/tools/publication.cpp#L18-L20)), `std::generic_category().message(error)` is already used cleanly and thread-safely.
- **Minimal Clean Fix**:
  ```cpp
  Diagnostic socket_error(std::string_view operation, int error = errno) {
      return {ErrorCode::io, "", std::string(operation) + ": " + std::generic_category().message(error)};
  }
  ```
  And at `control_peer.cpp:110-113`, return `std::unexpected(socket_error("connect control socket", pending));` without assigning to `errno`.

---

### `R3-NEON-06` (`Should Improve`) — `modern-cpp` Boundary Idioms in Stage 3: Sole Raw `new`, Pointer+Length / `reinterpret_cast` Wire Helpers, and Missing `[[nodiscard]]` on Stage 3 `Result<T>` APIs

- **Anchor**:
  - [service.cpp](file:///home/prologue/src/engine/core/serving/resources/service.cpp#L255) (`prepared.pool_.reset(new KvPool(pool_))`) + [kv_pool.hpp](file:///home/prologue/src/engine/core/serving/resources/kv_pool.hpp#L185)
  - [control_peer.cpp](file:///home/prologue/src/engine/core/serving/controller/control_peer.cpp#L48-L57), [control_peer.cpp](file:///home/prologue/src/engine/core/serving/controller/control_peer.cpp#L130), [control_peer.cpp](file:///home/prologue/src/engine/core/serving/controller/control_peer.cpp#L143), [control_peer.cpp](file:///home/prologue/src/engine/core/serving/controller/control_peer.cpp#L170)
  - [action_graphs.hpp](file:///home/prologue/src/engine/core/serving/action_graphs.hpp#L23-L26), [control.hpp](file:///home/prologue/src/engine/core/serving/control.hpp#L21-L32), [session.hpp](file:///home/prologue/src/engine/core/serving/session.hpp#L26), [cpu_messages.hpp](file:///home/prologue/src/engine/core/serving/controller/cpu_messages.hpp#L36-L88), [native.hpp](file:///home/prologue/src/engine/core/serving/controller/native.hpp#L66-L154)
- **Detail**:
  1. `service.cpp:255` is the **sole raw `new`** in the entire cleanroom Stage 1–3 C++23 codebase (used only because `KvPool(const KvPool &)` is private + `friend class ResourceService`).
  2. `control_peer.cpp` uses a raw `(char * data, std::size_t size)` pair in `fill()` (line 48), a C-style `int fds[2]{}` (line 130), and `std::memcpy` / `reinterpret_cast<const char *>(&prefix)` (lines 143, 170) instead of `std::span<char>`, `std::array<int, 2>`, and `std::bit_cast`.
  3. While Stage 1 (`core/contracts/`, `core/graph/`), Stage 2 (`core/templates/`, `adapters/`), and `tools/` have **100% `[[nodiscard]]` coverage** on `Result<T>`-returning declarations, these 5 Stage 3 headers omit `[[nodiscard]]` on 44 fallible `Result<T>` methods (and libstdc++ 13 `std::expected` is not `[[nodiscard]]` at class level, so discarded error results compile silently).
- **Minimal Clean Fix**:
  - Add a private `struct CloneTag { explicit CloneTag() = default; };` constructor on `KvPool` (or private `KvPool::clone() const`) and replace `new KvPool(pool_)` with `std::make_unique<KvPool>(CloneTag{}, pool_)`.
  - Refactor `fill(int fd, std::span<char> buffer, std::size_t & cursor)`, `std::array<int, 2> fds{-1, -1}`, and `std::bit_cast<std::uint32_t>(prefix_)` / `std::bit_cast<std::array<char, sizeof(prefix)>>(prefix)` in `control_peer.cpp`.
  - Annotate the 44 `Result<T>` declarations in the 5 Stage 3 headers with `[[nodiscard]]`.

---

### `R3-NEON-07` (`Should Improve`) — Compiler Hardening Gaps in `src/engine/CMakeLists.txt` (`yyjson` Unhardened, Inconsistent Test Target Flags, Missing `_FORTIFY_SOURCE` & `-fstack-clash-protection`)

- **Anchor**: [CMakeLists.txt](file:///home/prologue/src/engine/CMakeLists.txt#L15-L16), [CMakeLists.txt](file:///home/prologue/src/engine/CMakeLists.txt#L140-L155), [CMakeLists.txt](file:///home/prologue/src/engine/CMakeLists.txt#L230-L256).
- **Evidence** (verified against `build/engine-rel/compile_commands.json` and `readelf -Ws build/engine-rel/engine-linked/dynamic/prologue`):
  1. `yyjson` (`CMakeLists.txt:15`), the C parser ingesting untrusted external JSON bytes, is compiled with only `-O3 -DNDEBUG` — no `-fstack-protector-strong`, no `-ftrivial-auto-var-init=zero`, no `-fstack-clash-protection`.
  2. Production targets omit `-D_FORTIFY_SOURCE=2` in Release builds (`readelf -Ws` confirms zero `*_chk@GLIBC` fortified calls in the dynamic `prologue` binary) and omit `-fstack-clash-protection` and explicit `-Wl,-z,relro,-z,now,-z,noexecstack` on dynamic executables (currently relying on distro defaults).
  3. Stage 1/2 test executables (`stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`, lines 237 & 255) omit `-fstack-protector-strong -ftrivial-auto-var-init=zero` unlike `stage3_timeline` (line 231).
- **Minimal Clean Fix**:
  Define a shared CMake hardening flag list (`-fstack-protector-strong`, `-ftrivial-auto-var-init=zero`, `-fstack-clash-protection`, `$<$<NOT:$<CONFIG:Debug>>:-U_FORTIFY_SOURCE>`, `$<$<NOT:$<CONFIG:Debug>>:-D_FORTIFY_SOURCE=2>`) and apply it uniformly to all production targets, `yyjson`, and all test executables; add `-Wl,-z,relro,-z,now,-z,noexecstack` to dynamic link targets.

---

### `R3-NEON-08` (`Nit`) — Pre-Stage-3 `from __future__ import annotations` in Three `sglang/shared/` Modules & Inaccurate Generator Return Type

- **Anchor**: [configuration.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/configuration.py#L3), [expert_layout.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/expert_layout.py#L3), [kv_layout.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/kv_layout.py#L3), [pipeline_calls.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py#L103).
- **Detail**: All Stage-3-touched Python modules already comply with `spec.md` §1 C7 (zero `from __future__ import annotations`), leaving only these three pre-Stage-3 `sglang/shared/` modules in Stage 1–2 scope. Additionally, `PipelineMessages.fields` (`pipeline_calls.py:103`) is annotated `-> list[dict]` despite using `yield` (actual return type is `Iterator[Any]`).
- **Minimal Clean Fix**: Remove `from __future__ import annotations` from those three files and change `PipelineMessages.fields`'s return annotation to `Iterator[Any]`.

---

### `R3-NEON-09` (`Nit`) — Remaining Raw C-Style Fixed Arrays in Internal Lookup Tables & Scratch Buffers

- **Anchor**: [json.cpp](file:///home/prologue/src/engine/core/contracts/json.cpp#L127), [json.cpp](file:///home/prologue/src/engine/core/contracts/json.cpp#L178), [json.cpp](file:///home/prologue/src/engine/core/contracts/json.cpp#L324), [sha256.cpp](file:///home/prologue/src/engine/core/contracts/sha256.cpp#L30), [projection.cpp](file:///home/prologue/src/engine/core/graph/projection.cpp#L405), [member_map.cpp](file:///home/prologue/src/engine/core/templates/member_map.cpp#L155), [templates.cpp](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L277), [commands.cpp](file:///home/prologue/src/engine/tools/commands.cpp#L442-L453).
- **Detail**: Small local/table C arrays (`char bytes[64]`, `char buffer[8192]`, `constexpr Command commands[]`, etc.) remain alongside `std::array` used elsewhere (`expression.cpp:40`, `types.cpp:46-50`, `publication.cpp:58`).
- **Minimal Clean Fix**: Prefer `std::array` (with CTAD where appropriate) for uniform `.size()`/`.data()` bounds ergonomics and zero array-to-pointer decay.

---

### `R3-NEON-10` (`Nit`) — Standalone `require_linear_guard()` Accepts Zero-Argument `["add"]` / `["mul"]`

- **Anchor**: [guard.cpp](file:///home/prologue/src/engine/core/templates/guard.cpp#L57-L75).
- **Detail**: `linear()` accepts `["add"]` (returning `0`) and `["mul"]` (returning `1`) when `value.size() == 1`. Currently benign at all production call sites because `read_guard()` (`library.cpp:31`) and `MapMembers::read()` (`member_map.cpp:133-134`) immediately invoke `Expression::parse()`, which rejects arity 0 (`expression.cpp:72`).
- **Minimal Clean Fix**: Add `if ((op != "add" && op != "mul") || value.size() < 2) return invalid();` at `guard.cpp:58` so `require_linear_guard()` is self-contained as a public header contract.
