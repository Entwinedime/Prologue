#include "core/graph/graph_io.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "adapters/sglang/templates_io.hpp"
#include "core/contracts/json_io.hpp"
#include "core/contracts/serving.hpp"
#include "core/graph/observation.hpp"
#include "core/graph/projection.hpp"
#include "core/graph/types.hpp"
#include "core/performance/performance_io.hpp"
#include "core/performance/work_features.hpp"
#include "core/templates/entries.hpp"
#include "core/templates/library.hpp"
#include "core/templates/production.hpp"
#include "core/templates/selection.hpp"
#include "core/templates/template_io.hpp"
#include "tools/serving.hpp"

namespace {

using namespace prologue;
using Json = nlohmann::json;

struct ObservedSource {
    explicit ObservedSource(const std::filesystem::path & path) : ObservedSource(JsonFile(path).root()) {}

    explicit ObservedSource(JsonValue input) : ObservedSource(read_coarse_graph(input), input) {}

    explicit ObservedSource(CoarseGraph graph, JsonValue input) : declarations(sglang::NativeTemplates::describe(std::move(graph))) {
        if (input.contains("evidence")) {
            const auto evidence = input.at("evidence");
            if (evidence.contains("window_ns")) window = evidence.at("window_ns").materialize();
        }
    }

