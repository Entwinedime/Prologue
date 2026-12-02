# Stage 3 Implementation Plan: Resident Control Protocol v2, Resource State Machines, Fixed-Point Engine, Poll Margins & Tagged Evidence Gaps

**Author**: `p-neon-s3` (Blind Architecture & Deep-Module Planner)  
**Baseline Commit**: `2ff6b63` (`refactor/clean-architecture`)  
**Goal**: Replace Prologue's legacy newline-JSON serving bridge, exception-throwing `core/serving/**` + `tools/**`, shallow dual-track host runners, `$O(T)$` retained control history, and coarse timeline with a 100% cleanroom C++23 resident execution engine + UDS v2 protocol, transactional resource state machines, explicit-lease fixed-point simulation timeline, unified signed poll-margin tracker, and tagged `EvidenceGap` emission — verified by 7/7 CTests and 5 zero-dependency seeded PBT families on pure CPU (`0` NPU card-seconds).

**Architecture**: Four deep-module seams own the entire Stage 3 surface:
1. **`FramedUdsPeer` + `ManagementDaemon` + `JobRunner`** (C++ `core/serving/controller/control_peer.*`, `core/serving/protocol_v2.*`, `core/serving/daemon.*`; Python `common/control_peer.py`, `sglang/control/broker.py`, `host/workflow/prediction.py`): one length-prefixed `AF_UNIX` transport (`0700` dir + `SO_PEERCRED` UID check + `max_frame` + `poll()` multiplexing) backing the closed 4-op management protocol (`hello`, `run_job`, `cancel_job`, `shutdown`) and epoch-fenced worker protocol (`hello`, `advance`, `await_progress`, `reset`, `teardown`).
2. **Cleanroom `prologue_serving` + Quarantined `prologue_performance_legacy`** (`CMakeLists.txt` + `core/performance/legacy_cost_adapter.{hpp,cpp}`): isolates Stage 5's legacy `nlohmann::json` cost evaluator behind a single cleanroom header so 100% of `core/serving/**` and `tools/**` compile without `nlohmann_json` or `core/legacy/` on their include path and pass `header_audit.cmake`.
3. **Transactional Resource & Fixed-Point Execution Kernel** (`core/serving/resources/**` + `core/serving/execution/**`): `O(pages)` bitmap `KvPool` (`Prepend` vs `DeferredSorted` atomic merge/failure), `PrefixIndex`, generational `SlotPool`, physical-vs-logical `GraphDependencies`, `CommunicationLinks`, explicit `LeaseRegistry` (`LeaseId` + `EventHandle`), deterministic same-nanosecond multi-event fixed-point `Timeline` with shared `max_same_ns_events` budget, and opt-in zero-overhead `PollMarginTracker`.
4. **Value-Semantic `CoarseGraph` & `ponytail` Ceremony Deletion**: replaces `CoarseGraph`'s 6 `const T&` reference members with inline accessors (`sizeof(CoarseGraph) == 16`), eliminates `StreamPeer`, `serve-batch`, dual-track `PredictionProcess`/`PredictionSession`, single-adapter virtual shells, benchmark scripts, and `$O(T)$` retained control history (`work["preparation"]`, `admissions`, `steps`, `replay`).

**Tech Stack**: C++23 (GCC 13.3+, `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror -fstack-protector-strong -ftrivial-auto-var-init=zero -static`, `yyjson` via `StructuredValue`/`JsonCursor`, `std::expected<T, Diagnostic>`) + Python 3.11+ stdlib-only runtime (tested on both Python 3.12.3 and Python 3.11.15; zero `from __future__ import annotations`, zero PEP 695 `type X = ...`, zero third-party deps).

**Spec**:
- `docs/multi-agent-worflow-20261130/stages/stage-03/mandate.md` (§2.1–§2.6)
- `docs/multi-agent-worflow-20261130/global-blueprint.md` (Ch. 5 §5.1–§5.5, §2.1, §2.2, §7.5)
- `docs/review-contract.md` (§1–§5, D4–D9)
- `.agents/skills/modern-code-paradigm/SKILL.md` (v2.0, Laws 1–9)

**Global Constraints**:
- **Write-Forbidden in Stage 3**: `third_party/sglang`, `src/shared/cost_families.json` (frozen until Stage 5), `src/shared/sglang_contract.json` (read-only contract), `docs/windows/`, `data/`.
- **Stage 4/5/6 Compatibility Boundaries**:
  - `prologue replay` CLI & `Timeline::replay` stay functional (migrated to cleanroom `Result<T>`) until Stage 4 deletes the `fixed-graph` chain atomically.
  - `core/performance/{service_model,work_costs,work_features}.{hpp,cpp}` and CLI `work-identities`/`work-costs`/`cost-points` stay functional behind `prologue_performance_legacy` until Stage 5 replaces the physical cost engine. Stage 3 **MUST NEVER** emit forged physical `CostGap` objects with fake `WorkKey`/`PrimitiveSignature`.
  - `prologue_local_graphs` (`tools/local_graphs.cpp`) stays functional (migrated to cleanroom `Result<T>`) until Stage 6 switches `local_graphs.py` to `run_job(expand_action)` and deletes it.
- **Size & Layout Invariants**: `sizeof(Diagnostic) == sizeof(void *)` (8 B), `sizeof(Result<std::int64_t>) <= 16`, `sizeof(CoarseGraph) == sizeof(std::shared_ptr<const GraphBuilder>)` (16 B).
- **Performance & Hardware Gates**: `0` NPU card-seconds; 7/7 CTests `< 2.0 s` (target `< 1.65 s`) and `prologue-cli self-check` `< 5.0 s` on both Python 3.12.3 and Python 3.11.15; static ELF with zero `PT_INTERP`.

