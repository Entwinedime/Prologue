#include "tools/commands.hpp"
#include "core/graph/graph_io.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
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
#include "core/serving/execution/timeline.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/templates/entries.hpp"
#include "core/templates/library.hpp"
#include "core/templates/production.hpp"
#include "core/templates/selection.hpp"
#include "core/templates/template_io.hpp"
#include "tools/execution_trace.hpp"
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
        if (descriptor || serialized.try_emplace(point, slot).second)
            features.push_back(feature_document(coordinates[point], descriptor));
        else slot = serialized.at(point);
        intervals.push_back({work.start, work.finish, origin.definition, origin.interval, slot});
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

nlohmann::json work_costs(const ObservedSource & source, const CostLibrary & costs, const DomainContext & context,
                          ExtrapolationPolicy policy, bool bindings) {
    const auto observed = sglang::NativeTemplates::observed_work(source.declarations);
    const auto service = bind_costs(costs, observed.domain, observed.definitions);
    std::optional<CostGapInfo> missing;
    ExtrapolationLedger ledger;
    auto result = service_estimates(service.timing(source.declarations.graph, observed.origins, context, policy, ledger, missing, bindings));
    result["domain"] = parse_json(observed.domain.raw);
    result["first_cost_gap"] = missing ? gap_document(costs, service.identity(), *missing) : Json();
    result["extrapolation"] = ledger_document(costs, ledger);
    return result;
}

nlohmann::json replay(const nlohmann::json & plan, const nlohmann::json & scenarios) {
    std::vector<std::int64_t> releases;
    for (const auto & value : plan.at("releases_ns").get_ref<const nlohmann::json::array_t &>()) releases.push_back(prologue::read_nonnegative_integer(value, "release time"));
    std::vector<prologue::TimedDependency> edges;
    for (const auto name : { "dependencies", "work" }) {
        for (const auto & row : plan.at(name).get_ref<const nlohmann::json::array_t &>()) {
            if (!row.is_array() || row.size() != 3) throw std::invalid_argument("fixed dependency needs two endpoints and an immutable delay");
            edges.push_back({ static_cast<std::size_t>(prologue::read_nonnegative_integer(row[0], "source event")), static_cast<std::size_t>(prologue::read_nonnegative_integer(row[1], "target event")), prologue::read_nonnegative_integer(row[2], "fixed delay") });
        }
    }

    auto times = nlohmann::json::object();
    auto work = std::span(edges).subspan(plan.at("dependencies").size());
    std::vector<std::int64_t> fixed_delays;
    for (const auto & edge : work) fixed_delays.push_back(edge.delay_ns);
    for (const auto & [name, values] : scenarios.get_ref<const nlohmann::json::object_t &>()) {
        if (!values.is_array() || values.size() != work.size()) throw std::invalid_argument("fixed replay needs one service value per declared work interval");
        for (std::size_t index = 0; index < work.size(); ++index) {
            const auto service = prologue::read_nonnegative_integer(values[index], "service duration");
            if (service > std::numeric_limits<std::int64_t>::max() - fixed_delays[index])
                throw std::overflow_error("fixed work delay exceeds int64 nanoseconds");
            work[index].delay_ns = fixed_delays[index] + service;
        }
        times[name] = prologue::Timeline::replay(releases, edges);
    }
    return {{ "event_times_ns", std::move(times) }};
}

