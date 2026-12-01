# Stage 2.5(b) Deep Modern-Paradigm Refactoring Plan (`plan-carbon`)

- **Author**: `planner-carbon` (Global System Architecture Planner, `gemini-4-carbon-high`)
- **Baseline**: Sealed Stage 2 (`b6fe7cc`) + Stage 2.5(a) (`1c49106`) on `refactor/clean-architecture`
- **Governing Authorities**:
  - `/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md` (v1.0) + `references/{cpp23-boundaries,python311-boundaries,codex-guardrails-and-gates}.md`
  - `/home/prologue/docs/review-contract.md` (§2 `D1–D9`, §3.3 Modern Code Paradigm Contract, §4 Hard Gates)
  - `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/brief.md`
  - `/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md` (§四 `R5-SPLIT-01` `01a`/`01b`, `R5-SPLIT-02` `02a`/`02b`, `U4-SI-01`, `U4-SI-03`, `⑩ R3-ASTRA-06`)

---

## 1. Executive Architectural Summary & Root-Cause Diagnosis

Auditing the sealed Stage 1 + Stage 2 codebase (`b6fe7cc`) against the five laws of `modern-code-paradigm` exposes one unifying structural root cause behind **every** remaining maintainability hazard, performance hot spot (`1.85–1.93 s` against the `< 2.0 s` CTest ceiling), and all four mandatory Stage 2 closeout splits (`01a`, `01b`, `02a`, `02b`):

1. **Zone 1 / Zone 2 Collapse (DOM Retained in Domain Kernels)**:
   - `MapMembers::read` (`src/engine/core/templates/member_map.cpp:134–148`) validates `Expression` ASTs and immediately discards them, storing raw `StructuredValue source_` and re-parsing `Expression::read(...)` on every `expand()` call (`L73, 77`). Because `interface.cpp:270` inspects raw `StructuredValue` syntax (`if (guard == StructuredValue(0)) continue;`) instead of a Zone-1 normalized guard summary, `["eq", 0, 1]` and `["lt", "row.new_tokens", "row.new_tokens"]` survive as seemingly-live branches (`02a`, `02b`).
   - `selection.cpp` (`L44–48, 93, 218, 258–266`), `identity.cpp` (`L39–40, 63–65`), `local.cpp` (`L236`), and `production.cpp` (`L260, 455–460, 561–563`) repeatedly serialize `TemplateFrame` / `TemplateDefinition` to `StructuredValue` via `.local_document()` / `.document()` and mutate maps via `.members().erase(...)` (45 occurrences across `core/{graph,templates}` and `adapters/`) merely to compute structural equality or canonical preimages.
   - `sglang::Contract` (`src/engine/adapters/sglang/contract.hpp:31`) retains `StructuredValue document_` after construction instead of parsing embedded `sglang_contract.json` once into typed immutable tables and releasing the `yyjson` DOM.
   - Python `host/libraries/release.py` (`L28–220`) and `templates.py` (`L15–164`) pass raw nested `dict[str, Any]` across 10+ methods and catch `(KeyError, TypeError, ValueError)` (`release.py:28`) around inner logic; `common/observation.py:33, 64, 69` uses `isinstance(expression, int)`, accepting `bool` as an integer constant.
2. **Exception-Driven Speculative Control Flow (Throwing Kernels)**:
   - `checked_add`/`checked_mul`, `Expression::evaluate`, `TensorCopy::bytes`, `TemplateCall::bind`, `MapMembers::expand`, and `TemplateSelection::select` throw `DiagnosticError`, `TemplateGap`, or `std::invalid_argument` across candidate search.
   - In `selection.cpp:409–566`, `try/catch` catches `TemplateGap` (`L660`) while letting `DiagnosticError{overflow, ...}` escape imperatively from whichever sub-step runs first (`01a`: fixed child `bind` at `L483` throws `/expression/add` before `expand_members` at `L497` sees a disqualifying guard; `01b`: sibling evaluation order flips `TemplateGap` vs `overflow`).
3. **Unenforced Boundary Seam Between Cleanroom (`contracts/`, `graph/`, `templates/`, `adapters/`) and Legacy Stage 3/5 (`core/{serving,performance,legacy}/`, `tools/`)**:
   - The mechanical guardrail in `codex-guardrails-and-gates.md:27` requires **zero** matches of `#include <(print|format)>|ranges::to|flat_map|\bthrow\b|\bcatch\s*\(|\.local_document\(\)|\.members\(\)\.erase` across `src/engine/core/{contracts,graph,templates}` and `src/engine/adapters`. Currently, `contracts/serving.cpp`, `adapters/registry.cpp`, and `adapters/sglang/{workers,actions,templates}.cpp` throw `std::invalid_argument` / `DiagnosticError` and mutate `StructuredValue` via `.members().erase(...)`.

### Architectural Strategy
- **Zero-Compromise Cleanroom Core**: Every header and TU in `src/engine/core/{contracts,graph,templates}` and `src/engine/adapters` becomes **100% `Result<T>` / `TemplateResult<T>`** with **0 `throw`**, **0 `catch`**, **0 `.local_document()`**, **0 `.members().erase(...)`**, **0 `<format>`/`<print>`**, and **0 `nlohmann/` or `core/legacy/` includes** (mechanically enforced by `tests/header_audit.cmake`).
- **Surgical Legacy Quarantine (`src/engine/core/legacy/result_bridge.hpp`)**: Exception wrappers (`DiagnosticError`, `TemplateGapError`, `unwrap_or_throw`) live **exclusively** in `src/engine/core/legacy/result_bridge.hpp`, included only by untouched Stage 3/5 TUs (`core/{legacy,serving,performance}/*`) and CLI entrypoints (`tools/*`).
- **Bit-Identical Canonical Digests (`D3`) & Wire Error Parity**: Typed models emit the exact same RFC 8785 JCS wire schemas (`schema_version: 2`, `DigestDomain` prefixes, `ErrorCode` + RFC 6901 JSON Pointer) while eliminating intermediate DOM round-trips inside kernels, cutting allocation overhead and widening the `< 2.0 s` CTest margin.

---

## 2. Step 0 — Pinned Toolchain & Python `>= 3.11` Floor Alignment

Before touching domain logic, align build metadata and core primitives atomically so every subsequent slice compiles under final gates:

| File | Current (`b6fe7cc`) | Target (`Stage 2.5(b)`) | Rationale |
| :--- | :--- | :--- | :--- |
| `pyproject.toml:8,30` | `requires-python = ">=3.10"`, `target-version = "py310"` | `requires-python = ">=3.11"`, `target-version = "py311"` | Unlocks `Self`, `StrEnum`, `ExceptionGroup`, `except*`, variadic generics while keeping PEP 695 (`3.12+`) banned. |
| `docker/images/sglang/pyproject.toml:8` | `requires-python = ">=3.10"` | `requires-python = ">=3.11"` | Container image runs Python `3.12.3`; aligns metadata with host package. |
| `src/engine/CMakeLists.txt:134` | `find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)` | `find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)` | Enforces Python `>= 3.11` for CTest drivers (`stage1.py`, `stage2.py`). |
| Bare-host openEuler 22.03 (`glibc 2.34`, Python `3.10.2`) | Smokes `./prologue` & `./prologue_local_graphs` | Unchanged: bare-host gate executes **only** the two zero-dependency `-static` C++23 ELFs; Python CLI/CTest gates run in the `3.11.15` / `3.12.3` environments. | Preserves `review-contract.md` §3.3 & §4.1 without containerizing host kernel checks. |

