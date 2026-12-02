# Stage 3: Resident Serving Engine, UDS v2 Protocol & Resource/Timeline Kernel Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Execute waves in strict dependency order, keeping `header_audit.cmake` and CTest green at every wave boundary, and verify every completion claim under `verification-before-completion` before handoff. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Migrate the entire serving, resource, timeline, CLI, and Python control-broker stack off legacy line-delimited v1 IPC, `serve-batch`, `nlohmann::json`, and C++ exceptions onto a cleanroom C++23 / Python 3.11+ resident engine speaking binary-framed UDS v2, backed by explicit `LeaseId` event lifetimes, multi-event same-nanosecond fixed-point scheduling, transactional resource pools, unified signed `margin_ns` polling telemetry, and tagged `EvidenceGap` diagnostics—passing 7/7 CTests in `< 1.65 s` (hard gate `< 2.0 s`) on both Python 3.12.3 and Python 3.11.15 with zero NPU card-seconds.

**Architecture:**
1. **Dual-Channel UDS v2 Resident Daemon (`prologue serve --socket <mgmt.sock>`)**: Replaces one-shot `serve` positional IPC and `serve-batch` stdin/stdout loops with a single-threaded, `poll()`-multiplexed C++23 resident daemon managing an LRU/keyed cache of immutable `TemplateLibrary` + `CostModelBridge` programs, a 4-opcode Management Channel (`hello`, `run_job`, `cancel_job`, `shutdown`), and a persistent epoch-isolated Worker Channel (`hello`, `advance`, `await_progress`, `reset`, `teardown`) to a long-lived Python SGLang Control Broker.
2. **Narrow Non-`nlohmann` Performance Seam (`CostModelBridge`)**: Isolates `nlohmann::json` strictly inside `prologue_performance` (`core/performance/*.cpp`) until Stage 5 via a cleanroom pimpl C++23 header (`core/performance/cost_bridge.hpp`), enabling 100% of `core/serving/**` and `tools/**` to enroll in `header_audit.cmake` with zero `nlohmann/`, zero `core/legacy/`, and zero `throw`/`try`/`catch`.
3. **Invariant-Driven Simulation Kernel**: Replaces implicit raw-index event ownership and single-event pops with explicit `LeaseId{slot, generation, owner_kind, owner_key}` ref-counting (`tails_` holds zero lease on completed events while preserving `trace_event_id` stream frontiers), a 7-key deterministic same-nanosecond fixed-point microstep loop sharing a per-timestamp `max_same_ns_events` budget across internal cascades and Broker turns, transactional `KvPool`/`PrefixIndex`/`SlotPool`/`GraphDependencies`/`CommunicationLinks` state machines, and $O(1)$-space-per-target signed `margin_ns` tracking.

**Tech Stack:** C++23 (`GCC 13.3+`, `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`, static `-static` binaries `prologue` & `prologue_local_graphs`, `yyjson` via `StructuredValue`), Python 3.11.15 & 3.12.3 (stdlib-only in `common/`, `host/`, `verification/`), CMake + Ninja + CTest, Linux `AF_UNIX`/`SOCK_STREAM` + `SO_PEERCRED` + `poll()`.

**Spec:** `stages/stage-03/mandate.md` (§1–§5), `global-blueprint.md` (Ch.5 + §2.1, §2.2, §3.1, §7.1–§7.5), `docs/review-contract.md` (`D1–D9`, `L1–L8`, §3.3), `.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`).

---

## Global Constraints

1. **Frozen & Forbidden Paths**:
   - **NEVER READ OR TOUCH**: `.personal/`, `docs/note.md`.
   - **READ-ALLOWED, WRITE-FORBIDDEN**:
     - `third_party/sglang` (submodule pinned at `4e155ecc`).
     - `src/shared/cost_families.json` (`521` bytes, SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199` — frozen until Stage 5).
     - `src/shared/sglang_contract.json` (`14,585` bytes, SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da` — Stage 2 already published `ipc.management_opcodes`, `ipc.worker_opcodes`, `signals`, `resource_calls`, and `collective_payload_consistency`).
     - `docs/windows/`, `data/`.
   - **Hardware Budget**: `0` NPU card-seconds; all Stage 3 implementation and tests are 100% CPU-only and device-free.
2. **Modern C++23 Guardrails (`GCC 13.3.0`, `-static`)**:
   - Zero `std::ranges::to`, zero `<print>`, zero `<format>` in headers (and avoided in `.cpp` to prevent static locale/format bloat), zero `std::flat_map`, zero `deducing this`.
   - Zero `throw`, `try`, or `catch` in all cleanroom modules (`core/contracts/**`, `core/graph/**`, `core/templates/**`, `adapters/**`, `core/serving/**`, `tools/**`). Only `core/performance/cost_bridge.cpp` may catch legacy `CostGap` / `std::exception` internally at the Stage-5-bound performance boundary and translate it to `std::expected`.
   - Preserve `sizeof(Diagnostic) == 8` (`uint32_t handle` + `ErrorCode` + `uint8_t`) and `sizeof(Result<std::int64_t>) <= 16`.
   - Borrowed view accessors on owning value types delete rvalue overloads (`const && = delete`).
   - `without_fields` is banned on serialized domain values; strip `without_fields(action.work, {"preparation"})` in `adapters/sglang/actions.cpp` and reject unexpected `"preparation"` at the parse boundary.
3. **Modern Python 3.11+ Guardrails (`3.11.15` & `3.12.3`)**:
   - Zero PEP 695 `type X = ...` or `def f[T]():` syntax.
   - Zero `from __future__ import annotations` in all created or modified Stage 3 Python modules.
   - Strict wire integer validation (`type(x) is int`, never `isinstance(x, int)`), `JsonValue` schema tokens (never `object`), narrow boundary exceptions (`ContractError`), `@dataclass(frozen=True, slots=True, kw_only=True)`, `StrEnum`, `match/case` with `assert_never`, and `ExitStack` teardown discipline.
4. **Atomic Cutover Rule (`global-blueprint.md §7.5`)**:
   - No dual wire formats (`v1` newline JSON vs `v2` length-prefixed JSON) and no dual batch entrypoints (`serve-batch` vs `serve --socket`). All producers, consumers, CLI commands, and Stage 1–3 test harnesses switch atomically in Stage 3.

## Review Focus

- **UDS v2 Protocol Completeness & Framing Safety**: `0700` `lstat` parent-directory validation, `SO_PEERCRED` same-UID check (including non-root Docker `--user` alignment), pre-allocation `max_frame <= 8 MiB` rejection, `EINTR`/short-read/short-write loops, outbound `frame_too_large` structured error recovery without losing Management stream sync, single-threaded `poll({worker_fd, mgmt_fd})` cancellation/shutdown multiplexing, `--storage-bytes 0` zero-write guarantee, and Worker `waiting` (zero virtual-clock advance) vs `quiescent` + `reset(next_epoch)` reuse vs `teardown` escalation.
- **Cross-Stage Migration Safety**: Stage 4 (`verification/fixed/fixed_graph.py`, `prologue replay`, `prologue work-costs`, `Timeline::replay`), Stage 5 (`CostModelBridge`, `cost_families.json` freeze, no fabricated physical `CostGap` wire objects in `modeled` or `nominal` modes, `cost-gap.json` compatibility for `CostRequirements.gap()`), and Stage 6 (`prologue_local_graphs` cleanroom C++23 retention alongside `run_job(kind="expand_action")`, $O(T)$ `preparation`/`replay` removal with explicit `EvidenceGap("requires_direct_state_probe")`).
- **`LeaseId`, Fixed-Point Timeline & `margin_ns` Math**: Exact slot retirement iff `state == Completed && queue_refs == 0 && active_leases == 0`, scalar `CompletedFrontier{completed_ns, trace_event_id}` so `tails_` holds zero lease while preserving `StreamSynchronization` trace edges, shared per-$t$ `max_same_ns_events` budget across internal cascades and Broker turns, and $O(1)$-space-per-target deferred miss resolution $\max_i(t_{\text{poll},i} - t_{\text{ready}}) = (\max_i t_{\text{poll},i}) - t_{\text{ready}}$.
- **Sub-2s Dual-Python Gate**: 5 constructive non-tautological PBTs with independent reference oracles + 7/7 CTests completing in `< 1.65 s` under `ctest -j8` on both Python 3.12.3 and Python 3.11.15.

---

## 1. File Manifest, Build Graph & Cross-Stage Boundary Ledger

### 1.1 `CoarseGraph` Reference-Member Assessment & Value-Type Upgrade (`Mandate §2.2.1`)

In `src/engine/core/graph/graph.hpp:148-153`, `CoarseGraph` currently stores 6 `const T&` data members (`environment`, `resources`, `scopes`, `events`, `work`, `edges`) aliasing `*topology_`. Consequences at baseline `2ff6b63`:
- `std::movable<CoarseGraph>` and `std::copyable<CoarseGraph>` are both **`false`** because reference members implicitly delete `operator=`.
- Every `CoarseGraph` instance is `64` bytes (`16B` `shared_ptr` + `6 * 8B` redundant interior pointers) instead of `16` bytes.
- Empirical codebase blast radius across the entire C++ tree is **14 translation units**, **9 of which (`core/serving/**` and `tools/**`) are already rewritten in Stage 3**, leaving only 5 mechanical `.field` -> `.field()` updates in `graph/projection.cpp`, `templates/{entries,production}.cpp`, `adapters/sglang/templates.cpp`, and `performance/{work_costs.cpp,work_features.hpp}` (plus `tests/stage1_contracts.cpp` and `tests/stage2_templates.cpp` where `CoarseGraph` is inspected).

