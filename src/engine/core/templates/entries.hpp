#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core/graph/graph.hpp"

namespace prologue {

// Detach one semantic call, exporting cross-cut dependencies instead of copying its neighbours.
class EntryExtraction {
public:
    explicit EntryExtraction(const CoarseGraph & source, std::span<const std::size_t> action_roots = {});
    [[nodiscard]] Result<CoarseGraph> extract(std::size_t scope, std::vector<std::size_t> * origins = nullptr,
                        std::vector<std::size_t> * nested_actions = nullptr) const;
    bool has_nested_actions(std::size_t scope) const { return nested_parents_.contains(scope); }

private:
    using SlotContent = std::tuple<std::string, std::string, std::string>;
    class Cut;
    struct ScopeContents {
        std::vector<std::size_t> children;
        std::vector<std::size_t> events;
        std::vector<std::size_t> work;
    };
    const CoarseGraph & source_;
    std::set<std::size_t> action_roots_, nested_parents_, nested_children_;
    std::vector<ScopeContents> scopes_;
    std::vector<bool> retained_;
    std::vector<std::vector<std::size_t>> incoming_;
    std::vector<std::size_t> event_order_;
    std::map<std::size_t, std::set<std::pair<std::string, std::int64_t>>> outputs_;
    std::map<std::size_t, std::set<std::string>> signal_outputs_;
    std::map<std::size_t, std::set<SlotContent>> slot_outputs_;
};

} // namespace prologue