**Toolchain Hard Bans (Enforced by `header_audit.cmake` + Ruff `py311`)**:
- **C++23 (`GCC 13.3.0 -std=c++23`)**: Ban `#include <print>`, `#include <format>` in `.hpp` (and prefer `std::string` concatenation / `std::to_chars` in `.cpp` to avoid `+1.52 MB` static locale bloat), `std::ranges::to`, `<flat_map>`, range `std::format`, and `deducing this`.
- **Python 3.11+**: Ban PEP 695 `type X = ...` and `def f[T]():` / `class C[T]:`, third-party validation libraries (`pydantic`, `attrs`, `cattrs`, `msgspec`), and `isinstance(x, int)` on wire values.

---

## 3. Exact C++23 Cleanroom Reshaping Plan

### 3.1 `src/engine/core/contracts/` — Algebraic Boundary & Error Primitives

1. **`core/contracts/ids.hpp` *(NEW header-only, `<cstddef>`, `<cstdint>`, `<compare>`, `<functional>`, `<span>`, `<utility>`, `<vector>`)*:**
   - **Private-constructor `Id<Tag, Rep = std::uint32_t>`**:
     ```cpp
     template <class Tag, std::unsigned_integral Rep = std::uint32_t>
     class Id {
         Rep raw_{};
         constexpr explicit Id(Rep v) noexcept : raw_(v) {}
     public:
         using rep_type = Rep;
         static constexpr Id from_index(std::size_t idx) noexcept { return Id{static_cast<Rep>(idx)}; }
         [[nodiscard]] constexpr Rep raw() const noexcept { return raw_; }
         [[nodiscard]] constexpr std::size_t index() const noexcept { return static_cast<std::size_t>(raw_); }
         auto operator<=>(const Id &) const = default;
     };
     ```
     Plus `std::hash<prologue::Id<Tag, Rep>>` specialization so `Id` works in both ordered and unordered containers without exposing `.raw()` at call sites.
   - **`IndexedTable<IdType, T>`** (dense `std::vector<T>` indexed exclusively by `IdType`, with **deleted rvalue `operator[](IdType) const && = delete` and `span() const && = delete`** so no caller can form a dangling reference or `std::span` into a temporary table):
     - `IdType push(T value)`, `const T & operator[](IdType) const & noexcept`, `T & operator[](IdType) & noexcept`, `bool contains(IdType) const noexcept`, `std::size_t size() const noexcept`, `std::span<const T> values() const & noexcept`.
   - **`collect_vector(R && r)`** (GCC 13.3 replacement for banned `std::ranges::to<std::vector>`) and **`Overloaded{Ts...}`** for exhaustive `std::visit`.

2. **`core/contracts/diagnostic.hpp` *(MODIFIED)* + `core/legacy/result_bridge.hpp` *(NEW)*:**
   - Remove `class DiagnosticError` from `core/contracts/diagnostic.hpp`! Keep `ErrorCode`, `Diagnostic`, `Result<T> = std::expected<T, Diagnostic>`, and add helper factories:
     ```cpp
     [[nodiscard]] inline std::unexpected<Diagnostic> fail(ErrorCode code, std::string pointer, std::string message);
     ```
   - Add **`PROLOGUE_TRY(lhs, expr)`** / **`PROLOGUE_CHECK(expr)`** statement macros (using standard C++23 `if (auto _r = (expr); !_r) return std::unexpected(std::move(_r).error());` — portable ISO C++23 with `-Wpedantic`, zero GNU statement-expression extensions!) so deep `Result<T>` pipelines stay 1-line concise without `try/catch`.
   - Create `src/engine/core/legacy/result_bridge.hpp` containing `DiagnosticError`, `TemplateGapError`, and `unwrap_or_throw` overloads for `Result<T>` and `TemplateResult<T>`. Include `result_bridge.hpp` in `core/legacy/json_io.hpp` so untouched `core/serving/*`, `core/performance/*`, and `tools/*` keep compiling cleanly, while `tests/header_audit.cmake` bans `core/legacy/` across all cleanroom headers and TUs.

3. **`core/contracts/codec.{hpp,cpp}` *(NEW, extracted & upgraded from `json.{hpp,cpp}`)* + `core/contracts/json.{hpp,cpp}` *(MODIFIED)*:**
   - **RFC 6901 Pointer Builder**: `append_json_pointer(std::string_view base, std::string_view token)` (escaping `~` $\to$ `~0`, `/` $\to$ `~1`) and `append_json_pointer(std::string_view base, std::size_t index)` — matching Python `child_pointer` byte-for-byte.
   - **Non-Throwing `JsonCursor` over `const StructuredValue &` (and `JsonView` at wire root)**:
     - `JsonCursor(const StructuredValue &, std::string pointer = "")` + **`JsonCursor(StructuredValue &&, ...) = delete`** (compile-time ban on dangling cursor over temporary DOM!).
     - Closed-record reader `Result<JsonObjectCursor> object(std::span<const std::string_view> allowed_keys = {}) const` (rejects unknown fields with `ErrorCode::invalid_value` at `child_pointer(ptr, unknown_key)` when `allowed_keys` is non-empty).
     - Typed readers: `req(key)`, `opt(key)`, `null_or(key)`, `integer()`, `nonneg_int()`, `pos_int()`, `index_id<IdType>()`, `boolean()`, `string()`, `nonempty_string()`, `sha256_hex()`, `enum_value<E>(table)`, `array()`, `map_array(fn)`, `map_object(fn)`.
   - **Constructive Immutable Projection Helpers in `json.hpp`** (eliminating `.members().erase(...)` everywhere):
     - `StructuredValue project_object_excluding(const StructuredValue & obj, std::span<const std::string_view> excluded_keys)` — single linear merge scan over sorted `ObjectMembers` + sorted `excluded_keys`, zero copy-then-erase mutation!

4. **`core/contracts/checked_duration.hpp` *(MODIFIED)*:**
   - Replace throwing functions with pure `Result<T>` algebra + invariant wrapper **`PositiveRepeat`**:
     ```cpp
     class PositiveRepeat {
         std::int64_t count_{1};
         constexpr explicit PositiveRepeat(std::int64_t n) noexcept : count_(n) {}
     public:
         constexpr PositiveRepeat() noexcept = default; // default = 1
         static Result<PositiveRepeat> parse(std::int64_t raw, std::string_view pointer = "/repeat_count");
         [[nodiscard]] constexpr std::int64_t get() const noexcept { return count_; }
         auto operator<=>(const PositiveRepeat &) const = default;
     };
     [[nodiscard]] Result<std::int64_t> checked_add(std::int64_t lhs, std::int64_t rhs, std::string_view pointer);
     [[nodiscard]] Result<std::int64_t> checked_mul(std::int64_t lhs, std::int64_t rhs, std::string_view pointer);
     [[nodiscard]] Result<std::int64_t> scaled_duration(PositiveRepeat count, std::int64_t unit_ns,
                                                        std::string_view pointer = "/service_ns");
     ```
   - Legacy throwing wrappers (`legacy_checked_add`, `legacy_checked_mul`, `legacy_require_repeat`, `legacy_repeated_duration`) live strictly in `core/legacy/result_bridge.hpp` for the 6 untouched Stage 3/5 call sites (`work_costs.cpp:30,262,310,312`, `work_features.cpp:26`, `service_times.cpp:44`, `timeline.cpp:42`, `commands.cpp:120`, `execution_trace.cpp:65,77`).

