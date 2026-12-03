#include "core/contracts/expression.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace prologue {

struct ExpressionOperator {
    using Reduce = std::int64_t (*)(std::int64_t, std::int64_t);

    Reduce reduce;
    bool binary = false;
    bool canonical = false;
    std::optional<std::int64_t> identity{};
    std::optional<std::int64_t> right_identity{};
};

namespace {

using Integer = std::int64_t;

std::int64_t add(std::int64_t left, std::int64_t right) {
    std::int64_t result;
    if (__builtin_add_overflow(left, right, &result)) throw std::overflow_error("shape addition overflow");

    return result;
}

std::int64_t multiply(std::int64_t left, std::int64_t right) {
    std::int64_t result;
    if (__builtin_mul_overflow(left, right, &result)) throw std::overflow_error("shape multiplication overflow");

    return result;
}

std::int64_t floor_divide(std::int64_t numerator, std::int64_t denominator) {
    if (denominator == 0 || (numerator == std::numeric_limits<std::int64_t>::min() && denominator == -1)) throw std::domain_error("invalid shape division");

    // Python-style shape arithmetic floors negative quotients instead of truncating them.
    auto quotient = numerator / denominator;
    if (numerator % denominator != 0 && (numerator < 0) != (denominator < 0)) --quotient;

    return quotient;
}

Integer modulo(Integer left, Integer right) {

    // Division and remainder both reject a zero divisor and the signed minimum divided by -1.
    floor_divide(left, right);
    const auto rest = left % right;
    return rest != 0 && (rest < 0) != (right < 0) ? add(rest, right) : rest;
}

constexpr std::array operations{
    ExpressionOperator{ .reduce = add, .canonical = true, .identity = 0 },
    ExpressionOperator{ .reduce = multiply, .canonical = true, .identity = 1 },
    ExpressionOperator{ .reduce = floor_divide, .binary = true, .right_identity = 1 },
    ExpressionOperator{ .reduce = modulo, .binary = true },
    ExpressionOperator{ [](Integer a, Integer b) -> Integer { return std::min(a, b); } },
    ExpressionOperator{ [](Integer a, Integer b) -> Integer { return std::max(a, b); } },
    ExpressionOperator{ .reduce = [](Integer a, Integer b) -> Integer { return a == b; }, .binary = true, .canonical = true },
    ExpressionOperator{ .reduce = [](Integer a, Integer b) -> Integer { return a < b; }, .binary = true },
    ExpressionOperator{ .reduce = [](Integer a, Integer b) -> Integer { return a <= b; }, .binary = true },
    ExpressionOperator{ [](Integer a, Integer b) -> Integer { return a != 0 && b != 0; } },
    ExpressionOperator{ [](Integer a, Integer b) -> Integer { return a != 0 || b != 0; } },
};

} // namespace

Expression::Expression(std::int64_t value) : value_(value) {}
Expression::Expression(std::string parameter) : value_(std::move(parameter)) {}
Expression::Expression(Operation operation) : value_(std::move(operation)) {}

Expression Expression::make(ExpressionOp op, std::vector<Expression> arguments) {
    const auto & definition = operations[static_cast<std::size_t>(op)];
    if (arguments.empty() || (definition.binary && arguments.size() != 2)) throw std::invalid_argument("invalid expression arity");

    if (definition.identity) {

        // Removing other values, such as a zero multiplier, could hide an earlier overflow or division failure.
        std::erase_if(arguments, [&](const auto & argument) {
            const auto * constant = std::get_if<Integer>(&argument.value_);
            return constant && *constant == *definition.identity;
        });
        if (arguments.empty()) return Expression(*definition.identity);
    }
    if (definition.right_identity) {
        const auto * right = std::get_if<Integer>(&arguments[1].value_);
        if (right && *right == *definition.right_identity) return std::move(arguments.front());
    }
    if (arguments.size() == 1) return std::move(arguments.front());

    return Expression(Operation{ op, std::move(arguments) });
}

