#include "core/serving/controller/native.hpp"
#include "core/contracts/serving.hpp"


#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>

#include "core/performance/work_features.hpp"
#include "core/serving/service_times.hpp"

namespace prologue {

NativeController::NativeController(std::vector<Request> requests, std::span<const NativeInstance> instances, ControlPeer & peer, CanonicalJson prefixes,
                                   Timeline & timeline, ServiceTimes & times, ResourceObserver * observer, ControlObserver * control_observer)
    : requests_(std::move(requests)),
      peer_(peer),
      timeline_(timeline),
      times_(times),
      observer_(observer),
      control_observer_(control_observer),
      cpu_(timeline, times, control_observer) {
    PeerConfigure configuration{ {}, requests_, std::move(prefixes), control_observer_ != nullptr };
    for (const auto & instance : instances) {
        inputs_.emplace(instance.id, Input{ RequestDelivery(requests_, instance.ingress) });
        auto & bindings = configuration.instances.emplace_back(PeerConfigure::Instance{ instance.id,
                                                                                        {},
                                                                                        instance.settings,
                                                                                        instance.prefill_chunk_tokens,
                                                                                        instance.mixed_batches,
                                                                                        instance.expert_routes,
                                                                                        instance.microbatch_requests });
        for (const auto & participant : instance.participants) {
            groups_.emplace(participant.group, Participant{ participant.resources, participant.graphs, participant.dependencies });
            completed_.try_emplace(participant.group);
            instances_.emplace(participant.group, instance.id);
            cpu_.add_actor(participant.group, { instance.id, participant.control });
            bindings.groups.emplace_back(participant.group, participant.rank);
        }
    }
    if (auto * observed = times_.conditions()) {
        std::vector<std::string> names;
        for (const auto & [name, _] : groups_) names.push_back(name);
        observed->bind(names);
    }

    if (control_observer_) control_observer_->initialized(configuration_record(configuration), requests_record(requests_), control_clock_epoch_ns);
    peer_.send(std::move(configuration));

    // No workload is delivered while native participants establish their empty control state.
    bool initialized = false;
    std::map<std::string, std::string> ingress_groups;
    while (idle_.size() != groups_.size()) {
        auto message = receive_call();
        if (std::holds_alternative<PeerWaiting>(message)) {

            // Pipeline peers can wait for their next metadata round while each ingress is already parked at idle.
            if (initialized && ingress_groups.size() == inputs_.size() && std::ranges::all_of(ingress_groups, [&](const auto & entry) {
                    const auto idle = idle_.find(entry.second);
                    return idle != idle_.end() && idle->second.has_value();
                }))
                break;
            throw std::logic_error("native priming stopped before every participant reported idle");
        }
        if (std::holds_alternative<PeerReady>(message)) {
            initialized = true;
            continue;
        }
        const auto & call = std::get<PeerCall>(message);
        const auto & name = call.group;
        const auto identity = call.id;
        if (const auto * cpu = std::get_if<CpuCall>(&call.payload)) {
            if (!cpu_call(identity, name, *cpu)) throw std::logic_error("startup CPU work requires service timing");
        }
        else if (const auto * idle = std::get_if<ActorIdle>(&call.payload)) { reach_idle(name, identity, idle->waiting); }
        else if (std::holds_alternative<ReadInput>(call.payload)) {
            ingress_groups.insert_or_assign(instances_.at(name), name);
            reply(identity, AdvanceInput{ 0, {} });
        }
        else if (std::holds_alternative<RequestClock>(call.payload)) { reply(identity, timeline_.now_ns()); }
        else if (const auto * protocol = std::get_if<NativeProtocol>(&call.payload)) {
            if (control_observer_) control_observer_->native_protocol(name, protocol->record, timeline_.now_ns());
            reply(identity, {});
        }
        else { reply(identity, resource_call(name, std::get<ResourceCall>(call.payload))); }
    }
    cpu_.prime();
}

std::expected<void, ExternalGapInfo> NativeController::cpu_call(std::size_t call, const std::string & group, const CpuCall & message) {
    if (std::visit([](const auto & payload) { return payload.execution.in_flow; }, message)) idle_.erase(group);
    const auto result = cpu_.call(call, group, message);
    if (!result) return result;
    release_cpu();
    return {};
}

bool NativeController::release_cpu() {
    auto replies = cpu_.take_replies();
    for (auto & [call, result] : replies) reply(call, std::move(result));
    return !replies.empty();
}

PeerMessage NativeController::receive_call() {
    if (std::exchange(peer_waiting_, false)) return PeerWaiting{};
    send_turn(true);
    auto message = peer_.receive();
    if (const auto * failure = std::get_if<PeerFailure>(&message)) throw std::runtime_error(failure->error);
    if (const auto * call = std::get_if<PeerCall>(&message)) peer_waiting_ = call->waiting;
    if (std::holds_alternative<PeerResetDone>(message)) throw std::invalid_argument("unexpected native reset acknowledgement");
    return message;
}

void NativeController::send_turn(bool next) {
    if (!next && !reply_) return;
    peer_.send(PeerTurn{ next, std::exchange(reply_, std::nullopt) });
}

void NativeController::reply(std::size_t call, PeerReply result) {
    // Only the final reply can carry the next turn without overtaking earlier replies.
    peer_waiting_ = false;
    send_turn(false);
    reply_.emplace(call, std::move(result));
}

void NativeController::reach_idle(const std::string & group, std::size_t call, bool waiting) {

    // Native ingress sleeps on its own idle boundary; peers finish their current turns independently.
    idle_.insert_or_assign(group, waiting ? std::optional(call) : std::nullopt);
}

bool NativeController::release_idle(const std::string & instance) {
    bool resumed = false;
    for (auto group = idle_.begin(); group != idle_.end();) {
        if (instances_.at(group->first) != instance) {
            ++group;
            continue;
        }
        if (group->second) {
            reply(*group->second, {});
            resumed = true;
        }
        group = idle_.erase(group);
    }
    return resumed;
}

std::expected<std::optional<ServingAction>, ServingGap> NativeController::plan(std::int64_t now_ns) {
    while (!done()) {
        auto notices = resolve_notifications();
        if (!notices) return std::unexpected(ServingGap(std::move(notices.error())));
        flush_inputs(now_ns);

        auto message = receive_call();
        if (std::holds_alternative<PeerWaiting>(message)) {
            if (!try_shutdown()) return std::nullopt;
        }
        else if (auto * call = std::get_if<PeerCall>(&message)) {
            auto action = handle_message(std::move(*call), now_ns);
            if (!action || *action) return action;
        }
        else throw std::invalid_argument("unexpected native ready frame during serving");
    }
    return std::nullopt;
}

void NativeController::flush_inputs(std::int64_t now_ns) {
    for (auto & [instance, input] : inputs_) {
        const bool arrived = input.delivery.ready(now_ns);

        // Real progress wakes either park; consume it only when a sleeping native actor actually resumes.
        if (!shutdown_ && (arrived || input.woken) && release_idle(instance)) input.woken = false;
        if (!input.call) continue;

        if (input.return_ns && *input.return_ns < now_ns) throw std::invalid_argument("native input read reached after its observed return");

        // A measured read completes at its own boundary; it never prescribes which requests or batch to choose.
        const bool expired = input.poll_deadline_ns && *input.poll_deadline_ns <= now_ns;

        // Resource progress wakes internal waits. The native socket poll wakes for a message or its own timeout.
        const bool progress = input.woken && !input.poll_deadline_ns;
        const bool ready = input.return_ns ? *input.return_ns == now_ns : arrived || progress || expired || !input.waiting;
        if (ready) {
            const auto arrivals = input.delivery.take(now_ns);
            const bool in_flow = input.in_flow || !arrivals.empty();

            // The first nonempty pull enters serving; idle polls after local drain remain observable outside it.
            if (control_observer_)
                control_observer_->input_read(input_record(input.identity, input.trace_context), arrivals, in_flow, now_ns, input.poll_deadline_ns);
            reply(*input.call, AdvanceInput{ now_ns, arrivals });
            input.call.reset();
            input.return_ns.reset();
            input.poll_deadline_ns.reset();

            // Peers can publish midway through a PP round; keep that wake until the next declared wait consumes it.
            if (input.waiting) input.woken = false;
        }
    }
}

// True when draining or shutdown released a peer and the controller should poll again.
bool NativeController::try_shutdown() {
    if (shutdown_ || !timeline_.done() || !running_calls_.empty() || !pending_reads_.empty()
        || std::ranges::any_of(inputs_, [](const auto & entry) { return entry.second.return_ns.has_value(); })
        || !std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.size() == requests_.size(); }))
        return false;

    if (idle_.size() != groups_.size()) {

        // Native peers can need another empty control turn before their final idle housekeeping.
        std::set<std::string> draining;
        for (const auto & [group, _] : groups_) {
            if (!idle_.contains(group)) draining.insert(instances_.at(group));
        }
        bool resumed = false;
        for (auto & [instance, input] : inputs_) {
            if (draining.contains(instance) && input.call) {
                input.woken = true;
                resumed = true;
            }
        }
        for (auto & [group, idle_call] : idle_) {
            if (idle_call && draining.contains(instances_.at(group))) {
                reply(*idle_call, {});
                idle_call.reset();
                resumed = true;
            }
        }
        return resumed;
    }
    if (!cpu_.shutdown_ready()) return false;

    // All native actors are suspended after serving cleanup, and no execution work can still release a caller.
    send_turn(false);
    peer_.send(PeerShutdown{});
    for (auto & [_, input] : inputs_) input.call.reset();
    idle_.clear();
    shutdown_ = true;
    return true;
}

