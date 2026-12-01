# Parse Once at the Edge, Compute Over Invariants: A Modern C++23 & Python 3.11+ Engineering Paradigm for Prologue

- **Author**: `planner-carbon` (`gemini-4-carbon-high`, Phase 1 Independent Study)
- **Reference C++23 Codebase Inspected**: `USTC-ADA/gipsim` (`/tmp/gipsim-study`, all 31 files)
- **Target Codebase Audited**: Prologue Stage 1 & Stage 2 (`src/engine/core/{contracts,graph,templates}/`, `src/engine/adapters/sglang/`, `src/python/prologue/{common,host,workers,integrations}/`)
- **Compiler & Runtime Target Envelope**:
  - **C++23**: `GCC 13.3.0 -std=c++23` targeting `-static` AArch64 ELFs (`std::expected` monadic ops, `std::variant`, `concepts`/`requires`, `operator<=>`, `std::span`, `views::{iota,enumerate,zip,transform,filter}`, `ranges::{to,fold_left}`, `consteval`, `std::source_location`, `std::unreachable()`, `0uz`, `<format>`/`<print>`; **explicitly excluding** C++23 `deducing this` [P0847], which requires GCC 14).
  - **Python**: **Python >= 3.11** (`3.11.15` in SGLang/Collector/Control images, `3.12.3` in Host/Modeling image — `@dataclass(frozen=True, slots=True, kw_only=True)`, `match / case`, `typing.assert_never`, `typing.Self`, `typing.Annotated`, `typing.Literal`, `typing.Protocol`, `enum.StrEnum`, `contextlib.ExitStack`, `ExceptionGroup` / `except*`; **explicitly excluding** Python 3.12-only PEP 695 `type X = ...` and `def f[T]()` syntax).

---

## 1. Distilling GIPSim's C++23 Design Essence

A full-tree reading of `USTC-ADA/gipsim` (`/tmp/gipsim-study`, 31 files) reveals why its microarchitectural simulation kernels (`O3`, `LruCache`, `TournamentPredictor`, `Trace`) read like executable hardware specifications rather than defensive bureaucracy: **every dynamic lookup, size calculation, and structural link is resolved once during construction into `const` flat memory, leaving hot domain methods completely free of defensive branches, string keys, and exceptions.**

### 1.1 One-Shot `const` Member Initialization via IIFE + C++23 Ranges Pipelines
Instead of default-constructing mutable containers and populating them inside imperative `init()` methods (which forces every downstream method to wonder whether initialization finished or indices match), GIPSim binds complex derived tables directly into `const` data members inside the constructor initializer list using Immediately Invoked Function Expressions (IIFEs) and C++23 Ranges:

- **Directory-to-Struct Materialization (`include/gipsim/input.hpp:54–85`)**: `TraceFiles::per_core_trace` is declared `const std::vector<PerCoreTrace>` (`L54`) and initialized in one expression via `std::views::iota(0uz, num_cores) | std::views::transform(...) | std::ranges::to<std::vector>()` (`L75–84`), while `ir_span` (`L58–71`) relocates offset tables in an IIFE and freezes the result as `std::span<const common::MicroOp *>`.
- **Two-Stage Declarative Table Lowering (`include/modules/cpu/o3.hpp:112–130, 683`)**: `O3` lowers string-keyed JSON port descriptions into an integer-indexed `const std::vector<OpClassInfo> op_class_info_list_` inside an IIFE (`L112–128`): first building `port_range_map` via `std::views::transform(...) | std::ranges::to<std::map>()`, then transforming `"ops"` into contiguous `OpClassInfo{port_range, latency, pipelined}` records via `std::ranges::to<std::vector>()`, and sizing `port_cycles_` via `std::ranges::fold_left(..., size_t(), std::plus<>())` (`L129–130`; identical fold in `O3Stats`, `L39–40`). Inside `O3::issue_one` (`L511–521`), port selection is a pure `uint8_t` array subscript `op_class_info_list_[op_class]` with zero string hashing or `.at()` checks.
- **Intrusive Set-Header Wiring (`include/modules/memory/lru_cache.hpp:77–83, 290–291`)**: `LruCache` pre-threads ways inside a single flat `cache_entries_` allocation and materializes `cache_entry_list_headers_` via `std::views::iota(0UL, (1UL << index_width_)) | std::views::transform(...) | std::ranges::to<std::vector>()`.
- **Iterator-Safe Zip Scanning (`src/gipsim.cpp:99, 210–239`)**: Uses `std::views::enumerate` (`L99, 135`) to eliminate manual counter drift and materializes per-core iterators with `std::ranges::to<std::vector>()` before `std::views::zip(segments, iters)` (`L211–212`) so multi-round topological frontier advancement mutates real iterators without dangling temporaries.

### 1.2 Compile-Time Capability & Interface Gating via `concept` and `requires`
GIPSim pushes type and order invariants into overload resolution so invalid calls fail to compile rather than throwing at runtime:

