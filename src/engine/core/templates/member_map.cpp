#include "core/templates/member_map.hpp"

#include <algorithm>
#include <map>
#include <string_view>

#include "core/contracts/expression.hpp"
#include "core/graph/state.hpp"
#include "core/templates/guard.hpp"

namespace prologue {
namespace {

using Json = StructuredValue;

void fields(const Json & row, std::initializer_list<std::string_view> keys) {
    require_fields(row.members(), keys, "/map_members");
    for (const auto key : keys) row.at(key);
}

enum class Reduction { count, sum, minimum, maximum, all, any };

const std::map<std::string, Reduction> reductions{
    {"count", Reduction::count}, {"sum", Reduction::sum}, {"min", Reduction::minimum},
    {"max", Reduction::maximum}, {"all", Reduction::all}, {"any", Reduction::any},
};

Json initial(Reduction mode) {
    switch (mode) {
    case Reduction::count:
    case Reduction::sum: return 0;
    case Reduction::minimum:
    case Reduction::maximum: return nullptr;
    case Reduction::all: return true;
    case Reduction::any: return false;
    }
    throw std::logic_error("undefined member reduction");
}

void fold(Reduction mode, Json & value, const Json & next) {
    if (mode == Reduction::count || mode == Reduction::sum) {
        std::int64_t sum;
        if (__builtin_add_overflow(value.get<std::int64_t>(), mode == Reduction::count ? 1 : next.get<std::int64_t>(), &sum))
            throw DiagnosticError({ErrorCode::overflow, "/map_members/reductions", "member reduction exceeds int64"});
        value = sum;
    } else if (mode == Reduction::all || mode == Reduction::any) {
        const auto lhs = value.get<bool>();
        const auto rhs = next.get<bool>();
        value = mode == Reduction::all ? lhs && rhs : lhs || rhs;
    } else if (value.is_null() || (mode == Reduction::minimum ? next < value : value < next)) {
        value = next;
    }
}

} // namespace

MapMembers MapMembers::read(const StructuredValue & source) {
    fields(source, {"input", "member_slot", "index_slot", "body", "results", "reductions"});
    for (const auto key : {"input", "member_slot", "index_slot"}) {
        if (source.at(key).get<std::string>().empty()) throw std::invalid_argument("member map slots must be named");
    }
    if (source.at("member_slot") == source.at("index_slot") || source.at("body").elements().empty())
        throw std::invalid_argument("member map requires distinct slots and at least one branch");
    const auto & results = source.at("results").members();
    for (const auto & [name, type] : results) {
        if (name.empty() || (type != Json("int64") && type != Json("bool")))
            throw std::invalid_argument("unknown member result type");
    }
    for (const auto & branch : source.at("body")) {
        fields(branch, {"child_slot", "guard", "results"});
        if (!branch.at("child_slot").is_null()) branch.at("child_slot").get<std::size_t>();
        require_linear_guard(branch.at("guard"));
        if (branch.at("results").size() != results.size()) throw std::invalid_argument("incomplete member branch results");
        for (const auto & [name, expression] : branch.at("results").members()) {
            if (!results.contains(name)) throw std::invalid_argument("undeclared member result");
            Expression::read(expression);
        }
    }
    for (const auto & [_, spec] : source.at("reductions").members()) {
        fields(spec, {"op", "result"});
        const auto mode = reductions.at(spec.at("op").get<std::string>());
        const auto & type = results.at(spec.at("result").get<std::string>());
        if (mode == Reduction::count) continue;
        const auto expected = mode == Reduction::all || mode == Reduction::any ? "bool" : "int64";
        if (type != Json(expected)) throw std::invalid_argument("member reduction type differs from its results");
    }
    return MapMembers(source);
}

std::set<std::size_t> MapMembers::child_slots() const {
    std::set<std::size_t> result;
    for (const auto & branch : source_.at("body"))
        if (!branch.at("child_slot").is_null()) result.insert(branch.at("child_slot").get<std::size_t>());
    return result;
}

std::string MapMembers::input_name() const {
    return source_.at("input").get<std::string>();
}

const StructuredValue::Array & MapMembers::input(const StructuredValue & work) const {
    const auto name = input_name();
    const auto * members = work.find(name);
    std::string pointer = "/work/";
    for (const auto symbol : name) {
        if (symbol == '~') pointer += "~0";
        else if (symbol == '/') pointer += "~1";
        else pointer += symbol;
    }
    if (!members || !members->is_array())
        throw DiagnosticError({ErrorCode::invalid_value, pointer, "member map input must be an array"});
    for (std::size_t index = 0; index < members->size(); ++index)
        if (!members->at(index).is_object())
            throw DiagnosticError({ErrorCode::invalid_value, pointer + "/" + std::to_string(index), "member must be an object"});
    return members->elements();
}

MemberExpansion MapMembers::expand(const StructuredValue & work) const {
    MemberExpansion expansion{{}, Json::object(), Json::object()};
    for (const auto & [name, _] : source_.at("results").members()) expansion.results[name] = Json::array();
    for (const auto & [name, spec] : source_.at("reductions").members())
        expansion.reductions[name] = initial(reductions.at(spec.at("op").get<std::string>()));

    const auto & members = input(work);
    const auto index_slot = source_.at("index_slot").get<std::string>();
    const auto namespace_prefix = source_.at("member_slot").get<std::string>() + ".";
    for (std::size_t index = 0; index < members.size(); ++index) {
        Parameters parameters{{index_slot, static_cast<std::int64_t>(index)}};
        for (const auto & [name, value] : members[index].members()) {
            if (const auto * integer = std::get_if<std::int64_t>(&value.value)) parameters.emplace(namespace_prefix + name, *integer);
            else if (const auto * boolean = std::get_if<bool>(&value.value)) parameters.emplace(namespace_prefix + name, *boolean);
        }
        const Json * selected = nullptr;
        for (const auto & branch : source_.at("body")) {
            if (!Expression::read(branch.at("guard")).evaluate(parameters)) continue;
            if (selected) throw DiagnosticError({ErrorCode::ambiguous_template, "/map_members/body", "multiple member branches apply"});
            selected = &branch;
        }
        if (!selected) throw DiagnosticError({ErrorCode::invalid_reference, "/map_members/body", "no branch accepts the member"});
        if (!selected->at("child_slot").is_null())
            expansion.children.push_back({index, selected->at("child_slot").get<std::size_t>()});

        for (const auto & [name, expression] : selected->at("results").members()) {
            const auto value = Expression::read(expression).evaluate(parameters);
            const bool boolean = source_.at("results").at(name) == Json("bool");
            if (boolean && value != 0 && value != 1) throw std::invalid_argument("member result is outside the boolean domain");
            expansion.results[name].push_back(boolean ? Json(value != 0) : Json(value));
        }
        for (const auto & [name, spec] : source_.at("reductions").members()) {
            const auto & values = expansion.results.at(spec.at("result").get<std::string>());
            fold(reductions.at(spec.at("op").get<std::string>()), expansion.reductions[name], values.at(index));
        }
    }
    return expansion;
}

} // namespace prologue
