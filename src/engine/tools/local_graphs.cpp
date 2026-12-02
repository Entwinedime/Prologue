#include "tools/command_io.hpp"
#include "tools/publication.hpp"
#include "tools/version.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "adapters/registry.hpp"
#include "core/templates/selection.hpp"

namespace {

using namespace prologue;
using Json = StructuredValue;

// Only invocation metadata reaches expansion. The observed graph stays with the exporter.
class LocalGraphs {
public:
    static Result<LocalGraphs> make(const Framework & adapter, const TemplateLibrary & library, const Json & environment) {
        auto selection = TemplateSelection::build(library);
        if (!selection) return std::unexpected(std::move(selection.error()));
        const auto rank = JsonCursor(environment, "/environment").field("parallel").and_then([](const JsonCursor & parallel) {
            return parallel.read<std::int64_t>("rank");
        });
        if (!rank) return std::unexpected(rank.error());
        auto owned_environment = std::make_shared<const Json>(environment);
        auto worker = adapter.local_bindings(library, *owned_environment);
        if (!worker) return std::unexpected(std::move(worker.error()));
        return LocalGraphs(library, *std::move(selection), std::move(owned_environment), *std::move(worker), *rank);
    }

    Result<CoarseGraph> build(std::size_t scope, const JsonCursor & input) const {
        auto action = input.read<std::string>("action");
        if (!action) return std::unexpected(std::move(action.error()));
        const auto condition = input.field("condition");
        if (!condition) return std::unexpected(condition.error());
        const auto parameters = input.read<Parameters>("parameters");
        if (!parameters) return std::unexpected(parameters.error());
        const auto work = input.field("work");
        if (!work) return std::unexpected(work.error());
        const auto * bindings = work->value().find("bindings");
        const auto empty = Json::object();
        const auto states = worker_->state_inputs(bindings ? *bindings : empty, work->value());
        if (!states) return std::unexpected(states.error());
        auto entry = selection_value(selection_.select_result(*action, condition->value(), *parameters, *states, work->value()));
        if (!entry) return std::unexpected(std::move(entry.error()));
        auto graph_work = work->value();
        if (auto bound = worker_->bind(entry->frame, "local", graph_work); !bound) return std::unexpected(std::move(bound.error()));
        auto resources = library_->resources;
        for (auto & resource : resources) resource.rank = rank_;
        GraphInvocation call{*parameters, resources, std::make_shared<const Json>(std::move(graph_work)),
            "local/" + std::to_string(scope), environment_, library_->domain, {}};
        if (!states->empty()) {
            const auto required = entry->frame.state_inputs();
            if (!required) return std::unexpected(required.error());
            for (const auto & [name, _] : *required) {
                const auto found = states->find(name);
                if (found == states->end())
                    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/state_inputs", "missing local state " + name});
                call.state_inputs.emplace(name, found->second);
            }
        }
        for (const auto & port : library_->definitions[entry->frame.definition]->ports) {
            if (port.use == PortUse::Signal) call.signals.emplace(port.name, call.identity + "/signal/" + port.name);
        }
        if (auto bound = bind(entry->frame, call); !bound) return std::unexpected(std::move(bound.error()));
        return library_->instantiate(*entry, call);
    }

private:
    LocalGraphs(const TemplateLibrary & library, TemplateSelection selection, std::shared_ptr<const Json> environment,
                std::unique_ptr<LocalWorkerBindings> worker, std::int64_t rank)
        : library_(&library), selection_(std::move(selection)), environment_(std::move(environment)),
          worker_(std::move(worker)), rank_(rank) {}

    static Result<void> bind(const TemplateFrame & frame, GraphInvocation & call) {
        // Symbolic storage binds the selected frame independently of target allocation history.
        for (const auto & tensor : frame.tensors) {
            if (tensor && tensor->external) call.storage.try_emplace(tensor->storage, StorageBinding{tensor->storage, 0});
        }
        const auto * state = &frame.state;
        if (frame.state_input) {
            const auto found = call.state_inputs.find(*frame.state_input);
            if (found == call.state_inputs.end())
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/state_inputs", "missing local state " + *frame.state_input});
            state = &found->second;
        }
        for (const auto & value : state->kv) call.pools.try_emplace(value.pool, value.pool);
        for (const auto & pool : state->slots) call.pools.try_emplace(pool, pool);
        for (const auto & slot : frame.state_slots) call.pools.try_emplace(slot.state_domain, slot.state_domain);
        for (const auto & child : frame.children)
            if (auto bound = bind(child, call); !bound) return bound;
        return {};
    }