**Decision**: **Execute the `CoarseGraph` accessor migration in Wave 1.** Replace the 6 reference members with `noexcept` lvalue-qualified `const &` accessors and deleted `const &&` overloads (Modern Code Paradigm Law 3.2):

```cpp
[[nodiscard]] const std::shared_ptr<const StructuredValue> & environment() const & noexcept { return topology_->environment; }
[[nodiscard]] std::span<const Resource> resources() const & noexcept { return topology_->resources; }
[[nodiscard]] std::span<const GraphScope> scopes() const & noexcept { return topology_->scopes; }
[[nodiscard]] std::span<const GraphEvent> events() const & noexcept { return topology_->events; }
[[nodiscard]] std::span<const GraphWork> work() const & noexcept { return topology_->work; }
[[nodiscard]] std::span<const GraphEdge> edges() const & noexcept { return topology_->edges; }

void environment() const && = delete;
void resources() const && = delete;
void scopes() const && = delete;
void events() const && = delete;
void work() const && = delete;
void edges() const && = delete;
```

Enforce at compile time in `graph.hpp`:
`static_assert(sizeof(CoarseGraph) == sizeof(std::shared_ptr<const GraphBuilder>));`
`static_assert(std::movable<CoarseGraph> && std::copyable<CoarseGraph>);`

### 1.2 CMake Target Isolation & `header_audit.cmake` Expansion

Split `prologue_core` in `src/engine/CMakeLists.txt` into two strict layers so `nlohmann_json::nlohmann_json` never leaks into `core/serving/**` or `tools/**`:

```mermaid
flowchart TD
    C["prologue_contracts (cleanroom C++23)"] --> G["prologue_graph"]
    G --> T["prologue_templates"]
    T --> S["prologue_sglang (embeds sglang_contract.json)"]
    T --> P["prologue_performance (ONLY target with PRIVATE nlohmann_json + core/legacy/json_io.cpp)"]
    S --> SV["prologue_serving (cleanroom C++23, 0 nlohmann, 0 exceptions)"]
    P -->|"narrow pimpl: core/performance/cost_bridge.hpp"| SV
    SV --> BIN1["prologue (tools/{main,commands,serving,execution_trace}.cpp)"]
    SV --> BIN2["prologue_local_graphs (tools/local_graphs.cpp)"]
```

- **`header_audit.cmake` Enrollment**: Expand `contract_headers` and `clean_sources` in `src/engine/CMakeLists.txt` to include:
  - `core/performance/cost_bridge.hpp`
  - `core/serving/*.hpp`, `core/serving/**/*.hpp`, `tools/*.hpp`
  - `core/serving/*.cpp`, `core/serving/**/*.cpp`, `tools/*.cpp`
  This mechanically guarantees at build time that zero lines in `serving/` or `tools/` include `nlohmann/`, `core/legacy/`, `<print>`, or `<format>`, and that all headers compile cleanly as standalone units under `-Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`.

### 1.3 Complete File-by-File Action Table

| Action | Path | Stage 3 Responsibility |
| :--- | :--- | :--- |
| **Delete** | `src/engine/core/legacy/serving_io.cpp` | Remove v1 `nlohmann::json` serving task/result serializer. |
| **Delete** | `src/engine/core/legacy/context_values.hpp` | Replaced by cleanroom `core/contracts/context_values.hpp`. |
| **Delete** | `example/coarse_graph/benchmark_speedup.py` | Remove Stage 2 benchmark driver per Mandate §2.2.2. |
| **Delete** | `example/coarse_graph/benchmark_stage2.py` | Remove Stage 2 `PredictionSession` benchmark helper per Mandate §2.2.2. |
| **Create** | `src/engine/core/contracts/context_values.hpp`, `.cpp` | Cleanroom `StructuredValue` context interner/decoder (`context_def`, `context_ref`, `context_retire`) with `MAX_ENTRIES = 4096`, `MAX_BYTES = 8 MiB`, `Result<T>`. |
| **Create** | `src/engine/core/contracts/publication.hpp`, `.cpp` | Cleanroom non-throwing atomic file publisher + streaming `BudgetedLineWriter` enforcing `StorageAllowance` (`--storage-bytes 0` rejects before `.tmp` creation). |
| **Create** | `src/engine/core/performance/cost_bridge.hpp`, `.cpp` | Narrow non-`nlohmann` pimpl wrapper over `WorkCosts` returning `std::expected` (`ModeledCostFailure` / `Diagnostic`). |
| **Create** | `src/engine/core/serving/poll_margins.hpp`, `.cpp` | Unified signed `margin_ns` tracker across `input`, `completed`, `pd_ready` (`all`/`any`), $O(1)$-per-target deferred miss resolution, `NullPollRecorder` policy. |
| **Create** | `src/engine/core/serving/action_expansion.hpp`, `.cpp` | Shared cleanroom single-action expander powering both `run_job(kind="expand_action")` and `prologue_local_graphs`. |
| **Create** | `src/engine/core/serving/resident_engine.hpp`, `.cpp` | Resident Management Channel v2 server, immutable `LoadedProgram` cache, `poll({worker_fd, mgmt_fd})` cancellation/shutdown multiplexer. |
| **Modify** | `src/engine/core/contracts/diagnostic.hpp` | Add Stage 3 `ErrorCode`s (`invalid_schema`, `cancelled`, `stalled`, `frame_too_large`, `allowance_exhausted`, `control_reset_failed`, `control_teardown_failed`, `control_timeout`, `template_gap`, `cost_gap`, `outside_sample_ranges`, `incomplete_evidence`); preserve `sizeof(Diagnostic) == 8`. |
| **Modify** | `src/engine/core/contracts/serving.hpp`, `.cpp` | Add v2 Management & Worker wire ADTs, `UnitValue`, `CallId`, `PollMarginSummary`, tagged `EvidenceGap` (`StructuralGap` + reserved Stage 5 `CostGap` schema). |
| **Modify** | `src/engine/core/graph/graph.hpp`, `.cpp` (+ 5 read sites) | Convert `CoarseGraph` 6 `const T&` members to `const & noexcept` accessors (`const && = delete`). |
| **Modify** | `src/engine/adapters/sglang/actions.cpp` | Remove `without_fields(action.work, {"preparation"})`; reject `"preparation"` at boundary. |
| **Modify** | `src/engine/core/serving/controller/control_peer.hpp`, `.cpp` | Binary-framed `AF_UNIX`/`SOCK_STREAM` peer (`4B BE u32`, `0700` `lstat`, `SO_PEERCRED`, `poll()`, `EINTR`/short-IO loops, pre-alloc `max_frame` check). |
| **Modify** | `src/engine/core/serving/controller/{native,delivery,cpu_messages}.{hpp,cpp}` | Worker Channel v2 client (`hello`, `advance`, `await_progress`, `reset`, `teardown`), `[world_epoch, rank, seq]` call routing, `transport.post`/`wait` tickets, 14-op collectives. |
| **Modify** | `src/engine/core/serving/resources/{kv_pool,prefix_index,slot_pool,service}.{hpp,cpp}` | Explicit resource state machines (`FreeOrdered`/`FreeDeferred`/`Owned`/`Cached`, 2-phase `plan`/`commit`, `Prepend`/`DeferredSorted`, `PrefixIndex` split/evict, `SlotPool` generations). |
| **Modify** | `src/engine/core/serving/execution/{timeline,dependencies,communication,timing,observer}.{hpp,cpp}` | `LeaseId` slot lifecycle, `CompletedFrontier` scalar tails, 7-key same-ns fixed-point loop, shared per-$t$ `max_same_ns_events` budget, RAW/WAR/WAW in-flight safety, 5-tuple `CommKey`. |
| **Modify** | `src/engine/core/serving/{execution_inputs,service_times,session,sglang_session,action_graphs}.{hpp,cpp}` | Cleanroom C++23 migration (`Result<T>`, `StructuredValue`, `CostModelBridge`, `nominal`/`modeled`/`execution_inputs` modes, `PollMarginTracker`, `EvidenceGap`). |
| **Modify** | `src/engine/tools/{main,commands,serving,execution_trace,local_graphs}.{hpp,cpp}` | Cleanroom C++23 CLI; `prologue serve --socket <mgmt.sock> [--max-frame-bytes N] [--storage-bytes B]`; delete `serve-batch`; retain Stage 4/5/6 CLI subcommands (`replay`, `work-costs`, `cost-points`, `prologue_local_graphs`). |
| **Modify** | `src/engine/CMakeLists.txt` | Split `prologue_performance` / `prologue_serving`; enroll `serving/` & `tools/` in `header_audit.cmake`; add `stage3_resident_consumer`, `stage3_timeline_consumer`, and 2 Stage 3 CTests. |
| **Modify** | `src/python/prologue/common/{diagnostic,control_peer,sglang_contract}.py` | Sync Stage 3 `ErrorCode`s; upgrade `ControlPeer` to binary-framed UDS v2 + `0700` + `SO_PEERCRED`; expose `ipc.management_opcodes`, `ipc.worker_opcodes`, and `resource_calls` lookup tables on `SGLangContract`. |
| **Modify** | `src/python/prologue/integrations/frameworks/sglang/control/{entry,workers,broker,flow,scheduler,resources,pd,pipeline_signals,requests}.py` | Remove stdio fallback & `--batch`; implement Worker Channel v2 (`hello`, `advance`, `await_progress`, `reset`, `teardown`), `[world_epoch, rank, seq]`, `unit`, `waiting`/`quiescent`, in-place scheduler/pool epoch reset, and strip $O(T)$ `preparation`. |
| **Modify** | `src/python/prologue/integrations/frameworks/sglang/shared/{selection,calls,batches,configuration,metadata_calls}.py` | Strip `retain_preparation` & `replay` history; strip `from __future__ import annotations`; raise `EvidenceGap("requires_direct_state_probe")` on stateful replay-only cuts. |
| **Modify** | `src/python/prologue/integrations/frameworks/sglang/{acquisition/recipes/scheduler.py,observation/scheduler_samples.py}` | Strip $O(T)$ `replay` execution loops; retain single-cut current-operand probe until Stage 6 replacement. |
| **Modify** | `src/python/prologue/host/workflow/{prediction,exploration,targets,options}.py` & `host/cli/commands/predict.py` | Replace `PredictionProcess` + `PredictionSession` with unified `EngineClient` + `PredictionRun` reusing resident `prologue serve` & Broker across compatible targets in `ExplorationTask`; update `autonomous.py` & `structure.py` callers. |
| **Modify** | `src/python/prologue/host/cli/self_check.py` | Register `stage3_resident_jobs` and `stage3_timeline_and_gaps` (7 total suites). |
| **Create / Modify** | `src/engine/tests/{stage3_resident.cpp,stage3_timeline.cpp,stage3.py,stage1.py,stage2.py}` | 5 constructive seeded PBTs + resident/protocol/timeline/gap integration tests; migrate `stage1.py` & `stage2.py` UDS callers to v2. |

