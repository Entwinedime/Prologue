#pragma once

#include <span>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

[[nodiscard]] Result<void> run_commands(std::span<char * const> words);

} // namespace prologue
