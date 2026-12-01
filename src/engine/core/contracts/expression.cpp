#include "core/contracts/checked_duration.hpp"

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

    std::string_view name;
    Reduce reduce;
    bool binary = false;
    bool canonical = false;
    std::optional<std::int64_t> identity{};
    std::optional<std::int64_t> right_identity{};
};

namespace {

using Integer = std::int64_t;

bool expression_less(const StructuredValue & left, const StructuredValue & right) {
    const auto rank = [](const StructuredValue & value) {
        if (std::holds_alternative<StructuredValue::Array>(value.value)) return 0;
        if (std::holds_alternative<std::string>(value.value)) return 1;
        return 2;
    };
    if (rank(left) != rank(right)) return rank(left) < rank(right);
    if (const auto * array = std::get_if<StructuredValue::Array>(&left.value))
        return std::ranges::lexicographical_compare(*array, std::get<StructuredValue::Array>(right.value), expression_less);
    if (const auto * text = std::get_if<std::string>(&left.value))
        return *text < std::get<std::string>(right.value);
    return std::get<Integer>(left.value) < std::get<Integer>(right.value);
}

std::int64_t add(std::int64_t left, std::int64_t right) {
    return checked_add(left, right, "/expression/add");
}

std::int64_t multiply(std::int64_t left, std::int64_t right) {
    return checked_mul(left, right, "/expression/mul");
}

std::int64_t floor_divide(std::int64_t numerator, std::int64_t denominator) {
    if (denominator == 0)
        throw DiagnosticError({ErrorCode::invalid_value, "/expression/divisor", "division by zero"});
    if (numerator == std::numeric_limits<std::int64_t>::min() && denominator == -1)
        throw DiagnosticError({ErrorCode::overflow, "/expression/divisor", "signed division exceeds int64"});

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
    ExpressionOperator{ .name = "add", .reduce = add, .canonical = true, .identity = 0 },
    ExpressionOperator{ .name = "mul", .reduce = multiply, .canonical = true, .identity = 1 },
    ExpressionOperator{ .name = "floor_div", .reduce = floor_divide, .binary = true, .right_identity = 1 },
    ExpressionOperator{ .name = "mod", .reduce = modulo, .binary = true },
    ExpressionOperator{ "min", [](Integer a, Integer b) -> Integer { return std::min(a, b); } },
    ExpressionOperator{ "max", [](Integer a, Integer b) -> Integer { return std::max(a, b); } },
    ExpressionOperator{ .name = "eq", .reduce = [](Integer a, Integer b) -> Integer { return a == b; },
                        .binary = true, .canonical = true },
    ExpressionOperator{ .name = "lt", .reduce = [](Integer a, Integer b) -> Integer { return a < b; }, .binary = true },
    ExpressionOperator{ .name = "le", .reduce = [](Integer a, Integer b) -> Integer { return a <= b; }, .binary = true },
    ExpressionOperator{ "and", [](Integer a, Integer b) -> Integer { return a != 0 && b != 0; } },
    ExpressionOperator{ "or", [](Integer a, Integer b) -> Integer { return a != 0 || b != 0; } },
};

} // namespace

Parameters read_parameters(const StructuredValue & source) {
    const auto * object = std::get_if<StructuredValue::SortedObject>(&source.value);
    if (!object) throw DiagnosticError({ErrorCode::invalid_value, "", "parameters must be an object"});
    Parameters result;
    for (const auto & [name, value] : *object) {
        const auto * number = std::get_if<Integer>(&value.value);
        if (!number) throw DiagnosticError({ErrorCode::invalid_value, "", "parameter requires int64: " + name});
        result.emplace(name, *number);
    }
    return result;
}

