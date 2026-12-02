#include "adapters/sglang/templates.hpp"
#include "adapters/sglang/workers.hpp"
#include "core/serving/controller/cpu_messages.hpp"
#include "core/serving/controller/native.hpp"
#include "core/serving/execution/dependencies.hpp"
#include "core/serving/execution/communication.hpp"
#include "core/serving/execution/poll_margins.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/templates/expand_action.hpp"
#include "core/serving/service_times.hpp"
#include "tools/execution_trace.hpp"
#include "core/serving/execution/observer.hpp"
#include "tests/pbt_seed.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <numeric>
#include <ranges>
#include <tuple>
#include <poll.h>
#include <thread>

namespace {
using namespace prologue;

std::uint64_t seed = 0x535441474533ULL;
std::size_t case_index = 0;
std::size_t step_index = 0;
std::string operation;
constexpr auto owner = ResourceRole::PoolOwner;

void require(bool pass, std::string_view law) {
    if (pass) return;
    std::cerr << "seed=" << seed << " case_index=" << case_index << " step_index=" << step_index
              << " operation=" << operation << " failure=" << law << '\n';
    std::exit(EXIT_FAILURE);
}

template<class T>
T ok(Result<T> result) {
    if (!result) require(false, std::string(error_name(result.error().code())) + " " + result.error().pointer() + " " + result.error().detail());
    if constexpr (!std::is_void_v<T>) return *std::move(result);
}

template<class T>
void error_is(const Result<T> & result, ErrorCode code) {
    require(!result, "expected failure");
    require(result.error().code() == code, std::string(error_name(result.error().code())) + " != " + std::string(error_name(code)));
}

struct Snapshot {
    std::vector<PageSnapshot> pages;
    std::vector<KvResidence> requests;
    std::vector<std::size_t> ordered, deferred, slots;
    std::int64_t evictable, protected_tokens;

    bool operator==(const Snapshot &) const = default;
};

Snapshot snapshot(const KvPool & pool, std::size_t requests) {
    Snapshot state{{}, {}, {}, pool.deferred_pages(), {pool.free_slots().begin(), pool.free_slots().end()},
                   pool.prefixes().evictable_tokens(), pool.prefixes().protected_tokens()};
    const auto ordered = pool.ordered_pages();
    state.ordered.assign(ordered.begin(), ordered.end());
    for (std::size_t page = 0; page < pool.capacity().pages; ++page) state.pages.push_back(ok(pool.page(page)));
    for (std::size_t id = 0; id < requests; ++id) state.requests.push_back(*ok(pool.residence(id)));
    return state;
}

StructuredValue members(std::string_view kind, StructuredValue::Array rows) {
    return {{"kind", kind}, {"members", StructuredValue(std::move(rows))}};
}

StructuredValue demand(std::size_t request, std::int64_t tokens) {
    return {{"request", wire_ordinal(request)}, {"tokens", tokens}};
}

StructuredValue release_request(std::size_t request) {
    return {{"kind", "release_request"}, {"request", wire_ordinal(request)}};
}

StructuredValue releases(std::span<const std::size_t> pages) {
    return {{"kind", "release_pages"}, {"pages", wire_ordinals(pages)}};
}

StructuredValue declare(PageReuse reuse, std::size_t slots) {
    return {{"kind", "declare_resources"}, {"slots", wire_ordinal(slots)}, {"fields", StructuredValue::array({"request"})},
            {"page_reuse", reuse == PageReuse::Prepend ? "prepend" : "deferred_sorted"}};
}

StructuredValue state_call(std::string_view op) {
    return {{"kind", "state_slots"}, {"operation", op}, {"field", "aux"}};
}

StructuredValue prefix_call(std::string_view op) {
    return {{"kind", "prefix"}, {"operation", op}};
}

void ordered_vectors() {
    operation = "exact ordered/deferred merge and rollback";
    const auto settings = ok(ServingSettings::make(3, 9, 1, 1));
    const std::set<std::size_t> delivered{0, 1, 2};
    KvPool pool(3, settings);
    ResourceService service(pool);
    ok(service.call(declare(PageReuse::DeferredSorted, 3), delivered, owner));
    ok(service.allocate(std::array{KvDemand{0, 9}}, delivered));
    ok(service.call(releases(std::array{4uz}), delivered, owner));
    pool.flush();
    ok(service.call(releases(std::array{2uz, 8uz}), delivered, owner));
    service.take_changes();
    const auto before = snapshot(pool, 3);
    require(before.ordered == std::vector{4uz} && before.deferred == std::vector{2uz, 8uz}, "exact input queues");
    error_is(service.allocate(std::array{KvDemand{1, 2}, KvDemand{2, 2}}, delivered), ErrorCode::limit);
    require(snapshot(pool, 3) == before && service.take_changes() == ResourceChanges{}, "failed demand leaves queues and changes untouched");
    const auto result = ok(service.allocate(std::array{KvDemand{1, 1}, KvDemand{2, 1}}, delivered));
    require(result.ordering && result.ordering->ready_pages == 1 && result.ordering->released_pages == 2, "one automatic merge");
    require(result.members[0].new_pages == std::vector{2uz} && result.members[1].new_pages == std::vector{4uz}, "batch pops [2,4]");
    const auto after = snapshot(pool, 3);
    require(after.ordered == std::vector{8uz} && after.deferred.empty() && service.take_changes().automatic_merge, "only page 8 remains ordered");

    for (const auto policy : {PageReuse::Prepend, PageReuse::DeferredSorted}) {
        operation = "release page 3 with both reuse policies";
        KvPool small(2, ok(ServingSettings::make(2, 5, 1, 1)));
        ok(small.declare_resources(2, policy));
        ok(small.allocate(std::array{KvDemand{0, 4}}));
        const auto lease = ok(small.return_handle(3));
        error_is(small.return_pages(std::array{lease, lease}), ErrorCode::conflict);
        auto wrong = std::get<OwnedPage>(lease);
        wrong.request = 1;
        error_is(small.return_pages(std::array{PageReturn(wrong)}), ErrorCode::unauthorized_rebinding);
        wrong.binding.page = 5;
        error_is(small.return_pages(std::array{lease, PageReturn(wrong)}), ErrorCode::invalid_reference);
        ok(small.return_pages(std::array{lease}));
        error_is(small.return_pages(std::array{lease}), ErrorCode::stale_generation);
        const auto state = snapshot(small, 2);
        if (policy == PageReuse::Prepend) {
            require(state.ordered == std::vector{3uz, 4uz} && state.deferred.empty(), "prepend adds page 3 to the head");
        } else {
            require(state.ordered == std::vector{4uz} && state.deferred == std::vector{3uz}, "deferred appends page 3");
            const auto allocated = ok(small.allocate(std::array{KvDemand{1, 1}}));
            require(!allocated.ordering && allocated.members[0].new_pages == std::vector{4uz} &&
                    small.deferred_pages() == std::vector{3uz}, "ordered demand does not merge");
            small.flush();
            require(snapshot(small, 2).ordered == std::vector{3uz}, "explicit flush ordered page 3");
        }
    }
}

void prefix_and_batch_vectors() {
    operation = "radix insertion and pinned interior split";
    KvPool pool(6, ok(ServingSettings::make(6, 6, 2, 1)));
    ResourceService service(pool);
    const std::set<std::size_t> delivered{0, 1, 2, 3, 4, 5};
    ok(service.call(declare(PageReuse::Prepend, 6), delivered, owner));
    ok(service.allocate(std::array{KvDemand{0, 6}}, delivered));
    const auto lease = [&](std::size_t page) { return std::get<OwnedPage>(ok(pool.return_handle(page))); };
    const auto zero = lease(0);
    const auto first = ok(pool.cache_prefix(std::array<std::int64_t, 6>{10, 11, 20, 21, 30, 31},
        std::array<CachePage, 3>{zero, lease(1), lease(2)}, delivered));
    const auto unpinned = snapshot(pool, 6);
    error_is(pool.bind_prefix(1, PrefixBinding{first.node, 6}), ErrorCode::conflict);
    require(snapshot(pool, 6) == unpinned, "rejecting an unpinned bind leaves no implicit pin or slot");
    require(first.existing_tokens == 0 && ok(pool.lock_prefix(first.node, true)) == -6, "whole cached path pinned");
    const auto mid = ok(pool.match_prefix(std::array<std::int64_t, 6>{10, 11, 20, 21, 99, 98}));
    require(mid.matched_tokens == 4 && mid.split.prefix_tokens == 4 && mid.split.suffix_tokens == 2, "radix split at page boundary");
    require(ok(pool.prefixes().binding(first.node)) == std::vector{0uz, 1uz, 2uz}, "old handle still names cache suffix");
    require(ok(pool.prefixes().binding(mid.node)) == std::vector{0uz, 1uz}, "interior handle has exact pages");
    for (const auto page : {0uz, 1uz, 2uz}) require(ok(pool.page(page)).borrow_refs == 1, "split preserved page borrow counts");
    require(ok(pool.page(1)).prefix == mid.node && ok(pool.page(2)).prefix == first.node, "split transferred segment ownership");
    error_is(pool.lock_prefix(mid.node, false), ErrorCode::conflict);
    require(ok(pool.evict_prefix(6)).empty(), "pin blocks eviction");

    operation = "late invalid slots, allocate, and return batches";
    const auto before = snapshot(pool, 6);
    StructuredValue::Array bind;
    for (const auto id : {1, 2, 3, 4}) {
        bind.emplace_back(StructuredValue{{"request", id}, {"prefix", StructuredValue{{"node", id == 4 ? 999 : wire_ordinal(mid.node)}, {"tokens", 4}}}});
    }
    error_is(service.call(members("slots", std::move(bind)), delivered, owner), ErrorCode::invalid_reference);
    error_is(service.call(members("allocate", {demand(1, 0), demand(2, 0), demand(3, 0), demand(4, 1)}), delivered, owner), ErrorCode::limit);
    require(snapshot(pool, 6) == before && service.take_changes() == ResourceChanges{}, "member #3 cannot commit earlier slots, bindings, or changes");
    error_is(service.call(members("allocate", {demand(1, 0)}), delivered, ResourceRole::Observer), ErrorCode::unauthorized_rebinding);
    error_is(service.call(members("allocate", {demand(1, 0), demand(1, 0)}), delivered, owner), ErrorCode::conflict);
    error_is(service.call(members("allocate", {demand(1, 0)}), {0}, owner), ErrorCode::unauthorized_rebinding);
    auto valid = members("slots", {{{"request", 1}, {"prefix", StructuredValue{{"node", wire_ordinal(mid.node)}, {"tokens", 4}}}}});
    ok(service.call(valid, delivered, owner));
    require(ok(pool.ranges(1, 0, 4)).size() == 2, "slots commits prefix pages and slot together");

    operation = "eviction grant lifecycle and last-invalid page";
    require(ok(pool.lock_prefix(first.node, false)) == 6, "unpin releases split path");
    error_is(pool.lock_prefix(first.node, false), ErrorCode::conflict);
    auto evict = prefix_call("evict");
    evict["tokens"] = 6;
    const auto issued = ok(service.call(evict, delivered, owner));
    require(issued == StructuredValue::array({wire_ordinals(std::array{2uz}), wire_ordinals(std::array{0uz, 1uz})}),
        "resource service issues the exact leaf page slices");
    const auto grant = [&](std::size_t page) { return std::get<EvictionGrant>(ok(pool.return_handle(page))); };
    const std::array grants{std::vector{grant(2)}, std::vector{grant(0), grant(1)}};
    require(grants.size() == 2 && grants[0].size() == 1 && grants[1].size() == 2 &&
            grants[0][0].binding.page == 2 && grants[1][0].binding.page == 0 && grants[1][1].binding.page == 1,
            "eviction preserves leaf page slices");
    require(pool.free_pages() == 0 && ok(pool.page(2)).eviction_granted, "granted pages remain unavailable");
    error_is(pool.ranges(1, 0, 4), ErrorCode::stale_generation);
    error_is(service.release_pages(std::array{PageReturn(zero)}, delivered), ErrorCode::stale_generation);
    const auto evicted = snapshot(pool, 6);
    error_is(service.release_pages(std::array{PageReturn(grants[0][0]), PageReturn(grants[1][0]), PageReturn(grants[1][1]),
                                               PageReturn(OwnedPage{{99, 0}, 0, &pool})}, delivered), ErrorCode::invalid_reference);
    require(snapshot(pool, 6) == evicted && service.take_changes() == ResourceChanges{}, "grant batch rolls back with member #3 invalid");
    KvPool other_pool(6, ok(ServingSettings::make(6, 6, 2, 1)));
    ok(other_pool.declare_resources(6, PageReuse::Prepend));
    error_is(other_pool.return_pages(std::array{PageReturn(grants[0][0])}), ErrorCode::unauthorized_rebinding);
    auto foreign = grants[0][0];
    ++foreign.prefix;
    error_is(service.release_pages(std::array{PageReturn(foreign)}, delivered), ErrorCode::unauthorized_rebinding);
    ok(service.release_pages(std::array{PageReturn(grants[0][0]), PageReturn(grants[1][0]), PageReturn(grants[1][1])}, delivered));
    const auto changes = service.take_changes();
    require(changes.returned_pages == std::vector{ReturnedUnit{2, 1}, ReturnedUnit{0, 1}, ReturnedUnit{1, 1}} && changes.capacity_increased, "validated grant return records all pages");
    ok(service.allocate(std::array{KvDemand{2, 2}}, delivered));
    error_is(service.release_pages(std::array{PageReturn(grants[0][0])}, delivered), ErrorCode::unauthorized_rebinding);
    error_is(pool.return_pages(std::array{PageReturn(grants[0][0])}), ErrorCode::stale_generation);
    error_is(pool.cache_prefix(std::array<std::int64_t, 2>{70, 71}, std::array<CachePage, 1>{PageBinding{0, ok(pool.page(0)).generation}},
                              delivered), ErrorCode::conflict);

    operation = "insert a branch through a pinned interior split";
    KvPool branch(2, ok(ServingSettings::make(2, 6, 2, 1)));
    ok(branch.declare_resources(2, PageReuse::Prepend));
    ok(branch.allocate(std::array{KvDemand{0, 4}, KvDemand{1, 2}}));
    const auto branch_lease = [&](std::size_t id) { return std::get<OwnedPage>(ok(branch.return_handle(id))); };
    const auto a = ok(branch.cache_prefix(std::array<std::int64_t, 4>{10, 11, 20, 21},
        std::array<CachePage, 2>{branch_lease(0), branch_lease(1)}, delivered));
    ok(branch.lock_prefix(a.node, true));
    const auto b = ok(branch.cache_prefix(std::array<std::int64_t, 4>{10, 11, 30, 31},
        std::array<CachePage, 2>{PageBinding{0, 0}, branch_lease(2)}, delivered));
    require(b.existing_tokens == 2 && b.split.prefix_tokens == 2 &&
        ok(branch.prefixes().binding(a.node)) == std::vector{0uz, 1uz} &&
        ok(branch.prefixes().binding(b.node)) == std::vector{0uz, 2uz}, "branch insert preserves both paths");
    const auto branch_grants = ok(branch.evict_prefix(6));
    require(branch_grants.size() == 1 && branch_grants[0].size() == 1 && branch_grants[0][0].binding.page == 2,
        "only the unpinned branch can be evicted");

    operation = "slot generation and wrong request";
    error_is(SlotPool::declare(0), ErrorCode::invalid_value);
    auto slots = ok(SlotPool::declare(1));
    const auto old = ok(slots.allocate());
    error_is(slots.allocate(), ErrorCode::limit);
    ok(slots.bind(0, old));
    error_is(slots.bind(1, old), ErrorCode::conflict);
    error_is(slots.release(old, 1), ErrorCode::unauthorized_rebinding);
    ok(slots.release(old, 0));
    const auto next = ok(slots.allocate());
    require(next.slot == old.slot && next.generation != old.generation, "slot identity reused with a fresh generation");
    error_is(slots.bind(0, old), ErrorCode::stale_generation);
    auto other = ok(SlotPool::declare(1));
    const auto foreign_slot = ok(other.allocate());
    error_is(slots.bind(0, foreign_slot), ErrorCode::unauthorized_rebinding);
    error_is(slots.release(old), ErrorCode::stale_generation);
    ok(slots.bind(1, next));
    require(ok(slots.slot(1)) == next, "current binding resolves");
}

const std::vector<Resource> execution_resources{
    {{ResourceKind::Thread, "control", false}, 0, "control"},
    {{ResourceKind::Stream, "compute", true}, 0, "device"},
};

struct GraphAccess {
    std::string request;
    StateAccess mode;
    std::int64_t begin;
    std::int64_t end;
    std::string field{};
    std::int64_t token_bytes = 128;
    std::int64_t token_begin = 0;
    std::int64_t token_end = 1;
    std::string pool = "pool";
    std::int64_t layer = 0;
};

CoarseGraph graph_for(const GraphAccess & access) {
    GraphScope root{
        {std::nullopt, "action", "timeline", "timeline", {}, {}, {}, {}, StructuredValue::object()},
        {{"call.enter", Direction::Input, PortUse::Control, Relation::Order, 0, {}},
         {"call.return", Direction::Output, PortUse::Control, Relation::Order, 1, {}}},
    };
    if (access.field.empty()) {
        root.info.state_slots.push_back({0, access.pool, "kv:" + std::to_string(access.layer), {access.mode}});
        root.kv_accesses.push_back({{access.pool, access.layer, access.mode,
            {access.token_bytes, access.begin, access.end}, {{access.request, access.token_begin, access.token_end}}, {}}, 2, 3});
    } else {
        root.info.state_slots.push_back({0, access.pool, "slot:" + access.field, {access.mode}});
        root.slot_accesses.push_back({{access.pool, access.field, access.mode, "members", {access.request}, {}}, 2, 3});
    }
    GraphBuilder builder;
    builder.environment = std::make_shared<const StructuredValue>(StructuredValue::object());
    builder.resources = execution_resources;
    builder.scopes.push_back(std::move(root));
    builder.events = {{0, 0}, {0, 0}, {0, 1}, {0, 1}};
    builder.work = {{0, 1, WorkKind::Device, 2, 3}};
    builder.edges = {{0, 1, Relation::Order}, {0, 2, Relation::Submission}};
    return ok(std::move(builder).freeze());
}

struct Trace final : ExecutionObserver {
    std::set<std::pair<std::size_t, std::size_t>> edges;
    std::size_t accepted = 0;
    std::optional<std::size_t> cpu_key_size;

