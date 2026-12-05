#include <deque>
#include <stdexcept>

#include "adapters/sglang/templates_io.hpp"
#include "adapters/sglang/workers.hpp"
#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"
#include "core/performance/performance_io.hpp"
#include "core/serving/controller/native.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/serving_io.hpp"
#include "core/serving/session.hpp"
#include "test_support.hpp"

namespace {

using namespace prologue;
using test::expect_throw;
using test::require;

void logical_boundary_keeps_its_witness() {
    CoarseGraph graph;
    graph.resources.push_back({
        { ResourceKind::Thread, "host", true },
        0,
        "host"
    });
    graph.scopes.emplace_back();
    graph.events = {
        { 0, 0 },
        { 0, 0 },
        { 0, 0 }
    };
    graph.work = {
        { 0, 0, WorkKind::Host, 0, 1 }
    };
    graph.edges = {
        { 1, 2, Relation::Order }
    };

    auto timing = GraphTiming::conditioned(graph,
                                           {
                                               std::nullopt
    },
                                           { { 1, {}, 42 }, { 2, TimeWindow{ 80, 80 }, 43 } });
    require(timing.boundaries.size() == 2, "a boundary has one condition");
    const auto & logical = timing.boundaries.front();
    require(logical.source_event == 42 && !logical.measured_window && logical.derived_window->end_ns == 80,
            "logical witness and causal upper limit are independent");

    Timeline timeline(graph.resources);
    require(timeline.insert(graph, timing, {}).size() == 3, "conditioned work can be inserted");
    while (!timeline.done()) { require(timeline.advance(std::nullopt).has_value(), "conditioned work can complete"); }
    require(timeline.now_ns() == 80, "schedule respects its measured successor");
}

void resource_slots() {
    KvPool pool(1, ServingSettings(1, 16, 4, 16));
    ResourceService service(pool);
    service.apply(DeclareResources{ { "request" }, 1, PageReuse::Prepend });
    service.apply(DeclareSlots{ "state", 2 });
    const auto slot = std::get<std::size_t>(service.apply(ReserveSlot{ "state" }));
    service.apply(BindSlot{ "state", 0, slot });
    require(service.slot("state", 0) == slot, "native resource reply identifies the allocated slot");
    service.apply(ReleaseSlot{ "state", slot });
    require(service.take_changes().capacity_increased, "slot release publishes its capacity change");
}

const Resource host{
    { ResourceKind::Thread, "control", true },
    0, "control"
};

CoarseGraph invocation_graph() {
    CoarseGraph graph;
    graph.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    graph.resources = { host };
    graph.events = {
        { 0, 0 },
        { 0, 0 }
    };
    graph.work = {
        { 0, 0, WorkKind::Host, 0, 1 }
    };
    auto & scope = graph.scopes.emplace_back();
    scope.info.role = "test";
    scope.info.site = "control";
    scope.info.implementation = "test";
    scope.info.work = std::make_shared<const ScopeWork>();
    scope.info.bindings = std::make_shared<const ScopeBindings>();
    scope.ports = {
        {  "call.enter",  Direction::Input, PortUse::Control, Relation::Control, 0, {} },
        { "call.return", Direction::Output, PortUse::Control, Relation::Control, 1, {} }
    };
    return graph;
}

void measured_timing_and_transport() {
    using Json = nlohmann::json;
    const auto graph = invocation_graph();
    const auto layout = measured_graph_layout(graph);
    auto step = Json::parse(R"({
        "operation":"action","source":{"scope":0},"identity":{"action":"step","parameters":{},"work":{}},
        "layout":0,"endpoints":[[800,0],[801,40]],"services":[[0,1]]
    })");
    Json source{
        { "context_values",                                           Json::array() },
        {        "layouts",        Json::array({ parse_json(layout.identity.raw) }) },
        {         "actors", { { "actor", { { "steps", Json::array({ step }) } } } } },
        {  "notifications",                                           Json::array() },
        {      "transfers",                                           Json::array() }
    };
    const ActionInputKey key{ "step", {}, { "{}" } };
    ExecutionInputs exact(read_execution_inputs(source), nullptr);
    const auto invocation = exact.invocation("actor", key);
    require(invocation.timing(graph).work_ns[0] == 40, "measured layout binds service to matching endpoints");
    source["layouts"][0] = Json::object();
    ExecutionInputs different(read_execution_inputs(source), nullptr);
    expect_throw([&] { return different.invocation("actor", key).timing(graph); }, "first measured action layout divergence");
    source["actors"]["actor"]["steps"][0]["layout"] = 1U;
    expect_throw([&] { return read_execution_inputs(source); }, "valid layout index");