### 1.4 Cross-Stage Consumer Preservation Matrix

| Downstream Stage & Consumer | Stage 3 Contract Guarantee |
| :--- | :--- |
| **Stage 4**: `verification/fixed/fixed_graph.py`, `prologue replay`, `prologue work-costs`, `prologue work-identities`, `Timeline::replay` | **Preserved 100% functional.** `tools/commands.cpp` cleanroom-migrates `replay`, `work-identities`, `work-costs`, `execute`, `instantiate`; `Timeline::replay` returns `Result<std::vector<std::int64_t>>` using `checked_add_ns` and deterministic fixed-point `Timeline`. |
| **Stage 5**: `core/performance/**`, `src/shared/cost_families.json`, `CostRequirements.gap()`, `Replenishment` | **Preserved 100% functional & frozen.** `cost_families.json` untouched (`671453e4...`). In `modeled` mode, unmodeled/out-of-range intervals fail via `CostModelBridge` (`ErrorCode::cost_gap` / `outside_sample_ranges`) and write the legacy cost-gap report (`cost-gap.json`) consumed by `CostRequirements.gap()`—**never** fabricating physical `CostGap` wire objects with dummy `work_key` or `primitive_signature`. |
| **Stage 6**: `tools/local_graphs.cpp` (`prologue_local_graphs`), `verification/structure/local_graphs.py`, `sglang/acquisition/recipes/scheduler.py` | **`prologue_local_graphs` retained & cleanroom-migrated** (tested by `stage1.py` & `stage2.py`), delegating to `ActionExpansion` alongside `run_job(kind="expand_action")`. `scheduler.py` & `scheduler_samples.py` remain importable for current-operand cuts with $O(T)$ `replay` stripped. |

---

## 2. Subsystem 1: UDS v2 Binary Framing & Dual-Channel Wire State Machines (`§2.1`)

### 2.1 Framing, Credentials & Pre-Allocation Guards (`ControlPeer`)

1. **Filesystem & Socket Hardening**:
   - Constants: `kHardMaxFrameBytes = 8u * 1024u * 1024u` (`8,388,608`), `kMinNegotiatedFrameBytes = 4096u`.
   - `validate_socket_directory(path)`: calls `::lstat(parent_dir.c_str(), &st)`; requires `S_ISDIR(st.st_mode)` (rejects symlinks because `lstat` does not follow symlinks), `st.st_uid == ::geteuid()`, and `(st.st_mode & 0777) == 0700`. Violations return `ErrorCode::invalid_value` ("runtime socket directory must be 0700 and owned by current uid").
   - `verify_peer_uid(fd)`: calls `::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len)` immediately after `accept4(..., SOCK_CLOEXEC)` and `connect(...)`; requires `cred.uid == ::geteuid()`, else closes `fd` and returns `ErrorCode::io`.
   - **Docker UID Alignment (`prediction.py`)**: In `docker create` for the control Broker container, pass `*(() if os.geteuid() == 0 else ("--user", f"{os.geteuid()}:{os.getegid()}", "-e", "HOME=/tmp"))` so rootful Docker invoked by a non-root host UID runs the Broker under `os.geteuid()`, satisfying `SO_PEERCRED` strictly without weakening UID verification.
2. **Binary Wire Layout**:
   ```text
   +-------------------------------+----------------------------------------+
   | length: uint32_be (4 bytes)   | payload: UTF-8 JSON (length bytes)     |
   | 1 <= length <= max_frame      | strict RFC 8259, no duplicate/NUL keys |
   +-------------------------------+----------------------------------------+
   ```
   - **Inbound Over-Size / Zero-Length Rule**:
     - Read 4 header bytes via `poll()` + `::recv` loop (`EINTR`-safe). `0` bytes at frame boundary -> clean `EOF`; `1..3` bytes before `EOF` -> `ErrorCode::io` + close socket.
     - Decode `uint32_t length = ntohl(raw_len)`.
     - If `length == 0`: mark peer desynchronized, close socket, return `ErrorCode::invalid_value`.
     - If `length > negotiated_max_frame_`: **do not allocate payload buffer**. On Management responder channel, best-effort send `{ "v": 2, "id": 0, "ok": false, "error": { "code": "frame_too_large", "pointer": "", "message": "inbound frame exceeds negotiated max_frame" } }`, immediately close socket (stream framing cannot recover unconsumed bytes safely), and cancel any active job; return `ErrorCode::frame_too_large`.
   - **Outbound Over-Size Rule**:
     - Serialize `StructuredValue` via `encode_json` (`std::string`).
     - If `encoded.size() > negotiated_max_frame_`: **never write partial or oversized bytes to the socket**. On Management responder channel, keep the socket synchronized and send `{ "v": 2, "id": req_id, "ok": false, "error": { "code": "frame_too_large", "pointer": "", "message": "response exceeds negotiated max_frame" } }` (guaranteed `<= 256 B < kMinNegotiatedFrameBytes`). On Client / Worker channel, return `ErrorCode::frame_too_large` and trigger bounded `reset`/`teardown`.
   - **Signal Safety**: Ignore `SIGPIPE` at process entry (`::signal(SIGPIPE, SIG_IGN)`) and pass `MSG_NOSIGNAL` on Linux `::send`.

### 2.2 Management Channel v2 (`Host EngineClient <-> C++ ResidentEngine`)

```mermaid
stateDiagram-v2
    [*] --> AwaitingHello : accept4 + SO_PEERCRED
    AwaitingHello --> Idle : hello(v=2, id=1, abi_id) -> ok
    AwaitingHello --> Closed : non-hello / bad abi_id / framing error
    Idle --> RunningJob : run_job(simulate | expand_action)
    Idle --> Closed : shutdown -> ok / EOF
    RunningJob --> RunningJob : run_job or hello -> ok:false (conflict)
    RunningJob --> Idle : job completes (ok:true or terminal error)
    RunningJob --> Idle : cancel_job(job_id) -> revoke leases + reset/teardown worker -> ack cancel + run_job(cancelled)
    RunningJob --> Closed : shutdown -> cancel active job + teardown worker -> run_job(cancelled) + ack shutdown
```

