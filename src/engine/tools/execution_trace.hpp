#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "tools/publication.hpp"
#include "core/serving/execution/observer.hpp"
#include "core/serving/observer.hpp"
#include "core/serving/resources/observer.hpp"

namespace prologue {

class ExecutionTrace final : public ExecutionObserver, public ResourceObserver, public ControlObserver {
public:
    explicit ExecutionTrace(Publication records) : records_(std::move(records)) {}
    void inserted(const CoarseGraph & graph, std::span<const std::size_t> events, const GraphTiming & timing, std::int64_t time_ns) override;
    void rejected_layout(const CoarseGraph & graph, std::string_view group, std::size_t step) override;
    void connected(std::size_t source, std::size_t target, Relation relation, std::int64_t delay_ns,
                   std::optional<std::size_t> activation) override;
    void activated(std::size_t event, std::int64_t time_ns) override;
    void completed(std::size_t event, std::int64_t time_ns) override;
    void conditioned(const BoundaryCondition & condition) override;
    void initialized(const StructuredValue & instances, const StructuredValue & requests, std::int64_t clock_epoch_ns) override;
    void condition_used(std::string_view group, std::size_t step, std::string_view operation, const StructuredValue & source) override;
    void input_read(const StructuredValue & identity, std::span<const std::size_t> requests, bool in_flow,
                    std::int64_t time_ns, std::optional<std::int64_t> poll_deadline_ns) override;
    void observed_values(std::string_view group, std::size_t boundary, const StructuredValue & values, std::int64_t time_ns) override;
    void native_protocol(std::string_view group, const StructuredValue & record, std::int64_t time_ns) override;
    void queried(std::string_view group, std::size_t boundary, const StructuredValue & result,
                                    const StructuredValue & clocks, std::int64_t time_ns) override;
    void completion_read(std::string_view group, std::size_t boundary, std::string_view signal, std::size_t event,
                         bool result, std::int64_t time_ns) override;
    void notification_declared(const StructuredValue & identity, std::size_t event) override;
    void notification_ready(const StructuredValue & identity, std::size_t event,
                            std::span<const std::size_t> prerequisites, std::int64_t time_ns) override;
    void applied(std::string_view group, const StructuredValue & operation, const StructuredValue & result, const ResourceChanges & changes,
                 std::int64_t time_ns) override;
    void bound(std::size_t invocation, std::string_view pool, std::string_view request, std::optional<std::size_t> slot, std::int64_t begin,
               std::span<const KvPageRange> ranges) override;
    void state_bound(std::size_t invocation, std::string_view pool, std::string_view field, std::string_view request, std::size_t slot) override;
    [[nodiscard]] Result<void> prepare(bool complete = true);
    [[nodiscard]] Result<OutputReceipt> finish(bool transactional = false);
    void commit() noexcept { records_.commit(); }

private:
    void record(const StructuredValue & value);
    StructuredValue encode_graph(const CoarseGraph & graph);
    void encode_contexts(std::span<StructuredValue * const> frames);

    Publication records_;
    std::optional<Diagnostic> failure_;
    std::optional<bool> completeness_;
    std::map<std::size_t, std::size_t> completion_reads_;
    static constexpr std::size_t max_context_entries = 4096;
    static constexpr std::size_t max_context_bytes = 8 * 1024 * 1024;
    std::map<std::string, std::int64_t> context_indices_;
    std::size_t context_bytes_ = 0;
    std::int64_t next_context_ = 0;
    std::int64_t generation_ = 0;
};

} // namespace prologue
