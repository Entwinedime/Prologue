# Stage 2.5(a) Phase 2 Cross-Review & Synthesis (`planner-neon`)

This note cross-reviews all four independent Phase 1 treatises (`paradigm-neon.md`, `paradigm-carbon.md`, `paradigm-sol.md`, `paradigm-astra.md`), reconciles every toolchain and architectural tension, and defines the merge-ready blueprint for `.agents/skills/modern-code-paradigm/` and `docs/review-contract.md`.

---

## 1. Critical Empirical Corrections Overriding `brief.md` and Phase 1 Drafts

Four empirical findings from cross-review must become hard constraints in the final skill before Stage 2.5(b) begins:

1. **GCC 13.3.0 / libstdc++ 13.3 Absent Features (`paradigm-sol.md:19–20`, `paradigm-astra.md:5, 45`)**:
   - **Verified present** on stock GCC/libstdc++ 13.3 (`-std=c++23`): `std::expected` monadic ops (`__cpp_lib_expected == 202211L`), `views::iota`, `views::transform`, `views::zip` (`202110L`), `views::enumerate` (`202302L`), `ranges::fold_left` (`202207L`), `concepts`/`requires`, `operator<=>`, `std::variant`, `std::span`, `consteval`, `std::source_location`, `0uz`, `std::unreachable()`, and scalar `std::format`.
   - **Verified ABSENT (MUST BAN on the pinned toolchain)**:
     - **`std::ranges::to`** (libstdc++ 14.1+)
     - **`<print>`, `std::print`, `std::println`** (libstdc++ 14.1+)
     - **Range formatting `std::format("{}", some_view)`** (libstdc++ 15.1/15.2 — GIPSim `o3.hpp:43` does not compile even on GCC 14!)
     - **`deducing this`** (GCC 14+) and **`std::flat_map`** (libstdc++ 15+)
   - **Self-correction**: Both `paradigm-neon.md` and `paradigm-carbon.md` (following `brief.md:10`) listed `ranges::to` and `<print>` as available. Retract both from the pinned C++23 contract; materialize ranges with `reserve()` + explicit loop (or helper) inside an IIFE or named factory.
2. **Static AArch64 `std::format` Binary-Size Gate (`paradigm-sol.md:17`)**:
   - `planner-sol`'s paired unstripped `-static` AArch64 probes printing the same integer measured **`printf`: 639,768 B** vs. **`std::format + fputs`: 2,161,016 B** (**+1.52 MB** first-use cost).
   - **Resolution**: Do **not** adopt GIPSim's `located_format_string` (`common/log.hpp:74`) or `<format>` across cleanroom headers without a per-target ELF size delta check against the current `6,226,280 B` (`prologue`) and `4,873,304 B` (`prologue_local_graphs`) baselines. Use lightweight `std::string` / `std::to_chars` for RFC 6901 JSON pointers and diagnostic details.
3. **Python `>= 3.11` Floor Transition Gate (`paradigm-sol.md:22`, `paradigm-astra.md:246`)**:
   - Container runtimes are Python `3.11.15` (SGLang/Control/Collector) and `3.12.3` (Modeling/Host), **but** `pyproject.toml:8`, `docker/images/sglang/pyproject.toml:8`, Ruff `target-version` (`pyproject.toml:28–30`), `src/engine/CMakeLists.txt:134`, and the bare-host openEuler `3.10.2` smoke (`build-receipt.md:61`) currently pin **Python 3.10**.
   - **Resolution**: Stage 2.5(b) **Step 0** must explicitly align packaging metadata, Ruff `py311`, CTest discovery, and bare-host smoke policy before any `StrEnum` / `Self` / `assert_never` / `ExceptionGroup` / `except*` code lands in `common/` or `host/`.
4. **Two-Layer Torch Import Isolation (`paradigm-astra.md:5, 593`)**:
   - Portable entry points (`common`, `host`, `verification`, `workers.plugin`) import cleanly without `torch` today, yet 18 Python modules contain module-scope `import torch`. Enforce **both** a fresh-process `sys.modules` runtime check on portable entry points and a diff-scoped AST import check banning module-scope `torch`/`torch_npu`/`sglang` outside `integrations/frameworks/sglang/`.

---

## 2. Best-of-Breed Contributions & Peer Corrections