- **Strict Envelope Validation**:
  - Request: `{"v": 2, "id": PosInt, "op": "hello" | "run_job" | "cancel_job" | "shutdown", "body": Object}`.
  - `id` strictly monotonic: `req.id > last_seen_id_` (`last_seen_id_` initialized to `0`), else reply `ok: false, code: "invalid_value", pointer: "/id"` (without advancing `last_seen_id_` past corrupt max, or rejecting non-increasing `id`).
  - `hello`:
    - Request `body`: `{"client": NonEmptyStr, "max_frame": PosInt, "abi_id": NonEmptyStr}` (`kMinNegotiatedFrameBytes <= max_frame <= kHardMaxFrameBytes`; `abi_id == sglang::contract_identity().at("shared_digest")`).
    - Response `result`: `{"engine_build_id": kPrologueBuildId, "abi_id": abi_id, "supported_ops": ["hello", "run_job", "cancel_job", "shutdown"], "max_frame": negotiated_max_frame}`.
  - `run_job`:
    - Dispatched by `body.kind`:
      - `"simulate"`: `{job_id, template_library_dir, task, worker_socket, cost_mode: "modeled"|"nominal"|"execution_inputs", costs_path?, nominal_work_ns?, execution_inputs_path?, limits: {deadline_mono_ns?, max_same_ns_events=1_000_000, storage_bytes?, poll_margins=true}, outputs: {result_path?, trace_path?, gaps_path?}}`.
      - `"expand_action"`: `{job_id, template_library_path, definitions_dir?, action, condition, parameters, state_inputs, work, resources?, environment?, outputs: {graph_path?}}`.
    - When `outputs.result_path` (or `outputs.graph_path`) is omitted, the result payload is returned inline inside `response.result` (subject to `negotiated_max_frame_`), enabling pure in-memory zero-disk operation under `--storage-bytes 0`.
  - **Single-Threaded `poll()` Multiplexing for `cancel_job` & `shutdown`**:
    - While `RunningJob` is active, `ControlPeer::recv_worker_frame` polls `{ {worker_fd, POLLIN}, {mgmt_fd, POLLIN} }` simultaneously, and `Session::step` also non-blockingly checks `mgmt_fd` (`poll(..., timeout=0)`) every `64` microsteps.
    - When `mgmt_fd` is readable mid-job:
      - `cancel_job`: validate `body.job_id == active_job_id` (else reply `ErrorCode::invalid_reference`); invoke `timeline.cancel_all()` (revoking all active `LeaseId`s and readiness callbacks and bumping generation), execute bounded `worker_peer.reset(next_epoch)` (escalating to `teardown("cancelled")` on failure/timeout), flush partial streaming trace if `trace_path` was active (`complete: false`, never appending `{"kind":"end"}`), unlink uncommitted `.tmp` files, reply `ok: true` to `cancel_job`, and return `ok: false, error: {code: "cancelled", partial_outputs: {...}}` for the `run_job` request.
      - `shutdown`: cancel active job as above, send `teardown("shutdown")` on `worker.sock`, send `run_job` `cancelled` response, send `shutdown` `ok: true` response, close sockets, and exit `0`.
  - **`--storage-bytes` & Streaming `O(1)` Writers (`core/contracts/publication.hpp`)**:
    - `effective_storage_bytes = min(daemon_storage_bytes, job_limits.storage_bytes)` (when either/both specified).
    - `StorageAllowance` tracks cumulative bytes written across all job output files (`result_path`, `trace_path`, `gaps_path`, `graph_path`).
    - If `effective_storage_bytes == 0` and **any** persistent output path is requested, `ResidentEngine` fails **before creating any `.tmp` file** with `ErrorCode::allowance_exhausted`.
    - `ExecutionTrace` streams JSONL records directly through a 64 KiB `BudgetedLineWriter` (charging `StorageAllowance` before each `write()` syscall) with bounded `ContextValues` (`4096` entries / `8 MiB` per generation, retiring via `context_retire`), holding $O(1)$ trace memory regardless of simulation length.

### 2.3 Worker Channel v2 (`C++ Engine <-> Python SGLang Control Broker`)

- **Frame Schema**:
  `{"v": 2, "job_id": NonEmptyStr, "world_epoch": NonNegInt, "turn": NonNegInt, "kind": NonEmptyStr, "body": Object}`
- **Typed `unit` & `call_id` Rules**:
  - `Unit` is strictly `{"type": "unit", "value": null}` (both C++ `is_unit_payload` and Python `UnitPayload` reject bare `null` or `{}` where `Unit` is specified).
  - Every rank call carries `"call_id": [world_epoch, rank, seq]` (`seq` starts at `0` per `(world_epoch, rank)` and increments by `1` per call); Engine responses echo the exact `"call_id"` and reject out-of-epoch, duplicate, or out-of-order `seq` with `ErrorCode::conflict` / `ErrorCode::invalid_value`.
- **Engine <-> Broker Turn State Machine**:

| Direction | `kind` (`sglang_contract.json`) | `body` Contract & State Transition |
| :--- | :--- | :--- |
| Engine $\to$ Broker | `"hello"` (`world_epoch=0, turn=0`) | `{"abi_id": str, "engine_build_id": str, "max_frame": u32}` |
| Broker $\to$ Engine | `"hello"` (`world_epoch=0, turn=0`) | `{"abi_id": str, "max_frame": u32}` $\to$ connection enters `Ready(epoch=0)`. |
| Engine $\to$ Broker | `"advance"` (`world_epoch=E, turn=T`) | `{"now_ns": NonNegInt, "world_config": Object \| Unit, "workload": Object \| Unit, "responses": [{"call_id": [E,r,s], "result": val}, ...], "woken_ranks": [int, ...]}`. (`world_config` supplied on initial world creation; `workload` supplied on `turn == 0` of each epoch; both `Unit` on subsequent turns). |
| Broker $\to$ Engine | `"reply"` (`world_epoch=E, turn=T`) | `{"calls": [{"call_id": [E,r,s], "op": RankCallOp, "body": Object}, ...], "state": "waiting" \| "quiescent"}`. |
| Engine $\to$ Broker | `"await_progress"` (`world_epoch=E, turn=T+1`) | Sent **iff** previous `"reply"` reported `"state": "waiting"`. `{"now_ns": unchanged_now_ns, "responses": [...]}`. **Virtual clock `now_ns` MUST NOT advance.** Bounded by job `deadline_mono_ns` (`ErrorCode::control_timeout`). |
| Engine $\to$ Broker | `"reset"` (`world_epoch=E, turn=T`) | `{"next_epoch": E + 1}`. Broker scrubs all rank scheduler queues, req-to-token tables, radix caches, KV allocators, PD transfer state, ticket maps, and per-rank `seq`, asserting clean quiescent invariants. |
| Broker $\to$ Engine | `"reset"` (`world_epoch=E+1, turn=0`) | `{"world_epoch": E + 1, "ok": true}` $\to$ reusable for next compatible `simulate` job at `turn = 0`! If `reset` fails or times out, Engine escalates to `"teardown"` and returns `ErrorCode::control_reset_failed`. |
| Engine $\to$ Broker | `"teardown"` | `{"reason": str}` $\to$ Broker stops worker processes, replies `"teardown"` `{"ok": true}`, closes `worker.sock`. Failure/timeout $\to$ `ErrorCode::control_teardown_failed`. |

- **Rank Call Dispatch (`ipc.worker_opcodes` `role == "rank_call"`, all 18 ops)**:
  - `resource`: `{"call": ResourceOp, "operation": str | Unit, "args": Object}` validated against the exact 20 `(op, operation, resource_kind)` entries in `sglang_contract.json` (`operation` is `Unit` iff `sglang_contract.json` declares `"operation": null`; `args.resource_kind` disambiguates the 4 `"capacity"` kinds).
  - `transport.post`: `{"channel": str, "sender": int, "receiver": int, "sequence": int, "payload": JsonValue}` $\to$ returns `{"ticket": NonNegInt}`.
  - `transport.wait`: `{"ticket": NonNegInt}` $\to$ parks caller until `CommunicationLinks` delivers matching ticket, returning `{"payload": JsonValue}`.
  - `collective`: `{"channel": str, "operation": CollectiveOp, "members": list[int], "required": list[int], "payload": JsonValue}` validated against all 14 ops in `collective_payload_consistency`.
  - `action`, `action_values`, `clock`, `completed`, `completion_notice`, `describe`, `idle`, `input`, `observed_completion`, `protocol`, `read_result`, `ready`, `stopped`, `wake`: strict `JsonCursor` / `parse_as` schemas using `Unit` (`{"type":"unit","value":null}`) for all void returns (`action_values`, `completion_notice`, `describe`, `idle`, `protocol`, `stopped`, `wake`).

---

## 3. Subsystem 3: Explicit Resource State Machines & Causal Hazard Kernel (`§2.3`)

### 3.1 `KvPool` (`core/serving/resources/kv_pool.hpp/.cpp`)

```cpp
enum class KvPageState : std::uint8_t { FreeOrdered, FreeDeferred, Owned, Cached };
enum class KvReleasePolicy : std::uint8_t { Prepend, DeferredSorted };

struct KvPageSlot {
    KvPageState state{KvPageState::FreeOrdered};
    std::uint32_t owner_slot{kUnownedSlot};
    std::uint32_t prefix_node{kNoPrefixNode};
    std::uint32_t lock_refs{0};
    std::uint64_t generation{1};
};

struct KvAllocationPlan {
    std::size_t need{0};
    std::uint32_t owner_slot{0};
    bool requires_flush{false};
};
```

