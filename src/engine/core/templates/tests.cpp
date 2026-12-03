#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"
#include "core/performance/performance_io.hpp"
#include "core/templates/entries.hpp"
#include "core/templates/production.hpp"
#include "core/templates/template_io.hpp"

#include <limits>
#include <stdexcept>

namespace {

using namespace prologue;
using Json = nlohmann::json;

void require(bool condition, const char * message) {
    if (!condition) throw std::runtime_error(message);
}

void expression_contract() {
    const auto expression = read_expression(Json::parse(R"(["eq","x",["mul",1,["add",2,"y"]]])"));
    const auto normalized = Json::parse(R"(["eq",["add",2,"y"],"x"])");
    require(expression_json(expression) == normalized, "published binary expression order");
    require(expression == read_expression(normalized), "binary comparison uses the published order");
    require(expression.evaluate({
                { "x", 6 },
                { "y", 4 }
    })
                == 1,
            "expression evaluates");
    require(read_expression({ "floor_div", -5, 2 }).evaluate({}) == -3, "negative floor division");
    require(read_expression({ "mod", -5, 2 }).evaluate({}) == 1, "negative remainder");

    const auto invalid = read_expression({
        "and",
        0,
        { "mul", 0, { "add", std::numeric_limits<std::int64_t>::max(), 1 } }
    });
    try {
        static_cast<void>(invalid.evaluate({}));
    }
    catch (const std::overflow_error &) {
        return;
    }
    throw std::runtime_error("logical operators and multiplication by zero check all operands");
}

template <class Run> void rejects(Run run, std::string_view message) {
    try {
        run();
    }
    catch (const std::invalid_argument & error) {
        require(std::string_view(error.what()).find(message) != std::string_view::npos, error.what());
        return;
    }
    throw std::runtime_error("invalid template accepted");
}

TemplateDefinition body(std::string role, std::set<std::string> parameters = {}) {
    TemplateDefinition result;
    result.role = std::move(role);
    result.implementation = "é";
    result.parameters = std::move(parameters);
    result.resources.push_back({ ResourceKind::Thread, "control", true });
    result.events = { 0, 0 };
    result.work.push_back({
        0,
        WorkKind::Host,
        { 0, {}, false },
        { 1, {}, false }
    });
    return result;
}

TemplateFrame frame(std::size_t definition, std::string site) {
    TemplateFrame result;
    result.definition = definition;
    result.site = std::move(site);
    result.guard.extents = Expression(1);
    result.bindings = read_scope_bindings(Json::object());
    result.resources = { 0 };
    return result;
}

TemplateLibrary library() {
    TemplateLibrary result;
    result.domain = canonical_json(Json{
        { "version", 1 }
    });
    result.local_domain = canonical_json(Json{
        { "worker", 1 }
    });
    result.resources.push_back({
        { ResourceKind::Thread, "control", true },
        0,
        "control"
    });
    return result;
}

void selection_and_roundtrip() {
    auto source = library();
    source.definitions.push_back(TemplateDefinition::freeze(body("root", { "width" })));
    const auto condition = Json{
        { "variant", 1.0 }
    };
    source.entries.push_back({ "step", canonical_json(condition), frame(0, "root"), {} });
    const auto document = template_document(source);
    auto restored = read_template_library(JsonValue(document));
    require(template_document(restored) == document, "template round trip retained the wire schema");
    const TemplateSelection selection(restored);
    require(selection
                .select("step",
                        canonical_json(Json{
                            { "variant", 1 }
    }),
                        { { "width", 1 } })
                .has_value(),
            "equivalent numeric keys select");
    const auto work = read_scope_work(Json::parse(R"({
        "members":[{"id":"r","context_tokens":5,"new_tokens":1,"generated_tokens":2,"committed_tokens":3}],
        "context":{"x":2},"callers":[{"name":"native"}],"continuation":{"mode":"test"},"preparation":{"replay":true},
        "observation_context":{"mode":"offline"}
    })"));
    const auto rejected = selection.select("step", canonical_json(condition), {}, {}, work->admitted_members(), work.get());
    require(!rejected, "missing parameter returns a typed gap");
    const auto gap = template_document(rejected.error());
    require(gap["cut"]["missing"] == Json::array({ "width" }) && gap["members"][0]["committed_tokens"] == 3 && gap["context"]["x"] == 2
                && gap["callers"][0]["name"] == "native" && gap["continuation"]["mode"] == "test" && gap["preparation"]["replay"] == true
                && gap["observation_context"]["mode"] == "offline",
            "gap keeps the acquisition context");

    auto demand = Json::parse(R"({"domain":{"version":1},"action":"step","condition":{"variant":1},
                                "parameters":{"width":1},"members":[{"context_tokens":0,"new_tokens":1}]})");
    require(query_template(selection, demand)["status"] == "covered", "query-template accepts member geometry without identities");
    demand["parameters"] = Json::object();
    require(query_template(selection, demand)["members"] == demand["members"], "geometry-only query retains gap context");

