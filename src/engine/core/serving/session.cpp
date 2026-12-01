#include "core/legacy/result_bridge.hpp"

#include "core/legacy/json_io.hpp"

#include "core/serving/action.hpp"

#include "core/serving/session.hpp"

#include "core/serving/execution/communication.hpp"
#include "core/serving/service_times.hpp"
#include "core/templates/library.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <stdexcept>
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

nlohmann::json ServingSession::run() {
    CommunicationLinks communication;
    std::map<std::string, GraphDependencies *> pools;
    for (auto & [group, participant] : participants_) pools.emplace(group, &participant.dependencies);
    struct ReturnedAction {
        ServingAction action;
        std::map<std::string, StorageBinding> values;
        std::size_t caller_returned;
    };
    std::map<std::size_t, ReturnedAction> pending;
    std::map<std::string, std::size_t> actions;
    std::size_t event_count = 0;
    std::vector<TemplateInterval> origins;
    std::vector<std::string_view> live_bindings;
    std::vector<std::size_t> retained;
    auto outputs = nlohmann::json::array();
    const auto no_bindings = StructuredValue::object();
    bool plan = true;

    while (!control_.done() || !timeline_.done()) {
        const bool planning = plan;
        while (plan) {
            auto action = control_.plan(timeline_.now_ns());
            if (!action) {
                plan = false;
                break;
            }
            auto & participant = participants_.at(action->task.group);
            const auto supplied = times_.action_input(*action);
            const auto * native_bindings = supplied ? supplied->bindings() : nullptr;
            const auto inferred = action->work.find("bindings");
            const auto bindings = native_bindings ? structured_json(*native_bindings)
                : inferred ? *inferred : no_bindings;
            const auto graph = participant.graphs.build(*action, bindings, times_.modeled() ? &origins : nullptr);

            // Resolve all service times before this action can commit any events or dependency bindings.
            const auto timing = times_.action(*action, graph, origins, supplied);
            const auto events = participant.dependencies.insert(graph, timeline_, timing, pools, communication.preceding_service(graph));
            communication.insert(graph, events, timing.work_ns, timeline_);
            // Returning the native caller and publishing a storage version are separate effects of one submission.
            const auto & root = graph.scopes.front();
            const auto returned = events.at((*prologue::unwrap_or_throw(root.port("call.return", Direction::Output))).event);
            auto caller_returned = returned;
            std::map<std::string, StorageBinding> values;
            for (const auto & port : root.ports) {
                if (port.direction != Direction::Output) continue;
                if (port.name == "caller.return") caller_returned = events.at(port.event);
                if (port.use == PortUse::Data)
                    values.emplace(port.name, StorageBinding{ port.tensor->storage, port.tensor->version });
            }
            ++actions[action->name];
            pending.emplace(returned, ReturnedAction{ std::move(*action), std::move(values), caller_returned });
        }

        if (planning) {

            // A consumer can retain another participant's signal or value; owners prune against all live references.
            for (const auto & [_, participant] : participants_) participant.graphs.append_retained_bindings(live_bindings);
            std::ranges::sort(live_bindings);
            communication.append_retained_events(retained);
            control_.append_retained_events(retained);
            for (auto & [_, participant] : participants_) participant.dependencies.retain(live_bindings, timeline_, retained);
            timeline_.retain(retained);
            live_bindings.clear();
            retained.clear();
        }
        const auto wakeup = control_.next_wakeup_ns(timeline_.now_ns());
        const auto completion = timeline_.advance(wakeup);
        if (wakeup && timeline_.now_ns() == *wakeup) plan = true;
        if (!completion) {
            if (wakeup) {
                plan = true;
                continue;
            }
            if (control_.done() && timeline_.done()) continue;
            throw std::runtime_error("serving stalled: no runnable event, future control boundary or native action");
        }
        ++event_count;
        if (control_.notify(completion->event)) plan = true;
        const auto returned = pending.find(completion->event);
        if (returned == pending.end()) continue;

        // CPU return releases only its native caller. Device tails remain in the same live timeline.
        const auto & action = returned->second.action;
        for (const auto & output : action.outputs) {
            if (!output.at("emits_output").get<bool>()) continue;
            outputs.push_back({
                {          "request", control_.request(unwrap_or_throw(JsonCursor(output, "/outputs").read<std::size_t>("request"))).id },
                { "generated_tokens",                                output.at("generated_tokens") },
                {         "finished",                                        output.at("finished") },
                {          "time_ns",                                          completion->time_ns }
            });
        }
        control_.finish(action, completion->event, returned->second.caller_returned, completion->time_ns, returned->second.values);
        pending.erase(returned);
        plan = true;
    }
    if (!communication.empty()) throw std::runtime_error("serving ended with missing communication participants");

    nlohmann::json result{
        {     "completed_ns",       timeline_.now_ns() },
        {          "actions",                  actions },
        { "completed_events",              event_count },
        {   "work_intervals",     timeline_.work_count() },
        { "communication_payloads", communication.payload_coverage() },
        {         "requests", control_.request_count() },
        {       "free_pages",    control_.free_pages() },
        {          "outputs",       std::move(outputs) }
    };
    result.update(times_.finish());
    return result;
}

} // namespace prologue
