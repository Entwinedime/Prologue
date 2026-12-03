#include "adapters/sglang/serving.hpp"

#include <algorithm>
#include <memory>
#include <utility>

#include "adapters/sglang/actions.hpp"

namespace prologue::sglang {
namespace {

struct Participant {
    Participant(const TemplateSelection & selection, CanonicalJson environment, WorkerPlacement placement, std::vector<Resource> execution_resources,
                const std::string & group, const std::string & instance, const ServingSettings & capacity, std::span<const Request> requests,
                ResourceObserver * observer)
        : pool(requests.size(), capacity),
          resources(pool),
          graphs(selection, std::move(environment), std::move(placement), std::move(execution_resources), group, instance),
          dependencies(pool, resources, requests, observer) {}

    KvPool pool;
    ResourceService resources;
    NativeActionGraphs graphs;
    GraphDependencies dependencies;
};

} // namespace

std::expected<ServedOutput, ServingGap> serve(TemplateSelections & selections, ServingTask task, ServiceCosts & costs, ControlPeer & peer,
                                              ExecutionObserver * execution_observer, ResourceObserver * resource_observer, ControlObserver * control_observer,
                                              GapCollector * collector) {
    if (task.given && collector) throw std::invalid_argument("--collect-gaps cannot use given_work_ns");
    if (task.given.has_value() + task.timing.has_value() + costs.available() != 1) throw std::invalid_argument("expected exactly one serving timing source");
    std::optional<ExecutionInputs> inputs;
    if (task.timing) inputs.emplace(std::move(*task.timing), control_observer);
    ServiceTimes times(task.given, inputs ? &*inputs : nullptr, costs, execution_observer, collector);
    std::vector<Resource> resources;
    std::map<std::string, std::unique_ptr<Participant>> participants;
    std::map<std::string, ServingParticipant> execution;
    std::vector<NativeInstance> instances;
    for (auto & config : task.instances) {
        auto & instance = instances.emplace_back(NativeInstance{ config.id,
                                                                 config.capacity,
                                                                 config.microbatch_requests,
                                                                 {},
                                                                 config.prefill_chunk_tokens,
                                                                 config.mixed_batches,
                                                                 std::move(config.expert_routes),
                                                                 std::move(config.ingress) });
        for (auto & worker : config.participants) {
            const auto & selection = selections.get(worker.source);
            const auto & library = selection.library();
            const auto & group = worker.group;
            auto local = library.resources;
            for (std::size_t index = 0; index < local.size(); ++index) {
                local[index].identity = group + "/resource/" + std::to_string(index);
                local[index].rank = worker.rank;
            }
            const auto is_control = [](const auto & resource) { return resource.kind == ResourceKind::Thread && resource.role == "control"; };
            if (std::ranges::count_if(local, is_control) != 1)
                throw std::invalid_argument("native CPU services require one declared control thread per participant");
            auto control = *std::ranges::find_if(local, is_control);
            resources.insert(resources.end(), local.begin(), local.end());
            auto & participant = *participants
                                      .emplace(group,
                                               std::make_unique<Participant>(selection,
                                                                             std::move(worker.environment),
                                                                             std::move(worker.placement),
                                                                             std::move(local),
                                                                             group,
                                                                             config.id,
                                                                             config.capacity,
                                                                             task.requests,
                                                                             resource_observer))
                                      .first->second;
            instance.participants.push_back(
                { group, static_cast<std::size_t>(worker.rank), std::move(control), participant.resources, participant.graphs, participant.dependencies });
            if (times.modeled()) times.bind(group, costs.bind(worker.source, worker.cost_domain, library.definition_keys));
            execution.emplace(group, ServingParticipant{ participant.graphs, participant.dependencies });
        }
    }
    peer.send(PeerSource{ std::move(task.sources) });
    Timeline timeline(std::move(resources), execution_observer);
    NativeController control(std::move(task.requests), instances, peer, std::move(task.prefixes), timeline, times, resource_observer, control_observer);
    auto result = ServingSession(control, timeline, times, std::move(execution)).run();
    if (!result) return std::unexpected(std::move(result.error()));
    return ServedOutput{ std::move(*result), times.finish(), control.cpu_summary(), task.observed_ingress };
}

} // namespace prologue::sglang
