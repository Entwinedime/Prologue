#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/contracts/expression.hpp"

namespace prologue {

enum class StateAccess : std::uint8_t { Read, Write };
StateAccess state_access(std::string_view name);
std::string_view state_access_name(StateAccess access);

struct TokenRegion {
    std::string request;
    std::int64_t begin;
    std::int64_t end;

    bool operator==(const TokenRegion &) const = default;
};

struct BatchMember {
    std::string id;
    std::int64_t context_tokens = 0;
    std::int64_t new_tokens = 0;

    bool operator==(const BatchMember &) const = default;
};

// Each member supplies logical token positions; physical pages remain owned by the resource service.
struct TokenRangeRule {
    Expression begin;
    Expression end;

    std::vector<TokenRegion> evaluate(std::span<const BatchMember> members) const;
    auto operator<=>(const TokenRangeRule &) const = default;
};

struct PackedSlice {
    std::string request;
    std::int64_t source_begin;
    std::int64_t source_end;
    std::int64_t target_begin;
    std::int64_t target_end;

    bool operator==(const PackedSlice &) const = default;
};

// Each member contributes a slice of its own table row to the output's leading dimension.
struct RowPacking {
    std::string table;
    Expression member_count;
    Expression row_extent;
    TokenRangeRule range;

    std::vector<PackedSlice> bind(std::span<const BatchMember> members, const Parameters & parameters, std::span<const std::int64_t> shape) const;
    auto operator<=>(const RowPacking &) const = default;
};

// The caller owns the table and destination; each child sees one admitted row and produces one slice.
struct RowCall {
    std::size_t member;
    std::string parent_port;
    std::string source_port;
    std::string destination_port;
    auto operator<=>(const RowCall &) const = default;
};

// A token's K/V payload is one logical row; transfers may populate only part of it.
struct KvSlice {
    std::int64_t token_bytes;
    std::int64_t begin;
    std::int64_t end;

    void validate() const;
    std::vector<std::pair<std::int64_t, std::int64_t>> ranges(std::int64_t token_begin, std::int64_t token_end) const;
    auto operator<=>(const KvSlice &) const = default;
};

struct KvAccess {
    std::string pool;
    std::int64_t layer;
    StateAccess access;
    KvSlice slice;
    std::vector<TokenRegion> regions;
    std::optional<TokenRangeRule> rule;
};

// Logical request fields resolve through their declared resource pool, with independent physical lifetimes.
struct SlotAccess {
    std::string pool;
    std::string field;
    StateAccess access;
    std::string members;
    std::vector<std::string> requests;

    // Replicas of one request-scoped publication may write concurrently; different publications remain ordered.
    std::string publication;
};

} // namespace prologue