    void inserted(const CoarseGraph & graph, std::span<const std::size_t>, const GraphTiming &, std::int64_t) override {
        ++accepted;
        if (const auto * cpu = graph.scopes().front().info.bindings.find("cpu_protocol"))
            cpu_key_size = cpu->at("key").size();
    }
    void rejected_layout(const CoarseGraph &, std::string_view, std::size_t) override {}
    void connected(std::size_t source, std::size_t target, Relation relation, std::int64_t, std::optional<std::size_t>) override {
        if (relation == Relation::State) edges.emplace(source, target);
    }
    std::size_t completions = 0, conditions = 0;
    void activated(std::size_t, std::int64_t) override {}
    void completed(std::size_t, std::int64_t) override { ++completions; }
    void conditioned(const BoundaryCondition &) override { ++conditions; }
};

void overflow_vectors() {
    constexpr auto last = std::numeric_limits<std::int64_t>::max();
    operation = "overflow leaves resolve and advance retryable";
    Trace trace;
    Timeline resolve({}, &trace);
    ok(resolve.advance(last));
    const auto event = ok(resolve.defer());
    error_is(resolve.resolve(event, {}, Relation::Control, TimeWindow{last, last}, 1), ErrorCode::overflow);
    require(trace.conditions == 0 && !resolve.ready_now() && !ok(resolve.completed(event)),
        "overflow does not install a window or schedule a completion");
    ok(resolve.resolve(event, {}, Relation::Control, TimeWindow{last, last}, 0));
    require(trace.conditions == 1 && ok(resolve.advance())->time_ns == last, "resolve retries with the same window");

    Timeline advance({}, &trace);
    const auto source = ok(advance.defer());
    const auto first = ok(advance.defer());
    const auto second = ok(advance.defer());
    ok(advance.resolve(source, {}, Relation::Control, TimeWindow{last, last}, 0));
    ok(advance.resolve(first, std::array{source}));
    ok(advance.resolve(second, std::array{source}, Relation::Control, {}, 1));
    const auto count = trace.completions;
    for (int retry = 0; retry < 2; ++retry) {
        error_is(advance.advance(), ErrorCode::overflow);
        require(advance.now_ns() == 0 && trace.completions == count && advance.live_slots() == 3 &&
                !ok(advance.completed(source)) && !ok(advance.completed(first)) && !ok(advance.completed(second)),
            "advance preserves the event and all outgoing edges on overflow");
    }
}

struct Execution {
    Trace trace;
    Timeline timeline{execution_resources, &trace};
    GraphDependencies graph;
    std::map<std::string, GraphDependencies *> pools{{"pool", &graph}};

    Execution(KvPool & kv, ResourceService & resources, std::span<const Request> requests) : graph(kv, resources, requests) {}

    Result<std::vector<std::size_t>> insert(const GraphAccess & access) {
        trace.edges.clear();
        return graph.insert(graph_for(access), timeline, GraphTiming{{10}, {}}, pools);
    }

    void expect(std::size_t start, std::set<std::size_t> sources) const {
        std::set<std::pair<std::size_t, std::size_t>> expected;
        for (const auto source : sources) expected.emplace(source, start);
        require(trace.edges == expected, "exact physical dependency events");
    }

    void drain() {
        while (!timeline.done()) require(ok(timeline.advance(std::nullopt)).has_value(), "timeline advance");
    }
};

void graph_vectors() {
    operation = "graph physical page reuse, logical invalidation and RAW/WAR/WAW";
    const std::array<Request, 2> requests{{{"A", 0, 1, 1}, {"B", 0, 1, 1}}};
    const std::set<std::size_t> delivered{0, 1};
    KvPool pool(2, ok(ServingSettings::make(1, 2, 2, 1)));
    ResourceService service(pool);
    ok(service.call(declare(PageReuse::Prepend, 1), delivered, owner));
    Execution execution(pool, service, requests);
    ok(service.allocate(std::array{KvDemand{0, 2}}, delivered));

    const auto old_writer = ok(execution.insert({"A", StateAccess::Write, 0, 64}));
    execution.expect(old_writer[2], {});
    const auto old_reader = ok(execution.insert({"A", StateAccess::Read, 0, 64}));
    execution.expect(old_reader[2], {old_writer[3]});
    const auto request_slot = ok(execution.insert({"A", StateAccess::Write, 0, 1, "request"}));
    execution.expect(request_slot[2], {});
    ok(service.call(release_request(0), delivered, owner));
    error_is(execution.insert({"A", StateAccess::Read, 0, 64}), ErrorCode::invalid_reference);
    require(execution.trace.edges.empty() && execution.trace.accepted == 3, "stale request read does not submit");
    ok(service.call(releases(std::array{0uz}), delivered, owner));
    execution.graph.invalidate(service.take_changes(), execution.timeline);

    ok(service.allocate(std::array{KvDemand{1, 2}}, delivered));
    error_is(execution.insert({"B", StateAccess::Read, 0, 1, "request"}), ErrorCode::invalid_value);
    const auto reused_slot = ok(execution.insert({"B", StateAccess::Write, 0, 1, "request"}));
    execution.expect(reused_slot[2], {request_slot[3]});
    error_is(execution.insert({"B", StateAccess::Read, 0, 64}), ErrorCode::invalid_value);
    const auto disjoint = ok(execution.insert({"B", StateAccess::Write, 64, 128}));
    execution.expect(disjoint[2], {});
    require(execution.timeline.in_flight(old_writer[3]) && execution.timeline.in_flight(old_reader[3]), "previous accesses still in flight");
    const auto write = ok(execution.insert({"B", StateAccess::Write, 0, 64}));
    execution.expect(write[2], {old_writer[3], old_reader[3]});
    const auto read = ok(execution.insert({"B", StateAccess::Read, 0, 128}));
    execution.expect(read[2], {write[3], disjoint[3]});

    operation = "offset plus bytes overflow and valid near-limit slice";
    constexpr auto max = std::numeric_limits<std::int64_t>::max();
    error_is(execution.insert({"B", StateAccess::Write, 16, 64, {}, max - 32, 1, 2}), ErrorCode::overflow);
    require(execution.trace.edges.empty() && execution.trace.accepted == 7, "overflow does not submit");
    const auto near_limit = ok(execution.insert({"B", StateAccess::Write, 16, 32, {}, max - 32, 1, 2}));
    execution.expect(near_limit[2], {});
    execution.drain();
    const auto clean = ok(execution.insert({"B", StateAccess::Read, 0, 128}));
    execution.expect(clean[2], {});

    operation = "state slot generation and independent physical address space";
    auto declare_aux = state_call("declare");
    declare_aux["capacity"] = 1;
    ok(service.call(declare_aux, delivered, owner));
    auto bind_aux = state_call("bind");
    bind_aux["slot"] = 0;
    bind_aux["request"] = 1;
    auto free_aux = state_call("release");
    free_aux["slot"] = 0;
    ok(service.call(state_call("allocate"), delivered, owner));
    ok(service.call(bind_aux, delivered, owner));
    const auto slot_write = ok(execution.insert({"B", StateAccess::Write, 0, 1, "aux"}));
    execution.expect(slot_write[2], {});
    ok(service.call(free_aux, delivered, owner));
    ok(service.call(state_call("allocate"), delivered, owner));
    bind_aux["request"] = 0;
    ok(service.call(bind_aux, delivered, owner));
    // The generation check also works when this consumer has yet to receive the notification.
    error_is(execution.insert({"A", StateAccess::Read, 0, 1, "aux"}), ErrorCode::invalid_value);
    const auto next_slot_write = ok(execution.insert({"A", StateAccess::Write, 0, 1, "aux"}));
    execution.expect(next_slot_write[2], {slot_write[3]});
    execution.graph.invalidate(service.take_changes(), execution.timeline);
    const auto after_notification = ok(execution.insert({"A", StateAccess::Read, 0, 1, "aux"}));
    execution.expect(after_notification[2], {next_slot_write[3]});
}

namespace reference {

constexpr std::size_t request_count = 6;
constexpr std::size_t aux_capacity = 3;
const std::set<std::size_t> delivered{0, 1, 2, 3, 4};

Result<StructuredValue> reject(ErrorCode code) {
    return std::unexpected(Diagnostic{code, {}, {}});
}

struct RequestRows {
    std::optional<std::size_t> slot;
    std::vector<std::pair<std::size_t, std::uint64_t>> pages;
};

struct Prefix {
    std::size_t node;
    std::size_t page;
    std::int64_t pins;
    std::size_t touched;
};

struct State {
    PageReuse reuse;
    std::vector<std::size_t> ready, deferred, free_slots, free_aux;
    std::vector<std::uint64_t> page_gen, slot_gen;
    std::array<std::uint64_t, aux_capacity> aux_gen{};
    std::array<RequestRows, request_count> requests;
    std::map<std::size_t, std::size_t> owned;
    std::map<std::int64_t, Prefix> prefixes;
    std::map<std::size_t, std::size_t> grants;
    std::map<std::size_t, std::optional<std::size_t>> aux;
    std::size_t next_prefix = 1;
    ResourceChanges changes;

    State(PageReuse policy, std::size_t pages, std::size_t slots)
        : reuse(policy), ready(pages), free_slots(slots), free_aux(aux_capacity), page_gen(pages), slot_gen(slots) {
        std::iota(ready.begin(), ready.end(), 0uz);
        std::iota(free_slots.begin(), free_slots.end(), 0uz);
        std::iota(free_aux.begin(), free_aux.end(), 0uz);
    }

    void flush() {
        std::set<std::size_t> ordered(ready.begin(), ready.end());
        ordered.insert(deferred.begin(), deferred.end());
        ready = {ordered.begin(), ordered.end()};
        deferred.clear();
    }

