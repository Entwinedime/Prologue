#pragma once

#include <nlohmann/json_fwd.hpp>

#include "adapters/sglang/serving.hpp"

namespace prologue::sglang {

ServingTask read_serving_task(TemplateSelections & selections, const nlohmann::json & task, const nlohmann::json & timing);

} // namespace prologue::sglang
