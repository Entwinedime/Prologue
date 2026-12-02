#include "core/contracts/checked_duration.hpp"

#include "core/serving/execution/timeline.hpp"
#include "core/serving/execution/poll_margins.hpp"

#include "core/graph/dependency_order.hpp"

#include <algorithm>
#include <cassert>
#include <limits>
#include <string>

namespace prologue {
namespace {

class SubmissionRoots {
public:
    explicit SubmissionRoots(const EventAdjacency & incoming) : incoming_(incoming), roots_(incoming.size()) {}

    const std::vector<std::size_t> & at(std::size_t event) {
        auto & result = roots_[event];
        if (!result.empty()) return result;
        const auto parents = incoming_[event];
        if (parents.empty()) result.push_back(event);
        else {
            for (const auto parent : parents) {
                const auto & roots = at(parent);
                result.insert(result.end(), roots.begin(), roots.end());
            }
            std::ranges::sort(result);
            const auto duplicates = std::ranges::unique(result);
            result.erase(duplicates.begin(), duplicates.end());
        }
        return result;
    }

private:
    const EventAdjacency & incoming_;
    std::vector<std::vector<std::size_t>> roots_;
};

} // namespace

Timeline::Timeline(std::vector<Resource> resources, ExecutionObserver * observer,
                   PollMargins * poll_margins, std::int64_t max_same_ns_events)
    : resources_(std::move(resources)), tails_(resources_.size()), queued_(resources_.size()),
      stream_last_completed_(resources_.size()), observer_(observer),
      poll_margins_(poll_margins), budget_limit_(max_same_ns_events) {}

const Timeline::EventSlot * Timeline::find(std::size_t identity) const {
    const auto position = live_.find(identity);
    return position == live_.end() ? nullptr : &slots_[position->second];
}

Timeline::Event & Timeline::at(std::size_t identity) {
    return *find(identity)->event;
}

Result<const Timeline::EventSlot *> Timeline::qualify(const LeaseId & lease) const {
    if (lease.event_index < slots_.size()) {
        const auto & slot = slots_[lease.event_index];
        if (slot.event && slot.generation == lease.generation && slot.owners.contains({lease.owner_kind, lease.owner_key}))
            return &slot;
    }
    return std::unexpected(Diagnostic{ErrorCode::stale_generation, "/lease", "event lease is stale or belongs to another owner"});
}

Result<LeaseId> Timeline::acquire(std::size_t event, LeaseOwnerKind kind, std::uint64_t owner_key) {
    auto * slot = find(event);
    if (!slot) return std::unexpected(Diagnostic{ErrorCode::stale_generation, "/lease", "event is no longer live"});
    if (!slot->owners.emplace(kind, owner_key).second)
        return invalid_value("event lease owner already registered", "/lease");
    ++active_leases_;
    return LeaseId{live_.find(event)->second, slot->generation, kind, owner_key};
}

Result<std::size_t> Timeline::trace_id(const LeaseId & lease) const {
    return qualify(lease).transform([](const auto * slot) { return slot->trace_id; });
}

Result<CompletedFrontier> Timeline::frontier(const LeaseId & lease) const {
    auto slot = qualify(lease);
    if (!slot) return std::unexpected(std::move(slot.error()));
    const auto time = (*slot)->event->completed_ns;
    if (!time) return invalid_value("event lease has no completed frontier", "/lease");
    return CompletedFrontier{*time, (*slot)->trace_id};
}

Result<void> Timeline::release(const LeaseId & lease) {
    const auto identity = trace_id(lease);
    if (!identity) return std::unexpected(identity.error());
    slots_[lease.event_index].owners.erase({lease.owner_kind, lease.owner_key});
    --active_leases_;
    reclaim(*identity);
    return {};
}

Result<std::size_t> Timeline::register_event(Event event) {
    if (!std::in_range<std::int64_t>(next_event_) ||
        (free_.empty() && !std::in_range<std::uint32_t>(slots_.size())))
        return invalid_value("event identity space exhausted");
    const auto index = free_.empty() ? static_cast<std::uint32_t>(slots_.size()) : free_.back();
    if (free_.empty()) slots_.emplace_back();
    else free_.pop_back();
    auto & slot = slots_[index];
    slot.trace_id = next_event_++;
    slot.event = std::move(event);
    live_.emplace(slot.trace_id, index);
    ++unfinished_;
    return slot.trace_id;
}

void Timeline::reclaim(std::size_t identity) {
    const auto position = live_.find(identity);
    if (position == live_.end()) return;
    const auto index = position->second;
    auto & slot = slots_[index];
    if (!slot.event->completed_ns || slot.event->queue_refs || !slot.owners.empty()) return;
    slot.event.reset();
    live_.erase(position);
    if (slot.generation != std::numeric_limits<std::uint32_t>::max()) {
        ++slot.generation;
        free_.push_back(index);
    }
}

StructuredValue StallOutcome::document() const {
    auto ids = StructuredValue::array();
    for (const auto id : frontier) ids.push_back(wire_ordinal(id));
    return {{"t", t}, {"consumed_budget", consumed_budget}, {"reason", reason}, {"frontier", std::move(ids)}};
}

Diagnostic Timeline::stall(std::string reason) {
    if (!stall_) {
        const auto consumed = std::max<std::int64_t>(1, consumed_budget_);
        stall_.emplace(StallOutcome{now_ns_, consumed, std::move(reason), {}});
        for (const auto & [id, index] : live_)
            if (!slots_[index].event->completed_ns) stall_->frontier.push_back(id);
        std::ranges::sort(stall_->frontier);
        revoke();
    }
    auto detail = canonical_utf8(stall_->document());
    return {ErrorCode::timeline_stalled, "/limits/max_same_ns_events", detail ? *std::move(detail) : stall_->reason};
}

Result<void> Timeline::charge(std::size_t count) {
    if (stall_) return std::unexpected(stall(stall_->reason));
    const auto limit = same_ns_event_limit(budget_limit_);
    if (!limit) return std::unexpected(limit.error());
    if (std::cmp_greater(count, *limit - consumed_budget_))
        return std::unexpected(stall("budget_exceeded"));
    consumed_budget_ += static_cast<std::int64_t>(count);
    return {};
}

void Timeline::move_to(Nanoseconds t) {
    if (t <= now_ns_) return;
    now_ns_ = t;
    consumed_budget_ = 0;
    microstep_ = 0;
}

Result<void> Timeline::next_microstep() {
    auto charged = charge();
    if (!charged) return charged;
    ++microstep_;
    return {};
}

Result<void> Timeline::pin_in_flight_state(std::size_t event) {
    const auto * slot = find(event);
    if (!slot || slot->event->completed_ns) return invalid_value("physical state requires an in-flight completion");
    if (slot->owners.contains({LeaseOwnerKind::in_flight_state, UINT64_MAX})) return {};
    return acquire(event, LeaseOwnerKind::in_flight_state, UINT64_MAX).transform([](const LeaseId &) {});
}

Result<std::optional<PollPosition>> Timeline::readiness(std::size_t event, PollGate gate, std::string_view readiness_id) {
    if (!poll_margins_) return std::nullopt;
    const auto * slot = find(event);
    if (!slot) return std::unexpected(Diagnostic{ErrorCode::stale_generation, "/poll_margins", "readiness producer is no longer live"});
    if (slot->event->completed_ns) return PollPosition{*slot->event->completed_ns, slot->event->completed_microstep};
    poll_margins_->watch(event, gate, readiness_id);
    return std::nullopt;
}

void Timeline::revoke() {
    if (poll_margins_ && !poll_snapshot_) {
        poll_snapshot_ = poll_margins_->document();
        poll_margins_->clear();
    }
    ready_ = {};
    commands_.clear();
    live_.clear();
    free_.clear();
    for (std::size_t index = 0; index < slots_.size(); ++index) {
        auto & slot = slots_[index];
        if (slot.event) {
            slot.event.reset();
            slot.owners.clear();
            if (slot.generation == std::numeric_limits<std::uint32_t>::max()) continue;
            ++slot.generation;
        }
        if (slot.generation != std::numeric_limits<std::uint32_t>::max())
            free_.push_back(static_cast<std::uint32_t>(index));
    }
    std::ranges::fill(tails_, LaneTail{});
    for (auto & stream : queued_) stream.clear();
    std::ranges::fill(stream_last_completed_, std::nullopt);
    active_leases_ = 0;
    unfinished_ = 0;
}

Result<std::vector<std::int64_t>> Timeline::replay(std::span<const std::int64_t> releases_ns, std::span<const TimedDependency> dependencies) {
    Timeline timeline({}, nullptr);
    for (std::size_t index = 0; index < releases_ns.size(); ++index) {
        auto deferred = timeline.defer();
        if (!deferred) return std::unexpected(std::move(deferred.error()));
    }
    for (const auto & edge : dependencies) {
        if (edge.source >= releases_ns.size() || edge.target >= releases_ns.size() || edge.delay_ns < 0)
            return invalid_value("a fixed dependency requires declared endpoints and a nonnegative duration");
        if (auto connected = timeline.connect(edge.source, edge.target, edge.delay_ns, Relation::Order); !connected)
            return std::unexpected(std::move(connected.error()));
    }

    // Release every boundary after installing its complete native prerequisites.
    for (std::size_t index = 0; index < releases_ns.size(); ++index) {
        if (auto released = timeline.resolve(index, {}, Relation::Control, {}, releases_ns[index]); !released)
            return std::unexpected(std::move(released.error()));
    }
    std::vector<std::int64_t> times(releases_ns.size());
    for (;;) {
        const auto event = timeline.advance();
        if (!event) return std::unexpected(event.error());
        if (!*event) break;
        times[(**event).event] = (**event).time_ns;
    }
    if (!timeline.done()) return std::unexpected(timeline.stall("fixed_execution_cycle"));
    return times;
}

Result<std::vector<std::size_t>> Timeline::insert(const CoarseGraph & graph, const GraphTiming & timing, std::span<const ExecutionInput> inputs, std::optional<EventOrder> declared_order) {
    const auto order = declared_order.value_or(EventOrder{.lane_order = wire_ordinal(next_event_)});
    const auto & work_ns = timing.work_ns;
    const auto & boundaries = timing.boundaries;
    if (work_ns.size() != graph.work().size()) return invalid_value("execution requires one service duration or completion condition per work interval");
    std::vector<std::size_t> resources;
    resources.reserve(graph.resources().size());
    for (const auto & resource : graph.resources()) {
        const auto found = std::ranges::find(resources_, resource);
        if (found == resources_.end()) return invalid_value("action uses an undeclared execution resource");
        resources.push_back(static_cast<std::size_t>(found - resources_.begin()));
    }
    for (const auto duration : work_ns) {
        if (duration && *duration < 0) return invalid_value("service duration must be nonnegative nanoseconds");
    }
    for (const auto & input : inputs) {
        if ((!input.completed && !find(input.source)) || input.target >= graph.events().size()) return invalid_value("undefined invocation input boundary");
    }
    std::vector<const BoundaryCondition *> conditions(boundaries.empty() ? 0 : graph.events().size());
    for (const auto & boundary : boundaries) {
        if (boundary.event >= graph.events().size() || (!boundary.window && !boundary.source_event))
            return invalid_value("invalid invocation boundary condition");
        if (const auto & window = boundary.window; window && (window->begin_ns < 0 || window->end_ns < std::max(now_ns_, window->begin_ns)))
            return invalid_value("invalid completion window for event " + std::to_string(boundary.event)
                                        + " at submission " + std::to_string(now_ns_));
        if (std::exchange(conditions[boundary.event], &boundary)) return invalid_value("duplicate invocation boundary condition");
    }

    for (std::size_t index = 0; index < graph.work().size(); ++index) {
        if (work_ns[index]) continue;
        const auto * finish = conditions.empty() ? nullptr : conditions[graph.work()[index].finish];
        if (!finish || !finish->window)
            return invalid_value("missing service cost and completion condition for work " + std::to_string(index)
                                        + " in scope " + std::to_string(graph.work()[index].scope));
    }

    std::vector<EventAdjacency::Edge> submissions;
    for (const auto & edge : graph.edges()) {
        if (edge.kind == Relation::Submission) submissions.emplace_back(edge.target, edge.source);
    }
    const auto launch_events = submissions.empty() ? 0 : graph.events().size();
    const EventAdjacency launches(launch_events, std::move(submissions));
    std::vector<const GraphWork *> stream_works(graph.events().size());
    std::vector<std::optional<std::size_t>> finishes(launch_events);
    for (const auto & work : graph.work()) {
        if (resources_[resources[work.resource]].kind == ResourceKind::Stream) stream_works[work.start] = &work;
    }
    std::vector<bool> accepted(graph.events().size());
    for (std::size_t event = 0; event < launch_events; ++event) {
        const auto * work = stream_works[event];
        if (!work || launches[event].empty()) continue;
        accepted[event] = true;
        while (const auto * continuation = stream_works[work->finish]) {
            if (!launches[continuation->start].empty() || continuation->resource != work->resource ||
                continuation->scope != work->scope || continuation->kind != WorkKind::Device ||
                work->kind != WorkKind::Device) break;
            accepted[continuation->start] = true;
            work = continuation;
        }
        finishes[event] = work->finish;
    }
    for (const auto * work : stream_works) {
        if (work && !accepted[work->start])
            return invalid_value("device work has no explicit submission or continuous accepted command");
    }

    // Check execution inputs before publishing boundaries; graph construction already established structural validity.
    const auto last_lane = graph.events().empty() ? 0 : wire_ordinal(graph.events().size() - 1);
    if (auto lane = checked_add(order.lane_order, last_lane, "/timeline/lane_order"); !lane)
        return std::unexpected(std::move(lane.error()));
    if (auto charged = charge(graph.events().size()); !charged) return std::unexpected(std::move(charged.error()));
    const auto offset = next_event_;
    std::vector<std::size_t> identities;
    identities.reserve(graph.events().size());
    for (const auto & event : graph.events()) {
        auto local_order = order;
        local_order.lane_order = order.lane_order + wire_ordinal(identities.size());
        auto identity = register_event(Event{.resource = resources[event.resource], .ready_ns = now_ns_, .order = local_order});
        if (!identity) return std::unexpected(std::move(identity.error()));
        identities.push_back(*identity);
    }
    work_count_ += graph.work().size();
    if (observer_) observer_->inserted(graph, identities, timing, now_ns_);
    for (std::size_t event = 0; event < conditions.size(); ++event) {
        const auto * boundary = conditions[event];
        if (!boundary) continue;
        if (const auto & window = boundary->window) {
            auto & node = at(offset + event);
            node.ready_ns = std::max(now_ns_, window->begin_ns);
            node.latest_ns = window->end_ns;
        }
        if (observer_) observer_->conditioned({ offset + event, boundary->window, boundary->source_event });
    }

    std::vector<bool> has_previous(graph.events().size()), has_next(graph.events().size());
    for (const auto & edge : graph.edges()) {
        if (auto connected = connect(offset + edge.source, offset + edge.target, 0, edge.kind); !connected)
            return std::unexpected(std::move(connected.error()));
        if (graph.events()[edge.source].resource == graph.events()[edge.target].resource) {
            has_previous[edge.target] = true;
            has_next[edge.source] = true;
        }
    }
    for (std::size_t index = 0; index < graph.work().size(); ++index) {
        const auto & work = graph.work()[index];

        // The communication channel charges collective service after its required peers are ready.
        if (work.kind == WorkKind::Collective) {
            auto & finish = at(offset + work.finish);
            ++finish.pending;
            ++finish.holds;
        } else if (auto connected = connect(offset + work.start, offset + work.finish, work_ns[index].value_or(0), Relation::Order); !connected) {
            return std::unexpected(std::move(connected.error()));
        }
        has_previous[work.finish] = true;
        has_next[work.start] = true;
    }
    SubmissionRoots origins(launches);
    for (std::size_t target = 0; target < launches.size(); ++target) {
        if (launches[target].empty()) continue;
        const auto resource = resources[graph.events()[target].resource];
        if (resources_[resource].kind != ResourceKind::Stream) continue;

        // Acceptance precedes asynchronous API execution; only explicit submission edges identify that queue origin.
        const auto & enqueues = origins.at(target);

        // Fences and event records are commands too, even when they carry no timed work.
        const auto command = next_command_++;
        commands_.emplace(command, Command{ resource, offset + finishes[target].value_or(target), enqueues.size() });
        for (const auto enqueue : enqueues) at(offset + enqueue).enqueues.push_back(command);
    }
    for (const auto & scope : graph.scopes()) {
        for (const auto & port : scope.ports) {
            if (port.rendezvous) {
                ++at(offset + port.event).pending;
                ++at(offset + port.event).holds;
            }
            if (port.wait) at(offset + port.wait->begin).waits.push_back({ resources[port.wait->resource], offset + port.event });
        }
    }
    for (const auto & input : inputs) {
        auto connected = input.completed
            ? connect(*input.completed, offset + input.target, input.relation)
            : connect(input.source, offset + input.target, 0, input.relation);
        if (!connected)
            return std::unexpected(std::move(connected.error()));
    }

    // Each serial resource continues from its own preceding invocation, without an all-resource barrier.
    const auto preceding = tails_;
    for (std::size_t event = 0; event < graph.events().size(); ++event) {
        const auto resource = resources[graph.events()[event].resource];
        if (!resources_[resource].serial) continue;
        if (!has_previous[event]) {
            if (const auto * completed = std::get_if<CompletedFrontier>(&preceding[resource])) {
                if (auto linked = connect(*completed, offset + event, Relation::Order); !linked)
                    return std::unexpected(std::move(linked.error()));
            } else if (const auto * active = std::get_if<LeaseId>(&preceding[resource])) {
                auto source = trace_id(*active);
                if (!source) return std::unexpected(std::move(source.error()));
                if (auto linked = connect(*source, offset + event, 0, Relation::Order); !linked)
                    return std::unexpected(std::move(linked.error()));
            }
        }
    }
    for (std::size_t event = 0; event < graph.events().size(); ++event) {
        const auto resource = resources[graph.events()[event].resource];
        if (!resources_[resource].serial || has_next[event]) continue;
        if (const auto * active = std::get_if<LeaseId>(&tails_[resource])) {
            if (auto released = release(*active); !released) return std::unexpected(std::move(released.error()));
        }
        auto lease = acquire(offset + event, LeaseOwnerKind::active_stream_frontier, 0);
        if (!lease) return std::unexpected(std::move(lease.error()));
        tails_[resource] = *lease;
    }
    for (const auto event : identities) {
        if (auto scheduled = schedule(event); !scheduled) return std::unexpected(std::move(scheduled.error()));
    }
    return identities;
}

Result<void> Timeline::connect(std::size_t source, std::size_t target, std::int64_t delay_ns, Relation relation, std::optional<std::size_t> activation) {
    auto & consumer = at(target);
    if (const auto completed = at(source).completed_ns) {
        const auto ready = checked_add(*completed, delay_ns, "/event_time_ns");
        if (!ready) return std::unexpected(ready.error());
        consumer.ready_ns = std::max(consumer.ready_ns, *ready);
    } else {
        ++consumer.pending;
        at(source).next.push_back({ target, delay_ns });
    }
    if (observer_) observer_->connected(source, target, relation, delay_ns, activation);
    return {};
}

Result<void> Timeline::connect(CompletedFrontier source, std::size_t target, Relation relation,
                               std::optional<std::size_t> activation) {
    auto & consumer = at(target);
    consumer.ready_ns = std::max(consumer.ready_ns, source.completed_ns);
    if (observer_) observer_->connected(source.trace_event_id, target, relation, 0, activation);
    return {};
}

Result<void> Timeline::observe(std::size_t source, std::size_t boundary) {
    const auto * source_event = find(source);
    const auto * boundary_event = find(boundary);
    if (!source_event || !boundary_event)
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "", "execution event is no longer live"});
    const auto producer = source_event->event->completed_ns;
    const auto returned = boundary_event->event->completed_ns;
    if (!producer || !returned || *producer > *returned || *returned != now_ns_ || source == boundary)
        return invalid_value("read observation requires an already completed producer at the current return boundary");

    // Successful reads establish knowledge after execution; they never wait for a pending producer.
    if (observer_) observer_->connected(source, boundary, Relation::Observation, 0, {});
    return {};
}