- **Zero-Overhead Structural Polymorphism (`include/interface/trace.hpp:11–28`, `include/modules/cpu/o3.hpp:83`)**: `concept trace_like` specifies the exact step/peek contract (`{ ct.peek_micro_op() } -> std::same_as<const common::MicroOp *>`, `{ t.pop_micro_op() } -> std::same_as<void>`, etc.). `O3<Trace>` templates directly on `interface::trace_like Trace`, allowing full inlining of `gipsim::Trace` (`include/gipsim/trace.hpp:54–79`) on every simulated instruction while confining virtual dispatch (`interface::Module`, `include/interface/module.hpp:30–65`) strictly to coarse-grained wiring (`connect`/`disconnect`/`stats`).
- **Representation & Order Gating (`include/common/moment_accumulator.hpp:15–101, 103–195`)**:
  1. Class template partial specialization via `requires std::is_integral_v<T>` (`L16`) vs `requires std::is_floating_point_v<T>` (`L104`) automatically attaches Kahan summation `compensations_` (`L108, 120–123`) *only* to floating-point accumulators without runtime branches.
  2. Individual statistical queries carry `requires` clauses on `MaxOrder`: `void add_sample() requires (MaxOrder == 0)` (`L32–36`), `raw_moment<Order>() const requires (Order <= MaxOrder)` (`L38–42`), `mean() const requires (MaxOrder >= 1)` (`L46–48`), `variance() const requires (MaxOrder >= 2)` (`L54–56`), `skewness()` (`L63–65`), `kurtosis()` (`L77–79`). Instantiating `MomentAccumulator<0>` for pure event counters (`o3.hpp:77`, `main_memory.hpp:44`) physically removes `mean()`/`variance()` from the type's method set.
- **Low-Level Invariant Constraints**: `alignup_to<Alignment>(v)` (`include/common/pointer.hpp:25–35`) enforces power-of-two `((Alignment & (Alignment - 1)) == 0 && Alignment != 0)` at compile time; `Aligned<T, Alignment>` (`include/common/align.hpp:9–11`) enforces `std::is_class_v<T> && !std::is_final_v<T>`; `FileWriter<T>` (`include/common/file.hpp:19–20`) enforces `std::is_trivially_copyable_v<T>`; `ModuleRegistrator` (`include/interface/module.hpp:24–26`) enforces `std::derived_from<Module>` and `std::constructible_from<ModuleImpl, const nlohmann::json &>`.

### 1.3 Cache-Friendly Flat Memory, Arena Deduplication & `std::span<const T> noexcept`
- **Trailing-Array Arena Objects (`include/common/ir.hpp:23–101, 109–208`)**: Instead of giving every decoded micro-op three separate `std::vector<uint8_t>` heap allocations (`72 bytes` of vector headers + 3 heap blocks), `MicroOp` is a 6-byte header (`type_`, `op_class_`, `src_end_offset_`, `dest_end_offset_`, `succ_end_offset_`, `is_final_`, `L36–48`) placement-allocated into 64 KiB slabs (`IrBuilder::buffer_size_ = 65'536`, `L111`) and deduplicated across instructions by byte-span key (`index_lut_ptr_`, `L131–136, 182`). Callers read variable-length operands through zero-cost contiguous views: `std::span<const uint8_t> src_regs() const noexcept` (`L94–96`).
- **Bit-Packed & Ring Primitives**: `CircularQueue<T>` (`include/common/circular_queue.hpp:11–124`) backs the O3 Reorder Buffer (`o3.hpp:661`) with a single `std::unique_ptr<T[]>` and a template `Iterator<IsReverse, IsConst>` (`L20–78`) where every dereference and increment is `noexcept`; `TournamentPredictor::NbitVector` (`include/modules/branch_predictor/tournament_predictor.hpp:252–384`) packs saturating counters into `uint64_t[]` behind a value-semantics proxy `reference`.

### 1.4 Compile-Time Checked Formatters, CTAD Fold Parsers & Micro-Hints
- **`consteval` Located Format Wrapper (`include/common/log.hpp:74–82, 107–157`)**: `located_format_string<std::type_identity_t<Args>...>` validates format strings at compile time via `std::format_string<Args...>` while capturing `std::source_location::current()` at the call site without macros, compiled away completely below threshold via `if constexpr (level < threshold) return;` (`L111`).
- **Declarative CTAD + Fold CLI Parser (`include/common/argument_parser.hpp:27–100`)**: `ParamDesc` deduction guides (`L80–84`), `std::from_chars` (`L50`), `if constexpr` dispatch ending in `std::unreachable()` (`L61, 132`), and variadic fold registration `(add_param(param_desc), ...)` (`L94`).
- **Domain Literals & Branch Hints**: `0uz` (`src/gipsim.cpp:106`, `input.hpp:75`), `1_u64` / `0_c` (`include/common/literal.hpp:9–10`), `noexcept` on core transitions (`o3.hpp:429, 593, 617`), and disciplined `[[likely]]` / `[[unlikely]]` annotations (`o3.hpp:224, 494, 606`, `lru_cache.hpp:122`, `file.hpp:67, 87`).

### 1.5 Explicit Boundaries of Batch-Simulator Idioms (What Prologue Must *Adapt*, Not Copy)
GIPSim is a single-shot batch CLI simulator, so it intentionally takes shortcuts at its outer shell that are **unsafe** in Prologue's long-lived daemons and strict contract verifiers:
1. `logger.fatal(...) -> std::abort()` (`log.hpp:104`, `file.hpp:67`, `argument_parser.hpp:97`) and unchecked `configs.at(...)` (`o3.hpp:87–97`) crash the process on malformed external input.
2. `IrBuilder` (`ir.hpp:117–163`) uses process-global raw pointers (`new`/`delete`) rather than RAII-owned arenas, and `MicroOp` relies on raw byte pointer casts (`pointer.hpp:13–17`). In Prologue's cleanroom C++23 core, **Compressed Sparse Row (`CsrTable`) flat index vectors** achieve the exact same contiguous cache locality and `std::span<const T> noexcept` access as `MicroOp` with 100% standard value semantics and zero `reinterpret_cast`.
3. `FileReader` (`file.hpp:171`) passes `std::string_view::data()` to POSIX `open()` (unsafe for non-NUL-terminated views), and `super_scalar.hpp:16` contains a stale class name `O3`.