| Source | Strongest Unique Idioms to Adopt into Canonical Skill | Subtle Flaw / Overreach to Correct Before Merge |
| :--- | :--- | :--- |
| **`planner-sol`** | (1) Empirical GCC 13.3 + Python 3.11.15/3.12.3 compilation/execution probes & `+1.52 MB` static `std::format` measurement.<br>(2) `Id<Tag, uint32_t>` with **private constructor friended only to `IndexedTable`** (prevents forging `Id{999}` in Zone 2), `static_assert(!std::same_as<T, bool>)`, `std::hash<Id>`, and **`operator[](Id) const && = delete`** preventing dangling spans from temporary owners.<br>(3) **Reuse existing Prologue building blocks** (`EventAdjacency` in `dependency_order.hpp:13`, `WireIds` in `wire_ids.hpp:13`, `Expression` in `expression.hpp:21`) per `review-contract.md` Minimality.<br>(4) `parse_as` clean separation of **present-nullable** (`T \| None`, no default $\implies$ key required) vs. **omissible** (`default` / `default_factory`), plus full repo-wide file inventory. | `paradigm-sol.md:398, 428` hardcodes `"kind"` as the only union discriminator key and omits explicit int64 overflow error-code emission inside the standalone codec snippet (delegating it entirely to `common/io.py`). Prefer `astra`'s configurable `Discriminator(key)` + explicit int64 bounds check for non-wire callers too. |
| **`planner-astra`** | (1) **Orthogonal vs. coupled state distinction (`L72, 418–469`)**: proved `PipelineSlot.retired_slot` varies independently of selection (`Pending \| NoBatch \| Batch(empty_sync)`), catching an over-coupling bug in both `neon` and `carbon`!<br>(2) **Safe `LibraryStore.publish` recovery (`L473–523`)**: proved unconditional `rmtree(candidate)` on exception endangers a committed release; combined `ExitStack` + `recovering(lambda: self.recover(...))` + `BaseExceptionGroup` so primary and recovery errors both survive.<br>(3) **Compiled `@cache def plan(t)` schema codec** with `Discriminator(key)`, `int64` overflow (`"overflow"`), `type(raw) is dict and all(type(k) is str ...)`, and plan-time assertion that wire dataclasses are `frozen=True, slots=True, kw_only=True`.<br>(4) **6-step Adversarial-Finding Decision Procedure (`L555–562`)**, stateful `views::transform` warning on GIPSim `o3.hpp:114` (`L26`), and `MF-01` `src/shared/cost_families.json` byte-freeze lock (`L581`). | `paradigm-astra.md:370–372` forbids field defaults in wire records (`every field required`), which forces boilerplate when optional wire fields have legitimate defaults; adopt `sol`'s `f.default` / `f.default_factory` distinction. Also clarify that `json.cpp:17` NUL-key rendering should stay frozen unless explicitly coordinated across C++ and Python golden fixtures. |
| **`planner-carbon`** | (1) Uniquely caught **`guard.cpp:198–205`** (`try { ... } catch (const DiagnosticError &)` used as arithmetic control flow!) and `selection.cpp:44–60, 248–257` (`.local_document()` + `.members().erase(...)` DOM comparison).<br>(2) **`IndexedBy(key=...)`** `Annotated` combinator (`L239–265`) turning unique-ID row lists into `MappingProxyType` with duplicate-key `CONFLICT` pointers.<br>(3) Crisp numbered **G-01..G-08** Anti-Scar Rules table directly usable in `docs/review-contract.md`. | (1) Listed `ranges::to` / `<print>` as GCC 13.3 available.<br>(2) `parse_as` (`L287–295`) uses backtracking `try/except` for `Union` (slow, loses failing field pointer) instead of $O(1)$ tagged dispatch.<br>(3) `native_callbacks` (`L361–384`) over-coupled `retired_slot` into `SlotState`; `store.py` (`L397`) proposed `stack.callback(rmtree, candidate)` which is unsafe around commit.<br>(4) `G-04` ("Zero `throw` anywhere") needs nuance: reserve `Result<T>` for expected inputs & checked math while leaving OOM/system faults at the request boundary. |
| **`planner-neon`** | (1) Complete GCC 13.3 `codec::JsonCursor` monadic API with centralized RFC 6901 `escape_pointer_token` (replacing `json.hpp:28` & `member_map.cpp:104–109`).<br>(2) Uniquely audited `member_map.cpp:37, 57–155` (`MapMembers` AST rewrite), `instance.cpp:84` (per-child deep copy of `*parent.work`), `adapters/sglang/contract.cpp:45–48, 172–176`, and `observation.py:32–75` (`isinstance(expression, int)` accepting `bool`).<br>(3) Explicit "What NOT to Copy from GIPSim" filter table (`§1.5`) including `union Relocator` UB & `#if DETAILED_STATS` constructor duplication. | (1) Listed `ranges::to` / `<print>` as GCC 13.3 available.<br>(2) `parse_as` (`L489–501`) used backtracking `Union`, lacked `@cache` plan compilation, and did not enforce `int64` bounds or `frozen/slots/kw_only`.<br>(3) Over-coupled `retired_slot` into `SlotPhase` (`L663–670`); `Id` constructor was public (`L232`) instead of private+friended to `IndexedTable` (`sol:244`). |