    auto cyclic = body("root");
    cyclic.edges.push_back({
        { 1, {}, false },
        { 0, {}, false },
        Relation::Order
    });

    restored.definitions[0] = TemplateDefinition::freeze(std::move(cyclic));
    rejects([&] { restored.validate_schedules(); }, "cyclic dependencies");
}

void primitive_roundtrip() {
    CoarseGraph graph;
    graph.environment = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    graph.resources.push_back({
        { ResourceKind::Thread, "control", true },
        0,
        "control"
    });
    auto & scope = graph.scopes.emplace_back();
    scope.info.role = "root";
    scope.info.site = "root";
    scope.info.bindings = read_scope_bindings(Json::object());
    scope.info.work = read_scope_work(Json::parse(R"({"phase":"decode","members":[{"id":"a","context_tokens":9,"new_tokens":2}]})"));
    graph.events = {
        { 0, 0 },
        { 0, 0 }
    };
    graph.work.push_back({ 0,
                           0,
                           WorkKind::Host,
                           0,
                           1,
                           {},
                           { { PrimitiveId::DenseGemm,
                               { { "hardware", std::string("test") }, { "dtype", std::string("bf16") }, { "layout", 2.5 } },
                               { { "m", Expression("batch.query_tokens") } } } } });

    graph = read_coarse_graph(JsonValue(graph_document(graph)));
    const auto expected = graph.work.front().primitives;
    require(!expected.empty() && action_layout(graph).identity[3][0].size() == 5, "action identity includes its primitive program");
    const auto source = TemplateCompiler::extract(graph,
                                                  std::array{
                                                      EntrySpecification{ 0, "step", { "{}" } }
    },
                                                  { "{}" });
    source.validate_schedules();
    const auto restored = read_template_library(JsonValue(template_document(source)));
    const auto result = restored.instantiate(restored.entries.front(),
                                             GraphInvocation{ {}, restored.resources, graph.scopes.front().info.work, "step", graph.environment, {} });
    require(result.work.front().primitives == expected, "primitive program survives extraction, publication and instantiation");
    const auto estimate = describe_work(result, 0, {});
    require(estimate && estimate->steps.front().features.at("m") == 2, "restored expression evaluates against the invocation batch");
}

