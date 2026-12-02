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


#include "core/serving/observer.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/serving/execution/timeline.hpp"

namespace prologue {

class ServiceTimes;

struct CpuActor {
    std::string instance;
    Resource control;
};

// The broker owns numeric payloads and channel positions; this service owns their execution readiness.
class CpuMessages {
public:
    CpuMessages(Timeline & timeline, ServiceTimes & times, ControlObserver * observer, ExecutionInputsWriter * inputs);
    void add_actor(const std::string & group, CpuActor actor);
    void prime();
    [[nodiscard]] Result<void> preflight(std::span<const std::pair<std::string_view, const StructuredValue *>> calls) const;
    [[nodiscard]] Result<void> call(std::size_t call, const std::string & group, const StructuredValue & message);
    [[nodiscard]] Result<void> notify(std::size_t event);
    [[nodiscard]] Result<std::vector<std::pair<std::size_t, StructuredValue>>> take_replies();
    bool shutdown_ready() const;
    StructuredValue summary() const;

private:
    struct Endpoint {
        std::string group;
        std::size_t actor;
        StructuredValue descriptor;
        StructuredValue execution;
        std::optional<LeaseId> posted;
        std::optional<LeaseId> returned;
        std::optional<std::size_t> wait_call;
        std::optional<LeaseId> wait_return;
        std::optional<LeaseId> ready_event;
        StructuredValue wait_execution;
        std::optional<InputPosition> input;
        EventTiming readiness;
        bool ready = false;
        bool consumed = false;
    };

    struct Message {
        std::array<std::optional<Endpoint>, 2> endpoints;
        [[nodiscard]] Result<std::vector<std::size_t>> posts(const Timeline & timeline) const;
    };

    enum class Phase { Post, Return, Ready, Consume };
    struct Completion {
        Phase phase;
        StructuredValue key;
        std::size_t endpoint;
        std::optional<std::size_t> call;
    };

    struct Service {
        std::size_t entered;
        std::optional<std::size_t> posted;
        std::size_t returned;
        std::optional<InputPosition> input;
    };

    void observe(const StructuredValue & key, const Endpoint & endpoint, const StructuredValue & fields);
    [[nodiscard]] Result<void> declare_ready(const StructuredValue & key, Endpoint & endpoint, std::size_t side);
    [[nodiscard]] Result<void> publish_ready(const StructuredValue & key, Endpoint & endpoint, std::span<const std::size_t> prerequisites);
    [[nodiscard]] Result<void> resolve(const StructuredValue & key, Message & message);
    [[nodiscard]] Result<ServiceDuration> estimate(const Endpoint & owner, const StructuredValue & execution, std::string_view operation, WorkKind kind);
    [[nodiscard]] Result<Service> service(const StructuredValue & key, const Endpoint & endpoint,
                    const StructuredValue & execution, bool posting, std::optional<std::size_t> prerequisite);
    [[nodiscard]] Result<void> consume(const StructuredValue & key, Endpoint & endpoint);
    [[nodiscard]] Result<void> post(std::size_t call, const std::string & group, const StructuredValue & message);
    [[nodiscard]] Result<void> wait(std::size_t call, const std::string & group, const StructuredValue & message);

    Timeline & timeline_;
    ServiceTimes & times_;
    ControlObserver * observer_;
    ExecutionInputsWriter * execution_inputs_;
    std::map<std::string, CpuActor> actors_;
    std::map<StructuredValue, Message> messages_;
    std::map<std::pair<StructuredValue, bool>, std::int64_t> next_posts_;
    std::map<std::size_t, std::vector<Completion>> completions_;
    std::vector<std::pair<std::size_t, StructuredValue>> replies_;
    bool priming_ = true;
    std::size_t service_count_ = 0;
    std::size_t ready_count_ = 0;
    std::size_t consumed_count_ = 0;
};

} // namespace prologue