    Result<StructuredValue> allocate(const std::vector<KvDemand> & rows, bool with_prefix) {
        for (const auto & row : rows) {
            if (!delivered.contains(row.request)) return reject(ErrorCode::unauthorized_rebinding);
        }
        const auto queued_slots = free_slots.size();
        std::set<std::size_t> seen;
        std::size_t slots_needed = 0;
        std::size_t pages_needed = 0;
        for (const auto & row : rows) {
            if (!seen.insert(row.request).second) return reject(ErrorCode::conflict);
            auto & resident = requests[row.request];
            if (!resident.slot && ++slots_needed > queued_slots) return reject(ErrorCode::limit);
            if (row.prefix) {
                const auto found = std::ranges::find_if(prefixes, [&](const auto & entry) { return entry.second.node == row.prefix->node; });
                if (row.prefix->node != 0 && found == prefixes.end()) return reject(ErrorCode::invalid_reference);
                const auto cached = row.prefix->node == 0 ? 0uz : 1uz;
                if (cached && found->second.pins == 0) return reject(ErrorCode::conflict);
                const auto tokens = static_cast<std::size_t>(row.prefix->tokens);
                if (tokens < cached || (!resident.pages.empty() && tokens != resident.pages.size()) ||
                    (tokens > cached && tokens > resident.pages.size())) return reject(ErrorCode::invalid_value);
                if (cached) {
                    const auto page = found->second.page;
                    if (resident.pages.empty()) resident.pages.emplace_back(page, page_gen[page]);
                    else resident.pages[0] = {page, page_gen[page]};
                }
                for (std::size_t i = cached; i < resident.pages.size(); ++i) {
                    const auto [page, generation] = resident.pages[i];
                    if (page_gen[page] != generation) return reject(ErrorCode::stale_generation);
                    if (cached && resident.pages.front().first == page) return reject(ErrorCode::conflict);
                }
            }
            if (row.tokens < 0) return reject(ErrorCode::invalid_value);
            if (row.tokens > 0) {
                for (const auto & [page, generation] : resident.pages) {
                    if (page_gen[page] != generation) return reject(ErrorCode::stale_generation);
                }
            }
            pages_needed += static_cast<std::size_t>(row.tokens);
            if (pages_needed > ready.size() + deferred.size()) return reject(ErrorCode::limit);
        }
        StructuredValue ordering;
        if (pages_needed > ready.size()) {
            ordering = {{"ready_pages", wire_ordinal(ready.size())}, {"released_pages", wire_ordinal(deferred.size())}};
            changes.automatic_merge = true;
            flush();
        }
        StructuredValue::Array result;
        for (const auto & row : rows) {
            auto & resident = requests[row.request];
            if (!resident.slot) {
                resident.slot = free_slots.front();
                free_slots.erase(free_slots.begin());
            }
            std::vector<std::size_t> allocated;
            for (auto remaining = row.tokens; remaining > 0; --remaining) {
                const auto page = ready.front();
                ready.erase(ready.begin());
                resident.pages.emplace_back(page, page_gen[page]);
                owned[page] = row.request;
                allocated.push_back(page);
            }
            result.emplace_back(StructuredValue{{"slot", wire_ordinal(*resident.slot)}, {"new_pages", wire_ordinals(allocated)},
                                                {"indices", wire_ordinals(allocated)}});
        }
        if (with_prefix) return StructuredValue(std::move(result));
        return StructuredValue{{"members", StructuredValue(std::move(result))}, {"ordering", std::move(ordering)}};
    }

    Result<StructuredValue> release_request(std::size_t request) {
        if (!delivered.contains(request)) return reject(ErrorCode::unauthorized_rebinding);
        if (!requests[request].slot) return reject(ErrorCode::conflict);
        const auto slot = *requests[request].slot;
        requests[request] = {};
        free_slots.push_back(slot);
        changes.returned_slots.push_back({slot, slot_gen[slot]++});
        changes.capacity_increased = true;
        return StructuredValue{};
    }

    Result<StructuredValue> release_pages(const std::vector<std::size_t> & pages) {
        for (const auto id : pages) {
            if (id >= page_gen.size()) return reject(ErrorCode::invalid_reference);
            if (!grants.contains(id) && !owned.contains(id)) return reject(ErrorCode::conflict);
        }
        if (std::set(pages.begin(), pages.end()).size() != pages.size()) return reject(ErrorCode::conflict);
        for (const auto id : pages) {
            grants.erase(id);
            owned.erase(id);
            changes.returned_pages.push_back({id, page_gen[id]++});
        }
        if (reuse == PageReuse::Prepend) ready.insert(ready.begin(), pages.begin(), pages.end());
        else deferred.insert(deferred.end(), pages.begin(), pages.end());
        changes.capacity_increased = !pages.empty();
        return StructuredValue(wire_ordinal(pages.size()));
    }

    Result<StructuredValue> insert_prefix(std::int64_t token, std::size_t page, std::size_t stamp) {
        if (page >= page_gen.size()) return reject(ErrorCode::invalid_reference);
        const auto existing = prefixes.find(token);
        if (existing != prefixes.end()) {
            auto & live = existing->second;
            if (page != live.page && !owned.contains(page)) return reject(ErrorCode::conflict);
            live.touched = stamp;
            return StructuredValue{{"node", wire_ordinal(live.node)}, {"existing_tokens", 1}, {"split", StructuredValue::array({0, 0})}};
        }
        if (!owned.contains(page)) return reject(ErrorCode::conflict);
        owned.erase(page);
        const auto node = next_prefix++;
        prefixes.emplace(token, Prefix{node, page, 0, stamp});
        changes.capacity_increased = true;
        return StructuredValue{{"node", wire_ordinal(node)}, {"existing_tokens", 0}, {"split", StructuredValue::array({0, 0})}};
    }

    Result<StructuredValue> match(std::int64_t token, std::size_t stamp) {
        const auto it = prefixes.find(token);
        StructuredValue::Array pages;
        std::size_t node = 0;
        if (it != prefixes.end()) {
            it->second.touched = stamp;
            node = it->second.node;
            pages.emplace_back(wire_ordinal(it->second.page));
        }
        return StructuredValue{{"node", wire_ordinal(node)}, {"pages", StructuredValue(std::move(pages))}, {"split", StructuredValue::array({0, 0})}};
    }

    Result<StructuredValue> pin(std::size_t node, bool acquire) {
        if (node == 0) return StructuredValue(0);
        const auto it = std::ranges::find_if(prefixes, [node](const auto & entry) { return entry.second.node == node; });
        if (it == prefixes.end()) return reject(ErrorCode::invalid_reference);
        auto & prefix = it->second;
        if (!acquire && !prefix.pins) return reject(ErrorCode::conflict);
        const bool was_protected = prefix.pins > 0;
        prefix.pins += acquire ? 1 : -1;
        const auto delta = static_cast<int>(was_protected) - static_cast<int>(prefix.pins > 0);
        changes.capacity_increased = delta > 0;
        return StructuredValue(delta);
    }

    Result<StructuredValue> evict(std::int64_t count) {
        if (count < 0) return reject(ErrorCode::invalid_value);
        StructuredValue::Array groups;
        while (count-- > 0) {
            auto oldest = prefixes.end();
            for (auto it = prefixes.begin(); it != prefixes.end(); ++it) {
                if (it->second.pins > 0) continue;
                const auto order = [](const Prefix & entry) { return std::pair{entry.touched, entry.node}; };
                if (oldest == prefixes.end() || order(it->second) < order(oldest->second)) oldest = it;
            }
            if (oldest == prefixes.end()) break;
            const auto [node, page, pins, touched] = oldest->second;
            ++page_gen[page];
            grants[page] = node;
            groups.emplace_back(StructuredValue::array({wire_ordinal(page)}));
            prefixes.erase(oldest);
        }
        return StructuredValue(std::move(groups));
    }

    Result<StructuredValue> allocate_aux() {
        if (free_aux.empty()) return StructuredValue{};
        const auto slot = free_aux.front();
        free_aux.erase(free_aux.begin());
        aux[slot] = std::nullopt;
        return StructuredValue(wire_ordinal(slot));
    }

    Result<StructuredValue> bind_aux(std::size_t slot, std::size_t request) {
        if (slot >= aux_capacity) return reject(ErrorCode::invalid_reference);
        const auto entry = aux.find(slot);
        if (entry == aux.end()) return reject(ErrorCode::conflict);
        if (!delivered.contains(request)) return reject(ErrorCode::unauthorized_rebinding);
        if ((entry->second && entry->second != request) ||
            std::ranges::any_of(aux, [=](const auto & row) { return row.first != slot && row.second == request; }))
            return reject(ErrorCode::conflict);
        entry->second = request;
        return StructuredValue{};
    }

    Result<StructuredValue> release_aux(std::size_t slot) {
        if (slot >= aux_capacity) return reject(ErrorCode::invalid_reference);
        if (!aux.erase(slot)) return reject(ErrorCode::conflict);
        free_aux.push_back(slot);
        changes.returned_fields.emplace_back("aux", ReturnedUnit{slot, aux_gen[slot]++});
        changes.capacity_increased = true;
        return StructuredValue{};
    }

    Result<std::pair<std::size_t, std::uint64_t>> binding(std::size_t request, std::string_view domain) const {
        const auto missing = std::unexpected(Diagnostic{ErrorCode::invalid_reference, {}, {}});
        if (domain == "aux") {
            for (const auto & [slot, bound] : aux) {
                if (bound == request) return std::pair{slot, aux_gen[slot]};
            }
            return missing;
        }
        const auto & row = requests[request];
        if (!row.slot) return missing;
        if (domain == "request") return std::pair{*row.slot, slot_gen[*row.slot]};
        if (row.pages.empty()) return invalid_value("request has no allocated pages");
        const auto [page, generation] = row.pages[0];
        if (generation != page_gen[page]) return std::unexpected(Diagnostic{ErrorCode::stale_generation, {}, {}});
        return std::pair{page, generation};
    }

    void check(const KvPool & pool, ResourceService & service) const {
        const auto state = snapshot(pool, request_count);
        require(state.ordered == ready && state.deferred == deferred && state.slots == free_slots, "exact allocator queues");
        std::map<std::size_t, PageSnapshot> partition;
        const auto add = [&](std::size_t page, PageState kind, std::optional<std::size_t> request = {},
                             std::optional<std::size_t> prefix = {}, std::int64_t pins = 0, bool granted = false) {
            require(partition.emplace(page, PageSnapshot{kind, page_gen[page], request, prefix, pins, granted}).second,
                    "page partition components are disjoint");
        };
        for (const auto page : ready) add(page, PageState::FreeOrdered);
        for (const auto page : deferred) add(page, PageState::FreeDeferred);
        for (const auto & [page, request] : owned) add(page, PageState::Owned, request);
        for (const auto & [page, node] : grants) add(page, PageState::Cached, {}, node, 0, true);
        std::int64_t evictable = 0, protected_tokens = 0;
        for (const auto & [token, prefix] : prefixes) {
            add(prefix.page, PageState::Cached, {}, prefix.node, prefix.pins);
            if (prefix.pins) ++protected_tokens;
            else ++evictable;
            require(ok(pool.prefixes().binding(prefix.node)) == std::vector{prefix.page}, "exact prefix handle bindings");
        }
        require(partition.size() == page_gen.size(), "page partition covers every physical page");
        for (const auto & [page, expected] : partition) require(state.pages[page] == expected, "exact page metadata and partition parity");
        require(state.evictable == evictable && state.protected_tokens == protected_tokens, "exact prefix token counts");
        for (std::size_t request = 0; request < requests.size(); ++request) {
            const auto & expected = requests[request];
            const auto & got = state.requests[request];
            require(expected.slot.has_value() == got.slot.has_value(), "request slot presence");
            if (expected.slot)
                require(got.slot->slot == *expected.slot && got.slot->generation == slot_gen[*expected.slot], "exact request slot generation");
            require(got.allocated_tokens == wire_ordinal(expected.pages.size()) && got.pages.size() == expected.pages.size(),
                    "exact request extent");
            for (std::size_t i = 0; i < expected.pages.size(); ++i)
                require(got.pages[i] == PageBinding{expected.pages[i].first, expected.pages[i].second}, "exact request page binding");
            const auto state_slot = service.slot("aux", request);
            const auto expected_slot = binding(request, "aux");
            if (expected_slot)
                require(state_slot && state_slot->slot == expected_slot->first && state_slot->generation == expected_slot->second,
                        "exact aux slot binding/generation");
            else error_is(state_slot, ErrorCode::invalid_reference);
        }
        const auto available = service.call(state_call("available"), delivered, ResourceRole::Observer);
        require(ok(available) == StructuredValue(wire_ordinal(free_aux.size())), "exact available aux slot count");
    }
};

struct Byte {
    std::optional<std::uint64_t> initialized;
    std::optional<std::size_t> latest;
    std::set<std::size_t> reads;
    std::set<std::size_t> writes;
};

// One cell per byte gives a reference with no interval splitting or merging.
struct HazardOracle {
    std::map<std::tuple<std::string, std::size_t, std::int64_t>, Byte> bytes;
    std::size_t next_event = 0;
    std::size_t reused_conflicts = 0;

    void access(const State & state, Execution & execution, std::size_t request, const GraphAccess & spec) {
        const std::string_view domain = spec.field.empty() ? "kv" : std::string_view(spec.field);
        const auto row = state.binding(request, domain);
        const auto actual = execution.insert(spec);
        if (!row) {
            error_is(actual, row.error().code());
            require(execution.trace.edges.empty() && execution.trace.accepted == next_event / 4, "invalid binding leaves graph untouched");
            return;
        }
        const auto [physical, generation] = *row;
        const bool write = spec.mode == StateAccess::Write;
        std::set<std::size_t> edges;
        bool initialized = true;
        bool reused = false;
        for (auto offset = spec.begin; offset < spec.end; ++offset) {
            const auto found = bytes.find({std::string(domain), physical, offset});
            if (found == bytes.end()) {
                initialized = false;
                continue;
            }
            const auto & byte = found->second;
            initialized &= byte.initialized == generation;
            if (write) {
                edges.insert(byte.reads.begin(), byte.reads.end());
                edges.insert(byte.writes.begin(), byte.writes.end());
                reused |= byte.initialized && byte.initialized != generation && (!byte.reads.empty() || !byte.writes.empty());
            } else if (byte.latest) edges.insert(*byte.latest);
        }
        if (!write && !initialized) {
            error_is(actual, ErrorCode::invalid_value);
            require(execution.trace.edges.empty() && execution.trace.accepted == next_event / 4, "uninitialized read leaves graph untouched");
            return;
        }
        const auto events = ok(actual);
        require(events == std::vector{next_event, next_event + 1, next_event + 2, next_event + 3}, "rejected graph must not consume event IDs");
        execution.expect(next_event + 2, edges);
        const auto finish = next_event + 3;
        if (reused) ++reused_conflicts;
        next_event += 4;
        for (auto offset = spec.begin; offset < spec.end; ++offset) {
            auto & byte = bytes[{std::string(domain), physical, offset}];
            if (write) {
                byte.initialized = generation;
                byte.latest = finish;
                byte.writes.insert(finish);
            } else byte.reads.insert(finish);
        }
    }