- **Complexity & Conservation Invariants**:
  - Flat `std::vector<KvPageSlot> pages_(capacity)`, `std::deque<std::size_t> ordered_free_`, `std::vector<std::size_t> deferred_free_`, and $O(1)$ counters `ordered_count_ + deferred_count_ + owned_count_ + cached_count_ == capacity_`.
  - **Transactional Two-Phase Allocation**:
    1. `Result<KvAllocationPlan> plan_allocate(std::size_t need, std::uint32_t owner_slot) const noexcept`:
       - Checks `need <= ordered_count_ + deferred_count_` without mutating any container or slot.
       - If `need > ordered_count_ + deferred_count_`, returns `ErrorCode::conflict` ("insufficient free KV pages")—**leaving `ordered_free_` and `deferred_free_` 100% untouched**.
       - Sets `requires_flush = (need > ordered_count_)`.
    2. `Result<std::vector<std::size_t>> commit_allocate(const KvAllocationPlan & plan)`:
       - If `plan.requires_flush`, runs `flush()` first (`ordered_free_` $\leftarrow$ sorted merge of `ordered_free_` $\cup$ `deferred_free_`, clearing `deferred_free_` and setting merged slots to `FreeOrdered`).
       - Pops `plan.need` pages from front of `ordered_free_`, transitions each to `{Owned, plan.owner_slot, kNoPrefixNode, lock_refs=1, generation+1}`.
  - **Golden Vector Verification (`Mandate §2.3.1`)**:
    - State `ordered = [4]`, `deferred = [2, 8]` under `DeferredSorted`:
      - `plan_allocate(4)` $\to$ returns `ErrorCode::conflict`; `ordered == [4]` and `deferred == [2, 8]` unchanged.
      - `plan_allocate(2)` + `commit_allocate` $\to$ flushes & sorts `[2, 4, 8]`, returns `[2, 4]`, leaving `ordered == [8]`, `deferred == []`.
  - **Release Validation**: Pre-scans the entire release batch before mutating any page; rejects out-of-range page index (`invalid_reference`), `state == FreeOrdered || state == FreeDeferred` (`conflict` double-free), wrong `owner_slot`, or pinned `lock_refs` (`conflict`). Under `Prepend`, released pages push onto `ordered_free_` (`FreeOrdered`); under `DeferredSorted`, append onto `deferred_free_` (`FreeDeferred`). Explicit `flush()` merges and sorts `deferred_free_` into `ordered_free_` on `pages.sort` / `pages.flush`.

### 3.2 `PrefixIndex` & `SlotPool`

- **`PrefixIndex` (`core/serving/resources/prefix_index.hpp/.cpp`)**:
  - Radix tree keyed by page-aligned token chunks (`tokens.size() % page_size_ == 0`). Each node holds `pages: std::vector<KvPageRef{page, generation}>`, `lock_refs: std::int64_t >= 0`, `last_access_tick: std::uint64_t`.
  - `lock(node)` / `unlock(node)` walks `node -> root` updating `lock_refs` with checked arithmetic (`unlock` at `0` $\to$ `ErrorCode::conflict`).
  - `split_node(node, split_tokens)` requires `0 < split_tokens < edge_tokens && split_tokens % page_size_ == 0`, splits `pages` cleanly at `split_tokens / page_size_`, copies `lock_refs` and `last_access_tick` to the upper parent fragment, and reports `(split_prefix_tokens, split_suffix_tokens)`.
  - `evict(eviction_tokens)` selects childless non-root leaves with **`lock_refs == 0`** in deterministic `(last_access_tick, node_id)` order, transitions their `Cached` pages back to `KvPool`, and cascades newly exposed unlocked parent leaves.
- **`SlotPool` (`core/serving/resources/slot_pool.hpp/.cpp`)**:
  - `enum class SlotState : std::uint8_t { Free, Reserved, Bound };` with monotonic per-slot `uint64_t generation`.
  - Enforces legal state transitions (`Free -> Reserved | Bound`, `Reserved -> Bound | Free`, `Bound -> Free`) and per-slot state-field generations (`state_slots.{declare,allocate,bind,release,available}`); any invalid state or stale generation returns `ErrorCode::conflict` / `ErrorCode::invalid_reference` with zero mutation.

### 3.3 `GraphDependencies` & `CommunicationLinks`

- **`GraphDependencies` (`core/serving/execution/dependencies.hpp/.cpp`)**:
  - Hazard table keyed by physical resource domain (`KvLayerKey{pool_id, physical_page, layer}` and `SlotFieldKey{pool_id, physical_slot, field_id}`):
    - `Read` adds `RAW` edge `last_writer.finish -> read.start` and appends `Timeline::LeaseId(read.finish)` to `active_readers` (no `Read -> Read` edge).
    - `Write` adds `WAR` edges `r.finish -> write.start` for all `r` in `active_readers` (releasing reader leases and clearing `active_readers`), or `WAW` edge `last_writer.finish -> write.start` when `active_readers` is empty, then replaces `last_writer` with `Timeline::LeaseId(write.finish)` (releasing prior writer lease).
    - **In-Flight Device Safety Across Logical Pool Free**: Logical `KvPool::release` / `SlotPool::free` **never** clears `GraphDependencies` entries for that physical page/slot; an immediate reallocation to a new request automatically inherits `WAR`/`WAW` ordering behind any still-in-flight device kernel touching that page/slot.
- **`CommunicationLinks` (`core/serving/execution/communication.hpp/.cpp`)**:
  - Exact 5-tuple matching key: `CommKey{world_id, world_epoch, channel, sequence, operation}`.
  - Enforces `sglang::payload_rule(operation)` (`uniform`, `split`, `expert`, `p2p`) across all `members` / `(sender, receiver)` endpoints; mismatched operation, epoch, member list, or tensor/split byte geometry returns `ErrorCode::conflict`.

---

## 4. Subsystem 4: `LeaseId` Slot Lifecycle & Same-Nanosecond Fixed-Point Timeline (`§2.4`)

### 4.1 `LeaseId` & Scalar Completed Lane Frontiers (`core/serving/execution/timeline.hpp/.cpp`)

```cpp
enum class LeaseOwnerKind : std::uint8_t {
    ActionToken = 1,
    StateHazard = 2,
    Communication = 3,
    SignalNotification = 4,
    SerialLane = 5,
    StreamQueue = 6,
};

struct LeaseId {
    std::uint32_t slot{0};
    std::uint32_t generation{0};
    LeaseOwnerKind owner_kind{LeaseOwnerKind::ActionToken};
    std::uint64_t owner_key{0};
    auto operator<=>(const LeaseId &) const = default;
};

struct CompletedFrontier {
    std::int64_t completed_ns{0};
    std::uint64_t trace_event_id{0};
};
```

- **Exact Slot Retirement Rule**:
  - Each `EventSlot` tracks `state` (`Pending`, `Ready`, `Completed`, `Retired`), `generation` (`uint32_t >= 1`), `queue_refs` (`0` or `1`), and `active_leases` (`uint32_t`).
  - `try_retire(slot)` runs whenever `complete_slot`, `pop_ready`, or `release_lease` decrements a reference:
    ```cpp
    if (slot_ref.state == EventState::Completed && slot_ref.queue_refs == 0 && slot_ref.active_leases == 0) {
        slot_ref.outgoing.clear();
        slot_ref.callbacks.clear();
        slot_ref.state = EventState::Retired;
        ++slot_ref.generation; // invalidates any forged/stale LeaseId
        free_slots_.push_back(slot);
    }
    ```
  - **Why `tails_` Holds Zero Lease on Completed Events (`Mandate §2.4.1`)**:
    - While serial lane $r$'s latest event $e$ is still `Pending`/`Ready`, `lane_active_tail_[r]` holds a `SerialLane` `LeaseId` on $e$.
    - The instant $e$ transitions to `Completed` at `now_ns_`, `Timeline` **releases `lane_active_tail_[r]`** and writes `lane_completed_tail_[r] = CompletedFrontier{now_ns_, e.trace_event_id}` (16 bytes of scalars, zero `EventSlot` pin!).
    - Likewise, `stream_last_completed_[stream]` stores `CompletedFrontier` so `StreamSynchronization` (`verification/structure/stream_queues.py`) receives exact `{"kind": "edge", "relation": "signal", "source": frontier.trace_event_id, ...}` records while `slots_` memory stays strictly $O(\text{in-flight events})$.
  - **Immediate Cancellation Revocation**: `Timeline::cancel_all()` clears `future_heap_`, `same_ns_queue_`, `lane_active_tail_`, readiness callbacks, and increments `generation` on every non-retired slot so any subsequent access with an old `LeaseId` deterministically returns `ErrorCode::invalid_reference`.

### 4.2 Multi-Event Same-Nanosecond Fixed-Point Loop & Shared `max_same_ns_events`

```cpp
enum class MicrostepStage : std::uint8_t {
    ArrivalIngress = 0,
    BoundaryActivation = 1,
    WorkCompletion = 2,
    TransportDelivery = 3,
    SignalPublication = 4,
    ControlWakeup = 5,
};

struct DeterministicOrderKey {
    MicrostepStage stage{MicrostepStage::WorkCompletion};
    std::uint8_t event_kind{0};
    std::uint64_t world_epoch{0};
    std::int64_t actor_rank{0};
    std::uint64_t action_seq{0};
    std::uint32_t lane_order{0};
    std::uint64_t trace_event_id{0};
    auto operator<=>(const DeterministicOrderKey &) const = default;
};
```

