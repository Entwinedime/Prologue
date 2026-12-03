#include <sstream>
#include <stdexcept>

#include "core/graph/graph_io.hpp"
#include "core/graph/projection.hpp"
#include "core/performance/work_features.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/templates/entries.hpp"
#include "test_support.hpp"

namespace {

using namespace prologue;
using Json = nlohmann::json;
using test::require;

ScopeInfo window() {
    ScopeInfo root;
    root.role = "window";
    root.work = std::make_shared<const ScopeWork>();
    root.bindings = std::make_shared<const ScopeBindings>();
    return root;
}

CoarseGraph launches(bool shared_submission_root = false) {
    CoarseGraph graph;
    graph.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    graph.resources = {
        {   { ResourceKind::Thread, "control", true }, 0,    "cpu" },
        { { ResourceKind::Stream, "execution", true }, 0, "device" }
    };
    graph.scopes.push_back({ window(), {} });
    graph.events = {
        { 0, 0 },
        { 0, 0 },
        { 0, 0 },
        { 0, 0 },
        { 0, 0 },
        { 0, 1 },
        { 0, 1 },
        { 0, 1 }
    };
    graph.work = {
        { 0, 0,   WorkKind::Host, 0, 1 },
        { 0, 0,   WorkKind::Host, 1, 2 },
        { 0, 0,   WorkKind::Host, 2, 3 },
        { 0, 0,   WorkKind::Host, 3, 4 },
        { 0, 1, WorkKind::Device, 5, 6 },
        { 0, 1, WorkKind::Device, 6, 7 }
    };

    graph.edges = {
        { 1, 5, Relation::Submission },
        { 3, 6, Relation::Submission }
    };
    if (shared_submission_root) {
        graph.resources.push_back({
            { ResourceKind::Thread, "producer", true },
            0,
            "producer"
        });
        graph.events.push_back({ 0, 2 });
        graph.edges.insert(graph.edges.end(),
                           {
                               { 8, 1, Relation::Submission },
                               { 8, 3, Relation::Submission }
        });
    }
    return graph;
}

struct Execution : ExecutionObserver {
    explicit Execution(const CoarseGraph & graph, GraphTiming timing) {
        Timeline timeline(graph.resources, this);
        const auto ids = timeline.insert(graph, timing, {});
        times.resize(ids.size());
        while (const auto complete = timeline.advance()) times[complete->event] = complete->time_ns;
        require(timeline.done(), "timeline stalled");
    }

    void connected(std::size_t source, std::size_t target, Relation relation, std::int64_t, std::optional<std::size_t> activation) override {
        if (relation == Relation::Signal && activation) snapshots[*activation].emplace_back(source, target);
    }

