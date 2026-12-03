#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace prologue {

using Parameters = std::map<std::string, std::int64_t>;

enum class ExpressionOp : std::uint8_t { Add, Mul, FloorDiv, Mod, Min, Max, Eq, Lt, Le, And, Or };

inline constexpr std::array<std::string_view, 11> expression_op_names{ "add", "mul", "floor_div", "mod", "min", "max", "eq", "lt", "le", "and", "or" };

// The same checked expressions bind both observed and projected geometry.
class Expression {
public:
    struct Operation {
        ExpressionOp op;
        std::vector<Expression> arguments;
    };
    using Value = std::variant<std::int64_t, Operation, std::string>;

    Expression() : Expression(std::int64_t{ 0 }) {}
    explicit Expression(std::int64_t value);
    explicit Expression(std::string parameter);
    static Expression make(ExpressionOp op, std::vector<Expression> arguments);

    const Value & value() const { return value_; }
    std::strong_ordering operator<=>(const Expression & other) const;
    bool operator==(const Expression & other) const;
    bool swaps_arguments() const;

    std::int64_t evaluate(const Parameters & parameters) const;
    std::int64_t evaluate(std::int64_t context_tokens, std::int64_t new_tokens) const;
    bool parameterized() const;
    std::set<std::string> variables() const;
    Expression substitute(const std::map<std::string, Expression> & expressions) const;

private:
    explicit Expression(Operation operation);
    template <class Resolve> std::int64_t evaluate_with(const Resolve & resolve) const;

    Value value_;
};

} // namespace prologue
