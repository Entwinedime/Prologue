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

// Observe native control decisions without maintaining another copy of their state.
class ControlObserver {
public:
    virtual ~ControlObserver() = default;
    virtual void condition_used(std::string_view, std::size_t, std::string_view, const CanonicalJson &) {}
    virtual void initialized(const CanonicalJson &, const CanonicalJson &, std::int64_t) {}
    virtual void input_read(const CanonicalJson &, std::span<const std::size_t>, bool, std::int64_t, std::optional<std::int64_t>) {}
    virtual void observed_values(std::string_view, std::size_t, const CanonicalJson &, std::int64_t) {}
    virtual void native_protocol(std::string_view, const CanonicalJson &, std::int64_t) {}
    virtual void queried(std::string_view, std::size_t, const CanonicalJson &, const CanonicalJson &, std::int64_t) {}
    virtual void notification_declared(const CanonicalJson &, std::size_t) {}
};

class CoarseGraph;

// A consumer may record actual execution without retaining historical events in the live timeline.
class ExecutionObserver {
public:
    virtual ~ExecutionObserver() = default;
    virtual void inserted(const CoarseGraph &, std::span<const std::size_t>) {}
    virtual void rejected_layout(const CoarseGraph &, std::string_view, std::size_t) {}
    virtual void connected(std::size_t, std::size_t, Relation, std::int64_t, std::optional<std::size_t>) {}
    virtual void completed(std::size_t, std::int64_t) {}
};

} // namespace prologue
