# Stage 3 Implementation Plan — Resident Jobs, Resource State Machines, and Fixed-Point Simulation

**Baseline** `2ff6b63131c84cdf6a318b83c48b4ee3d605df93`

**Goal** Replace the two prediction paths with one resident engine and a v2 Worker protocol. Make resource mutations transactional, drain same-nanosecond events to a deterministic fixed point, and expose cancellation, poll margins, and qualified evidence gaps through the job result.

**Architecture** The engine owns management connections, immutable asset reuse, and job execution. Each job owns its Worker calls, resources, event leases, and output reservations. The Broker owns rank processes and native progress. The C++ and Python codecs construct typed values at ingress, and the simulation operates on those values.

**Spec** Stage 3 `mandate.md`, `global-blueprint.md` Chapter 5 and §§2.1, 2.2, 7.5, and `docs/review-contract.md` §3.3. Apply Modern Code Paradigm revision 2.0, Laws 1–9.

## Global constraints

- Use GCC 13.3+ and C++23, the repository’s static executables, standalone header audits, `Result<T>`, and the existing boxed `Diagnostic`. Use Python 3.11+ and stdlib-only protocol, host, and acceptance code. Framework adapters keep their existing framework dependencies. Keep migrated Python annotations evaluable on 3.11.
- Use the existing SGLang contract bytes, digest, roles, and operation tables. Keep `src/shared/cost_families.json` and its existing evaluator semantics through Stage 5. Keep the pinned SGLang revision.
- Keep `instantiate` and `execute` as thin offline commands. Keep offline `replay` and `work-costs` for `verify fixed-graph` through Stage 4. Keep `prologue_local_graphs` and its independent comparison through Stage 6.
- Use one management protocol and one Worker protocol at the end of the cutover. The five existing CTest suites keep their coverage and names. Every wave ends with a buildable tree and all tests registered at that wave passing.
- Run acceptance entirely on CPU. Record all seven CTests passing in under 2.0 seconds and installed `prologue-cli self-check` in under 5.0 seconds on Python 3.12.3 and 3.11.15.

## Review focus

| Failure to catch | Test |
|---|---|
| Cancellation arrives during an incomplete Worker frame or an output reservation | Wave 4 disconnect and concurrent cancellation vectors |
| A later member fails after an earlier member would bind a prefix, reserve a slot, or trigger a merge | Wave 2 transactional rollback vectors |
| An event at the current nanosecond becomes visible only after the reply to an earlier poll | Wave 3 committed-tie and late-tie vectors |
| Reset succeeds on paper while an old call, transport ticket, or readiness registration stays live | Wave 4 consecutive-job and stale-epoch vectors |
| A zero-quota result exceeds the negotiated frame because of inline evidence or margins | Wave 4 complete-envelope size and directory-inventory vectors |

## File and caller inventory

Paths in the tables are relative to the repository. `E` denotes `src/engine`, `P` denotes `src/python/prologue`, and `S` denotes `src/python/prologue/integrations/frameworks/sglang`. Brace lists enumerate files in the stated directory.

| Wave | Action | Files and callers |
|---|---|---|
| 1 | Create | `E/core/performance/legacy_cost_bridge.{hpp,cpp}`, `E/tools/publication.{hpp,cpp}`. The cost seam is called by `service_times.cpp`, `cpu_messages.cpp`, `native.cpp`, and `commands.cpp`. Publication is shared by CLI tools and the resident output writer. |
| 1 | Modify | `E/core/graph/graph.{hpp,cpp}`, `E/core/graph/projection.cpp`, `E/core/templates/{entries,production}.cpp`, `E/adapters/sglang/templates.cpp`, `E/core/performance/{work_costs.cpp,work_features.cpp,work_features.hpp}`, `E/tests/{stage2_sglang,stage2_templates}.cpp`. Convert frozen graph reads by receiver type. Preserve builder writes. |
| 1 | Modify | `E/tools/{commands.cpp,commands.hpp,execution_trace.cpp,execution_trace.hpp,local_graphs.cpp,main.cpp}`, `E/core/serving/{observer.hpp,execution/observer.hpp,resources/observer.hpp}`, `E/CMakeLists.txt`, `E/tests/header_audit.cmake`. Enable the expanded audit for the completed source sets in Wave 4. The legacy transports still compile until the atomic switch. |
| 2 | Modify | `E/core/serving/resources/{changes.hpp,kv_pool.cpp,kv_pool.hpp,prefix_index.cpp,prefix_index.hpp,slot_pool.cpp,slot_pool.hpp,service.cpp,service.hpp}`, `E/core/contracts/serving.{cpp,hpp}`, `E/core/serving/{controller/native.cpp,execution/dependencies.cpp,execution/dependencies.hpp,sglang_session.cpp}`. `ResourceService` and `GraphDependencies` are the live consumers of pool identity, geometry, and release changes. |
| 2–3 | Create | `E/tests/stage3_timeline.cpp`. Add its resource tests in Wave 2 and the timeline, margin, dependency, and gap tests in Wave 3. Register the final named suite in Wave 4. |
| 3 | Create | `E/core/serving/execution/poll_margins.{hpp,cpp}`, `E/core/serving/evidence_gap.{hpp,cpp}`. |
| 3 | Modify | `E/core/contracts/checked_duration.hpp`, `E/core/templates/selection.cpp`, `E/adapters/sglang/actions.{cpp,hpp}`, `E/core/serving/{action.hpp,action_graphs.hpp,control.hpp,session.cpp,session.hpp,sglang_session.cpp,sglang_session.hpp,service_times.cpp,service_times.hpp,execution_inputs.cpp,execution_inputs.hpp}`, `E/core/serving/execution/{communication.cpp,communication.hpp,dependencies.cpp,dependencies.hpp,timeline.cpp,timeline.hpp,timing.cpp,timing.hpp}`, `E/core/serving/controller/{cpu_messages.cpp,cpu_messages.hpp,delivery.cpp,delivery.hpp,native.cpp,native.hpp}`, and the Wave 1 tools that execute, expand, or observe graphs. |
| 3 | Modify | `S/control/flow.py`, `S/shared/{selection,calls,batches,configuration,expert_layout,kv_layout,metadata_calls}.py`, `S/acquisition/recipes/scheduler.py`, `S/observation/{scheduler_samples.py,probes/scheduler.py}`, `S/acquisition/target.py`, and `P/verification/structure/execution_inputs.py`. These own current operands, qualification, and measured-input production. |
| 4 | Create | `E/core/serving/controller/{control_peer.cpp,worker_protocol.hpp,worker_protocol.cpp}`, `E/tools/job_protocol.{hpp,cpp}`, `E/tests/{stage3.py,worker_fixture.py}`. |
| 4 | Modify | `E/core/serving/controller/{control_peer.hpp,native.cpp,native.hpp,cpu_messages.cpp,cpu_messages.hpp}`, `E/core/serving/{control.hpp,session.cpp,session.hpp,sglang_session.cpp,sglang_session.hpp}`, `E/tools/{serving.cpp,serving.hpp,commands.cpp,publication.cpp,publication.hpp,execution_trace.cpp,execution_trace.hpp}`, `E/core/contracts/diagnostic.hpp`, `E/CMakeLists.txt`, `E/tests/{header_audit.cmake,stage1.py,stage2.py,stage_fixtures.py}`. |
| 4 | Modify | `P/common/{control_peer,diagnostic}.py`, `S/control/{entry,broker,workers,native_declarations,pd,pipeline_signals,requests,resources,scheduler,flow}.py`, `S/shared/{metadata_calls,resources}.py`, `P/integrations/runtimes/pytorch/control.py`, `P/workers/control.py`. The rank-local `WorkerPeer` remains the adapter for native hooks using the existing multiprocessing connection. |
| 4 | Modify | `P/host/runtime/{native,limits}.py`, `P/host/workflow/{prediction,exploration,targets,options}.py`, `P/host/cli/commands/predict.py`, `P/host/acquisition/replenishment.py`, `P/verification/{autonomous/autonomous.py,structure/structure.py,structure/local_graphs.py,core/envelope.py}`, `example/coarse_graph/{run,holdout,matrix}.py`, `docs/design/{development,performance,user_contract}.md`, `docs/workflow.md`. Update the local verification expansion caller alongside the resident query. Keep its action extraction and comparison independent. |
| 4 | Delete | `example/coarse_graph/benchmark_speedup.py`, `example/coarse_graph/benchmark_stage2.py`. Delete the symbols `StreamPeer`, `serve_one`, `serve_batch`, `PredictionProcess`, `PredictionPeers`, `PredictionSession`, and the old Worker source/configure, batch, and socketless dispatch paths. |

