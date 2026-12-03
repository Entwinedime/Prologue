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
#include "core/graph/types.hpp"
#include "core/templates/library.hpp"

namespace prologue {
namespace {

using Json = nlohmann::json;

template <class Enum, std::size_t N> Enum decode_enum(const std::array<std::string_view, N> & names, const std::string & name) {
    const auto found = std::ranges::find(names, name);
    if (found == names.end()) throw std::invalid_argument("unknown performance catalog value: " + name);
    return static_cast<Enum>(found - names.begin());
}

double number(const Json & value) {
    if (!value.is_number()) throw std::invalid_argument("cost model requires numeric data");
    const auto result = value.get<double>();
    if (!std::isfinite(result) || result < 0) throw std::invalid_argument("cost model requires finite nonnegative values");
    return result;
}

const Json::array_t & list(const Json & value) { return value.get_ref<const Json::array_t &>(); }

SupportRange range(const Json & value) {
    if (list(value).size() != 2) throw std::invalid_argument("cost support requires two endpoints");
    const SupportRange support{ number(value[0]), number(value[1]) };
    if (support.lo > support.hi) throw std::invalid_argument("cost support endpoints are reversed");
    return support;
}

Json encode_range(SupportRange support) { return { support.lo, support.hi }; }


PartitionValue partition_value(const Json & value) {
    if (value.is_string()) return value.get<std::string>();
    if (value.is_boolean()) return value.get<bool>();
    if (value.is_number_integer()) return read_integer(value, "partition value");
    if (value.is_number_float()) {
        const auto result = value.get<double>();
        if (std::isfinite(result)) {
            if (std::trunc(result) == result && result >= -0x1p63 && result < 0x1p63) return static_cast<std::int64_t>(result);
            return result;
        }
    }
    throw std::invalid_argument("partition values must be strings, numbers or booleans");
}

PartitionKey partition_key(PrimitiveId primitive, const Json & partition) {
    const auto keys = kPrimitives[static_cast<std::size_t>(primitive)].partition_keys;
    if (!partition.is_object() || partition.size() != keys.size()) throw std::invalid_argument("invalid primitive partition shape");
    PartitionKey key{ primitive, {} };
    for (const auto name : keys) key.values.push_back(partition_value(partition.at(name)));
    return key;
}

Json partition_document(PrimitiveId primitive, const ScopePartition & partition) {
    const auto keys = kPrimitives[static_cast<std::size_t>(primitive)].partition_keys;
    auto result = Json::object();
    for (std::size_t i = 0; i < partition.size(); ++i) result[keys[i]] = std::visit([](const auto & value) { return Json(value); }, partition[i]);
    return result;
}

PrimitiveId primitive_id(const Json & source) { return decode_enum<PrimitiveId>(kPrimitiveIdNames, source.at("primitive").get<std::string>()); }

ModelForm model_form(const Json & source) { return decode_enum<ModelForm>(kModelFormNames, source.at("form").get<std::string>()); }

ConstantModel constant(AxisTable & axes, const Json & source) {
    ConstantModel model{ number(source.at("startup_ns")), {} };
    if (!service_ns(model.startup_ns)) throw std::invalid_argument("invalid constant duration");
    const auto support = source.find("observed_support");
    if (source.value("axis_free", false)) {
        if (support != source.end()) throw std::invalid_argument("axis-free constant cannot declare observed support");
    }
    else {
        if (support == source.end()) throw std::invalid_argument("constant requires axis-free or observed support");
        for (const auto & [name, bounds] : support->get_ref<const Json::object_t &>()) model.observed_support.push_back({ axes.intern(name), range(bounds) });
        if (model.observed_support.empty()) throw std::invalid_argument("constant requires nonempty observed support");
    }
    return model;
}

AffineModel affine(AxisTable & axes, const Json & source) {
    AffineModel model{ number(source.at("startup_ns")), {} };
    std::set<AxisIndex> used;
    auto maximum = model.startup_ns;
    for (const auto & row : list(source.at("terms"))) {
        const auto axis = axes.intern(row.at("axis").get_ref<const std::string &>());
        const auto support = range(row.at("support"));
        const auto rate = number(row.at("rate"));
        if (rate == 0 || !used.insert(axis).second) throw std::invalid_argument("affine terms require distinct axes and positive rates");
        model.terms.push_back({
            { axis, support },
            rate
        });
        maximum += support.hi * rate;
    }
    if (model.terms.empty() || !service_ns(maximum)) throw std::invalid_argument("invalid affine service duration");
    return model;
}

SegmentBody segment_body(AxisTable & axes, const Json & source) {
    switch (model_form(source)) {
    case ModelForm::Constant:
        return constant(axes, source);
    case ModelForm::Affine:
        return affine(axes, source);
    case ModelForm::PiecewiseAffine:
    case ModelForm::BoundedCurve:
        throw std::invalid_argument("invalid service segment body");
    }
    std::unreachable();
}

ServiceModel decode_model(AxisTable & axes, const Json & source) {
    switch (model_form(source)) {
    case ModelForm::Constant:
        return constant(axes, source);
    case ModelForm::Affine:
        return affine(axes, source);
    case ModelForm::PiecewiseAffine: {
        PiecewiseAffineModel model{ axes.intern(source.at("regime_axis").get_ref<const std::string &>()), {} };
        const auto & segments = list(source.at("segments"));
        for (const auto & row : segments) {
            const auto & boundary = row.at("max_value");
            const auto support = range(row.at("regime_support"));
            const auto last = &row == &segments.back();
            if (last != boundary.is_null()) throw std::invalid_argument("only the final segment is unbounded");
            const auto limit = last ? std::nullopt : std::optional(number(boundary));
            if ((limit && *limit < support.hi)
                || (!model.segments.empty() && (*model.segments.back().max_value >= support.lo || (limit && *model.segments.back().max_value >= *limit))))
                throw std::invalid_argument("segment boundaries and their support must be ordered");
            model.segments.push_back({ limit, support, segment_body(axes, row.at("body")) });
        }
        if (model.segments.empty()) throw std::invalid_argument("piecewise model requires segments");
        return model;
    }
    case ModelForm::BoundedCurve: {
        BoundedCurveModel model{ axes.intern(source.at("axis").get_ref<const std::string &>()), {} };
        for (const auto & row : list(source.at("knots"))) {
            if (list(row).size() != 2) throw std::invalid_argument("curve knot requires a coordinate and duration");
            const Knot knot{ number(row[0]), read_nonnegative_integer(row[1], "curve knot service ns") };
            if (!model.knots.empty() && model.knots.back().x >= knot.x) throw std::invalid_argument("curve knots must be ordered");
            model.knots.push_back(knot);
        }
        if (model.knots.size() < 2) throw std::invalid_argument("curve requires at least two knots");
        return model;
    }
    }
    std::unreachable();
}

NamedFeatures read_axes(const Json & source) {
    NamedFeatures result;
    for (const auto & [name, value] : source.get_ref<const Json::object_t &>()) result.emplace(name, number(value));
    return result;
}

WorkDescriptor read_descriptor(const Json & rows) {
    WorkDescriptor result;
    for (const auto & row : list(rows)) {
        const auto primitive = primitive_id(row);
        auto key = partition_key(primitive, row.at("partition"));
        result.steps.push_back({ primitive, std::move(key.values), read_axes(row.at("features")) });
    }
    if (result.steps.empty()) throw std::invalid_argument("work descriptor requires at least one step");
    if (result.steps.size() > 1 && std::ranges::any_of(result.steps, [](const PrimitiveStep & step) {
            return kPrimitives[static_cast<std::size_t>(step.primitive)].tier == ShareTier::TopologyLink;
        }))
        throw std::invalid_argument("topology services require separate causal work");
    return result;
}

Json descriptor_document(const WorkDescriptor & descriptor) {
    auto result = Json::array();
    for (const auto & step : descriptor.steps) {
        result.push_back({
            { "primitive", kPrimitiveIdNames[static_cast<std::size_t>(step.primitive)] },
            { "partition", partition_document(step.primitive, step.partition) },
            { "features", step.features }
        });
    }
    return result;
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
    const auto body = [&]<class Model>(const Model & model) {
        if constexpr (std::is_same_v<Model, ConstantModel>) {
            for (const auto & support : model.observed_support) put(support.axis, support.range);
        }
        else {
            for (const auto & term : model.terms) put(term.support.axis, term.support.range);
        }
    };
    std::visit(
        [&]<class Model>(const Model & model) {
            if constexpr (std::is_same_v<Model, BoundedCurveModel>) { put(model.axis, { model.knots.front().x, model.knots.back().x }); }
            else if constexpr (std::is_same_v<Model, PiecewiseAffineModel>) {
                const auto value = features.find(library.axes().name(model.regime_axis));
                if (value == features.end()) { put(model.regime_axis, { model.segments.front().regime_support.lo, model.segments.back().regime_support.hi }); }
                else {
                    const auto segment =
                        std::ranges::find_if(model.segments, [&](const Segment & row) { return !row.max_value || value->second <= *row.max_value; });
                    std::visit(body, segment->body);
                    put(model.regime_axis, segment->regime_support);
                }
            }
            else body(model);
        },
        library[*gap.model].model);
    return bounds;
}

std::string_view gap_status(const StepGap & gap) { return gap.model ? "outside_sample_ranges" : "unseen_work"; }

} // namespace

CostGap::CostGap(Json details) : std::runtime_error("no qualified service cost at " + details.at("site").get<std::string>()), details_(std::move(details)) {}

TransportIdentity transport_identity(Json value) {
    if (value.is_null()) return {};
    if (!value.is_object()) throw std::invalid_argument("transport identity requires an object");
    if (auto axes = value.find("row_axes"); axes != value.end()) {
        const auto prefix = "collective.peer." + std::to_string(read_nonnegative_integer(value.at("rank"), "peer rank")) + ".";
        auto & names = axes->get_ref<Json::array_t &>();
        std::erase_if(names, [&](const Json & axis) { return axis.get_ref<const std::string &>().starts_with(prefix); });
    }
    const auto operation = value.value("operation", "");
    if (operation == "local_copy" && value.size() == 5 && value.contains("caller") && value.contains("implementation") && value.contains("direction")
        && value.contains("resource")) {
        const auto & resource = list(value.at("resource"));
        if (resource.size() != 2) throw std::invalid_argument("local copy transport requires its resource kind and role");
        return LocalCopyTransport{
            value.at("caller").get<std::string>(),
            value.at("implementation").get<std::string>(),
            value.at("direction").get<std::string>(),
            { resource[0].get<std::string>(), resource[1].get<std::string>() }
        };
    }
    if (value.contains("ports") && value.contains("implementation") && value.contains("members") && value.contains("required") && value.contains("rank")
        && value.size() == 6U + value.contains("local_implementation") + value.contains("row_axes")) {
        CollectiveTransport identity{ operation,
                                      value.at("members").get<std::vector<std::int64_t>>(),
                                      value.at("required").get<std::vector<std::int64_t>>(),
                                      read_integer(value.at("rank"), "rank"),
                                      value.at("implementation").get<std::string>() };
        for (const auto & [direction, ports] : value.at("ports").items()) {
            for (const auto & [name, port] : ports.items()) {
                identity.ports[direction].emplace(name,
                                                  CollectiveOperand{ port.at("dtype").get<std::string>(),
                                                                     static_cast<std::size_t>(read_nonnegative_integer(port.at("dimensions"), "dimensions")),
                                                                     port.at("elements_axis").get<std::string>() });
            }
        }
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
    if (const auto * external = std::get_if<ExternalService>(&transport)) return external_service_document(*external);
    if (const auto * copy = std::get_if<LocalCopyTransport>(&transport))
        return {
            {      "operation",         "local_copy" },
            {         "caller",         copy->caller },
            { "implementation", copy->implementation },
            {      "direction",      copy->direction },
            {       "resource",       copy->resource }
        };
    if (const auto * collective = std::get_if<CollectiveTransport>(&transport)) {
        auto ports = Json::object();
        for (const auto & [direction, operands] : collective->ports) {
            for (const auto & [name, operand] : operands) {
                ports[direction][name] = {
                    {         "dtype",         operand.dtype },
                    {    "dimensions",    operand.dimensions },
                    { "elements_axis", operand.elements_axis }
                };
            }
        }
        Json identity{
            {      "operation",      collective->operation },
            {        "members",        collective->members },
            {       "required",       collective->required },
            {           "rank",           collective->rank },
            { "implementation", collective->implementation },
            {          "ports",           std::move(ports) }
        };
        if (!collective->local_implementation.empty()) identity["local_implementation"] = Json::parse(collective->local_implementation.raw);
        if (collective->row_axes) identity["row_axes"] = *collective->row_axes;
        return identity;
    }
    if (const auto * external = std::get_if<CanonicalJson>(&transport)) return Json::parse(external->raw);
    return nullptr;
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
        if (kPrimitives[static_cast<std::size_t>(key.primitive)].tier != tier) throw std::invalid_argument("model is stored in the wrong sharing tier");
        const ModelRef ref{ models.size() };
        if (routed && !routes[static_cast<std::size_t>(tier)].emplace(key, ref).second) throw std::invalid_argument("cost asset repeats a primitive partition");
        auto model = decode_model(axes, source);
        if (std::holds_alternative<BoundedCurveModel>(model) && key.primitive != PrimitiveId::HostInterval && key.primitive != PrimitiveId::ConfigResidual)
            throw std::invalid_argument("bounded curves are reserved for residual work");
        models.push_back({ std::move(key), std::move(model) });
        return ref;
    };

    const auto & shared = asset.at("shared_models");
    for (const auto tier : { ShareTier::HardwareGlobal, ShareTier::TopologyLink }) {
        for (const auto & source : list(shared.at(kShareTierNames[static_cast<std::size_t>(tier)]))) append(source, tier, true);
    }
    for (const auto & source : list(asset.at("domains"))) {
        const auto & identity = source.at("domain");
        if (!identity.is_object()) throw std::invalid_argument("cost domain requires an object");
        auto [domain, inserted] = domains.try_emplace(canonical_json(identity).raw);
        if (!inserted) throw std::invalid_argument("cost asset repeats a domain");
        auto & table = domain->second;
        const auto & definitions = list(source.at("definitions"));
        for (std::size_t i = 0; i < definitions.size(); ++i) {
            const auto & definition = definitions[i];
            if (!table.definitions.emplace(definition.dump(), i).second) throw std::invalid_argument("cost domain repeats a definition");
            if (const auto external = definition.find("external"); external != definition.end()) {
                const auto & work = list(definition.at("work"));
                if (work.size() != 1) throw std::invalid_argument("external definition requires one work interval");
                const auto kind = work_kind(work[0].at("kind").get<std::string>());
                if (!table.external.emplace(CostLibrary::Domain::ExternalSite{ transport_identity(*external), kind }, i).second)
                    throw std::invalid_argument("duplicate external work definition");
            }
        }
        for (const auto & model : list(source.at("models"))) {
            const auto definition = model.find("definition");
            const auto ref = append(model, ShareTier::ConfigPrivate, definition == model.end());
            if (definition == model.end()) continue;
            const auto ordinal = static_cast<std::size_t>(read_nonnegative_integer(*definition, "model definition"));
            const auto interval = static_cast<std::size_t>(read_nonnegative_integer(model.at("interval"), "model interval"));
            const auto & declared = definitions.at(ordinal);
            list(declared.at("work")).at(interval);
            const auto phase = model.at("phase").get<std::string>();
            const auto transport = transport_identity(model.value("transport", Json()));
            if (!table.models.emplace(CostLibrary::Domain::Site{ ordinal, interval, phase, transport }, ref).second)
                throw std::invalid_argument("cost domain repeats a model binding");
        }
    }
    return CostLibrary(std::move(axes), std::move(models), std::move(routes), std::move(domains));
}

CostLibrary read_cost_library(const std::filesystem::path & path) { return decode_cost_library(read_json(path)); }

WorkCosts bind_costs(const CostLibrary & library, const CanonicalJson & domain, std::span<const SharedTemplateDefinition> definitions) {
    std::vector<std::string> keys;
    keys.reserve(definitions.size());
    for (const auto & definition : definitions) keys.push_back(template_document(*definition).dump());
    return WorkCosts(library, domain.raw, std::move(keys));
}

DomainContext read_domain_context(const std::filesystem::path & path) {
    DomainContext context;
    if (path.empty()) return context;
    const auto document = read_json(path);
    if (!document.is_object()) throw std::invalid_argument("topology context requires an object");
    if (const auto attributes = document.find("attributes"); attributes != document.end()) {
        for (const auto & [name, value] : attributes->get_ref<const Json::object_t &>()) context.attributes.emplace(name, partition_value(value));
    }
    if (const auto links = document.find("topology_links"); links != document.end()) {
        for (const auto & link : list(*links)) {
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
    if (const auto ref = std::get_if<ModelRef>(&bindings)) return ref->index;
    if (const auto refs = std::get_if<std::vector<ModelRef>>(&bindings)) {
        auto result = Json::array();
        for (const auto ref : *refs) result.push_back(ref.index);
        return result;
    }
    return nullptr;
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

Json gap_document(const CostLibrary & library, std::string_view domain, const CostGapInfo & gap) {
    const auto & features = gap.descriptor ? gap.descriptor->steps[gap.failure.step].features : gap.features.axes;
    return {
        { "site", gap.site },
        { "action_site", gap.action_site },
        { "scope", gap.scope },
        { "implementation", gap.implementation },
        { "resource", gap.resource },
        { "work", work_name(gap.kind) },
        { "work_index", gap.work_index },
        { "definition", Json::parse(gap.definition) },
        { "interval", gap.interval },
        { "domain", Json::parse(domain) },
        { "features", feature_document(gap.features, gap.descriptor) },
        { "status", gap_status(gap.failure) },
        { "sample_bounds", sample_bounds(library, gap.failure, features) },
        { "failure", step_gap(library, gap.failure) }
    };
}

namespace {
Json invocation_document(const GapInvocationSummary & invocation);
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
        const auto & axes = gap.descriptor ? gap.descriptor->steps[failure.step].features : gap.features.axes;
        auto features = feature_document(gap.features, gap.descriptor);
        if (gap.descriptor && (!failure.reason || failure.reason->reason != ModelGapReason::DurationOverflow)) {
            // Rechecking this row evaluates the reported failing step even if an earlier step also failed.
            features["steps"] = descriptor_document(WorkDescriptor{ { gap.descriptor->steps[failure.step] } });
            failure.step = 0;
        }
        Json record{
            { "site", gap.site },
            { "action_site", gap.action_site },
            { "scope", gap.scope },
            { "implementation", gap.implementation },
            { "resource", gap.resource },
            { "work", work_name(gap.kind) },
            { "domain_index", row.domain },
            { "definition_index", row.definition },
            { "interval", gap.interval },
            { "features", std::move(features) },
            { "status", gap_status(failure) },
            { "sample_bounds", sample_bounds(library, failure, axes) },
            { "failure", step_gap(library, failure) },
            { "count", row.count }
        };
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
    for (const auto & group : list(input)) {
        const auto domain = canonical_json(group.value("domain", Json::object())).raw;
        const auto definitions = group.value("definitions", Json::array());
        std::vector<std::string> keys;
        for (const auto & definition : list(definitions)) keys.push_back(definition.dump());
        const WorkCosts costs(library, domain, std::move(keys));
        auto rows = Json::array();
        for (const auto & point : list(group.at("points"))) {
            const auto evaluate = [&]() -> CostEstimate {
                if (point.is_object()) return costs.evaluate_descriptor(read_descriptor(point.at("steps")), policy, ledger, bindings, true);
                if (list(point).size() != 3) throw std::invalid_argument("interval point needs a definition, interval and features");
                const auto definition = static_cast<std::size_t>(read_nonnegative_integer(point[0], "point definition"));
                const auto interval = static_cast<std::size_t>(read_nonnegative_integer(point[1], "point interval"));
                const auto & declared = list(definitions).at(definition);
                const auto kind = work_kind(list(declared.at("work")).at(interval).at("kind").get<std::string>());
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
