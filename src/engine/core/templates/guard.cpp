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

std::unexpected<Diagnostic> invalid() {
    return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/guard", "expected a finite linear integer predicate"});
}

std::unexpected<Diagnostic> overflow() {
    return std::unexpected(Diagnostic{ErrorCode::overflow, "/guard", "linear coefficient exceeds int64"});
}

struct Linear {
    Parameters factors;
    Integer offset = 0;

    Result<void> scale(Integer coefficient) {
        if (__builtin_mul_overflow(offset, coefficient, &offset)) return overflow();
        if (coefficient == 0) factors.clear();
        for (auto & [_, value] : factors)
            if (__builtin_mul_overflow(value, coefficient, &value)) return overflow();
        return {};
    }

    Result<void> combine(const Linear & term) {
        if (__builtin_add_overflow(offset, term.offset, &offset)) return overflow();
        for (const auto & [name, value] : term.factors) {
            auto & current = factors[name];
            if (__builtin_add_overflow(current, value, &current)) return overflow();
            if (!current) factors.erase(name);
        }
        return {};
    }
};

std::string_view operation(const StructuredValue & value) {
    if (!value.is_array() || value.elements().empty()) return {};
    const auto * op = std::get_if<std::string>(&value.at(0).value);
    return op ? std::string_view(*op) : std::string_view{};
}

Result<Linear> linear(const StructuredValue & value) {
    if (const auto * integer = std::get_if<Integer>(&value.value)) return Linear{{}, *integer};
    if (const auto * variable = std::get_if<std::string>(&value.value); variable && !variable->empty())
        return Linear{{{*variable, 1}}, 0};
    const auto op = operation(value);
    if ((op != "add" && op != "mul") || value.size() < 2) return invalid();
    Linear result{{}, op == "add" ? 0 : 1};
    bool variable_factor = false;
    for (std::size_t i = 1; i < value.size(); ++i) {
        auto term = linear(value.at(i));
        if (!term) return term;
        Result<void> combined;
        if (op == "add") combined = result.combine(*term);
        else if (term->factors.empty()) combined = result.scale(term->offset);
        else {
            if (variable_factor) return invalid();
            variable_factor = true;
            combined = term->scale(result.offset);
            result = *std::move(term);
        }
        if (!combined) return std::unexpected(std::move(combined.error()));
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

Result<void> constraints(const StructuredValue & value, Constraints & result) {
    if (!boolean_node(value)) return {};
    const auto op = operation(value);
    if (op == "and") {
        for (std::size_t i = 1; i < value.size(); ++i)
            if (auto collected = constraints(value.at(i), result); !collected) return collected;
    } else if ((op == "eq" || op == "lt" || op == "le") && !boolean_node(value.at(1)) && !boolean_node(value.at(2))) {
        auto lhs = linear(value.at(1));
        if (!lhs) return std::unexpected(std::move(lhs.error()));
        auto rhs = linear(value.at(2));
        if (!rhs) return std::unexpected(std::move(rhs.error()));
        if (auto scaled = rhs->scale(-1); !scaled) return scaled;
        if (auto combined = lhs->combine(*rhs); !combined) return combined;
        if (op == "eq") result.equalities.push_back(*std::move(lhs));
        else result.upper_bounds.emplace_back(*std::move(lhs), op == "lt" ? -1 : 0);
    }
    return {};
}

bool impossible(const Linear & equation) {
    std::uint64_t divisor = 0;
    for (const auto & [_, factor] : equation.factors) divisor = std::gcd(divisor, magnitude(factor));
    return divisor ? magnitude(equation.offset) % divisor != 0 : equation.offset != 0;
}

Result<bool> reduce_bounds(const Constraints & constraints, GuardBounds & bounds) {
    for (const auto & [line, threshold] : constraints.upper_bounds) {
        if (line.factors.empty() && line.offset > threshold) return false;
        if (line.factors.size() != 1) continue;
        Integer limit{};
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
            if (auto scaled = a.scale(right->second); !scaled) return std::unexpected(std::move(scaled.error()));
            if (left == INT64_MIN) return overflow();
            if (auto scaled = b.scale(-left); !scaled) return std::unexpected(std::move(scaled.error()));
            if (auto combined = a.combine(b); !combined) return std::unexpected(std::move(combined.error()));
            if (impossible(a)) return false;
        }
    }
    return std::ranges::none_of(bounds, [](const auto & item) { return item.second.first > item.second.second; });
}

} // namespace