`E/core/legacy/serving_io.cpp` also defines `read_nonnegative_integer`, still used by `core/performance/service_model.cpp:56`. Delete the legacy `read_requests` declaration and definition after the new `contracts/serving` reader has its final caller. Keep the performance-used integer functions and the legacy translation unit in the performance target. Delete unused legacy helpers only after the reference check.

### Baseline caller checks that determine the cutover

- `E/tests/stage1.py:1417,1438,1459,1478,1488` tests measured, modeled, rejected, and repeated serving. `E/tests/stage2.py:943,968,1846` tests PP priming, rejection of a nonregistered action, and cost gaps. Move these to v2 in the same commit as the command switch. Preserve their graph, context-retirement, service-duration, digest, and negative assertions.
- `P/verification/fixed/fixed_graph.py:35,163,253` still calls `work-costs` and `replay`. `P/host/cli/commands/verify.py` and `example/coarse_graph/matrix.py` still reach that path. Preserve the offline `replay` document and named scenario output, including the existing `stage1_graph_trace` overflow check. This is a fixed input graph calculation. The deleted scheduler history described past decisions in a live job.
- `P/host/acquisition/{costs.py,production.py}` and `S/acquisition/readback.py` still invoke `work-identities`. `P/host/performance/requirements.py` still invokes `cost-points`. Retain their schemas through Stage 5.
- `E/core/graph/graph.hpp:148–153` has six frozen reference members backed by `topology_`. Inline accessors are viable. The three direct performance callers are `work_costs.cpp`, `work_features.cpp`, and `work_features.hpp`. The `graph` variables in `NativeTemplates::describe` and much of `projection.cpp` are `GraphBuilder` values. The builders in `templates/instance.cpp` and several tests also keep member syntax. The other frozen-graph consumers lie in the serving and tool files above. Use the compiler to close the member-removal inventory, including dependent template bodies and `expected` dereferences.
- `S/control/flow.py` produces history, `S/shared/selection.py` retains steps and admissions, `S/shared/calls.py` propagates it, and `S/shared/batches.py` reconstructs prior requests. `S/acquisition/recipes/scheduler.py` and `S/observation/scheduler_samples.py` consume it. `E/core/templates/selection.cpp` and `E/core/serving/service_times.cpp` also copy `preparation` into gap evidence. Inspect host replenishment and envelope readers with those producers in the same wave.
- The example entry points already invoke public Python CLI commands. `run.py` and `holdout.py` enter `predict explore`. `matrix.py` reaches resident prediction through structure verification, holdout, and autonomous verification. Keep those entries and thread through the new options and result handling.

## Wave 1 — Typed graph, tool, and cost interfaces

**Produces** A frozen graph accessor interface, a typed performance adapter, `Result`-based tool commands, and staged publication. The existing serving entry continues to build while its final transport consumers are migrated.

- [ ] Add compile-time borrow tests for `CoarseGraph`, and retain the existing Stage 1 and Stage 2 graph and tool tests as the behavioral oracle. Check `document`, action layout IDs, graph output bytes, and fixed replay results on the existing fixtures.
- [ ] Replace the six `CoarseGraph` reference members with same-named `const &` methods returning `const T&`, `noexcept`, and delete the `const &&` overloads. `T` is the exact prior pointee type for `environment`, `resources`, `scopes`, `events`, `work`, and `edges`. Simplify the constructor to initialize `topology_`. Preserve shared immutable ownership, `edit()`, and the external ordinal mapping. Bind a named successful `Result<CoarseGraph>` before borrowing. `GraphBuilder` retains its six mutable fields.
- [ ] Put all imports of the old cost headers needed by migrated code in `legacy_cost_bridge.cpp`. Preserve cost asset parsing, repeat scaling, work identity shape, and evaluation. Use stable owners for bound models and their borrowed template definitions.

```cpp
struct LegacyCostMiss {
    enum class Reason { unmodeled, outside_sample_ranges };
    Reason reason;
    // Definition, interval, and available legacy coordinates for the cost diagnostic.
};
using LegacyGraphPrice = std::variant<GraphTiming, LegacyCostMiss>;
using LegacyExternalPrice = std::variant<std::int64_t, LegacyCostMiss>;

class LegacyCostAsset {
public:
    static Result<LegacyCostAsset> read(const std::filesystem::path&);
    Result<LegacyBoundCosts> bind(
        const StructuredValue& domain, std::span<const SharedTemplateDefinition>) const &;
    Result<LegacyBoundCosts> bind(
        const StructuredValue&, std::span<const SharedTemplateDefinition>) const && = delete;
    // Move-only owner with an out-of-line destructor.
};
Result<LegacyGraphPrice> price_action(
    const LegacyBoundCosts&, const CoarseGraph&, std::span<const TemplateInterval>, bool record_bindings);
Result<LegacyExternalPrice> price_external(
    const LegacyBoundCosts&, const ExternalWorkIdentity&, WorkKind, const Parameters&);
Result<StructuredValue> legacy_work_identities(const CoarseGraph&);
Result<StructuredValue> legacy_work_costs(
    const CoarseGraph&, const std::filesystem::path&, bool record_bindings);
Result<StructuredValue> legacy_cost_points(
    const std::filesystem::path& points, const std::filesystem::path& costs, bool record_bindings);
```

  `ExternalWorkIdentity` is the named operation, domain, and typed operand identity assembled by CPU transport and notification code. Use out-of-line implementation for the owning handles. Move legacy work-coordinate assembly from the `commands.cpp` and controller call sites into the bridge. Contain expected legacy `CostGap`, `DiagnosticError`, and input failures there. Preserve overflow codes and pointers. Let programming faults surface as internal failures at the owning invocation. Link legacy JSON privately to the performance target. The clean target and headers consume the adapter types.

- [ ] Convert `commands.cpp` handlers by command family. `run_commands(std::span<char* const>) -> Result<void>`. Parse exact flags and positionals before opening files. `project`, `action-layouts`, `templates`, `compile-templates`, `link-templates`, `query-template`, `import-templates`, and `sglang-contract` use existing typed library entry points. `work-identities`, `work-costs`, and `cost-points` use the bridge. `instantiate` returns the selected graph through the common expansion function introduced in Wave 3. `execute` and `replay` parse typed graph/timing/scenario inputs and propagate checked timing failures. Render failures once at `main` with stable `{code,pointer,detail}` and exit 1. Preserve the established offline template-selection rejection details exercised in Stage 2.
- [ ] Implement `Publication::open(path, StorageReservation&) -> Result<Publication>`, `append(std::string_view) -> Result<void>`, and `commit(bool complete) -> Result<FileReceipt>`. Add an unlimited reservation only for existing offline commands with no quota option. Acquire first bytes before creating a temporary publication. Prepare, hash, sync, and publish in the destination directory with no replacement. Sync the parent after publication. Roll back only the unpublished temporary file. Template directory assembly uses a staged directory and the same commit rule.
- [ ] Make `ExecutionTrace` a typed observer backed by `Publication`. Preserve existing JSONL row kinds and names, including the context-generation reset grammar used by the Python readers. Use bounded per-generation interning, exact context comparison, and explicit generation retirement. Emit encoder failures through the observer’s `Result<void>` and stop at a record boundary. Move `local_graphs.cpp` to the typed readers, including its per-case success/error and terminal `{kind:"local_summary",attempted,built}` rows.
- [ ] Run the build, `stage1_header_check`, and all five existing CTests. Confirm unchanged trace readback and the fixed `replay` overflow diagnostic. Commit the graph, tool, and cost seam wave together with its callers.

