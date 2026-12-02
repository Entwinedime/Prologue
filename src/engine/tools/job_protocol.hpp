#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <variant>

#include "core/contracts/json.hpp"
#include "core/serving/execution_inputs.hpp"

namespace prologue {

struct ExpandJob {
    std::filesystem::path structure, action, output;
    std::uint64_t storage_bytes;
};

struct SimulateJob {
    std::filesystem::path task, structure, broker, performance, measured;
    std::filesystem::path result, trace, execution_inputs, gaps;
    InputBasis basis;
    std::uint64_t storage_bytes;
    std::int64_t max_same_ns_events;
    bool scan_gaps;
    bool poll_margins;
};

struct HelloRequest {
    std::string nonce;
    std::size_t max_frame;
};

struct RunRequest {
    std::string id;
    std::variant<ExpandJob, SimulateJob> input;
};

struct CancelRequest { std::string id; };
struct ShutdownRequest {};

using ManagementOperation = std::variant<HelloRequest, RunRequest, CancelRequest, ShutdownRequest>;

[[nodiscard]] std::optional<std::int64_t> request_id(const StructuredValue & frame);
[[nodiscard]] Result<ManagementOperation> parse_management(const StructuredValue & frame);
[[nodiscard]] std::string management_response(std::int64_t id, Result<StructuredValue> result, std::size_t limit);

} // namespace prologue
