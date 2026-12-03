#pragma once

#include <cerrno>
#include <cstddef>
#include <utility>

#include <unistd.h>

namespace prologue::ascend {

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
            const int saved = errno;
            ::close(fd_);
            errno = saved;
        }
        fd_ = fd;
    }

private:
    int fd_;
};

inline ssize_t write_retry(int fd, const char * data, std::size_t size) noexcept {
    ssize_t written;
    do {
        written = ::write(fd, data, size);
    } while (written < 0 && errno == EINTR);
    return written;
}

} // namespace prologue::ascend
