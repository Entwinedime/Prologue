#include "core/templates/member_map.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <string_view>

#include "core/graph/state.hpp"
#include "core/templates/guard.hpp"

namespace prologue {
namespace {

using Json = StructuredValue;
using Object = Json::SortedObject;
using Array = Json::Array;

Result<const Object *> fields(const JsonCursor & cursor, std::initializer_list<std::string_view> keys) {
    const auto object = cursor.as<Object>();
    if (!object) return std::unexpected(object.error());
    for (const auto & [name, _] : **object)
        if (std::ranges::find(keys, name) == keys.end())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, append_json_pointer(cursor.pointer(), name), "unknown field"});
    for (const auto key : keys)
        if (!(**object).contains(key))
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, append_json_pointer(cursor.pointer(), key), "missing required field"});
    return *object;
}

MemberPosition classify_positions(const Expression & guard, const std::string & index,
                                  std::optional<std::size_t> slot) {
    const auto variables = guard.variables();
    if (variables.empty()) {
        const auto value = guard.evaluate_checked({});
        return {slot, value && *value == 0 ? PositionMask::none : PositionMask::all, value.has_value()};
    }
    if (variables != std::set{index} || !guard.index_threshold_predicate(index))
        return {slot, guard.never_true() ? PositionMask::none : PositionMask::all, false};

    std::set<std::int64_t> samples{0, 1, 2, 3};
    for (const auto value : guard.literals()) {
        if (value < 2) continue;
        samples.insert(value - 1);
        samples.insert(value);
        if (value < std::numeric_limits<std::int64_t>::max()) samples.insert(value + 1);
    }
    unsigned possible = 0;
    unsigned excluded = 0;
    for (const auto position : samples) {
        const auto value = guard.evaluate_checked({{index, position}});
        if (!value) return {slot, PositionMask::all, false};
        const auto phase = 1U << std::min(position, std::int64_t{2});
        (*value ? possible : excluded) |= phase;
    }
    return {slot, static_cast<PositionMask>(possible), (possible & excluded) == 0};
}

} // namespace

StructuredValue MapMembers::initial(Reduction mode) {
    switch (mode) {
    case Reduction::count:
    case Reduction::sum: return 0;
    case Reduction::minimum:
    case Reduction::maximum: return nullptr;
    case Reduction::all: return true;
    case Reduction::any: return false;
    }
    std::unreachable();
}

Result<void> MapMembers::fold(Reduction mode, Json & value, const Json & next) {
    if (mode == Reduction::count || mode == Reduction::sum) {
        std::int64_t sum{};
        if (__builtin_add_overflow(value.get<std::int64_t>(), mode == Reduction::count ? 1 : next.get<std::int64_t>(), &sum))
            return std::unexpected(Diagnostic{ErrorCode::overflow, "/map_members/reductions", "member reduction exceeds int64"});
        value = sum;
    } else if (mode == Reduction::all || mode == Reduction::any) {
        const auto lhs = value.get<bool>();
        const auto rhs = next.get<bool>();
        value = mode == Reduction::all ? lhs && rhs : lhs || rhs;
    } else if (value.is_null() || (mode == Reduction::minimum ? next < value : value < next)) {
        value = next;
    }
    return {};
}

