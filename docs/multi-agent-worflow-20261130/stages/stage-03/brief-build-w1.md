# Stage 3 Wave 1 Build Task Brief (`brief-build-w1.md`)

You are executing **Stage 3 — Wave 1** (`CoarseGraph` 16B Value Accessors, Cleanroom Stage 3 Contracts, `Publication` & `StorageBudget`, `LegacyCostBridge`, and Offline `tools/` Purification) in `/home/prologue` on branch `refactor/clean-architecture` (baseline commit `2ff6b63`).

## Mandatory Reading Before Writing Code
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md` (Authoritative Stage 3 Spec — read §1 C1–C7 and §2 Wave 1 in full).
2. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`) and `/root/.codex/skills/codebase-design/SKILL.md` and `/root/.codex/skills/ponytail/SKILL.md` (Do NOT read `modern-cpp/SKILL.md`).
3. Relevant C++ files in `/home/prologue/src/engine/` (`CMakeLists.txt`, `tests/header_audit.cmake`, `core/contracts/*`, `core/graph/*`, `core/performance/*`, `core/legacy/*`, `tools/*`).

## Hard Boundaries & Constraints
- **Forbidden Paths**: NEVER read or touch `.personal/` or `docs/note.md`. NEVER modify `docs/windows/`, `data/`, `third_party/sglang`, `src/shared/sglang_contract.json`, or `src/shared/cost_families.json`.
- **No `git commit` or `git push`**.
- **Cleanroom C++23 Discipline**: Zero `nlohmann`, zero `core/legacy/`, and zero `throw`/`try`/`catch` in any newly written or purified header/source (`core/contracts/`, `core/graph/`, `tools/publication.*`, purified offline `tools/`). Only `prologue_performance_legacy` (including `legacy_cost_bridge.cpp`'s internal `.cpp` catch boundary) may touch `nlohmann` or C++ exceptions.
- **Bytecode Hygiene**: Always run container commands with `-e PYTHONDONTWRITEBYTECODE=1` and verify `0` `__pycache__` / `.pyc` files in `/home/prologue`.

## Exact Wave 1 Scope
1. **`CoarseGraph` 16-Byte Value Semantics (`src/engine/core/graph/{graph.hpp,graph.cpp,projection.cpp}` + All Callers)**:
   - Replace the 6 reference data members on `CoarseGraph` (`resources`, `scopes`, `events`, `work`, `edges`, `environment`) with `const & noexcept` methods returning exact pointee const references (`const std::vector<Resource>&`, `const std::vector<GraphScope>&`, `const std::vector<GraphEvent>&`, `const std::vector<GraphWork>&`, `const std::vector<GraphEdge>&`, `const std::shared_ptr<const StructuredValue>&`) and **`const && = delete`** rvalue overloads.
   - Add `static_assert(sizeof(CoarseGraph) == sizeof(std::shared_ptr<const void>));` (`16` bytes on LP64) and `static_assert(std::is_copy_assignable_v<CoarseGraph> && std::is_move_assignable_v<CoarseGraph>);`.
   - Keep `GraphBuilder` mutable data members unchanged.
   - Migrate every `CoarseGraph` member read across `src/engine/core/**`, `src/engine/adapters/sglang/**`, `src/engine/tools/**`, and `src/engine/tests/**` (preserving `.at()` calls and keeping owning `CoarseGraph` / `Result<CoarseGraph>` variables alive across borrows).

2. **Stage 3 Cleanroom Contracts & Checked Subtraction (`src/engine/core/contracts/`)**:
   - Add `checked_sub(int64_t a, int64_t b) -> Result<int64_t>` in `checked_duration.hpp` (using `__builtin_sub_overflow`, returning `ErrorCode::integer_overflow` on overflow) + unit test cases in `tests/stage1_contracts.cpp`.
   - Extend `ErrorCode` (`diagnostic.hpp` / `diagnostic.cpp`) with the Stage 3 error codes required by `spec.md` (`frame_too_large`, `allowance_exhausted`, `conflict`, `unauthorized_peer`, `invalid_reference`, `stale_generation`, `timeline_stalled`, `control_reset_failed`, `control_teardown_failed`, `control_timeout`, `unmodeled`, `outside_sample_ranges`, etc. — reusing any already-present codes cleanly without duplicates).
   - Add cleanroom `core/contracts/context_values.hpp` (or in `contracts/serving.{hpp,cpp}`) and cleanroom `contracts/serving.{hpp,cpp}` (`read_requests` via `yyjson` + `Result<T>`, plus core serving request/workload types needed by offline tools and Wave 2/3).

3. **`Publication` & `StorageBudget` (`src/engine/tools/publication.{hpp,cpp}`)**:
   - Implement cleanroom `StorageBudget` (`reserve`, `release`, `remaining`, `limit == 0` pre-staging rejection with `ErrorCode::allowance_exhausted`) and `Publication` (atomic staged file writer + streaming JSONL record writer with $O(1)$ buffer memory, incremental `Sha256` computation, `EINTR`/short-write loops, `fsync(fd)` -> `rename` -> `fsync(parent_dir_fd)`, partial flush with `complete = false`, and `OutputReceipt{role, path, sha256, bytes, complete}`).
   - Guard `PROLOGUE_BUILD_ID` with `#ifndef PROLOGUE_BUILD_ID` fallback in `tools/version.hpp` (or pass `-DPROLOGUE_BUILD_ID="audit"` in `header_audit.cmake`) and enroll `tools/version.hpp` and `tools/publication.hpp` in `tests/header_audit.cmake`.

4. **`prologue_performance_legacy` Split & `LegacyCostBridge` (`src/engine/CMakeLists.txt`, `src/engine/core/performance/legacy_cost_bridge.{hpp,cpp}`, `src/engine/core/legacy/json_io.cpp`)**:
   - Move the `read_integer` and `read_nonnegative_integer` definitions from `core/legacy/serving_io.cpp` into `core/legacy/json_io.cpp` (keeping `serving_io.cpp` temporarily only for any still-live legacy `serving.cpp` helper until Wave 4 deletes `serving_io.cpp`).
   - Isolate `core/performance/*` + `core/legacy/json_io.cpp` + `nlohmann_json` linkage inside private static library target `prologue_performance_legacy` (preserving `-ffp-contract=off` on `service_model.cpp`).
   - Expose cleanroom header `core/performance/legacy_cost_bridge.hpp` (`Result<T>` API, zero `nlohmann` or `core/legacy` includes, enrolled in `header_audit.cmake`) and implement `legacy_cost_bridge.cpp` translating legacy `WorkCosts` / `cost-points` / `work-costs` / `work-identities` operations and structured unseen/out-of-range cost diagnostics cleanly into `Result<T>`.
   - Add compiler hardening flags `-fstack-protector-strong -ftrivial-auto-var-init=zero` to cleanroom targets in `src/engine/CMakeLists.txt` (verify clean link on dynamic and `-static` targets!).

5. **Purify Offline `tools/` (`main.cpp`, `commands.cpp`, `execution_trace.cpp`, `local_graphs.cpp`)**:
   - Convert `tools/main.cpp`, `tools/commands.cpp` (`--version-json`, `instantiate`, `execute`, `replay`, `work-costs`, `work-identities`, `cost-points`, etc.), `tools/execution_trace.{hpp,cpp}`, and `tools/local_graphs.cpp` (`prologue_local_graphs`) to cleanroom `yyjson` + `Result<T>` + `LegacyCostBridge` + `Publication` with **zero `nlohmann`**, **zero `core/legacy/`**, and **zero `throw`/`try`/`catch`**.
   - Keep `tools/serving.cpp` (`serve` / `serve-batch`) functional so all 5 existing Stage 1–2 CTests pass unchanged until Wave 4's atomic resident cutover!

## Mandatory Verification Before Writing Receipt
Run inside the offline container `prologue-modeling:ubuntu24.04` (and `prologue-sglang-env:ubuntu22.04` for CTest):
```bash
docker run --rm --network none -e PYTHONDONTWRITEBYTECODE=1 \
  -v /home/prologue:/workspace -w /workspace \
  prologue-modeling:ubuntu24.04 bash -lc '
    cmake -S src/engine -B build/engine-rel -G Ninja -DCMAKE_BUILD_TYPE=Release &&
    cmake --build build/engine-rel -j &&
    ctest --test-dir build/engine-rel --output-on-failure &&
    cmake -P build/engine-rel/stage1_header_check.cmake
  '
```
*(Adjust header check command to the exact CTest / CMake target name used in `src/engine/CMakeLists.txt`, e.g., `ctest --test-dir build/engine-rel -R header -V` or building the header-audit target.)*
Also run the 5 CTests in `prologue-sglang-env:ubuntu22.04`, verify static binaries `prologue_static` and `prologue_local_graphs_static` link cleanly as static ELFs, verify `sha256sum src/shared/sglang_contract.json` == `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`, and verify `find src -name __pycache__ -o -name '*.pyc'` is empty.

## Required Receipt File
Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-w1.md` directly on disk summarizing:
1. Changed/added files and `sizeof(CoarseGraph)` verification,
2. Exact build, header-audit, static-ELF, and 5/5 CTest results + wall times on Python 3.12.3 and Python 3.11.15,
3. Confirmation of `0` `nlohmann` / `core/legacy` / `throw` in purified Wave 1 files and unchanged `sglang_contract.json` SHA-256.
Then output ONLY a concise 3-line summary as your final message.
