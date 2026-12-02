#include "core/performance/work_costs.hpp"

#include <algorithm>
#include <utility>

#include "core/graph/graph.hpp"
#include "core/templates/library.hpp"

namespace prologue {

namespace {

PrimitiveId residual_primitive(WorkKind kind) { return kind == WorkKind::Host ? PrimitiveId::HostInterval : PrimitiveId::ConfigResidual; }

} // namespace

CostLibrary::CostLibrary(AxisTable axes, std::vector<CostBinding> models, std::array<Registry, kShareTierNames.size()> routes, Domains domains)
    : axes_(std::move(axes)),
      models_(std::move(models)),
      routes_(std::move(routes)),
      domains_(std::move(domains)) {}

const CostLibrary::Domain * CostLibrary::domain(std::string_view identity) const {
    const auto found = domains_.find(identity);
    return found == domains_.end() ? nullptr : &found->second;
}

std::optional<ModelRef> CostLibrary::lookup(const PartitionKey & key) const {
    const auto tier = kPrimitives[static_cast<std::size_t>(key.primitive)].tier;
    const auto & route = routes_[static_cast<std::size_t>(tier)];
    const auto model = route.find(key);
    if (model != route.end()) return model->second;
    return {};
}

void ExtrapolationLedger::record(ModelRef ref, const ModelEvaluation & result) {
    if (result.axes.empty()) {
        ++in_support;
        return;
    }
    ++extrapolated;
    constant_extrapolated += result.constant_assumption;
    transition_band += result.transition_band;
    for (const auto & axis : result.axes) {
        auto & summary = axes.try_emplace(
                                 AxisKey{
                                     ref,
                                     axis.support.axis,
                                     axis.support.range
        },
                                 AxisSummary{ { axis.query, axis.query }, axis.ratio, 0 })
                             .first->second;
        ++summary.count;
        summary.query.lo = std::min(summary.query.lo, axis.query);
        summary.query.hi = std::max(summary.query.hi, axis.query);
        summary.max_ratio = std::max(summary.max_ratio, axis.ratio);
        max_ratio = std::max(max_ratio, axis.ratio);
    }
}

WorkCosts::WorkCosts(const CostLibrary & library, std::string identity, std::vector<std::string> definitions)
    : library_(library),
      identity_(std::move(identity)),
      domain_(library_.domain(identity_)),
      definitions_(std::move(definitions)),
      indices_(definitions_.size()) {
    if (!domain_) return;
    for (std::size_t i = 0; i < definitions_.size(); ++i) {
        if (const auto found = domain_->definitions.find(definitions_[i]); found != domain_->definitions.end()) indices_[i] = found->second;
    }
}

std::optional<ModelRef> WorkCosts::lookup(std::optional<std::size_t> definition, std::size_t interval, std::string_view phase,
                                          std::string_view transport) const {
    if (!definition) return {};
    const auto model = domain_->models.find(std::tuple{ *definition, interval, phase, transport });
    if (model != domain_->models.end()) return model->second;
    return {};
}

std::optional<std::size_t> WorkCosts::external_index(std::string_view identity, WorkKind kind) const {
    if (!domain_) return {};
    const auto found = domain_->external.find(std::tuple{ identity, kind });
    if (found != domain_->external.end()) return found->second;
    return {};
}

CostEstimate WorkCosts::evaluate(std::optional<ModelRef> ref, PrimitiveId primitive, const FeatureVector & features, ExtrapolationPolicy policy,
                                 ExtrapolationLedger & ledger, bool record_bindings, bool record_axes) const {
    if (!ref) return std::unexpected(StepGap{ 0, primitive, {}, {} });
    const auto & binding = library_[*ref];
    const auto value = evaluate_model(binding.model, features, policy);
    if (!value) return std::unexpected(StepGap{ 0, binding.key.primitive, ref, value.error(), binding.key.values });

    ledger.record(*ref, *value);
    WorkEstimate result{ .ns = value->ns,
                         .extrapolated = !value->axes.empty(),
                         .constant_assumption = value->constant_assumption,
                         .transition_band = value->transition_band };
    if (record_bindings) result.bindings = *ref;
    for (const auto & axis : value->axes) {
        result.max_ratio = std::max(result.max_ratio, axis.ratio);
        if (record_axes) result.axes.emplace_back(*ref, axis);
    }
    return result;
}

CostEstimate WorkCosts::evaluate_descriptor(const WorkDescriptor & work, ExtrapolationPolicy policy, ExtrapolationLedger & ledger, bool record_bindings,
                                            bool record_axes) const {
    ++ledger.work_queries;
    WorkEstimate total;
    if (record_bindings && work.steps.size() > 1) {
        auto & references = total.bindings.emplace<std::vector<ModelRef>>();
        references.reserve(work.steps.size());
    }

    for (std::size_t i = 0; i < work.steps.size(); ++i) {
        const auto & step = work.steps[i];
        const auto ref = library_.lookup({ step.primitive, step.partition });
        auto cost = evaluate(ref, step.primitive, FeatureVector(library_.axes(), step.features), policy, ledger, record_bindings, record_axes);
        if (!cost) {
            cost.error().step = i;
            if (!ref) cost.error().partition = step.partition;
            return std::unexpected(std::move(cost.error()));
        }
        if (__builtin_add_overflow(total.ns, cost->ns, &total.ns))
            return std::unexpected(StepGap{ i, step.primitive, ref, ModelGap{ ModelGapReason::DurationOverflow }, step.partition });
        if (record_bindings) {
            if (work.steps.size() == 1) total.bindings = *ref;
            else std::get<std::vector<ModelRef>>(total.bindings).push_back(*ref);
        }
        total.extrapolated |= cost->extrapolated;
        total.constant_assumption |= cost->constant_assumption;
        total.transition_band |= cost->transition_band;
        total.max_ratio = std::max(total.max_ratio, cost->max_ratio);
        total.axes.insert(total.axes.end(), cost->axes.begin(), cost->axes.end());
    }
    return total;
}

CostEstimate WorkCosts::interval(std::size_t definition, std::size_t ordinal, WorkKind kind, const WorkFeatures & features, ExtrapolationPolicy policy,
                                 ExtrapolationLedger & ledger, bool record_bindings, bool record_axes) const {
    return interval(definition, ordinal, kind, features, FeatureVector(library_.axes(), features.axes), policy, ledger, record_bindings, record_axes);
}

CostEstimate WorkCosts::interval(std::size_t definition, std::size_t ordinal, WorkKind kind, const WorkFeatures & features, const FeatureVector & coordinates,
                                 ExtrapolationPolicy policy, ExtrapolationLedger & ledger, bool record_bindings, bool record_axes) const {
    ++ledger.work_queries;
    const auto primitive = residual_primitive(kind);
    const auto external = features.transport.empty() ? std::nullopt : external_index(features.transport, kind);
    if (external && kind == WorkKind::Transfer)
        return evaluate(lookup(external, 0, features.phase, {}), primitive, coordinates, policy, ledger, record_bindings, record_axes);

    auto cost = evaluate(lookup(indices_[definition], ordinal, features.phase, features.transport), primitive, coordinates, policy, ledger, record_bindings, record_axes);
    // Physical peer observations may qualify an otherwise unobserved residual rendezvous.
    if (!cost && external && kind == WorkKind::Collective) {
        if (const auto profile = lookup(external, 0, {}, {})) return evaluate(profile, primitive, coordinates, policy, ledger, record_bindings, record_axes);
    }
    return cost;
}

CostEstimate WorkCosts::external(std::string_view identity, WorkKind kind, const WorkFeatures & features, ExtrapolationPolicy policy,
                                 ExtrapolationLedger & ledger, bool record_bindings, bool record_axes) const {
    ++ledger.work_queries;
    return evaluate(lookup(external_index(identity, kind), 0, features.phase, {}),
                    residual_primitive(kind),
                    FeatureVector(library_.axes(), features.axes),
                    policy,
                    ledger,
                    record_bindings,
                    record_axes);
}

GraphTiming WorkCosts::timing(const CoarseGraph & graph, std::span<const TemplateInterval> origins, const DomainContext & context, ExtrapolationPolicy policy,
                              ExtrapolationLedger & ledger, std::optional<CostGapInfo> & first_gap, bool record_bindings, bool stop_at_gap) const {
    WorkCoordinates coordinates(graph);
    std::vector<FeatureVector> compiled;
    GraphTiming result;
    result.work_ns.reserve(graph.work.size());
    if (record_bindings) result.model_bindings.reserve(graph.work.size());
    for (std::size_t index = 0; index < graph.work.size(); ++index) {
        const auto & work = graph.work[index];
        const auto & origin = origins[index];
        auto descriptor = describe_work(graph, index, context);
        const auto point = coordinates.index(work);
        const auto & features = coordinates[point];
        if (point == compiled.size()) compiled.emplace_back(library_.axes(), features.axes);
        auto cost = descriptor ? evaluate_descriptor(*descriptor, policy, ledger, record_bindings)
                               : interval(origin.definition, origin.interval, work.kind, features, compiled[point], policy, ledger, record_bindings);

        if (!cost && !first_gap) {
            const auto & scope = graph.scopes[work.scope].info;
            first_gap.emplace(CostGapInfo{ std::move(cost.error()),
                                           scope.site,
                                           graph.scopes.front().info.site,
                                           scope.role,
                                           scope.implementation,
                                           graph.resources[work.resource].role,
                                           work.kind,
                                           index,
                                           definitions_[origin.definition],
                                           origin.interval,
                                           features,
                                           std::move(descriptor) });
            if (stop_at_gap) break;
        }
        result.work_ns.push_back(cost ? ServiceDuration(cost->ns) : std::nullopt);
        if (record_bindings) result.model_bindings.push_back(cost ? std::move(cost->bindings) : ModelBindings{});
    }
    return result;
}

} // namespace prologue
