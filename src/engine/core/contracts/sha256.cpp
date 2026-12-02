#include "core/contracts/sha256.hpp"

#include <bit>
#include <cstring>
#include <fstream>

#if defined(__linux__) && defined(__aarch64__)
#include <arm_neon.h>
#include <asm/hwcap.h>
#include <sys/auxv.h>
#endif

namespace prologue {
namespace {

constexpr std::array<std::uint32_t, 64> round_constants{
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

#if defined(__linux__) && defined(__aarch64__)
[[gnu::target("+crypto")]]
void compress_arm(std::array<std::uint32_t, 8> & state, const std::array<std::uint8_t, 64> & block) noexcept {
    std::array<uint32x4_t, 4> schedule{};
    for (std::size_t lane = 0; lane < 4; ++lane) {
        auto bytes = vld1q_u8(block.data() + 16 * lane);
        if constexpr (std::endian::native == std::endian::little) bytes = vrev32q_u8(bytes);
        schedule[lane] = vreinterpretq_u32_u8(bytes);
    }
    const auto first = vld1q_u32(state.data());
    const auto second = vld1q_u32(state.data() + 4);
    auto abcd = first;
    auto efgh = second;
    for (std::size_t group = 0; group < 16; ++group) {
        const auto lane = group % 4;
        const auto round = vaddq_u32(schedule[lane], vld1q_u32(round_constants.data() + 4 * group));
        const auto next_abcd = vsha256hq_u32(abcd, efgh, round);
        efgh = vsha256h2q_u32(efgh, abcd, round);
        abcd = next_abcd;
        if (group < 12) {
            const auto next = vsha256su0q_u32(schedule[lane], schedule[(lane + 1) % 4]);
            schedule[lane] = vsha256su1q_u32(next, schedule[(lane + 2) % 4], schedule[(lane + 3) % 4]);
        }
    }
    vst1q_u32(state.data(), vaddq_u32(first, abcd));
    vst1q_u32(state.data() + 4, vaddq_u32(second, efgh));
}
#endif

} // namespace

void Sha256::compress() noexcept {
#if defined(__linux__) && defined(__aarch64__)
    static const bool has_sha2 = (::getauxval(AT_HWCAP) & HWCAP_SHA2) != 0;
    if (has_sha2) {
        compress_arm(state_, block_);
        used_ = 0;
        return;
    }
#endif
    std::array<std::uint32_t, 64> words{};
    for (std::size_t i = 0; i < 16; ++i) {
        for (std::size_t j = 0; j < 4; ++j) words[i] = (words[i] << 8) | block_[4 * i + j];
    }
    for (std::size_t i = 16; i < words.size(); ++i) {
        const auto x = words[i - 15];
        const auto y = words[i - 2];
        const auto low = std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3);
        const auto high = std::rotr(y, 17) ^ std::rotr(y, 19) ^ (y >> 10);
        words[i] = words[i - 16] + low + words[i - 7] + high;
    }
    auto [a, b, c, d, e, f, g, h] = state_;
    for (std::size_t i = 0; i < words.size(); ++i) {
        const auto upper = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const auto lower = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const auto first = h + upper + ((e & f) ^ (~e & g)) + round_constants[i] + words[i];
        const auto second = lower + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + first;
        d = c;
        c = b;
        b = a;
        a = first + second;
    }
    const std::array next{a, b, c, d, e, f, g, h};
    for (std::size_t i = 0; i < next.size(); ++i) state_[i] += next[i];
    used_ = 0;
}

Result<void> Sha256::update(std::string_view bytes) {
    if (finalized_) return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "SHA-256 already finalized"});
    if (bytes.size() > max_bytes - size_)
        return std::unexpected(Diagnostic{ErrorCode::overflow, "", "SHA-256 bit length exceeds uint64"});
    size_ += bytes.size();
    while (bytes.size() >= block_.size() - used_) {
        const auto count = block_.size() - used_;
        std::memcpy(block_.data() + used_, bytes.data(), count);
        bytes.remove_prefix(count);
        compress();
    }
    if (!bytes.empty()) std::memcpy(block_.data() + used_, bytes.data(), bytes.size());
    used_ += bytes.size();
    return {};
}

Result<Sha256::Digest> Sha256::finalize() {
    if (finalized_) return std::unexpected(Diagnostic{ErrorCode::invalid_value, "", "SHA-256 already finalized"});
    finalized_ = true;
    block_[used_++] = 0x80;
    if (used_ > 56) {
        while (used_ < block_.size()) block_[used_++] = 0;
        compress();
    }
    while (used_ < 56) block_[used_++] = 0;
    const auto bits = size_ * 8;
    for (unsigned shift = 64; shift > 0; shift -= 8)
        block_[used_++] = static_cast<std::uint8_t>(bits >> (shift - 8));
    compress();

    Digest digest{};
    for (std::size_t i = 0; i < digest.size(); ++i)
        digest[i] = static_cast<std::uint8_t>(state_[i / 4] >> (24 - 8 * (i % 4)));
    return digest;
}

Result<std::string> sha256(std::string_view bytes) {
    Sha256 hash;
    if (auto updated = hash.update(bytes); !updated) return std::unexpected(std::move(updated.error()));
    return hash.finalize().transform(sha256_hex);
}

Result<std::string> sha256_file(const std::filesystem::path & path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot open " + path.string()});
    Sha256 hash;
    std::array<char, 16384> buffer;
    while (file.read(buffer.data(), buffer.size()) || file.gcount() != 0) {
        if (auto updated = hash.update({buffer.data(), static_cast<std::size_t>(file.gcount())}); !updated)
            return std::unexpected(std::move(updated.error()));
    }
    if (file.bad() || !file.eof()) return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot read " + path.string()});
    return hash.finalize().transform(sha256_hex);
}

std::string sha256_hex(const Sha256::Digest & digest) {
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    result.reserve(2 * digest.size());
    for (const auto byte : digest) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

} // namespace prologue
