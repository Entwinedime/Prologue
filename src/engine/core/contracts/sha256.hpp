#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "core/contracts/diagnostic.hpp"

namespace prologue {

class Sha256 {
public:
    static constexpr auto max_bytes = UINT64_MAX / 8;
    using Digest = std::array<std::uint8_t, 32>;

    [[nodiscard]] Result<void> update(std::string_view bytes);
    [[nodiscard]] Result<Digest> finalize();

private:
    void compress() noexcept;

    std::array<std::uint32_t, 8> state_{
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };
    std::array<std::uint8_t, 64> block_{};
    std::uint64_t size_ = 0;
    std::size_t used_ = 0;
    bool finalized_ = false;
};

[[nodiscard]] Result<std::string> sha256(std::string_view bytes);
[[nodiscard]] Result<std::string> sha256_file(const std::filesystem::path & path);
std::string sha256_hex(const Sha256::Digest & digest);

} // namespace prologue