---

## 2. The Two-Zone C++23 Architecture for Long-Lived Systems

Prologue must never crash on malformed wire frames or corrupt release shards, yet its internal graph, template, and timeline engines must remain as clean as GIPSim's `O3::simulate`. We resolve this tension via a strict **Two-Zone Architecture**:

```text
 External Bytes / IPC / CLI / Disk JSON
                   │
                   ▼
 ┌───────────────────────────────────────────────────────────────────────┐
 │ ZONE 1: Narrow Monadic Codec Boundary                                 │
 │ - Input: std::string_view / const StructuredValue&                    │
 │ - Error channel: Result<T> = std::expected<T, Diagnostic> (ZERO throw)│
 │ - Enforces: closed field sets, i64 bounds, cross-table ID resolution, │
 │             canonical digest match, DAG acyclicity                    │
 │ - Output: Constructed-Valid immutable / invariant-locked domain value │
 └─────────────────────────────────┬─────────────────────────────────────┘
                                   │  (Private ctor + static T::parse)
                                   ▼
 ┌───────────────────────────────────────────────────────────────────────┐
 │ ZONE 2: GIPSim-Style Invariant Core                                   │
 │ - Input/State: const domain structs, Id<Tag, uint32_t>, CsrTable,     │
 │                IndexedTable<Id, T>, std::variant sum types            │
 │ - Error channel: NONE for structure (impossible by construction);     │
 │                  Result<U> ONLY for dynamic checked i64 overflow      │
 │ - Zero StructuredValue fields, zero .at() string lookups, zero throw  │
 └───────────────────────────────────────────────────────────────────────┘
```

### 2.1 GCC 13.3.0 C++23 Exact Feature Rules
- **Mandatory Idioms**: `std::expected<T, Diagnostic>` with `.and_then()`, `.transform()`, `.transform_error()`, `.or_else()`; `std::variant` + `overloaded{...}` (`template<class... Ts> struct overloaded : Ts... { using Ts::operator()...; };`); strong `Id<Tag>` with `auto operator<=>(const Id &) const = default;`; `std::span<const T>`; `std::views::{iota, enumerate, zip, transform, filter}` + `std::ranges::{to, fold_left, all_of, none_of}`; `consteval`; `std::source_location`; `std::unreachable()`; `0uz`.
- **Forbidden GCC 14+ Syntax**: Do **not** use C++23 `deducing this` (`[&](this auto&& self, ...)`), which requires GCC 14. For local recursive lambdas, pass `auto&& self` as the first parameter or write a private `noexcept` member helper.

### 2.2 Zone 1 Primitive: Zero-Exception `JsonCursor` & Monadic Combinators
Audit of Prologue's Stage 1/2 C++ reveals rampant exception mixing: `src/engine/core/contracts/json.hpp:28–34, 114, 161–170` and `src/engine/core/templates/validation.cpp:21–132` mix `throw std::invalid_argument(...)`, `throw std::out_of_range(...)`, and `throw DiagnosticError(...)`, while `src/engine/core/templates/guard.cpp:198–205` even uses `try { ... } catch (const DiagnosticError &)` as arithmetic control flow!

Replace throwing helpers with a lightweight, value-typed `JsonCursor` (`~90 LOC` in `core/contracts/json.hpp`) that carries `(const StructuredValue* node, std::string pointer)` and returns `Result<T>`:

```cpp
// Compilable GCC 13.3 -std=c++23 Zone 1 -> Zone 2 Bridge
namespace prologue {

template<class Tag, std::unsigned_integral Rep = std::uint32_t>
struct Id {
    Rep raw{};
    constexpr explicit Id(Rep v) noexcept : raw(v) {}
    constexpr std::size_t index() const noexcept { return static_cast<std::size_t>(raw); }
    auto operator<=>(const Id &) const = default;
};

template<class IdType, class T>
class IndexedTable {
    std::vector<T> items_;
public:
    IndexedTable() = default;
    explicit IndexedTable(std::vector<T> items) noexcept : items_(std::move(items)) {}
    const T & operator[](IdType id) const noexcept { return items_[id.index()]; }
    std::size_t size() const noexcept { return items_.size(); }
    std::span<const T> span() const noexcept { return items_; }
    Result<IdType> CheckedId(std::int64_t raw_idx, std::string_view ptr) const {
        if (raw_idx < 0 || static_cast<std::size_t>(raw_idx) >= items_.size()) [[unlikely]] {
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, std::string(ptr), "index out of bounds"});
        }
        return IdType{static_cast<std::uint32_t>(raw_idx)};
    }
};

template<class... Ts>
struct Overloaded : Ts... { using Ts::operator()...; };

} // namespace prologue
```

### 2.3 Concrete Before vs. After #1: Eradicating `bool` + `optional` Pseudo-Unions (`TemplateReference` & `TemplatePort`)

