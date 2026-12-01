# Stage 2.5(b) Wave 2 Continuation Brief (`task-build-r1-part2.md` — Ephemeral Codex Execution)

## 1. Context & Critical Authorization Clarification

Wave 1 landed the foundational Stage 2.5(b) changes on the `/home/prologue` working tree (C++23 boundary primitives, `schema.py`, `0` `.local_document()` / `0` `.members().erase`, 28 headers + 27 TUs passing hardened `-Werror` audit, `01a/01b/02a/02b`, `U4-SI-01/03`, `⑩` memoization, 4/4 isolated CTest suites in `1.791 s`).

**CRITICAL READ-PERMISSION CLARIFICATION (Resolving Wave 1's blocker in `build-receipt.md:36`)**:
- `src/shared/cost_families.json` (`521 B`, SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`) and `third_party/sglang` (`4e155ecc31af486c2878af4943a41c8378f69525`) are **READ-ALLOWED, WRITE-FORBIDDEN** production inputs!
  - You **ARE FULLY AUTHORIZED AND REQUIRED** to read them and mount `/home/prologue:/workspace/prologue` directly into `prologue-modeling:ubuntu24.04` to configure CMake in `/home/prologue/build/clean-stage2`, run all **5/5 CTest suites** (including `stage2_sglang_contract`), run installed `prologue-cli self-check`, and run `docker build --network none --no-cache --target sglang-patched`! Simply **do not modify** `src/shared/cost_families.json` or `third_party/sglang` (`git -C third_party/sglang status --porcelain` must stay empty).
- By contrast, `.personal/` and `docs/note.md` remain **strictly off-limits (never read or modify)**, and `docs/windows/` and `data/` remain **frozen legacy archives (do not modify)**.

Before starting Wave 2, read:
1. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/spec.md`
2. `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/build-receipt.md` (specifically lines 34–40 listing what Wave 1 left open)
3. `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` & `references/codex-guardrails-and-gates.md`
4. Run `git status --short` and `git diff --stat` to inspect Wave 1's exact state on the working tree (preserve all good Wave 1 work!).

---

## 2. Exact Remaining Work to Complete 100% of `spec.md`

### Task A — Complete Cleanroom `Result<T>` Migration (`0` `throw` / `0` `catch` in Cleanroom C++)
1. Relocate `DiagnosticError` and any `TemplateGap` exception wrapper out of `core/contracts/diagnostic.hpp` (or cleanroom headers) into **consumer-only** `src/engine/core/legacy/result_bridge.hpp` (included **only** by untouched `core/serving/`, `core/performance/`, `tools/`, or legacy test bridges — never by `core/{contracts,graph,templates}` or `adapters/`!).
2. Convert ALL remaining `throw` / `try` / `catch` sites (~331 lines noted by Wave 1) across:
   - `src/engine/core/contracts/` (including `sha256.cpp`, `serving.cpp`, `json.cpp`, `expression.cpp`)
   - `src/engine/core/graph/` (`types.cpp`, `state.cpp`, `observation.cpp`, `graph.cpp`, `projection.cpp`, `reachability.cpp`)
   - `src/engine/core/templates/` (`production.cpp`, `entries.cpp`, `library.cpp`, `bindings.cpp`, `interface.cpp`, `identity.cpp`, `guard.cpp`, `member_map.cpp`, `selection.cpp`, `instance.cpp`, `local.cpp`, including `TemplateLibrary::DefinitionLoader` returning `Result`)
   - `src/engine/adapters/` (`registry.{hpp,cpp}` all 6 function pointers, `sglang/{contract,templates,workers,actions}.cpp` — keeping the legacy throwing `ActionGraphs` virtual override inside `core/serving/sglang_session.cpp` delegating to cleanroom `sglang::NativeActionGraphs`, and keeping `tools/local_graphs.cpp` row-level per-action error output intact!).
3. In `selection.cpp`, finish replacing any remaining serialized body-equivalence projections with pure typed structs/comparisons (`FamilyKey` vs `RealizationKey` kept strictly distinct per `spec.md` §二.5), and ensure the `⑩` `resolve(...)` memo enforces an actual measured retained-byte bound + memo-on/off full parity.
4. Verify the mechanical cleanroom C++ gate returns **0 matches**:
   ```bash
   rg -n '#include <(print|format)>|ranges::to|flat_map|\bthrow\b|\bcatch\s*\(|\.local_document\(\)|\.members\(\)\.erase' \
     src/engine/core/{contracts,graph,templates} src/engine/adapters
   ```

### Task B — Complete Python 3.11+ Publication, Increment & Shared ABI Reshape
1. Finish migrating the remaining Python Stage 1/2 cleanroom modules onto `modern-code-paradigm` (`spec.md` §二.7–8):
   - `src/python/prologue/host/libraries/{release,store,templates,increment}.py` & `src/python/prologue/host/runtime/native.py`: complete typed frozen `slots` schemas via `parse_as` (zero broad `except (KeyError, IndexError, AttributeError, TypeError):` wrappers), C++ `sglang::read_library` as sole semantic overlap authority, lock-held pre-journal `ExitStack` + `BaseExceptionGroup` recovery in `store.py` (`base: str | None`, preserving post-swap selected release on directory `fsync` failure), and `--version-json` additive-field compatibility in `native.py`.
   - `src/python/prologue/integrations/frameworks/sglang/{abi,shared}/` (`hooks.py`, `native_callbacks.py`, `native_patch.py`, `calls.py`, `pipeline_calls.py`): complete clean typed state & lifecycle (`PipelineSlot` stable container with immutable `Pending | NoBatch | SelectedBatch(empty_sync)` + orthogonal `retired_slot` + `@property` `has_batch`/`is_empty_sync`, `reset -> slot_end -> slot_begin` unwind order, encapsulated `native_patch.py` fail-closed latch + `O(1)` snapshot covering mutable `kwdefaults` entries).
2. Verify the mechanical Python gate returns **0 matches** on refactored Stage 1/2 modules (`common/`, `host/libraries/`, `host/runtime/`, `workers/`, `integrations/frameworks/sglang/{abi,shared}/`):
   ```bash
   rg -n '^type [A-Za-z_]|except\s*\([^)]*KeyError|\bisinstance\([^,]+,\s*int\)' \
     src/python/prologue/common src/python/prologue/host/libraries src/python/prologue/host/runtime \
     src/python/prologue/workers src/python/prologue/integrations/frameworks/sglang/{abi,shared}
   ```

### Task C — Full Prescribed Release Build in `/home/prologue/build/clean-stage2` & Complete `build-receipt.md`
1. Inside offline `prologue-modeling:ubuntu24.04` (`docker run --rm --runtime runc --network none -v /home/prologue:/workspace/prologue -w /workspace/prologue ...`):
   - Configure & build Release in `/home/prologue/build/clean-stage2` (`GCC 13.3.0`, `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`, `0` warnings).
   - Run standalone header & cleanroom TU audits (`stage1_header_check`), standalone consumer links (`stage2_templates_consumer`, `stage2_sglang_consumer`), compiled C++ tests (`< 2.0 s`), **all 5 registered CTest suites** via `ctest --test-dir build/clean-stage2 --output-on-failure --parallel 5` (**`5/5 < 2.0 s` external monotonic wall clock!**), UID `65534` link-failure preservation & recovery on `build/clean-stage2/{prologue,prologue_local_graphs}`, and installed `prologue-cli self-check` (**`< 5.0 s` external monotonic wall clock!**).
2. Also verify:
   - Python `3.11.15` (`prologue-sglang-env:ubuntu22.04` `--network none`) & Python `3.12.3` (`prologue-modeling:ubuntu24.04` `--network none`) codec/lifecycle/portable zero-Torch import checks;
   - Real repo-root cold Docker check `docker build --network none --no-cache --target sglang-patched --build-arg SGLANG_REVISION=4e155ecc31af486c2878af4943a41c8378f69525 -f docker/images/sglang/Dockerfile /home/prologue` (`rc=0`, clean up temporary tag after);
   - Bare-host openEuler 22.03 (`glibc 2.34`) smoke on `build/clean-stage2/prologue` and `build/clean-stage2/prologue_local_graphs` (`0555`, `0 PT_INTERP / 0 DT_NEEDED`, `(1,1,1,0)` asset byte occurrences, exact byte deltas vs. v5 `6,230,008 B` / `4,943,120 B`);
   - `/root/.local/bin/ruff check --no-cache src example` (`0` issues), `git diff --check`, frozen `cost_families.json` SHA-256 `671453e4...298199`, clean `third_party/sglang`, `0` `.pyc`/`__pycache__`, `0` NPU card-seconds, `0` `git commit`.
3. Overwrite `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/build-receipt.md` with the complete final Stage 2.5(b) build receipt!
