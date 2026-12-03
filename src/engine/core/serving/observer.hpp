#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "core/contracts/serving.hpp"
#include "core/graph/types.hpp"
#include "core/serving/execution/timing.hpp"

namespace prologue {

struct ResourceChanges;

// Observe native control decisions without maintaining another copy of their state.
class ControlObserver {
public:
    virtual ~ControlObserver() = default;
    virtual void condition_used(std::string_view group, std::size_t step, std::string_view operation, const CanonicalJson & source) = 0;
    virtual void initialized(const CanonicalJson & instances, const CanonicalJson & requests, std::int64_t clock_epoch_ns) = 0;
    virtual void input_read(const CanonicalJson & identity, std::span<const std::size_t> requests, bool in_flow, std::int64_t time_ns,
                            std::optional<std::int64_t> poll_deadline_ns) = 0;
    virtual void observed_values(std::string_view group, std::size_t boundary, const CanonicalJson & values, std::int64_t time_ns) = 0;
    virtual void native_protocol(std::string_view group, const CanonicalJson & record, std::int64_t time_ns) = 0;
    virtual void queried(std::string_view group, std::size_t boundary, const CanonicalJson & result, const CanonicalJson & clocks, std::int64_t time_ns) = 0;
    virtual void completion_read(std::string_view group, std::size_t boundary, std::string_view signal, std::size_t event, bool result,
                                 std::int64_t time_ns) = 0;
    virtual void notification_declared(const CanonicalJson & identity, std::size_t event) = 0;
    virtual void notification_ready(const CanonicalJson & identity, std::size_t event, std::span<const std::size_t> prerequisites, std::int64_t time_ns) = 0;
};


class CoarseGraph;

// A consumer may record actual execution without retaining historical events in the live timeline.
class ExecutionObserver {
public:
    virtual ~ExecutionObserver() = default;
    virtual void inserted(const CoarseGraph & graph, std::span<const std::size_t> events, const GraphTiming & timing, std::int64_t time_ns) = 0;
    virtual void rejected_layout(const CoarseGraph & graph, std::string_view group, std::size_t step) = 0;
    virtual void connected(std::size_t source, std::size_t target, Relation relation, std::int64_t delay_ns, std::optional<std::size_t> activation) = 0;
    virtual void activated(std::size_t event, std::int64_t time_ns) = 0;
    virtual void completed(std::size_t event, std::int64_t time_ns) = 0;
    virtual void conditioned(const BoundaryCondition & condition) = 0;
};


struct KvPageRange;

// Observe the authoritative resource service; recording must not create a second allocation ledger.
class ResourceObserver {
public:
    virtual ~ResourceObserver() = default;
    virtual void applied(std::string_view group, const CanonicalJson & operation, const CanonicalJson & result, const ResourceChanges & changes,
                         std::int64_t time_ns) = 0;
    virtual void bound(std::size_t invocation, std::string_view pool, std::string_view request, std::optional<std::size_t> slot, std::int64_t begin,
                       std::span<const KvPageRange> ranges) = 0;
    virtual void state_bound(std::size_t invocation, std::string_view pool, std::string_view field, std::string_view request, std::size_t slot) = 0;
};

} // namespace prologue
