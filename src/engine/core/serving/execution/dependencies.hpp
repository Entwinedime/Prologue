#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/serving/execution/timeline.hpp"
#include "core/serving/resources/observer.hpp"
#include "core/serving/resources/service.hpp"

namespace prologue {

class GraphDependencies {
public:
    GraphDependencies(KvPool & pool, ResourceService & resources, std::span<const Request> requests, ResourceObserver * observer = nullptr);
    [[nodiscard]] Result<std::vector<std::size_t>> insert(const CoarseGraph & graph, Timeline & timeline, const GraphTiming & timing,
        const std::map<std::string, GraphDependencies *> & pools, std::optional<ExecutionInput> external_order = {}, std::optional<EventOrder> order = {});
    void invalidate(const ResourceChanges & changes, const Timeline & timeline);
    std::optional<LeaseId> signal(const std::string & name) const;
    [[nodiscard]] Result<void> observe_completion(std::size_t event, Timeline & timeline);
    [[nodiscard]] Result<void> prune(std::span<const std::string_view> sorted_bindings, Timeline & timeline);

private:
    enum class AddressDomain { Tensor, Kv, Slot };
    // Each GraphDependencies owns one storage pool. Fields and layers name byte address spaces within it.
    struct Address {
        AddressDomain domain;
        std::size_t unit;
        std::int64_t layer = 0;
        std::string field{};

        auto operator<=>(const Address &) const = default;
    };
    using Interval = std::pair<std::int64_t, std::int64_t>;

    struct Access {
        Interval bytes;
        bool write;
        std::size_t start;
        std::size_t finish;

        auto operator<=>(const Access &) const = default;
    };
    struct Writer {
        Interval bytes;
        std::size_t finish;
    };
    struct LogicalContents {
        std::uint64_t generation;
        std::vector<Interval> initialized;

        bool covers(Interval bytes) const;
    };
    struct Contents {
        std::vector<Access> active;
        std::vector<Writer> latest_writers;
        std::optional<LogicalContents> logical;

        void prune(const Timeline & timeline);
        void dependencies(const Access & access, const Timeline & timeline, std::vector<ExecutionInput> & inputs) const;
        void commit(std::span<const Access> accesses, std::span<const Writer> latest, std::span<const std::size_t> events,
                    std::uint64_t generation, const Timeline & timeline);
    };

    KvPool & pool_;
    ResourceService & resources_;
    ResourceObserver * observer_;
    std::map<std::string, std::size_t> requests_;
    std::map<Address, Contents> contents_;
    std::map<std::string, std::pair<std::int64_t, LeaseId>> values_;
    std::map<std::string, LeaseId> signals_;
    std::map<std::size_t, LeaseId> observations_;
};

} // namespace prologue