nlohmann::json execute(const prologue::CoarseGraph & graph, const nlohmann::json & timing, prologue::ExecutionObserver * observer) {
    std::vector<prologue::ServiceDuration> work_ns;
    for (const auto & value : timing.at("work_ns").get_ref<const nlohmann::json::array_t &>()) {
        if (value.is_null()) work_ns.push_back(std::nullopt);
        else work_ns.push_back(prologue::read_integer(value, "service_ns"));
    }
    std::vector<prologue::BoundaryCondition> boundaries;
    if (timing.contains("boundaries")) {
        for (const auto & value : timing.at("boundaries").get_ref<const nlohmann::json::array_t &>()) {
            const auto fields = prologue::read_parameters(value);
            if (fields.size() != 3 || fields.at("event") < 0)
                throw std::invalid_argument("completion condition requires event, begin_ns and end_ns");
            boundaries.push_back({ static_cast<std::size_t>(fields.at("event")), prologue::TimeWindow{ fields.at("begin_ns"), fields.at("end_ns") } });
        }
    }

    // This command executes supplied dependencies; it does not allocate state or choose serving actions.
    if (timing.at("initial_inputs") != "ready") throw std::invalid_argument("graph execution requires explicitly ready initial inputs");
    auto supplied = prologue::GraphTiming::conditioned(graph, std::move(work_ns), std::move(boundaries));
    prologue::Timeline timeline(graph.resources, observer);
    const auto events = timeline.insert(graph, supplied, {});
    std::size_t completed = 0;
    while (timeline.advance()) ++completed;
    if (!timeline.done()) throw std::runtime_error("graph execution stalled with " + std::to_string(events.size() - completed) + " unfinished boundaries");
    const auto conditioned = std::ranges::count_if(supplied.work_ns, [](const auto & value) { return !value; });
    nlohmann::json result{
        {   "duration_basis", conditioned ? "given_service_and_completion_conditions" : "given_service_durations" },
        { "given_service_durations", supplied.work_ns.size() - static_cast<std::size_t>(conditioned) },
        { "completion_conditioned_work", conditioned },
        {   "initial_inputs",                                                                    "ready" },
        {     "completed_ns",                                                          timeline.now_ns() },
        { "completed_events",                                                                  completed },
        {   "work_intervals",                                                          graph.work.size() }
    };
    if (!supplied.boundaries.empty()) {
        result["boundary_events"] = supplied.boundaries.size();
        result["completion_time_selection"] = "earliest_causal_time_within_supplied_windows";
    }
    return result;
}

struct Arguments {
    std::span<char * const> files;
    std::map<std::string_view, const char *> options;
};

using Result = std::optional<Json>;

Result project(const Arguments & args) {
    auto projected = prologue::CoarseProjection::project(prologue::read_native_observation(JsonFile(args.files[0]).root()), args.options.contains("--evidence"));
    Publication(args.files.back()).encode([&](std::ostream & output) {
        write_graph(output, projected.graph, projected.evidence ? &*projected.evidence : nullptr);
    });
    return std::nullopt;
}

Result templates_command(const Arguments & args) {
    ObservedSource source(args.files[0]);
    if (const auto root = args.options.find("--root-site"); root != args.options.end()) {
        auto & [graph, entries] = source.declarations;
        std::erase_if(entries, [&](const auto & entry) { return graph.scopes.at(entry.scope).info.site != root->second; });
        if (entries.empty()) throw std::invalid_argument("requested root site has no observed template entry");
    }
    return template_document(sglang::NativeTemplates::compile(source.declarations));
}

std::filesystem::path option_path(const Arguments & arguments, std::string_view name);

ExtrapolationPolicy policy_option(const Arguments & args, ExtrapolationMode mode) {
    const auto read = [&](std::string_view name) -> std::string_view {
        const auto found = args.options.find(name);
        return found == args.options.end() ? std::string_view{} : found->second;
    };
    return extrapolation_policy(read("--extrapolation"), read("--max-extrapolation-ratio"), mode);
}

Result identities_command(const Arguments & args) {
    const ObservedSource source(args.files[0]);
    if (source.window.is_null()) throw std::invalid_argument("work identities require an observation window");
    return work_identities(source, source.window, read_domain_context(option_path(args, "--topology-context")));
}

Result costs_command(const Arguments & args) {
    return work_costs(ObservedSource(args.files[0]), read_cost_library(args.files[1]),
                      read_domain_context(option_path(args, "--topology-context")),
                      policy_option(args, ExtrapolationMode::Controlled), args.options.contains("--bindings"));
}

