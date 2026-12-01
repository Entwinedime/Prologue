# Stage 2.5(a) · Phase 1 · Modern C++23 and Python engineering for Prologue

## 0. Executive thesis and toolchain gates

**Parse at the boundary, prove in the types, compute in an invariant core.** Parsing succeeds by producing the form the next operation needs. A declared event becomes a resolved event ID, a template expression becomes a retained expression tree, and a publication becomes an address-verified release. Each proof belongs to a specific owner and lifetime. Arithmetic on new values, authorization against live resources, and ABI identity after a module replacement still require checks where those facts become available. Prologue already has pieces of this design in `Result<T>`, `WireIds`, `Expression`, and the ABI verifier. [diagnostic.hpp:52](/home/prologue/src/engine/core/contracts/diagnostic.hpp:52), [wire_ids.hpp:13](/home/prologue/src/engine/core/graph/wire_ids.hpp:13), [expression.hpp:21](/home/prologue/src/engine/core/contracts/expression.hpp:21), [native_patch.py:108](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:108)

The study covers all 31 tracked files in the clean GIPSim checkout at `2ea30518f868affa991b15ede594cc8954aea4fc`. Prologue’s `HEAD` was `f201084f3a7b192400c4d9ccda715006491735f3`, with Stage 2 changes in the working tree. The source anchors and line counts describe the observed working files. The Stage 2 build receipt describes a separate, reproducible artifact baseline. [Stage 2 build receipt:3](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:3)

### Feature gate table