5. **`core/contracts/expression.{hpp,cpp}` & `core/contracts/serving.{hpp,cpp}` *(MODIFIED)*:**
   - `Expression`:
     - `static Result<Expression> parse(JsonCursor cursor);` (replaces throwing `Expression::read`; enforces `max_expression_depth = 64` with `ErrorCode::limit` and valid operator arity/names with `ErrorCode::invalid_value`).
     - `Result<std::int64_t> evaluate(const Parameters & parameters, std::string_view context_pointer = "") const;` — returns `ErrorCode::invalid_reference` on missing variable, `ErrorCode::invalid_value` on non-positive `div_ceil` divisor (`/expression/divisor`), and `ErrorCode::overflow` on signed 64-bit overflow (`/expression/add`, `/expression/mul`, `/expression/neg`, `/expression/divisor`) with **zero `throw`**.
     - Typed AST node representation (`std::variant<ConstantNode, VariableNode, UnaryOpNode, BinaryOpNode, VariadicBoolNode>`) inside `Expression` with cached sorted `variables_` set and deterministic `document()` serializer.
   - `ServingSettings` (`core/contracts/serving.{hpp,cpp}`):
     - Replace throwing constructor with `static Result<ServingSettings> create(std::int64_t requests, std::int64_t tokens, std::int64_t page, std::int64_t prefill)` + private constructor; bridge the single Stage 3 caller (`sglang_session.cpp:81`) via `unwrap_or_throw`.

---

### 3.2 `src/engine/core/graph/` — Phantom-Indexed IR, Sum-Type Payloads & Shared CSR Adjacency

1. **Phantom IDs & Sum Types (`core/graph/types.{hpp,cpp}`, `state.{hpp,cpp}`, `graph.{hpp,cpp}`)**:
   - Define `ScopeId`, `EventId`, `ResourceId`, `WorkId` via `Id<struct ...Tag, std::uint32_t>`.
   - **Eliminate `RepeatSpec` Split (`types.hpp:133–138`)**:
     - Replace `std::int64_t repeat_count = 1; std::optional<Expression> repeat;` with:
       ```cpp
       using RepeatSpec = std::variant<PositiveRepeat, Expression>;
       ```
       Illegal state `{repeat_count: 3, repeat: Expression("k")}` or `repeat_count <= 0` becomes **unrepresentable**. Provide `std::int64_t fixed_repeat_or_one() const noexcept` compatibility accessor on `Work<Ref>` so untouched Stage 3/5 readers (`service_times.cpp:44`, `work_costs.cpp:262`, where instantiated `CoarseGraph` always holds `PositiveRepeat`) read `work.fixed_repeat()` cleanly.
   - **Make `Port` / `Work` / `State` Invariants Structural**:
     - Validate `PortUse` vs `tensor` / `wait` / `rendezvous` invariants once in `Port::parse(JsonCursor)` (`Data`/`Metadata` require `tensor`; `Signal`/`Stream`/`Dependency` forbid `tensor`; `Stream` requires `wait` on `Input`).
     - `TensorCopy::bytes(const Parameters &) const -> Result<std::int64_t>` and `TensorRule::evaluate(const Parameters &) const -> Result<TensorLayout>` become non-throwing `Result<T>`.
     - `TokenRangeRule::evaluate`, `RowPacking::bind`, `KvSlice::parse` (validates `0 <= begin < end <= token_bytes` at construction so unvalidated `KvSlice` cannot exist!), `StateSlot::parse(JsonCursor, bool has_owner_scope)` (eliminates `graph.cpp:333` `declaration.members().erase("owner_scope")`!).
   - **`CoarseGraph` (`core/graph/graph.{hpp,cpp}`)**:
     - `static Result<CoarseGraph> parse(JsonCursor cursor);` and `static Result<CoarseGraph> parse(JsonView root);` (zero `throw`!).
     - Internal storage backed by `IndexedTable<ScopeId, Scope>`, `IndexedTable<ResourceId, Resource>`, `IndexedTable<EventId, Event>`, `IndexedTable<WorkId, WorkItem>` (with read-only span/index helpers so existing `core/serving/*` and `core/performance/*` callers continue reading `graph.scopes`, `graph.events`, `graph.work`, `graph.resources`, `graph.edges` without rewriting Stage 3/5!).
   - **`WireIds` (`core/graph/wire_ids.hpp`)**:
     - Convert `insert()` and `resolve()` from throwing `DiagnosticError` to `Result<IdType>` (`ErrorCode::conflict` on duplicate wire id, `ErrorCode::invalid_reference` on unresolved wire id).

2. **Shared CSR Adjacency (`core/graph/dependency_order.hpp`, `reachability.{hpp,cpp}`)**:
   - Introduce **`EventAdjacency`** (immutable CSR: `std::vector<std::uint32_t> offsets_`, `std::vector<EventId> targets_`, built in two linear passes — count degrees, prefix-sum offsets, scatter targets — zero `std::vector<std::vector<size_t>>` heap allocations!):
     - `std::span<const EventId> neighbors(EventId u) const & noexcept` + **`neighbors(EventId) const && = delete`**.
     - `dependency_order(const EventAdjacency &)` runs Kahn topological sort over CSR in flat `std::vector<uint32_t> indegree` + `std::vector<EventId> queue`.
     - Reuse `EventAdjacency` across `reachability.cpp`, `entries.cpp`, and `interface.cpp` (`serial_lanes` + causality closure).

3. **`observation.{hpp,cpp}` & `projection.{hpp,cpp}`**:
   - Convert `NativeObservation::parse(JsonCursor)` and `CoarseProjection::project(NativeObservation, bool) -> Result<ProjectedGraph>` to 100% non-throwing `Result<T>`.

---

### 3.3 `src/engine/core/templates/` — Compiled Guards, Typed Realization Equivalence & Commutative Candidate Algebra

1. **Structural `EndpointRef` (`core/templates/library.hpp`)**:
   - Replace `struct TemplateReference { std::size_t event; std::optional<std::size_t> child; bool imported = false; }` (where `{child: nullopt, imported: true}` was an illegal representable state!) with:
     ```cpp
     struct LocalEventRef { EventId event; auto operator<=>(const LocalEventRef &) const = default; };
     struct ChildExportRef { ChildSlotId child; std::uint32_t export_index; auto operator<=>(const ChildExportRef &) const = default; };
     struct ChildImportRef { ChildSlotId child; std::uint32_t import_index; auto operator<=>(const ChildImportRef &) const = default; };
     using EndpointRef = std::variant<LocalEventRef, ChildExportRef, ChildImportRef>;
     ```
   - `EndpointRef::parse(JsonCursor)` rejects `{child: null, imported: true}` at Zone 1 with `ErrorCode::invalid_value` at `/imported`, while `EndpointRef::document()` emits the exact `{ "event": ..., "child": ..., "imported": ... }` wire format for `D3` digest parity.

