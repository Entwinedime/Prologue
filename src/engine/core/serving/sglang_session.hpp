#pragma once

#include <cstddef>
#include <map>

#include <nlohmann/json.hpp>

#include "core/templates/library.hpp"

namespace prologue {

class ControlPeer;
class ExecutionObserver;
class ResourceObserver;
class ControlObserver;
class ServiceCosts;
class TemplateSelections;

} // namespace prologue

namespace prologue::sglang {

nlohmann::json serve(TemplateSelections & selections, const nlohmann::json & task,
                     const nlohmann::json & timing, ServiceCosts & costs, ControlPeer & peer,
                     ExecutionObserver * execution = nullptr,
                     ResourceObserver * resources = nullptr, ControlObserver * control = nullptr);

} // namespace prologue::sglang
