#include "core/contracts/serving.hpp"

namespace prologue {

Result<ServingSettings> ServingSettings::make(std::int64_t requests, std::int64_t tokens,
                                               std::int64_t page, std::int64_t prefill) {
    if (requests <= 0 || page <= 0 || tokens < page || prefill <= 0)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "",
            "serving needs positive request/prefill capacity and at least one KV page"});
    return ServingSettings(requests, tokens, page, prefill);
}

} // namespace prologue