2. **Zone-1 Compiled `MapMembers` & Linear Guard Normalizer (`guard.{hpp,cpp}`, `member_map.{hpp,cpp}`, `interface.cpp`)**:
   - Expose in `guard.hpp` a clean, non-throwing Zone-1 guard analysis API backed by `guard.cpp`'s `Linear` normalizer:
     ```cpp
     enum class GuardTruth : std::uint8_t { Unsat, Sat, ConstantTrue };
     enum class GuardPositionMask : std::uint8_t {
         Dead        = 0,
         FirstOnly   = 1, // satisfiable only when index == 0
         LaterOnly   = 2, // satisfiable only when index >= 1
         AnyPosition = 3, // satisfiable at both index == 0 and index >= 1
     };
     struct CompiledMemberGuard {
         Expression expr;
         GuardPositionMask positions{GuardPositionMask::AnyPosition};
         bool index_independent{false};
     };
     Result<void> validate_linear_guard(const Expression & expr, std::string_view pointer);
     Result<CompiledMemberGuard> compile_member_guard(Expression expr, std::string_view index_var,
                                                      std::string_view pointer);
     ```
   - Refactor `MapMembers` (`member_map.{hpp,cpp}`) to store **typed Zone-1 ASTs** (`0` retained `StructuredValue source_`, `0` runtime `Expression::read` in `expand()`!):
     ```cpp
     struct MemberBranch {
         std::optional<ChildSlotId> child;
         CompiledMemberGuard guard;
         std::map<std::string, Expression> result_fields; // sorted field -> Expression
     };
     ```
   - `MapMembers::expand(...) const -> Result<std::vector<TemplateCall>>` evaluates pre-parsed `branch.guard.expr` and `branch.result_fields` directly via `Expression::evaluate`!

3. **Zero-DOM Structural Equivalence & Preimage Builders (`library.{hpp,cpp}`, `identity.cpp`, `selection.cpp`, `local.cpp`, `bindings.cpp`, `production.cpp`)**:
   - **Retire `TemplateFrame::local_document()` completely** (`0` matches in `rg`).
   - Introduce typed projection views/keys with `operator== = default` / `operator<=> = default`:
     - `FrameRealizationCore`: compares `{ site, bindings, resources, allocations, state, state_slots, state_input, tensors, communication_without_dynamic_required, pool_generations }` directly on C++ fields — **zero `StructuredValue` materialization** inside `same_realization` or `frame_execution`!
     - `DefinitionExecutionCore` & `WorkExecutionCore`: compares `TemplateDefinition` ports, resources, events, work items (excluding `repeat`), edges, accesses, `map_members`, and child contracts directly on C++ structs!
   - Constructive preimage serializers in `identity.cpp` (`encode_definition_preimage`, `encode_frame_preimage`), `local.cpp` (`local_contract` conditionally omitting `"required"` without `.erase`), `bindings.cpp` (`CommunicationGroup::document(bool include_peer_rows)`), `library.cpp` (`ObservedArguments::parse(JsonCursor)` without `.erase("member_inputs")`/`.erase("member_extents")`; shard `TemplateDefinition::parse` skipping `"id"` via `JsonCursor`), and `production.cpp` (typed `ScopeBindingAttrs` extracted once at Zone 1 without `.members().erase(...)`, plus direct `encode_prototype_frame` without `local_document()`).

4. **Non-Throwing `TemplateResult<T>` & Commutative `CandidateEval` Semilattice (`selection.{hpp,cpp}`, `validation.cpp`, `instance.cpp`)**:
   - `TemplateGap` becomes a pure value struct (`struct TemplateGap { StructuredValue details_; const StructuredValue & details() const noexcept; };` — no `std::invalid_argument` base class!).
   - Define `using TemplateFailure = std::variant<Diagnostic, TemplateGap>;` and `template <class T> using TemplateResult = std::expected<T, TemplateFailure>;`.
   - `TemplateSelection::create(const TemplateLibrary &) -> Result<TemplateSelection>`, `TemplateSelection::select(...) const -> TemplateResult<TemplateEntry>`, `TemplateSelection::query(JsonCursor) const -> Result<StructuredValue>`, `TemplateLibrary::validate() const -> Result<void>`, and `TemplateLibrary::instantiate(...) const -> Result<CoarseGraph>` all run with **zero `throw` and zero `catch`**.

---

### 3.4 `src/engine/adapters/` — Typed Static `sglang::Contract` & Non-Throwing Adapter Suite

1. **`adapters/sglang/contract.{hpp,cpp}`**:
   - Parse embedded `sglang_contract.json` **once** inside `Contract::load() -> Result<Contract>` using `JsonView` + `JsonCursor`, building immutable flat sorted tables (`std::vector<ActionSpec> actions_`, `std::vector<ResourceContract> resources_`, `std::vector<CollectiveSpec> collectives_`, `ContractIdentity identity_`), then **immediately release the `yyjson` document** (`0` retained `StructuredValue document_` member on `Contract`!).
   - All contract queries (`require_action`, `read_library`, `contract_identity`, etc.) return `Result<T>` / `TemplateResult<T>` over borrowed views into the process-lifetime static `const Contract`.

2. **`adapters/registry.{hpp,cpp}` & `adapters/sglang/{templates,workers,actions}.{hpp,cpp}`**:
   - Upgrade `LocalWorkerBindings` (`registry.hpp:13`), `Framework` function pointers (`registry.hpp:20`), `NativeTemplates` (`templates.hpp:17`), `WorkerBindings` (`workers.hpp:14`), and `ActionGraphs` / `NativeActionGraphs` (`core/serving/action_graphs.hpp:16`, `adapters/sglang/actions.hpp:21`) to return `Result<T>` / `TemplateResult<T>`:
     - `WorkerBindings::bind(TemplateFrame & frame, std::string_view instance, const StructuredValue & work) const -> Result<void>` takes `const StructuredValue &` (eliminating side-effecting `work.members().erase("expert_traffic")` at `workers.cpp:124`!).
     - `NativeTemplates::condition`, `NativeTemplates::domain`, `link_serving_libraries`, `WorkerBindings` constructor, and `NativeActionGraphs::build` replace all 14 `.members().erase(...)` mutations with constructive `project_object_excluding(...)` and replace all `throw std::invalid_argument` / `std::logic_error` / `std::overflow_error` with `Result<T>` diagnostics.
   - Bridge the 7 external callers (`core/serving/session.cpp:62`, `core/serving/controller/native.cpp:409`, `core/serving/sglang_session.cpp:35–85`, `tools/commands.cpp`, `tools/local_graphs.cpp`, `tools/serving.cpp`) via 1-line `unwrap_or_throw(...)` from `core/legacy/result_bridge.hpp`.

---

## 4. Mathematical & Algorithmic Closure of Mandatory Stage 2 Carry-Overs

### 4.1 `R5-SPLIT-01` (`01a` & `01b`): Commutative `CandidateEval` Semilattice in `selection.cpp`

#### Root Failure Mode in `b6fe7cc`
In `selection.cpp:477–515` (`resolve`) and `L524–566` (`select_from`):
- Fixed children (`L480–495`), `expand_members` (`L497`), mapped children (`L498–512`), and `require_copy_geometry` (`L513`) execute imperatively and **throw `DiagnosticError{overflow, ...}` immediately** on arithmetic/byte overflow.
- Consequently:
  1. **`01a` (and its mirror)**: Candidate A has a fixed child binding `arg = width + 1` (overflows at `width = INT64_MAX`) and a mapped member guard disqualifying A (`row.new_tokens > 4` when `row.new_tokens == 2`), while Candidate B validly covers `(INT64_MAX, 2)`. Imperative evaluation throws `overflow` (`/expression/add`) inside Candidate A before noticing Candidate A's mapped guard is `false` — aborting `select()` and whole-library `validate_selection()`! Merely flipping fixed-after-mapped breaks the mirror case (`row.new_tokens + 1` in mapped child args + `width <= 16` fixed child guard).
  2. **`01b` (no-winner sibling permutation)**: Swapping two required siblings (`fp16[4, width]` copy overflowing at `width = 2^60` vs `width <= 16` guard) flips the outcome between `TemplateGap("unmatched_conditions")` and `DiagnosticError(overflow, "/copy/operand_bytes")`.