- **Fixed-Point Drain Algorithm at Timestamp $t = \text{now\_ns\_}$**:
  1. Promote all `future_heap_` entries with `earliest_ns == now_ns_` (and `unresolved_preds == 0`) into `same_ns_queue_` (min-heap on `DeterministicOrderKey`).
  2. While `!same_ns_queue_.empty()`:
     - Check `if (same_ns_consumed_ >= max_same_ns_events_)` $\to$ return `StalledDiagnostic{now_ns_, same_ns_consumed_, max_same_ns_events_, snapshot_frontier()}` (`ErrorCode::stalled`).
     - Pop minimum `order_key` event $u$, increment `++same_ns_consumed_`, mark `Completed` at `now_ns_`, fire registered readiness callbacks (arrival/signal/transport/wakeup), and relax outgoing edges `(u -> v, delay_ns)`:
       - `v.earliest_ns = std::max(v.earliest_ns, checked_add_ns(now_ns_, delay_ns))` (overflow $\to$ `ErrorCode::overflow`).
       - Decrement `v.unresolved_preds`; when `0`, push `v` into `same_ns_queue_` if `v.earliest_ns == now_ns_` else into `future_heap_`.
     - Run `try_retire(u)`.
  3. **Shared Budget Across Broker Turns**: `same_ns_consumed_` is **never** reset on `drain_current_ns()` entry or exit; it resets to `0` **only** inside `advance_clock_to(t_next)` when `t_next > now_ns_`. Consequently, a 0-ns Broker ping-pong loop (`advance` $\leftrightarrow$ `reply` with 0-ns actions/wakes at constant $t$) exhausts `max_same_ns_events_` (default `1,000,000`) and terminates deterministically with `ErrorCode::stalled`!

---

## 5. Subsystem 5: Unified Signed `margin_ns` & Tagged `EvidenceGap` (`§2.5`)

### 5.1 Unified Signed `margin_ns` (`core/serving/poll_margins.hpp/.cpp`)

- **Signed Margin Definition**:
  $$\text{margin\_ns} = \text{checked\_sub\_ns}(t_{\text{poll}}, t_{\text{ready}})$$
  tracked per `(instance_or_rank, SignalGate ∈ {input, completed, pd_ready})`:
  - `mode == "all"` on target set $S$: $t_{\text{ready}}(S, \text{all}) = \max_{m \in S} t_{\text{ready}}(m)$; visible as hit at $t_{\text{poll}}$ iff **every** $m \in S$ committed in the current or an earlier fixed-point microstep prior to the poll (`margin_ns >= 0`, `exact_ties += (margin_ns == 0)`).
  - `mode == "any"` on target set $S$ (including `input` arrival queue): $t_{\text{ready}}(S, \text{any}) = \min_{m \in S} t_{\text{ready}}(m)$; visible as hit at $t_{\text{poll}}$ iff **at least one** $m \in S$ committed in the current or an earlier fixed-point microstep prior to the poll (`margin_ns >= 0`, `exact_ties += (margin_ns == 0)`).
- **$O(1)$-Space-Per-Target Deferred Miss Resolution**:
  - When a poll misses at $t_{\text{poll}}$ because target key $K$ (`(gate, mode, canonical_targets)`) has not yet reached readiness, $t_{\text{ready}}(K) > t_{\text{poll}}$ will occur in the future (or never, if the job ends first).
  - Because `Timeline::now_ns()` is monotonically non-decreasing, for all miss polls $t_{\text{poll},1} \le \dots \le t_{\text{poll},k}$ on $K$:
    $$\max_{1 \le i \le k} (t_{\text{poll},i} - t_{\text{ready}}(K)) = t_{\text{poll},k} - t_{\text{ready}}(K).$$
  - `PollMarginTracker` therefore stores only `PendingMiss{latest_poll_ns: int64_t, remaining_members: uint32_t}` per active missed key $K$ ($O(\text{active targets})$ memory even under millions of spin-polls!). When $K$ commits at $t_{\text{ready}}(K) > \text{latest\_poll\_ns}$, `miss_max_negative` updates with `checked_sub_ns(latest_poll_ns, t_ready)`. (If $K$ commits in a *later Broker turn at the same timestamp* $t_{\text{ready}} == t_{\text{poll}}$, it was causally unready at poll time: recorded in `same_ns_unready_polls`, never counted as a hit in `ready_min_nonnegative`).
- **Summary Telemetry Schema (`result.json["poll_margins"]`)**:
  - Per gate (`input`, `completed`, `pd_ready`): `poll_count`, `hit_count`, `miss_count`, `exact_ties`, `ready_min_nonnegative: int | null`, `miss_max_negative: int | null`, `max_pending_at_poll`, `last_pending_at_poll`, `terminal_pending_count` (captured via `Session::snapshot_terminal_metrics()` **before** `Session`/`Timeline` cleanup).
  - When `limits.poll_margins == false`, `Session` uses `[[no_unique_address]] NullPollRecorder` (zero allocations, zero hash lookups) and emits `"poll_margins": null`.

### 5.2 Tagged `EvidenceGap` & Pre-Stage-5 Cost Rule (`core/contracts/serving.hpp`)

- **`StructuralGap` (`kind == "structural"`)**:
  Emitted on `SelectionGap` (`no_declared_candidates`, `unmatched_conditions`, `ambiguous_template`, `unauthorized_rebinding`, `unproven_template`):
  `{ "kind": "structural", "action_id": str, "reason": str, "abi_id": str, "action_kind": str, "branch_tag_hint": str | null, "role": str, "topology": Object, "member_lengths_vector": list, "page_table_geometry": Object | null, "mask_kind": str | null, "state_summary": Object }`.
  **Strict Type Invariant**: `StructuralGap` has **no** `work_key` or `primitive_signature` fields; both C++ and Python parsers reject them.
- **Pre-Stage-5 Cost Behavior (`Blueprint §7.5 L968` & `Mandate §2.5.2`)**:
  - `cost_mode == "modeled"`: Missing or out-of-range cost intervals fail via `CostModelBridge` (`ErrorCode::cost_gap` or `ErrorCode::outside_sample_ranges`), writing the existing Stage 2/3 cost-gap payload to `cost-gap.json` for `CostRequirements.gap()` and **never** emitting a fabricated `{"kind": "cost", ...}` record with dummy `work_key` / `primitive_signature`.
  - `cost_mode == "nominal"`: Graph instantiation proceeds with fixed `nominal_work_ns` (default `1 ns`) whenever templates instantiate, recording `unmodeled_work_intervals` in the summary without fabricating `CostGap` records; template misses still emit `StructuralGap`.

---

## 6. Ordered Execution Waves & Tasks

### Wave 1: Cleanroom Contracts, `CoarseGraph` Accessors & Narrow `CostModelBridge`

**Files:**
- Modify: `src/engine/core/contracts/diagnostic.hpp`, `src/engine/core/contracts/serving.{hpp,cpp}`, `src/engine/core/graph/graph.{hpp,cpp}` (+ 5 read-only `.field()` sites in `projection.cpp`, `entries.cpp`, `production.cpp`, `adapters/sglang/templates.cpp`, `work_costs.cpp`, `work_features.hpp`, `stage1_contracts.cpp`, `stage2_templates.cpp`), `src/engine/adapters/sglang/actions.cpp`
- Create: `src/engine/core/contracts/context_values.{hpp,cpp}`, `src/engine/core/contracts/publication.{hpp,cpp}`, `src/engine/core/performance/cost_bridge.{hpp,cpp}`
- Modify: `src/python/prologue/common/{diagnostic,sglang_contract}.py`

**Interfaces:**
- `ErrorCode` additions (`invalid_schema`, `cancelled`, `stalled`, `frame_too_large`, `allowance_exhausted`, `control_reset_failed`, `control_teardown_failed`, `control_timeout`, `template_gap`, `cost_gap`, `outside_sample_ranges`, `incomplete_evidence`) in lockstep across C++ and Python (`sizeof(Diagnostic) == 8` preserved).
- `ContextValues` (`StructuredValue` interner/decoder with `4096` / `8 MiB` generation bounds), `StorageAllowance` & `BudgetedPublication`, `CostModelBridge`, `StructuralGap`, `PollMarginSummary`.

- [ ] **Step 1.1**: Extend `ErrorCode` in `diagnostic.hpp` and `common/diagnostic.py` without altering any existing Stage 1/2 error-code emissions; verify `static_assert(sizeof(Diagnostic) == 8)`.
- [ ] **Step 1.2**: Convert `CoarseGraph`'s 6 `const T&` members to `const & noexcept` accessors (`const && = delete`), add `sizeof` and `std::movable` `static_assert`s, and update `graph/`, `templates/`, `adapters/`, `performance/`, and Stage 1/2 C++ test call sites; remove `without_fields(action.work, {"preparation"})` in `adapters/sglang/actions.cpp`.
- [ ] **Step 1.3**: Implement cleanroom `core/contracts/context_values.{hpp,cpp}`, `core/contracts/publication.{hpp,cpp}` (`StorageAllowance` pre-`.tmp` zero-write enforcement), `core/contracts/serving.{hpp,cpp}` (`UnitValue`, `CallId`, `StructuralGap`, Management/Worker envelopes), and `core/performance/cost_bridge.{hpp,cpp}`; expose `management_opcodes`, `worker_opcodes`, and `resource_calls` lookup tables on `SGLangContract` in `common/sglang_contract.py` and `adapters/sglang/contract.{hpp,cpp}`.