    TemplateDeclarations declarations;
    Json window;
};

nlohmann::json work_identities(const ObservedSource & source, const nlohmann::json & observation_window, const DomainContext & context) {
    const auto observed = sglang::NativeTemplates::observed_work(source.declarations);
    prologue::WorkCoordinates coordinates(source.declarations.graph);
    auto features = nlohmann::json::array();
    auto intervals = nlohmann::json::array();
    std::map<std::size_t, std::size_t> serialized;
    for (std::size_t i = 0; i < observed.origins.size(); ++i) {
        const auto & work = source.declarations.graph.work[i];
        const auto & origin = observed.origins[i];
        const auto point = coordinates.index(work);
        const auto descriptor = describe_work(source.declarations.graph, i, context);
        auto slot = features.size();
        if (descriptor || serialized.try_emplace(point, slot).second) features.push_back(feature_document(coordinates[point], descriptor));
        else slot = serialized.at(point);
        intervals.push_back({ work.start, work.finish, origin.definition, origin.interval, slot });
    }

    auto definitions = nlohmann::json::array();
    for (const auto & definition : observed.definitions) definitions.push_back(template_document(*definition));
    return {
        {      "domain", parse_json(observed.domain.raw) },
        {   "window_ns",              observation_window },
        { "definitions",          std::move(definitions) },
        {    "features",             std::move(features) },
        {   "intervals",            std::move(intervals) }
    };
}

enum class Flag { Evidence, RootSite, Trace, Extrapolation, MaxRatio, Topology, Bindings, Fallback, Inputs, Costs, Socket, Collect };
using enum Flag;

constexpr std::array flag_names{ "--evidence",         "--root-site",   "--trace",           "--extrapolation",    "--max-extrapolation-ratio",
                                 "--topology-context", "--bindings",    "--gap-fallback-ns", "--execution-inputs", "--costs",
                                 "--control-socket",   "--collect-gaps" };

constexpr std::string_view option_name(Flag flag) { return flag_names[static_cast<std::size_t>(flag)]; }

struct Arguments {
    std::span<char * const> files;
    std::map<Flag, const char *> options;
};

using Result = std::expected<std::optional<Json>, Json>;

Result project(const Arguments & args) {
    auto projected = prologue::CoarseProjection::project(prologue::read_native_observation(JsonFile(args.files[0]).root()), args.options.contains(Evidence));
    Publication(args.files.back()).encode([&](std::ostream & output) {
        write_graph(output, projected.graph, projected.evidence ? &*projected.evidence : nullptr);
    });
    return std::nullopt;
}

Result templates_command(const Arguments & args) {
    ObservedSource source(args.files[0]);
    if (const auto root = args.options.find(RootSite); root != args.options.end()) {
        auto & [graph, entries] = source.declarations;
        std::erase_if(entries, [&](const auto & entry) { return graph.scopes.at(entry.scope).info.site != root->second; });
        if (entries.empty()) throw std::invalid_argument("requested root site has no observed template entry");
    }
    return template_document(sglang::NativeTemplates::compile(source.declarations));
}

std::filesystem::path option_path(const Arguments & arguments, Flag name) {
    const auto found = arguments.options.find(name);
    return found == arguments.options.end() ? std::filesystem::path{} : std::filesystem::path(found->second);
}

ExtrapolationPolicy policy_option(const Arguments & args, ExtrapolationMode mode) {
    const auto read = [&](Flag name) -> std::string_view {
        const auto found = args.options.find(name);
        return found == args.options.end() ? std::string_view{} : found->second;
    };
    return extrapolation_policy(read(Extrapolation), read(MaxRatio), mode);
}

Result identities_command(const Arguments & args) {
    const ObservedSource source(args.files[0]);
    if (source.window.is_null()) throw std::invalid_argument("work identities require an observation window");
    return work_identities(source, source.window, read_domain_context(option_path(args, Topology)));
}

Result points_command(const Arguments & args) {
    return evaluate_points(read_json(args.files[0]),
                           read_cost_library(args.files[1]),
                           policy_option(args, ExtrapolationMode::Strict),
                           args.options.contains(Bindings));
}

Result action_layouts(const Arguments & args) {
    const ObservedSource observed(args.files[0]);
    const auto & source = observed.declarations;
    const prologue::EntryExtraction extraction(source.graph);
    auto output = Json::object();
    for (const auto & entry : source.entries) {
        std::vector<std::size_t> origins;
        const auto action = extraction.extract(entry.scope, &origins);
        auto layout = action_layout(action);
        for (auto & event : layout.events) event = origins[event];
        output[std::to_string(entry.scope)] = {
            { "identity", std::move(layout.identity) },
            {   "events",   std::move(layout.events) }
        };
    }
    return output;
}

Result link_templates(const Arguments & args) {
    std::vector<prologue::TemplateLibrary> libraries;
    for (const auto & path : read_json(args.files[0])) libraries.push_back(prologue::read_template_library(JsonFile(path.get<std::string>()).root()));
    if (libraries.empty()) throw std::invalid_argument("template linking requires a source library set");
    std::vector<prologue::TemplateLibrary *> sources;
    for (auto & library : libraries) sources.push_back(&library);
    prologue::TemplateLibrary::link_local_implementations(sources);
    const std::filesystem::path directory(args.files[1]);
    if (!std::filesystem::create_directory(directory)) throw std::invalid_argument("template output directory already exists");
    try {
        for (const auto & library : libraries)
            Publication(directory / (std::to_string(library.resources.at(0).rank) + ".json")).write(template_document(library));
    }
    catch (...) {
        // This invocation created the directory; a failed set must not leave apparently complete assets behind.
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
        throw;
    }
    return std::nullopt;
}

Result query_template(const Arguments & args) {
    const auto library = read_template_library(JsonFile(args.files[0]).root());
    return query_template(TemplateSelection(library), read_json(args.files[1]));
}

Result join_observation(const Arguments & args) {
    auto worker = read_template_library(JsonFile(args.files[0]).root());
    const auto joined = worker.join_observation(read_template_library(JsonFile(args.files[1]).root()));
    if (!joined)
        return std::unexpected(Json{
            {   "status", "unbound_evidence_resource" },
            { "resource",  graph_json(joined.error()) }
        });
    return template_document(worker);
}

std::optional<GapCollectionConfig> gap_options(const Arguments & args) {
    const auto fallback = args.options.find(Fallback);
    if (!args.options.contains(Collect)) {
        if (fallback != args.options.end()) throw std::invalid_argument("--gap-fallback-ns requires --collect-gaps");
        return std::nullopt;
    }
    if (!args.options.contains(Costs) || args.options.contains(Inputs) || args.options.contains(Trace))
        throw std::invalid_argument("--collect-gaps requires --costs and excludes --execution-inputs and --trace");
    GapCollectionConfig config;
    if (fallback != args.options.end()) {
        const std::string_view value(fallback->second);
        const auto end = value.data() + value.size();
        const auto [next, error] = std::from_chars(value.data(), end, config.fallback_ns);
        if (error != std::errc{} || next != end || config.fallback_ns < 0)
            throw std::invalid_argument("--gap-fallback-ns requires a nonnegative signed 64-bit integer");
    }
    return config;
}

Result serve_command(const Arguments & args) {
    return serve_one(args.files[0],
                     args.files[1],
                     args.files[2],
                     { .timing = option_path(args, Inputs),
                       .costs = option_path(args, Costs),
                       .trace = option_path(args, Trace),
                       .socket = option_path(args, Socket),
                       .policy = policy_option(args, ExtrapolationMode::Controlled),
                       .topology_context = option_path(args, Topology),
                       .collect_gaps = option_path(args, Collect),
                       .collection = gap_options(args) });
}

Result serve_batch_command(const Arguments & args) {
    serve_batch(args.files[0],
                args.files[1],
                args.files[2],
                { .costs = option_path(args, Costs),
                  .socket = option_path(args, Socket),
                  .policy = policy_option(args, ExtrapolationMode::Controlled),
                  .topology_context = option_path(args, Topology),
                  .collection = gap_options(args) });
    return std::nullopt;
}

constexpr std::array<Flag, 1> evidence{ Evidence }, root_site{ RootSite }, identities{ Topology };
constexpr std::array points{ Bindings, Extrapolation, MaxRatio };
constexpr std::array serving{ Trace, Inputs, Costs, Socket, Extrapolation, MaxRatio, Topology, Collect, Fallback };
constexpr std::array batch{ Costs, Socket, Extrapolation, MaxRatio, Topology, Collect, Fallback };

struct Command {
    std::string_view name;
    std::string_view synopsis;
    std::size_t files;
    Result (*run)(const Arguments &);
    std::span<const Flag> options{};
};

constexpr std::array<Command, 10> commands{
    {
     { "project", "<native-facts.json> <coarse.json> [--evidence]", 2, project, evidence },
     { "action-layouts", "<observed-coarse.json> <layouts.json>", 2, action_layouts },
     { "templates", "<coarse.json> <templates.json> [--root-site <site>]", 2, templates_command, root_site },
     { "work-identities", "<observed-coarse.json> <work.json> [--topology-context <path>]", 2, identities_command, identities },
     { "cost-points",
          "<points.json> <costs.json> <estimates.json> [--bindings] [--extrapolation strict|controlled] [--max-extrapolation-ratio <R>]",
          3,
          points_command,
          points },
     { "link-templates", "<source-libraries.json> <output-directory>", 2, link_templates },
     { "query-template", "<templates.json> <query.json> <answer.json>", 3, query_template },
     { "join-observation", "<worker.json> <observed.json> <candidate.json>", 3, join_observation },

     { "serve",
          "<templates-directory> <task.json> <result.json> [--trace <execution.jsonl>] [--execution-inputs <conditions.json> | --costs <costs.json>] "
          "[--collect-gaps <gaps.json>] [--gap-fallback-ns <ns>] [--control-socket <path>] [--topology-context <path>] [--extrapolation strict|controlled] "
          "[--max-extrapolation-ratio <R>]",
          3,
          serve_command,
          serving },
     { "serve-batch",
          "<templates-directory> <program.json> <jobs-directory> --control-socket <path> [--costs <costs.json>] [--collect-gaps] [--gap-fallback-ns <ns>] "
          "[--topology-context <path>] [--extrapolation strict|controlled] [--max-extrapolation-ratio <R>]",
          3,
          serve_batch_command,
          batch },
     }
};

std::string help(const Command & command) { return "prologue " + std::string(command.name) + " " + std::string(command.synopsis) + "\n"; }

std::string usage() {
    std::string result;
    for (const auto & command : commands) result += help(command);
    return result;
}
} // namespace

