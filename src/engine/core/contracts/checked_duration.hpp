#pragma once

#include <cstdint>
#include <limits>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

inline std::int64_t checked_add(std::int64_t left, std::int64_t right, std::string_view pointer) {
    std::int64_t result;
    if (__builtin_add_overflow(left, right, &result))
        throw DiagnosticError({ErrorCode::overflow, std::string(pointer), "addition exceeds int64"});
    return result;
}

inline std::int64_t checked_mul(std::int64_t left, std::int64_t right, std::string_view pointer) {
    std::int64_t result;
    if (__builtin_mul_overflow(left, right, &result))
        throw DiagnosticError({ErrorCode::overflow, std::string(pointer), "multiplication exceeds int64"});
    return result;
}

inline std::int64_t require_repeat(std::int64_t count) {
    if (count < 1) throw DiagnosticError({ErrorCode::invalid_value, "/repeat_count", "repeat_count must be positive"});
    return count;
}

inline std::int64_t repeated_duration(std::int64_t count, std::int64_t unit_ns) {
    require_repeat(count);
    if (unit_ns < 0) throw DiagnosticError({ErrorCode::invalid_value, "/work_ns", "work duration must be nonnegative"});
    return checked_mul(count, unit_ns, "/work_ns");
}

} // namespace prologue
