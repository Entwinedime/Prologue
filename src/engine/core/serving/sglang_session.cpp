#include "core/legacy/result_bridge.hpp"
#include "core/legacy/json_io.hpp"

#include "core/serving/sglang_session.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adapters/sglang/actions.hpp"
#include "adapters/sglang/templates.hpp"
#include "core/contracts/serving.hpp"
#include "core/serving/action_graphs.hpp"
#include "core/serving/controller/control_peer.hpp"
#include "core/serving/controller/native.hpp"
#include "core/serving/execution/dependencies.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/service.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/service_times.hpp"
#include "core/serving/session.hpp"

namespace prologue::sglang {
namespace {

class SessionActionGraphs final : public ActionGraphs {
public:
    SessionActionGraphs(const TemplateSelection & selection, StructuredValue environment, std::vector<Resource> resources,
                        std::string group, std::string instance)
        : native_(unwrap_or_throw(NativeActionGraphs::make(selection, std::move(environment), std::move(resources),
                                                          std::move(group), std::move(instance)))) {}

    CoarseGraph build(const ServingAction & action, const StructuredValue & bindings,
                      std::vector<TemplateInterval> * origins) override {
        return unwrap_selection_or_throw(native_.build(action, bindings, origins));
    }

    std::map<std::string, TensorLayout> outputs(std::string_view action, const StructuredValue & condition,
                                                const Parameters & parameters) const override {
        return unwrap_selection_or_throw(native_.outputs(action, condition, parameters));
    }

    void append_retained_bindings(std::vector<std::string_view> & bindings) const override {
        native_.append_retained_bindings(bindings);
    }

private:
    NativeActionGraphs native_;
};

struct Participant {
    Participant(const TemplateSelection & selection, const nlohmann::json & environment, std::vector<Resource> execution_resources, const std::string & group,
                const std::string & instance, const ServingSettings & capacity, std::span<const Request> requests, ResourceObserver * observer)
        : pool(requests.size(), capacity),
          resources(pool),
          graphs(selection, environment, std::move(execution_resources), group, instance),
          dependencies(pool, resources, requests, observer) {}

