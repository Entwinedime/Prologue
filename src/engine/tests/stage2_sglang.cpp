#include "adapters/registry.hpp"
#include "adapters/sglang/actions.hpp"
#include "adapters/sglang/contract.hpp"
#include "core/templates/selection.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

int main(int argc, char ** argv) {
    using namespace prologue;
    using namespace prologue::sglang;
    const StructuredValue environment{{"framework", "sglang"}};
    const auto & adapter = framework(environment);
    const TemplateLibrary library;
    const TemplateSelection selection(library);
    if (argc == 2) {
        std::ifstream source(argv[1]);
        if (!source) return 2;
        const std::string bytes{std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>()};
        try {
            validate_contract(bytes);
        } catch (const DiagnosticError & error) {
            std::cerr << error_name(error.diagnostic().code) << ' ' << error.diagnostic().pointer << '\n';
            return 1;
        }
        return 0;
    }
    if (argc > 2) {
        const NativeActionGraphs actions(selection, environment, {}, "local", "fixture");
    }
    if (!adapter.describe || !adapter.link || !adapter.local_bindings ||
        payload_rule("transfer") != PayloadRule::p2p || payload_rule("reduce") != PayloadRule::uniform)
        throw std::runtime_error("standalone SGLang adapter lacks the native table");
    for (const auto action : {"transfer_send", "transfer_receive", "transfer_send_wait", "transfer_receive_wait", "cache_match", "cache_insert"})
        require_action(action);
    const auto rejects = [](const auto & action) {
        try {
            action();
        } catch (const DiagnosticError &) {
            return;
        }
        throw std::runtime_error("invalid SGLang contract was accepted");
    };
    rejects([] { require_action("unknown_action"); });
    for (const auto mutation : {0, 1, 2, 3}) {
        auto invalid = contract();
        auto & port = invalid.at("control_ports").at(0);
        if (mutation == 0) { port["use"] = "undefined"; port["payload"] = nullptr; }
        if (mutation == 1) { port["use"] = "control"; port["payload"] = "tensor"; }
        if (mutation == 2) port["use"] = StructuredValue::array();
        if (mutation == 3) {
            auto & collectives = invalid.at("collective_payload_consistency").elements();
            collectives.erase(collectives.begin(), collectives.end() - 1);
        }
        rejects([&] { validate_contract(wire_json(invalid).value()); });
    }
}
