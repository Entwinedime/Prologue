#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "core/contracts/expression.hpp"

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

enum class PositionMask : unsigned { none = 0, first = 1, second = 2, tail = 4, after_first = 6, all = 7 };

constexpr bool includes(PositionMask mask, PositionMask at) noexcept {
    return (static_cast<unsigned>(mask) & static_cast<unsigned>(at)) != 0;
}

struct MemberPosition {
    std::optional<std::size_t> child_slot;
    PositionMask mask;
    bool exact;
};

// A finite branch selects an independent child binding for each member in the admitted order.
class MapMembers {
public:
    [[nodiscard]] static Result<MapMembers> read(const StructuredValue & source);
    const StructuredValue & document() const & noexcept { return preimage_.wire; }
    const StructuredValue & document() const && = delete;
    const std::set<std::size_t> & declared_child_slots() const & noexcept { return declared_slots_; }
    const std::set<std::size_t> & declared_child_slots() const && = delete;
    std::span<const MemberPosition> positions() const & noexcept { return positions_; }
    std::span<const MemberPosition> positions() const && = delete;
    const std::string & input_name() const & noexcept { return input_; }
    const std::string & input_name() const && = delete;
    [[nodiscard]] Result<std::span<const StructuredValue>> input(const StructuredValue & work) const;
    [[nodiscard]] Result<std::span<const StructuredValue>> input(const StructuredValue &&) const = delete;
    [[nodiscard]] std::map<std::string, std::set<std::int64_t>> witness_fields() const;
    [[nodiscard]] Result<MemberExpansion> expand(const StructuredValue & work) const;
    bool same_preimage(const MapMembers & other) const { return preimage_.wire == other.preimage_.wire; }

private:
    struct MapWirePreimage { StructuredValue wire; };
    struct Branch {
        std::optional<std::size_t> child_slot;
        Expression guard;
        std::vector<Expression> results;
    };
    enum class Reduction { count, sum, minimum, maximum, all, any };
    struct Reducer {
        std::string name;
        std::size_t result;
        Reduction mode;
    };
    struct ResultColumn {
        std::string name;
        bool boolean;
    };

    explicit MapMembers(const StructuredValue & source) : preimage_{source} {}
    [[nodiscard]] Result<const Branch *> choose(const Parameters & parameters) const;
    static StructuredValue initial(Reduction mode);
    [[nodiscard]] static Result<void> fold(Reduction mode, StructuredValue & value, const StructuredValue & next);
    MapWirePreimage preimage_;
    std::string input_;
    std::string row_prefix_;
    std::string index_;
    std::set<std::size_t> declared_slots_;
    std::vector<MemberPosition> positions_;
    std::vector<Branch> branches_;
    std::vector<ResultColumn> results_;
    std::vector<Reducer> reducers_;
};

} // namespace prologue
