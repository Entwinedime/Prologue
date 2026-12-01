#pragma once

#include <cstddef>
#include <set>
#include <string>
#include <vector>

#include "core/contracts/json.hpp"

namespace prologue {

struct MappedMember {
    std::size_t index;
    std::size_t child_slot;
};

struct MemberExpansion {
    std::vector<MappedMember> children;
    StructuredValue results;
    StructuredValue reductions;
};

// A finite branch selects an independent child binding for each member in the admitted order.
class MapMembers {
public:
    static MapMembers read(const StructuredValue & source);
    const StructuredValue & document() const noexcept { return source_; }
    std::set<std::size_t> child_slots() const;
    std::string input_name() const;
    const StructuredValue::Array & input(const StructuredValue & work) const;
    MemberExpansion expand(const StructuredValue & work) const;

private:
    explicit MapMembers(StructuredValue source) : source_(std::move(source)) {}
    StructuredValue source_;
};

} // namespace prologue