Result points_command(const Arguments & args) {
    return evaluate_points(read_json(args.files[0]), read_cost_library(args.files[1]),
                           policy_option(args, ExtrapolationMode::Strict), args.options.contains("--bindings"));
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
        auto tails = nlohmann::json::array();
        for (auto & tail : action_host_tails(action))
            tails.push_back({{"identity", std::move(tail.identity)}, {"event", origins[tail.event]}});
        output[std::to_string(entry.scope)] = {{"identity", std::move(layout.identity)},
            {"events", std::move(layout.events)}, {"host_tails", std::move(tails)}};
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

Result template_evidence(const Arguments & args) {
    const auto library = read_template_library(JsonFile(args.files[0]).root());
    const auto observed = read_template_library(JsonFile(args.files[1]).root());
    return template_evidence(observed, read_json(args.files[2]), library);
}

Result join_observation(const Arguments & args) {
    auto worker = read_template_library(JsonFile(args.files[0]).root());
    const auto joined = worker.join_observation(read_template_library(JsonFile(args.files[1]).root()));
    if (!joined)
        throw TemplateGap({
            {   "status", "unbound_evidence_resource" },
            { "resource",  graph_json(joined.error()) }
        });
    return template_document(worker);
}

Result supplement_template(const Arguments & args) {
    const auto library = read_template_library(JsonFile(args.files[0]).root());
    return template_document(supplement_template(library, read_json(args.files[1]), read_json(args.files[2])));
}

Result instantiate(const Arguments & args) {
    const auto library = read_template_library(JsonFile(args.files[0]).root());
    const auto source = read_json(args.files[1]);
    const auto environment = std::make_shared<const Json>(source.at("environment"));
    const auto domain = canonical_json(sglang::NativeTemplates::domain(*environment));
    const auto parameters = read_parameters(source.at("parameters"));
    std::vector<Resource> resources;
    for (const auto & resource : source.at("resources").get_ref<const Json::array_t &>())
        resources.push_back(read_resource(resource));

    GraphInvocation call{ parameters,
                          resources,
                          read_scope_work(source.at("work")),
                          source.at("identity").get<std::string>(),
                          std::make_shared<const CanonicalJson>(CanonicalJson{ environment->dump() }),
                          domain,
                          {} };
    call.pools = source.at("pools").get<std::map<std::string, std::string>>();
    if (source.contains("signals")) call.signals = source.at("signals").get<std::map<std::string, std::string>>();
    if (source.contains("state_inputs")) {
        for (const auto & [name, value] : source.at("state_inputs").items()) call.state_inputs.emplace(name, read_state_bindings(value));
    }
    for (const auto & [name, storage] : source.at("storage").get_ref<const Json::object_t &>()) {
        const auto version = read_integer(storage.at("version"), "version");
        call.storage.emplace(name, StorageBinding{ storage.at("identity").get<std::string>(), version });
    }
    const TemplateSelection selection(library);
    const auto & action = source.at("action").get_ref<const std::string &>();
    const auto entry =
        selection.select(action, canonical_json(source.at("condition")), parameters, call.state_inputs, call.work->admitted_members(), call.work.get());
    if (!entry) throw TemplateGap(template_document(entry.error()));
    return graph_document(library.instantiate(*entry, call));
}

Result replay_command(const Arguments & args) {
    return replay(read_json(args.files[0]), read_json(args.files[1]));
}

Result execute_command(const Arguments & args) {
    std::unique_ptr<ExecutionTrace> trace;
    if (args.options.contains("--trace")) trace = std::make_unique<ExecutionTrace>(args.options.at("--trace"));
    auto output = execute(read_coarse_graph(JsonFile(args.files[0]).root()), read_json(args.files[1]), trace.get());
    if (trace) trace->finish();
    return output;
}

std::filesystem::path option_path(const Arguments & arguments, std::string_view name) {
    const auto found = arguments.options.find(name);
    return found == arguments.options.end() ? std::filesystem::path{} : std::filesystem::path(found->second);
}

std::optional<GapCollectionConfig> gap_options(const Arguments & args) {
    const auto fallback = args.options.find("--gap-fallback-ns");
    if (!args.options.contains("--collect-gaps")) {
        if (fallback != args.options.end()) throw std::invalid_argument("--gap-fallback-ns requires --collect-gaps");
        return std::nullopt;
    }
    if (!args.options.contains("--costs") || args.options.contains("--execution-inputs") || args.options.contains("--trace"))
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
                     { option_path(args, "--execution-inputs"),
                       option_path(args, "--costs"),
                       option_path(args, "--trace"),
                       option_path(args, "--control-socket"),
                       policy_option(args, ExtrapolationMode::Controlled),
                       option_path(args, "--topology-context"),
                       option_path(args, "--collect-gaps"),
                       gap_options(args) });
}

Result serve_batch_command(const Arguments & args) {
    serve_batch(args.files[0],
                args.files[1],
                args.files[2],
                { .costs = option_path(args, "--costs"),
                  .socket = option_path(args, "--control-socket"),
                  .policy = policy_option(args, ExtrapolationMode::Controlled),
                  .topology_context = option_path(args, "--topology-context"),
                  .collection = gap_options(args) });
    return std::nullopt;
}

struct Option {
    std::string_view name;
    bool takes_value;
};

constexpr std::array evidence{
    Option{ "--evidence", false }
};
constexpr std::array root_site{
    Option{ "--root-site", true }
};
constexpr std::array trace{
    Option{ "--trace", true }
};
constexpr Option extrapolation{ "--extrapolation", true }, max_ratio{ "--max-extrapolation-ratio", true }, topology{ "--topology-context", true },
    bindings{ "--bindings", false }, fallback{ "--gap-fallback-ns", true };