## Wave 2 — Transactional resource state and physical dependencies

**Consumes** Typed request and graph contracts. **Produces** An atomic pool/service interface and resource changes that preserve in-flight hazards.

```cpp
// Wire refs include an owner/pool identity, physical index and nonzero generation.
// Values accepted by domain methods have been qualified against the owning table.
struct PageRef;
struct SlotRef;
struct PrefixRef;
struct ResourceCall;
struct ResourceReply;

Result<std::vector<Request>> read_requests(JsonCursor);
Result<KvAllocation> KvPool::allocate(std::span<const KvDemand>);
Result<ResourceChanges> KvPool::return_pages(std::span<const PageRef>);
Result<std::optional<PageOrdering>> KvPool::flush();
Result<PrefixMatch> KvPool::match_prefix(std::span<const std::int64_t>);
Result<PrefixInsertion> KvPool::cache(PrefixInsert);
Result<std::int64_t> KvPool::lock_prefix(PrefixRef, bool acquire);
Result<PrefixEviction> KvPool::evict_prefix(std::int64_t tokens);
Result<std::optional<SlotRef>> SlotPool::allocate();
Result<void> SlotPool::bind(RequestId, SlotRef);
Result<void> SlotPool::release(SlotRef);
Result<ResourceReply> ResourceService::call(const ResourceCall&, const DeliveredRequests&);
```

- [ ] Port `read_requests` to `core/contracts/serving`. Validate closure, nonempty unique IDs, nonnegative arrival, positive lengths, and checked total token extent at the original row pointer. Stable-sort equal arrivals in input order. `RequestDelivery` consumes typed ingress rounds and the resulting request order. Join measured ingress by qualified request identity.
- [ ] Give `KvPool` a dense two-bit-per-page state table with `FreeOrdered`, `FreeDeferred`, `Owned`, and `Cached`. Store parallel per-page generation and state-dependent owner or prefix/ref-count metadata. Two queues contain each free physical index exactly once. Add a bitmap/queue invariant check to tests. Keep request slots and field pools in `SlotPool`, with explicit `Free`, `Reserved`, and `Bound` states, a checked generation increment, and reverse request lookup. Mint fresh grants at reuse and qualify references with pool identity and generation.
- [ ] Stage a complete multi-member operation before mutation. Check the delivered set, duplicate requests/pages/slots, extent, owner, generation, cache borrows, and capacity. Reserve all needed rows and collection capacity before commit. Stage touched rows, queue edits, radix edits, and `ResourceChanges` together. Compute indices with checked arithmetic before commit. A failed preflight leaves allocations, radix recency, refs, queues, and emitted changes unchanged. Apply this rule to `slots` with prefix bindings as well as `allocate`.
- [ ] `Prepend` inserts returned pages at the ordered front in batch order. `DeferredSorted` appends to the deferred queue. Allocate from the ordered prefix when it suffices. If total pages suffice and the prefix is short, sort deferred pages, merge the two sorted runs, record the prior ordered/deferred counts, and allocate from the merged front. A capacity rejection occurs before sorting. `flush()` commits the same merge without allocating and is a no-op when deferred is empty. Call it at the explicit allocator flush boundary through the existing authorized `pages.flush` action. A `pages.sort` observed after an allocation reports the already committed merge. Keep cost and trace accounting for those actions.
- [ ] Keep compressed radix edges in `PrefixIndex`, with `KvPool` coordinating index and bitmap commits. Splitting moves only the suffix pages and edges, keeps the prefix pages and borrow paths, and updates cached owners and refs in the same transaction. Match can split and update recency after validation. Bind/unbind acquire/release the request’s borrow once. Explicit lock/unlock has its own accounted borrow. Evict deterministic eligible leaves only at zero refs. Preserve the native `prefix.evict` then `release_pages` sequence by returning a generation-qualified eviction grant, with the pages nonallocatable until the return. A repeated release or release of a still-indexed cached page fails. Acquisition of new ownership uses a fresh generation. Handle partially covered final pages and existing-prefix overlap without accepting a page claimed by the wrong owner.
- [ ] `GraphDependencies` keys physical hazards by address domain, owning pool, physical index or storage ID, layer/field, and checked half-open offset range. Track logical initialization separately by version/generation. Build dependencies from the last overlapping writer for RAW, outstanding overlapping readers for WAR, and preceding overlapping writers for WAW. Logical return invalidates initialization for the previous owner while the physical hazard remains until completion. Prepare graph, timing, dependency, and resource edits before exposing the new frontier. Test cross-participant aliases and disjoint ranges.
- [ ] Add `test_deferred_merge`, `test_resource_batch_atomicity`, `test_radix_split_and_pin`, `test_slot_generation`, and `test_physical_reuse_hazards` to `stage3_timeline.cpp`. Assert `[4] + [2,8]`, demand 2, selects `[2,4]` and leaves `[8]`. Demand 4 leaves both queues and metadata identical. Release page 3 under each policy, flush twice, and compare exact allocation order. Reject repeat return, duplicate page, stale generation, wrong owner, and an invalid last member after a valid first prefix bind. Include pin→split→unbind→evict and an old-slot-reference rejection after reuse.
- [ ] Add the resource properties specified below. Run `stage3_timeline` directly and the five registered CTests. Commit after both pass.

## Wave 3 — Event leases, fixed points, poll margins, and current evidence

**Produces** The job execution kernel, the gap outcomes, and shared offline execute/expand functions. Keep the baseline transport adapter in use until Wave 4 so this wave can verify the kernel independently.

### Timeline and ownership

```cpp
using Nanoseconds = std::int64_t;
struct EventRef { std::size_t index; std::int64_t generation; };
enum class LeaseOwner {
    pending_return, caller_return, observation, producer, communication, stream_frontier, in_flight
};
struct LeaseId {
    EventRef event;
    LeaseOwner owner_kind;
    LeaseOwnerKey owner_key;
};
struct EventOrder {
    EventStage stage;
    EventKind kind;
    std::int64_t world_epoch;
    ActorId actor;
    ActionId action;
    std::size_t lane_order;
    std::size_t event_slot;
    auto operator<=>(const EventOrder&) const = default;
};
struct DrainStalled { Nanoseconds t; std::int64_t consumed_budget; Frontier frontier; };
using DrainOutcome = std::variant<FixedPoint, DrainStalled>;

Result<std::int64_t> checked_sub(std::int64_t, std::int64_t, std::string_view pointer);
Result<std::vector<EventRef>> Timeline::insert(
    const CoarseGraph&, const GraphTiming&, std::span<const ExecutionInput>, const EventOrigin&);
Result<LeaseId> Timeline::acquire(EventRef, LeaseOwner, LeaseOwnerKey);
Result<void> Timeline::release(LeaseId);
Result<void> Timeline::observe(EventRef producer, EventRef consumer);
Result<EventRef> Timeline::defer(const EventOrder&);
Result<void> Timeline::resolve(
    EventRef, std::span<const EventRef>, Relation, std::optional<TimeWindow>, ServiceDuration);
Result<DrainOutcome> Timeline::drain(Nanoseconds, const CommitEvent&, std::stop_token);
Result<std::vector<Nanoseconds>> Timeline::replay(
    std::span<const Nanoseconds>, std::span<const TimedDependency>);
Result<GraphTiming> GraphTiming::conditioned(
    const CoarseGraph&, std::vector<ServiceDuration>, std::vector<BoundaryCondition>);
Result<ExecutionResult> execute_graph(
    const CoarseGraph&, const GraphTiming&, const ExecutionLimits&, ExecutionObserver*, std::stop_token);
```