---

## 3. Resolving the Four Key Architectural Tensions

### Tension 1: What Belongs in Zone 1 vs. What Must Still Be Checked in Zone 2 / Runtime?
All four planners agree on **Parse Once at the Edge, Compute Over Invariants**, and `astra` + `sol` nail the crucial boundary line against over-optimistic check deletion:
- **Prove ONCE at Zone 1 (never re-check downstream)**: JSON syntax/limits/duplicate keys, closed field sets, strict scalar kinds (`bool` $\neq$ `int`), `PositiveRepeat` / `NonEmptyStr` / `Sha256Hex` shape, exclusive variant tags (`TemplateReference` $\to$ `LocalEvent | ImportedPort | ChildExport`), parsed `Expression` ASTs inside `MapMembers`, and static structural ID bounds inside an immutable owner.
- **MUST remain checked where new facts enter**: (a) **New arithmetic** (multiplying valid `PositiveRepeat * duration` or adding a target tensor version in `instance.cpp:353` can still overflow `int64`), (b) **Live authority & environment** (`bindings.cpp:120` certificates, pool generations, target resource tables, `native_patch.py:108` live module/callable replacement), (c) **Topology-mutating passes** (`projection.cpp:462` coarsening can introduce new graph relationships), and (d) **Cross-owner IDs** (an `EventId{7}` from graph A must never silently index graph B — keep IDs owner-scoped or translate explicitly).

### Tension 2: Canonical Zero-Dependency Python 3.11+ Codec Design
Merge the winning parts of all four designs into one ~115-line stdlib `prologue/common/schema.py`:
- **Plan compilation (`astra`)**: `@cache def _compile(schema)` runs `get_type_hints(..., include_extras=True)` once per model class (zero per-request reflection) and raises `TypeError` at import/plan time if a schema dataclass is not `frozen=True, slots=True, kw_only=True`.
- **Tagged sum dispatch (`astra` + `sol`)**: Support `Annotated[ArmA | ArmB, Discriminator("kind")]` (defaulting or configurable key) for $O(1)$ tag lookup with exact failing-field RFC 6901 pointers — **ban** backtracking `try/except` across arbitrary unions.
- **Required-nullable vs. default-omissible (`sol`)**: `field: NonEmptyStr | None` (no default) requires key presence while allowing `null`; `field: NonEmptyStr | None = None` permits omission.
- **Strict scalar & int64 parity (`astra` + `sol` + `neon`)**: `type(v) is int` (never `isinstance`), enforce `-(1<<63) <= v < (1<<63)` emitting `ErrorCode.OVERFLOW`, `StrEnum` membership, exact-type `Literal` matching (`True` $\neq$ `1`), RFC 6901 escaping (`~` $\to$ `~0`, `/` $\to$ `~1`), `frozenset` duplicate rejection with row ordinal (`ErrorCode.CONFLICT`), `MappingProxyType` immutable mappings, and `carbon`'s `IndexedBy(key=...)` for unique-ID tables.
- **Unified diagnostic channel**: Emit Prologue's existing `ContractError(code, detail, pointer)` directly — never wrap decoders in `except (KeyError, IndexError, AttributeError, TypeError)`.

### Tension 3: GIPSim Flat Layouts & C++23 Templates vs. Minimality, Compile Time & Static ELF Size
- **Reuse before inventing**: Build CSR adjacency on top of Prologue's existing `EventAdjacency` (`core/graph/dependency_order.hpp:13`) and wire resolution on `WireIds` (`core/graph/wire_ids.hpp:13`). Do **not** build custom placement-`new` arenas (`ir.hpp:109`) or generic reflection/schema DSLs unless profiling proves flat `std::vector` CSR is a bottleneck.
- **Header hygiene & `-static` budgets**: Keep `JsonCursor`'s non-template methods out-of-line in `core/contracts/json.cpp` (or `codec.cpp`), keep `IndexedTable` / `Id` minimal, never leak `nlohmann/` or `core/legacy/` into clean headers (`stage1_header_check`), and gate any new `<format>` usage on actual static ELF size measurement. Keep `<2.0s` (5 parallel CTests) and `<5.0s` (`prologue-cli self-check`) as hard acceptance thresholds.