    TemplateLibrary library;
    TemplateDefinition body;
    body.role = "transport";
    library.definitions.push_back(TemplateDefinition::freeze(std::move(body)));
    sglang::WorkerBindings worker(library, { 0, {}, {}, {}, {} });
    ActionRuntimeInputs work;
    work.pools.emplace("peer", "decode");
    const auto absent = read_invocation_bindings(Json::object());
    const auto empty = read_invocation_bindings(Json{
        { "transport_order", Json::array() }
    });
    require(worker.state_inputs(absent, work).empty(), "missing transport order needs no relocation");
    expect_throw([&] { return worker.state_inputs(empty, work); }, "does not cover each destination");
    require(invocation_bindings_document(empty) == Json{{"transport_order", Json::array()}}, "full trace preserves empty transport order");
    auto diagnostic = *read_scope_work(Json::object());
    diagnostic.trace_bindings = empty;
    require(graph_json(diagnostic)["bindings"] == invocation_bindings_document(empty), "full graph writes resolved bindings");

    TemplateFrame transport;
    transport.communication = CommunicationGroup{
        "observed", "transfer", { 0, 1 },
          { 0, 1 },
          0, 0
    };
    work.transfer = TransferRoute{
        "live",
        { 1, 2 }
    };
    expect_throw([&] { return worker.bind(transport, "worker", work); }, "communication");

    sglang::WorkerPlacement ep_placement{ 0, {}, {}, {}, { { "tp", sglang::WorkerPlacement::Group{ "collective/tp", "tp", { 0, 1 } } } } };
    sglang::WorkerBindings ep_worker(library, ep_placement);
    ActionRuntimeInputs ep_work;
    ep_work.expert_traffic.emplace("ep_rows",
                                   PeerRows{
                                       { 16,  4 },
                                       { 16, 12 }
    });

    TemplateFrame child_a2a;
    child_a2a.bindings = read_scope_bindings(Json{
        {     "collective_group",                          "tp" },
        { "local_implementation", { { "backend", "hccl_a2a" } } }
    });
    child_a2a.communication = CommunicationGroup{
        "collective/tp", "all_to_all_single", { 0, 1 },
          { 0, 1 },
          0, 0
    };

    TemplateFrame dispatch_frame;
    dispatch_frame.bindings = read_scope_bindings(Json{
        {     "collective_group",                        "tp" },
        { "local_implementation", { { "backend", "deepep" } } },
        {       "required_peers",                   "ep_rows" }
    });
    dispatch_frame.communication = CommunicationGroup{
        "collective/tp", "dispatch", { 0, 1 },
          { 0, 1 },
          0, 0
    };
    dispatch_frame.children.push_back(child_a2a);

    ep_worker.bind(dispatch_frame, "serving", ep_work);
    const auto & dispatch_child_comm = *dispatch_frame.children.front().communication;
    require(dispatch_child_comm.peer_rows.has_value(), "dispatch propagates peer_rows to hccl_a2a child");
    require(dispatch_child_comm.peer_rows->send == std::vector<std::int64_t>{ 16, 12 }
                && dispatch_child_comm.peer_rows->receive == std::vector<std::int64_t>{ 16, 4 },
            "dispatch child inherits swapped send/receive orientation");
    require(dispatch_child_comm.required == std::vector<std::int64_t>{ 0, 1 }, "hccl_a2a keeps full group members in required");

