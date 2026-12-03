#include "core/serving/controller/cpu_messages.hpp"

#include <algorithm>
#include <stdexcept>
#include <utility>

#include "core/performance/work_features.hpp"
#include "core/serving/service_times.hpp"

namespace prologue {

CpuMessages::CpuMessages(Timeline & timeline, ServiceTimes & times, ControlObserver * observer)
    : timeline_(timeline), times_(times), observer_(observer) {}

void CpuMessages::add_actor(const std::string & group, CpuActor actor) { actors_.emplace(group, std::move(actor)); }
void CpuMessages::prime() { priming_ = false; }

std::vector<std::size_t> CpuMessages::Message::posts() const {
    std::vector<std::size_t> result;
    for (const auto & endpoint : endpoints) {
        if (endpoint->posted) result.push_back(*endpoint->posted);
    }
    return result;
}

void CpuMessages::declare_ready(const CpuMessageKey & key, Endpoint & endpoint, std::size_t side) {
    if (endpoint.ready_event || endpoint.ready) return;
    endpoint.ready_event = timeline_.defer();
    completions_[*endpoint.ready_event].push_back({ Phase::Ready, key, side, {} });
    if (observer_) observer_->native_protocol(endpoint.group, cpu_record(CpuPhase::Readiness, endpoint.actor, key, endpoint.ready_event), timeline_.now_ns());
}

void CpuMessages::publish_ready(const CpuMessageKey & key, Endpoint & endpoint, std::span<const std::size_t> prerequisites) {
    endpoint.ready = true;
    ++ready_count_;
    if (observer_)
        observer_->native_protocol(
            endpoint.group,
            cpu_record(CpuPhase::Ready, endpoint.actor, key, endpoint.ready_event, nullptr, nullptr, prerequisites, endpoint.readiness.service_ns),
            timeline_.now_ns());
    if (endpoint.wait_call && !endpoint.wait_return) consume(key, endpoint);
}

std::expected<ServiceDuration, ExternalGapInfo> CpuMessages::estimate(const Endpoint & owner, const CpuExecution & execution, std::string_view operation,
                                                                      WorkKind kind) {
    const auto & descriptor = owner.descriptor;
    const auto & route = owner.key;
    const ExternalService identity{
        std::string(operation),
        ExternalService::CpuRoute{ execution.channel, route.source, route.target, descriptor.dtype }
    };
    const WorkFeatures features(Parameters{
        {      "elements",      descriptor.elements },
        { "element_bytes", descriptor.element_bytes }
    });
    return times_.external(owner.group, identity, kind, features);
}

std::expected<CpuMessages::Service, ExternalGapInfo> CpuMessages::service(const CpuMessageKey & key, const Endpoint & endpoint, const CpuExecution & execution,
                                                                          bool posting, std::optional<std::size_t> prerequisite) {
    const auto & resource = actors_.at(endpoint.group).control;
    ScopeInfo info{ {},
                    "cpu_service",
                    "cpu_protocol",
                    "cpu_protocol",
                    {},
                    {},
                    {},
                    execution.work,
                    observer_ ? cpu_binding(key, endpoint.descriptor, execution) : std::make_shared<const ScopeBindings>(),
                    {}

    };
    CoarseGraph graph;
    static const auto environment = std::make_shared<const CanonicalJson>(CanonicalJson{ "{}" });
    graph.environment = environment;
    graph.resources.push_back(resource);
    const auto finish = posting ? 2U : 1U;
    graph.scopes.push_back({ std::move(info), {
        { "call.enter", Direction::Input, PortUse::Control, Relation::Control, 0, {} },
        { "call.return", Direction::Output, PortUse::Control, Relation::Control, finish, {} }
    }});
    graph.events.resize(finish + 1, GraphEvent{ 0, 0 });
    graph.work = {{ 0, 0, WorkKind::Host, 0, 1 }};
    if (posting) {
        graph.scopes.front().ports.push_back({ "transport.post", Direction::Output, PortUse::Control, Relation::Control, 1, {} });
        graph.work.push_back({ 0, 0, WorkKind::Host, 1, 2 });
    }
    std::vector<ExecutionInput> inputs;

    // A local Work becomes consumable only after its own transport readiness.
    if (prerequisite) inputs.push_back({ *prerequisite, finish, Relation::Communication });
    GraphTiming timing;
    std::optional<InputPosition> position;
    if (auto * observed = times_.conditions()) {
        auto supplied = observed->invocation(endpoint.group, CpuInputKey{ execution.operation, execution.identity });
        timing = supplied.timing(graph);
        position = std::move(supplied.position);
    } else {
        const auto & operation = execution.operation;
        if (posting) {
            const auto before = estimate(endpoint, execution, operation + "_before_post", WorkKind::Host);
            if (!before) return std::unexpected(before.error());
            timing.work_ns.push_back(*before);
        }
        const auto duration = estimate(endpoint, execution, posting ? operation + "_after_post" : operation, WorkKind::Host);
        if (!duration) return std::unexpected(duration.error());
        timing.work_ns.push_back(*duration);
    }
    const auto events = timeline_.insert(graph, timing, inputs);
    service_count_ += graph.work.size();
    return Service{ events.front(), posting ? std::optional(events[1]) : std::nullopt, events.back(), std::move(position) };
}

std::expected<void, ExternalGapInfo> CpuMessages::resolve(const CpuMessageKey & key, Message & message) {
    if (!message.endpoints[0] || !message.endpoints[1]) return {};
    auto & sender = *message.endpoints[0];
    const auto & receiver = *message.endpoints[1];
    if (sender.descriptor.dtype != receiver.descriptor.dtype || sender.descriptor.elements != receiver.descriptor.elements
        || sender.descriptor.element_bytes != receiver.descriptor.element_bytes)
        throw std::invalid_argument("CPU protocol endpoints disagree on wire geometry");

    const auto prerequisites = message.posts();
    if (prerequisites.empty()) {

        // Untimed native traffic establishes broker state outside the modeled serving flow.
        for (auto & endpoint : message.endpoints) {
            endpoint->readiness = { 0, {} };
            if (endpoint->ready_event) {
                timeline_.resolve(*endpoint->ready_event, prerequisites, Relation::Communication, {}, 0);
            } else {
                publish_ready(key, *endpoint, prerequisites);
            }
        }
        return {};
    }

    std::optional<std::array<TimeWindow, 2>> measured;
    if (auto * observed = times_.conditions()) {
        std::vector<InputPosition> positions;
        for (const auto & endpoint : message.endpoints) {
            if (endpoint->input) positions.push_back(*endpoint->input);
        }
        measured = observed->transfer(positions);
    }

    // Readiness is scheduled once both posts exist; it can complete before either Work.wait is called.
    for (std::size_t side = 0; side < message.endpoints.size(); ++side) {
        auto & endpoint = *message.endpoints[side];
        declare_ready(key, endpoint, side);
        if (measured) {
            endpoint.readiness = { {}, (*measured)[side] };
        } else {
            const auto & execution = endpoint.posted ? endpoint.execution : message.endpoints[1 - side]->execution;
            const auto operation = side == 0 ? "cpu_send_ready" : "cpu_receive_ready";
            const auto duration = estimate(endpoint, execution, operation, WorkKind::Transfer);
            if (!duration) return std::unexpected(duration.error());
            endpoint.readiness = { *duration, {} };
        }
        timeline_.resolve(*endpoint.ready_event, prerequisites, Relation::Communication,
                          endpoint.readiness.window, endpoint.readiness.service_ns);
    }
    return {};
}

std::expected<void, ExternalGapInfo> CpuMessages::post(std::size_t call, const std::string & group, const CpuPost & request) {
    const auto & [key, descriptor, execution, source, target] = request;
    const auto side = descriptor.receiving ? 1U : 0U;
    const auto & operation = execution.operation;
    if (source == target || group != (descriptor.receiving ? target : source) || actors_.at(source).instance != actors_.at(target).instance)
        throw std::invalid_argument("CPU post crosses native worlds or changes its actor");
    auto & message = messages_[key];
    if (message.endpoints[side]) throw std::invalid_argument("CPU post repeats a live endpoint");

    auto & endpoint = message.endpoints[side].emplace();
    endpoint.group = group;
    endpoint.actor = static_cast<std::size_t>(descriptor.receiving ? key.target : key.source);
    endpoint.key = key;
    endpoint.descriptor = descriptor;
    endpoint.execution = execution;
    const bool in_flow = execution.in_flow;
    if (priming_ && in_flow) throw std::invalid_argument("native CPU startup cannot submit serving work");
    const bool blocking = operation == "send" || operation == "recv";
    if (in_flow) {
        if (blocking) declare_ready(key, endpoint, side);
        const auto result = service(key, endpoint, execution, true, blocking ? endpoint.ready_event : std::nullopt);
        if (!result) return std::unexpected(result.error());
        const auto & [entered, posted, returned, position] = *result;
        endpoint.entered = entered;
        endpoint.posted = posted;
        endpoint.returned = returned;
        endpoint.input = position;
        completions_[entered].push_back({ Phase::Post, key, side, blocking ? std::optional(call) : std::nullopt });
        if (!blocking) completions_[returned].push_back({ Phase::Return, key, side, call });
    }
    else {
        if (observer_) observer_->native_protocol(group, cpu_record(CpuPhase::Post, endpoint.actor, key, {}, &execution, &descriptor), timeline_.now_ns());
        replies_.emplace_back(call, key);
    }
    return resolve(key, message);
}

void CpuMessages::consume(const CpuMessageKey & key, Endpoint & endpoint) {
    if (!endpoint.wait_call || endpoint.consumed) throw std::logic_error("CPU service released a consumer twice");
    endpoint.consumed = true;
    ++consumed_count_;
    if (observer_)
        observer_->native_protocol(endpoint.group,
                                   cpu_record(CpuPhase::Consumed, endpoint.actor, key, endpoint.wait_return, &endpoint.wait_execution),
                                   timeline_.now_ns());
    replies_.emplace_back(*endpoint.wait_call, key);
    endpoint.wait_call.reset();
}

std::expected<void, ExternalGapInfo> CpuMessages::wait(std::size_t call, const std::string & group, const CpuWait & request) {
    const auto & [key, execution] = request;
    auto & message = messages_.at(key);
    const auto endpoint_it = std::ranges::find_if(message.endpoints, [&](const auto & endpoint) { return endpoint && endpoint->group == group; });
    if (endpoint_it == message.endpoints.end()) throw std::invalid_argument("CPU wait has no local post");
    auto & endpoint = **endpoint_it;
    const auto operation = endpoint.execution.operation;
    const bool blocking = operation == "send" || operation == "recv";
    if (execution.operation != (blocking ? operation : operation + "_wait") || endpoint.wait_call || endpoint.consumed)
        throw std::invalid_argument("CPU wait changes its operation or repeats a consumer");
    endpoint.wait_call = call;
    endpoint.wait_execution = execution;
    const bool in_flow = execution.in_flow;
    if (in_flow) {
        const auto side = static_cast<std::size_t>(endpoint_it - message.endpoints.begin());
        if (!message.endpoints[1 - side]) declare_ready(key, endpoint, side);
        if (blocking) endpoint.wait_return = endpoint.returned;
        else {
            const auto result = service(key, endpoint, execution, false, endpoint.ready_event);
            if (!result) return std::unexpected(result.error());
            endpoint.wait_return = result->returned;
        }
        if (!endpoint.wait_return) throw std::invalid_argument("blocking CPU service lost its entering execution interval");
        if (timeline_.completed(*endpoint.wait_return)) consume(key, endpoint);
        else completions_[*endpoint.wait_return].push_back({ Phase::Consume, key, static_cast<std::size_t>(endpoint_it - message.endpoints.begin()), {} });
    }
    if (!in_flow && endpoint.ready) consume(key, endpoint);
    return {};
}

std::expected<void, ExternalGapInfo> CpuMessages::call(std::size_t call, const std::string & group, const CpuCall & message) {
    return std::visit(
        [&](const auto & request) {
            if constexpr (std::is_same_v<std::decay_t<decltype(request)>, CpuPost>) return post(call, group, request);
            else return wait(call, group, request);
        },
        message);
}

void CpuMessages::notify(std::size_t event) {
    const auto found = completions_.find(event);
    if (found == completions_.end()) return;
    for (const auto & completion : found->second) {
        auto & message = messages_.at(completion.key);
        auto & endpoint = *message.endpoints[completion.endpoint];
        if (completion.phase == Phase::Post) {
            if (observer_)
                observer_->native_protocol(endpoint.group,
                                           cpu_record(CpuPhase::Post, endpoint.actor, completion.key, event, &endpoint.execution, &endpoint.descriptor),
                                           timeline_.now_ns());
        }
        else if (completion.phase == Phase::Ready) publish_ready(completion.key, endpoint, message.posts());
        else if (completion.phase == Phase::Consume) consume(completion.key, endpoint);
        if (completion.call) replies_.emplace_back(*completion.call, completion.key);
    }
    completions_.erase(found);
}

std::vector<std::pair<std::size_t, CpuMessageKey>> CpuMessages::take_replies() {
    auto replies = std::exchange(replies_, {});

    // Both Work handles have been consumed; later messages use the broker's next native channel position.
    std::erase_if(messages_, [](const auto & entry) {
        return std::ranges::all_of(entry.second.endpoints, [](const auto & endpoint) { return endpoint && endpoint->consumed; });
    });
    return replies;
}

void CpuMessages::append_retained_events(std::vector<std::size_t> & events) const {
    for (const auto & [_, message] : messages_) {
        for (const auto & endpoint : message.endpoints) {
            if (!endpoint) continue;
            for (const auto event : { endpoint->entered, endpoint->posted, endpoint->returned, endpoint->wait_return, endpoint->ready_event }) {
                if (event) events.push_back(*event);
            }
        }
    }
}

bool CpuMessages::shutdown_ready() const {
    if (!completions_.empty()) return false;
    for (const auto & [_, message] : messages_) {
        for (const auto & endpoint : message.endpoints) {
            if (endpoint && endpoint->wait_call && endpoint->wait_execution.in_flow) return false;
        }
    }
    return true;
}

CpuProtocolSummary CpuMessages::summary() const {
    const auto basis = times_.conditions() ? "checked_execution_inputs"
        : times_.modeled() ? "independent_service_costs_outside_native_startup" : "given_service_duration_outside_native_startup";
    return { service_count_, ready_count_, consumed_count_, basis };
}

} // namespace prologue
