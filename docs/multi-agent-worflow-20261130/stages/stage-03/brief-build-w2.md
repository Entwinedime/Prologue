# Stage 3 Wave 2 Build Task Brief (`brief-build-w2.md`)

You are executing **Stage 3 — Wave 2** (`Transactional Resource State Machines & Physical-vs-Logical GraphDependencies` + `stage3_timeline` Resource & Hazard Verification) in `/home/prologue` on branch `refactor/clean-architecture` (building directly atop completed Wave 1).

## Mandatory Reading Before Writing Code
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/spec.md` (read §1 C6, §1 C2 `resource` rules, and §2 Wave 2 in full).
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-w1.md` (Wave 1 baseline).
3. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (`v2.0`), `/root/.codex/skills/property-based-testing/SKILL.md`, and `/root/.codex/skills/ponytail/SKILL.md` (Do NOT read `modern-cpp/SKILL.md`).
4. Current files in `/home/prologue/src/engine/core/serving/resources/*`, `src/engine/core/serving/execution/dependencies.{hpp,cpp}`, `src/engine/core/serving/controller/native.cpp`, `src/engine/core/serving/sglang_session.cpp`, `src/engine/tests/pbt_seed.hpp`, `src/engine/tests/header_audit.cmake`, and `src/engine/CMakeLists.txt`.

## Hard Boundaries & Constraints
- **Forbidden Paths**: NEVER read or touch `.personal/` or `docs/note.md`. NEVER modify `docs/windows/`, `data/`, `third_party/sglang`, `src/shared/sglang_contract.json`, or `src/shared/cost_families.json`.
- **No `git commit` or `git push`**.
- **Cleanroom C++23 Discipline**: Zero `nlohmann`, zero `core/legacy/`, and zero `throw`/`try`/`catch` in every Wave 2 header and `.cpp` file. Enroll all purified `core/serving/resources/*` and `core/serving/execution/dependencies.*` headers and `.cpp` files in `src/engine/tests/header_audit.cmake`!
- **Always-Green CTest Invariant**: Keep existing `controller/native.cpp` / `sglang_session.cpp` callers wired cleanly to the new `Result<T>` resource & dependency APIs so all 5 registered Stage 1–2 CTests stay 100% green!

## Exact Wave 2 Scope

1. **Cleanroom Transactional Resource State Machines (`src/engine/core/serving/resources/{changes.hpp,observer.hpp,kv_pool.hpp,kv_pool.cpp,prefix_index.hpp,prefix_index.cpp,slot_pool.hpp,slot_pool.cpp,service.hpp,service.cpp}`)**:
   - **`KvPool`**:
     - Represent page states with an $O(\text{pages})$ dense 2-bit bitmap (`FreeOrdered`, `FreeDeferred`, `Owned`, `Cached`) plus parallel per-page `owner`, `prefix`, `generation`, `borrow_refs` (and qualified eviction-grant tracking for the `prefix.evict` -> `release_pages` sequence so evicted pages cannot be re-allocated until `release_pages` completes).
     - `Prepend` policy prepends returned pages to `FreeOrdered`; `DeferredSorted` policy appends returned pages to `FreeDeferred`.
     - `DeferredSorted` allocation plans total demand across the whole batch **first**:
       - If `demand <= ordered.size()`, pop from `FreeOrdered` without sorting `FreeDeferred`.
       - If `demand > ordered.size()` and `demand <= ordered.size() + deferred.size()`, sort & merge `FreeDeferred -> FreeOrdered` within the transaction (recording `automatic_merge` once), then pop the prefix. **Exact blueprint vector**: `ordered=[4]`, `deferred=[2,8]`, demand `2` -> merged `[2,4,8]` -> allocates `[2,4]`, leaves `ordered=[8]`, `deferred=[]`.
       - If `demand > ordered.size() + deferred.size()` OR any member/page in the batch is invalid: fail atomically with `Result<T>` **without** sorting `FreeDeferred` or mutating any page/queue (**exact blueprint vector**: `ordered=[4]`, `deferred=[2,8]`, demand `4` leaves `ordered=[4]` and `deferred=[2,8]` untouched!).
     - Explicit `flush` performs the same `FreeDeferred -> FreeOrdered` merge.
     - Reject duplicate pages in a call, out-of-bounds page IDs, double release, wrong owner, stale generation, caching non-`Owned` pages, and evicting `Cached` pages with `borrow_refs > 0`.
   - **`PrefixIndex`**:
     - Compressed radix tree over token sequences where interior node splits preserve exact page slices, owner transitions, and `borrow_refs` (`pin`/`lock(acquire=true)` and `unpin`/`lock(acquire=false)` adjust `refs` with checked bounds; `evict` only evicts `refs == 0` leaves).
   - **`SlotPool`**:
     - Generational state-slot pools (`Free`, `Reserved`, `Bound`) supporting `declare`, `available`, `allocate`, `bind`, `release`, rejecting unknown fields, duplicate declarations, capacity exhaustion, stale generations, wrong request bindings, and double release.
   - **`ResourceService`**:
     - Two-phase transactional batch preflight: validate unique delivered requests, role/authority, pool existence, physical bounds, generations, borrow counts, and reserve vector/tree/change capacities **before** mutating bitmaps, queues, radix nodes, or `Changes` — so an invalid *last* member in a multi-member `slots` / `allocate` / `release_pages` batch leaves 100% of state unchanged!

