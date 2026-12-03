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

void external_work_kind() {
    CostLibrary::Domain domain;
    domain.external.emplace(CostLibrary::Domain::ExternalSite{ "local_copy", WorkKind::Transfer }, 0);
    domain.models.emplace(CostLibrary::Domain::Site{ 0, 0, "", "" }, ModelRef{ 0 });
    const CostLibrary library({}, { { { PrimitiveId::ConfigResidual, {} }, ConstantModel{ 12, {} } } }, {}, { { "test", domain } });
    const WorkCosts costs(library, "test", { "interval" });
    WorkFeatures features;
    features.transport = "local_copy";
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
    scope.info.bindings = std::make_shared<const Json>(Json{
        { "local_implementation", { { "backend", "sglang.srt.distributed.device_communicators.npu_communicator.NpuCommunicator" } } }
    });
    scope.info.work = std::make_shared<const Json>(Json::object());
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
    auto bindings = *scope.info.bindings;
    bindings["local_implementation"]["backend"] = "hccl_a2a";
    scope.info.bindings = std::make_shared<const Json>(std::move(bindings));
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
    copy->tensor = { "torch.bfloat16", { Expression::read(32 * mib) } };
    graph.work.push_back({ 0, 0, WorkKind::Transfer, 1, 2, copy });
    context.attributes.emplace("cache_regime", std::string("cold"));
    descriptor = describe_work(graph, 1, context);
    require(descriptor->steps[0].features.at("payload_bytes") == 64 * mib, "D2D uses one payload");
    const auto recorded = feature_document(WorkFeatures(*copy, scope, graph.resources.front()));
    require(recorded["axes"]["transfer.bytes"].is_number_integer(), "copy acquisition retains integral payload bytes");
}

} // namespace

int main() {
    try {
        forms_and_policy();
        serial_composition();
        external_work_kind();
        physical_geometry();
    }
    catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
