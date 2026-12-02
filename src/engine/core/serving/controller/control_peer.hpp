#pragma once

#include <array>
#include <cerrno>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core/contracts/json.hpp"

namespace prologue {

inline constexpr std::size_t kMinNegotiatedFrameBytes = 256;
inline constexpr std::size_t kMaxFrameCeilingBytes = 8'388'608;

class UniqueFd {
public:
    explicit UniqueFd(int fd = -1) noexcept : fd_(fd) {}
    ~UniqueFd();
    UniqueFd(UniqueFd && other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    UniqueFd & operator=(UniqueFd && other) noexcept;
    int get() const noexcept { return fd_; }

private:
    int fd_;
};

class FramedUdsPeer {
public:
    [[nodiscard]] static Result<FramedUdsPeer> connect(const std::filesystem::path & path, int cancel_fd = -1);
    [[nodiscard]] static Result<FramedUdsPeer> accept(int listener);
    [[nodiscard]] static Result<std::array<FramedUdsPeer, 2>> pair();
    [[nodiscard]] static Result<UniqueFd> listen(const std::filesystem::path & path);

    int fd() const noexcept { return fd_.get(); }
    bool writing() const noexcept { return !output_.empty(); }
    std::uint64_t sent_bytes() const noexcept { return sent_bytes_; }
    std::size_t queued_bytes() const noexcept { return output_.size() - output_sent_; }
    void set_limit(std::size_t limit) noexcept { limit_ = limit; }

    [[nodiscard]] Result<std::optional<StructuredValue>> read(std::int64_t * root_request_id = nullptr);
    [[nodiscard]] Result<void> queue(std::string_view payload);
    [[nodiscard]] Result<void> write();
    [[nodiscard]] Result<StructuredValue> exchange(const StructuredValue & turn, int cancel_fd, int timeout_ms);

private:
    explicit FramedUdsPeer(UniqueFd fd) : fd_(std::move(fd)) {}
    UniqueFd fd_;
    std::size_t limit_ = kMaxFrameCeilingBytes;
    std::array<char, 4> prefix_{};
    std::string input_;
    std::size_t prefix_read_ = 0;
    std::size_t input_read_ = 0;
    std::string output_;
    std::size_t output_sent_ = 0;
    std::uint64_t sent_bytes_ = 0;
};

[[nodiscard]] Result<void> wait_socket(int fd, short events, int cancel_fd, int timeout_ms);
Diagnostic socket_error(std::string_view operation, int error = errno);

} // namespace prologue
