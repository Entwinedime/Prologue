#include "core/performance/work_costs.hpp"

#include <algorithm>
#include <utility>

#include "core/graph/graph.hpp"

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

bool GapCollector::Key::operator<(const Key & other) const {
    return std::tie(domain, interval, definition, kind, external, phase, *transport, primitive, *partition, *axes, modeled, reason) < std::tie(other.domain,
                                                                                                                                               other.interval,
                                                                                                                                               other.definition,
                                                                                                                                               other.kind,
                                                                                                                                               other.external,
                                                                                                                                               other.phase,
                                                                                                                                               *other.transport,
                                                                                                                                               other.primitive,
                                                                                                                                               *other.partition,
                                                                                                                                               *other.axes,
                                                                                                                                               other.modeled,
                                                                                                                                               other.reason);
}

void GapCollector::record(std::string_view domain, std::string_view definition, std::size_t interval, WorkKind kind, bool external,
                          const WorkFeatures & features, const std::optional<WorkDescriptor> & descriptor, const StepGap & failure,
                          const std::function<CostGapInfo()> & detail, const CaptureInvocation & invocation) {
    auto domain_id = domain_ids_.lower_bound(domain);
    if (domain_id == domain_ids_.end() || domain_id->first != domain) {
        domain_id = domain_ids_.emplace_hint(domain_id, domain, domains_.size());
        domains_.push_back(domain_id->first);
    }
    const auto key_for = [&](std::string_view body, const WorkFeatures & point, const std::optional<WorkDescriptor> & steps, const StepGap & gap) -> Key {
        const auto reason = gap.reason.transform([](const auto & model_gap) { return model_gap.reason; });
        static const TransportIdentity absent;
        if (steps)
            return { domain_id->second,     0,     {}, {}, false, {}, &absent, gap.primitive, &gap.partition, &steps->steps[gap.step].features,
                     gap.model.has_value(), reason };
        return { domain_id->second,     interval, body, kind, external, point.phase, &point.transport, gap.primitive, &gap.partition, &point.axes,
                 gap.model.has_value(), reason };
    };
    const auto key = key_for(definition, features, descriptor, failure);
    ++total_hits_;
    const auto position = keys_.lower_bound(key);
    if (position != keys_.end() && !(key < position->first)) {
        ++gaps_[position->second].count;
        return;
    }

    const DefinitionKey definition_key{ definition, external ? std::optional(kind) : std::nullopt };
    auto definition_id = definition_ids_.lower_bound(definition_key);
    if (definition_id == definition_ids_.end() || definition_id->first != definition_key) {
        definitions_.push_back({ std::string(definition), definition_key.second });
        definition_id =
            definition_ids_.emplace_hint(definition_id, DefinitionKey{ definitions_.back().identity, definition_key.second }, definitions_.size() - 1);
    }
    // Keys reference objects in the deques so repeat hits do not copy the feature vector or invocation.
    auto & row = gaps_.emplace_back(domain_id->second, definition_id->second, detail(), invocation ? std::optional(invocation()) : std::nullopt);
    row.detail.definition = definition_id->first.first;
    keys_.emplace_hint(position, key_for(row.detail.definition, row.detail.features, row.detail.descriptor, row.detail.failure), gaps_.size() - 1);
    const auto tier = kPrimitives[static_cast<std::size_t>(failure.primitive)].tier;
    ++by_tier_[static_cast<std::size_t>(tier)];
}

void GapCollector::record_interval(std::string_view domain, std::string_view definition, std::size_t interval, WorkKind kind, const WorkFeatures & features,
                                   const std::optional<WorkDescriptor> & descriptor, const StepGap & failure, const std::function<CostGapInfo()> & detail,
                                   const CaptureInvocation & invocation) {
    record(domain, definition, interval, kind, false, features, descriptor, failure, detail, invocation);
}

