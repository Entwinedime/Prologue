# Modern C++23 & Python 3.11+ Engineering Paradigm Treatise (planner-astra / gpt-6.2-astra xhigh)

Prologue can remove repeated defensive checks by changing what a successful read returns. A template reader that returns an event number, an optional child number, and an import flag leaves every consumer responsible for interpreting their combinations. A reader that returns a resolved local event, imported port, or child export settles that question once. A later invocation can still fail because its target environment, resource generation, or authority has changed. Those checks belong to the invocation that introduces the new facts.

Two findings affect implementation immediately. Stock libstdc++ 13.3 supports monadic `std::expected`, `views::zip`, `views::enumerate`, and `ranges::fold_left`. It lacks `ranges::to` and `<print>`. On the Python side, Prologue’s portable entry points imported without loading `torch`, but a source audit found 18 modules with explicit module-scope Torch imports. A portable-import test and a repository-wide source rule therefore measure different things.

Local references below use `G` for `/tmp/gipsim-study`, `E` for `/home/prologue/src/engine`, `P` for `/home/prologue/src/python/prologue`, and `S` for `P/integrations/frameworks/sglang`. Anchors refer to the working files inspected for this study.

## 1. What GIPSim’s hot kernels inherit from construction

I read all 31 tracked files in GIPSim checkout `2ea3051`. Its two executables compile the same driver with different `DETAILED_STATS` definitions. The driver enumerates per-core traces, divides segments into borrowed subspans, schedules work, and collects module statistics. This architecture gives the kernel a resolved module graph and positioned trace cursors before it sees its first simulated operation. [Build targets](/tmp/gipsim-study/CMakeLists.txt:18) · [Trace enumeration](/tmp/gipsim-study/src/gipsim.cpp:99) · [Task subspan](/tmp/gipsim-study/src/gipsim.cpp:162) · [Statistics collection](/tmp/gipsim-study/src/gipsim.cpp:245)

| Files audited | Design evidence |
|---|---|
| Build and repository support | C++23 mode and the external JSON dependency are explicit at `G/CMakeLists.txt:8` and `:16`. Formatting and checkout conventions occupy `G/.clang-format:2`, `G/.cmake-format:4`, `G/.gitignore:1`, and `G/format.sh:5`. |
| Scalar and command-line utilities | `G/include/common/types.hpp:8` uses ordinary integer aliases. `common/literal.hpp:9` supplies `_c` and `_u64`. `common/align.hpp:9` constrains aligned inheritance. `common/pointer.hpp:11` preserves source constness when applying byte offsets. `common/argument_parser.hpp:80` supplies deduction guides. Here and below, `common/`, `interface/`, `gipsim/`, and `modules/` in this section are under `G/include/`. |
| Storage, arithmetic, and diagnostics | `common/file.hpp:169` opens and maps a trace. `common/ir.hpp:41` specifies the variable-length record layout. `common/circular_queue.hpp:97` exposes occupancy and `:100` implements insertion. `common/moment_accumulator.hpp:39` constrains statistical order. `common/log.hpp:74` couples a checked format string to its call site. |
| Input and interfaces | `gipsim/input.hpp:53` retains the mapped IR view and trace files. `gipsim/trace.hpp:15` packages the moving cursors. `interface/trace.hpp:12` defines the required trace operations. `interface/module.hpp:69` constrains registration and `:82` constrains the core’s trace type. `interface/simulation_unit.hpp:103` acquires modules before connecting them at `:107`. `interface/stats.hpp:61` constrains statistics registration. `interface/stats_collector.hpp:29` exposes the collected results. |
| Execution models | `modules/branch_predictor/branch_predictor.hpp:19` defines the prediction record. `ideal_predictor.hpp:47` and `tournament_predictor.hpp:60` implement the interface. The latter packs counters at `:252`. `modules/cpu/o3.hpp:112` builds operation descriptors. `modules/cpu/super_scalar.hpp:16` contains another class named `O3`, with parallel configuration arrays at `:241`. |
| Memory models | `modules/memory/memory.hpp:9` defines the module interface. `main_memory.hpp:99` retains fixed configuration. `lru_cache.hpp:73` allocates the entries, `:77` links them, and `:110` starts a lookup from a per-set header. |

### Construction and traversal

**Initialize an owned result before exposing it.** `TraceFiles` uses an immediately invoked lambda to construct its `const` per-core vector. It counts directories, traverses `views::iota(0uz, num_cores)`, transforms each ordinal into a record of file owners, and materializes the result. Counting directories also assumes a dense `0…n−1` naming scheme. The O3 constructor similarly resolves port names while building a `const` operation-class vector, then uses `fold_left` to size its port-cycle storage. A failed constructor cannot hand its caller a partially initialized object. Neither example establishes that the entire constructor makes one traversal. [Trace construction](/tmp/gipsim-study/include/gipsim/input.hpp:72) · [O3 construction](/tmp/gipsim-study/include/modules/cpu/o3.hpp:112) · [Const member](/tmp/gipsim-study/include/modules/cpu/o3.hpp:683)

**Use each range algorithm for the guarantee it provides.** `enumerate` associates a core with its ordinal. `zip` lets the scheduler advance each segment list beside its iterator and lets O3 combine corresponding statistics. `zip` stops at the shorter input, so an equal-length requirement must be established independently. The O3 port builder captures a mutable `uint8_t` accumulator inside `transform`. Repeated evaluation can change the answer for the same element, and a port count can narrow during addition. An explicit checked prefix-sum loop expresses that dependency correctly. The LRU cache is another instructive limit: it allocates a contiguous backing vector, links mutable entries, then assigns the headers in the constructor body. Its links and clocks remain mutable during simulation. [Scheduler traversal](/tmp/gipsim-study/src/gipsim.cpp:211) · [Statistics zip](/tmp/gipsim-study/include/modules/cpu/o3.hpp:59) · [Stateful transform](/tmp/gipsim-study/include/modules/cpu/o3.hpp:114) · [Cache initialization](/tmp/gipsim-study/include/modules/memory/lru_cache.hpp:96)

**Constrain operations at their declaration.** `trace_like` specifies which queries may run on a const trace and which pops require a mutable trace. The integral moment accumulator exposes `raw_moment<Order>` only for a retained order, and exposes `mean` only when first moments exist. Its floating-point specialization adds compensation storage. `alignup_to` admits only a nonzero power-of-two alignment and an integral or pointer operand. These constraints eliminate entire classes of invalid calls. They do not establish that a runtime sample count is nonzero, an addition fits, or a pointer addresses a live allocation. [Trace contract](/tmp/gipsim-study/include/interface/trace.hpp:12) · [Moment order](/tmp/gipsim-study/include/common/moment_accumulator.hpp:39) · [Floating-point storage](/tmp/gipsim-study/include/common/moment_accumulator.hpp:103) · [Alignment constraint](/tmp/gipsim-study/include/common/pointer.hpp:25)

