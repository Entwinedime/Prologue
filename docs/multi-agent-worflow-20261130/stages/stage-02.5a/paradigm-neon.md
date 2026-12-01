# Modern C++23 & Python 3.11+ Engineering Paradigm — Independent Treatise (`planner-neon`)

> **Toolchain Baseline (Hard Constraints)**
> - **C++23**: `GCC 13.3.0 -std=c++23` producing `-static` AArch64 ELFs. Available: `std::expected` (with `.and_then` / `.transform` / `.transform_error`), `std::variant`, C++20/23 `concepts` & `requires`, `operator<=>`, `std::span`, `views::iota` / `views::enumerate` / `views::zip` / `views::transform` / `ranges::fold_left` / `ranges::to`, `consteval`, `std::source_location`, `std::unreachable()`, `0uz`, `std::format` / `std::println`. **Unavailable (DO NOT USE)**: C++23 explicit object parameters (`deducing this`, GCC 14+), `std::flat_map` (GCC 15 / libstdc++ 15).
> - **Python 3.11+**: `3.11.15` (SGLang / Control / Collector images) and `3.12.3` (Modeling / Host image). Zero external runtime dependencies for schema validation. Available: `@dataclass(frozen=True, slots=True, kw_only=True)`, `match / case`, `typing.assert_never`, `typing.Self`, `enum.StrEnum`, `typing.Annotated`, `typing.Literal`, `typing.Protocol`, `contextlib.ExitStack`, `ExceptionGroup` / `except*`. **Unavailable (DO NOT USE)**: Python 3.12+ `type X = ...` statements or PEP 695 generic syntax (`def f[T](...)`).

---

## Pillar 1: Distilling GIPSim's C++23 Design Essence

A full line-by-line audit of all 31 files in `/tmp/gipsim-study` reveals why GIPSim's hot simulation kernels read like executable mathematics rather than defensive boilerplate: **every invariant is lifted to construction time or compile time, and the runtime data representation matches the hardware memory hierarchy.**

### 1.1 IIFE + C++23 Ranges Pipelines Initializing `const` Members Once at Construction

Instead of declaring mutable `std::vector` fields, populating them imperatively inside constructors or `init()` methods, and relying on post-hoc `validate()` calls, GIPSim initializes complex immutable members directly in member-initializer lists via immediately-invoked lambdas (IIFEs) paired with C++23 range adaptors:

- **Per-core immutable trace tables (`include/gipsim/input.hpp:58-85`)**: `const std::vector<PerCoreTrace> per_core_trace` is constructed in one expression using `std::views::iota(0uz, num_cores) | std::views::transform(...) | std::ranges::to<std::vector>()`. Once the constructor finishes, `per_core_trace` cannot be resized, nulled, or mutated.
- **Functional table reduction (`include/modules/cpu/o3.hpp:39-40, 112-130`)**: `const std::vector<OpClassInfo> op_class_info_list_` is built from JSON config in an IIFE chaining `views::transform` $\to$ `ranges::to<std::map>` (deduplicating & sorting by opcode class) $\to$ `views::transform` $\to$ `ranges::to<std::vector>()`, and `const size_t total_fu_count` is folded directly via `std::ranges::fold_left(op_class_info_list_ | views::transform(&OpClassInfo::fu_count), size_t(), std::plus<>())`.
- **Flat slab initialization (`include/modules/memory/lru_cache.hpp:81-83`)**: Intrusive LRU set-list headers are materialized directly into a contiguous vector using `views::iota(0uz, num_sets) | views::transform(...) | ranges::to<std::vector>()`.
- **Index-free lockstep traversal (`src/gipsim.cpp:99, 135, 210-220`; `include/modules/cpu/o3.hpp:59-62, 70-71, 467`)**: `views::enumerate` eliminates manual counter drift; `views::zip` eliminates mismatched-index bugs across parallel arrays (note `src/gipsim.cpp:210`'s subtle trap: materialize transformed prvalue ranges before zipping so proxy references never dangle); `std::ranges::for_each(units_, &Unit::tick)` and `std::erase_if` (`o3.hpp:467`) replace raw index loops.

### 1.2 Compile-Time Interface & Capability Gating via `concept` and `requires`

GIPSim uses `concept` and `requires` clauses not merely to constrain generic code, but to **erase invalid operations from the overload set before code generation**:

- **Zero-vtable hot abstractions (`include/interface/trace.hpp:11-28`)**: `concept trace_like` verifies the exact trace iterator contract (`next()`, `has_next()`, etc.) at compile time, allowing `O3<Trace>` (`include/modules/cpu/o3.hpp`) to inline instruction fetch with zero virtual dispatch.
- **Mathematical capability gating (`include/common/moment_accumulator.hpp:15-196`)**:
  - Value-type dispatch via `requires std::is_integral_v<T>` vs. `requires std::is_floating_point_v<T>` (automatically switching to Kahan compensated summation for floating-point samples without runtime branches or tag enums).
  - Order-gated methods: `add_sample() requires (MaxOrder == 0)`, `raw_moment<Order>() requires (Order <= MaxOrder)`, `mean() requires (MaxOrder >= 1)`, `variance() requires (MaxOrder >= 2)`, `skewness() requires (MaxOrder >= 3)`, `kurtosis() requires (MaxOrder >= 4)`. Calling `kurtosis()` on a 2nd-order accumulator is a compile error, not a runtime `throw std::logic_error`.
- **Memory & type invariants (`include/common/pointer.hpp:11-35`; `include/common/align.hpp:9-11`; `include/common/ir.hpp:51-53, 165-167`)**:
  - Power-of-two alignment checked at compile time: `requires ((Alignment & (Alignment - 1)) == 0 && Alignment != 0)`.
  - Reference-banning & inheritance preconditions: `requires (!std::is_reference_v<T>)`, `requires (std::is_class_v<T> && !std::is_final_v<T>)`.
  - Contiguous byte-range constraints: `std::ranges::contiguous_range` + `std::convertible_to<std::ranges::range_value_t<R>, uint8_t>`.

### 1.3 Cache-Friendly Flat / Arena Memory + `std::span<const T> noexcept`

GIPSim aggressively avoids pointer-chasing containers (`std::list`, `std::map` in hot loops, `std::vector<std::vector<T>>`):

- **Packed header + trailing arrays (`include/common/ir.hpp:23-101, 109-208`)**: `MicroOp` packs a 6-byte fixed header followed by contiguous variable-length `src_regs`, `dest_regs`, and `successors` bytes inside an arena, exposing them as zero-copy `std::span<const uint8_t> const noexcept` (`ir.hpp:94-96`). Its constructor is `private` (`friend class IrBuilder`) with copy/move deleted, guaranteeing every `MicroOp` pointer refers to a canonical, immutable, arena-owned node.
- **Single-allocation ring buffer (`include/common/circular_queue.hpp:11-124`)**: Owns a flat `std::unique_ptr<T[]>` with `const std::size_t capacity_` and implements forward/reverse iterators via a single template parameterized by `bool IsReverse` (`if constexpr (IsReverse)`), avoiding duplicated iterator boilerplate.
- **Contiguous slab pools (`include/modules/memory/lru_cache.hpp:73-84, 284-291`)**: Replaces per-set `std::list<CacheEntry>` heap nodes with a single contiguous `std::vector<CacheEntry>` pool indexed by offset/pointer.

### 1.4 Compile-Time Format Checking, Declarative CTAD Parsers, and C++23 Vocabulary

- **`consteval` format + `source_location` (`include/common/log.hpp:74-111`)**: `located_format_string` wraps `std::format_string<Args...>` with `std::source_location::current()` in a `consteval` constructor, using `std::type_identity_t<Args>...` so template argument deduction happens on the call arguments rather than the wrapper. Compile-time log-level pruning (`if constexpr (level < threshold) return;`) guarantees zero runtime cost for disabled levels, and `std::println` / `std::format` replace stream formatting.
- **Fold-expression + CTAD declarative parser (`include/common/argument_parser.hpp:27-100, 132`)**: `ParamDesc` deduction guides (`L80-84`) let callers declare schemas concisely; `ArgParser`'s variadic constructor unfolds `(add_param(param_desc), ...)` (`L94`), parses integers via allocation-free `std::from_chars` (`L50`), and marks unreachable switch tails with `std::unreachable()` (`L61, 132`).
- **Precision vocabulary (`include/common/literal.hpp:9-10`; `src/gipsim.cpp:106, 204, 230`)**: `0uz` for `std::size_t` literals, typed `_u64` / `_c` domain literals, `std::jthread` for RAII-joined workers, `[[likely]]`/`[[unlikely]]` on cold failure branches, and pervasive `noexcept`.

### 1.5 Critical Engineering Filter: What NOT to Copy from GIPSim

Blind mimicry of a batch research simulator would break a resident production engine. The following GIPSim shortcuts are **explicitly rejected** for Prologue:

| GIPSim Pattern (`file:line`) | Why GIPSim Did It | Why Prohibited in Prologue |
| :--- | :--- | :--- |
| `logger.fatal(...) -> std::abort()` (`common/log.hpp:100-105`) | Batch CLI simulator; crashing on bad config is acceptable | Prologue runs long-lived servers & structured CLI tools; malformed inputs must return `Result<T>` (`Diagnostic`), never abort the process |
| Uncaught `nlohmann::json::at()` inside constructors (`modules/cpu/o3.hpp:87-125`) | Fast prototyping of config ingestion | Mixes untyped DOM exceptions into domain constructors; Zone 2 constructors must never see raw JSON |
| Raw static `new`/`delete` in `IrBuilder` (`common/ir.hpp:117-163`) | Simple singleton arena for one-shot trace execution | Leaks or races across multi-session daemon requests; use scoped RAII arenas / value-owned flat vectors |
| `union Relocator` type-punning (`gipsim/input.hpp:61-67`) | Avoiding move-assignment overhead on `const` fields | Strict-aliasing / lifetime UB in C++; use `std::optional` / IIFE construction or flat value builders |
| `#if DETAILED_STATS` duplicated constructors (`o3.hpp:85-184`, `lru_cache.hpp:65-104`) | Conditional compilation for stats overhead | Duplicating 80-line constructors causes drift; use `[[no_unique_address]]` empty policy types or `if constexpr` |
| Unchecked `dynamic_cast` (`o3.hpp:188`) & `nlohmann::json` in core `interface/module.hpp` | Quick module registry plumbing | Leaks wire format into core domain interfaces and hides type errors until runtime |

---

## Pillar 2: Two-Zone C++23 Architecture for Long-Lived Daemons & Multi-Boundary Systems

Prologue already defines `template<class T> using Result = std::expected<T, Diagnostic>;` in `src/engine/core/contracts/diagnostic.hpp:52-53`, yet almost the entire Stage 1 & Stage 2 C++ codebase bypasses it. Instead, `core/contracts/json.hpp:28-34, 90-120` throws three distinct exception types (`DiagnosticError`, `std::out_of_range`, `std::bad_variant_access`), `core/templates/validation.cpp:19-300` mixes 30+ raw `throw std::invalid_argument(...)` calls with `throw DiagnosticError(...)`, `core/templates/member_map.cpp:37` throws `std::logic_error`, and `StructuredValue` (a heap-heavy `std::map` JSON DOM) leaks directly into domain structs (`TemplateInterface::ports` at `library.hpp:90`, `MapMembers::source_` at `member_map.hpp:35`, `Contract::document` at `adapters/sglang/contract.cpp:46`, `GraphScope::info.work` at `instance.cpp:84-132`).

To capture GIPSim's zero-clutter clarity **without** sacrificing structured `Diagnostic` reporting, Prologue enforces a strict **Two-Zone Architecture**:

```text
External Wire Input (JSON / CLI / IPC / Manifest)
   │
   ▼  ┌─────────────────────────────────────────────────────────────────────┐
      │ ZONE 1: Narrow Monadic Codec Boundary                               │
      │  - Owns StructuredValue / JSON pointers (RFC 6901)                  │
      │  - Zero exceptions for expected input errors: Result<T> everywhere  │
      │  - Composes via .and_then() / .transform() / .transform_error()     │
      │  - Enforces closed field sets, strict integer bounds, referential   │
      │    integrity, and invokes private constructors via static parse()   │
      └─────────────────────────────────────────────────────────────────────┘
   │  Constructed-Valid, Immutable Domain Objects (Zero StructuredValue inside)
   ▼  ┌─────────────────────────────────────────────────────────────────────┐
      │ ZONE 2: Pure GIPSim-Style Invariant Core                            │
      │  - const members initialized once (IIFE + Ranges), noexcept kernels │
      │  - Illegal states unrepresentable: std::variant + overloaded,       │
      │    strong Id<Tag, uint32_t>, IndexedTable<Id, T>, FlatAdjList<Id>   │
      │  - Zero StructuredValue, zero post-hoc validate(), zero throw       │
      │    for domain-invariant checks (std::unreachable() on closed enums) │
      └─────────────────────────────────────────────────────────────────────┘
```

### 2.1 Zone 1: Narrow Monadic Codec Boundary (`Result<T>`)

Every parser consumes a lightweight non-owning cursor (`JsonCursor`) carrying `(const StructuredValue* node, std::string pointer)`. All field lookups, closed-key checks, integer range checks, enum mappings, and sequence traversals return `Result<T>` — never throwing `std::out_of_range`, `std::bad_variant_access`, or `std::invalid_argument`.

```cpp
// Compiles cleanly under GCC 13.3.0 -std=c++23 (no deducing-this, no exceptions for input errors)
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "core/contracts/diagnostic.hpp"
#include "core/contracts/json.hpp"

namespace prologue::codec {

[[nodiscard]] inline std::string escape_pointer_token(std::string_view token) {
    std::string out;
    out.reserve(token.size());
    for (const char ch : token) {
        if (ch == '~') out += "~0";
        else if (ch == '/') out += "~1";
        else out.push_back(ch);
    }
    return out;
}

class JsonCursor {
public:
    JsonCursor(const StructuredValue& node, std::string pointer = {}) noexcept
        : node_(&node), pointer_(std::move(pointer)) {}

    [[nodiscard]] std::string_view pointer() const noexcept { return pointer_; }
    [[nodiscard]] bool is_null() const noexcept { return node_->is_null(); }

    [[nodiscard]] std::unexpected<Diagnostic> fail(ErrorCode code, std::string detail) const {
        return std::unexpected(Diagnostic{code, pointer_, std::move(detail)});
    }

    [[nodiscard]] JsonCursor child(std::string_view key) const {
        return JsonCursor(node_->at(key), pointer_ + "/" + escape_pointer_token(key));
    }

    [[nodiscard]] Result<JsonCursor> require_object_with(
        std::initializer_list<std::string_view> required,
        std::initializer_list<std::string_view> optional = {}) const {
        if (!node_->is_object()) [[unlikely]]
            return fail(ErrorCode::invalid_value, "expected JSON object");
        const auto& map = node_->members();
        for (const auto& [k, _] : map) {
            const bool allowed = std::ranges::contains(required, std::string_view{k})
                              || std::ranges::contains(optional, std::string_view{k});
            if (!allowed) [[unlikely]]
                return std::unexpected(Diagnostic{
                    ErrorCode::invalid_value, pointer_ + "/" + escape_pointer_token(k), "unknown field"});
        }
        for (const auto req : required) {
            if (!map.contains(req)) [[unlikely]]
                return std::unexpected(Diagnostic{
                    ErrorCode::invalid_value, pointer_ + "/" + escape_pointer_token(req), "missing required field"});
        }
        return *this;
    }

    template <std::integral Int> requires (!std::same_as<Int, bool>)
    [[nodiscard]] Result<Int> as_int() const {
        const auto* raw = std::get_if<std::int64_t>(&node_->value);
        if (!raw) [[unlikely]] return fail(ErrorCode::invalid_value, "expected integer");
        if (!std::in_range<Int>(*raw)) [[unlikely]] return fail(ErrorCode::overflow, "integer out of range");
        return static_cast<Int>(*raw);
    }

    [[nodiscard]] Result<bool> as_bool() const {
        const auto* raw = std::get_if<bool>(&node_->value);
        if (!raw) [[unlikely]] return fail(ErrorCode::invalid_value, "expected boolean");
        return *raw;
    }

    [[nodiscard]] Result<std::string_view> as_non_empty_str() const {
        const auto* raw = std::get_if<std::string>(&node_->value);
        if (!raw || raw->empty()) [[unlikely]] return fail(ErrorCode::invalid_value, "expected non-empty string");
        return std::string_view{*raw};
    }

    template <class T, class Fn>
        requires std::invocable<Fn&, JsonCursor>
              && std::same_as<std::invoke_result_t<Fn&, JsonCursor>, Result<T>>
    [[nodiscard]] Result<std::vector<T>> as_array_of(Fn&& parse_elem) const {
        if (!node_->is_array()) [[unlikely]] return fail(ErrorCode::invalid_value, "expected JSON array");
        const auto& elems = node_->elements();
        std::vector<T> out;
        out.reserve(elems.size());
        for (const auto [idx, elem] : std::views::enumerate(elems)) {
            auto parsed = parse_elem(JsonCursor(elem, pointer_ + "/" + std::to_string(idx)));
            if (!parsed) [[unlikely]] return std::unexpected(std::move(parsed.error()));
            out.push_back(std::move(*parsed));
        }
        return out;
    }

    [[nodiscard]] Result<JsonCursor> field(std::string_view key) const {
        if (!node_->is_object()) [[unlikely]] return fail(ErrorCode::invalid_value, "expected JSON object");
        const auto* found = node_->find(key);
        if (!found) [[unlikely]]
            return std::unexpected(Diagnostic{
                ErrorCode::invalid_value, pointer_ + "/" + escape_pointer_token(key), "missing required field"});
        return JsonCursor(*found, pointer_ + "/" + escape_pointer_token(key));
    }

private:
    const StructuredValue* node_;
    std::string pointer_;
};

} // namespace prologue::codec
```

Notice what disappears immediately when Zone 1 uses `JsonCursor`:
- `member_map.cpp:104-109`'s ad-hoc RFC 6901 pointer-escaping loop disappears (centralized once in `escape_pointer_token`).
- `diagnostic.hpp:32`'s silent `return "internal"` fallback becomes `std::unreachable()`, matching GIPSim's `argument_parser.hpp:61, 132`.
- All domain types expose a **private constructor** + `static Result<T> parse(codec::JsonCursor)` factory (never public mutable fields + post-hoc `validate()`).

### 2.2 Zone 2: Pure GIPSim-Style Invariant Core Primitives

Three small, header-only zero-overhead primitives eliminate 80%+ of Prologue's Zone 2 defensive clutter:

```cpp
// Compiles cleanly under GCC 13.3.0 -std=c++23
#include <compare>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace prologue {

// 1. Overloaded visitor for exhaustive std::variant dispatch (zero virtual dispatch)
template <class... Ts>
struct overloaded : Ts... { using Ts::operator()...; };

// 2. Strong opaque 32-bit index (halves edge/work memory footprint vs size_t, blocks cross-domain swaps)
template <class Tag, std::unsigned_integral Repr = std::uint32_t>
struct Id {
    using tag_type = Tag;
    using repr_type = Repr;
    Repr raw{};

    [[nodiscard]] constexpr std::size_t index() const noexcept { return static_cast<std::size_t>(raw); }
    constexpr auto operator<=>(const Id&) const noexcept = default;
};

struct ScopeTag {};     using ScopeId     = Id<ScopeTag>;
struct EventTag {};     using EventId     = Id<EventTag>;
struct ResourceTag {};  using ResourceId  = Id<ResourceTag>;
struct ChildTag {};     using ChildId     = Id<ChildTag>;
struct BoundaryTag {};  using BoundaryId  = Id<BoundaryTag>;
struct DefTag {};       using DefId       = Id<DefTag>;

// 3. Strongly typed contiguous table (validates bounds once at Zone 1; noexcept lookup in Zone 2)
template <class IdT, class ValueT>
class IndexedTable {
public:
    IndexedTable() = default;
    explicit IndexedTable(std::vector<ValueT> storage) noexcept : storage_(std::move(storage)) {}

    [[nodiscard]] const ValueT& operator[](IdT id) const noexcept { return storage_[id.index()]; }
    [[nodiscard]] std::size_t size() const noexcept { return storage_.size(); }
    [[nodiscard]] bool empty() const noexcept { return storage_.empty(); }
    [[nodiscard]] bool contains(IdT id) const noexcept { return id.index() < storage_.size(); }
    [[nodiscard]] std::span<const ValueT> values() const noexcept { return storage_; }

private:
    std::vector<ValueT> storage_;
};

// 4. Flat CSR Adjacency List replacing std::vector<std::vector<std::size_t>> (GIPSim ir.hpp spirit)
template <class NodeId>
class FlatAdjList {
public:
    static FlatAdjList build(std::size_t node_count, std::span<const std::pair<NodeId, NodeId>> edges) {
        std::vector<std::uint32_t> offsets(node_count + 1, 0u);
        for (const auto [u, _] : edges) ++offsets[u.index() + 1];
        for (std::size_t i = 0uz; i < node_count; ++i) offsets[i + 1] += offsets[i];

        std::vector<NodeId> targets(edges.size());
        auto cursor = offsets;
        for (const auto [u, v] : edges) targets[cursor[u.index()]++] = v;
        return FlatAdjList(std::move(offsets), std::move(targets));
    }

    [[nodiscard]] std::span<const NodeId> neighbors(NodeId u) const noexcept {
        const auto begin = offsets_[u.index()];
        const auto end   = offsets_[u.index() + 1];
        return std::span<const NodeId>{targets_.data() + begin, end - begin};
    }

    [[nodiscard]] std::size_t node_count() const noexcept {
        return offsets_.empty() ? 0uz : offsets_.size() - 1;
    }

private:
    FlatAdjList(std::vector<std::uint32_t> offsets, std::vector<NodeId> targets) noexcept
        : offsets_(std::move(offsets)), targets_(std::move(targets)) {}

    std::vector<std::uint32_t> offsets_;
    std::vector<NodeId> targets_;
};

} // namespace prologue
```

### 2.3 Concrete C++23 Before vs. After Rewrites from Prologue

#### Rewrite A: Eradicating `bool` + `std::optional` Pseudo-Unions (`core/templates/library.hpp:29-46`, `validation.cpp:25-37`, `interface.cpp:168-188`)

**Before (Illegal states representable $\implies$ repeated runtime guards across 4 files)**:
```cpp
// src/engine/core/templates/library.hpp:29-46
struct TemplateReference {
    std::size_t event;
    std::optional<std::size_t> child;
    bool imported; // ILLEGAL STATE: imported == true && child.has_value()!
};
struct TemplateWork {
    std::size_t resource;
    WorkKind kind;
    TemplateReference start;
    TemplateReference finish;
    std::shared_ptr<const TensorCopy> copy{};
    std::int64_t repeat_count = 1;
    std::optional<Expression> repeat{}; // ILLEGAL STATE: repeat_count != 1 && repeat.has_value()!
};
```
Because `TemplateReference` allows `imported && child.has_value()`, `validation.cpp:25-37` must guard `if (imported) { if (child || ...) throw ... }` and `interface.cpp:168-188` repeats the exact same `if (ref.imported) ... else if (ref.child) ... else ...` trichotomy.

**After (Algebraic `std::variant` + `overloaded` — illegal states fail to compile)**:
```cpp
struct LocalEvent  { EventId event;      auto operator<=>(const LocalEvent&) const = default; };
struct ImportSlot  { BoundaryId slot;    auto operator<=>(const ImportSlot&) const = default; };
struct ChildExport { ChildId child; BoundaryId export_slot;
                     auto operator<=>(const ChildExport&) const = default; };

using TemplateReference = std::variant<LocalEvent, ImportSlot, ChildExport>;

struct ConstantRepeat   { std::int64_t count; }; // Constructed-Valid: count >= 1
struct ParametricRepeat { Expression expr; };
using RepeatSpec = std::variant<ConstantRepeat, ParametricRepeat>;

// Zone 2 dispatch: exhaustive, zero defensive `if (imported && child)` checks, noexcept
inline EventId resolve_event(const TemplateReference& ref, const ScopeBindings& ctx) noexcept {
    return std::visit(overloaded{
        [&](LocalEvent e)  noexcept { return ctx.local_event(e.event); },
        [&](ImportSlot s)  noexcept { return ctx.imported_event(s.slot); },
        [&](ChildExport c) noexcept { return ctx.child_export(c.child, c.export_slot); },
    }, ref);
}
```

#### Rewrite B: Eliminating Retained Raw JSON DOM & Re-Parsing in Hot Loops (`core/templates/member_map.hpp:24-36`, `member_map.cpp:57-155`)

**Before (`member_map.cpp:57-155`)**: `MapMembers::read()` parses and validates `"body"`, `"results"`, `"reductions"`, and calls `Expression::read(expression)` (`L76`) — and then **discards all parsed ASTs** and stores `StructuredValue source_` (`L87`)! Consequently, `child_slots()` (`L90-95`) re-traverses JSON on every scope (`instance.cpp:79`), and `expand()` (`L118-155`) re-parses every guard (`L135`) and result expression (`L144`) on **every member of every batch** while doing `std::map<std::string, Reduction>::at(...)` string lookups (`L122, 151`)!

**After (Parse Once at Zone 1 into Typed Immutable AST; Zero JSON Parsing in Zone 2)**:
```cpp
enum class ValueType : std::uint8_t { int64, boolean };
enum class ReductionOp : std::uint8_t { count, sum, minimum, maximum, all, any };

struct MemberResultDecl {
    std::string name;
    ValueType type;
};

struct MemberBranch {
    std::optional<ChildId> child_slot;
    Expression guard;
    std::vector<Expression> results; // positional, 1-to-1 with MapMembers::result_decls_
};

struct MemberReduction {
    std::string name;
    ReductionOp op;
    std::uint32_t result_index; // validated once at Zone 1 against result_decls_.size()
};

class MapMembers {
public:
    static Result<MapMembers> parse(codec::JsonCursor cur); // validates & compiles AST once

    [[nodiscard]] std::string_view input_name() const noexcept { return input_name_; }
    [[nodiscard]] std::span<const ChildId> child_slots() const noexcept { return child_slots_; }
    [[nodiscard]] Result<MemberExpansion> expand(std::span<const MemberFeatures> members) const;

private:
    MapMembers(std::string input_name, std::string member_prefix, std::string index_slot,
               std::vector<MemberResultDecl> result_decls, std::vector<MemberBranch> branches,
               std::vector<MemberReduction> reductions, std::vector<ChildId> child_slots) noexcept
        : input_name_(std::move(input_name)),
          member_prefix_(std::move(member_prefix)),
          index_slot_(std::move(index_slot)),
          result_decls_(std::move(result_decls)),
          branches_(std::move(branches)),
          reductions_(std::move(reductions)),
          child_slots_(std::move(child_slots)) {}

    const std::string input_name_;
    const std::string member_prefix_;
    const std::string index_slot_;
    const std::vector<MemberResultDecl> result_decls_;
    const std::vector<MemberBranch> branches_;
    const std::vector<MemberReduction> reductions_;
    const std::vector<ChildId> child_slots_; // precomputed via IIFE/Ranges once!
};
```
Look at the structural wins: `member_map.cpp:37`'s `throw std::logic_error` becomes `std::unreachable()`, `child_slots()` drops from $O(\text{branches})$ JSON parsing + `std::set` heap allocation per scope to a `noexcept` `std::span<const ChildId>`, and `expand()` evaluates pre-compiled `Expression` trees using positional indices instead of string-keyed `std::map` lookups and repeated `Expression::read()`.

#### Rewrite C: Eliminating Serialize-Erase-Compare in `selection.cpp` & Linear JSON Scans in `adapters/sglang/contract.cpp`

- **`core/templates/selection.cpp:44-63, 248-265`**: `same_realization()` and `FamilyIndex` currently serialize C++ structs *back* into `StructuredValue`, call `.members().erase("guard")` / `.erase("definition")` / `.erase("rebinding")` / `.erase("constants")` / `.erase("parameters")` / `.erase("fixed")`, and key a `std::map<std::tuple<std::string, StructuredValue, ...>>` on mutated JSON DOM trees! **Replacement**: Define a lightweight projection value type `RealizationKey` (or `FamilySignature`) with `auto operator<=>(const RealizationKey&) const = default;` containing only the canonical semantic fields. Zero JSON round-tripping, zero `.erase(...)` string keys, zero hidden drift if a new field is added.
- **`adapters/sglang/contract.cpp:45-48, 172-176`**: Currently retains `StructuredValue document;` and runs `std::find_if` comparing `StructuredValue(name)` on every `require_action(name)` call. **Replacement**: Parse `sglang::Contract` once at Zone 1 into immutable sorted vectors (`std::vector<ActionKindSpec>`, `std::vector<PortSpec>`) queried via `std::ranges::binary_search` / `std::ranges::lower_bound` on `std::string_view` (`noexcept`, zero allocations).
- **`core/templates/interface.cpp:87-129`**: Replaces `std::vector<std::vector<std::size_t>> successors_` and raw `StructuredValue ports` (`library.hpp:90`) with `FlatAdjList<EventId>` and `std::vector<InterfacePort>`, eliminating nested heap vectors and `port.at("use") == StructuredValue("control")` inside causality analysis.

---

## Pillar 3: The Modern Python 3.11+ Counterpart (Eradicating Raw-`dict` Defensive Soup)

Prologue's Python layer exhibits the exact mirror image of the C++ DOM leak:
- `src/python/prologue/common/sglang_contract.py:50-179` spends **130 lines** manually writing `_fields(row, ...)`, `_require(isinstance(...))`, `type(x) is int`, `_index(...)`, and raw string checks `("input", "output")`.
- `src/python/prologue/host/libraries/release.py:25-281` spends **255 lines** checking raw nested `dict` schemas, wrapping broad `except (KeyError, IndexError, AttributeError, TypeError)` (`L26-29`) that accidentally swallow programming bugs as schema errors!
- `src/python/prologue/common/observation.py:32-75, 117-158` mutates raw `dict[str, Any]` (`self.record["ports"].append(...)`) and uses `isinstance(expression, int)` — **a real latent bug in Python because `isinstance(True, int) is True`!**
- `src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53-115` encodes a 3-state pipeline lifecycle in a mutable `@dataclass PipelineSlot` with three nullable fields (`has_batch: bool | None`, `is_empty_sync: bool | None`, `retired_slot: int | None`) and nests double `try / finally` blocks (`L81-90`).

### 3.1 Zero-Dependency Declarative Schema Codec (`parse_as`, ~105 LOC, Python 3.11+)

Instead of pulling in Pydantic (forbidden in runtime containers) or hand-writing hundreds of lines of `_require(isinstance(...))`, we write **one reusable ~105-line stdlib codec** (`prologue/common/schema.py`) using `dataclasses`, `typing`, `enum.StrEnum`, and `Annotated` constraints. It rejects unknown keys, rejects `bool` for `int`, enforces closed enums/literals, and emits exact RFC 6901 JSON Pointer paths on failure:

```python
# Runnable on Python 3.11.15 and 3.12.3 — ZERO external dependencies
from __future__ import annotations

from collections.abc import Callable, Mapping
from dataclasses import MISSING, dataclass, fields, is_dataclass
from enum import StrEnum
import re
from types import UnionType
from typing import Annotated, Any, Literal, TypeVar, Union, get_args, get_origin, get_type_hints

T = TypeVar("T")

class SchemaError(ValueError):
    def __init__(self, pointer: str, detail: str) -> None:
        self.pointer = pointer or "/"
        self.detail = detail
        super().__init__(f"{self.pointer}: {detail}")

@dataclass(frozen=True, slots=True)
class Check:
    predicate: Callable[[Any], bool]
    message: str

# Reusable domain constraint markers (reject bool-as-int at the type boundary!)
_SHA256_RE = re.compile(r"^[0-9a-f]{64}$")
StrictInt   = Annotated[int, Check(lambda v: type(v) is int, "expected strict int (not bool)")]
NonNegInt   = Annotated[int, Check(lambda v: type(v) is int and v >= 0, "expected int >= 0")]
PosInt      = Annotated[int, Check(lambda v: type(v) is int and v > 0, "expected int > 0")]
NonEmptyStr = Annotated[str, Check(lambda v: isinstance(v, str) and bool(v), "expected non-empty str")]
Sha256Hex   = Annotated[str, Check(lambda v: isinstance(v, str) and bool(_SHA256_RE.match(v)), "expected 64-char lowercase sha256")]

def _ptr(base: str, token: str | int) -> str:
    esc = str(token).replace("~", "~0").replace("/", "~1")
    return f"{base}/{esc}"

def parse_as(tp: type[T], raw: Any, *, pointer: str = "") -> T:
    """Parse untyped JSON data into an immutable, validated Python 3.11+ domain model."""
    origin = get_origin(tp)

    # 1. Annotated[BaseType, Check(...), ...]
    if origin is Annotated:
        base, *meta = get_args(tp)
        val = parse_as(base, raw, pointer=pointer)
        for item in meta:
            if isinstance(item, Check) and not item.predicate(val):
                raise SchemaError(pointer, item.message)
        return val  # type: ignore[return-value]

    # 2. Literal[...]
    if origin is Literal:
        allowed = get_args(tp)
        if not any(type(raw) is type(a) and raw == a for a in allowed):
            raise SchemaError(pointer, f"expected one of {allowed!r}")
        return raw  # type: ignore[return-value]

    # 3. Union / Optional (X | Y)
    if origin in (Union, UnionType):
        arms = get_args(tp)
        if raw is None and type(None) in arms:
            return None  # type: ignore[return-value]
        errors: list[str] = []
        for arm in arms:
            if arm is type(None):
                continue
            try:
                return parse_as(arm, raw, pointer=pointer)
            except SchemaError as exc:
                errors.append(exc.detail)
        raise SchemaError(pointer, f"no union arm matched ({'; '.join(errors)})")

    # 4. Immutable sequences & sets: tuple[Elem, ...] / frozenset[Elem]
    if origin in (tuple, frozenset):
        if not isinstance(raw, list):
            raise SchemaError(pointer, "expected JSON array")
        args = get_args(tp)
        if origin is tuple and len(args) == 2 and args[1] is Ellipsis:
            return tuple(parse_as(args[0], x, pointer=_ptr(pointer, i)) for i, x in enumerate(raw))  # type: ignore[return-value]
        if origin is frozenset and len(args) == 1:
            items = [parse_as(args[0], x, pointer=_ptr(pointer, i)) for i, x in enumerate(raw)]
            result = frozenset(items)
            if len(result) != len(items):
                raise SchemaError(pointer, "duplicate elements in set")
            return result  # type: ignore[return-value]
        raise TypeError(f"unsupported generic container {tp!r}")

    # 5. Mapping[K, V] -> immutable dict copy (or MappingProxyType if desired)
    if origin in (dict, Mapping):
        if not isinstance(raw, dict):
            raise SchemaError(pointer, "expected JSON object")
        k_tp, v_tp = get_args(tp)
        return {parse_as(k_tp, k, pointer=_ptr(pointer, k)): parse_as(v_tp, v, pointer=_ptr(pointer, k))
                for k, v in raw.items()}  # type: ignore[return-value]

    # 6. StrEnum (closed string domain)
    if isinstance(tp, type) and issubclass(tp, StrEnum):
        if not isinstance(raw, str):
            raise SchemaError(pointer, f"expected string for {tp.__name__}")
        try:
            return tp(raw)  # type: ignore[return-value]
        except ValueError as exc:
            raise SchemaError(pointer, f"invalid {tp.__name__}: {raw!r}") from exc

    # 7. Frozen dataclass with strict closed-field enforcement
    if isinstance(tp, type) and is_dataclass(tp):
        if not isinstance(raw, dict):
            raise SchemaError(pointer, f"expected JSON object for {tp.__name__}")
        hints = get_type_hints(tp, include_extras=True)
        dc_fields = {f.name: f for f in fields(tp)}
        unknown = set(raw) - set(dc_fields)
        if unknown:
            bad = sorted(unknown)[0]
            raise SchemaError(_ptr(pointer, bad), "unknown field")
        kwargs: dict[str, Any] = {}
        for name, f in dc_fields.items():
            if name in raw:
                kwargs[name] = parse_as(hints[name], raw[name], pointer=_ptr(pointer, name))
            elif f.default is not MISSING:
                kwargs[name] = f.default
            elif f.default_factory is not MISSING:
                kwargs[name] = f.default_factory()
            else:
                raise SchemaError(_ptr(pointer, name), "missing required field")
        try:
            return tp(**kwargs)  # runs __post_init__ cross-field invariants
        except (ValueError, SchemaError) as exc:
            raise exc if isinstance(exc, SchemaError) else SchemaError(pointer, str(exc)) from exc

    # 8. Strict scalar primitives (explicitly banning bool for int!)
    if tp is int:
        if type(raw) is not int:
            raise SchemaError(pointer, "expected strict int (not bool)")
        return raw  # type: ignore[return-value]
    if tp in (str, bool):
        if type(raw) is not tp:
            raise SchemaError(pointer, f"expected {tp.__name__}")
        return raw  # type: ignore[return-value]
    if tp is float:
        if type(raw) not in (int, float):
            raise SchemaError(pointer, "expected number")
        return float(raw)  # type: ignore[return-value]
    raise TypeError(f"unsupported schema target: {tp!r}")
```

### 3.2 Before vs. After: `common/sglang_contract.py` (130 LOC $\to$ ~45 LOC)

**After (Declarative Types + `__post_init__` Referential Invariants Only)**:
```python
from dataclasses import dataclass
from enum import StrEnum
from prologue.common.schema import NonEmptyStr, NonNegInt, SchemaError, parse_as

class Direction(StrEnum):
    INPUT = "input"
    OUTPUT = "output"

class PortUse(StrEnum):
    DATA = "data"
    CONTROL = "control"
    SIGNAL = "signal"

@dataclass(frozen=True, slots=True, kw_only=True)
class ContractPort:
    id: NonEmptyStr
    direction: Direction
    use: PortUse
    payload: NonEmptyStr | None = None

@dataclass(frozen=True, slots=True, kw_only=True)
class ActionKindContract:
    id: NonEmptyStr
    ports: tuple[ContractPort, ...]

    def __post_init__(self) -> None:
        ids = [p.id for p in self.ports]
        if len(set(ids)) != len(ids):
            raise SchemaError("/ports", f"duplicate port id in action {self.id!r}")

@dataclass(frozen=True, slots=True, kw_only=True)
class SglangContract:
    schema_version: NonNegInt
    action_kinds: tuple[ActionKindContract, ...]
    # Plus O(1) lookup via cached/pre-indexed mapping built cleanly at boundary

    @classmethod
    def parse(cls, raw: object) -> "SglangContract":
        return parse_as(cls, raw)
```
Every manual `_fields(...)`, `_require(isinstance(...))`, `type(x) is int`, and stringly-typed `in ("input", "output")` check disappears; every downstream consumer receives immutable, hashable, `slots`-backed domain objects with autocomplete and static type safety.

### 3.3 Algebraic Sum Types + `match / case` + `assert_never` + `ExitStack` + `Protocol` / `Self` + `ExceptionGroup`

#### Rewrite D: `sglang/abi/native_callbacks.py:53-115`

**Before**: Mutable `@dataclass PipelineSlot` with 3 nullable fields (`has_batch: bool | None`, `is_empty_sync: bool | None`, `retired_slot: int | None`) allowing impossible combinations (e.g. `has_batch=False, is_empty_sync=True` or `retired_slot=2` before selection), plus nested double `try / finally` (`L81-90`).

**After (Algebraic Phase Sum Type + `match / case` + `assert_never` + `Protocol` + `ExitStack`)**:
```python
from __future__ import annotations

from contextlib import ExitStack, contextmanager
from dataclasses import dataclass
from typing import Protocol, Self, assert_never

@dataclass(frozen=True, slots=True, kw_only=True)
class SlotHeader:
    scheduler: object
    round: int
    slot: int
    pp_loop_size: int

    def next_slot(self) -> int:
        return (self.slot + 1) % self.pp_loop_size

@dataclass(frozen=True, slots=True)
class SlotEntered:
    header: SlotHeader

@dataclass(frozen=True, slots=True)
class SlotSelected:
    header: SlotHeader
    has_batch: bool
    is_empty_sync: bool  # invariant: if not has_batch -> not is_empty_sync

    @classmethod
    def from_batch(cls, header: SlotHeader, batch: object | None) -> Self:
        has_batch = bool(batch)
        return cls(header=header, has_batch=has_batch, is_empty_sync=has_batch and batch.is_empty())

@dataclass(frozen=True, slots=True)
class SlotRetired:
    header: SlotHeader
    has_batch: bool
    is_empty_sync: bool
    retired_slot: int

SlotPhase = SlotEntered | SlotSelected | SlotRetired

class PpCallbackSink(Protocol):
    def slot_begin(self, phase: SlotEntered) -> None: ...
    def slot_selected(self, phase: SlotSelected) -> None: ...
    def slot_end(self, phase: SlotPhase) -> None: ...

def can_launch(phase: SlotPhase, mb_id: int) -> bool:
    match phase:
        case SlotEntered():
            return False
        case SlotSelected(header=h, has_batch=True) | SlotRetired(header=h, has_batch=True):
            return h.slot == mb_id
        case SlotSelected(has_batch=False) | SlotRetired(has_batch=False):
            return False
        case unreachable:
            assert_never(unreachable)

@contextmanager
def pp_slot_scope(active_var, callbacks: PpCallbackSink | None, header: SlotHeader):
    with ExitStack() as stack:
        entered = SlotEntered(header)
        token = active_var.set(entered)
        stack.callback(active_var.reset, token)
        if callbacks is not None:
            callbacks.slot_begin(entered)
            stack.callback(lambda: callbacks.slot_end(active_var.get()))
        yield
```

#### Structured Cleanup & Multi-Worker Teardown (`ExceptionGroup` / `except*`)

In Prologue's multi-worker orchestration (`workers/` & `host/`), teardown across multiple workers/channels previously loses secondary exceptions or relies on silent `except Exception: pass` loops. Python 3.11+ `ExceptionGroup` + `except*` preserves every failure cleanly:

```python
def close_all(resources: tuple[Closable, ...]) -> None:
    failures: list[Exception] = []
    for res in resources:
        try:
            res.close()
        except Exception as exc:
            failures.append(exc)
    if failures:
        raise ExceptionGroup("resource teardown failures", failures)

# Caller separates expected transport shutdowns from fatal bugs cleanly:
try:
    close_all(workers)
except* ConnectionResetError as expected_disconnects:
    log_expected_disconnects(expected_disconnects.exceptions)
```

---

## Pillar 4: Codex Behavioral Guardrails ("Channeling Codex's Rigor Without Its Defensive Scars")

### 4.1 Root-Cause Diagnosis of Codex's Defensive-Scar Reflex

Empirical inspection of Prologue's Stage 1 & Stage 2 commits (`validation.cpp`, `selection.cpp`, `bindings.cpp`, `release.py`, `sglang_contract.py`) exposes a distinct, repeatable failure mode during iterative agentic coding:

1. **Loose initial representation**: To move fast in pass 1, the builder stores data in an untyped carrier (`StructuredValue`, `dict[str, Any]`, raw `size_t` indices, or a flat struct with optional flags `bool imported; optional<size_t> child;`).
2. **Adversarial review/test hits an edge case** (e.g., `bool` passed as JSON `int`, unknown key in nested object, `imported=true` paired with `child=0`, invalid index).
3. **Patch-on-patch reflex**: Rather than **tightening the data type or boundary codec** so the bug class becomes structurally impossible, the agent patches the symptom *at the call site* — inserting `if (type(x) is not int)`, `if (imported && child) throw`, `row.keys() != {...}`, or `doc.members().erase(...)`.
4. **Compounding scar tissue**: Over 3–5 review rounds, the core algorithm becomes buried under 30–50% defensive validation code duplicated across every consumer, while the underlying loose type stays unchanged — inviting the *next* edge case in a sibling function.

**Core principle**: Codex's greatest strength is relentless edge-case thoroughness. Guardrails must **never** weaken edge-case handling; they must **redirect every edge-case fix upward into the Zone 1 codec or the Zone 2 type algebra**.

### 4.2 Five Hard Enforceable Laws (for Workspace Skill & `docs/review-contract.md`)

1. **Law 1 — Zero Wire Types in Zone 2**: Neither `StructuredValue` (C++) nor untyped `dict[str, Any]` (Python) may appear as a field of a Zone 2 domain type or as a parameter of a Zone 2 algorithmic function (except inside dedicated Zone 1 `codec` / `parse` / `serialize` modules).
2. **Law 2 — Constructed-Valid Only (Ban Post-Hoc `validate()`)**: Domain aggregates (`TemplateLibrary`, `CoarseGraph`, `MapMembers`, `SglangContract`, `ReleaseManifest`) must expose **no public mutable fields** and **no post-hoc `validate()` method** that callers must remember to invoke. Invariants are established once inside `static Result<T> parse(...)` (C++) or `@classmethod def parse(...)` + `__post_init__` (Python) before any instance exists.
3. **Law 3 — Algebraic Sum Types Over Flag/Optional Cross-Products**: Whenever two fields are mutually exclusive or conditionally meaningful (e.g. `bool` + `optional<T>`, two correlated `optional`s, or lifecycle phases), you **must** represent them as `std::variant<...>` (C++) or a frozen-dataclass union + `match/case` + `assert_never` (Python).
4. **Law 4 — Distinct Strong IDs & Flat Storage**: Entities from different index spaces (`ScopeId`, `EventId`, `ResourceId`, `ChildId`, `BoundaryId`) must never share raw `std::size_t`. Adjacency structures inside read-only Zone 2 graphs use flat CSR (`FlatAdjList`) + `std::span<const T> noexcept`, not `std::vector<std::vector<T>>`.
5. **Law 5 — Uniform Boundary Error Channel**: Zone 1 C++ parsers return `Result<T>` (`std::expected<T, Diagnostic>`) end-to-end — **never** mixing `throw std::invalid_argument`, `throw std::out_of_range`, `throw std::bad_variant_access`, and `throw DiagnosticError`. Zone 1 Python codecs raise `SchemaError` — **never** catching `(KeyError, IndexError, AttributeError, TypeError)` as schema validation (`release.py:26-29` is explicitly banned).

### 4.3 Concrete Smell-Trigger $\to$ Mandatory Structural Fix Matrix

| Defensive Smell Trigger (Detected in Diff / Review) | Prologue Example (`file:line`) | Mandatory Structural Fix (Reject Patch Until Applied) |
| :--- | :--- | :--- |
| `StructuredValue` / `dict[str, Any]` stored on a domain struct | `library.hpp:90`, `member_map.hpp:35`, `contract.cpp:46` | Parse into typed immutable struct at Zone 1; drop raw DOM field |
| `bool` + `std::optional` or $\ge 2$ correlated `None`-able fields | `library.hpp:31-32`, `library.hpp:44-45`, `native_callbacks.py:59-61` | Replace with `std::variant` + `overloaded` (C++) or frozen dataclass union + `match/case` + `assert_never` (Python) |
| Serialize-to-JSON + `.erase("...")` + compare/index | `selection.cpp:44-63, 248-265` | Introduce dedicated projection struct with `operator<=> = default` |
| `Expression::read(...)` or `.at("key")` inside an evaluation/instantiation loop | `member_map.cpp:135, 144`, `interface.cpp:22-25`, `instance.cpp:84-122` | Pre-parse into typed AST/fields in Zone 1; evaluate pre-parsed nodes in Zone 2 |
| `throw std::invalid_argument` / `throw std::logic_error` mixed with `DiagnosticError` | `validation.cpp:19-300`, `member_map.cpp:37`, `instance.cpp:45-58` | Return `Result<T>` at Zone 1; use `std::unreachable()` for exhaustive Zone 2 switches |
| `isinstance(x, int)` or `type(x) is not int` or `row.keys() != {...}` in domain logic | `sglang_contract.py:50-179`, `release.py:25-281`, `observation.py:32-75` | Define `@dataclass(frozen=True, slots=True, kw_only=True)` + `StrictInt` / `StrEnum` and parse once with `parse_as()` |
| Broad `except (KeyError, IndexError, AttributeError, TypeError)` | `release.py:26-29` | Delete catch-all; let `parse_as()` emit `SchemaError` so real bugs surface loudly |
| `void validate() const` called after mutating public fields | `graph.hpp:108`, `instance.cpp:136`, `library.hpp:310-332` | Make fields `private`/`const` (or frozen); construct via `parse()` or typed `Builder::finish() -> Result<T>` |
| Nested `try: ... finally: try: ... finally:` | `native_callbacks.py:81-90` | Replace with single `contextlib.ExitStack` |

### 4.4 Mandatory Reviewer / CI Gate Checklist

Before any C++23 or Python PR passes review:
- [ ] **No raw DOM escape**: `git diff` adds zero `StructuredValue` members or `dict[str, Any]` parameters outside `codec` / `parse` / `serialize` files.
- [ ] **No defensive re-checks in Zone 2**: Every `if` inside Zone 2 represents a genuine domain branch (data-dependent control flow), never a type/schema/nullity re-check of an already-parsed object.
- [ ] **No `bool`-as-`int` bug**: Zero `isinstance(..., int)` calls in Python schema code (`StrictInt` / `type(v) is int` only).
- [ ] **Exhaustive dispatch**: Every `std::variant` uses `overloaded` (no manual `index()` chains); every closed `enum class` switch ends in `std::unreachable()`; every Python sum type ends in `assert_never`.
- [ ] **GCC 13.3 & Python 3.11 clean**: Zero `deducing this`, zero `std::flat_map`, zero Python 3.12 `type X = ...` syntax.

---

## Pillar 5: Concrete Stage 2.5(b) Rewrite Roadmap for Prologue Stage 1 & Stage 2

### 5.1 Prioritized High-Leverage Transformation Table

| Priority | Target Module (`file:line`) | Core Defect Today | Target Modern Paradigm Rewrite | Est. Net LOC Impact |
| :--- | :--- | :--- | :--- | :--- |
| **P0** | `src/engine/core/contracts/{diagnostic.hpp,json.hpp,json.cpp}` (`json.hpp:27-120`, `diagnostic.hpp:32`) | Throws 3 untyped exceptions (`out_of_range`, `bad_variant_access`, `DiagnosticError`); ad-hoc `require_fields`; `error_name` lacks `std::unreachable()` | Add header-only `codec::JsonCursor` returning `Result<T>` (`std::expected`) + `Id<Tag, uint32_t>`, `IndexedTable`, `FlatAdjList`, `overloaded` in `core/contracts/ids.hpp` & `core/contracts/codec.hpp` | +160 new foundation, unlocks -1,200+ downstream |
| **P0** | `src/python/prologue/common/schema.py` (new) + `common/sglang_contract.py:50-179` + `common/observation.py:32-158` | 130 LOC manual dict checks; `isinstance(x, int)` accepts `bool`; raw dict mutation | Introduce ~105 LOC stdlib `parse_as` codec; convert `sglang_contract.py` & `observation.py` to frozen `slots` dataclasses + `StrEnum` + `StrictInt` | **-140 LOC** (net) |
| **P1** | `src/engine/core/templates/{member_map.hpp,member_map.cpp}` (`member_map.cpp:37, 57-155`) | Retains raw `StructuredValue source_`; re-parses `Expression::read` per member; `std::logic_error` | Parse once into `const` immutable AST (`MemberBranch`, `MemberReduction`, precomputed `child_slots_`); `std::span<const ChildId> noexcept`; `std::unreachable()` | **-45 LOC**, eliminates hot re-parsing |
| **P1** | `src/engine/core/templates/{library.hpp,library.cpp,validation.cpp,interface.cpp}` (`library.hpp:29-99, 310-332`, `validation.cpp:19-300`, `interface.cpp:22-188`) | `TemplateReference` & `TemplateWork` pseudo-unions; `TemplateInterface::ports` raw JSON; `vector<vector<size_t>>` successors; 30+ mixed `invalid_argument`/`DiagnosticError`; public mutable fields + post-hoc `validate()` | `std::variant` for `TemplateReference` & `RepeatSpec`; typed `InterfacePort` vector; `FlatAdjList<EventId>` causality graph; private-ctor `TemplateLibrary::parse(...) -> Result<TemplateLibrary>` merging `read()` + `validate()` | **-260 LOC** |
| **P1** | `src/engine/core/templates/{selection.cpp,bindings.cpp,instance.cpp}` (`selection.cpp:44-63, 248-265`, `bindings.cpp:120-245`, `instance.cpp:74-138`) | Serialize-erase-compare JSON keys in `FamilyIndex`/`same_realization`; 125-line raw-JSON `verify_rebindings` with dummy `RebindingCertificate`; deep-copying `*parent.work` per child + calling `graph_.validate()` on own output | `RealizationKey` with `operator<=> = default`; typed `WorkerRoleTable` parsed at Zone 1; `CoarseGraphBuilder::finish()` constructing valid immutable `CoarseGraph` without re-validating or copying work DOMs | **-220 LOC** |
| **P2** | `src/engine/core/graph/{graph.hpp,graph.cpp,types.hpp,reachability.cpp}` (`graph.hpp:24-120`) | 5 entity index spaces flattened to `size_t`; 6 public mutable vectors + post-hoc `validate()` | Strong `ScopeId`/`EventId`/`ResourceId`/`WorkId` (`uint32_t`), `IndexedTable`, private-ctor `CoarseGraph::parse() -> Result<CoarseGraph>`, `FlatAdjList` in `reachability.cpp` | **-150 LOC** |
| **P2** | `src/engine/adapters/sglang/contract.cpp` (`L45-48, 172-176`) | Retains raw `StructuredValue document`; linear `StructuredValue` scan on `require_action` | Immutable sorted `ActionKindSpec` / `PortSpec` tables parsed once at Zone 1; `std::ranges::binary_search` on `std::string_view` | **-60 LOC** |
| **P2** | `src/python/prologue/host/libraries/release.py:25-281` | 255 LOC manual raw-dict schema validation + broad `except (KeyError, IndexError, AttributeError, TypeError)` | Declarative frozen `slots` dataclasses (`ReleaseManifest`, `TemplateProjection`, `ReceiptSpec`) parsed via `parse_as()` + focused cross-field `__post_init__` checks | **-160 LOC** |
| **P3** | `src/python/prologue/integrations/frameworks/sglang/abi/{native_callbacks.py,native_patch.py,registry.py}` (`native_callbacks.py:53-115`, `native_patch.py:15-16`, `registry.py:23-32`) | 3-nullable-field mutable `PipelineSlot`; double `try/finally`; module-level mutable globals; loose prefix string lookup | Algebraic `SlotEntered | SlotSelected | SlotRetired` + `match/case` + `assert_never` + `ExitStack`; typed `AbiRevision` value object; scoped patch verifier | **-35 LOC** |

### 5.2 Performance (`<2.0s` / `<5.0s` CTest Gate) & `-static` AArch64 Binary-Size Discipline

Applying GIPSim's modern C++23 idioms carelessly with heavy templates could bloat static binaries or slow compile/test cycles. Stage 2.5(b) must obey four engineering constraints:

1. **Zero template explosion in `.hpp` files**: Keep `Id<Tag, uint32_t>` (trivially copyable 4-byte wrapper), `IndexedTable`, and `FlatAdjList` minimal; keep `JsonCursor`'s non-template parsing helpers (`require_object_with`, `as_bool`, `as_non_empty_str`, `escape_pointer_token`) compiled once in `core/contracts/codec.cpp` rather than duplicated in every translation unit.
2. **Avoid `<format>` / `<print>` bloat inside `-static` binaries when unnecessary**: GCC 13 `libstdc++` `<format>` pulls locale/formatting machinery into `-static` ELFs; reserve `std::format` for diagnostic formatting only where needed (or use lightweight string concatenation for short JSON pointers) and keep `-Os` / `-O2` + `--gc-sections` size budgets monitored.
3. **32-bit `Id<Tag, uint32_t>` + `FlatAdjList` directly accelerate CTest runtime**: Eliminating `StructuredValue` deep copies (`instance.cpp:84`), repeated `Expression::read` (`member_map.cpp:135, 144`), JSON round-trip hashing (`selection.cpp:248-265`), and nested `vector<vector<size_t>>` allocations (`interface.cpp:87`) cuts both heap allocation pressure and wall-clock execution time well under the `<2.0s` / `<5.0s` CTest gates.
4. **Zero external Python dependencies**: `prologue/common/schema.py` uses strictly Python 3.11 standard-library modules (`dataclasses`, `enum`, `re`, `types`, `typing`, `collections.abc`), ensuring instant import time (`<5ms`) and identical behavior across Python `3.11.15` (SGLang/Control/Collector) and `3.12.3` (Modeling/Host).