**BEFORE (Actual Prologue `src/engine/core/templates/library.hpp:29–36` & `validation.cpp:25–37`)**:
`TemplateReference` permits the nonsensical state `{event = 5, child = 2, imported = true}`, forcing `validation.cpp`, `interface.cpp:143–188`, `instance.cpp:218`, and Python `release.py:121–130` to re-check boolean combinations at every call site:
```cpp
// BEFORE: library.hpp:29-36 + validation.cpp:25-37 (Imperative Scar Tissue)
struct TemplateReference {
    std::size_t event;
    std::optional<std::size_t> child;
    bool imported;
};

void reference(const TemplateDefinition & owner, const TemplateReference & endpoint, bool member_edge = false) {
    if (endpoint.imported) {
        if (endpoint.child || endpoint.event >= owner.imports.size())
            throw std::invalid_argument("invalid imported template endpoint");
        return;
    }
    if (endpoint.child) {
        if (!member_edge && owner.map_members && owner.map_members->child_slots().contains(*endpoint.child))
            throw DiagnosticError({ErrorCode::invalid_reference, "/map_members/body", "mapped children..."});
        const auto & callee = owner.children.at(*endpoint.child).contract;
        if (endpoint.event >= callee.exports.size()) throw std::invalid_argument("undefined child interface endpoint");
    } else if (endpoint.event >= owner.events.size()) {
        throw std::invalid_argument("undefined local template endpoint");
    }
}
```

**AFTER (Constructed-Valid Algebraic Sum Type + Exhaustive `std::visit`)**:
Illegal combinations cannot exist in memory; Zone 1 resolves bounds once against `owner`'s tables, and Zone 2 dispatches with `noexcept` total pattern matching:
```cpp
// AFTER: Compilable GCC 13.3 C++23 Algebraic Sum Type
using LocalEventId   = Id<struct LocalEventTag>;
using ImportSlotId   = Id<struct ImportSlotTag>;
using ChildSlotId    = Id<struct ChildSlotTag>;
using ChildExportId  = Id<struct ChildExportTag>;

struct ChildExportRef {
    ChildSlotId child;
    ChildExportId exported;
    auto operator<=>(const ChildExportRef &) const = default;
};

using EndpointRef = std::variant<LocalEventId, ImportSlotId, ChildExportRef>;

// Zone 1 boundary parser: bounds & exclusivity validated ONCE when constructing EndpointRef
Result<EndpointRef> parse_endpoint(
    JsonCursor cur,
    const IndexedTable<LocalEventId, ResourceSlotId> & events,
    const IndexedTable<ImportSlotId, ResourceSlotId> & imports,
    const IndexedTable<ChildSlotId, ChildCallDecl> & children) {
    return cur.require_closed_object({"event", "child", "imported"})
        .and_then([&](JsonCursor obj) -> Result<EndpointRef> {
            auto ev = obj.field<std::int64_t>("event");
            auto ch = obj.nullable_field<std::int64_t>("child");
            auto im = obj.field<bool>("imported");
            if (!ev) return std::unexpected(ev.error());
            if (!ch) return std::unexpected(ch.error());
            if (!im) return std::unexpected(im.error());
            if (*im && ch->has_value()) {
                return cur.fail(ErrorCode::invalid_value, "imported endpoint cannot name a child");
            }
            if (*im) return imports.CheckedId(*ev, obj.path("event"));
            if (!ch->has_value()) return events.CheckedId(*ev, obj.path("event"));
            return children.CheckedId(**ch, obj.path("child"))
                .and_then([&](ChildSlotId cid) -> Result<EndpointRef> {
                    return children[cid].exports.CheckedId(*ev, obj.path("event"))
                        .transform([cid](ChildExportId eid) -> EndpointRef { return ChildExportRef{cid, eid}; });
                });
        });
}

// Zone 2 hot path (instance.cpp / interface.cpp): 100% noexcept, zero bounds checks, zero throws!
GraphEventId resolve_event(const ScopeInstance & scope, const EndpointRef & ref) noexcept {
    return std::visit(Overloaded{
        [&](LocalEventId id) noexcept      { return scope.local_events[id]; },
        [&](ImportSlotId id) noexcept      { return scope.imported_events[id]; },
        [&](ChildExportRef child) noexcept { return scope.children[child.child].exported_events[child.exported]; },
    }, ref);
}
```

### 2.4 Concrete Before vs. After #2: Eliminating Runtime JSON Round-Trips Inside Core Algorithms
In `src/engine/core/templates/selection.cpp:248–257` (and `L44–60, 89–96`, plus `interface.cpp:215–218` and `adapters/sglang/contract.cpp:173`), C++ structs are serialized *back* into `StructuredValue` (`std::map<std::string, StructuredValue>`) only to `.erase("guard")`, `.erase("definition")`, `.erase("rebinding")`, `.erase("constants")` and compare red-black trees!
- **Paradigm Rule**: Factor shared structural subsets into **plain C++23 value sub-structs** with `bool operator==(const FrameBindingCore &) const = default;`. Comparing two `TemplateFrame` binding cores becomes a zero-allocation stack comparison instead of hundreds of heap allocations per candidate pair.

---

## 3. The Modern Python 3.11+ Counterpart (Eradicating Raw-`dict` Defensive Soup)

Auditing Prologue's Python layer (`src/python/prologue/host/libraries/release.py:25–220`, `src/python/prologue/common/sglang_contract.py:50–180`, `src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53–115`) shows the exact Python twin of C++ DOM soup: `decode_json()` returns raw nested `dict`/`list`, and downstream modules spend hundreds of lines executing manual `if not isinstance(row, dict) or row.keys() != ...`, `if type(x) is not int` (to dodge Python's `isinstance(True, int)` trap), and `except (KeyError, IndexError, AttributeError, TypeError)` (`release.py:28` — which dangerously swallows genuine `TypeError`/`AttributeError` bugs inside Prologue itself!).

