#include "tools/commands.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

#include "adapters/registry.hpp"
#include "core/contracts/checked_duration.hpp"
#include "core/graph/observation.hpp"
#include "core/graph/projection.hpp"
#include "core/performance/legacy_cost_bridge.hpp"
#include "core/templates/expand_action.hpp"
#include "core/serving/execution/fixed_graph.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/templates/entries.hpp"
#include "core/templates/selection.hpp"
#include "tools/command_io.hpp"
#include "tools/execution_trace.hpp"
#include "tools/publication.hpp"
#include "tools/serving.hpp"

namespace {

using namespace prologue;
using Json = StructuredValue;
using CommandResult = Result<Json>;

struct Arguments {
    std::span<char * const> files;
    std::map<std::string_view, const char *> options;
    StorageBudget & budget;
};

struct ObservedSource {
    const Framework * adapter;
    TemplateDeclarations declarations;
    Json window;

    static Result<ObservedSource> read(const std::filesystem::path & path) {
        const auto file = JsonDocument::read(path);
        if (!file) return std::unexpected(file.error());
        const auto & input = root_view(*file);
        auto graph = CoarseGraph::read(input);
        if (!graph) return std::unexpected(std::move(graph.error()));
        const auto adapter = framework(*graph->environment());
        if (!adapter) return std::unexpected(adapter.error());
        auto declarations = (*adapter)->describe(*std::move(graph));
        if (!declarations) return std::unexpected(std::move(declarations.error()));
        const auto * evidence = input.find("evidence");
        const auto * window = evidence ? evidence->find("window_ns") : nullptr;
        return ObservedSource{*adapter, *std::move(declarations), window ? *window : Json{}};
    }
};

Result<std::int64_t> nonnegative(const JsonCursor & cursor) {
    auto value = cursor.read<std::int64_t>();
    if (value && *value < 0) return invalid_value("expected nonnegative integer", cursor.pointer());
    return value;
}

CommandResult replay(const Json & plan, const Json & scenarios) {
    const JsonCursor input(plan);
    const auto release_rows = input.as<Json::Array>("releases_ns");
    if (!release_rows) return std::unexpected(release_rows.error());
    std::vector<std::int64_t> releases;
    releases.reserve((**release_rows).size());
    for (std::size_t index = 0; index < (**release_rows).size(); ++index) {
        auto release = nonnegative(JsonCursor((**release_rows)[index], "/releases_ns/" + std::to_string(index)));
        if (!release) return std::unexpected(std::move(release.error()));
        releases.push_back(*release);
    }
    std::vector<TimedDependency> edges;
    std::size_t fixed_dependencies = 0;
    for (const std::string_view name : {"dependencies", "work"}) {
        const auto list = input.as<Json::Array>(name);
        if (!list) return std::unexpected(list.error());
        if (name == "dependencies") fixed_dependencies = (**list).size();
        for (std::size_t index = 0; index < (**list).size(); ++index) {
            const auto & row = (**list)[index];
            const auto pointer = append_json_pointer(append_json_pointer("", name), std::to_string(index));
            if (!row.is_array() || row.size() != 3)
                return invalid_value("fixed dependency needs two endpoints and an immutable delay", pointer);
            const auto source = JsonCursor(row[0], pointer + "/0").read<std::size_t>();
            if (!source) return std::unexpected(source.error());
            const auto target = JsonCursor(row[1], pointer + "/1").read<std::size_t>();
            if (!target) return std::unexpected(target.error());
            const auto delay = nonnegative(JsonCursor(row[2], pointer + "/2"));
            if (!delay) return std::unexpected(delay.error());
            edges.push_back({*source, *target, *delay});
        }
    }

    const auto choices = JsonCursor(scenarios).as<Json::SortedObject>();
    if (!choices) return std::unexpected(choices.error());
    auto times = Json::object();
    auto work = std::span(edges).subspan(fixed_dependencies);
    std::vector<std::int64_t> fixed_delays;
    fixed_delays.reserve(work.size());
    for (const auto & edge : work) fixed_delays.push_back(edge.delay_ns);
    for (const auto & [name, values] : **choices) {
        const auto pointer = append_json_pointer("", name);
        if (!values.is_array() || values.size() != work.size())
            return invalid_value("fixed replay needs one service value per declared work interval", pointer);
        for (std::size_t index = 0; index < work.size(); ++index) {
            const auto service = nonnegative(JsonCursor(values[index], append_json_pointer(pointer, std::to_string(index))));
            if (!service) return std::unexpected(service.error());
            const auto delay = checked_add(fixed_delays[index], *service, "/work/delay_ns");
            if (!delay) return std::unexpected(delay.error());
            work[index].delay_ns = *delay;
        }
        auto realized = Timeline::replay(releases, edges);
        if (!realized) return std::unexpected(std::move(realized.error()));
        times[name] = *std::move(realized);
    }
    return Json{{"event_times_ns", std::move(times)}};
}

Result<GraphTiming> read_timing(const CoarseGraph & graph, const Json & input) {
    const JsonCursor timing(input);
    const auto fields = timing.as<Json::SortedObject>();
    if (!fields) return std::unexpected(fields.error());
    if (auto closed = require_fields(**fields, {"initial_inputs", "work_ns", "boundaries"}, ""); !closed)
        return std::unexpected(std::move(closed.error()));
    const auto initial = timing.read<std::string>("initial_inputs");
    if (!initial) return std::unexpected(initial.error());
    if (*initial != "ready") return invalid_value("graph execution requires explicitly ready initial inputs", "/initial_inputs");

    const auto services = timing.as<Json::Array>("work_ns");
    if (!services) return std::unexpected(services.error());
    std::vector<ServiceDuration> work_ns;
    work_ns.reserve((**services).size());
    for (std::size_t index = 0; index < (**services).size(); ++index) {
        const auto & value = (**services)[index];
        if (value.is_null()) {
            work_ns.push_back(std::nullopt);
        } else {
            const auto duration = nonnegative(JsonCursor(value, "/work_ns/" + std::to_string(index)));
            if (!duration) return std::unexpected(duration.error());
            work_ns.push_back(*duration);
        }
    }
    std::vector<BoundaryCondition> boundaries;
    if (input.contains("boundaries")) {
        const auto rows = timing.as<Json::Array>("boundaries");
        if (!rows) return std::unexpected(rows.error());
        boundaries.reserve((**rows).size());
        for (std::size_t index = 0; index < (**rows).size(); ++index) {
            const JsonCursor row((**rows)[index], "/boundaries/" + std::to_string(index));
            const auto condition = row.as<Json::SortedObject>();
            if (!condition) return std::unexpected(condition.error());
            if (auto closed = require_fields(**condition, {"event", "begin_ns", "end_ns"}, row.pointer()); !closed)
                return std::unexpected(std::move(closed.error()));
            const auto event = row.read<std::int64_t>("event");
            if (!event) return std::unexpected(event.error());
            if (*event < 0) return invalid_value("completion condition requires a nonnegative event", row.pointer() + "/event");
            const auto ordinal = graph.input_event_index(*event);
            if (!ordinal) return std::unexpected(ordinal.error());
            const auto begin = row.read<std::int64_t>("begin_ns");
            if (!begin) return std::unexpected(begin.error());
            const auto end = row.read<std::int64_t>("end_ns");
            if (!end) return std::unexpected(end.error());
            boundaries.push_back({*ordinal, TimeWindow{*begin, *end}});
        }
    }
    return GraphTiming::conditioned(graph, std::move(work_ns), std::move(boundaries));
}

Json fixed_graph_document(const CoarseGraph & graph, const GraphTiming & timing, FixedGraphExecution execution) {
    const auto conditioned = std::ranges::count_if(timing.work_ns, [](const auto & value) { return !value; });
    Json result{
        {"duration_basis", conditioned ? "given_service_and_completion_conditions" : "given_service_durations"},
        {"given_service_durations", wire_ordinal(timing.work_ns.size() - static_cast<std::size_t>(conditioned))},
        {"completion_conditioned_work", conditioned},
        {"initial_inputs", "ready"},
        {"completed_ns", execution.completed_ns},
        {"completed_events", wire_ordinal(execution.completed_events)},
        {"work_intervals", wire_ordinal(graph.work().size())}
    };
    if (!timing.boundaries.empty()) {
        result["boundary_events"] = wire_ordinal(timing.boundaries.size());
        result["completion_time_selection"] = "earliest_causal_time_within_supplied_windows";
    }
    return result;
}

CommandResult project(const Arguments & args) {
    const auto file = JsonDocument::read(args.files[0]);
    if (!file) return std::unexpected(file.error());
    auto observation = NativeObservation::read(root_view(*file));
    if (!observation) return std::unexpected(std::move(observation.error()));
    auto projected = CoarseProjection::project(*std::move(observation), args.options.contains("--evidence"));
    if (!projected) return std::unexpected(std::move(projected.error()));
    std::ostringstream encoded;
    if (auto status = projected->graph.write(encoded, projected->evidence ? &*projected->evidence : nullptr); !status)
        return std::unexpected(std::move(status.error()));
    if (!encoded) return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot encode projected graph"});
    auto output = Publication::open(args.files.back(), "result", args.budget);
    if (!output) return std::unexpected(std::move(output.error()));
    if (auto added = output->append_encoded_line(encoded.view()); !added) return std::unexpected(std::move(added.error()));
    if (auto receipt = output->finish(); !receipt) return std::unexpected(std::move(receipt.error()));
    return Json{};
}

Result<std::string> contract_digest() {
    return JsonCursor(sglang::contract_identity()).read<std::string>("shared_digest");
}

CommandResult templates_command(const Arguments & args) {
    auto source = ObservedSource::read(args.files[0]);
    if (!source) return std::unexpected(std::move(source.error()));
    if (const auto root = args.options.find("--root-site"); root != args.options.end()) {
        auto & [graph, entries] = source->declarations;
        std::erase_if(entries, [&](const auto & entry) { return graph.scopes().at(entry.scope).info.site != root->second; });
        if (entries.empty()) return invalid_value("requested root site has no observed template entry");
    }
    auto library = source->adapter->compile(source->declarations);
    if (!library) return std::unexpected(std::move(library.error()));
    const auto digest = contract_digest();
    if (!digest) return std::unexpected(digest.error());
    return library->addressed_document(*digest);
}

CommandResult identities_command(const Arguments & args) {
    const auto source = ObservedSource::read(args.files[0]);
    if (!source) return std::unexpected(source.error());
    if (source->window.is_null()) return invalid_value("work identities require an observation window", "/evidence/window_ns");
    const auto observed = source->adapter->observed_work(source->declarations);
    if (!observed) return std::unexpected(observed.error());
    return LegacyCostBridge::work_identities(source->declarations.graph, *observed, source->window);
}

CommandResult costs_command(const Arguments & args) {
    const auto source = ObservedSource::read(args.files[0]);
    if (!source) return std::unexpected(source.error());
    const auto observed = source->adapter->observed_work(source->declarations);
    if (!observed) return std::unexpected(observed.error());
    return LegacyCostBridge::work_costs(source->declarations.graph, *observed, args.files[1], args.options.contains("--bindings"));
}

CommandResult points_command(const Arguments & args) {
    return LegacyCostBridge::cost_points(args.files[0], args.files[1], args.options.contains("--bindings"));
}

CommandResult action_layouts(const Arguments & args) {
    const auto observed = ObservedSource::read(args.files[0]);
    if (!observed) return std::unexpected(observed.error());
    const auto & source = observed->declarations;
    std::vector<std::size_t> action_roots;
    for (const auto & entry : source.entries) action_roots.push_back(entry.scope);
    const EntryExtraction extraction(source.graph, action_roots);
    const auto bindings_for = [&](const auto & layout, const auto & origins) {
        auto bindings = Json::array();
        for (const auto & binding : layout.event_bindings)
            bindings.push_back({{"event_slot", wire_ordinal(binding.event_slot)}, {"event_id", source.graph.input_event_id(origins[binding.event_id])}});
        return bindings;
    };
    auto output = Json::object();
    std::map<std::tuple<std::optional<std::size_t>, std::string, std::string>, std::size_t> occurrences;
    for (const auto & entry : source.entries) {
        std::vector<std::size_t> origins;
        const auto action = extraction.extract(entry.scope, &origins);
        if (!action) return std::unexpected(action.error());
        auto layout = action->action_layout();
        if (!layout) return std::unexpected(std::move(layout.error()));
        auto bindings = bindings_for(*layout, origins);
        auto tails = Json::array();
        for (auto & tail : action->action_host_tails())
            tails.push_back({{"identity", std::move(tail.identity)}, {"event", source.graph.input_event_id(origins[tail.event])}});
        auto layout_id = content_id(DigestDomain::layout, layout->identity);
        if (!layout_id) return std::unexpected(std::move(layout_id.error()));
        const auto & root = source.graph.scopes()[entry.scope].info;
        const auto members = JsonCursor(*root.work, "/work").read_or("members", Json::Array{});
        if (!members) return std::unexpected(members.error());
        auto progress = Json::array();
        for (const auto & member : *members) {
            if (!member.is_object()) return invalid_value("expected a member object", "/work/members");
            auto fields = Json::object();
            for (const auto & [key, value] : member.members())
                if (key != "slot") fields.members().emplace(key, value);
            progress.push_back(std::move(fields));
        }
        const auto occurrence = occurrences[{root.parent, root.site, entry.action}]++;
        auto action_id = content_id(DigestDomain::action, Json{
            {"namespace", source.graph.environment()->at("framework")}, {"profile_site", root.site},
            {"role", entry.action}, {"member_progress_vector", std::move(progress)},
            {"parent_slot", root.parent ? Json(wire_ordinal(*root.parent)) : Json(nullptr)}, {"occurrence", wire_ordinal(occurrence)},
        });
        if (!action_id) return std::unexpected(std::move(action_id.error()));
        auto & published = output[std::to_string(source.graph.input_scope_id(entry.scope))];
        published = Json{{"identity", std::move(layout->identity)}, {"layout_id", *std::move(layout_id)},
            {"action_id", *std::move(action_id)}, {"action_kind", root.role},
            {"event_bindings", std::move(bindings)}, {"host_tails", std::move(tails)}};
        if (extraction.has_nested_actions(entry.scope)) {
            std::vector<std::size_t> nested_actions;
            origins.clear();
            const auto cut = extraction.extract(entry.scope, &origins, &nested_actions);
            if (!cut) return std::unexpected(cut.error());
            auto combined = cut->action_layout(nested_actions);
            if (!combined) return std::unexpected(std::move(combined.error()));
            auto combined_id = content_id(DigestDomain::layout, combined->identity);
            if (!combined_id) return std::unexpected(std::move(combined_id.error()));
            published["nested_layout"] = Json{{"layout_id", *std::move(combined_id)}, {"identity", std::move(combined->identity)},
                                              {"event_bindings", bindings_for(*combined, origins)}};
        }
    }
    return output;
}

CommandResult link_templates(const Arguments & args) {
    const auto file = JsonDocument::read(args.files[0]);
    if (!file) return std::unexpected(file.error());
    const auto paths = JsonCursor(root_view(*file)).read<std::vector<std::string>>();
    if (!paths) return std::unexpected(paths.error());
    if (paths->empty()) return invalid_value("template linking requires a source library set");
    std::vector<TemplateLibrary> libraries;
    libraries.reserve(paths->size());
    std::set<std::int64_t> ranks;
    for (const auto & path : *paths) {
        auto library = read_template_library(path);
        if (!library) return std::unexpected(std::move(library.error()));
        if (library->resources.empty()) return invalid_value("linked template library requires resources", "/resources");
        if (!ranks.insert(library->resources.front().rank).second)
            return std::unexpected(Diagnostic{ErrorCode::conflict, "/resources/0/rank", "duplicate linked template rank"});
        libraries.push_back(*std::move(library));
    }
    std::vector<TemplateLibrary *> sources;
    for (auto & library : libraries) sources.push_back(&library);
    if (auto linked = TemplateLibrary::link_local_implementations(sources); !linked) return std::unexpected(std::move(linked.error()));
    const auto digest = contract_digest();
    if (!digest) return std::unexpected(digest.error());

    const std::filesystem::path directory(args.files[1]);
    std::error_code error;
    if (!std::filesystem::create_directory(directory, error)) {
        if (error) return std::unexpected(Diagnostic{ErrorCode::io, "", "create template output directory: " + error.message()});
        return invalid_value("template output directory already exists");
    }
    for (const auto & library : libraries) {
        const auto document = library.addressed_document(*digest);
        auto written = document
            ? Publication::write(directory / (std::to_string(library.resources.front().rank) + ".json"), "template", args.budget, *document)
            : std::unexpected(document.error());
        if (!written) {
            std::filesystem::remove_all(directory, error);
            return std::unexpected(std::move(written.error()));
        }
    }
    return Json{};
}

CommandResult query_template(const Arguments & args) {
    const auto library = read_template_library(args.files[0]);
    if (!library) return std::unexpected(library.error());
    const auto selection = TemplateSelection::build(*library);
    if (!selection) return std::unexpected(selection.error());
    const auto query = JsonDocument::read(args.files[1]);
    if (!query) return std::unexpected(query.error());
    return selection->query(root_view(*query));
}

CommandResult import_templates(const Arguments & args) {
    auto worker = read_template_library(args.files[0]);
    if (!worker) return std::unexpected(std::move(worker.error()));
    const auto observed = read_template_library(args.files[1]);
    if (!observed) return std::unexpected(observed.error());
    const auto digest = contract_digest();
    if (!digest) return std::unexpected(digest.error());
    if (auto imported = worker->import_closed_entries(*observed, *digest); !imported)
        return std::unexpected(std::move(imported.error()));
    return worker->addressed_document(*digest);
}

CommandResult sglang_contract_identity(const Arguments &) { return sglang::contract_identity(); }

CommandResult instantiate(const Arguments & args) {
    const auto library = read_template_library(args.files[0]);
    if (!library) return std::unexpected(library.error());
    const auto file = JsonDocument::read(args.files[1]);
    if (!file) return std::unexpected(file.error());
    return instantiate_graph(*library, root_view(*file)).transform([](const auto & graph) { return graph.document(); });
}

CommandResult replay_command(const Arguments & args) {
    const auto plan = JsonDocument::read(args.files[0]);
    if (!plan) return std::unexpected(plan.error());
    const auto scenarios = JsonDocument::read(args.files[1]);
    if (!scenarios) return std::unexpected(scenarios.error());
    return replay(root_view(*plan), root_view(*scenarios));
}

CommandResult execute_command(const Arguments & args) {
    const auto file = JsonDocument::read(args.files[0]);
    if (!file) return std::unexpected(file.error());
    const auto graph = CoarseGraph::read(root_view(*file));
    if (!graph) return std::unexpected(graph.error());
    const auto conditions = JsonDocument::read(args.files[1]);
    if (!conditions) return std::unexpected(conditions.error());
    const auto timing = read_timing(*graph, root_view(*conditions));
    if (!timing) return std::unexpected(timing.error());
    std::optional<ExecutionTrace> trace;
    if (const auto path = args.options.find("--trace"); path != args.options.end()) {
        auto output = Publication::open(path->second, "trace", args.budget);
        if (!output) return std::unexpected(std::move(output.error()));
        trace.emplace(*std::move(output));
    }
    const auto result = execute_fixed_graph(*graph, *timing, trace ? &*trace : nullptr);
    if (!result) return std::unexpected(result.error());
    if (trace) {
        if (auto prepared = trace->prepare(); !prepared) return std::unexpected(prepared.error());
        if (auto receipt = trace->finish(); !receipt) return std::unexpected(std::move(receipt.error()));
    }
    return fixed_graph_document(*graph, *timing, *result);
}

CommandResult serve_command(const Arguments & args) {
    const auto socket = args.options.find("--socket");
    if (socket == args.options.end()) return invalid_value("serve requires --socket <path>");
    return serve_resident(socket->second).transform([] { return Json{}; });
}

struct Option {
    std::string_view name;
    bool takes_value;
};

constexpr std::array evidence{Option{"--evidence", false}};
constexpr std::array root_site{Option{"--root-site", true}};
constexpr std::array bindings{Option{"--bindings", false}};
constexpr std::array trace{Option{"--trace", true}};
constexpr std::array serving{Option{"--socket", true}};

struct Command {
    std::string_view name;
    std::string_view synopsis;
    std::size_t files;
    CommandResult (*run)(const Arguments &);
    std::span<const Option> options{};
};

constexpr auto commands = std::to_array<Command>({
    {"project", "<native-facts.json> <coarse.json> [--evidence]", 2, project, evidence},
    {"action-layouts", "<observed-coarse.json> <layouts.json>", 2, action_layouts},
    {"templates", "<coarse.json> <templates.json> [--root-site <site>]", 2, templates_command, root_site},
    {"compile-templates", "<coarse.json> <templates.json> [--root-site <site>]", 2, templates_command, root_site},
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
    {"serve", "--socket <path>", 0, serve_command, serving},
});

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

Result<CoarseGraph> instantiate_graph(const TemplateLibrary & library, const StructuredValue & invocation, std::stop_token stop) {
    const JsonCursor source(invocation);
    auto environment = source.read<Json>("environment");
    if (!environment) return std::unexpected(std::move(environment.error()));
    const auto adapter = framework(*environment);
    if (!adapter) return std::unexpected(adapter.error());
    auto domain = (*adapter)->domain(*environment);
    if (!domain) return std::unexpected(std::move(domain.error()));
    const auto parameters = source.read<Parameters>("parameters");
    if (!parameters) return std::unexpected(parameters.error());
    std::vector<Resource> resources;
    if (auto read = read_rows(source, "resources", resources, [](const auto & row) { return Resource::read(row); }); !read)
        return std::unexpected(std::move(read.error()));
    auto work = source.read<Json>("work");
    if (!work) return std::unexpected(std::move(work.error()));
    auto identity = source.read<std::string>("identity");
    if (!identity) return std::unexpected(std::move(identity.error()));

    GraphInvocation call{*parameters, resources, std::make_shared<const Json>(*std::move(work)), *std::move(identity),
        std::make_shared<const Json>(*std::move(environment)), *std::move(domain), {}};
    auto pools = source.read<std::map<std::string, std::string>>("pools");
    if (!pools) return std::unexpected(std::move(pools.error()));
    call.pools = *std::move(pools);
    call.stop = stop;
    auto signals = source.read_or("signals", std::map<std::string, std::string>{});
    if (!signals) return std::unexpected(std::move(signals.error()));
    call.signals = *std::move(signals);
    if (source.value().contains("state_inputs")) {
        const auto inputs = source.as<Json::SortedObject>("state_inputs");
        if (!inputs) return std::unexpected(inputs.error());
        for (const auto & [name, value] : **inputs) {
            auto bindings = StateBindings::read(value);
            if (!bindings) return std::unexpected(std::move(bindings.error()));
            call.state_inputs.emplace(name, *std::move(bindings));
        }
    }
    const auto stores = source.as<Json::SortedObject>("storage");
    if (!stores) return std::unexpected(stores.error());
    for (const auto & [name, storage] : **stores) {
        const JsonCursor binding(storage, append_json_pointer("/storage", name));
        const auto version = binding.read<std::int64_t>("version");
        if (!version) return std::unexpected(version.error());
        auto key = binding.read<std::string>("identity");
        if (!key) return std::unexpected(std::move(key.error()));
        call.storage.emplace(name, StorageBinding{*std::move(key), *version});
    }
    const auto selection = TemplateSelection::build(library);
    if (!selection) return std::unexpected(selection.error());
    const auto action = source.read<std::string>("action");
    if (!action) return std::unexpected(action.error());
    const auto condition = source.field("condition");
    if (!condition) return std::unexpected(condition.error());
    auto action_id = source.read_or("action_id", std::int64_t{0});
    if (!action_id) return std::unexpected(action_id.error());
    auto expanded = expand_action(*selection, *action_id, *action, condition->value(), call);
    if (expanded) {
        if (auto * gap = std::get_if<SelectionGap>(&*expanded); gap && gap->structural)
            gap->details = gap->structural->document();
    }
    const auto graph = selection_value(std::move(expanded));
    if (!graph) return std::unexpected(graph.error());
    return graph;
}

Result<void> run_commands(std::span<char * const> words) {
    if (words.empty()) return invalid_value(usage());
    const std::string_view name(words.front());
    if (name == "--help" && words.size() == 1) {
        std::cout << usage();
        return {};
    }
    const auto command = std::ranges::find(commands, name, &Command::name);
    if (command == std::end(commands)) return invalid_value("unknown command: " + std::string(name));
    words = words.subspan(1);
    if (words.size() == 1 && std::string_view(words.front()) == "--help") {
        std::cout << help(*command);
        return {};
    }
    if (words.size() < command->files) return invalid_value(help(*command));
    StorageBudget budget(UINT64_MAX);
    Arguments args{words.first(command->files), {}, budget};
    for (std::size_t i = command->files; i < words.size(); ++i) {
        const std::string_view key(words[i]);
        const auto option = std::ranges::find(command->options, key, &Option::name);
        if (option == command->options.end() || (option->takes_value && i + 1 == words.size()))
            return invalid_value("invalid option " + std::string(key) + "\n" + help(*command));
        const char * value = option->takes_value ? words[++i] : nullptr;
        if (!args.options.emplace(key, value).second) return invalid_value("repeated option: " + std::string(key));
    }

    const auto result = command->run(args);
    if (!result) return std::unexpected(result.error());
    if (args.files.empty()) return {};
    const std::filesystem::path destination(args.files.back());
    if (!result->is_null()) {
        if (auto receipt = Publication::write(destination, "result", budget, *result); !receipt)
            return std::unexpected(std::move(receipt.error()));
        std::cerr << "Created " << destination.string() << '\n';
    } else {
        std::cerr << "Created " << destination << '\n';
    }
    return {};
}

} // namespace prologue
