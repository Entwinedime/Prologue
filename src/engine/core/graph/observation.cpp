#include "core/graph/observation.hpp"

#include <algorithm>
#include <stdexcept>

namespace prologue {

std::optional<std::int64_t> NativeMeasurements::time(std::size_t resource, NativeOrder order) const {
    const auto & points = coordinates.at(resource);
    const auto point = std::ranges::lower_bound(points, order, {}, &Coordinate::order);
    if (point == points.end() || point->order != order) throw std::out_of_range("native coordinate is missing a time observation");
    return point->time;
}

bool NativeResource::has_payload(NativeOrder begin, NativeOrder end) const {
    const auto found = std::ranges::upper_bound(payload, begin, {}, &NativeRange::end);
    return found != payload.end() && found->begin < end;
}

} // namespace prologue