**Store related values together and make the lifetime visible.** `MicroOp` places source registers, destinations, and successors directly after its header. Three `const noexcept` accessors return `span<const uint8_t>` over those bytes. The builder aligns records, constructs them, and interns completed instruction byte sequences. Locality comes from one owned layout and cheap views. For Prologue, two vectors containing CSR offsets and destinations deliver the same traversal property with ordinary C++ object lifetimes. GIPSim’s byte-sized end offsets, pointer arithmetic, and assertion on temporary capacity would each require additional proofs for external input. Its trace relocator also rewrites a private writable mapping: `span<const MicroOp*>` still allows replacement of a pointer in the span. [Record and offsets](/tmp/gipsim-study/include/common/ir.hpp:51) · [Read-only views](/tmp/gipsim-study/include/common/ir.hpp:94) · [Arena commit](/tmp/gipsim-study/include/common/ir.hpp:168) · [Private mapping](/tmp/gipsim-study/include/common/file.hpp:179) · [Relocation](/tmp/gipsim-study/include/gipsim/input.hpp:58)

**Spend compile-time machinery where it removes a concrete error.** The logger’s `consteval` wrapper checks the format and captures `source_location` at the caller. `if constexpr` removes the disabled logging path, although ordinary function arguments can still be evaluated before the call. `ParamDesc` chooses its parser from its type, checks complete numeric consumption, and registers descriptors with a fold expression. `0uz` fixes a literal’s type. `_c` labels a cycle literal, although `cycle_t` remains an alias and accepts unrelated integers. `[[likely]]` marks an LRU fast path and `[[unlikely]]` marks an O3 branch. Neither changes correctness. `std::unreachable()` is defensible after compile-time type elimination. [Logger](/tmp/gipsim-study/include/common/log.hpp:78) · [Log filtering](/tmp/gipsim-study/include/common/log.hpp:107) · [Numeric parsing](/tmp/gipsim-study/include/common/argument_parser.hpp:48) · [Descriptor fold](/tmp/gipsim-study/include/common/argument_parser.hpp:94) · [LRU branch](/tmp/gipsim-study/include/modules/memory/lru_cache.hpp:122) · [O3 branch](/tmp/gipsim-study/include/modules/cpu/o3.hpp:557)

**The daemon boundary matters.** GIPSim’s fatal logger flushes and aborts. Its simulation-unit pool has process-wide state and uses an unchecked downcast after configuration-driven assembly. Its relocator reads counts and offsets directly from mapped storage. A resident Prologue process must be able to reject one malformed request and serve the next. Keep ownership, precomputation, and narrow views. At file, IPC, plugin, and publication boundaries, validate lengths, ownership, revision, and authority before entering the kernel. An `assert`, branch hint, cast, or `noexcept` declaration supplies none of these proofs. [Fatal logger](/tmp/gipsim-study/include/common/log.hpp:100) · [Registry and downcast](/tmp/gipsim-study/include/interface/simulation_unit.hpp:83) · [Offset relocation](/tmp/gipsim-study/include/gipsim/input.hpp:65)

## 2. A two-zone C++23 architecture for GCC 13.3.0

### Capability contract

| Available with stock GCC/libstdc++ 13.3 in C++23 mode | Engineering consequence |
|---|---|
| Concepts, `requires`, `<=>`, `consteval`, `source_location`, `variant`, `span`, `views::iota`, `views::transform`, `0uz`, and `std::unreachable` | Suitable for narrow contracts, type-safe traversal, and proven exhaustive control flow. |
| `__cpp_lib_expected == 202211L`, `__cpp_lib_ranges_zip == 202110L`, `__cpp_lib_ranges_enumerate == 202302L`, `__cpp_lib_ranges_fold == 202207L` | `and_then`, `transform`, `transform_error`, `zip`, `enumerate`, and `fold_left` are available. Probe the target headers and compile actual expressions. |
| `std::format` for supported scalar and string formatters | A checked format string and a stream write are available. GIPSim’s direct formatting of a transformed range has a separate library requirement. |
| `ranges::to` and `<print>` first ship in libstdc++ 14.1. Explicit object parameters, commonly called *deducing this*, require GCC 14. | Correct the brief on `ranges::to` and `std::println`. On 13.3, collect with `reserve` and a loop or `ranges::copy` to a back inserter. Use ordinary const/non-const member functions. Keep range formatting out of the 13.3 contract. |

