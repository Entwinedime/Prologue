# Stage 3 Round 3 Review Report — Carbon (`r-carb-s3r3`)

**Reviewer**: `r-carb-s3r3` (Wire Protocol, Python 3.11+ `python-dev`/`modern-python`, Multi-Rank Control & PBT Reviewer)
**Stage**: Stage 3 Round 3 (`Serving Execution Core + Brokered Multi-Rank Native Control`) + Retroactive Stage 1–3 Full-Code Audit

---

## 1. Overall Grade & Gate Verdict

- **Gate Verdict**: **FAIL (NO-GO)**
- **Overall Grade**: **B-**
- **Finding Counts**:
  - `Must Fix`: **4** (`R3-CARBON-01`..`R3-CARBON-04`)
  - `Should Improve`: **2** (`R3-CARBON-05`, `R3-CARBON-06`)
  - `Nit`: **2** (`R3-CARBON-07`, `R3-CARBON-08`)

While the Round 3 implementation cleanly resolves multi-rank PD/PP idle parking (`R2-MF-01`), retrospective `PollGate::completed` negative margins and explicit `pd_transition` matching (`R2-MF-02`), priming pre-commit qualification (`R2-MF-04`), canonical `ResidentResponse` validation, warm-Broker image checks, and regression vectors (`R2-SI-01`), four concrete state-machine / wire-protocol / boundary defects remain (`3` incomplete edge cases in `R2-MF-03`, `R2-MF-05`, `R2-MF-06` and `1` retroactive Stage 2/3 CLI crash in `link-templates`), alongside two `Should Improve` items (cross-language `reset`/`teardown` timeout inversion + `reset_confirmed` SIGTERM race, and `MT-Unsafe` `std::strerror` in multi-threaded `control_peer.cpp`).

---

## 2. Closure Verification of `rulings-r2.md`

