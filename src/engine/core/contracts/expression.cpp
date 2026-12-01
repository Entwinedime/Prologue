#include "core/contracts/checked_duration.hpp"

#include "core/contracts/expression.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <ranges>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace prologue {

struct ExpressionOperator {
    using Reduce = Result<std::int64_t> (*)(std::int64_t, std::int64_t);

    std::string_view name;
    Reduce reduce;
    bool binary = false;
    bool canonical = false;
    std::optional<std::int64_t> identity{};
    std::optional<std::int64_t> right_identity{};
};

namespace {

using Integer = std::int64_t;

Result<Integer> add(Integer left, Integer right) {
    return checked_add(left, right, "/expression/add");
}

Result<Integer> multiply(Integer left, Integer right) {
    return checked_mul(left, right, "/expression/mul");
}

constexpr std::array operations{
    ExpressionOperator{ .name = "add", .reduce = add, .canonical = true, .identity = 0 },
    ExpressionOperator{ .name = "mul", .reduce = multiply, .canonical = true, .identity = 1 },
    ExpressionOperator{ .name = "floor_div", .reduce = checked_floor_div, .binary = true, .right_identity = 1 },
    ExpressionOperator{ .name = "mod", .reduce = checked_mod, .binary = true },
    ExpressionOperator{ "min", [](Integer a, Integer b) -> Result<Integer> { return std::min(a, b); } },
    ExpressionOperator{ "max", [](Integer a, Integer b) -> Result<Integer> { return std::max(a, b); } },
    ExpressionOperator{ .name = "eq", .reduce = [](Integer a, Integer b) -> Result<Integer> { return a == b; },
                        .binary = true, .canonical = true },
    ExpressionOperator{ .name = "lt", .reduce = [](Integer a, Integer b) -> Result<Integer> { return a < b; }, .binary = true },
    ExpressionOperator{ .name = "le", .reduce = [](Integer a, Integer b) -> Result<Integer> { return a <= b; }, .binary = true },
    ExpressionOperator{ "and", [](Integer a, Integer b) -> Result<Integer> { return a != 0 && b != 0; } },
    ExpressionOperator{ "or", [](Integer a, Integer b) -> Result<Integer> { return a != 0 || b != 0; } },
};

} // namespace

Result<Expression> Expression::parse(const StructuredValue & value) {
    Expression result;
    if (const auto * integer = std::get_if<Integer>(&value.value)) result.value_ = *integer;
    else if (const auto * text = std::get_if<std::string>(&value.value)) result.value_ = *text;
    else {
        const auto * array = std::get_if<StructuredValue::Array>(&value.value);
        if (!array || array->empty())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "expression requires int64, string or a nonempty operator array"});
        const auto * name = std::get_if<std::string>(&array->front().value);
        if (!name) return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/0", "expression operator requires a name"});
        const auto definition = std::ranges::find(operations, *name, &ExpressionOperator::name);
        if (definition == operations.end())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/0", "unknown expression operator: " + *name});

        const auto count = array->size() - 1;
        if (count == 0 || (definition->binary && count != 2))
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "invalid expression arity"});
        std::vector<Expression> arguments;
        arguments.reserve(count);
        for (std::size_t index = 1; index < array->size(); ++index) {
            auto argument = parse((*array)[index]);
            if (!argument) return std::unexpected(std::move(argument.error()));
            arguments.push_back(*std::move(argument));
        }
        return make_operation(*definition, std::move(arguments));
    }
    return result;
}

Expression Expression::literal(std::int64_t value) {
    Expression result;
    result.value_ = value;
    return result;
}

Expression Expression::parameter(std::string name) {
    Expression result;
    result.value_ = std::move(name);
    return result;
}

Expression Expression::conjunction(std::vector<Expression> arguments) {
    if (arguments.empty()) return literal(1);
    const auto definition = std::ranges::find(operations, "and", &ExpressionOperator::name);
    return make_operation(*definition, std::move(arguments));
}
Expression Expression::make_operation(const ExpressionOperator & definition, std::vector<Expression> arguments) {
    if (definition.identity) {

        // Removing other values, such as a zero multiplier, could hide an earlier overflow or division failure.
        std::erase_if(arguments, [&](const auto & argument) {
            const auto * constant = std::get_if<Integer>(&argument.value_);
            return constant && *constant == *definition.identity;
        });
        if (arguments.empty()) {
            Expression result;
            result.value_ = *definition.identity;
            return result;
        }
    }
    if (definition.right_identity) {
        const auto * right = std::get_if<Integer>(&arguments[1].value_);
        if (right && *right == *definition.right_identity) return std::move(arguments.front());
    }
    if (arguments.size() == 1) return std::move(arguments.front());

    // Longer arithmetic folds retain their order because intermediate results can overflow.
    if (definition.canonical && arguments.size() == 2 && arguments[1].compare(arguments[0]) < 0)
        std::swap(arguments[0], arguments[1]);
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

Result<Integer> Expression::evaluate_checked(const Parameters & parameters) const {
    if (const auto * constant = std::get_if<Integer>(&value_)) return *constant;
    if (const auto * parameter = std::get_if<std::string>(&value_)) {
        const auto found = parameters.find(*parameter);
        if (found == parameters.end())
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "missing parameter: " + *parameter});
        return found->second;
    }

    const auto & operation = std::get<Operation>(value_);
    if (operation.definition->name == "and")
        return evaluate_conjuncts(parameters).transform([](GuardTruth result) -> Integer { return result == GuardTruth::True; });
    auto result = operation.arguments.front().evaluate_checked(parameters);
    for (std::size_t index = 1; result && index < operation.arguments.size(); ++index) {
        // Logical operators still evaluate both operands.
        const auto next = operation.arguments[index].evaluate_checked(parameters);
        if (!next) return std::unexpected(next.error());
        result = operation.definition->reduce(*result, *next);
    }
    return result;
}