- [ ] Stage all arithmetic, live-reference qualification, resource lane resolution, and zero-delay edges before inserting a graph. Preserve the existing modeled and measured distinctions in `GraphTiming` and the fixed replay recurrence. Move `execute` to `execute_graph`; keep its timing document and progress/trace behavior. Preserve fixed `replay` as a checked longest-path calculation on immutable edges and scenario releases, including cycle and overflow errors.
- [ ] Make an owner release a specific lease on completion, consumption, or transfer of ownership. `ServingSession` holds both `PendingReturn` events, even when they refer to the same underlying event. `NativeController` holds unconsumed producer/readiness and observation events. `CpuMessages`, `CommunicationLinks`, `GraphDependencies`, and the lane implementation hold their respective unpaired, in-flight, and stream-frontier leases. Store leases at those owners and remove the periodic `append_retained_events`/`retain` reconstruction. An event is recyclable after all work/queue references and leases disappear. Keep queue refs explicit, reuse slots with a checked generation, and return a structured stale-reference error. A lane tail is a lookup hint and never pins an event.
- [ ] Use a future min-heap keyed by time and a same-time worklist ordered by `(stage,kind,epoch,actor,action_id,lane_order,event_slot)`. The stage order is internal completion, ingress/deadline, internal notification, then reply publication after the drain. Use stable semantic IDs and within-graph slots so enqueue order and storage reuse never decide a tie. A newly eligible item participates in the next worklist selection. Drain all eligible same-time work and its zero-delay successors before releasing replies. A newly arriving external action at the same time opens another microstep. All such microsteps share the same budget.
- [ ] Count each successful registration, notification commit, and microstep advance against the positive `max_same_ns_events`, default `1'000'000`. Charge future-event registration to the time at which it occurs and charge its later processing to the then-current time as applicable. Allow exactly the limit and stop before the next charge. Reset only on a strictly larger virtual timestamp. Detect a quiescent no-progress frontier or a repeated semantic state without productive change. Compare live semantic frontier and progress, excluding fresh allocator IDs and diagnostics counters. Use the shared budget to bound new-ID churn. Return a bounded, deterministically sorted frontier summary including total pending counts and the first keys, plus `t` and `consumed_budget`. Propagate arithmetic errors as diagnostics.
- [ ] On cancellation, stop at the next interruptible commit boundary, snapshot optional margin diagnostics, then revoke every job lease, readiness registration, and queued event identity. Clear the active registries before waiting for external cleanup. Keep process cleanup handles with the process owner. Readiness produced after cancellation or from a recycled generation is rejected. `cancelled` reports cleanup confirmation separately from the terminal status.
- [ ] Extend communication keys to `(world,epoch,channel,sequence,operation)`. Qualify actual rank membership and distinguish data from completion. Pair opposite directions and compatible shapes/bytes for matched endpoints. For collective sequencing, reject an incompatible operation occupying the same group sequence. Retain a completion until all expected consumers transfer or release their leases. Diagnose an orphan endpoint at drain. Compute PP consensus over `(world,epoch,round,slot,pp_loop_size)` and the declared participants. Qualify PD reservation, metadata, transfer, and completion by request, roles, and generation.

### Poll exit distance

```cpp
enum class PollGate { input, completed, pd_ready };
enum class GateQuantifier { all, any };
struct MarginWitness {
    ActionId poll_action_id;
    ReadinessId readiness_id;
    PollGate gate;
    Nanoseconds poll_ns, ready_ns, margin_ns;
    std::int64_t pending_count;
};
Result<void> PollMargins::observe(const PollObservation&);
Result<void> PollMargins::resolved(ReadinessId, Nanoseconds, CommitStamp);
PollMarginSummary PollMargins::snapshot() const;
```

- [ ] Call the observer at `RequestDelivery` input polls, `NativeController` completion polls, and the PD reservation/ready gate. Use the existing clock and readiness registrations. `all` takes the latest mandatory member and `any` takes the earliest committed alternative. Require the chosen readiness proof to have committed in the visible fixed point. A later microstep at the same time cannot convert a past miss into a ready tie.
- [ ] Increment `poll_count` once per poll. For a ready poll, record one witness and count exact ties. For a miss, retain only the nearest eligible candidate for that round, chosen by declared ready lower bound and stable readiness ID. Use the protocol’s explicit next candidate when no comparable lower bound exists. Otherwise record no candidate. Store only the latest unresolved poll per candidate, with ActionId as tie-breaker, and resolve it on the real readiness callback. A callback at the same nanosecond in a later microstep gives a visibility miss with arithmetic distance zero. Keep it out of both signed extrema and `exact_ties`. Store `ready_min_nonnegative`, `miss_max_negative`, `poll_count`, `exact_ties`, and distinct unresolved `terminal_pending_count` per gate. Count all registered unready candidates at the poll in the witness’s `pending_count`. Take the terminal snapshot before clearing leases.
- [ ] Use an optional observer owned by the job. The disabled path only checks whether an observer is present at existing gate sites. It creates no margin state, takes no extra clock samples, and does no extra queue traversal.

### Evidence and execution inputs

```cpp
struct StructuralGap;
struct CostGapEvidence;
using EvidenceGap = std::variant<StructuralGap, CostGapEvidence>;
using ExpandedAction = std::variant<ExpandedGraph, StructuralGap>;
Result<ExpandedAction> expand_action(const StructureAsset&, const NamedInvocation&);
Result<SimulationOutcome> ServingSession::run(const SimulationOptions&, std::stop_token);
Result<ExecutionInputs> ExecutionInputs::read(const std::filesystem::path&, ControlObserver*);
```

- [ ] Preserve the Stage 2 selection sum. `TemplateSelection::evaluate_request` produces the typed miss reason and current cut evidence before graph instantiation. `NativeActionGraphs` and the offline expansion path qualify the miss with its action ID, ABI, role, topology, current member lengths, page geometry, mask, and state. Remove `unwrap_selection_or_throw` from serving/tools. Keep ambiguities, malformed shapes, and arithmetic failures in `Result` errors.
- [ ] Encode `StructuralGap` as `{kind:"structural",action_id,reason,body}`. The closed body is `{abi_id,action_kind,branch_tag_hint,role,topology,member_lengths_vector,page_table_geometry,mask_kind,state_summary}`. Use stable reason tags `no_declared_candidates`, `unmatched_conditions`, and `missing_worker_binding` where applicable. For stateful actions include typed current state and named operand bindings. Preserve the qualified current cut needed by local acquisition in the typed case, with an explicit projection to the existing recipe input. Make inapplicable geometry/state empty named collections, an unknown branch hint null, and absent masks null. Reject missing applicable data. If evidence cannot initialize the existing local path, report that qualification gap and retain the whole microflow path. Never infer a current operand from a historical step.
- [ ] Define the Stage 5 `CostGapEvidence` contract with the same common fields, reasons `unmodeled|outside_sample_ranges`, and body `{work_key,primitive_signature,dynamic_axes_point,bounded_member_operand_vectors}`. Stage 3’s live encoder and decoder admit structural evidence. Handle legacy `modeled` misses before committing the action with `unmodeled` or `outside_sample_ranges` diagnostic at `/basis/performance_path`. Preserve the existing evaluator’s useful identity in diagnostic detail and keep independent legacy cost requirements queryable. `nominal` charges 1 ns per primitive occurrence, including checked scaling for repeated intervals, and leaves Order at zero. When an optional performance asset is supplied, count known legacy misses by reason and retain the first stable action ID in a separate price summary. Structural selection failure still stops nominal execution.
- [ ] With `scan_gaps`, inspect the already qualified current frontier in stable action order without committing later actions. Deduplicate on a digest of the complete qualified case, including named members and page/state geometry. Bound the number of visited candidates and report the visit basis, truncation, and remaining frontier in `summary`. Carry all selected scan results into the gap receipt or inline list. A frame or allocation limit fails the request explicitly. Use `[4,4]` versus `[1,7]`, equal total length with different fragments, and different page layouts as distinct vectors.
- [ ] Remove `retain_preparation`, history `steps`, `admissions`, `prepared` snapshots, recursive `preparation`, `replay_phases`, `prior_requests`, and `scheduler_samples.replay`. Preserve live scheduler queues, scoped continuations, the physical `preparation` action name, and bounded standalone priming. Preserve local worker initialization and PD prebuilt paths that qualify from current input. Stream any raw observations to their existing evidence observer. Update the host gap projection and `P/verification/core/envelope.py` to distinguish structural gaps, legacy price diagnostics, and declared legacy work points.
- [ ] Read the existing independently observed execution-input object through `ExecutionInputs::read` with a typed import adapter. Parse `actors`, `layouts`, `context_values`, `ingress`, `notifications`, and `transfers` once. Compare native invocations with typed action, input, CPU position, and notification keys. Keep permission, layout digest, measured window, and host-tail checks. Preserve independent native-condition production in `verification/structure/execution_inputs.py`.
- [ ] Specify a streaming witness for resident `execution_inputs_path`. Use JSONL with a `header` record `{kind,schema_version,basis}`, where `schema_version` is `"prologue.execution_inputs.v2"`. Follow with closed records `ingress{instance,round,time_ns,requests}`, `step{actor,ordinal,operation,identity,source,conditions}`, `notification{identity,window}`, and `transfer{posts,ready}`. Each record includes `kind`. `step.conditions` uses the existing typed action-layout/endpoint or named-boundary conditions, input window, or CPU service conditions appropriate to its operation. Inline the bounded context and layout for that record, so writer memory is independent of job length and no final dictionary is needed. End with `{kind:"end",complete}` when space permits. The receipt is authoritative for completion. Normalize qualified measured records into the same typed input reader. Keep nominal/modeled provenance explicit, and reject it as independent measured truth. Verify old captured inputs through the typed import path and streamed evidence through its own reader.
- [ ] Remove `from __future__ import annotations` throughout touched Python modules, including `shared/{batches,configuration,expert_layout,kv_layout,metadata_calls}.py`. Use quoted forward references or `Self` where needed. Audit moved C++ code for checked arithmetic, explicit error returns, and owner lifetimes. Run the five existing CTests and `stage3_timeline` directly. Commit after both pass.

