#include "core/contracts/checked_duration.hpp"
#include "core/legacy/result_bridge.hpp"

#include "core/serving/execution/timeline.hpp"

#include "core/graph/dependency_order.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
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

std::int64_t after(std::int64_t time_ns, std::int64_t delay_ns) {
    return unwrap_or_throw(checked_add(time_ns, delay_ns, "/event_time_ns"));
}

} // namespace

Timeline::Timeline(std::vector<Resource> resources, ExecutionObserver * observer)
    : resources_(std::move(resources)),
      tails_(resources_.size()),
      queued_(resources_.size()),
      completed_commands_(resources_.size()),
      observer_(observer) {}

void Timeline::Events::append(std::size_t identity, Event event) {
    const auto block_index = identity / block_size;
    const auto slot = identity % block_size;
    if (block_index == blocks_.size()) blocks_.push_back(nullptr);
    auto & block = blocks_[block_index];
    if (!block) block = std::make_unique<Block>();
    block->records[slot] = std::move(event);
    block->live.set(slot);
    ++block->occupied;
}

const Timeline::Event * Timeline::Events::find(std::size_t identity) const {
    const auto block = identity / block_size;
    const auto slot = identity % block_size;
    if (block >= blocks_.size() || !blocks_[block] || !blocks_[block]->live[slot]) return nullptr;
    return &blocks_[block]->records[slot];
}

const Timeline::Event & Timeline::Events::at(std::size_t identity) const {
    const auto * event = find(identity);
    if (!event) throw std::out_of_range("execution event is no longer live");
    return *event;
}

Timeline::Event & Timeline::Events::at(std::size_t identity) {
    return const_cast<Event &>(std::as_const(*this).at(identity));
}

void Timeline::Events::retire(std::size_t identity) {
    // Drop visibility at the original boundary and release storage in bounded batches.
    blocks_[identity / block_size]->live.reset(identity % block_size);
    retired_.push_back(identity);
    if (retired_.size() < reclamation_batch) return;

    for (const auto retired : retired_) {
        auto & block = blocks_[retired / block_size];
        if (--block->occupied == 0) block.reset();
        else block->records[retired % block_size] = Event{};
    }
    retired_.clear();
}

std::vector<std::int64_t> Timeline::replay(std::span<const std::int64_t> releases_ns, std::span<const TimedDependency> dependencies) {
    Timeline timeline({}, nullptr);
    for (std::size_t index = 0; index < releases_ns.size(); ++index) timeline.defer();
    for (const auto & edge : dependencies) {
        if (edge.source >= releases_ns.size() || edge.target >= releases_ns.size() || edge.delay_ns < 0)
            throw std::invalid_argument("a fixed dependency requires declared endpoints and a nonnegative duration");
        timeline.connect(edge.source, edge.target, edge.delay_ns, Relation::Order);
    }

    // Release every boundary after installing its complete native prerequisites.
    for (std::size_t index = 0; index < releases_ns.size(); ++index)
        timeline.resolve(index, {}, Relation::Control, {}, releases_ns[index]);
    std::vector<std::int64_t> times(releases_ns.size());
    while (const auto event = timeline.advance()) times[event->event] = event->time_ns;
    if (!timeline.done()) throw std::invalid_argument("fixed execution contains a causal cycle");
    return times;
}

