#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "core/serving/controller/control_peer.hpp"

namespace prologue {

enum class WorkerProgress { ready, waiting, quiescent };

struct WorkerCall {
    std::int64_t rank;
    std::int64_t seq;
    std::string operation;
    StructuredValue args;
};

struct WorkerTurn {
    WorkerProgress progress;
    std::vector<WorkerCall> calls;
};

class WorkerProtocol {
public:
    [[nodiscard]] static Result<WorkerProtocol> connect(const std::filesystem::path & path, int cancel_fd = -1);
    [[nodiscard]] Result<void> hello(std::string job, int cancel_fd, const StructuredValue & roles);
    [[nodiscard]] Result<WorkerTurn> advance(bool waiting);
    void reply(const WorkerCall & call, StructuredValue value, std::string_view type = "value");
    void fail(const WorkerCall & call, const Diagnostic & diagnostic);
    [[nodiscard]] Result<void> reset();
    [[nodiscard]] Result<void> teardown(std::string_view reason);
    std::int64_t epoch() const noexcept { return epoch_; }

private:
    explicit WorkerProtocol(FramedUdsPeer peer) : peer_(std::move(peer)) {}
    [[nodiscard]] Result<StructuredValue> turn(StructuredValue command, int cancel_fd, int timeout_ms);
    [[nodiscard]] Result<StructuredValue> acknowledgement(StructuredValue command, int cancel_fd, int timeout_ms);
    FramedUdsPeer peer_;
    std::string job_;
    int cancel_fd_ = -1;
    std::int64_t epoch_ = 1;
    std::int64_t turn_ = 0;
    std::map<std::int64_t, std::int64_t> next_seq_;
    StructuredValue::Array replies_;
    bool settled_ = true;
    bool handshaked_ = false;
};

[[nodiscard]] Result<StructuredValue> resource_operation(const StructuredValue & value);

} // namespace prologue
