#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace prologue {

struct ReturnedUnit {
    std::size_t index;
    std::uint64_t generation;

    bool operator==(const ReturnedUnit &) const = default;
};

// A delayed return notification may only invalidate the generation it retired and earlier ones.
struct ResourceChanges {
    std::vector<ReturnedUnit> returned_pages;
    std::vector<ReturnedUnit> returned_slots;
    std::vector<std::pair<std::string, ReturnedUnit>> returned_fields;
    bool capacity_increased = false;
    bool automatic_merge = false;

    bool operator==(const ResourceChanges &) const = default;
};

} // namespace prologue