std::vector<std::size_t> Timeline::insert(const CoarseGraph & graph, const GraphTiming & timing, std::span<const ExecutionInput> inputs) {
    const auto & work_ns = timing.work_ns;
    const auto & boundaries = timing.boundaries;
    if (work_ns.size() != graph.work.size()) throw std::invalid_argument("execution requires one service duration or completion condition per work interval");
    std::vector<std::size_t> resources;
    resources.reserve(graph.resources.size());
    for (const auto & resource : graph.resources) {
        const auto found = std::ranges::find(resources_, resource);
        if (found == resources_.end()) throw std::invalid_argument("action uses an undeclared execution resource");
        resources.push_back(static_cast<std::size_t>(found - resources_.begin()));
    }
    for (const auto duration : work_ns) {
        if (duration && *duration < 0) throw std::invalid_argument("service duration must be nonnegative nanoseconds");
    }
    for (const auto & input : inputs) {
        if (!events_.find(input.source) || input.target >= graph.events.size()) throw std::invalid_argument("undefined invocation input boundary");
    }
    std::vector<const BoundaryCondition *> conditions(boundaries.empty() ? 0 : graph.events.size());
    for (const auto & boundary : boundaries) {
        if (boundary.event >= graph.events.size() || (!boundary.window && !boundary.source_event))
            throw std::invalid_argument("invalid invocation boundary condition");
        if (const auto & window = boundary.window; window && (window->begin_ns < 0 || window->end_ns < std::max(now_ns_, window->begin_ns)))
            throw std::invalid_argument("invalid completion window for event " + std::to_string(boundary.event)
                                        + " at submission " + std::to_string(now_ns_));
        if (std::exchange(conditions[boundary.event], &boundary)) throw std::invalid_argument("duplicate invocation boundary condition");
    }

    for (std::size_t index = 0; index < graph.work.size(); ++index) {
        if (work_ns[index]) continue;
        const auto * finish = conditions.empty() ? nullptr : conditions[graph.work[index].finish];
        if (!finish || !finish->window)
            throw std::invalid_argument("missing service cost and completion condition for work " + std::to_string(index)
                                        + " in scope " + std::to_string(graph.work[index].scope));
    }

    std::vector<EventAdjacency::Edge> submissions;
    for (const auto & edge : graph.edges) {
        if (edge.kind == Relation::Submission) submissions.emplace_back(edge.target, edge.source);
    }
    const auto launch_events = submissions.empty() ? 0 : graph.events.size();
    const EventAdjacency launches(launch_events, std::move(submissions));
    std::vector<const GraphWork *> stream_works(graph.events.size());
    std::vector<std::optional<std::size_t>> finishes(launch_events);
    for (const auto & work : graph.work) {
        if (resources_[resources[work.resource]].kind == ResourceKind::Stream) stream_works[work.start] = &work;
    }
    std::vector<bool> accepted(graph.events.size());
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
            throw std::invalid_argument("device work has no explicit submission or continuous accepted command");
    }

    // Check execution inputs before publishing boundaries; graph construction already established structural validity.
    const auto offset = next_event_;
    std::vector<std::size_t> identities;
    identities.reserve(graph.events.size());
    for (const auto & event : graph.events) {
        identities.push_back(next_event_);
        events_.append(next_event_++, Event{ resources[event.resource], 0, 0, now_ns_, {}, {}, false, false, {}, {}, {} });
    }
    unfinished_ += graph.events.size();
    work_count_ += graph.work.size();
    if (observer_) observer_->inserted(graph, identities, timing, now_ns_);
    for (std::size_t event = 0; event < conditions.size(); ++event) {
        const auto * boundary = conditions[event];
        if (!boundary) continue;
        if (const auto & window = boundary->window) {
            auto & node = events_.at(offset + event);
            node.ready_ns = std::max(now_ns_, window->begin_ns);
            node.latest_ns = window->end_ns;
        }
        if (observer_) observer_->conditioned({ offset + event, boundary->window, boundary->source_event });
    }

    std::vector<bool> has_previous(graph.events.size()), has_next(graph.events.size());
    for (const auto & edge : graph.edges) {
        connect(offset + edge.source, offset + edge.target, 0, edge.kind);
        if (graph.events[edge.source].resource == graph.events[edge.target].resource) {
            has_previous[edge.target] = true;
            has_next[edge.source] = true;
        }
    }
    for (std::size_t index = 0; index < graph.work.size(); ++index) {
        const auto & work = graph.work[index];

        // The communication channel charges collective service after its required peers are ready.
        if (work.kind == WorkKind::Collective) {
            auto & finish = events_.at(offset + work.finish);
            ++finish.pending;
            ++finish.holds;
        } else {
            connect(offset + work.start, offset + work.finish, work_ns[index].value_or(0), Relation::Order);
        }
        has_previous[work.finish] = true;
        has_next[work.start] = true;
    }
    SubmissionRoots origins(launches);
    for (std::size_t target = 0; target < launches.size(); ++target) {
        if (launches[target].empty()) continue;
        const auto resource = resources[graph.events[target].resource];
        if (resources_[resource].kind != ResourceKind::Stream) continue;

        // Acceptance precedes asynchronous API execution; only explicit submission edges identify that queue origin.
        const auto & enqueues = origins.at(target);

        // Fences and event records are commands too, even when they carry no timed work.
        const auto command = next_command_++;
        commands_.emplace(command, Command{ resource, offset + finishes[target].value_or(target), enqueues.size() });
        for (const auto enqueue : enqueues) events_.at(offset + enqueue).enqueues.push_back(command);
    }
    for (const auto & scope : graph.scopes) {
        for (const auto & port : scope.ports) {
            if (port.rendezvous) {
                ++events_.at(offset + port.event).pending;
                ++events_.at(offset + port.event).holds;
            }
            if (port.wait) events_.at(offset + port.wait->begin).waits.push_back({ resources[port.wait->resource], offset + port.event });
        }
    }
    for (const auto & input : inputs) connect(input.source, offset + input.target, 0, input.relation);

    // Each serial resource continues from its own preceding invocation, without an all-resource barrier.
    const auto preceding = tails_;
    for (std::size_t event = 0; event < graph.events.size(); ++event) {
        const auto resource = resources[graph.events[event].resource];
        if (!resources_[resource].serial) continue;
        if (!has_previous[event] && preceding[resource]) connect(*preceding[resource], offset + event, 0, Relation::Order);
        if (!has_next[event]) tails_[resource] = offset + event;
    }
    for (const auto event : identities) schedule(event);
    return identities;
}

