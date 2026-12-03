#pragma once

#include <array>
#include <compare>
#include <deque>
#include <expected>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/performance/work_features.hpp"
#include "core/serving/execution/timing.hpp"

namespace prologue {

struct TemplateInterval;

struct PartitionKey {
    PrimitiveId primitive;
    ScopePartition values;
    auto operator<=>(const PartitionKey &) const = default;
};

struct CostBinding {
    PartitionKey key;
    ServiceModel model;
};

class CostLibrary {
public:
    using Registry = std::map<PartitionKey, ModelRef>;
    struct Domain {
        using ExternalSite = std::tuple<TransportIdentity, WorkKind>;
        using Site = std::tuple<std::size_t, std::size_t, std::string, TransportIdentity>;
        std::map<std::string, std::size_t, std::less<>> definitions;
        std::map<ExternalSite, std::size_t, std::less<>> external;
        std::map<Site, ModelRef, std::less<>> models;
    };
    using Domains = std::map<std::string, Domain, std::less<>>;

    CostLibrary(AxisTable axes, std::vector<CostBinding> models, std::array<Registry, kShareTierNames.size()> routes, Domains domains);
    const AxisTable & axes() const { return axes_; }
    const CostBinding & operator[](ModelRef ref) const { return models_[ref.index]; }
    const Domain * domain(std::string_view identity) const;
    std::optional<ModelRef> lookup(const PartitionKey & key) const;

private:
    AxisTable axes_;
    std::vector<CostBinding> models_;
    std::array<Registry, kShareTierNames.size()> routes_;
    Domains domains_;
};

struct ExtrapolationLedger {
    struct AxisSummary {
        SupportRange query;
        double max_ratio;
        std::size_t count;
    };
    using AxisKey = std::tuple<ModelRef, AxisIndex, SupportRange>;

    std::size_t work_queries = 0;
    // Count each successful model evaluation even if a later step or the combined duration fails.
    std::size_t in_support = 0;
    std::size_t extrapolated = 0;
    std::size_t constant_extrapolated = 0;
    std::size_t transition_band = 0;
    double max_ratio = 0;
    std::map<AxisKey, AxisSummary> axes;

    void record(ModelRef ref, const ModelEvaluation & result);
};

struct StepGap {
    std::size_t step;
    PrimitiveId primitive;
    std::optional<ModelRef> model;
    std::optional<ModelGap> reason;
    ScopePartition partition{};
};
struct WorkEstimate {
    std::int64_t ns{};
    ModelBindings bindings{};
    bool extrapolated = false;
    bool constant_assumption = false;
    bool transition_band = false;
    double max_ratio = 0;
    std::vector<std::pair<ModelRef, AxisExtrapolation>> axes{};
};
using CostEstimate = std::expected<WorkEstimate, StepGap>;

struct GapInvocationSummary {
    std::string action;
    CanonicalJson condition;
    Parameters parameters;
    std::string work_context_json;
};

struct CostGapInfo {
    StepGap failure;
    std::string site;
    std::string action_site;
    std::string scope;
    std::string implementation;
    std::string resource;
    WorkKind kind;
    std::size_t work_index;
    std::string_view definition;
    std::size_t interval;
    WorkFeatures features;
    std::optional<WorkDescriptor> descriptor;
    std::string domain{};
    std::optional<GapInvocationSummary> invocation{};
    ExtrapolationLedger extrapolation{};
};

struct GapCollectionConfig {
    std::int64_t fallback_ns = 100'000;
};

struct GapDefinition {
    std::string identity;
    std::optional<WorkKind> external;
};

struct CollectedGap {
    std::size_t domain;
    std::size_t definition;
    CostGapInfo detail;
    std::optional<GapInvocationSummary> invocation;
    std::size_t count = 1;
};

class GapCollector {
public:
    using CaptureInvocation = std::function<GapInvocationSummary()>;

    explicit GapCollector(GapCollectionConfig config) : config_(config) {}
    GapCollector(const GapCollector &) = delete;
    GapCollector & operator=(const GapCollector &) = delete;

    void record_interval(std::string_view domain, std::string_view definition, std::size_t interval, WorkKind kind, const WorkFeatures & features,
                         const std::optional<WorkDescriptor> & descriptor, const StepGap & failure, const std::function<CostGapInfo()> & detail,
                         const CaptureInvocation & invocation);
    void record_external(std::string_view domain, std::string_view identity, std::string_view site, WorkKind kind, const WorkFeatures & features,
                         const StepGap & failure);