#### Exact Algebraic Solution (Zero `try/catch`, Order-Independent)
Model single-candidate evaluation over a concrete point `(parameters, state_inputs, work)` as a **3-tier commutative conjunction ($\otimes$)** over `CandidateEval`:

```cpp
struct DisqualifiedCandidate {
    std::vector<RejectedCall> rejections; // deterministic canonical path order
};
struct FaultedCandidate {
    Diagnostic primary; // canonical structural tie-break: root -> fixed[0..C-1] -> mapped[0..M-1] -> copies
};
using CandidateEval = std::variant<TemplateFrame, DisqualifiedCandidate, FaultedCandidate>;
```

1. **Intra-Candidate Evaluation & Commutative Conjunction ($\otimes$)**:
   For a candidate frame $F$, evaluate **all** independent applicability obligations of $F$ without aborting early on `FaultedCandidate`:
   - **(a) Root guard & root `state_input` check**:
     - Root guard evaluates to `0` or root `state_input` missing/mismatched $\implies$ `DisqualifiedCandidate` (root guard cannot even fail-to-evaluate if parameters match, unless an extent expression inside the guard overflows $\implies$ `FaultedCandidate`).
   - **(b) Fixed children `i = 0 .. C-1`**:
     - If `row_call` index `>= members.size()` $\implies$ `DisqualifiedCandidate`.
     - Evaluate `call.bind(parameters, members)`:
       - If argument expression overflows (`/expression/add|mul|...`): **crucial check** — can child `i` still be proven `Disqualified` from its **non-overflowing** bound arguments, `constants`, `state_input`, or parameter-independent child guards? Evaluate child `i`'s guard clauses whose referenced variables all succeeded in `bind`: if **any** evaluable child guard clause is `0` (or child `state_input` mismatches), child `i` yields `DisqualifiedCandidate`; otherwise (e.g., child `i` has no false guard or its only guard depends on the overflowing argument `width + 1` itself!) child `i` yields `FaultedCandidate(diag)`!
       - If `call.bind` succeeds, recursively evaluate `resolve_candidate(child_i, ...)` yielding `Matched | Disqualified | Faulted`.
   - **(c) `map_members` expansion & mapped children `m = 0 .. M-1`**:
     - For each member `m`, evaluate branch guards: if a branch guard evaluates to `true`, bind its result expressions and recursively evaluate its target child slot (if non-null); if **no** branch guard matches member `m` (all evaluated to `0`), member `m` yields `DisqualifiedCandidate`; if a guard or selected branch's result expression overflows and no earlier matching guard disqualified it, record `FaultedCandidate` for `m` **while continuing** to check remaining members `m+1 .. M-1` for definite `DisqualifiedCandidate`!
   - **(d) Root `require_copy_geometry`**:
     - Evaluate all copy `TensorCopy::bytes(parameters)` on `body`: any byte/dimension overflow yields `FaultedCandidate("/copy/operand_bytes")` (or `/expression/...`).
   - **Conjunction Law ($\otimes$ across `(a), (b_0..b_{C-1}), (c_0..c_{M-1}), (d)`)**:
     $$\text{Disqualified}(R_1) \otimes \text{Faulted}(\_) = \text{Disqualified}(R_1), \qquad \text{Faulted}(\_) \otimes \text{Disqualified}(R_2) = \text{Disqualified}(R_2)$$
     $$\text{Disqualified}(R_1) \otimes \text{Disqualified}(R_2) = \text{Disqualified}(R_1 \cup_{\text{canon}} R_2)$$
     $$\text{Matched} \otimes \text{Faulted}(d) = \text{Faulted}(d), \qquad \text{Faulted}(d_1) \otimes \text{Faulted}(d_2) = \text{Faulted}(\min_{\text{canon}}(d_1, d_2))$$
   - **Why $\otimes$ is Strictly Order-Independent**:
     - Any definite false guard / missing state input / unmatched member branch anywhere in the candidate (`Disqualified`) **annihilates** arithmetic/copy overflow (`Faulted`) in dead/inapplicable sibling or child branches of the **same** candidate — regardless of fixed-vs-mapped order (`01a` + mirror) or sibling declaration order (`01b`!).
     - Conversely, when **all** independent guards of the candidate hold (`true`) and an expression/copy genuinely overflows (`width = 2^60` with guard `true`, or unavoidable `INT64_MAX + 1` with no false guard), no `Disqualified` factor exists, so the candidate deterministically yields `Faulted(d)`!

