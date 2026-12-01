#include "core/contracts/checked_duration.hpp"
#include "core/legacy/result_bridge.hpp"

#include "tools/commands.hpp"

#include <algorithm>
#include <array>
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

#include "core/legacy/json_io.hpp"
#include "core/contracts/serving.hpp"
#include "adapters/registry.hpp"
#include "tools/execution_trace.hpp"
#include "tools/serving.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/serving/execution/timing.hpp"
#include "core/graph/observation.hpp"
#include "core/graph/types.hpp"
#include "core/performance/work_costs.hpp"
#include "core/performance/work_features.hpp"
#include "core/templates/entries.hpp"
#include "core/graph/projection.hpp"
#include "core/templates/production.hpp"
#include "core/templates/library.hpp"
#include "core/templates/selection.hpp"
#include "adapters/sglang/contract.hpp"

namespace {

using namespace prologue;
using Json = nlohmann::json;

JsonDocument read_document(const std::filesystem::path & path) {
    auto document = JsonDocument::read(path);
    if (!document) throw DiagnosticError(document.error());
    return std::move(*document);
}

struct ObservedSource {
    explicit ObservedSource(const char * path) : ObservedSource(read_document(path)) {}
    explicit ObservedSource(const JsonDocument & file) : ObservedSource(root_view(file)) {}
    explicit ObservedSource(const StructuredValue & input) : ObservedSource(prologue::unwrap_or_throw(CoarseGraph::read(input)), input) {}

    ObservedSource(CoarseGraph graph, const StructuredValue & input)
        : adapter(*unwrap_or_throw(framework(*graph.environment))), declarations(unwrap_or_throw(adapter.describe(std::move(graph)))) {
        if (const auto * evidence = input.find("evidence")) {
            if (const auto * time = evidence->find("window_ns")) window = legacy_json(*time);
        }
    }

    const Framework & adapter;
    TemplateDeclarations declarations;
    Json window;
};

nlohmann::json work_identities(const ObservedSource & source, const nlohmann::json & observation_window) {
    const auto observed = unwrap_or_throw(source.adapter.observed_work(source.declarations));
    prologue::WorkCoordinates coordinates(source.declarations.graph);
    auto features = nlohmann::json::array();
    auto intervals = nlohmann::json::array();
    for (std::size_t i = 0; i < observed.origins.size(); ++i) {
        const auto & work = source.declarations.graph.work[i];
        const auto & origin = observed.origins[i];
        const auto point = coordinates.index(work);
        if (point == features.size()) features.push_back(coordinates[point].document());
        intervals.push_back({work.start, work.finish, origin.definition, origin.interval, point});
    }

    auto definitions = nlohmann::json::array();
    for (const auto & definition : observed.definitions) definitions.push_back(definition->document());
    return {{"domain", observed.domain}, {"window_ns", observation_window},
            {"definitions", std::move(definitions)}, {"features", std::move(features)}, {"intervals", std::move(intervals)}};
}

nlohmann::json work_costs(const ObservedSource & source, JsonValue costs, bool bindings) {
    const auto observed = unwrap_or_throw(source.adapter.observed_work(source.declarations));
    nlohmann::json missing;
    const prologue::WorkCosts service(observed.domain, observed.definitions, costs);
    auto result = prologue::service_estimates(service.timing(source.declarations.graph, observed.origins, &missing, bindings));
    result["domain"] = observed.domain;
    result["first_cost_gap"] = std::move(missing);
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
            work[index].delay_ns = prologue::unwrap_or_throw(prologue::checked_add(fixed_delays[index], service, "/work/delay_ns"));
        }
        times[name] = prologue::Timeline::replay(releases, edges);
    }
    return {{ "event_times_ns", std::move(times) }};
}

