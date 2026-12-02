#include "core/serving/controller/control_peer.hpp"

#include <arpa/inet.h>
#include <bit>
#include <cerrno>
#include <ctime>
#include <span>
#include <system_error>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace prologue {
namespace {

Result<sockaddr_un> address(const std::filesystem::path & path) {
    const auto parent = path.parent_path().empty() ? std::filesystem::path(".") : path.parent_path();
    struct stat directory{};
    if (::lstat(parent.c_str(), &directory) < 0) return std::unexpected(socket_error("inspect control directory"));
    if (!S_ISDIR(directory.st_mode) || (directory.st_mode & 07777) != 0700 || directory.st_uid != ::geteuid())
        return std::unexpected(Diagnostic{ErrorCode::unauthorized_peer, "", "control socket requires a private owner-only directory"});
    sockaddr_un result{};
    const auto & name = path.native();
    if (name.empty() || name.size() >= sizeof(result.sun_path) || name.find('\0') != std::string::npos)
        return invalid_value("invalid Unix socket path");
    result.sun_family = AF_UNIX;
    std::copy(name.begin(), name.end(), result.sun_path);
    return result;
}

Result<void> verify_peer(int fd) {
    struct ucred credentials{};
    socklen_t size = sizeof(credentials);
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &credentials, &size) < 0)
        return std::unexpected(socket_error("read control peer credentials"));
    if (size != sizeof(credentials) || credentials.uid != ::geteuid())
        return std::unexpected(Diagnostic{ErrorCode::unauthorized_peer, "", "control peer UID differs from effective UID"});
    return {};
}

std::int64_t monotonic_ms() noexcept {
    timespec now{};
    ::clock_gettime(CLOCK_MONOTONIC, &now);
    return static_cast<std::int64_t>(now.tv_sec) * 1000 + now.tv_nsec / 1'000'000;
}

// Preserve object-size information at the fortified receive call.
[[gnu::always_inline]] inline Result<bool> fill(int fd, std::span<char> data, std::size_t & cursor) {
    while (cursor < data.size()) {
        const auto unread = data.subspan(cursor);
        const auto count = ::recv(fd, unread.data(), unread.size(), 0);
        if (count > 0) cursor += static_cast<std::size_t>(count);
        else if (count == 0) return std::unexpected(Diagnostic{ErrorCode::io, "", "control connection closed"});
        else if (errno == EAGAIN || errno == EWOULDBLOCK) return false;
        else if (errno != EINTR) return std::unexpected(socket_error("read control frame"));
    }
    return true;
}

} // namespace

Diagnostic socket_error(std::string_view operation, int error) {
    return {ErrorCode::io, "", std::string(operation) + ": " + std::generic_category().message(error)};
}

UniqueFd::~UniqueFd() { if (fd_ >= 0) ::close(fd_); }
UniqueFd & UniqueFd::operator=(UniqueFd && other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) ::close(fd_);
        fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
}