The release-tagged `<version>` header identifies the actual macro values. The compiler language table and the library implementation table track separate capabilities. GIPSim’s `CMAKE_CXX_STANDARD 23` alone establishes neither library availability nor static linkability. [GCC 13.3 release header](https://raw.githubusercontent.com/gcc-mirror/gcc/releases/gcc-13.3.0/libstdc%2B%2B-v3/include/std/version) · [libstdc++ implementation status](https://gcc.gnu.org/onlinedocs/libstdc++/manual/status.html) · [GCC language status](https://gcc.gnu.org/projects/cxx-status.html#cxx23) · [GIPSim range formatting](/tmp/gipsim-study/include/modules/cpu/o3.hpp:47)

### Zone 1 owns the proof

Prologue already defines `Result<T> = std::expected<T, Diagnostic>`. Reuse its `ErrorCode`, `pointer`, and `detail`. A boundary factory should keep its domain constructor private, return `Result<T>`, and publish its object only after all facts required by that type hold. Expected malformed input takes the error channel. Resource exhaustion and unexpected implementation failures retain their own handling at the outer process boundary. [Existing diagnostic and result](/home/prologue/src/engine/core/contracts/diagnostic.hpp:35)

Three concrete reader operations suffice to begin:

- A **closed record** receives a cursor containing the value and its pointer. It checks field names, required presence, and field types. A missing field points to its intended location. A present `null` is observable and has its own schema rule.
- A **table reader** decodes each row with its original array ordinal, extracts its declared key, rejects duplicates at the offending occurrence, and builds a wire-key-to-dense-ID index. Sorting for deterministic lookup must preserve the original diagnostic location.
- A **tagged reader** reads the discriminator once, selects one closed record, and constructs exactly one alternative. An unknown tag fails at the tag field. Version or ABI rejection keeps its established error code.

Use `.and_then()` when the next operation can fail, `.transform()` for total projections, and `.transform_error()` to translate a lower-level failure at the layer that knows its location. Avoid rebasing an already absolute pointer. The JSON decoder already escapes `~` and `/`. `require_fields` independently concatenates a raw name. Unify those paths. There is a further edge case: the current decoder renders an invalid NUL key as the literal characters `\u0000` in the pointer. RFC 6901 escapes only `~` and `/`; JSON string serialization handles control characters. Pin the existing diagnostic and agree the correction across languages before changing it. [Pointer helper](/home/prologue/src/engine/core/contracts/json.cpp:17) · [Field checker](/home/prologue/src/engine/core/contracts/json.hpp:28) · [RFC 6901](https://www.rfc-editor.org/rfc/rfc6901)

| Boundary proof obligation | Owner and retained evidence | What still requires a check later |
|---|---|---|
| Bytes, nesting, nodes, duplicate object keys, finite numbers, exact signed integers | Byte decoder, before a normal map can discard duplicate keys. Preserve byte, depth, and node limits and the offending pointer. [C++ decoder](/home/prologue/src/engine/core/contracts/json.cpp:44) · [Python decoder](/home/prologue/src/python/prologue/common/io.py:62) | Every newly received file or IPC frame has its own budget. |
| Closed shape, presence, discriminators, scalar ranges | Record or tagged factory, yielding fields with the correct domain type. Keep `false`, `0`, missing, and `null` distinct. [Structured scalar types](/home/prologue/src/engine/core/contracts/json.hpp:36) | A new protocol revision needs its own dispatch or explicit rejection. |
| Checked arithmetic and narrowing | Check before evaluation or conversion. Prove count, product, offset, and final destination width. Return `overflow` when established by the contract. [Duration arithmetic](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10) | Adding an invocation’s target tensor version creates a **new** overflow obligation. [Instantiation](/home/prologue/src/engine/core/templates/instance.cpp:353) |
| Uniqueness, sorting, referential integrity | Declaration-table builder resolves wire IDs by kind and owner. Freeze only after checking duplicate keys, references, local child/export bounds, and the specified ordering. [Wire IDs](/home/prologue/src/engine/core/graph/wire_ids.hpp:15) · [Template endpoints](/home/prologue/src/engine/core/templates/validation.cpp:25) | An ID from another graph, revision, or release needs translation. |
| Acyclicity and graph shape | Graph builder checks roots, edge endpoints, cycles, and expected cardinalities. A frozen adjacency owner may retain the deterministic topological order. [Scope ordering](/home/prologue/src/engine/core/graph/wire_ids.hpp:38) · [Reachability entry](/home/prologue/src/engine/core/graph/reachability.cpp:10) | Adding an edge, composing child interfaces, or selecting a different visible set introduces new facts. Preserve the current public code for each failure, including `invalid_value` where specified. |
| Digest and authority | Preserve exact received bytes for raw identity. Compute canonical identities using the existing domain prefix and serializer. Verify claimed addresses, referenced objects, certificate, interface, and target binding before minting a certified import. [Digest implementation](/home/prologue/src/engine/core/contracts/json.cpp:319) · [Receipt binding](/home/prologue/src/engine/core/templates/library.cpp:26) | Digest equality does not authorize a new target, pool generation, or rebinding. Those checks belong to the new operation. |

### Zone 2 consumes the proof

Use `variant<LocalEvent, ImportedPort, ChildExport>` with an exhaustive `overloaded` visitor when alternatives have different legal fields. Keep independent dimensions independent. For example, a slot’s retirement can vary independently of its selected batch. Likewise, the presence of several optionals on a graph port is grounds for inspecting their semantics, not grounds for declaring them mutually exclusive. [Template reference](/home/prologue/src/engine/core/templates/library.hpp:29) · [Graph port](/home/prologue/src/engine/core/graph/graph.hpp:24)

Use `Id<Tag, std::uint32_t>` for dense scope, event, port, and entry identifiers where the builder has proved that width. `OptionalId<Tag>` can be `std::optional<Id<Tag, std::uint32_t>>`. Keep the wire’s signed 64-bit identifier separately if it participates in identity or serialization. `IndexedTable<Id,T>` can then expose an immutable element, and `FlatSpanTable<Id,T>` an immutable row. A tag prevents scope/event transposition. Two graphs can still have an `EventId{7}`; owner-private indexing, a bound view, or explicit translation must prevent cross-graph reuse.

Freeze owned storage before lending spans. Document that destruction, replacement, or mutation of the backing storage invalidates borrows. Apply `noexcept` to leaf accessors that perform proven indexing or arithmetic. Allocation, formatting, I/O, and a visitor that can throw need their ordinary exception specifications. Prefer an exhaustive visitor with no catch-all. Reserve `unreachable()` for a genuinely closed, non-wire state whose construction path is controlled.

### Three C++ before-and-after examples

Each listing is a separate translation unit. The first models `require_repeat` and `repeated_duration`. Both versions reject a bad count, negative work, and overflow. The after version retains the reason and field location without throwing for input errors. [Current implementation](/home/prologue/src/engine/core/contracts/checked_duration.hpp:24)

```cpp
#include <cstdint>
#include <expected>
#include <limits>
#include <stdexcept>

using I = std::int64_t;
enum class Code { invalid_value, overflow };
struct Diagnostic { Code code; const char* pointer; const char* detail; };
template<class T> using Result = std::expected<T, Diagnostic>;

I before(I n, I unit) {
    if (n < 1 || unit < 0) throw std::invalid_argument("invalid duration");
    I total;
    if (__builtin_mul_overflow(n, unit, &total)) throw std::overflow_error("duration");
    return total;
}

class Repeat {
    I count_;
    explicit Repeat(I n) : count_(n) {}
public:
    static Result<Repeat> parse(I n) {
        if (n < 1)
            return std::unexpected(Diagnostic{Code::invalid_value, "/repeat_count", "expected positive count"});
        return Repeat(n);
    }
    I count() const noexcept { return count_; }
};

std::expected<I, Code> multiply(I a, I b) {
    I result;
    if (__builtin_mul_overflow(a, b, &result)) return std::unexpected(Code::overflow);
    return result;
}

Result<I> after(I n, I unit) {
    return Repeat::parse(n).transform(&Repeat::count).and_then([unit](I count) -> Result<I> {
        if (unit < 0)
            return std::unexpected(Diagnostic{Code::invalid_value, "/work_ns", "negative duration"});
        return multiply(count, unit).transform_error([](Code c) {
            return Diagnostic{c, "/work_ns", "duration exceeds int64"};
        });
    });
}

int main() {
    const auto good = after(3, 7);
    const auto bad = after(2, std::numeric_limits<I>::max());
    return good && *good == before(3, 7) && !bad && bad.error().code == Code::overflow ? 0 : 1;
}
```

The second isolates the endpoint representation and demonstrates backwards-compatible encoding. At ingress the existing owner checks still distinguish the local event table, import table, and a particular child’s export table. The mapped-child restriction also depends on whether this is a member edge. Once resolved, the domain has three alternatives and its encoder cannot emit `imported=true` with a child. The example uses plain ordinals to isolate this transformation. [Current reader and writer](/home/prologue/src/engine/core/templates/library.cpp:136) · [Owner-dependent checks](/home/prologue/src/engine/core/templates/validation.cpp:25)

```cpp
#include <cstddef>
#include <optional>
#include <variant>

struct Wire {
    std::size_t event;
    std::optional<std::size_t> child;
    bool imported;
    bool operator==(const Wire&) const = default;
};
constexpr bool old_valid(Wire r) { return !(r.imported && r.child); }

struct Local { std::size_t event; };
struct Import { std::size_t port; };
struct Export { std::size_t child, port; };
using Endpoint = std::variant<Local, Import, Export>;
template<class... F> struct overloaded : F... { using F::operator()...; };
template<class... F> overloaded(F...) -> overloaded<F...>;

Wire document(const Endpoint& e) {
    return std::visit(overloaded{
        [](Local x)  { return Wire{x.event, std::nullopt, false}; },
        [](Import x) { return Wire{x.port, std::nullopt, true}; },
        [](Export x) { return Wire{x.port, x.child, false}; }
    }, e);
}
int main() {
    const Wire valid{7, 2, false};
    return old_valid(valid) && !old_valid({7, 2, true}) &&
           document(Export{2, 7}) == valid ? 0 : 1;
}
```

The third replaces a nested adjacency lookup with frozen CSR. The public lookup checks an external dense ordinal and returns a row already bound to this owner. Internally, the row accessor accepts only an event ID. Duplicate-edge policy and DAG validation belong to the higher-level graph factory. A CSR container alone proves neither. [Current nested adjacency and repeated endpoint scan](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [Template interface adjacency](/home/prologue/src/engine/core/templates/interface.cpp:205)

```cpp
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <utility>
#include <vector>

using U = std::uint32_t;
struct Diagnostic { const char* code; const char* pointer; const char* detail; };
template<class T> using Result = std::expected<T, Diagnostic>;

std::size_t before(const std::vector<std::vector<U>>& rows, std::size_t n) {
    return rows.at(n).size();
}

class Rows;
template<class Tag, class Rep = U> class Id {
    Rep index_;
    explicit Id(Rep n) : index_(n) {}
    friend class Rows;
};
template<class Tag> using OptionalId = std::optional<Id<Tag>>;
struct Event;
using EventId = Id<Event>;

class Rows {
    std::vector<U> offsets_;
    std::vector<EventId> targets_;

    Rows(std::vector<U> offsets, std::vector<EventId> targets)
        : offsets_(std::move(offsets)), targets_(std::move(targets)) {}

    std::span<const EventId> row(EventId id) const noexcept {
        const std::size_t i = id.index_;
        return std::span<const EventId>(targets_).subspan(offsets_[i], offsets_[i + 1] - offsets_[i]);
    }
public:
    static Result<Rows> freeze(std::vector<U> offsets, std::span<const U> targets) {
        if (offsets.empty() || offsets.front() != 0 || offsets.back() != targets.size() ||
            !std::in_range<U>(offsets.size() - 1) || !std::ranges::is_sorted(offsets))
            return std::unexpected(Diagnostic{"invalid_value", "/offsets", "invalid CSR offsets"});
        std::vector<EventId> resolved;
        resolved.reserve(targets.size());
        for (U n : targets) {
            if (n >= offsets.size() - 1)
                return std::unexpected(Diagnostic{"invalid_value", "/edges", "undefined event reference"});
            resolved.push_back(EventId(n));
        }
        return Rows(std::move(offsets), std::move(resolved));
    }

    Result<std::span<const EventId>> lookup(U n) const & {
        if (offsets_.size() < 2 || n >= offsets_.size() - 1)
            return std::unexpected(Diagnostic{"invalid_reference", "/event", "unknown event"});
        return row(EventId(n));
    }
    Result<std::span<const EventId>> lookup(U) const && = delete;
};

int main() {
    const std::vector<U> targets{1};
    const auto graph = Rows::freeze({0, 1, 1}, targets);
    if (!graph) return 1;
    const auto first = graph->lookup(0);
    return first && first->size() == before({{1}, {}}, 0) && !graph->lookup(2) ? 0 : 1;
}
```

## 3. Python 3.11+ boundaries, immutable records, and recovery

Target Python **3.11.15** in SGLang, Control, and Collector, and **3.12.3** in Modeling and Host. Use 3.11 syntax in shared code. Frozen slotted keyword-only dataclasses, `Annotated`, `Protocol`, `match`, `StrEnum`, `Self`, `assert_never`, and `ExceptionGroup` are available at the floor. Use assignment for type aliases and `TypeVar` where needed. PEP 695 `type X = ...` and class/function type parameter lists require 3.12. Both packaging declarations currently allow 3.10, and Ruff targets `py310`; raising the floor therefore includes metadata, images, and an actual floor-runtime test. The boundary needs no third-party runtime dependency or Torch import. [Root metadata](/home/prologue/pyproject.toml:8) · [Ruff target](/home/prologue/pyproject.toml:30) · [SGLang package](/home/prologue/docker/images/sglang/pyproject.toml:8) · [Python 3.11 typing](https://docs.python.org/3.11/library/typing.html) · [Python 3.12 type parameter syntax](https://docs.python.org/3.12/whatsnew/3.12.html#pep-695-type-parameter-syntax)

### A complete standard-library schema codec

`raw` is the output of the existing budgeted JSON decoder. That decoder must reject duplicate JSON keys before constructing a `dict`. `Model` is a trusted application schema. Only application-owned class annotations reach `get_type_hints`; input strings never select classes or get evaluated as annotations. Compile plans for a bounded set of schemas. The cache stores neither payloads nor parsed results. This version covers acyclic schemas and hashable set element types. Every declared record field is required, including nullable fields.

```python
from __future__ import annotations
import re
from collections.abc import Mapping
from dataclasses import dataclass, fields, is_dataclass
from enum import StrEnum
from functools import cache
from types import MappingProxyType, UnionType
from typing import Annotated, Literal, Union, get_args, get_origin, get_type_hints

class SchemaError(ValueError):
    def __init__(self, code, pointer, detail):
        super().__init__(detail)
        self.code, self.pointer, self.detail = code, pointer, detail

def child(p, key):
    return p + "/" + str(key).replace("~", "~0").replace("/", "~1")

def need(ok, p, detail, code="invalid_value"):
    if not ok:
        raise SchemaError(code, p, detail)

@dataclass(frozen=True)
class BoundedInt:
    lo: int
    hi: int
    def __call__(self, v):
        return self.lo <= v <= self.hi

@dataclass(frozen=True)
class RegexMatch:
    pattern: str
    def __call__(self, v):
        return re.fullmatch(self.pattern, v) is not None

@dataclass(frozen=True)
class Discriminator:
    key: str

StrictInt = Annotated[int, BoundedInt(-(1 << 63), (1 << 63) - 1)]
NonNegInt = Annotated[StrictInt, BoundedInt(0, (1 << 63) - 1)]
PosInt = Annotated[StrictInt, BoundedInt(1, (1 << 63) - 1)]
NonEmptyStr = Annotated[str, bool]
Sha256Hex = Annotated[str, RegexMatch(r"[0-9a-f]{64}")]

def obj(v, p):
    need(type(v) is dict and all(type(k) is str for k in v), p, "expected string-keyed object")
    return v

@cache
def plan(t):
    origin, args = get_origin(t), get_args(t)
    if origin is Annotated:
        base, *rules = args
        if len(rules) == 1 and isinstance(rules[0], Discriminator):
            key, cases = rules[0].key, {}
            for member in get_args(base):
                tag = get_type_hints(member, include_extras=True)[key]
                labels = get_args(tag)
                if get_origin(tag) is not Literal or len(labels) != 1 or type(labels[0]) is not str or labels[0] in cases:
                    raise TypeError("expected distinct single-string Literal tags")
                cases[labels[0]] = plan(member)
            def dispatch(v, p):
                name = obj(v, p).get(key)
                need(type(name) is str and name in cases, child(p, key), "missing or unknown tag")
                return cases[name](v, p)
            return dispatch
        decode = plan(base)
        def validated(v, p):
            value = decode(v, p)
            for rule in rules:
                need(rule(value), p, "value outside declared constraints")
            return value
        return validated
    if origin in (UnionType, Union) and len(args) == 2 and type(None) in args:
        decode = plan(next(a for a in args if a is not type(None)))
        return lambda v, p: None if v is None else decode(v, p)
    if origin is Literal or t in (int, str, bool) or isinstance(t, type) and issubclass(t, StrEnum):
        choices = {e.value: e for e in t} if isinstance(t, type) and issubclass(t, StrEnum) else {}
        def scalar(v, p):
            if type(v) is int:
                need(-(1 << 63) <= v < (1 << 63), p, "outside int64", "overflow")
            if origin is Literal:
                need(any(type(v) is type(a) and v == a for a in args), p, "unexpected literal")
            elif t in (int, str, bool):
                need(type(v) is t, p, f"expected {t.__name__}")
            else:
                need(type(v) is str and v in choices, p, "unknown enum member")
                return choices[v]
            return v
        return scalar
    if (origin is tuple and len(args) == 2 and args[1] is Ellipsis) or origin is frozenset:
        decode = plan(args[0])
        def array(v, p):
            need(type(v) is list, p, "expected array")
            if origin is tuple:
                return tuple(decode(x, child(p, i)) for i, x in enumerate(v))
            seen = set()
            for i, x in enumerate(v):
                at = child(p, i)
                item = decode(x, at)
                need(item not in seen, at, "duplicate set member", "conflict")
                seen.add(item)
            return frozenset(seen)
        return array
    if origin is Mapping and args[0] is str:
        decode = plan(args[1])
        return lambda v, p: MappingProxyType({k: decode(x, child(p, k)) for k, x in obj(v, p).items()})
    if isinstance(t, type) and is_dataclass(t):
        if not t.__dataclass_params__.frozen or not hasattr(t, "__slots__") or not all(f.kw_only for f in fields(t)):
            raise TypeError("wire records require frozen, slotted, keyword-only fields")
        hints = get_type_hints(t, include_extras=True)
        members = {f.name: plan(hints[f.name]) for f in fields(t)}
        def record(v, p):
            obj(v, p)
            unknown = v.keys() - members.keys()
            if unknown:
                raise SchemaError("invalid_value", child(p, min(unknown)), "unknown field")
            for key in members:
                need(key in v, child(p, key), "missing field")
            return t(**{k: decode(v[k], child(p, k)) for k, decode in members.items()})
        return record
    raise TypeError(f"unsupported trusted schema {t!r}")

def parse_as(Model, raw, pointer=""):
    return plan(Model)(raw, pointer)
```

The error triple has the C++ diagnostic shape. In the repository, adapt it once to `ContractError(ErrorCode(error.code), error.detail, error.pointer)`. Keep semantic errors such as `unsupported_version`, `invalid_reference`, and `unauthorized_rebinding` in their owning readers. A valid 64-digit digest still needs verification against the referenced content. `MappingProxyType` is safe here because the decoder creates a fresh backing dictionary and recursively decodes every value into an immutable representation. Preserve the original JSON and bytes where canonical identity or legacy projection requires them. [Python diagnostic](/home/prologue/src/python/prologue/common/diagnostic.py:23) · [Canonical encoding](/home/prologue/src/python/prologue/common/io.py:160) · [Content-address verification](/home/prologue/src/python/prologue/host/libraries/release.py:58)

### Three runnable Python transformations

These examples run after the codec in the same module.

**1. An action declaration carries its row location.** The existing `_index` builds a pointer from the table and field name but omits the row ordinal. Its caller separately checks the role. The record combines the shape, identifier, and four accepted roles. Table-wide duplicate-ID detection still belongs to the index builder. [Index](/home/prologue/src/python/prologue/common/sglang_contract.py:60) · [Roles](/home/prologue/src/python/prologue/common/sglang_contract.py:112)

```python
@dataclass(frozen=True, slots=True, kw_only=True)
class Action:
    id: NonEmptyStr
    role: Literal["scheduler", "worker", "resource", "communication"]

def old_action_id(row):
    if type(row) is not dict or set(row) != {"id", "role"}:
        raise ValueError("invalid action")
    if not isinstance(row["id"], str) or not row["id"]:
        raise ValueError("invalid id")
    return row["id"]

raw = {"id": "dispatch", "role": "scheduler"}
assert old_action_id(raw) == parse_as(Action, raw).id

for schema, value, base, expected in (
    (tuple[Action, ...], [raw | {"a~/b": 0}], "/action_kinds", ("invalid_value", "/action_kinds/0/a~0~1b")),
    (frozenset[NonNegInt], [2, 2], "/ports", ("conflict", "/ports/1")),
    (Literal[1], True, "/version", ("invalid_value", "/version")),
    (StrictInt, 1 << 63, "/count", ("overflow", "/count")),
):
    try:
        parse_as(schema, value, base)
    except SchemaError as error:
        assert (error.code, error.pointer) == expected
    else:
        raise AssertionError("accepted invalid input")
```

**2. A scheduler selection has observable states.** The native callback starts with two unset flags. Selection distinguishes no batch, an empty synchronization batch, and a working batch. Retirement has its own ordinal. The example preserves all four selection states and keeps retirement independent. In production, retain scheduler identity, loop geometry, callback order, and `ContextVar` token restoration around this value. [Slot fields](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:54) · [Selection and retirement](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:93) · [Scope restoration](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:79)

```python
from dataclasses import replace
from typing import Protocol, Self, assert_never

@dataclass(frozen=True, slots=True, kw_only=True)
class Pending:
    kind: Literal["pending"]

@dataclass(frozen=True, slots=True, kw_only=True)
class NoBatch:
    kind: Literal["none"]

@dataclass(frozen=True, slots=True, kw_only=True)
class Batch:
    kind: Literal["batch"]
    empty_sync: bool

Selection = Pending | NoBatch | Batch
WireSelection = Annotated[Selection, Discriminator("kind")]

def old_label(has_batch, empty_sync):
    if has_batch is None:
        return "pending"
    return ("sync" if empty_sync else "work") if has_batch else "none"

def label(choice: Selection) -> str:
    match choice:
        case Pending(): return "pending"
        case NoBatch(): return "none"
        case Batch(empty_sync=empty): return "sync" if empty else "work"
    assert_never(choice)

class Selectable(Protocol):
    def selected(self, value: Selection) -> Self: ...

@dataclass(frozen=True, slots=True, kw_only=True)
class Slot:
    selection: Selection
    retired_slot: int | None = None

    def selected(self, value: Selection) -> Self:
        return replace(self, selection=value)

slot = Slot(selection=Pending(kind="pending"), retired_slot=2)
capability: Selectable = slot
new = capability.selected(parse_as(WireSelection, {"kind": "batch", "empty_sync": True}))
assert isinstance(new, Slot) and new.retired_slot == 2
assert label(new.selection) == old_label(True, True) == "sync"
assert label(slot.selection) == "pending"
```

`Protocol` is useful at the actual substitution point. `Self` says that an implementation returns its own type. No common implementation superclass is required. `assert_never` also gives a static checker a place to report a newly added alternative.

**3. Publication and hook cleanup preserve both failures.** In `LibraryStore.publish`, the writer locks, recovers, checks `expected`, checks whether the increment was already applied, and creates the journal. It hard-links the old release into the candidate, applies atomic file replacements, checks the candidate, and publishes `current.json`. Recovery then reads the selected release under the same lock. It deletes only an unselected candidate after checking journal ancestry. Unconditional `rmtree` would endanger a committed release. The small transformation below changes the failure reporting around that existing transaction. [Recovery predicates](/home/prologue/src/python/prologue/host/libraries/store.py:22) · [Lock and idempotence](/home/prologue/src/python/prologue/host/libraries/store.py:53) · [Journal and hard links](/home/prologue/src/python/prologue/host/libraries/store.py:69) · [Commit and recovery](/home/prologue/src/python/prologue/host/libraries/store.py:86)

```python
from contextlib import ExitStack, contextmanager

def old_stage(write, recover):
    try:
        return write()
    finally:
        recover()

@contextmanager
def recovering(recover):
    def finish(_kind, primary, _trace):
        try:
            recover()
        except Exception as secondary:
            if primary is None:
                raise
            raise BaseExceptionGroup("operation and recovery", [primary, secondary]) from None
        return False

    with ExitStack() as stack:
        stack.push(finish)
        yield

def new_stage(write, recover):
    with recovering(recover):
        return write()

def deny():
    raise ValueError("candidate rejected")

def busy():
    raise OSError("journal busy")

def check_cleanup():
    assert old_stage(lambda: 7, lambda: None) == new_stage(lambda: 7, lambda: None)
    seen = []
    try:
        new_stage(deny, busy)
    except* ValueError as group:
        seen.extend(str(e) for e in group.exceptions)
    except* OSError as group:
        seen.extend(str(e) for e in group.exceptions)
    assert sorted(seen) == ["candidate rejected", "journal busy"]

check_cleanup()
```

At the repository call site, enter `recovering(lambda: self.recover(LibraryRelease(self.root)))` where the current candidate `try` begins. Read the current release **when cleanup runs**. Keep the outer lock through cleanup, the existing journal for process-death recovery, and the commit as the final pointer replacement. Register ordinary scratch-directory cleanup immediately after creating private scratch storage. An `ExitStack` handles in-process unwinding; the journal handles a killed writer. For scoped ABI hooks the project already uses the right pattern: remove an inherited override with `delattr`, restore an existing instance attribute with `setattr`, and unwind in reverse order. For concurrent workers, let a `TaskGroup` join its children and handle typed failures with `except*` at the job boundary. `BaseExceptionGroup` in the example produces an `ExceptionGroup` for ordinary exceptions and also permits an interrupting primary exception to remain visible. [Scoped ABI hooks](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:113) · [Python exception groups](https://docs.python.org/3.11/library/exceptions.html#exception-groups)

## 4. Enforceable rules for builders and reviewers

The recurring failure mode is visible in the source. `TemplateReference::read` admits a combination that `validation.cpp` later rejects. The instantiation path tests for the target environment in two places. Python release projection catches four unrelated exception types and replaces their locations with one message. C++ and Python independently spell out the same receipt fields and lowercase digest requirement. Each check answers a real question. Leaving the original representation loose makes the next reviewer ask the question again. [Reference reader](/home/prologue/src/engine/core/templates/library.cpp:136) · [Endpoint check](/home/prologue/src/engine/core/templates/validation.cpp:25) · [Instantiation constructor](/home/prologue/src/engine/core/templates/instance.cpp:44) · [Target check](/home/prologue/src/engine/core/templates/instance.cpp:423) · [Projection catch](/home/prologue/src/python/prologue/host/libraries/release.py:25) · [Python receipts](/home/prologue/src/python/prologue/host/libraries/release.py:87) · [C++ receipts](/home/prologue/src/engine/core/templates/library.cpp:26)

| Rule | Review contract |
|---|---|
| **R-01 — Name the ingress.** | Each new external file, frame, plugin value, or publication format has one owner that decodes it. Reject raw `dict`, `StructuredValue`, or JSON propagation through a new domain kernel unless the value is deliberately opaque and the kernel never inspects it. |
| **R-02 — Close each record.** | Declare fields, presence, nullability, exact scalar kind, and discriminator together. Reject unknown or missing fields and `bool` in integer positions. Preserve duplicate-key detection in the byte decoder. |
| **R-03 — Preserve diagnostics.** | Use the existing code and an RFC 6901 pointer with the actual row ordinal. Reject raw key concatenation and catch-all rewrites that discard a known location. Treat observable pointer corrections as tested contract changes. |
| **R-04 — Make success carry evidence.** | A successful factory returns the type downstream code requires. Reject a second check for an identical, unchanged fact unless the caller can show an independent input, mutation, revision, or lifecycle transition. |
| **R-05 — Encode alternatives.** | Replace mutually dependent flags and optionals with named alternatives and exhaustive dispatch. Require the reviewer to identify an actual illegal combination. Preserve independent state dimensions. |
| **R-06 — Bind IDs to a domain and owner.** | Resolve external IDs once. Reject interchangeable scope/event/port/entry ordinals at internal interfaces and unchecked reuse of an ID from another graph. Check width before narrowing. |
| **R-07 — Prove arithmetic where operands meet.** | Reject signed overflow, unchecked narrowing, shifts outside their domain, and unchecked count-times-element-size arithmetic. A previously valid operand supplies no guarantee about a new sum or product. |
| **R-08 — Preserve identity and ordering.** | Keep raw bytes, canonical encoding, digest domains, sort order, duplicate policy, and legacy projection explicit. Cross-language golden fixtures must distinguish `true`, `1`, and `1.0` wherever identity or structural equality does. |
| **R-09 — Preserve authority and runtime facts.** | Keep certificate, resource ownership, pool generation, ABI capability, and target-environment checks at the operation introducing them. Reject an optimization that substitutes an identifier or cached parse result for current authority. |
| **R-10 — Give each borrow and side effect an owner.** | Frozen tables own spans. Locks own critical sections. Journals own crash recovery. Scoped hook installation registers its inverse. Reject a borrow from temporary storage, mutable sharing through hard links, or cleanup that can delete the selected release. |
| **R-11 — Keep the floor and import contract.** | Reject GCC 14-only APIs, Python 3.12-only syntax in shared modules, new runtime schema dependencies, and eager Torch imports. Test portable entry points in a fresh process and inspect import-time source edges independently. |
| **R-12 — Measure the abstraction.** | Prefer one concrete reader, sum, or typed table at an established seam. Reject a schema generator, recursive template framework, global registry, or blanket `noexcept` migration without a demonstrated caller and measured benefit. Preserve the build, header, binary, CTest, and startup budgets. |

**Mechanical triggers.** Run the following over the changed production paths. A hit starts a review of the owner and its callers. Reject the change when the author cannot identify the new fact being checked or the invariant established by the representation.

```text
rg -n 'StructuredValue|nlohmann::json|std::optional<|std::vector<std::vector|std::map<std::string' <changed-cpp>
rg -n 'std::unreachable|noexcept|static_cast<std::(u?int|size_t)|catch \(' <changed-cpp>
rg -n 'isinstance\(|type\(.+\) is (not )?int|except \(KeyError|\.get\("kind"|row\[' <changed-python>
rg -n '(^|[[:space:]])(from torch|import torch)|^type [A-Za-z_]' <changed-python>
```

Use an AST pass for cases text search misses. Follow module-level `if`, `try`, class bodies, and relative imports. Inspect function definitions separately for eagerly evaluated decorators, bases, defaults, and annotations. Detect identical field-set literals in multiple readers, multiple nullable flags consumed by the same conditional, an untyped mapping passed through several functions, and a broad exception handler around an entire projection. In C++, inspect `zip` over independently sized ranges, spans returned from owners that can move or reallocate, non-exhaustive visitors, and an `unreachable()` reachable from a wire enum.

**Decision procedure for an adversarial finding**

1. Record the smallest failing wire input or operation sequence, its public result, and the expected code and pointer. For publication, record which release a concurrent reader may observe.
2. Identify the first owner that has all the facts needed to distinguish success from failure. A byte decoder can detect duplicate fields. A template owner can resolve exports. A runtime invocation can verify its target.
3. Strengthen that owner’s result just enough to exclude the failure. If replacing the representation would add machinery without removing an invalid state or repeated work, fix the concrete operation.
4. Follow every caller and remove checks made redundant by the new proof. Preserve checks over fresh data. Keep existing wire writers, fixtures, digest inputs, and legacy readers in the comparison.
5. Add one regression at the owning boundary and one successful round trip where serialization is public. For a cross-language format, exercise the same malformed fixture in both readers. For a transaction, inject failure before and after the commit point.
6. Compare clean and incremental compile time, public-header dependencies, binary size, suite wall time, and fresh-process startup with the same toolchain and parallelism. Keep a more elaborate representation only when its correctness or measured cost justifies it.

## 5. Ranked rewrite map for Stage 2.5(b)

The ordering favors repeated checks removed and stronger invariants, discounted by compatibility, authorization, and lifecycle risk. Each row has an independently verifiable stopping point.

| Rank | Stage 2.5(b) change | Compatibility and stopping point |
|---|---|---|
| **1. Diagnostic cursor and closed records** | Reuse the existing `Result` and strict byte decoder. Share token escaping, field presence, exact scalar reads, and row ordinals. Start with one C++ record and its Python counterpart. `E/core/contracts/diagnostic.hpp:52`, `json.hpp:28`, `json.cpp:17`, `json.cpp:75`; `P/common/io.py:100`, `sglang_contract.py:50`, `sglang_contract.py:60`. | Pin unknown, missing, escaped, overflow, and duplicate fixtures. Keep byte limits, canonical numbers, domains, and raw identity. Keep IPC framing and disconnect behavior in `P/common/control_peer.py:20`. |
| **2. Template references and receipt rows** | Replace the three-field domain reference with resolved local/import/child-export alternatives. Parse receipts into closed records and then bind them to verified objects. `E/core/templates/library.hpp:29`, `library.cpp:26`, `library.cpp:136`, `validation.cpp:25`; `P/host/libraries/release.py:87`. | Keep the existing wire encoder, mapped-child exception, actual callee bounds, six receipt digests, and target-binding proof. Round-trip all legal endpoint shapes. |
| **3. Shared SGLang declaration** | Build immutable indexed action, port, signal, and payload rows. Reuse the existing declaration bytes and typed payload rule. C++ and Python consume identical positive and negative fixtures. `E/adapters/sglang/contract.hpp:12`, `contract.cpp:19`, `contract.cpp:76`, `contract.cpp:108`; `P/common/sglang_contract.py:79`, `:112`, `:124`, `:146`. | Preserve raw and shared digests, signal gate/direction, operation-specific payload agreements, and exact ABI/version errors. No generated schema toolchain is needed. |
| **4. Graph IDs and frozen adjacency** | Build on `WireIds`’ existing sorted resolution. Introduce domain IDs at the first ambiguous signature, then freeze one adjacency table used by reachability and interface traversal. `E/core/graph/wire_ids.hpp:15`, `:30`, `:38`; `reachability.cpp:10`; `E/core/templates/interface.cpp:162`, `:205`; `entries.cpp:95`, `:234`. | Preserve deterministic scope ordering, unique root, visible subset validation, cycle diagnostics, and output order. Measure allocations and traversal before expanding CSR to another table. |
| **5. Template validation, selection, and interfaces** | Bind frame dimensions to their definition once. Give selection rejection causes the fields they require and preserve the caller/path merge policy. Feed proved adjacency into interface comparison. `E/core/templates/validation.cpp:45`, `selection.cpp:281`, `selection.cpp:300`, `selection.cpp:712`, `interface.cpp:88`, `interface.cpp:210`. | Preserve guard proof, caller qualification, competition, empty-member branches, co-anchored endpoints, and ambiguity at a shared call. Selection still depends on the current arguments. |
| **6. Bindings, instantiation, and local imports** | Construct a bound invocation containing its environment, target resources, and resolved storage. Introduce a certified local import only after the existing checks. `E/core/templates/bindings.cpp:64`, `:80`, `:120`, `:338`; `instance.cpp:44`, `:353`, `:423`; `local.cpp:54`, `:130`, `:146`. | Preserve certificate checks, pool-generation agreement, state eligibility, external-storage completeness, and overflow on target-version addition. A successful source parse grants no target authority. |
| **7. Entry extraction and production** | Name scope/event/work/edge IDs in `ScopeCompilation`. Replace parallel positional outputs only where one record owns their shared cardinality. `E/core/templates/production.cpp:22`, `:145`, `:382`, `:586`, `:614`; `entries.cpp:101`, `:305`. | Retain observed interval uniqueness, exact evidence consumption, root ownership, and rejection of nonlocal member relations. Keep the compiler’s legitimate mutable working state private. |
| **8. Adapter templates, workers, actions, and serving ingress** | Parse environment/domain once, resolve worker sites and ports by their owner, and use a sum for the choice of serving timing source. `E/adapters/sglang/templates.cpp:181`, `:218`, `:378`; `workers.cpp:21`, `:36`, `:103`; `actions.cpp:35`, `:62`, `:145`. The serving entry in this checkout is `E/core/serving/sglang_session.cpp:50`, with controller and session construction at `:209` and `:211`. | Preserve worker equivalence, transport destination uniqueness, storage alias/version agreement, and exactly one timing source. Limit this stage to the ingress and binding seams. |
| **9. Python release, templates, increments, and store** | Replace broad projection exception translation with typed rows. Reuse `NativeRecording`’s existing protocol. Preserve the lock-managed transaction and improve dual-failure reporting. `P/host/libraries/release.py:25`, `:32`, `:58`, `:104`; `templates.py:142`, `:161`; `increment.py:16`, `:139`; `store.py:53`, `:74`, `:88`. | Preserve path confinement, legacy projection and strict equality, structure-before-cost ordering, post-publication coverage, stale-expected return, already-applied return, hard links, and reader pinning. Test interrupted publication against an old and a newly committed release. |
| **10. Worker and ABI lifecycle** | Keep worker entry resolution lazy. Replace the native slot flag combination with a named selection. Decode paging coordinates once on entry to the native resource adapter. Remove eager Torch imports at each affected module’s actual activation boundary. `P/workers/plugin.py:10`, `workers/registry.py:18`; `S/abi/registry.py:23`, `abi/hooks.py:113`, `abi/native_callbacks.py:54`; `S/shared/resources.py:29`, `:36`, `:45`, `shared/disaggregated_calls.py:5`. | Preserve revision/capability uniqueness, callback fail-closed behavior, inherited hook restoration, empty synchronization, retirement, and the protected-prefix inequality. A Torch-dependent class base also needs lazy construction or a lazily imported implementation module. |

**Reserve for Stages 3–6.** Keep new serving/scheduling algorithms, performance-model changes, new worker capabilities, additional revision support, and broad storage-layout conversions with the stage that owns their semantics and measurements. Stage 2.5(b) can strengthen the existing ingress without redesigning the native controller or changing the data required for fitting. Keep **MF-01 `src/shared/cost_families.json` frozen**. Its observed raw SHA-256 was `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`. The build embeds that catalog, so a formatting-only rewrite would still change the source bytes. [Catalog embedding](/home/prologue/src/engine/CMakeLists.txt:6) · [Serving session](/home/prologue/src/engine/core/serving/sglang_session.cpp:209) · [Structure and cost publication](/home/prologue/src/python/prologue/host/libraries/increment.py:139)

## Toolchain and verification boundary

| Gate | Acceptance criterion |
|---|---|
| Native compiler and link | In the pinned AArch64 image, verify `g++ -dumpfullversion` reports `13.3.0`. Configure a clean Release build with testing, `-DCMAKE_CXX_FLAGS=-Werror`, and exported compile commands. Verify production C++ commands contain `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`; verify the executable link uses `-static`. Compile, link, and run all three examples there. Inspect both shipping ELFs with `file` and `readelf -h -l -d`; require AArch64 and no dynamic interpreter or `NEEDED` libraries. [Compile and link flags](/home/prologue/src/engine/CMakeLists.txt:95) |
| Header and full-translation-unit isolation | Build `stage1_header_check` and both Stage 2 consumers. Retain the individual standalone-header and clean-source `-H -fsyntax-only` checks. Treat any warning, `nlohmann/`, or `core/legacy/` exposure in the audited include trees as failure. Compare clean and incremental build times and executable sizes to the same-toolchain baseline. [Header audit](/home/prologue/src/engine/tests/header_audit.cmake:11) · [Full source audit](/home/prologue/src/engine/tests/header_audit.cmake:25) · [Consumer targets](/home/prologue/src/engine/CMakeLists.txt:167) |
| Regression and CLI time | On the same already-built Release tree, require successful `ctest --test-dir "$build_dir" --output-on-failure --parallel 5` in **<2.0 seconds** wall time and `prologue-cli self-check --build-dir "$build_dir"` in **<5.0 seconds** wall time. Self-check must find exactly one registration for each of `stage1_codec_digest`, `stage1_graph_trace`, `stage1_native_runner`, `stage2_template_closure`, and `stage2_sglang_contract`. Record actual wall times and the runner. [Suite registration check and invocation](/home/prologue/src/python/prologue/host/cli/self_check.py:8) |
| Python floor and imports | Run the codec and all three Python examples unmodified under 3.11.15 and 3.12.3. Cover unknown/missing fields, `True` versus `1`, signed limits, enum/tag rejection, duplicate set index, escaped nested keys, immutable mappings, and paired cleanup failures. Run `ruff check --no-cache src/python`. Check the eager import graph for cycles and source-level Torch imports. In clean processes, import common, host CLI, verification, and worker-plugin entry points and assert that `torch` and `torch.*` are absent from `sys.modules`. |
| Contract parity and recovery | Run the same valid and malformed fixtures through C++ and Python. Compare public codes, pointers, canonical bytes, content IDs, ordering, legacy projection, and accepted identities. Exercise stale expected release, duplicate increment, failure before pointer replacement, failure after replacement, and cleanup failure. Verify the release actually visible to a reader. |

**Observed in this read-only study.** Ruff passed on `src/python`. An AST scan of 232 Python modules found 820 explicit eager project-import edges and no cycle in those edges. It found 18 modules with module-scope Torch imports. A fresh Python 3.10 process imported the four portable entry points without loading Torch. The existing `prologue` and `prologue_local_graphs` binaries identify as static AArch64 ELFs, and the existing `prologue` binary’s compiler comment identifies GCC 13.3.0. The endpoint example passed warning-as-error syntax checking on host GCC 10.3.1 in C++20 mode. Codec behavior probes passed on Python 3.10.2 using a `StrEnum` compatibility stand-in, and Ruff accepted the Python 3.11 syntax probes.

**Pending verification.** The local 3.11 interpreter requires a newer system `libm`, and the host compiler is GCC 10.3.1. Exact-floor example execution, a fresh pinned static build, header-audit execution, CTest, and self-check timings remain unverified. No files were changed.