## Wave 4 — Atomic resident protocol, client, and caller cutover

### Framing interfaces

```cpp
class ControlPeer {
public:
    static Result<ControlPeer> connect(const std::filesystem::path&, Deadline);
    Result<std::optional<JsonDocument>> receive(Deadline, std::stop_token = {});
    Result<void> send(std::string_view utf8_json, Deadline, std::stop_token = {});
    Result<void> negotiate(std::uint32_t max_frame);
    void close() noexcept;
};
Result<ManagementRequest> decode_management(JsonCursor);
Result<WorkerReply> decode_worker_reply(JsonCursor, const WorkerTurn&, const WorkerProfile&);
Result<void> serve_resident(
    const std::filesystem::path& management_socket, const EngineIdentity&, const ResidentLimits&);
Result<JobTerminal> run_job(const RunJob&, ResidentAssets&, JobContext&);
```

```python
class ControlPeer:
    @classmethod
    def connect(cls, path: Path, *, deadline: float) -> Self: ...
    def receive(self, *, deadline: float) -> JsonValue | None: ...
    def send(self, value: JsonValue, *, deadline: float) -> None: ...
    def negotiate(self, max_frame: int) -> None: ...
    def close(self) -> None: ...

class ResidentClient:
    def hello(self, *, expected_engine_sha256: str, deadline: float) -> EngineHello: ...
    def submit(self, request: Simulate | ExpandAction, *, job_id: str, deadline: float) -> JobHandle: ...
    def result(self, job: JobHandle, *, deadline: float) -> JobTerminal: ...
    def cancel(self, job: JobHandle, *, deadline: float) -> CancelState: ...
    def shutdown(self, *, deadline: float) -> None: ...
```

- [ ] Use private `AF_UNIX/SOCK_STREAM` endpoints with the specified `0700` parent and peer identity/ownership checks. Use an unsigned 4-byte big-endian payload length, strict UTF-8 JSON, and an inclusive payload range of `1..max_frame`, capped at `8 * 1024 * 1024`. No trailing newline in the frame. Implement full short-read/short-write and EINTR handling with absolute deadlines. Distinguish frame-boundary EOF from a truncated header/payload. Preserve partial read and write state across readiness notifications. Close after framing loss and request cancellation of the owning job. For a complete frame with an invalid decoded body, consume the frame and report a schema diagnostic. Use a single reader and serialized writer per connection.
- [ ] Parse once via `JsonDocument`/`JsonCursor` and Python `parse_as` or an equivalent single-pass decoder with the same closed keys, exact integer rules, duplicate-key handling, and RFC 6901 field/ordinal pointers. A wire integer is an exact signed i64 and excludes booleans. Typed choice records use variants or `StrEnum` and frozen keyword-only slots dataclasses. Document ordinary Python internal hook adapters separately from wire codecs.
- [ ] Reserve a minimum management `max_frame` of 256 bytes and test that the compact maximum-ID `frame_too_large` response fits. The pre-hello ceiling is 8 MiB. Reject negotiation below the minimum. Measure actual encoded UTF-8 bytes of the **whole** response and replace oversized inline success with one `{v:2,id,ok:false,error}` carrying `frame_too_large`. Give this error a bounded constant detail. Worker oversize closes the job’s Worker channel with a diagnostic since a partial turn cannot be applied.

### Management state and schema

`prologue serve --management-socket PATH` starts the resident engine. Commands use the following closed wire schema. The `?` suffix means the key may be absent.

```text
Request             {v:2,id,op,body}
Success             {v:2,id,ok:true,body}
Failure             {v:2,id,ok:false,error:{code,pointer,detail}}

hello               {role:"host",nonce,max_frame}
                 -> {role:"engine",nonce,engine_sha256,max_frame}

run_job             {job_id,kind,input}
                 -> {job_id,status,result}

cancel_job          {job_id}
                 -> {job_id,state:"cancelling"|"already_finished"}

shutdown            {}
                 -> {state:"closed"}

simulate.input      {task_path,structure_path,broker_socket,basis,limits,scan_gaps,poll_margins,outputs}
basis               {mode:"modeled",performance_path}
                  | {mode:"measured",measured_input_path}
                  | {mode:"nominal",performance_path?}
limits              {storage_bytes,max_same_ns_events}
outputs.request     {result_path?,trace_path?,execution_inputs_path?,gaps_path?}
simulate.result     {now_ns,summary,outputs,gap_count,poll_margins?,gaps?}
output.receipt      {role,path,sha256,bytes,complete}

expand_action.input {structure_path,action_path,storage_bytes,result_path?}
expand_action.result
                    {layout_id,graph}
                  | {layout_id,output:{path,sha256,bytes,complete}}

cancelled/stalled.result
                    {diagnostic,cleanup_confirmed,partial_outputs,poll_margins?}
```