void row_writer_causality() {
    const TemplateReference first{ 0, {}, false }, last{ 1, {}, false }, imported{ 0, {}, true }, exported{ 0, 0, false };
    const TensorRule slice{ "int64", { Expression(1) } };
    const auto check = [&](TemplateReference destination, TemplateReference publication, std::optional<TemplateReference> predecessor) {
        auto source = library();
        source.resources[0] = {
            { ResourceKind::Service, "rows", false },
            0,
            "rows"
        };
        auto row = body("row");
        row.resources = {
            { ResourceKind::Service, "rows", false }
        };
        row.work.clear();
        row.ports = {
            {      "source",  Direction::Input, PortUse::Data, Relation::Data,       first, slice },
            { "destination", Direction::Output, PortUse::Data, Relation::Data, destination, slice }
        };
        if (destination.imported) row.imports = { 0 };
        else {
            row.exports = { last };
            row.edges.push_back({ first, last, Relation::Order });
        }

        source.definitions.push_back(TemplateDefinition::freeze(row));
        auto child = frame(0, "row");
        child.tensors = {
            TensorBinding{ "input",  "table", 0, false,                            {}, "" },
            TensorBinding{   "row", "packed", 0, false, std::vector<std::size_t>{ 0 }, "" }
        };
        auto root = body("root");
        root.resources = row.resources;
        root.work.clear();
        auto packed = slice;
        packed.packing = std::make_shared<const RowPacking>(RowPacking{
            "table",
            Expression(1),
            Expression(1),
            { Expression(0), Expression(1) }
        });
        root.ports = {
            { "packed", Direction::Output, PortUse::Data, Relation::Data, publication, packed }
        };
        root.children.push_back({ source.call_interface(child),
                                  {},
                                  destination.imported ? std::vector{ first } : std::vector<TemplateReference>{},
                                  std::make_shared<const RowCall>(RowCall{ 0, "packed", "source", "destination" }) });
        if (predecessor) root.edges.push_back({ *predecessor, publication, Relation::Order });
        source.definitions.push_back(TemplateDefinition::freeze(root));
        auto caller = frame(1, "root");
        caller.children.push_back(std::move(child));
        caller.tensors = {
            TensorBinding{ "packed", "packed", 0, false, std::vector<std::size_t>{ 0 }, "" }
        };

        source.entries.push_back({ "step", { "{}" }, std::move(caller), {} });
        source.validate_schedules();
    };
    check(imported, first, {});
    check(imported, last, first);
    check(first, last, exported);
}

void serial_schedule() {
    const TemplateReference first{ 0, {}, false }, last{ 1, {}, false }, third{ 2, {}, false }, fourth{ 3, {}, false };
    auto source = library();
    auto split = body("split");
    split.events = { 0, 0, 0, 0 };
    split.work.push_back({ 0, WorkKind::Host, third, fourth });
    source.definitions.push_back(TemplateDefinition::freeze(split));
    source.entries.push_back({ "step", { "{}" }, frame(0, "root"), {} });
    rejects([&] { source.validate_schedules(); }, "incomparable or discontinuous event boundaries");

    split.edges = {
        { first,   last, Relation::Order },
        {  last,  third, Relation::Order },
        { third, fourth, Relation::Order }
    };
    split.work = {
        { 0, WorkKind::Host, first, fourth }
    };
    source.definitions[0] = TemplateDefinition::freeze(split);
    rejects([&] { source.validate_schedules(); }, "crosses an unsplit serial resource boundary");

    auto leaf = body("leaf");
    leaf.exports = { first, last };
    source.definitions[0] = TemplateDefinition::freeze(leaf);
    auto child = frame(0, "leaf");
    child.bindings = read_scope_bindings(Json::parse(R"({"local_implementation":{"backend":"test"}})"));
    const auto interface = source.call_interface(child);
    auto caller = body("root");
    caller.events.clear();
    caller.work.clear();
    caller.children = {
        { interface, {}, {} },
        { interface, {}, {} }
    };
    source.definitions.push_back(TemplateDefinition::freeze(caller));
    auto & root = source.entries.front().frame;
    root.definition = 1;
    root.children = { child, child };
    rejects([&] { source.validate_schedules(); }, "incomparable or discontinuous event boundaries");

    caller.edges.push_back({
        { 1, 0, false },
        { 0, 1, false },
        Relation::Order
    });
    source.definitions[1] = TemplateDefinition::freeze(caller);
    source.validate_schedules();

    leaf.events.push_back(0);
    source.definitions.push_back(TemplateDefinition::freeze(leaf));
    source.implementations.push_back({ source.local_contract(child, { 0 }).value(), 2, child.guard });
    rejects([&] { source.validate_schedules(); }, "incomparable or discontinuous event boundaries");
    source.implementations.clear();

    // A caller can provide the missing serial link inside a callee's schedule.
    split.work = {
        { 0, WorkKind::Host, first,   last },
        { 0, WorkKind::Host, third, fourth }
    };
    split.edges.clear();
    split.exports = { last, third };
    source.definitions[0] = TemplateDefinition::freeze(split);
    caller.children = {
        { source.call_interface(child), {}, {} }
    };
    caller.events = { 0 };
    caller.edges = {
        { { 0, 0, false },           first, Relation::Order },
        {           first, { 1, 0, false }, Relation::Order }
    };
    source.definitions[1] = TemplateDefinition::freeze(caller);
    root.children = { child };
    source.validate_schedules();
}

