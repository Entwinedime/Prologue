#include "core/contracts/serving.hpp"

#include <algorithm>
#include <limits>
#include <set>

namespace prologue {

Result<std::vector<Request>> read_requests(const StructuredValue & source, std::string pointer) {
    const auto rows = JsonCursor(source, pointer).as<StructuredValue::Array>();
    if (!rows) return std::unexpected(rows.error());
    if ((**rows).empty()) return invalid_value("serving needs a nonempty request array", pointer);
    std::vector<Request> requests;
    requests.reserve((**rows).size());
    std::set<std::string> identities;
    for (std::size_t index = 0; index < (**rows).size(); ++index) {
        const JsonCursor row((**rows)[index], append_json_pointer(pointer, std::to_string(index)));
        const auto fields = row.as<StructuredValue::SortedObject>();
        if (!fields) return std::unexpected(fields.error());
        if (auto closed = require_fields(**fields, {"id", "arrival_ns", "prompt_tokens", "output_tokens", "prefix_id"},
                                         row.pointer()); !closed) return std::unexpected(std::move(closed.error()));
        auto id = row.read<std::string>("id");
        if (!id) return std::unexpected(std::move(id.error()));
        const auto id_pointer = append_json_pointer(row.pointer(), "id");
        if (id->empty()) return invalid_value("request ID must be nonempty", id_pointer);
        if (!identities.insert(*id).second)
            return std::unexpected(Diagnostic{ErrorCode::conflict, id_pointer, "duplicate request ID"});
        const auto arrival = row.read<std::int64_t>("arrival_ns");
        if (!arrival) return std::unexpected(arrival.error());
        if (*arrival < 0) return invalid_value("arrival must be nonnegative", append_json_pointer(row.pointer(), "arrival_ns"));
        const auto prompt = row.read<std::int64_t>("prompt_tokens");
        if (!prompt) return std::unexpected(prompt.error());
        if (*prompt <= 0) return invalid_value("token length must be positive", append_json_pointer(row.pointer(), "prompt_tokens"));
        const auto output = row.read<std::int64_t>("output_tokens");
        if (!output) return std::unexpected(output.error());
        const auto output_pointer = append_json_pointer(row.pointer(), "output_tokens");
        if (*output <= 0) return invalid_value("token length must be positive", output_pointer);
        if (*output - 1 > std::numeric_limits<std::int64_t>::max() - *prompt)
            return std::unexpected(Diagnostic{ErrorCode::integer_overflow, output_pointer, "request token length exceeds int64"});
        Request request{*std::move(id), *arrival, *prompt, *output};
        if (row.value().contains("prefix_id")) {
            auto prefix = row.read<std::string>("prefix_id");
            if (!prefix) return std::unexpected(std::move(prefix.error()));
            request.prefix_id = *std::move(prefix);
        }
        requests.push_back(std::move(request));
    }
    std::ranges::stable_sort(requests, {}, &Request::arrival_ns);
    return requests;
}

Result<std::vector<Request>> read_requests(const std::filesystem::path & path) {
    const auto document = JsonDocument::read(path);
    if (!document) return std::unexpected(document.error());
    return read_requests(root_view(*document), "");
}

Result<ServingSettings> ServingSettings::make(std::int64_t requests, std::int64_t tokens,
                                               std::int64_t page, std::int64_t prefill) {
    if (requests <= 0 || page <= 0 || tokens < page || prefill <= 0)
        return std::unexpected(Diagnostic{ErrorCode::invalid_value, "",
            "serving needs positive request/prefill capacity and at least one KV page"});
    if (requests > max_dense_pool_units)
        return std::unexpected(Diagnostic{ErrorCode::limit, "/max_running_requests", "request slot capacity exceeds dense pool limit"});
    if (tokens / page > max_dense_pool_units)
        return std::unexpected(Diagnostic{ErrorCode::limit, "/max_total_tokens", "KV page capacity exceeds dense pool limit"});
    return ServingSettings(requests, tokens, page, prefill);
}

} // namespace prologue
