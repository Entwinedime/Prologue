# Stage 2.5(b) · Phase 1 · Stage 1 and Stage 2 refactoring plan

**Planner** `planner-sol`  
**Source baseline** `1c49106d48cf0f9d080f30471ea900e8fe26d911`  
**Sealed production baseline** `b6fe7cc`

## 0. Architecture and conservation contracts

Stage 2.5(b) prepares the Stage 1 and Stage 2 foundations for resident use. The first boundary with enough information establishes the invariant and returns a value carrying that proof. Later operations retain checks for new arithmetic, changed topology, live authority, publication state, and ABI identity. In particular, selection must distinguish a definitively inapplicable candidate from an applicable candidate whose evaluation fails. Template interface construction must distinguish a proven dead branch from an unresolved branch. These two distinctions close the four deferred R5 vectors. [Skill](/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md), [Review contract §3.3](/home/prologue/docs/review-contract.md:239), [Stage 2.5(b) brief](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/brief.md:17), [Option A verdict](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/verdict.md:12), [R5 acceptance vectors](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:56)

| Law | Deliverable |
| --- | --- |
| **1 · Wire boundary** | Retain parsed member expressions, decode invocation inputs once, replace serialize–erase–compare with typed keys, and give every preserved digest preimage or opaque payload an explicit owner. |
| **2 · Exclusive states** | Use sums for template references, repeat specifications, selection evidence, and PP batch selection. Retain independent retirement, binding, and port dimensions as fields. |
| **3 · Construction and ownership** | Freeze graph, template, and contract values through factories. Resolve dense IDs within one owner. Reuse CSR and lend only from stable named owners. |
| **4 · Errors** | Return `Result<T>` for expected native failures, preserve exact `Diagnostic` data, and use `ContractError` in Python. Carry candidate-local failures as values. Translate exceptions only at named legacy consumer or process boundaries. |
| **5 · Traversal** | Use stateless views, explicit ordered loops for prefix accumulation and move-only collection, and verified equal lengths when zip would otherwise discard work. |
| **6 · Recovery** | Keep the publication lock and journal authoritative. Restore PP context even when `slot_begin` fails. Preserve primary and cleanup failures together. |
| **7 · Minimality** | Reuse `Expression`, `Result`, `WireIds`, `EventAdjacency`, and the existing serializers. Add one request-local cache for the demonstrated repeated subfamily work. Keep the guard proof finite and local. |

**Conservation contracts**