constexpr std::array identities{ topology };
constexpr std::array points{ bindings, extrapolation, max_ratio };
constexpr std::array work_options{ bindings, extrapolation, max_ratio, topology };
constexpr std::array serving{
    trace[0],
    Option{ "--execution-inputs", true },
    Option{            "--costs", true },
    Option{   "--control-socket", true },
    extrapolation,
    max_ratio,
    topology,
    Option{     "--collect-gaps", true },
    fallback
};
constexpr std::array batch{
    Option{          "--costs",  true },
    Option{ "--control-socket",  true },
    extrapolation, max_ratio, topology, Option{   "--collect-gaps", false },
    fallback
};

struct Command {
    std::string_view name;
    std::string_view synopsis;
    std::size_t files;
    Result (*run)(const Arguments &);
    std::span<const Option> options{};
};

constexpr std::array<Command, 16> commands{
    {
     { "project", "<native-facts.json> <coarse.json> [--evidence]", 2, project, evidence },
     { "action-layouts", "<observed-coarse.json> <layouts.json>", 2, action_layouts },
     { "templates", "<coarse.json> <templates.json> [--root-site <site>]", 2, templates_command, root_site },
     { "work-identities", "<observed-coarse.json> <work.json> [--topology-context <path>]", 2, identities_command, identities },
     { "work-costs",
          "<observed-coarse.json> <costs.json> <services.json> [--bindings] [--topology-context <path>] [--extrapolation strict|controlled] "
          "[--max-extrapolation-ratio <R>]",
          3,
          costs_command,
          work_options },
     { "cost-points",
          "<points.json> <costs.json> <estimates.json> [--bindings] [--extrapolation strict|controlled] [--max-extrapolation-ratio <R>]",
          3,
          points_command,
          points },
     { "link-templates", "<source-libraries.json> <output-directory>", 2, link_templates },
     { "query-template", "<templates.json> <query.json> <answer.json>", 3, query_template },
     { "join-observation", "<worker.json> <observed.json> <candidate.json>", 3, join_observation },
     { "template-evidence", "<templates.json> <observed-templates.json> <measured-call.json> <evidence.json>", 4, template_evidence },
     { "supplement-template", "<templates.json> <query.json> <evidence.json> <candidate.json>", 4, supplement_template },
     { "instantiate", "<templates.json> <invocation.json> <coarse.json>", 3, instantiate },
     { "execute", "<coarse.json> <given-timing.json> <execution.json> [--trace <execution.jsonl>]", 3, execute_command, trace },
     { "replay", "<fixed-execution.json> <services.json> <event-times.json>", 3, replay_command },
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

std::string help(const Command & command) {
    return "prologue " + std::string(command.name) + " " + std::string(command.synopsis) + "\n";
}

std::string usage() {
    std::string result;
    for (const auto & command : commands) result += help(command);
    return result;
}

} // namespace

namespace prologue {

void run_commands(std::span<char * const> words) {
    if (words.empty()) throw std::invalid_argument(usage());
    const std::string_view name(words.front());
    if (name == "--help" && words.size() == 1) {
        std::cout << usage();
        return;
    }
    const auto command = std::ranges::find(commands, name, &Command::name);
    if (command == std::end(commands)) throw std::invalid_argument(usage());
    words = words.subspan(1);
    if (words.size() == 1 && std::string_view(words.front()) == "--help") {
        std::cout << help(*command);
        return;
    }
    if (words.size() < command->files) throw std::invalid_argument(help(*command));
    Arguments args{words.first(command->files), {}};
    for (std::size_t i = command->files; i < words.size(); ++i) {
        const std::string_view key(words[i]);
        const auto option = std::ranges::find(command->options, key, &Option::name);
        if (option == command->options.end() || (option->takes_value && i + 1 == words.size()))
            throw std::invalid_argument("invalid option " + std::string(key) + "\n" + help(*command));
        const char * value = option->takes_value ? words[++i] : nullptr;
        if (!args.options.emplace(key, value).second) throw std::invalid_argument("repeated option: " + std::string(key));
    }

    const std::filesystem::path destination(args.files.back());
    if (const auto result = command->run(args)) {
        Publication(destination).write(*result);
        std::cerr << "Created " << destination.string() << '\n';
    }
    else if (name == "serve" && args.options.contains("--collect-gaps")) { std::cerr << "Created " << args.options.at("--collect-gaps") << '\n'; }
    else { std::cerr << "Created " << destination << '\n'; }
}

} // namespace prologue