namespace prologue {

int run_commands(std::span<char * const> words) {
    if (words.empty()) throw std::invalid_argument(usage());
    const std::string_view name(words.front());
    if (name == "--help" && words.size() == 1) {
        std::cout << usage();
        return 0;
    }
    const auto command = std::ranges::find(commands, name, &Command::name);
    if (command == std::end(commands)) throw std::invalid_argument(usage());
    words = words.subspan(1);
    if (words.size() == 1 && std::string_view(words.front()) == "--help") {
        std::cout << help(*command);
        return 0;
    }
    if (words.size() < command->files) throw std::invalid_argument(help(*command));
    Arguments args{ words.first(command->files), {} };
    for (std::size_t i = command->files; i < words.size(); ++i) {
        const std::string_view key(words[i]);
        const auto option = std::ranges::find(command->options, key, option_name);
        if (option == command->options.end()) throw std::invalid_argument("invalid option " + std::string(key) + "\n" + help(*command));
        const bool takes_value = *option != Evidence && *option != Bindings && (*option != Collect || name != "serve-batch");
        if (takes_value && i + 1 == words.size()) throw std::invalid_argument("invalid option " + std::string(key) + "\n" + help(*command));
        if (!args.options.emplace(*option, takes_value ? words[++i] : nullptr).second) throw std::invalid_argument("repeated option: " + std::string(key));
    }

    const std::filesystem::path destination(args.files.back());
    const auto result = command->run(args);
    if (!result) {
        std::cerr << result.error() << '\n';
        return 1;
    }
    if (*result) {
        Publication(destination).write(**result);
        std::cerr << "Created " << destination.string() << '\n';
    }
    else if (name == "serve" && args.options.contains(Collect)) { std::cerr << "Created " << args.options.at(Collect) << '\n'; }
    else { std::cerr << "Created " << destination << '\n'; }
    return 0;
}
} // namespace prologue

int main(int argc, char ** argv) {
    try {
        return prologue::run_commands(std::span(argv, static_cast<std::size_t>(argc)).subspan(1));
    }
    catch (const prologue::TemplateGap & gap) {
        std::cerr << gap.details() << '\n';
        return 1;
    }
    catch (const std::exception & error) {
        std::cerr << "prologue: " << error.what() << '\n';
        return 1;
    }
}
