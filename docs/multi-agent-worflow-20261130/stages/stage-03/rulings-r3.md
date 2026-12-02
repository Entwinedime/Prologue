# Stage 3 Round 3 Authoritative Rulings & Retroactive Stage 1–3 Closure Spec (`rulings-r3.md`)

**Synthesized From**: `review-r3-{neon,carbon,sol}.md` (Full-Code Retroactive Stage 1 + Stage 2 + Stage 3 Deep Review under `xhigh` + `modern-cpp` + 9 Engineering Skills).

Close **100%** of the items below (`R3-MF-01`..`12` and `R3-SI-01`..`05`) cleanly so Round 4 3-way review achieves **unanimous `0 Must Fix, 0 Should Improve`**.

---

## 1. Stage 1 & Stage 2 Retroactive Fixes & Modern-C++ Hardening

### `R3-MF-01` (`R3-CODEX-01` — Stage 1 `core/graph/projection.cpp:455`) — Reject Explicit Self-Dependencies in Graph Projection
- **Defect**: `projection.cpp:458` drops any `observation.dependencies` edge where `source == target` before `graph.validate()`, silently erasing explicit `State` / `Signal` / `Communication` self-dependencies (e.g. `(span 0, order 0) -> (span 0, order 0)`).
- **Fix**: Only elide `source == target` when `dependency.kind == EdgeKind::Order && dependency.source != dependency.target` (distinct zero-length serial boundary anchors). Whenever `dependency.kind != EdgeKind::Order` or `dependency.source == dependency.target` projects to `source == target`, retain the self-edge (or return `ErrorCode::graph_cycle` directly) so self-cycles fail closed! Add regression tests for both rejected self-dependency and permitted distinct zero-length `Order` boundary normalization in `stage1.py` / `stage1_contracts.cpp`.

### `R3-MF-02` (`R3-CODEX-02` — Stage 1 `core/graph/observation.cpp:222` & `core/graph/graph.cpp:150`) — Close Nested Port & Graph Row Schemas
- **Defect**: Both native port decoding (`observation.cpp:222`) and coarse-graph port decoding (`graph.cpp:150`) read required fields individually without rejecting undeclared extra keys (e.g. `"unexpected": true` or misspelled optional `"rendezvous"`).
- **Fix**: Enforce closed key sets via `require_fields` on both native and coarse-graph port objects (and audit sibling nested row decoders in `observation.cpp` / `graph.cpp` for closed-object enforcement), reporting exact RFC 6901 pointer with ordinal and escaped key name. Add regression tests in `stage1.py`.