| Ruling ID | Status | Verification & Exact File+Line Proof |
|---|---|---|
| **`R2-MF-01`** | **CLOSED** (`Should Improve` timing margin in `R3-CARBON-05`) | **Multi-rank PD/PP wake, outside-flow send drain, and confirmed warm reset**:<br>• `src/python/prologue/integrations/frameworks/sglang/control/requests.py:115-123`: All ranks park on `calls.idle(waiting=True)` when `not calls.started`, running `metadata_transport.drain()` and `pd.exchange()` before parking and `pd.exchange()` after waking.<br>• `src/python/prologue/integrations/runtimes/pytorch/control.py:138, 163-175`: Tracks `!receiving && operation == "isend" && !in_flow` handles in `outside_flow_sends` and drains via idempotent `work.wait()`.<br>• `src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:374-381`, `workers.py:310, 362-368`, `broker.py:428-454, 469-476, 605-611`: `prepare_reset()` sends `NativeStopped(confirm=True)`, verifies `("stopped", None)` from all ranks and empty queues/collectives/transfers/messages, else fails with `control_reset_failed`. *(See `R3-CARBON-05` for the C++ `1000 ms` vs Python `1400 ms` reset/teardown timeout budget inversion and `0.15 s` `reset_confirmed` exit grace.)* |
| **`R2-MF-02`** | **CLOSED** | **Retrospective `PollGate::completed` negative margins, microstep visibility, and explicit PD transition**:<br>• `src/engine/core/serving/execution/poll_margins.cpp:71-86`: When `target->committed` is already populated (`committed > at`), erases stale `pending_[index]` without inserting, excludes `margin == 0` when `committed->ns == at.ns && committed->microstep > at.microstep`, and records negative `margin` (`at.ns - committed->ns < 0`) into `miss_max_negative`.<br>• `src/engine/core/serving/controller/native.cpp:1131-1135, 1298, 1411-1418, 1429-1448` & `sglang/control/pd.py:259-273, 297-298`: `PollGate::completed` uses `pending.action` and `pending.sample`; `track_pd_poll` filters `notice.registered_at <= read.sample` and matches explicit `work["pd_transition"]` (`"kv_ready"` vs `"kv_success"`). |
| **`R2-MF-03`** | **PARTIAL (`R3-CARBON-01`)** | • `sglang_session.cpp:170-420` + `native.cpp:198` defer `connect_worker()` until after qualification, and `tools/serving.cpp:403-407` preserves the warm simulation `Broker` on `ExpandJob` cancellation.<br>• **Remaining defect (`R3-CARBON-01`)**: `worker_protocol.cpp:249, 263` checks `if (!handshaked_) return {};` *before* checking `if (!settled_)`, so cancelling or timing out mid-`hello()` (`settled_ == false, handshaked_ == false`) falsely returns `{}` from `teardown()` and reports `"cleanup_confirmed": true` without sending `teardown` to the `Broker`. |
| **`R2-MF-04`** | **CLOSED** | **Pre-commit action/observation qualification, priming allowlist, and priming microstep budget**:<br>• `src/engine/adapters/sglang/templates.cpp:450-501` & `native.cpp:631-634, 648-649, 680-689, 729`: Priming rejects serving opcodes at `/op`; `qualify_action` and non-self-observation (`*producer != *boundary`, `event != *boundary`) run inside `qualify_call` prior to any turn state mutation; `timeline_.next_microstep()` charges `max_same_ns_events` unconditionally during priming and serving. |
| **`R2-MF-05`** | **PARTIAL (`R3-CARBON-02`)** | • `sglang_session.cpp:90-144` enforces live `KvPool` slot/token bounds and overwrites caller `page_table_geometry`; `session.cpp:92-112` previews only the first queued action per actor in measured `scan_gaps` without advancing `actor.next`; `execution_inputs.cpp:112-135, 190-191, 799-801` supports `64 MiB` `context_value`/`layout` JSONL lines and parsed-root format dispatch.<br>• **Remaining defect (`R3-CARBON-02`)**: `native.cpp:591, 595` keys `PayloadRule::p2p` (`transfer`) sequence counters and live exchanges on sorted `canonical` membership instead of directed `*members` (`[sender, receiver]`), causing valid bidirectional `PP >= 2` transfers (`0 -> 1` and `1 -> 0`) to collide on sequence/membership. |
| **`R2-MF-06`** | **PARTIAL (`R3-CARBON-03`)** | • `common/control_peer.py:280-437` enforces canonical output/gate ordering and closed gap schemas; `broker.py:235-237, 381-385` sends correlated `RankFailure` error replies; `prediction.py:93-96` re-verifies container image/task on warm Broker reuse; `exploration.py:103-107` sweeps `sessions/*/containers.json`.<br>• **Remaining defect (`R3-CARBON-03`)**: `tools/publication.cpp:202-215` (`Publication::seal`) truncates `file_` and releases `StorageBudget` *before* checking `file_ < 0 || visible_ || renamed_ || write_error_`, and `append_encoded_line`/`prepare` omit `renamed_`. |
| **`R2-SI-01`** | **CLOSED** | `src/engine/tests/stage3.py` and `src/engine/tests/stage3_timeline.cpp:1319-1328` cover management response vectors, invalid turns/priming/self-observation/routes, rank crash & dirty reset, broker isolation, storage quota exhaustion (`stage3.py:906-924`), warm exploration reuse & orphan sweep, `TP=2` PD drain/reset round-trip, retrospective `completed` negative margins, and live `KvPool` geometry mismatch (`stage3.py:1598-1605`). *(Add targeted regression vectors for `R3-CARBON-01`..`05` when closing Round 3.)* |

---

## 3. Retroactive Stage 1 + Stage 2 + Stage 3 `modern-cpp` & 9-Skill Audit Summary

1. **Frozen Contract & Hygiene Guardrails**:
   - `src/shared/sglang_contract.json` (`9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`) and `src/shared/cost_families.json` (`671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`) verified untouched; `0` `__pycache__`/`.pyc` under `src/`; `0` orphan headers; `0` `#include <print>`/`<format>`, `ranges::to`, `flat_map`, `without_fields`, `.local_document()`, or `.members().erase` in `src/engine/{core,adapters,tools}`.
