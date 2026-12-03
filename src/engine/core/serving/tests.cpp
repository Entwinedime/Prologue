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

#include <deque>
#include <stdexcept>

namespace {

using namespace prologue;

void require(bool condition, const char * message) {
    if (!condition) throw std::runtime_error(message);
}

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

template <class Run> void rejects(Run run, std::string_view reason) {
    try {
        run();
    }
    catch (const std::invalid_argument & error) {
        require(std::string_view(error.what()).find(reason) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("invalid serving input accepted");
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

void dual_timing_and_bindings() {
    using Json = nlohmann::json;
    const auto graph = invocation_graph();
    const auto layout = measured_graph_layout(graph);
    auto step = Json::parse(R"({
        "operation":"action","source":{"scope":0},"identity":{"action":"step","parameters":{},"work":{}},
        "layout":0,"endpoints":[[800,0],[801,40]],"services":[[0,1]],"bindings":{"transport_order":[]},
        "boundaries":[],"service_ns":null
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
    require(invocation.timing(graph).work_ns[0] == 40, "measured layout takes precedence over semantic fallback");
    require(invocation.bindings() && invocation.bindings()->transport_order && invocation.bindings()->transport_order->empty(),
            "explicit empty bindings survive execution input decoding");
    source["layouts"][0] = Json::object();
    ExecutionInputs different(read_execution_inputs(source), nullptr);
    rejects([&] { different.invocation("actor", key).timing(graph); }, "semantic boundary fallback requires a host tail array");
    source["actors"]["actor"]["steps"][0]["layout"] = 1U;
    rejects([&] { read_execution_inputs(source); }, "valid layout index");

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
    rejects([&] { worker.state_inputs(empty, work); }, "does not cover each destination");
    require(invocation_bindings_document(empty) == Json{{"transport_order", Json::array()}}, "full trace preserves empty transport order");
    auto full = read_action_work(Json::parse(R"({"bindings":{}, "members":[], "preparation":{"replay":true}})"));
    auto diagnostic = *full.scope;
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
    rejects([&] { worker.bind(transport, "worker", work); }, "communication");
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
        if (origins)
            *origins = {
                { 0, 0 }
            };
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
    const InvocationTiming input{
        InvocationBindings{ std::vector<std::string>{} },
        {},
        MeasuredActionTiming{ 0, { { 10, TimeWindow{ 0, 0 } }, { 11, TimeWindow{ 20, 20 } } }, { { 0, 1 } } },
        {}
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
    NativeController control(requests, instances, peer, { "{}" }, timeline, times, nullptr, nullptr);
    const auto result = ServingSession(control,
                                       timeline,
                                       times,
                                       {
                                           { "actor", { graphs, dependencies } }
    })
                            .run();
    require(graphs.supplied && graphs.supplied->transport_order && graphs.supplied->transport_order->empty(),
            "supplied invocation bindings override live bindings, including an empty list");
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

} // namespace

int main() {
    logical_boundary_keeps_its_witness();
    resource_slots();
    dual_timing_and_bindings();
    peer_session(false);
    peer_session(true);
    raw_cost_gap_condition();
    external_cost_gaps();
}
