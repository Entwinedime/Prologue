#pragma once

#include <optional>

#include "core/graph/dependency_order.hpp"
#include "core/graph/types.hpp"

namespace prologue {

struct SerialLaneEnds {
    std::optional<std::size_t> head;
    std::optional<std::size_t> tail;
};

[[nodiscard]] inline Result<std::vector<SerialLaneEnds>> qualify_serial_lane(
        const EventAdjacency & links, std::span<const std::size_t> order,
        std::span<const std::size_t> placement, std::span<const Resource> resources,
        std::span<const std::optional<std::size_t>> work_finish) {
    std::vector<SerialLaneEnds> ends(resources.size());
    for (auto event : order) {
        const auto resource = placement[event];
        if (resource >= resources.size() || !resources[resource].serial) continue;
        auto & lane = ends[resource];
        if (lane.tail) {
            if (!std::ranges::binary_search(links[*lane.tail], event))
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "",
                    "serial resource has incomparable or discontinuous event boundaries"});
            if (work_finish[*lane.tail] && *work_finish[*lane.tail] != event)
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "",
                    "coarse work crosses an unsplit serial resource boundary"});
        } else lane.head = event;
        lane.tail = event;
    }
    return ends;
}

} // namespace prologue