2. **Stage 1–3 C++23 (`contracts/`, `graph/`, `templates/`, `adapters/sglang/`, `serving/`, `tools/`)**:
   - Audited all 116 C++23 engine headers/sources, `CMakeLists.txt`, `tests/header_audit.cmake`, and Release ELF binaries (`build/engine-rel/prologue`, `prologue_local_graphs`: static AArch64 ELF, `PT_INTERP == 0`, `DT_NEEDED == 0`, non-exec `GNU_STACK`, `GNU_RELRO`, `__stack_chk_guard`).
   - Verified zero raw `delete`, zero `printf`/`snprintf`, zero SFINAE, rvalue-deleted borrow views (`const && = delete;`), and checked integer arithmetic across `checked_duration.hpp` / `expression.cpp`. Confirmed `prepared.pool_.reset(new KvPool(pool_))` (`service.cpp:255`) is deliberate due to `private` `KvPool(const KvPool &)` + `friend class ResourceService` (`kv_pool.hpp:143-144`).
   - Uncovered `R3-CARBON-01`..`04` (`Must Fix`), `R3-CARBON-06` (`Should Improve`), and `R3-CARBON-07` (`Nit`).
3. **Stage 1–3 Python 3.11+ (`common/`, `sglang/{abi,shared,control}/`, `runtimes/pytorch/`, `workers/control.py`, `host/`, `verification/`)**:
   - Audited 50 Python modules + `pyproject.toml`: strict `parse_as` boundary schemas (`@dataclass(frozen=True, slots=True, kw_only=True)`, `StrEnum`, `bool`-as-`int` rejection, int64 bounds), explicit UDS/subprocess/Docker deadlines, process-group reaping, and `BaseExceptionGroup` cleanup preservation. Uncovered `R3-CARBON-05` (`Should Improve`) and `R3-CARBON-08` (`Nit`).
4. **Property-Based Testing (`stage1_contracts.cpp`, `stage2_templates.cpp`, `stage2_sglang.cpp`, `stage3_timeline.cpp`, `stage1.py`, `stage2.py`)**:
   - Verified `PROLOGUE_PBT_SEED` deterministic replay, non-tautological reference oracles (`Fraction` shortest-decimal, Floyd-Warshall, 6-way selection algebra, BFS anchor reachability, `reference::State` + byte-cell `HazardOracle`, $O(N^2)$ `reference_schedule`, 7-owner `LeaseId` history, and string-decimal `exact_difference` poll-margin history), and explicit non-vacuous coverage assertions.

---

## 4. Findings

### `R3-CARBON-01` — `[Must Fix]` `WorkerProtocol::teardown` and `WorkerProtocol::reset` check `!handshaked_` before `!settled_`, falsely confirming cleanup on an interrupted `hello`

- **Severity**: `Must Fix` (incomplete closure of `R2-MF-03`)
- **Anchors**:
  - `src/engine/core/serving/controller/worker_protocol.cpp:97-102, 187-194, 248-266`
  - `src/engine/tools/serving.cpp:176-180, 382`
- **Trace / Counterexample**:
  1. `NativeController::initialize` (`native.cpp:203`) calls `peer_->hello(job, cancel_fd, roles)`.
  2. `WorkerProtocol::hello` -> `acknowledgement` -> `turn` (`worker_protocol.cpp:97`) sets `settled_ = false` and writes the `hello` turn to the Unix socket.
  3. Suppose `cancel_fd` fires (`ErrorCode::cancelled`) or `peer_.exchange` times out (`ErrorCode::control_timeout`) before `hello_ack` is read (`line 101`): `settled_` remains `false` and `handshaked_` remains `false`, while the `Broker` has received `hello` (`broker.py:374`) and entered an active epoch with a reply in flight.
  4. `run_simulation` (`serving.cpp:382`) executes `assets.retire("cancelled")` -> `worker_->teardown("cancelled")`.
  5. `WorkerProtocol::teardown` (`worker_protocol.cpp:263`) evaluates `if (!handshaked_) return {};` *before* `turn()` can check `if (!settled_)`, returning success `{}` without sending `teardown` or confirming Broker state. `run_simulation` then emits `"cleanup_confirmed": true` (`serving.cpp:244, 395`) on an unconfirmed, mid-turn-interrupted Broker! (`WorkerProtocol::reset()` at `line 249` has the same ordering bug: calling `reset()` when `!handshaked_ && !settled_` returns `{}` and leaves a broken `settled_ == false` socket cached in `ResidentAssets`.)