    TemplateFrame combine_frame;
    combine_frame.bindings = dispatch_frame.bindings;
    combine_frame.communication = CommunicationGroup{
        "collective/tp", "combine", { 0, 1 },
          { 0, 1 },
          0, 0
    };
    combine_frame.children.push_back(child_a2a);

    ep_worker.bind(combine_frame, "serving", ep_work);
    const auto & combine_child_comm = *combine_frame.children.front().communication;
    require(combine_child_comm.peer_rows.has_value() && combine_child_comm.peer_rows->send == std::vector<std::int64_t>{ 16, 4 }
                && combine_child_comm.peer_rows->receive == std::vector<std::int64_t>{ 16, 12 },
            "combine child inherits unswapped send/receive orientation");
}

class MemoryPeer final : public ControlPeer {
public:
    std::deque<PeerMessage> messages;
    std::vector<PeerCommand> commands;

    PeerMessage receive() override {
        if (messages.empty()) throw std::runtime_error("unexpected read from exhausted test peer");
        auto next = std::move(messages.front());
        messages.pop_front();
        return next;
    }
    void send(const PeerCommand & command) override { commands.push_back(command); }
};

class TestGraphs final : public ActionGraphs {
public:
    std::optional<InvocationBindings> supplied;
    bool reject = false;

    std::expected<CoarseGraph, TemplateGapInfo> build(const ServingAction & action, const InvocationBindings & bindings,
                                                      std::vector<TemplateInterval> * origins, InstantiationMode) override {
        supplied = bindings;
        if (reject)
            return std::unexpected(
                TemplateGapInfo{ TemplateGapInfo::Status::NoDeclaredCandidates, action.name, action.condition, action.parameters, { "{}" }, {}, {}, {}, {} });
        if (origins) origins->assign(1, TemplateInterval{ 0, 0 });
        return invocation_graph();
    }
    std::expected<std::map<std::string, TensorLayout>, TemplateGapInfo> outputs(std::string_view, const CanonicalJson &, const Parameters &) const override {
        return std::map<std::string, TensorLayout>{};
    }
    void append_retained_bindings(std::vector<std::string_view> &) const override {}
};

ServingAction peer_action() {
    ActionRuntimeInputs work;
    work.scope = std::make_shared<const ScopeWork>();
    work.identity = { "{}" };
    work.bindings.transport_order = { "live" };
    return {
        { "actor", 0 },
        "step", { "{}" },
        {},
        {},
        std::move(work), {}
    };
}

void peer_session(bool reject) {
    MemoryPeer peer;
    peer.messages = {
        PeerCall{ 0, "actor", false, ActorIdle{ true } },
        PeerCall{ 1, "actor", false, peer_action() },
        PeerWaiting{},
        PeerCall{ 2, "actor", false, ActorStopped{} }
    };
    const ServingSettings capacity(1, 16, 4, 16);
    const std::vector<Request> requests;
    KvPool pool(0, capacity);
    ResourceService resources(pool);
    GraphDependencies dependencies(pool, resources, requests);
    TestGraphs graphs;
    graphs.reject = reject;
    const std::vector<NativeInstance> instances{
        { "instance", capacity, {}, { { "actor", 0, host, resources, graphs, dependencies } } }
    };
    MeasuredInputs source;
    source.layouts = { measured_graph_layout(invocation_graph()).identity };
    auto & steps = source.actors["actor"];
    const InvocationTiming input = MeasuredActionTiming{
        0,
        { { 10, TimeWindow{ 0, 0 } }, { 11, TimeWindow{ 20, 20 } } },
        { { 0, 1 } }
    };

    steps.push_back({
        ActionInputKey{ "step", {}, { "{}" } },
        { "{}" },
        input
    });
    Timeline timeline({ host });
    ExecutionInputs conditions(std::move(source), nullptr);
    const ServiceCosts costs(std::nullopt);
    ServiceTimes times({}, &conditions, costs, nullptr);
    NativeController control(requests, instances, peer, { "{}" }, timeline, times, nullptr);
    const auto result = ServingSession(control,
                                       timeline,
                                       times,
                                       {
                                           { "actor", { graphs, dependencies } }
    })
                            .run();
    require(graphs.supplied && graphs.supplied->transport_order && *graphs.supplied->transport_order == std::vector<std::string>{ "live" },
            "invocation timing preserves native transport order");
    if (reject) require(!result && std::holds_alternative<TemplateGapInfo>(result.error()), "native template gap is a serving value");
    else require(result && result->completed_ns == 20 && peer.messages.empty(), "fake peer completed measured serving");
}

