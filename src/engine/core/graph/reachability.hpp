#pragma once

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

using Reachability = std::vector<std::pair<std::size_t, std::size_t>>;

[[nodiscard]] Result<Reachability> visible_reachability(const std::vector<std::vector<std::size_t>> & successors,
                                         std::span<const std::size_t> visible);

} // namespace prologue