void NativeController::receive_input(std::size_t identity, const std::string & name, const ReadInput & message, std::int64_t now_ns) {
    auto & input = inputs_.at(instances_.at(name));
    input.call = identity;
    input.waiting = message.waiting;
    input.in_flow = message.in_flow;
    input.trace_context = message.trace_context;
    auto * observed = times_.conditions();
    if (observed || control_observer_) {
        std::set<std::string> received;
        for (const auto request : input.delivery.delivered()) received.insert(requests_[request].id);
        input.identity = { instances_.at(name), message.context, std::move(received) };
    }
    const auto condition = observed ? observed->input(name, input.identity, input.in_flow) : std::nullopt;
    if (condition) {
        input.return_ns = std::max(now_ns, condition->begin_ns);
        if (*input.return_ns > condition->end_ns) throw std::invalid_argument("native input entered after its supplied return window");
    }
    else if (message.deadline) {

        // An ordinary timed socket poll can wake early when a request or a peer becomes ready.
        input.poll_deadline_ns = message.deadline;
    }
}

void NativeController::declare_notification(std::size_t identity, const std::string & name, const DeclareNotice & message) {
    const auto & input = inputs_.at(instances_.at(name));
    const auto request = message.request;
    if (!input.delivery.delivered().contains(request)) throw std::invalid_argument("notification owner was not delivered to this instance");
    if (std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.contains(request); }))
        throw std::invalid_argument("notification belongs to an already completed request");

    const auto event = notification_event(message.key, request);
    auto & notice = notices_.at(event);
    if (notice.call) throw std::invalid_argument("notification declared twice: " + message.key.name);
    std::set<std::size_t> prerequisites;
    for (const auto & dependency : message.after) prerequisites.insert(notification_event(dependency, request));
    notice.call = identity;
    notice.signals = message.signals;
    notice.prerequisites.assign(prerequisites.begin(), prerequisites.end());
    pending_notices_.insert(event);
}