- **Minimal Clean Fix**:
  - Check `if (!settled_)` *before* `if (!handshaked_)` in both `WorkerProtocol::reset()` and `WorkerProtocol::teardown()`:
    ```cpp
    Result<void> WorkerProtocol::reset() {
        if (!settled_) return std::unexpected(Diagnostic{ErrorCode::control_reset_failed, "", "worker turn did not settle"});
        if (!handshaked_) return {};
        ...
    }

    Result<void> WorkerProtocol::teardown(std::string_view reason) {
        if (!settled_) return std::unexpected(Diagnostic{ErrorCode::control_teardown_failed, "", "worker turn did not settle"});
        if (!handshaked_) return {};
        ...
    }
    ```

---

### `R3-CARBON-02` — `[Must Fix]` `NativeController::collective` keys `PayloadRule::p2p` (`transfer`) sequences and exchanges by undirected `canonical` membership instead of directed `[sender, receiver]`

- **Severity**: `Must Fix` (incomplete closure of `R2-MF-05`)
- **Anchors**:
  - `src/engine/core/serving/controller/native.cpp:57, 496-497, 511-516, 588-602`
- **Trace / Counterexample**:
  1. For a 2-stage pipeline (`PP = 2, TP = 1`, `world = {0, 1}`), `qualify_communication` (`native.cpp:57`) registers both directed P2P routes `{0, 1}` (`0 -> 1`) and `{1, 0}` (`1 -> 0`) in `pipeline_routes_`.
  2. When rank `0` posts `transfer` on `{0, 1}` (`members = {0, 1}`, `sequence = 0`) and rank `1` posts `transfer` on `{1, 0}` (`members = {1, 0}`, `sequence = 0`), `native.cpp:496-497` sorts `canonical = {0, 1}` for *both* directions.
  3. Although `line 588` deliberately leaves `*members` unsorted for `PayloadRule::p2p`, `line 591` (`state.next_by_rank[{channel, canonical, call.rank}]`) and `line 595` (`state.exchanges.try_emplace({channel, canonical, sequence}, ...)`) use `canonical` (`{0, 1}`) instead of `*members`:
     - **Concurrent `0 -> 1` (`seq 0`) and `1 -> 0` (`seq 0`)**: Rank `1` hits the open `state.exchanges[{"transfer", {0, 1}, 0}]` entry created by `0 -> 1` and fails at `line 598` (`exchange.members != *members`: `"collective endpoints disagree on ordered membership"`).
     - **Sequential `0 -> 1` (`seq 0`) then `1 -> 0` (`seq 0`)**: Because `0 -> 1` incremented `state.next_by_rank[{"transfer", {0, 1}, 1}]` to `1`, rank `1`'s first send on the independent reverse route `{1, 0}` (`sequence = 0`) fails at `line 592` (`sequence != next`).
- **Minimal Clean Fix**:
  - Key `next_by_rank` and `exchanges` by directed `*members` for `PayloadRule::p2p` and `canonical` for symmetric collectives (`native.cpp:590-596`):
    ```cpp
    const auto & group_key = rule == sglang::PayloadRule::p2p ? *members : canonical;
    auto & next = state.next_by_rank[{channel, group_key, call.rank}];
    if (sequence != next || sequence == INT64_MAX)
        return invalid_value("collective sequence must be consecutive for its group and rank", "/args/sequence");
    ++next;
    auto [where, inserted] = state.exchanges.try_emplace({channel, group_key, sequence},
        CollectiveExchange{operation, *dtype, *shape, *members, {}});
    ```

---

### `R3-CARBON-03` — `[Must Fix]` `Publication::seal` truncates `file_` and releases `StorageBudget` before checking closed, published/renamed, or prior-write-error state

- **Severity**: `Must Fix` (incomplete closure of `R2-MF-06`)
- **Anchors**:
  - `src/engine/tools/publication.cpp:173-174, 189-190, 202-215`
- **Trace / Counterexample**:
  1. Open a stream `Publication`, call `seal(footer_a)` (populating `before_footer_`), and publish it via `finish(true, true)` (`renamed_ = true`, staging file linked to `receipt_.path` while `file_` remains open on that published inode) or `finish(true, false)` (`visible_ = true`, `file_` still open).
  2. If `seal(footer_b)` is invoked afterward, `Publication::seal` (`line 203`) enters `if (before_footer_)` *without* checking `file_ < 0 || visible_ || renamed_ || write_error_`:
     - It executes `::ftruncate(file_, size)` (`line 206`) — **truncating the already-published destination file on disk** — and releases `budget_->release(receipt_.bytes - size)` (`line 208`), before `append(footer_b)` (`line 214`) either fails with `"publication is closed"` (if `visible_`) or overwrites the already-renamed destination file in place (if `renamed_ && !visible_`, because `append_encoded_line` line `173` only checks `file_ < 0 || visible_`, omitting `renamed_`).
     - Similarly, if an earlier `append` failed mid-write (`write_error_` set at `line 184`), `seal()` either snapshots the post-error `receipt_.bytes` into `before_footer_` (`line 212`) or truncates/releases budget before returning `*write_error_`.