    const TemplateLibrary * library_;
    TemplateSelection selection_;
    std::shared_ptr<const Json> environment_;
    std::unique_ptr<LocalWorkerBindings> worker_;
    std::int64_t rank_;
};

Result<int> actions(const std::filesystem::path & input, const std::filesystem::path & destination) {
    const auto file = JsonDocument::read(input);
    if (!file) return std::unexpected(file.error());
    auto observed = CoarseGraph::read(root_view(*file));
    if (!observed) return std::unexpected(std::move(observed.error()));
    const auto adapter = framework(*observed->environment());
    if (!adapter) return std::unexpected(adapter.error());
    const auto declarations = (*adapter)->describe(*std::move(observed));
    if (!declarations) return std::unexpected(declarations.error());
    if (declarations->entries.empty()) return invalid_value("target contains no native actions");

    auto records = Json::array();
    for (const auto & action : declarations->entries) {
        const auto & scope = declarations->graph.scopes()[action.scope];
        const auto & info = scope.info;
        auto work = *info.work;
        if (scope.communication && scope.communication->operation == "transfer") {
            const auto & communication = *scope.communication;
            work["transfer"] = Json{{"channel", communication.channel}, {"members", communication.members}};
        }
        records.push_back({{"scope", declarations->graph.input_scope_id(action.scope)}, {"action", action.action},
            {"condition", action.condition}, {"parameters", info.parameters}, {"work", std::move(work)}});
    }
    StorageBudget budget(UINT64_MAX);
    auto published = Publication::write(destination, "result", budget,
        {{"environment", *declarations->graph.environment()}, {"actions", std::move(records)}});
    if (!published) return std::unexpected(std::move(published.error()));
    return 0;
}

Result<int> expand(const std::filesystem::path & sources, const std::filesystem::path & inputs,
                   const std::filesystem::path & destination) {
    const auto list = JsonDocument::read(sources);
    if (!list) return std::unexpected(list.error());
    const auto paths = JsonCursor(root_view(*list)).read<std::vector<std::string>>();
    if (!paths) return std::unexpected(paths.error());
    if (paths->empty()) return invalid_value("local expansion requires a primary source library");
    std::map<std::size_t, TemplateLibrary> libraries;
    for (const auto & path : *paths) {
        auto library = read_template_library(path);
        if (!library) return std::unexpected(std::move(library.error()));
        libraries.emplace(libraries.size(), *std::move(library));
    }

    const auto adapter = framework(libraries);
    if (!adapter) return std::unexpected(adapter.error());
    if (auto linked = (*adapter)->link(libraries); !linked) return std::unexpected(std::move(linked.error()));

    const auto file = JsonDocument::read(inputs);
    if (!file) return std::unexpected(file.error());
    const JsonCursor document(root_view(*file));
    const auto target = document.field("environment");
    if (!target) return std::unexpected(target.error());
    const auto target_adapter = framework(target->value());
    if (!target_adapter) return std::unexpected(target_adapter.error());
    if (*adapter != *target_adapter) return invalid_value("target and source libraries must use the same framework");
    const auto graphs = LocalGraphs::make(**adapter, libraries.at(0), target->value());
    if (!graphs) return std::unexpected(graphs.error());
    const auto rows = document.as<Json::Array>("actions");
    if (!rows) return std::unexpected(rows.error());

    StorageBudget budget(UINT64_MAX);
    auto output = Publication::open(destination, "result", budget);
    if (!output) return std::unexpected(std::move(output.error()));
    std::size_t built = 0;
    for (std::size_t index = 0; index < (**rows).size(); ++index) {
        const JsonCursor row((**rows)[index], "/actions/" + std::to_string(index));
        const auto scope = row.read<std::size_t>("scope");
        Json record{{"kind", "local_graph"}, {"source_scope", scope ? Json(wire_ordinal(*scope)) : Json(nullptr)}};
        const auto graph = scope ? graphs->build(*scope, row) : std::unexpected(scope.error());
        if (graph) {
            record["graph"] = graph->document(false);
            ++built;
        } else {
            const auto & error = graph.error();
            record["error"] = error.code() == ErrorCode::template_gap
                ? "template selection failed: " + error.detail() : error.detail();
        }
        if (auto added = output->append(record); !added) return std::unexpected(std::move(added.error()));
    }
    if (auto added = output->append({{"kind", "local_summary"}, {"attempted", wire_ordinal((**rows).size())},
                                     {"built", wire_ordinal(built)}}); !added)
        return std::unexpected(std::move(added.error()));
    if (auto receipt = output->finish(); !receipt) return std::unexpected(std::move(receipt.error()));
    return built == (**rows).size() ? 0 : 1;
}

Result<int> run(int argc, char ** argv) {
    const auto version = version_requested(argc, argv, "prologue_local_graphs");
    if (!version) return std::unexpected(version.error());
    if (*version) return 0;
    if (argc == 4 && std::string_view(argv[1]) == "actions") return actions(argv[2], argv[3]);
    if (argc == 5 && std::string_view(argv[1]) == "expand") return expand(argv[2], argv[3], argv[4]);
    return invalid_value("prologue_local_graphs actions <observed-target.json> <action-inputs.json>\n"
                         "prologue_local_graphs expand <source-libraries.json> <action-inputs.json> <local-graphs.jsonl>");
}

} // namespace

int main(int argc, char ** argv) {
    const auto result = run(argc, argv);
    return result ? *result : prologue::report_cli_error(result.error());
}