std::expected<std::optional<ServingAction>, ServingGap> NativeController::handle_message(PeerCall call, std::int64_t now_ns) {
    const auto & name = call.group;
    const auto identity = call.id;
    return std::visit(
        [&](auto & message) -> std::expected<std::optional<ServingAction>, ServingGap> {
            using T = std::decay_t<decltype(message)>;
            if constexpr (std::is_same_v<T, CpuCall>) {
                auto result = cpu_call(identity, name, message);
                if (!result) return std::unexpected(ServingGap(std::move(result.error())));
            }
            else if constexpr (std::is_same_v<T, ReadInput>) { receive_input(identity, name, message, now_ns); }
            else if constexpr (std::is_same_v<T, WakeActors>) {
                for (const auto & group : message.groups) inputs_.at(instances_.at(group)).woken = true;
            }
            else if constexpr (std::is_same_v<T, DeclareNotice>) { declare_notification(identity, name, message); }
            else if constexpr (std::is_same_v<T, ActionValues>) {
                if (!control_observer_ || !timeline_.completed(message.boundary))
                    throw std::invalid_argument("value observation requires a completed boundary");
                control_observer_->observed_values(name, message.boundary, message.values, now_ns);
                reply(identity, {});
            }
            else if constexpr (std::is_same_v<T, ReadResult>) {
                const auto boundary = read_boundary(name, message.boundary);
                if (control_observer_) control_observer_->queried(name, boundary, message.result, message.clocks, now_ns);
                pending_reads_.at(name).reply = identity;
                release_reads();
            }
            else if constexpr (std::is_same_v<T, CheckCompletion>) {
                const auto boundary = read_boundary(name, message.boundary);
                const auto producer = completion_event(message.signal);
                if (!producer) throw std::invalid_argument("native completion reference has no live producer: " + message.signal);
                const auto event = *producer;
                const bool completed = timeline_.completed(event);
                if (completed) {
                    timeline_.observe(event, boundary);
                    groups_.at(name).dependencies.observe_completion(event);
                }
                else observed_[event].insert(instances_.at(name));
                if (control_observer_) control_observer_->completion_read(name, boundary, message.signal, event, completed, now_ns);
                reply(identity, completed);
            }
            else if constexpr (std::is_same_v<T, ObserveCompletion>) {
                const auto boundary = read_boundary(name, message.boundary);
                timeline_.observe(message.event, boundary);
                groups_.at(name).dependencies.observe_completion(message.event);
                reply(identity, {});
            }
            else if constexpr (std::is_same_v<T, DescribeAction>) {
                auto layouts = groups_.at(name).graphs.outputs(message.action, message.condition, message.parameters);
                if (!layouts) return std::unexpected(ServingGap(std::move(layouts.error())));
                reply(identity, std::move(*layouts));
            }
            else if constexpr (std::is_same_v<T, ActorStopped>) {
                if (completed_.at(name).size() != requests_.size()) throw std::invalid_argument("native participant stopped with unfinished requests");
                stopped_.insert(name);
            }
            else if constexpr (std::is_same_v<T, ActorIdle>) { reach_idle(name, identity, message.waiting); }
            else if constexpr (std::is_same_v<T, ServingAction>) {
                if (pending_reads_.contains(name)) throw std::invalid_argument("native action precedes its read result: " + name);
                idle_.erase(name);
                message.task.sequence = next_action_++;
                running_calls_.emplace(message.task, identity);
                return std::optional(std::move(message));
            }
            else if constexpr (std::is_same_v<T, RequestClock>) { reply(identity, timeline_.now_ns()); }
            else if constexpr (std::is_same_v<T, NativeProtocol>) {
                if (control_observer_) control_observer_->native_protocol(name, message.record, timeline_.now_ns());
                reply(identity, {});
            }
            else if constexpr (std::is_same_v<T, ResourceCall>) { reply(identity, resource_call(name, message)); }
            return std::nullopt;
        },
        call.payload);
}