### Wave 2: Resource State Machines, `LeaseId` Fixed-Point Timeline & `PollMarginTracker`

**Files:**
- Modify: `src/engine/core/serving/resources/{kv_pool,prefix_index,slot_pool,service}.{hpp,cpp}`
- Modify: `src/engine/core/serving/execution/{timeline,dependencies,communication,timing,observer}.{hpp,cpp}`
- Create: `src/engine/core/serving/poll_margins.{hpp,cpp}`
- Create: `src/engine/tests/stage3_timeline.cpp`

**Interfaces:**
- `KvPool` (`plan_allocate` / `commit_allocate` / `release_pages` / `flush`), `PrefixIndex`, `SlotPool`, `GraphDependencies`, `CommunicationLinks` (`CommKey` 5-tuple), `Timeline` (`LeaseId`, `CompletedFrontier`, `drain_current_ns`, `advance_clock_to`, `cancel_all`, `replay`), `PollMarginTracker` + `NullPollRecorder`.

- [ ] **Step 2.1**: Rewrite `KvPool`, `PrefixIndex`, `SlotPool`, and `ResourceService` in cleanroom C++23 (`Result<T>`, zero exceptions, $O(\text{pages})$ flat storage, 2-phase transactional `KvPool` allocation with `Prepend` and `DeferredSorted` merge-on-demand).
- [ ] **Step 2.2**: Rewrite `Timeline` with `LeaseId{slot, generation, owner_kind, owner_key}`, `CompletedFrontier` scalar lane/stream tails (`tails_` holds zero lease on completed events), 7-key `DeterministicOrderKey` same-nanosecond fixed-point microstep loop, shared per-$t$ `max_same_ns_events` budget, `cancel_all()`, and cleanroom `Timeline::replay` (`Result<std::vector<std::int64_t>>` for Stage 4 compatibility).
- [ ] **Step 2.3**: Rewrite `GraphDependencies` (RAW/WAR/WAW preserving in-flight hazards across logical pool release) and `CommunicationLinks` (5-tuple `CommKey` + 14-op payload rule validation), implement `PollMarginTracker` ($O(1)$-per-target deferred miss resolution + pre-cleanup `terminal_pending_count`), and implement `tests/stage3_timeline.cpp` covering PBTs 1–4.

### Wave 3: UDS v2 `ControlPeer`, Resident Engine, Cleanroom `serving/` & `tools/`

**Files:**
- Modify: `src/engine/core/serving/controller/{control_peer,native,delivery,cpu_messages}.{hpp,cpp}`
- Modify: `src/engine/core/serving/{execution_inputs,service_times,session,sglang_session,action_graphs}.{hpp,cpp}`
- Create: `src/engine/core/serving/{action_expansion,resident_engine}.{hpp,cpp}`
- Modify: `src/engine/tools/{main,commands,serving,execution_trace,local_graphs}.{hpp,cpp}`, `src/engine/CMakeLists.txt`
- Delete: `src/engine/core/legacy/serving_io.cpp`, `src/engine/core/legacy/context_values.hpp`
- Create: `src/engine/tests/stage3_resident.cpp`

- [ ] **Step 3.1**: Implement binary-framed UDS v2 `ControlPeer` (`AF_UNIX`/`SOCK_STREAM`, `0700` `lstat`, `SO_PEERCRED`, `poll()`, `EINTR`/short-IO loops, pre-alloc `max_frame <= 8 MiB` check, `MSG_NOSIGNAL`) and Worker Channel v2 controller (`NativeController`: `hello`, `advance`, `await_progress` zero-clock-advance invariant, `[world_epoch, rank, seq]`, `reset(next_epoch)` reuse, `teardown` escalation).
- [ ] **Step 3.2**: Migrate `execution_inputs`, `service_times` (`CostModelBridge` + `modeled`/`nominal`/`execution_inputs`), `session`, `sglang_session`, `action_expansion`, and `resident_engine` (`hello`, `run_job(simulate | expand_action)`, `poll({worker_fd, mgmt_fd})` mid-job `cancel_job` & `shutdown`, `LoadedProgram` cache, `--storage-bytes` enforcement).
- [ ] **Step 3.3**: Cleanroom-migrate `tools/{main,commands,serving,execution_trace,local_graphs}.cpp`, delete `serve-batch`, `core/legacy/serving_io.cpp`, and `core/legacy/context_values.hpp`, split `prologue_performance` / `prologue_serving` in `src/engine/CMakeLists.txt`, enroll all of `core/serving/**` and `tools/**` in `header_audit.cmake`, and build `stage3_resident_consumer` (including PBT-5).

### Wave 4: Python Control Broker v2, Unified Host `EngineClient` & $O(T)$ History Removal

**Files:**
- Modify: `src/python/prologue/common/control_peer.py`
- Modify: `src/python/prologue/integrations/frameworks/sglang/control/{entry,workers,broker,flow,scheduler,resources,pd,pipeline_signals,requests}.py`
- Modify: `src/python/prologue/integrations/frameworks/sglang/shared/{selection,calls,batches,configuration,metadata_calls}.py`
- Modify: `src/python/prologue/integrations/frameworks/sglang/{acquisition/recipes/scheduler.py,observation/scheduler_samples.py}`
- Modify: `src/python/prologue/host/workflow/{prediction,exploration,targets,options}.py`, `src/python/prologue/host/cli/commands/predict.py`, `src/python/prologue/verification/{autonomous/autonomous.py,structure/structure.py}`
- Delete: `example/coarse_graph/benchmark_speedup.py`, `example/coarse_graph/benchmark_stage2.py`

- [ ] **Step 4.1**: Upgrade `prologue/common/control_peer.py` to binary-framed UDS v2 (`0700` `lstat`, `SO_PEERCRED`, 4B BE `u32`, `EINTR`/short-IO loops, pre-alloc `max_frame` check); remove stdio pipe fallback and `--batch` from `sglang/control/entry.py` and `workers.py`.
- [ ] **Step 4.2**: Upgrade `sglang/control/{workers,broker,flow,scheduler,resources,pd,pipeline_signals,requests}.py` to Worker Channel v2 (`hello`, `advance`, `await_progress`, `reset(next_epoch)` full scheduler/KV/slot/PD/ticket reset + quiescent assertions, `teardown`, `[world_epoch, rank, seq]`, `Unit` payloads, 20 `resource_calls` + 14 `collective` ops).
- [ ] **Step 4.3**: Strip $O(T)$ `preparation`/`replay` payloads across `control/flow.py`, `shared/{selection,calls,batches}.py`, `acquisition/recipes/scheduler.py`, and `observation/scheduler_samples.py` (raising explicit `EvidenceGap("requires_direct_state_probe")` on stateful replay-only cuts); strip `from __future__ import annotations` from all touched Stage 3 Python modules.
- [ ] **Step 4.4**: Replace `PredictionProcess` and `PredictionSession` in `host/workflow/prediction.py` with unified `EngineClient` + `PredictionRun` speaking Management Channel v2 (with Docker non-root `--user` alignment, warm `reset(next_epoch)` reuse across compatible targets in `ExplorationTask`, and `template-gap.json` / `cost-gap.json` compatibility for `Replenishment`), update callers (`predict.py`, `targets.py`, `exploration.py`, `autonomous.py`, `structure.py`), and delete `example/coarse_graph/benchmark_{speedup,stage2}.py`.

### Wave 5: Stage 1–3 CTest Cutover, `self-check` Registration & Dual-Python Verification

**Files:**
- Create: `src/engine/tests/stage3.py`
- Modify: `src/engine/tests/stage1.py`, `src/engine/tests/stage2.py`, `src/python/prologue/host/cli/self_check.py`, `src/engine/CMakeLists.txt`

- [ ] **Step 5.1**: Update `stage1.py` (`serving_fixture`) and `stage2.py` (`pipeline_configure`, `serving_cost_gap`) from v1 line-delimited UDS + `serve-batch` to UDS v2 resident Management + Worker channels.
- [ ] **Step 5.2**: Author `src/engine/tests/stage3.py` (`resident_jobs` and `timeline_and_gaps` suites), register `stage3_resident_jobs` and `stage3_timeline_and_gaps` in `src/engine/CMakeLists.txt` and `prologue/host/cli/self_check.py` (7 total suites).
- [ ] **Step 5.3**: Run full clean builds, `header_audit.cmake`, 7/7 CTests (`< 1.65 s` target), `PROLOGUE_PBT_SEED` deterministic replay checks, and `prologue-cli self-check` (`< 5.0 s`) on **both** `/usr/bin/python3` (3.12.3) and `/opt/py311/bin/python3` (3.11.15), plus full `review-contract.md` `D1–D9` / `L1–L8` / Modern Code Paradigm v2.0 self-audit.