Json runtime_snapshot(CoarseGraph graph, std::shared_ptr<const CanonicalJson> environment) {
    graph.environment = std::move(environment);
    for (auto & scope : graph.scopes) {
        scope.info.arguments.clear();
        scope.info.constants.clear();
        scope.info.guards.clear();
        scope.info.row_call.reset();
        for (auto & port : scope.ports) {
            if (!port.tensor) continue;
            port.tensor->shape_rule.reset();
            port.tensor->buffer.clear();
            port.tensor->packing.reset();
        }
        for (auto & kv : scope.kv_accesses) kv.value.rule.reset();
        if (!scope.info.work->member_records.empty()) {
            auto work = *scope.info.work;
            work.member_records.clear();
            scope.info.work = std::make_shared<const ScopeWork>(std::move(work));
        }
    }
    return graph_document(graph);
}

void compare_modes(const TemplateLibrary & source, const TemplateEntry & selected, const GraphInvocation & call) {
    std::vector<TemplateInterval> full_origins, runtime_origins;
    const auto full = source.instantiate(selected, call, &full_origins);
    const auto runtime = source.instantiate(selected, call, &runtime_origins, InstantiationMode::Runtime);
    require(runtime_snapshot(full, call.environment) == runtime_snapshot(runtime, call.environment), "runtime execution graph differs");
    WorkCoordinates full_coordinates(full), runtime_coordinates(runtime);
    DomainContext context;
    context.attributes.emplace("hardware", std::string("test"));
    context.attributes.emplace("cache_regime", std::string("cold"));
    context.topology_links.emplace(std::vector<std::int64_t>{ 0, 1 }, "test");
    require(full_origins.size() == runtime_origins.size(), "both modes preserve work coordinates");
    CostLibrary::Domain domain;
    std::vector<std::string> keys;
    for (const auto & definition : source.definitions) {
        auto key = template_document(*definition).dump();
        domain.definitions.emplace(key, keys.size());
        keys.push_back(std::move(key));
    }
    std::array<CostLibrary::Registry, kShareTierNames.size()> routes;
    std::vector<CostBinding> models{
        { { PrimitiveId::HostInterval, {} }, ConstantModel{ 7, {} } }
    };

    for (std::size_t i = 0; i < full_origins.size(); ++i) {
        const auto & origin = full_origins[i];
        require(origin.definition == runtime_origins[i].definition && origin.interval == runtime_origins[i].interval, "both modes preserve work origins");
        const auto descriptor = describe_work(full, i, context);
        const auto & features = full_coordinates[full_coordinates.index(full.work[i])];
        const auto runtime_features = feature_document(runtime_coordinates[runtime_coordinates.index(runtime.work[i])], describe_work(runtime, i, context));
        require(feature_document(features, descriptor) == runtime_features, "both modes preserve physical features and descriptors");
        domain.models.emplace(CostLibrary::Domain::Site{ origin.definition, origin.interval, features.phase, features.transport }, ModelRef{ 0 });
        if (descriptor) {
            for (const auto & step : descriptor->steps) {
                const auto tier = kPrimitives[static_cast<std::size_t>(step.primitive)].tier;
                const PartitionKey key{ step.primitive, step.partition };
                if (routes[static_cast<std::size_t>(tier)].try_emplace(key, ModelRef{ models.size() }).second)
                    models.push_back({
                        key,
                        ConstantModel{ 11, {} }
                    });
            }
        }
    }
    const CostLibrary costs(
        {
    },
        std::move(models),
        std::move(routes),
        { { source.domain.raw, std::move(domain) } });
    const WorkCosts work(costs, source.domain.raw, std::move(keys));
    ExtrapolationLedger full_ledger, runtime_ledger;
    std::optional<CostGapInfo> full_gap, runtime_gap;
    const auto full_timing = work.timing(full, full_origins, context, {}, full_ledger, full_gap, true);
    const auto runtime_timing = work.timing(runtime, runtime_origins, context, {}, runtime_ledger, runtime_gap, true);
    require(!full_gap && !runtime_gap && full_timing.work_ns == runtime_timing.work_ns, "both modes preserve service nanoseconds and model bindings");
    require(ledger_document(costs, full_ledger) == ledger_document(costs, runtime_ledger), "both modes preserve the extrapolation ledger");
}