Result<std::size_t> Timeline::defer(std::optional<EventOrder> declared_order) {
    if (auto charged = charge(); !charged) return std::unexpected(std::move(charged.error()));
    const auto order = declared_order.value_or(EventOrder{.lane_order = wire_ordinal(next_event_)});
    return register_event(Event{.pending = 1, .holds = 1, .ready_ns = now_ns_, .order = order});
}

Result<void> Timeline::resolve(std::size_t event, std::span<const std::size_t> sources, Relation relation, std::optional<TimeWindow> window,
                       ServiceDuration service_ns) {
    auto * found = find(event);
    if (!found) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "", "execution event is no longer live"});
    auto & target = *found->event;
    if (target.holds == 0 || target.completed_ns) return invalid_value("communication completion is not awaiting peers");
    if ((service_ns && *service_ns < 0) || (!service_ns && !window))
        return invalid_value("external service requires nonnegative nanoseconds or an explicit completion window");
    if (window && (window->begin_ns < 0 || window->end_ns < window->begin_ns || target.latest_ns))
        return invalid_value("boundary requires one ordered nonnegative time window");

    auto ready_ns = window ? std::max(target.ready_ns, window->begin_ns) : target.ready_ns;
    const auto delay = service_ns.value_or(0);
    if (sources.empty()) {
        const auto ready = checked_add(now_ns_, delay, "/event_time_ns");
        if (!ready) return std::unexpected(ready.error());
        ready_ns = std::max(ready_ns, *ready);
    }
    for (const auto source : sources) {
        const auto * producer = find(source);
        if (!producer || source == event) return invalid_value("invalid cross-action communication input");
        if (const auto completed = producer->event->completed_ns) {
            const auto ready = checked_add(*completed, delay, "/event_time_ns");
            if (!ready) return std::unexpected(ready.error());
            ready_ns = std::max(ready_ns, *ready);
        }
    }

    target.ready_ns = ready_ns;
    if (window) {
        target.latest_ns = window->end_ns;
        if (observer_) observer_->conditioned({event, window});
    }
    for (const auto source : sources) {
        auto & producer = at(source);
        if (!producer.completed_ns) {
            ++target.pending;
            producer.next.push_back({event, delay});
        }
        if (observer_) observer_->connected(source, event, relation, delay, {});
    }
    --target.holds;
    --target.pending;
    return schedule(event);
}