Expression Expression::read(const StructuredValue & value) {
    Expression result;
    if (const auto * integer = std::get_if<Integer>(&value.value)) result.value_ = *integer;
    else if (const auto * text = std::get_if<std::string>(&value.value)) result.value_ = *text;
    else {
        const auto * array = std::get_if<StructuredValue::Array>(&value.value);
        if (!array || array->empty())
            throw DiagnosticError({ErrorCode::invalid_value, "", "expression requires int64, string or a nonempty operator array"});
        const auto * name = std::get_if<std::string>(&array->front().value);
        if (!name) throw DiagnosticError({ErrorCode::invalid_value, "/0", "expression operator requires a name"});
        const auto definition = std::ranges::find(operations, *name, &ExpressionOperator::name);
        if (definition == operations.end())
            throw DiagnosticError({ErrorCode::invalid_value, "/0", "unknown expression operator: " + *name});

        const auto count = array->size() - 1;
        if (count == 0 || (definition->binary && count != 2))
            throw DiagnosticError({ErrorCode::invalid_value, "", "invalid expression arity"});
        std::vector<Expression> arguments;
        arguments.reserve(count);
        for (std::size_t index = 1; index < array->size(); ++index) arguments.push_back(read((*array)[index]));
        return make_operation(*definition, std::move(arguments));
    }
    return result;
}

Expression Expression::make_operation(const ExpressionOperator & definition, std::vector<Expression> arguments) {
    if (definition.identity) {

        // Removing other values, such as a zero multiplier, could hide an earlier overflow or division failure.
        std::erase_if(arguments, [&](const auto & argument) {
            const auto * constant = std::get_if<Integer>(&argument.value_);
            return constant && *constant == *definition.identity;
        });
        if (arguments.empty()) return read(StructuredValue{*definition.identity});
    }
    if (definition.right_identity) {
        const auto * right = std::get_if<Integer>(&arguments[1].value_);
        if (right && *right == *definition.right_identity) return std::move(arguments.front());
    }
    if (arguments.size() == 1) return std::move(arguments.front());

    Expression result;
    result.value_ = Operation{ &definition, std::move(arguments) };
    return result;
}

std::set<std::string> Expression::variables() const {
    if (const auto * name = std::get_if<std::string>(&value_)) return { *name };

    std::set<std::string> result;
    if (const auto * operation = std::get_if<Operation>(&value_)) {
        for (const auto & argument : operation->arguments) result.merge(argument.variables());
    }
    return result;
}

std::int64_t Expression::evaluate(const Parameters & parameters) const {
    if (const auto * constant = std::get_if<std::int64_t>(&value_)) return *constant;

    if (const auto * parameter = std::get_if<std::string>(&value_)) {
        const auto found = parameters.find(*parameter);
        if (found == parameters.end()) throw std::invalid_argument("missing parameter: " + *parameter);

        return found->second;
    }

    const auto & operation = std::get<Operation>(value_);
    auto result = operation.arguments.front().evaluate(parameters);

    for (std::size_t index = 1; index < operation.arguments.size(); ++index) {

        // Every operand is checked, including the right side of a logical operation.
        const auto next = operation.arguments[index].evaluate(parameters);
        result = operation.definition->reduce(result, next);
    }

    return result;
}

StructuredValue Expression::document() const {
    if (const auto * constant = std::get_if<std::int64_t>(&value_)) return StructuredValue{*constant};
    if (const auto * parameter = std::get_if<std::string>(&value_)) return StructuredValue{*parameter};

    const auto & operation = std::get<Operation>(value_);
    StructuredValue::Array result{StructuredValue{std::string(operation.definition->name)}};
    for (const auto & argument : operation.arguments) result.push_back(argument.document());

    // Binary commutation preserves checked arithmetic; reordering longer sums/products can change overflow.
    if (operation.arguments.size() == 2 && operation.definition->canonical && expression_less(result[2], result[1]))
        std::swap(result[1], result[2]);

    return StructuredValue{std::move(result)};
}

StructuredValue Expression::document(const std::map<std::string, Expression> & arguments) const {
    return arguments.empty() ? document() : substitute(arguments).document();
}

Expression Expression::substitute(const std::map<std::string, Expression> & expressions) const {
    if (const auto * name = std::get_if<std::string>(&value_)) {
        const auto found = expressions.find(*name);
        return found == expressions.end() ? *this : found->second;
    }

    if (const auto * operation = std::get_if<Operation>(&value_)) {
        std::vector<Expression> arguments;
        for (const auto & argument : operation->arguments) arguments.push_back(argument.substitute(expressions));
        return make_operation(*operation->definition, std::move(arguments));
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
