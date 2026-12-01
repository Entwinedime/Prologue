#include "core/contracts/diagnostic.hpp"

namespace prologue {

struct Diagnostic::Payload {
    ErrorCode code;
    std::string pointer;
    std::string detail;
};

Diagnostic::Diagnostic(ErrorCode code, std::string pointer, std::string detail)
    : payload_(std::make_unique<const Payload>(code, std::move(pointer), std::move(detail))) {}
Diagnostic::~Diagnostic() = default;
Diagnostic::Diagnostic(const Diagnostic & other)
    : payload_(other.payload_ ? std::make_unique<const Payload>(*other.payload_) : nullptr) {}
Diagnostic & Diagnostic::operator=(const Diagnostic & other) {
    if (this != &other) *this = Diagnostic(other);
    return *this;
}
Diagnostic::Diagnostic(Diagnostic && other) noexcept = default;
Diagnostic & Diagnostic::operator=(Diagnostic && other) noexcept = default;

ErrorCode Diagnostic::code() const noexcept { return payload_ ? payload_->code : ErrorCode::internal; }

namespace {
const std::string & empty_text() noexcept {
    static const std::string empty;
    return empty;
}
}

const std::string & Diagnostic::pointer() const noexcept { return payload_ ? payload_->pointer : empty_text(); }
const std::string & Diagnostic::detail() const noexcept { return payload_ ? payload_->detail : empty_text(); }

} // namespace prologue