Result<void> Timeline::schedule(std::size_t event) {
    auto & node = at(event);
    if (node.pending != 0 || node.completed_ns || node.scheduled) return {};

    // A late-resolved external hold cannot schedule a boundary in the executor's past.
    node.ready_ns = std::max(node.ready_ns, now_ns_);

    // Measurements constrain time, never waive dependencies or turn a late boundary into a shifted success.
    if (node.latest_ns && node.ready_ns > *node.latest_ns)
        return invalid_value("boundary " + std::to_string(event) + " requires " + std::to_string(*node.latest_ns) + " ns but dependencies permit "
                                 + std::to_string(node.ready_ns) + " ns");
    node.scheduled = true;
    ++node.queue_refs;
    ready_.emplace(node.ready_ns, node.order, live_.find(event)->second, event);
    return {};
}

Result<std::optional<EventCompletion>> Timeline::advance(std::optional<std::int64_t> until_ns) {
    if (until_ns && *until_ns < now_ns_) return invalid_value("execution cannot move backwards to an arrival");
    while (!ready_.empty()) {
        const auto [time_ns, order, index, identity] = ready_.top();
        if (until_ns && time_ns > *until_ns) {
            move_to(*until_ns);
            return std::nullopt;
        }
        auto & event = *slots_[index].event;
        std::vector<Nanoseconds> outgoing;
        if (!event.completed_ns && event.pending == 0 && event.ready_ns == time_ns) {
            outgoing.reserve(event.next.size());
            for (const auto & edge : event.next) {
                const auto ready = checked_add(time_ns, edge.delay_ns, "/event_time_ns");
                if (!ready) return std::unexpected(ready.error());
                outgoing.push_back(*ready);
            }
        }
        ready_.pop();
        --event.queue_refs;
        event.scheduled = false;
        if (event.completed_ns || event.pending != 0) continue;
        if (event.ready_ns != time_ns) {
            if (auto rescheduled = schedule(identity); !rescheduled) return std::unexpected(std::move(rescheduled.error()));
            continue;
        }
        move_to(time_ns);
        if (!event.activated) {
            event.activated = true;

            // Queue acceptance and a wait's snapshot happen before completion, which may itself wait for the stream.
            if (observer_ && (!event.enqueues.empty() || !event.waits.empty())) observer_->activated(identity, time_ns);
            for (const auto command_id : event.enqueues) {
                auto & command = commands_.at(command_id);
                if (--command.pending == 0) {
                    auto & frontier = queued_[command.resource];
                    if (!frontier.contains(command.finish)) {
                        auto lease = acquire(command.finish, LeaseOwnerKind::active_stream_frontier, command_id + 1);
                        if (!lease) return std::unexpected(std::move(lease.error()));
                        frontier.emplace(command.finish, *lease);
                    }
                    commands_.erase(command_id);
                }
            }
            event.enqueues.clear();

            // Waiting includes queued work and the completed frontier, but never a later enqueue.
            for (const auto & wait : event.waits) {
                if (const auto completed = stream_last_completed_[wait.resource]) {
                    if (auto connected = connect(*completed, wait.finish, Relation::Signal, identity); !connected)
                        return std::unexpected(std::move(connected.error()));
                }
                for (const auto & [_, lease] : queued_[wait.resource]) {
                    const auto completion = trace_id(lease);
                    if (!completion) return std::unexpected(completion.error());
                    if (auto connected = connect(*completion, wait.finish, 0, Relation::Signal, identity); !connected)
                        return std::unexpected(std::move(connected.error()));
                }
                if (auto scheduled = schedule(wait.finish); !scheduled) return std::unexpected(std::move(scheduled.error()));
            }
            event.waits.clear();
            if (event.pending != 0) continue;
        }

        if (auto charged = charge(); !charged) return std::unexpected(std::move(charged.error()));
        if (poll_margins_) {
            auto committed = poll_margins_->complete(identity, {time_ns, microstep_});
            if (!committed) return std::unexpected(committed.error());
            event.completed_microstep = microstep_;
        }
        event.completed_ns = time_ns;
        --unfinished_;
        const auto resource = event.resource;
        for (std::size_t edge_index = 0; edge_index < event.next.size(); ++edge_index) {
            const auto & edge = event.next[edge_index];
            auto & target = at(edge.target);
            target.ready_ns = std::max(target.ready_ns, outgoing[edge_index]);
            --target.pending;
            if (auto scheduled = schedule(edge.target); !scheduled) return std::unexpected(std::move(scheduled.error()));
        }
        event.next.clear();
        if (observer_) observer_->completed(identity, time_ns);
        if (resource) {
            const CompletedFrontier completed{time_ns, identity};
            if (auto * tail = std::get_if<LeaseId>(&tails_[*resource]);
                    tail && tail->event_index == index) {
                const auto old = *tail;
                tails_[*resource] = completed;
                if (auto released = release(old); !released) return std::unexpected(std::move(released.error()));
            }
            if (auto command = queued_[*resource].extract(identity); !command.empty()) {
                stream_last_completed_[*resource] = completed;
                if (auto released = release(command.mapped()); !released) return std::unexpected(std::move(released.error()));
            }
        }
        if (auto * live = find(identity); live && live->owners.erase({LeaseOwnerKind::in_flight_state, UINT64_MAX}))
            --active_leases_;
        reclaim(identity);
        return EventCompletion{ identity, time_ns };
    }
    if (until_ns) move_to(*until_ns);
    return std::nullopt;
}

