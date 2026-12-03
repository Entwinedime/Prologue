#include "adapters/sglang/serving_io.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "adapters/sglang/templates_io.hpp"
#include "adapters/sglang/workers.hpp"
#include "core/contracts/json_io.hpp"
#include "core/contracts/serving.hpp"
#include "core/serving/serving_io.hpp"

namespace prologue::sglang {

namespace {

WorkerPlacement read_worker_placement(const TemplateLibrary & library, const nlohmann::json & environment) {
    const auto template_domain = parse_json(library.domain.raw);
    const auto & roles = template_domain.at("worker_roles");
    const auto rank = read_nonnegative_integer(environment.at("parallel").at("rank"), "rank");
    const auto & source = roles.at(std::to_string(library.resources.at(0).rank));
    const auto & target = roles.at(std::to_string(rank));
    WorkerPlacement result{ rank, {}, {}, {}, {} };
    if (source.at("representative") != target.at("representative")) throw std::invalid_argument("target worker has no source-declared equivalent role");
    auto domain = NativeTemplates::domain(environment);
    for (const auto name : { "parallel", "kv_layout", "expert_layers", "kv_peers" }) {
        if (!source.contains(name)) continue;
        auto binding = source.at(name);
        if (std::string_view(name) == "parallel") binding.erase("rank");
        domain[name] = std::move(binding);
    }

    // Placement changes require source evidence; all remaining implementation facts must still match.
    if (canonical_json(domain) != library.domain) throw std::invalid_argument("action provider requires a matching implementation domain");
    const auto & source_sites = source.at("modules");
    const auto & target_sites = target.at("modules");
    for (std::size_t index = 0; index < source_sites.size(); ++index)
        result.sites.emplace(source_sites.at(index).get<std::string>(), target_sites.at(index).get<std::string>());
    const auto bind_pool = [&](const std::string & name, const nlohmann::json & source_pool, const nlohmann::json & target_pool) {
        const auto source_begin = source_pool.at("start_layer").get<std::int64_t>();
        const auto source_end = source_pool.at("end_layer").get<std::int64_t>();
        const auto target_begin = target_pool.at("start_layer").get<std::int64_t>();
        auto & layers = result.layers[name];
        for (auto layer = source_begin; layer < source_end; ++layer) layers.emplace(layer, target_begin + (layer - source_begin));
    };
    bind_pool("local", source.at("kv_layout"), target.at("kv_layout"));
    if (source.contains("kv_peers")) {
        for (const auto & [name, peer] : source.at("kv_peers").items()) bind_pool(name, peer.at("layout"), target.at("kv_peers").at(name).at("layout"));
    }

    const auto read_groups = [](const nlohmann::json & role) {
        std::map<std::string, WorkerPlacement::Group> groups;
        for (const auto & [name, row] : role.at("groups").items()) {
            groups.emplace(name,
                           WorkerPlacement::Group{ row.at("channel").get<std::string>(),
                                                   row.at("role").get<std::string>(),
                                                   row.at("members").get<std::vector<std::int64_t>>() });
        }
        return groups;
    };
    result.source_groups = read_groups(source);
    result.target_groups = read_groups(target);
    return result;
}

} // namespace

ServingTask read_serving_task(TemplateSelections & selections, const nlohmann::json & task, const nlohmann::json & timing) {
    const auto & workload = task.at("workload");
    ServingTask result;
    result.requests = read_requests(workload.at("requests"));
    const auto given = task.contains("given_work_ns");
    if (given) result.given = read_nonnegative_integer(task.at("given_work_ns"), "given_work_ns");
    if (!timing.is_null()) result.timing = read_execution_inputs(timing);
    const nlohmann::json empty;
    const auto & ingress = timing.is_null() ? empty : timing.at("ingress");
    result.observed_ingress = !ingress.is_null();
    auto sources = nlohmann::json::array();

    for (const auto & description : task.at("instances").get_ref<const nlohmann::json::array_t &>()) {
        const auto id = description.at("id").get<std::string>();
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
        auto workers = nlohmann::json::array();
        std::int64_t tp = 0, pp = 0, ep = 0;
        for (const auto & binding : description.at("participants").get_ref<const nlohmann::json::array_t &>()) {
            const auto group = binding.at("id").get<std::string>();
            const auto template_source = binding.at("template").get<std::size_t>();
            const auto & selection = selections.get(template_source);
            const auto & library = selection.library();
            const auto & environment = binding.at("environment");
            const auto & parallel = environment.at("parallel");

            if (workers.empty()) {
                implementation = environment.at("implementation");
                runtime = {
                    { "framework_revision", implementation.at("framework_revision") },
                    {              "torch",                 environment.at("torch") }
                };
                tp = parallel.at("logical_tp").get<std::int64_t>();
                pp = parallel.at("logical_pp").get<std::int64_t>();
                ep = parallel.at("logical_ep").get<std::int64_t>();
            }
            const auto rank = read_integer(binding.at("rank"), "rank");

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
    result.sources = { sources.dump() };
    result.prefixes = { workload.at("prefixes").dump() };
    return result;
}

} // namespace prologue::sglang