**Review Focus** (edge cases & failure modes pinned to concrete Wave tests):
1. **Inline frame overflow vs `max_frame` negotiation**: `hello` rejects `max_frame < 4096` or `> 8 MiB`; an inline `run_job` response exceeding negotiated `max_frame` returns `{ok: false, error: Diagnostic{code: "frame_too_large"}}` without truncating or spilling to disk — pinned in `W3-T3` / `W6-T1` (`stage3_resident_jobs`).
2. **`--storage-bytes 0` strict zero-disk-write & pre-allocation rejection**: read-only `expand_action` / output-less `simulate` writes 0 bytes (verified via read-only directory / `stat` snapshot); requesting any persistent output with `storage_bytes == 0` fails with `allowance_exhausted` *before* creating any temp file — pinned in `W0-T2` / `W6-T1`.
3. **Concurrent `cancel_job` during `waiting` Broker turn & post-cancel lease zeroing**: `ManagementDaemon` polls both management and worker fds simultaneously; `cancel_job` interrupts `await_progress`, immediately revokes all `LeaseId`s + readiness entries, snapshots `terminal_pending_count` *before* clearing readiness containers, and returns `cleanup_confirmed: true` — pinned in `W2-T1`, `W2-T4`, `W6-T1`.
4. **Same-nanosecond microstep leakage & fresh-ID stall bypass**: a ready event produced in microstep `k+1` at timestamp `t` MUST NOT retroactively satisfy a poll evaluated in microstep `k` at timestamp `t`; and a zero-delay loop allocating fresh event IDs at constant `t` MUST hit `max_same_ns_events` and return `status: "stalled"` — pinned in `W2-T2`, `W2-T4`, `W6-T2`.
5. **`DeferredSorted` atomic merge failure & `PrefixIndex` eviction refcount**: `ordered=[4], deferred=[2,8], need=4` MUST fail atomically leaving `ordered=[4]` and `deferred=[2,8]` unsorted/unmerged; cached prefix pages with `cache_refs > 0` MUST refuse eviction — pinned in `W1-T1`, `W1-T2`, `W6-T2` (PBT #1).
6. **Logical release vs physical in-flight hazard preservation**: releasing a KV page or slot clears `initialized` immediately for subsequent reads/allocations, while keeping active in-flight RAW/WAR/WAW hazards intact until the physical GPU work completes — pinned in `W2-T3`, `W6-T2`.
7. **Broker `reset` failure / dirty world recovery**: if a Broker `reset` returns `ok: false` (`control_reset_failed`) or times out (`control_timeout`), the engine does NOT silently continue on stale state, and the host `PredictionSession` kills and respawns a fresh Broker world before the next job — pinned in `W4-T2`, `W5-T1`, `W6-T1`.
8. **Stage 1 & Stage 2 CTest continuity across protocol cutover**: `src/engine/tests/stage1.py` (`stage1_graph_trace`, `stage1_native_runner`) and `src/engine/tests/stage2.py` (`stage2_template_closure`, `stage2_sglang_contract`) currently speak v1 newline JSON to `prologue serve`/`serve-batch`; migrating them in `W4-T4` guarantees all 5 existing suites stay green on v2 immediately — pinned in `W4-T4`.

---

## 1. Architecture & Deep-Module Design (`p-neon-s3` Lens)

### 1.1 Design-It-Twice Comparisons

#### Decision A: Transport & Daemon Seam (`FramedUdsPeer` + `ManagementDaemon` vs Abstract `ControlPeer` Hierarchy)
- **Option 1 (Status Quo Extended)**: Keep virtual `ControlPeer` base class in `serving/controller/control_peer.hpp`, add `UdsControlPeer`, `MockControlPeer`, and a separate `ManagementTransport` hierarchy, plus a worker thread for `cancel_job`.
  - *Flaws*: Violates Law 7 ("Two-Adapter Seams" — only one real transport exists: `AF_UNIX/SOCK_STREAM`), duplicates framing/EINTR/SO_PEERCRED logic across management and worker channels, and introduces multi-threaded locking hazards inside `Timeline`/`LeaseRegistry` just to receive `cancel_job`.
- **Option 2 (Chosen — Concrete Deep `FramedUdsPeer` + Single-Thread `poll()` Multiplexed `Daemon`)**:
  - One concrete RAII class `FramedUdsPeer` (`core/serving/controller/control_peer.{hpp,cpp}`) owns an `AF_UNIX` `SOCK_STREAM` fd (works identically with named UDS sockets AND `socketpair(AF_UNIX, SOCK_STREAM)` in unit tests!). It hides: `0700` parent-dir owner/mode verification, `SO_PEERCRED` peer UID verification, 4-byte BE `uint32_t` framing, `max_frame` enforcement, `EINTR`/short-R/W/`MSG_NOSIGNAL` loops, non-blocking read buffer, and `poll()` waiting against an optional secondary `control_fd` (the management connection fd).
  - Single-threaded event loop: while `JobRunner` runs a `simulate` job and waits on the worker `FramedUdsPeer`, `wait_worker_reply()` passes the management fd into `poll()`. If a management frame arrives (`cancel_job`, `shutdown`, or EOF disconnect), the daemon parses it immediately, acknowledges `cancel_job` (`{job_id, state: "cancelling"}`), flips `cancel_requested_`, and returns `JobInterrupt::cancelled` to `ServingSession` at the next interruptible commit boundary — zero mutexes, zero threads, deterministic cancellation!

#### Decision B: `CoarseGraph` Accessor Cutover vs Retaining 6 Reference Members
- **Option 1 (Defer)**: Keep `const std::vector<T> &` reference members in `CoarseGraph` (`sizeof == 64`, deleted copy/move assignment).
  - *Flaws*: Forces `std::optional<CoarseGraph>` / heap wrappers (`std::unique_ptr<CoarseGraph>`) inside `ServingSession`, `JobRunner`, and `expand_action` caches whenever a graph is reassigned or stored in a value container; bloats every cached graph handle by 4x.
- **Option 2 (Chosen — Wave 0 Accessor Cutover)**:
  - Remove `const` from `std::shared_ptr<const GraphBuilder> topology_;` and replace the 6 `const T&` reference members with inline `const &` accessors (`const && = delete` to prevent dangling refs on temporaries):
    - `environment()`, `resources()`, `scopes()`, `events()`, `work()`, `edges()`.
  - `GraphBuilder` keeps its plain public fields untouched, so only `CoarseGraph` consumers (~18–20 files, half already rewritten in Stage 3) change `.events` -> `.events()`. Compiler catches 100% of sites at compile time. `sizeof(CoarseGraph)` drops from 64 B to 16 B and gains full value semantics (`std::is_copy_assignable_v<CoarseGraph> && std::is_move_assignable_v<CoarseGraph>`).

#### Decision C: Isolating Stage 5's Legacy `core/performance/` (`nlohmann_json`) from Cleanroom `core/serving/**` and `tools/**`
- **Option 1 (Keep monolithic `prologue_core` linking `PUBLIC nlohmann_json`)**:
  - *Flaws*: `nlohmann_json` stays transitively on every `serving/` and `tools/` compile command; `header_audit.cmake` cannot audit `core/serving/**` or `tools/**` cleanly; violates Stage 3's cleanroom boundary guarantee.
- **Option 2 (Chosen — Split `prologue_serving` + Quarantined `prologue_performance_legacy`)**:
  - Create `prologue_performance_legacy` (STATIC, links `PRIVATE nlohmann_json::nlohmann_json`, `PUBLIC prologue_templates`) containing ONLY the Stage 5 holdouts (`core/legacy/{json_io,serving_io}.cpp`, `core/performance/{service_model,work_costs,work_features,legacy_cost_adapter}.cpp`).
  - Expose ONE cleanroom header `core/performance/legacy_cost_adapter.hpp` (depends ONLY on `StructuredValue`, `Result<T>`, `CoarseGraph`, `TemplateLibrary`; zero `nlohmann`, zero `core/legacy/`).
  - Move all of `core/serving/**` into cleanroom `prologue_serving` (`PUBLIC prologue_sglang`, `PRIVATE prologue_performance_legacy`).
  - Enroll **100% of `core/serving/**/*.hpp`, `core/serving/**/*.cpp`, `tools/**/*.hpp`, `tools/**/*.cpp`, and `core/performance/legacy_cost_adapter.hpp`** into `header_audit.cmake`. Stage 5 then deletes `prologue_performance_legacy` + `core/legacy/` in one clean sweep.

#### Decision D: `ponytail` Deletion & Law 7 Two-Adapter Audit Ledger

| Legacy Symbol / Seam | Verdict | Rationale |
|---|---|---|
| `StreamPeer` (C++ & Python) | **DELETE** | Replaced by length-prefixed UDS v2 `FramedUdsPeer` (`§5.1`). |
| `prologue serve-batch` CLI & v1 `prologue serve` newline loop | **DELETE** | Replaced by `prologue daemon --socket <path>` + single-shot `prologue simulate` / `prologue expand-action` sharing one `JobRunner`. |
| `host/workflow/prediction.py` dual `PredictionProcess` + `PredictionSession` | **DELETE & UNIFY** | Collapsed into one deep `ResidentEngineClient` + `PredictionSession` (context manager works for both single-shot CLI and multi-job exploration reuse). |
| `sglang/control/entry.py` stdio/socketless mode | **DELETE** | Only `--broker-socket` / `--control-socket` UDS v2 path survives. |
| `example/coarse_graph/benchmark_{speedup,stage2}.py` | **DELETE FILES** | Explicitly deprecated in mandate §2.2 / blueprint §2.2. |
| `$O(T)$` retained control history (`work["preparation"]`, `admissions`, `steps`, `retain_preparation`, `replay`, `prior_requests`) | **DELETE** | Memory growth & legacy coupling; action name `"preparation"` (`BatchPreparation`) is kept, ONLY the retained history payload is deleted. |
| Virtual `ControlPeer` (`controller/control_peer.hpp`) | **COLLAPSE TO CONCRETE** | Only 1 real transport (`AF_UNIX` works for named UDS & `socketpair`); Law 7 forbids single-adapter virtual shells. |
| Virtual `ServingControl` (`serving/control.hpp`) | **KEEP TYPED VALUES / CONCRETE CONTROLLER** | Only 1 production implementation (`NativeController`); replace virtual `ServingControl` base with typed value structs (`ControlCommand`, `ControlOutcome`, `ServingAction`, `ReadyNotice`) in `control.hpp` and let `ServingSession` hold `NativeController` directly (unit tests drive `NativeController` over real `socketpair(AF_UNIX, SOCK_STREAM)` — zero boundary mocks!). |
| `ExecutionObserver` / `ResourceObserver` / `ControlObserver` | **KEEP & PURIFY** | Blueprint §2.1 explicitly preserves observer separation (`serving/observer.hpp`, `execution/observer.hpp`, `resources/observer.hpp`); purify signatures to typed structs + `StructuredValue` + `Result<void>` (zero `nlohmann`, zero exceptions). |
| `ActionGraphs` (`serving/action_graphs.hpp`) | **KEEP & PURIFY** | Genuine multi-adapter seam (`SglangActionGraphs` + deterministic test/graph provider in `stage3_timeline_and_gaps`); purify to `Result<T>` + `StructuralGap`. |

### 1.2 Cleanroom CMake Target Graph

```
yyjson (PRIVATE) ──► prologue_contracts (diagnostic, json, sha256, expression, serving, publication, context_values)
                          │
                     prologue_graph (CoarseGraph 16B value type)
                          │
                     prologue_templates (StructuralGap emission, no work["preparation"])
                     ┌────┴─────────────────────────────────┐
                     ▼                                      ▼
              prologue_sglang               prologue_performance_legacy [STAGE 5 QUARANTINE]
                     │                      (PRIVATE nlohmann_json::nlohmann_json)
                     │                      (core/legacy/*, core/performance/*, legacy_cost_adapter.cpp)
                     ▼                                      │ (PRIVATE link; cleanroom legacy_cost_adapter.hpp only)
              prologue_serving ◄────────────────────────────┘
              (100% core/serving/** — ZERO nlohmann/core/legacy/throw)
                     │
         ┌───────────┴────────────┐
         ▼                        ▼
     prologue              prologue_local_graphs
     (tools/{main,commands,serving,execution_trace}.cpp — ZERO nlohmann/core/legacy/throw)
```

---

## 2. Complete File Manifest

### Create (15 files)
| Path | Responsibility |
|---|---|
| `src/engine/core/contracts/publication.hpp` | Cleanroom `StorageBudget` + streaming atomic `FilePublication` (`fsync`, SHA-256, byte count, readback verify, `0`-budget zero-write guard) |
| `src/engine/core/contracts/publication.cpp` | Implementation of `StorageBudget`, streaming writer, SHA-256 accumulator, atomic `link`/rename + parent `fsync` |
| `src/engine/core/contracts/context_values.hpp` | Cleanroom `ContextValues` deduplication & matching over `StructuredValue` (replaces `core/legacy/context_values.hpp` in serving/tools) |
| `src/engine/core/performance/legacy_cost_adapter.hpp` | Cleanroom header-only/pimpl seam isolating Stage 5 legacy cost engine & CLI cost commands from `serving/` and `tools/` |
| `src/engine/core/performance/legacy_cost_adapter.cpp` | Private `nlohmann`-using bridge inside `prologue_performance_legacy` |
| `src/engine/core/serving/protocol_v2.hpp` | Closed v2 management & worker protocol ADTs, `EvidenceGap` (`StructuralGap` \| `CostGap`), `PollMarginsReport`, codec declarations |
| `src/engine/core/serving/protocol_v2.cpp` | Strict `JsonCursor` parsers & `StructuredValue` encoders for v2 management/worker frames, `EvidenceGap`, and `PollMarginsReport` |
| `src/engine/core/serving/controller/control_peer.cpp` | Concrete `FramedUdsPeer` (`AF_UNIX`, `0700` check, `SO_PEERCRED`, 4-byte BE uint32, `max_frame`, `EINTR`, `poll()` multiplexing) |
| `src/engine/core/serving/execution/leases.hpp` | Explicit `EventHandle`, `LeaseId`, `LeaseOwnerKind`, `LeaseRegistry` (O(1) refcounting + immediate job-cancel revocation) |
| `src/engine/core/serving/execution/poll_margins.hpp` | Unified signed `PollMarginTracker` (`input`/`completed`/`pd_ready`, zero-overhead disabled mode, `all`/`any` gates) |
| `src/engine/core/serving/execution/poll_margins.cpp` | `PollMarginTracker` implementation (microstep boundary, backfill, `pending_count` vs `terminal_pending_count` snapshot) |
| `src/engine/core/serving/daemon.hpp` | `JobRunner` + `ManagementDaemon` (resident UDS server + single-shot CLI entrypoint) |
| `src/engine/core/serving/daemon.cpp` | Management loop (`hello`, `run_job`, `cancel_job`, `shutdown`), concurrent `poll()` cancel, `/proc/self/exe` SHA-256, `expand_action` + `simulate` |
| `src/engine/tests/stage3_serving.cpp` | C++ unit + seeded PBT harness (`KvPool`, `PrefixIndex`, `SlotPool`, `GraphDependencies`, `Timeline`, `LeaseId`, `PollMargins`, `FramedUdsPeer`) |
| `src/engine/tests/stage3.py` | CTest orchestrator for `stage3_resident_jobs` and `stage3_timeline_and_gaps` |

*(Count: 15 new files — 13 engine/cleanroom + 2 test files.)*

### Modify
- **Wave 0 (CoarseGraph & Contracts)**:
  - `src/engine/core/graph/graph.{hpp,cpp}`, `src/engine/core/graph/{observation,projection,types}.cpp`
  - `src/engine/core/templates/{bindings,entries,identity,instance,interface,library,local,production,selection,validation}.cpp`
  - `src/engine/adapters/sglang/{actions,templates,workers}.cpp`
  - `src/engine/core/performance/{work_costs.cpp,work_features.{hpp,cpp}}`
  - `src/engine/tests/stage2_{sglang,templates}.cpp`
  - `src/engine/core/contracts/{diagnostic.{hpp,cpp},checked_duration.hpp,serving.{hpp,cpp}}`
  - `src/python/prologue/common/diagnostic.py`
- **Wave 1 (Resources)**:
  - `src/engine/core/serving/resources/{changes.hpp,observer.hpp,kv_pool.{hpp,cpp},prefix_index.{hpp,cpp},slot_pool.{hpp,cpp},service.{hpp,cpp}}`
- **Wave 2 (Execution Kernel)**:
  - `src/engine/core/serving/execution/{observer.hpp,timing.{hpp,cpp},dependencies.{hpp,cpp},communication.{hpp,cpp},timeline.{hpp,cpp}}`
- **Wave 3 (Cleanroom Serving Core, v2 Daemon, `tools/`, Build & Audit)**:
  - `src/engine/core/serving/{action.hpp,action_graphs.hpp,control.hpp,observer.hpp,execution_inputs.{hpp,cpp},service_times.{hpp,cpp},session.{hpp,cpp},sglang_session.{hpp,cpp}}`
  - `src/engine/core/serving/controller/{control_peer.hpp,cpu_messages.{hpp,cpp},delivery.{hpp,cpp},native.{hpp,cpp}}`
  - `src/engine/core/templates/selection.{hpp,cpp}` (structured `StructuralGap` projection, remove `"preparation"` handling)
  - `src/engine/adapters/sglang/actions.cpp` (remove `without_fields(action.work, {"preparation"})`, wire `StructuralGap`)
  - `src/engine/tools/{main.cpp,commands.{hpp,cpp},serving.{hpp,cpp},execution_trace.{hpp,cpp},local_graphs.cpp}`
  - `src/engine/CMakeLists.txt`, `src/engine/tests/header_audit.cmake`, `src/engine/tests/stage1_headers.hpp`
- **Wave 4 (Python v2 UDS Peer, Resident Broker, PyTorch Control, History Stripping)**:
  - `src/python/prologue/common/control_peer.py`
  - `src/python/prologue/integrations/frameworks/sglang/control/{broker.py,entry.py,flow.py,native_declarations.py,pd.py,pipeline_signals.py,requests.py,resources.py,scheduler.py,workers.py}`
  - `src/python/prologue/integrations/frameworks/sglang/shared/{selection.py,calls.py,batches.py,configuration.py,expert_layout.py,kv_layout.py,metadata_calls.py}`
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py`
  - `src/python/prologue/integrations/frameworks/sglang/observation/scheduler_samples.py`
  - `src/python/prologue/integrations/runtimes/pytorch/control.py`
- **Wave 5 (Host Unified Client & Consumer Cutover)**:
  - `src/python/prologue/host/workflow/{prediction.py,exploration.py,targets.py,options.py}`
  - `src/python/prologue/host/cli/{commands/predict.py,self_check.py}`
  - `src/python/prologue/verification/{autonomous/autonomous.py,structure/structure.py}`
  - `example/coarse_graph/{run.py,holdout.py,matrix.py}`
- **Wave 6 (Test Harness Cutover & Stage 3 Suites)**:
  - `src/engine/tests/{stage1.py,stage2.py}`

### Delete (2 files + legacy code seams)
- `example/coarse_graph/benchmark_speedup.py`
- `example/coarse_graph/benchmark_stage2.py`
- Legacy seams removed inside modified files: `StreamPeer` (C++/Py), `prologue serve-batch` & v1 `prologue serve`, `PredictionProcess` dual track, `entry.py` socketless/stdio mode, `$O(T)$` `work["preparation"]`/`admissions`/`steps`/`replay` retention.

---

## 3. Exact Wire Schemas & Golden Contracts (§5.1, §5.3, §5.4, §5.5)

### 3.1 UDS Framing & Security Contract (Both Channels)
- **Socket type**: `AF_UNIX`, `SOCK_STREAM`, `SOCK_CLOEXEC`.
- **Parent dir verification**: `lstat(parent_dir)` MUST be a real directory (not symlink), `st_uid == geteuid()`, and `(st_mode & 0777) == 0700` (fails closed with `ErrorCode::io` otherwise). Socket file created with `umask`/chmod `0600`.
- **Peer identity check**: On accept AND connect, `getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred)` MUST satisfy `cred.uid == geteuid()` (fails closed with `ErrorCode::io` and closes fd otherwise).
- **Length prefix**: 4-byte unsigned big-endian `uint32_t` payload length `N`.
  - Valid range: `1 <= N <= negotiated_max_frame` (hard ceiling `kMaxFrameCeiling = 8 * 1024 * 1024` = `8,388,608` B; negotiated minimum `kMinErrorFrame = 4096` B so every `Diagnostic` error frame fits without truncation).
  - `N == 0` or `N > negotiated_max_frame` or mid-frame EOF = **framing sync loss** -> immediately close socket and cancel owning job (no recovery attempt on desynchronized stream).
  - Outbound inline payload exceeding `negotiated_max_frame` -> DO NOT send oversized frame, DO NOT truncate, DO NOT spill to disk; send `{v: 2, id, ok: false, error: Diagnostic{code: "frame_too_large", pointer: "/result", detail: ...}}`.
  - All `read`/`write` syscalls loop over `EINTR` and short reads/writes; `send` uses `MSG_NOSIGNAL` (C++) and catches `BrokenPipeError` (Python).

### 3.2 Management Channel v2 (4 Ops ONLY)
- **Request**: `{"v": 2, "id": <int64 > 0, strictly increasing per conn>, "op": <op>, "body": <object>}`
- **Response**:
  - Success: `{"v": 2, "id": <same id>, "ok": true, "body": <object>}`
  - Failure: `{"v": 2, "id": <same id>, "ok": false, "error": {"code": <ErrorCode>, "pointer": <str>, "detail": <str>}}`
- **Operations**:
  1. `hello`:
     - Req `body`: `{"role": "host", "nonce": <non-empty str>, "max_frame": <int in [4096, 8388608]>}`
     - Resp `body`: `{"role": "engine", "nonce": <echoed nonce>, "engine_sha256": <64-char hex SHA-256 of /proc/self/exe>, "max_frame": <min(req, 8388608)>}`
     - Rule: MUST be the first message on a management connection; any other op before `hello` or duplicate `hello` returns `invalid_value`.
  2. `run_job`:
     - Req `body`: `{"job_id": <non-empty unique str>, "kind": "simulate" | "expand_action", "input": <object>}`
     - `kind == "simulate"` `input`:
       ```json
       {
         "task_path": "<abs path>",
         "structure_path": "<abs path>",
         "broker_socket": "<abs uds path>",
         "basis": {
           "mode": "modeled" | "measured" | "nominal",
           "performance_path": "<optional abs path, required for modeled>",
           "measured_input_path": "<optional abs path, required for measured>"
         },
         "limits": {
           "storage_bytes": 0,
           "max_same_ns_events": 1000000
         },
         "scan_gaps": false,
         "poll_margins": false,
         "outputs": {
           "result_path": null,
           "trace_path": null,
           "execution_inputs_path": null,
           "gaps_path": null
         },
         "timeout_ms": 30000
       }
       ```
       *(Closed object schema: unknown fields rejected with `invalid_schema`. `storage_bytes >= 0`; `max_same_ns_events >= 1`.)*
     - `kind == "expand_action"` `input`:
       `{"structure_path": "<abs path>", "action_path": "<abs path>", "storage_bytes": <int >= 0>, "result_path": <null | abs path>}`
       - Returns `status: "done"` with `result: {"layout_id": <str>, "graph": <CoarseGraph doc>}` (when `result_path` is null) OR `{"layout_id": <str>, "output": {"path": <str>, "sha256": <hex>, "bytes": <int>, "complete": true}}` (when `result_path` is set; checked against `storage_bytes` BEFORE creating any file!).
     - Terminal response `body` for `simulate`:
       `{"job_id": <str>, "status": "done" | "gap" | "cancelled" | "stalled", "result": <object>}`
       - `done`: `{"summary": <prediction doc>, "outputs": <map<name, OutputReceipt>>, "poll_margins": <optional PollMarginsReport>, "world_epoch": <int>, "cleanup_confirmed": true}`
       - `gap`: `{"gaps": [<EvidenceGap>, ...], "scan": {"visited_basis": <int>, "truncated": <bool>, "frontier": <object>}, "diagnostic": <optional Diagnostic for Stage 3 legacy modeled cost miss>, "outputs": <map>, "poll_margins": <optional>, "cleanup_confirmed": true}`
       - `cancelled`: `{"diagnostic": <Diagnostic{code:"cancelled"}>, "cleanup_confirmed": true, "partial_outputs": <map<name, OutputReceipt>>, "poll_margins": <optional>}`
       - `stalled`: `{"diagnostic": <Diagnostic{code:"stalled"}>, "t_ns": <int64>, "consumed_budget": <int64>, "frontier": <object>, "cleanup_confirmed": true, "partial_outputs": <map>, "poll_margins": <optional>}`
       - `OutputReceipt`: `{"path": <str>, "sha256": <64-hex>, "bytes": <uint64>, "complete": <bool>}`
  3. `cancel_job`:
     - Req `body`: `{"job_id": <str>}`
     - Resp `body`: `{"job_id": <str>, "state": "cancelling" | "already_finished"}` (idempotent; `run_job` keeps its single terminal response).
  4. `shutdown`:
     - Req `body`: `{}`
     - Resp `body`: `{"state": "closed"}` (rejects new jobs, drains/cancels active job, tears down connected broker within timeout, flushes receipts, exits 0).

### 3.3 Worker Channel v2 (Engine <-> Broker)
- **Envelope**: `{"v": 2, "job_id": <str>, "world_epoch": <int64 >= 0>, "turn": <int64 >= 1, strictly increasing>, "kind": "turn" | "reply", "body": <object>}`
- **Engine -> Broker (`kind == "turn"`)**: `body = {"command": <Command>, "replies": [<CallReply>, ...]}`
  - `Command.op`:
    - `"hello"`: `{"op": "hello", "abi_id": <str>, "sglang_contract_digest": <64-hex>, "rank_roles": <map<str,str>>, "plan_nonce": <str>}`
    - `"advance"`: `{"op": "advance", "time_ns": <int64>}`
    - `"await_progress"`: `{"op": "await_progress", "time_ns": <int64>, "wait_ms": <int>}`
    - `"reset"`: `{"op": "reset", "next_epoch": <int64>}`
    - `"teardown"`: `{"op": "teardown", "reason": <str>}`
- **Broker -> Engine (`kind == "reply"`)**: `body = {"progress": "ready" | "waiting" | "quiescent", "calls": [<WorkerCall>, ...], "ack": <optional Ack>}`
  - **Strict invariants**:
    - `calls.empty() == false` <=> `progress == "ready"` (non-empty calls with `waiting`/`quiescent`, or empty calls with `ready`, is a protocol violation -> `invalid_value`).
    - `progress == "waiting"` MUST NOT advance virtual clock; engine issues `await_progress` while multiplexing management fd.
    - `progress == "quiescent"` permits virtual clock advance; if no pending future events and not done -> `stalled`.
    - `reset` requires `progress == "quiescent"`, `calls == []`, and `ack = {"op": "reset", "ok": true, "next_epoch": <int64>}` (or `ok: false, error: Diagnostic{code: "control_reset_failed" | "control_timeout"}`).
    - `teardown` requires `ack = {"op": "teardown", "ok": true}` (or `ok: false, error: Diagnostic{code: "control_teardown_failed" | "control_timeout"}`).
- **Call & Reply items**:
  - `WorkerCall`: `{"call_id": [<world_epoch:int64>, <rank:int64>, <seq:int64>], "rank": <int64>, "seq": <int64>, "op": <opcode in sglang_contract.json>, "args": <closed schema object>}`
  - `CallReply`: `{"call_id": [e, r, s], "ok": true, "result": {"type": <str>, "value": <any>}}` OR `{"call_id": [e, r, s], "ok": false, "error": <Diagnostic>}` (unit MUST be `{"type": "unit", "value": null}`; mixed `result`+`error` rejected).
  - Closed `args` schemas:
    - `resource`: `{"call": <str>, "operation": <str>, "args": <object>}`
    - `transport.post`: `{"channel": <str>, "sequence": <int64>, "group": <str>, "peer": <int64>, "tag": <int64>, "direction": "send" | "recv", "operand": <object>}`
    - `transport.wait`: `{"ticket": <int64>}`
    - `collective`: `{"operation": <str>, "group": <str>, "sequence": <int64>, "operand": <object>, "splits": <optional list<int64>>}` (checked against `sglang_contract.json` `PayloadRule`: `uniform` / `split` / `expert` / `p2p`).

### 3.4 Tagged `EvidenceGap` & `PollMarginsReport` Schemas
- **`EvidenceGap`**:
  - Common envelope: `{"kind": "structural" | "cost", "action_id": <int64>, "reason": <str>, ...}`
  - **`StructuralGap`** (`kind == "structural"`):
    ```json
    {
      "kind": "structural",
      "action_id": 42,
      "reason": "no_matching_template",
      "abi_id": "sglang.v2",
      "action_kind": "forward_extend",
      "branch_tag_hint": "extend_chunked",
      "role": "worker",
      "topology": {"tp": 2, "dp": 1, "pp": 1, "ep": 1},
      "member_lengths_vector": [4, 4],
      "page_table_geometry": {"page_size": 16, "distinct_pages": 3, "contiguous_runs": [2, 1]},
      "mask_kind": "causal",
      "state_summary": {"kv_pages_used": 3, "prefix_hits": 1}
    }
    ```
    - **Forbidden fields on `StructuralGap`**: `work_key`, `primitive_signature`.
    - **Null vs Empty Set**: `branch_tag_hint` is `null` ONLY if genuinely indeterminable; `mask_kind` is `null` ONLY if no mask applies; `page_table_geometry` and `state_summary` use `{}` when N/A and fail qualification if applicable-but-missing.
    - **Vector Preservation**: `[4, 4]` and `[1, 7]` remain distinct cases (never sum-collapsed).
  - **Stage 3 Cost Miss Rule (§7.5)**:
    - `modeled` mode: terminates job with `status: "gap"`, `gaps: []`, `diagnostic: Diagnostic{code: "cost_gap", pointer: "/work/...", detail: <legacy work identity summary>}` — **NEVER** emits a `kind: "cost"` object with fake `work_key` / `primitive_signature`.
    - `nominal` mode: prices every work interval at `repeated_duration(work.repeat_count, 1)` (`1 ns` * repeat_count), continues across unpriced works, stops only at `StructuralGap`.
- **`PollMarginsReport`** (omitted when `poll_margins == false`):
  ```json
  {
    "by_gate": [
      {
        "gate": "input" | "completed" | "pd_ready",
        "ready_min_nonnegative": null | {
          "poll_action_id": 10, "readiness_id": "req:1:input", "gate": "input",
          "poll_ns": 1000, "ready_ns": 950, "margin_ns": 50, "pending_count": 0
        },
        "miss_max_negative": null | {
          "poll_action_id": 11, "readiness_id": "req:2:input", "gate": "input",
          "poll_ns": 1000, "ready_ns": 1040, "margin_ns": -40, "pending_count": 2
        },
        "poll_count": 12,
        "exact_ties": 1,
        "terminal_pending_count": 0
      }
    ]
  }
  ```

---

## 4. Wave-by-Wave Implementation Plan

Each wave ends with a compiling, green tree (verified before starting the next wave).

---

### Wave 0: `CoarseGraph` Accessor Cutover & Cleanroom Contracts Foundation

**Goal**: Give `CoarseGraph` 16-byte value semantics, add Stage 3 `ErrorCode`s + `checked_sub` + cleanroom `Publication`/`StorageBudget`/`ContextValues`/serving readers, keeping all 5 existing CTests green.

#### Task W0-T1: `CoarseGraph` Accessor Cutover (`sizeof == 16`, Copy/Move Assignable)
- **Files**:
  - Modify: `src/engine/core/graph/graph.{hpp,cpp}`, `src/engine/core/graph/{observation,projection,types}.cpp`, `src/engine/core/templates/{bindings,entries,identity,instance,interface,library,local,production,selection,validation}.cpp`, `src/engine/adapters/sglang/{actions,templates,workers}.cpp`, `src/engine/core/performance/{work_costs.cpp,work_features.{hpp,cpp}}`, `src/engine/core/serving/{controller/{cpu_messages,native},execution/{communication,dependencies,timeline,timing},execution_inputs,service_times,session,sglang_session}.cpp`, `src/engine/tools/{commands,local_graphs}.cpp`, `src/engine/tests/stage2_{sglang,templates}.cpp`.
- **Interfaces**:
  - **Produces** (`core/graph/graph.hpp`):
    ```cpp
    class CoarseGraph {
        friend struct GraphBuilder;
        explicit CoarseGraph(GraphBuilder && builder);
        std::shared_ptr<const GraphBuilder> topology_;
    public:
        // ... existing methods unchanged ...
        [[nodiscard]] const std::shared_ptr<const StructuredValue> & environment() const & noexcept { return topology_->environment; }
        const std::shared_ptr<const StructuredValue> & environment() const && = delete;
        [[nodiscard]] const std::vector<Resource> & resources() const & noexcept { return topology_->resources; }
        const std::vector<Resource> & resources() const && = delete;
        [[nodiscard]] const std::vector<GraphScope> & scopes() const & noexcept { return topology_->scopes; }
        const std::vector<GraphScope> & scopes() const && = delete;
        [[nodiscard]] const std::vector<GraphEvent> & events() const & noexcept { return topology_->events; }
        const std::vector<GraphEvent> & events() const && = delete;
        [[nodiscard]] const std::vector<GraphWork> & work() const & noexcept { return topology_->work; }
        const std::vector<GraphWork> & work() const && = delete;
        [[nodiscard]] const std::vector<GraphEdge> & edges() const & noexcept { return topology_->edges; }
        const std::vector<GraphEdge> & edges() const && = delete;
    };
    static_assert(sizeof(CoarseGraph) == sizeof(std::shared_ptr<const GraphBuilder>));
    static_assert(std::is_copy_assignable_v<CoarseGraph>);
    static_assert(std::is_move_assignable_v<CoarseGraph>);
    ```
- **Steps**:
  1. Remove the 6 reference members from `CoarseGraph` and drop `const` from `topology_`; add the 6 inline accessors + 3 `static_assert`s.
  2. Update `CoarseGraph(GraphBuilder &&)` constructor in `graph.cpp` to initialize only `topology_`.
  3. Update all `CoarseGraph` field accesses (`g.events` -> `g.events()`, etc.) across the listed files; leave `GraphBuilder` plain fields untouched.
  4. Build & run `ctest --output-on-failure` (all 5 existing CTests PASS).

#### Task W0-T2: Cleanroom Contracts Additions (`ErrorCode`, `checked_sub`, `Publication`, `ContextValues`, `read_requests`/`read_parameters`)
- **Files**:
  - Create: `src/engine/core/contracts/publication.{hpp,cpp}`, `src/engine/core/contracts/context_values.hpp`
  - Modify: `src/engine/core/contracts/{diagnostic.{hpp,cpp},checked_duration.hpp,serving.{hpp,cpp}}`, `src/python/prologue/common/diagnostic.py`, `src/engine/CMakeLists.txt` (add `publication.cpp` to `prologue_contracts`), `src/engine/tests/stage1_contracts.cpp`
- **Interfaces**:
  - **Produces**:
    - `ErrorCode` additions (exact 1:1 parity in C++ `diagnostic.hpp` and Python `common/diagnostic.py`):
      `invalid_schema`, `template_gap`, `cost_gap`, `outside_sample_ranges`, `incomplete_evidence`, `cancelled`, `stalled`, `frame_too_large`, `allowance_exhausted`, `control_reset_failed`, `control_teardown_failed`, `control_timeout`.
    - `Diagnostic` JSON helpers in `diagnostic.{hpp,cpp}`:
      `StructuredValue diagnostic_value(const Diagnostic & diag);`
      `Result<Diagnostic> parse_diagnostic(const JsonCursor & cursor);`
    - `checked_duration.hpp`:
      `[[nodiscard]] inline Result<std::int64_t> checked_sub(std::int64_t left, std::int64_t right, std::string_view pointer);` (uses `__builtin_sub_overflow`, returns `ErrorCode::overflow`).
    - `serving.{hpp,cpp}`:
      `[[nodiscard]] Result<std::vector<Request>> read_requests(const JsonCursor & cursor);`
      `[[nodiscard]] Result<Parameters> read_parameters(const JsonCursor & cursor);`
      `[[nodiscard]] Result<StructuredValue> read_json_file(const std::filesystem::path & path, std::size_t max_bytes = 64 * 1024 * 1024);`
    - `publication.{hpp,cpp}`:
      ```cpp
      struct OutputReceipt {
          std::string path;
          std::string sha256;
          std::uint64_t bytes = 0;
          bool complete = false;
      };
      class StorageBudget {
      public:
          explicit StorageBudget(std::uint64_t limit_bytes) noexcept;
          [[nodiscard]] std::uint64_t limit() const noexcept;
          [[nodiscard]] std::uint64_t used() const noexcept;
          [[nodiscard]] std::uint64_t remaining() const noexcept;
          [[nodiscard]] Result<void> reserve(std::uint64_t bytes, std::string_view pointer);
      };
      class AtomicFileWriter {
      public:
          [[nodiscard]] static Result<AtomicFileWriter> open(
              const std::filesystem::path & target, StorageBudget & budget, bool allow_partial = false);
          [[nodiscard]] Result<void> write_bytes(std::string_view chunk);
          [[nodiscard]] Result<void> write_json_line(const StructuredValue & value);
          [[nodiscard]] Result<OutputReceipt> commit(bool complete = true); // fsync, readback verify, atomic link/rename, parent fsync
          void abort() noexcept; // unlinks temp file
      };
      ```
      *Invariant*: `AtomicFileWriter::open` checks `budget.remaining() == 0` BEFORE calling `open()`/`mkstemp()` so `--storage-bytes 0` creates ZERO filesystem entries and immediately returns `ErrorCode::allowance_exhausted`!
    - `context_values.hpp`: cleanroom `ContextValues` class over `StructuredValue` (`add`, `resolve`, `matches`, `entries` — zero `nlohmann`, zero exceptions).
- **TDD Verification**:
  - Add unit tests in `stage1_contracts.cpp` verifying `checked_sub` (`INT64_MIN - 1`, `INT64_MAX - (-1)` -> `overflow`), `StorageBudget(0)` zero-disk-write on read-only dir -> `allowance_exhausted`, `AtomicFileWriter` streaming SHA-256 + readback + `complete: false` partial receipt, and `diagnostic_value` <-> `parse_diagnostic` round-trip.
  - Run `cmake --build build && ctest --test-dir build --output-on-failure` -> 5/5 PASS + `stage1_header_check` PASS.

---

### Wave 1: Cleanroom Transactional Resource State Machines (`§5.3`)

**Goal**: Rewrite `core/serving/resources/{changes.hpp,observer.hpp,kv_pool.{hpp,cpp},prefix_index.{hpp,cpp},slot_pool.{hpp,cpp}}` to 100% cleanroom `Result<T>` (zero `throw`, zero `nlohmann`), implementing the `O(pages)` bitmap `KvPool` with atomic `Prepend` vs `DeferredSorted` semantics, refcount-gated `PrefixIndex`, and generational `SlotPool`. Stand up `stage3_serving_test` early so PBT #1 verifies the resource kernel immediately while legacy `service.cpp` bridges transiently until Wave 3 cuts `service.cpp` + `native.cpp` over to v2.

#### Task W1-T1: `KvPool` Bitmap & Transactional `Prepend` / `DeferredSorted` Engine
- **Files**:
  - Modify: `src/engine/core/serving/resources/{changes.hpp,observer.hpp,kv_pool.{hpp,cpp}}`
- **Interfaces**:
  - **Produces**:
    ```cpp
    enum class PageState : std::uint8_t { FreeOrdered, FreeDeferred, Owned, Cached };
    enum class FreeOrder : std::uint8_t { Prepend, DeferredSorted };
    struct PageDescriptor {
        PageState state = PageState::FreeOrdered;
        std::uint64_t generation = 0;
        std::uint32_t cache_refs = 0;
        std::optional<std::string> owner;
        std::optional<std::uint64_t> prefix_node;
    };
    struct PageOrdering {
        std::vector<std::int64_t> ready_pages;
        std::vector<std::int64_t> released_pages;
    };
    class KvPool {
    public:
        [[nodiscard]] static Result<KvPool> make(std::int64_t total_pages, FreeOrder order);
        [[nodiscard]] Result<std::vector<std::int64_t>> allocate(
            std::int64_t count, std::string_view owner, PageOrdering * ordering = nullptr);
        [[nodiscard]] Result<void> return_pages(
            std::span<const std::int64_t> pages, std::optional<std::string_view> expected_owner = std::nullopt);
        [[nodiscard]] Result<void> mark_cached(
            std::span<const std::int64_t> pages, std::uint64_t prefix_node, std::optional<std::string_view> expected_owner = std::nullopt);
        [[nodiscard]] Result<void> retain_cached(std::span<const std::int64_t> pages);
        [[nodiscard]] Result<void> release_cached(std::span<const std::int64_t> pages);
        [[nodiscard]] Result<void> evict_cached(std::span<const std::int64_t> pages, std::uint64_t expected_prefix_node);
        [[nodiscard]] Result<std::optional<PageOrdering>> flush();
        [[nodiscard]] std::int64_t available_pages() const noexcept;
        [[nodiscard]] std::int64_t ordered_pages() const noexcept;
        [[nodiscard]] std::int64_t deferred_pages() const noexcept;
        [[nodiscard]] const PageDescriptor & descriptor(std::int64_t page) const;
    };
    ```
  - **Exact State-Transition Invariants**:
    1. `Prepend`: `return_pages` validates every page is in-bounds, unique in the input span, currently `Owned` (matching `expected_owner` if provided) or transitioning from zero-ref evicted `Cached`, then prepends to `free_ordered_` front (preserving return order) and updates descriptors to `FreeOrdered`, `owner = nullopt`, `++generation`.
    2. `DeferredSorted`: `return_pages` appends validated pages to `free_deferred_` back and marks them `FreeDeferred`.
    3. `allocate(need)`:
       - Pre-checks `need >= 0`, `!owner.empty()`, and `need <= free_ordered_.size() + free_deferred_.size()`.
       - **Atomicity**: If `need > free_ordered_.size() + free_deferred_.size()`, returns `ErrorCode::conflict` **WITHOUT** sorting, merging `free_deferred_`, or mutating any descriptor!
       - If `need > free_ordered_.size()` AND `need <= total_free` (under `DeferredSorted`), records `PageOrdering{ready_pages, released_pages}`, merges and sorts `free_deferred_` into `free_ordered_`, updates all merged descriptors from `FreeDeferred` -> `FreeOrdered`, then pops `need` pages from front and transitions them to `Owned` with `owner`, `++generation`.
       - Golden check: `ordered=[4], deferred=[2,8], need=2` -> merged `[2,4,8]` -> allocates `[2,4]`, remaining `ordered=[8], deferred=[]`; `need=4` -> fails atomically leaving `ordered=[4], deferred=[2,8]`.
    4. `evict_cached` validates every page is `Cached`, `prefix_node == expected_prefix_node`, AND `cache_refs == 0` before evicting any page; returns them according to `FreeOrder`.

#### Task W1-T2: Cleanroom `PrefixIndex`, Generational `SlotPool`, Batch Pre-Validation & Early PBT #1
- **Files**:
  - Create: `src/engine/tests/stage3_serving.cpp` (initial Wave 1 tests: `KvPool` golden vectors + PBT #1 oracle)
  - Modify: `src/engine/core/serving/resources/{prefix_index.{hpp,cpp},slot_pool.{hpp,cpp},service.{hpp,cpp}}`, `src/engine/CMakeLists.txt` (add `stage3_serving_test` binary)
- **Interfaces**:
  - **Produces**:
    - `SlotPool`:
      ```cpp
      enum class SlotState : std::uint8_t { Free, Reserved, Bound };
      struct SlotHandle { std::int64_t slot = 0; std::uint64_t generation = 0; };
      class SlotPool {
      public:
          [[nodiscard]] static Result<SlotPool> make(std::int64_t capacity);
          [[nodiscard]] Result<SlotHandle> reserve(std::string_view owner);
          [[nodiscard]] Result<void> bind(SlotHandle handle, std::string_view owner);
          [[nodiscard]] Result<void> release(SlotHandle handle, std::string_view owner);
          [[nodiscard]] std::int64_t free_count() const noexcept;
          [[nodiscard]] SlotState state(std::int64_t slot) const noexcept;
          [[nodiscard]] std::uint64_t generation(std::int64_t slot) const noexcept;
      };
      ```
      *Invariant*: `bind` requires `Reserved` + matching `generation` + matching `owner`; `release` requires `Reserved | Bound` + matching `generation` + matching `owner`, increments `generation`, returns slot to `Free`. Stale generation, double release, or cross-owner mutation returns `ErrorCode::conflict`.
    - `PrefixIndex`: cleanroom `Result<T>` radix/prefix tree synchronized with `KvPool` (`insert`, `match`, `split`, `pin`/`unpin` updating `KvPool::retain_cached`/`release_cached`, `evict_lru` checking `cache_refs == 0` across every candidate node before mutating).
    - `ResourceService`:
      - Core methods operate on typed structs (`ResourceRequest` / `ResourceReply`) returning `Result<ResourceReply>`, with **batch pre-validation**: every multi-request / multi-page operation (`admit_batch`, `extend_batch`, `bind_prefix`, `release_batch`) pre-validates ALL preconditions (duplicate request IDs, slot availability, total KV page sufficiency including deferred-merge check, checked token arithmetic via `checked_add`, valid prefix bindings) **before** executing a single mutation on `SlotPool`, `KvPool`, or `PrefixIndex`.
      - Emits cleanroom `ResourceChange` events to `ResourceObserver *` (typed structs, zero `nlohmann`).
      - *(Wave 1 -> Wave 3 seam)*: `service.cpp` keeps a minimal legacy JSON shim solely for existing v1 `native.cpp` until Wave 3 deletes it atomically when `native.cpp` cuts over to v2.
- **Wave 1 Exit Gate**: `cmake --build build && ./build/stage3_serving_test && ctest --test-dir build --output-on-failure` -> 5/5 CTests + PBT #1 PASS.

---

### Wave 2: Explicit `LeaseId`, Same-ns Fixed-Point `Timeline`, Hazards, Comm & `PollMarginTracker` (`§5.3`, `§5.4`)

**Goal**: Rewrite `core/serving/execution/**` to 100% cleanroom `Result<T>`, introducing explicit `LeaseId` lifetimes, immediate cancellation revocation, deterministic same-ns fixed-point draining with shared `max_same_ns_events` budget, physical-vs-logical `GraphDependencies`, `sglang_contract`-validated `CommunicationLinks`, and zero-overhead opt-in `PollMarginTracker`.

#### Task W2-T1: `EventHandle` & `LeaseRegistry` (`core/serving/execution/leases.hpp`)
- **Files**:
  - Create: `src/engine/core/serving/execution/leases.hpp`
- **Interfaces**:
  - **Produces**:
    ```cpp
    struct EventHandle {
        std::uint64_t index = 0;
        std::uint32_t generation = 0;
        auto operator<=>(const EventHandle &) const = default;
    };
    enum class LeaseOwnerKind : std::uint8_t {
        PendingReturn, UnconsumedObservation, ObservationProducer,
        UnpairedCommunication, StreamFrontier, InFlightState,
        DeferredNotice, CpuMessage, PollDiagnostic
    };
    struct LeaseId {
        std::uint64_t event_index = 0;
        std::uint32_t generation = 0;
        LeaseOwnerKind owner_kind = LeaseOwnerKind::StreamFrontier;
        std::uint64_t owner_key = 0;
        auto operator<=>(const LeaseId &) const = default;
    };
    class LeaseRegistry {
    public:
        [[nodiscard]] Result<LeaseId> acquire(EventHandle handle, LeaseOwnerKind kind, std::uint64_t owner_key);
        [[nodiscard]] Result<void> release(const LeaseId & lease);
        [[nodiscard]] std::size_t lease_count(EventHandle handle) const noexcept;
        [[nodiscard]] std::size_t total_active_leases() const noexcept;
        // Immediate job cancellation: revokes every active lease, returns revoked event indices for reclamation.
        std::vector<EventHandle> revoke_all() noexcept;
    };
    ```
  - **Invariants**:
    - Every handle lookup checks `slot.generation == handle.generation`; mismatch returns `ErrorCode::invalid_reference`.
    - Duplicate identical `LeaseId` acquisition fails with `ErrorCode::conflict`; releasing unknown/already-released `LeaseId` fails with `ErrorCode::invalid_reference`.
    - Stream frontiers hold explicit `LeaseOwnerKind::StreamFrontier` leases (no bare `tails_` keeping events alive).
    - `PendingReturn` acquires TWO leases (both `returned_event` and `caller_returned_event`); observation acquires both `UnconsumedObservation` and `ObservationProducer`; unpaired comm acquires `UnpairedCommunication` for every endpoint until full group pairing completes.
    - Event reclamation predicate: `event.completed && event.pending_outgoing == 0 && leases_.lease_count(handle) == 0`.

#### Task W2-T2: Same-ns Multi-Event Fixed-Point `Timeline` & `Timing` (`core/serving/execution/timeline.*`, `timing.*`)
- **Files**:
  - Modify: `src/engine/core/serving/execution/{observer.hpp,timing.{hpp,cpp},timeline.{hpp,cpp}}`
- **Interfaces**:
  - **Produces**:
    ```cpp
    struct QueueKey {
        std::int64_t t_ns = 0;
        std::uint8_t stage = 0;      // 0: internal completion, 1: arrival/deadline, 2: zero-delay successor
        std::uint8_t kind = 0;
        std::int64_t epoch = 0;
        std::uint32_t actor = 0;
        std::int64_t action_id = 0;
        std::uint32_t lane_order = 0;
        std::uint64_t event_slot = 0;
        auto operator<=>(const QueueKey &) const = default;
    };
    struct StallReport {
        std::int64_t t_ns = 0;
        std::int64_t consumed_budget = 0;
        StructuredValue frontier;
    };
    enum class DrainStatus : std::uint8_t { Advanced, Quiescent, Stalled };
    struct DrainOutcome {
        DrainStatus status = DrainStatus::Quiescent;
        std::int64_t current_ns = 0;
        std::uint64_t microstep = 0;
        std::optional<StallReport> stall;
    };
    class Timeline {
    public:
        explicit Timeline(std::int64_t max_same_ns_events = 1'000'000);
        // Preserved cleanly for Stage 4 compatibility (zero nlohmann, zero throw):
        [[nodiscard]] static Result<std::vector<std::int64_t>> replay(
            const CoarseGraph & graph, const GraphTiming & timing, ExecutionObserver * observer = nullptr);

        [[nodiscard]] Result<EventHandle> register_event(...); // charges same_ns budget!
        [[nodiscard]] Result<void> register_edge(EventHandle from, EventHandle to, std::int64_t delay_ns);
        [[nodiscard]] Result<DrainOutcome> drain_fixed_point_at_earliest();
        [[nodiscard]] Result<DrainOutcome> drain_same_ns_microstep(); // called after external replies enqueue same-t work
        [[nodiscard]] Result<std::int64_t> current_time_ns() const noexcept;
        [[nodiscard]] std::uint64_t current_microstep() const noexcept;
        [[nodiscard]] LeaseRegistry & leases() noexcept;
        void cancel_and_reclaim() noexcept; // revokes all leases, clears queues, verifies 0 live leases
        [[nodiscard]] bool cleanup_confirmed() const noexcept;
    };
    ```
  - **Fixed-Point & Stall Semantics**:
    - Priority queue ordered strictly by `QueueKey`.
    - When `t_ns` strictly increases (`next_t > current_ns`), `current_ns = next_t`, `microstep_ = 0`, and `same_ns_consumed_ = 0`.
    - Inside a single microstep at `t_ns`: pop all ready events at `t_ns`, complete them, propagate zero-delay edges (`delay_ns == 0` -> enqueue at same `t_ns`, incrementing `same_ns_consumed_`), and repeat until no more zero-delay internal work exists at `t_ns` (**fixed point**). Only THEN publish external replies/completions for that microstep!
    - If external replies generate new actions at the same `t_ns`, increment `microstep_` and charge `same_ns_consumed_` on every event registration, notification commit, and microstep increment, draining to fixed point again before publishing.
    - **Stall detection**: If `same_ns_consumed_ > max_same_ns_events_` OR a microstep completes with identical ready frontier and zero progress, return `DrainOutcome{DrainStatus::Stalled, current_ns, microstep_, StallReport{...}}`. Because every new event registration charges `same_ns_consumed_`, fresh-ID-allocating loops CANNOT evade stall detection.
    - **Overflow safety**: Every timestamp/delay addition uses `checked_add`, every delta uses `checked_sub`, every repeat duration uses `repeated_duration`.

#### Task W2-T3: Physical-vs-Logical `GraphDependencies` & Contract-Checked `CommunicationLinks`
- **Files**:
  - Modify: `src/engine/core/serving/execution/{dependencies.{hpp,cpp},communication.{hpp,cpp}}`
- **Interfaces**:
  - **`GraphDependencies`** (cleanroom `Result<T>`):
    - Resource address key: `struct MemoryRegionKey { std::string domain; std::string pool; std::int64_t page_or_slot; std::string field; };` + half-open interval `[offset, offset + length)` checked via `checked_add`.
    - Tracks `initialized` interval set separately from `in_flight_writes` and `in_flight_reads` (each carrying an `EventHandle` + `LeaseId(InFlightState)`).
    - `record_read` emits RAW edges from latest overlapping `in_flight_writes` (and checks initialization contract if required).
    - `record_write` emits WAR edges from all overlapping `in_flight_reads` AND WAW edges from all overlapping `in_flight_writes`, then updates `initialized`.
    - `logical_release(key)`: immediately clears `initialized` intervals for `key`, **WITHOUT** deleting or revoking any `in_flight_reads` / `in_flight_writes` or their leases! Physical hazard leases release ONLY when the owning GPU event completes (or on job cancellation).
  - **`CommunicationLinks`** (cleanroom `Result<T>`):
    - Keyed by `CommKey{world_epoch, channel, sequence, operation, group}`.
    - Consumes `const SglangContract &` (`adapters/sglang/contract.hpp`) to validate every collective/P2P call against `PayloadRule`:
      - `uniform`: all group ranks match identical tensor shape/dtype/bytes.
      - `split` (`all_to_all_v`): sum of `send_splits[i]` from rank `i` to rank `j` equals `recv_splits[j]` on rank `j` (exact closure matrix check).
      - `expert`: matches contract expert-routing payload invariants.
      - `p2p`: `send` peer <-> `recv` peer tag/bytes/dtype exact match.
    - Every unpaired endpoint acquires `LeaseId(UnpairedCommunication)` on its timeline event; leases release once all participants pair and link edges are installed (or on job cancel).

#### Task W2-T4: Unified Signed `PollMarginTracker` (`§5.4`)
- **Files**:
  - Create: `src/engine/core/serving/execution/poll_margins.{hpp,cpp}`
- **Interfaces**:
  - **Produces**:
    ```cpp
    enum class PollGate : std::uint8_t { Input, Completed, PdReady };
    enum class GateCombinator : std::uint8_t { Single, All, Any };
    struct ReadinessCandidate {
        std::string readiness_id;
        PollGate gate = PollGate::Input;
        std::optional<std::int64_t> ready_ns;          // exact if known
        std::optional<std::int64_t> ready_lower_bound; // comparable lower-bound if known
        std::uint64_t committed_microstep = 0;         // microstep when ready_ns became committed
        bool known_ready = false;
    };
    class PollMarginTracker {
    public:
        // Zero-cost policy: caller passes `PollMarginTracker *` (nullptr when poll_margins == false).
        // When nullptr: zero heap allocations, zero clock queries, zero queue scans.
        [[nodiscard]] Result<void> register_candidate(ReadinessCandidate candidate);
        [[nodiscard]] Result<void> commit_candidate_ready(
            std::string_view readiness_id, std::int64_t ready_ns, std::uint64_t microstep);
        [[nodiscard]] Result<void> observe_poll(
            PollGate gate, GateCombinator combinator, std::int64_t poll_action_id,
            std::int64_t poll_ns, std::uint64_t current_microstep,
            std::span<const std::string_view> member_readiness_ids);
        // MUST be called BEFORE LeaseRegistry::revoke_all() / container teardown!
        void snapshot_terminal_pending() noexcept;
        void clear() noexcept;
        [[nodiscard]] StructuredValue to_structured_value() const;
    };
    ```
  - **Exact Semantics Enforced**:
    1. `margin_ns = checked_sub(poll_ns, ready_ns, "/poll_margins/margin_ns")` (returns `ErrorCode::overflow` on signed int64 overflow; never truncates).
    2. **Microstep Isolation**: A candidate with `ready_ns <= poll_ns` counts as *ready* at `(poll_ns, current_microstep)` **ONLY IF** `known_ready && committed_microstep <= current_microstep`. Events committed in a *later* microstep at the exact same `poll_ns` are excluded from the ready candidate set of this poll!
    3. **Composite Gates**: `All` takes `max(member.ready_ns)` (ready iff all members ready); `Any` takes `min(member.ready_ns)` (ready iff any member ready).
    4. **Single-Record & Miss Candidate Selection**:
       - Known ready -> recorded once against `ready_min_nonnegative` (and increments `exact_ties` if `margin_ns == 0`).
       - Miss -> selects **ONE** closest candidate for this poll round: earliest registered `ready_lower_bound` (tie-break lexicographically by stable `readiness_id`), else protocol-defined next candidate, else `no_candidate` (never fabricates a future timestamp).
       - If selected miss candidate's `ready_ns` is not yet known, store ONLY the closest-to-ready unresolved poll per candidate (latest `poll_ns`, tie-break by larger `poll_action_id`), recording `pending_count` = number of unresolved candidates at *that* poll moment. Backfill `miss_max_negative` ONLY when `commit_candidate_ready` fires from real candidate lifecycle progression.
    5. **`pending_count` vs `terminal_pending_count`**: `pending_count` lives inside each extrema sample (snapshot at poll time). `terminal_pending_count` per gate counts distinct retained unresolved diagnostic candidates still lacking exact `ready_ns` when `snapshot_terminal_pending()` runs immediately *before* lease cleanup on job exit/cancel.
- **Wave 2 Exit Gate**: Add PBTs #3 (fixed-point determinism + stall), #4 (`LeaseId` lifecycle + physical-vs-logical hazards + cancel), and #5 (`PollMarginTracker` oracle) to `stage3_serving.cpp`. Run `cmake --build build && ./build/stage3_serving_test && ctest --test-dir build --output-on-failure` -> 5/5 CTests + PBTs #1, #3, #4, #5 PASS.

---

### Wave 3: Cleanroom `serving/` Core, v2 Daemon, Tagged `EvidenceGap`, `tools/` & Cleanroom CMake/Audit

*(Atomic Protocol Cutover Note: Wave 3 and Wave 4 form the atomic v1->v2 wire cutover pair — zero v1/v2 dual-stack compatibility bloat per `ponytail` & Law 4. Wave 3 exits with cleanroom build + `stage1_header_check` + `stage3_serving_test` (PBTs #1–#5 including C++ `socketpair` UDS framing PBT #2) green; Wave 4 immediately restores all 5/5 Stage 1 & Stage 2 CTests on v2.)*

**Goal**: Purify all remaining `core/serving/**` and `tools/**` files to 100% cleanroom C++23 (`Result<T>`, `StructuredValue`, zero `nlohmann`, zero `core/legacy/`, zero `throw`), implement `FramedUdsPeer`, `protocol_v2`, `ManagementDaemon` (`hello`/`run_job`/`cancel_job`/`shutdown`), `StructuralGap`, `legacy_cost_adapter`, and enroll 100% of `core/serving/**` + `tools/**` into `header_audit.cmake`.

#### Task W3-T1: Stage 5 Quarantine Bridge (`legacy_cost_adapter`) & `StructuralGap` Emission
- **Files**:
  - Create: `src/engine/core/performance/legacy_cost_adapter.{hpp,cpp}`
  - Modify: `src/engine/core/templates/selection.{hpp,cpp}`, `src/engine/adapters/sglang/actions.cpp`
- **Interfaces**:
  - **`legacy_cost_adapter.hpp`** (100% cleanroom header; audited by `header_audit.cmake`):
    ```cpp
    struct LegacyCostMiss {
        std::string reason;
        std::string pointer;
        std::string detail; // human/structured summary, NEVER a fake Stage 5 CostGap!
    };
    struct LegacyCostResult {
        std::optional<std::int64_t> duration_ns;
        std::optional<LegacyCostMiss> miss;
    };
    class LegacyCostModel {
    public:
        [[nodiscard]] static Result<LegacyCostModel> load(const std::filesystem::path & performance_path);
        ~LegacyCostModel();
        LegacyCostModel(LegacyCostModel &&) noexcept;
        LegacyCostModel & operator=(LegacyCostModel &&) noexcept;
        [[nodiscard]] Result<LegacyCostResult> evaluate(
            const CoarseGraph & graph, const GraphWork & work, const Parameters & params) const;
    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
    // Stage 5 CLI command bridges (keeps tools/commands.cpp 100% cleanroom):
    [[nodiscard]] Result<StructuredValue> legacy_cli_work_identities(const std::filesystem::path & graph_path);
    [[nodiscard]] Result<StructuredValue> legacy_cli_work_costs(
        const std::filesystem::path & graph_path, const std::filesystem::path & performance_path);
    [[nodiscard]] Result<StructuredValue> legacy_cli_cost_points(
        const std::filesystem::path & graph_path, const std::filesystem::path & performance_path);
    ```
  - **`core/templates/selection.cpp` & `adapters/sglang/actions.cpp`**:
    - Delete all `"preparation"` history payload stripping/matching (`without_fields(action.work, {"preparation"})` in `actions.cpp`, `"preparation"` handling in `selection.cpp`).
    - When template selection misses, populate typed `StructuralGap` preserving `abi_id`, `action_kind`, `branch_tag_hint` (null iff indeterminable), `role`, `topology`, `member_lengths_vector` (exact per-member vector, never collapsed), `page_table_geometry` (`{}` if N/A, rejected if applicable-but-missing), `mask_kind` (null iff no mask), `state_summary` (`{}` if N/A) — strictly NO `work_key` or `primitive_signature`.

#### Task W3-T2: `FramedUdsPeer`, `protocol_v2`, Cleanroom Controller (`native`, `cpu_messages`, `delivery`), `ServiceTimes`, `ExecutionInputs`, `ServingSession`
- **Files**:
  - Create: `src/engine/core/serving/protocol_v2.{hpp,cpp}`, `src/engine/core/serving/controller/control_peer.cpp`
  - Modify: `src/engine/core/serving/{action.hpp,action_graphs.hpp,control.hpp,observer.hpp,execution_inputs.{hpp,cpp},service_times.{hpp,cpp},session.{hpp,cpp},sglang_session.{hpp,cpp}}`, `src/engine/core/serving/controller/{control_peer.hpp,cpu_messages.{hpp,cpp},delivery.{hpp,cpp},native.{hpp,cpp}}`
- **Interfaces**:
  - **`FramedUdsPeer`** (`core/serving/controller/control_peer.hpp`):
    ```cpp
    inline constexpr std::uint32_t kMinErrorFrameBytes = 4096;
    inline constexpr std::uint32_t kMaxFrameCeilingBytes = 8U * 1024U * 1024U;
    enum class WaitEvent : std::uint8_t { PeerReadable, ControlReadable, Timeout };
    class FramedUdsPeer {
    public:
        [[nodiscard]] static Result<FramedUdsPeer> connect(const std::filesystem::path & socket_path, std::uint32_t max_frame = kMaxFrameCeilingBytes);
        [[nodiscard]] static Result<FramedUdsPeer> adopt_connected_fd(int fd, std::uint32_t max_frame = kMaxFrameCeilingBytes, bool verify_peercred = true);
        void set_max_frame(std::uint32_t max_frame) noexcept;
        [[nodiscard]] std::uint32_t max_frame() const noexcept;
        [[nodiscard]] int fd() const noexcept;
        [[nodiscard]] Result<void> send_frame(std::string_view payload);
        [[nodiscard]] Result<void> send_json(const StructuredValue & message);
        [[nodiscard]] Result<std::string> recv_frame(int timeout_ms = -1);
        [[nodiscard]] Result<StructuredValue> recv_json(int timeout_ms = -1);
        [[nodiscard]] Result<WaitEvent> poll_with_control(int control_fd, int timeout_ms);
        void close() noexcept;
    };
    class FramedUdsListener {
    public:
        [[nodiscard]] static Result<FramedUdsListener> bind(const std::filesystem::path & socket_path);
        [[nodiscard]] Result<FramedUdsPeer> accept(std::uint32_t max_frame = kMaxFrameCeilingBytes);
        [[nodiscard]] int fd() const noexcept;
        void close() noexcept;
    };
    ```
  - **`NativeController`** (`core/serving/controller/native.{hpp,cpp}`):
    - Concrete class owning `FramedUdsPeer` + `world_epoch` + strictly increasing `turn` counter + active `job_id`.
    - Speaks v2 Worker Channel exclusively: `send_hello(...)`, `advance(time_ns, replies, cancel_poller)`, `await_progress(time_ns, replies, cancel_poller)`, `reset(next_epoch, timeout_ms)`, `teardown(reason, timeout_ms)`.
    - Validates every `WorkerCall` opcode against `SglangContract`, enforces `calls.empty() == (progress != "ready")`, `waiting` never advancing virtual clock, `unit` reply shape `{type:"unit", value:null}`, and unique `call_id = [world_epoch, rank, seq]`.
  - **`ServiceTimes`** (`core/serving/service_times.{hpp,cpp}`):
    - Supports `BasisMode::{Modeled, Measured, Nominal}`.
    - `Modeled`: calls `LegacyCostModel::evaluate(...)`; on miss returns `ErrorCode::cost_gap` diagnostic (NEVER fabricates physical `CostGap`).
    - `Measured`: reads cleanroom measured intervals via `JsonCursor`.
    - `Nominal`: returns `repeated_duration(work.repeat_count, 1)` (`1 ns` * repeat_count), records nominal gap count cleanly, never blocks on missing cost models.
    - Deletes all `"preparation"` field workarounds.
  - **`ExecutionInputs`** (`core/serving/execution_inputs.{hpp,cpp}`):
    - Uses cleanroom `ContextValues` + `AtomicFileWriter` (`O(1)` streaming JSONL, `StorageBudget` enforced).
  - **`ServingSession` & `SglangSession`**:
    - Drives `Timeline`, `ResourceService`, `GraphDependencies`, `CommunicationLinks`, `NativeController`, `ServiceTimes`, optional `PollMarginTracker`, and optional `scan_gaps` bounded deduplicator keyed by `(current_input_digest, gap_id)`.
    - On `cancel_requested`: halts at next commit boundary, calls `poll_margins->snapshot_terminal_pending()` *before* `timeline.cancel_and_reclaim()`, flushes any configured partial outputs (`complete: false`), runs bounded broker `reset`/`teardown` if needed, returns `status: "cancelled"` with `cleanup_confirmed: true`.

#### Task W3-T3: `ManagementDaemon`, Cleanroom `tools/**`, CMake Split & `header_audit.cmake` Enrollment
- **Files**:
  - Create: `src/engine/core/serving/daemon.{hpp,cpp}`
  - Modify: `src/engine/tools/{main.cpp,commands.{hpp,cpp},serving.{hpp,cpp},execution_trace.{hpp,cpp},local_graphs.cpp}`, `src/engine/CMakeLists.txt`, `src/engine/tests/header_audit.cmake`, `src/engine/tests/stage1_headers.hpp`
- **Interfaces**:
  - **CLI Surface (`tools/main.cpp`)**:
    - `prologue daemon --socket <path>` (resident UDS v2 management daemon: computes `/proc/self/exe` SHA-256 once at startup, accepts management connections sequentially, runs `hello` / `run_job(simulate|expand_action)` / `cancel_job` / `shutdown`).
    - `prologue simulate ...` & `prologue expand-action ...` (single-shot typed CLI verbs calling the exact same `JobRunner` in-process — zero stdio/micro-step/pagination backdoors).
    - **Deleted CLI verbs**: `serve`, `serve-batch`.
    - **Retained Stage 4/5/6 CLI verbs** (100% cleanroom in `tools/commands.cpp`, `tools/version.hpp`, `tools/local_graphs.cpp`): `--version-json` (preserved verbatim for `host/runtime/native.py:259`), `replay`, `work-identities`, `work-costs`, `cost-points`, `prologue_local_graphs`.
  - **`tools/execution_trace.{hpp,cpp}`**:
    - Streams trace records in `O(1)` memory through `AtomicFileWriter` under `StorageBudget` (zero full-trace JSON DOM accumulation in RAM!).
  - **`CMakeLists.txt` & `header_audit.cmake`**:
    - Split `prologue_core` into `prologue_serving` (cleanroom, deleting Wave 1's temporary legacy shim in `service.cpp`) + `prologue_performance_legacy` (private `nlohmann_json`).
    - Add hardening flags `-fstack-protector-strong -ftrivial-auto-var-init=zero` alongside `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` on all engine library & executable targets in `src/engine/CMakeLists.txt`.
    - Expand `header_audit.cmake` `contract_headers` & `clean_sources` to include ALL of `core/serving/**/*.hpp`, `core/serving/**/*.cpp`, `core/performance/legacy_cost_adapter.hpp`, `tools/**/*.hpp`, `tools/**/*.cpp`. Pass `-DPROLOGUE_BUILD_ID="audit"` in `header_audit.cmake` (for `tools/version.hpp` and `tools/main.cpp`).
    - Add a `throw`/`try`/`catch` cleanroom guardrail check inside `header_audit.cmake` so no audited header or cleanroom source can re-introduce C++ exceptions.
    - Register CTest suites `stage3_resident_jobs` and `stage3_timeline_and_gaps`.
- **Wave 3 Exit Gate**:
  - `cmake -B build && cmake --build build -j` -> ZERO warnings, `stage1_header_check` PASSES over contracts + graph + templates + adapters + serving + tools!
  - `./build/stage3_serving_test` (including C++ `socketpair` UDS framing PBT #2) -> PASS.
  - `readelf -l build/prologue | grep PT_INTERP` -> empty (static ELF); `readelf -s build/prologue | grep __stack_chk_fail` -> present.

---

### Wave 4: Python v2 UDS Peer, Resident Broker, PyTorch Control & `$O(T)$` History Stripping (`§5.1`, `§5.2`)

**Goal**: Rewrite Python's UDS peer and SGLang Broker/Workers/PyTorch control to speak closed v2 envelopes, support multi-job `world_epoch` `reset`/`teardown` and real `await_progress` waiting, delete `$O(T)$` retained control history, and remove remaining `from __future__ import annotations` from `sglang/shared/`.

#### Task W4-T1: Cleanroom `common/control_peer.py` (v2 Framed UDS Client & Server)
- **Files**:
  - Modify: `src/python/prologue/common/control_peer.py`
- **Interfaces**:
  - **Produces**:
    ```python
    MIN_ERROR_FRAME_BYTES: Final[int] = 4096
    MAX_FRAME_CEILING_BYTES: Final[int] = 8 * 1024 * 1024

    def verify_uds_parent_dir(socket_path: Path) -> None: ... # 0700 + owner UID == geteuid(), not symlink
    def verify_peer_uid(sock: socket.socket) -> None: ...    # SO_PEERCRED uid == geteuid()

    class FramedUdsPeer:
        def __init__(self, sock: socket.socket, *, max_frame: int = MAX_FRAME_CEILING_BYTES) -> None: ...
        @classmethod
        def connect(cls, socket_path: Path, *, max_frame: int = MAX_FRAME_CEILING_BYTES, timeout_s: float | None = None) -> "FramedUdsPeer": ...
        def set_max_frame(self, max_frame: int) -> None: ...
        def send_frame(self, payload: bytes) -> None: ...
        def send_json(self, message: dict[str, Any]) -> None: ...
        def recv_frame(self, timeout_s: float | None = None) -> bytes: ...
        def recv_json(self, timeout_s: float | None = None) -> dict[str, Any]: ...
        def fileno(self) -> int: ...
        def close(self) -> None: ...

    class FramedUdsServer:
        @classmethod
        def bind(cls, socket_path: Path) -> "FramedUdsServer": ...
        def accept(self, *, timeout_s: float | None = None, max_frame: int = MAX_FRAME_CEILING_BYTES) -> FramedUdsPeer: ...
        def close(self) -> None: ...
    ```
  - **Delete**: `StreamPeer` completely.
  - **Invariants**: Strict int parsing (`not isinstance(v, bool) and isinstance(v, int)`), `struct.pack("!I", n)` / `struct.unpack("!I", hdr)`, full short-read / short-write / `InterruptedError` (`EINTR`) loops, `0` or `> max_frame` or EOF closes socket immediately and raises `ContractError(ErrorCode.FRAME_TOO_LARGE | ErrorCode.IO, ...)`.

#### Task W4-T2: Resident Multi-Epoch Broker (`sglang/control/{broker,entry,workers}.py`) & Closed v2 Calls (`pytorch/control.py`, `sglang/control/*.py`)
- **Files**:
  - Modify: `src/python/prologue/integrations/frameworks/sglang/control/{broker.py,entry.py,flow.py,native_declarations.py,pd.py,pipeline_signals.py,requests.py,resources.py,scheduler.py,workers.py}`, `src/python/prologue/integrations/runtimes/pytorch/control.py`
- **Interfaces**:
  - **`sglang/control/entry.py`**:
    - Delete stdio/socketless mode completely. Always requires `--control-socket <path>` (or `--broker-socket <path>`), starts resident `ResidentBroker` bound to that UDS path (`0700` dir, `SO_PEERCRED`), and accepts sequential engine connections across multiple jobs until `teardown(reason="shutdown")` or SIGTERM.
  - **`sglang/control/broker.py` (`ResidentBroker`)**:
    - Maintains `world_epoch: int` (starts at `0`), `expected_turn: int`, active worker handles, and clean reset boundary.
    - Handles all 5 v2 commands:
      - `hello`: verifies `abi_id`, `sglang_contract_digest`, `rank_roles`, echoes `ack: {"op": "hello", "ok": True, "plan_nonce": plan_nonce}`.
      - `advance`: delivers `replies` to waiting worker queues, collects newly ready calls; returns `progress: "ready"` (non-empty `calls`), `"waiting"` (empty `calls`, worker still active on native fd), or `"quiescent"` (empty `calls`, all workers blocked on next virtual-time event).
      - `await_progress`: waits up to `wait_ms` via `selectors.DefaultSelector` on worker IPC pipes (zero busy-spin!) without advancing virtual clock; returns `"ready"`, `"waiting"`, or `"quiescent"`.
      - `reset`: enforces quiescence, sends reset command to every worker rank, resets Scheduler/TP/DP/PP/PD/request/resource/pipeline queues, verifies zero residual requests/in-flight tickets/pending notices, updates `world_epoch = next_epoch`, returns `progress: "quiescent", calls: [], ack: {"op": "reset", "ok": True, "next_epoch": next_epoch}`. On ANY residual state or worker failure/timeout -> returns `ack: {"op": "reset", "ok": False, "error": Diagnostic(CONTROL_RESET_FAILED | CONTROL_TIMEOUT)}` and marks broker dirty.
      - `teardown`: bounded worker shutdown + fd/pipe cleanup -> returns `ack: {"op": "teardown", "ok": True}` (or `CONTROL_TEARDOWN_FAILED`/`CONTROL_TIMEOUT`).
  - **`pytorch/control.py` & `sglang/control/{flow,native_declarations,pd,pipeline_signals,requests,resources,scheduler}.py`**:
    - Every outbound call uses closed v2 `call_id = [world_epoch, rank, seq]`, contract-validated `op`, closed `args` (`resource`, `transport.post`, `transport.wait`, `collective`).
    - Every unit reply expects `{"type": "unit", "value": None}`; non-unit replies validate `result["type"]`.
    - Narrow exception handling only (zero broad `except (KeyError, IndexError, AttributeError, TypeError)`).

#### Task W4-T3: Delete `$O(T)$` Control History & Strip `from __future__ import annotations`
- **Files**:
  - Modify: `src/python/prologue/integrations/frameworks/sglang/control/flow.py`, `src/python/prologue/integrations/frameworks/sglang/shared/{selection.py,calls.py,batches.py,configuration.py,expert_layout.py,kv_layout.py,metadata_calls.py}`, `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py`, `src/python/prologue/integrations/frameworks/sglang/observation/scheduler_samples.py`
- **Exact Removals**:
  - Delete `retain_preparation`, `self.admissions`, `self.steps`, `work["preparation"]`, `replay`, `prior_requests`, and any unbounded step-history lists across `flow.py`, `selection.py`, `calls.py`, `batches.py`, `recipes/scheduler.py`, and `scheduler_samples.py`.
  - Keep `BatchPreparation` action kind `"preparation"` intact (it is the scheduler's batch-prep action, not the deleted history payload).
  - Remove `from __future__ import annotations` from `sglang/shared/{batches,configuration,expert_layout,kv_layout,metadata_calls}.py` (quote forward references explicitly if needed) and verify `grep -rn "from __future__ import annotations"` returns 0 matches across all Stage 3 Python files.

#### Task W4-T4: Migrate Stage 1 & Stage 2 CTest Harnesses to v2 Protocol
- **Files**:
  - Modify: `src/engine/tests/stage1.py`, `src/engine/tests/stage2.py`
- **Details**:
  - Update `stage1.py` (`control_peer` / `serving_fixture`, used by `stage1_graph_trace` and `stage1_native_runner`) to launch `prologue daemon --socket <path>` inside a `0700` temp dir, perform v2 `hello` -> `run_job(simulate)` -> `shutdown`, and speak v2 framed worker replies via `FramedUdsPeer`.
  - Update `stage2.py` (`stage2_sglang_contract`, `stage2_template_closure`) to submit `run_job(simulate)` to the v2 daemon instead of `prologue serve` / `serve-batch`; verify Stage 2's unmodeled-cost test asserts structured `ErrorCode::cost_gap` termination (`status == "gap"`, `diagnostic.code == "cost_gap"`, NO forged physical `CostGap` emitted).
- **Wave 4 Exit Gate**: `ctest --test-dir build -R 'stage[12]_' --output-on-failure` -> **5/5 Stage 1 & Stage 2 CTests PASS on v2 protocol**!

---

### Wave 5: Unified Host Client (`ResidentEngineClient` + `PredictionSession`) & Consumer Cutover (`§5.2`)

**Goal**: Collapse dual-track `PredictionProcess`/`PredictionSession` into one deep resident client supporting both single-shot and multi-job exploration reuse, wire CLI flags (`--poll-margins`, `--storage-bytes`, `--max-same-ns-events`, `--scan-gaps`), migrate all Python callers & examples, and physically delete deprecated benchmark scripts.

#### Task W5-T1: Unified `ResidentEngineClient` & `PredictionSession` (`host/workflow/prediction.py`)
- **Files**:
  - Modify: `src/python/prologue/host/workflow/{prediction.py,exploration.py,targets.py,options.py}`
- **Interfaces**:
  - **Produces** (`host/workflow/prediction.py`):
    ```python
    @dataclass(frozen=True, slots=True)
    class SimulationBasis:
        mode: Literal["modeled", "measured", "nominal"]
        performance_path: Path | None = None
        measured_input_path: Path | None = None

    @dataclass(frozen=True, slots=True)
    class SimulationLimits:
        storage_bytes: int = 1024 * 1024 * 1024
        max_same_ns_events: int = 1_000_000

    @dataclass(frozen=True, slots=True)
    class SimulationOutputs:
        result_path: Path | None = None
        trace_path: Path | None = None
        execution_inputs_path: Path | None = None
        gaps_path: Path | None = None

    @dataclass(frozen=True, slots=True)
    class JobResult:
        job_id: str
        status: Literal["done", "gap", "cancelled", "stalled"]
        result: dict[str, Any]

    class ResidentEngineClient:
        # Launches `prologue daemon --socket <0700-dir/engine.sock>`, connects, performs `hello`,
        # verifies `engine_sha256 == sha256(engine_binary)`.
        def __enter__(self) -> "ResidentEngineClient": ...
        def __exit__(self, *exc: object) -> None: ... # sends `shutdown`, reaps process cleanly
        def run_simulate(
            self, *, job_id: str, task_path: Path, structure_path: Path, broker_socket: Path,
            basis: SimulationBasis, limits: SimulationLimits, scan_gaps: bool = False,
            poll_margins: bool = False, outputs: SimulationOutputs = SimulationOutputs(),
            timeout_ms: int = 30_000,
        ) -> JobResult: ...
        def run_expand_action(
            self, *, job_id: str, structure_path: Path, action_path: Path,
            storage_bytes: int = 0, result_path: Path | None = None,
        ) -> JobResult: ...
        def cancel_job(self, job_id: str) -> str: ...
        def shutdown(self) -> None: ...

    class PredictionSession:
        # Deep session owning one ResidentEngineClient + one managed ResidentBroker world.
        # Single-shot: `with PredictionSession(...) as s: s.predict(...)`
        # Multi-job reuse: reuses engine daemon + Broker across jobs via `world_epoch` reset;
        # automatically kills and respawns Broker on `control_reset_failed` / `control_timeout` / dirty exit!
        def predict(...) -> JobResult: ...
        def expand_action(...) -> JobResult: ...
    ```
  - **Delete**: `PredictionProcess` class and all `serve-batch` / v1 newline spawning code.
  - **Update**: `exploration.py`, `targets.py`, `options.py` to consume `PredictionSession` and thread `poll_margins`, `storage_bytes`, `max_same_ns_events`, `scan_gaps`, and `basis`.

#### Task W5-T2: CLI, Verification, Examples Cutover & Benchmark Script Deletion
- **Files**:
  - Modify: `src/python/prologue/host/cli/commands/predict.py`, `src/python/prologue/host/cli/self_check.py`, `src/python/prologue/verification/{autonomous/autonomous.py,structure/structure.py}`, `example/coarse_graph/{run.py,holdout.py,matrix.py}`
  - Delete: `example/coarse_graph/benchmark_speedup.py`, `example/coarse_graph/benchmark_stage2.py`
- **Details**:
  - `predict.py`: add `--poll-margins` (default `False`), `--storage-bytes` (non-negative int), `--max-same-ns-events` (positive int, default `1_000_000`), `--scan-gaps` (default `False`), `--basis-mode` (`modeled|measured|nominal`), driving `PredictionSession`.
  - `self_check.py`: update `SUITES` to include all 7 CTest suites:
    `("stage1_codec_digest", "stage1_graph_trace", "stage1_native_runner", "stage2_template_closure", "stage2_sglang_contract", "stage3_resident_jobs", "stage3_timeline_and_gaps")`.
  - `verification/autonomous/autonomous.py`, `verification/structure/structure.py`, `example/coarse_graph/{run,holdout,matrix}.py`: migrate cleanly to `PredictionSession` / v2 `JobResult` (zero references to `PredictionProcess`, `serve-batch`, or `work["preparation"]`).
  - Physically `rm` `example/coarse_graph/benchmark_speedup.py` and `example/coarse_graph/benchmark_stage2.py`.
- **Wave 5 Exit Gate**: `ctest --test-dir build -R 'stage[12]_' --output-on-failure` -> 5/5 PASS; Python import & CLI `--help` smoke check passes on both Python 3.12.3 and Python 3.11.15.

---

### Wave 6: Stage 3 CTest Suites (`stage3_resident_jobs` & `stage3_timeline_and_gaps`), 5 Seeded PBTs & Dual-Python Gates (`§2.6`)

**Goal**: Implement `stage3.py` orchestrating `stage3_resident_jobs` and `stage3_timeline_and_gaps` (driving `stage3_serving_test` + real `AF_UNIX` resident daemon + Resident Broker E2E), and pass every mechanical, performance, dual-Python, and security gate.

#### Task W6-T1: CTest Suite 6 — `stage3_resident_jobs` (UDS v2 Protocol, Multi-Job Reuse, Cancel, Budget, Framing PBT)
- **Files**:
  - Create: `src/engine/tests/stage3.py` (`resident_jobs` suite) + UDS framing C++ unit/PBT hooks in `src/engine/tests/stage3_serving.cpp`
- **Required Test Cases** (all over real `AF_UNIX` sockets in `0700` dirs, zero boundary mocks):
  1. **Security & Handshake**: non-`0700` parent dir rejected fail-closed; `hello` returns `engine_sha256 == hashlib.sha256(engine_bin).hexdigest()`; pre-`hello` op rejected; `max_frame < 4096` or `> 8 MiB` rejected; strictly monotonic `id` enforced.
  2. **4-Op Closure & Multi-Job Reuse**: unknown management op rejected (`invalid_schema`); run 3+ sequential `simulate` jobs + `expand_action` on ONE `prologue daemon` + ONE resident Broker (`world_epoch` increments `0 -> 1 -> 2` via `reset`), asserting zero engine/broker respawn and exact determinism against fresh runs.
  3. **Broker `reset` Failure Recovery**: inject dirty broker `reset` (`control_reset_failed`) and `reset` timeout (`control_timeout`); verify engine fails the transition cleanly and `PredictionSession` kills + respawns a fresh Broker so the subsequent job succeeds.
  4. **`waiting` vs `quiescent` Clock Invariant**: Broker returns `progress: "waiting", calls: []` across 3 `await_progress` turns -> assert virtual clock does NOT advance until `ready`/`quiescent`; non-empty `calls` with `waiting` or empty `calls` with `ready` rejected with `invalid_value`.
  5. **Concurrent `cancel_job` & Post-Cancel Cleanup**: trigger `cancel_job` mid-`await_progress` AND mid-active-timeline; assert `cancel_job` returns `"cancelling"` (and duplicate `cancel_job` is idempotent), `run_job` emits ONE terminal `{status: "cancelled", result: {cleanup_confirmed: true, partial_outputs: ...}}`, and subsequent job on same daemon succeeds cleanly.
  6. **`--storage-bytes 0` & `frame_too_large`**:
     - `expand_action` (inline) and output-less `simulate` succeed with `storage_bytes: 0` and write 0 bytes (verified on read-only output parent dir).
     - Requesting `trace_path` / `result_path` with `storage_bytes: 0` fails with `allowance_exhausted` and leaves 0 files created.
     - Negotiate `max_frame: 4096` and run inline `expand_action` whose graph exceeds 4096 B -> returns `{ok: false, error: {code: "frame_too_large"}}`, zero truncation, zero disk spill; connection remains clean (or next small request works / framing sync preserved).
     - Inject framing sync loss (`len == 0`, `len > max_frame`, truncated EOF) -> daemon immediately closes socket and cancels active job without leaking leases.
  7. **PBT #2 (UDS v2 Framing — C++ `socketpair` + Python cross-language)**: seeded via `PROLOGUE_PBT_SEED` (default deterministic seed, 200+ iterations): arbitrary chunk splits (1-byte, random prime chunks), back-to-back pipelined frames, exact `max_frame` boundary, `max_frame + 1` rejection, C++ <-> Python cross-wire round-trip.

#### Task W6-T2: CTest Suite 7 — `stage3_timeline_and_gaps` (Resources, Leases, Fixed-Point, Poll Margins, `EvidenceGap` + PBTs #1, #3, #4, #5)
- **Files**:
  - Create: `src/engine/tests/stage3_serving.cpp` (`stage3_serving_test` binary), `src/engine/tests/stage3.py` (`timeline_and_gaps` suite)
- **Required Deterministic Tests & 4 Seeded C++ PBTs** (using `tests/pbt_seed.hpp` + `std::mt19937_64`, zero external libs):
  1. **PBT #1 — `KvPool` / `PrefixIndex` / `SlotPool` Model-Checking Oracle**:
     - Golden vector: `DeferredSorted` `ordered=[4], deferred=[2,8]`: `allocate(2)` -> `[2,4]`, remaining `ordered=[8], deferred=[]`; `allocate(4)` -> atomic failure leaving `ordered=[4], deferred=[2,8]` untouched.
     - 300+ seeded random operation sequences comparing `KvPool` (`Prepend` and `DeferredSorted`), `PrefixIndex` (`insert`/`split`/`pin`/`unpin`/`evict`), and `SlotPool` (`reserve`/`bind`/`release`/stale-gen/cross-owner) against a clean reference set/map oracle: conservation of pages (`free_ordered + free_deferred + owned + cached == total_pages`), uniqueness, generation monotonicity, `cache_refs == 0` eviction gate, batch pre-validation atomicity (any failing batch leaves 100% identical state snapshot).
  2. **PBT #3 — Same-ns Multi-Event Fixed-Point Determinism & Stall Budget**:
     - Golden test: A/B same-`t` multi-event fixed point across 2+ microsteps; verify identical completion timestamps, ordering, and external reply sequence across random insertion permutations (100+ seeded DAGs with mixed `0`-delay and positive-delay edges).
     - Stall tests: (a) zero-delay cycle hits `stalled`; (b) zero-delay loop allocating fresh event IDs at constant `t` hits `max_same_ns_events` and returns `stalled` with `{t_ns, consumed_budget, frontier}`; (c) strictly advancing `t` resets `same_ns_consumed_` so `N` bursts of `max_same_ns_events - 1` events across `N` distinct timestamps all succeed; (d) `checked_add`/`checked_sub` overflow on near-`INT64_MAX` delays returns `ErrorCode::overflow`.
  3. **PBT #4 — `LeaseId` Lifecycle, Physical-vs-Logical Hazards & Cancellation**:
     - Seeded sequences exercising all 9 `LeaseOwnerKind`s (`PendingReturn` leasing BOTH `returned_event` and `caller_returned_event`, `UnconsumedObservation` + `ObservationProducer`, `UnpairedCommunication`, `StreamFrontier`, `InFlightState`, etc.): asserts no event is ever reclaimed while `lease_count > 0` or `pending_outgoing > 0`; asserts stale `EventHandle` generations always fail with `invalid_reference`; asserts `logical_release` clears `initialized` immediately without dropping active in-flight RAW/WAR/WAW hazards; asserts `cancel_and_reclaim()` yields `total_active_leases() == 0` and `cleanup_confirmed() == true`.
  4. **PBT #5 — Signed `PollMarginTracker` Oracle**:
     - Seeded random schedules across `input`, `completed`, `pd_ready` and `Single`/`All`/`Any` gates comparing `PollMarginTracker` against a brute-force reference oracle:
       - Exact ties (`margin_ns == 0`) counted in `exact_ties` AND recorded in `ready_min_nonnegative`.
       - Microstep isolation: ready event committed in microstep `k+1` at same `t` MUST NOT turn microstep `k`'s miss into a ready hit!
       - Backfill on unknown `ready_ns`: keeps ONLY latest unresolved poll per candidate; `pending_count` reflects poll-time unresolved count; `terminal_pending_count` reflects distinct unresolved candidates snapshotted *before* cancellation/cleanup.
       - `checked_sub` overflow (`poll_ns = INT64_MAX`, `ready_ns = -10`) returns `ErrorCode::overflow`.
       - Disabled mode (`nullptr`): zero allocations, `poll_margins` omitted from wire output.
  5. **Tagged `EvidenceGap` & `nominal` vs `modeled` vs `scan_gaps` E2E**:
     - Template miss emits `StructuralGap` (`kind == "structural"`, NO `work_key`/`primitive_signature`, preserves distinct `[4, 4]` vs `[1, 7]` member vectors, distinct page-table geometry, strict null vs `{}` semantics).
     - `modeled` cost miss terminates with `ErrorCode::cost_gap` diagnostic and ZERO fake `kind: "cost"` objects.
     - `nominal` mode executes using `1 ns * repeat_count` past missing cost models and stops only on `StructuralGap`.
     - `scan_gaps: true` deduplicates boundedly by `(current_input, gap_id)` and reports `visited_basis`, `truncated`, `frontier`.
     - `$O(T)$` memory check: run a multi-step simulation and assert Broker/Controller retain zero `preparation`/`admissions`/`steps` history.

---

## 5. Verification Gates & Acceptance Checklist

Run all gates after Wave 6 (every single gate MUST pass before Stage 3 sign-off):

1. **Cleanroom Build & Header Audit**:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build -j
   ```
   - Zero compiler warnings (`-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`).
   - `stage1_header_check` PASSES over `core/contracts/**`, `core/graph/**`, `core/templates/**`, `adapters/**`, `core/serving/**`, `core/performance/legacy_cost_adapter.hpp`, and `tools/**`.
2. **Mechanical Codex Guardrail Scan** (ZERO hits required):
   - No `nlohmann` or `core/legacy/` anywhere in `src/engine/core/serving/**` or `src/engine/tools/**`.
   - No `throw `, `catch (`, or `try {` in `core/contracts/**`, `core/graph/**`, `core/templates/**`, `adapters/**`, `core/serving/**`, `tools/**`.
   - No `#include <format>` or `#include <print>` in audited headers/sources.
   - No `from __future__ import annotations`, no `StreamPeer`, no `serve-batch`, no `PredictionProcess`, no `work["preparation"]`, no `benchmark_speedup.py`/`benchmark_stage2.py`.
   - No forged `kind == "cost"` / fake `WorkKey` / `PrimitiveSignature` in Stage 3 outputs.
   - `git diff --name-only` confirms ZERO edits to `third_party/sglang`, `src/shared/cost_families.json`, `src/shared/sglang_contract.json`, `docs/windows/`, `data/`.
3. **Static ELF & Binary Hardening Audit**:
   - `readelf -l build/prologue | grep PT_INTERP` -> empty (true static binary).
   - `readelf -s build/prologue | grep __stack_chk_fail` -> present (`-fstack-protector-strong`).
   - Record binary size of `build/prologue` & `build/prologue_local_graphs` in Stage 3 verification report.
4. **Dual-Python Full Test & Performance Gates** (`0` NPU card-seconds):
   - **Python 3.12.3**:
     - `ctest --test-dir build --output-on-failure` -> **7/7 PASS** in `< 2.0 s` (target `< 1.65 s`).
     - `PROLOGUE_PBT_SEED=12345 ctest --test-dir build -R stage3 --output-on-failure` -> PASS (reproducible alternate seed).
     - `PYTHONPATH=src/python python3 -m prologue.host.cli.cli self-check` -> **7/7 PASS** in `< 5.0 s`.
   - **Python 3.11.15** (reconfigure or invoke with Python 3.11.15 interpreter):
     - `ctest --test-dir build-py311 --output-on-failure` -> **7/7 PASS** in `< 2.0 s`.
     - `PYTHONPATH=src/python <python3.11> -m prologue.host.cli.cli self-check` -> **7/7 PASS** in `< 5.0 s`.
5. **Layout Static Assertions Verified at Compile Time**:
   - `sizeof(Diagnostic) == sizeof(void *)` (8 B)
   - `sizeof(Result<std::int64_t>) <= 16`
   - `sizeof(CoarseGraph) == sizeof(std::shared_ptr<const GraphBuilder>)` (16 B)
   - `std::is_copy_assignable_v<CoarseGraph> && std::is_move_assignable_v<CoarseGraph>`