    void drain(Execution & execution) {
        execution.drain();
        for (auto & [_, byte] : bytes) {
            byte.latest.reset();
            byte.reads.clear();
            byte.writes.clear();
        }
    }
};

} // namespace reference

constexpr std::size_t trace_count = 256;
constexpr std::size_t steps_per_trace = 96;

void randomized_traces() {
    std::mt19937_64 rng(seed);
    const auto choose = [&](std::size_t count) { return rng() % count; };
    const std::array<Request, reference::request_count> jobs{{{"A", 0, 1, 1}, {"B", 0, 1, 1}, {"C", 0, 1, 1},
                                                            {"D", 0, 1, 1}, {"E", 0, 1, 1}, {"F", 0, 1, 1}}};
    using reference::delivered;
    std::size_t checked_reuse = 0;
    std::size_t failures = 0;
    std::size_t grants = 0;
    std::size_t automatic_merges = 0;
    std::size_t split_count = 0, expected_splits = 0;
    for (case_index = 0; case_index < trace_count; ++case_index) {
        step_index = 0;
        operation = "declare pools";
        const auto capacity = 1 + choose(8);
        const auto slots = 1 + choose(4);
        const auto reuse = choose(2) == 0 ? PageReuse::Prepend : PageReuse::DeferredSorted;
        KvPool pool(jobs.size(), ok(ServingSettings::make(wire_ordinal(slots), wire_ordinal(capacity), 1, 1)));
        ResourceService service(pool);
        Execution execution(pool, service, jobs);
        reference::State model(reuse, capacity, slots);
        reference::HazardOracle hazards;
        ok(service.call(declare(reuse, slots), delivered, owner));
        auto decl = state_call("declare");
        decl["capacity"] = wire_ordinal(reference::aux_capacity);
        ok(service.call(decl, delivered, owner));
        error_is(service.call(decl, delivered, owner), ErrorCode::conflict);
        const auto run = [&](const StructuredValue & input, auto evaluate) {
            operation = ok(wire_json(input));
            auto next = model;
            auto expected = evaluate(next);
            const auto actual = service.call(input, delivered, owner);
            const auto changes = service.take_changes();
            if (!expected) {
                ++failures;
                error_is(actual, expected.error().code());
                require(changes == ResourceChanges{}, "failed operation added no changes");
            } else {
                const auto result = ok(actual);
                if (result != *expected)
                    require(false, "result " + ok(wire_json(result)) + " differs from reference " + ok(wire_json(*expected)));
                require(changes == next.changes, "exact resource changes");
                automatic_merges += static_cast<std::size_t>(changes.automatic_merge);
                model = std::move(next);
                model.changes = {};
            }
            execution.graph.invalidate(changes, execution.timeline);
        };
        const auto batch = [&](const std::vector<KvDemand> & rows, bool prefix_bind) {
            StructuredValue::Array wire;
            for (const auto & row : rows) {
                if (!prefix_bind) wire.push_back(demand(row.request, row.tokens));
                else {
                    wire.emplace_back(StructuredValue{{"request", wire_ordinal(row.request)}});
                    if (row.prefix) wire.back()["prefix"] = {{"node", wire_ordinal(row.prefix->node)}, {"tokens", row.prefix->tokens}};
                }
            }
            run(members(prefix_bind ? "slots" : "allocate", std::move(wire)), [&](auto & next) { return next.allocate(rows, prefix_bind); });
        };
        const auto apply_graph = [&](std::size_t request, StateAccess mode, std::string field, std::int64_t begin, std::int64_t end) {
            operation = std::string(mode == StateAccess::Write ? "write " : "read ") + jobs[request].id + " " + field
                + " [" + std::to_string(begin) + "," + std::to_string(end) + ")";
            hazards.access(model, execution, request, {jobs[request].id, mode, begin, end, std::move(field)});
        };
        const auto return_pages = [&](const std::vector<std::size_t> & pages) {
            run(releases(pages), [&](auto & next) { return next.release_pages(pages); });
        };
        const auto return_request = [&](std::size_t request) {
            run(release_request(request), [&](auto & next) { return next.release_request(request); });
        };

        // Drive a guaranteed in-flight page reuse in every trace, with a seed-selected byte range.
        const auto offset = wire_ordinal(choose(8)) * 8;
        for (; step_index < 8; ++step_index) {
            switch (step_index) {
                case 0: batch({{0, wire_ordinal(capacity)}}, false); break;
                case 1: apply_graph(0, StateAccess::Write, {}, offset, offset + 32); break;
                case 2: apply_graph(0, StateAccess::Read, {}, offset + 8, offset + 24); break;
                case 3: return_request(0); break;
                case 4: return_pages({0}); break;
                case 5: batch({{1, 1}}, false); break;
                case 6: apply_graph(1, StateAccess::Write, {}, offset + 16, offset + 48); break;
                case 7: apply_graph(1, StateAccess::Read, {}, offset + 16, offset + 32); break;
            }
            model.check(pool, service);
        }

        for (; step_index < steps_per_trace; ++step_index) {
            const auto kind = choose(19);
            const auto request = choose(jobs.size());
            const auto page = choose(capacity + 1);
            const auto slot = choose(reference::aux_capacity + 1);
            const auto random_prefix = model.prefixes.empty() ? model.prefixes.end() :
                std::next(model.prefixes.begin(), static_cast<std::ptrdiff_t>(choose(model.prefixes.size())));
            const auto prefix_id = random_prefix == model.prefixes.end() || choose(6) == 0 ? model.next_prefix + 1 : random_prefix->second.node;
            const auto token = random_prefix != model.prefixes.end() && choose(3) != 0 ? random_prefix->first : wire_ordinal(step_index) + 1;
            switch (kind) {
                case 0:
                case 1:
                case 2: {
                    const bool prefix_bind = kind == 2;
                    std::vector<KvDemand> rows;
                    const auto count = 1 + choose(kind == 0 ? 1 : 4);
                    for (std::size_t j = 0; j < count; ++j) {
                        const auto tokens = prefix_bind ? 0 : wire_ordinal(choose(5)) - 1;
                        auto & row = rows.emplace_back(KvDemand{j == 0 ? request : choose(jobs.size()), tokens});
                        if (prefix_bind && choose(2) == 0) row.prefix = PrefixBinding{prefix_id, 1};
                    }
                    batch(rows, prefix_bind);
                    break;
                }
                case 3: return_request(request); break;
                case 4:
                case 5: {
                    std::vector<std::size_t> available;
                    for (const auto & [id, _] : model.owned) available.push_back(id);
                    for (const auto & [id, _] : model.grants) available.push_back(id);
                    if (kind == 5 || available.empty()) {
                        return_pages({page, choose(capacity + 1), choose(capacity + 1), choose(capacity + 1)});
                    } else {
                        std::shuffle(available.begin(), available.end(), rng);
                        available.resize(std::min(available.size(), 1 + choose(3)));
                        return_pages(available);
                    }
                    break;
                }
                case 6: {
                    const auto insert_page = !model.owned.empty() && choose(4) != 0
                        ? std::next(model.owned.begin(), static_cast<std::ptrdiff_t>(choose(model.owned.size())))->first : page;
                    auto input = prefix_call("insert");
                    input["tokens"] = StructuredValue::array({token});
                    input["pages"] = StructuredValue::array({wire_ordinal(insert_page)});
                    run(input, [&](auto & next) { return next.insert_prefix(token, insert_page, step_index); });
                    break;
                }
                case 7: {
                    auto input = prefix_call("match");
                    input["tokens"] = StructuredValue::array({token});
                    run(input, [&](auto & next) { return next.match(token, step_index); });
                    break;
                }
                case 8: {
                    auto input = prefix_call("lock");
                    const bool acquire = choose(2) == 0;
                    input["node"] = wire_ordinal(prefix_id);
                    input["acquire"] = acquire;
                    run(input, [&](auto & next) { return next.pin(prefix_id, acquire); });
                    break;
                }
                case 9: {
                    auto input = prefix_call("evict");
                    const auto count = wire_ordinal(choose(5)) - 1;
                    const auto before = model.grants.size();
                    input["tokens"] = count;
                    run(input, [&](auto & next) { return next.evict(count); });
                    grants += model.grants.size() - before;
                    break;
                }
                case 10: run(state_call("allocate"), [](auto & next) { return next.allocate_aux(); }); break;
                case 11: {
                    auto input = state_call("bind");
                    input["slot"] = wire_ordinal(slot);
                    input["request"] = wire_ordinal(request);
                    run(input, [&](auto & next) { return next.bind_aux(slot, request); });
                    break;
                }
                case 12: {
                    auto input = state_call("release");
                    input["slot"] = wire_ordinal(slot);
                    run(input, [&](auto & next) { return next.release_aux(slot); });
                    break;
                }
                case 13:
                case 14:
                case 15: {
                    const std::array<std::string, 3> names{"", "request", "aux"};
                    const auto & field = names[kind - 13];
                    const auto mode = choose(2) == 0 ? StateAccess::Read : StateAccess::Write;
                    const auto begin = field.empty() ? wire_ordinal(choose(8)) * 8 : 0;
                    const auto end = field.empty() ? begin + 8 * (1 + wire_ordinal(choose(8))) : 1;
                    apply_graph(request, mode, field, begin, end);
                    break;
                }
                case 16: {
                    operation = "explicit deferred flush";
                    pool.flush();
                    if (reuse == PageReuse::DeferredSorted) model.flush();
                    require(service.take_changes() == ResourceChanges{}, "explicit flush is distinct from automatic merge");
                    break;
                }
                case 17: operation = "complete and retire in-flight events"; hazards.drain(execution); break;
                case 18: {
                    auto input = state_call("bind");
                    input["field"] = "unknown";
                    input["slot"] = wire_ordinal(slot);
                    input["request"] = wire_ordinal(request);
                    run(input, [](auto &) { return reference::reject(ErrorCode::invalid_reference); });
                    break;
                }
            }
            model.check(pool, service);
        }
        operation = "randomized multipage radix split";
        const auto page_size = 2 + choose(3);
        const auto original_pages = 2 + choose(3);
        const auto shared_pages = 1 + choose(original_pages);
        const auto original_size = page_size * original_pages;
        const auto shared_size = page_size * shared_pages;
        KvPool radix(2, ok(ServingSettings::make(2, wire_ordinal(original_size), wire_ordinal(page_size), 1)));
        ok(radix.declare_resources(2, PageReuse::Prepend));
        auto allocated = ok(radix.allocate(std::array{KvDemand{0, wire_ordinal(original_size)}}));
        const auto & original = allocated.members.front().new_pages;
        std::vector<std::int64_t> key(original_size);
        for (auto & token : key) token = wire_ordinal(choose(64));
        std::vector<CachePage> cache;
        for (const auto page_id : original) cache.emplace_back(std::get<OwnedPage>(ok(radix.return_handle(page_id))));
        const auto inserted = ok(radix.cache_prefix(key, cache, delivered));
        ok(radix.lock_prefix(inserted.node, true));
        auto divergent = key;
        if (shared_size < original_size) ++divergent[shared_size];
        else divergent.push_back(wire_ordinal(choose(64)));
        const auto match = ok(radix.match_prefix(divergent));
        const std::vector<std::size_t> expected_pages(original.begin(), original.begin() + static_cast<std::ptrdiff_t>(shared_pages));
        const auto split = shared_pages != original_pages;
        split_count += static_cast<std::size_t>(match.split.prefix_tokens != 0);
        expected_splits += static_cast<std::size_t>(split);
        require(match.matched_tokens == shared_size && match.pages == expected_pages &&
            match.split.prefix_tokens == (split ? shared_size : 0) &&
            match.split.suffix_tokens == (split ? original_size - shared_size : 0), "radix split matches the shared-page oracle");
        require(ok(radix.prefixes().binding(inserted.node)) == original &&
            ok(radix.prefixes().binding(match.node)) == expected_pages, "split preserves both handle extents");
        for (std::size_t page = 0; page < original.size(); ++page) {
            const auto state = ok(radix.page(original[page]));
            require(state.borrow_refs == 1 && state.prefix == (page < shared_pages ? match.node : inserted.node),
                "split preserves pinning and changes ownership only for shared pages");
        }
        checked_reuse += hazards.reused_conflicts;
        operation = "drain final frontier";
        hazards.drain(execution);
    }
    require(split_count > 0 && split_count == expected_splits, "interior split coverage");
    require(checked_reuse >= trace_count && failures > trace_count && grants > 0 && automatic_merges > 0, "trace coverage");
    std::cout << "stage3_timeline resource/hazard oracle PASS seed=" << seed << " traces=" << trace_count
              << " steps_per_trace=" << steps_per_trace << " rejected_operations=" << failures
              << " granted_pages=" << grants << " automatic_merges=" << automatic_merges
              << " splits=" << split_count << " reuse_conflicts=" << checked_reuse << '\n';
}


CoarseGraph stream_graph(bool wait, std::int64_t repeats = 1) {
    GraphBuilder builder;
    builder.environment = std::make_shared<const StructuredValue>(StructuredValue::object());
    builder.resources = execution_resources;
    GraphScope scope{{std::nullopt, "action", "stream_vector", "stream_vector", {}, {}, {},
        std::make_shared<const StructuredValue>(StructuredValue::object()), StructuredValue::object()},
        {{"call.enter", Direction::Input, PortUse::Control, Relation::Order, 0, {}},
         {"call.return", Direction::Output, PortUse::Control, Relation::Order, 1, {}}}};
    builder.events = {{0, 0}, {0, 0}};
    builder.edges = {{0, 1, Relation::Order}};
    if (wait) {
        scope.ports.push_back({"stream.wait", Direction::Input, PortUse::Control, Relation::Signal,
            1, {}, StreamWait<std::size_t>{1, 0}});
    } else {
        builder.events.insert(builder.events.end(), {{0, 1}, {0, 1}});
        builder.edges.push_back({0, 2, Relation::Submission});
        builder.work.push_back({0, 1, WorkKind::Device, 2, 3, {}, ok(PositiveRepeat::make(repeats))});
    }
    builder.scopes.push_back(std::move(scope));
    return ok(std::move(builder).freeze());
}

std::filesystem::path test_directory() {
    auto name = (std::filesystem::temp_directory_path() / "prologue-wave3-XXXXXX").string();
    require(::mkdtemp(name.data()) != nullptr, "create temporary directory");
    return name;
}

void publication_vectors(const std::filesystem::path & directory) {
    operation = "publication replaces only its current footer";
    StorageBudget budget(1024);
    const auto path = directory / "footer.jsonl";
    auto publication = ok(Publication::open(path, "fixture", budget));
    ok(publication.append(1));
    ok(publication.seal(2));
    ok(publication.append(3));
    ok(publication.seal(4));
    ok(publication.seal(5));
    const auto receipt = ok(publication.finish(true, true));
    error_is(publication.seal(6), ErrorCode::invalid_value);
    error_is(publication.append(6), ErrorCode::invalid_value);
    error_is(publication.prepare(), ErrorCode::invalid_value);
    publication.commit();
    const auto bytes = ok(read_json_bytes(path));
    require(bytes == "1\n2\n3\n5\n" && receipt.bytes == bytes.size() && receipt.sha256 == ok(sha256(bytes)),
        "replacement preserves appended records, byte count and digest");
}

class AdmissionGraphs final : public ActionGraphs {
public:
    explicit AdmissionGraphs(const sglang::WorkerBindings & worker) : worker_(worker) {}

