#include "core/graph/graph_io.hpp"
#include "core/performance/performance_io.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#include "core/graph/graph.hpp"

namespace {

using namespace prologue;
using Json = nlohmann::json;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

void forms_and_policy() {
    FeatureVector axes;
    axes.set(0, 2.5);
    axes.set(1, 0);
    const ExtrapolationPolicy strict{ ExtrapolationMode::Strict };
    const ExtrapolationPolicy controlled{};
    require(evaluate_model(ConstantModel{ 2.5, {} }, axes, strict)->ns == 2, "even lower half");
    require(evaluate_model(ConstantModel{ 3.5, {} }, axes, strict)->ns == 4, "even upper half");
    const auto constant = ConstantModel{ 10, { { 0, { 1, 2 } } } };
    require(evaluate_model(constant, axes, controlled)->constant_assumption, "constant extrapolation is recorded");
    require(evaluate_model(constant, axes, strict).error().reason == ModelGapReason::OutOfSupport, "strict range");
    require(evaluate_model(constant, axes, { ExtrapolationMode::Controlled, 1.2 }).error().reason == ModelGapReason::RatioExceeded, "ratio ceiling");
    require(evaluate_model(ConstantModel{ 10, { { 1, { 1, 2 } } } }, axes, controlled).error().reason == ModelGapReason::ZeroAnchorViolation,
            "zero query anchor");
    require(evaluate_model(ConstantModel{ 10, { { 0, { 0, 0 } } } }, axes, controlled).error().reason == ModelGapReason::ZeroAnchorViolation,
            "zero support anchor");
    require(evaluate_model(ConstantModel{ 10, { { 2, { 0, 0 } } } }, axes, controlled).error().reason == ModelGapReason::MissingAxis,
            "absent axis differs from measured zero");

    const AffineModel affine{
        0.5,
        { { { 1, { 0, 0 } }, 1 }, { { 0, { 1, 3 } }, 2 } }
    };
    require(evaluate_model(affine, axes, strict)->ns == 6, "ordered affine terms");

    const PiecewiseAffineModel piecewise{
        0,
        { { 2, { 1, 2 }, ConstantModel{ 2, {} } }, { std::nullopt, { 3, 5 }, ConstantModel{ 5, {} } } }
    };
    require(evaluate_model(piecewise, axes, strict).error().transition_band, "strict transition band");
    require(evaluate_model(piecewise, axes, controlled)->transition_band, "controlled transition band");
    axes.set(0, 2);
    require(evaluate_model(piecewise, axes, strict)->ns == 2, "closed split boundary");
    axes.set(0, 3);
    require(evaluate_model(piecewise, axes, strict)->ns == 5, "right support boundary");

    const BoundedCurveModel curve{
        0,
        { { 1, 2 }, { 3, 5 } }
    };
    require(evaluate_model(curve, axes, strict)->ns == 5, "exact knot");
    axes.set(0, 2);
    require(evaluate_model(curve, axes, strict)->ns == 4, "curve interpolation rounds once");
    axes.set(0, 4);
    require(evaluate_model(curve, axes, controlled).error().reason == ModelGapReason::OutOfSupport, "curve never extrapolates");
    axes.set(0, -5);
    const auto negative = evaluate_model(affine, axes, { ExtrapolationMode::Controlled, 2.0 });
    require(!negative && negative.error().reason == ModelGapReason::OutOfSupport && !negative.error().ratio, "negative coordinates have no ratio");
}

void serial_composition() {
    const auto shared = Json::array({
        { { "primitive", "swiglu" },
         { "partition", { { "hardware", "test" }, { "dtype", "bf16" }, { "layout", "a" } } },
         { "form", "constant" },
         { "axis_free", true },
         { "startup_ns", 3.5 }   },
        { { "primitive", "swiglu" },
         { "partition", { { "hardware", "test" }, { "dtype", "bf16" }, { "layout", "b" } } },
         { "form", "constant" },
         { "axis_free", true },
         { "startup_ns", 0x1p62 } },
    });
    const auto library = decode_cost_library({
        { "schema_version",                                                                     2 },
        {        "domains",                                                         Json::array() },
        {  "shared_models", { { "hardware_global", shared }, { "topology_link", Json::array() } } }
    });
    const WorkCosts costs(library, "{}", {});
    const PrimitiveStep alpha{
        PrimitiveId::Swiglu,
        { std::string("test"), std::string("bf16"), std::string("a") },
        {}
    };

    const PrimitiveStep beta{
        PrimitiveId::Swiglu,
        { std::string("test"), std::string("bf16"), std::string("b") },
        {}
    };
    ExtrapolationLedger ledger;
    const auto total = costs.evaluate_descriptor(
        {
            { alpha, alpha }
    },
        {},
        ledger,
        true);
    require(total && total->ns == 8, "serial work sums individually rounded nanoseconds");
    require(std::get<std::vector<ModelRef>>(total->bindings) == std::vector<ModelRef>{ { 0 }, { 0 } }, "step model references");
    const auto overflow = costs.evaluate_descriptor(
        {
            { beta, beta }
    },
        {},
        ledger);
    require(!overflow && overflow.error().step == 1 && overflow.error().reason->reason == ModelGapReason::DurationOverflow, "checked serial accumulation");
    require(ledger.work_queries == 2 && ledger.in_support == 4, "serial ledger counts");
}

void collect_descriptor_gaps() {
    const CostLibrary library({}, {}, {}, {});
    const WorkCosts costs(library, "{}", {});
    GapCollector collector({ 42 });
    const std::optional<WorkDescriptor> body(WorkDescriptor{
        { { PrimitiveId::Swiglu, {}, { { "elements", 1 } } }, { PrimitiveId::Swiglu, {}, { { "elements", 2 } } } }
    });
    WorkFeatures features;
    std::size_t captures = 0;
    const auto record = [&](const StepGap & failure) {
        collector.record_interval(
            "{}",
            R"({"work":[{"kind":"device"}]})",
            0,
            WorkKind::Device,
            features,
            body,
            failure,
            [&] { return CostGapInfo{ failure, "site", "action", "scope", "impl", "stream", WorkKind::Device, 0, {}, 0, features, body }; },
            [&] {
                ++captures;
                return GapInvocationSummary{ "action", { "{}" }, {}, "{}" };
            });
    };
    for (int i = 0; i < 3; ++i) {
        const auto estimate = costs.evaluate_descriptor(*body, {}, collector.ledger, false, false, record);
        require(!estimate && estimate.error().step == 0, "collecting all steps preserves first-gap semantics");
        require(collector.fallback() == 42, "one fallback advances the full interval");
    }
    require(collector.unique_count() == 2 && collector.total_hits() == 6 && captures == 2, "repeat hits retain one invocation per key");
    require(collector.fallback_intervals() == 3 && collector.ledger.in_support == 0, "fallback timing is not a model evaluation");
    const auto report = gap_report_document(library, collector, {}, false);
    require(report.at("definitions").size() == 1 && report.at("gaps").size() == 2, "gap report interns shared definitions");
}

void external_work_kind() {
    CostLibrary::Domain domain;
    domain.external.emplace(CostLibrary::Domain::ExternalSite{ CanonicalJson{ "local_copy" }, WorkKind::Transfer }, 0);
    domain.models.emplace(CostLibrary::Domain::Site{ 0, 0, "", {} }, ModelRef{ 0 });
    const CostLibrary library(
        {
    },
        { { { PrimitiveId::ConfigResidual, {} }, ConstantModel{ 12, {} } } },
        {},
        { { "test", domain } });
    const WorkCosts costs(library, "test", { "interval" });
    WorkFeatures features;
    features.transport = CanonicalJson{ "local_copy" };
    ExtrapolationLedger ledger;
    const ExtrapolationPolicy strict{ ExtrapolationMode::Strict };
    for (const auto kind : { WorkKind::Transfer, WorkKind::Collective, WorkKind::Host }) {
        const auto direct = costs.external(features.transport, kind, features, strict, ledger);
        const auto interval = costs.interval(0, 0, kind, features, strict, ledger, false);
        for (const auto * estimate : { &direct, &interval }) {
            if (kind == WorkKind::Transfer) require(*estimate && (*estimate)->ns == 12, "matching external transfer");
            else require(!*estimate && !estimate->error().model, "other work kinds have no external binding");
        }
    }
}

void physical_geometry() {
    constexpr std::int64_t mib = 1'024 * 1'024;
    CoarseGraph graph;
    graph.resources.push_back({
        { ResourceKind::Stream, "compute", true },
        0,
        "stream"
    });
    auto & scope = graph.scopes.emplace_back();
    scope.info.bindings = read_scope_bindings(Json{
        { "local_implementation", { { "backend", "hccl" } } }
    });
    scope.info.work = read_scope_work(Json::object());
    scope.ports.push_back({
        "input.layout",
        Direction::Input,
        PortUse::Metadata,
        Relation::Control,
        0,
        TensorObservation{ "x", "x", 0, "torch.bfloat16", { 32 * mib }, std::vector<Expression>{} }
    });
    auto & group = scope.communication.emplace();
    group.members = { 0, 1, 2, 3, 4, 5, 6, 7 };
    group.rank = 0;
    group.operation = "all_gather";
    graph.work.push_back({ 0, 0, WorkKind::Collective, 0, 1 });
    DomainContext context;
    context.attributes.emplace("hardware", std::string("test"));
    context.topology_links.emplace(group.members, "cross_numa");

    auto descriptor = describe_work(graph, 0, context);
    require(descriptor->steps[0].features.at("input_shard_bytes") == 64 * mib, "TP8 64 MiB input shard makes 512 MiB output");
    group.operation = "reduce_scatter";
    descriptor = describe_work(graph, 0, context);
    require(descriptor->steps[0].features.at("output_shard_bytes") == 8 * mib, "TP8 64 MiB input makes 8 MiB scatter shard");
    group.operation = "all_to_all";
    auto bindings = graph_json(*scope.info.bindings);
    bindings["local_implementation"]["backend"] = "hccl_a2a";
    scope.info.bindings = read_scope_bindings(bindings);
    group.peer_rows = PeerRows{
        { 990, 8, 3, 0, 0, 0, 0, 0 },
        { 990, 9, 6, 0, 0, 0, 0, 0 }
    };
    descriptor = describe_work(graph, 0, context);
    const auto & ep = descriptor->steps[0].features;
    require(ep.at("remote_total_rows") == 26 && ep.at("peak_remote_send_rows") == 8 && ep.at("peak_remote_recv_rows") == 9 && ep.at("local_rows") == 990,
            "EP excludes self rows and retains independent send and receive peaks");
    const WorkFeatures residual(scope, WorkKind::Collective);
    require(!residual.axes.contains("collective.peer.0.send_rows"), "residual peer geometry excludes self rows");

    auto copy = std::make_shared<TensorCopy>();
    copy->direction = "device_to_device";
    copy->element_bytes = 2;
    copy->tensor = { "torch.bfloat16", { Expression(32 * mib) } };
    graph.work.push_back({ 0, 0, WorkKind::Transfer, 1, 2, copy });
    context.attributes.emplace("cache_regime", std::string("cold"));
    descriptor = describe_work(graph, 1, context);
    require(descriptor->steps[0].features.at("payload_bytes") == 64 * mib, "D2D uses one payload");
    const auto recorded = feature_document(WorkFeatures(*copy, scope, graph.resources.front()));
    require(recorded["axes"]["transfer.bytes"].is_number_integer(), "copy acquisition retains integral payload bytes");
}

void declared_primitives() {
    CoarseGraph graph;
    auto & scope = graph.scopes.emplace_back();
    scope.info.parameters = {
        { "width", 8 }
    };
    scope.info.work = read_scope_work(Json::parse(R"({
        "phase":"decode","members":[{"id":"first","context_tokens":5,"new_tokens":2},{"id":"second","context_tokens":9,"new_tokens":1}]
    })"));
    auto & work = graph.work.emplace_back(GraphWork{ 0, 0, WorkKind::Device, 0, 1 });
    DomainContext context;
    for (std::size_t i = 0; i < kPrimitiveIdNames.size(); ++i) {
        auto & step = work.primitives.emplace_back(PrimitiveStepSpec{ *parse_primitive_id(kPrimitiveIdNames[i]) });
        for (auto key : kPrimitives[i].partition_keys)
            if (key != "phase") context.attributes.emplace(key, std::string(key));
        step.features.emplace("width", Expression("width"));
    }

    auto & attention = work.primitives[static_cast<std::size_t>(PrimitiveId::PagedAttention)];
    attention.features.emplace("attention_pairs", Expression("batch.attention_pairs"));
    attention.features.emplace("query_tokens", Expression("batch.query_tokens"));
    attention.features.emplace("max_context_tokens", Expression("batch.max_context_tokens"));
    work.primitives.front().partition.emplace("hardware", std::string("explicit"));

    const auto descriptor = describe_work(graph, 0, context).value();
    require(descriptor.steps.size() == 18, "all catalog primitives retain their serial order");
    require(std::get<std::string>(descriptor.steps.front().partition.front()) == "explicit", "declared partition has priority");
    const auto & step = descriptor.steps[static_cast<std::size_t>(PrimitiveId::PagedAttention)];
    require(step.features.at("attention_pairs") == 23 && step.features.at("query_tokens") == 3 && step.features.at("max_context_tokens") == 9,
            "attention geometry comes from the admitted batch");
    require(std::ranges::find(step.partition, PartitionValue(std::string("decode"))) != step.partition.end(), "batch phase supplies the partition");
    require(std::get<std::string>(step.partition.back()) == "skew", "mixed context or query sizes select skew");
    auto & moe = work.primitives[static_cast<std::size_t>(PrimitiveId::MoeGroupedGemm)];
    moe.features.emplace("max_expert_load", Expression("expert_max_load"));
    scope.info.parameters.insert({
        {    "expert_active_count", 2 },
        {        "expert_max_load", 5 },
        { "expert_received_tokens", 9 }
    });
    auto described = describe_work(graph, 0, context).value();
    require(std::get<std::string>(described.steps[static_cast<std::size_t>(PrimitiveId::MoeGroupedGemm)].partition.back()) == "skew",
            "uneven per-expert load selects skew");

    scope.info.parameters.at("expert_received_tokens") = 10;
    scope.info.work = read_scope_work(Json::parse(R"({
        "phase":"prefill","members":[{"id":"first","context_tokens":5,"new_tokens":2},{"id":"second","context_tokens":5,"new_tokens":2}]
    })"));
    described = describe_work(graph, 0, context).value();
    const auto & uniform = described.steps[static_cast<std::size_t>(PrimitiveId::PagedAttention)].partition;
    require(std::get<std::string>(uniform.back()) == "uniform", "equal contexts and query sizes select uniform");
    require(std::ranges::find(uniform, PartitionValue(std::string("extend"))) != uniform.end(), "prefill normalizes to extend");
    require(std::get<std::string>(described.steps[static_cast<std::size_t>(PrimitiveId::MoeGroupedGemm)].partition.back()) == "uniform",
            "balanced per-expert load selects uniform");
    context.attributes.erase("dtype");
    require(!describe_work(graph, 0, context), "missing partition yields no declared estimate");
}

void native_p2p() {
    CoarseGraph graph;
    auto & scope = graph.scopes.emplace_back();
    scope.info.bindings = read_scope_bindings(Json{
        { "local_implementation", { { "backend", "p2p" } } }
    });
    auto & group = scope.communication.emplace();
    group.members = { 5, 3 };
    group.operation = "send";
    auto & port = scope.ports.emplace_back(GraphPort{
        "payload",
        Direction::Input,
        PortUse::Data,
        Relation::Data,
        0,
        TensorObservation{ "x", "x", 0, "torch.bfloat16", { 8, 4 }, {} }
    });

    auto & work = graph.work.emplace_back(GraphWork{ 0, 0, WorkKind::Communication, 0, 1 });
    DomainContext context{
        { { "hardware", std::string("test") }, { "link_class", std::string("fallback") } },
        { { { 3, 5 }, "direct" } }
    };
    auto step = describe_work(graph, 0, context)->steps.front();
    require(step.primitive == PrimitiveId::P2pTransfer && step.features.at("payload_bytes") == 64, "send charges one normalized payload");
    require(step.partition == ScopePartition{ std::string("test"), std::string("direct"), std::string("bfloat16") }, "sorted members select topology");

    port.direction = Direction::Output;
    group.operation = "recv";
    work.kind = WorkKind::Collective;
    context.topology_links.clear();
    step = describe_work(graph, 0, context)->steps.front();
    require(step.features.at("payload_bytes") == 64 && std::get<std::string>(step.partition[1]) == "fallback", "receive reads its output and fallback link");

    port.tensor->shape = { std::numeric_limits<std::int64_t>::max(), 4 };
    try {
        static_cast<void>(describe_work(graph, 0, context));
    }
    catch (const std::overflow_error &) {
        return;
    }
    throw std::runtime_error("oversized P2P payload accepted");
}

void native_all_to_all() {
    CoarseGraph graph;
    auto & scope = graph.scopes.emplace_back();
    scope.info.bindings = read_scope_bindings(Json{
        { "local_implementation", { { "backend", "hccl_a2a" } } }
    });
    auto & group = scope.communication.emplace();
    group.members = { 0, 1 };
    group.operation = "all_to_all_single";
    group.peer_rows = PeerRows{
        { 16, 3 },
        { 16, 7 }
    };
    scope.ports.push_back({
        "input.layout",
        Direction::Input,
        PortUse::Metadata,
        Relation::Data,
        0,
        TensorObservation{ "x", "x", 0, "torch.bfloat16", { 19, 128 }, {} }
    });
    graph.work.emplace_back(GraphWork{ 0, 0, WorkKind::Collective, 0, 1 });
    const DomainContext context{ { { "hardware", std::string("test") } }, { { { 0, 1 }, "same_numa" } } };
    const auto descriptor = describe_work(graph, 0, context).value();
    const auto & step = descriptor.steps.front();
    require(step.primitive == PrimitiveId::EpAlltoall, "native all_to_all_single uses the HCCL EP primitive");
    require(step.features.at("remote_total_rows") == 10 && step.features.at("local_rows") == 16,
            "native EP features exclude self traffic from the remote payload");
}

void external_and_numeric_input() {
    const auto models = decode_cost_library(Json::parse(R"({
        "schema_version":2,"domains":[],
        "shared_models":{"hardware_global":[{
             "primitive":"swiglu","partition":{"hardware":"test","dtype":"bf16","layout":2},
             "form":"constant","axis_free":true,"startup_ns":9
        }],"topology_link":[]}
    })"));
    Json points = Json::array();
    for (const Json & coordinate : { Json(2.0), Json(0x1p63), Json(true) }) {
        points.push_back({
            { "steps",
             { { { "primitive", "swiglu" },
                  { "features", Json::object() },
                  { "partition", { { "hardware", "test" }, { "dtype", "bf16" }, { "layout", coordinate } } } } } }
        });
    }
    const auto estimates = evaluate_points(Json::array({ { { "points", points } } }), models, {}, false).at("groups").at(0);
    require(estimates[0]["status"] == "covered" && estimates[0]["service_ns"] == 9, "integral partition float equals integer");
    require(estimates[1]["status"] == "unseen_work", "2^63 stays outside the signed integer partition");
    require(estimates[2]["status"] == "unseen_work", "boolean partition is distinct from numeric partitions");

    const auto contradictory = Json::parse(R"([{
        "definitions":[{"external":{"operation":"notify"},"work":[{"kind":"transfer"}]}],
        "points":[[0,0,{"phase":"","axes":{},"transport":{"operation":"different"}}]]
    }])");
    try {
        evaluate_points(contradictory, models, {}, false);
    }
    catch (const std::invalid_argument & error) {
        require(std::string_view(error.what()) == "external cost point transport disagrees with its definition", "external identity diagnostic");
        return;
    }
    throw std::runtime_error("external point accepted contradictory transport");
}
} // namespace

int main() {
    try {
        forms_and_policy();
        serial_composition();
        collect_descriptor_gaps();
        external_work_kind();
        physical_geometry();
        declared_primitives();
        native_p2p();
        native_all_to_all();
        external_and_numeric_input();
    }
    catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
