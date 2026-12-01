# C++23 Boundary & Invariant-Core Patterns (GCC 13.3+ Verified)

## 1. Distilling `USTC-ADA/gipsim`: What to Adopt vs. What to Reject

`USTC-ADA/gipsim` demonstrates how a simulator core stays fast and free of defensive clutter by completing construction up front and computing over compact, `const`, `noexcept` representations. When applying GIPSim's style to daemon/library systems that must survive malformed requests, apply this strict filter:

| GIPSim Pattern | Action | Adaptation Rule |
| :--- | :---: | :--- |
| **IIFE + Ranges initializing `const` members** (`o3.hpp`, `input.hpp`) | **Adopt** | Compute derived tables once in `static Result<T> parse(...)` (or ctor init-lists after validation) so domain members are `const` and immutable. On GCC 13.3, materialize with a local loop and reserve a known size. |
| **Concept & `requires` capability gating** (`trace.hpp`, `moment_accumulator.hpp`) | **Adopt** | Gate hot-path polymorphism with `concept`s and gate order/dimension-specific methods (`requires (MaxOrder >= 2)`) at compile time instead of runtime `if (...) throw`. |
| **Contiguous flat/CSR storage + `std::span<const T>`** (`ir.hpp`) | **Adopt** | Flatten nested `std::vector<std::vector<T>>` into `[offsets, targets]` CSR tables exposing `std::span<const Id> noexcept` on lvalue owners (`const && = delete`). |
| **`0uz`, domain UDLs, `[[likely]]`/`[[unlikely]]`** (`literal.hpp`, `gipsim.cpp`) | **Adopt** | Use `0uz` for `size_t` loop/iota bounds and `[[likely]]`/`[[unlikely]]` only on genuine hot-path fast/error branches. |
| **`logger.fatal(...) -> std::abort()` & uncaught `.at()`** (`log.hpp`, `o3.hpp`) | **BAN** | Never abort or throw on external inputs; return `Result<T> = std::expected<T, Diagnostic>`. |
| **Stateful `[idx = uint8_t()] mutable` in `views::transform`** (`o3.hpp:114`) | **BAN** | Lazy views re-execute stateful lambdas on multi-pass traversal and risk narrow integer wrap; write an explicit checked loop for prefix sums. |
| **`#if DETAILED_STATS` 100-line constructor duplication** (`o3.hpp:85–184`) | **BAN** | Parameterize optional telemetry/policy fields with `[[no_unique_address]]` policy types (`NullStats` vs `DetailedStats`). |
| **`union` pointer/offset type-punning & `string_view::data()` to `open()`** (`input.hpp:61`, `file.hpp:171`) | **BAN** | Violates strict-aliasing / POSIX NUL-termination; build typed spans from validated offsets and pass `std::filesystem::path` or `std::string::c_str()` to POSIX syscalls. |
| **`std::unreachable()` on wire/casted enums** (`argument_parser.hpp:132`) | **Restrict** | Only call `std::unreachable()` after an internal invariant proof; return a recoverable `Diagnostic` fallback if an integer/enum crossed an unchecked cast boundary. |

---

## 2. GCC 13.3 codecs, diagnostics and conversions

Use a local pre-reserved vector loop to materialize a sized range. Define hot `JsonCursor::read<T>` instantiations out of line and declare them with `extern template` at the interface. Build with project warnings as errors and `-fstack-protector-strong -ftrivial-auto-var-init=zero`.

Keep variable-size error payloads in an immutable cold box. A `Diagnostic` owns a `std::unique_ptr<const Payload>` and implements cloning copy construction and assignment out of line. Constructing a successful `Result` performs zero error allocations. Assert `sizeof(Diagnostic) == 8` and `sizeof(Result<int64_t>) <= 16` on AArch64. Record actual ELF deltas for both static executables.

A legitimate selection gap is a domain outcome carried by `std::variant<TemplateEntry, SelectionGap>`. Wrap that sum in `Result` for malformed inputs and failed computation.

Read dependent fields sequentially and return on the first failure. A variadic reader eagerly creates every result and loses diagnostic precedence. When casting an ordinal, check `std::in_range<Rep>(value)` and the owning table's bound before construction. Release builds elide `assert`; qualify the conversion in executable code.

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

## 5. Strong IDs, owner-scoped views and proof lifetime

Mint a private-constructor `Id<Tag, Rep>` only after checked numeric narrowing and bounds validation. The tag names the table domain. The aggregate owns the table and the proof holds until the owner, table identity, or entry layout changes. Resolve external IDs again for a different owner. Consider a reusable `IndexedTable` once two real callers share this invariant and interface.

Provide borrow accessors on `const &` and delete their `const &&` overloads. `expected::operator->` still exposes a pointer when called on a temporary, so a borrow through that pointer can outlive the temporary owner. Bind and check the result by name first.

```cpp
auto owner = Document::read(bytes);
if (!owner) return std::unexpected(std::move(owner.error()));
const auto rows = owner->rows();
return evaluate(rows);
```

Pair the direct-temporary compile-failure test with a test or review of the expected-arrow lifetime. Prefer owned values where the result must survive the owner.

## 6. Dynamic qualification and cycle witnesses

Qualify dynamic repeat, packing and copy geometry at the selection owner and carry the resulting witness into query and instantiation. Cache a proven match only under the exact context that established it. Route ordinary gaps through the selection sum and arithmetic faults through `Result`.

A possible cycle in a conservative summary calls for a concrete, feasible prefix. Expand a prefix with uniquely selected member rows, qualify child ports, links and serial lanes, then verify the actual cycle. A missing witness yields an unproven result. Include a witnessed cycle and an overlapping or unreachable conservative candidate in tests.