2. **Cleanroom `GraphDependencies` (`src/engine/core/serving/execution/dependencies.{hpp,cpp}`)**:
   - Separate **logical initialization validity** (tracked with resource/page/slot generation so logical `release_request` / `release_pages` / `slot.release` immediately invalidates stale logical reads!) from **physical in-flight interval hazards** (`RAW`, `WAR`, `WAW`) keyed by `(address_domain, storage_pool, physical_unit, checked [offset, offset + length) interval)`:
     - `RAW` depends on the latest overlapping writer event;
     - `WAR` depends on all in-flight overlapping reader events;
     - `WAW` depends on overlapping in-flight writer events;
     - Checked interval arithmetic via `checked_duration.hpp` / overflow-checked bounds (reject overflow before mutating hazard state);
     - **Crucial Invariant (`global-blueprint.md` §5.3)**: Logical return/release to `KvPool` / `SlotPool` does **NOT** erase in-flight `RAW`/`WAR`/`WAW` hazards — reallocating that same physical page/slot to a new request still waits on the previous request's in-flight device reads/writes until those events complete/retire! Disjoint `[offset, offset+len)` sub-intervals on a shared region do not create false hazards.

3. **Wave 2 Test Target `stage3_timeline` (`src/engine/tests/stage3_timeline.cpp` + `CMakeLists.txt`)**:
   - Build cleanroom C++ test executable `stage3_timeline` (linked without `nlohmann` or `prologue_performance_legacy` if not needed yet, enrolled in cleanroom compile flags `-Werror -fstack-protector-strong -ftrivial-auto-var-init=zero`). Do NOT register `stage3_resident_jobs` or `stage3_timeline_and_gaps` in CTest yet (CTest stays at the 5 Stage 1–2 tests until Wave 4 registers the final 7 suites), **and** invoke `./build/engine-rel/stage3_timeline` directly in verification!
   - Include:
     a. **Deterministic Golden Vectors**:
        - `KvPool`: `ordered=[4]`, `deferred=[2,8]`, demand `2` -> `[2,4]` + `ordered=[8]`; demand `4` -> error + untouched `ordered=[4], deferred=[2,8]`; `Prepend` vs `DeferredSorted` release of page `3`; duplicate/OOB/wrong-owner/double-free rejections.
        - `PrefixIndex` & Eviction Grant: match/insert/interior-split preserving `refs`; `pin` blocks `evict`; `unpin` enables `evict`; `evict` -> `release_pages` lifecycle + stale/double grant rejection.
        - `SlotPool` & `ResourceService`: generational reuse rejection; multi-member batch where member #3 fails leaves members #0–#2 completely uncommitted.
        - `GraphDependencies`: page `P` written/read by Req A -> logically released -> reallocated to Req B -> Req B write/read gets exact `WAW`/`WAR`/`RAW` edges to Req A's in-flight events while Req A stale read fails initialization check; disjoint byte intervals `[0, 64)` vs `[64, 128)` have zero false edges; `offset + bytes` `int64` overflow rejected.
     b. **Seeded PBT Family #1 (`Resource & Hazard Reference Oracle`)**:
        - Using `tests/pbt_seed.hpp` (`PROLOGUE_PBT_SEED`, default `0x535441474533ULL`), generate `>= 250` mixed valid + adversarial multi-step command traces over `ResourceService` (`KvPool` + `PrefixIndex` + `SlotPool`) and `GraphDependencies`, checking every step against an **independent simple naive set/map/interval reference model** (no shared implementation logic!):
          - Exact return-value / error parity,
          - Exact page-partition invariant (`FreeOrdered ⊔ FreeDeferred ⊔ Owned ⊔ Cached ⊔ EvictionGranted == [0, total_pages)`),
          - Zero state mutation on any failed batch,
          - Exact `RAW`/`WAR`/`WAW` dependency set parity across logical release + physical reallocation cycles.
        - Print `seed`, `case_index`, `step_index`, and failing operation on assertion failure.

## Mandatory Verification Before Writing Receipt
1. Build and run in `prologue-modeling:ubuntu24.04` (`--network none -e PYTHONDONTWRITEBYTECODE=1`):
   - `cmake --build build/engine-rel -j` (`prologue`, `prologue_static`, `prologue_local_graphs_static`, `stage1_header_check`, `stage3_timeline`)
   - `./build/engine-rel/stage3_timeline` with default seed and two explicit `PROLOGUE_PBT_SEED` values (`0x32A1`, `0x32B2`)
   - `ctest --test-dir build/engine-rel --output-on-failure --parallel 5` (5/5 PASS `< 2.0 s`)
2. Run 5/5 CTests in `prologue-sglang-env:ubuntu22.04` (Python 3.11.15; note you can configure a tiny Python-3.11 test dir or invoke `stage1.py`/`stage2.py` with `/opt/conda/bin/python` against the static Release binaries in `build/engine-rel`, or use your existing `build/engine-rel-py311`).
3. Verify `0` `nlohmann` / `core/legacy` / `throw` in all Wave 1 + Wave 2 purified files, `sha256sum src/shared/sglang_contract.json` == `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`, and `0` `__pycache__` / `.pyc` under `src/`.

## Required Receipt File
Write `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-03/build-receipt-w2.md` directly on disk summarizing modified/added files, `header_audit.cmake` count, `stage3_timeline` deterministic + PBT results/wall times, dual-container 5/5 CTest wall times, and static ELF verification. Output ONLY a concise 3-line summary as your final message.
