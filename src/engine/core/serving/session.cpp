#include "core/serving/action.hpp"

#include "core/serving/session.hpp"

#include "core/serving/execution/communication.hpp"
#include "core/serving/service_times.hpp"
#include "core/templates/library.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace prologue {

ServingSession::ServingSession(ServingControl & control, Timeline & timeline, ServiceTimes & times,
                               std::map<std::string, ServingParticipant> participants)
    : control_(control),
      timeline_(timeline),
      times_(times),
      participants_(std::move(participants)) {}

Result<SimulationOutcome> ServingSession::run(std::stop_token stop, ExecutionInputsWriter * inputs, bool scan_frontier) {
    CommunicationLinks communication;
    std::map<std::string, GraphDependencies *> pools;
    std::int64_t actor = 0;
    for (auto & [group, participant] : participants_) {
        participant.actor = actor++;
        pools.emplace(group, &participant.dependencies);
    }
    struct ReturnedAction {
        ServingAction action;
        std::map<std::string, StorageBinding> values;
        LeaseId returned;
        LeaseId caller_returned;
    };
    std::map<std::size_t, ReturnedAction> pending;
    std::map<std::string, std::size_t> actions;
    std::size_t event_count = 0;
    std::vector<TemplateInterval> origins;
    std::vector<std::string_view> live_bindings;
    auto outputs = StructuredValue::array();
    const auto no_bindings = StructuredValue::object();
    bool plan = true;

    const auto cancelled = [] {
        return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
    };
    while (!control_.done() || !timeline_.done()) {
        if (stop.stop_requested()) return cancelled();
        const bool planning = plan;
        while (plan) {
            auto planned = control_.plan(timeline_.now_ns());
            if (!planned) return std::unexpected(planned.error());
            auto & action = *planned;
            if (!action) {
                plan = false;
                break;
            }
            auto & participant = participants_.at(action->task.group);
            const auto supplied = times_.action_input(*action);
            if (!supplied) return std::unexpected(supplied.error());
            const auto * native_bindings = *supplied ? (*supplied)->bindings() : nullptr;
            const auto inferred = action->work.find("bindings");
            const auto bindings = native_bindings ? *native_bindings
                : inferred ? *inferred : no_bindings;
            auto built = participant.graphs.build(*action, bindings, times_.modeled() ? &origins : nullptr, stop);
            if (!built) return std::unexpected(built.error());
            if (auto * triggering = std::get_if<StructuralGap>(&*built)) {
                GapScan scan;
                if (scan_frontier) {
                    constexpr std::size_t bound = 1024;
                    auto candidates = control_.frontier(bound + 1);
                    if (!candidates) return std::unexpected(candidates.error());
                    const auto qualify = [](const ServingAction & candidate, const StructuredValue & declared) {
                        return GapCandidate{wire_ordinal(candidate.task.sequence),
                            {{"action", candidate.name}, {"condition", candidate.condition}, {"parameters", candidate.parameters},
                             {"work", candidate.work}, {"bindings", declared}}, candidate.task.group};
                    };
                    const auto trigger = qualify(*action, bindings);
                    std::vector<GapCandidate> qualified;
                    std::vector<std::pair<const ServingAction *, const StructuredValue *>> probes;
                    std::set<std::string> measured_groups{action->task.group};
                    for (const auto & candidate : *candidates) {
                        const auto * declared = candidate.work.find("bindings");
                        if (const auto * measured = times_.conditions()) {
                            if (!measured_groups.insert(candidate.task.group).second) continue;
                            const auto * step = measured->next_action(candidate);
                            if (!step) continue;
                            if (const auto * observed = step->find("bindings")) declared = observed;
                        }
                        const auto & probe_bindings = declared ? *declared : no_bindings;
                        qualified.push_back(qualify(candidate, probe_bindings));
                        probes.emplace_back(&candidate, &probe_bindings);
                    }
                    auto scanned = scan_gaps(qualified, bound, [&](std::size_t index) -> Result<std::optional<StructuralGap>> {
                        if (stop.stop_requested()) return cancelled();
                        const auto & [candidate, probe_bindings] = probes[index];
                        return participants_.at(candidate->task.group).graphs.probe(*candidate, *probe_bindings);
                    }, &trigger, *triggering);
                    if (!scanned) return std::unexpected(scanned.error());
                    scan = *std::move(scanned);
                    if (candidates->size() > bound || probes.size() != candidates->size()) scan.truncated = true;
                } else {
                    scan.gaps.push_back(std::move(*triggering));
                }
                scan.requests = control_.request_count();
                scan.completed_requests = control_.completed_request_count();
                return scan;
            }
            const auto * graph = std::get_if<CoarseGraph>(&*built);

            // Resolve all service times before this action can commit any events or dependency bindings.
            const auto timing = times_.action(*action, *graph, origins, *supplied);
            if (!timing) return std::unexpected(timing.error());
            const auto preceding = communication.preceding_service(*graph, timeline_);
            if (!preceding) return std::unexpected(preceding.error());
            const auto & root = graph->scopes().front();
            const auto port = root.port("call.return", Direction::Output);
            if (!port) return std::unexpected(port.error());
            if (stop.stop_requested()) return cancelled();
            const EventOrder order{.actor = participant.actor, .action_id = wire_ordinal(action->task.sequence)};
            const auto events = participant.dependencies.insert(*graph, timeline_, *timing, pools, *preceding, order);
            if (!events) return std::unexpected(events.error());
            if (auto linked = communication.insert(*graph, *events, timing->work_ns, timeline_); !linked)
                return std::unexpected(linked.error());
            // Returning the native caller and publishing a storage version are separate effects of one submission.
            const auto returned = events->at((*port)->event);
            auto caller_returned = returned;
            std::map<std::string, StorageBinding> values;
            for (const auto & port_row : root.ports) {
                if (port_row.direction != Direction::Output) continue;
                if (port_row.name == "caller.return") caller_returned = events->at(port_row.event);
                if (port_row.use == PortUse::Data)
                    values.emplace(port_row.name, StorageBinding{ port_row.tensor->storage, port_row.tensor->version });
            }
            if (inputs) {
                auto record = StructuredValue{{"operation", "action"}, {"identity", ExecutionInputs::action_identity(*action)},
                    {"service", service_estimates(*timing)}, {"submitted_ns", timeline_.now_ns()}};
                if (auto written = inputs->step(action->task.group, record); !written) return std::unexpected(written.error());
            }
            ++actions[action->name];
            const auto return_lease = timeline_.acquire(returned, LeaseOwnerKind::pending_return, returned);
            if (!return_lease) return std::unexpected(return_lease.error());
            const auto caller_lease = timeline_.acquire(caller_returned, LeaseOwnerKind::caller_return, returned);
            if (!caller_lease) return std::unexpected(caller_lease.error());
            pending.emplace(returned, ReturnedAction{std::move(*action), std::move(values), *return_lease, *caller_lease});
        }

        if (planning) {

            // A consumer can retain another participant's signal or value; owners prune against all live references.
            for (const auto & [_, participant] : participants_) participant.graphs.append_retained_bindings(live_bindings);
            std::ranges::sort(live_bindings);
            for (auto & [_, participant] : participants_)
                if (auto pruned = participant.dependencies.prune(live_bindings, timeline_); !pruned)
                    return std::unexpected(pruned.error());
            live_bindings.clear();
        }
        const auto wakeup = control_.next_wakeup_ns(timeline_.now_ns());
        const auto at_fixed_point = timeline_.ready_now();
        const auto advanced = timeline_.advance(at_fixed_point ? std::optional(timeline_.now_ns()) : wakeup);
        if (!advanced) return std::unexpected(advanced.error());
        if (wakeup && timeline_.now_ns() == *wakeup) plan = true;
        if (!*advanced && at_fixed_point) {
            plan = true;
            continue;
        }
        if (!*advanced && !wakeup && (!control_.done() || !timeline_.done()))
            return std::unexpected(timeline_.stall("no_progress_cycle"));
        if (*advanced) {
            const auto & completion = **advanced;
            if (stop.stop_requested()) return cancelled();
            ++event_count;
            if (auto notified = communication.completed(completion, timeline_); !notified)
                return std::unexpected(notified.error());
            const auto notified = control_.notify(completion.event);
            if (!notified) return std::unexpected(notified.error());
            if (*notified || !timeline_.ready_now()) plan = true;
            const auto returned = pending.find(completion.event);
            if (returned == pending.end()) continue;

            // CPU return releases only its native caller. Device tails remain in the same live timeline.
            const auto & action = returned->second.action;
            for (const auto & output : action.outputs) {
                if (!output.at("emits_output").get<bool>()) continue;
                const auto request = JsonCursor(output, "/outputs").read<std::size_t>("request");
                if (!request) return std::unexpected(request.error());
                if (*request >= control_.request_count()) return invalid_value("output has an unknown request", "/outputs/request");
                outputs.push_back({
                    {          "request", control_.request(*request).id },
                    { "generated_tokens",                                output.at("generated_tokens") },
                    {         "finished",                                        output.at("finished") },
                    {          "time_ns",                                          completion.time_ns }
                });
            }
            const auto caller = timeline_.trace_id(returned->second.caller_returned);
            if (!caller) return std::unexpected(caller.error());
            if (auto finished = control_.finish(action, completion.event, *caller, completion.time_ns, returned->second.values); !finished)
                return std::unexpected(finished.error());
            if (const auto released = timeline_.release(returned->second.returned); !released)
                return std::unexpected(released.error());
            if (const auto released = timeline_.release(returned->second.caller_returned); !released)
                return std::unexpected(released.error());
            pending.erase(returned);
            plan = true;
        }
    }
    if (!communication.empty()) return invalid_value("serving ended with missing communication participants");

    auto action_counts = StructuredValue::object();
    for (const auto & [name, count] : actions) action_counts[name] = wire_ordinal(count);
    StructuredValue result{
        {     "completed_ns",       timeline_.now_ns() },
        {          "actions",                  action_counts },
        { "completed_events",              wire_ordinal(event_count) },
        {   "work_intervals",     wire_ordinal(timeline_.work_count()) },
        { "communication_payloads", communication.payload_coverage() },
        {         "requests", wire_ordinal(control_.request_count()) },
        { "completed_requests", wire_ordinal(control_.completed_request_count()) },
        {       "free_pages",    wire_ordinal(control_.free_pages()) },
        {          "outputs",       std::move(outputs) }
    };
    auto summary = times_.finish();
    if (!summary) return std::unexpected(summary.error());
    result.members().merge(summary->members());
    return result;
}

} // namespace prologue