- [ ] `hello` is first and once. Verify the echoed connection nonce, actual executable SHA-256, and v2. A management hello needs no framework profile. Use positive strictly increasing connection-local i64 IDs, nonempty bounded opaque job IDs generated by the host, and exactly four operations. Allocate response IDs under the client send lock. A valid ID on a malformed body gets a same-ID diagnostic. An envelope with no usable ID, or a repeated ID that would alias an outstanding response, is connection-fatal. Other repeated/backward IDs get a diagnostic and cannot mutate job state.
- [ ] Use one active job per engine and an engine-lifetime job-ID registry scoped to the submitting connection. Support other connections’ hello and authorization checks while a job runs. Reject cross-owner cancel/shutdown and unknown job IDs. `run_job` stays outstanding until one terminal result. Model `running → cancelling → finished` with cancellation gated on the commit state. Repeat cancel while cancelling returns `cancelling`. Repeat after completion returns `already_finished`. Mark the job finished before publishing its terminal response, so later cancellation cannot produce another terminal. `shutdown` rejects new jobs, cancels/drains the active job, waits for bounded cleanup and output settlement, publishes its response, then closes. Owner EOF uses the same cancellation path.
- [ ] Keep the management loop responsive while job execution waits on the Broker or writes output. Use one `std::jthread` job owner, a stop token, and a wakeup/completion handoff. Linearize cancellation against job commits without holding a lock across I/O. Stamp results and replies with the owning job/epoch. Join the job once, settle outputs, and serialize each management response once. The Python client demultiplexes results by request ID, including when a cancel response arrives first.
- [ ] Use `done|gap|cancelled|stalled` for job status. A continuable simulate gap has the normal simulate result. With no `gaps_path`, `status:"gap"` includes the complete tagged list inline. `expand_action` uses an error response when a gap makes a graph impossible. `now_ns` and `summary.completed_ns` agree. Preserve the established summary fields used by latency and verification readers. For cancellation or stall, list only real published partials with `complete:false`. Put `poll_margins` in the result only when requested and supported by that job kind.
- [ ] Resolve input/output paths at the host and validate role, existence, aliasing, and destination identity before admission. Cache linked template assets and cost inputs by verified content over their complete dependencies, keeping session state outside the cache. Bind models to the exact template definitions they price. Test same bytes under two paths and changed bytes under one path. `expand_action` reads the independently supplied named invocation using the same core as `instantiate`. It needs no Broker or performance input.
- [ ] Enforce `storage_bytes` through one checked per-job ledger. Reserve every output’s first record and required bookkeeping before creating any staged output. Before each record write, reserve its exact encoded bytes and account for temporary versus retained ownership once. On zero quota, omit all publication objects for read-only jobs. Any requested persistent output returns `allowance_exhausted` before opening a new file. Account for output and receipt paths requested by the host workflow in the allowance. For positive quotas, preserve earlier committed records on cancellation or stall when they can be published within their reservations. Hash the actual bytes, publish complete records only, and report role, path, digest, byte count, and completion. An empty or failed writer produces no invented receipt. Avoid output buffering proportional to trace length.
- [ ] Keep the zero-quota entry usable with existing task, structure, and Broker paths. For a high-level host probe that must assemble a task, use RAM-backed transient inputs and control scratch, suppress retained logs and receipts, and avoid staging copies of the native executable. The Worker’s model config and rendezvous scratch in `NativeWorkers.serve_job` also require RAM-backed scratch in this mode. Report unavailable scratch before the job starts. Test that the persistent input/output tree is byte-for-byte unchanged. Socket endpoints and process cleanup remain under the live session owner.

### Worker state and schema

```text
WorkerEnvelope  {v:2,job_id,world_epoch,turn,kind,body}
turn.body       {command,replies}
reply.body      {progress,calls,ack?}

Command         {op:"advance"} | {op:"await_progress"}
              | {op:"hello",abi_id,sglang_contract_digest,rank_roles,plan_nonce}
              | {op:"reset",next_epoch}
              | {op:"teardown",reason}

Call            {call_id:[world_epoch,rank,seq],rank,seq,op,args}
TerminalReply   {call_id,ok:true,result:{type,value}}
              | {call_id,ok:false,error:Diagnostic}

HelloAck        {op:"hello",ok:true,plan_nonce}
ResetAck        {op:"reset",ok:true,next_epoch}
TeardownAck     {op:"teardown",ok:true}
FailureAck      {op,ok:false,error:Diagnostic}
Unit            {type:"unit",value:null}
```

- [ ] Require positive epochs and turns, nonnegative ranks and sequences, exact duplicated ID fields, and one outstanding turn. Increment turns within each epoch and validate that the reply echoes the current turn. Each rank uses a sequence high-water mark plus live pending table for duplicate and stale rejection. Coalesce calls in stable dispatch order. Generate exactly one terminal reply for each accepted call, including acknowledgements of notifications. Match the result tag to the originating call before delivering it to native code. Reject mixed `error` and `result` or a non-null unit.
- [ ] `ready` progress requires nonempty `calls`. `waiting` means active native producers or acknowledgements can progress, but no calls are eligible. `quiescent` means all declared participants are stopped, parked, or at an engine-visible wait. On `waiting`, issue `await_progress` using the same real monotonic deadline and hold virtual time. The Broker waits on native descriptors or child exit and responds once on change or deadline. On `quiescent`, drain known events and registered deadlines. A quiescent world with unfinished work and an empty frontier stalls. Normal completion still requires explicit stopped/drained proofs.
- [ ] Bootstrap through the existing `ready` opcode because closed `hello` carries only identity data. Use `rank_roles` as unique ordered `{rank,role}` declarations from the qualified job. First, after hello, the Broker registers `ready{phase:"bootstrap"}` for the declared ranks as their startup proxy. Reply with `result.type:"rank_plan"` carrying typed `{source,settings,workload}`. `source` and `settings` are the existing source/configure projections for that instance and rank, qualified before the reply. Initialize children from those records. The child then reports `ready{phase:"initialized"}` and receives unit. The engine delivers workload only after the existing priming conditions are satisfied. A partial or inconsistent rank plan fails initialization. This choice keeps startup within the frozen opcode table. Pin both sides with a cross-language golden test.
- [ ] Keep other rank arguments closed, with `group` and role derived from the rank plan. At the codec, use `idle{waiting}`, `input{waiting,poll_deadline_ns,context,in_flow}`, `clock{}`, `wake{groups}`, `describe{action,condition,parameters}`, `action{action,condition,parameters,work,outputs}`, `action_values{boundary,values}`, `read_result{boundary,result,clocks}`, `completed{signal,boundary}`, `observed_completion{event,boundary}`, `completion_notice{request,notification,after,signals}`, `protocol{record}`, and `stopped{}`. Use named per-profile condition/work/port codecs for the current action fields, strict optionality for native observations, and generated handles for references. Qualify role, port direction, signal, request, and action against the frozen profile and live owners. This removes implicit trust in a free-form `group` or `kind` from rank messages.
- [ ] Encode `resource` arguments as `{call,operation,args}`. Single-operation calls use `"unit"` on wire, mapped to the frozen table’s null operation qualifier. Decode to the following alternatives and check membership in `resource_calls`.

| Resource call | Exact operation and args |
|---|---|
| `declare_resources`, `free_slots`, `capacity` | `unit` with `{slots,fields,page_reuse}`, `{}`, or `{resource}` respectively. Capacity is `slots`, `pages`, `evictable_tokens`, or `protected_tokens`. |
| `state_slots` | `declare{field,capacity}`, `available{field}`, `allocate{field}`, `bind{field,request,slot}`, `release{field,slot}` |
| `prefix` | `match{tokens}`, `insert{tokens,pages}`, `lock{node,acquire}`, `evict{tokens}` |
| `slots`, `allocate` | `unit` with `{members}`. Slot rows are `{request,prefix?}` with prefix `{node,tokens}`. Allocate rows are `{request,tokens}`. A request occurs once per batch and is already delivered. |
| `bind_prefix`, `release_request`, `release_pages` | `unit` with `{request,node,tokens}`, `{request}`, or `{pages}` respectively. |