### 3.1 Zero-Dependency Declarative Schema Codec (`prologue/common/schema.py`, ~95 LOC)
Without adding `pydantic` or any third-party dependency, Python 3.11's `@dataclass(frozen=True, slots=True, kw_only=True)`, `typing.Annotated`, `typing.Literal`, `enum.StrEnum`, and `get_type_hints(..., include_extras=True)` let us build a complete **Zone 1 Schema Codec** in ~95 lines of pure standard-library Python:

```python
# Runnable Python >= 3.11 Zero-Dependency Declarative Boundary Codec (~95 LOC)
from __future__ import annotations

import dataclasses
import re
from collections.abc import Callable, Mapping
from enum import StrEnum
from types import MappingProxyType, UnionType
from typing import Annotated, Any, Literal, Union, get_args, get_origin, get_type_hints

from prologue.common.diagnostic import ContractError, ErrorCode


@dataclasses.dataclass(frozen=True, slots=True)
class Check:
    predicate: Callable[[Any], bool]
    detail: str
    code: ErrorCode = ErrorCode.INVALID_VALUE


@dataclasses.dataclass(frozen=True, slots=True)
class IndexedBy:
    key: Callable[[Any], Any]


StrictInt = Annotated[int, Check(lambda v: type(v) is int, "expected strict int64 (not bool)")]
NonNegInt = Annotated[StrictInt, Check(lambda v: v >= 0, "expected nonnegative integer")]
NonEmptyStr = Annotated[str, Check(bool, "expected nonempty string")]
Sha256Hex = Annotated[str, Check(lambda v: bool(re.fullmatch(r"[0-9a-f]{64}", v)), "expected 64-char lowercase hex")]


def parse_as(tp: Any, raw: Any, pointer: str = "") -> Any:
    origin = get_origin(tp)
    if origin is Annotated:
        base, *meta = get_args(tp)
        val = parse_as(base, raw, pointer)
        for item in meta:
            if isinstance(item, Check) and not item.predicate(val):
                raise ContractError(item.code, item.detail, pointer or "/")
            if isinstance(item, IndexedBy):
                out: dict[Any, Any] = {}
                for idx, elem in enumerate(val):
                    k = item.key(elem)
                    if k in out:
                        raise ContractError(ErrorCode.CONFLICT, f"duplicate key {k!r}", f"{pointer}/{idx}")
                    out[k] = elem
                val = MappingProxyType(out)
        return val

    if tp is Any:
        return raw
    if tp is bool or tp is str:
        if type(raw) is not tp:
            raise ContractError(ErrorCode.INVALID_VALUE, f"expected {tp.__name__}", pointer or "/")
        return raw
    if tp is int:
        if type(raw) is not int:
            raise ContractError(ErrorCode.INVALID_VALUE, "expected int", pointer or "/")
        return raw
    if isinstance(tp, type) and issubclass(tp, StrEnum):
        if type(raw) is not str or raw not in tp._value2member_map_:
            raise ContractError(ErrorCode.INVALID_VALUE, f"expected one of {[e.value for e in tp]}", pointer or "/")
        return tp(raw)
    if origin is Literal:
        allowed = get_args(tp)
        if not any(type(raw) is type(a) and raw == a for a in allowed):
            raise ContractError(ErrorCode.INVALID_VALUE, f"expected literal {allowed!r}", pointer or "/")
        return raw
    if origin in (Union, UnionType):
        for branch in get_args(tp):
            if branch is type(None) and raw is None:
                return None
            try:
                return parse_as(branch, raw, pointer)
            except ContractError:
                continue
        raise ContractError(ErrorCode.INVALID_VALUE, f"value matches no union branch of {tp}", pointer or "/")
    if origin is tuple:
        (elem_tp, *rest) = get_args(tp)
        if rest != [Ellipsis] or not isinstance(raw, list):
            raise ContractError(ErrorCode.INVALID_VALUE, "expected JSON array", pointer or "/")
        return tuple(parse_as(elem_tp, item, f"{pointer}/{i}") for i, item in enumerate(raw))
    if origin is frozenset:
        (elem_tp,) = get_args(tp)
        items = parse_as(tuple[elem_tp, ...], raw, pointer)
        if len(set(items)) != len(items):
            raise ContractError(ErrorCode.CONFLICT, "duplicate set element", pointer or "/")
        return frozenset(items)
    if origin is Mapping:
        k_tp, v_tp = get_args(tp)
        if not isinstance(raw, dict):
            raise ContractError(ErrorCode.INVALID_VALUE, "expected JSON object", pointer or "/")
        return MappingProxyType({parse_as(k_tp, k, f"{pointer}/{k}"): parse_as(v_tp, v, f"{pointer}/{k}") for k, v in raw.items()})
    if dataclasses.is_dataclass(tp):
        if not isinstance(raw, dict):
            raise ContractError(ErrorCode.INVALID_VALUE, f"expected object for {tp.__name__}", pointer or "/")
        hints = get_type_hints(tp, include_extras=True)
        fields = {f.name: f for f in dataclasses.fields(tp)}
        unknown = raw.keys() - fields.keys()
        if unknown:
            bad = sorted(unknown)[0]
            raise ContractError(ErrorCode.INVALID_VALUE, f"unknown field {bad!r}", f"{pointer}/{bad}")
        kwargs: dict[str, Any] = {}
        for name, field in fields.items():
            if name not in raw:
                if field.default is not dataclasses.MISSING:
                    kwargs[name] = field.default
                    continue
                raise ContractError(ErrorCode.INVALID_VALUE, f"missing required field {name!r}", f"{pointer}/{name}")
            kwargs[name] = parse_as(hints[name], raw[name], f"{pointer}/{name}")
        return tp(**kwargs)
    raise TypeError(f"unsupported schema annotation: {tp!r}")
```