---

## 7. Verification Strategy: Seeded PBTs, Test Vectors & `< 1.65 s` Gate (`§2.6`)

### 7.1 Five Constructive Zero-Dependency PBTs (`tests/pbt_seed.hpp`, `PROLOGUE_PBT_SEED`)

Every PBT logs `PROLOGUE_PBT_SEED=<hex>` on failure for deterministic single-seed reproduction and checks against an **independent reference oracle** (never mirroring production logic):

1. **PBT-1 (`KvPool` + `PrefixIndex` + `SlotPool` Conservation & Transactionality, 250 seeds)**:
   - *Generator*: Constructive command sequences mixing valid `plan_allocate`/`commit_allocate`, `Prepend` & `DeferredSorted` releases, `flush`, radix `insert`/`match`/`split`/`lock`/`evict`, slot `reserve`/`bind`/`free`, plus injected over-capacity allocations, double-frees, and locked-prefix evictions.
   - *Independent Oracle*: Naive per-page state array + brute-force token-prefix map checking exact page conservation `ordered + deferred + owned + cached == capacity`, zero state mutation on any failed `plan_allocate` or invalid release, and zero eviction of `lock_refs > 0` prefix nodes.
2. **PBT-2 (`GraphDependencies` RAW/WAR/WAW & Logical-Release Device Safety, 200 seeds)**:
   - *Generator*: Multi-stream action sequences reading/writing overlapping KV `(page, layer)` and slot `(slot, field)` coordinates interleaved with logical `KvPool::release` + immediate reallocation to new requests.
   - *Independent Oracle*: Pairwise chronological conflict graph verifying that every conflicting `(op_i, op_j)` (`i < j`, at least one write, same physical coordinate) satisfies `start_ns(j) >= finish_ns(i)` and is reachable in the emitted causal DAG even across logical pool free/realloc, while pure `(Read, Read)` pairs have zero spurious ordering edges.
3. **PBT-3 (`Timeline` Multi-Event Fixed-Point Determinism, `LeaseId` Zero-Leak & `stalled` Budget, 250 seeds)**:
   - *Generator*: Random multi-rank DAGs with mixed `0 ns` and positive durations, simultaneous arrivals/transports/signals at identical $t$, shuffled non-causal insertion orders, dynamic `LeaseId` acquire/release/cancel, and adversarial 0-ns loops.
   - *Independent Oracle*: Offline Bellman-Ford / topological longest-path solver $\tau(v) = \max_{(u,v)\in E}(\tau(u) + \Delta(u,v))$ verifying exact completion timestamps, identical trace event sequences across shuffled insertion permutations, `active_slots == 0` upon completion (`tails_` holds zero lease!), `ErrorCode::invalid_reference` on stale `LeaseId`, and `ErrorCode::stalled` at exact `max_same_ns_events`.
4. **PBT-4 (Unified Signed `margin_ns` Exactness Across `input`, `completed`, `pd_ready` & `all`/`any`, 250 seeds)**:
   - *Generator*: Random readiness timestamps across `input` arrivals, `completed` action tokens, and `pd_ready` notifications paired with non-blocking polls (`all` and `any` modes, including exact `t_poll == t_ready` before/after microstep commits, million-scale spin-miss bursts, and uncompleted targets at job end).
   - *Independent Oracle*: Offline exact timestamp matrix computing $\text{poll\_ns} - t_{\text{ready}}(\text{mode})$ per poll and asserting bit-identical `ready_min_nonnegative`, `miss_max_negative`, `exact_ties`, `poll_count`, `max_pending_at_poll`, and pre-cleanup `terminal_pending_count` while verifying bounded $O(\text{targets})$ tracker memory.
5. **PBT-5 (`ControlPeer` Adversarial Chunking & `ContextValues` Multi-Generation Round-Trip, 200 seeds)**:
   - *Generator*: Valid and boundary-sized frames (`1 B`, `4095 B`, `negotiated_max_frame`, `negotiated_max_frame + 1`) fragmented into random `[1..19]`-byte socket writes with `EINTR` injections, plus multi-generation `ContextValues` (`context_def`, `context_ref`, `context_retire` up to `4096` entries).
   - *Independent Oracle*: Exact frame sequence reconstruction oracle + deep-cloned JSON tree substitution oracle.

### 7.2 Mandatory Golden & Negative Test Vectors

- **Framing & Security**: `0755` socket parent directory $\to$ `invalid_value`; mocked mismatched `SO_PEERCRED` UID $\to$ `io` + immediate disconnect; `len == 0` $\to$ `invalid_value`; `len == max_frame + 1` $\to$ `frame_too_large` before allocation; outbound response `> max_frame` $\to$ structured `frame_too_large` response preserving Management stream sync; truncated 2-byte header EOF $\to$ `io` + job cancellation.
- **Management & Storage Budget**: Out-of-order `id` (`2` then `2` or `1`) $\to$ `invalid_value`; second `run_job` while active $\to$ `conflict`; mid-job `cancel_job` during `await_progress` $\to$ leases revoked + Broker `reset(next_epoch)` + `cancelled` + next `run_job` succeeds; `--storage-bytes 0` inline simulation $\to$ `ok: true` with `0` files/tempfiles created; `--storage-bytes 0` with `outputs.result_path` $\to$ `allowance_exhausted` before `.tmp` creation.
- **Worker & World Epoch Reuse**: 3 sequential `simulate` jobs over one resident Engine + Broker (`world_epoch` `1 -> 2 -> 3`) producing byte-identical semantic predictions to standalone cold runs; `state == "waiting"` reply $\to$ Engine sends `await_progress` with `now_ns` strictly unchanged; simulated `reset` failure $\to$ Engine sends `teardown` and reports `control_reset_failed`.
- **`KvPool` & Gaps**: Exact `[4] + [2, 8]` `DeferredSorted` vector (`need=4` atomic error leaving `[4]` & `[2, 8]` intact; `need=2` merging to `[2, 4, 8]` and returning `[2, 4]`); `StructuralGap` asserting absence of `work_key`/`primitive_signature`; `modeled` cost miss emitting `cost-gap.json` (`ErrorCode::cost_gap` / `outside_sample_ranges`) without fake physical `CostGap`; `nominal` `1 ns` run completing cleanly on instantiable templates; $O(T)$ `preparation` absence in `flow.py` / `selection.py` + `EvidenceGap("requires_direct_state_probe")` in `BatchOperands.bind`.

### 7.3 Dual-Python Build & Gate Commands (`< 1.65 s` Target, `< 2.0 s` Ceiling)

```bash
# 1. Python 3.12.3 build + header_audit + 7/7 CTests (< 1.65 s) + self-check (< 5.0 s)
cmake -B build -G Ninja -DPython3_EXECUTABLE=/usr/bin/python3
cmake --build build -j
/usr/bin/time -f "ctest_py312_sec=%e" ctest --test-dir build --output-on-failure -j8
PYTHONPATH=src/python /usr/bin/python3 -m prologue self-check --binary "$PWD/build/prologue"

# 2. Python 3.11.15 reconfigure + 7/7 CTests (< 1.65 s) + self-check (< 5.0 s)
cmake -B build-py311 -G Ninja -DPython3_EXECUTABLE=/opt/py311/bin/python3
cmake --build build-py311 -j
/usr/bin/time -f "ctest_py311_sec=%e" ctest --test-dir build-py311 --output-on-failure -j8
PYTHONPATH=src/python /opt/py311/bin/python3 -m prologue self-check --binary "$PWD/build-py311/prologue"

# 3. Frozen asset & paradigm audit checks
sha256sum src/shared/cost_families.json src/shared/sglang_contract.json
```

### 7.4 Self-Audit Matrix Against `review-contract.md` & `modern-code-paradigm` v2.0

| Gate | Enforcement in Plan |
| :--- | :--- |
| **`D1–D9` Defect Dimensions** | Checked arithmetic (`checked_add_ns`/`checked_sub_ns`), pre-alloc `8 MiB` frame cap, `SO_PEERCRED` + `0700` `lstat`, `EINTR`/short-IO/`MSG_NOSIGNAL`, `ExitStack` container/socket cleanup, zero `throw` in C++23 cleanroom modules, strict `LeaseId` generation checks. |
| **`L1–L8` Paradigm Red Lines** | Narrow boundary parsing (`JsonCursor` / `parse_as`), illegal states unrepresentable (`KvPageState`, `SlotState`, `LeaseId`, tagged `EvidenceGap`), zero `nlohmann::json` in `serving/` & `tools/` (`header_audit.cmake`), zero `from __future__ import annotations` / PEP 695 in Stage 3 Python, zero legacy v1 IPC or `serve-batch` residue. |
| **Performance & Scope** | `0` NPU card-seconds; all 7 CTests execute concurrently in-memory without Docker startup overhead in `< 1.65 s`; `third_party/sglang`, `cost_families.json`, `sglang_contract.json`, `docs/windows/`, `data/` untouched. |