    using Edge = std::pair<std::size_t, std::size_t>;
    std::map<std::size_t, std::vector<Edge>> snapshots;
    std::vector<std::int64_t> times;
};

void release_envelope() {
    auto graph = launches(true);
    graph.validate();
    const Execution original(graph,
                             {
                                 { 3, 4, 5, 20, 1, 2 },
                                 {}
    });

    const auto stats = coarsen_host_bursts(graph);
    graph.validate();
    require(stats.work_removed == 1 && graph.work[0].finish == 1 && graph.work[1].finish == 2 && graph.work[2].finish == 3,
            "leading and trailing host intervals must remain separate");
    require(graph.edges == std::vector<GraphEdge>{{1, 4, Relation::Submission}, {1, 5, Relation::Submission}, {2, 5, Relation::Order},
                                                  {7, 1, Relation::Submission}, {7, 2, Relation::Submission}},
            "last release must gate device start without changing the submission roots");

    const Execution folded(graph,
                           {
                               { 3, 9, 20, 1, 2 },
                               { { 4, TimeWindow{ 3, 3 } }, { 5, TimeWindow{ 12, 12 } }, { 6, TimeWindow{ 14, 14 } } }
    });
    require(folded.times[4] == original.times[5] && folded.times[5] == original.times[6] && folded.times[6] == original.times[7],
            "the two-device-task host bound must survive the fixed observation window");
    EntryExtraction(graph).extract(0).validate();
}

void cross_thread_wait() {
    auto graph = launches();
    graph.resources.push_back({
        { ResourceKind::Thread, "waiter", true },
        0,
        "worker"
    });
    graph.events.insert(graph.events.end(),
                        {
                            { 0, 2 },
                            { 0, 2 }
    });
    graph.edges.push_back({ 8, 9, Relation::Order });
    graph.scopes[0].ports.push_back({
        "wait",
        Direction::Input,
        PortUse::Control,
        Relation::Signal,
        9,
        {},
        StreamWait<std::size_t>{ 1, 8 }
    });
    graph.validate();

    const GraphTiming timing{
        { 0, 1, 1, 0, 5, 5 },
        { { 8, TimeWindow{ 1, 1 } } }
    };
    const Execution original(graph, timing);
    require(coarsen_host_bursts(graph).work_removed == 0, "an independent waiter can distinguish the submission positions");
    const Execution folded(graph, timing);
    require(original.snapshots.at(8) == std::vector<Execution::Edge>{{6, 9}} && original.snapshots == folded.snapshots,
            "the cross-thread wait must snapshot only the accepted first command");
}

std::int64_t wait_finish(const CoarseGraph & graph, const GraphTiming & timing, std::size_t thread, std::size_t stream, std::int64_t submitted) {
    CoarseGraph wait;
    wait.environment = graph.environment;
    wait.resources = graph.resources;
    wait.scopes.push_back({ window(), {} });
    wait.events = {
        { 0, thread },
        { 0, thread }
    };
    wait.edges = {
        { 0, 1, Relation::Order }
    };
    wait.scopes[0].ports.push_back({
        "wait",
        Direction::Input,
        PortUse::Control,
        Relation::Signal,
        1,
        {},
        StreamWait<std::size_t>{ stream, 0 }
    });
    wait.validate();

    Timeline timeline(graph.resources);
    timeline.insert(graph, timing, {});
    while (timeline.advance(submitted)) {}
    const auto ids = timeline.insert(wait, { {}, {} }, {});
    while (const auto completion = timeline.advance()) {
        if (completion->event == ids[1]) return completion->time_ns;
    }
    throw std::runtime_error("the independently inserted wait stalled");
}

void wait_observes_the_previous_invocation() {
    const GraphTiming timing{
        { 3, 4, 5, 20, 25, 25 },
        {}
    };
    for (const auto * role : { "waiter", "submission" }) {
        auto previous = launches();
        previous.resources.push_back({
            { ResourceKind::Thread, role, true },
            0,
            "waiter"
        });
        auto coarsened = previous;
        require(coarsen_host_bursts(coarsened).work_removed == 0, "independent queue release points must be preserved");
        require(wait_finish(previous, timing, 2, 1, 3) == 28 && wait_finish(coarsened, timing, 2, 1, 3) == 28,
                "a separate invocation can observe a wait between the two release points");
        require(wait_finish(previous, timing, 2, 1, 12) == 53 && wait_finish(coarsened, timing, 2, 1, 12) == 53,
                "a later invocation must wait for both pending commands after the second release");
    }
}

void wait_can_follow_a_partially_ordered_submission_lane() {
    auto previous = launches();
    previous.resources.push_back({
        { ResourceKind::Thread, "submission", true },
        0,
        "waiter"
    });
    previous.events.push_back({ 0, 2 });
    previous.edges.push_back({ 5, 8, Relation::Order });
    previous.validate();
    auto coarsened = previous;
    require(coarsen_host_bursts(coarsened).work_removed == 0, "a serial observer can still run before the final release on another resource");
    const GraphTiming timing{
        { 3, 4, 5, 20, 25, 25 },
        {}
    };
    require(wait_finish(previous, timing, 2, 1, 3) == 28 && wait_finish(coarsened, timing, 2, 1, 3) == 28,
            "an active submission thread can observe a partial frontier before the final release");
}

void elided_wait() {
    auto graph = launches(true);
    graph.resources.push_back({
        { ResourceKind::Stream, "signals", true },
        0,
        "signals"
    });
    graph.events.push_back({ 0, 3 });
    graph.edges.push_back({ 0, 9, Relation::Submission });
    graph.edges.push_back({ 9, 6, Relation::Signal });
    graph.validate();
    require(coarsen_host_bursts(graph).events_removed == 0, "an untimed device wait must keep both its original submission and signal");
    const Execution executed(graph,
                             {
                                 { 0, 0, 0, 0, 0, 0 },
                                 {}
    });
    require(executed.times[6] == 0, "zero-duration native commands must remain schedulable");
}

CoarseGraph dequeues() {
    CoarseGraph graph;
    graph.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    graph.resources = {
        {    { ResourceKind::Thread, "control", true }, 0,    "control" },
        { { ResourceKind::Thread, "submission", true }, 0, "submission" },
        {  { ResourceKind::Stream, "execution", true }, 0,     "stream" }
    };
    graph.scopes.push_back({ window(), {} });
    for (std::size_t index = 0; index < 4; ++index) {
        graph.events.push_back({ 0, 0 });
        if (index > 0) graph.work.push_back({ 0, 0, WorkKind::Host, index - 1, index });
    }

    for (std::size_t index = 0; index < 4; ++index) {
        const auto begin = graph.events.size();
        graph.events.insert(graph.events.end(),
                            {
                                { 0, 1 },
                                { 0, 1 },
                                { 0, 1 }
        });
        graph.work.insert(graph.work.end(),
                          {
                              { 0, 1, WorkKind::Host,     begin, begin + 1 },
                              { 0, 1, WorkKind::Host, begin + 1, begin + 2 }
        });
        graph.edges.insert(graph.edges.end(),
                           {
                               {     index,      begin, Relation::Submission },
                               {     index,  begin + 1, Relation::Submission },
                               { begin + 1, 16 + index, Relation::Submission }
        });
        if (index > 0) graph.edges.push_back({ begin - 1, begin, Relation::Order });
    }
    graph.events.insert(graph.events.end(), 5, { 0, 2 });
    for (std::size_t index = 16; index < 20; ++index) graph.work.push_back({ 0, 2, WorkKind::Device, index, index + 1 });
    return graph;
}

void cross_dequeue_bursts() {
    auto graph = dequeues();
    graph.validate();
    const auto stats = coarsen_host_bursts(graph);
    require(stats.work_removed == 5, "control roots and three initial dequeues must fold in order");
    graph.validate();
    EntryExtraction(graph).extract(0).validate();
    require(std::ranges::count_if(
                graph.edges,
                [&](const auto & edge) { return edge.kind == Relation::Order && graph.events[edge.source].resource != graph.events[edge.target].resource; })
                == 3,
            "source-proven tail edges must stop the next pass before the final dequeue");
}

void wait_follows_the_previous_dequeues() {
    const auto previous = dequeues();
    auto coarsened = previous;
    require(coarsen_host_bursts(coarsened).work_removed == 5, "a serial submission tail permits control releases to fold");
    coarsened.validate();
    const auto original_entry = EntryExtraction(previous).extract(0);
    const auto coarse_entry = EntryExtraction(coarsened).extract(0);
    const GraphTiming original{
        { 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 25, 25, 25, 25 },
        {}
    };
    const GraphTiming folded{
        { 15, 5, 20, 5, 5, 5, 25, 25, 25, 25 },
        {}
    };
    require(wait_finish(original_entry, original, 1, 2, 3) == 105 && wait_finish(coarse_entry, folded, 1, 2, 3) == 105,
            "a separately inserted wait on the submission lane must follow its previous dequeues");
}

void submission_thread_wait() {
    auto graph = dequeues();
    graph.resources.push_back({
        { ResourceKind::Thread, "submission", true },
        0,
        "waiter"
    });
    graph.events.insert(graph.events.end(),
                        {
                            { 0, 3 },
                            { 0, 3 }
    });
    graph.edges.push_back({ 21, 22, Relation::Order });
    graph.scopes[0].ports.push_back({
        "wait",
        Direction::Input,
        PortUse::Control,
        Relation::Signal,
        22,
        {},
        StreamWait<std::size_t>{ 2, 21 }
    });
    graph.validate();

    const GraphTiming timing{ std::vector<std::optional<std::int64_t>>(graph.work.size(), 1), { { 21, TimeWindow{ 2, 2 } } } };
    const Execution before(graph, timing);
    require(coarsen_host_bursts(graph).work_removed == 0, "a submission-thread wait must protect the upstream roots on its observed stream");
    const Execution after(graph, timing);
    require(before.snapshots == after.snapshots && !after.snapshots.at(21).empty(), "a cross-thread wait must retain its observed command frontier");
}

void action_tail_boundary() {
    auto graph = launches();
    auto child = window();
    child.parent = 0;
    graph.scopes.push_back({ std::move(child), {} });
    // The child retains its device boundary and native post through an explicit port.
    graph.scopes[1].ports.insert(graph.scopes[1].ports.end(),
                                 {
                                     {  "post", Direction::Input, PortUse::Control, Relation::Order, 3, {} },
                                     { "entry", Direction::Input, PortUse::Control, Relation::Order, 6, {} },
    });
    graph.validate();
    EntryExtraction(graph).extract(1).validate();
    require(coarsen_host_bursts(graph).work_removed == 0, "a tail into a child action must preserve its original declared submission boundary");
    graph.validate();
    EntryExtraction(graph).extract(1).validate();
}

void cyclic_release_boundary() {
    auto graph = launches(true);
    graph.resources.push_back({
        { ResourceKind::Stream, "execution", true },
        0,
        "readiness"
    });
    graph.events.push_back({ 0, 3 });
    graph.edges.insert(graph.edges.end(),
                       {
                           { 1, 9, Relation::Submission },
                           { 9, 2, Relation::Submission }
    });
    graph.validate();
    require(coarsen_host_bursts(graph).work_removed == 0, "redirecting the interior release dependency would put it before its own producer");
    graph.validate();
}

void packed_geometry_and_host_features() {
    const auto work = Json{
        { "members", { { { "id", "r0" }, { "new_tokens", 3 }, { "context_tokens", 12 } } } },
        {   "phase",                                                              "extend" },
    };
    const TokenRangeRule range{ Expression(0), Expression("new_tokens") };
    const RowPacking packing{ "slots", Expression(1), Expression(20), range };
    const std::vector<std::int64_t> shape{ 3 };
    require(packing.bind(read_scope_work(work)->admitted_members(),
                         {
    },
                         shape)
                == std::vector<PackedSlice>{ { "r0", 0, 3, 0, 3 } },
            "packed rows must retain exact request coordinates");

    auto graph = launches();
    auto & scope = graph.scopes.front();
    scope.info.work = read_scope_work(work);
    scope.info.parameters.emplace("members", 1);
    scope.kv_accesses.push_back({
        { "cache", 0, StateAccess::Read, { 1, 0, 1 }, {}, {} },
        1,
        3
    });
    WorkCoordinates coordinates(graph);
    const auto host = coordinates.index(graph.work[0]);
    const auto device = coordinates.index(graph.work[4]);
    require(host != device && !WorkFeatures(scope, WorkKind::Host).axes.contains("batch.attention_pairs")
                && WorkFeatures(scope, WorkKind::Device).axes.contains("batch.attention_pairs"),
            "host service must not inherit the device KV-read coordinate");
}

void projection_evidence() {
    NativeObservation source;
    source.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    source.resources = {
        {   { { ResourceKind::Thread, "control", true }, 0, "thread/1" }, true,           {} },
        { { { ResourceKind::Stream, "execution", true }, 0, "stream/1" }, true, { { 0, 2 } } },
        {  { { ResourceKind::Thread, "producer", true }, 0, "thread/2" }, true,           {} }
    };
    source.scopes.push_back({ window(), {} });
    source.spans = {
        { 0, 0, 0, 4,     WorkKind::Host, false },
        { 0, 1, 0, 1,   WorkKind::Device, false },
        { 0, 1, 1, 2,   WorkKind::Device, false },
        { 0, 0, 2, 2, WorkKind::Boundary, false },
        { 0, 2, 0, 0, WorkKind::Boundary, false }
    };

    source.dependencies = {
        { { 0, 1 }, { 1, 0 }, Relation::Submission },
        { { 0, 3 }, { 2, 1 }, Relation::Submission },
        { { 4, 0 }, { 0, 1 }, Relation::Submission },
        { { 4, 0 }, { 0, 3 }, Relation::Submission }
    };
    source.measurements = NativeMeasurements{
        "clock",
        0,
        20,
        { { { 0, 0 }, { 1, 1 }, { 2, 2 }, { 3, 3 }, { 4, 4 } }, { { 0, 5 }, { 1, 10 }, { 2, 15 } }, { { 0, 0 } } }
    };

    const auto measured = CoarseProjection::project(source, true);
    const auto plain = CoarseProjection::project(std::move(source), false);
    require(graph_document(measured.graph) == graph_document(plain.graph), "evidence must not change the resulting graph");
    const auto encoded = evidence_document(*measured.evidence);
    require(encoded.at("folded_events").size() == 1 && encoded.at("work_bursts").at("1").size() == 2,
            "the last indexed graph must retain both atomic work and folded coordinate evidence");
    std::ostringstream output;
    write_graph(output, measured.graph, &*measured.evidence);
    const auto wire = Json::parse(output.str());
    require(wire.at("evidence") == encoded, "streaming output must preserve typed evidence");
}
} // namespace

int main() {
    return test::run_tests([] {
        release_envelope();
        cross_thread_wait();
        elided_wait();
        wait_observes_the_previous_invocation();
        wait_can_follow_a_partially_ordered_submission_lane();
        cross_dequeue_bursts();
        wait_follows_the_previous_dequeues();
        submission_thread_wait();
        action_tail_boundary();
        cyclic_release_boundary();
        packed_geometry_and_host_features();
        projection_evidence();
    });
}
