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
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/serving/execution/timeline.hpp"
#include "core/serving/observer.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/service.hpp"

namespace prologue {

// One pool's physical contents; logical allocation and prefix ownership stay in KvPool.
class GraphDependencies {
public:
    GraphDependencies(KvPool & pool, ResourceService & resources, std::span<const Request> requests);
    std::vector<std::size_t> insert(const CoarseGraph & graph, Timeline & timeline, const GraphTiming & timing,
                                    const std::map<std::string, GraphDependencies *> & pools, std::optional<ExecutionInput> external_order);
    void invalidate(const ResourceChanges & changes, const Timeline & timeline);
    std::optional<std::size_t> signal(const std::string & name) const;
    void observe_completion(std::size_t event);
    void retain(std::span<const std::string_view> sorted_bindings, const Timeline & timeline, std::vector<std::size_t> & events);

private:
    struct Access {
        std::int64_t begin;
        std::int64_t end;
        bool write;
        std::size_t start;
        std::size_t finish;
        std::optional<std::pair<std::size_t, std::string>> publication{};

        auto operator<=>(const Access &) const = default;
    };

    struct Contents {
        std::vector<Access> active;
        std::vector<std::pair<std::int64_t, std::int64_t>> initialized;

        void prune(const Timeline & timeline);
        bool release(const Timeline & timeline);
        bool covers(std::int64_t begin, std::int64_t end) const;
        void commit(const std::set<Access> & accesses, std::span<const std::size_t> events);
    };

    using Pools = std::map<std::string, GraphDependencies *>;
    struct Invocation;

    void bind_data_ports(Invocation & binding, const CoarseGraph & graph, std::size_t scope);
    void bind_state_accesses(Invocation & binding, const GraphScope & node, const Pools & pools);
    void check_uninitialized_reads(const Invocation & binding, const CoarseGraph & graph);
    void commit_outputs(const Invocation & binding, const CoarseGraph & graph, std::span<const std::size_t> events);
    void invalidate_slot(std::size_t slot, const std::string & field, const Timeline & timeline);
    Contents & page_contents(std::size_t page, std::int64_t layer);

    KvPool & pool_;
    ResourceService & resources_;
    std::map<std::string, std::size_t> requests_;
    std::map<std::string, Contents> tensors_;
    std::vector<std::vector<Contents>> pages_;
    std::unordered_map<std::int64_t, std::size_t> layers_;
    std::map<std::pair<std::size_t, std::string>, Contents> slots_;
    std::map<std::string, std::pair<std::int64_t, std::size_t>> values_;
    std::map<std::string, std::size_t> signals_;
    std::set<std::size_t> observations_;
    std::vector<std::tuple<std::size_t, std::size_t, Relation>> dependencies_;
    std::vector<ExecutionInput> inputs_;
    std::vector<std::pair<std::int64_t, std::int64_t>> ranges_;
};

} // namespace prologue