Result<std::vector<EventCompletion>> Timeline::drain(std::optional<Nanoseconds> until_ns, std::stop_token stop) {
    if (stall_) return std::unexpected(stall(stall_->reason));
    auto first = advance(until_ns);
    if (!first) return std::unexpected(std::move(first.error()));
    if (!*first) {
        if (!until_ns && !done()) return std::unexpected(stall("no_progress_cycle"));
        return std::vector<EventCompletion>{};
    }
    std::vector<EventCompletion> completions{**first};
    for (;;) {
        if (completions.size() % 64 == 0 && stop.stop_requested())
            return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
        auto next = advance(now_ns_);
        if (!next) return std::unexpected(std::move(next.error()));
        if (!*next) return completions;
        completions.push_back(**next);
    }
}

Result<bool> Timeline::completed(std::size_t event) const {
    const auto * found = find(event);
    if (!found) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "", "execution event is no longer live"});
    return found->event->completed_ns.has_value();
}

bool Timeline::in_flight(std::size_t event) const {
    const auto * found = find(event);
    return found && !found->event->completed_ns;
}

bool Timeline::done() const { return unfinished_ == 0; }
std::int64_t Timeline::now_ns() const { return now_ns_; }
std::size_t Timeline::work_count() const { return work_count_; }

} // namespace prologue