- **Minimal Clean Fix**:
  - Enforce `if (file_ < 0 || visible_ || renamed_) return invalid_value("publication is closed");` and `if (write_error_) return std::unexpected(*write_error_);` at the very start of `Publication::seal` (`line 203`), and include `|| renamed_` in the closed-state guards of `append_encoded_line` (`line 173`) and `prepare` (`line 189`).

---

### `R3-CARBON-04` — `[Must Fix]` `link-templates` calls unchecked `library.resources.at(0)` (`SIGABRT` on empty `resources` + leaked output directory) and silently collapses duplicate rank shards

- **Severity**: `Must Fix` (Retroactive Stage 2/3 CLI Boundary Defect)
- **Anchors**:
  - `src/engine/tools/commands.cpp:355-364`
  - `src/engine/core/templates/library.cpp:886-887`
  - `src/engine/tools/main.cpp:13-14`
- **Trace / Counterexample**:
  1. `TemplateLibrary::decode` (`library.cpp:886`) permits `"resources": []`.
  2. Running `prologue link-templates <source-libraries.json> <output-directory>` where library #0 has `rank: 0` and library #1 has `"resources": []` creates `<output-directory>` (`commands.cpp:351`), publishes `<output-directory>/0.json`, and then evaluates `library.resources.at(0).rank` (`line 358`).
  3. Because clean-room `main()` (`main.cpp:8-15`) runs without `try`/`catch`, `std::vector::at(0)` throws uncaught `std::out_of_range` -> `std::terminate()` (`SIGABRT`), skipping both `std::filesystem::remove_all(directory, error)` (`line 361`) and `report_cli_error`, leaving partial `<output-directory>/0.json` on disk.
  4. In addition, if two input paths carry identical libraries for the same `resources[0].rank`, `Publication::write` (`publication.cpp:236`) treats `EEXIST` with identical SHA-256 as idempotent success, silently emitting fewer `<rank>.json` files than input libraries instead of rejecting the duplicate rank shard.
- **Minimal Clean Fix**:
  - Before `create_directory` in `link_templates` (`commands.cpp:349`), validate every loaded `library` for `!library.resources.empty()` (`invalid_value("template library requires at least one resource", "/resources")`) and check uniqueness of `library.resources.front().rank` in a `std::set<std::int64_t>` (`Diagnostic{ErrorCode::conflict, "/resources/0/rank", "duplicate template library rank"}`).

---

### `R3-CARBON-05` — `[Should Improve]` Cross-language `reset`/`teardown` timeout budget inversion (`1000 ms` C++ vs `1400 ms` Python) and tight `0.15 s` `reset_confirmed` exit grace

- **Severity**: `Should Improve`
- **Anchors**:
  - `src/engine/core/serving/controller/worker_protocol.cpp:251, 265`
  - `src/python/prologue/integrations/frameworks/sglang/control/broker.py:285-295, 444`
  - `src/python/prologue/integrations/frameworks/sglang/control/workers.py:287-311`
- **Trace / Counterexample**:
  1. When `prepare_reset()` (`broker.py:444`) hits its `0.50 s` deadline waiting for a stuck rank, `Broker._finish` (`lines 287-294`) runs `_close_world()` (`workers.py:287-305`: `0.15 s` join + `0.25 s` `SIGTERM` grace + `0.50 s` `SIGKILL` join = up to `0.90 s`, total **`1.40 s`**) *before* sending the structured `control_reset_failed` negative ack (`broker.py:293`). C++ `WorkerProtocol::reset()` (`worker_protocol.cpp:251`) times out first at `1'000 ms` with `ErrorCode::control_timeout` (`settled_ = false`) instead of receiving `ErrorCode::control_reset_failed`. The same cliff applies to `WorkerProtocol::teardown()` (`1'000 ms` vs `0.90 s` `_close_world()`).
  2. Conversely, when `prepare_reset()` succeeds (`world.reset_confirmed = True`), `workers.py:287` gives all ranks combined only `0.15 s` to finish `destroy_model_parallel()` + `destroy_distributed_environment()` (`workers.py:370-371`) and exit; if any rank takes `> 0.15 s` on a multi-rank world under CPU load, `workers.py:294` sends `SIGTERM` (`exitcode = -15`) and `line 310` (`if code != 0 and (world.reset_confirmed or ...)`) faults the clean reset with `RuntimeError` -> `control_reset_failed`.