### `R3-MF-03` (`R3-CODEX-09` — Stage 1/3 `host/runtime/native.py:286`) — Zero-Inherited-FD Cached Static Binary Execution
- **Defect**: `NativeEngineRunner.start(..., cached=True)` passes `Path(f"/proc/self/fd/{descriptor}")` with `pass_fds=(descriptor,)`, clearing `FD_CLOEXEC` and leaking an open file descriptor into the child process (violating Stage 1's strict zero-inherited-FD contract).
- **Fix**: Keep `pinned = _open_binary(self.binary)` (`O_CLOEXEC` + `LOCK_SH | LOCK_NB` + `_identity` check) open in the **parent** process across `_start(...)`, execute `Path(f"/proc/{os.getpid()}/fd/{descriptor}")` with `close_fds=True` and **remove `pass_fds` completely**! Because the parent process (`os.getpid()`) keeps `descriptor` open until the child exits/reaps, Linux `execve("/proc/<parent_pid>/fd/<fd>", ...)` executes the exact pinned inode with **zero disk writes** AND **zero inherited file descriptors** in `/proc/<child_pid>/fd`! Extend `stage1.py`'s descriptor-hygiene test to `start(..., cached=True)`.

### `R3-MF-04` (`R3-CODEX-03` — Stage 2 `core/templates/member_map.cpp:88, 248`) — Disjoint `member_slot` and `index_slot` Binding Namespaces
- **Defect**: `MapMembers::read` allows `member_slot: "row"` and `index_slot: "row.new_tokens"` (`member_slot != index_slot`), and expansion inserts `index_slot` first (`0, 1`), silently ignoring the failed insertion of real `row.new_tokens` (`4, 7`).
- **Fix**: Reject `MapMembers` whenever `member_slot` and `index_slot` overlap as prefix namespaces (`index_slot == member_slot`, `index_slot.starts_with(member_slot + ".")`, or `member_slot.starts_with(index_slot + ".")`), AND check insertion uniqueness during expansion rather than ignoring failed `emplace`. Add regression tests in `stage2_templates.cpp` / `stage2.py`.

### `R3-MF-05` (`R3-NEON-04`, `R3-CARBON-04` — Stage 2/3 `tools/commands.cpp:349-364`) — `link-templates` Empty-Resources & Duplicate-Rank Validation Before `create_directory`
- **Defect**: `link_templates` calls `library.resources.at(0).rank` unchecked after `create_directory` (causing `SIGABRT` under `-fno-exceptions` and leaking `out_dir` when `resources: []`), and silently collapses identical duplicate-rank libraries via idempotent `Publication::write`.
- **Fix**: Validate **before** `create_directory` that every linked library has `!library.resources.empty()` (`invalid_value(..., "/resources")`) AND unique `library.resources.front().rank` across input libraries (`ErrorCode::conflict`, `"/resources/0/rank"`). Add regression tests in `stage2.py`.

### `R3-SI-01` (`R3-CODEX-13` — Stage 2 `CMakeLists.txt:248`, `tests/stage2_templates.cpp`) — Pure `prologue_templates` Link Seam for `stage2_templates_consumer`
- **Fix**: Move any SGLang-adapter-dependent test cases from `stage2_templates.cpp` into `stage2_sglang.cpp` and link `stage2_templates_consumer` purely against `prologue_templates` (zero `prologue_sglang` dependency).

### `R3-SI-02` (`R3-NEON-08`/`R3-CARBON-08`, `R3-NEON-10`, `R3-CODEX-17` — Stage 1–2 Hygiene)
- Remove `from __future__ import annotations` from `sglang/shared/{configuration,expert_layout,kv_layout}.py` and fix `PipelineMessages.fields` return annotation to `Iterator[dict[str, Any]]` in `sglang/shared/pipeline_calls.py:103`.
- Reject zero-argument `["add"]` / `["mul"]` (`value.size() < 2`) in standalone `require_linear_guard()` (`core/templates/guard.cpp:58`).
- Fix the 3 Ruff lints in `tests/stage1.py` (`L1365, 1379` line length) and `tests/stage2.py` (`L944` bind loop variable `depth=depth`).

---

## 2. Stage 3 Closure & Modern-C++ Hardening

### `R3-MF-06` (`R3-NEON-01`, `R3-CARBON-01`, `R3-CARBON-05` — `worker_protocol.cpp:248-266`, `workers.py:287`) — Check `!settled_` Before `!handshaked_` & Align Reset/Teardown Timeouts
- **Fix**:
  1. In both `WorkerProtocol::reset()` and `WorkerProtocol::teardown()`, check `if (!settled_)` **first** (returning `control_reset_failed` / `control_teardown_failed` so an interrupted mid-`hello` turn NEVER reports `cleanup_confirmed: true`!), and if `!handshaked_ && turn_ > 0` (e.g. failed post-ack nonce check on Epoch 1), send `teardown` / fail closed rather than returning `{}`; clear `handshaked_ = false` on `reset()` while keeping `epoch_ > 1` teardown behavior intact.
  2. Increase C++ `WorkerProtocol::reset()` and `teardown()` ack timeouts (`worker_protocol.cpp:251, 265`) from `1'000 ms` to `3'000 ms` (exceeding Python `_close_world()`'s `1.40 s` worst case) and increase `workers.py:287` clean-exit grace to `0.50 s` when `world.reset_confirmed` is `True`.

### `R3-MF-07` (`R3-NEON-02`, `R3-CARBON-03`, `R3-CODEX-07` — `tools/publication.cpp:172-215`) — Guard `Publication::seal()` State & Replacement Atomicity
- **Fix**:
  1. At the very top of `Publication::seal()`, enforce `if (file_ < 0 || visible_ || renamed_) return invalid_value("publication is closed");` and `if (write_error_) return std::unexpected(*write_error_);`.
  2. Include `|| renamed_` in the closed-state checks of `append_encoded_line()` and `prepare()`, clear `before_footer_.reset()` on non-seal `append_encoded_line()` calls, and latch `write_error_` if `ftruncate` or `lseek` fails during footer replacement so inconsistent file state can never be prepared or finished!

### `R3-MF-08` (`R3-NEON-03`, `R3-CARBON-02` — `controller/native.cpp:588-612`) — Directed Group Key for `PayloadRule::p2p` (`transfer`)
- **Fix**: Key both `state.next_by_rank` and `state.exchanges` in `NativeController::collective` on directed `*members` (`[sender, receiver]`) when `rule == sglang::PayloadRule::p2p` and sorted `canonical` for symmetric collectives, allowing full-duplex `PP >= 2` (`[0, 1]` and `[1, 0]`) transfers concurrently and independently.

### `R3-MF-09` (`R3-CODEX-04`, `R3-CODEX-11`, `R3-CODEX-12` — `adapters/sglang/templates.cpp`, `controller/native.cpp`, `sglang_session.cpp`, `session.cpp`) — Full Invocation Bindings Preflight, Required PD Transition & Typed `StructuralGap` Propagation
- **Fix**:
  1. Validate `work.bindings` (`WorkerBindings::state_inputs` object/field types) AND require a valid `pd_transition` whenever a PD transport `query` action executes in resident serving **inside `qualify_call()` whole-turn preflight** before committing any resource/collective/trace state!
  2. Propagate typed `StructuralGap` directly from `SessionActionGraphs::build` (`std::variant` / `ActionOutcome`) to `ServingSession` and `tools/serving.cpp` without serializing into a `Diagnostic` string and reparsing JSON (`R3-CODEX-12`)!
  3. Assert direct live `KvPool`/`SlotPool` state rollback (generations, free lists, declared fields) on rejected mixed turns including `[resource, malformed_work_bindings_action]` (`R3-CODEX-11`).

### `R3-MF-10` (`R3-CODEX-05` — `core/serving/execution_inputs.cpp`) — Exact Monolithic <-> `prologue.execution_inputs.v2` Domain Parity
- **Fix**: Intern step `source` / `identity` objects (or allow step records up to `max_json_bytes` `64 MiB` within the `256 MiB` total stream budget while keeping writer chunk memory bounded to a single record) so **every** valid `<= 64 MiB` monolithic measured input accepted by `ExecutionInputs::read` exports and round-trips losslessly through `prologue.execution_inputs.v2` (including a `9 MiB` step `source` object)!

### `R3-MF-11` (`R3-CODEX-06` — `sglang/control/broker.py`, `pytorch/control_calls.py`) — Unified Rank-Aware Pipe Send Helper
- **Fix**: Route **every** rank-pipe `send` (including collective post acknowledgements, collective wait results, and PD inbox deliveries) through a single rank-aware send helper on `NativeCalls` that catches `BrokenPipeError`/`EOFError`/`OSError`, inspects child exit status, and raises `RankFailure` with rank & exit code so rank exits between collective/PD admission and reply delivery always produce correlated Worker diagnostics instead of raw `ConnectionError`!

### `R3-MF-12` (`R3-CODEX-08` — `core/serving/execution/timeline.cpp:465, 569`) — Transactional Overflow Qualification in `Timeline::resolve()` & `Timeline::advance()`
- **Fix**: Compute all `checked_add` values (`ready_ns`, `deadline`, and all outgoing edge target bounds) in local variables **before** mutating `event.deadline`, `event.completed_ns`, queue state, or calling observers in both `Timeline::resolve()` and `Timeline::advance()`, leaving the event retryable and observable state 100% unchanged on overflow! Add unit tests in `stage3_timeline.cpp` for both `resolve` retry after `[INT64_MAX, INT64_MAX] + 1 ns` overflow and `advance` outgoing-edge overflow.

### `R3-SI-03` (`R3-CODEX-10` — `core/serving/execution/`, `tools/commands.cpp:392`) — Shared Typed `execute_fixed_graph` Runner
- **Fix**: Extract the typed fixed-graph execution runner (`execute_fixed_graph`) into `core/serving/execution/` (encapsulating graph event admission, `Timeline` fixed-point drain, stall/overflow handling, and trace observer hooks) and make `commands.cpp` `execute` a thin CLI wrapper over `execute_fixed_graph` + `Publication` (matching `spec.md` §1 C1).

### `R3-SI-04` (`R3-CODEX-14`, `R3-CODEX-15` — `common/control_peer.py:395`, `host/workflow/prediction.py:91, 259`) — Strict `stalled` Diagnostic Decoder & Immutable Docker Image ID Reuse Key
- **Fix**:
  1. In `ResidentClient`, validate `status == "stalled"` `diagnostic.code == "timeline_stalled"`, `diagnostic.pointer == "/limits/max_same_ns_events"`, and closed JSON `diagnostic.detail` (`{"t": non_neg_int, "consumed_budget": pos_int, "reason": "budget_exceeded"|"no_progress_cycle", "frontier": list}`)!
  2. Resolve the Docker image's immutable `Id` in `require_control(image)` and key `PredictionSession` warm Broker reuse by `(resolved_image_id, tuple(command), zero_quota)` so retargeting a mutable Docker tag never reuses a stale container!

### `R3-SI-05` (`R3-NEON-05`/`R3-CARBON-06`, `R3-NEON-06`/`R3-CARBON-07`, `R3-NEON-07`/`R3-CODEX-16`, `R3-NEON-09`) — Full `modern-cpp` Idiom, `[[nodiscard]]`, Fortification & ASan+UBSan Verification
1. Replace `std::strerror` in `control_peer.cpp` with thread-safe `std::generic_category().message(error)` (without mutating `errno`).
2. Replace `new KvPool(pool_)` (`service.cpp:255`) with `std::make_unique<KvPool>(CloneTag{}, pool_)`; replace `(char *, size_t)`, `int fds[2]`, and `reinterpret_cast` in `control_peer.cpp` (plus raw fixed C arrays in `json.cpp`, `sha256.cpp`, `projection.cpp`, `member_map.cpp`, `templates.cpp`, `commands.cpp` per `R3-NEON-09`) with `std::span`, `std::array`, and `std::bit_cast`; add `[[nodiscard]]` across all `Result<T>` declarations in `action_graphs.hpp`, `control.hpp`, `session.hpp`, `sglang_session.hpp`, `cpu_messages.hpp`, and `native.hpp`.
3. In `src/engine/CMakeLists.txt`, apply uniform compiler/linker hardening (`-fstack-protector-strong`, `-ftrivial-auto-var-init=zero`, `-fstack-clash-protection`, Release `-U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2` [or `=3` if clean on static+dynamic glibc 2.39], and `-Wl,-z,relro,-z,now,-z,noexecstack` on dynamic link targets) across **all** production targets, `yyjson`, and **all** test executables (`stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`, `stage3_timeline`).
4. Build and run a dedicated **ASan + UBSan test pass** (`build/engine-asan`, `-DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer" -DCMAKE_CXX_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer"` — using dynamic `prologue` for sanitizer runs while keeping `build/engine-rel` as the canonical static Release build) in `prologue-modeling:ubuntu24.04` across `stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`, `stage3_timeline`, and 7/7 CTests (`0` ASan/UBSan findings!), then delete or keep `build/engine-asan` under gitignored `build/`.
