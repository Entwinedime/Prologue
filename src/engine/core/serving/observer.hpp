#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace prologue {

struct StructuredValue;

// Observe native control decisions without maintaining another copy of their state.
class ControlObserver {
public:
    virtual ~ControlObserver() = default;
    virtual void condition_used(std::string_view group, std::size_t step, std::string_view operation, const StructuredValue & source) = 0;
    virtual void initialized(const StructuredValue & instances, const StructuredValue & requests, std::int64_t clock_epoch_ns) = 0;
    virtual void input_read(const StructuredValue & identity, std::span<const std::size_t> requests, bool in_flow,
                            std::int64_t time_ns, std::optional<std::int64_t> poll_deadline_ns) = 0;
    virtual void observed_values(std::string_view group, std::size_t boundary, const StructuredValue & values, std::int64_t time_ns) = 0;
    virtual void native_protocol(std::string_view group, const StructuredValue & record, std::int64_t time_ns) = 0;
    virtual void queried(std::string_view group, std::size_t boundary, const StructuredValue & result,
                         const StructuredValue & clocks, std::int64_t time_ns) = 0;
    virtual void completion_read(std::string_view group, std::size_t boundary, std::string_view signal, std::size_t event,
                                 bool result, std::int64_t time_ns) = 0;
    virtual void notification_declared(const StructuredValue & identity, std::size_t event) = 0;
    virtual void notification_ready(const StructuredValue & identity, std::size_t event,
                                    std::span<const std::size_t> prerequisites, std::int64_t time_ns) = 0;
};

} // namespace prologue