### Tension 4: GIPSim Idioms to Explicitly Ban Alongside Adopted Ones
The skill must include a crisp **Adopt vs. Ban** table so builders do not copy GIPSim's simulator shortcuts:
- **Ban from GIPSim**: `logger.fatal() -> std::abort()`, uncaught DOM `.at()` in constructors, stateful lambdas inside `views::transform` (`o3.hpp:114`), process-global raw `new`/`delete` arenas (`ir.hpp:117`), `union` type-punning (`input.hpp:61`), `#if`-duplicated constructors (`o3.hpp:85–184`), unchecked `dynamic_cast` (`o3.hpp:188`), `string_view::data()` passed to C-string POSIX APIs (`file.hpp:171`), and `std::unreachable()` on unvalidated wire values.

---

## 4. Recommended Canonical Skill Layout & `docs/review-contract.md` Additions

### 4.1 Workspace Skill Structure (`.agents/skills/modern-code-paradigm/`)
Keep `SKILL.md` lean (~130 lines) so every agent loads the rules cheaply, pushing detailed templates/examples into `references/`:
1. **`.agents/skills/modern-code-paradigm/SKILL.md`**:
   - Core maxim (*Parse Once at the Edge, Prove in the Types, Compute in an Invariant Core*) + Two-Zone diagram.
   - Pinned Toolchain Envelope (GCC 13.3.0 explicit allow/ban list + Python 3.11+ explicit allow/ban list + zero external schema deps + static ELF & `<2.0s`/`<5.0s` budgets).
   - **8 Enforceable Engineering Laws** (synthesizing `neon`, `carbon`, `sol`, `astra`):
     1. Zero raw `StructuredValue` / `dict[str, Any]` inside Zone 2 domain types or signatures (opaque wire/preimage payloads explicitly named & owned).
     2. Constructed-Valid domain types via private constructors + `static parse() -> Result<T>` (ban public mutable aggregates + post-hoc `validate()`).
     3. Algebraic sum types (`std::variant` + `Overloaded`; frozen dataclass union + `match/case` + `assert_never`) for mutually dependent flags/optionals — while keeping genuinely orthogonal dimensions orthogonal.
     4. Owner-bound strong IDs (`Id<Tag, uint32_t>` with private ctor, `IndexedTable` with `const && = delete`, `EventAdjacency` CSR spans) — no interchangeable `size_t` soup or nested `vector<vector<size_t>>`.
     5. Uniform boundary error channel (`Result<T>` in C++ without `throw`/`try-catch` control flow; `ContractError` in Python without bug-swallowing `except (KeyError, IndexError, AttributeError, TypeError)`).
     6. Single-pass parsing & zero JSON round-trip comparisons (ban re-calling `Expression::read` in loops and `.document()` + `.members().erase(...)` comparisons).
     7. Explicit proof lifetime & resource ownership (retain live authority/arithmetic/reload checks; use `ExitStack` + `BaseExceptionGroup` preserving journal recovery; ban mutable `global` state in Python).
     8. **Representation-First Fix Discipline & Minimality** (`astra`'s 6-step Adversarial-Finding Decision Procedure + `sol`'s reuse-before-inventing Minimality fence).
   - Mechanical `rg` + AST smell triggers (`astra` + `sol`).
2. **`.agents/skills/modern-code-paradigm/references/cpp23-gcc13.md`**: Verified GCC 13.3 feature table, `JsonCursor` + monadic `.and_then`/`.transform`/`.transform_error`, `Id`/`IndexedTable`/`EventAdjacency` patterns with `const && = delete`, `PositiveRepeat` & `EndpointRef` Before/After, and the GIPSim Adopt-vs-Ban table.
3. **`.agents/skills/modern-code-paradigm/references/python311-boundaries.md`**: Canonical ~115-LOC stdlib `schema.py` (`parse_as` + `@cache` plan + `Discriminator` + `IndexedBy` + `StrictInt`/`NonNegInt`/`NonEmptyStr`/`Sha256Hex`), orthogonal `Slot` + `Selection` sum type + `Protocol`/`Self` + `assert_never`, `ExitStack` + `BaseExceptionGroup` safe publication recovery, and Torch import isolation rules.
4. **`.agents/skills/modern-code-paradigm/references/codex-review-gates.md`**: Smell-Trigger $\to$ Mandatory Structural Fix matrix, PR gate checklist, and `<2.0s` / `<5.0s` / static-ELF / header-audit measurement template.