- Preserve Stage 1 and Stage 2 CLI commands, output framing, exit behavior, legacy readers, addressed v2 layouts, address ordering, artifact modes, and ABI/contract revisions `1/2`. Build IDs naturally change with source inputs. Preserve Canonical Digest v2 bytes, domain prefixes, signed and numeric representations, default omission, and address preimages for unchanged inputs and proof outcomes. The approved R5 and witness corrections may change acceptance or overlap records for the affected inputs. Such changes require their own fixed fixtures and a valid recomputed manifest address. [Canonical native writer](/home/prologue/src/engine/core/contracts/json.cpp:318), [Canonical Python writer](/home/prologue/src/python/prologue/common/io.py:160), [Addressed document](/home/prologue/src/engine/core/templates/identity.cpp:206), [V5 receipt](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7)
- Preserve the established C++/Python diagnostic code and RFC 6901 pointer pairs. Eight existing SGLang vectors deliberately publish aggregate field pointers such as `/signals/port_id`. Keep those pairs at the contract boundary. Use exact row ordinals for new closed-record, missing-field, and duplicate-row diagnostics, and make any previously divergent mapping a shared golden fixture. [Existing parity oracle](/home/prologue/src/engine/tests/stage2.py:545), [RFC 6901](https://www.rfc-editor.org/rfc/rfc6901.html)
- Keep `src/shared/cost_families.json` at 521 bytes and `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`. Keep the SGLang gitlink at `4e155ecc31af486c2878af4943a41c8378f69525`. Preserve the shared SGLang declaration bytes and the `(1,1,1,0)` embedding count. I verified the cost hash and repository gitlink without opening the SGLang checkout. [Frozen assets](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/brief.md:47), [V5 embedding receipt](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:12)
- Limit Stage 3 and Stage 5 changes to translation at existing call sites. Leave resident protocol and scheduling, acquisition probes, cost fitting, and verification redesign to their assigned stages. Leave Stage 1 `SI-R4-01/02` and Stage 2 `U4-SI-02` assigned to Stage 6. [Carryover ledger](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/verdict.md:33)

**Baseline reconciliation.** The prompt quotes the v4 executable sizes of **6,228,704** and **4,875,912 bytes**. The sealed `b6fe7cc` v5 receipt and the current `0555` artifacts agree on **6,230,008** and **4,943,120 bytes**, respectively. I verified their hashes, ELF metadata, version handshake, and asset counts. Use v5 for the acceptance delta and report v4 separately if needed for historical comparison. Also, this checkout registers tests in `src/engine/CMakeLists.txt` and keeps their sources in `src/engine/tests/`. There is no tracked root `tests/CMakeLists.txt` or `tests/stage2/`. [V5 sizes and hashes](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7), [Test registration](/home/prologue/src/engine/CMakeLists.txt:133)

## 1. Slice order and file change matrix

Each slice finishes with both full executable links and the five deterministic CTests. Add the new regression in the slice that changes its behavior. Keep existing expected-failure paths in the migration inventory until their slice replaces them. The final cleanroom gate prohibits all explicit exception control flow, throwing compatibility APIs, and wire-tree access in domain kernels.

| Slice | Buildable stopping point |
| --- | --- |
| **0 · Floor and primitives** | Packaging, lint and CTest agree on Python 3.11. New boundary primitives have positive and negative probes and at least one real caller. Existing public fixtures pass. |
| **1 · Expressions, maps and causal summaries** | Typed expression and guard evaluation, retained map ASTs, and positional summaries close `02a/02b`. Existing map order, digest and empty-interface tests pass. |
| **2 · Native graph, templates and selection** | Graph and template factories carry proof, serial lane qualification rejects the diamond, and nonthrowing selection closes `01a/01b`. Typed comparison, memoization, and packing witness diagnostics close the remaining native debt. |
| **3 · Native adapter and consumer closure** | The SGLang adapter owns typed immutable declarations. Both executables and standalone consumers close all native interfaces. Only explicitly named Stage 3/5 compatibility translations remain. |
| **4 · Python contract, observation and publication** | Both languages pass the shared contract fixture table. Python release parsing, invocation fingerprint and publication recovery preserve their public behavior. |
| **5 · Python ABI and final gates** | Typed PP selection and process-wide ABI verification preserve callback order and fail-closed behavior. Publish the evidence receipt after all gates pass. |

### Proposed additions and modifications

Rows with multiple paths list the specific change for each file. All paths are relative to the repository root.

| Slice | Operation and exact paths | Baseline anchor and consumer closure |
| --- | --- | --- |
| 0 | **Modify** `pyproject.toml`; `docker/images/sglang/pyproject.toml`; `README.md` | Workspace floor at line 8 and Ruff target at line 30, collector floor at line 8, host instructions at README line 7. Align metadata and explain the two smoke layers. [Workspace metadata](/home/prologue/pyproject.toml:8), [Collector metadata](/home/prologue/docker/images/sglang/pyproject.toml:8), [README](/home/prologue/README.md:7) |
| 0, 3 | **Modify** `src/engine/CMakeLists.txt`; `src/engine/tests/header_audit.cmake`; `src/engine/tests/stage1_headers.hpp` | Raise interpreter discovery, register the new header in the representative include list, enforce all five warnings plus `-Werror` in the standalone audit, and add the consumer bridge source in Slice 3. Preserve target isolation and the existing five registrations. [Engine CMake](/home/prologue/src/engine/CMakeLists.txt:133), [Header audit](/home/prologue/src/engine/tests/header_audit.cmake:11), [Header list](/home/prologue/src/engine/tests/stage1_headers.hpp:2) |
| 0 | **Add** `src/engine/core/contracts/boundary.hpp`; **modify** `src/engine/core/contracts/json.hpp`, `json.cpp`, `checked_duration.hpp`, `diagnostic.hpp` in that directory | `boundary.hpp` holds `Overloaded`, collection and ID/table primitives. `json.hpp/.cpp` expose the checked cursor and shared pointer escaping. `checked_duration.hpp` carries proved numeric values and checked operations. `diagnostic.hpp` retains the native code, pointer, detail and `Result` contract. The legacy exception class is retired from this header by Slice 3. [Current JSON boundary](/home/prologue/src/engine/core/contracts/json.hpp:161), [Diagnostic](/home/prologue/src/engine/core/contracts/diagnostic.hpp:35), [Duration helpers](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10) |
| 0, 4 | **Add** `src/python/prologue/common/schema.py`; **modify** `src/python/prologue/common/diagnostic.py`, `io.py` | Add the generic typed record boundary. Reuse the public diagnostic constructor, centralize token escaping, and provide path-aware errors to the shared declaration reader. Keep established JSON writer and digest algorithms. [Diagnostic API](/home/prologue/src/python/prologue/common/diagnostic.py:23), [Byte decoder](/home/prologue/src/python/prologue/common/io.py:100), [Canonical writer](/home/prologue/src/python/prologue/common/io.py:160) |
| 1 | **Modify** `src/engine/core/contracts/expression.hpp`, `expression.cpp`; `src/engine/core/templates/guard.hpp`, `guard.cpp` | `expression.hpp/.cpp` expose checked typed evaluation and public serialization. `guard.hpp/.cpp` carry validated finite guard constraints and local position facts. Consumers are state/geometry rules, template readers and selection. [Expression API](/home/prologue/src/engine/core/contracts/expression.hpp:21), [Evaluation](/home/prologue/src/engine/core/contracts/expression.cpp:159), [Guard grammar](/home/prologue/src/engine/core/templates/guard.cpp:170) |
| 1 | **Modify** `src/engine/core/templates/member_map.hpp`, `member_map.cpp`, `interface.cpp` | The header owns the compiled branch/reduction table. The implementation parses once and exposes compiled applicability and materialization. The interface consumes masks and an uncertainty flag directly. Keep declared child slots distinct from reachable branches. [Map header](/home/prologue/src/engine/core/templates/member_map.hpp:23), [Map parse](/home/prologue/src/engine/core/templates/member_map.cpp:57), [Frontier masks](/home/prologue/src/engine/core/templates/interface.cpp:254) |
| 2 | **Modify** `src/engine/core/graph/wire_ids.hpp`, `dependency_order.hpp`, `reachability.hpp`, `reachability.cpp` | `wire_ids.hpp` resolves strict external integers, duplicates and foreign IDs. `dependency_order.hpp` retains CSR and deterministic topological order. `reachability.hpp/.cpp` consume qualified adjacency and owner-bound visible endpoints. Graph, template interface and timing consumers agree on row order. [Wire IDs](/home/prologue/src/engine/core/graph/wire_ids.hpp:13), [CSR](/home/prologue/src/engine/core/graph/dependency_order.hpp:13), [Reachability](/home/prologue/src/engine/core/graph/reachability.cpp:10) |
| 2 | **Modify** `src/engine/core/graph/graph.hpp`, `graph.cpp`, `types.hpp`, `types.cpp`, `state.hpp`, `state.cpp` | Graph header adds immutable row access and a builder. Graph implementation resolves, qualifies, and freezes. Types files move scalar, tensor and communication reads to typed results. State files own admitted-member, token, packing and authorization geometry. Preserve external IDs, serialization, resource ownership, and distinct runtime checks. [Graph types](/home/prologue/src/engine/core/graph/graph.hpp:24), [Graph qualification](/home/prologue/src/engine/core/graph/graph.cpp:566), [Geometry](/home/prologue/src/engine/core/graph/types.cpp:117), [Packing](/home/prologue/src/engine/core/graph/state.cpp:98) |
| 2 | **Modify** `src/engine/core/graph/observation.hpp`, `observation.cpp`, `projection.hpp`, `projection.cpp` | Observation files produce typed spans, measurements and endpoint identities. Projection files take the observation proof, use an explicit builder for coarsening, and qualify the changed topology before returning a graph. Keep evidence mapping and native ordering. [Observation read](/home/prologue/src/engine/core/graph/observation.cpp:57), [Projection qualification](/home/prologue/src/engine/core/graph/projection.cpp:462) |
| 2 | **Modify** `src/engine/core/templates/library.hpp`, `library.cpp`, `validation.cpp`, `identity.cpp` | The header defines reference, repeat, library and invocation values. The reader shares factories across legacy and addressed formats. Validation checks relational closure and replay through the typed selector. Identity emission preserves established preimages, and returns checked results for addressed output. [Reference model](/home/prologue/src/engine/core/templates/library.hpp:29), [Repeat reader](/home/prologue/src/engine/core/templates/library.cpp:235), [Definition freeze](/home/prologue/src/engine/core/templates/validation.cpp:150), [Addressed writer](/home/prologue/src/engine/core/templates/identity.cpp:206) |
| 2 | **Modify** `src/engine/core/templates/selection.hpp`, `selection.cpp`, `interface.cpp`, `bindings.cpp`, `instance.cpp`, `local.cpp` | Selector API separates gap from diagnostic. Implementation owns both reductions, typed keys and the request-local memo. Interfaces share lane qualification with graph freezing. Binding carries admitted members and live authority. Instantiation shares unchanged work and freezes the newly formed graph. Local imports preserve inapplicability, certificates, attenuation and ordering. [Selector](/home/prologue/src/engine/core/templates/selection.cpp:349), [Lane assembly](/home/prologue/src/engine/core/templates/interface.cpp:128), [Invocation](/home/prologue/src/engine/core/templates/instance.cpp:410), [Rebinding verifier](/home/prologue/src/engine/core/templates/bindings.cpp:120), [Local import](/home/prologue/src/engine/core/templates/local.cpp:106) |
| 2 | **Modify** `src/engine/core/templates/production.hpp`, `production.cpp`, `entries.hpp`, `entries.cpp`; `src/engine/core/contracts/sha256.cpp` | Production and extraction share graph/definition proof factories and typed origin IDs. Keep entry extraction order and external origin vectors. SHA-256 convenience callers propagate `update/finalize` results, preserving the streaming implementation and bytes. [Compiler](/home/prologue/src/engine/core/templates/production.cpp:586), [Entry extraction](/home/prologue/src/engine/core/templates/entries.cpp:227), [Digest update](/home/prologue/src/engine/core/contracts/sha256.cpp:57) |
| 3 | **Modify** `src/engine/adapters/registry.hpp`, `registry.cpp`, `src/engine/adapters/sglang/contract.hpp`, `contract.cpp`, `templates.hpp`, `templates.cpp`, `workers.hpp`, `workers.cpp`, `actions.hpp`, `actions.cpp` | Registry factories and local-worker virtuals return results. Contract files own sorted immutable tables and exact raw/shared identity. Template files decode action and environment facts. Worker files bind target references and authorities. Action files own construction and result-based invocation, leaving Stage 3’s interface translation outside the cleanroom. [Registry](/home/prologue/src/engine/adapters/registry.hpp:12), [Contract loader](/home/prologue/src/engine/adapters/sglang/contract.cpp:45), [Template adapter](/home/prologue/src/engine/adapters/sglang/templates.cpp:217), [Worker ingress](/home/prologue/src/engine/adapters/sglang/workers.cpp:17), [Action ingress](/home/prologue/src/engine/adapters/sglang/actions.cpp:125) |
| 3 | **Add** `src/engine/core/legacy/stage25_bridge.hpp`; **modify** `src/engine/core/contracts/serving.hpp`, `serving.cpp`; `src/engine/core/legacy/json_io.hpp`, `json_io.cpp`, `serving_io.cpp` | Keep proved settings and the pure shared types in the contract. Move throwing conversions and scheduled-removal translation into the bridge. Legacy JSON and settings ingress retain existing error behavior. The bridge has no inbound include from a cleanroom target. [Settings construction](/home/prologue/src/engine/core/contracts/serving.cpp:7), [Legacy includes](/home/prologue/src/engine/core/legacy/json_io.hpp:17), [Legacy integer readers](/home/prologue/src/engine/core/legacy/serving_io.cpp:11) |
| 3 | **Modify, mechanical seams only** the Stage 3/5 and tools files enumerated in §3.6 | External wrappers, accessor substitutions and failure translation close direct and transitive consumers. Runtime algorithms, operation ordering, cost math and protocol wire remain with their current owners. |
| 4 | **Modify** `src/python/prologue/common/sglang_contract.py`, `observation.py`; `src/python/prologue/host/libraries/release.py`, `store.py`, `templates.py`, `increment.py`; `src/python/prologue/host/runtime/native.py` | Decode SGLang declarations and observation geometry at ingress. Decode manifest and receipt records, preserve native overlap authority, and group journal recovery failures. Type the narrow publication/readback facts in existing publication and increment owners. Validate the native fingerprint through the same schema boundary while retaining the process lifecycle. [SGLang reader](/home/prologue/src/python/prologue/common/sglang_contract.py:103), [Observation expressions](/home/prologue/src/python/prologue/common/observation.py:32), [Release projection](/home/prologue/src/python/prologue/host/libraries/release.py:25), [Store transaction](/home/prologue/src/python/prologue/host/libraries/store.py:48), [Readback](/home/prologue/src/python/prologue/host/libraries/templates.py:141), [Increment](/home/prologue/src/python/prologue/host/libraries/increment.py:96), [Native fingerprint](/home/prologue/src/python/prologue/host/runtime/native.py:206) |
| 5 | **Modify** `src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py`, `native_patch.py`, `hooks.py`, `contract.py`, `registry.py`; `src/python/prologue/integrations/frameworks/sglang/shared/calls.py`, `pipeline_calls.py` | Typed slot state and exact unwind in callbacks. One verifier state owner and stable identity snapshot. Hook restoration and activation use the same latch. ABI contract/registry expose the existing typed profile and capability result. Call/pipeline consumers preserve batch coverage and wire values. [PP callbacks](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53), [Verifier](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:91), [Scoped hooks](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:111), [ABI profile](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/contract.py:175), [Registry](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/registry.py:23), [Call coverage](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py:110), [PP wire](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py:149) |
| 0–5 | **Modify** `src/engine/tests/stage1_contracts.cpp`, `stage1.py`, `stage2_templates.cpp`, `stage2_sglang.cpp`, `stage2.py`; **add** `docs/multi-agent-worflow-20261130/stages/stage-02.5b/build-receipt.md` | Extend existing suites. `stage1_contracts.cpp` covers expected results and lifetime API. `stage1.py` covers floor, codec and CLI parity. `stage2_templates.cpp` covers native proofs and counters. `stage2_sglang.cpp` retains its independent link and mutation CLI. `stage2.py` covers public wire, publication and ABI cases. [Digest suite](/home/prologue/src/engine/tests/stage1.py:116), [Template suite](/home/prologue/src/engine/tests/stage2_templates.cpp:953), [Adapter consumer](/home/prologue/src/engine/tests/stage2_sglang.cpp:11), [Stage 2 suite](/home/prologue/src/engine/tests/stage2.py:588) |

**Delete operations.** Remove superseded methods, unneeded throw paths, duplicate pointer assembly, `_template_projection`’s broad exception wrapper, and the pre-3.11 digest fallback as part of the modifications above. No file deletion is required. `CMakeLists.txt` at the root already pins C++23. `self_check.py` already enforces the exact suite registrations. The adapter byte template, both shared assets, the ABI build patcher/profile, and unmodified Stage 3–6 algorithms stay outside the edit set. [Root CMake](/home/prologue/CMakeLists.txt:4), [Self-check](/home/prologue/src/python/prologue/host/cli/self_check.py:8)

## 2. Slice 0 · Python floor and boundary primitives

### 2.1 Atomic interpreter floor

Set both metadata declarations to `>=3.11`, Ruff to `py311`, and `find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)`. Use `${Python3_EXECUTABLE}` for all CTest launches and `sys.executable` for Python subprocess fixtures. The tracked active-source scan found the floor declarations, the Ruff target, CMake discovery, and the README wording. It found no fixed `python3.9` or `python3.10` launch command in the inspected source, Docker, scripts, or examples. Generic image `python3` entry points remain valid when their startup smoke confirms the interpreter. Update the receipt recipe as well as the README so a host default of Python 3.10 cannot accidentally qualify the CLI. [Current floor](/home/prologue/pyproject.toml:8), [Ruff target](/home/prologue/pyproject.toml:30), [CTest launch](/home/prologue/src/engine/CMakeLists.txt:157), [Previous host smoke](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:30)

- **Bare openEuler 22.03, glibc 2.34.** Run both static binaries directly, verify their hashes, headers and `--version-json`, then exercise native-only graph projection/expansion and CPU serving with prepared fixtures. This leg has no dependency on the host’s Python.
- **Python 3.11.15 and 3.12.3.** Install the actual offline workspace wheel and collector package where applicable. Check the effective version, resolved script interpreter, import isolation, installed `prologue-cli` and module entry point, RECORD-owned asset selection, and self-check. On openEuler, invoke a provisioned supported Python path explicitly for host CLI smoke. Record the binary path, interpreter, environment, and build directory for each leg.

### 2.2 Native API

Use existing `prologue::Result` and `Diagnostic`. Keep template definitions small and include their direct dependencies. The new `boundary.hpp` needs `<concepts>`, `<cstdint>`, `<ranges>`, `<span>`, `<utility>`, and `<vector>` as used. The design passes owning values across boundaries. It uses `const&` for a borrow whose source is named and stable. [C++ reference](/home/prologue/.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md:46), [Existing owner access](/home/prologue/src/engine/core/contracts/json.hpp:172)

```cpp
template<class... Fs>
struct Overloaded : Fs... { using Fs::operator()...; };

template<std::ranges::input_range R>
auto collect_vector(R&& range) {
    std::vector<std::ranges::range_value_t<R>> result;
    if constexpr (std::ranges::sized_range<R>) {
        result.reserve(std::ranges::size(range));
    }
    for (auto&& item : range) {
        result.emplace_back(std::forward<decltype(item)>(item));
    }
    return result;
}

std::string append_json_pointer(std::string_view base, std::string_view token);

class JsonCursor {
public:
    explicit JsonCursor(const StructuredValue&, std::string pointer = {});
    JsonCursor(const StructuredValue&&, std::string = {}) = delete;

    std::string pointer() const;
    Result<void> closed_object(std::initializer_list<std::string_view> required,
                               std::initializer_list<std::string_view> optional = {}) const;
    Result<JsonCursor> field(std::string_view key) const &;
    Result<JsonCursor> field(std::string_view) const && = delete;
    Result<std::optional<JsonCursor>> optional_field(std::string_view key) const &;
    Result<std::optional<JsonCursor>> optional_field(std::string_view) const && = delete;
    Result<JsonCursor> element(std::size_t index) const &;
    Result<JsonCursor> element(std::size_t) const && = delete;
    Result<std::span<const StructuredValue>> array() const &;
    Result<std::span<const StructuredValue>> array() const && = delete;

    bool is_null() const noexcept;
    Result<std::int64_t> integer() const;
    Result<bool> boolean() const;
    Result<std::string> string() const;

private:
    const StructuredValue* node_;
    std::string pointer_;
};
```

- `closed_object` checks kind before keys. Reject unknown keys deterministically and test required presence in declaration order. `field` checks kind and presence and appends the escaped token once. Required nullable uses `field` followed by `is_null`. Optional absence uses `optional_field`. There is no unchecked or throwing child accessor.
- `append_json_pointer` maps `~` to `~0` and `/` to `~1` in one pass, with `""` at the root. Route `json.cpp` traversal, `require_fields`, and map/member field locations through it. C++ currently manufactures the characters `\u0000` inside a rejected NUL key’s pointer. Keep NUL rejection, pin this legacy display case, and use JSON string serialization when emitting a pointer containing a control character. Do not let this correction change accepted bytes. [Current escape routine](/home/prologue/src/engine/core/contracts/json.cpp:17), [Unknown-field helper](/home/prologue/src/engine/core/contracts/json.hpp:27)
- Keep both existing deleted `root_view` rvalue overloads. Bind the `Result<JsonDocument>` to a named lvalue, check it, then use `JsonCursor{root_view(*parsed)}`. A `const StructuredValue&&` deleted overload covers both const and mutable DOM temporaries. With any future member owner accessor, delete its `const &&` overload as well. Lvalue ref qualifiers cannot detect `make()->row()` through `expected::operator->`, so ban that expression shape in review. Add compile-fail fixtures for direct temporaries and review the lifetime of anticipated escaping captures. [Borrow caveat](/home/prologue/.agents/skills/modern-code-paradigm/references/cpp23-boundaries.md:211)

```cpp
class PositiveRepeat {
public:
    static Result<PositiveRepeat> make(std::int64_t, std::string_view);
    static constexpr PositiveRepeat once() noexcept { return PositiveRepeat(1); }
    constexpr std::int64_t value() const noexcept { return value_; }

private:
    explicit constexpr PositiveRepeat(std::int64_t value) noexcept : value_(value) {}
    std::int64_t value_;
};

class NonNegativeDuration {
public:
    static Result<NonNegativeDuration> make(std::int64_t, std::string_view);
    constexpr std::int64_t value() const noexcept { return value_; }

private:
    explicit constexpr NonNegativeDuration(std::int64_t value) noexcept : value_(value) {}
    std::int64_t value_;
};

Result<std::int64_t> checked_add(std::int64_t, std::int64_t, std::string_view);
Result<std::int64_t> checked_sub(std::int64_t, std::int64_t, std::string_view);
Result<std::int64_t> checked_mul(std::int64_t, std::int64_t, std::string_view);
Result<std::int64_t> checked_floor_div(std::int64_t, std::int64_t, std::string_view);
Result<std::int64_t> checked_floor_mod(std::int64_t, std::int64_t, std::string_view);
Result<std::int64_t> repeated_duration(PositiveRepeat, NonNegativeDuration,
                                       std::string_view pointer = "/work_ns");
```

Use GCC overflow builtins for add, subtract, and multiply. Floor division and modulo reject zero and `INT64_MIN/-1` before evaluating either native operation. In the other cases, decrement the truncated quotient and adjust the remainder by the divisor only when the remainder is nonzero and its sign differs from the divisor’s. Preserve eager operand evaluation and expression diagnostic locations such as `/expression/add` and `/expression/divisor`. Duration multiplication checks its new product even when both operands are already proved. Offer no signed or unchecked overload to cleanroom callers. [Arithmetic baseline](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10), [Floor semantics](/home/prologue/src/engine/core/contracts/expression.cpp:53), [Eager expression semantics](/home/prologue/src/engine/core/contracts/expression.cpp:169)

```cpp
template<class Key, class T> class IndexedTable;

template<class Tag, class Rep = std::uint32_t>
class Id {
    static_assert(std::same_as<Rep, std::uint32_t> || std::same_as<Rep, std::uint64_t>);

public:
    using rep = Rep;
    constexpr Rep ordinal() const noexcept { return value_; }
    auto operator<=>(const Id&) const = default;

private:
    template<class, class> friend class IndexedTable;
    explicit constexpr Id(Rep value) noexcept : value_(value) {}
    Rep value_;
};

template<class Key, class T>
class IndexedTable {
    static_assert(!std::same_as<T, bool>);

public:
    static Result<IndexedTable> make(std::vector<T>, std::string_view);
    Result<Key> resolve(std::size_t ordinal, std::string_view pointer) const;
    std::size_t size() const noexcept;
    std::span<const T> rows() const & noexcept;
    std::span<const T> rows() const && = delete;

private:
    const T& at_resolved(Key) const & noexcept;
    const T& at_resolved(Key) const && = delete;
    explicit IndexedTable(std::vector<T>);
    std::vector<T> rows_;
};
```

The concrete graph/template owner is the only friend of the private lookup where it needs it. The table factory checks the largest representable ordinal, and the resolver checks `std::in_range<Rep>(ordinal)` and actual table bounds before casting. Wire IDs remain signed `int64` and are mapped by `WireIds`, so sparse external IDs cannot be mistaken for ordinals. When an ID crosses owners, translate the declared identity or carry a bound owner view. A range check alone cannot establish same-owner identity. Keep graph/public row borrows named, with invalidation on destruction, move, or replacement. [Current wire indexing](/home/prologue/src/engine/core/graph/wire_ids.hpp:13), [Current adjacency](/home/prologue/src/engine/core/graph/dependency_order.hpp:13)

### 2.3 Python schema API

Keep the initial generic decoder near 100–125 logical lines by factoring scalar, record and tagged planning through one cached dispatcher and restricting forms to their callers. Put SGLang declarations, manifest records, per-format encoders and compatibility pointer mappings in their owning modules. [Python boundary reference](/home/prologue/.agents/skills/modern-code-paradigm/references/python311-boundaries.md:71), [Current diagnostic](/home/prologue/src/python/prologue/common/diagnostic.py:23)

```python
def parse_as(model: type[T], raw: object, pointer: str = "") -> T: ...
def index_rows(
    rows: tuple[T, ...], key: Callable[[T], K], pointer: str = ""
) -> Mapping[K, T]: ...
def to_wire(model: WireEncodable, /) -> WireValue: ...
```

- `StrictInt` proves the exact Python integer kind. `Int64` proves signed width. Plain wire `int` uses the same signed width as `Int64`. `NonNegInt` and `PosInt` add lower bounds, `NonEmptyStr` checks nonempty strings, and `Sha256Hex` uses ASCII lowercase `fullmatch` for exactly 64 digits. Reject `True` for both `int` and `Literal[1]`. Width failure returns `ErrorCode.OVERFLOW`. Use the existing `ContractError(code, detail, pointer)` directly.
- Cache trusted module-scope schema plans and exact `StrEnum` token maps. Resolve postponed annotations with `include_extras=True`. Validate that every non-`object` MRO member defines its own `__slots__`, and reject a `__dict__` slot or descriptor anywhere in the chain. Enforce frozen dataclass parameters and `kw_only` across initializing fields. Only fields with `f.init` enter the allowed key set or constructor. Trusted wire schemas use ordinary constructor fields and immutable defaults; keep custom initializers and `InitVar` outside the supported subset.
- An absent field is allowed only with a default or factory. Omit it from constructor kwargs so the generated constructor runs the factory once. `T | None` without a default is a required nullable key. The empty pointer is `""`. Escape tokens once. Report duplicate set values and duplicate table keys at the second occurrence’s array ordinal.
- Accept a JSON list for typed tuple or `frozenset`; set elements must be hashable. Build a fresh dictionary under `MappingProxyType`. Support exact string keys and constrained string tokens, with no lossy key normalization. A `Discriminator(key)` compiles a distinct, single-string `Literal` for each arm into a lookup table. Unknown/missing tag fails at that field. A selected arm’s error passes through unchanged. Reject unsupported annotation forms as programmer errors. There is no `Any` wire escape in this codec.
- A `WireEncodable` record explicitly emits its established shape. Field presence, set ordering, tuple shape, and enum `.value` belong to that encoder. Digest original verified input before any normalization where presence or order belongs to the preimage. Keep typed records and mapping proxies out of `canonical_utf8` until explicitly projected.

## 3. Slices 1–3 · Native refactoring

### 3.1 Retained member programs and R5 `02a/02b`

`MapMembers::read` currently validates and discards expressions. Expansion reparses each guard and selected result. Interface construction inspects the raw map and special-cases literal zero. Fix all three consumers together. [Map load and discard](/home/prologue/src/engine/core/templates/member_map.cpp:57), [Map expansion](/home/prologue/src/engine/core/templates/member_map.cpp:118), [Position extraction](/home/prologue/src/engine/core/templates/interface.cpp:254)

`MapMembers::parse(JsonCursor, DefinitionOwner const&) -> Result<MapMembers>` binds the input name, index and member slots, ordered result declarations, branch alternatives `Emit{ChildSlotId}` or `Skip`, and reducers `{name, ReductionOp, ResultId}`. Store each `Expression` once, with the finite guard plan and its referenced scalar leaves. Resolve result names once and store each branch’s expressions in result-ID order. Keep declaration order and the existing `count/sum/min/max/all/any` identities, including null extrema for empty input. Carry expansion as typed original row ordinals, child slot IDs, result columns, and reductions. Project those columns to wire only when constructing output.

Preserve a separate, explicitly named `MapWirePreimage` for `document()` and canonical identity. The current raw map serializer preserves expression spellings that `Expression::document()` can change. For example, the AST removes additive identity terms and can reorder binary commutative operands on serialization. Reuse the original validated map preimage at the writer boundary. Expansion, selection, causal inference and typed comparison receive the program, not the preimage. Invariant closure continues to check **declared** child slots, including declared dead branches, when disallowing fixed endpoints or verifying empty effects. Use only **reachable** branch alternatives in the causal summary. [Existing map writer](/home/prologue/src/engine/core/templates/member_map.hpp:24), [Expression normalization](/home/prologue/src/engine/core/contracts/expression.cpp:128), [Expression serialization](/home/prologue/src/engine/core/contracts/expression.cpp:182), [Declared-child validation](/home/prologue/src/engine/core/templates/validation.cpp:155)

**Fold only supported local facts.** Use `PositionMask{first,later}` with flags for applicability uncertainty and possible runtime fault. Evaluate the original typed AST at invocation when needed. This keeps eager-evaluation failures observable even when analysis proves that an expression cannot produce a successful emission.

| Input form | Analysis rule |
| --- | --- |
| Closed constant arithmetic and comparisons | Evaluate with the checked integer operators in original operand order. `0`, `eq(0,1)`, and `lt(5,2)` produce the empty mask. An evaluation error supplies no true/false proof. |
| Scalar self-comparison | `lt(x,x)` cannot successfully be true. The typed comparisons `gt(x,x)` and `ne(x,x)` have the same property when expressed through the admitted grammar, such as reversed `lt` or `eq(eq(x,x),0)`. The current wire grammar exposes `eq/le/lt`; direct `gt/ne` names stay rejected. A missing or mistyped feature still yields its existing invocation failure. Do not apply this rule to arithmetic subtrees that can fail. |
| Original index predicates | Recognize `i==0`, `i<=0`, `i<1`, `0<i`, `1<=i`, and their equivalent admitted operand forms. Compare against the proved nonnegative original row index. Intersect recognized conjunction masks and union recognized disjunction masks. An empty intersection proves no successful branch at that position. |
| Feature predicates and mixed forms | Retain the existing realizable non-index branch witnesses, including `row.branch==0/1`. Unrecognized index-dependent predicates remain conservative. A reachable unresolved branch retains the existing `unproven_template` distinction. Preserve existing legal-history and serial-lane checks. |

Drop an empty mask **before** accumulating emit or skip positions and before updating uncertainty for reachable branches. Preserve the bounded frontier with at most one first and one middle state per active slot, its predecessor/legality information, and root-visible closure comparisons. Keep ordinary `K=0` root closure and explicit empty effects independent. There is no general satisfiability solver, arbitrary `K` enumeration, or intersection of reachable relations. [Guard grammar](/home/prologue/src/engine/core/templates/guard.cpp:170), [Current frontier and empty handling](/home/prologue/src/engine/core/templates/interface.cpp:328), [R5 causality guardrail](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:65)

**Why the vectors close.** In `02a`, the appended emit-to-A branch has an empty mask for each false spelling. A remains first-only and B remains later-only, so the summary admits `AB*` and never invents `BA`. In `02b`, a false skip does not set `skipped & first`, so B cannot become the first emission and the actual original index 0 still emits A. A real skip at index 0 does set that bit. A reachable mixed sequence `[A,B]` continues through the existing frontier and retains its reverse-parent-edge cycle. A cycle whose positional feasibility remains unproved retains `unproven_template /map_members/body`. [Exact vectors](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:62)

### 3.2 Nonthrowing candidate evaluation and R5 `01a/01b`

The existing selection loop binds fixed children at `:483`, can break on the first child failure, and then catches selected map/copy diagnostics at `:496`. Mapped descendants repeat the issue at `:531`. `FrameChoice::merge` retains the first overflow. A typed candidate result must change both reductions, with separate treatment for required siblings and alternative candidates. [Current fixed and map order](/home/prologue/src/engine/core/templates/selection.cpp:469), [Mapped validation](/home/prologue/src/engine/core/templates/selection.cpp:524), [Current merge](/home/prologue/src/engine/core/templates/selection.cpp:349)

```cpp
struct Disqualified { RejectionEvidence evidence; };
struct CandidateFault { Diagnostic diagnostic; };
struct MatchedCandidate { ResolvedCandidate realization; };

using CandidateOutcome =
    std::variant<Disqualified, MatchedCandidate, CandidateFault>;

using SelectionOutcome = std::variant<TemplateEntry, SelectionMiss>;

Result<SelectionOutcome> select(const SelectionRequest&) const;
Result<StructuredValue> query(JsonCursor demand) const;
```

`SelectionRequest` owns typed action, condition, parameters, state inputs and admitted work. `SelectionMiss` owns the status, optional cut, and continuation facts required by the existing gap writer. Validate input shape and library integrity before candidate evaluation. For example, malformed `/work/members` remains an input error even when the action is unknown. Live authority or a corrupt ownership relation remains an operation error in the outer `Result`. Use `CandidateFault` only for faults attributable to evaluating an otherwise potentially applicable candidate.

**Within one candidate, required calls form a conjunction.**

| Required outcomes gathered | Combined outcome |
| --- | --- |
| Any definite guard, required-row, or applicability rejection | `Disqualified`, with the existing structured evidence merge |
| No decisive rejection and at least one fault | `CandidateFault`, with canonical reduction across independent faults |
| Every required operation succeeds | `MatchedCandidate`, retaining owned frame evidence and any viable descendant competition needed by final resolution |

Use `Disqualified > CandidateFault > MatchedCandidate` for this conjunction. The status reduction is associative, commutative and idempotent. Keep successful child values stored by their declared ordinal so evaluation order never changes layout. On a fault, skip operations requiring its missing result and continue independent required siblings. A definite rejection permits stopping that candidate once no remaining evaluation is needed for the existing rejection evidence. An unresolved guard is a fault, never a false predicate.

- A pinned `TemplateCall::bind` returns either proved parameters plus a member binding or a typed evaluation failure. `TemplateDefinition::bind` returns typed missing, unexpected, or conflicting parameter evidence. Guard false and unavailable required row are definitive eligibility outcomes. Checked arithmetic and copy geometry retain the original pointer.
- Split mapped processing into branch applicability/selected work and materialization of results and reductions. For each row, select only among true guards. A failed guard with no definitive answer about the row remains unresolved. Any independent required row/descendant rejection can still disqualify the candidate. Preserve branch ambiguity as an evaluative fault and retain the original validation rule for multiple applicable branches. Apply the same required-call reduction inside an emitted child’s descendant tree. Root copy, result/reduction arithmetic, and successful child placement all contribute to the same candidate’s final eligibility.
- Keep nested **alternative** selection separate. Two proven distinct viable child realizations contribute competition evidence. A required sibling can still disqualify the full parent. Publish ambiguity only for viable candidates after all required work is qualified.

**Across alternatives, combine by evidence and finalize once.** A matched realization contributes its typed equality class and stable addressed representative. Equivalent choices retain the minimum existing `frame_address`. Two distinct viable classes yield `ambiguous_template /selection` and keep the current site policy with a deterministic tie-break. Fault-only candidates cannot mask either a unique winner or true ambiguity. If there are zero viable realizations, retain a fault from a potentially applicable candidate if one exists. Otherwise render the merged rejection gap. A rejected alternative supplies no authority to erase a different candidate’s fault.

For fault-only reduction choose the minimum stable tuple `(public error-code name, pointer, detail, stable source identity)`. Derive source identity from existing definition/frame/entry identities where available, with a stable typed declaration key for legacy input. Output the original code, pointer and detail of the chosen fault. Comparing the diagnostic triple first makes its result independent of positional source IDs. Keep public operation pointers such as `/copy/operand_bytes` and `/expression/add` free of iteration-order annotations. Gap cut fields continue to express real declared paths, binding addresses and caller qualification. Their structural evidence merge is separate from fault selection. [Existing gap shape](/home/prologue/src/engine/core/templates/selection.cpp:578), [Existing rejection merge](/home/prologue/src/engine/core/templates/selection.cpp:299), [Frame address](/home/prologue/src/engine/core/templates/identity.cpp:244)

**Trace of the locked vectors**

- **`01a` observation replay.** At A’s small observation `(4,1)`, A completes and instantiates. At B’s `(INT64_MAX,2)`, A’s fixed `width+1` yields a candidate fault and the independent mapped guard definitely rejects A. Its local conjunction is `Disqualified`, so B remains selectable and the merged library replays. In the mirror, mapped `new_tokens+1` faults and fixed `width<=16` rejects A. Keep both controls, including only removing B’s observation and only changing A’s fixed argument to `width`. Validate owned observations and then replay against the whole qualified selection index. [Locked `01a`](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:60), [Existing observation replay](/home/prologue/src/engine/core/templates/validation.cpp:311)
- **`01b` required siblings.** At `width=2^60`, the `fp16[4,width]` copy needs `2^63` bytes. In either order an independent false `width<=16` guard wins the conjunction, for both ordinary fixed children and descendants of one mapped member. With that guard true and only the copy viable, return its `overflow /copy/operand_bytes`. With B viable, choose B in either alternative order. With two distinct viable implementations plus a fault, report `ambiguous_template /selection`. An otherwise required sole `INT64_MAX+1` retains its original expression diagnostic. Add a separate two-fault/no-winner permutation to exercise bit-identical code, pointer and detail selection. [Locked `01b` and precedence](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:61)

### 3.3 Typed comparison, repeated subfamilies, and packing witnesses

The current family key erases definition and guard, then adds interface and foreign binding context. Realization equality erases different fields and evaluates both sides at the actual point. Preserve both notions explicitly. [Family assembly](/home/prologue/src/engine/core/templates/selection.cpp:37), [Family sharing](/home/prologue/src/engine/core/templates/selection.cpp:87), [Realization comparison](/home/prologue/src/engine/core/templates/selection.cpp:249), [Local frame fields](/home/prologue/src/engine/core/templates/library.cpp:434)

| Value | Fields and equality |
| --- | --- |
| `FamilyKey` | Typed action and condition, structural call path, local site/binding projection excluding definition and guard, the effective state contract for a named input, communication with peers projected out only in the existing `required_peers` case, qualified interface, and ordered foreign allocation/tensor effects including row path. Include incoming argument expressions and row call when present. Keep caller definition as the existing subfamily partition. |
| `RealizationKey` | Compared local site, bindings, resources, tensors, state/input/slots, communication, allocations and generations. Exclude guard, definition number, constants and rebinding after their separate applicability/authority checks. Compare resolved repeats, copy/port geometry, packing shape/range evidence, and call arguments at the actual point. Retain child order. A mapped child compares the complete typed frame structure with the old field semantics, and a fixed child compares its bound inputs and recursive realization. |
| Supporting values | Replace `child_contracts` and observed-sharing projections with precise typed child-call, resource and access values. Child import endpoints stay excluded only from the existing child-contract projection. Keep expression canonical comparison semantics including commuted binary operations. Preserve strict scalar kind and exact equality for any canonical extension atom. Intern an uninterpreted atom once at ingress if identity equality needs it. |

Use defaulted equality on these owned projections. Use explicit ordering or an ordered interning key where existing maps require it. Use the digest writer for wire identity and existing minimum-address choice, outside semantic comparison. Prove parity for foreign aliases, changed descendant binding, state rights, caller specialization, equivalent candidates and observed attribution. [Observed child sharing](/home/prologue/src/engine/core/templates/selection.cpp:100), [Foreign bindings](/home/prologue/src/engine/core/templates/selection.cpp:137), [Observation attribution](/home/prologue/src/engine/core/templates/selection.cpp:641)

**`R3-ASTRA-06` memo.** Keep it inside one selection request. The key is `(FamilyId, relative CallSiteId, BoundParameters, MemberViewKey)`. The call-site identity includes the qualified declaration and applicable call role/path semantics. The member key includes its request-local owner and ordered slice or original row sequence, with the active map input when relevant. Work, state inputs, immutable library and authority snapshot are captured by the request owner. Any per-subproblem variation becomes a key field. Store an immutable relative result with stable source evidence, and reattach diagnostic paths/caller prefixes on use. Preserve distinct guards and candidate alternatives inside a family. Cache complete misses and faults only after this relative form is established. If result size or context makes a key unsuitable, compute it normally.

A bounded, request-local ordered table is sufficient. Start with a maximum of 4,096 entries and a bounded total retained key/result footprint, measured against the existing JSON/request budgets. At capacity, continue uncached with identical semantics. Share frame proof witnesses during resolution and materialize the successful output once. The ledger’s `2^d` chain repeats the same semantic subproblem twice per level. With these exact keys, its distinct family resolutions grow with depth and hits remove repeated leaf work. Compare enabled/disabled caching on duplicate depth chains, reversed inputs, different guards/member slices, and a budget-exhaustion control. Assert equal public outcomes and count actual resolver bodies, leaf evaluations and hits. Keep wall-clock measurements separate from the deterministic operation-count assertion. [Deferred memo case](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r3.md:60)

**`U4-SI-03` packing witness.** The current quotient/remainder test is necessary for capacity. It is insufficient evidence that both realizations admit one identical concrete work item. Convert `require_witness` into typed binding of one `WitnessInput{parameters, work}` on both sides. Use existing actual observations and shared input-binding semantics for candidate work, with a bounded enumeration of evidence already available. Use the same `RowPacking::bind` rules for exact row count, row extent, region lengths, actual coverage and requested output size. If one side fails or concrete common members are absent, record an internal witness failure and continue within the existing bound. A checked common work item plus unequal realized bodies can produce `ambiguous_template /guard`. An unresolved or absent common witness produces `unproven_template`, unless an independent proof establishes disjointness. Keep the current overlap wire row shape, pair budget 4,096 and point budget 128. Test separate `{16}` and `{17}` fills, the real common 16-row conflict, and the existing 33/17/16 geometry cases. [Deferral and exact distinction](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r4.md:44), [Capacity check](/home/prologue/src/engine/core/templates/selection.cpp:188), [Concrete packing proof](/home/prologue/src/engine/core/graph/state.cpp:98), [Overlap loop](/home/prologue/src/engine/core/templates/selection.cpp:665)

### 3.4 Owner-scoped graphs, reference sums, and serial chains

Use `LocalEventRef{EventId}`, `ImportedSlotRef{ImportSlotId}`, and `ChildExportRef{ChildSlotId, ExportId}`. The decoder reads the current `event/child/imported` shape and rejects `imported` with a child. Resolve each export through its actual child table. Retain mapped-child and member-edge role rules after decode, where the owning definition has both facts. Serialize the same legacy record and addressed references. Use `RepeatSpec = variant<FixedRepeat, SymbolicRepeat>` with `PositiveRepeat` in `FixedRepeat`. Reject simultaneous presence of `repeat_count` and `repeat`, including explicit `1`. Preserve default-one omission and evaluate symbolic repeats through the checked positive factory. [Reference reader](/home/prologue/src/engine/core/templates/library.cpp:136), [Repeat exclusivity](/home/prologue/src/engine/core/templates/library.cpp:235), [Reference qualification](/home/prologue/src/engine/core/templates/validation.cpp:25)

Separate graph builder rows from frozen graph storage without creating a second graph engine. Reuse existing adjacency and table order. Introduce `EventId`, `ResourceId`, and `ScopeId` in computation across the affected domains, with `ExternalEventId` and `ExternalScopeId` used for wire mapping. Graph, reachability and interface builders share a CSR owner with sorted deduplicated endpoints, `size_t` offsets, and `span<const EventId>` rows. Certify acyclicity at each newly built topology, and carry deterministic topological order. Projection’s two checks surround a mutation, so retain the corresponding two proof points. For ports, separate genuinely exclusive wait, rendezvous, and signal payloads where the existing rules establish exclusivity. Retain direction, relation, optional tensor/state facts, and independent authorization in their meaningful dimensions. [Graph ports](/home/prologue/src/engine/core/graph/graph.hpp:24), [Port invariants](/home/prologue/src/engine/core/graph/graph.cpp:656), [Graph topology and order](/home/prologue/src/engine/core/graph/graph.cpp:733), [Projection mutation](/home/prologue/src/engine/core/graph/projection.cpp:462)

**`U4-SI-01`.** Use one `qualify_serial_lane` operation on actual same-lane events, deduplicated internal `Order` links, and work start/finish links. Process events in deterministic topological order. Require an explicit link from each lane event to the next and require charged work to finish at the next lane boundary where applicable. Extra transitive links are harmless when the explicit chain exists. A single source and sink are insufficient. In `{H,P,Q,T}` with `H→P`, `H→Q`, `P→T`, `Q→T`, either ordering of `P,Q` lacks its consecutive link. Qualify the member lane before exposing its head/tail exports, including standalone and single-member resolutions. Selection consumes the resulting `SerialLaneChain` when checking tail-to-head order across members. Keep cycles distinct from invalid or discontinuous serial lanes. Test no-map, `K=1`, mapped cross-slot cases, and a valid chain with an extra transitive edge. [Graph’s existing explicit-chain rule](/home/prologue/src/engine/core/graph/graph.cpp:780), [Current source/sink-only summary](/home/prologue/src/engine/core/templates/interface.cpp:128), [Cross-member adjacency check](/home/prologue/src/engine/core/templates/selection.cpp:544)

**Work and invocation ownership.** Build and validate an owning `BoundInvocation` with immutable environment/work, selected owner frame, resources, named storage and live state and signal bindings. `TemplateCall::bind` consumes a typed member view. Capture `auto parent_work = parent.work` as a shared immutable owner before appending to `graph.scopes`; append can reallocate rows. Read unchanged child work through that owner. Row and emitted-member requests each construct only their distinct narrowed context. Mapped result/reduction publication creates one new work value at the parent that owns it. Validate certificate attenuation, generation, byte coordinates, scope, range and target authority when the actual invocation binds them. Stage origin IDs alongside graph rows and publish both only after successful final qualification. [Current repeated copy](/home/prologue/src/engine/core/templates/instance.cpp:69), [Mapped result installation](/home/prologue/src/engine/core/templates/instance.cpp:100), [Certificate verification](/home/prologue/src/engine/core/templates/bindings.cpp:120)

### 3.5 Native adapter and complete exception-removal ledger

`sglang::parse_contract(std::string_view) -> Result<SglangContract>` verifies the shared declaration and yields sorted immutable action, port, signal, resource, collective and opcode tables. Compute raw identity from embedded bytes and canonical identity from the verified ingress document once. Retain immutable byte access, the two computed identities, and the typed tables. The document is released after construction. If a wire document is needed for validation output, encode it at the boundary from typed records and preserved declaration order. `require_action` uses allocation-free comparison on success and returns `invalid_reference /action` on failure. Keep `sglang::read_library` responsible for addressed-library and overlap semantics. `Framework` receives/returns owning values or checked references. Its lookup result can be `Result<std::reference_wrapper<const Framework>>`. Replace both worker constructor parsing and native action construction with checked factories. [Embedded declaration and action lookup](/home/prologue/src/engine/adapters/sglang/contract.cpp:45), [Native library qualification](/home/prologue/src/engine/adapters/sglang/contract.cpp:178), [Registry signatures](/home/prologue/src/engine/adapters/registry.hpp:12)

The table records explicit `throw`, `try`, and `catch` hits on the pinned baseline. Prefixes are `E = src/engine`, `C = E/core/contracts`, `G = E/core/graph`, `T = E/core/templates`, and `A = E/adapters/sglang`. Lines include rethrow and handler predicates when the source puts them on their own line.

| File | Baseline lines | Replacement owner |
| --- | --- | --- |
| `C/checked_duration.hpp` | `13,20,25,31` | Numeric factories and checked operations |
| `C/json.cpp` / `json.hpp` | `.cpp:261,277`; `.hpp:32,114,118,156,163,168` | Cursor and byte reader, checked dynamic object assembly, isolated legacy conversion |
| `C/expression.cpp` | `55,57,93,97,110,112,115,119,164` | Expression parse/evaluate results and checked arithmetic |
| `C/serving.cpp` / `sha256.cpp` | `13`; `88` | Checked settings and digest finalization |
| `G/wire_ids.hpp` | `20,32,47,58` | Owner resolution and checked dense index |
| `G/graph.cpp` | `31,223,233,408,545,562,568,581,587,595,611,614,620,624,627,638,646,650,658,659,661,663,665,670,677,680,688,690,694,698,708,713,714,717,719,727,743,745,747,754,756,758,765,768,784,786,790,794,811` | Closed row parsing, graph/output results and topology/lane qualification |
| `G/types.cpp` | `24,30,35,64,65,68,85,102,117,144,148,154,159,165,201,212,216,219,269,272,274,283,290,295,331,333,335,339` | Typed kinds, tensor geometry, communication rules and serialization boundary |
| `G/state.cpp` | `19,22,36,43,60,80,89,99,102,104,110,113,121,131,145,169,174,189,196,200,222,230,232,235` | Admitted work, range, packing and state factories/results |
| `G/observation.cpp` | `16,23,32,49,52,64,70,73,76,88,104,106,109,126,151,153,163` | Observation factory and measurement qualification |
| `G/projection.cpp` | `61,106,185,212,384,386,398,412` | Projection results and coarsening qualification |
| `T/member_map.cpp` | `37,44,60,63,67,73,75,85,111,114,136,139,146` | Compiled branch/reduction program and typed evaluation |
| `T/guard.cpp` | `17,21,197,198,203,204` | Finite guard factory and explicit unresolved overlap proof |
| `T/selection.cpp` | `78,196,202,240,398,496,500,507,529,575,591,593,623,631,660,715,718,722,724,725,730,732,733,737` | Typed family/realization/witness operations, candidate reductions and gap writer |
| `T/interface.cpp` | `95,98,102,119,195,212,246,378` | Checked endpoint resolution, serial lanes and causal proof |
| `T/library.cpp` | `28,33,39,45,62,74,240,375,383,470,472,479,499,518` | Versioned library and receipt factories, resolved closure |
| `T/validation.cpp` | `21,27,32,34,36,46,53,62,66,72,77,85,87,92,98,102,106,108,111,114,131,139,159,161,164,171,179,185,187,190,193,203,213,225,231,233,245,250,255,259,261,263,279,282,286,293` | Definition, frame, observation and coverage proof owners |
| `T/bindings.cpp` | `22,258,286,360` | Typed binding evidence and current authorization |
| `T/instance.cpp` | `45,47,50,51,55,58,150,156,167,192,198,252,333,345,413,415` | Checked invocation factory, fresh graph and output geometry |
| `T/local.cpp` | `49,56,130,146,168,176` | `Result<optional<DefinitionId>>` or checked link/rebinding outcome |
| `T/production.cpp` | `145,326,382,433,434,444,470,480,482,510,518,526,554,614,617` | Checked compilation, local typed builders and source qualification |
| `T/entries.cpp` | `56,187,307,309,310,311` | Qualified source topology and entry extraction |
| `A/contract.cpp` | `27,33,36,42,52,59,76,79,88,106,108,117,123,133,139,147,175,182` | Typed declaration/asset ingress and native library validation |
| `A/actions.cpp` | `38,41,44,57,63,66,70,86,88,99,111,127,147,154` | Typed invocation, checked input/output binding |
| `A/workers.cpp` | `21,25,28,33,36,39,60,64,70,72,76,80,98,107,142,147` | Target environment and live authority factories |
| `A/templates.cpp` | `29,129,134,146,170,206,218,254,333,379,381` | Closed native action and worker declaration ingress |
| `E/adapters/registry.cpp` | `21,34` | Result-based framework lookup and shared-framework proof |

Audit implicit failures in each migrated TU as well. `.at()`, `std::get`, `expected::value()`, collection-size narrowing and checked file writes must be justified by a local type/shape proof or converted to explicit results. A successful `Result` permits dereference. A constructor-private tag and its qualified owner permit lookup. Allocation and unexpected system failures remain subject to existing process containment. Preserve explicit `internal` reporting for missing programmer invariants unless the invariant is actually proved unreachable. [Current JSON throwing access](/home/prologue/src/engine/core/contracts/json.hpp:95), [Gate checklist](/home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md:21)

### 3.6 Stage 3/5 and CLI dependency closure

Use one outbound `core/legacy/stage25_bridge.hpp` for `value_or_throw(Result<T>)`, `DiagnosticError`, legacy `TemplateGap` translation, and the handful of **legacy** integer/duration call shapes that still consume wire values or primitive durations. Give individual wrappers explicit Stage 3 or Stage 5 retirement labels. Cleanroom APIs expose only the typed spelling. Where an existing external consumer already has a public `Result` path, handle it directly. Keep graph/table conversions to mechanical read accessors at consumption sites. The synthetic CPU message graph uses the ordinary checked builder and the same edge/work descriptors. It needs neither a second graph type nor a new serving protocol.

| Baseline consumer path under `src/engine/` | Exact boundary access to close | Modification |
| --- | --- | --- |
| `core/serving/sglang_session.cpp`, `sglang_session.hpp` | `cpp:18–20,35–44,112–145,162–168`; `hpp:8` | Put the existing `ActionGraphs` compatibility subclass here, wrapping result-returning cleanroom `NativeActionGraphs`. Translate failures at its old virtual signatures. Switch participant and cost binding to frozen library accessors. Stage 3 removes the virtual wrapper. [Session](/home/prologue/src/engine/core/serving/sglang_session.cpp:35) |
| `core/serving/action.hpp`, `action_graphs.hpp`, `control.hpp` | `action.hpp:3,5`; `action_graphs.hpp:9,20–24`; `control.hpp:12` | Keep interface shapes where the new concrete wrapper suffices. These are include consumers and need no signature edit solely for the transition. [Action interface](/home/prologue/src/engine/core/serving/action_graphs.hpp:15) |
| `core/serving/controller/native.cpp`, `controller/cpu_messages.cpp`, `controller/delivery.{hpp,cpp}` | `native.cpp:321,409`; `cpu_messages.cpp:78,83–91,115`; `delivery.hpp:12`; `delivery.cpp:3,22` | Retain controller dispatch. Route remaining old integer construction through the boundary, and build CPU message graphs through the checked builder. Delivery headers remain include consumers if their types are unchanged. [CPU message graph](/home/prologue/src/engine/core/serving/controller/cpu_messages.cpp:78) |
| `core/serving/session.cpp`, `service_times.cpp`, `service_times.hpp`, `execution_inputs.cpp`, `execution_inputs.hpp` | `session.cpp:9,69–75`; `service_times.cpp:1,10–11,37–52,63`; `service_times.hpp:41`; `execution_inputs.cpp:14,31,126,200–237,269–329`; `execution_inputs.hpp:31` | Switch graph rows, work coordinates and duration calls mechanically. Preserve `CostGap` catch at `service_times.cpp:52` and the old given/measured cost choice. [Service timing](/home/prologue/src/engine/core/serving/service_times.cpp:37), [Execution inputs](/home/prologue/src/engine/core/serving/execution_inputs.cpp:200) |
| `core/serving/execution/timeline.cpp`, `timing.cpp`, `communication.cpp`, `dependencies.cpp` and corresponding headers | `timeline.cpp:1,5,42,114–251`; `timing.cpp:10–11,15–49`; `communication.cpp:12–50,91`; `dependencies.cpp:13–25,96–154,201–208,272–275`; headers `timeline:19,49`, `timing:26,36`, `communication:17,24–25`, `dependencies:28` | Replace row and ordinal accesses and use proved duration translation at its existing seam. Keep the stage-owned execution scheduling and dependency representation. Headers can retain their graph parameter signatures. [Timeline](/home/prologue/src/engine/core/serving/execution/timeline.cpp:114), [Timing](/home/prologue/src/engine/core/serving/execution/timing.cpp:15), [Communication](/home/prologue/src/engine/core/serving/execution/communication.cpp:12), [Dependencies](/home/prologue/src/engine/core/serving/execution/dependencies.cpp:96) |
| `core/serving/execution/observer.hpp`, `resources/kv_pool.hpp`, `resources/service.cpp` | Observer `10,14,20–21`; KV `10`; service `3,39,52,122` | Preserve observer and KV headers as include consumers. Shift service integer extraction only where it currently calls the legacy binding API. [Service](/home/prologue/src/engine/core/serving/resources/service.cpp:39) |
| `core/performance/work_costs.cpp`, `work_costs.hpp`, `work_features.cpp`, `work_features.hpp`, `service_model.cpp` | `work_costs.cpp:1,10,12,30,234–262,310–312`; `.hpp:19,23,41`; `work_features.cpp:1,26,39–69,137`; `.hpp:15–16,62–67`; `service_model.cpp:14,54` | Translate checked repeats, graph rows, definition/origin views and arithmetic results at the Stage 5 seam. Preserve service-model math and `-ffp-contract=off`. Keep the existing frozen generated cost table. [Cost loop](/home/prologue/src/engine/core/performance/work_costs.cpp:234), [Work features](/home/prologue/src/engine/core/performance/work_features.cpp:26), [Model build flag](/home/prologue/src/engine/CMakeLists.txt:75) |
| `core/legacy/json_io.cpp`, `json_io.hpp`, `serving_io.cpp` | `json_io.hpp:17–20,88–89`; `json_io.cpp:137,240`; `serving_io.cpp:11–32` | Keep the legacy DOM conversions, reader boundary and `system_error` catch. Point moved exception/accessor spellings to the bridge. Retain the single direction from legacy into cleanroom. [Legacy conversion](/home/prologue/src/engine/core/legacy/json_io.hpp:17) |
| `tools/commands.cpp`, `execution_trace.cpp`, `execution_trace.hpp` | `commands.cpp:1,27–42,58–82,120,127–179,195–250,288–290,334–350`; `execution_trace.cpp:8,11,65,77,96,109,119`; `.hpp:27–28,58` | Decode, call and serialize through existing command boundaries. Propagate structured faults to the process owner, preserve writer cleanup at `commands.cpp:290`, and keep trace-generation arithmetic checked. [CLI commands](/home/prologue/src/engine/tools/commands.cpp:147), [Trace identity](/home/prologue/src/engine/tools/execution_trace.cpp:65) |
| `tools/local_graphs.cpp`, `serving.cpp`, `main.cpp` | `local_graphs.cpp:17–21,30–51,82–131,134–149`; `serving.cpp:20–27,105–118,162–189,201–209,224–235`; `main.cpp:10,18–26` | Use the new graph, registry and library results. At local expand and process catches, preserve existing error record, stdout/stderr and exit handling. Continue emitting legacy gap payload from the bridge at the existing catch points. [Local builder](/home/prologue/src/engine/tools/local_graphs.cpp:30), [Serving load](/home/prologue/src/engine/tools/serving.cpp:105), [Process boundary](/home/prologue/src/engine/tools/main.cpp:18) |

Treat includes, direct and transitive member accesses, argument/return types, and catches as independent closure checks. Run a touched-symbol search against all four consumer directories, then build the full `prologue_core` and both ELFs as well as standalone `prologue_templates` and `prologue_sglang` consumers. Independent cleanroom compilation alone would miss a broken serving or cost caller. [Build target relationships](/home/prologue/src/engine/CMakeLists.txt:53), [Standalone consumer links](/home/prologue/src/engine/CMakeLists.txt:167)

## 4. Slices 4–5 · Python boundaries, recovery, and ABI

### 4.1 Shared contract and observation

The SGLang reader uses frozen, slotted, keyword-only declarations. The following is the complete record inventory. Each record is closed, required fields have no defaults, and keys are resolved by `index_rows` or the explicitly named table rule. Order is preserved for wire output. [Current Python contract](/home/prologue/src/python/prologue/common/sglang_contract.py:103), [Current C++ contract](/home/prologue/src/engine/adapters/sglang/contract.cpp:50)

| Record | Exact fields and owner checks |
| --- | --- |
| `ContractDeclaration` | `schema_version: Int64`, `framework: NonEmptyStr`, `framework_protocol_version: Int64`, `action_kinds: tuple[ActionKind,...]`, `control_ports: tuple[ControlPort,...]`, `signals: tuple[Signal,...]`, `resource_calls: tuple[ResourceCall,...]`, `collective_payload_consistency: tuple[Collective,...]`, `ipc: Ipc`. Explicit version check for `(2,"sglang",2)` preserves `UNSUPPORTED_VERSION` for version claims. |
| `ActionKind` | `id: NonEmptyStr`, `role: ActionRole`. Enum members are `scheduler`, `worker`, `resource`, `communication`. Unique `id`. |
| `ControlPort` | `id: NonEmptyStr`, `direction: Direction`, `use: PortUse`, `payload: PortPayload`. `Direction` is `input/output`. `PortUse` is `control/data/metadata/signal/state`. `PortPayload` is `unit/tensor/metadata/signal_ref/state_ref`, paired in that order. Unique `(id,direction)`. |
| `Signal` | `id: NonEmptyStr`, `port_id: NonEmptyStr`, `gate: SignalGate` with `input/completed/pd_ready`. Unique `id`. Resolve to an input signal port for `input`, an output signal port otherwise. Keep the gate’s interval and side rules. |
| `ResourceCall` | `op: NonEmptyStr`, `operation: NonEmptyStr \| None`, `resource_kind: ResourceKind`. The operation key is required. Kinds are `slots/pages/evictable_tokens/protected_tokens/prefix/worker`. Unique `(op,operation,resource_kind)`. |
| `Collective` and `PortRef` | Collective has `operation: NonEmptyStr`, `rule: PayloadRule`, `ports: tuple[PortRef,...]`. Port reference has `id: NonEmptyStr`, `direction: Direction`. Rules are `uniform/split/expert/p2p`. Unique operation and unique reference pair within it. Resolve references to data or metadata, require both directions, and require the exact existing `8/3/2/1` operation partition, with `transfer` as the only `p2p`. |
| `Ipc` and `WorkerOpcode` | IPC has `management_opcodes: tuple[ManagementOpcode,...]`, `worker_opcodes: tuple[WorkerOpcode,...]`. Management is the exact four-member set `hello/run_job/cancel_job/shutdown`. Worker row has `op: NonEmptyStr`, `role: WorkerRole`, `body_tag: NonEmptyStr`. Roles are `engine_to_broker/broker_to_engine/rank_call`, unique `(role,op)` with exact `role.op` tag. |

Parities to pin in the same mutation fixtures:

- Existing paired cases retain `invalid_value /action_kinds/id`, `/control_ports/id`, `/control_ports/use`, `/control_ports/payload`, `/signals/port_id`, `/resource_calls/op`, `/resource_calls/operation`. A missing referenced signal port uses `invalid_reference /signals/port_id`.
- Newly surfaced record-kind, missing and unknown-field failures use `invalid_value` and the escaped location. Duplicate row errors use `conflict` at the duplicate occurrence. Compare first failure order for inputs with multiple errors as well as isolated mutations. Keep a small contract boundary mapping for documented aggregate fields, rather than contaminating the common schema codec.
- Invalid declared version uses `unsupported_version /sglang_contract`. A wrong framework string or wrong type previously traversed different C++/Python checks. Specify and fixture the shared result before replacing the readers. Use `invalid_value /framework` for an invalid token, with version errors kept at the established aggregate location. Pin collective operand absence/wrong use, management set mismatches, and worker body tag failures on both sides. [C++ token and version order](/home/prologue/src/engine/adapters/sglang/contract.cpp:50), [Python version order](/home/prologue/src/python/prologue/common/sglang_contract.py:103), [Golden mutation suite](/home/prologue/src/engine/tests/stage2.py:545)

The Python JSON lexer hooks currently raise before a parent path is known. For structured byte-decoder parity, keep stdlib JSON syntax handling and supplied byte bounds. In the diagnostic path, let the hooks retain numeric tokens and ordered pairs until one bounded, path-aware normalization walk verifies duplicates, NUL/Unicode, integer range, finite real conversion, depth and nodes. Normalize exactly once to plain JSON before schema parsing. Very long integer tokens can be rejected lexically as int64 overflow without relying on Python’s integer-string limit. Keep an existing-compatible `decode_json` API for unrelated consumers and do not alter `canonical_utf8`, encoders or digest prefix code. Shared fixtures should distinguish syntax errors, scalar range errors, duplicate object keys and schema-level errors. [Python lexer hooks](/home/prologue/src/python/prologue/common/io.py:35), [Python byte entry](/home/prologue/src/python/prologue/common/io.py:100), [Native numeric/structural decode](/home/prologue/src/engine/core/contracts/json.cpp:28)

`ScopeParameters` consumes a parsed geometry term, not raw integer/list ambiguity. Read exact int64, reference name, or supported operator/operands at the ingestion of shape or argument rules. Reject `bool` in an integer dimension before `resolve`, `local`, or `render` sees it, including nested operands and scope constants. Preserve symbolic binding and positional expression output through the existing typed recursion. The active consumers are runtime capture and SGLang communication observation. Keep their `bind/local/render` entry shapes and land the fixture in the current suite. [Current Boolean acceptance](/home/prologue/src/python/prologue/common/observation.py:32), [Literal matching and rendering](/home/prologue/src/python/prologue/common/observation.py:58), [Runtime capture consumer](/home/prologue/src/python/prologue/integrations/runtimes/pytorch/capture.py:47), [SGLang expression consumer](/home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/communications.py:459)

### 4.2 Release, store, readback, and native launch

**Release parsing.** Use closed records for `CurrentRelease`, `PendingRelease`, `ReleaseHeader`, catalog shard references, the v2 envelope, addressed definition/interface/frame/entry headers, binding headers, `ImportReceipt`, and overlap rows. `ImportReceipt` has version `2` and the current six SHA-256 fields. Model overlap rows as normal qualification or budget marker. Model resource/binding/caller IDs as exact integers or digest tokens in the file format that owns them. Resolve addresses by lookup with field locations. Keep legacy projection and frame structure validation, strict bool/int/float equality, address confinement, sorted entry indexes, and receipt-to-certified-frame linkage. The `template_projection` façade may continue returning a wire dict for explicit legacy presentation and verifier consumers. Its internal structural traversal consumes typed records. [Addressed layout](/home/prologue/src/python/prologue/host/libraries/release.py:32), [Receipt fields](/home/prologue/src/python/prologue/host/libraries/release.py:87), [Overlap structure](/home/prologue/src/python/prologue/host/libraries/release.py:254), [Manifest and shard readers](/home/prologue/src/python/prologue/host/libraries/release.py:344)

Python proves overlap shape, pair coverage, reference ownership and budget marker placement. C++ `sglang::read_library` remains the semantic authority. Preserve both stage-native readback paths and the existing once-per-staged-manifest qualification. Test both directions of status tampering to prove the native check runs before publication. Avoid reimplementing witness logic in Python. Preserve projection digests and byte-stream output by digesting the original admitted preimage. Writers that need omission semantics emit fields explicitly. Existing callers in CLI, replenishment, observation readback and verification keep their boundary output shapes. [Native library authority](/home/prologue/src/engine/adapters/sglang/contract.cpp:178), [Staged native read](/home/prologue/src/python/prologue/host/libraries/release.py:365), [Readback](/home/prologue/src/python/prologue/host/libraries/templates.py:141), [Verification caller](/home/prologue/src/python/prologue/verification/core/source.py:444)

**Publication recovery.** Keep the writer lock across the first recovery, expected-version and already-applied checks, candidate staging, atomic pointer change, and final recovery. Register the recovery exit before a journal write can publish then fail. Re-read the selected release inside cleanup, not at stack registration. Keep `recover`’s ancestry check and removal only if the candidate is unselected. The journal covers process death. `ExitStack` covers in-process unwind. Implement a local exit handler with the protocol below. Preserve the existing final read under lock. [Recovery predicates](/home/prologue/src/python/prologue/host/libraries/store.py:22), [Writer lock and commit](/home/prologue/src/python/prologue/host/libraries/store.py:48)

```python
def recover_after_publish(_kind, primary, _traceback) -> bool:
    try:
        self.recover(LibraryRelease(self.root))
    except BaseException as cleanup:
        if primary is None:
            raise
        raise BaseExceptionGroup("publication and recovery failed", [primary, cleanup]) from None
    return False
```

Stage files with replacement semantics so existing hardlinks stay immutable. Test failure immediately before the pointer swap, failure after the swap succeeds, primary and recovery failures together, stale expected release, duplicate increment, and next-writer recovery from an outstanding journal. At each step compare pointer, selected release ID, bytes, file reachability and inodes from an independent reader. A post-swap error leaves the committed candidate selected and recoverable.

**Templates, increments and native process.** Narrow publication and increment records to verified worker/shard descriptors, query IDs, receipts and readback outcomes. Retain lazy native loading and the two observations checked at `templates.py:145`. Keep `NativeEngineRunner.start/run/run_model` and configuration precedence. At the native fingerprint boundary, parse required `binary`, `abi_revision`, `contract_revision`, and `build`, preserving the current additive-field acceptance when no recorded exact fingerprint is expected. Keep any extra fields opaque for exact receipt comparison. After the floor upgrade, use `hashlib.file_digest` directly. Preserve inode pinning, byte budgets, timeout and process-group behavior. `SI-R4-02` remains Stage 6: the reap/drain deadline and early leader exit behavior require process-tree changes and independent lifecycle tests, outside this schema and cleanup slice. [Readback](/home/prologue/src/python/prologue/host/libraries/templates.py:141), [Increment qualification](/home/prologue/src/python/prologue/host/libraries/increment.py:96), [Native identity](/home/prologue/src/python/prologue/host/runtime/native.py:135), [Fingerprint](/home/prologue/src/python/prologue/host/runtime/native.py:206), [Reap owner](/home/prologue/src/python/prologue/host/runtime/native.py:95), [Stage 6 assignment](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/verdict.md:39)

### 4.3 Slot lifecycle and ABI

Define `Pending`, `NoBatch`, and `SelectedBatch(empty_sync: bool)` as frozen, slotted, keyword-only classes. `PipelineSlot` carries `scheduler`, `round`, `slot`, `pp_loop_size`, `selection: Selection`, and `retired_slot: int | None`. Keep native callable names and signatures used by the pinned patcher. Preserve `current_slot(scheduler)`’s identity test. A small exhaustive wire projection preserves the existing flag pairs `(None,None)`, `(False,False)`, `(True, empty_sync)` in `pipeline_calls.py`. `check_launch` requires the active scheduler and slot and a `SelectedBatch`. Guard `replace` transitions through the active scope, and keep `NoBatch` and retirement independent. [Slot state and patch linkage](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:53), [Pinned hook injection](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:59), [Wire flag projection](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py:149)

The exported `pp_slot` verifies ABI and geometry, forms the initial snapshot, and enters the following scope. Selection and retirement use `replace` and update the active context before any callback sees the new value. The scope’s reset uses the token from the original `set`, including under nested scopes.

```python
@contextmanager
def slot_scope(initial: PipelineSlot) -> Iterator[None]:
    token = _active_slot.set(initial)
    callbacks = pp_callbacks.get()
    with ExitStack() as stack:
        stack.callback(_active_slot.reset, token)

        if callbacks is not None:
            def finish(_kind, primary, _traceback) -> bool:
                try:
                    callbacks.slot_end(_active_slot.get())
                except BaseException as cleanup:
                    if primary is None:
                        raise
                    raise BaseExceptionGroup(
                        "pipeline slot and cleanup failed", [primary, cleanup]
                    ) from None
                return False

            stack.push(finish)
            callbacks.slot_begin(initial)
        yield
```

`slot_end` sees the latest active snapshot and runs before reset even when `slot_begin` raises. Retain a narrow callback protocol for begin, selected and end. Preserve existing same-slot nesting restoration, loop size/next-slot checks, callback rejection type, and empty synchronization. Test `slot_begin` failure, `slot_end` failure, dual failure, nested context, and restoration after normal completion. [Existing ordering](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:72)

Encapsulate `_failure` and `_verified` in one module-private process verifier. Public `raise_if_failed`, `remember_failure`, `activation`, `verify_loaded` and `verify_callback` preserve their call signatures. Keep the first failure latched across native hooks, scoped activation and worker deactivation; retain the existing `UNSUPPORTED_ABI` diagnostic boundary for ordinary failures. Store `(identity tuple, strong references)` for the fixed watch list. Include the module, owner and unwrapped callable, code/module/default/signature attributes, keyed `__kwdefaults__` item identities, and installed path/patch markers. Comparing a fixed profile snapshot does no source I/O on a hit. The watch count is fixed and keyword-default traversal is proportional to the small watched dictionaries; content mutation of a keyword dictionary must still change the key. On a miss, verify live origin and signatures before publishing the snapshot. Keep any synchronization scoped to state publication and activation, with existing synchronous callback semantics and no lock around native business calls. [Current latch](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:35), [Current snapshot and reload](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:91), [R3 default-mutation verification](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r3.md:38)

In `hooks.py`, register exact inverse only for acquired/performed modifications. Remove an inherited override with `delattr`, restore an instance-owned implementation with `setattr`, and unwind in reverse acquisition order. Preserve indexed propagation and its rollback. `calls.py` decodes member/order records on entry, keeps progress scoped to the current call, and preserves completion/coverage checks, including empty intermediary segments and normal returns missing the last member. Keep `pipeline_calls.py`’s portable wire projection and `control/requests.py`’s scheduler identity path working through the unchanged callback accessor. No new import of Torch, SDKs or SGLang belongs in portable paths. [Scoped restoration](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:111), [Call member ordering](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py:110), [Completion coverage](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py:348), [Control consumer](/home/prologue/src/python/prologue/integrations/frameworks/sglang/control/requests.py:102)

## 5. Acceptance vectors and receipt

Use independent truth sources. Public command fixtures specify expected status, diagnostic and writer output in advance. A separately enumerated small graph specifies expected causal paths. Frozen baseline documents and hashes establish byte conservation. Disabled-cache results and explicit counters cover memoization. Comparison with the new serializer alone cannot establish a golden byte vector. [Evidence standard](/home/prologue/docs/review-contract.md:187)

| Required family | Exact acceptance and location |
| --- | --- |
| **R5 `01a`** | In `stage2_templates.cpp` and public query/instantiate vectors in `stage2.py`, run A/B single and combined library replay, select A at `(4,1)` and instantiate it, select B at `(INT64_MAX,2)`, and run both controls plus the `new_tokens+1` mirror with the two `INT64_MAX` inputs. Assert original public outcomes. [R5 01a](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:60) |
| **R5 `01b`** | Run both required-child orders in fixed and mapped cases at `2^60` for no-winner gap; sole applicable copy overflow; B in both alternative orders; two real winners with a fault; sole required expression overflow; and a two-fault/no-winner permutation with an exact three-field diagnostic. [R5 01b](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:61) |
| **R5 `02a/02b`** | Test each false emit spelling and false skip, `K=1/2/3`, order, instance and root reachability against independently enumerated `AB*`. Add actual mixed `[A,B]` with parent reverse edge, the reverse-position chain, unknown index feasibility, actual skip of row zero, ordinary K=0 root and explicit empty effects. Pin `cycle /causality` versus `unproven_template /map_members/body`. [R5 02a/02b](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r5.md:62) |
| **U4-SI-01, U4-SI-03, R3-ASTRA-06** | Reject the diamond despite one head/tail, accept the explicit chain, and retain the cross-member serial checks. Distinguish no common concrete packing witness from the shared-work true conflict. Compare cached and uncached results, count recursive and leaf evaluations on the duplicated depth chain, and report measured time and memory. [Deferred ledger](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/verdict.md:35), [Witness cases](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-debate-r4.md:44) |
| **Map storage and v2 bytes** | Instrument parser calls under the existing test consumer: compile once, expand repeatedly with alternate members, and assert zero `Expression::read` calls during expansion. Compare `canonical_utf8(document())`, addressed records and hashes against sealed fixtures with non-normalized expression spellings, defaults, false guards and skip rows. Test all reduction identities and overflow. [Map baseline](/home/prologue/src/engine/core/templates/member_map.cpp:57), [Canonical fixture suite](/home/prologue/src/engine/tests/stage1.py:116) |
| **Codec and native provenance** | Include non-slotted derived schema, explicit `__dict__` slot, filtering of `init=False`, default factory, null versus missing, `bool` in integer and `Literal[1]`, both signed limits and `2**63`, exact enums, unknown tags and deep child failures, `a/~`, trailing-newline SHA, duplicate set/row paths, read-only mapping, and malformed raw numeric/JSON input. Compare C++/Python against manually specified code/pointer vectors. Keep the two embed digests and portable import checks. [Current shared test](/home/prologue/src/engine/tests/stage2.py:545) |
| **Release, observation and ABI** | Inject failure before/after pointer commit and dual cleanup failure, verify correct journal and reader contents, and retain both overlap tamper directions and saved/linked queries. Boolean geometry fails before evaluation. `slot_begin` failure still runs `slot_end` before context restoration. Keep native slot/order/missing-member cases, callable/default/keyword-default replacement, late loads, lifecycle retries, and no business callback after invalidation. [Publication parity](/home/prologue/src/engine/tests/stage2.py:819), [Native guards](/home/prologue/src/engine/tests/stage2.py:878), [ABI reloads](/home/prologue/src/engine/tests/stage2.py:1019), [Dual worker readback](/home/prologue/src/engine/tests/stage2.py:1856) |

**Mechanical and binary gates**

1. Compile pinned AArch64 GCC **13.3.0** in Release with `-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror`. Check every public cleanroom header and TU with standalone `-fsyntax-only -H`. Require zero `nlohmann/`, `core/legacy/`, or `<print>` exposure, zero public core `<format>`, zero `std::ranges::to`, `std::flat_map`, range formatting, or explicit object parameter syntax. Run both independent consumer links and the complete native build. [Skill toolchain](/home/prologue/.agents/skills/modern-code-paradigm/SKILL.md), [Header audit](/home/prologue/src/engine/tests/header_audit.cmake:11)
2. Apply the skill’s mechanical C++/Python searches and changed-source AST checks as verification tooling. Final cleanroom has zero Zone 2 `throw`/`try`/`catch` and zero legacy includes. Require zero expand-time `Expression::read`, zero `document()`–erase comparison, zero `release.py` broad field exception wrapper, zero `isinstance(x, int)` for migrated wire integer positions, zero stateful lazy views, and zero unchecked cross-owner or temporary borrow in the new APIs. Scope-preserving string encoders and actual legacy process catches are separately evidenced by ownership. [Mechanical gates](/home/prologue/.agents/skills/modern-code-paradigm/references/codex-guardrails-and-gates.md:21)
3. Verify `0555`, AArch64, `-static`, zero `PT_INTERP`, `DT_NEEDED`, dynamic section and version dependencies on both outputs. Record exact SHA-256 and size deltas against v5, section/segment growth where relevant, frozen asset hash and unchanged gitlink, `(1,1,1,0)` embeds, and successful openEuler native smoke. Preserve UID 65534 failure/relink atomicity and original inode/hash on failed link. [V5 ELF facts](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7), [V5 relink gate](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:23)
4. Require the three standalone C++ tests in **<2.0 s**, exactly the existing five CTests with `--parallel 5` in **<2.0 s**, and installed `prologue-cli self-check` in **<5.0 s**. Record external monotonic wall time, runner, image digest, parallelism and suite names. The sealed timings are **0.021 s**, **1.929 s**, and **2.464 s**. Require Ruff `py311`, the clean-process import probe on both pinned Python runtimes, and no runtime use of AST/`exec`/trace injection, repository bytecode residue, or NPU allocation. [V5 timing](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:20), [Self-check suite names](/home/prologue/src/python/prologue/host/cli/self_check.py:8)
5. The Stage 2.5(b) receipt records every slice’s commit, scope, release configuration, command exit, first failing fixture if any, raw timing, output hashes, pointer/digest fixtures, memo counts, and frozen-asset checks. Distinguish current measurements from predictions. Include the removal stage and remaining callers for each bridge entry. Stop at the Stage 2.5(b) boundary once these proofs pass. [Brief gates](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02.5b/brief.md:47)

**Verification limits.** This plan was read-only and used zero NPU time. I checked the sealed ELFs and tested representative cursor/materializer declarations on GCC 13.3 with `-Werror`. The proposed changes and their full-build and timing gates remain unexecuted.  
**Main risk.** Preserve the locked R5 failure precedence, exact wire preimages, and caller ownership while migrating the APIs. The sealed CTest receipt leaves 71 ms of wall-clock headroom.