    Result<ActionOutcome> build(const ServingAction &, const StructuredValue &, std::vector<TemplateInterval> *,
                                std::stop_token) override {
        return invalid_value("mixed turn must stop before graph admission");
    }
    Result<std::map<std::string, TensorLayout>> outputs(std::string_view, const StructuredValue &,
                                                        const Parameters &) const override {
        return invalid_value("no output geometry in the turn fixture");
    }
    Result<std::optional<StructuralGap>> probe(const ServingAction &, const StructuredValue &) const override {
        return std::nullopt;
    }
    Result<void> qualify_bindings(const StructuredValue & bindings, const StructuredValue & work) const override {
        return worker_.state_inputs(bindings, work).transform([](const auto &) {});
    }
    void append_retained_bindings(std::vector<std::string_view> &) const override {}

private:
    const sglang::WorkerBindings & worker_;
};

void native_admission_vectors(const std::filesystem::path & directory) {
    operation = "directed collective exchanges and atomic mixed turn";
    using Json = StructuredValue;
    const auto settings = ok(ServingSettings::make(2, 4, 1, 4));
    KvPool first_pool(1, settings), second_pool(1, settings);
    ResourceService first(first_pool), second(second_pool);
    const std::set<std::size_t> delivered{0};
    ok(first.call(declare(PageReuse::Prepend, 2), delivered, owner));
    ok(first.allocate(std::array{KvDemand{0, 2}}, delivered));
    auto declare_aux = state_call("declare");
    declare_aux["capacity"] = 2;
    ok(first.call(declare_aux, delivered, owner));
    const auto aux = ok(first.call(state_call("allocate"), delivered, owner));
    auto bind_aux = state_call("bind");
    bind_aux["slot"] = aux;
    bind_aux["request"] = 0;
    ok(first.call(bind_aux, delivered, owner));
    const auto slot = ok(first.slot("aux", 0));
    const auto state = snapshot(first_pool, 1);
    first.take_changes();

    const Json layout{{"start_layer", 0}, {"end_layer", 1}};
    const Json environment{{"framework", "sglang"}, {"implementation", {{"framework_revision", "fixture"}}},
        {"parallel", {{"rank", 0}}}, {"kv_layout", layout},
        {"worker_roles", {{"0", {{"representative", 0}, {"modules", Json::array()}, {"kv_layout", layout}}}}}};
    TemplateLibrary library;
    library.domain = ok(sglang::NativeTemplates::domain(environment));
    const Resource lane{{ResourceKind::Thread, "control", true}, 0, "host0"};
    const Resource peer_lane{{ResourceKind::Thread, "control", true}, 1, "host1"};
    library.resources = {lane};
    const auto bindings = ok(sglang::WorkerBindings::make(library, environment));
    AdmissionGraphs graphs(bindings);
    const std::vector<Request> requests{{"request", 0, 1, 1}};
    GraphDependencies first_dependencies(first_pool, first, requests), second_dependencies(second_pool, second, requests);
    const NativeInstance instance{"instance", settings, {}, {
        {"instance/0", 0, lane, first, graphs, first_dependencies, {}, {}, {}},
        {"instance/1", 1, peer_lane, second, graphs, second_dependencies, {}, {}, {}},
    }, 0, false, nullptr, "none"};
    const auto path = directory / "admission.sock";
    auto listener = ok(FramedUdsPeer::listen(path));
    std::jthread broker([&] {
        ok(wait_socket(listener.get(), POLLIN, -1, 3000));
        auto peer = ok(FramedUdsPeer::accept(listener.get()));
        auto receive = [&] {
            for (;;) {
                ok(wait_socket(peer.fd(), POLLIN, -1, 3000));
                if (auto message = ok(peer.read())) return *std::move(message);
            }
        };
        const auto reply = [&](Json turn, Json calls, Json ack = nullptr) {
            turn["kind"] = "reply";
            turn["body"] = {{"progress", calls.empty() ? "quiescent" : "ready"}, {"calls", std::move(calls)}};
            if (!ack.is_null()) turn["body"]["ack"] = std::move(ack);
            ok(peer.queue(ok(wire_json(turn))));
            ok(peer.write());
        };
        const auto call = [](int rank, int sequence, std::string_view op, Json args) {
            return Json{{"call_id", Json::array({1, rank, sequence})}, {"rank", rank},
                        {"seq", sequence}, {"op", op}, {"args", std::move(args)}};
        };
        auto hello = receive();
        const auto nonce = hello.at("body").at("command").at("plan_nonce");
        reply(std::move(hello), Json::array(), {{"op", "hello"}, {"ok", true}, {"plan_nonce", nonce}});
        reply(receive(), Json::array({call(0, 0, "ready", {{"phase", "bootstrap"}}),
                                      call(1, 0, "ready", {{"phase", "bootstrap"}})}));
        reply(receive(), Json::array({call(0, 1, "ready", {{"phase", "initialized"}}),
                                      call(1, 1, "ready", {{"phase", "initialized"}})}));
        const auto transfer = [&](int rank, int seq, int sender, int receiver) {
            return call(rank, seq, "collective", {{"operation", "transfer"}, {"group", Json::array({sender, receiver})},
                {"sequence", 0}, {"operand", {{"dtype", "int64"}, {"shape", Json::array({1})},
                    {"bytes", 8}, {"binding", rank == sender ? "send" : "recv"}}}});
        };
        reply(receive(), Json::array({transfer(0, 2, 0, 1), transfer(1, 2, 1, 0),
                                      transfer(0, 3, 1, 0), transfer(1, 3, 0, 1)}));
        reply(receive(), Json::array({call(0, 4, "idle", {{"waiting", true}}),
                                      call(1, 4, "idle", {{"waiting", true}})}));

        reply(receive(), Json::array({call(0, 5, "input", {{"waiting", false}, {"in_flow", false},
            {"context", Json::object()}, {"poll_deadline_ns", nullptr}})}));
        auto mixed = Json::array();
        const auto unit = Json{{"type", "unit"}, {"value", nullptr}};
        mixed.push_back(call(0, 6, "resource", {{"call", "release_pages"}, {"operation", unit},
            {"args", {{"pages", Json::array({0})}}}}));
        mixed.push_back(call(0, 7, "resource", {{"call", "state_slots"}, {"operation", "release"},
            {"args", {{"field", "aux"}, {"slot", aux}}}}));
        mixed.push_back(call(0, 8, "resource", {{"call", "state_slots"}, {"operation", "declare"},
            {"args", {{"field", "uncommitted"}, {"capacity", 1}}}}));
        mixed.push_back(call(0, 9, "action", {{"action", "output_skip"}, {"condition", Json::object()},
            {"parameters", Json::object()}, {"outputs", Json::array()}, {"work", {
                {"members", Json::array()}, {"live_batches", Json::array()}, {"live_values", Json::array()},
                {"batch", nullptr}, {"values", Json::object()}, {"allocations", Json::object()},
                {"bindings", {{"transport_order", Json::array({false})}}}}}}));
        auto turn = receive();
        const auto & accepted = turn.at("body").at("replies");
        require(accepted.size() == 1 && accepted.at(0).at("result").at("value").at("arrivals") == Json::array({0}),
            "the pending resource calls own a delivered request");
        reply(std::move(turn), std::move(mixed));

        const auto ending = receive();
        const auto & rejected = ending.at("body").at("replies");
        require(rejected.size() == 4, "the four calls receive correlated errors");
        for (const auto & row : rejected)
            require(row.at("error").at("pointer") == "/work/bindings/transport_order/0", "shared binding failure pointer");
        reply(ending, Json::array(), {{"op", "teardown"}, {"ok", true}});
    });
    auto worker = ok(WorkerProtocol::connect(path, -1));
    Timeline timeline({lane, peer_lane});
    ServiceTimes times(InputBasis::nominal);
    NativeController controller(requests, timeline, times, nullptr, nullptr, nullptr);
    ok(controller.initialize(std::array{instance}, Json::object(), nullptr, Json::object(), "admission", -1,
        [&]() -> Result<WorkerProtocol *> { return &worker; }, {}));
    const auto mixed = controller.plan(0);
    error_is(mixed, ErrorCode::invalid_value);
    require(mixed.error().pointer() == "/work/bindings/transport_order/0", "malformed bindings fail during admission");
    require(snapshot(first_pool, 1) == state && first.take_changes() == ResourceChanges{},
        "KV generations, ownership and free-list order survive mixed turn rejection");
    require(ok(first.slot("aux", 0)) == slot &&
        ok(first.call(state_call("available"), delivered, owner)) == Json(1), "slot generation and availability stay intact");
    auto absent = state_call("available");
    absent["field"] = "uncommitted";
    error_is(first.call(absent, delivered, owner), ErrorCode::invalid_reference);
    ok(worker.teardown("fixture done"));
}

void lease_and_stream_vectors(const std::filesystem::path & directory) {
    operation = "dual return leases, stale owner, slot reuse, and scalar stream signal";
    Timeline slots({});
    const auto event = ok(slots.defer());
    const auto a = ok(slots.acquire(event, LeaseOwnerKind::pending_return, 123));
    const auto b = ok(slots.acquire(event, LeaseOwnerKind::caller_return, 123));
    ok(slots.resolve(event, {}));
    require(ok(slots.drain()).size() == 1, "completed shared return");
    ok(slots.release(a));
    error_is(slots.trace_id(a), ErrorCode::stale_generation);
    require(ok(slots.frontier(b)) == CompletedFrontier{0, event}, "second owner retains completed slot");
    ok(slots.release(b));
    require(slots.live_slots() == 0, "last release reclaims event");
    const auto next = ok(slots.defer());
    const auto observation = ok(slots.acquire(next, LeaseOwnerKind::unconsumed_observation, 4));
    const auto producer = ok(slots.acquire(next, LeaseOwnerKind::observation_producer, 4));
    const auto comm = ok(slots.acquire(next, LeaseOwnerKind::unpaired_communication, 9));
    require(next != event && observation.event_index == a.event_index && observation.generation == a.generation + 1, "generation and trace IDs are independent");
    ok(slots.resolve(next, {}));
    require(ok(slots.drain()).size() == 1, "observation producer completion");
    ok(slots.release(observation));
    ok(slots.release(producer));
    require(ok(slots.trace_id(comm)) == next && slots.active_leases() == 1, "unpaired endpoint retains completed boundary");
    slots.revoke();
    error_is(slots.release(comm), ErrorCode::stale_generation);
    require(slots.done() && slots.live_slots() == 0 && slots.active_leases() == 0 && ok(slots.drain()).empty(), "cancel revokes all storage and readiness");

    const auto * named_trace = std::getenv("PROLOGUE_TIMELINE_TRACE_PATH");
    const auto path = named_trace ? std::filesystem::path(named_trace) : directory / "stream.jsonl";
    StorageBudget budget(1'000'000);
    ExecutionTrace trace(ok(Publication::open(path, "trace", budget)));
    Timeline timeline(execution_resources, &trace);
    const auto command = stream_graph(false);
    const auto ids = ok(timeline.insert(command, GraphTiming{{1}, {}}, {}));
    const auto tail = ok(timeline.acquire(ids.back(), LeaseOwnerKind::pending_return, 17));
    ok(timeline.release(tail));
    require(ok(timeline.drain()).size() == 3, "stream command accepted at t=0");
    const auto finish = ok(timeline.drain());
    require(finish.size() == 1 && finish.front().event == ids.back(), "stream command completed at t=1");
    require(timeline.live_slots() == 0 && timeline.active_leases() == 0, "completed tails carry zero leases");
    const auto unrelated = ok(timeline.defer());
    const auto reuse = ok(timeline.acquire(unrelated, LeaseOwnerKind::pending_return, 18));
    require(reuse.event_index == tail.event_index && reuse.generation == tail.generation + 1, "unrelated event reuses the source slot");
    ok(timeline.resolve(unrelated, {}));
    ok(timeline.release(reuse));
    require(ok(timeline.drain()).size() == 1, "unrelated event reclaims same slot again");
    const auto wait = stream_graph(true);
    const auto join = ok(timeline.insert(wait, GraphTiming{{}, {}}, {}));
    require(ok(timeline.drain()).size() == 2, "wait completes against scalar frontier");
    ok(trace.prepare());
    ok(trace.finish());

    std::ifstream stream(path);
    std::string line;
    std::size_t matched = 0;
    bool activation_seen = false;
    while (std::getline(stream, line)) {
        const auto row = ok(JsonDocument::parse(line));
        const auto & value = root_view(row);
        if (value.at("kind") == StructuredValue("activation") && value.at("event") == StructuredValue(wire_ordinal(join.front())))
            activation_seen = true;
        if (value.at("kind") != StructuredValue("edge") || !value.contains("activation")) continue;
        require(activation_seen && value.at("activation") == StructuredValue(wire_ordinal(join.front())) &&
            value.at("source") == StructuredValue(wire_ordinal(ids.back())) &&
            value.at("target") == StructuredValue(wire_ordinal(join.back())) &&
            value.at("relation") == StructuredValue("signal") && value.at("delay_ns") == StructuredValue(0),
            "trace contains exact activated signal edge from A after slot reuse");
        ++matched;
    }
    require(matched == 1, "one completed frontier dependency");
}


const std::vector<Resource> communication_resources{
    {{ResourceKind::Thread, "communication", true}, 0, "comm/0"},
    {{ResourceKind::Thread, "communication", true}, 1, "comm/1"},
};

CoarseGraph communication_graph(std::string operation_name, std::int64_t rank, std::int64_t width = 2,
                                std::optional<PeerRows> rows = {}, bool bad_extent = false) {
    const auto resource = static_cast<std::size_t>(rank);
    const auto p2p = operation_name == "transfer";
    const auto expert = operation_name == "dispatch" || operation_name == "combine";
    GraphScope scope{{std::nullopt, "action", "exchange", "exchange", {}, {}, {},
        std::make_shared<const StructuredValue>(StructuredValue::object()), StructuredValue::object()},
        {{"call.enter", Direction::Input, PortUse::Control, Relation::Order, 0, {}},
         {"call.return", Direction::Output, PortUse::Control, Relation::Communication, 1, {}, {}, 0}}};
    for (const auto direction : {Direction::Input, Direction::Output}) {
        if (p2p && direction != (rank == 0 ? Direction::Input : Direction::Output)) continue;
        const auto name = expert ? "hidden_states" : "operand";
        const auto ordinal = direction == Direction::Input ? 0uz : 1uz;
        std::int64_t count = 2;
        if (rows) {
            const auto & split = direction == Direction::Input ? rows->send : rows->receive;
            count = std::accumulate(split.begin(), split.end(), std::int64_t{0});
        }
        if (bad_extent) ++count;
        scope.ports.push_back({name, direction, PortUse::Metadata, Relation::Order, ordinal,
            TensorObservation{"operand", "operand", 0, "float16", {count, width}, {}}});
    }
    scope.communication = CommunicationGroup{"channel", std::move(operation_name), {0, 1}, {0, 1}, rank, 0, {}, false, std::move(rows)};
    GraphBuilder builder;
    builder.environment = std::make_shared<const StructuredValue>(StructuredValue::object());
    builder.resources = communication_resources;
    builder.scopes.push_back(std::move(scope));
    builder.events = {{0, resource}, {0, resource}};
    builder.edges = {{0, 1, Relation::Order}};
    return ok(std::move(builder).freeze());
}

void communication_vectors() {
    operation = "frozen communication operations, byte closure, versioned matching and endpoint leases";
    constexpr std::array<std::string_view, 14> operations{"all_gather", "all_gather_into_tensor", "all_reduce", "broadcast",
        "quant_all_reduce", "reduce", "reduce_scatter", "reduce_scatter_tensor", "all_to_all", "all_to_all_single",
        "all_to_all_v", "combine", "dispatch", "transfer"};
    for (const auto name : operations) {
        const bool split = name.starts_with("all_to_all") || name == "combine" || name == "dispatch";
        const auto left = communication_graph(std::string(name), 0, 2, split ? std::optional(PeerRows{{1, 2}, {1, 3}}) : std::nullopt);
        const auto right = communication_graph(std::string(name), 1, 2, split ? std::optional(PeerRows{{3, 4}, {2, 4}}) : std::nullopt);
        Timeline timeline(communication_resources);
        CommunicationLinks links;
        const auto a = ok(timeline.insert(left, GraphTiming{}, {}));
        ok(links.insert(left, a, {}, timeline, {"world", 7, 19}));
        require(!links.empty() && ok(timeline.drain()).size() == 1 && timeline.active_leases() >= 1,
            "unpaired lease protects completed rendezvous source");
        const auto b = ok(timeline.insert(right, GraphTiming{}, {}));
        ok(links.insert(right, b, {}, timeline, {"world", 7, 19}));
        require(links.empty() && ok(timeline.drain()).size() == 3 && timeline.done() && timeline.active_leases() == 0,
            "compatible operation closes exactly one exchange");
    }
    const auto left = communication_graph("all_to_all_v", 0, 2, PeerRows{{1, 2}, {1, 3}});
    Timeline timeline(communication_resources);
    CommunicationLinks links;
    const auto a = ok(timeline.insert(left, GraphTiming{}, {}));
    ok(links.insert(left, a, {}, timeline, {"world", 7, 19}));
    const auto wrong_op = communication_graph("all_reduce", 1);
    const auto mismatch = ok(timeline.insert(wrong_op, GraphTiming{}, {}));
    error_is(links.insert(wrong_op, mismatch, {}, timeline, {"world", 7, 19}), ErrorCode::invalid_value);
    ok(links.insert(wrong_op, mismatch, {}, timeline, {"other_world", 7, 19}));
    const auto other_epoch = ok(timeline.insert(wrong_op, GraphTiming{}, {}));
    ok(links.insert(wrong_op, other_epoch, {}, timeline, {"world", 8, 19}));
    const auto other_sequence = ok(timeline.insert(wrong_op, GraphTiming{}, {}));
    ok(links.insert(wrong_op, other_sequence, {}, timeline, {"world", 7, 20}));
    require(!links.empty(), "world, epoch and sequence isolate live exchanges");
    const auto wrong_rows = communication_graph("all_to_all_v", 1, 2, PeerRows{{4, 4}, {2, 4}});
    const auto bad_transpose = ok(timeline.insert(wrong_rows, GraphTiming{}, {}));
    error_is(links.insert(wrong_rows, bad_transpose, {}, timeline, {"world", 7, 19}), ErrorCode::invalid_value);
    const auto wrong_bytes = communication_graph("all_to_all_v", 1, 2, PeerRows{{3, 4}, {2, 4}}, true);
    const auto bad_closure = ok(timeline.insert(wrong_bytes, GraphTiming{}, {}));
    error_is(links.insert(wrong_bytes, bad_closure, {}, timeline, {"world", 7, 19}), ErrorCode::invalid_value);
    timeline.revoke();
    require(timeline.active_leases() == 0 && timeline.live_slots() == 0, "cancel revokes all unmatched exchanges");
}
void cpu_wait_vectors() {
    operation = "cross-context wait, unpaired shutdown and transport lease retirement";
    const auto sender = execution_resources.front();
    auto receiver = sender;
    receiver.identity += "/receiver";
    receiver.rank = 1;
    Trace trace;
    Timeline timeline({sender, receiver}, &trace);
    ServiceTimes times(InputBasis::nominal);
    CpuMessages messages(timeline, times, nullptr, nullptr);
    messages.add_actor("sender", {"instance", sender});
    messages.add_actor("receiver", {"instance", receiver});
    messages.prime();
    const auto key = StructuredValue::array({"channel", 0, 1, 0, 0, StructuredValue::array({0, 1})});
    const auto post = [&](bool receiving) {
        return StructuredValue{{"kind", "transport.post"}, {"key", key}, {"source", "sender"}, {"target", "receiver"},
            {"execution", {{"operation", receiving ? "irecv" : "isend"}, {"in_flow", false}, {"work", StructuredValue::object()}}},
            {"descriptor", {{"group", "channel"}, {"source", 0}, {"target", 1}, {"tag", 0}, {"receiving", receiving},
                {"dtype", "int64"}, {"elements", 1}, {"element_bytes", 8}, {"shape", StructuredValue::array({1})}}}};
    };
    const auto send = post(false);
    const auto receive = post(true);
    using Call = std::pair<std::string_view, const StructuredValue *>;
    ok(messages.preflight(std::array{Call{"sender", &send}, Call{"receiver", &receive}}));
    ok(messages.call(0, "sender", send));
    require(ok(messages.take_replies()).size() == 1 && !messages.shutdown_ready(),
        "an unpaired asynchronous post keeps the transport open after its reply");
    ok(messages.call(1, "receiver", receive));
    require(ok(messages.take_replies()).size() == 1, "second post returns its ticket");
    const auto bare = StructuredValue{{"kind", "transport.wait"}, {"key", key}};
    auto wait = bare;
    wait["execution"] = {{"operation", "irecv_wait"}, {"in_flow", true},
        {"work", {{"context", {{"cpu_transfer", {{"group", "metadata"}}}}}}}};
    error_is(messages.preflight(std::array{Call{"sender", &wait}}), ErrorCode::invalid_value);
    wait["execution"]["operation"] = "isend_wait";
    error_is(messages.preflight(std::array{Call{"sender", &wait}, Call{"sender", &wait}}), ErrorCode::invalid_value);
    ok(messages.preflight(std::array{Call{"sender", &wait}, Call{"receiver", &bare}}));
    ok(messages.call(2, "sender", wait));
    ok(messages.call(3, "receiver", bare));
    require(ok(messages.take_replies()).size() == 1 && timeline.work_count() == 1 && timeline.active_leases() > 0,
        "the actual wait site enters the serving timeline while the bare wait uses its post context");
    require(trace.cpu_key_size == 5, "the measured CPU trace preserves the original route and position format");
    while (!timeline.done()) {
        auto event = ok(timeline.advance());
        require(event.has_value(), "timed wait has a completion");
        ok(messages.notify(event->event));
    }
    require(ok(messages.take_replies()).size() == 1 && messages.shutdown_ready() && timeline.active_leases() == 0,
        "consuming both tickets closes the route and releases every event lease");
}

void poll_vectors() {
    operation = "poll margins miss count, late zero, exact tie, overflow, and terminal snapshot";
    PollMargins margins;
    const std::array<PollCandidate, 3> pending{{{"a", 9, {}}, {"b", 10, {}}, {"c", 11, {}}}};
    require(!ok(margins.poll(PollGate::input, PollMode::any, 1, {8, 0}, pending)), "three candidates pending");
    require(margins.snapshot()[0].terminal_pending_count == 1, "one retained candidate");
    Timeline cancelled({}, nullptr, &margins);
    const auto held = ok(cancelled.defer());
    const auto lease = ok(cancelled.acquire(held, LeaseOwnerKind::observation_producer, 0));
    cancelled.revoke();
    cancelled.revoke();
    require(cancelled.poll_snapshot()->at("by_gate")[0uz].at("terminal_pending_count") == StructuredValue(1) &&
        margins.snapshot()[0].terminal_pending_count == 0, "snapshot precedes readiness cleanup and is stable");
    error_is(cancelled.trace_id(lease), ErrorCode::stale_generation);

    require(!ok(margins.poll(PollGate::input, PollMode::any, 1, {8, 0}, pending)), "three unready candidates");
    ok(margins.commit(PollGate::input, "a", {9, 0}));
    require(margins.snapshot()[0].miss_max_negative == MarginWitness{1, "a", PollGate::input, 8, 9, -1, 3}, "exact miss witness");
    const std::array<PollCandidate, 1> at_nine{{{"a", 9, PollPosition{9, 0}}}};
    require(ok(margins.poll(PollGate::input, PollMode::all, 2, {9, 0}, at_nine)), "current microstep sees committed readiness");
    require(margins.snapshot()[0].ready_min_nonnegative == MarginWitness{2, "a", PollGate::input, 9, 9, 0, 0} &&
        margins.snapshot()[0].exact_ties == 1, "exact visible tie");
    const std::array<PollCandidate, 1> late{{{"late", 9, PollPosition{9, 2}}}};
    require(!ok(margins.poll(PollGate::completed, PollMode::all, 3, {9, 1}, late)), "future microstep is invisible");
    ok(margins.commit(PollGate::completed, "late", {9, 2}));
    const auto ignored = margins.snapshot()[1];
    require(ignored == GateMargins{.poll_count = 1}, "late same-ns commit contributes to no metric except poll count");
    const std::array<PollCandidate, 1> extreme{{{"early", {}, PollPosition{INT64_MIN, 0}}}};
    error_is(margins.poll(PollGate::pd_ready, PollMode::all, 3, {INT64_MAX, 0}, extreme), ErrorCode::integer_overflow);
    const std::array<PollCandidate, 1> remote{{{"remote", INT64_MAX, {}}}};
    require(!ok(margins.poll(PollGate::pd_ready, PollMode::all, 4, {INT64_MIN, 0}, remote)), "extreme retained poll");
    error_is(margins.commit(PollGate::pd_ready, "remote", {INT64_MAX, 0}), ErrorCode::integer_overflow);

    PollMargins watched;
    Timeline timeline({}, nullptr, &watched);
    const auto ready = ok(timeline.defer());
    const auto owner_lease = ok(timeline.acquire(ready, LeaseOwnerKind::observation_producer, 0));
    const auto before = ok(timeline.readiness(ready, PollGate::pd_ready, "callback"));
    const std::array waiting{PollCandidate{"callback", 0, before, true}};
    require(!ok(watched.poll(PollGate::pd_ready, PollMode::all, 1, {0, 0}, waiting)), "timeline exposes pending callback");
    ok(timeline.next_microstep());
    ok(timeline.resolve(ready, {}));
    require(ok(timeline.drain()).size() == 1, "callback commits through timeline");
    require(watched.snapshot()[2] == GateMargins{.poll_count = 1}, "later zero excluded from the terminal snapshot");
    const auto already_committed = ok(timeline.readiness(ready, PollGate::completed, "callback"));
    require(already_committed == PollPosition{0, 1}, "actual committed microstep is visible");
    const std::array late_callback{PollCandidate{"callback", 0, already_committed, true}};
    require(!ok(watched.poll(PollGate::completed, PollMode::all, 1, {0, 0}, late_callback)), "earlier sample misses the committed callback");
    require(watched.snapshot()[1] == GateMargins{.poll_count = 1}, "already committed same-ns callback is never retained");
    const std::array future_commit{PollCandidate{"future", 12, PollPosition{12, 0}, true}};
    require(!ok(watched.poll(PollGate::completed, PollMode::all, 2, {7, 0}, future_commit)), "earlier ns misses the committed callback");
    require(watched.snapshot()[1].miss_max_negative == MarginWitness{2, "future", PollGate::completed, 7, 12, -5, 1} &&
        watched.snapshot()[1].terminal_pending_count == 0, "retrospective miss records its negative margin without pending state");
    ok(timeline.release(owner_lease));
}

void evidence_and_input_vectors(const std::filesystem::path & directory) {
    operation = "nested gap geometry, frontier qualification and measured JSONL";
    const StructuredValue domain{{"abi_id", "fixture"}, {"parallel", {{"tp", 2}}}};
    const auto condition = StructuredValue::object();
    const auto make_work = [](std::int64_t first, std::int64_t second, std::int64_t fragment) {
        return StructuredValue{{"members", StructuredValue::array({
            {{"id", "a"}, {"context_tokens", first}, {"new_tokens", 1}},
            {{"id", "b"}, {"context_tokens", second}, {"new_tokens", 1}}})},
            {"page_table_geometry", StructuredValue::array({{{"page", 3}, {"fragment", fragment}, {"length", 4}}})}};
    };
    TemplateLibrary library;
    library.domain = domain;
    const auto selection = ok(TemplateSelection::build(library));
    const Parameters parameters;
    const auto call = [&](StructuredValue work) {
        return GraphInvocation{parameters, {}, std::make_shared<const StructuredValue>(std::move(work)), "fixture", {}, domain, {}};
    };
    const auto equal = call(make_work(4, 4, 0));
    const auto unequal = call(make_work(1, 7, 0));
    const auto fragmented = call(make_work(4, 4, 1));
    const std::array<std::int64_t, 1> after{1};
    const std::array<GapProbe, 5> frontier{{
        {1, "unknown", &condition, &equal}, {2, "unknown", &condition, &equal},
        {3, "unknown", &condition, &unequal}, {4, "unknown", &condition, &fragmented},
        {5, "dependent", &condition, &equal, after}}};
    const auto scanned = ok(scan_gaps(selection, frontier, {}, 3));
    require(scanned.visits == 3 && !scanned.truncated && scanned.gaps.size() == 3 &&
        scanned.frontier == std::vector<std::int64_t>({1, 2, 3, 4}) && scanned.gaps[0].action_id == 1,
        "deduplicate frontier and preserve dependent work");
    require(ok(scan_gaps(selection, frontier, {}, 1)).truncated, "bounded scan reports truncation");
    require(scanned.gaps[0].member_lengths_vector != scanned.gaps[1].member_lengths_vector &&
        scanned.gaps[0].page_table_geometry != scanned.gaps[2].page_table_geometry, "independent geometry coordinates");
    const auto row = scanned.gaps[0].document();
    require(row.at("body").size() == 9 && !row.at("body").contains("work_key") && !row.at("body").contains("primitive_signature"),
        "closed structural body");
    require(ok(read_evidence_gap(row)) == EvidenceGap(scanned.gaps[0]), "structural codec round trip");
    const evidence::CostGap cost{7, CostGapReason::unmodeled, "work", {{"operation", "copy"}}, {{"bytes", 64}}, {}};
    require(ok(read_evidence_gap(cost.document())) == EvidenceGap(cost), "cost codec round trip");
    const auto expanded = ok(expand_action(selection, 9, "unknown", condition, equal));
    require(std::get<SelectionGap>(expanded).structural->action_id == 9, "shared expansion names failing action");

    ServiceTimes nominal(InputBasis::nominal);
    const ServingAction action{{"actor", 1}, "work", condition, {}, {}, {}};
    const auto nominal_graph = stream_graph(false, 7);
    const auto nominal_timing = ok(nominal.action(action, nominal_graph, {}, {}));
    require(nominal_timing.work_ns == std::vector<ServiceDuration>{7}, "nominal charges one nanosecond per work occurrence");
    Timeline nominal_timeline(execution_resources);
    const auto nominal_ids = ok(nominal_timeline.insert(nominal_graph, nominal_timing, {}));
    require(ok(nominal_timeline.drain()).size() == 3 && ok(nominal_timeline.drain()).front().event == nominal_ids.back() &&
        nominal_timeline.now_ns() == 7, "Order edges carry zero nominal charge");

    StorageBudget budget(100'000);
    const std::array<std::string, 1> actors{"actor"};
    const StructuredValue input{{"operation", "input"}, {"identity", {{"arrivals", 0}}}, {"source", {{"trace", "fixture"}}},
        {"window", {{"begin_ns", 9}, {"end_ns", 9}}}};
    const StructuredValue cpu{{"operation", "cpu"}, {"identity", {{"operation", "send"}}},
        {"source", {{"trace", "fixture"}}}, {"service_ns", 0}, {"boundaries", StructuredValue::array()}};
    const StructuredValue notice{{"group", "actor"}, {"name", "done"}, {"work", {{"request", "request"}}}};
    const auto window = StructuredValue{{"begin_ns", 10}, {"end_ns", 10}};
    const auto write = [&](std::string_view filename, InputBasis basis, bool complete) {
        const auto path = directory / filename;
        auto writer = ok(ExecutionInputsWriter::open(path, budget, basis, actors));
        ok(writer.ingress("instance", {{"time_ns", 9}, {"requests", StructuredValue::array({"request"})}}));
        ok(writer.step("actor", input));
        ok(writer.step("actor", cpu));
        ok(writer.notification({{"identity", notice}, {"window", window}}));
        ok(writer.transfer({{"posts", StructuredValue::array({{{"group", "actor"}, {"step", 1}}})},
            {"ready", {{"send", window}, {"receive", window}}}}));
        ok(writer.prepare(complete));
        const auto receipt = ok(writer.finish());
        require(receipt.complete == complete && receipt.bytes > 0 && receipt.sha256.size() == 64, "stream publication receipt");
        return path;
    };
    auto measured = ok(ExecutionInputs::read(write("measured.jsonl", InputBasis::measured, true)));
    ok(measured.bind(actors));
    require(measured.ingress().contains("instance"), "streamed ingress");
    const auto time = ok(measured.input("actor", input.at("identity"), true));
    require(time && time->begin_ns == 9 && time->end_ns == 9, "streamed step");
    const auto cpu_input = ok(measured.invocation("actor", "cpu", cpu.at("identity")));
    require(ok(measured.notification(notice)).begin_ns == 10 &&
        ok(measured.transfer(std::array{cpu_input.position}))[1].end_ns == 10, "notification and transfer round trips");
    require(ok(measured.finish()).at("timed_input_reads") == StructuredValue(1), "measured steps exhausted");
    error_is(ExecutionInputs::read(write("modeled.jsonl", InputBasis::modeled, true)), ErrorCode::invalid_value);
    error_is(ExecutionInputs::read(write("nominal.jsonl", InputBasis::nominal, true)), ErrorCode::invalid_value);
    error_is(ExecutionInputs::read(write("partial.jsonl", InputBasis::measured, false)), ErrorCode::invalid_value);
    const auto truncated = directory / "truncated.jsonl";
    {
        std::ofstream out(truncated);
        out << "{\"kind\":\"header\",\"schema_version\":\"prologue.execution_inputs.v2\",\"basis\":\"measured\",\"actors\":[\"actor\"]}\n";
    }
    error_is(ExecutionInputs::read(truncated), ErrorCode::invalid_value);
    const auto overlong = directory / "overlong.jsonl";
    {
        std::ofstream out(overlong);
        out << "{\"kind\":\"header\",\"schema_version\":\"prologue.execution_inputs.v2\",\"basis\":\"measured\"}\n";
        out.seekp(static_cast<std::streamoff>(max_json_bytes), std::ios::cur);
        out << ' ';
    }
    error_is(ExecutionInputs::read(overlong), ErrorCode::limit);

    const auto monolithic = directory / "large-source.json";
    auto large_cpu = cpu;
    large_cpu["source"] = {{"trace", std::string(9 * 1024 * 1024, 'x')}};
    {
        std::ofstream out(monolithic);
        out << ok(wire_json({{"actors", {{"actor", {{"steps", StructuredValue::array({large_cpu})}}}}},
            {"context_values", StructuredValue::array()}, {"notifications", StructuredValue::array()},
            {"transfers", StructuredValue::array()}, {"ingress", {{"empty", StructuredValue::array()}}}}));
    }
    auto large_input = ok(ExecutionInputs::read(monolithic));
    StorageBudget large_budget(16 * 1024 * 1024);
    const auto exported = directory / "large-source.jsonl";
    auto large_writer = ok(large_input.stream(exported, large_budget, {}));
    ok(large_writer.prepare());
    ok(large_writer.finish());
    auto replayed = ok(ExecutionInputs::read(exported));
    require(replayed.ingress() == large_input.ingress(), "empty ingress rounds survive measured export");
    require(ok(replayed.invocation("actor", "cpu", large_cpu.at("identity"))).record == large_cpu,
        "a 9 MiB monolithic source round-trips losslessly through the measured v2 stream");

    error_is(ServingSettings::make(max_dense_pool_units + 1, 4, 2, 1), ErrorCode::limit);
    error_is(ServingSettings::make(1, max_dense_pool_units + 1, 1, 1), ErrorCode::limit);
    error_is(SlotPool::declare(static_cast<std::size_t>(max_dense_pool_units) + 1), ErrorCode::limit);
    const auto quota_path = directory / "over-budget.jsonl";
    {
        StorageBudget limited(256);
        auto writer = ok(ExecutionInputsWriter::open(quota_path, limited, InputBasis::measured, actors));
        error_is(writer.step("actor", {{"padding", std::string(512, 'x')}}), ErrorCode::allowance_exhausted);
        error_is(writer.prepare(), ErrorCode::allowance_exhausted);
        error_is(writer.finish(), ErrorCode::allowance_exhausted);
    }
    require(!std::filesystem::exists(quota_path), "failed record cannot publish a complete stream");
}

struct ScheduledNode {
    EventOrder order;
    std::vector<std::size_t> parents;
    std::int64_t release;
    std::int64_t delay;
};

using CompletionTrace = std::vector<std::pair<std::size_t, std::int64_t>>;

CompletionTrace reference_schedule(std::span<const ScheduledNode> nodes) {
    std::vector<std::optional<std::int64_t>> finished(nodes.size());
    CompletionTrace trace;
    while (trace.size() < nodes.size()) {
        std::optional<std::tuple<std::int64_t, EventOrder, std::size_t>> next;
        for (std::size_t id = 0; id < nodes.size(); ++id) {
            const auto & node = nodes[id];
            if (finished[id] || !std::ranges::all_of(node.parents, [&](auto parent) { return finished[parent].has_value(); })) continue;
            auto ready = node.release;
            for (const auto parent : node.parents) ready = std::max(ready, *finished[parent] + node.delay);
            const auto entry = std::tuple{ready, node.order, id};
            if (!next || entry < *next) next = entry;
        }
        require(next.has_value(), "constructed DAG has runnable frontier");
        const auto [at, order, id] = *next;
        finished[id] = at;
        trace.emplace_back(id, at);
    }
    return trace;
}

CompletionTrace execute_schedule(std::span<const ScheduledNode> nodes, std::span<const std::size_t> permutation) {
    Timeline timeline({});
    std::vector<std::size_t> ids(nodes.size()), logical(nodes.size());
    for (const auto id : permutation) {
        ids[id] = ok(timeline.defer(nodes[id].order));
        logical[ids[id]] = id;
    }
    for (const auto id : permutation) {
        const auto & node = nodes[id];
        std::vector<std::size_t> sources;
        for (const auto parent : node.parents) sources.push_back(ids[parent]);
        ok(timeline.resolve(ids[id], sources, Relation::Control, TimeWindow{node.release, 10'000},
            node.parents.empty() ? 0 : node.delay));
    }
    CompletionTrace trace;
    while (!timeline.done()) {
        const auto microstep = ok(timeline.drain());
        require(!microstep.empty(), "fixed point progresses");
        for (const auto & completed : microstep) {
            require(completed.time_ns == microstep.front().time_ns, "drain exhausts a single virtual time");
            trace.emplace_back(logical[completed.event], completed.time_ns);
        }
        if (!timeline.done()) require(microstep.back().time_ns == timeline.now_ns(), "reply cannot advance virtual time");
    }
    return trace;
}

void fixed_point_oracle() {
    operation = "fixed-point permutation, list-scan and shared budget";
    constexpr std::size_t traces = 240;
    std::mt19937_64 random(seed ^ 0x1324'DAB1'7C92ULL);
    for (case_index = 0; case_index < traces; ++case_index) {
        step_index = 0;
        const auto count = 5 + random() % 24;
        std::vector<ScheduledNode> nodes;
        std::vector<std::size_t> permutation(count);
        std::iota(permutation.begin(), permutation.end(), 0uz);
        for (std::size_t id = 0; id < count; ++id) {
            ScheduledNode node{{
                static_cast<std::int64_t>(random() % 3), static_cast<std::int64_t>(random() % 3),
                static_cast<std::int64_t>(random() % 2), static_cast<std::int64_t>(random() % 4),
                wire_ordinal(id), static_cast<std::int64_t>(random() % 3)},
                {}, static_cast<std::int64_t>(random() % 7), static_cast<std::int64_t>(random() % 4)};
            for (std::size_t parent = 0; parent < id; ++parent)
                if (random() % 6 == 0) node.parents.push_back(parent);
            nodes.push_back(std::move(node));
        }
        const auto expected = reference_schedule(nodes);
        require(execute_schedule(nodes, permutation) == expected, "real trace equals independent list scan");
        std::ranges::shuffle(permutation, random);
        require(execute_schedule(nodes, permutation) == expected, "permuted insertions have identical logical trace");

        const auto limit = 2 + static_cast<std::int64_t>(random() % 38);
        Timeline ring({}, nullptr, nullptr, limit);
        std::int64_t units = 0;
        for (;;) {
            const auto posted = ring.defer(EventOrder{.actor = units % 3, .action_id = units});
            if (units++ == limit) {
                error_is(posted, ErrorCode::timeline_stalled);
                require(ring.stall_outcome()->frontier.empty(), "failed registration never enters the frontier");
                break;
            }
            const auto id = ok(posted);
            ok(ring.resolve(id, {}));
            auto drained = ring.drain();
            if (units++ == limit) {
                error_is(drained, ErrorCode::timeline_stalled);
                require(ring.stall_outcome()->frontier == std::vector<std::size_t>{id}, "failed completion leaves one frontier entry");
                break;
            }
            require(ok(std::move(drained)).size() == 1, "one external reply per ring microstep");
            auto advanced = ring.next_microstep();
            if (units++ == limit) {
                error_is(advanced, ErrorCode::timeline_stalled);
                require(ring.stall_outcome()->frontier.empty(), "failed microstep does not register a fresh event");
                break;
            }
            ok(std::move(advanced));
        }
        require(ring.stall_outcome()->t == 0 && ring.stall_outcome()->consumed_budget == limit &&
            ring.stall_outcome()->reason == "budget_exceeded", "fresh IDs cannot reset the shared budget");
        require(ring.done() && ring.live_slots() == 0, "stall cleans up generations");
    }
    Timeline loop({});
    const auto first = ok(loop.defer());
    const auto second = ok(loop.defer());
    ok(loop.resolve(first, std::array{second}));
    ok(loop.resolve(second, std::array{first}));
    error_is(loop.drain(), ErrorCode::timeline_stalled);
    require(loop.stall_outcome()->frontier == std::vector{first, second} &&
        loop.stall_outcome()->consumed_budget == 2, "blocked cycle yields deterministic sorted frontier");
    Timeline reset({}, nullptr, nullptr, 2);
    for (std::int64_t expected = 1; expected < 5; ++expected) {
        const auto id = ok(reset.defer());
        ok(reset.resolve(id, {}, Relation::Control, {}, 1));
        require(ok(reset.drain()).front().time_ns == expected, "counter resets on strict time advance");
    }
    error_is(same_ns_event_limit(0), ErrorCode::invalid_value);
    std::cout << "stage3_timeline fixed-point/budget oracle PASS seed=" << seed << " traces=" << traces << '\n';
}

void lease_oracle() {
    operation = "live owner map and generations";
    constexpr std::size_t traces = 224;
    constexpr std::size_t steps = 140;
    constexpr std::size_t sequential = 3'000;
    std::mt19937_64 random(seed ^ 0x91B2'1378'1652ULL);
    std::array<std::size_t, 7> coverage{};
    for (case_index = 0; case_index < traces; ++case_index) {
        struct ReferenceSlot {
            bool completed = false;
            std::map<std::pair<LeaseOwnerKind, std::uint64_t>, LeaseId> owners;
        };
        Timeline timeline({});
        std::map<std::size_t, ReferenceSlot> active;
        std::map<std::uint32_t, std::pair<std::size_t, std::uint32_t>> history;
        std::vector<LeaseId> revoked;
        auto next_id = 0uz;
        auto owner_key = 0uz;
        std::size_t peak = 0;
        for (step_index = 0; step_index < steps; ++step_index) {
            const auto choice = active.empty() ? 0 : random() % 10;
            if (choice < 3 && active.size() < 18) {
                const auto id = ok(timeline.defer());
                require(id == next_id++, "trace identities never recycle");
                active.emplace(id, ReferenceSlot{});
                peak = std::max(peak, active.size());
            } else if (choice == 9) {
                timeline.revoke();
                for (const auto & [id, slot] : active)
                    for (const auto & [owner_id, lease] : slot.owners) {
                        static_cast<void>(id);
                        static_cast<void>(owner_id);
                        revoked.push_back(lease);
                    }
                active.clear();
                require(timeline.done(), "no active readiness after revocation");
            } else if (!active.empty()) {
                auto item = active.begin();
                std::advance(item, static_cast<std::ptrdiff_t>(random() % active.size()));
                auto & slot = item->second;
                if (choice < 6) {
                    const auto type = random() % coverage.size();
                    const auto kind = static_cast<LeaseOwnerKind>(type);
                    ++coverage[type];
                    const auto key = owner_key++;
                    const auto lease = ok(timeline.acquire(item->first, kind, key));
                    const auto old = history.find(lease.event_index);
                    if (old != history.end()) {
                        const auto [identity, generation] = old->second;
                        require(identity == item->first ? lease.generation == generation
                                                       : !active.contains(identity) && lease.generation > generation,
                            "slot generation rejects alias to another live reference");
                    }
                    history.insert_or_assign(lease.event_index, std::pair{item->first, lease.generation});
                    slot.owners.emplace(std::pair{kind, key}, lease);
                    require(ok(timeline.trace_id(lease)) == item->first, "matching lease resolves owner trace ID");
                } else if (choice == 6 && !slot.completed) {
                    const auto id = item->first;
                    ok(timeline.resolve(id, {}));
                    const auto done = ok(timeline.drain());
                    require(done.size() == 1 && done.front().event == id, "queued completion targets the live generation");
                    slot.completed = true;
                    if (slot.owners.empty()) active.erase(item);
                } else if (!slot.owners.empty()) {
                    auto lease = slot.owners.begin();
                    std::advance(lease, static_cast<std::ptrdiff_t>(random() % slot.owners.size()));
                    if (slot.completed) require(ok(timeline.frontier(lease->second)).trace_event_id == item->first, "completed lease frontier");
                    revoked.push_back(lease->second);
                    ok(timeline.release(lease->second));
                    slot.owners.erase(lease);
                    if (slot.completed && slot.owners.empty()) active.erase(item);
                }
            }
            std::size_t owners = 0;
            for (const auto & [id, slot] : active) {
                owners += slot.owners.size();
                require(timeline.in_flight(id) != slot.completed, "in-flight state follows oracle");
            }
            require(timeline.active_leases() == owners && timeline.live_slots() == active.size() && timeline.slot_count() == peak, "complete ownership and peak slot partition");
            if (!revoked.empty()) error_is(timeline.trace_id(revoked[random() % revoked.size()]), ErrorCode::stale_generation);
        }
        timeline.revoke();
        require(timeline.active_leases() == 0 && timeline.live_slots() == 0, "job cancellation clears every owner class");
    }
    require(std::ranges::all_of(coverage, [](auto count) { return count >= traces; }), "all seven lease owners exercised");
    const auto command = stream_graph(false);
    const auto wait = stream_graph(true);
    Timeline serial(execution_resources);
    for (step_index = 0; step_index < sequential; ++step_index) {
        const auto ids = ok(serial.insert(command, GraphTiming{{1}, {}}, {}));
        require(ok(serial.drain()).size() == 3 && ok(serial.drain()).front().event == ids.back(), "stream command drains");
        if (random() % 5 == 0) {
            const auto wait_ids = ok(serial.insert(wait, GraphTiming{{}, {}}, {}));
            require(ok(serial.drain()).back().event == wait_ids.back(), "subsequent wait completes");
        }
        require(serial.slot_count() == 4 && serial.live_slots() == 0 && serial.active_leases() == 0, "sequential command memory is bounded by in-flight slots");
    }
    std::cout << "stage3_timeline lease/recycling oracle PASS seed=" << seed << " traces=" << traces
        << " steps_per_trace=" << steps << " sequential_stream_commands=" << sequential << '\n';
}

// Decimal magnitude arithmetic is unbounded by the machine integer type.
std::optional<std::int64_t> exact_difference(std::int64_t left, std::int64_t right) {
    if ((left < 0) == (right < 0)) return left - right;
    auto a = std::to_string(left), b = std::to_string(right);
    if (a.front() == '-') a.erase(a.begin());
    if (b.front() == '-') b.erase(b.begin());
    std::string digits;
    int carry = 0;
    while (!a.empty() || !b.empty() || carry) {
        if (!a.empty()) { carry += a.back() - '0'; a.pop_back(); }
        if (!b.empty()) { carry += b.back() - '0'; b.pop_back(); }
        digits.push_back(static_cast<char>('0' + carry % 10));
        carry /= 10;
    }
    if (left < 0) digits.push_back('-');
    std::ranges::reverse(digits);
    std::int64_t result = 0;
    const auto decoded = std::from_chars(digits.data(), digits.data() + digits.size(), result);
    if (decoded.ec != std::errc{}) return std::nullopt;
    return result;
}

struct HistoryPoll {
    PollPosition at;
    std::int64_t action;
    std::string_view target;
    std::int64_t pending;
};

void prefer_reference(std::optional<MarginWitness> & current, MarginWitness candidate, bool ready) {
    if (!current || (ready ? candidate.margin_ns < current->margin_ns : candidate.margin_ns > current->margin_ns)
        || (candidate.margin_ns == current->margin_ns &&
            std::pair{candidate.poll_action_id, candidate.readiness_id} < std::pair{current->poll_action_id, current->readiness_id}))
        current = std::move(candidate);
}

void poll_oracle() {
    operation = "poll witness truth table and exact integer history";
    constexpr std::size_t traces = 280;
    constexpr std::size_t steps = 48;
    constexpr std::size_t candidates = 7;
    std::mt19937_64 random(seed ^ 0xAEE2'12E3'9166ULL);
    const std::array<std::string_view, candidates> ids{"a", "b", "c", "d", "e", "f", "g"};
    for (case_index = 0; case_index < traces; ++case_index) {
        PollMargins tracker;
        std::array<GateMargins, 3> oracle{};
        std::array<std::vector<HistoryPoll>, 3> history;
        std::array<std::array<std::optional<PollPosition>, candidates>, 3> commit_times;
        std::array<std::array<std::size_t, candidates>, 3> registered_at{};
        std::array<std::array<std::size_t, candidates>, 3> committed_at{};
        std::array<std::array<std::optional<std::int64_t>, candidates>, 3> bounds;
        for (std::size_t gate = 0; gate < oracle.size(); ++gate) {
            for (std::size_t id = 0; id < candidates; ++id) {
                registered_at[gate][id] = random() % 20;
                committed_at[gate][id] = registered_at[gate][id] + 1 + random() % 39;
                if (random() % 3 != 0) bounds[gate][id] = static_cast<std::int64_t>(committed_at[gate][id] / 3);
            }
        }
        const auto terminal = 20 + random() % (steps - 19);
        for (step_index = 0; step_index < terminal; ++step_index) {
            for (std::size_t gate = 0; gate < oracle.size(); ++gate) {
                const auto kind = static_cast<PollGate>(gate);
                auto & expected = oracle[gate];
                const PollPosition at{static_cast<std::int64_t>(step_index / 3), step_index % 3};
                for (std::size_t id = 0; id < candidates; ++id) {
                    if (step_index != committed_at[gate][id]) continue;
                    commit_times[gate][id] = at;
                    ok(tracker.commit(kind, ids[id], at));
                    const HistoryPoll * retained = nullptr;
                    for (const auto & prior : history[gate]) {
                        if (prior.target == ids[id] && (!retained || prior.at.ns > retained->at.ns ||
                            (prior.at.ns == retained->at.ns && prior.action < retained->action))) retained = &prior;
                    }
                    if (retained) {
                        const auto value = exact_difference(retained->at.ns, at.ns);
                        require(value.has_value(), "ordinary margin is representable");
                        if (*value < 0) prefer_reference(expected.miss_max_negative,
                            {retained->action, std::string(ids[id]), kind, retained->at.ns, at.ns, *value, retained->pending}, false);
                    }
                }
                if (random() % 3 == 0) continue;
                const auto mode = random() % 2 == 0 ? PollMode::all : PollMode::any;
                const auto action = static_cast<std::int64_t>(steps - step_index);
                std::vector<PollCandidate> members;
                std::vector<std::pair<std::int64_t, std::string_view>> visible;
                std::vector<std::tuple<bool, std::int64_t, std::string_view>> waiting;
                std::int64_t unready = 0;
                for (std::size_t id = 0; id < candidates; ++id) {
                    if (registered_at[gate][id] > step_index || random() % 4 == 0) continue;
                    const auto next = id == 0 || id == 2;
                    members.push_back({ids[id], bounds[gate][id], commit_times[gate][id], next});
                    const bool can_see = commit_times[gate][id].has_value();
                    if (can_see) {
                        const auto ready_ns = commit_times[gate][id]->ns;
                        visible.emplace_back(mode == PollMode::all ? -ready_ns : ready_ns, ids[id]);
                    } else {
                        ++unready;
                        if (next || bounds[gate][id]) waiting.emplace_back(!bounds[gate][id], bounds[gate][id].value_or(0), ids[id]);
                    }
                }
                std::ranges::shuffle(members, random);
                const bool ready = mode == PollMode::all ? unready == 0 : !visible.empty();
                require(ok(tracker.poll(kind, mode, action, at, members)) == ready, "all/any visibility agrees with history");
                ++expected.poll_count;
                if (ready && !visible.empty()) {
                    const auto [ordered_time, id] = *std::ranges::min_element(visible);
                    const auto ready_ns = mode == PollMode::all ? -ordered_time : ordered_time;
                    const auto value = exact_difference(at.ns, ready_ns);
                    require(value.has_value(), "ready witness representable");
                    if (*value == 0) ++expected.exact_ties;
                    prefer_reference(expected.ready_min_nonnegative, {action, std::string(id), kind, at.ns, ready_ns, *value, unready}, true);
                } else if (!ready && !waiting.empty()) {
                    history[gate].push_back({at, action, std::get<2>(*std::ranges::min_element(waiting)), unready});
                }
            }
            for (std::size_t gate = 0; gate < oracle.size(); ++gate) {
                std::set<std::string_view> unresolved;
                for (const auto & poll : history[gate]) {
                    const auto id = static_cast<std::size_t>(std::ranges::find(ids, poll.target) - ids.begin());
                    if (!commit_times[gate][id]) unresolved.insert(poll.target);
                }
                oracle[gate].terminal_pending_count = unresolved.size();
            }
            require(tracker.snapshot() == oracle, "complete extrema, ties, counts and terminal candidates match full history");
        }
        const auto before = tracker.document();
        Timeline job({}, nullptr, &tracker);
        job.revoke();
        require(job.poll_snapshot() == before && tracker.snapshot() == std::array<GateMargins, 3>{}, "cancellation preserves full witness snapshot");
        const auto early = std::bit_cast<std::int64_t>(random());
        const auto late = std::bit_cast<std::int64_t>(random());
        const auto low = std::min(early, late), high = std::max(early, late);
        const std::array<PollCandidate, 1> candidate{{{"wide", {}, PollPosition{low, 0}}}};
        const auto expected = exact_difference(high, low);
        auto result = tracker.poll(PollGate::input, PollMode::any, 1, {high, 0}, candidate);
        if (!expected) error_is(result, ErrorCode::integer_overflow);
        else require(ok(std::move(result)) && tracker.snapshot()[0].ready_min_nonnegative->margin_ns == *expected, "wide decimal oracle equals checked difference");
    }
    std::cout << "stage3_timeline poll-margins/history oracle PASS seed=" << seed << " traces=" << traces << '\n';
}

} // namespace

int main() {
    seed = prologue::test::pbt_seed(seed);
    ordered_vectors();
    overflow_vectors();
    prefix_and_batch_vectors();
    graph_vectors();
    const auto directory = test_directory();
    publication_vectors(directory);
    native_admission_vectors(directory);
    lease_and_stream_vectors(directory);
    communication_vectors();
    cpu_wait_vectors();
    poll_vectors();
    evidence_and_input_vectors(directory);
    std::filesystem::remove_all(directory);
    std::cout << "stage3_timeline deterministic vectors PASS\n";
    randomized_traces();
    fixed_point_oracle();
    lease_oracle();
    poll_oracle();
}
