# Stage 2.5(c) Round 1 Retroactive Audit Report — `r-neon-25c1`

> **Role**: Principle, Deep-Module & Paradigm Prosecutor (`r-neon-25c1`)  
> **Scope**: Full-file, read-only 9-skill audit of all Stage 2.5(a) + Stage 2.5(b) deliverables (`HEAD = 1c49106`, working tree `99 files changed, +6,967 / -3,530 LOC`, net `+3,437 LOC`) across Axes 1–5, with primary depth on **Axis 1 (Deep Modules & `ponytail` Ceremony Deletion)**, **Axis 2 (C++23 GCC 13.3 Purity & Empirical Binary Bloat Diagnosis)**, and **Axis 5 (Stage 2 Carry-Forward Closure + Paradigm v2.0 & `review-contract.md` §3.3 Upgrade Spec)**.  
> **Ground Rules Observed**: Strictly read-only audit; `.personal/`, `docs/note.md`, and peer `review-r1-*.md` files untouched/unread; every claim anchored to inspected source lines or fresh tool output.

---

## 0. Executive Summary & Gate Verdict

Stage 2.5(a) and Stage 2.5(b) delivered several genuinely strong engineering improvements—most notably eliminating `nlohmann::json` and `throw`/`catch` from the cleanroom C++ core, introducing commit-aware `ExitStack` publication recovery in [`store.py`](file:///home/prologue/src/python/prologue/host/libraries/store.py), replacing boolean flag tangles in [`native_callbacks.py`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py) with an explicit `Selection` sum type and LIFO teardown, hardening [`native_patch.py`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py) with a fail-closed latch and `__kwdefaults__` identity snapshot, and keeping `<format>`/`<print>` symbols at **0** in the static AArch64 ELF binaries.

However, judged from first principles across the full 9-skill rubric (`codebase-design`, `ponytail`, `modern-cpp`, `python-dev`, `modern-python`, `property-based-testing`, `verification-before-completion`, and `modern-code-paradigm`), the refactoring **partially traded one class of accidental complexity for another** and **failed to close three concrete Stage 2 carry-forward semantic defects**:

1. **Shallow Ceremony & Speculative Primitives (Axis 1)**: Two brand-new C++ headers ([`collect_vector.hpp`](file:///home/prologue/src/engine/core/contracts/collect_vector.hpp), [`indexed_table.hpp`](file:///home/prologue/src/engine/core/contracts/indexed_table.hpp)) have **zero production callers**; Python Zone 1 added `schema is object` as a no-op escape hatch ([`schema.py:239-240`](file:///home/prologue/src/python/prologue/common/schema.py#L239-L240)) to support 9 throwaway DTOs in [`sglang_contract.py`](file:///home/prologue/src/python/prologue/common/sglang_contract.py) (20/29 fields typed `object`) and double-parse/double-serialize churn in [`release.py`](file:///home/prologue/src/python/prologue/host/libraries/release.py) and [`templates.py`](file:///home/prologue/src/python/prologue/host/libraries/templates.py).
2. **Empirical Binary Bloat (`+315,360 B`) & Zero-Throw Illusion (Axis 2)**: Despite zero `<format>`/`<print>` symbols, `prologue` grew by **+315,360 B** (`6,545,368 B`) and `prologue_local_graphs` by **+173,416 B** (`5,116,536 B`) because an inline **88-byte `Diagnostic`** (bloated by a `shared_ptr<const StructuredValue> template_gap` constructed at 1 site and read at 1 site!) sits inside every `std::expected<T, Diagnostic>`, compounded by 41 eager variadic `read_record<T>` instantiations and massive recursive generic lambdas. Meanwhile, cleanroom C++ still executes **224 `.at()`/`.get<T>()` calls**—many unguarded on untrusted inputs—and hides `-DNDEBUG` integer-wrap bugs inside `StructuredValue::integer()` / `get<T>()`, while bypassing the `.members().erase` grep ban via **21 calls** to a new `without_fields(...)` DOM-copying helper.
3. **Stage 2 Carry-Forward Semantic Defects Reopened (Axis 5)**:
   - `R5-SPLIT-01`: `FrameChoice::merge` ([`selection.cpp:585-624`](file:///home/prologue/src/engine/core/templates/selection.cpp#L585-L624)) is **provably non-commutative** on 3-candidate combinations `(F1, child_ambiguity, F2)`, and `Cuts::add` ([`selection.cpp:545-554`](file:///home/prologue/src/engine/core/templates/selection.cpp#L545-L554)) is **order-dependent** on competing rejections sharing `(site, implementation, arguments, contract)`.
   - `⑩ R3-ASTRA-06`: `FrameSelection::resolve` ([`selection.cpp:820,860`](file:///home/prologue/src/engine/core/templates/selection.cpp#L820)) keys `MemoSite` on raw pointer `const TemplateCall * caller`, causing **100% cache misses** across distinct parent `TemplateDefinition`s invoking the same child family. Existing tests (`deep_selection_memo`, `selection_key_projections`) missed both bugs due to narrow single-definition / 2-entry fixtures (Axis 4).
4. **CTest `< 2.0 s` Redline & Missing L5 Property Verification (Axis 4)**: Three of four CTest runs exceeded `2.0 s` (`2.00–2.01 s`, plus `3.22 s` on Python 3.11), yet all three compiled C++ test binaries combined finish in **52.7 ms** ([`release-gates.log:6`](file:///home/prologue/build/stage25b-wave2/release-gates.log#L6))—giving ample headroom for a full zero-dependency seeded C++23 + in-process Python PBT suite.

### Findings Scorecard

| Axis | Must Fix | Should Improve | Note | Primary Gate Impact |
| :--- | :---: | :---: | :---: | :--- |
| **Axis 1 — Deep Modules & Ceremony** | 2 | 2 | 0 | Delete speculative primitives & `object`-typed ceremony DTOs |
| **Axis 2 — C++23 Purity & Binary Bloat** | 4 | 1 | 1 | Box `Diagnostic`, close `.at()`/`get<T>` throws, ban `without_fields` DOM-stripping, fix `CoarseGraph` |
| **Axis 3 — Python 3.11+ Quality** | 2 | 1 | 1 | Fix `schema.py` bugs, eliminate leaked `KeyError` & 9 remaining broad `except` blocks |
| **Axis 4 — Zero-Dep Seeded PBT** | 1 | 1 | 0 | Close L5 algebraic test blind spots with deterministic seeded generators (`< 130 ms`) |
| **Axis 5 — Closure & Paradigm v2.0 Spec** | 3 | 1 | 1 | Fix `FrameChoice::merge`, `Cuts::add`, `MemoSite` keying; upgrade Paradigm v2.0 + §3.3 |
| **Total** | **12** | **6** | **3** | **Gate Verdict: Conditional Block (Must Fix 12 items before Stage 3)** |

### Highlights Worth Preserving (Do Not Regress)

- **Atomic commit-aware publication recovery** ([`store.py:29-144`](file:///home/prologue/src/python/prologue/host/libraries/store.py#L29-L144)): `ExitStack` properly distinguishes pre-swap vs. post-swap crash truth, handles first publication (`base=None`), and chains dual failures via `BaseExceptionGroup`.
- **Algebraic pipeline callback state machine** ([`native_callbacks.py:32-160`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py#L32-L160)): `Pending | NoBatch | SelectedBatch` + `match`/`assert_never`, orthogonal `retired_slot`, stable container identity, and guaranteed LIFO `reset → slot_end → slot_begin` teardown.
- **Fail-closed ABI latch & O(1) snapshot** ([`native_patch.py:22-145`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py#L22-L145)): process-wide failure latching and `__kwdefaults__` identity verification indexed by `co_varnames`.
- **Cleanroom dependency hygiene**: `header_audit.cmake` verifies 28 headers + 27 TUs compile standalone under `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` with zero `nlohmann/`, `core/legacy/`, `<format>`, or `<print>` inclusions.
- **Prefix-hole member causality soundness** ([`interface.cpp:383-387,452-496`](file:///home/prologue/src/engine/core/templates/interface.cpp#L452-L496)): correctly separates a prefix hole (`i=0 → A, i>=2 → B`) from an explicit skip (`i=0 → A, i=1 → skip, i>=2 → B`).

---

## 1. Axis 1 — Deep Modules vs. Shallow Ceremony (`codebase-design` + `ponytail`)

### `A1-MF-01` [**Must Fix**] — Speculative Zero-Production-Caller C++ Primitives Fail the Deletion Test

- **Locations**:
  - [`src/engine/core/contracts/indexed_table.hpp:16-58`](file:///home/prologue/src/engine/core/contracts/indexed_table.hpp#L16-L58) (`Id<Tag, Rep>`, `IndexedTable<Key, T>`)
  - [`src/engine/core/contracts/collect_vector.hpp:9-21`](file:///home/prologue/src/engine/core/contracts/collect_vector.hpp#L9-L21) (`collect_vector`, `Overloaded`)
  - Only references in the entire `src/engine/` tree: [`stage1_contracts.cpp:13,15,25,103`](file:///home/prologue/src/engine/tests/stage1_contracts.cpp#L103) (unit test of the primitives themselves) and three `#include "core/contracts/collect_vector.hpp"` lines in [`library.cpp:2`](file:///home/prologue/src/engine/core/templates/library.cpp#L2), [`interface.cpp:2`](file:///home/prologue/src/engine/core/templates/interface.cpp#L2), [`instance.cpp:3`](file:///home/prologue/src/engine/core/templates/instance.cpp#L3) that exist **solely for the 4-line `Overloaded` struct**.
- **Root Cause**: Stage 2.5(b) ported GIPSim/Paradigm v1.0 illustrative helpers (`Id<Tag, Rep>`, `IndexedTable`, `collect_vector`) speculatively without wiring a single production table (`GraphScope`, `GraphEvent`, `GraphWork`, `TemplateDefinition`) onto them.
- **Skill Violation**: Fails `codebase-design` Deletion Test ("would deleting this abstraction lose real domain complexity hiding?"), `ponytail` YAGNI ("no speculative abstractions, no helpers for a single site"), and `modern-code-paradigm` Law 7 ("Every new helper or type must eliminate a concrete class of invalid state or repeated work at a real call site").
- **Concrete Redesign**:
  1. **Delete** `indexed_table.hpp` until Stage 3–6 introduces a concrete dense-ID production table (or wire `GraphEventId`/`GraphScopeId` directly onto it—do not leave an unreferenced "museum header" in `core/contracts/`).
  2. Move the 4-line `Overloaded` template into [`diagnostic.hpp`](file:///home/prologue/src/engine/core/contracts/diagnostic.hpp) (or a focused `variant_utils.hpp`), **delete** `collect_vector.hpp` and its orphaned test in `stage1_contracts.cpp`, and re-introduce `collect_vector` only when a real `std::views` pipeline needs materialization.

### `A1-MF-02` [**Must Fix**] — Python Ceremony DTOs Typed as `object`, Zone 1 Escape Hatch, and Double-Parse Churn

- **Locations**:
  - [`src/python/prologue/common/schema.py:239-240`](file:///home/prologue/src/python/prologue/common/schema.py#L239-L240): `if schema is object: return lambda raw, _path: raw`
  - [`src/python/prologue/common/sglang_contract.py:137-206,248-330`](file:///home/prologue/src/python/prologue/common/sglang_contract.py#L137-L206): 9 throwaway DTO dataclasses (`_Contract`, `_Action`, `_Port`, `_Signal`, `_ResourceCall`, `_Operand`, `_Collective`, `_IPC`, `_Opcode`) where **20 of 29 fields are typed `object`** solely to check closed keys, followed immediately by imperative `parse_as(...)` re-validation in `parse_contract()`.
  - [`src/python/prologue/host/libraries/templates.py:8,11-15,59-62`](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L8-L62): `_Initialization` types all 3 fields as `object`, runs `parse_as(_Initialization, ...)` on a freshly sliced dict, then immediately calls `to_wire(initialization)` (a pure no-op round-trip). Also imports private `_TemplateBinding`, `_TemplateIndex`, `_TemplateObservation` across module boundary from `release.py:8` (broken encapsulation / shallow split).
  - [`src/python/prologue/host/libraries/release.py:91-134,309,459-512`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L91-L134):
    - Line 91 parses `manifest = parse_as(_AddressedLibrary, template)` (building nested `MappingProxyType` trees), then lines 95–131 **discard `manifest.objects`/`manifest.bindings`** and traverse raw `template["objects"]` / `template["bindings"]` directly!
    - Line 98 `if objects.keys() != domains.keys():` is **dead code** because `_AddressedObjects` already enforces exact closed keys.
    - Line 309 converts `MappingProxyType` back to mutable `dict(row)` because `schema.py:_object` rejects `MappingProxyType`.
    - `write_shard` (`release.py:459`) builds a raw dict → `parse_as(TemplateShard)` → `publish` (`release.py:491`) converts back via `.document()` → `cls(directory, document)` (`release.py:511`) re-parses the entire index a second time!
- **Root Cause**: Treating `parse_as(...)` as a compliance checkbox instead of designing a **deep boundary module**. Adding `schema is object` hollowed out Zone 1 so imperative validators could keep working on raw dicts while nominally passing a `parse_as` hygiene audit.
- **Concrete Redesign**:
  1. **Delete `if schema is object:`** from `schema.py` (replace with an explicit `OpaqueJson` marker type *only* for genuinely uninspected pass-through blobs that Zone 2 never indexes, validated for JSON-serializability).
  2. In `sglang_contract.py`, replace the 9 `object`-typed ceremony shells with **real typed dataclasses** (`framework: Literal["sglang"]`, `schema_version: Literal[2]`, `action_kinds: tuple[_Action, ...]`, `role: ActionRole` `StrEnum`, etc.) so `parse_as(_Contract, doc)` does all structural & type parsing in **one pass** and `parse_contract()` only enforces cross-table semantic invariants (uniqueness, port/signal referential integrity, collective rules).
  3. Collapse `TemplatePublication` / `TemplateCatalog` boundary leakage: make `TemplateBinding`, `TemplateIndex`, `TemplateObservation` public cohesive value types owned by `release.py` (or merge the tiny 182-LOC `templates.py` publication assembler into `release.py` / expose a single `TemplateCatalog.mutate(...)` deep interface), accept `TemplateIndex` directly in `TemplateCatalog.__init__` without `.document()` → `parse_as` double round-tripping, and delete `_Initialization` (replace with a typed `InitializationRecord` with actual field schemas or explicit key check).

### `A1-SI-01` [**Should Improve**] — Speculative Single-Adapter `Protocol` Seams Violate the Two-Adapter Rule

- **Locations**:
  - [`src/python/prologue/common/interfaces.py:20-71`](file:///home/prologue/src/python/prologue/common/interfaces.py#L20-L71): `DeviceAPI`, `DeviceRuntime`, `Deployment`, `PlatformBackend` — **only 1 implementation** exists (`AscendDeviceRuntime` / `AscendPlatformBackend` in [`ascend/backend.py:26-88`](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/backend.py#L26-L88)), and **17 of 27 attributes** are untyped `type` (`markers: type`, `profiling: type`, `trace: type`, etc.), providing zero static checking.
  - [`src/python/prologue/host/libraries/increment.py:53-70`](file:///home/prologue/src/python/prologue/host/libraries/increment.py#L53-L70): `NativeRecording` and `EvidenceQualifier` — single concrete callers plus `SimpleNamespace` test doubles (`stage2.py:1628,1636`).
  - [`src/python/prologue/host/acquisition/adapters.py:8-30`](file:///home/prologue/src/python/prologue/host/acquisition/adapters.py#L8-L30): `ProductionAdapter` and `CostSampleAdapter` — single adapter (`SGLang` `HostAdapter`).
  - **Contrast (Legitimate Seam)**: [`src/python/prologue/host/performance/backends.py:18`](file:///home/prologue/src/python/prologue/host/performance/backends.py#L18) (`ModelBackend(ABC)`) has **2 real owned variants** (`BoundedCurve`, `LinearRegression`) and rightly uses `ABC` per `python-dev/SKILL.md:72`.
- **Skill Guidance (`codebase-design` + `ponytail` + `python-dev`)**: Do not define a seam `Protocol` before a second concrete adapter exists; for owned multi-implementation seams (`>= 2` variants), prefer `ABC` over `Protocol`; reserve `Protocol` strictly for unowned external duck-typed objects (e.g., `torch.npu` / `torch.cuda` module APIs).
- **Recommendation**: Keep `DeviceAPI` (models unowned external PyTorch/Ascend device module), tighten or defer `DeviceRuntime`/`PlatformBackend` until a second platform (CUDA/ROCm) is implemented instead of maintaining 17 `: type` placeholders, and keep `NativeRecording`/`EvidenceQualifier` minimal or inline until a second recording implementation exists.

### `A1-SI-02` [**Should Improve**] — Duplicated Shallow Helpers, Static-Only Namespaces & Dead Python 3.10 Fallback

- **Locations**:
  1. **Duplicate closed+required C++ object checker**: Identical `fields(cursor, keys)` helper copy-pasted in [`member_map.cpp:17-27`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L17-L27) and [`adapters/sglang/contract.cpp:27-35`](file:///home/prologue/src/engine/adapters/sglang/contract.cpp#L27-L35), while [`json.hpp:42`](file:///home/prologue/src/engine/core/contracts/json.hpp#L42) only provides `require_fields` (unknown-key check only). **Fix**: Add `JsonCursor::require_exact_fields(keys)` once in `json.hpp` and delete both local duplicates.
  2. **3× duplicated open-key dict-slicing workaround**: [`increment.py:47-50`](file:///home/prologue/src/python/prologue/host/libraries/increment.py#L47-L50) (`_publication_fields`), [`native.py:58,262`](file:///home/prologue/src/python/prologue/host/runtime/native.py#L58), [`templates.py:59-61`](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L59-L61) manually slice `{k: raw[k] for k in ...}` before calling `parse_as` because `schema.py` lacks an explicit `parse_as(..., allow_extra=True)` option for additive/open wire envelopes (like `--version-json`). **Fix**: Support an explicit `allow_extra: bool = False` (or `extra="ignore"`) parameter on `parse_as` for documented additive contracts, eliminating manual slicing boilerplate.
  3. **Zero-state static-only classes (Javaisms)**: `CoarseProjection` ([`projection.hpp:18`](file:///home/prologue/src/engine/core/graph/projection.hpp#L18)), `NativeTemplates` ([`adapters/sglang/templates.hpp:17`](file:///home/prologue/src/engine/adapters/sglang/templates.hpp#L17)), `TemplateCompiler` ([`production.hpp:28`](file:///home/prologue/src/engine/core/templates/production.hpp#L28)), `PipelineABI` ([`pipeline_calls.py:121`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py#L121)). Prefer free functions in a namespace/module unless state or polymorphism is present.
  4. **Dead Python 3.10 fallback**: [`native.py:170,174-178`](file:///home/prologue/src/python/prologue/host/runtime/native.py#L170-L178) checks `hasattr(hashlib, "file_digest")` and defines `_digest(stream)`. Both `pyproject.toml` and `docker/images/sglang/pyproject.toml` require `Python >= 3.11`, where `hashlib.file_digest` is unconditionally in stdlib. Delete `_digest`.

---

## 2. Axis 2 — C++23 GCC 13.3 Purity, Zero-Scar Check & Empirical Binary Bloat Diagnosis (`modern-cpp` + `modern-code-paradigm`)

### Empirical ELF & Symbol Forensics (Fresh Measurements on `build/clean-stage2/`)

| Metric | `prologue` | `prologue_local_graphs` | Source / Command |
| :--- | ---: | ---: | :--- |
| **Total binary size** | **6,545,368 B** (`+315,360 B` vs v5) | **5,116,536 B** (`+173,416 B` vs v5) | [`release-gates.log:4-5`](file:///home/prologue/build/stage25b-wave2/release-gates.log#L4-L5) |
| **`.text` section** | 4,310,360 B (`0x41c558`) | — | `readelf -S -W build/clean-stage2/prologue` |
| **`.eh_frame` section** | 446,420 B (`0x06cfd4`) | — | `readelf -S -W build/clean-stage2/prologue` |
| **`.symtab` + `.strtab`** | 494,208 B + **662,241 B** (`1.16 MB` unstripped) | — | `readelf -S -W build/clean-stage2/prologue` |
| **`<format>` / `<print>` symbols** | **0** | **0** | `nm -C \| grep -cE 'std::(__format\|format_to\|vformat\|basic_format)'` |
| **`Result`/`Diagnostic`/`JsonCursor`/`read_record` in `.text`** | **318 symbols = 191,988 B** | — | `nm --size-sort -C -S` |
| **Largest cleanroom `.o` files** | `selection.cpp.o` (**469 KB**), `library.cpp.o` (**465 KB**), `graph.cpp.o` (**460 KB**) | — | `find build/clean-stage2 -name '*.o'` |
| **Single largest mangled lambda symbol** | `verify_rebindings` recursive generic lambda = **8,076 B `.text`** + **~1.9 KB symbol name** | — | `nm --size-sort -C -S` |

### `A2-MF-01` [**Must Fix**] — Root Cause of `+315,360 B` Binary Bloat: Inline 88 B `Diagnostic` in Every `Result<T>` + Eager `read_record<T>` + Header-Only Template Proliferation

- **Locations**:
  - [`src/engine/core/contracts/diagnostic.hpp:37-57`](file:///home/prologue/src/engine/core/contracts/diagnostic.hpp#L37-L57) (`Diagnostic`, `Result<T>`, `read_record<T>`)
  - [`src/engine/core/contracts/json.hpp:224-279,303-319`](file:///home/prologue/src/engine/core/contracts/json.hpp#L224-L279) (`JsonCursor::read<T>`, `read_rows`)
  - [`src/engine/core/templates/bindings.cpp:170-260`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L170-L260) (`verify_rebindings` recursive generic lambda)
- **Empirical Root Cause (3 Compounding Factors)**:
  1. **88-byte non-trivial `Diagnostic` passed by value in every `std::expected<T, Diagnostic>`**: `Diagnostic` contains `ErrorCode` (4 B + 4 B pad) + `std::string pointer` (32 B) + `std::string detail` (32 B) + `std::shared_ptr<const StructuredValue> template_gap` (16 B) = **88 bytes**. Consequently, **every `Result<int64_t>` or `Result<void>` is 96 bytes**—6× too large for AArch64 `x0`/`x1` register return! Every single cleanroom function spills return values through a hidden `x8` sret stack buffer and emits inline `std::string` + atomic `shared_ptr` refcount destruction and `.eh_frame` unwind landing pads at every call site. Worse, `template_gap` is constructed at **only 1 site** ([`selection.cpp:1004`](file:///home/prologue/src/engine/core/templates/selection.cpp#L1004)) and read at **only 1 site** ([`result_bridge.hpp:36`](file:///home/prologue/src/engine/core/legacy/result_bridge.hpp#L36)), yet taxes every `Result` across the entire engine!
  2. **Eager variadic `read_record<T>(Result<Fields>...)` (41 call sites)**: Evaluates all `N` `Result<Field>` arguments eagerly in **unspecified C++ evaluation order** (keeping up to `6 × 96 B = 576 B` of simultaneous `std::expected` temporaries alive on stack with nested EH landing pads), copies `*failure` instead of moving it (`diagnostic.hpp:55`), and generates a separate template instantiation per field-type tuple.
  3. **Header-only `JsonCursor::read<T>` & generic recursive lambdas**: `read_rows<TemplatePort, lambda>` = `4,068 B`, `read_rows<TemplateCall, lambda>` = `4,364 B`, `sglang::rows<lambda#6>` = `6,592 B`, `verify_rebindings` recursive `auto&&` lambda = `8,076 B` + gigantic `.strtab` mangling.
- **Concrete Redesign** (expected to reclaim `~180–250 KB` of `.text` + `.eh_frame` + `.strtab`, pulling `prologue` back near or below v5 size):
  1. **Box `Diagnostic` on the cold error path** and **delete `template_gap` from `Diagnostic`**:
     ```cpp
     struct Diagnostic {
         ErrorCode code;
         std::string pointer;
         std::string detail;
     };

     class Error {
         std::unique_ptr<Diagnostic> data_;
     public:
         Error(ErrorCode code, std::string pointer, std::string detail)
             : data_(std::make_unique<Diagnostic>(code, std::move(pointer), std::move(detail))) {}
         const Diagnostic & operator*() const noexcept { return *data_; }
         const Diagnostic * operator->() const noexcept { return data_.get(); }
     };

     template<class T>
     using Result = std::expected<T, Error>;
     static_assert(sizeof(Error) == sizeof(void *));
     static_assert(sizeof(Result<std::int64_t>) <= 16);
     ```
     - Happy path allocates **zero heap bytes** and fits `Result<int64_t>` / `Result<void>` / `Result<const T*>` directly in AArch64 registers (`x0`, `x1`).
     - Move `TemplateGap` exclusively to `SelectionResult = std::variant<TemplateEntry, SelectionGap>` (`select_result`), updating the single bridge caller in `result_bridge.hpp` instead of smuggling `shared_ptr<StructuredValue>` inside every `Diagnostic`.
  2. **Replace `read_record<T>(...)` with sequential short-circuit binding** (or a macro-free `PROLOGUE_TRY` / out-of-line helper returning early on the first failure without keeping N `std::expected` temporaries alive simultaneously).
  3. **Out-of-line common `JsonCursor::read<T>` instantiations** (`bool`, `int64_t`, `size_t`, `double`, `string`, `vector<string>`, `vector<size_t>`, `set<string>`, `set<size_t>`, `map<string, int64_t>`) via `extern template` in `json.hpp` + explicit instantiations in `json.cpp`, and convert recursive generic `auto` lambdas (`verify_rebindings`, `serial_lanes`) into small private member functions inside anonymous-namespace structs.

### `A2-MF-02` [**Must Fix**] — Zero-Throw Illusion: 224 Cleanroom `.at()`/`.get<T>()` Calls & Release-Build Silent Integer Wrap

- **Locations**:
  - **224 occurrences** of `.at(...)` / `.get<...>()` in `src/engine/core/{contracts,graph,templates}` and `src/engine/adapters`.
  - **Directly exploitable untrusted-input throws inside `Result<T>` cleanroom functions**:
    - [`src/engine/core/templates/bindings.cpp:215-225`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L215-L225): `parallel->at("rank")`, `role->get<std::string>()`, `actual->at("members")`, `actual->at("channel")` throw `std::out_of_range` / `std::bad_variant_access` straight out of `Result<void> verify_rebindings(...)` if `environment` or `bindings` omits or mistypes fields.
    - [`src/engine/adapters/sglang/templates.cpp:51-53,127-128,189-190,227,237-238,272,282-296`](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L225-L296): `graph.environment->at("framework")`, `owner.bindings.at("local_implementation")`, `bindings.get_or("action", false)`, `bindings.at("condition").members()`, `bindings.at("segment")`, `bindings.at("device_wait").get<bool>()`, `info.work->at("context").at("wait_stream").get<std::string>()`, `bindings.at("streams")`, `bindings.at("collective")`, `bindings.at("dtype")` — every one throws on malformed graph input instead of returning `Result<TemplateDeclarations>` errors.
    - [`src/engine/core/templates/production.cpp:244,472,480,483`](file:///home/prologue/src/engine/core/templates/production.cpp#L472): `declaration.at("input").get<std::string>()`, `frame.bindings.at("state_input").get<std::string>()`, `epochs->at(...)`, `work->at(...)`.
    - [`src/engine/core/templates/library.cpp:57-60`](file:///home/prologue/src/engine/core/templates/library.cpp#L57-L60) & [`src/engine/core/graph/wire_ids.hpp:72`](file:///home/prologue/src/engine/core/graph/wire_ids.hpp#L72).
  - **Release-build (`-DNDEBUG`) silent integer wrap & precision loss**:
    - [`src/engine/core/contracts/json.hpp:128,132,168-172`](file:///home/prologue/src/engine/core/contracts/json.hpp#L125-L135): `StructuredValue::integer()` uses `assert(std::in_range<std::int64_t>(input)); return static_cast<std::int64_t>(input);` and `StructuredValue::get<T>()` uses `assert(std::in_range<T>(stored));` and `assert(converted < 0x1p63 && ...)`. Under `-DNDEBUG` (all Release builds), these `assert`s vanish completely—converting negative `int64_t` via `.get<std::size_t>()` silently wraps to `~1.8e19`!
- **Root Cause**: Stage 2.5(b)'s hygiene scan checked `rg '\bthrow\b|\btry\b|\bcatch'` (`hygiene.sh:8`), which misses implicit standard-library throws from `std::map::at`, `std::vector::at`, `std::variant::get`, and `std::expected::value()`.
- **Concrete Redesign**:
  1. Replace every untrusted `.at(...)` / `.get<T>()` / `.get_or(...)` in cleanroom `Result<T>` functions with `JsonCursor::field(...)` / `optional_field(...)` / `read<T>()` / `as<T>()`.
  2. Mark `StructuredValue::at(...)` / `get<T>()` / `get_or(...)` as legacy/test-only or remove them from cleanroom headers altogether (add a cleanroom grep gate banning `->at(` / `\.at("` / `\.get<` on `StructuredValue`).
  3. Replace the `assert`-only `StructuredValue(Integer)` narrowing constructor with `std::signed_integral` (or an explicit `checked_int64(size_t)` factory returning `Result<StructuredValue>`).

### `A2-MF-03` [**Must Fix**] — `without_fields(...)` Grep-Evasion DOM-Stripping & Round-Trip Comparisons (Law 1 Regression)

- **Locations**:
  - [`src/engine/core/contracts/json.hpp:175-180`](file:///home/prologue/src/engine/core/contracts/json.hpp#L175-L180): `without_fields(const StructuredValue &, initializer_list<string_view>)` — called **21 times** across cleanroom C++!
  - Deep-copy chains on the same object:
    - [`production.cpp:469,473,587,589`](file:///home/prologue/src/engine/core/templates/production.cpp#L469-L473): strips `"rebinding"`, `"state_input"`, `"prebuilt_map"`, `"prebuilt_member"` via **4 sequential full-map deep copies** of `frame.bindings`.
    - [`adapters/sglang/templates.cpp:377,382,386,390,402,423-424,438-439`](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L377-L440): up to **5 sequential deep copies** of `facts` and nested `environment` maps.
  - **Serialize-to-DOM-just-to-strip** (direct Law 1 violation):
    - [`graph.cpp:463`](file:///home/prologue/src/engine/core/graph/graph.cpp#L463): `without_fields(slot.document(), {"owner_scope"})` — serializes `StateSlot` to DOM solely to drop one field.
    - [`bindings.cpp:111`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L111): `without_fields(frame.communication->document(), {"peer_rows"})` — serializes `CommunicationGroup` solely to drop `peer_rows`.
    - [`identity.cpp:42`](file:///home/prologue/src/engine/core/templates/identity.cpp#L42): `without_fields(definition.document(), {"parameters", "children"})` — serializes entire `TemplateDefinition` solely to drop two top-level keys.
  - **Redundant DOM round-trips where typed equality already exists**:
    - [`local.cpp:71`](file:///home/prologue/src/engine/core/templates/local.cpp#L71): writes `target.document() == lane.document()` even though `Resource` **already has `operator== = default`** ([`types.hpp:94`](file:///home/prologue/src/engine/core/graph/types.hpp#L94))!
    - [`local.cpp:260`](file:///home/prologue/src/engine/core/templates/local.cpp#L260): calls `group.document().at("agreements")` instead of encoding `group.agreements` directly.
    - [`validation.cpp:348`](file:///home/prologue/src/engine/core/templates/validation.cpp#L348): constructs a `StructuredValue` purely as a `std::set` dedup key instead of defaulting `<=>` on `StateBindings`.
- **Root Cause**: Stage 2.5(b) banned `.members().erase` via grep (`hygiene.sh:8`), so the implementation introduced `without_fields(...)`—a slower, allocating equivalent that preserves the exact serialize-and-strip anti-pattern.
- **Concrete Redesign**:
  1. Give `StateSlot`, `CommunicationGroup`, and `TemplateDefinition` explicit projection encoders (e.g., `slot.local_document()`, `definition.graph_document()`, `group.agreements_document()`—or `struct` serialization options) instead of serialize-then-strip.
  2. Replace `local.cpp:71` with `target == lane`, `validation.cpp:348` with `operator<=> = default` on `StateBindings`, and build filtered `SortedObject`s in a **single pass** (or pass a single exclusion list once) where wire projection is genuinely required.

### `A2-MF-04` [**Must Fix**] — `CoarseGraph` Broken Value Semantics & Uncached `contract_identity()` Recomputation

- **Locations**:
  - [`src/engine/core/graph/graph.hpp:127-154`](file:///home/prologue/src/engine/core/graph/graph.hpp#L127-L154) (`CoarseGraph`)
  - [`src/engine/adapters/sglang/contract.cpp:252,262-265`](file:///home/prologue/src/engine/adapters/sglang/contract.cpp#L252-L265) (`read_library`, `contract_identity`)
- **Defects**:
  1. `CoarseGraph` stores `const std::shared_ptr<const GraphBuilder> topology_` **plus 6 `const T&` reference members** (`environment`, `resources`, `scopes`, `events`, `work`, `edges`). Having reference members and a `const` `shared_ptr` member **implicitly deletes both copy-assignment and move-assignment**, silently turns moves into atomic refcount increments on `topology_`, and adds 48 bytes of redundant self-referential pointers to every handle.
  2. `sglang::contract_identity()` calls `sha256(contract_bytes()).value()` and `content_id(DigestDomain::shared, contract()).value()` **on every call** (including inside every `sglang::read_library()` invocation at line 252)—re-canonicalizing the 760-line JSON DOM and computing two SHA-256 digests repeatedly while using throwing `.value()`.
- **Concrete Redesign**:
  1. Replace the 6 reference members on `CoarseGraph` with zero-overhead inline `const` accessors (or if public field syntax is temporarily retained for downstream stages, drop `const` on `topology_` and explicitly manage copy/move—though `const` accessors restoring Rule of Zero are strictly cleaner per `modern-cpp`).
  2. Cache `std::string raw_sha256`, `std::string shared_digest`, and `StructuredValue identity` inside `struct Contract` once in `loaded()`, eliminating repeated hashing and `.value()`.

### `A2-SI-01` [**Should Improve**] — Uninitialized Locals, Bypassed `checked_add`, Pointer-Dropping `read_rows`, and Missing CMake Hardening Flags

- **Locations**:
  - [`checked_duration.hpp:11,18`](file:///home/prologue/src/engine/core/contracts/checked_duration.hpp#L11), [`member_map.cpp:73-74`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L73-L74), [`guard.cpp:122`](file:///home/prologue/src/engine/core/templates/guard.cpp#L122): uninitialized `std::int64_t` locals (`result`, `sum`, `limit`) passed to `__builtin_*_overflow`; `member_map.cpp:74` uses raw `__builtin_add_overflow` instead of reusing `checked_add`.
  - [`json.hpp:303-319`](file:///home/prologue/src/engine/core/contracts/json.hpp#L303-L319): `parse_field` and `read_rows` pass `const StructuredValue &` instead of a child `JsonCursor`, discarding RFC 6901 array/field pointer provenance for nested diagnostics; `read_rows` uses an out-parameter without clearing `result`.
  - [`CMakeLists.txt:100`](file:///home/prologue/CMakeLists.txt#L100): omits `-Werror` (relying on external `CMAKE_CXX_FLAGS`) and omits `modern-cpp` hardening flags (`-fstack-protector-strong`, `-ftrivial-auto-var-init=zero`, `-D_GLIBCXX_ASSERTIONS` in Debug/CI builds).

### `A2-N-01` [**Note**] — `stage1_headers.hpp` List Drift

- [`src/engine/tests/stage1_headers.hpp`](file:///home/prologue/src/engine/tests/stage1_headers.hpp) omits `collect_vector.hpp`, `indexed_table.hpp`, and `serial_lane.hpp` (currently mitigated because `header_audit.cmake` globs `*.hpp` independently, so `stage1_headers.hpp` itself is redundant unless generated or trimmed when `collect_vector.hpp`/`indexed_table.hpp` are removed).

---

## 3. Axis 3 — Python 3.11+ Engineering Quality (`python-dev` + `modern-python`)

### `A3-MF-01` [**Must Fix**] — `schema.py` Type-Soundness Defects & Untyped Public Interfaces

- **Locations**:
  - [`src/python/prologue/common/schema.py:80-83,239-240,259-272`](file:///home/prologue/src/python/prologue/common/schema.py#L80-L272)
  - Untyped functions/methods across [`schema.py`](file:///home/prologue/src/python/prologue/common/schema.py), [`sglang_contract.py`](file:///home/prologue/src/python/prologue/common/sglang_contract.py), [`release.py`](file:///home/prologue/src/python/prologue/host/libraries/release.py), [`templates.py`](file:///home/prologue/src/python/prologue/host/libraries/templates.py), [`store.py`](file:///home/prologue/src/python/prologue/host/libraries/store.py), [`native.py`](file:///home/prologue/src/python/prologue/host/runtime/native.py), and [`native_callbacks.py`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py).
- **Verified Bugs & Violations**:
  1. `schema.py:262`: `if is_dataclass(value):` returns `True` for a **dataclass type object** (`is_dataclass(MyModel) is True`), crashing on `getattr(MyModel, field.name)`. Must guard `is_dataclass(value) and not isinstance(value, type)`.
  2. `schema.py:239-240`: `if schema is object:` silently passes unvalidated raw structures through Zone 1 (also cited in `A1-MF-02`).
  3. `schema.py:81`: `_object` enforces `type(raw) is not dict`, rejecting `MappingProxyType`—forcing `release.py:309` to defensively copy immutable proxies back into mutable `dict`s. Accept `dict | MappingProxyType` cleanly.
  4. `schema.py:268-271`: `to_wire` on `frozenset` performs a lazy circular import `from prologue.common.io import canonical_utf8` on every call; extract canonical sorting/keying cleanly without an import cycle.
  5. **Missing type annotations**: `python-dev/SKILL.md:63` mandates type annotations on all functions, methods, parameters, and return types; almost none of the Stage 2.5(b) Python methods (`parse_contract`, `template_projection`, `LibraryStore.*`, `NativeEngineRunner.*`, `to_wire`, `child_pointer`) carry full parameter/return annotations.

### `A3-MF-02` [**Must Fix**] — Leaked `KeyError`/`TypeError` in `release.py` & 9 Remaining Broad `except` Handlers Missed by Narrow Hygiene Scan

- **Locations**:
  - [`src/python/prologue/host/libraries/release.py:163-286`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L163-L286): `_check_definition` and `_check_projection` directly index unvalidated `legacy_projection` raw dicts (`definition["resources"]`, `port["wait"]["resource"]`, `projected["guard"]["extents"]`, `frame["pool_slots"]`). Stage 2.5(b) removed the broad `except (KeyError, TypeError)` wrapper—good—but without replacing `legacy_projection: Mapping[str, object]` with typed schemas, malformed projection JSON now leaks raw `KeyError`/`TypeError` (which are **not** subclasses of `ValueError`/`ContractError`) straight out of `template_projection()`.
  - [`build/stage25b-wave2/hygiene.sh:10`](file:///home/prologue/build/stage25b-wave2/hygiene.sh#L10): Stage 2.5(b) only scanned 6 subtrees (`common`, `host/libraries`, `host/runtime`, `workers`, `sglang/{abi,shared}`) rather than all of `src/python/prologue/` as mandated by `codex-guardrails-and-gates.md:31`. A full-tree scan finds **10 matches** still remaining:
    - [`verification/core/source.py:510,606,624,659,683`](file:///home/prologue/src/python/prologue/verification/core/source.py#L510) (5× `except (OSError, ValueError, KeyError, [IndexError,] TypeError)`)
    - [`verification/structure/local_graphs.py:141,151`](file:///home/prologue/src/python/prologue/verification/structure/local_graphs.py#L141) (2×)
    - [`verification/structure/execution_inputs.py:378`](file:///home/prologue/src/python/prologue/verification/structure/execution_inputs.py#L378) (1×)
    - [`verification/autonomous/autonomous.py:110`](file:///home/prologue/src/python/prologue/verification/autonomous/autonomous.py#L110) (1×)
    - [`integrations/frameworks/sglang/abi/hooks.py:196`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py#L196) (`except (AttributeError, TypeError):` — note: check whether this is a legitimate reflection probe on unowned objects; if so, narrow to `getattr`/`inspect` instead of catching `TypeError`).
  - [`common/observation.py:86-87,94`](file:///home/prologue/src/python/prologue/common/observation.py#L86-L94): calls `parse_as(int, expression)` purely as a roundabout exception thrower instead of raising `ContractError` directly.
- **Concrete Redesign**:
  1. Parse `legacy_projection` through typed `@dataclass` models in `release.py` so every missing/mistyped key raises `ContractError(ErrorCode.INVALID_VALUE, ..., pointer)` instead of leaking `KeyError`/`TypeError`.
  2. Eliminate the 9 broad `except (..., KeyError, IndexError, TypeError)` handlers in `verification/` by validating inputs via `parse_as` at the verifier entrypoints (or track them explicitly as a tracked Stage 3 gate if out of Stage 2 scope—never silently exclude them from the repo-wide hygiene scan!).

### `A3-SI-01` [**Should Improve**] — Raw String Closed Sets Instead of `StrEnum`, `ErrorCode` `UP042` Debt, and 35 `from __future__ import annotations` Files

- **Locations**:
  - Closed string sets still using raw strings / `Literal[...]` instead of `StrEnum`: `sglang_contract.py` (`role`, `direction`, `use`, `rule`, `opcode.role`), `release.py` (`_TemplateResource.kind`, `_OverlapPair.status`), `hooks.py` (`HookSpec.mode`), `pipeline_calls.py` (`_Message.direction`, `stream_roles`), `observation.py` (`direction`, `use`, `placement`).
  - [`common/diagnostic.py:6`](file:///home/prologue/src/python/prologue/common/diagnostic.py#L6): `class ErrorCode(str, Enum):  # noqa: UP042` pinned by [`stage1.py:111`](file:///home/prologue/src/engine/tests/stage1.py#L111) (`assert str(ErrorCode.INVALID_VALUE) == "ErrorCode.INVALID_VALUE"`). Check whether any external consumer genuinely relies on the `"ErrorCode.INVALID_VALUE"` string form; if only internal tests do, migrate cleanly to `StrEnum` (where `str(e) == e.value`) and drop `# noqa: UP042`.
  - **35 files** in `src/python/prologue/` still carry `from __future__ import annotations`—including 3 Stage 1/2 files ([`common/observation.py:3`](file:///home/prologue/src/python/prologue/common/observation.py#L3), [`sglang/shared/calls.py:3`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py#L3), [`sglang/shared/pipeline_calls.py:3`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py#L3)). This directly contradicts `python-dev/SKILL.md:69` ("Never use `from __future__ import annotations` — it breaks runtime type inspection (`get_type_hints()` in `schema.py`!)"), and was accidentally encouraged by Paradigm v1.0's own [`python311-boundaries.md:8`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/python311-boundaries.md#L8). Reconcile in Paradigm v2.0 and strip from all Stage 1/2 modules.

### `A3-N-01` [**Note**] — Offline Packaging & `modern-python` Pragmatism

- Both [`pyproject.toml`](file:///home/prologue/pyproject.toml) and [`docker/images/sglang/pyproject.toml`](file:///home/prologue/docker/images/sglang/pyproject.toml) consistently target `requires-python = ">=3.11"` (matching [`docker/images/base/sglang/Dockerfile:4`](file:///home/prologue/docker/images/base/sglang/Dockerfile#L4) `PYTHON_VERSION=py3.11`) with zero third-party runtime dependencies. Keeping `setuptools` for offline `--no-build-isolation` wheel installs is pragmatic; adopt `ruff` + `ty` strictly as dev-side gates (`pyproject.toml` `[tool.ruff]` / `[tool.ty]`) without breaking offline container builds. Note that [`docker-cold.log`](file:///home/prologue/build/stage25b-wave2/docker-cold.log) verified Stage 1 (`sglang-patched`, patching `third_party/sglang` cleanly), not Stage 2 (`install_sglang.sh`, which fetches `flash-attention-npu` from GitHub).

---

## 4. Axis 4 — Zero-Dependency Deterministic Seeded PBT & Test Audit (`property-based-testing` + `verification-before-completion`)

### Empirical Timing Discovery (Why PBT Fits Comfortably Under `< 2.0 s`)

Inspection of [`build/stage25b-wave2/release-gates.log`](file:///home/prologue/build/stage25b-wave2/release-gates.log) and `release-gates-attempt-{1..4}.log` reveals a crucial fact:
- **All 3 compiled C++ test binaries combined** (`stage1_contracts_test`, `stage2_templates_consumer`, `stage2_sglang_consumer`) execute in **52.7 ms (`0.052717 s`)** (`release-gates.log:6`)!
- Meanwhile, the 5 Python CTest suites hit **`1.96–2.01 s`** on Python 3.12 (violating `< 2.0 s` on attempts 1–3 and during `prologue-cli self-check` at `2.01 s`, `release-gates.log:51`) and **`3.22 s`** on Python 3.11 (`ctest311.log:18`), dominated by spawning dozens of `prologue` subprocesses.
- **Implication**: Putting our deterministic seeded algebraic PBT suites inside compiled C++ (`< 100 ms` for thousands of generated cases) plus pure in-process Python (`< 30 ms`, zero subprocesses) upgrades verification from L3 to **L5** with **zero risk to the `< 2.0 s` CTest gate**.

### `A4-MF-01` [**Must Fix**] — Existing Stage 2 Tests Directly Masked Live Semantic Bugs (L3 Narrow Fixtures, Zero L5 Algebraic Coverage)

- **Concrete Missed-Bug Evidence**:
  1. **`deep_selection_memo()` ([`stage2_templates.cpp:696-728`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L696-L728))**: Builds `library.entries = {{"query", {}, root, {}}, {"query", {}, root, {}}}`—two entries pointing to the **exact same `TemplateDefinition`**, so `&body->children[0]` is pointer-identical across both entries. It therefore reports `memo.hits == depth` and **completely missed** that `MemoSite` keys on raw `const TemplateCall * caller` (`selection.cpp:820`), yielding **0% cache hits** across distinct parent `TemplateDefinition`s (`A5-MF-03`)!
  2. **`selection_key_projections()` ([`stage2_templates.cpp:730-787`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L730-L787))**: Only ever compares **2 entries** (`source` vs `changed`) in 2 orders (`reversed ∈ {false, true}`). It never tests `3` entries `(F1, child_ambiguity, F2)` across all `3! = 6` permutations, so it **completely missed** the non-commutativity of `FrameChoice::merge` (`A5-MF-01`) and `Cuts::add` (`A5-MF-02`)!
  3. **Zero seeded property tests exist** across all C++ and Python tests (`stage1_contracts.cpp`, `stage2_templates.cpp`, `stage2_sglang.cpp`, `stage1.py`, `stage2.py`); `stage1_contracts.cpp:103` spends coverage testing the unused `IndexedTable`/`collect_vector` primitives instead of algebraic laws of real production kernels.
  4. **Weak single-vector negative coverage on untrusted C++ inputs**: Neither `stage2_templates.cpp` nor `stage2_sglang.cpp` fuzzes missing/mistyped JSON fields into `verify_rebindings`, `NativeTemplates::describe`, or `TemplateLibrary::read`, which is why the throwing `.at()`/`.get<T>()` paths in `A2-MF-02` went undetected.

### `A4-SI-01` [**Should Improve**] — Concrete Zero-Dependency Seeded PBT Architecture (C++23 `std::mt19937_64` + Python `random.Random(seed)`)

Because offline containers do not ship `hypothesis` or `rapidcheck`, introduce a tiny (~60-line) reusable deterministic seeded harness in C++ (`src/engine/tests/pbt_seed.hpp`, `std::mt19937_64` with `PROLOGUE_PBT_SEED` override + fixed default seed `0x50524F4C4F475545ULL` + failure printout of `(seed, trial, minimal_input)` for 1-command replay) and Python (`random.Random(seed)` in `stage1.py` / `stage2.py`, in-process only). Each suite below obeys `property-based-testing` discipline (**non-tautological properties**, **zero vacuous filter rejection**, **zero reimplementation of the SUT**):

| Suite | Location & Budget | Generator (Constructive, Zero Discard) | Non-Tautological Algebraic Properties |
| :--- | :--- | :--- | :--- |
| **1. Canonical JSON & SHA-256 Parity** | `stage1_contracts.cpp` (500 trials, ~15 ms) + in-process `stage1.py` (200 trials, ~15 ms) | Recursive AST generator bounded by depth `<= 5`: `null`, `bool`, extreme `int64` (`MIN`, `MAX`, `±2^53 ± 1`), finite `double` (`-0.0`, `+0.0`, subnormals, `1e±100`), UTF-8 strings with control chars (`\x00..\x1f`, `"`, `\`, `~`, `/`, surrogate-free multi-byte), shuffled object keys. | (a) `parse(canonical_utf8(v)) == v` (with `-0.0 → 0.0` normalization); (b) **Idempotence**: `canonical_utf8(parse(canonical_utf8(v))) == canonical_utf8(v)`; (c) **Key-permutation invariance**: shuffling all nested map insertion orders yields byte-identical `canonical_utf8` and `content_id`; (d) **Cross-language oracle**: feed 50 seeded JSON payloads via one batch call (`prologue` stdin/file) and assert byte-exact C++ == Python `canonical_utf8` and `content_id` across all 11 `DigestDomain`s. |
| **2. `TemplateSelection` Semilattice & Memo Oracle** | `stage2_templates.cpp` (300 trials, ~35 ms) | Constructive generator of small `TemplateLibrary` instances with 3–5 root entries and 2–3 distinct parent `TemplateDefinition`s calling a shared child family, mixing realizations (`F1`, `F2`, same-realization variants), guard failures, child ambiguities, and copy overflows. | (a) **Full permutation invariance (`n!`)**: for every permutation of `library.entries` (up to `4! = 24` per trial), `select_result` returns the exact same `ErrorCode`, error detail/site, `frame_address`, and `SelectionGap` JSON (`FrameChoice::merge` commutativity/associativity + `Cuts::add` order invariance); (b) **Differential memo oracle**: `select_result(..., memoize=true) == select_result(..., memoize=false)` on every query, AND when two distinct parent definitions share a child family, `memo.hits >= 1` and `memo.retained_bytes <= 512 KiB`; (c) **No-throw boundary safety**: mutated malformed `StructuredValue` inputs into `read`, `verify_rebindings`, `describe` NEVER escape as C++ exceptions (`std::out_of_range`/`std::bad_variant_access`). |
| **3. `GraphCoarsening` + `qualify_serial_lane` DAG Oracle** | `stage1_contracts.cpp` or `stage2_sglang.cpp` (200 trials, ~25 ms) | Constructive valid `NativeObservation` generator: `1..3` ranks, `1..4` serial/non-serial resources, monotonically ordered non-overlapping spans per serial lane, valid causal edges `(u < v)` across host/stream/submission/state, optional random ports & repeated `work_point`s, plus adversarial non-serial diamond & unsplit-skip mutations. | (a) **Causal reachability preservation**: for every pair of retained boundary events `(a, b)`, `reachable_in_coarse(a, b) == reachable_in_fine(a, b)` computed by an independent BFS oracle; (b) **Exact work conservation**: sum of `repeat_count` across emitted `GraphWork` equals total fine work spans, and no coarse repeat crosses a retained port or state cut; (c) **Input permutation invariance**: reversing/shuffling `resources`, `scopes`, `spans`, `dependencies` arrays produces identical `CoarseGraph::document()`; (d) **Serial-lane soundness**: every generated diamond or unsplit skip on a `serial=true` lane is rejected (`invalid_reference`/`cycle`). |
| **4. `MapMembers` / `ParamBinding` / `RowPacking` & Python Boundary State** | `stage2_templates.cpp` (250 trials, ~20 ms) + in-process `stage2.py` (`~15 ms`) | Linear index/row guards (including constant-folded & conjunctive forms like `["and", ["le", 1, "i"], ["le", "i", 1]]`), member arrays of size `0..8`, extreme `int64` values near `INT64_MAX`, plus randomized `PipelineSlot` event sequences (`select`/`retire`/`reset`/exception) and `schema.py` negative mutations. | (a) **Specialization determinism & overflow soundness**: `MapMembers::expand` agrees with a trivial independent reference evaluator on all non-overflowing rows and returns `ErrorCode::overflow` (never UB/wrap) on overflowing sums; (b) **`positions()` soundness**: for every branch `b` and index `i ∈ {0,1,2,3}`, if `b.guard(i, row) != 0` then `positions(b).mask` MUST include position class `i` (catches any false `PositionMask::none`/under-approximation!); (c) **Python `PipelineSlot` model check**: random sequences of `pp_slot`/`slot_selected`/`slot_retired`/exceptions always return to clean `Pending`, never leak slots, and maintain exact LIFO callback order. |

---

## 5. Axis 5 — Stage 2 Carry-Forward Closure Audit & Paradigm v2.0 + `review-contract.md` §3.3 Upgrade Spec

### Part A — Stage 2 Carry-Forward Semantic Closure Audit

| ID | Target | Status | Verdict & Evidence |
| :--- | :--- | :---: | :--- |
| **`R5-SPLIT-01a/01b`** | `TemplateSelection` semilattice (`FrameChoice::merge`, `Cuts::add`) | **REOPENED** | **`A5-MF-01` & `A5-MF-02` (Must Fix)** — provably non-commutative on 3-candidate inputs & order-dependent competing cuts. |
| **`⑩ R3-ASTRA-06`** | `TemplateSelection` memoization (`FrameSelection::resolve`) | **REOPENED** | **`A5-MF-03` (Must Fix)** — `MemoSite` keys on raw `const TemplateCall *`, causing 100% misses across distinct parent definitions. |
| **`R5-SPLIT-02a/02b`** | `MapMembers` prefix-hole & guard analysis | **PARTIAL** | Prefix-hole logic in [`interface.cpp:452-496`](file:///home/prologue/src/engine/core/templates/interface.cpp#L452-L496) is **closed/sound**; **`A5-SI-01` (Should Improve)** for hardcoded wire matching in `member_map.cpp:29-55`. |
| **`U4-SI-01`** | Pipeline callback state machine (`native_callbacks.py`) | **CLOSED** | **`A5-N-01` (Note)** — `Selection` sum type + orthogonal `retired_slot` + LIFO teardown verified sound. |
| **`U4-SI-03`** | ABI latch & `__kwdefaults__` identity (`native_patch.py`) | **CLOSED** | **`A5-N-01` (Note)** — process-wide fail-closed latch + `co_varnames`-indexed `__kwdefaults__` snapshot verified sound. |

#### `A5-MF-01` [**Must Fix**] — `R5-SPLIT-01`: `FrameChoice::merge` Is Provably Non-Commutative (Violates Semilattice Law & Law 2)

- **Location**: [`src/engine/core/templates/selection.cpp:585-624`](file:///home/prologue/src/engine/core/templates/selection.cpp#L585-L624)
- **Exact Counterexample**:
  Suppose a family at `site = "a_parent"` evaluates 3 candidates:
  - Candidate `C1`: succeeds with `frame = F1` (realization `R1`).
  - Candidate `C2`: fails with child `ambiguity = "z_child"`.
  - Candidate `C3`: succeeds with `frame = F2` (realization `R2 != R1`).
  Compare two permutations of `library.entries`:
  - **Order `[C1, C2, C3]`**:
    1. Merge `C1` → `frame = F1, ambiguity = nullopt`.
    2. Merge `C2` (`selection.cpp:599-602`) → **resets `frame`**, sets `ambiguity = "z_child"`.
    3. Merge `C3` (`selection.cpp:603`) → `else if (candidate.frame && !ambiguity)` is **FALSE**, so `F2` is silently dropped! Final error: `"different templates apply at z_child"`.
  - **Order `[C1, C3, C2]`**:
    1. Merge `C1` → `frame = F1`.
    2. Merge `C3` (`selection.cpp:605-611`) → `same_realization(F1, F2) == false`, resets `frame`, sets `ambiguity = "a_parent"`.
    3. Merge `C2` (`selection.cpp:602`) → `min("a_parent", "z_child") = "a_parent"`. Final error: `"different templates apply at a_parent"`.
  - **Result**: Two permutations of the exact same library produce **different error diagnostics**! Furthermore, `FrameChoice` (`585-591`) and `CandidateEval` (`645-649`) remain multi-`std::optional` product structs (violating Law 2) where mutually exclusive states (`frame` vs `ambiguity`) are manually kept in sync by imperative `.reset()` calls.
- **Concrete Redesign**:
  Replace the ad-hoc `optional<TemplateFrame>` + `optional<string> ambiguity` pair with two orthogonal commutative join-semilattice components so **any** two non-equivalent matched frames `F1, F2` always contribute `site` into the final ambiguity regardless of whether a child ambiguity `C2` arrived before or after `F2`:
  ```cpp
  struct NoMatch {};
  struct UniqueMatch {
      TemplateFrame frame;
      std::vector<SelectedBody> bodies;
  };
  struct ParentConflict { std::string site; };
  using MatchState = std::variant<NoMatch, UniqueMatch, ParentConflict>;
  ```
  - Keep `MatchState` completely orthogonal to `std::optional<std::string> child_ambiguity`:
    - Merging two `UniqueMatch` values keeps the min `frame_address` (if `same_realization`) or transitions to `ParentConflict{site}` (absorbing).
    - Merging a `child_ambiguity` updates `min_child_ambiguity = min(min_child_ambiguity, incoming)` **without erasing `UniqueMatch`**!
    - At finalize (`select_result`): if `ParentConflict`, effective ambiguity is `min(site, min_child_ambiguity)`; else if `min_child_ambiguity`, effective ambiguity is `*min_child_ambiguity`; else if `UniqueMatch`, return matched frame.
  - **Proof**: Every component (`MatchState`, `min_child_ambiguity`, `min_fault`, `min_map_ambiguity`, `Cuts`) is now an independent commutative, associative, idempotent join-semilattice! Any permutation of `n` candidates produces the **mathematically identical** result.

#### `A5-MF-02` [**Must Fix**] — `R5-SPLIT-01`: `Cuts::add` Is Order-Dependent on Competing Rejections

- **Location**: [`src/engine/core/templates/selection.cpp:545-554`](file:///home/prologue/src/engine/core/templates/selection.cpp#L545-L554)
- **Defect**:
  ```cpp
  else if (incoming.cause == current.cause)
      current.competing |= incoming.competing || current.frame->site != incoming.frame->site ||
          current.body->implementation != incoming.body->implementation || current.arguments != incoming.arguments ||
          (current.caller && incoming.caller && current.caller->contract != incoming.caller->contract);
  ```
  When two rejections at the same `path` and same `cause` agree on `(site, implementation, arguments, contract)` but differ in:
  1. `detail` (e.g., two different failing `guard` expressions or two different missing `state_input` names), OR
  2. `binding_address(library, frame)` (`current.frame != incoming.frame`), OR
  3. `bool(current.caller) != bool(incoming.caller)` (note line 553 uses `&&`, ignoring null vs. non-null mismatch!), OR
  4. `callers` stack (merged in `CandidateEval::require` at line 659),
  `Cuts::add` leaves `competing == false` and silently retains whichever candidate arrived **first**! Thus the emitted `SelectionGap["cut"]` (`detail`, `binding`, `callers`) changes depending on `library.entries` order!
- **Concrete Redesign**:
  Include `current.detail != incoming.detail`, `bool(current.caller) != bool(incoming.caller)`, `current.callers != incoming.callers`, and `current.frame != incoming.frame` (or compare canonical `binding_address` / mark `competing = true` whenever non-equivalent `RejectedCall`s collide at the same `(path, cause)`). When `competing` becomes `true`, normalize the surviving `RejectedCall` metadata canonically (e.g., lexicographically smallest `(site, implementation, detail)`), making `Cuts::add` strictly commutative and associative.

#### `A5-MF-03` [**Must Fix**] — `⑩ R3-ASTRA-06`: `MemoSite` Keys on Raw `const TemplateCall *`, Causing 100% Misses Across Distinct Parent Definitions

- **Location**: [`src/engine/core/templates/selection.cpp:808-868`](file:///home/prologue/src/engine/core/templates/selection.cpp#L808-L868)
- **Defect**:
  1. `MemoSite = std::tuple<std::size_t, const TemplateCall *, const StructuredValue *, std::size_t>` (`selection.cpp:860`) includes the raw pointer `const TemplateCall * caller`.
  2. Inspecting `FrameSelection::evaluate` (`883-981`) confirms `caller` is **NEVER used** when constructing a matched `choice->frame` or `choice->bodies` (it is only stored in `RejectedCall::caller` on rejection, and `memo_` **only caches matched frames**, line 837!).
  3. Therefore, whenever two distinct parent `TemplateDefinition`s `D1` and `D2` call the same child `family` with identical bound `arguments.parameters` and `members` slice, `&D1.children[i] != &D2.children[j]` produces **0% memo hits**!
  4. **Additional bloat/perf defect**: `FrameSelection` unconditionally runs `memo_.reserve(128)` (`selection.cpp:809-810`), allocating `~8 KB` and reporting `retained_bytes > 0` even on queries with `0` cache entries, and performs an `O(N)` linear scan over `memo_` (`821`).
- **Concrete Redesign**:
  1. Drop `const TemplateCall * caller` from `MemoSite`: key strictly on `(family, members.data(), members.size())` + bound `(arg_name, arg_value)` pairs!
  2. For argument key lifetime (`selection.cpp:844`), since `caller->arguments` keys live inside the immutable `TemplateLibrary` (which outlives `TemplateSelection`), `std::string_view` remains valid as long as we keep `stable` pointing into the library's `caller->arguments` or `parameters_` (both immutable for the duration of `select_result`).
  3. Do not pre-reserve all 128 slots in the constructor (grow lazily up to `memo_entries = 128`, or reserve 16 lazily on first insert), and use a compact open-addressed / `std::unordered_map` or sorted-hash lookup once > 16 entries so `retained_bytes` reflects actual retained entries (zero on empty queries).
  4. Add the missing cross-parent-definition memo test to `stage2_templates.cpp` verifying `memo.hits >= 1` when `D1` and `D2` invoke the same child `family`.

#### `A5-SI-01` [**Should Improve**] — `R5-SPLIT-02`: Replace Hardcoded Wire Shape Matching in `member_map.cpp:29-55` With `Expression` AST Analysis

- **Location**: [`src/engine/core/templates/member_map.cpp:29-55`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L29-L55)
- **Finding**: While prefix-hole causality in [`interface.cpp:383-387,452-496`](file:///home/prologue/src/engine/core/templates/interface.cpp#L452-L496) is mathematically sound (verified: `i=0 → A, i>=2 → B` leaves `i=1` uncovered and does not invent a false cycle), `positions()` in `member_map.cpp:36-53` pattern-matches 12 hardcoded raw `StructuredValue` arrays (`Json::array({"eq", index_slot, 0})`, etc.) instead of evaluating/analyzing the already-parsed `Expression` AST:
  - Simple equivalent linear index guards such as `["and", ["le", 1, "i"], ["le", "i", 1]]` or `["eq", ["add", "i", 0], 0]` fall back to `PositionMask::all`.
  - Line 42 treats `["eq", "row.x", "row.x"]` as `exact = true` even though `"row.x"` is a row field that can fault if absent.
- **Concrete Redesign**: When `variables == {index}` (pure function of `index` only!), simply evaluate the already-parsed linear `guard` at `i ∈ {0, 1, 2}` plus its asymptotic sign for `i >= 2` (exact via the linear solver already present in `guard.cpp`!) to derive the **exact `PositionMask`** for *every* linear index guard in ~15 lines, deleting all 12 hardcoded `Json::array(...)` wire checks!

#### `A5-N-01` [**Note**] — `U4-SI-01` & `U4-SI-03` Verified Closed

- Verified full files [`native_callbacks.py`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py) and [`native_patch.py`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py): `Selection` sum type, orthogonal `retired_slot`, LIFO teardown, fail-closed ABI latch, and `co_varnames`-indexed `__kwdefaults__` identity checks are clean and well-tested in `stage2.py:901-1124`.

---

### Part B — Concrete Upgrade Specification: `.agents/skills/modern-code-paradigm/` (`v1.0 → v2.0`)

Stage 2.5(b) exposed **six concrete gaps and one active contradiction** in Paradigm v1.0 (`modern-code-paradigm`):
1. It lacked a **Deep-Module & Deletion Gate** (allowing `indexed_table.hpp`, `collect_vector.hpp`, and `object`-typed ceremony DTOs to pass).
2. It lacked a **Cold-Path Boxed Error & Template-Bloat Rule** (its own `cpp23-boundaries.md` put inline `std::string` inside `Diagnostic`, driving `+315 KB` binary bloat).
3. Its `python311-boundaries.md:8` used **`from __future__ import annotations`**, directly contradicting `python-dev/SKILL.md:69` and endangering runtime `get_type_hints()` in `schema.py`.
4. Its `codex-guardrails-and-gates.md` banned `.members().erase` and `\bthrow\b`, allowing `without_fields(...)` grep-evasion, cleanroom `.at()`/`.get<T>()` throws, `schema is object`, and unscanned `verification/` broad `except` blocks.
5. It lacked an **ABC vs. Protocol / Two-Adapter Seam Rule** (leading to 1-adapter untyped `Protocol`s).
6. It lacked a **Zero-Dependency Seeded Algebraic PBT Gate** (allowing non-commutative `FrameChoice::merge` and broken `MemoSite` keying to slip past example-only tests).

#### 1. Concrete Patch for `.agents/skills/modern-code-paradigm/SKILL.md` (`v1.0 → v2.0`)

Apply the following exact upgrades to `SKILL.md`:

- **Section 2 (Pinned Toolchain Envelope)** — update both rows:
  - **C++23 GREEN**: add `cold-path boxed Error (unique_ptr<Diagnostic>, sizeof(Error) <= 8 B)`, `extern template` out-of-line codec instantiations, compiler hardening `-fstack-protector-strong -ftrivial-auto-var-init=zero` (and `-Werror` in `CMakeLists.txt`).
  - **C++23 RED**: add **inline multi-`std::string`/`shared_ptr` `Diagnostic` inside `std::expected`**, **eager variadic `read_record` holding N `Result` temporaries on stack**, **cleanroom `StructuredValue::at()`/`.get<T>()`/`get_or()` on untrusted inputs**, **`assert`-only narrowing casts under `-DNDEBUG`**, **`const T&` reference members on handle/value types**, and **`without_fields(...)` serialize-then-strip workarounds**.
  - **Python 3.11+ GREEN**: add `abc.ABC` for owned `>= 2`-variant seams, `Protocol` strictly for unowned external duck-typed APIs, full parameter & return type annotations on all Zone 1/2 callables.
  - **Python 3.11+ RED**: add **`from __future__ import annotations`** (breaks runtime `get_type_hints()` / `schema.py`), **`schema is object` no-op escape hatches**, **1-adapter speculative `Protocol` seams**, and **broad `except (KeyError, IndexError, AttributeError, TypeError)` anywhere in `src/python/`**.

- **Section 3 (Expand from 7 Laws → 9 Enforceable Laws)**:
  - **Tighten Law 1**: Explicitly forbid `without_fields(...)` DOM-stripping on domain objects and `schema is object` in Python codecs; require explicit typed projection encoders (`graph_document()`) or typed equality (`operator== = default`).
  - **Tighten Law 4**: Explicitly ban implicit throwing stdlib accessors (`.at()`, `.get<T>()`, `.value()`) on untrusted `StructuredValue` / `std::expected` inside cleanroom `Result<T>` functions; mandate `JsonCursor` throughout Zone 1 and typed domains throughout Zone 2.
  - **Add Law 8 — Deep Modules, Deletion Test & Seam Discipline** (synthesizing `codebase-design` + `ponytail` + `python-dev`):
    ```markdown
    8. **Law 8 — Deep Modules, Deletion Test & Seam Discipline**:
       - **Deep over shallow**: Every module or type must hide substantial complexity behind a small interface. Delete speculative zero-production-caller headers, pass-through wrappers, static-only Java-style namespaces, and ceremony DTOs whose fields are typed `object` / `Any`.
       - **Two-adapter seam rule**: Do not introduce a polymorphic seam (`ABC` or `Protocol`) until at least two real implementations exist (or an unowned external API requires a `Protocol`). Use `ABC` for owned `>= 2`-variant seams and `Protocol` only for unowned external types.
       - **Cold-path ABI & template budget**: Keep `sizeof(Error) <= 8 B` (boxed cold-path `Diagnostic`) so happy-path `Result<int64_t>` fits in registers (`<= 16 B`). Move common `JsonCursor::read<T>` instantiations out-of-line and avoid deeply nested recursive generic lambdas. Track Release binary size delta on every PR.
    ```
  - **Add Law 9 — Deterministic Algebraic Property-Based Verification (L5 Gate)** (synthesizing `property-based-testing` + `verification-before-completion`):
    ```markdown
    9. **Law 9 — Deterministic Algebraic Property-Based Verification (L5 Gate)**:
       - Every algebraic kernel (canonical codecs/digests, semilattice merges/selection, memoization caches, graph coarsening/reachability, linear guard/expression analyzers, and stateful callback/transaction machines) MUST ship zero-dependency deterministic seeded property tests (`std::mt19937_64` in C++, `random.Random(seed)` in Python, overridable via `PROLOGUE_PBT_SEED`) verifying mathematical laws: roundtrip, idempotence, permutation/commutativity/associativity invariance, differential memo/reference oracles, and no-throw malformed-input resilience.
       - Properties must be **non-tautological** (never reimplementing the SUT or silently discarding inputs) and run inside compiled C++ or in-process Python so full deterministic CTest wall time stays well below budget (`< 2.0 s`).
       - Every completion claim requires fresh command output verifying exact exit codes, timing, binary size, and hygiene counts.
    ```

#### 2. Concrete Patches for `.agents/skills/modern-code-paradigm/references/`

- **[`references/cpp23-boundaries.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md)**:
  - Replace `using Result = std::expected<T, Diagnostic>;` with cold-path boxed `class Error` (`std::unique_ptr<Diagnostic>`, `static_assert(sizeof(Error) == sizeof(void*))` and `static_assert(sizeof(Result<std::int64_t>) <= 16)`).
  - Replace eager variadic `read_record` examples with sequential short-circuit `auto x = ...; if (!x) return std::unexpected(std::move(x.error()));` parsing.
  - Add an explicit `extern template` out-of-line instantiation snippet for `JsonCursor::read<T>` and a rule banning `const T&` reference members on handle/value types (preserving Rule of Zero).
  - Add a concrete `static_assert` / `Result`-checked integer narrowing rule banning `assert(std::in_range<...>)` as the sole guard on wire-facing conversions.
- **[`references/python311-boundaries.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/python311-boundaries.md)**:
  - **Delete `from __future__ import annotations`** at line 8 and explicitly document *why* it is banned on Python `>= 3.11` (breaks `get_type_hints()` in `schema.py`).
  - Document `is_dataclass(v) and not isinstance(v, type)` in `to_wire`, `dict | MappingProxyType` acceptance in `_object`, explicit `allow_extra: bool = False` for additive wire contracts, `StrEnum` for all closed serialized string sets, full type annotations on all functions/methods, and `ABC` (`>= 2` owned variants) vs `Protocol` (unowned external APIs only).
- **[`references/codex-guardrails-and-gates.md`](file:///home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md)**:
  - Upgrade mechanical pre-review grep gates so grep-evasion workarounds cannot slip through:
    ```bash
    # 1. Cleanroom C++: ban forbidden stdlib, exceptions, DOM-stripping, and unguarded wire .at()/.get<
    rg -n '#include <(print|format)>|ranges::to|flat_map|\bthrow\b|\btry\b|\bcatch\s*\(|\.local_document\(\)|\.members\(\)\.erase|\bwithout_fields\s*\(' \
      src/engine/core/{contracts,graph,templates} src/engine/adapters

    # 2. Audit cleanroom .at("...") / .get<...> / .value() on untrusted StructuredValue / Result
    rg -n '(\->|\.)at\("|(\->|\.)get<|\.value\(\)' \
      src/engine/core/{contracts,graph,templates} src/engine/adapters

    # 3. Zero-production-caller header audit (every core/contracts/*.hpp must be used outside tests/)
    for h in src/engine/core/contracts/*.hpp; do
      base=$(basename "$h")
      rg -q "$base" src/engine/core src/engine/adapters src/engine/tools || echo "ORPHAN HEADER: $h"
    done

    # 4. Full-tree Python 3.11+ scan (ALL of src/python/prologue, never a cherry-picked subset!)
    rg -n '^type [A-Za-z_]|from __future__ import annotations|if schema is object:|except\s*\([^)]*(KeyError|IndexError|AttributeError|TypeError)|\bisinstance\([^,]+,\s*int\)' \
      src/python/prologue
    ```
  - Add explicit **Binary Size & CTest Budget Gates**: fail review if static AArch64 `prologue` grows `> +64 KB` without documented justification, or if deterministic CTest wall time exceeds `1.80 s` (preserving `>= 200 ms` safety margin below the `2.0 s` hard redline).

---

### Part C — Concrete Upgrade Specification: `docs/review-contract.md` §3.3

Replace [`docs/review-contract.md:239-252`](file:///home/prologue/docs/review-contract.md#L239-L252) with the following upgraded §3.3 that integrates all 9 skills cleanly into `D4–D9` without adding bloat:

```markdown
### 3.3 现代工程范式、深模块与代数验证准则（Modern Engineering & Paradigm Gate）

凡涉及 C++23 或 Python 3.11+ 代码的设计、重构、补丁修订与审查，均须同步加载工作区标准范式技能 [`.agents/skills/modern-code-paradigm/SKILL.md`](../.agents/skills/modern-code-paradigm/SKILL.md)（v2.0+）及任务匹配专项技能（`codebase-design`、`ponytail`、`modern-cpp`、`python-dev`、`property-based-testing`、`verification-before-completion`），并满足以下四项门禁：

1. **D4 · 窄边界单次解析与深模块收敛（Parse Once & Deep Modules）**：
   - 任何外部输入（JSON、CLI、UDS、IPC、Hook 参数）须在**第一个拥有完整判定信息的边界所有者（Zone 1）**一次解析为构造即合法（`Constructed-Valid`）的强类型值；**禁止**原始线格式（`StructuredValue`、`dict[str, Any]`）或 `schema is object` 逃生舱穿透进入领域内核（Zone 2）。
   - 施加**删除测试（Deletion Test）与双适配器接缝准则（Two-Adapter Seam Rule）**：拒绝无生产调用方的投机原语头文件、仅做键校验的 `object` 空壳 DTO、纯静态命名空间类与单实现假想 `Protocol`；自有双变体及以上扩展点优先使用 `ABC`，`Protocol` 仅用于外部未自有类型。
2. **D5/D6 · 消除非法状态、零异常穿透与反防御疤痕**：
   - 互斥状态须以穷尽分派的和类型表达（C++ `std::variant` + `Overloaded`；Python 冻结 `slots` 数据类联合 + `StrEnum` + `match / case` + `assert_never`），正交状态维度保持独立；值/句柄类型保持 Rule of Zero，禁止在值类型中引入 `const T&` 成员破坏赋值语义。
   - Cleanroom C++ 统一走冷路径装箱错误通道 `Result<T> = std::expected<T, Error>`（`sizeof(Error) <= 8 B`），**严禁** `throw`/`try-catch`、对未信 `StructuredValue` 的裸 `.at()`/`.get<T>()`/`.value()`、仅靠 `assert` 保护的 `-DNDEBUG` 窄化转型，以及序列化回 DOM 再擦除或 `without_fields(...)` 复制剥离字段的比较/投影；Python 侧统一经完整类型标注的 `parse_as` 输出精确 RFC 6901 指针，**严禁** `from __future__ import annotations`、`isinstance(x, int)` 与全树范围内吞没缺陷的宽泛 `except (KeyError, IndexError, AttributeError, TypeError)`。
   - **对抗修复铁律**：优先通过收紧上游边界 Schema 或收窄代数类型根除整类缺陷，严禁在下游内核堆叠局部止血补丁；仅在运行期新事实引入点（新算术、拓扑变更、动态重绑、发布提交、ABI 热替换）保留精准运行期核验。
3. **D7/D8 · 最小性、冷路径 ABI 与实测工具链门禁**：
   - 严格遵守已实证的 `GCC 13.3+`（启用 `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` 及基础加固标志；禁用 `ranges::to`、`<print>`、`flat_map`、`deducing this` 与核心头文件 `<format>`；常见模板解析器显式外置实例化）与 `Python >= 3.11`（无第三方运行时校验依赖，禁用 3.12 专属 `type X = ...`）工具链包络。
   - 每次提交须以新鲜命令输出核验静态 ELF 体积增量、全树机械卫生扫描零命中、编译/测试退出码与确定性 CTest 墙钟余量（保留 `>= 200 ms` 余量低于 `2.0 s` 红线）。
4. **D9 · 无依赖确定性随机性质验证（L5 Algebraic PBT Gate）**：
   - 对所有核心代数内核（规范编解码与摘要、模板选择半格与缓存、图粗化与串行通道因果、线性守卫/成员映射、回调与发布事务状态机），须配备无外部依赖的固定种子性质测试（C++ `std::mt19937_64` / 进程内 Python `random.Random(seed)`，支持 `PROLOGUE_PBT_SEED` 复现），验证往返、幂等、全排列/交换结合律与差分 Oracle 一致性，严禁循环自证测试。
```

---

## 6. Consolidated Disposition Table & Recommended Wave 3 Execution Order

Execute fixes in this exact order so algebraic correctness and ABI/bloat improvements land before PBT locking and final hygiene gates:

| Priority | ID | Severity | Files / Targets | One-Line Action |
| :---: | :---: | :---: | :--- | :--- |
| **1** | `A5-MF-01` | **Must Fix** | [`selection.cpp:585-624`](file:///home/prologue/src/engine/core/templates/selection.cpp#L585-L624) | Make `FrameChoice::merge` a true commutative/associative join-semilattice (`MatchState` orthogonal to `child_ambiguity`). |
| **2** | `A5-MF-02` | **Must Fix** | [`selection.cpp:545-554`](file:///home/prologue/src/engine/core/templates/selection.cpp#L545-L554) | Make `Cuts::add` order-invariant across `detail`, `frame`, `caller` nullness, and `callers`. |
| **3** | `A5-MF-03` | **Must Fix** | [`selection.cpp:808-868`](file:///home/prologue/src/engine/core/templates/selection.cpp#L808-L868) | Remove `const TemplateCall *` from `MemoSite`; lazy-grow memo; add cross-parent-definition hit test. |
| **4** | `A2-MF-01` | **Must Fix** | [`diagnostic.hpp`](file:///home/prologue/src/engine/core/contracts/diagnostic.hpp), [`json.hpp`](file:///home/prologue/src/engine/core/contracts/json.hpp), [`json.cpp`](file:///home/prologue/src/engine/core/contracts/json.cpp), [`result_bridge.hpp`](file:///home/prologue/src/engine/core/legacy/result_bridge.hpp) | Box `Diagnostic` (`sizeof(Error) == 8 B`), drop `template_gap` from `Diagnostic`, replace `read_record<T>`, out-of-line `JsonCursor::read<T>`, de-templatize recursive lambdas. |
| **5** | `A2-MF-02` | **Must Fix** | [`bindings.cpp`](file:///home/prologue/src/engine/core/templates/bindings.cpp), [`adapters/sglang/templates.cpp`](file:///home/prologue/src/engine/adapters/sglang/templates.cpp), [`production.cpp`](file:///home/prologue/src/engine/core/templates/production.cpp), [`json.hpp:125-172`](file:///home/prologue/src/engine/core/contracts/json.hpp#L125-L172) | Replace untrusted `.at()`/`.get<T>()`/`.get_or()` with `JsonCursor`; remove `-DNDEBUG`-assert narrowing casts. |
| **6** | `A2-MF-03` | **Must Fix** | [`json.hpp:175`](file:///home/prologue/src/engine/core/contracts/json.hpp#L175), [`graph.cpp:463`](file:///home/prologue/src/engine/core/graph/graph.cpp#L463), [`bindings.cpp:111`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L111), [`identity.cpp:42`](file:///home/prologue/src/engine/core/templates/identity.cpp#L42), [`local.cpp:71,260`](file:///home/prologue/src/engine/core/templates/local.cpp#L71), [`validation.cpp:348`](file:///home/prologue/src/engine/core/templates/validation.cpp#L348), [`production.cpp`](file:///home/prologue/src/engine/core/templates/production.cpp), [`adapters/sglang/templates.cpp`](file:///home/prologue/src/engine/adapters/sglang/templates.cpp) | Eliminate `without_fields` DOM-stripping and round-trip comparisons; use typed projections and `operator==`/`<=> = default`. |
| **7** | `A2-MF-04` | **Must Fix** | [`graph.hpp:127-154`](file:///home/prologue/src/engine/core/graph/graph.hpp#L127-L154), [`adapters/sglang/contract.cpp:252,262-265`](file:///home/prologue/src/engine/adapters/sglang/contract.cpp#L252-L265) | Restore `CoarseGraph` value/move semantics; cache `contract_identity()` once inside `Contract`. |
| **8** | `A1-MF-01` | **Must Fix** | [`indexed_table.hpp`](file:///home/prologue/src/engine/core/contracts/indexed_table.hpp), [`collect_vector.hpp`](file:///home/prologue/src/engine/core/contracts/collect_vector.hpp) | Delete zero-caller `indexed_table.hpp` & `collect_vector.hpp`; relocate 4-line `Overloaded`. |
| **9** | `A1-MF-02` + `A3-MF-01` + `A3-MF-02` | **Must Fix** | [`schema.py`](file:///home/prologue/src/python/prologue/common/schema.py), [`sglang_contract.py`](file:///home/prologue/src/python/prologue/common/sglang_contract.py), [`release.py`](file:///home/prologue/src/python/prologue/host/libraries/release.py), [`templates.py`](file:///home/prologue/src/python/prologue/host/libraries/templates.py), [`verification/`](file:///home/prologue/src/python/prologue/verification/core/source.py) | Delete `schema is object`, fix `is_dataclass` & `MappingProxyType` & `frozenset` cycle, type all Zone 1/2 DTOs & signatures, stop `release.py` `KeyError` leaks, eliminate 9 remaining broad `except`s in `verification/`. |
| **10** | `A4-MF-01` + `A4-SI-01` | **Must Fix / Should Improve** | [`stage1_contracts.cpp`](file:///home/prologue/src/engine/tests/stage1_contracts.cpp), [`stage2_templates.cpp`](file:///home/prologue/src/engine/tests/stage2_templates.cpp), [`stage1.py`](file:///home/prologue/src/engine/tests/stage1.py), [`stage2.py`](file:///home/prologue/src/engine/tests/stage2.py) | Add the 4 zero-dependency seeded PBT suites (`< 130 ms` total) locking all L5 algebraic invariants. |
| **11** | `A1-SI-01/02`, `A2-SI-01`, `A3-SI-01`, `A5-SI-01` | **Should Improve** | [`member_map.cpp:29-55`](file:///home/prologue/src/engine/core/templates/member_map.cpp#L29-L55), [`CMakeLists.txt:100`](file:///home/prologue/CMakeLists.txt#L100), [`native.py:170-178`](file:///home/prologue/src/python/prologue/host/runtime/native.py#L170-L178), `StrEnum` & `from __future__` cleanup | AST-based `positions()`, CMake hardening + `-Werror`, dedup `require_exact_fields` & `allow_extra`, remove 35 `from __future__ import annotations` & dead Py3.10 `_digest`, clean single-adapter seams. |
| **12** | Paradigm v2.0 + §3.3 | **Must Fix (Governance)** | [`.agents/skills/modern-code-paradigm/`](file:///home/prologue/.agents/skills/modern-code-paradigm/SKILL.md), [`docs/review-contract.md`](file:///home/prologue/docs/review-contract.md#L239-L252) | Land Laws 8 & 9, boxed-Error rule, `from __future__` removal, expanded full-tree grep gates, and §3.3 upgrade before Stage 3 begins. |
| **—** | `A2-N-01`, `A3-N-01`, `A5-N-01` | **Note** | `stage1_headers.hpp`, offline `pyproject.toml`/`Docker`, `U4-SI-01`/`U4-SI-03` | Informational; no blocking work required. |
