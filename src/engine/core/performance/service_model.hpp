#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/performance/catalog.hpp"

namespace prologue {

using AxisIndex = std::size_t;
inline constexpr std::size_t kBuiltinAxisCount = kAxisIdNames.size();
using NamedFeatures = std::map<std::string, double, std::less<>>;

class AxisTable {
public:
    AxisIndex intern(std::string_view name);
    std::optional<AxisIndex> find(std::string_view name) const;
    std::string_view name(AxisIndex axis) const;

private:
    std::map<std::string, AxisIndex, std::less<>> dynamic_;
    std::vector<std::string> names_;
};

class FeatureVector {
public:
    FeatureVector() = default;
    FeatureVector(const AxisTable & axes, const NamedFeatures & named);
    void set(AxisIndex axis, double value);
    std::optional<double> get(AxisIndex axis) const;

private:
    std::array<std::optional<double>, kBuiltinAxisCount> builtin_{};
    std::map<AxisIndex, double> dynamic_;
};

enum class ExtrapolationMode : std::uint8_t { Strict, Controlled };
struct ExtrapolationPolicy {
    ExtrapolationMode mode = ExtrapolationMode::Controlled;
    std::optional<double> max_ratio{};
};

struct SupportRange {
    double lo;
    double hi;
    auto operator<=>(const SupportRange &) const = default;
};

struct AxisSupport {
    AxisIndex axis;
    SupportRange range;
};
struct ConstantModel {
    double startup_ns;
    std::vector<AxisSupport> observed_support;
};
struct AffineTerm {
    AxisSupport support;
    double rate;
};
struct AffineModel {
    double startup_ns;
    std::vector<AffineTerm> terms;
};
using SegmentBody = std::variant<ConstantModel, AffineModel>;
struct Segment {
    std::optional<double> max_value;
    SupportRange regime_support;
    SegmentBody body;
};
struct PiecewiseAffineModel {
    AxisIndex regime_axis;
    std::vector<Segment> segments;
};

struct Knot {
    double x;
    std::int64_t ns;
};
struct BoundedCurveModel {
    AxisIndex axis;
    std::vector<Knot> knots;
};
using ServiceModel = std::variant<ConstantModel, AffineModel, PiecewiseAffineModel, BoundedCurveModel>;

enum class ModelGapReason : std::uint8_t { MissingAxis, OutOfSupport, ZeroAnchorViolation, RatioExceeded, DurationOverflow };
struct ModelGap {
    ModelGapReason reason;
    std::optional<AxisSupport> support{};
    std::optional<double> query{};
    std::optional<double> ratio{};
    bool transition_band = false;
};
struct AxisExtrapolation {
    AxisSupport support;
    double query;
    double ratio;
};
struct ModelEvaluation {
    std::int64_t ns{};
    std::vector<AxisExtrapolation> axes{};
    bool constant_assumption = false;
    bool transition_band = false;
};

[[nodiscard]] std::expected<std::int64_t, ModelGap> service_ns(double value);
[[nodiscard]] std::expected<ModelEvaluation, ModelGap> evaluate_model(const ServiceModel & model, const FeatureVector & features, ExtrapolationPolicy policy);

} // namespace prologue
