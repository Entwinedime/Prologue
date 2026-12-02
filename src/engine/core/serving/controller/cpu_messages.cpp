#include "core/serving/controller/cpu_messages.hpp"

#include <algorithm>
#include <utility>

#include "core/serving/service_times.hpp"

namespace prologue {
namespace {

StructuredValue transport_route(const StructuredValue & key) {
    return StructuredValue::array({key[0], key[1], key[2], key[3], key[5]});
}

StructuredValue observed_transport_key(const StructuredValue & key) {
    return StructuredValue::array({key[0], key[1], key[2], key[3], key[4]});
}

} // namespace

CpuMessages::CpuMessages(Timeline & timeline, ServiceTimes & times, ControlObserver * observer, ExecutionInputsWriter * inputs)
    : timeline_(timeline), times_(times), observer_(observer), execution_inputs_(inputs) {}

void CpuMessages::add_actor(const std::string & group, CpuActor actor) { actors_.emplace(group, std::move(actor)); }
void CpuMessages::prime() { priming_ = false; }

void CpuMessages::observe(const StructuredValue & key, const Endpoint & endpoint, const StructuredValue & fields) {
    if (!observer_) return;
    auto record = fields;
    record["rank"] = wire_ordinal(endpoint.actor);
    record["key"] = observed_transport_key(key);
    observer_->native_protocol(endpoint.group, record, timeline_.now_ns());
}

Result<std::vector<std::size_t>> CpuMessages::Message::posts(const Timeline & timeline) const {
    std::vector<std::size_t> result;
    for (const auto & endpoint : endpoints) {
        if (!endpoint || !endpoint->posted) continue;
        const auto event = timeline.trace_id(*endpoint->posted);
        if (!event) return std::unexpected(event.error());
        result.push_back(*event);
    }
    return result;
}

Result<void> CpuMessages::declare_ready(const StructuredValue & key, Endpoint & endpoint, std::size_t side) {
    if (endpoint.ready_event || endpoint.ready) return {};
    auto event = timeline_.defer();
    if (!event) return std::unexpected(event.error());
    auto lease = timeline_.acquire(*event, LeaseOwnerKind::unpaired_communication, *event);
    if (!lease) return std::unexpected(lease.error());
    endpoint.ready_event = *lease;
    completions_[*event].push_back({ Phase::Ready, key, side, {} });
    observe(key, endpoint, {{ "phase", "readiness" }, { "event", wire_ordinal(*event) }});
    return {};
}

Result<void> CpuMessages::publish_ready(const StructuredValue & key, Endpoint & endpoint, std::span<const std::size_t> prerequisites) {
    endpoint.ready = true;
    ++ready_count_;
    if (execution_inputs_) {
        const auto recorded = execution_inputs_->transfer({{"key", observed_transport_key(key)}, {"group", endpoint.group},
            {"descriptor", endpoint.descriptor}, {"ready_ns", timeline_.now_ns()}});
        if (!recorded) return std::unexpected(recorded.error());
    }
    auto event = endpoint.ready_event ? timeline_.trace_id(*endpoint.ready_event).transform([](auto id) { return StructuredValue(wire_ordinal(id)); })
                                      : Result<StructuredValue>(StructuredValue{});
    if (!event) return std::unexpected(event.error());
    const auto service = endpoint.readiness.service_ns;
    observe(key, endpoint, {
        { "phase", "ready" },
        { "event", *event },
        { "prerequisites", wire_ordinals(prerequisites) },
        { "service_ns", service ? StructuredValue(*service) : StructuredValue(nullptr) }
    });
    if (endpoint.wait_call && !endpoint.wait_return) return consume(key, endpoint);
    return {};
}

Result<ServiceDuration> CpuMessages::estimate(const Endpoint & owner, const StructuredValue & execution, std::string_view operation, WorkKind kind) {
    const auto * context = execution.at("work").find("context");
    const auto * route = context ? context->find("cpu_transfer") : nullptr;
    const auto * route_group = route ? route->find("group") : nullptr;
    if (!route_group) return invalid_value("CPU transfer has no measured route", "/args/operand/binding");
    const auto & descriptor = owner.descriptor;

    // A logical route stays stable when native group IDs, message ordinals and payload lengths change.
    const StructuredValue identity{
        { "operation", operation }, { "channel", *route_group },
        { "source", descriptor.at("source") }, { "target", descriptor.at("target") },
        { "dtype", descriptor.at("dtype") }
    };
    Parameters features{
        { "elements", descriptor.at("elements").get<std::int64_t>() },
        { "element_bytes", descriptor.at("element_bytes").get<std::int64_t>() }
    };
    return times_.external(owner.group, identity, kind, std::move(features));
}

Result<CpuMessages::Service> CpuMessages::service(const StructuredValue & key, const Endpoint & endpoint,
                                         const StructuredValue & execution, bool posting, std::optional<std::size_t> prerequisite) {
    const auto & resource = actors_.at(endpoint.group).control;
    ScopeInfo info{ {}, "cpu_service", "cpu_protocol", "cpu_protocol", {}, {}, {}, std::make_shared<const StructuredValue>(execution.at("work")),
                    {{ "cpu_protocol", {{ "key", observed_transport_key(key) }, { "descriptor", endpoint.descriptor }, { "execution", execution }} }}, {} };
    GraphBuilder builder;
    static const auto environment = std::make_shared<const StructuredValue>(StructuredValue::object());
    builder.environment = environment;
    builder.resources.push_back(resource);
    const auto finish = posting ? 2U : 1U;
    builder.scopes.push_back({ std::move(info), {
        { "call.enter", Direction::Input, PortUse::Control, Relation::Control, 0, {} },
        { "call.return", Direction::Output, PortUse::Control, Relation::Control, finish, {} }
    }});
    builder.events.resize(finish + 1, GraphEvent{ 0, 0 });
    builder.work = {{ 0, 0, WorkKind::Host, 0, 1 }};
    if (posting) {
        builder.scopes.front().ports.push_back({ "transport.post", Direction::Output, PortUse::Control, Relation::Control, 1, {} });
        builder.work.push_back({ 0, 0, WorkKind::Host, 1, 2 });
    }
    auto graph_result = std::move(builder).freeze();
    if (!graph_result) return std::unexpected(graph_result.error());
    const auto graph = *std::move(graph_result);
    std::vector<ExecutionInput> inputs;

    // A local Work becomes consumable only after its own transport readiness.
    if (prerequisite) inputs.push_back({ *prerequisite, finish, Relation::Communication });
    GraphTiming timing;
    std::optional<InputPosition> position;
    if (auto * observed = times_.conditions()) {
        auto supplied_result = observed->invocation(endpoint.group, "cpu", {
            { "operation", execution.at("operation") }, { "work", ExecutionInputs::work_identity(execution.at("work")) }
        });
        if (!supplied_result) return std::unexpected(supplied_result.error());
        auto & supplied = *supplied_result;
        auto qualified = supplied.timing(graph);
        if (!qualified) return std::unexpected(qualified.error());
        timing = *std::move(qualified);
        position = std::move(supplied.position);
    } else {
        const auto & operation = execution.at("operation").get<std::string>();
        auto duration = estimate(endpoint, execution, posting ? operation + "_before_post" : operation, WorkKind::Host);
        if (!duration) return std::unexpected(duration.error());
        timing.work_ns.push_back(*duration);
        if (posting) {
            duration = estimate(endpoint, execution, operation + "_after_post", WorkKind::Host);
            if (!duration) return std::unexpected(duration.error());
            timing.work_ns.push_back(*duration);
        }
    }
    auto events_result = timeline_.insert(graph, timing, inputs);
    if (!events_result) return std::unexpected(events_result.error());
    const auto events = *std::move(events_result);
    service_count_ += graph.work().size();
    return Service{ events.front(), posting ? std::optional(events[1]) : std::nullopt, events.back(), std::move(position) };
}

Result<void> CpuMessages::resolve(const StructuredValue & key, Message & message) {
    if (!message.endpoints[0] || !message.endpoints[1]) return {};
    auto & sender = *message.endpoints[0];
    const auto & receiver = *message.endpoints[1];
    if (sender.descriptor.at("dtype") != receiver.descriptor.at("dtype")
        || sender.descriptor.at("elements") != receiver.descriptor.at("elements")
        || sender.descriptor.at("element_bytes") != receiver.descriptor.at("element_bytes"))
        return invalid_value("CPU protocol endpoints disagree on wire geometry");

    const auto posts = message.posts(timeline_);
    if (!posts) return std::unexpected(posts.error());
    const auto & prerequisites = *posts;
    if (prerequisites.empty()) {

        // Untimed native traffic establishes broker state outside the modeled serving flow.
        for (auto & endpoint : message.endpoints) {
            endpoint->readiness = { 0, {} };
            if (endpoint->ready_event) {
                const auto ready = timeline_.trace_id(*endpoint->ready_event);
                if (!ready) return std::unexpected(ready.error());
                if (auto result = timeline_.resolve(*ready, prerequisites, Relation::Communication, {}, 0); !result) return std::unexpected(result.error());
            } else {
                if (auto published = publish_ready(key, *endpoint, prerequisites); !published) return published;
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
        auto timing = observed->transfer(positions);
        if (!timing) return std::unexpected(timing.error());
        measured = *timing;
    }

    // Readiness is scheduled once both posts exist; it can complete before either Work.wait is called.
    for (std::size_t side = 0; side < message.endpoints.size(); ++side) {
        auto & endpoint = *message.endpoints[side];
        if (auto ready = declare_ready(key, endpoint, side); !ready) return ready;
        if (measured) {
            endpoint.readiness = { {}, (*measured)[side] };
        } else {
            const auto & execution = endpoint.posted ? endpoint.execution : message.endpoints[1 - side]->execution;
            const auto operation = side == 0 ? "cpu_send_ready" : "cpu_receive_ready";
            auto duration = estimate(endpoint, execution, operation, WorkKind::Transfer);
            if (!duration) return std::unexpected(duration.error());
            endpoint.readiness = {*duration, {}};
        }
        const auto ready = timeline_.trace_id(*endpoint.ready_event);
        if (!ready) return std::unexpected(ready.error());
        if (auto result = timeline_.resolve(*ready, prerequisites, Relation::Communication,
                          endpoint.readiness.window, endpoint.readiness.service_ns); !result) return std::unexpected(result.error());
    }
    return {};
}

Result<void> CpuMessages::post(std::size_t call, const std::string & group, const StructuredValue & request) {
    const auto & key = request.at("key");
    const auto & descriptor = request.at("descriptor");
    const auto & execution = request.at("execution");
    if (!key.is_array() || key.size() != 6 || !execution.is_object() || !execution.at("in_flow").is_type<bool>()
        || !execution.at("work").is_object())
        return invalid_value("CPU post requires its route, native operation and entering execution context");
    const bool receiving = descriptor.at("receiving").get<bool>();
    const auto side = receiving ? 1U : 0U;
    const auto operation = execution.at("operation").get<std::string>();
    if ((receiving && operation != "recv" && operation != "irecv") || (!receiving && operation != "send" && operation != "isend")
        || key[0] != descriptor.at("group") || key[1] != descriptor.at("source") || key[2] != descriptor.at("target")
        || key[3] != descriptor.at("tag") || key[1] == key[2] || !key[4].is_type<std::int64_t>() || key[4].get<std::int64_t>() < 0
        || descriptor.at("elements").get<std::int64_t>() < 0 || descriptor.at("element_bytes").get<std::int64_t>() <= 0)
        return invalid_value("CPU post has an inconsistent operation, route or wire geometry");
    const auto source = request.at("source").get<std::string>();
    const auto target = request.at("target").get<std::string>();
    if (source == target || group != (receiving ? target : source) ||
        (key[0] != "pd" && actors_.at(source).instance != actors_.at(target).instance))
        return invalid_value("CPU post crosses native worlds or changes its actor");
    auto & message = messages_[key];
    if (message.endpoints[side]) return invalid_value("CPU post repeats a live endpoint");

    auto & endpoint = message.endpoints[side].emplace();
    endpoint.group = group;
    endpoint.actor = key[receiving ? 2 : 1].get_ordinal();
    endpoint.descriptor = descriptor;
    endpoint.execution = execution;
    const bool in_flow = execution.at("in_flow").get<bool>();
    if (priming_ && in_flow) return invalid_value("native CPU startup cannot submit serving work");
    const bool blocking = operation == "send" || operation == "recv";
    if (in_flow) {
        std::optional<std::size_t> prerequisite;
        if (blocking) {
            if (auto ready = declare_ready(key, endpoint, side); !ready) return ready;
            auto event = timeline_.trace_id(*endpoint.ready_event);
            if (!event) return std::unexpected(event.error());
            prerequisite = *event;
        }
        auto timed = service(key, endpoint, execution, true, prerequisite);
        if (!timed) return std::unexpected(timed.error());
        const auto & [entered, posted, returned, position] = *timed;
        if (posted) {
            auto lease = timeline_.acquire(*posted, LeaseOwnerKind::unpaired_communication, *posted);
            if (!lease) return std::unexpected(lease.error());
            endpoint.posted = *lease;
        }
        if (blocking) {
            auto lease = timeline_.acquire(returned, LeaseOwnerKind::unpaired_communication, returned);
            if (!lease) return std::unexpected(lease.error());
            endpoint.returned = *lease;
        }
        endpoint.input = position;
        completions_[entered].push_back({ Phase::Post, key, side, blocking ? std::optional(call) : std::nullopt });
        if (!blocking) completions_[returned].push_back({ Phase::Return, key, side, call });
    }
    else {
        observe(key, endpoint, {{ "phase", "post" }, { "event", nullptr }, { "descriptor", descriptor }, { "execution", execution }});
        replies_.emplace_back(call, StructuredValue{{ "key", key }});
    }
    if (auto paired = resolve(key, message); !paired) return paired;
    next_posts_.insert_or_assign({transport_route(key), receiving}, key[4].get<std::int64_t>() + 1);
    return {};
}

Result<void> CpuMessages::consume(const StructuredValue & key, Endpoint & endpoint) {
    if (!endpoint.wait_call || endpoint.consumed) return invalid_value("CPU service released a consumer twice");
    endpoint.consumed = true;
    ++consumed_count_;
    auto event = endpoint.wait_return ? timeline_.trace_id(*endpoint.wait_return).transform([](auto id) { return StructuredValue(wire_ordinal(id)); })
                                      : Result<StructuredValue>(StructuredValue{});
    if (!event) return std::unexpected(event.error());
    observe(key, endpoint, {{ "phase", "consumed" }, { "event", *event },
                            { "execution", endpoint.wait_execution }});
    replies_.emplace_back(*endpoint.wait_call, StructuredValue{{ "key", key }});
    endpoint.wait_call.reset();
    return {};
}

Result<void> CpuMessages::wait(std::size_t call, const std::string & group, const StructuredValue & request) {
    const auto & key = request.at("key");
    const auto found = messages_.find(key);
    if (found == messages_.end()) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/args/ticket", "unknown transport ticket"});
    auto & message = found->second;
    const auto endpoint_it = std::ranges::find_if(message.endpoints, [&](const auto & endpoint) { return endpoint && endpoint->group == group; });
    if (endpoint_it == message.endpoints.end()) return invalid_value("CPU wait has no local post");
    auto & endpoint = **endpoint_it;
    auto execution = endpoint.execution;
    const auto operation = execution.at("operation").get<std::string>();
    const bool blocking = operation == "send" || operation == "recv";
    if (const auto * supplied = request.find("execution")) execution = *supplied;
    else if (!blocking) execution["operation"] = operation + "_wait";
    endpoint.wait_call = call;
    endpoint.wait_execution = execution;
    const bool in_flow = execution.at("in_flow").get<bool>();
    if (in_flow) {
        const auto side = static_cast<std::size_t>(endpoint_it - message.endpoints.begin());
        if (!message.endpoints[1 - side]) {
            if (auto ready = declare_ready(key, endpoint, side); !ready) return ready;
        }
        if (blocking && !request.contains("execution")) endpoint.wait_return = std::exchange(endpoint.returned, std::nullopt);
        else {
            std::optional<std::size_t> prerequisite;
            if (endpoint.ready_event) {
                auto ready = timeline_.trace_id(*endpoint.ready_event);
                if (!ready) return std::unexpected(ready.error());
                prerequisite = *ready;
            }
            const auto timed = service(key, endpoint, execution, false, prerequisite);
            if (!timed) return std::unexpected(timed.error());
            auto lease = timeline_.acquire(timed->returned, LeaseOwnerKind::unpaired_communication, timed->returned);
            if (!lease) return std::unexpected(lease.error());
            endpoint.wait_return = *lease;
        }
        if (!endpoint.wait_return) return invalid_value("blocking CPU service lost its entering execution interval");
        const auto event = timeline_.trace_id(*endpoint.wait_return);
        if (!event) return std::unexpected(event.error());
        const auto done = timeline_.completed(*event);
        if (!done) return std::unexpected(done.error());
        if (*done) {
            if (auto consumed = consume(key, endpoint); !consumed) return consumed;
        } else completions_[*event].push_back({ Phase::Consume, key, static_cast<std::size_t>(endpoint_it - message.endpoints.begin()), {} });
    }
    if (!in_flow && endpoint.ready) return consume(key, endpoint);
    return {};
}

Result<void> CpuMessages::preflight(std::span<const std::pair<std::string_view, const StructuredValue *>> calls) const {
    struct Candidate {
        std::array<const StructuredValue *, 2> descriptors{};
        std::array<bool, 2> waiting{};
    };
    std::map<StructuredValue, Candidate> candidates;
    std::map<std::pair<StructuredValue, bool>, std::int64_t> positions;
    for (const auto & [group, message] : calls) {
        const auto & call = *message;
        const auto & op = call.at("kind");
        const auto & key = call.at("key");
        auto [where, fresh] = candidates.try_emplace(key);
        auto & candidate = where->second;
        if (fresh) {
            const auto previous = messages_.find(key);
            if (previous != messages_.end()) {
                for (std::size_t side = 0; side < 2; ++side)
                    if (const auto & endpoint = previous->second.endpoints[side]) {
                        candidate.descriptors[side] = &endpoint->descriptor;
                        candidate.waiting[side] = endpoint->wait_call || endpoint->consumed;
                    }
            }
        }
        if (op == "transport.wait") {
            const auto previous = messages_.find(key);
            if (previous == messages_.end())
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/args/ticket", "unknown transport ticket"});
            const auto & sides = previous->second.endpoints;
            const auto side = std::ranges::find_if(sides, [&](const auto & endpoint) { return endpoint && endpoint->group == group; });
            if (side == sides.end() || candidate.waiting[static_cast<std::size_t>(side - sides.begin())])
                return invalid_value("transport wait repeats a consumer or changes owner", "/args/ticket");
            if (const auto * execution = call.find("execution")) {
                const auto expected = (*side)->execution.at("operation").get<std::string>() + "_wait";
                if (execution->at("operation") != expected)
                    return invalid_value("wait context operation does not match its post", "/args/record/execution/operation");
                if (priming_ && execution->at("in_flow").get<bool>())
                    return invalid_value("native startup cannot submit a timed wait", "/args/record/execution/in_flow");
            }
            candidate.waiting[static_cast<std::size_t>(side - sides.begin())] = true;
            continue;
        }
        const auto & descriptor = call.at("descriptor");
        const auto receiving = descriptor.at("receiving").get<bool>();
        const auto side = receiving ? 1U : 0U;
        const auto route = std::pair{transport_route(key), receiving};
        const auto next = next_posts_.find(route);
        auto position = positions.try_emplace(route, next == next_posts_.end() ? 0 : next->second).first;
        const auto sequence = key[4].get<std::int64_t>();
        if (sequence != position->second || sequence == INT64_MAX)
            return invalid_value("transport sequence must be consecutive on its route", "/args/sequence");
        ++position->second;
        if (candidate.descriptors[side])
            return invalid_value("transport post repeats a live endpoint", "/args/sequence");
        const auto * counterpart = candidate.descriptors[1 - side];
        if (counterpart && (counterpart->at("dtype") != descriptor.at("dtype")
            || counterpart->at("elements") != descriptor.at("elements")
            || counterpart->at("shape") != descriptor.at("shape")
            || counterpart->at("element_bytes") != descriptor.at("element_bytes")))
            return invalid_value("transport endpoints disagree on operand geometry", "/args/operand");
        candidate.descriptors[side] = &descriptor;
        const auto & execution = call.at("execution");
        const auto operation = execution.at("operation").get<std::string>();
        if ((side == 1 && operation != "recv" && operation != "irecv")
            || (side == 0 && operation != "send" && operation != "isend"))
            return invalid_value("native transport operation differs from direction", "/args/direction");
        if (priming_ && execution.at("in_flow").get<bool>())
            return invalid_value("native startup cannot submit timed transport work", "/args/operand/binding");
        const auto source = call.at("source").get<std::string>();
        const auto target = call.at("target").get<std::string>();
        if (key[0] != "pd" && actors_.at(source).instance != actors_.at(target).instance)
            return invalid_value("CPU transport crosses native worlds", "/args/peer");
    }
    return {};
}

Result<void> CpuMessages::call(std::size_t call, const std::string & group, const StructuredValue & message) {
    if (message.at("kind") == "transport.post") return post(call, group, message);
    return wait(call, group, message);
}

Result<void> CpuMessages::notify(std::size_t event) {
    const auto found = completions_.find(event);
    if (found == completions_.end()) return {};
    for (const auto & completion : found->second) {
        auto & message = messages_.at(completion.key);
        auto & endpoint = *message.endpoints[completion.endpoint];
        if (completion.phase == Phase::Post)
            observe(completion.key, endpoint, {{ "phase", "post" }, { "event", wire_ordinal(event) }, { "descriptor", endpoint.descriptor }, { "execution", endpoint.execution }});
        else if (completion.phase == Phase::Ready) {
            const auto posts = message.posts(timeline_);
            if (!posts) return std::unexpected(posts.error());
            if (auto published = publish_ready(completion.key, endpoint, *posts); !published) return published;
        } else if (completion.phase == Phase::Consume) {
            if (auto consumed = consume(completion.key, endpoint); !consumed) return consumed;
        }
        if (completion.call) replies_.emplace_back(*completion.call, StructuredValue{{ "key", completion.key }});
    }
    completions_.erase(found);
    return {};
}

Result<std::vector<std::pair<std::size_t, StructuredValue>>> CpuMessages::take_replies() {
    for (auto message = messages_.begin(); message != messages_.end();) {
        if (!std::ranges::all_of(message->second.endpoints, [](const auto & endpoint) { return endpoint && endpoint->consumed; })) {
            ++message;
            continue;
        }
        for (const auto & endpoint : message->second.endpoints) {
            for (const auto & lease : {endpoint->posted, endpoint->returned, endpoint->wait_return, endpoint->ready_event})
                if (lease) if (auto result = timeline_.release(*lease); !result) return std::unexpected(result.error());
        }
        message = messages_.erase(message);
    }
    return std::exchange(replies_, {});
}

bool CpuMessages::shutdown_ready() const {
    return completions_.empty() && messages_.empty();
}

StructuredValue CpuMessages::summary() const {
    const auto basis = times_.conditions() ? "checked_execution_inputs"
        : times_.modeled() ? "independent_service_costs_outside_native_startup" : "given_service_duration_outside_native_startup";
    return {{ "cpu_protocol", {{ "service_intervals", wire_ordinal(service_count_) }, { "ready_endpoints", wire_ordinal(ready_count_) }, { "consumptions", wire_ordinal(consumed_count_) },
                               { "timing_basis", basis }} }};
}

} // namespace prologue