std::set<std::string> Expression::variables() const {
    if (const auto * name = std::get_if<std::string>(&value_)) return { *name };

    std::set<std::string> result;
    if (const auto * operation = std::get_if<Operation>(&value_)) {
        for (const auto & argument : operation->arguments) result.merge(argument.variables());
    }
    return result;
}

template <class Resolve> std::int64_t Expression::evaluate_with(const Resolve & resolve) const {
    if (const auto * constant = std::get_if<Integer>(&value_)) return *constant;
    if (const auto * name = std::get_if<std::string>(&value_)) return resolve(*name);

    const auto & operation = std::get<Operation>(value_);
    const auto & definition = operations[static_cast<std::size_t>(operation.op)];
    auto result = operation.arguments.front().evaluate_with(resolve);
    for (std::size_t index = 1; index < operation.arguments.size(); ++index) {
        // Every operand is checked, including the right side of a logical operation.
        const auto next = operation.arguments[index].evaluate_with(resolve);
        result = definition.reduce(result, next);
    }
    return result;
}

std::int64_t Expression::evaluate(const Parameters & parameters) const {
    return evaluate_with([&](const std::string & name) {
        const auto found = parameters.find(name);
        if (found == parameters.end()) throw std::invalid_argument("missing parameter: " + name);
        return found->second;
    });
}

std::int64_t Expression::evaluate(std::int64_t context_tokens, std::int64_t new_tokens) const {
    return evaluate_with([&](const std::string & name) {
        if (name == "context_tokens") return context_tokens;
        if (name == "new_tokens") return new_tokens;
        throw std::invalid_argument("missing parameter: " + name);
    });
}

bool Expression::swaps_arguments() const {
    const auto & operation = std::get<Operation>(value_);
    return operation.arguments.size() == 2 && operations[static_cast<std::size_t>(operation.op)].canonical && operation.arguments[1] < operation.arguments[0];
}

std::strong_ordering Expression::operator<=>(const Expression & other) const {
    if (const auto order = value_.index() <=> other.value_.index(); order != 0) return order;
    if (const auto * constant = std::get_if<Integer>(&value_)) return *constant <=> std::get<Integer>(other.value_);
    if (const auto * name = std::get_if<std::string>(&value_)) return *name <=> std::get<std::string>(other.value_);

    const auto & left = std::get<Operation>(value_);
    const auto & right = std::get<Operation>(other.value_);
    const auto order = expression_op_names[static_cast<std::size_t>(left.op)] <=> expression_op_names[static_cast<std::size_t>(right.op)];
    if (order != 0) return order;
    const auto left_swap = swaps_arguments();
    const auto right_swap = other.swaps_arguments();
    for (std::size_t i = 0; i < std::min(left.arguments.size(), right.arguments.size()); ++i) {
        const auto comparison = left.arguments[left_swap ? 1 - i : i] <=> right.arguments[right_swap ? 1 - i : i];
        if (comparison != 0) return comparison;
    }
    return left.arguments.size() <=> right.arguments.size();
}

bool Expression::operator==(const Expression & other) const { return (*this <=> other) == 0; }

Expression Expression::substitute(const std::map<std::string, Expression> & expressions) const {
    if (const auto * name = std::get_if<std::string>(&value_)) {
        const auto found = expressions.find(*name);
        return found == expressions.end() ? *this : found->second;
    }

    if (const auto * operation = std::get_if<Operation>(&value_)) {
        std::vector<Expression> arguments;
        for (const auto & argument : operation->arguments) arguments.push_back(argument.substitute(expressions));
        return make(operation->op, std::move(arguments));
    }
    return *this;
}

bool Expression::parameterized() const {
    if (std::holds_alternative<std::string>(value_)) return true;

    if (const auto * operation = std::get_if<Operation>(&value_)) {
        for (const auto & argument : operation->arguments) {
            if (argument.parameterized()) return true;
        }
    }

    return false;
}

} // namespace prologue
