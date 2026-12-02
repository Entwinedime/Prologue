#include "core/performance/service_model.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>

namespace prologue {

std::optional<AxisIndex> AxisTable::find(std::string_view name) const {
    const auto builtin = std::ranges::find(kAxisIdNames, name);
    if (builtin != kAxisIdNames.end()) return static_cast<AxisIndex>(builtin - kAxisIdNames.begin());
    if (const auto found = dynamic_.find(name); found != dynamic_.end()) return found->second;
    return {};
}

AxisIndex AxisTable::intern(std::string_view name) {
    if (const auto found = find(name)) return *found;
    const auto index = kBuiltinAxisCount + names_.size();
    names_.emplace_back(name);
    dynamic_.emplace(names_.back(), index);
    return index;
}

std::string_view AxisTable::name(AxisIndex axis) const {
    return axis < kBuiltinAxisCount ? kAxisIdNames[axis] : std::string_view(names_[axis - kBuiltinAxisCount]);
}

FeatureVector::FeatureVector(const AxisTable & axes, const NamedFeatures & named) {
    for (const auto & [name, value] : named) {
        if (const auto axis = axes.find(name)) set(*axis, value);
    }
}

void FeatureVector::set(AxisIndex axis, double value) {
    if (axis < kBuiltinAxisCount) builtin_[axis] = value;
    else dynamic_.insert_or_assign(axis, value);
}

std::optional<double> FeatureVector::get(AxisIndex axis) const {
    if (axis < kBuiltinAxisCount) return builtin_[axis];
    if (const auto found = dynamic_.find(axis); found != dynamic_.end()) return found->second;
    return {};
}

std::expected<std::int64_t, ModelGap> service_ns(double value) {
    constexpr double limit = 0x1p63;
    if (!std::isfinite(value) || value < 0 || value >= limit) return std::unexpected(ModelGap{ ModelGapReason::DurationOverflow });
    const auto lower = static_cast<std::int64_t>(value);
    const auto fraction = value - static_cast<double>(lower);
    return lower + (fraction > 0.5 || (fraction == 0.5 && lower % 2 != 0));
}

namespace {

class Evaluation {
public:
    Evaluation(const FeatureVector & features, ExtrapolationPolicy policy) : features_(features), policy_(policy) {}

    std::expected<ModelEvaluation, ModelGap> run(const ServiceModel & model) {
        const auto value = std::visit([this](const auto & body) { return estimate(body); }, model);
        if (!value) return std::unexpected(value.error());
        result_.ns = *value;
        return std::move(result_);
    }

private:
    std::expected<double, ModelGap> coordinate(AxisSupport support, bool bounded = false, bool transition = false) {
        const auto value = features_.get(support.axis);
        if (!value) return std::unexpected(ModelGap{ ModelGapReason::MissingAxis, support });
        if (!std::isfinite(*value) || *value < 0) return std::unexpected(ModelGap{ ModelGapReason::OutOfSupport, support, value });
        const auto [lo, hi] = support.range;
        if (*value >= lo && *value <= hi) return *value;
        const auto anchor = *value < lo ? *value : hi;
        if (anchor == 0) {
            const auto reason = bounded ? ModelGapReason::OutOfSupport : ModelGapReason::ZeroAnchorViolation;
            return std::unexpected(ModelGap{ reason, support, value, {}, transition });
        }
        const auto ratio = (*value < lo ? lo : *value) / anchor;
        if (bounded || policy_.mode == ExtrapolationMode::Strict)
            return std::unexpected(ModelGap{ ModelGapReason::OutOfSupport, support, value, ratio, transition });
        if (!std::isfinite(ratio) || (policy_.max_ratio && ratio > *policy_.max_ratio))
            return std::unexpected(ModelGap{ ModelGapReason::RatioExceeded, support, value, ratio, transition });

        const auto same =
            std::ranges::find_if(result_.axes, [&](const auto & item) { return item.support.axis == support.axis && item.support.range == support.range; });
        if (same == result_.axes.end()) result_.axes.push_back({ support, *value, ratio });
        return *value;
    }

    std::expected<std::int64_t, ModelGap> estimate(const ConstantModel & model) {
        for (const auto & support : model.observed_support) {
            if (const auto value = coordinate(support); !value) return std::unexpected(value.error());
        }
        result_.constant_assumption = !result_.axes.empty();
        return service_ns(model.startup_ns);
    }

    std::expected<std::int64_t, ModelGap> estimate(const AffineModel & model) {
        auto ns = model.startup_ns;
        for (const auto & term : model.terms) {
            const auto value = coordinate(term.support);
            if (!value) return std::unexpected(value.error());
            ns += *value * term.rate;
        }
        return service_ns(ns);
    }

    std::expected<std::int64_t, ModelGap> estimate(const PiecewiseAffineModel & model) {
        const auto value = features_.get(model.regime_axis);
        if (!value)
            return std::unexpected(ModelGap{
                ModelGapReason::MissingAxis,
                AxisSupport{ model.regime_axis, { model.segments.front().regime_support.lo, model.segments.back().regime_support.hi } }
            });
        const auto selected = std::ranges::find_if(model.segments, [&](const Segment & segment) { return !segment.max_value || *value <= *segment.max_value; });
        const bool transition = (*value < selected->regime_support.lo && selected != model.segments.begin() && *value > (selected - 1)->regime_support.hi)
                                || (*value > selected->regime_support.hi && selected + 1 != model.segments.end() && *value < (selected + 1)->regime_support.lo);
        if (auto checked = coordinate({ model.regime_axis, selected->regime_support }, false, transition); !checked) return std::unexpected(checked.error());
        result_.transition_band = transition;
        return std::visit([this](const auto & body) { return estimate(body); }, selected->body);
    }

    std::expected<std::int64_t, ModelGap> estimate(const BoundedCurveModel & model) {
        const auto value = coordinate(
            {
                model.axis,
                { model.knots.front().x, model.knots.back().x }
        },
            true);
        if (!value) return std::unexpected(value.error());
        const auto right = std::ranges::lower_bound(model.knots, *value, {}, &Knot::x);
        if (right->x == *value) return right->ns;
        const auto left = right - 1;
        return service_ns(static_cast<double>(left->ns) + static_cast<double>(right->ns - left->ns) * (*value - left->x) / (right->x - left->x));
    }

    const FeatureVector & features_;
    ExtrapolationPolicy policy_;
    ModelEvaluation result_;
};

} // namespace

std::expected<ModelEvaluation, ModelGap> evaluate_model(const ServiceModel & model, const FeatureVector & features, ExtrapolationPolicy policy) {
    return Evaluation(features, policy).run(model);
}

} // namespace prologue