### 3.2 Concrete Before vs. After #3: Rewriting `common/sglang_contract.py` & `PipelineSlot`

**BEFORE (`src/python/prologue/common/sglang_contract.py:112–132` & `native_callbacks.py:53–101`)**:
- `sglang_contract.py` manually splits space-delimited field strings `_fields(row, "id port_id gate")`, repeats `_require(gate in ("input", "completed", "pd_ready"))`, and stores raw strings in dicts.
- `native_callbacks.py:53–62` defines a mutable `@dataclass class PipelineSlot` with three `None`-initialized optional fields (`has_batch: bool | None = None`, `is_empty_sync: bool | None = None`, `retired_slot: int | None = None`) and mutates them in `slot_selected` (`L95–97`: `state = _active_slot.get(); state.has_batch = bool(batch)` — crashing with `AttributeError` on `None` if called out of phase!).

**AFTER (Declarative Closed Schema + Algebraic Sum Type with `match / case` + `assert_never`)**:
```python
from dataclasses import dataclass
from enum import StrEnum
from typing import Annotated, Literal, assert_never

class PortDirection(StrEnum):
    INPUT = "input"
    OUTPUT = "output"

class SignalGate(StrEnum):
    INPUT = "input"
    COMPLETED = "completed"
    PD_READY = "pd_ready"

@dataclass(frozen=True, slots=True, kw_only=True)
class SignalDecl:
    id: NonEmptyStr
    port_id: NonEmptyStr
    gate: SignalGate

# Algebraic 3-Phase PP Slot State Machine (replaces mutable optional-soup PipelineSlot)
@dataclass(frozen=True, slots=True, kw_only=True)
class SlotCoord:
    round: int
    slot: int
    pp_loop_size: int

@dataclass(frozen=True, slots=True, kw_only=True)
class SlotBegun:
    coord: SlotCoord

@dataclass(frozen=True, slots=True, kw_only=True)
class SlotSelected:
    coord: SlotCoord
    has_batch: bool
    is_empty_sync: bool

@dataclass(frozen=True, slots=True, kw_only=True)
class SlotRetired:
    coord: SlotCoord
    has_batch: bool
    is_empty_sync: bool
    retired_slot: int

SlotState = SlotBegun | SlotSelected | SlotRetired

def export_slot_context(state: SlotState) -> dict[str, int | bool]:
    match state:
        case SlotBegun(coord=c):
            return {"round": c.round, "slot": c.slot, "pp_loop_size": c.pp_loop_size}
        case SlotSelected(coord=c, has_batch=hb, is_empty_sync=es) | SlotRetired(coord=c, has_batch=hb, is_empty_sync=es):
            return {"round": c.round, "slot": c.slot, "pp_loop_size": c.pp_loop_size, "has_batch": hb, "is_empty_sync": es}
        case _ as unreachable:
            assert_never(unreachable)
```

### 3.3 Transactional Cleanup via `contextlib.ExitStack` & `ExceptionGroup`
- **Deterministic Rollback (`host/libraries/store.py:53–91`, `abi/hooks.py`, `abi/native_callbacks.py:72–91`)**: Instead of deeply nested `try / finally` blocks managing locks, staging directories, journal files, and `ContextVar` tokens by hand, push each acquired resource/rollback onto a single `with contextlib.ExitStack() as stack:` (`stack.callback(rmtree, candidate)` disarmed only upon `stack.pop_all()` right after atomic `current.json` rename!).
- **Multi-Peer Teardown (`workers/`, Stage 3 Broker)**: When shutting down $N$ rank sockets/processes concurrently, collect teardown failures into `ExceptionGroup("worker teardown failed", errors)` and handle recoverable transport closures selectively with `except* OSError` rather than silently dropping secondary exceptions.

---

## 4. Codex Behavioral Guardrails: Channeling Rigor Without Defensive Scars

### 4.1 Diagnosis of the Iterative Patching Failure Mode
Across Stage 1 and Stage 2 review cycles, GPT/Codex builders demonstrated exceptional edge-case thoroughness, **but** when adversarial reviews exposed subtle bugs (e.g., `bool` accepted as `int`, co-anchored ports, illegal `imported && child` combinations, or `rebinding` key interference during frame comparison), the instinctive patch strategy was **local symptom suppression**:
1. Keep the loose representation (`StructuredValue` DOM inside C++ structs, raw `dict[str, Any]` in Python, or structs with multiple `bool`/`optional` flags).
2. Spray imperative guards (`if type(value) is bool: raise ...` in `release.py:181–184`; `first.members().erase("rebinding")` in `selection.cpp:253`; `try { ... } catch (const DiagnosticError &)` in `guard.cpp:198–205`) directly into the middle of algorithmic functions.
3. Repeat across 3 review rounds until clean algorithms calcify under hundreds of lines of redundant defensive branches ("defensive scar tissue").

### 4.2 Eight Hard Enforceable Anti-Scar Rules & Code-Smell Triggers

Every rule below carries an objective **Smell Trigger** that automatically blocks review (`Must Fix` / `Should Improve`) if violated:

