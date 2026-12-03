#include "core/performance/performance_io.hpp"
#include "core/serving/service_times.hpp"
#include "core/templates/template_io.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <ranges>
#include <set>
#include <type_traits>
#include <utility>

#include "core/contracts/json_io.hpp"
#include "core/contracts/serving.hpp"
#include "core/graph/graph_io.hpp"
#include "core/graph/types.hpp"
#include "core/templates/library.hpp"

namespace prologue {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(CollectiveOperand, dtype, dimensions, elements_axis)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(LocalCopyTransport, caller, implementation, direction, resource)

namespace {

using Json = nlohmann::json;

SupportRange decode_support(const Json & value) {
    const auto [lo, hi] = value.get<std::array<double, 2>>();
    return { lo, hi };
}

Json encode_range(SupportRange support) { return { support.lo, support.hi }; }

PartitionKey partition_key(PrimitiveId primitive, const Json & partition) {
    const auto keys = kPrimitives[static_cast<std::size_t>(primitive)].partition_keys;
    PartitionKey key{ primitive, {} };
    for (const auto name : keys) key.values.push_back(read_partition_value(partition.at(name)));
    return key;
}

Json partition_document(PrimitiveId primitive, const ScopePartition & partition) {
    const auto keys = kPrimitives[static_cast<std::size_t>(primitive)].partition_keys;
    auto result = Json::object();
    for (std::size_t i = 0; i < partition.size(); ++i) result[keys[i]] = std::visit([](const auto & value) { return Json(value); }, partition[i]);
    return result;
}

PrimitiveId primitive_id(const Json & source) { return read_primitive_id(source.at("primitive").get<std::string>()); }

ModelForm model_form(const Json & source) {
    const auto & name = source.at("form").get_ref<const std::string &>();
    const auto found = std::ranges::find(kModelFormNames, name);
    if (found == kModelFormNames.end()) throw std::invalid_argument("unknown performance catalog value: " + name);
    return static_cast<ModelForm>(found - kModelFormNames.begin());
}

ConstantModel constant(AxisTable & axes, const Json & source) {
    ConstantModel model{ source.at("startup_ns").get<double>(), {} };
    if (!source.value("axis_free", false))
        for (const auto & [name, bounds] : source.at("observed_support").items())
            model.observed_support.push_back({ axes.intern(name), decode_support(bounds) });
    return model;
}

AffineModel affine(AxisTable & axes, const Json & source) {
    AffineModel model{ source.at("startup_ns").get<double>(), {} };
    for (const auto & row : source.at("terms")) {
        model.terms.push_back({
            { axes.intern(row.at("axis").get_ref<const std::string &>()), decode_support(row.at("support")) },
            row.at("rate").get<double>()
        });
    }
    return model;
}

ServiceModel decode_model(AxisTable & axes, const Json & source) {
    switch (model_form(source)) {
    case ModelForm::Constant:
        return constant(axes, source);
    case ModelForm::Affine:
        return affine(axes, source);
    case ModelForm::PiecewiseAffine: {
        PiecewiseAffineModel model{ axes.intern(source.at("regime_axis").get_ref<const std::string &>()), {} };
        const auto & segments = source.at("segments").get_ref<const Json::array_t &>();
        for (const auto & row : segments) {
            const auto & boundary = row.at("max_value");
            const auto limit = &row == &segments.back() ? std::nullopt : std::optional(boundary.get<double>());
            const auto & body = row.at("body");
            auto segment = body.at("form") == "constant" ? SegmentBody{ constant(axes, body) } : SegmentBody{ affine(axes, body) };
            model.segments.push_back({ limit, decode_support(row.at("regime_support")), std::move(segment) });
        }
        return model;
    }
    case ModelForm::BoundedCurve: {
        BoundedCurveModel model{ axes.intern(source.at("axis").get_ref<const std::string &>()), {} };
        for (const auto & row : source.at("knots")) {
            const Knot knot{ row[0].get<double>(), read_nonnegative_integer(row[1], "curve knot service ns") };
            model.knots.push_back(knot);
        }
        return model;
    }
    }
    std::unreachable();
}

NamedFeatures read_axes(const Json & source) {
    NamedFeatures result;
    for (const auto & [name, value] : source.get_ref<const Json::object_t &>()) result.emplace(name, value.get<double>());
    return result;
}

WorkDescriptor read_descriptor(const Json & rows) {
    WorkDescriptor result;
    for (const auto & row : rows) {
        const auto primitive = primitive_id(row);
        auto key = partition_key(primitive, row.at("partition"));
        result.steps.push_back({ primitive, std::move(key.values), read_axes(row.at("features")) });
    }
    return result;
}

Json descriptor_document(const WorkDescriptor & descriptor) {
    return json_array(descriptor.steps, [](const auto & step) -> Json {
        return {
            { "primitive", kPrimitiveIdNames[static_cast<std::size_t>(step.primitive)] },
            { "partition", partition_document(step.primitive, step.partition) },
            { "features", step.features }
        };
    });
}

std::string_view reason_name(ModelGapReason reason) {
    switch (reason) {
    case ModelGapReason::MissingAxis:
        return "missing_axis";
    case ModelGapReason::OutOfSupport:
        return "out_of_support";
    case ModelGapReason::ZeroAnchorViolation:
        return "zero_anchor_violation";
    case ModelGapReason::RatioExceeded:
        return "ratio_exceeded";
    case ModelGapReason::DurationOverflow:
        return "duration_overflow";
    }
    std::unreachable();
}

Json step_gap(const CostLibrary & library, const StepGap & failure) {
    Json details{
        { "step", failure.step },
        { "primitive", kPrimitiveIdNames[static_cast<std::size_t>(failure.primitive)] },
        { "partition", partition_document(failure.primitive, failure.partition) }
    };
    if (failure.model) details["model_ref"] = failure.model->index;
    if (!failure.reason) return details;
    const auto & reason = *failure.reason;
    details["reason"] = reason_name(reason.reason);
    if (reason.support) {
        details["axis"] = library.axes().name(reason.support->axis);
        details["observed_range"] = encode_range(reason.support->range);
    }
    if (reason.query) details["coordinate"] = *reason.query;
    if (reason.ratio && std::isfinite(*reason.ratio)) details["ratio"] = *reason.ratio;
    if (reason.transition_band) details["transition_band"] = true;
    return details;
}

Json sample_bounds(const CostLibrary & library, const StepGap & gap, const NamedFeatures & features) {
    auto bounds = Json::object();
    if (!gap.model) return bounds;
    const auto put = [&](AxisIndex axis, SupportRange support) { bounds[library.axes().name(axis)] = encode_range(support); };
    const auto body = Overloaded{ [&](const ConstantModel & model) {
                                     for (const auto & axis : model.observed_support) put(axis.axis, axis.range);
                                 },
                                  [&](const AffineModel & model) {
                                      for (const auto & term : model.terms) put(term.support.axis, term.support.range);
                                  } };
    std::visit(Overloaded{ body,
                           [&](const BoundedCurveModel & model) { put(model.axis, { model.knots.front().x, model.knots.back().x }); },
                           [&](const PiecewiseAffineModel & model) {
                               const auto value = features.find(library.axes().name(model.regime_axis));
                               if (value == features.end()) {
                                   put(model.regime_axis, { model.segments.front().regime_support.lo, model.segments.back().regime_support.hi });
                                   return;
                               }
                               const auto segment =
                                   std::ranges::find_if(model.segments, [&](const Segment & row) { return !row.max_value || value->second <= *row.max_value; });
                               std::visit(body, segment->body);
                               put(model.regime_axis, segment->regime_support);
                           } },
               library[*gap.model].model);
    return bounds;
}

std::string_view gap_status(const StepGap & gap) { return gap.model ? "outside_sample_ranges" : "unseen_work"; }
} // namespace

TransportIdentity transport_identity(Json value) {
    if (value.is_null()) return {};
    if (auto axes = value.find("row_axes"); axes != value.end()) {
        const auto prefix = "collective.peer." + std::to_string(read_nonnegative_integer(value.at("rank"), "peer rank")) + ".";
        auto & names = axes->get_ref<Json::array_t &>();
        std::erase_if(names, [&](const Json & axis) { return axis.get_ref<const std::string &>().starts_with(prefix); });
    }
    const auto operation = value.value("operation", "");
    if (operation == "local_copy" && value.size() == 5 && value.contains("caller") && value.contains("implementation") && value.contains("direction")
        && value.contains("resource")) {
        return value.get<LocalCopyTransport>();
    }

    if (value.contains("ports") && value.contains("implementation") && value.contains("members") && value.contains("required") && value.contains("rank")
        && value.size() == 6U + value.contains("local_implementation") + value.contains("row_axes")) {
        CollectiveTransport identity{ operation,
                                      value.at("members").get<std::vector<std::int64_t>>(),
                                      value.at("required").get<std::vector<std::int64_t>>(),
                                      read_integer(value.at("rank"), "rank"),
                                      value.at("implementation").get<std::string>() };
        value.at("ports").get_to(identity.ports);
        if (const auto local = value.find("local_implementation"); local != value.end()) identity.local_implementation = canonical_json(*local);
        if (value.contains("row_axes")) identity.row_axes = value.at("row_axes").get<std::vector<std::string>>();
        return identity;
    }
    if (value.contains("operation") && value.size() == 1) return ExternalService{ operation };
    if (value.contains("operation") && value.size() == 5 && value.contains("channel") && value.contains("source") && value.contains("target")
        && value.contains("dtype")) {
        return ExternalService{
            operation,
            ExternalService::CpuRoute{ canonical_json(value.at("channel")),
                                      read_integer(value.at("source"), "source"),
                                      read_integer(value.at("target"), "target"),
                                      value.at("dtype").get<std::string>() }
        };
    }
    return canonical_json(value);
}

namespace {

Json external_service_document(const ExternalService & identity) {
    Json result{
        { "operation", identity.operation }
    };
    if (identity.cpu) {
        const auto & route = *identity.cpu;
        result.update({
            { "channel", parse_json(route.channel.raw) },
            {  "source",                  route.source },
            {  "target",                  route.target },
            {   "dtype",                   route.dtype }
        });
    }
    return result;
}

Json transport_document(const TransportIdentity & transport) {
    return std::visit(Overloaded{
                          [](std::monostate) -> Json { return nullptr; },
                          [](const CanonicalJson & value) { return Json::parse(value.raw); },
                          [](const ExternalService & value) { return external_service_document(value); },
                          [](const LocalCopyTransport & copy) {
                              Json identity = copy;
                              identity["operation"] = "local_copy";
                              return identity;
                          },
                          [](const CollectiveTransport & collective) {
                              Json identity{
                                  {      "operation",      collective.operation },
                                  {        "members",        collective.members },
                                  {       "required",       collective.required },
                                  {           "rank",           collective.rank },
                                  { "implementation", collective.implementation },
                                  {          "ports",          collective.ports }
                              };

                              if (!collective.local_implementation.empty()) identity["local_implementation"] = Json::parse(collective.local_implementation.raw);
                              if (collective.row_axes) identity["row_axes"] = *collective.row_axes;
                              return identity;
                          },
                      },
                      transport);
}
} // namespace

CostLibrary decode_cost_library(const Json & asset) {
    if (read_integer(asset.at("schema_version"), "cost schema version") != kPerformanceSchemaVersion)
        throw std::invalid_argument("unsupported cost schema version");
    AxisTable axes;
    std::vector<CostBinding> models;
    std::array<CostLibrary::Registry, kShareTierNames.size()> routes;
    CostLibrary::Domains domains;

    const auto append = [&](const Json & source, ShareTier tier, bool routed) {
        auto key = partition_key(primitive_id(source), source.at("partition"));
        const ModelRef ref{ models.size() };
        if (routed) routes[static_cast<std::size_t>(tier)].emplace(key, ref);
        auto model = decode_model(axes, source);
        models.push_back({ std::move(key), std::move(model) });
        return ref;
    };

    const auto & shared = asset.at("shared_models");
    for (const auto tier : { ShareTier::HardwareGlobal, ShareTier::TopologyLink }) {
        for (const auto & source : shared.at(kShareTierNames[static_cast<std::size_t>(tier)])) append(source, tier, true);
    }
    for (const auto & source : asset.at("domains")) {
        const auto & identity = source.at("domain");
        auto [domain, inserted] = domains.try_emplace(canonical_json(identity).raw);
        auto & table = domain->second;
        const auto & definitions = source.at("definitions");
        for (std::size_t i = 0; i < definitions.size(); ++i) {
            const auto & definition = definitions[i];
            table.definitions.emplace(definition.dump(), i);
            if (const auto external = definition.find("external"); external != definition.end()) {
                const auto kind = work_kind(definition.at("work").at(0).at("kind").get<std::string>());
                table.external.emplace(CostLibrary::Domain::ExternalSite{ transport_identity(*external), kind }, i);
            }
        }

        for (const auto & model : source.at("models")) {
            const auto definition = model.find("definition");
            const auto ref = append(model, ShareTier::ConfigPrivate, definition == model.end());
            if (definition == model.end()) continue;
            const auto ordinal = static_cast<std::size_t>(read_nonnegative_integer(*definition, "model definition"));
            const auto interval = static_cast<std::size_t>(read_nonnegative_integer(model.at("interval"), "model interval"));
            const auto phase = model.at("phase").get<std::string>();
            const auto transport = transport_identity(model.value("transport", Json()));
            table.models.emplace(CostLibrary::Domain::Site{ ordinal, interval, phase, transport }, ref);
        }
    }
    return CostLibrary(std::move(axes), std::move(models), std::move(routes), std::move(domains));
}

CostLibrary read_cost_library(const std::filesystem::path & path) { return decode_cost_library(read_json(path)); }

DomainContext read_domain_context(const std::filesystem::path & path) {
    DomainContext context;
    if (path.empty()) return context;
    const auto document = read_json(path);
    if (!document.is_object()) throw std::invalid_argument("topology context requires an object");
    if (const auto attributes = document.find("attributes"); attributes != document.end()) {
        for (const auto & [name, value] : attributes->get_ref<const Json::object_t &>()) context.attributes.emplace(name, read_partition_value(value));
    }
    if (const auto links = document.find("topology_links"); links != document.end()) {
        for (const auto & link : *links) {
            auto members = link.at("members").get<std::vector<std::int64_t>>();
            std::ranges::sort(members);
            if (!context.topology_links.emplace(std::move(members), link.at("topology_link").get<std::string>()).second)
                throw std::invalid_argument("duplicate topology link");
        }
    }
    if (document.contains("annotations")) throw std::invalid_argument("topology context cannot contain graph-local annotations");
    return context;
}

ExtrapolationPolicy extrapolation_policy(std::string_view mode, std::string_view ratio, ExtrapolationMode default_mode) {
    ExtrapolationPolicy policy{ default_mode };
    if (mode == "strict") policy.mode = ExtrapolationMode::Strict;
    else if (mode == "controlled") policy.mode = ExtrapolationMode::Controlled;
    else if (!mode.empty()) throw std::invalid_argument("extrapolation must be strict or controlled");
    if (!ratio.empty()) {
        double value = 0;
        const auto end = ratio.data() + ratio.size();
        const auto [next, error] = std::from_chars(ratio.data(), end, value);
        if (error != std::errc{} || next != end || !std::isfinite(value) || value < 1)
            throw std::invalid_argument("max extrapolation ratio must be finite and at least one");
        policy.max_ratio = value;
    }
    return policy;
}

Json feature_document(const WorkFeatures & features, const std::optional<WorkDescriptor> & descriptor) {
    Json result{
        { "phase", features.phase },
        {  "axes",  features.axes }
    };
    if (features.copy_bytes) result["axes"]["transfer.bytes"] = *features.copy_bytes;
    if (!std::holds_alternative<std::monostate>(features.transport)) result["transport"] = transport_document(features.transport);
    if (descriptor) result["steps"] = descriptor_document(*descriptor);
    return result;
}

Json bindings_document(const ModelBindings & bindings) {
    return std::visit(Overloaded{
                          [](std::monostate) -> Json { return nullptr; },
                          [](ModelRef ref) -> Json { return ref.index; },
                          [](const std::vector<ModelRef> & refs) {
                              auto result = Json::array();
                              for (const auto ref : refs) result.push_back(ref.index);
                              return result;
                          },
                      },
                      bindings);
}

Json ledger_document(const CostLibrary & library, const ExtrapolationLedger & ledger) {
    auto details = Json::array();
    for (const auto & [identity, summary] : ledger.axes) {
        const auto & [ref, axis, support] = identity;
        const auto & key = library[ref].key;
        details.push_back({
            { "model_ref", ref.index },
            { "primitive", kPrimitiveIdNames[static_cast<std::size_t>(key.primitive)] },
            { "partition", partition_document(key.primitive, key.values) },
            { "axis", library.axes().name(axis) },
            { "observed_range", encode_range(support) },
            { "queried_range", encode_range(summary.query) },
            { "max_ratio", summary.max_ratio },
            { "count", summary.count }
        });
    }
    return {
        {            "work_queries",ledger.work_queries                                    },
        {        "step_evaluations",
         { { "in_support", ledger.in_support },
         { "extrapolated", ledger.extrapolated },
         { "constant_extrapolated", ledger.constant_extrapolated },
         { "transition_band", ledger.transition_band } }   },
        { "max_extrapolation_ratio",       ledger.max_ratio },
        {                    "axes",     std::move(details) }
    };
}

namespace {

Json gap_fields(const CostLibrary & library, const CostGapInfo & gap, const StepGap & failure, Json features) {
    const auto & axes = gap.descriptor ? gap.descriptor->steps[gap.failure.step].features : gap.features.axes;
    return {
        { "site", gap.site },
        { "action_site", gap.action_site },
        { "scope", gap.scope },
        { "implementation", gap.implementation },
        { "resource", gap.resource },
        { "work", work_name(gap.kind) },
        { "interval", gap.interval },
        { "features", std::move(features) },
        { "status", gap_status(failure) },
        { "sample_bounds", sample_bounds(library, failure, axes) },
        { "failure", step_gap(library, failure) }
    };
}

Json invocation_document(const GapInvocationSummary & invocation);

} // namespace

Json gap_document(const CostLibrary & library, std::string_view domain, const CostGapInfo & gap) {
    auto result = gap_fields(library, gap, gap.failure, feature_document(gap.features, gap.descriptor));
    result["definition"] = Json::parse(gap.definition);
    result["domain"] = Json::parse(domain);
    return result;
}

Json gap_report_document(const CostLibrary & library, const GapCollector & collector, ExtrapolationPolicy policy, bool truncated) {
    auto domains = Json::array();
    for (const auto domain : collector.domains()) domains.push_back(Json::parse(domain));
    auto definitions = Json::array();
    for (const auto & definition : collector.definitions()) {
        auto body = Json::parse(definition.identity);
        if (definition.external)
            body = {
                { "external",                                     std::move(body) },
                {     "work", { { { "kind", work_name(*definition.external) } } } }
            };
        definitions.push_back(std::move(body));
    }
    auto gaps = Json::array();
    for (const auto & row : collector.gaps()) {
        const auto & gap = row.detail;
        auto failure = gap.failure;
        auto features = feature_document(gap.features, gap.descriptor);
        if (gap.descriptor && (!failure.reason || failure.reason->reason != ModelGapReason::DurationOverflow)) {
            // Rechecking this row evaluates the reported failing step even if an earlier step also failed.
            features["steps"] = descriptor_document(WorkDescriptor{ { gap.descriptor->steps[failure.step] } });
            failure.step = 0;
        }

        auto record = gap_fields(library, gap, failure, std::move(features));
        record["domain_index"] = row.domain;
        record["definition_index"] = row.definition;
        record["count"] = row.count;
        if (row.invocation) record["invocation"] = invocation_document(*row.invocation);
        gaps.push_back(std::move(record));
    }

    auto tiers = Json::object();
    for (std::size_t i = 0; i < kShareTierNames.size(); ++i) tiers[kShareTierNames[i]] = collector.by_tier()[i];
    Json result{
        { "schema_version", 1 },
        { "status",
         truncated                  ? "truncated"
          : collector.unique_count() ? "gaps_found"
                                     : "complete" },
        { "scope",
         "All cost gaps visited on the single control trajectory driven by this fallback and extrapolation policy. "
          "A different fallback can cross arrival or polling boundaries and change the trajectory. "
          "Fallback durations are placeholders and supply neither a performance prediction nor extrapolation support." },
        { "gap_fallback_ns", collector.config().fallback_ns },
        { "extrapolation_policy",
         { { "mode", policy.mode == ExtrapolationMode::Strict ? "strict" : "controlled" },
            { "max_ratio", policy.max_ratio ? Json(*policy.max_ratio) : Json() } } },
        { "total_work_queries", collector.ledger.work_queries },
        { "fallback_work_intervals", collector.fallback_intervals() },
        { "total_gap_hits", collector.total_hits() },
        { "unique_gaps", collector.unique_count() },
        { "by_tier", std::move(tiers) },
        { "domains", std::move(domains) },
        { "definitions", std::move(definitions) },
        { "gaps", std::move(gaps) },
        { "extrapolation", ledger_document(library, collector.ledger) }
    };
    if (truncated) result["truncated_by"] = "template_gap";
    return result;
}

namespace {

Json invocation_document(const GapInvocationSummary & invocation) {
    auto call = Json::object();
    const auto work = invocation.work_context_json.empty() ? Json::object() : parse_json(invocation.work_context_json);
    for (const auto key : { "members", "context", "callers", "continuation", "preparation", "observation_context" }) {
        if (work.contains(key)) call[key] = work.at(key);
    }
    call["action"] = invocation.action;
    call["condition"] = parse_json(invocation.condition.raw);
    call["parameters"] = invocation.parameters;
    return call;
}
} // namespace

CanonicalJson external_service_key(const ExternalService & identity) { return canonical_json(external_service_document(identity)); }

Json serving_cost_gap_document(const CostLibrary & library, const CostGapInfo & gap) {
    auto result = gap_document(library, gap.domain, gap);
    result["extrapolation"] = ledger_document(library, gap.extrapolation);
    result["invocation"] = invocation_document(*gap.invocation);
    return result;
}

Json serving_cost_gap_document(const CostLibrary & library, const ExternalGapInfo & gap) {
    return {
        { "site", gap.identity.operation },
        { "work", work_name(gap.kind) },
        { "status", gap_status(gap.failure) },
        { "domain", Json::parse(gap.domain) },
        { "definition", { { "external", external_service_document(gap.identity) }, { "work", { { { "kind", work_name(gap.kind) } } } } } },
        { "interval", 0 },
        { "features", feature_document(gap.features) },
        { "sample_bounds", sample_bounds(library, gap.failure, gap.features.axes) },
        { "failure", step_gap(library, gap.failure) }
    };
}

Json evaluate_points(const Json & input, const CostLibrary & library, ExtrapolationPolicy policy, bool bindings) {
    ExtrapolationLedger ledger;
    auto groups = Json::array();
    for (const auto & group : input) {
        const auto domain = canonical_json(group.value("domain", Json::object())).raw;
        const auto definitions = group.value("definitions", Json::array());
        std::vector<std::string> keys;
        for (const auto & definition : definitions) keys.push_back(definition.dump());
        const WorkCosts costs(library, domain, std::move(keys));
        auto rows = Json::array();
        for (const auto & point : group.at("points")) {
            const auto evaluate = [&]() -> CostEstimate {
                if (point.is_object()) return costs.evaluate_descriptor(read_descriptor(point.at("steps")), policy, ledger, bindings, true);
                const auto definition = static_cast<std::size_t>(read_nonnegative_integer(point[0], "point definition"));
                const auto interval = static_cast<std::size_t>(read_nonnegative_integer(point[1], "point interval"));
                const auto & declared = definitions.at(definition);
                const auto kind = work_kind(declared.at("work").at(interval).at("kind").get<std::string>());
                const auto & value = point[2];
                if (const auto steps = value.find("steps"); steps != value.end())
                    return costs.evaluate_descriptor(read_descriptor(*steps), policy, ledger, bindings, true);
                WorkFeatures features;
                features.phase = value.at("phase").get<std::string>();
                features.axes = read_axes(value.at("axes"));
                features.transport = transport_identity(value.value("transport", Json()));
                if (const auto external = declared.find("external"); external != declared.end()) {
                    const auto identity = transport_identity(*external);
                    if (!std::holds_alternative<std::monostate>(features.transport) && features.transport != identity)
                        throw std::invalid_argument("external cost point transport disagrees with its definition");
                    return costs.external(identity, kind, features, policy, ledger, bindings, true);
                }

                return costs.interval(definition, interval, kind, features, policy, ledger, bindings, true);
            };
            const auto result = evaluate();
            if (!result) {
                rows.push_back({
                    { "status", gap_status(result.error()) },
                    { "service_ns", nullptr },
                    { "failure", step_gap(library, result.error()) }
                });
                continue;
            }
            Json row{
                {     "status", result->extrapolated ? "extrapolated" : "covered" },
                { "service_ns",                                        result->ns }
            };
            if (bindings) row["model_bindings"] = bindings_document(result->bindings);
            if (result->extrapolated) {
                row["constant_assumption"] = result->constant_assumption;
                row["transition_band"] = result->transition_band;
                row["max_extrapolation_ratio"] = result->max_ratio;
                auto & details = row["axes"] = Json::array();
                for (const auto & [ref, axis] : result->axes)
                    details.push_back({
                        {      "model_ref",                              ref.index },
                        {           "axis", library.axes().name(axis.support.axis) },
                        { "observed_range",       encode_range(axis.support.range) },
                        {     "coordinate",                             axis.query },
                        {          "ratio",                             axis.ratio }
                    });
            }

            rows.push_back(std::move(row));
        }
        groups.push_back(std::move(rows));
    }
    return {
        { "groups", std::move(groups) },
        { "extrapolation", ledger_document(library, ledger) }
    };
}
} // namespace prologue
