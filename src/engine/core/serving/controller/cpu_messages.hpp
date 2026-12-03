#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/serving/controller/control_peer.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/observer.hpp"
#include "core/serving/service_times.hpp"

namespace prologue {

struct CpuProtocolSummary {
    std::size_t service_intervals;
    std::size_t ready_endpoints;
    std::size_t consumptions;
    std::string_view timing_basis;
};

struct CpuActor {
    std::string instance;
    Resource control;
};

// The broker owns numeric payloads and channel positions; this service owns their execution readiness.
class CpuMessages {
public:
    CpuMessages(Timeline & timeline, ServiceTimes & times, ControlObserver * observer);
    void add_actor(const std::string & group, CpuActor actor);
    void prime();
    std::expected<void, ExternalGapInfo> call(std::size_t call, const std::string & group, const CpuCall & message);
    void notify(std::size_t event);
    std::vector<std::pair<std::size_t, CpuMessageKey>> take_replies();
    void append_retained_events(std::vector<std::size_t> & events) const;
    bool shutdown_ready() const;
    CpuProtocolSummary summary() const;

private:
    struct Endpoint {
        std::string group;
        std::size_t actor;
        CpuMessageKey key;
        CpuDescriptor descriptor;
        CpuExecution execution;
        std::optional<std::size_t> entered;
        std::optional<std::size_t> posted;
        std::optional<std::size_t> returned;
        std::optional<std::size_t> wait_call;
        std::optional<std::size_t> wait_return;
        std::optional<std::size_t> ready_event;
        CpuExecution wait_execution;
        std::optional<InputPosition> input;
        EventTiming readiness;
        bool ready = false;
        bool consumed = false;
    };

    struct Message {
        std::array<std::optional<Endpoint>, 2> endpoints;
        std::vector<std::size_t> posts() const;
    };

    enum class Phase : std::uint8_t { Post, Return, Ready, Consume };
    struct Completion {
        Phase phase;
        CpuMessageKey key;
        std::size_t endpoint;
        std::optional<std::size_t> call;
    };

    struct Service {
        std::size_t entered;
        std::optional<std::size_t> posted;
        std::size_t returned;
        std::optional<InputPosition> input;
    };


    void declare_ready(const CpuMessageKey & key, Endpoint & endpoint, std::size_t side);
    void publish_ready(const CpuMessageKey & key, Endpoint & endpoint, std::span<const std::size_t> prerequisites);
    std::expected<void, ExternalGapInfo> resolve(const CpuMessageKey & key, Message & message);
    std::expected<ServiceDuration, ExternalGapInfo> estimate(const Endpoint & owner, const CpuExecution & execution, std::string_view operation, WorkKind kind);
    std::expected<Service, ExternalGapInfo> service(const CpuMessageKey & key, const Endpoint & endpoint, const CpuExecution & execution, bool posting,
                                                    std::optional<std::size_t> prerequisite);
    void consume(const CpuMessageKey & key, Endpoint & endpoint);
    std::expected<void, ExternalGapInfo> post(std::size_t call, const std::string & group, const CpuPost & message);
    std::expected<void, ExternalGapInfo> wait(std::size_t call, const std::string & group, const CpuWait & message);

    Timeline & timeline_;
    ServiceTimes & times_;
    ControlObserver * observer_;
    std::map<std::string, CpuActor> actors_;
    std::map<CpuMessageKey, Message> messages_;
    std::map<std::size_t, std::vector<Completion>> completions_;
    std::vector<std::pair<std::size_t, CpuMessageKey>> replies_;
    bool priming_ = true;
    std::size_t service_count_ = 0;
    std::size_t ready_count_ = 0;
    std::size_t consumed_count_ = 0;
};

} // namespace prologue
