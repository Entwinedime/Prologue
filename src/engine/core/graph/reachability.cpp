#include "core/graph/reachability.hpp"

#include <algorithm>
#include <set>

#include "core/graph/dependency_order.hpp"

namespace prologue {

Result<Reachability> visible_reachability(const std::vector<std::vector<std::size_t>> & successors,
                                         std::span<const std::size_t> visible) {
    for (const auto & targets : successors) {
        if (std::ranges::any_of(targets, [&](auto target) { return target >= successors.size(); }))
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/edges", "undefined event reference"});
    }
    if (dependency_order(successors).size() != successors.size())
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/edges", "dependency cycle"});
    std::set<std::size_t> unique;
    for (const auto event : visible) {
        if (event >= successors.size() || !unique.insert(event).second)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/events", "unknown or duplicate visible event"});
    }

    Reachability result;
    for (const auto origin : visible) {
        std::vector<bool> reached(successors.size());
        auto pending = successors[origin];
        while (!pending.empty()) {
            const auto current = pending.back();
            pending.pop_back();
            if (reached[current]) continue;
            reached[current] = true;
            pending.insert(pending.end(), successors[current].begin(), successors[current].end());
        }
        for (const auto target : visible) {
            if (reached[target]) result.emplace_back(origin, target);
        }
    }
    return result;
}

} // namespace prologue