ResourceReply NativeController::resource_call(const std::string & group, const ResourceCall & message) {
    auto & participant = groups_.at(group);
    auto & input = inputs_.at(instances_.at(group));
    const auto delivered = [&](std::size_t id) {
        if (!input.delivery.delivered().contains(id)) throw std::invalid_argument("resource request was not delivered to this instance");
    };
    std::visit(
        [&](const auto & request) {
            using T = std::decay_t<decltype(request)>;
            if constexpr (std::is_same_v<T, BindSlot> || std::is_same_v<T, BindPrefix> || std::is_same_v<T, ReleaseRequest>) delivered(request.request);
            else if constexpr (std::is_same_v<T, AllocateSlots>) {
                for (const auto & demand : request.demands) delivered(demand.request);
            }
        },
        message.request);
    auto result = participant.resources.apply(message.request);

    // Another participant may write this pool before its owner's next action; do not defer invalidation to that action.
    const auto changes = participant.resources.take_changes();
    participant.dependencies.invalidate(changes, timeline_);
    if (changes.capacity_increased) input.woken = true;
    if (observer_) observer_->applied(group, message.record, resource_record(result), changes, timeline_.now_ns());
    return result;
}

std::size_t NativeController::read_boundary(const std::string & group, std::size_t boundary) const {
    const auto & read = pending_reads_.at(group);
    if (boundary != read.boundary || timeline_.now_ns() != read.time_ns)
        throw std::invalid_argument("nonblocking native read left its actual return boundary: " + group);
    return read.boundary;
}

