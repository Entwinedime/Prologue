#pragma once

#include <stdexcept>
#include <type_traits>
#include <utility>

#include "core/contracts/diagnostic.hpp"
#include "core/contracts/json.hpp"

namespace prologue {

struct SelectionGap;

class DiagnosticError : public std::invalid_argument {
public:
    explicit DiagnosticError(Diagnostic diagnostic)
        : std::invalid_argument(diagnostic.detail()), diagnostic_(std::move(diagnostic)) {}

    const Diagnostic & diagnostic() const noexcept { return diagnostic_; }

private:
    Diagnostic diagnostic_;
};

class TemplateGap final : public std::invalid_argument {
public:
    explicit TemplateGap(StructuredValue details)
        : std::invalid_argument("template selection failed: " + wire_json(details).value()), details_(std::move(details)) {}
    const StructuredValue & details() const { return details_; }

private:
    StructuredValue details_;
};

template<class T>
T unwrap_or_throw(Result<T> result) {
    if (!result) throw DiagnosticError(std::move(result.error()));
    if constexpr (!std::is_void_v<T>) return *std::move(result);
}

template<class T, class Gap> requires std::is_same_v<Gap, SelectionGap>
T unwrap_selection_or_throw(Result<std::variant<T, Gap>> result) {
    if (!result) throw DiagnosticError(std::move(result.error()));
    if (auto * gap = std::get_if<Gap>(&*result)) throw TemplateGap(std::move(gap->details));
    return std::get<T>(*std::move(result));
}

} // namespace prologue
