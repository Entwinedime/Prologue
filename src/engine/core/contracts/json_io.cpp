#include "core/contracts/json_io.hpp"

#include <array>
#include <atomic>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>
#include <openssl/sha.h>
#include <unistd.h>

namespace prologue {

nlohmann::json read_json(const std::filesystem::path & path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot read input: " + path.string());
    input.exceptions(std::ios::badbit);
    return nlohmann::json::parse(input);
}

std::string sha256(std::string_view bytes) {
    std::array<unsigned char, SHA256_DIGEST_LENGTH> digest;
    if (!SHA256(reinterpret_cast<const unsigned char *>(bytes.data()), bytes.size(), digest.data()))
        throw std::runtime_error("cannot compute SHA-256");

    constexpr std::string_view hex = "0123456789abcdef";
    std::string key;
    key.reserve(2 * digest.size());
    for (const auto byte : digest) {
        key += hex[byte >> 4];
        key += hex[byte & 15];
    }
    return key;
}

Publication::Publication(std::filesystem::path destination) : destination_(std::move(destination)) {
    if (!destination_.parent_path().empty()) std::filesystem::create_directories(destination_.parent_path());
    static std::atomic<unsigned long> sequence{};

    // Exclusive creation also handles temporary files left by a previous process with the same PID.
    do {
        temporary_ = destination_.string() + ".tmp." + std::to_string(getpid()) + "." + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed));
        stream_.open(temporary_, std::ios::out | std::ios::noreplace);
    } while (!stream_ && errno == EEXIST);
    stream_.exceptions(std::ios::badbit | std::ios::failbit);
}

Publication::~Publication() {
    std::error_code ignored;
    std::filesystem::remove(temporary_, ignored);
}

void Publication::append(const nlohmann::json & record) { stream_ << record << '\n'; }

void Publication::write(const nlohmann::json & last) {
    append(last);
    stream_.close();

    // A same-directory hard link publishes the closed file without replacing a prior destination.
    std::filesystem::create_hard_link(temporary_, destination_);
}

} // namespace prologue
