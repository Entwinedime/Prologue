# C++23 Boundary & Invariant-Core Patterns (GCC 13.3+ Verified)

## 1. Distilling `USTC-ADA/gipsim`: What to Adopt vs. What to Reject

`USTC-ADA/gipsim` demonstrates how a simulator core stays fast and free of defensive clutter by completing construction up front and computing over compact, `const`, `noexcept` representations. When applying GIPSim's style to daemon/library systems that must survive malformed requests, apply this strict filter:

| GIPSim Pattern | Action | Adaptation Rule |
| :--- | :---: | :--- |
| **IIFE + Ranges initializing `const` members** (`o3.hpp`, `input.hpp`) | **Adopt** | Compute derived tables once in `static Result<T> parse(...)` (or ctor init-lists after validation) so domain members are `const` and immutable. On GCC 13.3, replace `std::ranges::to<std::vector>()` with `collect_vector(...)`. |
| **Concept & `requires` capability gating** (`trace.hpp`, `moment_accumulator.hpp`) | **Adopt** | Gate hot-path polymorphism with `concept`s and gate order/dimension-specific methods (`requires (MaxOrder >= 2)`) at compile time instead of runtime `if (...) throw`. |
| **Contiguous flat/CSR storage + `std::span<const T>`** (`ir.hpp`) | **Adopt** | Flatten nested `std::vector<std::vector<T>>` into `[offsets, targets]` CSR tables exposing `std::span<const Id> noexcept` on lvalue owners (`const && = delete`). |
| **`0uz`, domain UDLs, `[[likely]]`/`[[unlikely]]`** (`literal.hpp`, `gipsim.cpp`) | **Adopt** | Use `0uz` for `size_t` loop/iota bounds and `[[likely]]`/`[[unlikely]]` only on genuine hot-path fast/error branches. |
| **`logger.fatal(...) -> std::abort()` & uncaught `.at()`** (`log.hpp`, `o3.hpp`) | **BAN** | Never abort or throw on external inputs; return `Result<T> = std::expected<T, Diagnostic>`. |
| **Stateful `[idx = uint8_t()] mutable` in `views::transform`** (`o3.hpp:114`) | **BAN** | Lazy views re-execute stateful lambdas on multi-pass traversal and risk narrow integer wrap; write an explicit checked loop for prefix sums. |
| **`#if DETAILED_STATS` 100-line constructor duplication** (`o3.hpp:85–184`) | **BAN** | Parameterize optional telemetry/policy fields with `[[no_unique_address]]` policy types (`NullStats` vs `DetailedStats`). |
| **`union` pointer/offset type-punning & `string_view::data()` to `open()`** (`input.hpp:61`, `file.hpp:171`) | **BAN** | Violates strict-aliasing / POSIX NUL-termination; build typed spans from validated offsets and pass `std::filesystem::path` or `std::string::c_str()` to POSIX syscalls. |
| **`std::unreachable()` on wire/casted enums** (`argument_parser.hpp:132`) | **Restrict** | Only call `std::unreachable()` after an internal invariant proof; return a recoverable `Diagnostic` fallback if an integer/enum crossed an unchecked cast boundary. |

---

## 2. GCC 13.3 Range Materializer (`collect_vector`)

Because `std::ranges::to` requires `libstdc++` 14.1+, use this zero-overhead helper to preserve single-expression `const` table construction:

```cpp
#include <concepts>
#include <ranges>
#include <vector>

template<std::ranges::input_range R>
auto collect_vector(R&& range) {
    using Value = std::ranges::range_value_t<R>;
    std::vector<Value> out;
    if constexpr (std::ranges::sized_range<R>) {
        out.reserve(std::ranges::size(range));
    }
    for (auto&& item : range) {
        out.emplace_back(std::forward<decltype(item)>(item));
    }
    return out;
}
```

---

## 3. Zone 1 Monadic Readers & Constructed-Valid Value Proofs

Encode value constraints in tiny private-constructor types so positivity, bounds, or non-emptiness is proved once at ingress, while keeping checked arithmetic where new products/sums occur:

```cpp
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

// Escape RFC 6901 tokens in ONE place; root pointer is always "".
inline std::string append_json_pointer(std::string_view base, std::string_view token) {
    std::string out;
    out.reserve(base.size() + 1 + token.size());
    out.append(base);
    out.push_back('/');
    for (char ch : token) {
        if (ch == '~') out.append("~0");
        else if (ch == '/') out.append("~1");
        else out.push_back(ch);
    }
    return out;
}

class PositiveRepeat {
public:
    static Result<PositiveRepeat> make(std::int64_t count, std::string_view pointer) {
        if (count < 1) {
            return std::unexpected(Diagnostic{
                ErrorCode::invalid_value, std::string(pointer), "repeat count must be positive"});
        }
        return PositiveRepeat(count);
    }
    constexpr std::int64_t value() const noexcept { return count_; }

private:
    constexpr explicit PositiveRepeat(std::int64_t count) noexcept : count_(count) {}
    std::int64_t count_;
};

// Downstream multiplication STILL checks int64 overflow because two valid positives can overflow:
inline Result<std::int64_t> scaled_duration(
    PositiveRepeat repeat, std::int64_t unit_ns, std::string_view pointer) {
    if (unit_ns < 0) {
        return std::unexpected(Diagnostic{
            ErrorCode::invalid_value, std::string(pointer), "duration must be non-negative"});
    }
    std::int64_t total = 0;
    if (__builtin_mul_overflow(repeat.value(), unit_ns, &total)) {
        return std::unexpected(Diagnostic{
            ErrorCode::overflow, std::string(pointer), "scaled duration overflows int64"});
    }
    return total;
}
```