Result<void> require_linear_guard(const StructuredValue & value) {
    if (const auto * integer = std::get_if<Integer>(&value.value); integer && (*integer == 0 || *integer == 1)) return {};
    const auto op = operation(value);
    if (op == "and" || op == "or") {
        if (value.size() < 2) return invalid();
        for (std::size_t i = 1; i < value.size(); ++i)
            if (auto guard = require_linear_guard(value.at(i)); !guard) return guard;
    } else if ((op == "eq" || op == "le" || op == "lt") && value.size() == 3) {
        const auto & left = value.at(1);
        const auto & right = value.at(2);
        if (op == "eq" && boolean_node(left) && (right == StructuredValue(0) || right == StructuredValue(1)))
            return require_linear_guard(left);
        if (op == "eq" && boolean_node(right) && (left == StructuredValue(0) || left == StructuredValue(1)))
            return require_linear_guard(right);
        if (auto expression = linear(left); !expression) return std::unexpected(std::move(expression.error()));
        if (auto expression = linear(right); !expression) return std::unexpected(std::move(expression.error()));
    } else return invalid();
    return {};
}

Result<GuardProof> prove_overlap(const Expression & first, const Expression & second, GuardBounds bounds,
                         const std::function<Result<std::optional<bool>>(const Parameters &)> & equivalent, std::size_t budget) {
    const auto left = first.document(), right = second.document();
    for (const auto * expression : {&left, &right})
        if (auto guard = require_linear_guard(*expression); !guard) return std::unexpected(std::move(guard.error()));
    for (const auto * expression : {&first, &second})
        for (const auto & variable : expression->variables())
            if (!bounds.contains(variable))
                return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "missing finite guard bound: " + variable});
    Constraints required;
    auto reduced = constraints(left, required).and_then([&] { return constraints(right, required); })
        .and_then([&] { return reduce_bounds(required, bounds); });
    if (reduced == false) return GuardProof{GuardOverlap::disjoint};
    if (!reduced && reduced.error().code() != ErrorCode::overflow) return std::unexpected(std::move(reduced.error()));

    Parameters point;
    for (const auto & [name, interval] : bounds) {
        if (interval.first > interval.second) return GuardProof{GuardOverlap::disjoint};
        point.emplace(name, interval.first);
    }
    bool shared = false;
    bool unresolved = false;
    while (budget > 0) {
        --budget;
        const auto first_match = first.evaluate_checked(point);
        if (!first_match) return std::unexpected(first_match.error());
        const auto matches = *first_match ? second.evaluate_checked(point) : Result<Integer>(0);
        if (!matches) return std::unexpected(matches.error());
        if (*matches) {
            const auto comparison = equivalent(point);
            if (!comparison) return std::unexpected(comparison.error());
            if (*comparison == false) return GuardProof{GuardOverlap::ambiguous_template, point};
            shared |= comparison->has_value();
            unresolved |= !comparison->has_value();
        }

        auto next = point.rbegin();
        while (next != point.rend() && next->second == bounds.at(next->first).second) {
            next->second = bounds.at(next->first).first;
            ++next;
        }
        if (next == point.rend()) return GuardProof{unresolved ? GuardOverlap::unproven_template :
                                        shared ? GuardOverlap::equivalent : GuardOverlap::disjoint};
        ++next->second;
    }
    return GuardProof{GuardOverlap::unproven_template};
}

} // namespace prologue
