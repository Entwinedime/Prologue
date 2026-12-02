#pragma once

#include <cstdint>
#include <limits>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

// Addition, multiplication and division report overflow under the Stage 1–2 contract.
// Subtraction reports integer_overflow under the Stage 3 PollMargins contract.

[[nodiscard]] inline Result<std::int64_t> checked_add(std::int64_t left, std::int64_t right, std::string_view pointer) {
    std::int64_t result{};
    if (__builtin_add_overflow(left, right, &result))
        return std::unexpected(Diagnostic{ErrorCode::overflow, std::string(pointer), "addition exceeds int64"});
    return result;
}

[[nodiscard]] inline Result<std::int64_t> checked_sub(std::int64_t left, std::int64_t right, std::string_view pointer = {}) {
    std::int64_t result{};
    if (__builtin_sub_overflow(left, right, &result))
        return std::unexpected(Diagnostic{ErrorCode::integer_overflow, std::string(pointer), "subtraction exceeds int64"});
    return result;
}

[[nodiscard]] inline Result<std::int64_t> checked_mul(std::int64_t left, std::int64_t right, std::string_view pointer) {
    std::int64_t result{};
    if (__builtin_mul_overflow(left, right, &result))
        return std::unexpected(Diagnostic{ErrorCode::overflow, std::string(pointer), "multiplication exceeds int64"});
    return result;
}

[[nodiscard]] inline Result<void> check_divisor(std::int64_t numerator, std::int64_t denominator) {
    if (denominator == 0)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/expression/divisor", "division by zero"});
    if (numerator == std::numeric_limits<std::int64_t>::min() && denominator == -1)
        return std::unexpected(Diagnostic{ErrorCode::overflow, "/expression/divisor", "signed division exceeds int64"});
    return {};
}

[[nodiscard]] inline Result<std::int64_t> checked_floor_div(std::int64_t numerator, std::int64_t denominator) {
    if (auto valid = check_divisor(numerator, denominator); !valid) return std::unexpected(std::move(valid.error()));
    const auto quotient = numerator / denominator;
    return quotient - (numerator % denominator != 0 && (numerator < 0) != (denominator < 0));
}

[[nodiscard]] inline Result<std::int64_t> checked_mod(std::int64_t numerator, std::int64_t denominator) {
    if (auto valid = check_divisor(numerator, denominator); !valid) return std::unexpected(std::move(valid.error()));
    const auto remainder = numerator % denominator;
    return remainder != 0 && (remainder < 0) != (denominator < 0) ? remainder + denominator : remainder;
}

class PositiveRepeat {
public:
    constexpr PositiveRepeat() noexcept = default;
    [[nodiscard]] static Result<PositiveRepeat> make(std::int64_t count = 1) {
        if (count < 1)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/repeat_count", "repeat_count must be positive"});
        return PositiveRepeat(count);
    }

    constexpr std::int64_t value() const noexcept { return count_; }
    bool operator==(const PositiveRepeat &) const = default;

private:
    explicit constexpr PositiveRepeat(std::int64_t count) noexcept : count_(count) {}
    std::int64_t count_ = 1;
};

[[nodiscard]] inline Result<std::int64_t> require_repeat(std::int64_t count) {
    return PositiveRepeat::make(count).transform(&PositiveRepeat::value);
}

[[nodiscard]] inline Result<std::int64_t> repeated_duration(PositiveRepeat count, std::int64_t unit_ns) {
    if (unit_ns < 0)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/work_ns", "work duration must be nonnegative"});
    return checked_mul(count.value(), unit_ns, "/work_ns");
}

[[nodiscard]] inline Result<std::int64_t> repeated_duration(std::int64_t count, std::int64_t unit_ns) {
    return PositiveRepeat::make(count).and_then([unit_ns](PositiveRepeat repeat) { return repeated_duration(repeat, unit_ns); });
}

} // namespace prologue
