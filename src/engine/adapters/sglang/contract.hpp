#pragma once

#include <optional>
#include <string_view>

#include "core/contracts/json.hpp"

namespace prologue { class TemplateLibrary; struct SelectionGap; }

namespace prologue::sglang {

enum class PayloadRule { uniform, split, expert, p2p };

std::string_view contract_bytes();
const StructuredValue & contract();
[[nodiscard]] Result<StructuredValue> validate_contract(std::string_view bytes);
[[nodiscard]] Result<void> require_action(std::string_view name);
[[nodiscard]] Result<std::variant<TemplateLibrary, SelectionGap>> read_library(const StructuredValue & document);
const StructuredValue & contract_identity();
std::optional<PayloadRule> payload_rule(std::string_view operation);

} // namespace prologue::sglang
