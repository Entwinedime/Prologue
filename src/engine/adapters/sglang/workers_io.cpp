#include "adapters/sglang/workers_io.hpp"

#include "adapters/sglang/templates_io.hpp"
#include "core/contracts/json_io.hpp"

namespace prologue::sglang {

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
        if (target.at(name) != environment.at(name)) throw std::invalid_argument("target worker differs from its observed role binding");
        auto binding = source.at(name);
        if (std::string_view(name) == "parallel") binding.erase("rank");
        if (binding != template_domain.at(name)) throw std::invalid_argument("source worker facts disagree with the template domain");
        domain[name] = std::move(binding);
    }

    // Placement changes require source evidence; all remaining implementation facts must still match.
    if (canonical_json(domain) != library.domain) throw std::invalid_argument("action provider requires a matching implementation domain");
    const auto & source_sites = source.at("modules");
    const auto & target_sites = target.at("modules");
    if (source_sites.size() != target_sites.size()) throw std::invalid_argument("equivalent workers require corresponding native module positions");
    for (std::size_t index = 0; index < source_sites.size(); ++index) {
        if (!result.sites.emplace(source_sites.at(index).get<std::string>(), target_sites.at(index).get<std::string>()).second)
            throw std::invalid_argument("native worker contains duplicate module bindings");
    }
    const auto bind_pool = [&](const std::string & name, const nlohmann::json & source_pool, const nlohmann::json & target_pool) {
        const auto source_begin = source_pool.at("start_layer").get<std::int64_t>();
        const auto source_end = source_pool.at("end_layer").get<std::int64_t>();
        const auto target_begin = target_pool.at("start_layer").get<std::int64_t>();
        const auto target_end = target_pool.at("end_layer").get<std::int64_t>();
        if (source_end - source_begin != target_end - target_begin) throw std::invalid_argument("equivalent workers require equal native pool layer counts");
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

} // namespace prologue::sglang