| Gate | Feature | Ruling and evidence |
| --- | --- | --- |
| **Approved and verified** | C++ concepts, `requires`, `consteval`, `std::source_location`, `<=>`, `std::variant`, `std::span`, `0uz` | Supported on the modeling image’s GCC 13.3.0 and libstdc++ 13. Use ordinary ref-qualified members for borrowed access. `0uz` has type `std::size_t`. [GCC C++ status](https://gcc.gnu.org/projects/cxx-status.html), [GIPSim log.hpp:74](/tmp/gipsim-study/include/common/log.hpp:74), [GIPSim input.hpp:75](/tmp/gipsim-study/include/gipsim/input.hpp:75) |
| **Approved and verified** | `std::expected<T, E>` with `and_then`, `transform`, `transform_error`, and `or_else` | All four instantiated on the pinned toolchain. The monadic API requires `__cpp_lib_expected >= 202211L` and entered libstdc++ in 13.1. Use Prologue’s existing `Result<T>`. [GCC 13 release notes](https://gcc.gnu.org/gcc-13/changes.html#libstdcxx), [diagnostic.hpp:52](/home/prologue/src/engine/core/contracts/diagnostic.hpp:52) |
| **Approved and verified** | `views::iota`, `views::transform`, `views::enumerate`, `views::zip`, and `ranges::fold_left` | The 13.3 probe instantiated enumerate, zip, and fold. The respective library gates are `202302L`, `202110L`, and `202207L`. Enumerate yields a range difference type. Zip stops at the shortest input. A fold’s seed determines the initial accumulator type. [libstdc++ implementation status](https://gcc.gnu.org/onlinedocs/libstdc++/manual/status.html), [GIPSim gipsim.cpp:99](/tmp/gipsim-study/src/gipsim.cpp:99), [GIPSim o3.hpp:39](/tmp/gipsim-study/include/modules/cpu/o3.hpp:39), [GIPSim o3.hpp:54](/tmp/gipsim-study/include/modules/cpu/o3.hpp:54) |
| **Approved with a proof obligation** | `std::unreachable()`, `noexcept`, and branch hints | `std::unreachable()` is available and reaching it is undefined behavior. Require a local proof independent of request contents. Use `noexcept` for operations whose preconditions and call chain justify it. Branch hints need evidence in representative hot code. [libstdc++ implementation status](https://gcc.gnu.org/onlinedocs/libstdc++/manual/status.html), [GIPSim pointer.hpp:24](/tmp/gipsim-study/include/common/pointer.hpp:24), [GIPSim gipsim.cpp:230](/tmp/gipsim-study/src/gipsim.cpp:230) |
| **Approved with a measurement gate** | Scalar `std::format` and `std::format_string` | Basic formatting works on 13.3. Compile the formatters actually used. In paired, unstripped static AArch64 probes that printed the same integer, `printf` produced 639,768 bytes and `std::format` plus `fputs` produced 2,161,016 bytes. This measures isolated first-use cost under identical link conditions. Measure the marginal change in both Prologue ELFs before expanding its use. [GCC 13 release notes](https://gcc.gnu.org/gcc-13/changes.html#libstdcxx), [GIPSim log.hpp:74](/tmp/gipsim-study/include/common/log.hpp:74) |
| **Banned on the pinned C++ baseline** | Explicit object parameters, also called deducing `this` | GCC 14 adds the language feature. Use ordinary overloads or a small helper on GCC 13.3. [GCC 14 release notes](https://gcc.gnu.org/gcc-14/changes.html), [json.hpp:186](/home/prologue/src/engine/core/contracts/json.hpp:186) |
| **Banned on the pinned C++ baseline** | `<print>`, `std::print`, `std::println`, `std::ranges::to` | The header and the range conversion facility were absent in the 13.3 probe. Both enter libstdc++ in 14.1. Container range constructors and related members have a separate 15.1 implementation gate. Use reserved loops or compatible iterator constructors to materialize ranges. [libstdc++ implementation status](https://gcc.gnu.org/onlinedocs/libstdc++/manual/status.html), [GIPSim gipsim.cpp:66](/tmp/gipsim-study/src/gipsim.cpp:66), [GIPSim input.hpp:75](/tmp/gipsim-study/include/gipsim/input.hpp:75) |
| **Banned on the pinned C++ baseline** | `std::format("{}", some_view)` using standard range formatters | The O3 detailed statistics path uses standard range formatting. Libstdc++ implements it partially in 15.1 and completes it in 15.2. A compiler upgrade to GCC 14 alone does not cover this path. [libstdc++ implementation status](https://gcc.gnu.org/onlinedocs/libstdc++/manual/status.html), [GIPSim o3.hpp:43](/tmp/gipsim-study/include/modules/cpu/o3.hpp:43) |
| **Approved and verified** | Python frozen slotted keyword-only dataclasses, `Annotated`, `Literal`, `StrEnum`, `Protocol`, `Self`, `assert_never`, `ExitStack`, `ExceptionGroup`, and `except*` | The reference codec and examples ran on the collector image’s Python 3.11.15 and the modeling image’s Python 3.12.3. SGLang and Control use the Python 3.11 image family. The receipt verifies the Collector and Control installations. [Python 3.11 typing](https://docs.python.org/3.11/library/typing.html), [Python 3.11 release notes](https://docs.python.org/3.11/whatsnew/3.11.html), [SGLang base Dockerfile:4](/home/prologue/docker/images/base/sglang/Dockerfile:4), [build receipt:57](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:57) |
| **Requires an explicit compatibility change** | Making Python 3.11 syntax and APIs mandatory in production | Workspace and collector metadata still advertise `>=3.10`, Ruff targets `py310`, and CTest discovers 3.10. The receipt includes an openEuler Python 3.10.2 smoke. Move the supported floor, lint target, test discovery, and deployment smoke together before importing 3.11-only code through those entry points. [pyproject.toml:8](/home/prologue/pyproject.toml:8), [pyproject.toml:28](/home/prologue/pyproject.toml:28), [collector pyproject.toml:8](/home/prologue/docker/images/sglang/pyproject.toml:8), [engine CMakeLists.txt:134](/home/prologue/src/engine/CMakeLists.txt:134), [build receipt:61](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:61) |
| **Banned in the Python core** | PEP 695 `type Alias = …`, `class Model[T]`, `def f[T]`, external runtime schema packages, and eager Torch or SDK imports in host/common | Use ordinary alias assignments, `TypeVar`, and the standard library. Native dependencies stay behind integration entry points. [Python 3.12 release notes](https://docs.python.org/3.12/whatsnew/3.12.html#pep-695-type-parameter-syntax), [build receipt:65](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:65) |

The native release contract is AArch64 `-static -pthread`, C++23, and `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`. I rechecked the SHA-256 and program headers of the existing 6,226,280-byte `prologue` and 4,873,304-byte `prologue_local_graphs`. Both matched the receipt and had no dynamic interpreter or dynamic program segment. The receipt measured 1.851 s for five parallel CTests and 2.512 s for the installed self-check. Use `<2.0 s` and `<5.0 s` as acceptance gates under comparable conditions. Those timings belong to the receipt. [root CMakeLists.txt:4](/home/prologue/CMakeLists.txt:4), [engine CMakeLists.txt:97](/home/prologue/src/engine/CMakeLists.txt:97), [build receipt:7](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7), [build receipt:31](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:31)

## 1. GIPSim source study

### Complete inventory

The checkout comprises 4,551 lines by `wc -l`. The inventory includes the formatting and ignore files. The formatting script’s final line has no terminating newline.

| File | LOC | Role and source evidence |
| --- | ---: | --- |
| `.clang-format` | 288 | C++ layout configuration with a 160-column limit. [.clang-format:128](/tmp/gipsim-study/.clang-format:128) |
| `.cmake-format` | 241 | CMake layout configuration with a 120-column limit. [.cmake-format:28](/tmp/gipsim-study/.cmake-format:28) |
| `.gitignore` | 8 | Local artifact exclusions, including `build`. [.gitignore:7](/tmp/gipsim-study/.gitignore:7) |
| `CMakeLists.txt` | 26 | C++23 executable variants share one translation unit and select detailed statistics through a definition. The build links `nlohmann_json`. [CMakeLists.txt:7](/tmp/gipsim-study/CMakeLists.txt:7), [CMakeLists.txt:15](/tmp/gipsim-study/CMakeLists.txt:15) |
| `format.sh` | 16 | Formatter driver contains paths from an earlier layout, including `source` and `gipsim_executable`. [format.sh:5](/tmp/gipsim-study/format.sh:5) |
| `include/common/align.hpp` | 15 | A constrained `alignas` wrapper for inheritable class types. [align.hpp:9](/tmp/gipsim-study/include/common/align.hpp:9) |
| `include/common/argument_parser.hpp` | 148 | Typed descriptors, deduction guides, and a registration fold produce a dynamic JSON argument object. [argument_parser.hpp:28](/tmp/gipsim-study/include/common/argument_parser.hpp:28), [argument_parser.hpp:80](/tmp/gipsim-study/include/common/argument_parser.hpp:80) |
| `include/common/circular_queue.hpp` | 128 | Stateful ring storage with const-aware iterators and front/back position management. [circular_queue.hpp:20](/tmp/gipsim-study/include/common/circular_queue.hpp:20), [circular_queue.hpp:97](/tmp/gipsim-study/include/common/circular_queue.hpp:97) |
| `include/common/file.hpp` | 220 | POSIX mapped files with typed views and chunked writing. [file.hpp:68](/tmp/gipsim-study/include/common/file.hpp:68), [file.hpp:164](/tmp/gipsim-study/include/common/file.hpp:164) |
| `include/common/ir.hpp` | 212 | Trailing micro-op payloads, slab allocation, and content deduplication. [ir.hpp:51](/tmp/gipsim-study/include/common/ir.hpp:51), [ir.hpp:109](/tmp/gipsim-study/include/common/ir.hpp:109) |
| `include/common/literal.hpp` | 14 | `_c` and `_u64` convert numeric literals to existing integer aliases. [literal.hpp:9](/tmp/gipsim-study/include/common/literal.hpp:9) |
| `include/common/log.hpp` | 181 | Located compile-time format strings, level selection, and a terminating fatal path. [log.hpp:74](/tmp/gipsim-study/include/common/log.hpp:74), [log.hpp:100](/tmp/gipsim-study/include/common/log.hpp:100) |
| `include/common/moment_accumulator.hpp` | 199 | Integral and floating specializations expose moments by compile-time order. [moment_accumulator.hpp:16](/tmp/gipsim-study/include/common/moment_accumulator.hpp:16), [moment_accumulator.hpp:104](/tmp/gipsim-study/include/common/moment_accumulator.hpp:104) |
| `include/common/pointer.hpp` | 39 | Typed byte offsets, pointer differences, and power-of-two alignment. [pointer.hpp:10](/tmp/gipsim-study/include/common/pointer.hpp:10), [pointer.hpp:24](/tmp/gipsim-study/include/common/pointer.hpp:24) |
| `include/common/types.hpp` | 16 | Shared integer representations for addresses, registers, and cycles. [types.hpp:8](/tmp/gipsim-study/include/common/types.hpp:8) |
| `include/gipsim/input.hpp` | 90 | Owns trace mappings, relocates IR offsets, and constructs the per-core reader vector. [input.hpp:40](/tmp/gipsim-study/include/gipsim/input.hpp:40), [input.hpp:56](/tmp/gipsim-study/include/gipsim/input.hpp:56) |
| `include/gipsim/trace.hpp` | 83 | A checkpoint-bounded cursor reads instruction and operand streams. [trace.hpp:15](/tmp/gipsim-study/include/gipsim/trace.hpp:15), [trace.hpp:31](/tmp/gipsim-study/include/gipsim/trace.hpp:31) |
| `include/interface/module.hpp` | 108 | Virtual module selection through a registry coexists with a concept-constrained core type. [module.hpp:30](/tmp/gipsim-study/include/interface/module.hpp:30), [module.hpp:70](/tmp/gipsim-study/include/interface/module.hpp:70) |
| `include/interface/simulation_unit.hpp` | 137 | Composes module instances and initializes or aggregates per-unit statistics. [simulation_unit.hpp:16](/tmp/gipsim-study/include/interface/simulation_unit.hpp:16), [simulation_unit.hpp:44](/tmp/gipsim-study/include/interface/simulation_unit.hpp:44) |
| `include/interface/stats.hpp` | 78 | Detailed-build statistics interface and dynamic factory registration. [stats.hpp:27](/tmp/gipsim-study/include/interface/stats.hpp:27), [stats.hpp:62](/tmp/gipsim-study/include/interface/stats.hpp:62) |
| `include/interface/stats_collector.hpp` | 45 | Mutex-protected process-global statistics collection. [stats_collector.hpp:15](/tmp/gipsim-study/include/interface/stats_collector.hpp:15), [stats_collector.hpp:38](/tmp/gipsim-study/include/interface/stats_collector.hpp:38) |
| `include/interface/trace.hpp` | 32 | `trace_like` constrains the cursor operations and value types a core can instantiate against. [trace.hpp:12](/tmp/gipsim-study/include/interface/trace.hpp:12) |
| `include/modules/branch_predictor/branch_predictor.hpp` | 62 | Runtime prediction/update interface and shared branch data. [branch_predictor.hpp:10](/tmp/gipsim-study/include/modules/branch_predictor/branch_predictor.hpp:10) |
| `include/modules/branch_predictor/ideal_predictor.hpp` | 101 | Oracle-style predictor with optional statistics. [ideal_predictor.hpp:47](/tmp/gipsim-study/include/modules/branch_predictor/ideal_predictor.hpp:47) |
| `include/modules/branch_predictor/tournament_predictor.hpp` | 413 | Packed, saturating predictor state and return-address handling behind virtual dispatch. [tournament_predictor.hpp:60](/tmp/gipsim-study/include/modules/branch_predictor/tournament_predictor.hpp:60), [tournament_predictor.hpp:252](/tmp/gipsim-study/include/modules/branch_predictor/tournament_predictor.hpp:252) |
| `include/modules/cpu/o3.hpp` | 700 | O3 configuration, scheduling, dependency tracking, and statistics. [o3.hpp:38](/tmp/gipsim-study/include/modules/cpu/o3.hpp:38), [o3.hpp:112](/tmp/gipsim-study/include/modules/cpu/o3.hpp:112), [o3.hpp:643](/tmp/gipsim-study/include/modules/cpu/o3.hpp:643) |
| `include/modules/cpu/super_scalar.hpp` | 254 | Alternate CPU implementation with an `O3` class. The executable includes `o3.hpp`. [super_scalar.hpp:16](/tmp/gipsim-study/include/modules/cpu/super_scalar.hpp:16), [super_scalar.hpp:147](/tmp/gipsim-study/include/modules/cpu/super_scalar.hpp:147), [gipsim.cpp:8](/tmp/gipsim-study/src/gipsim.cpp:8) |
| `include/modules/memory/lru_cache.hpp` | 306 | Const cache geometry, contiguous entries, pointer-linked ways, and mutable simulated state. [lru_cache.hpp:66](/tmp/gipsim-study/include/modules/memory/lru_cache.hpp:66), [lru_cache.hpp:278](/tmp/gipsim-study/include/modules/memory/lru_cache.hpp:278) |
| `include/modules/memory/main_memory.hpp` | 111 | Simple configured latency at the memory-module boundary. [main_memory.hpp:53](/tmp/gipsim-study/include/modules/memory/main_memory.hpp:53) |
| `include/modules/memory/memory.hpp` | 18 | Abstract load/store interface. [memory.hpp:9](/tmp/gipsim-study/include/modules/memory/memory.hpp:9) |
| `src/gipsim.cpp` | 262 | CLI, checkpoint decomposition, worker scheduling, and result aggregation. [gipsim.cpp:59](/tmp/gipsim-study/src/gipsim.cpp:59), [gipsim.cpp:99](/tmp/gipsim-study/src/gipsim.cpp:99), [gipsim.cpp:174](/tmp/gipsim-study/src/gipsim.cpp:174), [gipsim.cpp:211](/tmp/gipsim-study/src/gipsim.cpp:211) |

### Construction, interfaces, and layout

**Carry forward local construction and bounded lifetimes.** O3 derives a temporary port dictionary inside an immediately invoked lambda and uses it to build the final `const` operation-class vector. Its accumulator seeds explicitly use `size_t`. The constructor variants duplicate the derivation, and the stateful transform increments an eight-bit port offset from a wider input. For Prologue, use a named builder when both constructors need it, accumulate in a checked wide type, and narrow once after proving the range. A reserved loop makes sequential prefix construction and allocation behavior explicit. Keep a view pipeline when the transformation is stateless and its iteration count and ownership are easy to read. [o3.hpp:112](/tmp/gipsim-study/include/modules/cpu/o3.hpp:112), [o3.hpp:129](/tmp/gipsim-study/include/modules/cpu/o3.hpp:129), [o3.hpp:153](/tmp/gipsim-study/include/modules/cpu/o3.hpp:153), [o3.hpp:682](/tmp/gipsim-study/include/modules/cpu/o3.hpp:682)

`TraceFiles` constructs its mapping before it relocates IR references and initializes the `const` per-core vector. `ir_span` itself is public and rebindable, and its elements are pointers to const micro-ops. The relocation mutates the private mapping. The directory count also assumes numbering from zero through `count - 1`. Adapt this pattern by proving file extent, offset arithmetic, alignment and directory identity before exposing borrowed views. `LruCache` provides a second useful distinction. Its geometry is fixed, while its constructor body fills the entries, links their addresses and assigns the header vector. Stable backing storage is an invariant of those links. Validate shift widths, cardinality and products before allocation and make movement invalidation explicit. Const-by-construction means the caller receives a complete object. A checked factory with local mutable scratch achieves that even when a constructor initializer would obscure the algorithm. [input.hpp:49](/tmp/gipsim-study/include/gipsim/input.hpp:49), [input.hpp:56](/tmp/gipsim-study/include/gipsim/input.hpp:56), [file.hpp:164](/tmp/gipsim-study/include/common/file.hpp:164), [lru_cache.hpp:66](/tmp/gipsim-study/include/modules/memory/lru_cache.hpp:66)

**Use compile-time constraints for static capabilities.** `trace_like` checks that a cursor provides the expressions and value types the simulation kernel needs. The moment accumulator selects integral or compensated floating arithmetic and only exposes statistics supported by `MaxOrder`. These are good models for constraining internal readers and algorithms. Concepts establish interface shape. Extent safety, overflow, empty samples and the correctness of a device report still need domain proofs. GIPSim also deliberately uses virtual dispatch for configured modules, predictors and memory. A runtime registry with a narrow interface is appropriate where the implementation is chosen by deployment or an external protocol. [interface/trace.hpp:12](/tmp/gipsim-study/include/interface/trace.hpp:12), [moment_accumulator.hpp:16](/tmp/gipsim-study/include/common/moment_accumulator.hpp:16), [moment_accumulator.hpp:47](/tmp/gipsim-study/include/common/moment_accumulator.hpp:47), [moment_accumulator.hpp:104](/tmp/gipsim-study/include/common/moment_accumulator.hpp:104), [module.hpp:30](/tmp/gipsim-study/include/interface/module.hpp:30), [memory.hpp:9](/tmp/gipsim-study/include/modules/memory/memory.hpp:9)

**Transfer contiguous ownership before considering custom arenas.** `MicroOp` places three byte arrays behind a compact header and exposes them as `span<const uint8_t>` without per-array allocation. `IrBuilder` stages and deduplicates instructions into slabs. Its eight-bit offsets, alignment arithmetic, placement construction, and static state with explicit initialization and finalization impose obligations that its range constraints cannot prove. Prologue already has a simpler starting point in `EventAdjacency`. Reuse that two-vector CSR layout for reachability, where the current nested vectors require separate row storage. Resolve wire strings or external integer IDs once when their ownership and semantics permit. Keep sorted maps where ordering defines canonical bytes or keys are inherently sparse. Use scoped arenas only after allocation measurements identify a remaining problem. [ir.hpp:43](/tmp/gipsim-study/include/common/ir.hpp:43), [ir.hpp:94](/tmp/gipsim-study/include/common/ir.hpp:94), [ir.hpp:109](/tmp/gipsim-study/include/common/ir.hpp:109), [ir.hpp:165](/tmp/gipsim-study/include/common/ir.hpp:165), [pointer.hpp:10](/tmp/gipsim-study/include/common/pointer.hpp:10), [dependency_order.hpp:13](/home/prologue/src/engine/core/graph/dependency_order.hpp:13), [reachability.cpp:10](/home/prologue/src/engine/core/graph/reachability.cpp:10), [json.hpp:36](/home/prologue/src/engine/core/contracts/json.hpp:36)

**Adopt checked ergonomics selectively.** GIPSim’s `consteval` format wrapper captures the caller’s `source_location`, and its CLI descriptors combine CTAD and a registration fold. Borrow the concise descriptor pattern for a repeated record family, with precise errors and owning typed output. `_c` makes a unit legible, while an integer alias still permits cross-domain arithmetic and representation mistakes. `0uz` is useful for a size-valued range bound. `noexcept` fits proven, allocation-free view access. For zip-based merges, prove equal cardinality wherever truncation would discard data. Keep diagnostic formatting lightweight at wide include surfaces, and prefer a named operation over a range chain whose state, lifetime, or conversion rules require reconstruction by the reader. [log.hpp:74](/tmp/gipsim-study/include/common/log.hpp:74), [argument_parser.hpp:80](/tmp/gipsim-study/include/common/argument_parser.hpp:80), [literal.hpp:9](/tmp/gipsim-study/include/common/literal.hpp:9), [input.hpp:75](/tmp/gipsim-study/include/gipsim/input.hpp:75), [o3.hpp:54](/tmp/gipsim-study/include/modules/cpu/o3.hpp:54), [gipsim.cpp:211](/tmp/gipsim-study/src/gipsim.cpp:211)

**Reject batch-process failure semantics for resident requests.** GIPSim’s fatal logger flushes and aborts. Its mapped-file and parser paths use that mechanism, and detailed statistics and IR expose process-global state. Prologue should return a stable diagnostic to the failing caller and give mutable state a session, release, or worker owner. A shared immutable registry with a defined initialization boundary can be appropriate. A mutex protects a map’s mutation and leaves ownership, isolation, and lifecycle to the application. [log.hpp:100](/tmp/gipsim-study/include/common/log.hpp:100), [file.hpp:67](/tmp/gipsim-study/include/common/file.hpp:67), [argument_parser.hpp:96](/tmp/gipsim-study/include/common/argument_parser.hpp:96), [stats_collector.hpp:32](/tmp/gipsim-study/include/interface/stats_collector.hpp:32), [ir.hpp:139](/tmp/gipsim-study/include/common/ir.hpp:139), [diagnostic.hpp:35](/home/prologue/src/engine/core/contracts/diagnostic.hpp:35)

## 2. Two-zone C++23 architecture

### Zone 1 · Decode, resolve, and qualify

1. **Own the wire document.** Use `JsonDocument` for syntax, representation and budget checks. Handle closed keys, required versus nullable values, exact numeric types, and version dispatch at the schema boundary. Keep field pointers in RFC 6901 form. The JSON implementation already escapes `~` and `/`. The general `require_fields` helper appends a raw field name, so route both through one token-escaping implementation. Preserve canonical encoding and digest preimages. [json.cpp:17](/home/prologue/src/engine/core/contracts/json.cpp:17), [json.cpp:288](/home/prologue/src/engine/core/contracts/json.cpp:288), [json.hpp:27](/home/prologue/src/engine/core/contracts/json.hpp:27), [json.hpp:190](/home/prologue/src/engine/core/contracts/json.hpp:190), [RFC 6901 §3](https://www.rfc-editor.org/rfc/rfc6901.html#section-3)
2. **Return existing `Result<T>` values.** Let small field readers distinguish missing, wrong type, out-of-range, and conflicting values. Use `and_then` for a dependent operation that can fail, `transform` for a total conversion, and `transform_error` to add context once. Small closed-field lists and explicit row factories suffice. Resolve references and qualify relationships alongside the tables that own them. Make a successful factory the normal path to a valid domain value. During migration, translate known legacy `DiagnosticError` cases at one compatibility seam and preserve their code, pointer, and detail. [diagnostic.hpp:35](/home/prologue/src/engine/core/contracts/diagnostic.hpp:35), [json.hpp:95](/home/prologue/src/engine/core/contracts/json.hpp:95), [json.hpp:161](/home/prologue/src/engine/core/contracts/json.hpp:161), [wire_ids.hpp:13](/home/prologue/src/engine/core/graph/wire_ids.hpp:13)
3. **Prove numbers at the right time.** `CheckedInt64` is a checked extraction and arithmetic facility. Domain types such as `PositiveRepeat` or `NonNegativeDuration` retain predicate proofs. Check every new product, sum, subtraction, or narrowing whose operands do not imply representability. A valid positive repeat and a valid duration can still overflow when multiplied. Expected data failures return a diagnostic. Allocator and system failures have their own containment at the request owner. [checked_duration.hpp:10](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10), [graph.cpp:120](/home/prologue/src/engine/core/graph/graph.cpp:120), [graph.cpp:733](/home/prologue/src/engine/core/graph/graph.cpp:733)
4. **Keep borrows inside a proven lifetime.** Keep the existing deleted rvalue `root_view` overloads and delete rvalue lvalue-borrowing member access for new owners. This rejects direct temporary-owner mistakes at compile time. Return owning values from wire parsers and keep raw spans out of result types, asynchronous captures, and stored callbacks. A span obtained from an lvalue can still outlive that lvalue, so pair these API rules with owner-scoped review and lifetime tests. Move, replacement, and mutation of backing storage need explicit invalidation semantics. [json.hpp:172](/home/prologue/src/engine/core/contracts/json.hpp:172), [dependency_order.hpp:29](/home/prologue/src/engine/core/graph/dependency_order.hpp:29), [GIPSim trace.hpp:25](/tmp/gipsim-study/include/gipsim/trace.hpp:25)

### Zone 2 · Compute on constructed-valid values

- Use `std::variant` and an exhaustive `std::visit` overload set when each alternative owns different data. Preserve wire representations in the codecs. Keep independent optional fields independent. Declare a `noexcept` operation only when its entire implementation warrants it, including any visitor and variant invariant. [library.hpp:29](/home/prologue/src/engine/core/templates/library.hpp:29), [library.cpp:136](/home/prologue/src/engine/core/templates/library.cpp:136), [validation.cpp:25](/home/prologue/src/engine/core/templates/validation.cpp:25)
- Resolve external IDs to `Id<Tag, Rep>` and use `IndexedTable<Id, T>` for dense internal tables. A tag distinguishes domains. A private constructor and a resolver establish range. The owner establishes table membership. Two graph instances can issue the same ordinal and tag, so confine those IDs to their graph when passing them across owners would otherwise be possible. Check capacity, reserved sentinels, and signed-to-unsigned conversion before use. Add hashing where keyed access exists and keep serialization on the explicit wire identity. [wire_ids.hpp:13](/home/prologue/src/engine/core/graph/wire_ids.hpp:13), [graph.cpp:112](/home/prologue/src/engine/core/graph/graph.cpp:112), [graph.cpp:543](/home/prologue/src/engine/core/graph/graph.cpp:543)
- Build CSR from resolved endpoints, validate its structure during construction, and expose rows as lvalue-borrowed `span<const EventId>`. Place the DAG proof at qualification. Deduplicate and order edges according to the existing semantics, including deterministic ordering for ready events. Keep phase-dependent checks when a transformation changes the graph, and keep authorization checks at live rebinding. Use a `Result` for genuinely fallible computations and avoid explicit throws or repeated proofs of unchanged input in the invariant core. [dependency_order.hpp:13](/home/prologue/src/engine/core/graph/dependency_order.hpp:13), [dependency_order.hpp:40](/home/prologue/src/engine/core/graph/dependency_order.hpp:40), [projection.cpp:462](/home/prologue/src/engine/core/graph/projection.cpp:462), [bindings.cpp:120](/home/prologue/src/engine/core/templates/bindings.cpp:120)

### C++ example 1 · Parse a positive repeat once

The before path reproduces the extraction and repeated positivity check in the graph reader and duration helper. The after path moves the positivity proof into a value and retains checked multiplication. Its scalar variant is a small stand-in for the actual `StructuredValue` alternatives. A production field reader would supply the row’s full pointer, including any array index. [graph.cpp:120](/home/prologue/src/engine/core/graph/graph.cpp:120), [graph.cpp:748](/home/prologue/src/engine/core/graph/graph.cpp:748), [checked_duration.hpp:24](/home/prologue/src/engine/core/contracts/checked_duration.hpp:24), [json.hpp:36](/home/prologue/src/engine/core/contracts/json.hpp:36), [GIPSim o3.hpp:112](/tmp/gipsim-study/include/modules/cpu/o3.hpp:112)

```cpp
#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include "core/contracts/checked_duration.hpp"

using namespace prologue;
using Scalar = std::variant<std::int64_t, bool>;

std::int64_t before(const Scalar& value, std::int64_t ns) {
    return repeated_duration(require_repeat(std::get<std::int64_t>(value)), ns);
}

class PositiveRepeat {
public:
    static Result<PositiveRepeat> make(std::int64_t count) {
        if (count < 1)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "repeat must be positive"});
        return PositiveRepeat(count);
    }

    std::int64_t value() const noexcept { return count_; }

private:
    explicit PositiveRepeat(std::int64_t count) noexcept : count_(count) {}
    std::int64_t count_;
};

Result<std::int64_t> integer(const Scalar& raw) {
    if (const auto* value = std::get_if<std::int64_t>(&raw)) return *value;
    return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "expected int64"});
}

Result<std::int64_t> duration(const Scalar& raw, std::int64_t ns) {
    return integer(raw).and_then(PositiveRepeat::make)
        .transform_error([](Diagnostic error) {
            error.pointer = "/repeat_count";
            return error;
        })
        .and_then([ns](PositiveRepeat count) -> Result<std::int64_t> {
            if (ns < 0)
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/work_ns", "negative duration"});
            std::int64_t result = 0;
            if (__builtin_mul_overflow(count.value(), ns, &result))
                return std::unexpected(Diagnostic{ErrorCode::overflow, "/work_ns", "multiplication exceeds int64"});
            return result;
        });
}

int main() {
    const Scalar three{std::int64_t{3}};
    assert(duration(three, 4).value() == before(three, 4));
    const auto bad_type = duration(Scalar{true}, 4);
    assert(!bad_type && bad_type.error().pointer == "/repeat_count");
    const auto bad_count = duration(Scalar{std::int64_t{0}}, 4);
    assert(!bad_count && bad_count.error().pointer == "/repeat_count");
    const auto overflow = duration(three, INT64_MAX);
    assert(!overflow && overflow.error().code == ErrorCode::overflow);
}
```

### C++ example 2 · Make a template reference a sum

The current wire shape can express an imported child reference. `validation.cpp` rejects it after `TemplateReference::read` has built the aggregate. Decode that combination once and dispatch on the three valid categories. This example isolates category construction. In production, also resolve the local event, import, child, and child output against their respective tables before passing the result into traversal. [library.hpp:29](/home/prologue/src/engine/core/templates/library.hpp:29), [library.cpp:136](/home/prologue/src/engine/core/templates/library.cpp:136), [validation.cpp:25](/home/prologue/src/engine/core/templates/validation.cpp:25), [GIPSim interface/trace.hpp:12](/tmp/gipsim-study/include/interface/trace.hpp:12)

```cpp
#include <cassert>
#include <cstddef>
#include <variant>
#include "core/templates/library.hpp"

enum class Origin { local, imported, child };
using prologue::TemplateReference;

Origin before(const TemplateReference& ref) noexcept {
    if (ref.imported) return Origin::imported;
    return ref.child ? Origin::child : Origin::local;
}

struct LocalEvent { std::size_t event; };
struct ImportedEvent { std::size_t import; };
struct ChildExport { std::size_t child, output; };
using Reference = std::variant<LocalEvent, ImportedEvent, ChildExport>;

template<class... Functions>
struct Overloaded : Functions... { using Functions::operator()...; };

prologue::Result<Reference> parse_reference(const TemplateReference& wire) {
    if (wire.imported && wire.child)
        return std::unexpected(prologue::Diagnostic{
            prologue::ErrorCode::invalid_reference, "/child", "import and child are exclusive"});
    if (wire.imported) return ImportedEvent{wire.event};
    if (wire.child) return ChildExport{*wire.child, wire.event};
    return LocalEvent{wire.event};
}

Origin after(const Reference& ref) {
    return std::visit(Overloaded{
        [](LocalEvent) { return Origin::local; },
        [](ImportedEvent) { return Origin::imported; },
        [](ChildExport) { return Origin::child; },
    }, ref);
}

int main() {
    const TemplateReference child{2, 1, false};
    assert(after(parse_reference(child).value()) == before(child));
    assert(!parse_reference(TemplateReference{2, 1, true}));
}
```

### C++ example 3 · Resolve dense event IDs and expose CSR rows

The nested input in reachability and the existing CSR builder supply the two sides of this example. Instrumenting the real callers should determine whether the live graph can reuse one adjacency. The miniature factory proves endpoint range and CSR shape. A caller that requires a DAG still needs the existing dependency-order check. [reachability.cpp:10](/home/prologue/src/engine/core/graph/reachability.cpp:10), [dependency_order.hpp:13](/home/prologue/src/engine/core/graph/dependency_order.hpp:13), [dependency_order.hpp:40](/home/prologue/src/engine/core/graph/dependency_order.hpp:40), [GIPSim ir.hpp:94](/tmp/gipsim-study/include/common/ir.hpp:94)

```cpp
#include <algorithm>
#include <cassert>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <numeric>
#include <span>
#include <utility>
#include <vector>
#include "core/contracts/diagnostic.hpp"

std::span<const std::size_t> before(
    const std::vector<std::vector<std::size_t>>& rows, std::size_t event) {
    return rows.at(event);
}

template<class Key, class T> class IndexedTable;

template<class Tag, class Rep>
class Id {
public:
    using rep = Rep;
    Rep ordinal() const noexcept { return raw_; }
    auto operator<=>(const Id&) const = default;
private:
    template<class, class> friend class IndexedTable;
    explicit Id(Rep raw) noexcept : raw_(raw) {}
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
    static_assert(!std::same_as<T, bool>);
public:
    static prologue::Result<IndexedTable> make(std::vector<T> rows) {
        if (!rows.empty() && !std::in_range<Rep>(rows.size() - 1))
            return std::unexpected(prologue::Diagnostic{
                prologue::ErrorCode::limit, "/events", "ID space exhausted"});
        return IndexedTable(std::move(rows));
    }

    std::size_t size() const noexcept { return rows_.size(); }

    prologue::Result<Key> resolve(std::size_t index) const {
        if (index >= rows_.size())
            return std::unexpected(prologue::Diagnostic{
                prologue::ErrorCode::invalid_reference, "/events", "unknown event"});
        return Key(static_cast<Rep>(index));
    }

    const T& operator[](Key id) const & noexcept { return rows_[id.ordinal()]; }
    const T& operator[](Key) const && = delete;

private:
    explicit IndexedTable(std::vector<T> rows) : rows_(std::move(rows)) {}
    std::vector<T> rows_;
};

using EventId = Id<struct EventTag, std::uint32_t>;
using ResourceId = Id<struct ResourceTag, std::uint32_t>;
static_assert(!std::convertible_to<ResourceId, EventId>);
static_assert(sizeof(EventId) == sizeof(std::uint32_t));

class EventCsr {
public:
    using Edge = std::pair<std::size_t, std::size_t>;

    static prologue::Result<EventCsr> make(
        const IndexedTable<EventId, int>& events, std::vector<Edge> edges) {
        std::ranges::sort(edges);
        const auto tail = std::ranges::unique(edges);
        edges.erase(tail.begin(), tail.end());
        std::vector<std::size_t> offsets(events.size() + 1, 0);
        std::vector<EventId> targets;
        targets.reserve(edges.size());
        for (auto [source, target] : edges) {
            if (source >= events.size())
                return std::unexpected(prologue::Diagnostic{
                    prologue::ErrorCode::invalid_reference, "/edges", "unknown source event"});
            auto id = events.resolve(target);
            if (!id) return std::unexpected(std::move(id.error()));
            ++offsets[source + 1];
            targets.push_back(*id);
        }
        std::partial_sum(offsets.begin(), offsets.end(), offsets.begin());
        return EventCsr(std::move(offsets), std::move(targets));
    }

    std::span<const EventId> operator[](EventId event) const & noexcept {
        const auto i = static_cast<std::size_t>(event.ordinal());
        return std::span(targets_).subspan(offsets_[i], offsets_[i + 1] - offsets_[i]);
    }
    std::span<const EventId> operator[](EventId) const && = delete;

private:
    EventCsr(std::vector<std::size_t> offsets, std::vector<EventId> targets)
        : offsets_(std::move(offsets)), targets_(std::move(targets)) {}

    std::vector<std::size_t> offsets_;
    std::vector<EventId> targets_;
};

int main() {
    const std::vector<std::vector<std::size_t>> old{{1}, {}};
    const auto events = IndexedTable<EventId, int>::make({10, 20}).value();
    const auto source = events.resolve(0).value();
    const auto target = events.resolve(1).value();
    const auto adjacency = EventCsr::make(events, {{0, 1}, {0, 1}}).value();
    assert(!EventCsr::make(events, {{0, 2}}));
    assert(adjacency[source].front().ordinal() == before(old, 0).front());
    assert(adjacency[target].empty() && events[target] == 20 && !events.resolve(2));
    assert(std::hash<EventId>{}(target) == std::hash<std::uint32_t>{}(1));
}
```

Each block is a separate translation unit with `src/engine` on the include path. I compiled and linked all three with the pinned AArch64 compiler and static libraries, enabled the project’s five warning flags and `-Werror`, verified the ELF headers, and executed the assertions. The examples isolate representation changes. In production, reuse the current wire codecs and adjacency where they already supply part of the contract.

## 3. Python 3.11 counterpart

### Reference codec

Pass `parse_as` the result of the existing budgeted JSON decoder. Keep duplicate JSON member detection, int64 token bounds, Unicode handling, and canonical bytes in `common/io.py`. The schema decoder below handles closed record shapes and constructs immutable domain values. It deliberately supports the shapes shown here. Mapping keys come from JSON strings and use exact string, string literal, or string-enum schemas. Set elements must be hashable. Use a total custom predicate in `Annotated`; a signed-int64 constraint for an already decoded, non-wire value can use `Annotated[int, lambda n: -(1 << 63) <= n < 1 << 63]`. The reference signature is `(code, pointer, detail)`. Production should use the existing `ContractError` with named arguments and preserve the public wire error vocabulary. [io.py:35](/home/prologue/src/python/prologue/common/io.py:35), [io.py:57](/home/prologue/src/python/prologue/common/io.py:57), [io.py:100](/home/prologue/src/python/prologue/common/io.py:100), [io.py:160](/home/prologue/src/python/prologue/common/io.py:160), [diagnostic.py:20](/home/prologue/src/python/prologue/common/diagnostic.py:20)

```python
from __future__ import annotations

import re
from collections.abc import Mapping
from dataclasses import MISSING, fields, is_dataclass
from enum import StrEnum
from functools import cache
from types import MappingProxyType, UnionType
from typing import Annotated, Literal, TypeVar, Union, cast, get_args, get_origin, get_type_hints

T = TypeVar("T")
NULL = type(None)

StrictInt = int  # The scalar decoder checks exact type.
NonNegInt = Annotated[int, lambda n: n >= 0]
PosInt = Annotated[int, lambda n: n > 0]
NonEmptyStr = Annotated[str, bool]
Sha256Hex = Annotated[str, re.compile(r"[0-9a-f]{64}").fullmatch]

class ContractError(ValueError):
    def __init__(self, code: str, pointer: str, detail: str):
        self.code, self.pointer, self.detail = code, pointer, detail
        super().__init__(f"{code} at {pointer!r}: {detail}")


def _at(pointer: str, key: str | int) -> str:
    return pointer + "/" + str(key).replace("~", "~0").replace("/", "~1")


def _object(raw, pointer):
    if type(raw) is not dict or any(type(key) is not str for key in raw):
        raise ContractError("type", pointer, "expected an object with string keys")
    return raw


@cache
def _plan(model):
    hints = get_type_hints(model, include_extras=True)
    return {f.name: (hints[f.name], f.default is MISSING and f.default_factory is MISSING)
            for f in fields(model) if f.init}


@cache
def _cases(arms):
    cases = {}
    for arm in arms:
        annotation, required = _plan(arm)["kind"]
        tags = get_args(annotation)
        if not required or get_origin(annotation) is not Literal or len(tags) != 1:
            raise TypeError("union arms require one kind literal")
        tag = tags[0]
        if type(tag) is not str or tag in cases:
            raise TypeError("union arm tags must be unique strings")
        cases[tag] = arm
    return cases


def _parse(schema, raw, pointer):
    origin, args = get_origin(schema), get_args(schema)
    if origin is Annotated:
        value = _parse(args[0], raw, pointer)
        for predicate in args[1:]:
            if not predicate(value):
                raise ContractError("constraint", pointer, "predicate failed")
        return value
    if origin is Literal:
        if any(type(raw) is type(value) and raw == value for value in args):
            return raw
        raise ContractError("literal", pointer, "unexpected literal")
    if origin in (Union, UnionType):
        arms = tuple(arm for arm in args if arm is not NULL)
        if NULL in args:
            if raw is None:
                return None
            if len(arms) == 1:
                return _parse(arms[0], raw, pointer)
        obj, tag_pointer = _object(raw, pointer), _at(pointer, "kind")
        if "kind" not in obj:
            raise ContractError("missing", tag_pointer, "required discriminator")
        tag, cases = obj["kind"], _cases(arms)
        if type(tag) is not str or tag not in cases:
            raise ContractError("tag", tag_pointer, "unknown discriminator")
        return _parse(cases[tag], obj, pointer)
    if origin in (tuple, frozenset):
        if origin is tuple and (len(args) != 2 or args[1] is not Ellipsis):
            raise TypeError("expected a variadic tuple schema")
        if type(raw) is not list:
            raise ContractError("type", pointer, "expected an array")
        items = tuple(_parse(args[0], item, _at(pointer, i)) for i, item in enumerate(raw))
        if origin is frozenset and len(set(items)) != len(items):
            raise ContractError("duplicate", pointer, "duplicate set entry")
        return origin(items)
    if origin is Mapping:
        return MappingProxyType({_parse(args[0], key, _at(pointer, key)):
                                 _parse(args[1], value, _at(pointer, key))
                                 for key, value in _object(raw, pointer).items()})
    if isinstance(schema, type) and issubclass(schema, StrEnum):
        if type(raw) is str:
            for member in schema:
                if member.value == raw:
                    return member
        raise ContractError("enum", pointer, "unknown enum value")
    if isinstance(schema, type) and is_dataclass(schema):
        obj, plan = _object(raw, pointer), _plan(schema)
        if unknown := obj.keys() - plan.keys():
            raise ContractError("unknown", _at(pointer, min(unknown)), "unknown field")
        values = {}
        for key, (field_type, required) in plan.items():
            if key in obj:
                values[key] = _parse(field_type, obj[key], _at(pointer, key))
            elif required:
                raise ContractError("missing", _at(pointer, key), "required field")
        return schema(**values)
    if schema in (str, int, bool, NULL):
        if type(raw) is not schema:
            raise ContractError("type", pointer, f"expected {schema.__name__}")
        return raw
    raise TypeError(f"unsupported schema: {schema!r}")


def parse_as(model: type[T], raw: object) -> T:
    return cast(T, _parse(model, raw, ""))
```

- The empty pointer identifies the document root. The key `a/~` becomes `/a~1~0`, and array positions use decimal tokens. Exact scalar types prevent `True` satisfying `int` or `Literal[1]`. A nullable annotation allows a present `null`. A default controls omission. Version rejection, reference resolution, uniqueness by composite key, and authority checks belong in the owning boundary around the codec. [RFC 6901 §3](https://www.rfc-editor.org/rfc/rfc6901.html#section-3), [sglang_contract.py:103](/home/prologue/src/python/prologue/common/sglang_contract.py:103), [sglang_contract.py:133](/home/prologue/src/python/prologue/common/sglang_contract.py:133)
- Resolve postponed annotations from trusted module-scope model definitions with `include_extras=True`. Resolve each model and discriminator table once and cache the plan, with no per-request cache keys. Frozen records require immutable children and trusted defaults to retain their invariants. Python constructors remain callable directly, so keep the parse entry point explicit and use validated constructors or `__post_init__` for other public construction paths that require the same proof. Preserve digest behavior with an explicit encoder at publication. [Python 3.11 typing](https://docs.python.org/3.11/library/typing.html), [Python 3.11 dataclasses](https://docs.python.org/3.11/library/dataclasses.html), [io.py:160](/home/prologue/src/python/prologue/common/io.py:160), [release.py:314](/home/prologue/src/python/prologue/host/libraries/release.py:314)

### Python example 1 · A closed resource-call row

Run this block after the codec. It directly models `op`, required-nullable `operation`, and `resource_kind`. Keep table uniqueness at the table boundary. The current error codes and the consumers’ pointer contract should drive the production migration. [sglang_contract.py:50](/home/prologue/src/python/prologue/common/sglang_contract.py:50), [sglang_contract.py:133](/home/prologue/src/python/prologue/common/sglang_contract.py:133), [GIPSim argument_parser.hpp:80](/tmp/gipsim-study/include/common/argument_parser.hpp:80)

```python
from dataclasses import dataclass

# Before: this row's shape, identifier checks, and nullability are separate.
def before(row):
    if type(row) is not dict or set(row) != {"op", "operation", "resource_kind"}:
        raise ValueError("invalid row")
    if type(row["op"]) is not str or not row["op"]:
        raise ValueError("invalid op")
    action = row["operation"]
    if action is not None and (type(action) is not str or not action):
        raise ValueError("invalid operation")
    if row["resource_kind"] not in ("slots", "pages", "evictable_tokens", "protected_tokens", "prefix", "worker"):
        raise ValueError("invalid resource kind")
    return row

class ResourceKind(StrEnum):
    SLOTS = "slots"
    PAGES = "pages"
    EVICTABLE = "evictable_tokens"
    PROTECTED = "protected_tokens"
    PREFIX = "prefix"
    WORKER = "worker"

@dataclass(frozen=True, slots=True, kw_only=True)
class ResourceCall:
    op: NonEmptyStr
    operation: NonEmptyStr | None
    resource_kind: ResourceKind

row = {"op": "allocate", "operation": None, "resource_kind": "pages"}
assert before(row)["operation"] is parse_as(ResourceCall, row).operation is None
assert parse_as(ResourceCall, row).resource_kind is ResourceKind.PAGES
for invalid, code, pointer in [
    (row | {"a/~": 0}, "unknown", "/a~1~0"),
    ({"op": "allocate", "resource_kind": "pages"}, "missing", "/operation"),
]:
    try:
        parse_as(ResourceCall, invalid)
    except ContractError as error:
        assert (error.code, error.pointer) == (code, pointer)
    else:
        raise AssertionError("expected an invalid row")
```

### Python example 2 · A selected pipeline slot

Run this block after the codec. In the live implementation, a pending slot has `has_batch=None` and `is_empty_sync=None`. Once selected, an empty slot has `False/False` and a ready slot carries its sync flag. A sum expresses those three cases. Scheduler identity, slot number, and retirement order remain independent facts with their existing checks. A configured type checker can flag a newly uncovered variant at `assert_never`. The fallback raises at runtime as well. [native_callbacks.py:53](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53), [native_callbacks.py:72](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:72), [native_callbacks.py:93](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:93), [GIPSim interface/trace.hpp:12](/tmp/gipsim-study/include/interface/trace.hpp:12), [Python 3.11 `assert_never`](https://docs.python.org/3.11/library/typing.html#typing.assert_never)

```python
from dataclasses import dataclass
from typing import assert_never

def old_can_launch(has_batch: bool | None, is_empty_sync: bool | None) -> bool:
    return has_batch is True

@dataclass(frozen=True, slots=True, kw_only=True)
class Pending:
    kind: Literal["pending"]

@dataclass(frozen=True, slots=True, kw_only=True)
class Empty:
    kind: Literal["empty"]

@dataclass(frozen=True, slots=True, kw_only=True)
class Ready:
    kind: Literal["ready"]
    empty_sync: bool

Slot = Pending | Empty | Ready

@dataclass(frozen=True, slots=True, kw_only=True)
class Activity:
    slot: Slot

def can_launch(slot: Slot) -> bool:
    match slot:
        case Pending() | Empty():
            return False
        case Ready():
            return True
        case _ as unexpected:
            assert_never(unexpected)

activity = parse_as(Activity, {"slot": {"kind": "ready", "empty_sync": True}})
assert can_launch(activity.slot) == old_can_launch(True, True)
assert not can_launch(parse_as(Activity, {"slot": {"kind": "empty"}}).slot)
```

### Python example 3 · Scoped cleanup with a structural interface

This standalone block contrasts a single cleanup loop with LIFO scoped cleanup that retains primary and secondary failures. The simple loop is a counterexample. Prologue already uses `ExitStack` for scoped method restoration, an ABI failure latch, and a journal for publication recovery. Keep those semantics. Each acquisition should be atomic or own its partial rollback. Register undo immediately after acquisition. At a publication commit point, disarm only callbacks whose responsibilities the durable commit supersedes. Use the same pattern for temporary paths and child process groups with the existing termination and reap owners. [hooks.py:111](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:111), [native_patch.py:47](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:47), [store.py:48](/home/prologue/src/python/prologue/host/libraries/store.py:48), [increment.py:16](/home/prologue/src/python/prologue/host/libraries/increment.py:16), [GIPSim ir.hpp:139](/tmp/gipsim-study/include/common/ir.hpp:139), [Python 3.11 `ExitStack`](https://docs.python.org/3.11/library/contextlib.html#contextlib.ExitStack)

```python
from collections.abc import Callable, Iterable
from contextlib import ExitStack
from typing import Protocol, Self

def old_release(undos: list[Callable[[], None]]) -> None:
    for undo in reversed(undos):
        undo()

class Acquired(Protocol):
    def acquire(self) -> Self: ...
    def release(self) -> None: ...

def stage_all(resources: Iterable[Acquired], work: Callable[[], None]) -> None:
    errors: list[BaseException] = []

    def record_release(resource: Acquired) -> None:
        try:
            resource.release()
        except BaseException as error:
            errors.append(error)

    try:
        with ExitStack() as stack:
            for resource in resources:
                stack.callback(record_release, resource.acquire())
            work()
    except BaseException as primary:
        if errors:
            raise BaseExceptionGroup("work and cleanup failed", [primary, *errors]) from None
        raise
    if errors:
        raise BaseExceptionGroup("cleanup failed", errors)

events: list[str] = []

class Resource:
    def __init__(self, name: str):
        self.name = name

    def acquire(self) -> Self:
        events.append("+" + self.name)
        return self

    def release(self) -> None:
        events.append("-" + self.name)
        raise OSError(self.name)

try:
    old_release([Resource("a").release, Resource("b").release])
except OSError:
    assert events == ["-b"]

events.clear()
try:
    stage_all([Resource("a"), Resource("b")], lambda: None)
except* OSError as group:
    assert [str(error) for error in group.exceptions] == ["b", "a"]

assert events == ["+a", "+b", "-b", "-a"]
```

`BaseExceptionGroup` produces an `ExceptionGroup` when every member derives from `Exception`. The broader constructor allows a primary interrupt and cleanup failures to travel together. A production handler should translate or propagate the subgroup after recording it. Scope cleanup to the owning operation and use a lock or explicit thread ownership for shared transitions. The context variable in the slot callback scopes context state. It gives no mutual exclusion for a process-global patch or module registry. [Python 3.11 exception groups](https://docs.python.org/3.11/library/exceptions.html#exception-groups), [native_callbacks.py:78](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:78), [native_patch.py:35](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:35), [store.py:53](/home/prologue/src/python/prologue/host/libraries/store.py:53)

The codec passed the repository Ruff lint configuration. Both pinned runtimes passed the examples and additional checks for Boolean integers, a Boolean in `Literal[1]`, SHA-256 constraints, duplicate set entries, array-index pointers, escaped mapping keys, and independence from the mutable input mapping.

## 4. Codex guardrails for implementation and review

### Diagnose the representation before patching the symptom

| Exhibit | Root cause and decision |
| --- | --- |
| `MapMembers` discards an expression it has successfully parsed, stores the raw source, then reparses guards and result expressions for each member. | Own the parsed program and the declared result types. Keep per-member branch applicability, exclusivity and checked reductions because they depend on live member values. [member_map.cpp:57](/home/prologue/src/engine/core/templates/member_map.cpp:57), [member_map.hpp:25](/home/prologue/src/engine/core/templates/member_map.hpp:25), [member_map.cpp:118](/home/prologue/src/engine/core/templates/member_map.cpp:118) |
| Template references use `event`, `optional child`, and `imported`. Frames and invocations also carry raw binding, condition, work, and domain documents across stages. | Make exclusive reference categories a sum. Type the portions of each document the core interprets. An opaque extension or canonical preimage can remain a boundary payload with explicit ownership and purpose. [library.hpp:29](/home/prologue/src/engine/core/templates/library.hpp:29), [library.hpp:240](/home/prologue/src/engine/core/templates/library.hpp:240), [library.hpp:266](/home/prologue/src/engine/core/templates/library.hpp:266), [validation.cpp:25](/home/prologue/src/engine/core/templates/validation.cpp:25) |
| Graph rows expose interchangeable ordinals. `validate_edges` checks scope, resource, event ranges and repeats inside its pass. Reachability checks nested adjacency again before traversal. | Give each qualifier proof ownership, starting with repeat and event/resource identity. Distinguish endpoint range from scope ownership and acyclicity. Projection validates before and after a graph-changing coarsening pass, so verify which proofs the mutation actually invalidates before changing either call. [graph.hpp:97](/home/prologue/src/engine/core/graph/graph.hpp:97), [graph.cpp:733](/home/prologue/src/engine/core/graph/graph.cpp:733), [reachability.cpp:10](/home/prologue/src/engine/core/graph/reachability.cpp:10), [projection.cpp:462](/home/prologue/src/engine/core/graph/projection.cpp:462) |
| Python’s SGLang parser mixes row shape, scalar validation, composite uniqueness, cross-references and opcode-specific semantics. Release inspection has further strict type and reference cascades. | Decode rows and headers once, then run named table-level and cross-object checks. Retain strict code and pointer parity with C++, address verification and the ordered distinction between structural errors and unresolved references. [sglang_contract.py:103](/home/prologue/src/python/prologue/common/sglang_contract.py:103), [release.py:104](/home/prologue/src/python/prologue/host/libraries/release.py:104), [release.py:166](/home/prologue/src/python/prologue/host/libraries/release.py:166), [build receipt:77](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:77) |
| The native callback stores two nullable Boolean flags. Separate code verifies active scheduler identity and live function replacement. | Encode the first relationship as a sum. Keep the identity and reload proof at dispatch, where it can observe the real module and callable. The receipt exercises both dependency orders, late loads, owner replacement and a latched failure. [native_callbacks.py:53](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53), [native_patch.py:93](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:93), [build receipt:76](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:76) |

These are observed representation and ownership problems. The receipt records review findings and regressions. Source shape alone cannot establish which agent or review round introduced a line. [build receipt:67](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:67)

### Hard rules for `builder-sol` and the Review Court

1. **Never pass raw schema records through a Zone 2 interface.** Reject a changed domain signature accepting or returning `StructuredValue`, `dict[str, Any]`, or an unqualified document that the receiver opens for schema fields. Allow an explicit wire codec, canonical preimage, opaque payload, or builder-local document with one named owner. Record the boundary at the call site. [library.hpp:266](/home/prologue/src/engine/core/templates/library.hpp:266), [member_map.hpp:25](/home/prologue/src/engine/core/templates/member_map.hpp:25)
2. **Always encode mutually exclusive cases as a sum.** A changed record fails review if it can represent a documented impossible combination of tag, Boolean flag, and optional payload. Use `variant` with an exhaustive visitor or dataclass variants with `match` and `assert_never`. Independent facts and a single optional payload retain their simpler representation. [validation.cpp:25](/home/prologue/src/engine/core/templates/validation.cpp:25), [native_callbacks.py:53](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53)
3. **Never cross an index domain using an unqualified ordinal.** Event, resource, scope, import, and output identifiers crossing semantic interfaces require a resolved type and owner. Local loop counters, sizes, prefix offsets, and values being decoded may use their ordinary integer types. Require a check or a construction proof at each narrowing step. [graph.cpp:112](/home/prologue/src/engine/core/graph/graph.cpp:112), [graph.cpp:733](/home/prologue/src/engine/core/graph/graph.cpp:733)
4. **Never revalidate an unchanged proof in a kernel.** Reject repeated type, shape, tag or range checks on values whose factory already established them. Require separate proofs for changed graph topology, live authority, new arithmetic, module replacement, and transaction state. [member_map.cpp:133](/home/prologue/src/engine/core/templates/member_map.cpp:133), [projection.cpp:465](/home/prologue/src/engine/core/graph/projection.cpp:465), [bindings.cpp:120](/home/prologue/src/engine/core/templates/bindings.cpp:120), [native_patch.py:108](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:108)
5. **Never publish a half-built value.** Reject a new public `init()`, a mutable member used solely as builder scratch, or a nullable placeholder filled by a later mandatory call. A local builder may accumulate and return a complete value. Keep mutation that represents actual business or simulation state inside its owner. [GIPSim o3.hpp:112](/tmp/gipsim-study/include/modules/cpu/o3.hpp:112), [GIPSim lru_cache.hpp:66](/tmp/gipsim-study/include/modules/memory/lru_cache.hpp:66), [validation.cpp:150](/home/prologue/src/engine/core/templates/validation.cpp:150)
6. **Never add or extend a monolithic validation switchboard beyond 80 lines.** Apply this threshold to entry points that combine unrelated record shape, version, and domain rules. Use row declarations and named cross-row passes with one purpose each. Review a cohesive algorithm such as graph traversal by its invariants and control flow. [sglang_contract.py:103](/home/prologue/src/python/prologue/common/sglang_contract.py:103), [validation.cpp:155](/home/prologue/src/engine/core/templates/validation.cpp:155), [reachability.cpp:24](/home/prologue/src/engine/core/graph/reachability.cpp:24)
7. **Always name the illegal state before adding a guard.** In an adversarial fix, record the failing input, the earliest point that can establish the missing fact, its lifetime, and the regression that observes the public behavior. Review fails if the new branch only protects one consumer while another can construct or consume the same invalid state. For a live fact, place the guard at the authority that observes it. [member_map.cpp:69](/home/prologue/src/engine/core/templates/member_map.cpp:69), [build receipt:78](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:78), [build receipt:82](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:82)

### Mechanical review triggers

Run these on changed files or the listed source scopes. A hit opens a review question. The rules above determine whether it is a defect.

```sh
rg -n 'StructuredValue|std::optional|std::size_t|vector<std::vector|std::unreachable|std::abort' \
  src/engine/core/{contracts,graph,templates} src/engine/adapters/sglang

rg -n 'Expression::read|\.get<|\.at\(|\.validate\(|throw ' \
  src/engine/core/{graph,templates} src/engine/adapters/sglang

rg -n 'dict\[str, Any\]|isinstance\(|type\(.+\) is|setattr\(|except\*?|ExitStack' \
  src/python/prologue/{common,host/libraries,workers,integrations/frameworks/sglang/abi,integrations/frameworks/sglang/shared}

rg -n '(^[[:space:]]*import (torch|torch_npu|sglang)|^[[:space:]]*from (torch|torch_npu|sglang)[. ])' \
  src/python/prologue/{common,host,workers}
```

For the Python review, a diff-scoped AST scan can flag functions over the switchboard threshold, new top-level native imports, `dict` fallbacks in typed dispatch, and raw annotations on domain interfaces. For C++, compile changed public headers and translation units independently. Add a targeted negative compile check when an ID or temporary-owner API claims compile-time enforcement. Trace an `Expression::read` inside a loop back to its input. A loop over new wire records is a legitimate parse site. A loop over members evaluating an already loaded program is a candidate for deletion. [engine CMakeLists.txt:156](/home/prologue/src/engine/CMakeLists.txt:156), [build receipt:34](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:34), [build receipt:65](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:65), [member_map.cpp:133](/home/prologue/src/engine/core/templates/member_map.cpp:133)

**Apply the review contract’s Minimality criterion.** A helper must remove duplicated policy or encode a meaningful invariant. Reuse `Result`, `Expression`, `EventAdjacency`, `decode_json`, `ExitStack`, and the existing protocols before introducing another abstraction. Keep a single concrete row parser when it has one caller and no repeated policy. Start with the ID domains and flat storage that solve an observed problem. Reject a general schema DSL, blanket typed-container adapters, an arena, a universal table-conversion layer, or a second transaction framework without a concrete caller and measurable simplification. Review each proof-removal change together with its existing regression. [review-contract.md:18](/home/prologue/docs/review-contract.md:18), [review-contract.md:218](/home/prologue/docs/review-contract.md:218), [review-contract.md:303](/home/prologue/docs/review-contract.md:303), [build receipt:67](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:67)

## 5. Stage 2.5(b) rewrite map

The priorities below follow dependency order. **P0** establishes a boundary or eliminates demonstrated repeated parsing. **P1** migrates proof-consuming callers. **P2** covers localized cleanup after compatibility and performance gates pass. LOC are observed `wc -l` values. Payoffs describe what can be counted or tested in a patch. No production time, size, or net LOC reduction has been measured for these proposed changes.

### Native contracts and graphs

| Priority and target | Current evidence | Boundary or core change and expected payoff |
| --- | --- | --- |
| **P0 · `json.hpp` 198, `json.cpp` 353, `diagnostic.hpp` 55** | A bounded JSON reader already returns `Result`, while general field reads can throw and the unknown-field helper constructs raw pointer tokens. [json.hpp:27](/home/prologue/src/engine/core/contracts/json.hpp:27), [json.hpp:95](/home/prologue/src/engine/core/contracts/json.hpp:95), [json.cpp:288](/home/prologue/src/engine/core/contracts/json.cpp:288), [diagnostic.hpp:35](/home/prologue/src/engine/core/contracts/diagnostic.hpp:35) | Add the smallest shared expected-returning field operations and one pointer token routine. Retain existing payload and digest serialization. Count duplicated field extraction and catch sites removed. Keep widely included descriptors simple to contain compile time and static size. |
| **P0 · `checked_duration.hpp` 35** | An admitted repeat is checked during reading, graph qualification, and duration calculation. The helper also checks actual arithmetic overflow. [checked_duration.hpp:24](/home/prologue/src/engine/core/contracts/checked_duration.hpp:24), [graph.cpp:126](/home/prologue/src/engine/core/graph/graph.cpp:126), [graph.cpp:748](/home/prologue/src/engine/core/graph/graph.cpp:748) | Carry a `PositiveRepeat` through the affected owners and keep checked multiplication. Removes repeat-domain rechecks where all producers now construct that type. Test zero, negative, Boolean, default-one and overflowing fixtures. |
| **P0 · `expression.cpp` 227, `expression.hpp` 42** | `Expression` already has a typed representation. A consumer discards it and rebuilds it across member expansion. [expression.hpp:21](/home/prologue/src/engine/core/contracts/expression.hpp:21), [member_map.cpp:74](/home/prologue/src/engine/core/templates/member_map.cpp:74), [member_map.cpp:133](/home/prologue/src/engine/core/templates/member_map.cpp:133) | Reuse it in `MemberProgram`. At the boundary return precise expression errors, and in the core retain checked evaluation on actual parameters. Measure parse count and allocation count with many members. |
| **P0 · `wire_ids.hpp` 67, `graph.cpp` 815, `graph.hpp` 133** | `WireIds` already resolves wire IDs to dense ordinals. Graph records still share ordinal representations across scope, resource, and event, and a mutable graph is qualified at several entry points. [wire_ids.hpp:13](/home/prologue/src/engine/core/graph/wire_ids.hpp:13), [graph.cpp:112](/home/prologue/src/engine/core/graph/graph.cpp:112), [graph.cpp:566](/home/prologue/src/engine/core/graph/graph.cpp:566), [graph.hpp:97](/home/prologue/src/engine/core/graph/graph.hpp:97) | Start with event and resource IDs and a builder-to-qualified-graph transition where a real caller can use it. Preserve external IDs and check ranges before narrowing. Compile-time domain mismatch becomes an error. Count range checks proven redundant at unchanged-state consumers. |
| **P1 · `dependency_order.hpp` 83, `reachability.cpp` 42, `reachability.hpp` 17** | One CSR owner exists. Interface reachability accepts nested rows, screens endpoints, and performs a dependency order before traversing visible pairs. [dependency_order.hpp:13](/home/prologue/src/engine/core/graph/dependency_order.hpp:13), [reachability.cpp:10](/home/prologue/src/engine/core/graph/reachability.cpp:10), [interface.cpp:126](/home/prologue/src/engine/core/templates/interface.cpp:126) | Qualify CSR once per owning graph, consume spans, and retain the acyclicity result for unchanged topology. Preserve observable order and reachability. Count row allocations, adjacency constructions and complete graph passes in a fixture. |
| **P1 · `observation.cpp` 170 and `.hpp` 118, `projection.cpp` 472 and `.hpp` 24** | Ingress reads order, payload and measurement data. Projection changes the graph between two full validations. [observation.cpp:16](/home/prologue/src/engine/core/graph/observation.cpp:16), [observation.cpp:64](/home/prologue/src/engine/core/graph/observation.cpp:64), [projection.cpp:384](/home/prologue/src/engine/core/graph/projection.cpp:384), [projection.cpp:462](/home/prologue/src/engine/core/graph/projection.cpp:462) | Qualify native coordinates and measurement windows on ingress. Carry their ownership into projection. Give coarsening and its output explicit qualification, retaining checks for the relationships it changes. Test graph plus evidence identity through both passes. |
| **P1 · `state.cpp` 253 and `.hpp` 120, `types.cpp` 343 and `.hpp` 179** | Member array shape, range rules, tensor dimensions, and state/type distinctions are decoded alongside per-invocation arithmetic and route decisions. [state.cpp:99](/home/prologue/src/engine/core/graph/state.cpp:99), [state.cpp:141](/home/prologue/src/engine/core/graph/state.cpp:141), [state.cpp:189](/home/prologue/src/engine/core/graph/state.cpp:189), [types.cpp:141](/home/prologue/src/engine/core/graph/types.cpp:141), [types.hpp:134](/home/prologue/src/engine/core/graph/types.hpp:134) | Type admitted members and exact state/geometry rules once per request or definition, then propagate realized dimensions and owner IDs. Keep actual bounds, packed coverage, live permissions and products checked at evaluation. Exercise malformed `members`, overflow, and authorization regression cases. |
| **P2 · `serving.cpp` 16 and `.hpp` 44, `sha256.cpp` 100 and `.hpp` 35** | Small contract and digest units have distinct roles. [contracts/serving.cpp:8](/home/prologue/src/engine/core/contracts/serving.cpp:8), [sha256.cpp:13](/home/prologue/src/engine/core/contracts/sha256.cpp:13), [json.cpp:321](/home/prologue/src/engine/core/contracts/json.cpp:321) | Keep their interfaces focused on real callers. Apply common error or owning value types only where a migrated caller benefits. Require digest vector parity and no new static dependency. |

### Native templates and SGLang adapter

| Priority and target | Current evidence | Boundary or core change and expected payoff |
| --- | --- | --- |
| **P0 · `member_map.cpp` 157 and `.hpp` 38** | Parsed guards and expressions are discarded on load. Expansion resolves source fields and reparses programs per member. [member_map.cpp:57](/home/prologue/src/engine/core/templates/member_map.cpp:57), [member_map.cpp:118](/home/prologue/src/engine/core/templates/member_map.cpp:118) | Retain guards, result type, expression and reduction operation in one `MemberProgram`. Keep branch ambiguity, no match, int64 overflow, and all empty-map identities as behaviors. The structural target is one parse per stored expression, with zero reparsing of that expression during expansion. |
| **P0 · `library.cpp` 552 and `.hpp` 351** | Legacy records, v2 addresses, receipts, reference flags, and raw frame/invocation fields converge in the library. [library.cpp:26](/home/prologue/src/engine/core/templates/library.cpp:26), [library.cpp:136](/home/prologue/src/engine/core/templates/library.cpp:136), [library.cpp:470](/home/prologue/src/engine/core/templates/library.cpp:470), [library.hpp:266](/home/prologue/src/engine/core/templates/library.hpp:266) | Decode both reader formats to one frozen library model. Start with typed reference alternatives and resolved IDs. Preserve address equality, admissible receipts and ordering in serializers. Run shared legacy/v2 acceptance and reject malformed or dangling receipts. |
| **P1 · `validation.cpp` 326** | `freeze` already owns a proof step, while definition validation mixes shape, references, mapped semantics, and observed calls. Selection qualification is distinct. [validation.cpp:150](/home/prologue/src/engine/core/templates/validation.cpp:150), [validation.cpp:155](/home/prologue/src/engine/core/templates/validation.cpp:155), [validation.cpp:277](/home/prologue/src/engine/core/templates/validation.cpp:277), [validation.cpp:311](/home/prologue/src/engine/core/templates/validation.cpp:311) | Make loader/producer constructors prove local fields and resolve endpoints. Keep `freeze` for structural closure. Keep observations and selection coverage as separate qualification of the published library. Remove duplicated field and range checks once all constructors share the proof. |
| **P1 · `selection.cpp` 746 and `.hpp` 71, `guard.cpp` 235 and `.hpp` 29** | Selection already returns an entry-or-gap variant. Query and overlap still carry raw conditions, witness geometry, error conversion, and serialized proof statuses. [selection.hpp:18](/home/prologue/src/engine/core/templates/selection.hpp:18), [selection.cpp:575](/home/prologue/src/engine/core/templates/selection.cpp:575), [selection.cpp:661](/home/prologue/src/engine/core/templates/selection.cpp:661), [guard.cpp:170](/home/prologue/src/engine/core/templates/guard.cpp:170) | Keep the existing selection sum and give overlap a typed outcome with explicit unresolved reasons. Decode conditions once. Preserve witness budget, arithmetic and guard checks, deterministic tie-break ordering and public status vocabulary. Measure cold and repeated selection separately. |
| **P1 · `interface.cpp` 229, `identity.cpp` 254** | Child endpoints, co-anchors and causal order are resolved across the interface. `call_interface` reads branch guard documents, and interface hashing projects effects. [interface.cpp:95](/home/prologue/src/engine/core/templates/interface.cpp:95), [interface.cpp:126](/home/prologue/src/engine/core/templates/interface.cpp:126), [interface.cpp:210](/home/prologue/src/engine/core/templates/interface.cpp:210), [identity.cpp:91](/home/prologue/src/engine/core/templates/identity.cpp:91) | Consume the parsed member program, qualified child/export IDs and CSR. Preserve anonymous exit ambiguity handling, branch agreement, child-visible effects, cycle diagnostics and canonical identity bytes. Count eliminated branch-document lookups and adjacency builds. |
| **P1 · `bindings.cpp` 367** | Certificate parsing, recursive rebinding, state need, and parameter binding share the unit. Static rights and live resource facts become known at different points. [bindings.cpp:64](/home/prologue/src/engine/core/templates/bindings.cpp:64), [bindings.cpp:120](/home/prologue/src/engine/core/templates/bindings.cpp:120), [bindings.cpp:247](/home/prologue/src/engine/core/templates/bindings.cpp:247) | Parse and qualify certificate structure at load. Evaluate live owner, generation, range and attenuation at binding. Use a typed parameter-binding error on the C++ side and serialize at the boundary. Measure fewer raw accesses while replaying changed owner, generation, layer and byte fixtures. |
| **P1 · `instance.cpp` 428** | Instantiation takes a selected entry plus a raw-field-heavy `GraphInvocation`, and constructs a fresh graph against invocation resources. [library.hpp:266](/home/prologue/src/engine/core/templates/library.hpp:266), [instance.cpp:418](/home/prologue/src/engine/core/templates/instance.cpp:418) | Accept typed invocation data, resolve live resources at the invocation boundary, and carry resolved bindings until the graph is finalized. Preserve empty-member behavior, packed results and runtime authorization. Count repeated extraction and reparsing along query-to-instantiate. |
| **P1 · `local.cpp` 293** | Local leaf import has an `optional<size_t>` result and linking computes recipient contracts. [local.cpp:44](/home/prologue/src/engine/core/templates/local.cpp:44), [local.cpp:106](/home/prologue/src/engine/core/templates/local.cpp:106), [local.cpp:197](/home/prologue/src/engine/core/templates/local.cpp:197) | Use `optional<DefinitionId>` inside `Result` where valid inapplicability differs from corrupt input. Use a sum only if the caller acts on multiple distinct inapplicability reasons. Retain recursive attenuation, canonical recipient contract comparison and rollback. |
| **P1 · `production.cpp` 622 and `.hpp` 34, `entries.cpp` 316 and `.hpp` 44** | Compilation and extraction synthesize templates from graph entries, indexed origin information and graph structure. [production.cpp:586](/home/prologue/src/engine/core/templates/production.cpp:586), [entries.cpp:227](/home/prologue/src/engine/core/templates/entries.cpp:227), [entries.cpp:305](/home/prologue/src/engine/core/templates/entries.cpp:305) | Share the qualified constructors with deserialization. Retain deterministic extraction, symbolic copy guards and origin attribution. Compare entry identities and witness outcomes against the existing cases before claiming a size or time benefit. |
| **P0 · adapter `contract.cpp` 200, `.hpp` 22, `contract_bytes.hpp.in` 5** | Embedded declaration loading combines field, token, uniqueness and semantic checks and has a Python counterpart. [contract.cpp:19](/home/prologue/src/engine/adapters/sglang/contract.cpp:19), [contract.cpp:50](/home/prologue/src/engine/adapters/sglang/contract.cpp:50), [contract.cpp:153](/home/prologue/src/engine/adapters/sglang/contract.cpp:153) | Type closed rows on both sides of the shared data file. Keep one shared vocabulary, semantic cross-reference validation and parity fixtures. Recount the embedded asset in each ELF. |
| **P1 · adapter `templates.cpp` 448 and `.hpp` 28** | Declaration, observed work, compilation, action conditions and serving linkage consume graph and document forms. [templates.cpp:56](/home/prologue/src/engine/adapters/sglang/templates.cpp:56), [templates.cpp:217](/home/prologue/src/engine/adapters/sglang/templates.cpp:217), [templates.cpp:347](/home/prologue/src/engine/adapters/sglang/templates.cpp:347), [templates.cpp:390](/home/prologue/src/engine/adapters/sglang/templates.cpp:390) | Parse typed action facts at ingress. Reuse one vocabulary for declaration, lookup and boundary serialization. Preserve operand agreement and serving linkage. Count condition shapes and conversions removed. |
| **P1 · adapter `workers.cpp` 165 and `.hpp` 32, `actions.cpp` 187 and `.hpp` 51** | Worker bindings read environment, state, pools and live work. Action build reads raw bindings and invokes selection and instantiation. [workers.cpp:17](/home/prologue/src/engine/adapters/sglang/workers.cpp:17), [workers.cpp:68](/home/prologue/src/engine/adapters/sglang/workers.cpp:68), [workers.cpp:103](/home/prologue/src/engine/adapters/sglang/workers.cpp:103), [actions.cpp:49](/home/prologue/src/engine/adapters/sglang/actions.cpp:49), [actions.cpp:125](/home/prologue/src/engine/adapters/sglang/actions.cpp:125) | Produce an owning typed invocation per action. Use an actual discovery/binding result for worker pools, tensors and row mappings. Keep live generation and ownership checks. Exercise retained bindings and the denied write case. The expected benefit is fewer string-key traversals per action. |

### Python common and host libraries

| Priority and target | Current evidence | Boundary or core change and expected payoff |
| --- | --- | --- |
| **P0 · `common/sglang_contract.py` 184** | `_fields`, `_index`, identifier tests and operation-specific checks assemble typed information from raw rows. [sglang_contract.py:50](/home/prologue/src/python/prologue/common/sglang_contract.py:50), [sglang_contract.py:103](/home/prologue/src/python/prologue/common/sglang_contract.py:103), [sglang_contract.py:146](/home/prologue/src/python/prologue/common/sglang_contract.py:146) | Start with a closed resource-call row and one composite-key index. Then migrate control-port and collective rows while preserving C++/Python parity and RECORD-owned discovery. Measure cold import and parse, plus repeated lookups. |
| **P0 · `common/io.py` 258, `diagnostic.py` 27** | JSON wire validation, canonical identity, and atomic publication already have established boundaries. [io.py:57](/home/prologue/src/python/prologue/common/io.py:57), [io.py:100](/home/prologue/src/python/prologue/common/io.py:100), [io.py:160](/home/prologue/src/python/prologue/common/io.py:160), [io.py:223](/home/prologue/src/python/prologue/common/io.py:223), [diagnostic.py:20](/home/prologue/src/python/prologue/common/diagnostic.py:20) | Layer schema parsing over the decoded tree and reuse one diagnostic API. Preserve duplicates, limits, bytes, and atomic replace behavior. Keep the generic wire decoder available where callers need raw interchange. |
| **P1 · `verification/core/graph_ids.py` 29, `common/observation.py` 482, `common/cost.py` 155** | `common/graph_wire.py` is absent in the observed tree. Graph wire lookup lives in `graph_ids.py`, with repeated dense-fast-path or fallback scanning. Observation and cost readers interpret scope, interval and work facts. [graph_ids.py:4](/home/prologue/src/python/prologue/verification/core/graph_ids.py:4), [graph_ids.py:14](/home/prologue/src/python/prologue/verification/core/graph_ids.py:14), [graph_ids.py:28](/home/prologue/src/python/prologue/verification/core/graph_ids.py:28), [observation.py:24](/home/prologue/src/python/prologue/common/observation.py:24), [cost.py:40](/home/prologue/src/python/prologue/common/cost.py:40), [cost.py:58](/home/prologue/src/python/prologue/common/cost.py:58) | Apply the change at existing readers. Build a typed graph index once per loaded graph, preserving sparse IDs, strict cardinality and cost units. Start with repeated consumers and count scans avoided. Use measured capture and cost parity for acceptance. |
| **P2 · `common/interfaces.py` 71, `workload.py` 297, `control_peer.py` 40, `components.py` 15** | Existing protocols, workload classes, and control-peer boundaries provide local abstractions. [interfaces.py:20](/home/prologue/src/python/prologue/common/interfaces.py:20), [workload.py:12](/home/prologue/src/python/prologue/common/workload.py:12), [workload.py:111](/home/prologue/src/python/prologue/common/workload.py:111), [control_peer.py:11](/home/prologue/src/python/prologue/common/control_peer.py:11), [components.py:1](/home/prologue/src/python/prologue/common/components.py:1) | Reuse them when their callers migrate. Type only the exchanged facts a consumer reads repeatedly. Check host/common import isolation and avoid a second model hierarchy for workload concepts. |
| **P0 · `host/libraries/release.py` 530** | Projection, receipt and overlap rules operate on heterogeneous documents. The catalog verifies address-bearing manifests and shards. [release.py:32](/home/prologue/src/python/prologue/host/libraries/release.py:32), [release.py:87](/home/prologue/src/python/prologue/host/libraries/release.py:87), [release.py:166](/home/prologue/src/python/prologue/host/libraries/release.py:166), [release.py:254](/home/prologue/src/python/prologue/host/libraries/release.py:254), [release.py:344](/home/prologue/src/python/prologue/host/libraries/release.py:344) | Start with typed verified manifest metadata and closed projection records. Keep canonical verification, legacy/v2 compatibility and object closure as explicit operations. Count schema branches and repeated object lookups removed. Exercise damaged manifests and Boolean-index rejection. |
| **P1 · `host/libraries/templates.py` 164** | Observation, compile, assembly and linked-program queries cross a document and subprocess boundary. [templates.py:21](/home/prologue/src/python/prologue/host/libraries/templates.py:21), [templates.py:71](/home/prologue/src/python/prologue/host/libraries/templates.py:71), [templates.py:89](/home/prologue/src/python/prologue/host/libraries/templates.py:89), [templates.py:142](/home/prologue/src/python/prologue/host/libraries/templates.py:142) | Bind typed worker/shard values around existing codec calls. Scope staging cleanup, preserve saved and linked query validation, and count duplicate reads. Replay the second-worker failure against the published store. |
| **P1 · `host/libraries/store.py` 92** | Publication already locks, writes a journal, stages a hard-linked candidate, atomically writes `current.json`, and recovers in `finally`. [store.py:22](/home/prologue/src/python/prologue/host/libraries/store.py:22), [store.py:48](/home/prologue/src/python/prologue/host/libraries/store.py:48) | Type the journal and release pointer at read boundaries. Use a scoped callback only if it simplifies candidate ownership. Preserve locking across compare-and-commit, journal crash recovery, atomic pointer replacement and old inodes. Measure publish/reopen behavior under retries. |
| **P1 · `host/libraries/increment.py` 208** | Existing structural protocols return broad dict products. Requalification and apply carry them between evidence and publication. [increment.py:16](/home/prologue/src/python/prologue/host/libraries/increment.py:16), [increment.py:96](/home/prologue/src/python/prologue/host/libraries/increment.py:96), [increment.py:122](/home/prologue/src/python/prologue/host/libraries/increment.py:122) | Narrow the existing protocol outputs to the measured product and demand-answer shapes used by both callers. Translate once at requalification. Keep replay, receipt, and incremental cost deduplication semantics. |

### Worker, ABI and shared integration

| Priority and target | Current evidence | Boundary or core change and expected payoff |
| --- | --- | --- |
| **P1 · `workers/plugin.py` 23, `registry.py` 22, `capture.py` 11, `control.py` 11** | Shallow entry points route through activation and a failure latch. [plugin.py:10](/home/prologue/src/python/prologue/workers/plugin.py:10), [registry.py:8](/home/prologue/src/python/prologue/workers/registry.py:8), [capture.py:6](/home/prologue/src/python/prologue/workers/capture.py:6), [control.py:6](/home/prologue/src/python/prologue/workers/control.py:6) | Decode only entry inputs that need it. Keep routing and activation ownership simple and preserve the latch across entry paths. Check top-level import isolation and the CPU reload regressions. |
| **P0 · ABI `native_callbacks.py` 115, `native_patch.py` 171, `hooks.py` 202** | Slot flags encode selection state, live identity controls dispatch, and hook application and restoration have separate lifetimes. [native_callbacks.py:53](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53), [native_patch.py:93](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:93), [native_patch.py:108](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:108), [hooks.py:41](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:41), [hooks.py:111](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:111) | Type slot selection and callback capabilities. Reuse `ExitStack` for ownership of temporary modifications and keep identity-driven invalidation before business dispatch. Verify zero dispatched calls after invalidation, one full check per unchanged snapshot in the existing fixture, and restoration on failure. |
| **P1 · ABI `contract.py` 195, `registry.py` 49, `patch_4e155ecc.py` 205** | The ABI already declares native symbols, capabilities and version selection. The build patcher has a separate pinned-file operation. [abi/contract.py:9](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/contract.py:9), [abi/contract.py:175](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/contract.py:175), [abi/registry.py:23](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/registry.py:23), [patch_4e155ecc.py:165](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165) | Preserve the existing ABI profile and patch path/hash/idempotency checks. Use narrowly typed capabilities when adding an actual consumer. Avoid introducing a second registry or pulling build-time patching into runtime selection. |
| **P1 · shared `configuration.py` 352, `batches.py` 503, `calls.py` 362** | Native settings and serving input are dict-driven. Batch binding and the call boundary derive payloads for multiple phases. [configuration.py:30](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:30), [configuration.py:154](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:154), [batches.py:300](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/batches.py:300), [calls.py:144](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py:144) | Parse serving inputs at configuration. Emit typed call facts once at native interception. Keep real batch coverage and launch checks. Measure normalized allocations, callback overhead and CPU capture parity. |
| **P1 · shared `disaggregated_calls.py` 375, `metadata_calls.py` 186, `pipeline_calls.py` 191** | Topology, metadata collection, and PP message handling cross native and wire boundaries. [disaggregated_calls.py:33](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/disaggregated_calls.py:33), [metadata_calls.py:64](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/metadata_calls.py:64), [pipeline_calls.py:42](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py:42), [pipeline_calls.py:107](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py:107) | Type native handoff facts and use explicit cases for distinct message forms. Preserve signal identities, both wait directions, device metadata and vendor SDK placement. Measure existing PP/PD CPU cases and exact graph identity. |
| **P2 · shared `resources.py` 490, `selection.py` 356, `expert_layout.py` 106, `kv_layout.py` 119** | Resource operands, branch decisions, expert members and mapped KV addresses carry concrete extent and layout rules. [resources.py:69](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:69), [selection.py:13](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/selection.py:13), [expert_layout.py:53](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/expert_layout.py:53), [kv_layout.py:27](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/kv_layout.py:27), [kv_layout.py:83](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/kv_layout.py:83) | Give actual native operands a typed ingress record where callers reuse them. Keep paging, routing cardinality, byte and address geometry at the operation that owns them. Use symbolic and live-layout CPU fixtures before attributing any savings to this change. |

### Implementation order and evidence for acceptance

1. **Start with `MapMembers` and one shared SGLang row.** Preserve the regression set and record expression parse counts, row-parser call counts, diagnostics, and raw-to-domain transitions in the two paths. These changes exercise both languages while keeping publication, graph numbering, and ABI lifetimes out of the first patch. [member_map.cpp:57](/home/prologue/src/engine/core/templates/member_map.cpp:57), [sglang_contract.py:133](/home/prologue/src/python/prologue/common/sglang_contract.py:133), [build receipt:74](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:74)
2. **Migrate reference values, ownership and CSR through real entry points.** Compare canonical bytes, user-visible diagnostic code and pointer, graph identities, selection order, and packed/ordered member outputs. Keep the acceptance matrix for invalid legacy and v2 documents. Measure whether storage is actually shared between qualification and evaluation before deleting a pass. [build receipt:75](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:75), [build receipt:80](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:80), [build receipt:83](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:83)
3. **Migrate publication and ABI owners one transaction at a time.** Replay damaged manifests, retries, failure during second-worker staging, hardlink and current-pointer preservation, module replacement, and late activation. Handle the Python minimum-version transition through the real packaging and test entry points before enabling Python 3.11-only production paths. [build receipt:79](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:79), [build receipt:86](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:86), [build receipt:89](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:89)
4. **Measure against both release targets after each slice.** Record changed domain LOC and removed checks, standalone header and TU compile results, Release build and link times, both ELF byte counts and asset occurrences, and repeated CTest and installed self-check wall times under comparable conditions. Run digest and diagnostic parity, Ruff, and the host/common import isolation check. The acceptance boundary remains `<2.0 s` for deterministic CTest and `<5.0 s` for self-check. Any growth from ranges, formatting, or templates needs a per-target measurement from the real link. [build receipt:7](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7), [build receipt:31](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:31), [build receipt:65](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:65)

**Verification limits.** The review was read-only and used zero NPU time. The standalone examples ran and the existing ELF hashes were verified. A fresh full production build, CTest and installed self-check remain implementation gates.  
**Migration risk.** The observed Stage 2 sources are a moving worktree, and enabling the Python 3.11 codec in production requires an explicit decision on the existing Python 3.10 deployment path.