nlohmann::json execute(const prologue::CoarseGraph & graph, const nlohmann::json & timing, prologue::ExecutionObserver * observer) {
    unwrap_or_throw(prologue::require_fields(timing.get_ref<const nlohmann::json::object_t &>(),
                                            {"initial_inputs", "work_ns", "boundaries"}, ""));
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
            boundaries.push_back({ prologue::unwrap_or_throw(graph.input_event_index(fields.at("event"))), prologue::TimeWindow{ fields.at("begin_ns"), fields.at("end_ns") } });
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

using CommandResult = std::optional<Json>;

TemplateLibrary read_template_library(const std::filesystem::path & path) {
    const JsonFile file(path);
    const auto document = structured_json(root_view(file).materialize());
    return unwrap_selection_or_throw(sglang::read_library(document));
}

CommandResult project(const Arguments & args) {
    const auto file = read_document(args.files[0]);
    auto projected = prologue::unwrap_or_throw(prologue::CoarseProjection::project(prologue::unwrap_or_throw(prologue::NativeObservation::read(root_view(file))), args.options.contains("--evidence")));
    Publication(args.files.back()).encode([&](std::ostream & output) {
        unwrap_or_throw(projected.graph.write(output, projected.evidence ? &*projected.evidence : nullptr));
    });
    return std::nullopt;
}

TemplateLibrary compile_observation(const Arguments & args) {
    ObservedSource source(args.files[0]);
    if (const auto root = args.options.find("--root-site"); root != args.options.end()) {
        auto & [graph, entries] = source.declarations;
        std::erase_if(entries, [&](const auto & entry) { return graph.scopes.at(entry.scope).info.site != root->second; });
        if (entries.empty()) throw std::invalid_argument("requested root site has no observed template entry");
    }
    return unwrap_or_throw(source.adapter.compile(source.declarations));
}

CommandResult templates_command(const Arguments & args) {
    const auto digest = sglang::contract_identity().at("shared_digest").get<std::string>();
    return unwrap_or_throw(compile_observation(args).addressed_document(digest));
}

CommandResult compile_templates(const Arguments & args) {
    return templates_command(args);
}

CommandResult identities_command(const Arguments & args) {
    const ObservedSource source(args.files[0]);
    if (source.window.is_null()) throw std::invalid_argument("work identities require an observation window");
    return work_identities(source, source.window);
}

CommandResult costs_command(const Arguments & args) {
    const JsonFile asset(args.files[1]);
    return work_costs(ObservedSource(args.files[0]), root_view(asset), args.options.contains("--bindings"));
}

CommandResult points_command(const Arguments & args) {
    const JsonFile points(args.files[0]), asset(args.files[1]);
    return WorkCosts::evaluate(root_view(points), root_view(asset), args.options.contains("--bindings"));
}

CommandResult action_layouts(const Arguments & args) {
    const ObservedSource observed(args.files[0]);
    const auto & source = observed.declarations;
    std::vector<std::size_t> action_roots;
    for (const auto & entry : source.entries) action_roots.push_back(entry.scope);
    const prologue::EntryExtraction extraction(source.graph, action_roots);
    const auto bindings_for = [&](const auto & layout, const auto & origins) {
        auto bindings = Json::array();
        for (const auto & binding : layout.event_bindings)
            bindings.push_back({{"event_slot", binding.event_slot}, {"event_id", source.graph.input_event_id(origins[binding.event_id])}});
        return bindings;
    };
    auto output = Json::object();
    std::map<std::tuple<std::optional<std::size_t>, std::string, std::string>, std::size_t> occurrences;
    for (const auto & entry : source.entries) {
        std::vector<std::size_t> origins;
        const auto action = unwrap_or_throw(extraction.extract(entry.scope, &origins));
        auto layout = prologue::unwrap_or_throw(action.action_layout());
        auto bindings = bindings_for(layout, origins);
        auto tails = nlohmann::json::array();
        for (auto & tail : action.action_host_tails())
            tails.push_back({{"identity", std::move(tail.identity)}, {"event", source.graph.input_event_id(origins[tail.event])}});
        const auto layout_id = content_id(DigestDomain::layout, layout.identity);
        if (!layout_id) throw DiagnosticError(layout_id.error());
        const auto & root = source.graph.scopes[entry.scope].info;
        auto members = legacy_json(root.work->get_or("members", StructuredValue::array()));
        for (auto & member : members) member.erase("slot");
        const auto occurrence = occurrences[{root.parent, root.site, entry.action}]++;
        const auto action_id = content_id(DigestDomain::action, Json{
            {"namespace", source.graph.environment->at("framework")}, {"profile_site", root.site},
            {"role", entry.action}, {"member_progress_vector", std::move(members)},
            {"parent_slot", root.parent ? Json(*root.parent) : Json(nullptr)}, {"occurrence", occurrence},
        });
        auto & published = output[std::to_string(source.graph.input_scope_id(entry.scope))];
        published = {{"identity", std::move(layout.identity)}, {"layout_id", *layout_id},
            {"action_id", action_id}, {"action_kind", root.role},
            {"event_bindings", std::move(bindings)}, {"host_tails", std::move(tails)}};
        if (extraction.has_nested_actions(entry.scope)) {
            std::vector<std::size_t> nested_actions;
            origins.clear();
            auto cut = unwrap_or_throw(extraction.extract(entry.scope, &origins, &nested_actions));
            auto combined = unwrap_or_throw(cut.action_layout(nested_actions));
            const auto combined_id = content_id(DigestDomain::layout, combined.identity);
            if (!combined_id) throw DiagnosticError(combined_id.error());
            published["nested_layout"] = {{"layout_id", *combined_id}, {"identity", std::move(combined.identity)},
                                          {"event_bindings", bindings_for(combined, origins)}};
        }
    }
    return output;
}

CommandResult link_templates(const Arguments & args) {
    std::vector<prologue::TemplateLibrary> libraries;
    for (const auto & path : read_json(args.files[0])) libraries.push_back(read_template_library(path.get<std::string>()));
    if (libraries.empty()) throw std::invalid_argument("template linking requires a source library set");
    std::vector<prologue::TemplateLibrary *> sources;
    for (auto & library : libraries) sources.push_back(&library);
    unwrap_or_throw(prologue::TemplateLibrary::link_local_implementations(sources));
    const std::filesystem::path directory(args.files[1]);
    if (!std::filesystem::create_directory(directory)) throw std::invalid_argument("template output directory already exists");
    try {
        const auto digest = sglang::contract_identity().at("shared_digest").get<std::string>();
        for (const auto & library : libraries)
            Publication(directory / (std::to_string(library.resources.at(0).rank) + ".json")).write(unwrap_or_throw(library.addressed_document(digest)));
    }
    catch (...) {

        // This invocation created the directory; a failed set must not leave apparently complete assets behind.
        std::error_code ignored;
        std::filesystem::remove_all(directory, ignored);
        throw;
    }
    return std::nullopt;
}

CommandResult query_template(const Arguments & args) {
    const auto library = read_template_library(args.files[0]);
    const auto selection = unwrap_or_throw(TemplateSelection::build(library));
    return unwrap_or_throw(selection.query(read_json(args.files[1])));
}

CommandResult import_templates(const Arguments & args) {
    auto worker = read_template_library(args.files[0]);
    const auto digest = sglang::contract_identity().at("shared_digest").get<std::string>();
    unwrap_or_throw(worker.import_closed_entries(read_template_library(args.files[1]), digest));
    return unwrap_or_throw(worker.addressed_document(digest));
}

CommandResult sglang_contract_identity(const Arguments &) {
    return sglang::contract_identity();
}

CommandResult instantiate(const Arguments & args) {
    const auto library = read_template_library(args.files[0]);
    const auto source = read_json(args.files[1]);
    const auto environment = std::make_shared<const StructuredValue>(structured_json(source.at("environment")));
    const auto domain = unwrap_or_throw(unwrap_or_throw(framework(*environment))->domain(*environment));
    const auto parameters = read_parameters(source.at("parameters"));
    std::vector<Resource> resources;
    for (const auto & resource : source.at("resources").get_ref<const Json::array_t &>())
        resources.push_back(prologue::unwrap_or_throw(Resource::read(resource)));

    GraphInvocation call{ parameters, resources, std::make_shared<const StructuredValue>(structured_json(source.at("work"))),
                          source.at("identity").get<std::string>(), environment, domain, {} };
    call.pools = source.at("pools").get<std::map<std::string, std::string>>();
    if (source.contains("signals")) call.signals = source.at("signals").get<std::map<std::string, std::string>>();
    if (source.contains("state_inputs")) {
        for (const auto & [name, value] : source.at("state_inputs").items()) call.state_inputs.emplace(name, unwrap_or_throw(StateBindings::read(value)));
    }
    for (const auto & [name, storage] : source.at("storage").get_ref<const Json::object_t &>()) {
        const auto version = read_integer(storage.at("version"), "version");
        call.storage.emplace(name, StorageBinding{ storage.at("identity").get<std::string>(), version });
    }
    const auto selection = unwrap_or_throw(TemplateSelection::build(library));
    const auto & action = source.at("action").get_ref<const std::string &>();
    return unwrap_or_throw(library.instantiate(unwrap_selection_or_throw(selection.select_result(action, source.at("condition"), parameters, call.state_inputs, *call.work)), call)).document();
}

CommandResult replay_command(const Arguments & args) {
    return replay(read_json(args.files[0]), read_json(args.files[1]));
}

CommandResult execute_command(const Arguments & args) {
    std::unique_ptr<ExecutionTrace> trace;
    if (args.options.contains("--trace")) trace = std::make_unique<ExecutionTrace>(args.options.at("--trace"));
    const auto file = read_document(args.files[0]);
    auto output = execute(prologue::unwrap_or_throw(CoarseGraph::read(root_view(file))), read_json(args.files[1]), trace.get());
    if (trace) trace->finish();
    return output;
}

std::filesystem::path option_path(const Arguments & arguments, std::string_view name) {
    const auto found = arguments.options.find(name);
    return found == arguments.options.end() ? std::filesystem::path{} : std::filesystem::path(found->second);
}

CommandResult serve_command(const Arguments & args) {
    return serve_one(args.files[0], args.files[1], args.files[2], {
        option_path(args, "--execution-inputs"), option_path(args, "--costs"),
        option_path(args, "--trace"), option_path(args, "--control-socket")
    });
}

CommandResult serve_batch_command(const Arguments & args) {
    serve_batch(args.files[0], args.files[1], args.files[2], option_path(args, "--costs"), option_path(args, "--control-socket"));
    return std::nullopt;
}

struct Option {
    std::string_view name;
    bool takes_value;
};

constexpr Option evidence[]{{"--evidence", false}}, root_site[]{{"--root-site", true}}, bindings[]{{"--bindings", false}};
constexpr Option trace[]{{"--trace", true}}, serving[]{{"--trace", true}, {"--execution-inputs", true}, {"--costs", true}, {"--control-socket", true}};
constexpr Option batch[]{{"--costs", true}, {"--control-socket", true}};

struct Command {
    std::string_view name;
    std::string_view synopsis;
    std::size_t files;
    CommandResult (*run)(const Arguments &);
    std::span<const Option> options{};
};

constexpr Command commands[]{
    {"project", "<native-facts.json> <coarse.json> [--evidence]", 2, project, evidence},
    {"action-layouts", "<observed-coarse.json> <layouts.json>", 2, action_layouts},
    {"templates", "<coarse.json> <templates.json> [--root-site <site>]", 2, templates_command, root_site},
    {"compile-templates", "<coarse.json> <templates.json> [--root-site <site>]", 2, compile_templates, root_site},
    {"work-identities", "<observed-coarse.json> <work.json>", 2, identities_command},
    {"work-costs", "<observed-coarse.json> <costs.json> <services.json> [--bindings]", 3, costs_command, bindings},
    {"cost-points", "<points.json> <costs.json> <estimates.json> [--bindings]", 3, points_command, bindings},
    {"link-templates", "<source-libraries.json> <output-directory>", 2, link_templates},
    {"query-template", "<templates.json> <query.json> <answer.json>", 3, query_template},
    {"import-templates", "<worker.json> <observed.json> <candidate.json>", 3, import_templates},
    {"sglang-contract", "<contract-identity.json>", 1, sglang_contract_identity},
    {"instantiate", "<templates.json> <invocation.json> <coarse.json>", 3, instantiate},
    {"execute", "<coarse.json> <given-timing.json> <execution.json> [--trace <execution.jsonl>]", 3, execute_command, trace},
    {"replay", "<fixed-execution.json> <services.json> <event-times.json>", 3, replay_command},
    {"serve", "<templates-directory> <task.json> <result.json> [--trace <execution.jsonl>] [--execution-inputs <conditions.json> | --costs <costs.json>] [--control-socket <path>]", 3, serve_command, serving},
    {"serve-batch", "<templates-directory> <program.json> <jobs-directory> --control-socket <path> [--costs <costs.json>]",
        3, serve_batch_command, batch},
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
    if (command == std::end(commands)) throw std::invalid_argument("unknown command: " + std::string(name));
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
    } else {
        std::cerr << "Created " << destination << '\n';
    }
}

} // namespace prologue
