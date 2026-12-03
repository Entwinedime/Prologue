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

#include "adapters/sglang/templates_io.hpp"
#include "adapters/sglang/workers_io.hpp"
#include "core/contracts/json_io.hpp"
#include "core/graph/graph_io.hpp"
#include "core/serving/serving_io.hpp"
#include "core/templates/library.hpp"
#include "core/templates/selection.hpp"
#include "core/templates/template_io.hpp"

namespace {

using prologue::read_json;

// Only action metadata crosses this boundary; target work, ports and edges cannot enter the constructor.
class LocalGraphs {
public:
    LocalGraphs(const prologue::TemplateLibrary & library, nlohmann::json environment)
        : library_(library),
          selection_(library),
          environment_(std::make_shared<const nlohmann::json>(std::move(environment))),
          worker_(library, prologue::sglang::read_worker_placement(library, *environment_)) {}

    prologue::CoarseGraph build(const prologue::EntrySpecification & action, const prologue::Parameters & parameters,
                             const nlohmann::json & work) const {
        const auto inputs = prologue::read_action_work(work);
        const auto states = worker_.state_inputs(inputs.bindings, inputs);
        auto entry = selection_.select(action.action, action.condition, parameters, states, inputs.scope->admitted_members(), inputs.scope.get());
        if (!entry) throw prologue::TemplateGap(prologue::template_document(entry.error()));
        worker_.bind(entry->frame, "local", inputs);
        auto graph_work = work;
        graph_work.erase("expert_traffic");
        auto resources = library_.resources;
        for (auto & resource : resources) resource.rank = environment_->at("parallel").at("rank").get<std::int64_t>();
        prologue::GraphInvocation call{ parameters,
                                        resources,
                                        prologue::read_scope_work(graph_work),
                                        "local/" + std::to_string(action.scope),
                                        std::make_shared<const prologue::CanonicalJson>(prologue::CanonicalJson{ environment_->dump() }),
                                        library_.domain,
                                        {} };
        if (!states.empty()) {
            for (const auto & [name, state] : entry->frame.state_inputs()) call.state_inputs.emplace(name, states.at(name));
        }
        for (const auto & port : library_.definitions[entry->frame.definition]->ports) {
            if (port.use == prologue::PortUse::Signal) call.signals.emplace(port.name, call.identity + "/signal/" + port.name);
        }
        bind(entry->frame, call);
        return library_.instantiate(*entry, call);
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
        for (const auto & child : frame.children) bind(child, call);
    }

    const prologue::TemplateLibrary & library_;
    prologue::TemplateSelection selection_;
    std::shared_ptr<const nlohmann::json> environment_;
    prologue::sglang::WorkerBindings worker_;
};

} // namespace

int main(int argc, char ** argv) {
    try {
        if (argc == 4 && std::string_view(argv[1]) == "actions") {
            auto observed = prologue::read_coarse_graph(prologue::JsonFile(argv[2]).root());
            const auto declarations = prologue::sglang::NativeTemplates::describe(std::move(observed));
            if (declarations.entries.empty()) throw std::invalid_argument("target contains no native actions");
            nlohmann::json actions = nlohmann::json::array();
            for (const auto & action : declarations.entries) {
                const auto & scope = declarations.graph.scopes[action.scope];
                const auto & input = scope.info;
                auto work = prologue::graph_json(*input.work);

                // Endpoint routes are native call arguments, independently recorded before the transfer executes.
                if (scope.communication && scope.communication->operation == "transfer") {
                    const auto & communication = *scope.communication;
                    work["transfer"] = { { "channel", communication.channel }, { "members", communication.members } };
                }
                actions.push_back({
                    {      "scope",                               action.scope },
                    {     "action",                              action.action },
                    {  "condition", prologue::parse_json(action.condition.raw) },
                    { "parameters",                           input.parameters },
                    {       "work",                            std::move(work) }
                });
            }

            // Export declared invocation inputs; generation runs without access to the observed graph.
            prologue::Publication(argv[3]).write({
                { "environment", prologue::parse_json(declarations.graph.environment->raw) },
                {     "actions",                                        std::move(actions) }
            });
            return 0;
        }
        if (argc != 5 || std::string_view(argv[1]) != "expand")
            throw std::invalid_argument("prologue_local_graphs actions <observed-target.json> <action-inputs.json>\n"
                                        "prologue_local_graphs expand <source-libraries.json> <action-inputs.json> <local-graphs.jsonl>");
        std::map<std::size_t, prologue::TemplateLibrary> libraries;
        for (const auto & path : read_json(argv[2])) {
            libraries.emplace(libraries.size(), prologue::read_template_library(prologue::JsonFile(path.get<std::string>().c_str()).root()));
        }
        if (libraries.empty()) throw std::invalid_argument("local expansion requires a primary source library");

        // Assemble the same source candidates as serving; the first library owns this worker's action interface.
        prologue::sglang::link_serving_libraries(libraries);

        const auto inputs = read_json(argv[3]);
        const auto & target = inputs.at("environment");
        const LocalGraphs graphs(libraries.at(0), target);
        prologue::Publication output(argv[4]);
        std::size_t built = 0;
        for (const auto & input : inputs.at("actions")) {
            const prologue::EntrySpecification action{ input.at("scope").get<std::size_t>(),
                                                       input.at("action"),
                                                       prologue::canonical_json(input.at("condition")) };
            nlohmann::json record{ { "kind", "local_graph" }, { "source_scope", action.scope } };
            try {

                // Invocation inputs own the initialized environment, as in the formal execution trace.
                record["graph"] = prologue::graph_document(graphs.build(action, input.at("parameters").get<prologue::Parameters>(), input.at("work")), false);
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
    catch (const std::exception & error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
