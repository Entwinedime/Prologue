# Stage 2.5(b) Architecture & Refactoring Plan (`planner-neon`)

> **Baseline & Governing Contracts**
> - **Sealed Stage 2 Commit**: `b6fe7cc` (`prologue` `6,230,008 B`, `prologue_local_graphs` `4,943,120 B`, `(1, 1, 1, 0)` raw asset embedding, `src/shared/cost_families.json` `521 B` frozen SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`, `third_party/sglang` frozen at `4e155ecc31af486c2878af4943a41c8378f69525`).
> - **Paradigm Skill**: `.agents/skills/modern-code-paradigm/{SKILL.md,references/*.md}` (`1c49106`) & `docs/review-contract.md` §3.3.
> - **Mandatory Stage 2 Carry-Over Acceptance Vectors**: `review-debate-r5.md` §四 (`01a`, `01b`, `02a`, `02b`) + `U4-SI-01`, `U4-SI-03`, `⑩ R3-ASTRA-06`.
> - **Pinned Toolchain**: GCC `13.3.0 -std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror` (`-static -pthread` AArch64; NO `ranges::to`, `<print>`, `flat_map`, `deducing this`, NO `<format>` in cleanroom headers); Python `>= 3.11` (`3.11.15` / `3.12.3`; stdlib-only schema codec; NO PEP 695 `type X = ...`).

---

## 1. Compatibility Seam Architecture (Zero-Drift Boundary With Untouched Stage 3/5/tools TUs)

A full source dependency audit of untouched Stage 3 (`src/engine/core/serving/`), Stage 5 (`src/engine/core/performance/`), legacy (`src/engine/core/legacy/`), and CLI (`src/engine/tools/`) translation units shows **four concrete seams** that must stay narrow, explicit, and behavior-preserving while Stage 1 & Stage 2 cleanroom libraries (`prologue_contracts`, `prologue_graph`, `prologue_templates`, `prologue_sglang`) move to **zero `throw` / zero `try-catch` / `Result<T>` everywhere**:

| Untouched Consumer Group (`file:line`) | Cleanroom APIs Currently Consumed | Stage 2.5(b) Compatibility Seam Strategy |
| :--- | :--- | :--- |
| **`core/serving/`** (`timeline.cpp:42`, `service_times.cpp`, `cpu_messages.cpp:78–92`, `native.cpp:409,438`, `sglang_session.cpp:50,80`) | `checked_add`, `CoarseGraph` direct vector fields (`.resources`, `.scopes`, `.events`, `.work`), `read_parameters`, `TemplateSelection::select`, `sglang::*` | 1. Introduce `core/legacy/result_compat.hpp` (inside `prologue_core`, **never** included by cleanroom targets) providing `unwrap_or_throw(Result<T>)`, `legacy_checked_add`, `legacy_checked_mul`, `legacy_require_repeat`, `legacy_read_parameters` so cleanroom `core/contracts/`, `core/graph/`, `core/templates/`, `adapters/sglang/` hit **0** `throw` / `catch` occurrences under `codex-guardrails-and-gates.md:27`!<br>2. Keep `CoarseGraph`'s public read/construction vectors intact (explicitly annotated `// Stage 3/5 compat storage — frozen until Stage 3 serving refactor`) while adding `static Result<CoarseGraph> parse(...)`, `Result<void> qualify() const`, and internal CSR/strong-ID views (`EventAdjacency`, `EventId`/`ScopeId`/`ResourceId`) so `cpu_messages.cpp:78–92` and `timeline.cpp` require zero serving-algorithm churn. |
| **`core/performance/`** (`work_costs.cpp:20–30`, `work_features.cpp`) | `require_fields` (on `nlohmann::json::object_t`), `require_repeat`, `Expression::evaluate`, `CoarseGraph` | Route `work_costs.cpp:20–30` and `work_features.cpp` through `core/legacy/result_compat.hpp` (`legacy_require_fields` on `nlohmann::json::object_t`, `legacy_require_repeat`, `unwrap_or_throw(expr.try_evaluate(...))`). Preserves `service_model.cpp` `-ffp-contract=off` untouched. |
| **`tools/`** (`commands.cpp`, `local_graphs.cpp`, `serving.cpp`, `execution_trace.cpp`, `main.cpp`) | `CoarseGraph::read`, `sglang::read_library`, `TemplateSelection::select`/`query`, `TemplateLibrary::instantiate`/`link_local_implementations`, `checked_add` | `tools/` sits at the process CLI boundary (already catches `DiagnosticError` in `main.cpp:22`). Update call sites mechanically to unwrap `Result<T>` via `unwrap_or_throw(...)` at the CLI boundary — keeping identical CLI flags, JSON outputs, exit codes, and `DiagnosticError` formatting. |
| **Stage 1/2 Cleanroom Tests** (`tests/stage1_contracts.cpp`, `tests/stage2_templates.cpp`, `tests/stage2_sglang.cpp`) | Direct unit tests of `prologue_graph`, `prologue_templates`, `prologue_sglang` | Migrate directly onto the new `Result<T>` APIs (asserting exact `!res && res.error().code == ... && res.error().pointer == ...`), plus add all mandatory `01a`, `01b`, `02a`, `02b`, `U4-SI-01`, `U4-SI-03`, `⑩ R3-ASTRA-06`, and C++/Python parity vectors. |

**Key structural payoff**: Placing the legacy throwing bridge exclusively inside `core/legacy/result_compat.hpp` guarantees that the mechanical cleanroom gate (`rg '\bthrow\b|\bcatch\s*\(' src/engine/core/{contracts,graph,templates} src/engine/adapters`) yields **zero** hits across all 4 cleanroom libraries while leaving Stage 3/5 semantics 100% untouched!

---

## 2. Step 0 — Atomic Python `>= 3.11` Floor Alignment & Build Audit Tightening

| File (`line`) | Exact Change |
| :--- | :--- |
| `pyproject.toml:8, 30` | `requires-python = ">=3.11"`, `target-version = "py311"`. |
| `docker/images/sglang/pyproject.toml:8` | `requires-python = ">=3.11"`. |
| `src/engine/CMakeLists.txt:134` | `find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)`. |
| `src/engine/tests/header_audit.cmake:7, 20, 33` | Extend header audit regex on public headers (`L7, L20`) to reject `/(format\|print)$` (`#include <format>` / `<print>`) in addition to `nlohmann/\|core/legacy/\|warning:`, and pass `-Werror` explicitly to `-fsyntax-only` checks. |
| `src/python/prologue/common/diagnostic.py:3, 6` | Replace `class ErrorCode(str, Enum)` with `class ErrorCode(StrEnum)` (100% `str` subclass compatibility). |
| Bare-host openEuler 22.03 smoke policy | Static AArch64 ELFs (`prologue`, `prologue_local_graphs`) continue bare-host execution smoke (`--version-json` + native CLI checks on `glibc 2.34`), while Python CLI / CTest / `self-check` run on the supported `3.11.15` (SGLang/Control/Collector) and `3.12.3` (Modeling/Host) runtimes. |

---

## 3. C++23 Full Cleanroom Refactoring Design (Exact Signatures & Algorithms)

### 3.1 `src/engine/core/contracts/` — Foundational Primitives & Monadic Boundary

1. **New `core/contracts/ids.hpp` (minimal, header-only, ~85 LOC)**:
   - `template<class... Fs> struct Overloaded : Fs... { using Fs::operator()...; };`
   - `template<std::ranges::input_range R> auto collect_vector(R&& range)` (GCC 13.3 `ranges::to` replacement).
   - `template<class Tag, std::unsigned_integral Rep = std::uint32_t> class Id` with **private constructor** friended only to `IndexedTable<Id<Tag, Rep>, T>` (plus `std::hash<Id<Tag, Rep>>` and `operator<=> = default`).
   - `template<class Key, class T> class IndexedTable` (`static_assert(!std::same_as<T, bool>)`, `static Result<IndexedTable> make(std::vector<T>, std::string_view pointer)` checking `std::in_range<Rep>(rows.size() - 1)`, `Result<Key> resolve(std::size_t, std::string_view) const`, `const T& operator[](Key) const & noexcept`, `const T& operator[](Key) const && = delete`).
   - Canonical domain ID aliases: `ScopeId`, `EventId`, `ResourceId`, `WorkId`, `DefId`, `ChildSlotId`, `ImportSlotId`, `ExportSlotId`, `BoundaryId`, `FamilyId`.
2. **New `core/contracts/codec.hpp` + `core/contracts/codec.cpp` (~140 LOC total, non-template bodies out-of-line in `.cpp` to prevent template/ELF bloat)**:
   - `std::string append_json_pointer(std::string_view base, std::string_view token)` and `append_json_pointer(std::string_view base, std::size_t index)` — single RFC 6901 escaping routine (`~` $\to$ `~0`, `/` $\to$ `~1`, root `""`), unifying `json.cpp:17`, `json.hpp:28`, and `member_map.cpp:104–109`! (Preserve `json.cpp:17`'s existing NUL-key rendering in byte-decoder fixtures.)
   - `class JsonCursor`:
     - `explicit JsonCursor(const StructuredValue& node, std::string pointer = {}) noexcept`
     - `JsonCursor(const StructuredValue&&, std::string = {}) = delete;` (blocks temporary-owner cursor borrows!)
     - **Zero throwing `.child()` method!** All operations return `Result<...>`:
       - `Result<JsonCursor> require_object(std::initializer_list<std::string_view> required, std::initializer_list<std::string_view> optional = {}) const` (reports exact RFC 6901 pointer for unknown field or missing required field; distinguishes missing vs. present `null`)
       - `Result<JsonCursor> field(std::string_view key) const`
       - `std::optional<JsonCursor> opt_field(std::string_view key) const`
       - `Result<std::int64_t> as_i64() const`, `template<std::integral Int> requires (!std::same_as<Int, bool>) Result<Int> as_int() const` (`ErrorCode::overflow` if out of `std::in_range<Int>`, `ErrorCode::invalid_value` if wrong JSON type)
       - `Result<bool> as_bool() const`, `Result<std::string_view> as_str() const`, `Result<std::string_view> as_non_empty_str() const`
       - `Result<std::span<const StructuredValue>> as_array() const` + `template<class T, class Fn> Result<std::vector<T>> parse_array(Fn&& fn) const`
       - `std::unexpected<Diagnostic> fail(ErrorCode code, std::string detail) const`
3. **`core/contracts/checked_duration.hpp`**:
   - Add `class PositiveRepeat` (private ctor, `static Result<PositiveRepeat> make(std::int64_t count, std::string_view ptr = "/repeat_count")`, `constexpr std::int64_t value() const noexcept`).
   - Add non-throwing `Result<std::int64_t> try_add(std::int64_t a, std::int64_t b, std::string_view ptr)`, `try_mul(...)`, `try_repeated_duration(PositiveRepeat, std::int64_t unit_ns, std::string_view ptr = "/work_ns")`.
   - Move throwing `checked_add` / `checked_mul` / `require_repeat` / `repeated_duration` wrappers out of cleanroom into `core/legacy/result_compat.hpp`.
4. **`core/contracts/json.{hpp,cpp}`**:
   - Keep `JsonDocument::read`, `wire_json`, `canonical_json`, `content_id` byte-for-byte identical.
   - Remove throwing `require_fields` from `json.hpp` (move `nlohmann::json` overload to `core/legacy/result_compat.hpp`); add non-throwing `StructuredValue::try_get<T>(std::string_view ptr)` or use `JsonCursor` exclusively across cleanroom callers.
5. **`core/contracts/expression.{hpp,cpp}`**:
   - Change `ExpressionOperator::Reduce` to `Result<std::int64_t> (*)(std::int64_t, std::int64_t)`.
   - Expose `static Result<Expression> parse(codec::JsonCursor cur)`, `Result<std::int64_t> try_evaluate(const Parameters& params) const`, `Result<Parameters> parse_parameters(codec::JsonCursor cur)`.
   - Keep `Expression::document()` canonicalization bit-for-bit identical (binary commutation on `add`/`mul`/`eq`, exact identity stripping).

---

### 3.2 `src/engine/core/graph/` — Owner-Scoped IDs & Shared CSR Adjacency

1. **`core/graph/dependency_order.hpp`**:
   - Enhance `EventAdjacency`:
     - Add `static Result<EventAdjacency> make(std::size_t events, std::vector<Edge> edges, std::string_view pointer = "/edges")` verifying `source < events && target < events` before sorting/deduplicating.
     - Guard `std::span<const std::size_t> operator[](std::size_t event) const & noexcept` and delete `operator[](std::size_t) const && = delete`.
     - Add templated `IndexedAdjacency<IdT>` (or reuse `EventAdjacency` directly via `IdT::ordinal()` wrapper) to avoid code duplication while preventing cross-domain ID swaps.
2. **`core/graph/reachability.{hpp,cpp}`**:
   - Change signature to `Result<Reachability> visible_reachability(const EventAdjacency& successors, std::span<const std::size_t> visible)` (eliminating `std::vector<std::vector<std::size_t>>` nested heap allocations across both `graph/` and `templates/interface.cpp`!).
   - Inside `visible_reachability`, validate `dependency_order(successors).size() == successors.size()` (returning `ErrorCode::invalid_value, "/edges", "dependency cycle"` to preserve exact existing diagnostic code!) and use a reusable flat `std::vector<std::uint8_t> visited` + pre-reserved `std::vector<std::size_t> stack` (eliminating `std::vector<bool>` + per-origin vector reallocations!).
3. **`core/graph/wire_ids.hpp`**:
   - Replace throwing constructor/methods with `static Result<WireIds> parse(codec::JsonCursor array_cursor)` and `Result<std::size_t> resolve(std::int64_t wire_id, std::string_view pointer) const` and `Result<void> order_scopes()`, preserving exact deterministic topological scope order and unique-root / cycle diagnostics.
4. **`core/graph/{types,state,observation,graph,projection}.{hpp,cpp}`**:
   - Migrate all `read(...)` / `validate()` / `project(...)` functions to `Result<T>` (`parse(codec::JsonCursor)` / `qualify() -> Result<void>`).
   - In `GraphWork`, carry `PositiveRepeat repeat_count` (or validate once in `parse`/`qualify`) and keep checked duration multiplication (`try_repeated_duration`) wherever `work_ns` is computed.
   - In `GraphPort` (`graph.hpp:24–34`), verify port-use payload invariants in `parse_graph_port(JsonCursor)` (keeping orthogonal `wait`/`rendezvous` options only where valid for their `PortUse`, never forcing mutually independent attributes into artificial Cartesian variants).
   - Preserve `CoarseGraph`'s public data vectors for untouched Stage 3/5 readers (`cpu_messages.cpp`, `timeline.cpp`, `work_costs.cpp`) while ensuring all Stage 1/2 cleanroom producers (`CoarseGraph::parse`, `project_observation`, `GraphInstantiation::instantiate`) construct valid graphs via non-throwing `Result<CoarseGraph>`!

---

### 3.3 `src/engine/core/templates/` — Algebraic Core & Mandatory Closure of `01a`, `01b`, `02a`, `02b`, `U4-SI-01`, `U4-SI-03`, `⑩ R3-ASTRA-06`

#### A. Algebraic Sum Types (`library.hpp`, `library.cpp`, `validation.cpp`)
1. **`TemplateReference`** (eliminating `library.hpp:29–36` `{size_t event; optional<size_t> child; bool imported;}`):
   ```cpp
   struct LocalEventRef   { std::size_t event; auto operator<=>(const LocalEventRef&) const = default; };
   struct ImportedSlotRef { std::size_t slot;  auto operator<=>(const ImportedSlotRef&) const = default; };
   struct ChildExportRef  { std::size_t child; std::size_t exported; auto operator<=>(const ChildExportRef&) const = default; };
   using TemplateReference = std::variant<LocalEventRef, ImportedSlotRef, ChildExportRef>;
   ```
   - `Result<TemplateReference> parse_template_reference(codec::JsonCursor cur)` rejects `imported && child.has_value()` **once at Zone 1** (`ErrorCode::invalid_value` / `invalid_reference`).
   - `StructuredValue encode_template_reference(const TemplateReference&)` emits the exact existing wire shape (`{"event": ..., "child": null|idx, "imported": bool}`) — 100% wire/digest compatible!
   - Definition-level `qualify_reference(const TemplateDefinition&, const TemplateReference&, bool allow_mapped_child, std::string_view ptr) -> Result<void>` uses exhaustive `std::visit(Overloaded{...}, ref)` — still checking bounds against `events`/`imports`/`children[c].contract.exports` and mapped-child edge-role exclusion!
2. **`RepeatSpec`** (eliminating `library.hpp:44–45` `{int64_t repeat_count = 1; optional<Expression> repeat{};}`):
   ```cpp
   using RepeatSpec = std::variant<PositiveRepeat, Expression>; // FixedRepeat | SymbolicRepeat
   ```
   - Wire parser rejects records specifying **both** `repeat_count` and `repeat` (or `repeat_count < 1`).
   - Encoder emits `"repeat"` for `Expression` and `"repeat_count"` (when `> 1`) for `PositiveRepeat` — 100% canonical-digest compatible!
3. **`TemplateInterface::ports`** (eliminating raw `StructuredValue ports;` at `library.hpp:90`):
   ```cpp
   struct InterfacePortWait {
       std::size_t resource;
       std::size_t begin;
       auto operator<=>(const InterfacePortWait&) const = default;
   };
   struct InterfacePort {
       std::string name;
       Direction direction;
       PortUse use;
       Relation relation;
       std::size_t event;
       std::optional<TensorRule> tensor{};      // or canonical operand projection
       std::optional<InterfacePortWait> wait{};
       std::optional<std::size_t> rendezvous{};
       // Exact operator== / document() preserving canonical wire JSON
   };
   ```
   - Eliminates ALL `port.at("event").get<size_t>()`, `port.at("use") == StructuredValue("control")`, `declared.at("wait").at("begin")` JSON lookups in `interface.cpp:22–25, 108–113`!

#### B. Zone 1 `MapMembers` AST Retention & Sound Local Guard Folding (`member_map.{hpp,cpp}`, `guard.{hpp,cpp}`, `interface.cpp`) — Closes `R5-SPLIT-02` (`02a` & `02b`) + `U4-SI-01`
1. **Shared Non-Throwing Linear Guard Engine (`guard.{hpp,cpp}`)**:
   - Replace `throw DiagnosticError` (`guard.cpp:16–34`) and `try { ... } catch (const DiagnosticError&)` (`guard.cpp:198–205`) with `struct LinearExpr` whose `try_scale` / `try_combine` / `from_expression(const Expression&)` return `Result<LinearExpr>` (`ErrorCode::invalid_value` or `ErrorCode::overflow` at `"/guard"`).
   - `Result<void> validate_linear_guard(const Expression& expr, std::string_view ptr = "/guard")` operates **directly on the parsed `Expression` AST** (no `.document()` round-trip!).
   - `Result<GuardProof> prove_overlap(...)` uses `Result`-returning `reduce_bounds(...)` — treating `ErrorCode::overflow` in bound reduction as an explicit non-throwing fallback to bounded witness enumeration (zero `try/catch`!).
   - Export **one shared local guard classifier** reusing `LinearExpr` (Law 7 Minimality):
     ```cpp
     enum class BranchPositionClass : std::uint8_t {
         Unsatisfiable, // Provably false for all int64 inputs with index_slot >= 0
         FirstOnly,     // Satisfiable only when index_slot == 0
         LaterOnly,     // Satisfiable only when index_slot >= 1
         Either,        // Independent of index_slot (may fire at 0 or >= 1; keeps exact_positions = true!)
         IndexComplex,  // Depends on index_slot outside {FirstOnly, LaterOnly, Unsatisfiable} (exact_positions = false)
     };
     BranchPositionClass classify_member_guard(const Expression& guard, std::string_view index_slot) noexcept;
     ```
   - **Exact Sound Local Folding Rules in `classify_member_guard` (Strictly Bounded, Zero General SMT!)**:
     1. Compute 3-valued `LocalTruth { AlwaysFalse, AlwaysTrue, Unknown }` recursively on the validated linear AST:
        - Integer constant `c`: `c == 0 ? AlwaysFalse : AlwaysTrue`.
        - Atomic linear comparison `op(L, R)` (`eq`, `le`, `lt`): normalize `diff = try_sub(L, R)` via checked `LinearExpr`. If overflow occurs $\implies$ `Unknown` (fail-safe!). Otherwise:
          - If `diff.factors.empty()` (closed constant OR self-cancellation like `lt(row.new_tokens, row.new_tokens)` $\to$ `diff = 0`, `eq(0, 1)` $\to$ `diff = -1`, `le(add(x, 1), x)` $\to$ `diff = +1`): evaluate `op(diff.offset, 0)` directly $\implies$ `AlwaysTrue` or `AlwaysFalse`!
          - If `op == eq` and `impossible_gcd(diff)` (e.g., `2*x == 1`): `AlwaysFalse`!
          - If `diff.factors` has single variable `index_slot`: check feasibility against built-in domain `index_slot >= 0` (e.g. `lt(index_slot, 0)` $\implies$ `AlwaysFalse`, `le(0, index_slot)` $\implies$ `AlwaysTrue`)!
        - `eq(bool_expr, 0)` / `eq(0, bool_expr)`: invert `AlwaysTrue` $\leftrightarrow$ `AlwaysFalse`; `eq(bool_expr, 1)` / `eq(1, bool_expr)`: identity.
        - `and(a_1..a_k)`: any `AlwaysFalse` $\implies$ `AlwaysFalse`; all `AlwaysTrue` $\implies$ `AlwaysTrue`; else `Unknown`.
        - `or(a_1..a_k)`: all `AlwaysFalse` $\implies$ `AlwaysFalse`; any `AlwaysTrue` $\implies$ `AlwaysTrue`; else `Unknown`.
     2. If `LocalTruth == AlwaysFalse` $\implies$ return **`BranchPositionClass::Unsatisfiable`**.
     3. Otherwise flatten top-level conjuncts (`and` / `eq(B, 1)`), discard `AlwaysTrue` conjuncts, and tighten `index_slot` interval `[lo, hi]` (initialized to `[0, INT64_MAX]`) over single-variable `index_slot` linear comparisons:
        - If `lo > hi` $\implies$ **`Unsatisfiable`**.
        - If any remaining conjunct mentions `index_slot` (multi-variable or inside `or` or negation) $\implies$ **`IndexComplex`**.
        - Else if `lo == 0 && hi == 0` $\implies$ **`FirstOnly`** (handles `eq(i, 0)`, `eq(0, i)`, `le(i, 0)`, `lt(i, 1)`, AND `and(eq(i, 0), eq(row.tag, 1))`).
        - Else if `lo >= 1 && hi == INT64_MAX` $\implies$ **`LaterOnly`** (handles `le(1, i)`, `lt(0, i)`).
        - Else if `lo == 0 && hi == INT64_MAX` $\implies$ **`Either`** (handles `1`, `eq(row.branch, 0)` — preserving `exact_positions = true` per `review-debate-r5.md:66`!).
        - Else (e.g. `eq(i, 2)`, `le(i, 1)`) $\implies$ **`IndexComplex`**.
2. **`MapMembers` (`core/templates/member_map.{hpp,cpp}`)**:
   - **Drop `StructuredValue source_` completely** (or verify wire-equivalence of `MapMembers::document()` against all Stage 2 canonical digests — note: if any legacy fixture embeds un-commuted expressions inside `map_members`, `MapMembers` may preserve raw wire expression only for `document()` OR confirm `Expression::document()` canonical equality across all golden tests; Zone 2 NEVER reads any raw DOM!).
   - Store compiled immutable fields:
     ```cpp
     enum class MemberResultType : std::uint8_t { Int64, Bool };
     enum class MemberReductionOp : std::uint8_t { Count, Sum, Minimum, Maximum, All, Any };
     struct MemberResultSpec { std::string name; MemberResultType type; };
     struct MemberBranch {
         std::optional<std::size_t> child_slot;
         Expression guard;
         BranchPositionClass position_class;
         std::vector<Expression> results; // positional, 1-to-1 with result_specs_
     };
     struct MemberReduction { std::string name; MemberReductionOp op; std::size_t result_index; };
     ```
   - `static Result<MapMembers> parse(codec::JsonCursor cur)` parses every guard and result `Expression` **once**, validates linear guards via `validate_linear_guard`, classifies `position_class` via `classify_member_guard`, precomputes sorted unique `child_slots_` (`std::span<const std::size_t> child_slots() const noexcept`), and returns a constructed-valid `MapMembers`.
   - `Result<MemberExpansion> expand(const StructuredValue& work) const` evaluates pre-compiled `branch.guard.try_evaluate(params)` and `branch.results[r].try_evaluate(params)` with **zero** `Expression::read` calls, **zero** string-map reduction lookups, and **zero** `std::logic_error`!
3. **`interface.cpp` — Closure of `02a`, `02b`, AND `U4-SI-01`**:
   - **`02a` & `02b`**: `InterfaceConstruction::take` iterates `body.map_members->branches()` directly (zero `body.map_members->document()` or `Expression::read`!):
     - `BranchPositionClass::Unsatisfiable` $\implies$ `continue;` (dead emit branches never add `later` to `A`; dead `child_slot = null` never sets `skipped |= first`!).
     - `FirstOnly` $\implies$ `positions = first`; `LaterOnly` $\implies$ `positions = later`; `Either` $\implies$ `positions = either`; `IndexComplex` $\implies$ `positions = either; exact_positions = false;`.
     - Frontier remains strictly `O(|B|)` states, keeping `row.branch == [0, 1]` real mixed cycles as `cycle /causality`, unproved index examples as `unproven_template /map_members/body`, and ordinary `K=0` / `empty_members_no_effects` intact!
   - **`U4-SI-01` (Exact $O(V + E)$ Serial-Lane Internal Total-Order Chain Check in `serial_lanes`)**:
     - For each serial resource lane `lane` with $n \ge 1$ placed events, build lane-local `EventAdjacency` from intra-lane `work` + `Relation::Order` edges and run `order = dependency_order(lane_adj)`.
     - The lane forms a valid internal total-order chain **iff** `order.size() == n` (acyclic) **AND** for every $0 \le k < n - 1$, `std::ranges::contains(lane_adj[order[k]], order[k + 1])` (Hamiltonian directed path — rejects internal fork-join diamonds and disconnected components that falsely had unique head/tail in v5!).
     - Only when the chain proof holds does `lane` advertise `head = order.front()` and `tail = order.back()` to match `root` exports!
   - Replace `std::vector<std::vector<std::size_t>> successors_` with flat edge-list + `EventAdjacency::make(...)` passed directly to `visible_reachability`.

#### C. Non-Throwing Candidate Evaluation Semilattice, Typed Keys & Memoization (`selection.{hpp,cpp}`) — Closes `R5-SPLIT-01` (`01a` & `01b`) + `U4-SI-03` + `⑩ R3-ASTRA-06`
1. **Two-Level Algebraic Candidate Semilattice (Zero `try/catch`!)**:
   - **Level 1 — Intra-Candidate Conjunction (`CandidateEval`)**:
     ```cpp
     struct EvalMatched   { TemplateFrame frame; };
     struct EvalAmbiguous { std::string site; };
     struct EvalFault     { Diagnostic diagnostic; };     // Candidate-local arithmetic/copy overflow or bad expr eval
     struct EvalRejected  { RejectedCall rejection; };    // Definite non-applicability (guard/state/param/row/map-guard/serial-order)
     using CandidateEval = std::variant<EvalMatched, EvalAmbiguous, EvalFault, EvalRejected>;
     ```
     - **Within ONE candidate** (`FrameSelection::evaluate_candidate` AND `expand_members`'s recursive `validate_member_frame`):
       - **Do NOT short-circuit on `EvalFault`!** Maintain `std::optional<Diagnostic> local_fault;` and `std::optional<std::string> local_ambiguity;` while checking ALL required obligations of that candidate:
         1. Root guard (`try_evaluate` $\to$ `0` is `EvalRejected`, overflow is `local_fault`) & state input (`!accepts_state` is `EvalRejected`).
         2. Every non-mapped fixed child call: check `call.row` bounds (`EvalRejected`), run `call.try_bind(parameters, members)` (overflow $\to$ record `local_fault` and `continue` to remaining siblings/map!), recurse `resolve(...)`:
            - If child returns `EvalRejected` $\implies$ **immediately return `EvalRejected`** (attaching caller frame context) — **definite disqualification absorbs `local_fault` and `local_ambiguity` of this candidate!**
            - If child returns `EvalFault` $\implies$ stash in `local_fault` (if empty) and **continue** checking remaining siblings & `map_members`!
            - If child returns `EvalAmbiguous` $\implies$ stash in `local_ambiguity` and **continue** checking remaining siblings & `map_members`!
         3. If `body.map_members`: run non-throwing `library.try_expand_members(source, work_)` where each mapped member's argument evaluation (`expression.try_evaluate`), recursive `validate_member_frame` (including all sibling children & `try_require_copy_geometry`), and serial-lane adjacency check obey the **exact same intra-candidate rule**: any `EvalRejected` on any member or descendant immediately absorbs any `EvalFault` from another sibling descendant or mapped argument!
         4. If `!body.empty_members_no_effects || !members_empty`: run `try_require_copy_geometry(body, parameters)` — overflow records `local_fault` (`ErrorCode::overflow, "/copy/operand_bytes"`).
       - After all obligations finish: if no obligation returned `EvalRejected`, emit `EvalAmbiguous` (if `local_ambiguity`), else `EvalFault` (if `local_fault`), else `EvalMatched`!
   - **Level 2 — Cross-Candidate Disjunction (`FamilyChoiceAccumulator::merge(CandidateEval)`)**:
     - Across **different** candidates in a family or root group:
       1. `EvalAmbiguous` (or two non-equivalent `EvalMatched` realizations) $\to$ **highest precedence** (`ErrorCode::ambiguous_template, "/selection"`).
       2. `EvalMatched` $\to$ **dominates** `EvalFault` and `EvalRejected` from *other* candidates (equivalent realizations tie-break by smallest `frame_address`).
       3. `EvalFault` $\to$ **dominates** `EvalRejected` from *other* candidates (preserving exact `/copy/operand_bytes` or `/expression/add` when no candidate matched and an applicable candidate overflowed!).
       4. `EvalRejected` $\to$ merges `RejectedCall` into `TemplateGap` (`unmatched_conditions` / `no_declared_candidates`).
   - **Public API**: `Result<SelectionResult> TemplateSelection::select_outcome(...)` (returning `std::unexpected(Diagnostic)` for `ambiguous_template` / `overflow` / malformed work, or `SelectionResult = std::variant<TemplateEntry, TemplateGap>` for match/gap).
2. **Eliminate All `.local_document()` / `.document()` + `.members().erase(...)` Round-Trips**:
   - Introduce explicit value projection structs with `operator<=> = default` / `operator== = default`:
     - `FrameLocalKey` (fields of `TemplateFrame` minus `definition`, `guard`, `constants`, `rebinding`; handles `state_input` $\to$ `state.contract()` and `required_peers` omission directly in C++).
     - `DefinitionContractKey` (`children` minus `imports`, `resources`, `kv_accesses`, `slot_accesses`).
     - `ResolvedBodyKey` (evaluated `TemplateWork` repeats & `ResolvedTensor` shapes/packings, evaluated `TemplatePort` tensors, evaluated non-mapped `children` arguments; excludes `parameters` & `fixed` by structure — zero JSON serialization!).
   - Rewrite `FamilyIndex::add`, `FamilyIndex::child_contracts`, and `same_realization` on these typed keys — zero `.erase(...)`, zero red-black-tree DOM comparisons in hot paths!
3. **Path-Safe Sub-Family Memoization (`⑩ R3-ASTRA-06`)**:
   - Inside `FrameSelection` (scoped to one `select_outcome` invocation), memoize `resolve` on `MemoKey{ FamilyId family; Parameters arguments; const StructuredValue* members_ptr; std::size_t members_len; }`:
     - Cache `EvalMatched`, `EvalAmbiguous`, `EvalFault` directly (100% path-independent!).
     - For `EvalRejected`, store the **relative** child path suffix (`rel_path`) from that family's root and rebase onto the current `path_` upon cache hit (preventing stale caller-path corruption when the same family is queried from two different call paths!).
4. **Structured Packing Witness Outcomes (`U4-SI-03`)**:
   - Change `resolve_tensor` to `Result<ResolvedTensor> try_resolve_tensor(const TensorRule&, const Parameters&, std::string_view ptr)` returning `ErrorCode::invalid_value, "/tensor/packing"` on negative extent or capacity violation (`shape[0] > count * extent` via overflow-free quotient/remainder) and `ErrorCode::overflow` on arithmetic overflow.
   - In `overlap_qualifications`, replace nested `try/catch (DiagnosticError)` + `catch (std::invalid_argument)` (`selection.cpp:715–735`) with explicit `WitnessOutcome = std::variant<WitnessEqual, WitnessDifferent, WitnessInfeasible>` carrying the structured `Diagnostic` reason cleanly (while preserving exact `"disjoint"` / `"equivalent"` / `"unproven_template"` public statuses and `"ambiguous_template"` rejection!).

#### D. `bindings.cpp`, `instance.cpp`, `local.cpp`, `production.cpp`, `entries.cpp`, `adapters/sglang/`
- **`bindings.cpp`**: Replace `throw DiagnosticError` / `throw std::invalid_argument` with `Result<void>`; extract free `attenuate_permissions(need, cert_perms, source_delegable, target_grant) -> Result<std::set<StateAccess>>` eliminating dummy `RebindingCertificate{row.grant.permissions}` temporaries (`bindings.cpp:200, 202`); parse `worker_roles` lookup cleanly via `JsonCursor`; keep all live authority checks (certificates, `KvBinding` slice containment, pool generations, target resources) 100% intact!
- **`instance.cpp`**: Migrate `GraphInstantiation` to `Result<CoarseGraph> try_instantiate(...)`; **delete** `const auto parent_work = StructuredValue(*parent.work);` (`L84` — pass `*parent.work` by `const&` directly to `admitted_members`!); use `definition.map_members->child_slots()` (`noexcept std::span`, zero `std::set` allocation per scope!); keep live `instance.cpp:353` target tensor version overflow check!
- **`local.cpp`, `production.cpp`, `entries.cpp`, `identity.cpp`, `validation.cpp`**: Convert all throwing readers/validators/compilers to `Result<T>` while keeping `TemplateLibrary::parse(...)` as the single constructed-valid entry point (retaining `freeze` structural closure, receipt verification, and `validate_observations` as explicit named qualification passes).
- **`adapters/sglang/contract.{hpp,cpp}`**: Parse embedded `sglang_contract.json` once into immutable sorted `std::vector` tables (`ActionKindSpec`, `PortSpec`, `SignalSpec`, `ResourceCallSpec`, `PayloadRuleSpec`) queried via `std::ranges::binary_search` / `lower_bound` on `std::string_view` (`noexcept`), dropping `StructuredValue document` (`contract.cpp:46`) while retaining `ContractIdentity` (`shared_digest`, `raw_digest`, `abi_revision`, `contract_revision`). Preserve exact `(1, 1, 1, 0)` byte occurrences in `prologue` and `prologue_local_graphs`.
- **`adapters/sglang/{templates,workers,actions}.cpp` & `adapters/registry.cpp`**: Migrate internal parsing/binding to `Result<T>` + `JsonCursor`, preserving exact action/worker/serving semantics and live generation/ownership checks.

---

## 4. Python 3.11+ Full Refactoring Design (Exact Schemas & Ownership)

### 4.1 New `src/python/prologue/common/schema.py` (~135 LOC, Zero External Dependencies)
Implement the exact canonical stdlib codec specified in `.agents/skills/modern-code-paradigm/references/python311-boundaries.md`:
- `BoundedInt`, `RegexFullMatch`, `Discriminator(key="kind")`, `StrictInt`, `NonNegInt`, `PosInt`, `NonEmptyStr`, `Sha256Hex`.
- `child_pointer(pointer, token)` (RFC 6901 `~0`/`~1` escaping, root `""`).
- `_verify_wire_dataclass(cls)` enforcing MRO-wide `__slots__`, `frozen=True`, and `kw_only=True` on all `init` fields.
- `@functools.cache def _compile_plan(schema)`:
  - `Annotated[..., Discriminator(key)]` $\implies$ $O(1)$ tag dispatch via `Literal["..."]` (bans untagged non-Optional unions!).
  - `T | None` (no default) $\implies$ required-nullable; `default` / `default_factory` $\implies$ omissible.
  - Strict scalars (`type(raw) is schema`, rejecting `bool` for `int` and `Literal[1]`) + signed `int64` bounds emitting `ErrorCode.OVERFLOW`.
  - `StrEnum`, `tuple[T, ...]`, `frozenset[T]` (duplicate $\implies$ `ErrorCode.CONFLICT` at offending row ordinal!), `Mapping[K, V]` $\implies$ `MappingProxyType`.
  - Direct emission of `ContractError(code, detail, pointer)`.
- `parse_as(model, raw, pointer="")`, `index_rows(rows, key_fn, pointer)`, and explicit `to_wire(obj)` recursive serializer (`dataclass` $\to$ `dict`, `MappingProxyType` $\to$ `dict`, `tuple`/`frozenset` $\to$ `list`, `StrEnum` $\to$ `str`) for canonical UTF-8 JSON encoding!

### 4.2 Module-by-Module Python 3.11+ Transformations

| Module | Concrete Type Signatures & Structural Refactoring | Preserved Invariants & Parity |
| :--- | :--- | :--- |
| **`common/sglang_contract.py`** | Replace 130 LOC of `_fields`/`_require`/`_index` with module-scope `@dataclass(frozen=True, slots=True, kw_only=True)` models (`ActionKindSpec`, `PortSpec`, `SignalSpec`, `ResourceCallSpec`, `CollectiveSpec`, `SglangContractDocument`) + `StrEnum`s (`ActionRole`, `PortDirection`, `PortUse`, `SignalGate`, `ResourceKind`) parsed via `parse_as` + `index_rows`. | 100% parity with C++ `adapters/sglang/contract.cpp` on `ErrorCode`, RFC 6901 pointers, `shared_digest`, `raw_digest`, and `RECORD`-owned discovery. |
| **`common/observation.py`** | Fix latent `isinstance(expression, int)` bool-acceptance bug (`L32–75`) via strict `type(x) is int` / `StrictInt`; type `ObservedPort`, `ObservedWork`, `ObservedScope` as frozen `slots` dataclasses with explicit `to_wire()` for wire output. | Preserves exact observation schema & canonical JSON bytes; rejects `bool` in integer expression/extent slots. |
| **`host/libraries/release.py`** | Delete the ~250 LOC manual dict validator AND delete the banned `except (KeyError, IndexError, AttributeError, TypeError):` wrapper (`L26–29`)! Define frozen `slots` schemas (`ReleaseManifest`, `CurrentPointer`, `ShardHeader`, `LibraryManifestV2`, `ImportReceipt`, `OverlapQualification`, `TemplateIndex`) parsed via `parse_as`. | Preserves C++ `sglang::read_library` as the **sole** overlap semantic authority (zero Python `prove_overlap` duplication!), path confinement (`asset_path`), canonical SHA-256 content-ID verification, legacy projection & strict equality (`type(a) is type(b)`), and post-commit immutability. |
| **`host/libraries/store.py`** | Parse `.pending.json` into `PendingJournal` (`release: RelativeReleasePath`, `base: str`) and `current.json` into `CurrentPointer` via `parse_as`. Wrap the publish candidate body in commit-aware `with recovering(lambda: self.recover(LibraryRelease(self.root))):` (`ExitStack` + `BaseExceptionGroup`) inside `file_lock`. | **Never** registers unconditional `rmtree(candidate)` across `current.json` swap! Preserves lock-held recovery, journal crash safety, hard-linked inode sharing, stale-`expected` / already-applied early return, and preserves both primary + recovery failures via `BaseExceptionGroup`. |
| **`host/libraries/templates.py`** | Type `ShardRecord` / `BindingRecord` metadata at boundary reads; scope temporary staging cleanup via `ExitStack`. | Preserves multi-`pp_rank` lookup (`⑨ R3-ASTRA-05`), `same_worker` matching, and second-worker failure isolation. |
| **`host/runtime/native.py`** | Parse `--version-json` via `parse_as(EngineVersionFingerprint, raw)` (`binary: NonEmptyStr`, `abi_revision: Literal[1]`, `contract_revision: Literal[2]`, `build: NonEmptyStr`) and `PROLOGUE_BUILD_RECEIPT` binary rows via `parse_as(ReceiptBinarySpec, raw)`. Replace Python `<3.11` `hasattr(hashlib, "file_digest")` branch (`L138`) with direct `hashlib.file_digest(stream, "sha256")`. Use `ExitStack` in `_slot()` and `start()`. | Preserves read-only executable checks (`0o555`), hardlink/copy pinning, `flock`, subreaper + process-group `SIGTERM`/`SIGKILL` reaping, and version/SHA-256 verification. |
| **`sglang/abi/native_callbacks.py`** | Refactor `PipelineSlot` (`L53–62`) into frozen `slots` `PipelineSlot(scheduler, round, slot, pp_loop_size, selection: Selection = Pending(), retired_slot: int | None = None)` where **`Selection = Pending \| NoBatch \| SelectedBatch(empty_sync: bool)`** dispatched by `match / case` + `assert_never`, keeping `retired_slot` **orthogonal** (`with_selection` / `with_retired` returning `Self` via `dataclasses.replace`). In `pp_slot`, push `_active_slot.reset` and `callbacks.slot_end` onto `ExitStack` **before** invoking `callbacks.slot_begin` so `slot_end` and token reset still unwind deterministically if `slot_begin` raises! | Preserves exact `check_launch`, `slot_retired` modulo invariant, `ContextVar` isolation, and callback ordering when `slot_begin` throws. |
| **`sglang/abi/native_patch.py`** | Encapsulate `_failure` and `_verified` inside a module-owned `_AbiPatchGuard` instance (eliminating `global _failure` and `global _verified` at `L42, L111`). | Preserves exact process-wide fail-closed ABI latch, `O(1)` identity snapshot (`__code__`, `__module__`, `__defaults__`, `__kwdefaults__`, `__signature__`), and `0` business dispatches after live mutation. |
| **`sglang/abi/hooks.py` & `sglang/shared/calls.py`** | Ensure `hooks.py` unwind propagates dual failures via `BaseExceptionGroup` where cleanup raises alongside primary work; extract frozen `slots` value types for `ContinuationRecord` & `CallerFrameRecord` in `calls.py` while keeping live mutable `CallFrame` capture state cleanly encapsulated without over-engineering. | Preserves inherited-attribute `delattr` / instance `setattr` LIFO hook restoration and portable zero-Torch import boundary. |

---

## 5. Incremental Slice Execution Order & Verification Gates

Execute in **5 self-contained, independently testable slices** (verifying zero warnings, header audit, CTest `< 2.0 s`, and `self-check` `< 5.0 s` after each slice):

1. **Slice 0 — Floor & Primitives**:
   - Step 0 Python `>= 3.11` alignment (`pyproject.toml`, `docker/images/sglang/pyproject.toml`, `CMakeLists.txt`, `header_audit.cmake`, `diagnostic.py`).
   - Add `core/contracts/{ids.hpp,codec.hpp,codec.cpp}`, `core/legacy/result_compat.hpp`, non-throwing `checked_duration.hpp`, `expression.{hpp,cpp}`, and `prologue/common/schema.py`.
   - **Gate**: `stage1_header_check` (now rejecting `<format>`/`<print>`), `stage1_contracts_test`, Python `schema.py` unit vectors on **both** `3.11.15` and `3.12.3`.
2. **Slice 1 — Graph Core + `MapMembers` + `guard.cpp` + `interface.cpp` (`02a`, `02b`, `U4-SI-01`)**:
   - Refactor `core/graph/{dependency_order.hpp,reachability.{hpp,cpp},wire_ids.hpp,types,state,observation,graph,projection}` onto `Result<T>` + `EventAdjacency` CSR + `Id<Tag>`.
   - Refactor `core/templates/{guard,member_map,interface}`: compiled `MapMembers` AST, `classify_member_guard`, `EventAdjacency` reachability, and $O(V+E)$ Hamiltonian `serial_lanes` chain check.
   - **Gate**: All **`02a`**, **`02b`**, and **`U4-SI-01`** vectors GREEN; zero `Expression::read` calls during `MapMembers::expand` verified by counter/probe!
3. **Slice 2 — Algebraic Templates + Candidate Semilattice + Typed Keys (`01a`, `01b`, `U4-SI-03`, `⑩ R3-ASTRA-06`)**:
   - Refactor `core/templates/{library,validation,selection,bindings,instance,local,production,entries,identity}`: `TemplateReference` & `RepeatSpec` variants, typed `InterfacePort`, 2-level non-throwing Candidate Semilattice, `FrameLocalKey` / `ResolvedBodyKey` (deleting all `.local_document()`/`.members().erase(...)`), path-safe sub-family memoization, structured `WitnessOutcome`, zero `*parent.work` deep copies in `instance.cpp`, zero dummy `RebindingCertificate` in `bindings.cpp`.
   - **Gate**: All **`01a`** (original + controls + mirror), **`01b`** (all 4 sibling orderings + sole copy overflow + legal B + ambiguity + `INT64_MAX+1`), **`U4-SI-03`**, and **`⑩ R3-ASTRA-06`** vectors GREEN!
4. **Slice 3 — SGLang Adapter & Narrow CLI/Legacy Seam Wiring**:
   - Refactor `adapters/sglang/{contract,templates,workers,actions}` & `adapters/registry.cpp` onto `Result<T>` + immutable sorted `SglangContract` tables (zero retained raw `StructuredValue document`).
   - Wire `tools/{commands,local_graphs,serving,execution_trace}.cpp` and the minimal Stage 3/5 call sites through `core/legacy/result_compat.hpp`.
   - **Gate**: Cleanroom `rg` check (`codex-guardrails-and-gates.md:27`) returns **0 hits** in `core/{contracts,graph,templates}` & `adapters/`; dual `-static` AArch64 ELFs build with `-Werror` zero warnings, `(1, 1, 1, 0)` raw asset counts, recorded byte delta vs. `6,230,008 B` / `4,943,120 B`, `0 PT_INTERP / 0 DT_NEEDED / 0 OpenSSL`.
5. **Slice 4 — Python 3.11+ Full Refactoring & Cross-Language Parity Closeout**:
   - Migrate `common/{sglang_contract,observation}.py`, `host/libraries/{release,store,templates}.py`, `host/runtime/native.py`, and `sglang/{abi/{native_callbacks,native_patch,hooks},shared/calls}.py`.
   - **Gate**:
     - Python `rg` check (`codex-guardrails-and-gates.md:31`) returns **0 hits**; Ruff `py311` clean; zero `.pyc`/`__pycache__` residue.
     - Portable entry-point zero-Torch check (`common.io`, `host.cli.cli`, `workers.plugin`) green in fresh processes on both `3.11.15` and `3.12.3`.
     - Shared C++/Python golden + adversarial fixture suite passes with 100% matching `ErrorCode`, RFC 6901 `pointer`, canonical bytes, and SHA-256 content IDs (including `True` vs `1`, `2**63` overflow, missing required-nullable key, duplicate row/set ordinal, `a/~` pointer escaping, and `LibraryStore.publish` pre/post-commit + dual-failure `BaseExceptionGroup` recovery).
     - `ctest --parallel 5` `< 2.0 s`, `prologue-cli self-check` `< 5.0 s`, bare-host openEuler static ELF smoke green, `src/shared/cost_families.json` SHA-256 unchanged, `third_party/sglang` clean at `4e155ecc`, **`0` NPU card-seconds**.

---

## 6. Explicit Acceptance Oracle Matrix for Carry-Over Defects

| Carry-Over ID | Root Mechanism in Stage 2.5(b) | Mandatory Test Assertions |
| :--- | :--- | :--- |
| **`01a`** (`R5-SPLIT-01`) | Intra-candidate conjunction $\text{Disqualified} \otimes \text{EvalFault} = \text{Disqualified}$ in `FrameSelection::evaluate_candidate` + `try_expand_members` | Original `(4,1)` & `(INT64_MAX,2)` single/merged libs read cleanly, select A at small point / B at large point, instantiate small point; both controls preserved; mirror (`new_tokens+1` mapped + `width<=16` fixed, both `INT64_MAX`) disqualifies A and selects B. |
| **`01b`** (`R5-SPLIT-01`) | Same intra-candidate semilattice + cross-candidate precedence `Ambiguous > Matched > EvalFault > Disqualified` | Swapped `fp16[4,width]` copy & `width<=16` guard at `width=2^60` (both fixed children AND same mapped-member descendants — all 4 orders) return `unmatched_conditions`; true guard + sole copy overflow preserves `overflow /copy/operand_bytes`; adding legal B selects B in both candidate orders; two distinct legal impls + overflowing candidate reports `ambiguous_template /selection`; unique mandatory `INT64_MAX+1` preserves `/expression/add`. |
| **`02a`** (`R5-SPLIT-02`) | Zone 1 `MapMembers::parse` + `classify_member_guard` folding `0`, `eq(0,1)`, `lt(x,x)` to `BranchPositionClass::Unsatisfiable` | Appending dead emit branches (`0`, `eq(0,1)`, `lt(row.new_tokens, row.new_tokens)`) to `AB*` reads cleanly; `K=1/2/3` selection, emission order, instantiation, and root interface causality match baseline (zero false `cycle` or `unproven_template`). |
| **`02b`** (`R5-SPLIT-02`) | Same `Unsatisfiable` skip exclusion + preserving `Either` (`exact_positions=true`) for non-index guards and `IndexComplex` (`exact_positions=false`) for unproved index guards | Appending dead `child_slot=null` to B-first-cycle graph reads cleanly & index 0 emits A; real `row.branch=[0,1]` mixed cycle & reversed position chain preserve `cycle /causality`; unproved index case preserves `unproven_template /map_members/body`; real skip at index 0, ordinary `K=0` root graph, and `empty_members_no_effects=true` controls all pass. |
| **`U4-SI-01`** | $O(V+E)$ `EventAdjacency` + `dependency_order` Hamiltonian chain verification in `interface.cpp::serial_lanes` | Serial-lane fork-join diamond (`e0->e1, e0->e2, e1->e3, e2->e3`) or disconnected internal chain is NOT accepted as an ordered head/tail lane; valid total-order chains (including transitive edges) pass identically. |
| **`U4-SI-03`** | `try_resolve_tensor -> Result<ResolvedTensor>` + typed `WitnessOutcome` in `overlap_qualifications` | Packing extent/capacity failures return structured `ErrorCode::invalid_value` at `/tensor/packing` (no swallowed `std::invalid_argument`) while preserving exact `disjoint`/`equivalent`/`unproven_template`/`ambiguous_template` statuses. |
| **`⑩ R3-ASTRA-06`** | Typed `FrameLocalKey`/`ResolvedBodyKey` + path-rebased `FrameSelection` memo table | Zero `.local_document()` / `.members().erase(...)` in `selection.cpp`; repeated equivalent sub-families hit cache with exact caller-path rebasing on rejection cuts; deterministic CTest wall time stays well `< 2.0 s`. |