void raw_cost_gap_condition() {
    using Json = nlohmann::json;
    const auto message = read_peer_message(R"({"kind":"call","id":1,"message":{
        "kind":"action","group":"actor","action":"batch_transform",
        "condition":{"transformation":{"operation":"filter","outcome":"empty"}},
        "parameters":{},"work":{"batch":null,"live_batches":[],"live_values":[],"values":{},"allocations":{}},"outputs":[]
    }})",
                                           { sglang::NativeTemplates::condition, false, false });
    const auto & action = std::get<ServingAction>(std::get<PeerCall>(message).payload);
    require(parse_json(action.condition.raw) == Json::parse(R"({"transformation":{"operation":"filter","effect":"control"}})"),
            "batch transform uses the normalized template key");

    ServiceCosts costs(CostLibrary({}, {}, {}, {}));
    const auto & model = costs.bind(0, { "{}" }, { R"({"work":[{"kind":"host"}]})" });
    const auto graph = invocation_graph();
    const std::vector<TemplateInterval> origins{
        { 0, 0 }
    };
    const auto expected = Json::parse(R"({"transformation":{"operation":"filter","outcome":"empty"}})");

    ServiceTimes strict({}, nullptr, costs, nullptr);
    strict.bind("actor", model);
    const auto missing = strict.action(action, graph, origins, {});
    require(!missing && serving_cost_gap_document(costs.library(), missing.error())["invocation"]["condition"] == expected,
            "cost-gap.json preserves the wire condition");

    GapCollector collector({ 100 });
    ServiceTimes scan({}, nullptr, costs, nullptr, &collector);
    scan.bind("actor", model);
    require(scan.action(action, graph, origins, {}).has_value(), "gap scan uses fallback");
    require(gap_report_document(costs.library(), collector, {}, false)["gaps"][0]["invocation"]["condition"] == expected,
            "gaps.json preserves the wire condition");
}