- [ ] Represent page, slot, and prefix references as qualified `{pool,index,generation}` records. Keep native tensor index conversion in `resources.py` and keep live grants there by physical index and field. Convert operation-specific replies through a closed sum with tags for unit, scalar count, optional slot grant, slot lists, member allocation, prefix match/insert/eviction, and ordering information. Keep strict null unit for operations whose effect is the whole reply. A typed allocation reply still provides native indices and reports automatic ordering once.
- [ ] Encode `transport.post{channel,sequence,group,peer,tag,direction,operand}`, `transport.wait{ticket}`, and `collective{operation,group,sequence,operand,splits?}`. `operand` is `{dtype,shape,bytes,binding}`. Its binding is the named port and typed execution identity, with the permitted input/output storage bindings for that op. Resolve `group` from the declared participant table. Compare checked element count times dtype width with `bytes`. A `ticket` is a typed opaque grant scoped to the accepted post’s owner and epoch. Check sequence, tag, opposite direction, membership, and duplicate endpoint ownership before mutation. For collectives use the frozen uniform/split/expert/p2p rules. Split rows identify send/receive counts in declared group order. Check equality of cross-rank send/receive totals and transpose compatibility, and reject an incompatible operation at the same group/sequence. Expert operands carry the required named member geometry. Keep native numeric payloads with the Broker and use the same typed communication book for their declared readiness. Preserve graph-based device transfers and the measured CPU post/wait condition lookup.
- [ ] Replace Broker `receive_core`, `dispatch`, and shutdown/reset handling in one wave. `reset`/`teardown` acks require empty `calls` and `quiescent` progress. Send reset success in the old epoch only after pending replies, rank processes, PP/PD consensus, tickets, and all per-world queues are clear. The engine advances to `next_epoch` only on the matching ack and then performs hello for the new job. On reset/teardown failure or timeout, report `control_reset_failed`, `control_teardown_failed`, or `control_timeout`, close the old connection, and retire that Broker from reuse. Orderly resident shutdown sends teardown and waits for confirmed exit. Test non-reuse after disconnect, failure, and expiry. Keep the existing preload order and require both language and native single-thread checks for the fork path. The existing fresh-process path uses the same bootstrap records and lifecycle.
- [ ] Update `workers.py` rank entry and PP transfer/consensus adapters, `pytorch/control.py` `CpuCollectives`, `CollectiveCalls`, `CpuPointToPoint`, and `PointToPointCalls`, and SGLang resource, signal, request, scheduler, and PD producers. Remove Worker-wire `cpu_post`/`cpu_wait`; translate native hook calls at their producer. Use the same checked rank/time identities in Python and C++. Bind `entry.py` only with required `--socket`; `workers/control.py` remains its public wrapper. Use stdout/stderr for user output and logs.

### Host and CLI callers

- [ ] Implement `ResidentPrediction` in `host/workflow/prediction.py` as a context-managed owner of `ResidentClient`, the hash-locked `NativeEngineRunner`, and lazily acquired Broker processes. Define `predict(source: PredictionSource, *, output: Path | None, options: PredictionOptions, deadline: float) -> PredictionOutcome` and `expand(structure: Path, action: Path, *, storage_bytes: int, result_path: Path | None, deadline: float) -> ExpandedAction`. Decode the domain outcome at the client. Use a separate `prediction_basis(source, release, adapter)` function for resume identity. Keep the binary pinned once per resident lifetime. Clean up an interrupted run by signalling cancellation and draining its terminal before closing.
- [ ] In `exploration.py`, give each prediction worker its own serial resident owner. Hold the release input snapshot for a submitted job, replace asset bindings on release identity change, and reuse only compatible, reset-confirmed Brokers. `targets.py` recovers committed result receipts and stable basis identities, reads typed outcomes, and publishes latency metrics. Drop per-job staging copies and old `containers.json` as a success signal. On recovery, a complete matching receipt is authoritative. Preserve stable target ordering and existing acquisition retry ownership.
- [ ] `predict.py` and `options.py` keep the public prediction and measured flags and pass storage, scan, margin, and `max_same_ns_events` options through the same job request. Use the `1'000'000` limit by default. Expose `--storage-bytes 0` with inline output and no output destination. A zero-quota request with persistence flags is rejected before staging. Preserve the separate exploration allowance and charge the job reservation against its remaining balance.
- [ ] `autonomous.py` and `structure.py` use the same typed result and receipt reader as `predict run`. Structure verification uses the independently observed measured input and verifies trace/summary provenance. `verification/structure/local_graphs.py` uses the resident `expand_action` runner for supplied independent actions and preserves the separate extraction/compare entry points. Keep `prologue_local_graphs` executable and its `actions`/`expand` behavior for Stage 6 consumers and the existing test coverage.
- [ ] `replenishment.py` turns eligible tagged structural gaps into current recipe queries and treats modeled legacy cost diagnostics as terminal prediction outcomes. `envelope.py` classifies structural gaps separately from independently acquired existing price coordinates. Preserve active recipe handling of independently initialized cases. Update `run.py`, `holdout.py`, and `matrix.py` at their CLI construction and result-handling sites, including seal digest checks and the Stage 4 fixed-graph branch. Delete both benchmark files, their imports, and references to the old batch command. Keep `instantiate` and `execute` as offline wrappers over the shared expansion/execution core.
- [ ] Add `serving` and `tools` header and source globs to the existing standalone `header_audit.cmake` invocation. Scan their direct and transitive includes for `nlohmann` and `core/legacy`, and their compiled sources for language exception constructs. Keep the cost bridge compilation outside that clean source set. Wire `-Werror` and the repository’s strict flags into the Release verification build. Confirm the five baseline suites and both new suites build and pass before committing the atomic cutover.

## Deterministic acceptance

### `stage3_resident_jobs`

Register `stage3_resident_jobs` via `stage3.py resident_jobs <build-dir>`. Use the booted engine, real stream sockets, the real Python framing/codecs and Broker state machine, and small CPU-only rank programs in `worker_fixture.py` over the Broker’s actual multiprocessing connections. The fixture supplies deterministic rank behavior while exercising the production management, Worker, and rank transport. Host tests use `ResidentClient`; low-level negative tests write exact wire bytes to the same listener. Gate interleavings on messages and process readiness. Use deadlines as failure bounds.

| Test | Required observation |
|---|---|
| `test_hello_and_closed_envelopes` | First request `{"v":2,"id":1,"op":"hello","body":{"role":"host","nonce":"stage3-golden","max_frame":4096}}` returns nonce, exactly matching executable SHA-256, and max_frame 4096. Reject `v:1`, booleans as IDs, `INT64_MAX+1`, unknown key/op, decreasing IDs, and non-owner cancel. Repeated active ID cannot capture another job’s response. |
| `test_two_jobs_reset_and_teardown` | Run two different workloads on the same engine and compatible Broker. Check distinct task outputs, one linked asset owner, one reset from epoch 3 to 4 with ack, fresh per-rank sequence space, and no first-job event or output in the second result. Compare the second result with the same request on a fresh resident, excluding real elapsed time. Shutdown acks after teardown. |
| `test_worker_progress_and_unit` | With an event due at 9 and current time 8, an empty waiting reply leaves time at 8. A quiescent reply permits reaching 9. Reject `ready` with empty calls, missing progress, nonempty calls with `waiting`, stale epoch, wrong turn, and duplicates. Decode `[3,0,7]` with `{type:"unit",value:null}` and the error branch with `invalid_reference` at `/ticket`. Reject non-null unit and mixed error/result. |
| `test_reset_failure_timeout_and_disconnect` | Force a live pending reply and get `control_reset_failed` at `/world_epoch` with detail `live pending reply`. Verify the old Broker is closed and a fresh Broker can run a job. Exercise teardown failure and bounded await-progress expiry independently. Truncate a Worker frame mid-payload, then assert cleanup and no later call commits. |
| `test_cancel_and_shutdown_while_waiting` | Wait until `await_progress` is outstanding, then cancel over management. Get `cancelling`, one `cancelled` terminal for the run ID, and `already_finished` on repeat. Inject a late readiness signal and verify zero surviving active leases/replies. Repeat with owner EOF and with shutdown. |
| `test_zero_quota_and_inline_limit` | `expand_action`, quota 0, no path returns the exact graph/layout expected from `instantiate`. Add a path to the same request and get `allowance_exhausted` with an unchanged directory. Run a zero-quota simulate with no outputs, then a structural gap with complete inline `gaps`. For a full response byte length `N`, accept at `N`, return one `frame_too_large` at `N-1`, and leave the connection usable. Cover both inline margins and non-ASCII gap data. |
| `test_receipts_and_reservation` | Fit exact record bytes, reject a one-byte deficit before the first write, and use a controlled cancel after one full record. Check digest, bytes, `complete:false`, valid record boundaries, and absence of unrequested paths. Verify no final result appears on a failed staging/publish attempt and no prior output is replaced. |
| `test_resource_and_transport_schema` | Drive a valid opposite-direction send/receive and one valid split collective through real Worker turns. Reject wrong pool/generation, duplicate last resource member, unknown peer, wrong tag/bytes, dtype mismatch, and a nonclosing split matrix. Verify no partial state change survives a rejected batch or turn. |
| `test_legacy_entry_removal` | Old `serve-batch`, socketless `serve`, and Worker `--batch` exit nonzero. `instantiate`, `execute`, and fixed `replay` remain callable with valid offline fixtures. |