std::optional<std::size_t> NativeController::completion_event(const std::string & signal) const {
    for (const auto & [_, owner] : groups_) {
        if (const auto event = owner.dependencies.signal(signal)) return *event;
    }
    return std::nullopt;
}

std::expected<void, ExternalGapInfo> NativeController::resolve_notifications() {
    for (auto pending = pending_notices_.begin(); pending != pending_notices_.end();) {
        auto & notice = notices_.at(*pending);
        std::set<std::size_t> prerequisites(notice.prerequisites.begin(), notice.prerequisites.end());
        bool submitted = true;
        for (const auto & signal : notice.signals) {
            const auto event = completion_event(signal);
            if (!event) {
                submitted = false;
                break;
            }
            prerequisites.insert(*event);
        }
        if (!submitted) {
            ++pending;
            continue;
        }

        // Bind when graph producers exist, before advancing time or waiting for the enclosing CPU return.
        notice.prerequisites.assign(prerequisites.begin(), prerequisites.end());
        if (auto * observed = times_.conditions()) {
            timeline_.resolve(*pending, notice.prerequisites, Relation::Signal, observed->notification(notice.identity), std::nullopt);
        }
        else {
            const ExternalService work{ notice.identity.name };
            const WorkFeatures features(Parameters{
                { "dependencies", static_cast<std::int64_t>(prerequisites.size()) }
            });
            auto ns = times_.external(notice.identity.group, work, WorkKind::Transfer, features);
            if (!ns) return std::unexpected(std::move(ns.error()));
            timeline_.resolve(*pending, notice.prerequisites, Relation::Signal, std::nullopt, *ns);
        }
        notice.signals.clear();
        pending = pending_notices_.erase(pending);
    }
    return {};
}

std::size_t NativeController::notification_event(const NotificationKey & identity, std::size_t request) {
    if (!groups_.contains(identity.group)) throw std::invalid_argument("notification refers to an unknown participant");
    const auto found = notification_ids_.find(identity);
    if (found != notification_ids_.end()) {
        if (notices_.at(found->second).request != request) throw std::invalid_argument("notification changes its request owner");
        return found->second;
    }

    // Receivers may declare their dependencies before the asynchronous producers have submitted work.
    const auto event = timeline_.defer();
    notification_ids_.emplace(identity, event);
    notices_.emplace(event, CompletionNotice{ identity, request, {}, {}, {} });
    if (control_observer_) control_observer_->notification_declared(notification_record(identity), event);
    return event;
}

void NativeController::release_notifications(std::size_t request) {

    // A sender may finish before its receivers register; retirement waits for every participant's native cleanup.
    if (!std::ranges::all_of(completed_, [&](const auto & entry) { return entry.second.contains(request); })) return;
    std::erase_if(notices_, [&](const auto & entry) {
        const auto & [event, notice] = entry;
        if (notice.request != request) return false;
        if (!timeline_.completed(event)) throw std::invalid_argument("native request completed with a pending notification");
        notification_ids_.erase(notice.identity);
        return true;
    });
}

