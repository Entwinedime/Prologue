#pragma once

#include <algorithm>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "core/graph/graph.hpp"

namespace prologue {

using NativeOrder = std::int64_t;

// Positions are resource-local native order, not timestamps compared across threads or devices.
struct NativeRange {
    NativeOrder begin;
    NativeOrder end;
};

struct NativeResource {
    Resource descriptor;
    bool observed;
    std::vector<NativeRange> payload;

    bool has_payload(NativeOrder begin, NativeOrder end) const;
};

struct NativeSpan {
    std::size_t scope;
    std::size_t resource;
    NativeOrder begin;
    NativeOrder end;
    WorkKind kind;
    bool supplied_operand;
    std::shared_ptr<const TensorCopy> copy{};
    std::vector<PrimitiveStepSpec> primitives{};
};

struct NativeAnchor {
    std::size_t span;
    NativeOrder order;

    auto operator<=>(const NativeAnchor &) const = default;
};

using NativePort = BoundaryPort<NativeAnchor>;
using NativeKvAccess = BoundedAccess<KvAccess, NativeAnchor>;
using NativeSlotAccess = BoundedAccess<SlotAccess, NativeAnchor>;

struct NativeScope {
    ScopeInfo info;
    std::vector<NativePort> ports;
    std::vector<NativeKvAccess> kv_accesses{};
    std::optional<CommunicationGroup> communication{};
    std::vector<NativeSlotAccess> slot_accesses{};
};

struct NativeDependency {
    NativeAnchor source;
    NativeAnchor target;
    Relation kind;
};

struct NativeMeasurements {
    struct Coordinate {
        NativeOrder order;
        std::optional<std::int64_t> time;
    };

    std::string clock;
    std::int64_t window_begin_ns;
    std::int64_t window_end_ns;
    std::vector<std::vector<Coordinate>> coordinates;

    std::optional<std::int64_t> time(std::size_t resource, NativeOrder order) const;
};

// The adapter summarizes native payload presence; no kernel graph or operator ownership table is required.
struct NativeObservation {
    std::shared_ptr<const CanonicalJson> environment;
    std::vector<NativeResource> resources;
    std::vector<NativeScope> scopes;
    std::vector<NativeSpan> spans;
    std::vector<NativeDependency> dependencies;
    std::optional<NativeMeasurements> measurements;
};

inline std::optional<std::int64_t> NativeMeasurements::time(std::size_t resource, NativeOrder order) const {
    const auto & points = coordinates.at(resource);
    const auto point = std::ranges::lower_bound(points, order, {}, &Coordinate::order);
    if (point == points.end() || point->order != order) throw std::out_of_range("native coordinate is missing a time observation");
    return point->time;
}

inline bool NativeResource::has_payload(NativeOrder begin, NativeOrder end) const {
    const auto found = std::ranges::upper_bound(payload, begin, {}, &NativeRange::end);
    return found != payload.end() && found->begin < end;
}

} // namespace prologue