    std::size_t unique_count() const { return gaps_.size(); }
    std::size_t total_hits() const { return total_hits_; }
    std::int64_t fallback() {
        ++fallback_intervals_;
        return config_.fallback_ns;
    }
    std::size_t fallback_intervals() const { return fallback_intervals_; }
    const auto & by_tier() const { return by_tier_; }
    const auto & domains() const { return domains_; }
    const auto & definitions() const { return definitions_; }
    const auto & gaps() const { return gaps_; }
    const GapCollectionConfig & config() const { return config_; }

    ExtrapolationLedger ledger;

private:
    struct Key {
        std::size_t domain;
        std::size_t interval;
        std::string_view definition;
        std::optional<WorkKind> kind;
        bool external;
        std::string_view phase;
        const TransportIdentity * transport;
        PrimitiveId primitive;
        const ScopePartition * partition;
        const NamedFeatures * axes;
        bool modeled;
        std::optional<ModelGapReason> reason;

        bool operator<(const Key & other) const;
    };

    void record(std::string_view domain, std::string_view definition, std::size_t interval, WorkKind kind, bool external, const WorkFeatures & features,
                const std::optional<WorkDescriptor> & descriptor, const StepGap & failure, const std::function<CostGapInfo()> & detail,
                const CaptureInvocation & invocation);

    GapCollectionConfig config_;
    std::size_t total_hits_ = 0;
    std::size_t fallback_intervals_ = 0;
    std::array<std::size_t, kShareTierNames.size()> by_tier_{};
    std::map<std::string, std::size_t, std::less<>> domain_ids_;
    std::vector<std::string_view> domains_;
    std::deque<GapDefinition> definitions_;
    using DefinitionKey = std::pair<std::string_view, std::optional<WorkKind>>;
    std::map<DefinitionKey, std::size_t> definition_ids_;
    std::deque<CollectedGap> gaps_;
    std::map<Key, std::size_t> keys_;
};

class WorkCosts {
public:
    WorkCosts(const CostLibrary & library, std::string identity, std::vector<std::string> definitions);
    const std::string & identity() const { return identity_; }

    GraphTiming timing(const CoarseGraph & graph, std::span<const TemplateInterval> origins, const DomainContext & context, ExtrapolationPolicy policy,
                       ExtrapolationLedger & ledger, std::optional<CostGapInfo> & first_gap, bool record_bindings = false, bool stop_at_gap = false,
                       GapCollector * collector = nullptr, const GapCollector::CaptureInvocation & invocation = {}) const;
    CostEstimate interval(std::size_t definition, std::size_t interval, WorkKind kind, const WorkFeatures & features, ExtrapolationPolicy policy,
                          ExtrapolationLedger & ledger, bool record_bindings, bool record_axes = false) const;
    CostEstimate external(const TransportIdentity & identity, WorkKind kind, const WorkFeatures & features, ExtrapolationPolicy policy,
                          ExtrapolationLedger & ledger, bool record_bindings = false, bool record_axes = false) const;
    using RecordFailure = std::function<void(const StepGap &)>;
    CostEstimate evaluate_descriptor(const WorkDescriptor & work, ExtrapolationPolicy policy, ExtrapolationLedger & ledger, bool record_bindings = false,
                                     bool record_axes = false, const RecordFailure & on_failure = {}) const;

private:
    CostEstimate evaluate(std::optional<ModelRef> ref, PrimitiveId primitive, const FeatureVector & features, ExtrapolationPolicy policy,
                          ExtrapolationLedger & ledger, bool record_bindings, bool record_axes = false) const;
    std::optional<ModelRef> lookup(std::optional<std::size_t> definition, std::size_t interval, std::string_view phase,
                                   const TransportIdentity & transport) const;
    std::optional<std::size_t> external_index(const TransportIdentity & identity, WorkKind kind) const;
    CostEstimate interval(std::size_t definition, std::size_t interval, WorkKind kind, const WorkFeatures & features, const FeatureVector & coordinates,
                          ExtrapolationPolicy policy, ExtrapolationLedger & ledger, bool record_bindings, bool record_axes = false) const;

    const CostLibrary & library_;
    std::string identity_;
    const CostLibrary::Domain * domain_;
    std::vector<std::string> definitions_;
    std::vector<std::optional<std::size_t>> indices_;
};

} // namespace prologue
