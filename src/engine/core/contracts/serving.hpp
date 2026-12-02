#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/expression.hpp"

namespace prologue {

inline constexpr std::int64_t max_dense_pool_units = 16'777'216;

// Native policy reserves zero for unset timestamps; all virtual clock APIs share this origin.
inline constexpr std::int64_t control_clock_epoch_ns = 1'000'000'000;

struct Request {
    std::string id;
    std::int64_t arrival_ns;
    std::int64_t prompt_tokens;
    std::int64_t output_tokens;
    std::optional<std::string> prefix_id{};
};

[[nodiscard]] Result<std::vector<Request>> read_requests(const StructuredValue & source, std::string pointer = "/workload");
[[nodiscard]] Result<std::vector<Request>> read_requests(const std::filesystem::path & path);

struct ServingSettings {
    [[nodiscard]] static Result<ServingSettings> make(std::int64_t request_capacity, std::int64_t token_capacity,
                                        std::int64_t page_tokens, std::int64_t prefill_tokens);

    std::int64_t max_running_requests;
    std::int64_t max_total_tokens;
    std::int64_t page_size;
    std::int64_t max_prefill_tokens;

private:
    ServingSettings(std::int64_t requests, std::int64_t tokens, std::int64_t page, std::int64_t prefill)
        : max_running_requests(requests), max_total_tokens(tokens), page_size(page), max_prefill_tokens(prefill) {}
};

// Group-local sequences remain unique when independent controllers share one executor.
struct TaskIdentity {
    std::string group;
    std::size_t sequence;

    auto operator<=>(const TaskIdentity &) const = default;
};

} // namespace prologue