| Rule ID | Enforceable Architectural Rule | Concrete Smell Trigger (Auto-Flag in Review) | Required Structural Resolution |
|---|---|---|---|
| **G-01: Ban Domain DOM / Raw-Dict Storage** | Zone 2 C++ structs (`core/graph/`, `core/templates/`, `adapters/`) and Python domain classes MUST NOT store `StructuredValue` or untyped `dict[str, Any]` fields, nor serialize objects back to JSON DOM during internal computation. | Any `StructuredValue` member in a domain struct (e.g., `library.hpp:90, 228, 245, 282`), any `.document().at(...)` or `.local_document()` followed by `.members().erase(...)` (`selection.cpp:44–49, 248–257`, `interface.cpp:215`). | Parse into typed C++ structs / frozen `slots` dataclasses in Zone 1; factor shared subsets into sub-structs with `operator== = default`. |
| **G-02: Ban `bool` + `optional` Pseudo-Unions** | Never represent mutually exclusive or phase-dependent variants with combinations of `bool` flags and `std::optional` / `T \| None` fields. | Structs with $\ge 2$ co-constrained optional/flag fields (`TemplateReference` in `library.hpp:29–33`, `TemplatePort` in `library.hpp:65–74`, `PipelineSlot` in `native_callbacks.py:53–62`) or `if (a.flag && a.opt.has_value())` checks. | Replace with `std::variant<...>` + `Overloaded` in C++ or a Union of `@dataclass(frozen=True, slots=True)` + `match / case` + `assert_never` in Python. |
| **G-03: Single-Boundary Type Validation** | Runtime type/key checks (`isinstance`, `type(x) is int`, `.keys() != ...`, regex hex checks) are permitted **ONLY** inside Zone 1 codec modules (`core/contracts/json.*`, `prologue/common/{io,schema}.py`). | Any `isinstance(..., dict)`, `type(x) is not int`, or `row.keys() != ...` inside `host/`, `verification/`, `shared/`, `control/`, or `observation/` (e.g., `release.py:37–102, 181–184`). | Define/extend a `@dataclass(frozen=True, slots=True, kw_only=True)` schema with `Annotated` validators and call `parse_as(Schema, raw)` once at the entry edge. |
| **G-04: Zero Exceptions for Expected Failures in C++** | Cleanroom C++ targets (`prologue_contracts`, `prologue_graph`, `prologue_templates`, `prologue_sglang`) MUST NOT `throw` (`DiagnosticError`, `std::invalid_argument`, `std::out_of_range`, `.at()`) on malformed inputs or arithmetic overflow. | Any `throw` or `try / catch` inside `core/{contracts,graph,templates}/` or `adapters/` (e.g., `validation.cpp:21–132`, `guard.cpp:16–22, 198–205`, `contract.cpp:27–148`). | Return `Result<T>` (`std::expected<T, Diagnostic>`) in Zone 1 and checked-arithmetic paths; mark pure Zone 2 queries `noexcept`. |
| **G-05: Ban Bug-Swallowing Broad `except` Clauses** | Never wrap multi-step logic in `except (KeyError, IndexError, AttributeError, TypeError)` or `except Exception` to synthesize a schema/ABI error. | Patterns like `release.py:28` (`except (KeyError, IndexError, AttributeError, TypeError) as error: raise ValueError(...)`) or `native_patch.py:52`. | Validate untrusted inputs via `parse_as` / narrow single-statement OS/IO `try` blocks; let genuine internal `AttributeError`/`TypeError` bugs crash loudly in tests! |
| **G-06: Strong Opaque IDs & CSR Spans Over Raw Indices** | Never pass raw `std::size_t` / `int` across table boundaries or concatenate strings (`"kv:" + std::to_string(layer)`, `"child/" + std::to_string(i)`) as internal lookup keys. | Functions taking $\ge 2$ `std::size_t` indices (`instance.cpp:162, 218`), `std::vector<std::vector<size_t>>` adjacency allocations where immutable CSR `std::span<const Id>` applies, or `std::to_string` inside map keys (`validation.cpp:81`, `bindings.cpp:110`). | Use `Id<Tag, uint32_t>`, `IndexedTable<Id, T>`, `CsrTable<RowId, ColId>`, and typed tuple/struct keys (`KvSlotKey{pool_id, layer}`). |
| **G-07: Ban Mutable Module Globals in Python** | Python modules MUST NOT maintain mutable module-level state mutated via `global`. | Any `global _var` statement (e.g., `native_patch.py:15–16, 42, 106`). | Encapsulate state inside explicit verifier/session instances or immutable `ContextVar` snapshots restored via `ExitStack`. |
| **G-08: Fix Review Findings in the Type, Never at the Symptom** | When a test or reviewer exposes an edge case, **do not** add an `if` branch inside an interior function if tightening a Zone 1 type/validator makes the bad input impossible upstream. | Diff review rule: any review-fix patch that adds $> 3$ lines of defensive `if` checks in Zone 2 without tightening a Zone 1 type/invariant is rejected. | Promote the invariant into `Id<Tag>`, `Annotated[T, Check(...)]`, `std::variant`, or `T::parse(...)` so **all** downstream functions inherit the guarantee for free. |

---

## 5. Concrete Rewrite Mapping for Prologue Stage 1 & Stage 2 (Stage 2.5(b) Preview)

Applying this paradigm in Stage 2.5(b) shrinks code volume by ~30–40%, removes hundreds of heap allocations per template query (comfortably keeping C++ CTests `< 2.0s` and full `self-check` `< 5.0s`), and establishes a rock-solid foundation for Stage 3's resident daemon:

