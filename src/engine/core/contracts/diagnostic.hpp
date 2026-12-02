#pragma once

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace prologue {

enum class ErrorCode { invalid_json, limit, invalid_value, invalid_reference, overflow, conflict, io, internal,
                       unsupported_abi, unsupported_version, ambiguous_template, unauthorized_rebinding, cycle,
                       unproven_template, integer_overflow, frame_too_large, allowance_exhausted,
                       unauthorized_peer, stale_generation, timeline_stalled, control_reset_failed,
                       control_teardown_failed, control_timeout, unmodeled, outside_sample_ranges,
                       cancelled, template_gap };

constexpr std::string_view error_name(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::invalid_json: return "invalid_json";
        case ErrorCode::limit: return "limit";
        case ErrorCode::invalid_value: return "invalid_value";
        case ErrorCode::integer_overflow: return "integer_overflow";
        case ErrorCode::frame_too_large: return "frame_too_large";
        case ErrorCode::allowance_exhausted: return "allowance_exhausted";
        case ErrorCode::unauthorized_peer: return "unauthorized_peer";
        case ErrorCode::stale_generation: return "stale_generation";
        case ErrorCode::timeline_stalled: return "timeline_stalled";
        case ErrorCode::control_reset_failed: return "control_reset_failed";
        case ErrorCode::control_teardown_failed: return "control_teardown_failed";
        case ErrorCode::control_timeout: return "control_timeout";
        case ErrorCode::unmodeled: return "unmodeled";
        case ErrorCode::outside_sample_ranges: return "outside_sample_ranges";
        case ErrorCode::cancelled: return "cancelled";
        case ErrorCode::template_gap: return "template_gap";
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

class Diagnostic {
public:
    Diagnostic(ErrorCode code, std::string pointer, std::string detail);
    ~Diagnostic();
    Diagnostic(const Diagnostic & other);
    Diagnostic & operator=(const Diagnostic & other);
    Diagnostic(Diagnostic && other) noexcept;
    Diagnostic & operator=(Diagnostic && other) noexcept;

    [[nodiscard]] ErrorCode code() const noexcept;
    [[nodiscard]] const std::string & pointer() const noexcept;
    [[nodiscard]] const std::string & detail() const noexcept;

private:
    struct Payload;
    std::unique_ptr<const Payload> payload_;
};

template<class... Visitors>
struct Overloaded : Visitors... {
    using Visitors::operator()...;
};

template<class T>
using Result = std::expected<T, Diagnostic>;

static_assert(sizeof(Diagnostic) == sizeof(void *));
static_assert(sizeof(Result<std::int64_t>) <= 16);

inline std::unexpected<Diagnostic> invalid_value(std::string detail, std::string pointer = {}) {
    return std::unexpected(Diagnostic{ErrorCode::invalid_value, std::move(pointer), std::move(detail)});
}

} // namespace prologue