void GapCollector::record_external(std::string_view domain, std::string_view identity, std::string_view site, WorkKind kind, const WorkFeatures & features,
                                   const StepGap & failure) {
    struct Detail {
        std::string_view site;
        WorkKind kind;
        const WorkFeatures & features;
        const StepGap & failure;
    } input{ site, kind, features, failure };
    record(domain,
           identity,
           0,
           kind,
           true,
           features,
           {},
           failure,
           [&input] { return CostGapInfo{ input.failure, std::string(input.site), {}, {}, {}, {}, input.kind, 0, {}, 0, input.features, {} }; },
           {});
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
                                          const TransportIdentity & transport) const {
    if (!definition) return {};
    const auto model = domain_->models.find(std::tie(*definition, interval, phase, transport));
    if (model != domain_->models.end()) return model->second;
    return {};
}

std::optional<std::size_t> WorkCosts::external_index(const TransportIdentity & identity, WorkKind kind) const {
    if (!domain_) return {};
    const auto found = domain_->external.find(std::tie(identity, kind));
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
                                            bool record_axes, const RecordFailure & on_failure) const {
    ++ledger.work_queries;
    WorkEstimate total;
    std::optional<StepGap> first;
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
            if (!on_failure) return std::unexpected(std::move(cost.error()));
            on_failure(cost.error());
            if (!first) first = std::move(cost.error());
            continue;
        }
        if (!first && __builtin_add_overflow(total.ns, cost->ns, &total.ns)) {
            StepGap overflow{ i, step.primitive, ref, ModelGap{ ModelGapReason::DurationOverflow }, step.partition };
            if (!on_failure) return std::unexpected(std::move(overflow));
            on_failure(overflow);
            first = std::move(overflow);
            continue;
        }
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
    if (first) return std::unexpected(std::move(*first));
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
    const auto external = std::holds_alternative<std::monostate>(features.transport) ? std::nullopt : external_index(features.transport, kind);
    if (external && kind == WorkKind::Transfer)
        return evaluate(lookup(external, 0, features.phase, {}), primitive, coordinates, policy, ledger, record_bindings, record_axes);

    auto cost = evaluate(lookup(indices_[definition], ordinal, features.phase, features.transport), primitive, coordinates, policy, ledger, record_bindings, record_axes);
    // Physical peer observations may qualify an otherwise unobserved residual rendezvous.
    if (!cost && external && kind == WorkKind::Collective) {
        if (const auto profile = lookup(external, 0, {}, {})) return evaluate(profile, primitive, coordinates, policy, ledger, record_bindings, record_axes);
    }
    return cost;
}

CostEstimate WorkCosts::external(const TransportIdentity & identity, WorkKind kind, const WorkFeatures & features, ExtrapolationPolicy policy,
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
                              ExtrapolationLedger & ledger, std::optional<CostGapInfo> & first_gap, bool record_bindings, bool stop_at_gap,
                              GapCollector * collector, const GapCollector::CaptureInvocation & invocation) const {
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
        const auto detail = [&](const StepGap & failure) {
            const auto & scope = graph.scopes[work.scope].info;
            return CostGapInfo{ failure,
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
                                descriptor };
        };
        const auto record = [&](const StepGap & failure) {
            const auto make_detail = [&] { return detail(failure); };
            collector->record_interval(
                identity_,
                definitions_[origin.definition],
                origin.interval,
                work.kind,
                features,
                descriptor,
                failure,
                [&make_detail] { return make_detail(); },
                invocation);
        };

        auto cost = descriptor ? evaluate_descriptor(*descriptor,
                                                     policy,
                                                     ledger,
                                                     record_bindings,
                                                     false,
                                                     collector ? RecordFailure([&record](const StepGap & gap) { record(gap); }) : RecordFailure{})
                               : interval(origin.definition, origin.interval, work.kind, features, compiled[point], policy, ledger, record_bindings);

        if (!cost) {
            if (collector) {
                if (!descriptor) record(cost.error());
            }
            else if (!first_gap) {
                first_gap = detail(cost.error());
                if (stop_at_gap) break;
            }
        }
        result.work_ns.push_back(cost ? ServiceDuration(cost->ns) : collector ? ServiceDuration(collector->fallback()) : std::nullopt);
        if (record_bindings) result.model_bindings.push_back(cost ? std::move(cost->bindings) : ModelBindings{});
    }
    return result;
}

} // namespace prologue