void NativeController::append_retained_events(std::vector<std::size_t> & events) const {
    cpu_.append_retained_events(events);
    for (const auto & [_, read] : pending_reads_) {
        events.push_back(read.boundary);
        events.push_back(read.caller_returned);
    }

    // Retain notifications while their request is live, including later registrations by another participant.
    for (const auto & [event, _] : notices_) events.push_back(event);
}

bool NativeController::notify(std::size_t event) {
    cpu_.notify(event);
    bool released = release_cpu();
    released = release_reads() || released;

    const auto notification = notices_.find(event);
    if (notification != notices_.end()) {
        const auto & notice = notification->second;
        if (control_observer_) control_observer_->notification_ready(notification_record(notice.identity), event, notice.prerequisites, timeline_.now_ns());
        reply(*notice.call, NoticeEvent{ event });
        released = true;
    }

    const auto observed = observed_.find(event);
    if (observed == observed_.end()) return released;

    // Completion wakes its actual observers, not every instance that happens to be polling.
    for (const auto & instance : observed->second) inputs_.at(instance).woken = true;
    observed_.erase(observed);
    return true;
}

bool NativeController::release_reads() {
    bool released = false;
    for (auto read = pending_reads_.begin(); read != pending_reads_.end();) {
        if (!read->second.reply || !timeline_.completed(read->second.caller_returned)) {
            ++read;
            continue;
        }

        // Sampling and caller continuation are distinct; post-read work must finish before native decisions continue.
        reply(*read->second.reply, {});
        read = pending_reads_.erase(read);
        released = true;
    }
    return released;
}

void NativeController::finish(const ServingAction & action, std::size_t returned_event, std::size_t caller_returned_event, std::int64_t completed_ns,
                              const std::map<std::string, StorageBinding> & values) {
    const auto call = running_calls_.at(action.task);
    auto & completed = completed_.at(action.task.group);
    auto & input = inputs_.at(instances_.at(action.task.group));
    for (const auto & output : action.outputs) {
        const auto request = output.request;
        if (!input.delivery.delivered().contains(request)) throw std::invalid_argument("native action published an undelivered request");

        // Publishing a final token can precede native resource cleanup and the result call's return.
        if (!output.emits_output && output.finished) {
            if (!completed.insert(request).second) throw std::invalid_argument("native action completed a request twice");
            input.woken = true;
            release_notifications(request);
        }
    }

    // Native results belong to this actual return, not to the source template's observed effects.
    if (control_observer_) control_observer_->observed_values(action.task.group, returned_event, outputs_record(action.outputs), completed_ns);

    // Identity is available at CPU return; actual data readiness remains in the execution graph.
    ActionReturned returned{ completed_ns, values, {}, {} };
    if (action.name == "query") {
        pending_reads_.emplace(action.task.group, PendingRead{ returned_event, completed_ns, caller_returned_event, {} });
        returned.read_boundary = returned_event;
    }
    if (control_observer_) returned.observation = returned_event;
    reply(call, std::move(returned));
    running_calls_.erase(action.task);
}

std::optional<std::int64_t> NativeController::next_wakeup_ns(std::int64_t now_ns) const {
    std::optional<std::int64_t> next;
    for (const auto & [_, input] : inputs_) {

        // Arrivals and measured read returns wake control independently; elapsed boundaries cannot stall the clock.
        for (const auto boundary : { input.delivery.next_ns(), input.return_ns, input.poll_deadline_ns }) {
            if (boundary && *boundary > now_ns && (!next || *boundary < *next)) next = boundary;
        }
    }
    return next;
}

bool NativeController::done() const { return stopped_.size() == groups_.size() && running_calls_.empty() && pending_reads_.empty(); }
std::size_t NativeController::free_pages() const {
    std::size_t pages = 0;
    for (const auto & [name, group] : groups_) pages += group.resources.free_pages();
    return pages;
}
std::size_t NativeController::request_count() const { return requests_.size(); }
const Request & NativeController::request(std::size_t identity) const { return requests_.at(identity); }
CpuProtocolSummary NativeController::cpu_summary() const { return cpu_.summary(); }

} // namespace prologue
