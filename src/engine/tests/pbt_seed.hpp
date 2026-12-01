#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>

namespace prologue::test {

inline std::uint64_t pbt_seed(std::uint64_t fallback) {
    const auto * setting = std::getenv("PROLOGUE_PBT_SEED");
    if (!setting) return fallback;
    std::string_view value(setting);
    const bool hex = value.starts_with("0x") || value.starts_with("0X");
    if (hex) value.remove_prefix(2);
    std::uint64_t seed{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), seed, hex ? 16 : 10);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size())
        throw std::runtime_error("PROLOGUE_PBT_SEED must be a decimal or hexadecimal uint64");
    return seed;
}

inline void check(bool condition, std::string_view law) {
    if (!condition) throw std::runtime_error(std::string(law));
}

template<class Exercise>
void seeded_cases(std::uint64_t default_seed, std::size_t count, std::string_view suite, Exercise exercise) {
    const auto seed = pbt_seed(default_seed);
    std::mt19937_64 random(seed);
    for (std::size_t index = 0; index < count; ++index) {
        try {
            exercise(index, random);
        } catch (const std::exception & failure) {
            throw std::runtime_error("(seed=" + std::to_string(seed) + ", case_index=" + std::to_string(index)
                + ", law=" + std::string(suite) + " / " + failure.what() + ")");
        }
    }
}

} // namespace prologue::test
