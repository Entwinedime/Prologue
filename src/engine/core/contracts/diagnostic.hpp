#pragma once

#include <expected>
#include <string>
#include <string_view>
#include <stdexcept>
#include <utility>

namespace prologue {

enum class ErrorCode { invalid_json, limit, invalid_value, invalid_reference, overflow, conflict, io, internal,
                       unsupported_abi, unsupported_version, ambiguous_template, unauthorized_rebinding, cycle,
                       unproven_template };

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
        case ErrorCode::unsupported_abi: return "unsupported_abi";
        case ErrorCode::unsupported_version: return "unsupported_version";
        case ErrorCode::ambiguous_template: return "ambiguous_template";
        case ErrorCode::unauthorized_rebinding: return "unauthorized_rebinding";
        case ErrorCode::cycle: return "cycle";
        case ErrorCode::unproven_template: return "unproven_template";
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