**Cursor Lifetime Rule**: If wrapping a DOM node in a `JsonCursor`, **delete** `JsonCursor(StructuredValue&&) = delete`, never expose a throwing `.child()` method alongside `Result`-returning `.field()`, and return owning `std::string` pointers rather than views into temporary cursors.

---

## 4. Algebraic Sum Types (`std::variant` + `Overloaded`)

Replace multi-flag structs where combinations are illegal (`bool imported` + `std::optional<size_t> child`) with closed variants resolved against their owning tables at parse time:

```cpp
#include <variant>

template<class... Fs>
struct Overloaded : Fs... {
    using Fs::operator()...;
};

struct LocalEventRef { EventId event; };
struct ImportedSlotRef { ImportId slot; };
struct ChildExportRef { ChildSlotId child; ExportId output; };

using EndpointRef = std::variant<LocalEventRef, ImportedSlotRef, ChildExportRef>;

// Exhaustive, zero-throw dispatch in Zone 2:
inline ResourceId endpoint_resource(const TemplateDef& def, EndpointRef ref) noexcept {
    return std::visit(Overloaded{
        [&](LocalEventRef local) noexcept { return def.events()[local.event]; },
        [&](ImportedSlotRef imp) noexcept { return def.imports()[imp.slot]; },
        [&](ChildExportRef child) noexcept {
            return def.child_resource(child.child, child.output);
        },
    }, ref);
}
```

*Qualification reminder*: When a rule depends on **both** the endpoint category and the edge role (e.g., mapped children forbidden on non-member edges), check that relational invariant in the owning definition factory before freezing `TemplateDef`.

---

## 5. Private-Constructor Strong IDs & Owner-Scoped CSR Tables

Prevent raw `size_t` mix-ups, narrowing truncation, and dangling `std::span` borrows:

```cpp
#include <algorithm>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

template<class Key, class T> class IndexedTable;

template<class Tag, class Rep = std::uint32_t>
class Id {
public:
    using rep = Rep;
    constexpr Rep ordinal() const noexcept { return raw_; }
    auto operator<=>(const Id&) const = default;

private:
    template<class, class> friend class IndexedTable;
    constexpr explicit Id(Rep raw) noexcept : raw_(raw) {}
    Rep raw_;
};

template<class Tag, class Rep>
struct std::hash<Id<Tag, Rep>> {
    std::size_t operator()(Id<Tag, Rep> id) const noexcept {
        return std::hash<Rep>{}(id.ordinal());
    }
};

template<class Key, class T>
class IndexedTable {
    using Rep = typename Key::rep;
    static_assert(!std::same_as<T, bool>, "vector<bool> breaks contiguous references");

public:
    static Result<IndexedTable> make(std::vector<T> rows, std::string_view pointer) {
        if (!rows.empty() && !std::in_range<Rep>(rows.size() - 1)) {
            return std::unexpected(Diagnostic{
                ErrorCode::limit, std::string(pointer), "table exceeds ID representation"});
        }
        return IndexedTable(std::move(rows));
    }

    std::size_t size() const noexcept { return rows_.size(); }

    Result<Key> resolve(std::size_t raw_index, std::string_view pointer) const {
        if (raw_index >= rows_.size()) {
            return std::unexpected(Diagnostic{
                ErrorCode::invalid_reference, std::string(pointer), "index out of range"});
        }
        // Safe: make() already proved rows_.size() - 1 fits in Rep.
        return Key(static_cast<Rep>(raw_index));
    }

    const T& operator[](Key id) const & noexcept { return rows_[id.ordinal()]; }
    const T& operator[](Key) const && = delete; // Blocks TempTable{}[id]

private:
    explicit IndexedTable(std::vector<T> rows) noexcept : rows_(std::move(rows)) {}
    std::vector<T> rows_;
};
```

### Critical Ownership & Lifetime Caveats
1. **Cross-Owner ID Hazard**: Two separate `Graph` instances can both mint `EventId{0}`. Keep raw `Id` indexing encapsulated inside the owning aggregate (e.g., `graph.successors(id)` where `id` was minted by `graph`), or validate `id.ordinal() < size()` when crossing owner boundaries.
2. **Temporary `Result<Owner>` Borrow Hazard**: Deleting `operator[](Key) const &&` blocks `TempOwner{}[id]`, **not** `Owner::freeze(...)->row(id)` because `std::expected::operator->()` dereferences an internal lvalue that dies at the semicolon! **Always bind `auto owner = Owner::freeze(...);` to a named local variable before borrowing `std::span` views.**
