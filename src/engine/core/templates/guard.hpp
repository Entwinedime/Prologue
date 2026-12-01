#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "core/contracts/expression.hpp"

namespace prologue {

[[nodiscard]] Result<void> require_linear_guard(const StructuredValue & expression);

using GuardBounds = std::map<std::string, std::pair<std::int64_t, std::int64_t>>;

enum class GuardOverlap { disjoint, equivalent, ambiguous_template, unproven_template };

struct GuardProof {
    GuardOverlap result;
    std::optional<Parameters> witness{};
};

[[nodiscard]] Result<GuardProof> prove_overlap(const Expression & first, const Expression & second, GuardBounds bounds,
                         const std::function<Result<std::optional<bool>>(const Parameters &)> & equivalent, std::size_t budget);

} // namespace prologue
