#include "core/templates/guard.hpp"

#include <algorithm>
#include <numeric>
#include <set>
#include <string_view>
#include <vector>

#include "core/contracts/diagnostic.hpp"

namespace prologue {
namespace {

using Integer = std::int64_t;

[[noreturn]] void invalid() {
    throw DiagnosticError({ErrorCode::invalid_value, "/guard", "expected a finite linear integer predicate"});
}

[[noreturn]] void overflow() {
    throw DiagnosticError({ErrorCode::overflow, "/guard", "linear coefficient exceeds int64"});
}

Integer add(Integer a, Integer b) {
    Integer value;
    if (__builtin_add_overflow(a, b, &value)) overflow();
    return value;
}

Integer times(Integer a, Integer b) {
    Integer value;
    if (__builtin_mul_overflow(a, b, &value)) overflow();
    return value;
}

struct Linear {
    Parameters factors;
    Integer offset = 0;

    void scale(Integer coefficient) {
        offset = times(offset, coefficient);
        if (coefficient == 0) factors.clear();
        for (auto & [_, value] : factors) value = times(value, coefficient);
    }

    void combine(const Linear & term) {
        offset = add(offset, term.offset);
        for (const auto & [name, value] : term.factors) {
            auto & current = factors[name];
            current = add(current, value);
            if (!current) factors.erase(name);
        }
    }
};

std::string_view operation(const StructuredValue & value) {
    if (!value.is_array() || value.elements().empty()) invalid();
    const auto * op = std::get_if<std::string>(&value.at(0).value);
    if (!op) invalid();
    return *op;
}

Linear linear(const StructuredValue & value) {
    if (const auto * integer = std::get_if<Integer>(&value.value)) return {{}, *integer};
    if (const auto * variable = std::get_if<std::string>(&value.value); variable && !variable->empty())
        return {{{*variable, 1}}, 0};
    const auto op = operation(value);
    if (op != "add" && op != "mul") invalid();
    Linear result{{}, op == "add" ? 0 : 1};
    bool variable_factor = false;
    for (std::size_t i = 1; i < value.size(); ++i) {
        auto term = linear(value.at(i));
        if (op == "add") result.combine(term);
        else if (term.factors.empty()) result.scale(term.offset);
        else {
            if (variable_factor) invalid();
            variable_factor = true;
            term.scale(result.offset);
            result = std::move(term);
        }
    }
    return result;
}

bool boolean_node(const StructuredValue & value) {
    if (!value.is_array() || value.empty()) return false;
    const auto op = operation(value);
    return op == "and" || op == "or" || op == "eq" || op == "lt" || op == "le";
}

std::uint64_t magnitude(Integer value) {
    return value < 0 ? std::uint64_t{0} - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);
}

struct Constraints {
    std::vector<Linear> equalities;
    std::vector<std::pair<Linear, Integer>> upper_bounds;
};

void constraints(const StructuredValue & value, Constraints & result) {
    if (!boolean_node(value)) return;
    const auto op = operation(value);
    if (op == "and") {
        for (std::size_t i = 1; i < value.size(); ++i) constraints(value.at(i), result);
    } else if ((op == "eq" || op == "lt" || op == "le") && !boolean_node(value.at(1)) && !boolean_node(value.at(2))) {
        auto lhs = linear(value.at(1));
        auto rhs = linear(value.at(2));
        rhs.scale(-1);
        lhs.combine(rhs);
        if (op == "eq") result.equalities.push_back(std::move(lhs));
        else result.upper_bounds.emplace_back(std::move(lhs), op == "lt" ? -1 : 0);
    }
}

bool impossible(const Linear & equation) {
    std::uint64_t divisor = 0;
    for (const auto & [_, factor] : equation.factors) divisor = std::gcd(divisor, magnitude(factor));
    return divisor ? magnitude(equation.offset) % divisor != 0 : equation.offset != 0;
}

bool reduce_bounds(const Constraints & constraints, GuardBounds & bounds) {
    for (const auto & [line, threshold] : constraints.upper_bounds) {
        if (line.factors.empty() && line.offset > threshold) return false;
        if (line.factors.size() != 1) continue;
        Integer limit;
        if (__builtin_sub_overflow(threshold, line.offset, &limit)) continue;
        const auto & [name, coefficient] = *line.factors.begin();
        if (coefficient == -1 && limit == INT64_MIN) return false;
        auto & [lower, upper] = bounds.at(name);
        const auto quotient = limit / coefficient;
        const auto negative = limit % coefficient < 0;
        if (coefficient > 0) upper = std::min(upper, quotient - negative);
        else lower = std::max(lower, quotient + negative);
    }
    const auto & equations = constraints.equalities;
    for (const auto & equation : equations) {
        if (impossible(equation)) return false;
        if (equation.factors.size() == 1) {
            const auto & [name, factor] = *equation.factors.begin();
            if (equation.offset == INT64_MIN && factor == 1) return false;
            const auto point = equation.offset != INT64_MIN ? -equation.offset / factor
                : factor == -1 ? INT64_MIN : -(equation.offset / factor);
            auto & [lower, upper] = bounds.at(name);
            lower = std::max(lower, point);
            upper = std::min(upper, point);
        }
    }
    for (std::size_t i = 0; i < equations.size(); ++i) {
        const auto & first = equations[i];
        if (first.factors.size() != 2) continue;
        for (std::size_t j = 0; j < i; ++j) {
            const auto & other = equations[j];
            if (other.factors.size() > 2) continue;
            const auto & [name, left] = *first.factors.begin();
            const auto right = other.factors.find(name);
            if (right == other.factors.end()) continue;
            auto a = first;
            auto b = other;
            a.scale(right->second);
            b.scale(times(left, -1));
            a.combine(b);
            if (impossible(a)) return false;
        }
    }
    return std::ranges::none_of(bounds, [](const auto & item) { return item.second.first > item.second.second; });
}

} // namespace