void donor_and_packing() {
    auto source = library();
    auto row = body("slice", { "width" });
    row.exports = {
        { 1, {}, false }
    };
    const TensorRule slice{ "int64", { Expression(std::string("width")) } };
    row.ports = {
        {      "source",  Direction::Input, PortUse::Data, Relation::Data, { 0, {}, false }, slice },
        { "destination", Direction::Output, PortUse::Data, Relation::Data, { 1, {}, false }, slice }
    };
    source.definitions.push_back(TemplateDefinition::freeze(row));
    row.edges.push_back({
        { 0, {}, false },
        { 1, {}, false },
        Relation::Observation
    });
    source.definitions.push_back(TemplateDefinition::freeze(row));
    source.resources.push_back({
        { ResourceKind::Thread, "control", true },
        0,
        "row-control"
    });
    auto child = frame(0, "child");
    child.resources = { 1 };
    child.bindings = read_scope_bindings(Json{
        { "local_implementation", { { "backend", "test" } } }
    });
    child.tensors = {
        TensorBinding{  "input",  "table", 0, false,                            {}, "" },
        TensorBinding{ "output", "packed", 0, false, std::vector<std::size_t>{ 0 }, "" }
    };

    child.guard.extents = Expression::make(ExpressionOp::Eq, { Expression(2), Expression(std::string("width")) });
    auto root = body("root", { "size" });
    root.ports = {
        { "packed",
         Direction::Output,
         PortUse::Data,
         Relation::Data,
         { 1, {}, false },
         TensorRule{ "int64",
                      { Expression(std::string("size")) },
                      std::make_shared<const RowPacking>(
                          RowPacking{ "table", Expression(1), Expression(8), { Expression(0), Expression(std::string("new_tokens")) } }) } }
    };
    const auto child_interface = source.call_interface(child);
    root.children.push_back({ child_interface,
                              { { "width", Expression(std::string("new_tokens")) } },
                              {},
                              std::make_shared<const RowCall>(RowCall{ 0, "packed", "source", "destination" }) });
    root.edges.push_back({
        { 0,  0, false },
        { 1, {}, false },
        Relation::Order
    });
    source.definitions.push_back(TemplateDefinition::freeze(root));
    auto root_frame = frame(2, "root");
    root_frame.children.push_back(child);
    root_frame.tensors = {
        TensorBinding{ "packed", "packed", 0, false, std::vector<std::size_t>{ 0 }, "" }
    };

    source.entries.push_back({ "step", { "{}" }, root_frame, {} });
    const auto contract = source.local_contract(child, { 0 });
    require(contract.has_value(), "row leaf can supply donor bodies");
    source.implementations.push_back({
        *contract,
        1,
        { {}, Expression(1) }
    });
    source.validate_schedules();

    const auto work =
        read_scope_work(Json::parse(R"({"phase":"decode","rank":0,"members":[{"id":"r","context_tokens":4,"new_tokens":1,"generated_tokens":2}]})"));
    const Parameters parameters{
        { "size", 1 }
    };
    const TemplateSelection selection(source);
    const auto selected = selection.select("step", { "{}" }, parameters, {}, work->admitted_members());
    require(selected && selected->frame.children.front().definition == 1, "recipient selects the donor body");
    const auto env = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    const GraphInvocation call{ parameters, source.resources, work, "test", env, {} };
    compare_modes(source, *selected, call);
    require(graph_json(*source.instantiate(*selected, call).scopes[1].info.work)["members"][0]["generated_tokens"] == 2,
            "full row projection preserves acquisition fields");
    const Parameters narrow{
        { "size", 0 }
    };
    const GraphInvocation invalid{ narrow, source.resources, work, "test", env, {} };
    rejects([&] { source.instantiate(*selected, invalid, nullptr, InstantiationMode::Runtime); }, "packed rows exceed");
}

