#pragma once

#include <algorithm>
#include <cstddef>
#include <queue>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

namespace prologue {

class EventAdjacency {
public:
    using Edge = std::pair<std::size_t, std::size_t>;

    EventAdjacency(std::size_t events, std::vector<Edge> edges) : offsets_(events + 1) {
        std::ranges::sort(edges);
        const auto duplicates = std::ranges::unique(edges);
        edges.erase(duplicates.begin(), duplicates.end());
        targets_.reserve(edges.size());
        for (const auto & [source, target] : edges) {
            ++offsets_[source + 1];
            targets_.push_back(target);
        }
        std::partial_sum(offsets_.begin(), offsets_.end(), offsets_.begin());
    }

    std::size_t size() const { return offsets_.size() - 1; }

    std::span<const std::size_t> operator[](std::size_t event) const & {
        return std::span(targets_).subspan(offsets_[event], offsets_[event + 1] - offsets_[event]);
    }
    std::span<const std::size_t> operator[](std::size_t) const && = delete;

private:
    std::vector<std::size_t> offsets_;
    std::vector<std::size_t> targets_;
};

// Both graph qualification and time propagation need the same dependency order.
template <class Adjacency>
std::vector<std::size_t> dependency_order(const Adjacency & successors) {
    std::vector<std::size_t> incoming(successors.size());
    for (std::size_t source = 0; source < successors.size(); ++source) {
        for (const auto target : successors[source]) ++incoming[target];
    }

    std::vector<std::size_t> ready;
    ready.reserve(successors.size());
    for (std::size_t event = 0; event < incoming.size(); ++event) {
        if (incoming[event] == 0) ready.push_back(event);
    }

    for (std::size_t index = 0; index < ready.size(); ++index) {
        for (const auto target : successors[ready[index]]) {
            if (--incoming[target] == 0) ready.push_back(target);
        }
    }
    return ready;
}

template <class Adjacency, class Later>
std::vector<std::size_t> dependency_order(const Adjacency & successors, Later later) {
    std::vector<std::size_t> incoming(successors.size());
    for (std::size_t source = 0; source < successors.size(); ++source)
        for (const auto target : successors[source]) ++incoming[target];

    std::priority_queue<std::size_t, std::vector<std::size_t>, Later> ready(later);
    for (std::size_t event = 0; event < incoming.size(); ++event)
        if (incoming[event] == 0) ready.push(event);
    std::vector<std::size_t> result;
    result.reserve(incoming.size());
    while (!ready.empty()) {
        const auto source = ready.top();
        ready.pop();
        result.push_back(source);
        for (const auto target : successors[source])
            if (--incoming[target] == 0) ready.push(target);
    }
    return result;
}

} // namespace prologue
