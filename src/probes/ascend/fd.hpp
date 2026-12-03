#pragma once

#include <cerrno>
#include <cstddef>
#include <string_view>
#include <utility>

#include <unistd.h>

namespace prologue::ascend {

struct PreserveErrno {
    const int value = errno;
    ~PreserveErrno() { errno = value; }
};

class UniqueFd {
public:
    explicit UniqueFd(int fd = -1) noexcept : fd_(fd) {}
    ~UniqueFd() { reset(); }
    UniqueFd(const UniqueFd &) = delete;
    UniqueFd & operator=(const UniqueFd &) = delete;
    UniqueFd(UniqueFd && other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    UniqueFd & operator=(UniqueFd && other) noexcept {
        reset(std::exchange(other.fd_, -1));
        return *this;
    }
    int get() const noexcept { return fd_; }
    void reset(int fd = -1) noexcept {
        if (fd_ >= 0) {
            // Linux releases the descriptor even when close reports EINTR.
            const PreserveErrno preserve;
            ::close(fd_);
        }
        fd_ = fd;
    }

private:
    int fd_;
};

inline ssize_t write_retry(int fd, const char * data, std::size_t size) noexcept {
    ssize_t written;
    do { written = ::write(fd, data, size); } while (written < 0 && errno == EINTR);
    return written;
}

inline bool write_all(int fd, std::string_view data) noexcept {
    while (!data.empty()) {
        const auto written = write_retry(fd, data.data(), data.size());
        if (written <= 0) return false;
        data.remove_prefix(static_cast<std::size_t>(written));
    }
    return true;
}

} // namespace prologue::ascend
