#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "core/legacy/json_io.hpp"
#include "core/serving/execution/observer.hpp"
#include "core/serving/observer.hpp"
#include "core/serving/resources/observer.hpp"

namespace prologue {

nlohmann::json service_estimates(const GraphTiming & timing);

class ExecutionTrace final : public ExecutionObserver, public ResourceObserver, public ControlObserver {
public:
    explicit ExecutionTrace(const std::filesystem::path & path);
    void inserted(const CoarseGraph & graph, std::span<const std::size_t> events, const GraphTiming & timing, std::int64_t time_ns) override;
    void rejected_layout(const CoarseGraph & graph, std::string_view group, std::size_t step) override;
    void connected(std::size_t source, std::size_t target, Relation relation, std::int64_t delay_ns,
                   std::optional<std::size_t> activation) override;
    void activated(std::size_t event, std::int64_t time_ns) override;
    void completed(std::size_t event, std::int64_t time_ns) override;
    void conditioned(const BoundaryCondition & condition) override;
    void initialized(const nlohmann::json & instances, const nlohmann::json & requests, std::int64_t clock_epoch_ns) override;
    void condition_used(std::string_view group, std::size_t step, std::string_view operation, const nlohmann::json & source) override;
    void input_read(const nlohmann::json & identity, std::span<const std::size_t> requests, bool in_flow,
                    std::int64_t time_ns, std::optional<std::int64_t> poll_deadline_ns) override;
    void observed_values(std::string_view group, std::size_t boundary, const nlohmann::json & values, std::int64_t time_ns) override;
    void native_protocol(std::string_view group, const nlohmann::json & record, std::int64_t time_ns) override;
    void queried(std::string_view group, std::size_t boundary, const nlohmann::json & result,
                                    const nlohmann::json & clocks, std::int64_t time_ns) override;
    void completion_read(std::string_view group, std::size_t boundary, std::string_view signal, std::size_t event,
                         bool result, std::int64_t time_ns) override;
    void notification_declared(const nlohmann::json & identity, std::size_t event) override;
    void notification_ready(const nlohmann::json & identity, std::size_t event,
                            std::span<const std::size_t> prerequisites, std::int64_t time_ns) override;
    void applied(std::string_view group, const nlohmann::json & operation, const nlohmann::json & result, const ResourceChanges & changes,
                 std::int64_t time_ns) override;
    void bound(std::size_t invocation, std::string_view pool, std::string_view request, std::optional<std::size_t> slot, std::int64_t begin,
               std::span<const KvPageRange> ranges) override;
    void state_bound(std::size_t invocation, std::string_view pool, std::string_view field, std::string_view request, std::size_t slot) override;
    void finish();

private:
    nlohmann::json context_value(const nlohmann::json & value);

    void record(const nlohmann::json & value) { records_.append(value); }
    nlohmann::json encode_graph(const CoarseGraph & graph);
    Publication records_;
    std::map<std::size_t, std::size_t> completion_reads_;
    struct ContextOrder {
        bool operator()(const nlohmann::json & left, const nlohmann::json & right) const;
    };
    static constexpr std::size_t max_context_entries = 4096;
    static constexpr std::size_t max_context_bytes = 8 * 1024 * 1024;
    void prepare_contexts(const std::set<nlohmann::json, ContextOrder> & record_values);

    std::map<nlohmann::json, std::int64_t, ContextOrder> context_indices_;
    std::size_t context_bytes_ = 0;
    std::int64_t next_context_ = 0;
    std::int64_t generation_ = 0;
};

} // namespace prologue
