#include "tools/version.hpp"

#include <cstddef>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/legacy/json_io.hpp"
#include "core/legacy/result_bridge.hpp"
#include "adapters/registry.hpp"
#include "adapters/sglang/contract.hpp"
#include "core/graph/graph.hpp"
#include "core/templates/library.hpp"
#include "core/templates/selection.hpp"

namespace {

using prologue::read_json;

// Only action metadata crosses this boundary; target work, ports and edges cannot enter the constructor.
class LocalGraphs {
public:
    LocalGraphs(const prologue::Framework & adapter, const prologue::TemplateLibrary & library, prologue::StructuredValue environment)
        : library_(library), selection_(prologue::unwrap_or_throw(prologue::TemplateSelection::build(library))),
          environment_(std::make_shared<const prologue::StructuredValue>(std::move(environment))),
          worker_(prologue::unwrap_or_throw(adapter.local_bindings(library, *environment_))) {}

    prologue::CoarseGraph build(const prologue::EntrySpecification & action, const prologue::Parameters & parameters,
                             const prologue::StructuredValue & work) const {
        const auto states = prologue::unwrap_or_throw(
            worker_->state_inputs(work.get_or("bindings", prologue::StructuredValue::object()), work));
        auto entry = prologue::unwrap_selection_or_throw(selection_.select_result(action.action, action.condition, parameters, states, work));
        auto graph_work = work;
        prologue::unwrap_or_throw(worker_->bind(entry.frame, "local", graph_work));
        auto resources = library_.resources;
        for (auto & resource : resources) resource.rank = environment_->at("parallel").at("rank").get<std::int64_t>();
        prologue::GraphInvocation call{ parameters, resources, std::make_shared<const prologue::StructuredValue>(std::move(graph_work)),
                                      "local/" + std::to_string(action.scope), environment_, library_.domain, {} };
        if (!states.empty()) {
            for (const auto & [name, state] : unwrap_or_throw(entry.frame.state_inputs())) call.state_inputs.emplace(name, states.at(name));
        }
        for (const auto & port : library_.definitions[entry.frame.definition]->ports) {
            if (port.use == prologue::PortUse::Signal) call.signals.emplace(port.name, call.identity + "/signal/" + port.name);
        }
        bind(entry.frame, call);
        return unwrap_or_throw(library_.instantiate(entry, call));
    }

private:
    void bind(const prologue::TemplateFrame & frame, prologue::GraphInvocation & call) const {

        // Local checks need symbolic external slots, not the target's allocation history or other graphs.
        for (const auto & tensor : frame.tensors) {
            if (tensor && tensor->external) call.storage.try_emplace(tensor->storage, prologue::StorageBinding{ tensor->storage, 0 });
        }
        const auto & state = frame.state_input ? call.state_inputs.at(*frame.state_input) : frame.state;
        for (const auto & value : state.kv) call.pools.try_emplace(value.pool, value.pool);
        for (const auto & pool : state.slots) call.pools.try_emplace(pool, pool);
        for (const auto & slot : frame.state_slots) call.pools.try_emplace(slot.state_domain, slot.state_domain);
        for (const auto & child : frame.children) bind(child, call);
    }

    const prologue::TemplateLibrary & library_;
    prologue::TemplateSelection selection_;
    std::shared_ptr<const prologue::StructuredValue> environment_;
    std::unique_ptr<prologue::LocalWorkerBindings> worker_;
};

} // namespace

int main(int argc, char ** argv) {
    if (prologue::version_requested(argc, argv, "prologue_local_graphs")) return 0;
    try {
        if (argc == 4 && std::string_view(argv[1]) == "actions") {
            const auto file = prologue::JsonDocument::read(argv[2]);
            if (!file) throw prologue::DiagnosticError(file.error());
            auto observed = prologue::unwrap_or_throw(prologue::CoarseGraph::read(root_view(*file)));
            const auto & adapter = *prologue::unwrap_or_throw(prologue::framework(*observed.environment));
            const auto declarations = prologue::unwrap_or_throw(adapter.describe(std::move(observed)));
            if (declarations.entries.empty()) throw std::invalid_argument("target contains no native actions");
            nlohmann::json actions = nlohmann::json::array();
            for (const auto & action : declarations.entries) {
                const auto & scope = declarations.graph.scopes[action.scope];
                const auto & input = scope.info;
                auto work = prologue::legacy_json(*input.work);

                // Endpoint routes are native call arguments, independently recorded before the transfer executes.
                if (scope.communication && scope.communication->operation == "transfer") {
                    const auto & communication = *scope.communication;
                    work["transfer"] = { { "channel", communication.channel }, { "members", communication.members } };
                }
                actions.push_back({ { "scope", declarations.graph.input_scope_id(action.scope) }, { "action", action.action }, { "condition", action.condition },
                                    { "parameters", input.parameters }, { "work", std::move(work) } });
            }

            // Export declared invocation inputs; generation runs without access to the observed graph.
            prologue::Publication(argv[3]).write({{ "environment", *declarations.graph.environment }, { "actions", std::move(actions) }});
            return 0;
        }
        if (argc != 5 || std::string_view(argv[1]) != "expand")
            throw std::invalid_argument("prologue_local_graphs actions <observed-target.json> <action-inputs.json>\n"
                                        "prologue_local_graphs expand <source-libraries.json> <action-inputs.json> <local-graphs.jsonl>");
        std::map<std::size_t, prologue::TemplateLibrary> libraries;
        for (const auto & path : read_json(argv[2])) {
            const prologue::JsonFile file(path.get<std::string>());
            libraries.emplace(libraries.size(), unwrap_selection_or_throw(prologue::sglang::read_library(prologue::structured_json(root_view(file).materialize()))));
        }
        if (libraries.empty()) throw std::invalid_argument("local expansion requires a primary source library");

        // Assemble the same source candidates as serving; the first library owns this worker's action interface.
        const auto & adapter = *prologue::unwrap_or_throw(prologue::framework(libraries));
        prologue::unwrap_or_throw(adapter.link(libraries));

        const auto inputs = read_json(argv[3]);
        const auto & target = inputs.at("environment");
        if (&adapter != prologue::unwrap_or_throw(prologue::framework(prologue::structured_json(target)))) throw std::invalid_argument("target and source libraries must use the same framework");
        const LocalGraphs graphs(adapter, libraries.at(0), target);
        prologue::Publication output(argv[4]);
        std::size_t built = 0;
        for (const auto & input : inputs.at("actions")) {
            nlohmann::json record{ { "kind", "local_graph" }, { "source_scope", nullptr } };
            try {
                // Invocation inputs own the initialized environment, as in the formal execution trace.
                const prologue::EntrySpecification action{
                    input.at("scope").get<std::size_t>(), input.at("action"), input.at("condition") };
                record["source_scope"] = action.scope;
                record["graph"] = graphs.build(action, input.at("parameters").get<prologue::Parameters>(), input.at("work")).document(false);
                ++built;
            }
            catch (const std::exception & error) {
                record["error"] = error.what();
            }
            output.append(record);
        }
        output.write({{ "kind", "local_summary" }, { "attempted", inputs.at("actions").size() }, { "built", built }});
        return built == inputs.at("actions").size() ? 0 : 1;
    }
    catch (const prologue::DiagnosticError & error) {
        std::cerr << prologue::diagnostic_json(error.diagnostic()) << '\n';
        return 1;
    }
    catch (const std::exception & error) {
        std::cerr << prologue::diagnostic_json({prologue::ErrorCode::invalid_value, "", error.what()}) << '\n';
        return 1;
    }
}