Result<UniqueFd> FramedUdsPeer::listen(const std::filesystem::path & path) {
    const auto target = address(path);
    if (!target) return std::unexpected(target.error());
    UniqueFd listener(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (listener.get() < 0) return std::unexpected(socket_error("open control listener"));
    if (::bind(listener.get(), std::bit_cast<const sockaddr *>(&*target), sizeof(*target)) < 0)
        return std::unexpected(socket_error("bind control listener"));
    if (::listen(listener.get(), 64) < 0) {
        const auto failure = socket_error("listen on control socket");
        ::unlink(path.c_str());
        return std::unexpected(failure);
    }
    return listener;
}

Result<FramedUdsPeer> FramedUdsPeer::connect(const std::filesystem::path & path, int cancel_fd) {
    const auto target = address(path);
    if (!target) return std::unexpected(target.error());
    UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    if (fd.get() < 0) return std::unexpected(socket_error("open control connection"));
    const auto deadline = monotonic_ms() + 5000;
    while (::connect(fd.get(), std::bit_cast<const sockaddr *>(&*target), sizeof(*target)) < 0) {
        const auto error = errno;
        if (error == EISCONN) break;
        if (error != EINTR && error != EAGAIN && error != EINPROGRESS && error != EALREADY)
            return std::unexpected(socket_error("connect control socket"));
        const auto remaining = deadline - monotonic_ms();
        if (remaining <= 0) return std::unexpected(Diagnostic{ErrorCode::control_timeout, "", "control connect timed out"});
        if (error == EINTR) continue;
        if (auto ready = wait_socket(fd.get(), POLLOUT, cancel_fd, static_cast<int>(remaining)); !ready)
            return std::unexpected(ready.error());
        int pending = 0;
        socklen_t size = sizeof(pending);
        if (::getsockopt(fd.get(), SOL_SOCKET, SO_ERROR, &pending, &size) < 0)
            return std::unexpected(socket_error("read control connect status"));
        if (pending) return std::unexpected(socket_error("connect control socket", pending));
        if (error != EAGAIN) break;
        // A full Unix listen backlog requires a new connect attempt.
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (auto verified = verify_peer(fd.get()); !verified) return std::unexpected(verified.error());
    return FramedUdsPeer(std::move(fd));
}

Result<FramedUdsPeer> FramedUdsPeer::accept(int listener) {
    UniqueFd fd(::accept4(listener, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
    if (fd.get() < 0) return std::unexpected(socket_error("accept control connection"));
    if (auto verified = verify_peer(fd.get()); !verified) return std::unexpected(verified.error());
    return FramedUdsPeer(std::move(fd));
}

Result<std::array<FramedUdsPeer, 2>> FramedUdsPeer::pair() {
    std::array<int, 2> fds{};
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, fds.data()) < 0)
        return std::unexpected(socket_error("open control socketpair"));
    return std::array{FramedUdsPeer(UniqueFd(fds[0])), FramedUdsPeer(UniqueFd(fds[1]))};
}

Result<std::optional<StructuredValue>> FramedUdsPeer::read(std::int64_t * root_request_id) {
    if (root_request_id) *root_request_id = 0;
    if (input_.empty()) {
        auto prefix = prefix_;
        const auto got = fill(fd(), prefix, prefix_read_);
        if (!got) return std::unexpected(got.error());
        if (!*got) {
            prefix_ = prefix;
            return std::nullopt;
        }
        const auto size = ntohl(std::bit_cast<std::uint32_t>(prefix));
        if (!size || size > limit_)
            return std::unexpected(Diagnostic{ErrorCode::frame_too_large, "", "invalid control frame length"});
        input_.resize(size);
    }
    const auto got = fill(fd(), input_, input_read_);
    if (!got) return std::unexpected(got.error());
    if (!*got) return std::nullopt;
    auto document = JsonDocument::parse(input_, root_request_id);
    input_.clear();
    prefix_read_ = input_read_ = 0;
    if (!document) return std::unexpected(document.error());
    return root_view(*document);
}

Result<void> FramedUdsPeer::queue(std::string_view payload) {
    if (payload.empty() || payload.size() > limit_)
        return std::unexpected(Diagnostic{ErrorCode::frame_too_large, "", "invalid control frame length"});
    constexpr auto queue_limit = 2 * (kMaxFrameCeilingBytes + sizeof(std::uint32_t));
    if (payload.size() + sizeof(std::uint32_t) > queue_limit - (output_.size() - output_sent_))
        return std::unexpected(Diagnostic{ErrorCode::limit, "", "control output queue is full"});
    if (output_sent_ && output_.size() + payload.size() + sizeof(std::uint32_t) > queue_limit) {
        output_.erase(0, output_sent_);
        output_sent_ = 0;
    }
    const auto prefix = htonl(static_cast<std::uint32_t>(payload.size()));
    const auto prefix_bytes = std::bit_cast<std::array<char, sizeof(prefix)>>(prefix);
    output_.append(prefix_bytes.data(), prefix_bytes.size());
    output_.append(payload);
    return {};
}

Result<void> FramedUdsPeer::write() {
    while (output_sent_ < output_.size()) {
        const auto count = ::send(fd(), output_.data() + output_sent_, output_.size() - output_sent_, MSG_NOSIGNAL);
        if (count > 0) {
            output_sent_ += static_cast<std::size_t>(count);
            sent_bytes_ += static_cast<std::uint64_t>(count);
        } else if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return {};
        else if (count == 0 || errno != EINTR) return std::unexpected(socket_error("write control frame"));
    }
    output_.clear();
    output_sent_ = 0;
    return {};
}

Result<void> wait_socket(int fd, short events, int cancel_fd, int timeout_ms) {
    timeout_ms = std::max(0, timeout_ms);
    const auto deadline = monotonic_ms() + timeout_ms;
    std::array descriptors{pollfd{fd, events, 0}, pollfd{cancel_fd, POLLIN, 0}};
    for (;;) {
        const auto remaining = std::clamp<std::int64_t>(deadline - monotonic_ms(), 0, timeout_ms);
        const auto status = ::poll(descriptors.data(), descriptors.size(), static_cast<int>(remaining));
        if (status < 0 && errno == EINTR) continue;
        if (status < 0) return std::unexpected(socket_error("poll control connection"));
        if (descriptors[1].revents) return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
        if (!status) return std::unexpected(Diagnostic{ErrorCode::control_timeout, "", "control exchange timed out"});
        return {};
    }
}

Result<StructuredValue> FramedUdsPeer::exchange(const StructuredValue & turn, int cancel_fd, int timeout_ms) {
    const auto payload = wire_json(turn);
    if (!payload) return std::unexpected(payload.error());
    if (auto queued = queue(*payload); !queued) return std::unexpected(queued.error());
    const auto deadline = monotonic_ms() + timeout_ms;
    const auto remaining = [&] { return static_cast<int>(std::max<std::int64_t>(0, deadline - monotonic_ms())); };
    while (writing()) {
        if (auto ready = wait_socket(fd(), POLLOUT, cancel_fd, remaining()); !ready) return std::unexpected(ready.error());
        if (auto written = write(); !written) return std::unexpected(written.error());
    }
    for (;;) {
        if (auto ready = wait_socket(fd(), POLLIN, cancel_fd, remaining()); !ready) return std::unexpected(ready.error());
        auto message = read();
        if (!message) return std::unexpected(message.error());
        if (*message) return *std::move(*message);
    }
}

} // namespace prologue