    KvPool pool;
    ResourceService resources;
    SessionActionGraphs graphs;
    GraphDependencies dependencies;
};

} // namespace

nlohmann::json serve(TemplateSelections & selections, const nlohmann::json & task,
                     const nlohmann::json & timing, ServiceCosts & costs, ControlPeer & peer, ExecutionObserver * execution_observer,
                     ResourceObserver * resource_observer, ControlObserver * control_observer) {
    const auto & workload = task.at("workload");
    auto requests = read_requests(workload.at("requests"));
    const auto given = task.contains("given_work_ns");
    if (given + !timing.is_null() + costs.available() != 1)
        throw std::invalid_argument("expected exactly one serving timing source");

    ServiceDuration duration;
    if (given) {
        duration = read_integer(task.at("given_work_ns"), "given_work_ns");
        if (*duration < 0) throw std::invalid_argument("given work duration must be nonnegative nanoseconds");
    }
    std::optional<ExecutionInputs> inputs;
    if (!timing.is_null()) inputs.emplace(timing, control_observer);
    ServiceTimes service_times(duration, inputs ? &*inputs : nullptr, costs.available(), execution_observer);
    const nlohmann::json empty;
    const auto & ingress = timing.is_null() ? empty : timing.at("ingress");
    if (!ingress.is_null() && !ingress.is_object()) throw std::invalid_argument("ingress must be an instance mapping");
    std::vector<Resource> resources;
    std::map<std::string, std::unique_ptr<Participant>> participants;
    std::map<std::string, ServingParticipant> execution;
    std::vector<NativeInstance> instances;
    std::set<std::string> instance_ids;
    auto sources = nlohmann::json::array();

    for (const auto & description : task.at("instances").get_ref<const nlohmann::json::array_t &>()) {
        const auto id = description.at("id").get<std::string>();
        if (id.empty() || !instance_ids.insert(id).second) throw std::invalid_argument("serving instance identities must be unique and nonempty");
        const auto settings = read_parameters(description.at("settings"));
        const auto capacity = unwrap_or_throw(ServingSettings::make(settings.at("max_running_requests"),
                                       settings.at("max_total_tokens"),
                                       settings.at("page_size"),
                                       settings.at("max_prefill_tokens")));
        const auto & policy = description.at("control");
        std::optional<std::int64_t> microbatch_requests;
        if (const auto found = settings.find("microbatch_requests"); found != settings.end()) {
            if (found->second <= 0) throw std::invalid_argument("microbatch_requests must be positive when specified");
            microbatch_requests = found->second;
        }

        // Unspecified microbatch capacity is computed by the native scheduler for its actual pipeline depth.
        instances.push_back({ id,
                              capacity,
                              microbatch_requests,
                              {},
                              settings.at("prefill_chunk_tokens"),
                              policy.at("mixed_batches").get<bool>(),
                              description.at("expert_routes") });
        auto & instance = instances.back();
        if (const auto depth = settings.find("pp_async_batch_depth"); depth != settings.end())
            instance.pp_async_batch_depth = depth->second;
        nlohmann::json implementation;
        nlohmann::json runtime;
        std::vector<std::size_t> ranks;
        auto workers = nlohmann::json::array();
        std::int64_t tp = 0, pp = 0, ep = 0;
        for (const auto & binding : description.at("participants").get_ref<const nlohmann::json::array_t &>()) {
            const auto group = binding.at("id").get<std::string>();
            if (group.empty() || participants.contains(group)) throw std::invalid_argument("serving participant identities must be unique and nonempty");
            const auto template_source = binding.at("template").get<std::size_t>();
            const auto & selection = *unwrap_or_throw(selections.get(template_source));
            const auto & library = selection.library();
            const auto & environment = binding.at("environment");
            const auto & parallel = environment.at("parallel");

            if (ranks.empty()) {
                implementation = environment.at("implementation");
                runtime = { { "framework_revision", implementation.at("framework_revision") }, { "torch", environment.at("torch") } };
                tp = parallel.at("logical_tp").get<std::int64_t>();
                pp = parallel.at("logical_pp").get<std::int64_t>();
                ep = parallel.at("logical_ep").get<std::int64_t>();
                if (tp <= 0 || pp <= 0 || ep <= 0 || ep > tp || tp % ep != 0) throw std::invalid_argument("invalid native parallel topology");
                if (instance.pp_async_batch_depth < 0 || instance.pp_async_batch_depth > INT64_MAX - pp)
                    throw std::invalid_argument("pp_async_batch_depth exceeds the native pipeline slot range");
            }
            if (environment.at("implementation") != implementation || parallel.at("logical_tp") != tp || parallel.at("logical_pp") != pp
                || parallel.at("logical_ep") != ep || implementation.at("page_size") != capacity.page_size || environment.at("torch") != runtime.at("torch"))
                throw std::invalid_argument("native participants disagree on their instance implementation");
            const auto local = static_cast<std::int64_t>(ranks.size());
            if (parallel.at("tp_rank") != local % tp || parallel.at("pp_rank") != local / tp)
                throw std::invalid_argument("participants must follow their native TP/PP rank order");
            const auto rank = read_integer(binding.at("rank"), "rank");
            if (rank < 0 || parallel.at("rank") != rank) throw std::invalid_argument("participant rank must match its nonnegative environment rank");

            ranks.push_back(static_cast<std::size_t>(rank));
            workers.push_back({
                { "rank", rank },
                { "group", group },
                { "ep_rank", parallel.at("ep_rank") },
                { "expert_layers", environment.value("expert_layers", nlohmann::json::array()) },
                { "kv_layout", environment.value("kv_layout", nlohmann::json()) },
                { "kv_peers", environment.value("kv_peers", nlohmann::json::object()) }
            });
            auto local_resources = library.resources;
            for (std::size_t index = 0; index < local_resources.size(); ++index) {
                local_resources[index].identity = group + "/resource/" + std::to_string(index);
                local_resources[index].rank = rank;
            }
            resources.insert(resources.end(), local_resources.begin(), local_resources.end());
            const auto control_count = std::ranges::count_if(local_resources, [](const auto & resource) {
                return resource.kind == ResourceKind::Thread && resource.role == "control";
            });

            if (control_count != 1) throw std::invalid_argument("native CPU services require one declared control thread per participant");
            const auto control_thread = *std::ranges::find_if(local_resources, [](const auto & resource) {
                return resource.kind == ResourceKind::Thread && resource.role == "control";
            });
            auto & participant =
                *participants
                     .emplace(group,
                              std::make_unique<Participant>(selection, environment, std::move(local_resources), group, id, capacity, requests, resource_observer))
                     .first->second;
            instance.participants.push_back({ group, static_cast<std::size_t>(rank), control_thread,
                                               participant.resources, participant.graphs, participant.dependencies });
            if (service_times.modeled())
                service_times.bind(group, costs.bind(template_source, unwrap_or_throw(NativeTemplates::domain(environment)), library.definitions));
            execution.emplace(group, ServingParticipant{ participant.graphs, participant.dependencies });
        }
        if ((tp == 0 || ranks.size() % static_cast<std::size_t>(tp) != 0 || ranks.size() / static_cast<std::size_t>(tp) != static_cast<std::size_t>(pp))
            || std::set(ranks.begin(), ranks.end()).size() != ranks.size() || ranks.empty())
            throw std::invalid_argument("native instance requires exactly one participant for each rank");

        // Requested control policy must use the implementation actually observed in the source.
        if (implementation.at("cache").at("disabled") != policy.at("disable_radix_cache") || implementation.at("disaggregation_mode") != description.at("mode"))
            throw std::invalid_argument("native instance control differs from its observed cache or disaggregation mode");
        const nlohmann::json scheduling{
            { "chunked_prefill", settings.at("prefill_chunk_tokens") > 0 },
            {   "mixed_batches",              policy.at("mixed_batches") }
        };
        if (implementation.at("scheduling") != scheduling)
            throw std::invalid_argument("native instance scheduling mechanisms differ from the observed implementation");

        sources.push_back({
            { "id", id },
            { "runtime", std::move(runtime) },
            { "model_config", implementation.at("model") },
            { "allocator", implementation.at("allocator") },
            { "attention_backend", implementation.at("attention_backend") },
            { "expert_layout", implementation.value("expert_layout", nlohmann::json()) },
            { "dtype", implementation.at("dtype") },
            { "tp", tp },
            { "pp", pp },
            { "ep", ep },
            { "workers", std::move(workers) },
            { "mode", description.at("mode") },
            { "moe_a2a_backend", policy.at("moe_a2a_backend") },
            { "deepep_mode", policy.at("deepep_mode") },
            { "cache", implementation.at("cache") }
        });
    }
    if (instances.empty()) throw std::invalid_argument("serving requires a native instance");

    peer.send({
        {      "kind",           "source" },
        { "instances", std::move(sources) }
    });
    Timeline timeline(std::move(resources), execution_observer);
    NativeController control(std::move(requests), instances, peer, workload.at("prefixes"), timeline, ingress, service_times,
                             resource_observer, control_observer);
    auto result = ServingSession(control, timeline, service_times, std::move(execution)).run();
    result.update(control.cpu_summary());
    if (!ingress.is_null()) result["arrival_basis"] = "supplied_ingress";
    return result;
}

} // namespace prologue::sglang