void join_guard(Result<GuardTruth> & result, Result<GuardTruth> next) {
    const auto key = [](const Diagnostic & error) {
        return std::tuple<std::string_view, std::string_view, std::string_view>(
            error_name(error.code()), error.pointer(), error.detail());
    };
    if (!next) {
        if (result || key(next.error()) < key(result.error())) result = std::move(next);
    } else if (result && *next > *result) result = *next;
}

Result<GuardTruth> Expression::evaluate_conjuncts(const Parameters & parameters,
                                                const std::set<std::string> & unavailable) const {
    if (const auto * operation = std::get_if<Operation>(&value_); operation && operation->definition->name == "and") {
        Result<GuardTruth> result = GuardTruth::True;
        for (const auto & clause : operation->arguments)
            join_guard(result, clause.evaluate_conjuncts(parameters, unavailable));
        return result;
    }
    if (!unavailable.empty()) {
        bool suspended = false;
        for (const auto & name : variables()) {
            if (parameters.contains(name)) continue;
            if (!unavailable.contains(name)) return invalid_value("missing parameter: " + name);
            suspended = true;
        }
        if (suspended) return GuardTruth::Suspended;
    }
    return evaluate_checked(parameters).transform([](Integer value) {
        return value ? GuardTruth::True : GuardTruth::False;
    });
}

std::set<Integer> Expression::literals() const {
    if (const auto * value = std::get_if<Integer>(&value_)) return {*value};
    std::set<Integer> result;
    if (const auto * operation = std::get_if<Operation>(&value_))
        for (const auto & argument : operation->arguments) result.merge(argument.literals());
    return result;
}

bool Expression::index_threshold_predicate(std::string_view index) const {
    const auto scalar = [&](const Expression & expression) {
        const auto * name = std::get_if<std::string>(&expression.value_);
        return name ? *name == index : std::holds_alternative<Integer>(expression.value_);
    };
    const auto * operation = std::get_if<Operation>(&value_);
    if (!operation) return scalar(*this);
    const auto name = operation->definition->name;
    if (name == "and" || name == "or")
        return std::ranges::all_of(operation->arguments, [&](const Expression & argument) {
            return argument.index_threshold_predicate(index);
        });
    return (name == "lt" || name == "le" || name == "eq") && std::ranges::all_of(operation->arguments, scalar);
}

bool Expression::never_true() const {
    const auto * operation = std::get_if<Operation>(&value_);
    if (!operation) return false;
    return operation->definition->name == "lt" &&
        std::holds_alternative<std::string>(operation->arguments.front().value_) &&
        operation->arguments[0] == operation->arguments[1];
}

StructuredValue Expression::document() const {
    if (const auto * constant = std::get_if<std::int64_t>(&value_)) return StructuredValue{*constant};
    if (const auto * parameter = std::get_if<std::string>(&value_)) return StructuredValue{*parameter};

    const auto & operation = std::get<Operation>(value_);
    StructuredValue::Array result{StructuredValue{std::string(operation.definition->name)}};
    for (const auto & argument : operation.arguments) result.push_back(argument.document());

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

bool Expression::operator==(const Expression & other) const {
    return compare(other) == 0;
}

std::strong_ordering Expression::compare(const Expression & other) const {
    // The wire order ranks operations, variables and literals, the reverse of the variant's indices.
    if (value_.index() != other.value_.index()) return other.value_.index() <=> value_.index();
    if (const auto * number = std::get_if<Integer>(&value_)) return *number <=> std::get<Integer>(other.value_);
    if (const auto * name = std::get_if<std::string>(&value_)) return *name <=> std::get<std::string>(other.value_);

    const auto & left = std::get<Operation>(value_);
    const auto & right = std::get<Operation>(other.value_);
    if (const auto order = left.definition->name <=> right.definition->name; order != 0) return order;
    for (std::size_t index = 0; index < std::min(left.arguments.size(), right.arguments.size()); ++index) {
        const auto order = left.arguments[index].compare(right.arguments[index]);
        if (order != 0) return order;
    }
    return left.arguments.size() <=> right.arguments.size();
}

} // namespace prologue