void state_and_transport_modes() {
    auto source = library();
    auto definition = body("step", { "members" });
    definition.events = { 0, 0, 0, 0 };
    definition.kv_accesses = {
        { StateAccess::Read, { Expression(0), Expression(std::string("context_tokens")) }, { 1, {}, false }, { 2, {}, false } }
    };
    definition.slot_accesses = {
        { "requests", StateAccess::Read, "slots", { 0, {}, false }, { 1, {}, false }, "" }
    };
    const TensorRule operand{
        "torch.bfloat16",
        { Expression(std::string("members")), Expression(4) }
    };
    definition.work.push_back({
        0,
        WorkKind::Transfer,
        { 1, {}, false },
        { 2, {}, false },
        std::make_shared<const TensorCopy>(TensorCopy{ "state", operand, 2, "test", "copy", "device_to_device" }
        )
    });
    definition.work.push_back({
        0,
        WorkKind::Collective,
        { 2, {}, false },
        { 3, {}, false }
    });
    definition.ports = {
        { "input", Direction::Input, PortUse::Metadata, Relation::Data, { 2, {}, false }, operand },
        { "done", Direction::Output, PortUse::Control, Relation::Communication, { 3, {}, false }, {}, {}, TemplateReference{ 2, {}, false } }
    };

    source.definitions.push_back(TemplateDefinition::freeze(std::move(definition)));
    auto bindings = frame(0, "step");
    bindings.state = { { { "local", 0, { 2, 0, 2 } } }, { "local" } };
    bindings.communication = CommunicationGroup{
        "group", "all_gather", { 0, 1 },
          { 0, 1 },
          0, 0
    };
    bindings.tensors = {
        TensorBinding{ "state", "state", 0, false, {}, "" },
        std::nullopt
    };
    source.entries.push_back({ "step", { "{}" }, std::move(bindings), {} });
    source.validate_schedules();
    const TemplateSelection selection(source);
    const auto env = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    for (const auto wire : { R"({"slots":[]})",
                             R"({"slots":[],"members":[]})",
                             R"({"slots":["r"],"phase":"decode","members":[{"id":"r","context_tokens":2,"new_tokens":1}]})" }) {
        const auto work = read_scope_work(Json::parse(wire));
        const Parameters parameters{
            { "members", static_cast<std::int64_t>(work->admitted_members().size()) }
        };
        const auto selected = selection.select("step", { "{}" }, parameters, {}, work->admitted_members());
        require(selected.has_value(), "state and communication template selected");
        const GraphInvocation call{ parameters, source.resources, work, "state", env, {}, {}, { { "local", "pool" } } };
        compare_modes(source, *selected, call);
    }
}
} // namespace

int main() {
    expression_contract();
    selection_and_roundtrip();
    primitive_roundtrip();
    row_writer_causality();
    serial_schedule();
    donor_and_packing();
    state_and_transport_modes();
    require(canonical_json(Json::parse(R"({"é":[1,-0.0]})")) == canonical_json(Json::parse(R"({"é":[1.0,0]})")),
            "canonical comparison normalizes integral floating point values");
    require(canonical_json(0x1p63) != canonical_json(std::numeric_limits<std::int64_t>::max()),
            "canonical comparison preserves out of range floating point values");
}