Result<MapMembers> MapMembers::read(const StructuredValue & source) {
    const JsonCursor root(source, "/map_members");
    const auto object = fields(root, {"input", "member_slot", "index_slot", "body", "results", "reductions"});
    if (!object) return std::unexpected(object.error());
    MapMembers result(source);
    for (const auto & [key, output] : {
        std::pair{"input", &result.input_}, {"member_slot", &result.row_prefix_}, {"index_slot", &result.index_}}) {
        const auto slot = root.field(key)->as<std::string>();
        if (!slot) return std::unexpected(slot.error());
        if ((**slot).empty())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, append_json_pointer("/map_members", key), "member map slots must be named"});
        *output = **slot;
    }
    const auto body_cursor = root.field("body");
    const auto alternatives = body_cursor->as<Array>();
    if (!alternatives) return std::unexpected(alternatives.error());
    if (result.row_prefix_ == result.index_ || result.index_.starts_with(result.row_prefix_ + '.') ||
        result.row_prefix_.starts_with(result.index_ + '.'))
        return invalid_value("member and index binding namespaces overlap", "/map_members/index_slot");
    if ((**alternatives).empty()) return invalid_value("member map requires at least one branch", "/map_members/body");
    result.row_prefix_ += '.';

    const auto column_specs = root.field("results")->as<Object>();
    if (!column_specs) return std::unexpected(column_specs.error());
    std::map<std::string, std::size_t, std::less<>> columns;
    for (const auto & [name, type] : **column_specs) {
        if (name.empty() || (type != "int64" && type != "bool"))
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, append_json_pointer("/map_members/results", name), "unknown member result type"});
        columns.emplace(name, result.results_.size());
        result.results_.push_back({name, type == "bool"});
    }

    for (std::size_t ordinal = 0; ordinal < (**alternatives).size(); ++ordinal) {
        const auto branch = body_cursor->element(ordinal);
        const auto declared = fields(*branch, {"child_slot", "guard", "results"});
        if (!declared) return std::unexpected(declared.error());
        const auto child = branch->field("child_slot");
        std::optional<std::size_t> slot;
        if (!child->value().is_null()) {
            const auto child_slot = child->as<std::int64_t>();
            if (!child_slot) return std::unexpected(child_slot.error());
            if (!std::in_range<std::size_t>(**child_slot))
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, child->pointer(), "invalid member child slot"});
            slot = static_cast<std::size_t>(**child_slot);
            result.declared_slots_.insert(*slot);
        }
        const auto & guard_wire = (**declared).find("guard")->second;
        if (auto checked = require_linear_guard(guard_wire); !checked) return std::unexpected(std::move(checked.error()));
        auto guard = Expression::parse(guard_wire);
        if (!guard) return std::unexpected(guard.error());
        const auto output = branch->field("results")->as<Object>();
        if (!output) return std::unexpected(output.error());
        if ((**output).size() != columns.size())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, branch->pointer(), "incomplete member branch results"});
        std::vector<Expression> values;
        for (const auto & [name, expression] : **output) {
            if (!columns.contains(name))
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, branch->pointer(), "undeclared member result"});
            auto value = Expression::parse(expression);
            if (!value) return std::unexpected(value.error());
            values.push_back(*std::move(value));
        }
        result.positions_.push_back(classify_positions(*guard, result.index_, slot));
        result.branches_.push_back({slot, *std::move(guard), std::move(values)});
    }

    const auto reducer_cursor = root.field("reductions");
    const auto specs = reducer_cursor->as<Object>();
    if (!specs) return std::unexpected(specs.error());
    constexpr std::array<std::pair<std::string_view, Reduction>, 6> modes{{
        {"count", Reduction::count}, {"sum", Reduction::sum}, {"min", Reduction::minimum},
        {"max", Reduction::maximum}, {"all", Reduction::all}, {"any", Reduction::any},
    }};
    for (const auto & [name, spec] : **specs) {
        const JsonCursor cursor(spec, append_json_pointer(reducer_cursor->pointer(), name));
        const auto keys = fields(cursor, {"op", "result"});
        if (!keys) return std::unexpected(keys.error());
        const auto op = cursor.field("op")->as<std::string>();
        if (!op) return std::unexpected(op.error());
        const auto column = cursor.field("result")->as<std::string>();
        if (!column) return std::unexpected(column.error());
        const auto mode = std::ranges::find(modes, **op, &std::pair<std::string_view, Reduction>::first);
        const auto found = columns.find(**column);
        if (mode == std::end(modes) || found == columns.end())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, cursor.pointer(), "unknown member reduction or result"});
        const auto boolean = mode->second == Reduction::all || mode->second == Reduction::any;
        if (mode->second != Reduction::count && result.results_[found->second].boolean != boolean)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, cursor.pointer(), "member reduction type differs from its results"});
        result.reducers_.push_back({name, found->second, mode->second});
    }
    return result;
}