void external_cost_gaps() {
    ServiceCosts costs(CostLibrary({}, {}, {}, {}));
    const auto & model = costs.bind(0, { "{}" }, { "{}" });
    const ExternalService cpu{
        "isend_before_post",
        ExternalService::CpuRoute{ { "\"world\"" }, 0, 1, "int64" }
    };
    const ExternalService notice{ "transfer_ready" };
    const WorkFeatures features(Parameters{
        { "dependencies", 1 }
    });
    ServiceTimes strict({}, nullptr, costs, nullptr);
    strict.bind("actor", model);
    require(!strict.external("actor", cpu, WorkKind::Host, features), "CPU post returns a typed external gap");
    require(!strict.external("actor", notice, WorkKind::Transfer, features), "notification returns a typed external gap");

    const auto scan = [&](std::int64_t fallback) {
        GapCollector collector({ fallback });
        ServiceTimes times({}, nullptr, costs, nullptr, &collector);
        times.bind("actor", model);
        require(times.external("actor", cpu, WorkKind::Host, features).value() == fallback, "CPU uses the explicit fallback");
        require(times.external("actor", cpu, WorkKind::Host, features).value() == fallback, "duplicate CPU coordinate uses the same fallback");
        require(times.external("actor", notice, WorkKind::Transfer, features).value() == fallback, "notification uses the explicit fallback");
        auto graph = invocation_graph();
        const std::vector<TemplateInterval> origins{
            { 0, 0 }
        };
        Timeline timeline(graph.resources);
        auto action = peer_action();
        auto timing = times.action(action, graph, origins, {});
        require(timing && timing->work_ns == std::vector<ServiceDuration>{ fallback }, "missing action work uses fallback");
        timeline.insert(graph, *timing, {});
        while (!timeline.done() && timeline.now_ns() < 150) timeline.advance(150);
        require(collector.unique_count() == 3 && collector.total_hits() == 4 && collector.ledger.in_support == 0,
                "deduplication counts repeated hits and keeps placeholders out of extrapolation");
        return timeline.done();
    };
    require(scan(100) && !scan(500), "changing fallback crosses the next arrival boundary");
}

void shutdown_after_async_device_tail() {
    const Resource stream{
        { ResourceKind::Stream, "execution", true },
        0,
        "stream"
    };
    struct AsyncTailGraphs final : ActionGraphs {
        CoarseGraph graph;
        std::expected<CoarseGraph, TemplateGapInfo> build(const ServingAction &, const InvocationBindings &, std::vector<TemplateInterval> *,
                                                          InstantiationMode) override {
            return graph;
        }
        std::expected<std::map<std::string, TensorLayout>, TemplateGapInfo> outputs(std::string_view, const CanonicalJson &,
                                                                                    const Parameters &) const override {
            return std::map<std::string, TensorLayout>{};
        }
        void append_retained_bindings(std::vector<std::string_view> &) const override {}
    } graphs;

    graphs.graph = invocation_graph();
    graphs.graph.resources.push_back(stream);
    graphs.graph.events.push_back({ 0, 1 });
    graphs.graph.events.push_back({ 0, 1 });
    graphs.graph.work.push_back({ 0, 1, WorkKind::Device, 2, 3 });
    graphs.graph.edges.push_back({ 1, 2, Relation::Submission });

    MemoryPeer peer;
    peer.messages = {
        PeerCall{ 0, "actor", false, ActorIdle{ true } },
        PeerCall{ 1, "actor",  true,     peer_action() },
        PeerCall{ 2, "actor",  true, ActorIdle{ true } },
        PeerCall{ 3, "actor", false,    ActorStopped{} },
    };
    const ServingSettings capacity(1, 16, 4, 16);
    const std::vector<Request> requests;
    KvPool pool(0, capacity);
    ResourceService resources(pool);
    GraphDependencies dependencies(pool, resources, requests);
    const std::vector<NativeInstance> instances{
        { "instance", capacity, {}, { { "actor", 0, host, resources, graphs, dependencies } } }
    };
    Timeline timeline({ host, stream });
    const ServiceCosts costs(std::nullopt);
    ServiceTimes times(50, nullptr, costs, nullptr);
    NativeController control(requests, instances, peer, { "{}" }, timeline, times, nullptr);
    const auto result = ServingSession(control,
                                       timeline,
                                       times,
                                       {
                                           { "actor", { graphs, dependencies } }
    })
                            .run();
    require(result && result->completed_ns == 100 && peer.messages.empty(), "session shuts down cleanly after an asynchronous device tail finishes past idle");
}
} // namespace

int main() {
    return test::run_tests([] {
        logical_boundary_keeps_its_witness();
        resource_slots();
        measured_timing_and_transport();
        peer_session(false);
        peer_session(true);
        raw_cost_gap_condition();
        external_cost_gaps();
        shutdown_after_async_device_tail();
    });
}