### `stage3_timeline_and_gaps`

Register `stage3_timeline_and_gaps` via `stage3.py timeline_and_gaps <build-dir>`. Invoke the `stage3_timeline` C++ executable and run the gap/qualified evidence integration once through the resident engine. Use the Stage 1/2 fixture builders for current layouts and legacy modeled/measured inputs.

- [ ] `test_same_time_closure` inserts A and B at `t=9` in opposite orders, with zero-duration descendants and stable keys. Both runs deliver identical completion and reply order. A poll after that drain sees the current committed signal. A poll from an earlier microstep stays a miss when the corresponding event is introduced by its reply. Include a future deadline at `t=10` and assert the budget resets there only.
- [ ] `test_same_time_budget` tests a no-progress frontier and a zero-delay generator producing fresh IDs. With budget 5, the sixth charge is denied at the same time and the receipt reports `consumed_budget:5` and the sorted frontier. With a finite five-charge chain, get a fixed point. Check virtual times near `INT64_MAX` through graph insertion, deadlines, and signed subtraction.
- [ ] `test_lease_owners` makes an event eligible for reclamation while one each of pending return/caller return, observation/producer, unpaired communication, frontier, or in-flight owner is present. Release in opposite orders. Recycle the slot and reject the old generation. Cancel a mixed frontier and assert all logical state is gone before cleanup confirmation. Exercise a cached page or slot returned while an older writer/reader is still in flight.
- [ ] `test_poll_distances` checks `8−9=-1`, `9−9=0` when visible, `10−9=1`, a late equal timestamp, `all([7,9,8])=9`, `any([7,9,8])=7`, no candidate, and signed overflow. Three unready candidates at poll 8 yield one retained witness with `pending_count:3`. If unresolved at termination, `terminal_pending_count:1`. Resolve/cancel variants check that snapshot and post-cleanup state differ as intended. A real zero-quota cancelled job with one retained candidate returns `terminal_pending_count:1`, `cleanup_confirmed:true`, zero persisted bytes, and exactly one terminal.
- [ ] `test_structural_and_price_gap` forces a known action with no qualified template. Assert exact structural tag, fields and member geometry, no physical cost fields, and no later service commits. Compare the equal-sum member vectors and differing page fragments. Run a modeled no-price case and assert the existing cost evaluator supplies a diagnostic with no emitted physical `CostGap`. Run nominal on the same instantiated graph and assert the 1 ns basis, legacy miss summary, and continued execution. Exercise scan limit/dedup and verify the reported frontier.
- [ ] `test_current_operands_only` runs a fixed active batch after 1, 32, and 512 prior scheduler iterations. Compare the current encoded operand/evidence shape and size under stable IDs and assert no recursive historical keys. Assert independent initialization still qualifies where supported, and a local case requiring past scheduler state gives the explicit qualification gap. Preserve the whole-microflow route.

### Zero-dependency properties

Use `E/tests/pbt_seed.hpp` with `std::mt19937_64`, and `random.Random` in the Python runner. Default seed `0x535441474533`. Honor `PROLOGUE_PBT_SEED` as decimal or hexadecimal uint64. Use check functions active in Release. On failure print the seed, case index, law, and serialized operations or byte/chunk vector. Keep golden boundary cases independent of the seed.

| Family | Cases and independent oracle |
|---|---|
| KvPool, slots, and radix | 96 cases of 8–40 transitions over 1–16 pages and 1–6 requests. Use a simple list of free page IDs, a map of live owners, and a map from full logical token sequences to page grants and borrow counts. Check the same transition on both reuse policies. Compare expected allocation IDs, longest whole-page prefix, valid eviction set, capacity and refs after each step. Mutate one final member for rollback tests and assert exact pre/post equality through public behavior. Force split, duplicate, flush, stale generation, and insufficient-order/adequate-total regimes. |
| UDS framing | 64 small cases on reused real socket endpoints. Build reference bytes with `struct.pack(">I", len(payload))` and hand-authored UTF-8 JSON trees. Generate every header split, random body partitions including multibyte splits, and consecutive coalesced frames. Compare independently expected trees, frame bytes, and frame count. Pick one malformed length or EOF index per negative case. Check nonempty success, no cross-frame borrowing, close after lost framing, and code/pointer parity. Use a real peer that delays reads to exercise send-side backpressure. |
| Fixed point and budget | 96 small DAGs generated from source dependencies, with durations in `0..3`, zero-delay fan-out, and at least one same-time tie. Compute reference max-predecessor/release times and stable selection from an independent small list scan. Permute insertion, heap arrival order, and actor ordering. Compare all observed timestamps and committed order. Generate finite and unbounded same-time chains with independently counted charges, checking the exact stall boundary. |
| Leases | 64 event histories using a set oracle of `(index,generation,owner_kind,owner_key)` and separate queue-reference counts. Include a required recycled slot, explicit stale operations, owner transfer, duplicate release, and cancel at varied phases. Compare legal lookup/reclaim behavior and the pre-cleanup snapshot through the real timeline interface. |
| Poll margins | 96 constructive gate histories with integer timestamps and microstep visibility generated independently. Use a small truth table for `any`/`all` and Python arbitrary-precision subtraction for signed bounds and extrema. Force positive, negative, visible zero, deferred zero, no candidate, two consecutive retained polls, and overflow. Compare source counts, retained candidate count and extrema, including the exact candidate identity. |

## Wave gates and final receipts

- [ ] At the start of each wave, add the listed failing test or compile check and record the expected failure. At the end, rebuild Release, run the audit, run all registered suites plus that wave’s directly invoked tests, and commit only a green tree. The Stage 1/2 coverage remains executable throughout. Wave 4 introduces both final registered names together.
- [ ] Verify the registration and run the named suites individually before timing the full runs.

```bash
cmake --build /build/prologue --target stage1_header_check
ctest --test-dir /build/prologue -N
ctest --test-dir /build/prologue --output-on-failure -R '^stage3_resident_jobs$'
ctest --test-dir /build/prologue --output-on-failure -R '^stage3_timeline_and_gaps$'
ctest --test-dir /build/prologue --output-on-failure --parallel 5
git diff --check
```

- [ ] Configure Release test directories with `-DBUILD_TESTING=ON` and `-DPython3_EXECUTABLE=<absolute interpreter>`. Use identical compiled executables across interpreter legs and verify their hashes. Run three fresh full CTest attempts per interpreter. Require exactly `stage1_codec_digest`, `stage1_graph_trace`, `stage1_native_runner`, `stage2_template_closure`, `stage2_sglang_contract`, `stage3_resident_jobs`, and `stage3_timeline_and_gaps`. Record wall and suite times for every run, targeting under 1.65 seconds with a hard limit under 2.0 seconds. Run installed `prologue-cli self-check` under each interpreter and require under 5.0 seconds. Keep file/process startup reuse and fixture sizes deterministic. Run Ruff and the existing type checks on the changed Python paths.
- [ ] Record compiler and Python versions, flags, command exits, seeds, assertion configuration, static binary SHA-256 and size deltas, and AArch64 `sizeof(Diagnostic)==8` and `sizeof(Result<int64_t>)<=16` when that target is available. Confirm portable jobs import without Torch or SGLang, and record hardware/framework paths verified separately from the CPU acceptance. Check frozen asset digests, old entry point removal, and all remaining performance-only legacy imports. Record zero accelerator card-seconds.
- [ ] Confirm the Stage 4 fixed-graph consumer still sees its existing `work-costs` and `replay` documents, Stage 5 can remove the single legacy price bridge while enabling the physical `CostGap` producer, and Stage 6 still has the independent local comparison and live initialization/PD acquisition paths it needs.

**Planning receipt** This plan was prepared by read-only inspection of `2ff6b63`. No implementation or acceptance runs were performed. The Worker bootstrap via `ready`, the 256-byte management negotiation floor, and the streamed execution-input witness are proposed interface decisions. The cross-language goldens and measured-input readback tests pin those decisions before the cutover.