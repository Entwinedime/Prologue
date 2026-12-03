#pragma once

#include <nlohmann/json_fwd.hpp>

#include "adapters/sglang/workers.hpp"

namespace prologue::sglang {

WorkerPlacement read_worker_placement(const TemplateLibrary & library, const nlohmann::json & environment);

} // namespace prologue::sglang