void require_linear_guard(const StructuredValue & value) {
    if (const auto * integer = std::get_if<Integer>(&value.value); integer && (*integer == 0 || *integer == 1)) return;
    const auto op = operation(value);
    if (op == "and" || op == "or") {
        if (value.size() < 2) invalid();
        for (std::size_t i = 1; i < value.size(); ++i) require_linear_guard(value.at(i));
    } else if ((op == "eq" || op == "le" || op == "lt") && value.size() == 3) {
        const auto & left = value.at(1);
        const auto & right = value.at(2);
        if (op == "eq" && boolean_node(left) && (right == StructuredValue(0) || right == StructuredValue(1)))
            require_linear_guard(left);
        else if (op == "eq" && boolean_node(right) && (left == StructuredValue(0) || left == StructuredValue(1)))
            require_linear_guard(right);
        else {
            linear(left);
            linear(right);
        }
    } else invalid();
}

GuardProof prove_overlap(const Expression & first, const Expression & second, GuardBounds bounds,
                         const std::function<std::optional<bool>(const Parameters &)> & equivalent, std::size_t budget) {
    const auto left = first.document(), right = second.document();
    require_linear_guard(left);
    require_linear_guard(right);
    for (const auto * expression : {&first, &second})
        for (const auto & variable : expression->variables())
            if (!bounds.contains(variable)) throw std::invalid_argument("missing finite guard bound: " + variable);
    try {
        Constraints required;
        constraints(left, required);
        constraints(right, required);
        if (!reduce_bounds(required, bounds)) return {GuardOverlap::disjoint};
    } catch (const DiagnosticError & failure) {
        if (failure.diagnostic().code != ErrorCode::overflow) throw;
    }

    Parameters point;
    for (const auto & [name, interval] : bounds) {
        if (interval.first > interval.second) return {GuardOverlap::disjoint};
        point.emplace(name, interval.first);
    }
    bool shared = false;
    bool unresolved = false;
    while (budget > 0) {
        --budget;
        if (first.evaluate(point) && second.evaluate(point)) {
            const auto comparison = equivalent(point);
            if (comparison == false) return {GuardOverlap::ambiguous_template, point};
            shared |= comparison.has_value();
            unresolved |= !comparison.has_value();
        }

        auto next = point.rbegin();
        while (next != point.rend() && next->second == bounds.at(next->first).second) {
            next->second = bounds.at(next->first).first;
            ++next;
        }
        if (next == point.rend()) return {unresolved ? GuardOverlap::unproven_template :
                                        shared ? GuardOverlap::equivalent : GuardOverlap::disjoint};
        ++next->second;
    }
    return {GuardOverlap::unproven_template};
}

} // namespace prologue