### 4.2 Concise Additions to `docs/review-contract.md`
Add a dedicated **Modern Paradigm & Anti-Scar Gate** section enforcing:
- Any diff introducing raw `StructuredValue` / `dict[str, Any]` fields in Zone 2, `bool`+`optional` pseudo-unions, JSON-round-trip `.erase(...)` comparisons, `Expression::read` inside evaluation loops, `try/catch` arithmetic control flow, `isinstance(..., int)` schema checks, broad `except (KeyError, IndexError, AttributeError, TypeError)`, or mutable Python `global` state is an automatic **Must Fix** (or **Should Improve** if pre-existing outside scope).
- Any adversarial review fix must state **(a)** the earliest owner that possesses the required facts, **(b)** whether tightening the type/boundary eliminates the bug class for all callers, and **(c)** why any remaining Zone 2 check guards a genuinely live/mutable fact.
- Require verified GCC 13.3 / Python 3.11+ compliance, static ELF byte comparison (especially if touching `<format>`), and `src/shared/cost_families.json` SHA-256 invariance (`671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`).

---

## 5. Unified Stage 2.5(b) Execution Sequence

1. **Step 0 — Toolchain Floor Alignment (Gate Prerequisite)**: Decide & apply the Python `>= 3.11` packaging/Ruff/CTest/bare-host-smoke alignment (`pyproject.toml`, `docker/images/sglang/pyproject.toml`, `src/engine/CMakeLists.txt`). Keep `src/shared/cost_families.json` byte-frozen.
2. **Slice 1 (P0, Low-Risk High-Payoff Pilot)**:
   - C++: Add `JsonCursor` + unified RFC 6901 pointer escaping (`core/contracts/json.{hpp,cpp}`), `Id`/`IndexedTable` (`core/contracts/ids.hpp`), `PositiveRepeat` (`checked_duration.hpp`), and rewrite `MapMembers` (`core/templates/member_map.{hpp,cpp}`) to retain parsed `Expression` ASTs once.
   - Python: Land ~115-LOC stdlib `prologue/common/schema.py` and migrate `common/sglang_contract.py` + `common/observation.py` (fixing `isinstance(..., int)` bool bug), verified against identical C++/Python golden fixtures.
3. **Slice 2 (P1, Template & Graph Core Elevation)**:
   - C++: `TemplateReference` & `RepeatSpec` `std::variant` (`library.hpp`, `validation.cpp`, `interface.cpp`); eliminate `.document()`/`.erase(...)` in `selection.cpp` and `try/catch(DiagnosticError)` in `guard.cpp`; migrate `reachability.cpp` & `interface.cpp` onto shared `EventAdjacency` CSR + strong `EventId`/`ScopeId`/`ResourceId`; parse `sglang::Contract` into immutable sorted tables (`adapters/sglang/contract.cpp`); eliminate per-child `*parent.work` deep copy in `instance.cpp` and raw-JSON `verify_rebindings` in `bindings.cpp`.
4. **Slice 3 (P2, Python Host Release & ABI Lifecycle)**:
   - Python: Migrate `host/libraries/release.py` onto `parse_as` frozen dataclasses (deleting broad `except (KeyError, IndexError, AttributeError, TypeError)` while preserving C++ overlap delegation & canonical digests); harden `store.py` recovery with `ExitStack` + `BaseExceptionGroup` (preserving lock + journal + post-commit safety); migrate `sglang/abi/native_callbacks.py` (`Selection` sum type orthogonal to `retired_slot`) & encapsulate `native_patch.py` without mutable module globals.
5. **Per-Slice Acceptance Gate**: `stage1_header_check` clean, `-static` AArch64 ELF size & `(1,1,1,0)` asset count verified, CTest `< 2.0 s`, `prologue-cli self-check` `< 5.0 s`, Ruff `py311` clean, C++/Python diagnostic parity green, and portable entry-point Torch isolation green.
