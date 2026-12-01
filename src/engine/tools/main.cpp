#include "core/legacy/result_bridge.hpp"

#include "core/legacy/json_io.hpp"

#include "tools/version.hpp"

#include <exception>
#include <iostream>
#include <span>

#include "tools/commands.hpp"
#include "core/templates/selection.hpp"

int main(int argc, char ** argv) {
    if (prologue::version_requested(argc, argv, "prologue")) return 0;
    try {
        prologue::run_commands(std::span(argv, static_cast<std::size_t>(argc)).subspan(1));
        return 0;
    }
    catch (const prologue::TemplateGap & gap) {
        std::cerr << prologue::wire_json(gap.details()).value() << '\n';
        return 1;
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
