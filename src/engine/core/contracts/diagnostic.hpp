#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <stdexcept>
#include <utility>

namespace prologue {

enum class ErrorCode { invalid_json, limit, invalid_value, invalid_reference, overflow, conflict, io, internal };

constexpr std::string_view error_name(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::invalid_json: return "invalid_json";
        case ErrorCode::limit: return "limit";
        case ErrorCode::invalid_value: return "invalid_value";
        case ErrorCode::invalid_reference: return "invalid_reference";
        case ErrorCode::overflow: return "overflow";
        case ErrorCode::conflict: return "conflict";
        case ErrorCode::io: return "io";
        case ErrorCode::internal: return "internal";
    }
    return "internal";
}

struct Diagnostic {
    ErrorCode code;
    std::string pointer;
    std::string detail;
};

class DiagnosticError : public std::invalid_argument {
public:
    explicit DiagnosticError(Diagnostic diagnostic)
        : std::invalid_argument(diagnostic.detail), diagnostic_(std::move(diagnostic)) {}

    const Diagnostic & diagnostic() const noexcept { return diagnostic_; }

private:
    Diagnostic diagnostic_;
};

template<class T>
using Result = std::expected<T, Diagnostic>;

} // namespace prologue
