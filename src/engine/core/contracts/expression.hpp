#pragma once

#include <compare>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "core/contracts/json.hpp"

namespace prologue {

using Parameters = std::map<std::string, std::int64_t>;

struct ExpressionOperator;

enum class GuardTruth { True, Suspended, False };
void join_guard(Result<GuardTruth> & result, Result<GuardTruth> next);

// The same checked expressions bind both observed and projected geometry.
class Expression {
public:
    [[nodiscard]] static Result<Expression> parse(const StructuredValue & value);
    static Expression literal(std::int64_t value);
    static Expression parameter(std::string name);
    static Expression conjunction(std::vector<Expression> arguments);

    [[nodiscard]] Result<std::int64_t> evaluate_checked(const Parameters & parameters) const;
    [[nodiscard]] Result<GuardTruth> evaluate_conjuncts(const Parameters & parameters,
                                                       const std::set<std::string> & unavailable = {}) const;
    [[nodiscard]] std::set<std::int64_t> literals() const;
    // A supported predicate is constant between its literal comparison thresholds.
    [[nodiscard]] bool index_threshold_predicate(std::string_view index) const;
    [[nodiscard]] bool never_true() const;
    bool parameterized() const;
    std::set<std::string> variables() const;
    Expression substitute(const std::map<std::string, Expression> & expressions) const;
    bool operator==(const Expression & other) const;
    StructuredValue document() const;
    StructuredValue document(const std::map<std::string, Expression> & arguments) const;

private:
    struct Operation {
        const ExpressionOperator * definition;
        std::vector<Expression> arguments;
    };

    static Expression make_operation(const ExpressionOperator & definition, std::vector<Expression> arguments);
    std::strong_ordering compare(const Expression & other) const;
    std::variant<std::int64_t, std::string, Operation> value_;
};

} // namespace prologue
