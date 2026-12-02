#include "tools/command_io.hpp"
#include "tools/commands.hpp"
#include "tools/version.hpp"

#include <cstddef>
#include <span>

int main(int argc, char ** argv) {
    const auto version = prologue::version_requested(argc, argv, "prologue");
    if (!version) return prologue::report_cli_error(version.error());
    if (*version) return 0;

    const auto result = prologue::run_commands(std::span(argv, static_cast<std::size_t>(argc)).subspan(1));
    return result ? 0 : prologue::report_cli_error(result.error());
}