void Timeline::connect(std::size_t source, std::size_t target, std::int64_t delay_ns, Relation relation, std::optional<std::size_t> activation) {
    auto & consumer = events_.at(target);
    if (const auto completed = events_.at(source).completed_ns) consumer.ready_ns = std::max(consumer.ready_ns, after(*completed, delay_ns));
    else {
        ++consumer.pending;
        events_.at(source).next.push_back({ target, delay_ns });
    }
    if (observer_) observer_->connected(source, target, relation, delay_ns, activation);
}

void Timeline::observe(std::size_t source, std::size_t boundary) {
    const auto producer = events_.at(source).completed_ns;
    const auto returned = events_.at(boundary).completed_ns;
    if (!producer || !returned || *producer > *returned || *returned != now_ns_ || source == boundary)
        throw std::invalid_argument("read observation requires an already completed producer at the current return boundary");

    // Successful reads establish knowledge after execution; they never wait for a pending producer.
    if (observer_) observer_->connected(source, boundary, Relation::Observation, 0, {});
}

std::size_t Timeline::defer() {
    const auto event = next_event_++;

    // External completions have causal dependencies but occupy no device queue or CPU thread.
    events_.append(event, Event{ {}, 1, 1, now_ns_, {}, {}, false, false, {}, {}, {} });
    ++unfinished_;
    return event;
}

void Timeline::resolve(std::size_t event, std::span<const std::size_t> sources, Relation relation, std::optional<TimeWindow> window,
                       ServiceDuration service_ns) {
    auto & target = events_.at(event);
    if (target.holds == 0 || target.completed_ns) throw std::invalid_argument("communication completion is not awaiting peers");
    if ((service_ns && *service_ns < 0) || (!service_ns && !window))
        throw std::invalid_argument("external service requires nonnegative nanoseconds or an explicit completion window");
    for (const auto source : sources) {
        if (!events_.find(source) || source == event) throw std::invalid_argument("invalid cross-action communication input");
    }
    if (window) {
        if (window->begin_ns < 0 || window->end_ns < window->begin_ns || target.latest_ns)
            throw std::invalid_argument("boundary requires one ordered nonnegative time window");
        target.ready_ns = std::max(target.ready_ns, window->begin_ns);
        target.latest_ns = window->end_ns;
        if (observer_) observer_->conditioned({ event, window });
    }
    const auto delay = service_ns ? *service_ns : 0;
    if (sources.empty()) target.ready_ns = std::max(target.ready_ns, after(now_ns_, delay));
    for (const auto source : sources) connect(source, event, delay, relation);
    --target.holds;
    --target.pending;
    schedule(event);
}

