#pragma once

#include <array>
#include <compare>
#include <expected>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <vector>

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
        using ExternalSite = std::tuple<std::string, WorkKind>;
        using Site = std::tuple<std::size_t, std::size_t, std::string, std::string>;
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
};

class WorkCosts {
public:
    WorkCosts(const CostLibrary & library, std::string identity, std::vector<std::string> definitions);
    const std::string & identity() const { return identity_; }

    GraphTiming timing(const CoarseGraph & graph, std::span<const TemplateInterval> origins, const DomainContext & context, ExtrapolationPolicy policy,
                       ExtrapolationLedger & ledger, std::optional<CostGapInfo> & first_gap, bool record_bindings = false, bool stop_at_gap = false) const;
    CostEstimate interval(std::size_t definition, std::size_t interval, WorkKind kind, const WorkFeatures & features, ExtrapolationPolicy policy,
                          ExtrapolationLedger & ledger, bool record_bindings, bool record_axes = false) const;
    CostEstimate external(std::string_view identity, WorkKind kind, const WorkFeatures & features, ExtrapolationPolicy policy, ExtrapolationLedger & ledger,
                          bool record_bindings = false, bool record_axes = false) const;
    CostEstimate evaluate_descriptor(const WorkDescriptor & work, ExtrapolationPolicy policy, ExtrapolationLedger & ledger, bool record_bindings = false,
                                     bool record_axes = false) const;

private:
    CostEstimate evaluate(std::optional<ModelRef> ref, PrimitiveId primitive, const FeatureVector & features, ExtrapolationPolicy policy,
                          ExtrapolationLedger & ledger, bool record_bindings, bool record_axes = false) const;
    std::optional<ModelRef> lookup(std::optional<std::size_t> definition, std::size_t interval, std::string_view phase, std::string_view transport) const;
    std::optional<std::size_t> external_index(std::string_view identity, WorkKind kind) const;
    CostEstimate interval(std::size_t definition, std::size_t interval, WorkKind kind, const WorkFeatures & features, const FeatureVector & coordinates,
                          ExtrapolationPolicy policy, ExtrapolationLedger & ledger, bool record_bindings, bool record_axes = false) const;

    const CostLibrary & library_;
    std::string identity_;
    const CostLibrary::Domain * domain_;
    std::vector<std::string> definitions_;
    std::vector<std::optional<std::size_t>> indices_;
};

} // namespace prologue