- **Minimal Clean Fix**:
  - Increase the `acknowledgement` timeout in `WorkerProtocol::reset()` (`worker_protocol.cpp:251`) and `WorkerProtocol::teardown()` (`line 265`) from `1'000` ms to `3'000` ms, and grant `0.50 s` clean-exit grace in `workers.py:287` when `world.reset_confirmed` is `True` (`grace = monotonic() + (0.5 if world.reset_confirmed else 0.15)`).

---

### `R3-CARBON-06` — `[Should Improve]` Multi-threaded `MT-Unsafe` `std::strerror` call in `control_peer.cpp`

- **Severity**: `Should Improve`
- **Anchors**:
  - `src/engine/core/serving/controller/control_peer.cpp:61-64`
  - `src/engine/tools/serving.cpp:523, 545-635`
- **Trace / Counterexample**:
  - `ResidentServer` (`tools/serving.cpp`) runs a background `std::jthread` executing `run_job` (which calls `WorkerProtocol::connect`/`exchange` -> `socket_error`) concurrently with the main event-loop thread calling `FramedUdsPeer::accept`/`read`/`write` -> `socket_error`. Under POSIX.1 / glibc, `std::strerror(error)` (`control_peer.cpp:63`) is `MT-Unsafe race:strerror`, whereas `tools/publication.cpp:19` already uses thread-safe `std::generic_category().message(error)`.
- **Minimal Clean Fix**:
  - Include `<system_error>` in `src/engine/core/serving/controller/control_peer.cpp` and replace `std::strerror(error)` at `line 63` with `std::generic_category().message(error)`.

---

### `R3-CARBON-07` — `[Nit]` Missing `[[nodiscard]]` on fallible `Result<T>` declarations in six internal `core/serving/` headers

- **Severity**: `Nit`
- **Anchors**:
  - `src/engine/core/serving/action_graphs.hpp:23-26`
  - `src/engine/core/serving/control.hpp:21-32`
  - `src/engine/core/serving/session.hpp:26`
  - `src/engine/core/serving/sglang_session.hpp:42`
  - `src/engine/core/serving/controller/cpu_messages.hpp:35-37, 61, 80-88`
  - `src/engine/core/serving/controller/native.hpp:66-76, 84-85, 94-99, 112-114, 130, 136-140, 151-152, 180-181`
- **Trace / Observation**:
  - All existing callers inspect the returned `Result<T>`, but adding `[[nodiscard]]` aligns these six headers with `LocalWorkerBindings` (`adapters/registry.hpp:16-17`) and Stage 1–3 headers (`KvPool`, `WorkerProtocol`, `PollMargins`).
- **Minimal Clean Fix**:
  - Annotate the `Result<...>` declarations in those six headers with `[[nodiscard]]`.

---

### `R3-CARBON-08` — `[Nit]` Legacy `from __future__ import annotations` retained in three untouched `sglang/shared/` helper modules

- **Severity**: `Nit`
- **Anchors**:
  - `src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:3`
  - `src/python/prologue/integrations/frameworks/sglang/shared/expert_layout.py:3`
  - `src/python/prologue/integrations/frameworks/sglang/shared/kv_layout.py:3`
- **Trace / Observation**:
  - None of these three pre-existing helper modules participate in `parse_as` runtime annotation inspection or forward cyclic annotations; dropping `from __future__ import annotations` during Stage 5's scheduled `sglang/` pass aligns them with the rest of the Python 3.11+ codebase.
- **Minimal Clean Fix**:
  - Remove `from __future__ import annotations` from `configuration.py`, `expert_layout.py`, and `kv_layout.py`.