2. **Inter-Candidate Disjunction ($\oplus$ across candidates in a family/action bucket — Red Line `review-debate-r5.md:65` Preserved)**:
    Partition the evaluated candidates $\{E_k\}$ of the bucket into:
   - $\mathcal{M} = \{F_k \mid E_k = \text{Matched}(F_k)\}$
   - $\mathcal{F} = \{d_k \mid E_k = \text{Faulted}(d_k)\}$
   - $\mathcal{D} = \{R_k \mid E_k = \text{Disqualified}(R_k)\}$
   Apply the exact priority hierarchy:
   1. **Unique (up to `same_realization`) Winner in $\mathcal{M}$**:
      - If $\mathcal{M} \neq \emptyset$ and all $F_a, F_b \in \mathcal{M}$ satisfy `same_realization(F_a, F_b, parameters)` $\implies$ **return `Ok(winner)`** (choosing minimum canonical `frame_address`). Any `Faulted` or `Disqualified` sibling candidate is cleanly ignored (`01a`, `01a`-mirror, and `01b`-with-valid-B all succeed!).
   2. **Ambiguous Realization in $\mathcal{M}$ (Red Line!)**:
      - If $\exists F_a, F_b \in \mathcal{M}$ with `!same_realization(F_a, F_b, parameters)` $\implies$ **return `Err(Diagnostic{ErrorCode::ambiguous_template, "/selection", ...})`** (never downgraded to `TemplateGap` or masked by a 3rd candidate's `Faulted`!).
   3. **Applicable Candidate Overflow ($\mathcal{M} = \emptyset \land \mathcal{F} \neq \emptyset$)**:
      - No candidate matched, and at least one candidate had **all** its applicability guards satisfied while hitting arithmetic/copy overflow $\implies$ **return `Err(first_by_entry_address(\mathcal{F}))`** (retaining `overflow` `/copy/operand_bytes` when guard holds and `/expression/add` on unavoidable `INT64_MAX + 1`!).
   4. **Universal Guard Disqualification ($\mathcal{M} = \emptyset \land \mathcal{F} = \emptyset$)**:
      - Every candidate in the bucket was definitely disqualified by at least one false guard / unmatched member / missing state input $\implies$ **return `Err(TemplateGap{"unmatched_conditions", merged_cut})`** (identical across all sibling permutations of `01b`!).

3. **Static Overlap Proof Alignment (`prove_overlap` in `selection.cpp:695–738`)**:
   - In `validate_selection()`, when testing candidate pair `(A, B)` at an overlap witness point `parameters`, evaluate both `A` and `B` through the exact same non-throwing `evaluate_candidate` function: if either candidate evaluates to `DisqualifiedCandidate`, that witness point is not a genuine runtime overlap; if both evaluate to `Matched` with `!same_realization` $\implies$ `Err(ErrorCode::ambiguous_template, "/entries", ...)`; if a candidate whose static linear guards hold hits `FaultedCandidate(overflow)` on a witness point where the other candidate does not subsume it cleanly without ambiguity, surface `Result<void>` without aborting unrelated covered points (`01a` passes `validate_selection()`!).

---

### 4.2 `R5-SPLIT-02` (`02a` & `02b`): Zone-1 Linear Guard Normalization & Position Classification

#### Exact Zone-1 Algorithm in `compile_member_guard(expr, index_var, pointer)` (`guard.cpp` + `member_map.cpp`)
Reuse `guard.cpp`'s existing exact integer `Linear{std::int64_t offset; std::map<std::string, std::int64_t> factors;}` normalizer (`guard.cpp:17–115`) — **zero general SMT solver**:

1. **Atomic Linear Comparison Normalization (`eq`, `lt`, `le`)**:
   - Compute `diff = linear(lhs) - linear(rhs)` using checked `int64` arithmetic:
     - Because `Linear::add` (`guard.cpp:36–46`) cancels opposite coefficients and erases zero factors (`if (next == 0) out.factors.erase(name)`), **both constant comparisons (`["eq", 0, 1]`, `["lt", 2, 1]`) AND reflexive scalar comparisons (`["lt", "row.new_tokens", "row.new_tokens"]`, `["eq", "x", "x"]`) automatically reduce to `diff.factors.empty()`!**
     - When `diff.factors.empty()`:
       - `eq`: `diff.offset == 0 ? True : False`
       - `le`: `diff.offset <= 0 ? True : False`
       - `lt`: `diff.offset <  0 ? True : False`
     - Thus `["eq", 0, 1]` $\to$ `False`, `["lt", "row.new_tokens", "row.new_tokens"]` $\to$ `False`, `["le", "x", "x"]` $\to$ `True`!
2. **Boolean Connective Propagation (`and`, `or`)**:
   - `0` $\to$ `False`, `1` $\to$ `True`.
   - `and(c_1, ..., c_k)`: if any $c_i = \text{False}$ $\to$ `False`; drop `True` operands; if empty $\to$ `True`. Also run `guard.cpp`'s existing 1-variable interval consistency check (`reduce_bounds`, `L172–212`) across conjunction atoms: e.g., `["and", ["lt", "x", 4], ["lt", 5, "x"]]` has `upper < lower` on `"x"` $\to$ `False`!
   - `or(c_1, ..., c_k)`: if any $c_i = \text{True}$ $\to$ `True`; drop `False` operands; if empty $\to$ `False`.
3. **Static Position Mask Derivation (`FirstOnly` at `index == 0`, `LaterOnly` at `index >= 1`)**:
   - Evaluate satisfiability under two specializations of `index_var`:
     - **`can_be_first`**: substitute `index_var = 0` into the normalized guard and re-fold (plus 1-variable `reduce_bounds` on remaining variables). `False` $\implies$ clear `FirstOnly` bit!
     - **`can_be_later`**: constrain `index_var in [1, INT64_MAX]` in `reduce_bounds` (so `["eq", index_var, 0]` or `["lt", index_var, 1]` yields `upper = 0 < lower = 1` $\implies$ `False`!). `False` $\implies$ clear `LaterOnly` bit!
   - Set `index_independent = !surviving_guard_variables.contains(index_var)`:
     - Notice: if `index_var` only appeared inside a dead contradiction like `["and", ["lt", "idx", "idx"], ["eq", "row.b", 0]]` or `["or", ["and", 0, ["eq", "idx", 0]], ["eq", "row.b", 0]]`, folding eliminates the dead clause first, leaving `surviving_guard_variables = {"row.b"}` (`index_independent = true`)!
     - Conversely, an unprovable index guard like `["eq", "idx", 2]` has `can_be_first = false`, `can_be_later = true`, and `surviving_guard_variables = {"idx"}` (`index_independent = false`)!
4. **Effect in `interface.cpp:265–320` (`Causality::member_edges`)**:
   - Before adding a branch to `branches` or `skipped`, check:
     ```cpp
     if (branch.guard.positions == GuardPositionMask::Dead) continue;
     ```
   - **Exact Closure Verification**:
     - **`02a`**: `[A (guard: index == 0), B (guard: index > 0), A (guard: 0 | eq(0,1) | lt(row.new_tokens, row.new_tokens))]`: Branch 3 has `positions == Dead` and is skipped; `A` keeps `FirstOnly`, `B` keeps `LaterOnly`, `AB*` has no `B -> A` back-edge $\implies$ **compiles & validates cleanly!**
     - **`02b`**: Dead `child_slot = null` branch (`guard: 0 | eq(0,1) | lt(row.new_tokens, row.new_tokens)`) has `positions == Dead` and is skipped; `skipped` remains `Dead (0)`, so `B` cannot become an initial emitter $\implies$ **no false `cycle`!**
     - **Soundness Preservation**: Real `[A (row.branch == 0), B (row.branch == 1)]` has `positions == AnyPosition, index_independent == true` for both, generating `A <-> B` transitions and rejecting cyclical dependencies with `ErrorCode::cycle` at `/causality`; unprovable `index == 2` has `positions == LaterOnly, index_independent == false`, rejecting with `ErrorCode::unproven_template` at `/map_members/body`!

---

### 4.3 `U4-SI-01`, `U4-SI-03` & `⑩ R3-ASTRA-06` Closures

1. **`U4-SI-01` (`serial_lanes` Internal Directed Chain Verification in `interface.cpp:128–165`)**:
   - Currently `serial_lanes` checks `heads[lane].size() == 1 && tails[lane].size() == 1` (`indegree == 0` and `outdegree == 0`), which fails to detect a disconnected event or parallel un-ordered diamond inside a `serial` resource lane (unless total reachability from `head` to `tail` holds; wait — even better: a serial lane's `head` and `tail` are valid interval endpoints for `Order`/`StreamWait` lift iff **every** event $e$ on `lane` satisfies $\text{head} \to^* e \land e \to^* \text{tail}$, AND for strict serial chain totality, topological sort over `lane`-local `Order + Work` edges visits all $|V_{\text{lane}}|$ events with consecutive reachability `order[k] ->* order[k+1]`!).
   - Checking `order[k]` reaches `order[k+1]` (or longest path length from `head` to `tail` in the `lane` DAG equals $|V_{\text{lane}}| - 1$!) runs in **$O(|V_{\text{lane}}| + |E_{\text{lane}}|)$** over our CSR `EventAdjacency`! In any DAG, a Hamiltonian directed path (total order over all events on `lane`) exists **if and only if** the unique topological order satisfies `(u, v) in E_lane` for every adjacent pair `(order[k], order[k+1])`! That is a 6-line $O(|V_{\text{lane}}| + |E_{\text{lane}}|)$ exact theorem!

2. **`U4-SI-03` (Non-Throwing Packing Witness Resolution in `selection.cpp:191–203, 716–736`)**:
   - Convert `resolve_tensor(...)` to `Result<ResolvedTensor>`. When `packing` remainder is negative (`total_tokens < fixed_sum`) or indivisible (`remainder % divisor != 0`), return `Err(Diagnostic{ErrorCode::invalid_value, "/tensor/packing", ...})`; when `checked_add`/`checked_mul` overflows, return `Err(Diagnostic{ErrorCode::overflow, ...})`. In `prove_overlap`, an infeasible packing witness (`invalid_value`) disqualifies that candidate at the witness point cleanly instead of throwing.

3. **`⑩ R3-ASTRA-06` (Memoized Typed `same_realization` in `selection.cpp:249–289`)**:
   - Define `struct RealizationPairKey { DefId left_def; DefId right_def; const TemplateFrame * left_frame; const TemplateFrame * right_frame; Parameters params; auto operator<=>(const RealizationPairKey &) const = default; };`.
   - Pass `std::map<RealizationPairKey, bool> & memo` down recursive `same_realization` calls (scoped to one `select_from` or `prove_overlap` invocation — zero global mutable state, thread-safe!), turning worst-case $O(2^d)$ repeated sub-family equivalence checks into polynomial $O(N_{\text{subframes}}^2)$ time with **zero** `StructuredValue` allocations!

---

## 5. Exact Python 3.11+ Cleanroom Reshaping Plan

### 5.1 `src/python/prologue/common/` — Declarative Schema Compiler & Wire Hygiene

1. **`prologue/common/schema.py` *(NEW, pure Python 3.11 stdlib, `< 190` LOC)*:**
   - Implement the exact paradigm contract from `references/python311-boundaries.md`:
     - **`ValueConstraint`** + `Annotated` refinement markers: `StrictInt` (`type(v) is int`), `NonNegInt` (`>= 0`), `PosInt` (`>= 1`), `BoundedInt(lo, hi)`, `NonEmptyStr`, `Sha256Hex` (64 lowercase hex chars), `IdentifierStr`.
     - **`Discriminator(field, mapping)`** for closed tagged unions (`Union` with `Annotated[..., Discriminator(...)]`).
     - **`parse_as(cls, raw, pointer="")`** backed by `@cache`-compiled `_compile_reader(tp)`:
       - Inspects `dataclasses.fields(cls)` skipping `not f.init` fields;
       - Enforces `cls.__dataclass_params__.frozen`, `slots=True` across **every** concrete class in `cls.__mro__` (`all("__slots__" in b.__dict__ for b in cls.__mro__[:-1])`), and `kw_only=True` whenever `len([f for f in fields(cls) if f.init]) > 3`;
       - Rejects unknown wire keys (`ErrorCode.INVALID_VALUE` at `child_pointer(pointer, extra_key)`);
       - Emits exact RFC 6901 `pointer` (`~0` / `~1`) on missing/ill-typed fields via `ContractError`.
     - **`index_rows(rows, key=..., pointer=...) -> MappingProxyType[K, T]`** (detects duplicate keys with exact row pointer) and **`to_wire(obj)`** (deterministic wire projection).

2. **`prologue/common/{diagnostic,io,sglang_contract,observation}.py` *(MODIFIED)*:**
   - `diagnostic.py`: Upgrade `ErrorCode` from `(str, Enum)` to Python 3.11 **`StrEnum`**.
   - `io.py`: Keep `JSON_LIMITS`, strict UTF-8 / duplicate-key / NaN rejection, RFC 8785 JCS canonicalization, and `DigestDomain` byte-identical; type internal records cleanly.
   - `sglang_contract.py`: Replace manual `for item in raw[...]: require_exact_keys(...)` loops (`L60–175`) with frozen slotted `@dataclass` models (`ActionContract`, `ResourceContract`, `CollectiveContract`, `SglangContract`) compiled via `parse_as(SglangContract, raw)` + `index_rows(...)`, preserving every existing public function/attribute and exact `ErrorCode` + RFC 6901 pointer.
   - `observation.py`:
     - **Fix `bool`-is-`int` bug at `L33, 64, 69`**: replace `isinstance(expression, int)` with `type(expression) is int`!
     - Model `ExpressionNode` as frozen slotted sum types (`ConstExpr | VarExpr | OpExpr`) parsed once at `validate_expression` boundary rather than re-traversing untyped `list | dict | int | str` trees.

---

### 5.2 `src/python/prologue/host/` — Typed Release Manifests, Transactional Store & Native Runner

1. **`prologue/host/libraries/release.py` *(MODIFIED)*:**
   - Eliminate the banned `except (KeyError, TypeError, ValueError, StopIteration) as exc:` broad catch (`L28`) and raw nested `dict` soup:
     - Define frozen slotted `kw_only=True` boundary schemas (`LibraryManifestHeader`, `ImportReceiptRecord`, `CatalogShardRecord`, `CatalogBindingRecord`, `CatalogIndexRecord`) parsed once via `parse_as(...)`.
     - Keep `sglang::read_library` (via C++ `prologue` CLI / `validate_library_manifest`) as the single semantic overlap/digest authority while Python boundary parsing enforces structural schema & SHA-256 digest invariants cleanly via `ContractError`.
2. **`prologue/host/libraries/templates.py` *(MODIFIED)*:**
   - Replace ad-hoc `dict` mutation in `TemplatePublication` (`L11–164`) with typed `ShardSummary` / `BindingPlan` / `ObservedQuery` dataclasses + `to_wire(...)` at file publication boundaries, preserving exact `index.json` and `workers/<domain>/<pos>.json` wire outputs.
3. **`prologue/host/libraries/store.py` *(MODIFIED)*:**
   - Refactor `PublicationTransaction` (`L35–92`) to compose cleanup callbacks via `contextlib.ExitStack` / `@contextmanager def recovering(...)`: if primary work raises `exc` AND rollback raises `cleanup_err`, raise `BaseExceptionGroup("publication rollback failed", [exc, *cleanup_errors])` so neither the original failure nor rollback failure is ever masked!
4. **`prologue/host/runtime/native.py` *(MODIFIED)*:**
   - Parse `--version --format=json` payload via `parse_as(EngineVersionPayload, raw)` (`StrictInt` `abi_version`, `NonEmptyStr` `binary`/`build_id`), and manage process-execution / scratch-file leases via `ExitStack`.

---

### 5.3 `src/python/prologue/integrations/frameworks/sglang/` — Algebraic Slot Lifecycle & Encapsulated Patch Latch

1. **`sglang/abi/native_callbacks.py` *(MODIFIED)*:**
   - Replace multi-boolean/nullable `PipelineSlot` (`selected_batch`, `retired_slot`, `empty_batch_selected` — which allowed illegal states like `selected_batch = 3` AND `empty_batch_selected = True`!) with an explicit sum type + orthogonal retirement field:
     ```python
     @dataclass(frozen=True, slots=True)
     class Pending:
         pass

     @dataclass(frozen=True, slots=True)
     class NoBatch:
         pass

     @dataclass(frozen=True, slots=True)
     class SelectedBatch:
         batch_id: int

     Selection = Pending | NoBatch | SelectedBatch

     @dataclass(slots=True)
     class PipelineSlot:
         slot_id: int
         selection: Selection = field(default_factory=Pending)
         retired_slot: int | None = None
     ```
     *(Preserving the Stage 2 invariant that a single forward pass may both retire an older slot via `retired_slot` AND select a new batch via `SelectedBatch(batch_id)`!)*
   - Refactor `slot_context` (`L65–95`) with `ExitStack` so a failure **before** `slot_begin` cleanly pops the active slot stack without calling `slot_end` on an unopened native slot, while post-`slot_begin` failures chain any `slot_end` exception via `BaseExceptionGroup`.

2. **`sglang/abi/native_patch.py` & `sglang/abi/hooks.py` *(MODIFIED)*:**
   - Replace module-level mutable `global _PATCH_FAILURE, _VERIFIED_SNAPSHOT` statements in `native_patch.py` with a single frozen-reference process controller `PatchLatch` (`@dataclass(slots=True) class PatchLatch: failure: ContractError | None = None; verified: tuple[...] | None = None; depth: int = 0`), preserving the `O(1)` callable/defaults identity fast-path and irreversible fail-closed latch without `global` keyword sprawl.
   - Upgrade `HookTable.apply(indexed=True)` (`hooks.py:101–109`) to restore `owner.<name>` via `ExitStack`.

3. **`sglang/abi/profiles/rev_4e155ecc.py`, `sglang/shared/pipeline_calls.py`, `sglang/shared/calls.py` *(MODIFIED)*:**
   - Add `slots=True` (and `kw_only=True` where `> 3` `init=True` fields, e.g. `ActionCall` and `CallFrame` in `calls.py:18,32` — verifying all call sites pass keyword arguments!) and use `ExitStack` for `ContextVar` token resets in `calls.py:164–168`.

---

## 6. Atomic Slice Execution Order & Verification Gates

To guarantee `builder-sol` never enters a broken multi-thousand-line half-state, execute in **5 atomic, independently buildable & testable slices**:

1. **Slice 0 (Floor Alignment + Boundary Primitives + Legacy Bridge)**:
   - Update `pyproject.toml`, `docker/images/sglang/pyproject.toml`, `src/engine/CMakeLists.txt:134`.
   - Land `core/contracts/{ids.hpp, codec.hpp, codec.cpp}`, `core/legacy/result_bridge.hpp`, non-throwing `checked_duration.hpp`, `diagnostic.hpp` (retiring `DiagnosticError` into `result_bridge.hpp`), `expression.{hpp,cpp}`, `serving.{hpp,cpp}`, and `prologue/common/schema.py` + `diagnostic.py`.
   - Upgrade `tests/header_audit.cmake` to reject `#include <(print|format)>` in addition to `nlohmann/|core/legacy/|warning:`.
   - *Gate*: `cmake --build build -j` + `stage1_contracts_test` green.
2. **Slice 1 (`core/graph/` Cleanroom Upgrade)**:
   - Land `ScopeId`/`EventId`/`ResourceId`/`WorkId` + `IndexedTable`, `RepeatSpec` variant, `EventAdjacency` CSR (`dependency_order.hpp`, `reachability.cpp`), and non-throwing `CoarseGraph::parse` / `WireIds` / `NativeObservation` / `CoarseProjection`.
   - *Gate*: All 3 Stage 1 CTests (`stage1_codec_digest`, `stage1_graph_trace`, `stage1_native_runner`) green with identical digests.
3. **Slice 2 (`core/templates/` + Mandatory `01a`/`01b`/`02a`/`02b` + `U4-SI-01`/`U4-SI-03`/`⑩` Closures)**:
   - Land `EndpointRef` variant, Zone-1 `compile_member_guard` + compiled `MapMembers` (`02a`, `02b`), `serial_lanes` Hamiltonian chain check (`U4-SI-01`), typed `FrameRealizationCore` + memoized `same_realization` (`⑩`, retiring `local_document()` and all `.members().erase(...)`), non-throwing `Result<ResolvedTensor>` (`U4-SI-03`), and commutative `CandidateEval` semilattice (`01a`, `01b`).
   - Add dedicated C++ unit tests in `tests/stage2_templates.cpp` covering:
     - `01a` + `01a`-mirror (`(INT64_MAX, 2)` both fixed-before-mapped and mapped-before-fixed, plus `validate_selection()` whole-library check);
     - `01b` (all sibling/guard permutations: disqualified-by-guard vs guard-true `overflow /copy/operand_bytes` vs unavoidable `INT64_MAX+1` `/expression/add` vs 2-winner `ambiguous_template`);
     - `02a` (`0`, `["eq", 0, 1]`, `["lt", "row.new_tokens", "row.new_tokens"]` dead trailing `A` branch in `AB*`);
     - `02b` (dead `child_slot = null` branch vs real `[A, B]` mixed cycle `/causality` vs unprovable `index == 2` `/map_members/body`);
     - `U4-SI-01` (disconnected/diamond serial lane rejected from `serial_lanes` head/tail collapse) & `⑩` (deep shared sub-frame equivalence DAG).
   - *Gate*: `stage2_template_closure` green.
4. **Slice 3 (`adapters/sglang/` Static Contract & Non-Throwing Adapter Suite)**:
   - Land zero-DOM `sglang::Contract` flat sorted tables (`contract.{hpp,cpp}`) and non-throwing `registry.{hpp,cpp}` + `sglang/{templates,workers,actions}.{hpp,cpp}` (`0` `throw`, `0` `catch`, `0` `.members().erase(...)`).
   - *Gate*: Mechanical C++ `rg` audit returns **0 lines** across `src/engine/core/{contracts,graph,templates}` and `src/engine/adapters`; all 5 CTests green.
5. **Slice 4 (Python 3.11+ `common/`, `host/`, `sglang/` Reshaping + Full Closeout Matrix)**:
   - Land `observation.py` (`type(x) is int`), `sglang_contract.py`, `release.py`, `templates.py`, `store.py`, `native.py`, `native_callbacks.py`, `native_patch.py`, `hooks.py`, `rev_4e155ecc.py`, `pipeline_calls.py`, `calls.py`, plus Python unit tests in `tests/stage1.py` & `tests/stage2.py` verifying `schema.py` (`bool` rejection, unknown-key RFC 6901 pointer, MRO `slots=True` enforcement, `PublicationTransaction` `BaseExceptionGroup`, `PipelineSlot` pre-`slot_begin` unwind).

### Final Hard Acceptance Matrix (`codex-guardrails-and-gates.md` + `review-contract.md` §4)
1. **Mechanical Cleanroom Zero-Regression**:
   - `rg -n '#include <(print|format)>|ranges::to|flat_map|\bthrow\b|\bcatch\s*\(|\.local_document\(\)|\.members\(\)\.erase' src/engine/core/{contracts,graph,templates} src/engine/adapters` $\to$ **0 matches**.
   - `stage1_header_check` (`-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror -fsyntax-only -H`) $\to$ **0 warnings, 0 `nlohmann/`, 0 `core/legacy/`, 0 `<format>`/`<print>`**.
2. **Immutable Asset & Static Binary Integrity**:
   - `src/shared/cost_families.json`: `521 B`, SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`; `third_party/sglang` HEAD `4e155ecc31af486c2878af4943a41c8378f69525` clean.
   - `prologue` & `prologue_local_graphs`: zero dynamic deps (`readelf -d` has no `NEEDED`), raw asset substring counts `(1, 1, 1, 0)` (no `+1.52 MB` `<format>` bloat; target binary size $\le$ baseline `6.23 MB` / `4.94 MB`).
3. **Functional, Digest & Latency Budgets**:
   - `ctest --test-dir build --output-on-failure` (5/5 suites + new `01a/01b/02a/02b` & schema/unwind oracles) `< 2.0 s`; `prologue-cli self-check --build-dir build` `< 5.0 s`; `ruff check` (`py311`) `0` issues; clean `PYTHONPATH=src/python python3 -c "import prologue.host.cli.cli"` with `0` `torch`/`sglang` modules loaded.
