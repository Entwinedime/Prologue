#pragma once

#include <nlohmann/json_fwd.hpp>

#include "adapters/sglang/serving.hpp"
#include "adapters/sglang/workers.hpp"

namespace prologue::sglang {

ServingTask read_serving_task(TemplateSelections & selections, const nlohmann::json & task, const nlohmann::json & timing);

WorkerPlacement read_worker_placement(const TemplateLibrary & library, const nlohmann::json & environment);

} // namespace prologue::sglang