void Timeline::schedule(std::size_t event) {
    auto & node = events_.at(event);
    if (node.pending != 0 || node.completed_ns) return;

    // A late-resolved external hold cannot schedule a boundary in the executor's past.
    node.ready_ns = std::max(node.ready_ns, now_ns_);

    // Measurements constrain time, never waive dependencies or turn a late boundary into a shifted success.
    if (node.latest_ns && node.ready_ns > *node.latest_ns)
        throw std::runtime_error("boundary " + std::to_string(event) + " requires " + std::to_string(*node.latest_ns) + " ns but dependencies permit "
                                 + std::to_string(node.ready_ns) + " ns");
    ready_.emplace(node.ready_ns, event);
}

std::optional<EventCompletion> Timeline::advance(std::optional<std::int64_t> until_ns) {
    if (until_ns && *until_ns < now_ns_) throw std::invalid_argument("execution cannot move backwards to an arrival");
    while (!ready_.empty()) {
        const auto [time_ns, identity] = ready_.top();
        if (until_ns && time_ns > *until_ns) {
            now_ns_ = *until_ns;
            return std::nullopt;
        }
        ready_.pop();
        auto * found = events_.find(identity);
        if (!found) continue;
        auto & event = *found;
        if (event.completed_ns || event.pending != 0 || event.ready_ns != time_ns) continue;
        now_ns_ = time_ns;
        if (!event.activated) {
            event.activated = true;

            // Queue acceptance and a wait's snapshot happen before completion, which may itself wait for the stream.
            if (observer_ && (!event.enqueues.empty() || !event.waits.empty())) observer_->activated(identity, time_ns);
            for (const auto command_id : event.enqueues) {
                auto & command = commands_.at(command_id);
                if (--command.pending == 0) {
                    queued_[command.resource].insert(command.finish);
                    commands_.erase(command_id);
                }
            }
            event.enqueues.clear();

            // Waiting includes queued work and the completed frontier, but never a later enqueue.
            for (const auto & wait : event.waits) {
                if (const auto completed = completed_commands_[wait.resource]) connect(*completed, wait.finish, 0, Relation::Signal, identity);
                for (const auto completion : queued_[wait.resource]) connect(completion, wait.finish, 0, Relation::Signal, identity);
                schedule(wait.finish);
            }
            event.waits.clear();
            if (event.pending != 0) continue;
        }

        event.completed_ns = time_ns;
        completed_events_.push_back(identity);
        --unfinished_;
        if (event.resource && queued_[*event.resource].erase(identity)) completed_commands_[*event.resource] = identity;
        for (const auto & edge : event.next) {
            auto & target = events_.at(edge.target);
            target.ready_ns = std::max(target.ready_ns, after(time_ns, edge.delay_ns));
            --target.pending;
            schedule(edge.target);
        }
        event.next.clear();
        if (observer_) observer_->completed(identity, time_ns);
        return EventCompletion{ identity, time_ns };
    }
    if (until_ns) now_ns_ = *until_ns;
    return std::nullopt;
}

bool Timeline::completed(std::size_t event) const { return events_.at(event).completed_ns.has_value(); }

bool Timeline::in_flight(std::size_t event) const {

    // Physical access histories can outlive the event records for finished work.
    const auto found = events_.find(event);
    return found && !found->completed_ns;
}

void Timeline::retain(std::span<const std::size_t> retained) {
    const auto mark = [&](std::size_t identity) {
        auto * event = events_.find(identity);
        if (event && event->completed_ns) event->retained = true;
    };
    for (const auto identity : retained) mark(identity);
    for (const auto tail : tails_) {
        if (tail) mark(*tail);
    }
    for (const auto completion : completed_commands_) {
        if (completion) mark(*completion);
    }

    // Owners keep data and unmatched protocol boundaries; unfinished events still own their outgoing dependencies.
    std::erase_if(completed_events_, [&](const auto identity) {
        if (std::exchange(events_.at(identity).retained, false)) return false;
        events_.retire(identity);
        return true;
    });
}

bool Timeline::done() const { return unfinished_ == 0; }
std::int64_t Timeline::now_ns() const { return now_ns_; }
std::size_t Timeline::work_count() const { return work_count_; }

} // namespace prologue
