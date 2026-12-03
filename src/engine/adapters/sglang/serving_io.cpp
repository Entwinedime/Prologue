#include "adapters/sglang/serving_io.hpp"

#include "core/contracts/json_io.hpp"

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

#include "adapters/sglang/templates_io.hpp"
#include "adapters/sglang/workers_io.hpp"
#include "core/contracts/serving.hpp"
#include "core/serving/controller/control_peer.hpp"
#include "core/serving/controller/native.hpp"
#include "core/serving/execution/dependencies.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/service.hpp"
#include "core/serving/service_times.hpp"
#include "core/serving/serving_io.hpp"
#include "core/serving/session.hpp"

namespace prologue::sglang {

ServingTask read_serving_task(TemplateSelections & selections, const nlohmann::json & task, const nlohmann::json & timing) {
    const auto & workload = task.at("workload");
    ServingTask result;
    result.requests = read_requests(workload.at("requests"));
    const auto given = task.contains("given_work_ns");
    if (given) result.given = read_nonnegative_integer(task.at("given_work_ns"), "given_work_ns");
    if (!timing.is_null()) result.timing = read_execution_inputs(timing);
    const nlohmann::json empty;
    const auto & ingress = timing.is_null() ? empty : timing.at("ingress");
    if (!ingress.is_null() && !ingress.is_object()) throw std::invalid_argument("ingress must be an instance mapping");
    result.observed_ingress = !ingress.is_null();
    std::set<std::string> instance_ids;
    std::set<std::string> groups;
    auto sources = nlohmann::json::array();

    for (const auto & description : task.at("instances").get_ref<const nlohmann::json::array_t &>()) {
        const auto id = description.at("id").get<std::string>();
        if (id.empty() || !instance_ids.insert(id).second) throw std::invalid_argument("serving instance identities must be unique and nonempty");
        const auto settings = read_parameters(description.at("settings"));
        const ServingSettings capacity(settings.at("max_running_requests"),
                                       settings.at("max_total_tokens"),
                                       settings.at("page_size"),
                                       settings.at("max_prefill_tokens"));
        const auto & policy = description.at("control");
        std::optional<std::int64_t> microbatch_requests;
        if (const auto found = settings.find("microbatch_requests"); found != settings.end()) {
            if (found->second <= 0) throw std::invalid_argument("microbatch_requests must be positive when specified");
            microbatch_requests = found->second;
        }

        // Unspecified microbatch capacity is computed by the native scheduler for its actual pipeline depth.
        auto & instance = result.instances.emplace_back(
            ServingTask::Instance{ id,
                                   capacity,
                                   microbatch_requests,
                                   settings.at("prefill_chunk_tokens"),
                                   policy.at("mixed_batches").get<bool>(),
                                   { description.at("expert_routes").dump() },
                                   ingress.is_null() ? std::nullopt : std::optional(read_ingress(ingress.at(id), result.requests)),
                                   {} });
        nlohmann::json implementation;
        nlohmann::json runtime;
        std::vector<std::size_t> ranks;
        auto workers = nlohmann::json::array();
        std::int64_t tp = 0, pp = 0, ep = 0;
        for (const auto & binding : description.at("participants").get_ref<const nlohmann::json::array_t &>()) {
            const auto group = binding.at("id").get<std::string>();
            if (group.empty() || !groups.insert(group).second) throw std::invalid_argument("serving participant identities must be unique and nonempty");
            const auto template_source = binding.at("template").get<std::size_t>();
            const auto & selection = selections.get(template_source);
            const auto & library = selection.library();
            const auto & environment = binding.at("environment");
            const auto & parallel = environment.at("parallel");

            if (ranks.empty()) {
                implementation = environment.at("implementation");
                runtime = {
                    { "framework_revision", implementation.at("framework_revision") },
                    {              "torch",                 environment.at("torch") }
                };
                tp = parallel.at("logical_tp").get<std::int64_t>();
                pp = parallel.at("logical_pp").get<std::int64_t>();
                ep = parallel.at("logical_ep").get<std::int64_t>();
                if (tp <= 0 || pp <= 0 || ep <= 0 || ep > tp || tp % ep != 0) throw std::invalid_argument("invalid native parallel topology");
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
            instance.participants.push_back({ group,
                                              rank,
                                              template_source,
                                              { environment.dump() },
                                              canonical_json(NativeTemplates::domain(environment)),
                                              read_worker_placement(library, environment) });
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
    if (result.instances.empty()) throw std::invalid_argument("serving requires a native instance");
    if (result.observed_ingress && ingress.size() != result.instances.size()) throw std::invalid_argument("ingress must describe every serving instance");
    result.sources = { sources.dump() };
    result.prefixes = { workload.at("prefixes").dump() };
    return result;
}

} // namespace prologue::sglang