Result<std::span<const StructuredValue>> MapMembers::input(const StructuredValue & work) const {
    const auto * input = work.find(input_);
    const auto * rows = input ? std::get_if<Array>(&input->value) : nullptr;
    if (!rows)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, append_json_pointer("/work", input_), "member map input must be an array"});
    for (std::size_t index = 0; index < rows->size(); ++index)
        if (!(*rows)[index].is_object())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value,
                append_json_pointer(append_json_pointer("/work", input_), std::to_string(index)), "member must be an object"});
    return std::span(*rows);
}

std::map<std::string, std::set<std::int64_t>> MapMembers::witness_fields() const {
    std::map<std::string, std::set<std::int64_t>> result;
    for (const auto & branch : branches_) {
        const auto add = [&](const Expression & expression) {
            for (const auto & variable : expression.variables()) {
                if (!variable.starts_with(row_prefix_)) continue;
                auto & samples = result[variable.substr(row_prefix_.size())];
                samples.insert({0, 1, 2});
                for (const auto value : expression.literals()) {
                    if (value < 1) continue;
                    samples.insert(value - 1);
                    samples.insert(value);
                    if (value < std::numeric_limits<std::int64_t>::max()) samples.insert(value + 1);
                }
            }
        };
        add(branch.guard);
        for (const auto & output : branch.results) add(output);
    }
    return result;
}

Result<const MapMembers::Branch *> MapMembers::choose(const Parameters & parameters) const {
    const Branch * selected = nullptr;
    std::optional<Diagnostic> fault;
    for (const auto & branch : branches_) {
        auto matched = branch.guard.evaluate_checked(parameters);
        if (!matched) {
            if (!fault) fault = std::move(matched.error());
            continue;
        }
        if (*matched == 0) continue;
        if (selected)
            return std::unexpected(Diagnostic{ErrorCode::ambiguous_template, "/map_members/body", "multiple member branches apply"});
        selected = &branch;
    }
    if (fault) return std::unexpected(std::move(*fault));
    if (!selected)
        return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/map_members/body", "no branch accepts the member"});
    return selected;
}

Result<MemberExpansion> MapMembers::expand(const StructuredValue & work) const {
    const auto members = input(work);
    if (!members) return std::unexpected(members.error());

    MemberExpansion expansion{{}, Json::object(), Json::object()};
    std::vector<StructuredValue::Array *> columns;
    for (const auto & result : results_) {
        auto & column = expansion.results[result.name] = Json::array();
        column.elements().reserve(members->size());
        columns.push_back(&column.elements());
    }
    std::vector<Json *> totals;
    for (const auto & reducer : reducers_)
        totals.push_back(&(expansion.reductions[reducer.name] = initial(reducer.mode)));

    for (std::size_t index = 0; index < members->size(); ++index) {
        Parameters parameters{{index_, static_cast<std::int64_t>(index)}};
        for (const auto & [name, value] : (*members)[index].members()) {
            std::optional<std::int64_t> binding;
            if (const auto * integer = std::get_if<std::int64_t>(&value.value)) binding = *integer;
            else if (const auto * boolean = std::get_if<bool>(&value.value)) binding = *boolean;
            if (binding && !parameters.emplace(row_prefix_ + name, *binding).second)
                return invalid_value("member binding duplicates the index binding", "/map_members/index_slot");
        }
        const auto chosen = choose(parameters);
        if (!chosen) return std::unexpected(chosen.error());
        const auto * selected = *chosen;
        if (selected->child_slot) expansion.children.push_back({index, *selected->child_slot});

        for (std::size_t column = 0; column < results_.size(); ++column) {
            const auto value = selected->results[column].evaluate_checked(parameters);
            if (!value) return std::unexpected(value.error());
            if (results_[column].boolean && *value != 0 && *value != 1)
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/map_members/results", "member result is outside the boolean domain"});
            if (results_[column].boolean) columns[column]->emplace_back(*value != 0);
            else columns[column]->emplace_back(*value);
        }
        for (std::size_t ordinal = 0; ordinal < reducers_.size(); ++ordinal) {
            const auto & reducer = reducers_[ordinal];
            if (auto updated = fold(reducer.mode, *totals[ordinal], columns[reducer.result]->back()); !updated)
                return std::unexpected(updated.error());
        }
    }
    return expansion;
}

} // namespace prologue