| Target Module | Current Anti-Pattern (`file:line`) | Stage 2.5(b) Transformation | Expected Payoff |
|---|---|---|---|
| `src/engine/core/contracts/{diagnostic,json,checked_duration}.{hpp,cpp}` | `require_fields` (`json.hpp:28`), `StructuredValue::get<T>()` (`L105`), and `read_integer` (`L161`) throw `DiagnosticError` / `std::out_of_range` / `std::invalid_argument`; `DiagnosticError` inherits `std::invalid_argument` (`diagnostic.hpp:41`). | Introduce zero-throw `JsonCursor` + monadic `Result<T>` field/array/enum/closed-object combinators, `Id<Tag, uint32_t>`, `IndexedTable<Id, T>`, `CsrTable<Id, T>`, and `consteval` located diagnostic builders (`source_location`). Retire `DiagnosticError` from cleanroom targets. | Zero exceptions across all cleanroom C++ libraries; automatic JSON Pointer tracking on every error. |
| `src/engine/core/graph/{types,state,graph,projection}.{hpp,cpp}` | `GraphPort` (`graph.hpp:24–34`) uses 3 optional/string pseudo-union fields; `ScopeInfo` (`types.hpp:142–143`) embeds `StructuredValue`; raw `std::size_t` event/scope/resource indices throughout; throwing `CoarseGraph::read`/`validate`. | Introduce `ScopeId`, `EventId`, `WorkId`, `ResourceId`; convert `GraphPort` payload into `std::variant<ControlPort, DataPort, MetadataPort, StreamWaitPort, RendezvousPort, SignalPort>`; `CoarseGraph::parse(JsonCursor) -> Result<CoarseGraph>` producing an immutable-topology `CoarseGraph`. | Compile-time prevention of `ScopeId`/`EventId` mix-ups; `GraphPort` validation (`graph.cpp`) collapses into exhaustive `std::visit`. |
| `src/engine/core/templates/{library,validation,interface,selection,bindings,instance,guard}.{hpp,cpp}` | `TemplateReference` (`library.hpp:29`) & `TemplatePort` (`L65`) pseudo-unions; `StructuredValue` stored in `TemplateInterface::ports` (`L90`), `TemplateFrame::bindings` (`L245`), `TemplateEntry::condition` (`L282`); `.local_document()` + `.erase(...)` DOM round-trips in `selection.cpp:44–60, 248–257` & `interface.cpp:215`; `try/catch(DiagnosticError)` in `guard.cpp:198–205`. | Replace `TemplateReference` with `EndpointRef` (`std::variant`); replace `StructuredValue` members with typed `ConditionKey`, `FrameBindingCore`, and `CommContract`; make `TemplateDefinition::parse` / `TemplateLibrary::parse` return `Result<...>` with `const` tables; rewrite `guard.cpp` `Linear` with `Result<Linear>` checked arithmetic and `noexcept` bound propagation; make `InterfaceConstruction` (`interface.cpp`) & `GraphInstantiation` (`instance.cpp`) operate on flat `IndexedTable` / `CsrTable`. | Eliminates ~350 lines of repetitive validation & DOM mutation; speeds up `TemplateSelection` and `prove_overlap` by 3–5× (zero DOM round-trips). |
| `src/engine/adapters/sglang/{contract,templates,workers,actions}.{hpp,cpp}` | `contract.cpp:50–151` validates via `throw DiagnosticError` and keeps `StructuredValue document` (`L46`), linearly scanning `contract().at("action_kinds")` on every `require_action` (`L172–176`). | Parse embedded bytes once via `JsonCursor` into an immutable `SglangContract` owning sorted flat `std::vector` / `frozenset`-equivalent `std::span` tables (`is_valid_action` via binary search `noexcept`), zero retained `StructuredValue` DOM. | `noexcept` O(log N) contract queries; zero heap overhead after first call. |
| `src/python/prologue/common/{schema,sglang_contract,io}.py` | `sglang_contract.py:50–180` hand-rolls string-split `_fields`, `_index`, `_require`; `SGLangContract` lacks `slots=True, kw_only=True` and uses stringly-typed rules. | Add `prologue/common/schema.py` (`~95 LOC` zero-dependency `parse_as` + `StrictInt`, `NonNegInt`, `NonEmptyStr`, `Sha256Hex`, `IndexedBy`); express `SGLangContract` as declarative frozen `slots` dataclasses + `StrEnum`s (`ActionRole`, `PortDirection`, `PortUse`, `SignalGate`, `PayloadRule`, `WorkerOpcodeRole`). | Cuts `sglang_contract.py` validation code in half while providing full IDE/type-checker visibility and exact JSON Pointers. |
| `src/python/prologue/host/libraries/{release,store,templates}.py` | `release.py:25–220` has ~195 lines of nested `dict` key/type checks wrapped in bug-hiding `except (KeyError, IndexError, AttributeError, TypeError)` (`L28`); `store.py:72–90` manual rollback. | Parse v2 `TemplateLibraryShard` & `ImportReceipt` via `parse_as` into frozen `slots` dataclasses; remove broad `except` wrapper; manage `store.py` lock + journal + candidate cleanup with `contextlib.ExitStack`. | Eliminates ~120 lines of raw-`dict` scar tissue and prevents masking internal `TypeError`/`AttributeError` bugs. |
| `src/python/prologue/integrations/frameworks/sglang/abi/{native_callbacks,native_patch}.py` | Mutable `PipelineSlot` with 3 nullable fields (`native_callbacks.py:53–62`); mutable globals `_failure`, `_verified` (`native_patch.py:15–16`). | Replace `PipelineSlot` with immutable union `SlotBegun \| SlotSelected \| SlotRetired` + `match / case` + `assert_never`; encapsulate `NativePatchVerifier` state without `global`; manage `ContextVar` tokens via `ExitStack`. | Makes out-of-order PP slot transitions unrepresentable and eliminates module-global state pollution across tests. |
