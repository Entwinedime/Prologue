#include "core/graph/state.hpp"

#include <limits>
#include <stdexcept>
#include <utility>

namespace prologue {

StateAccess state_access(std::string_view name) {
    if (name == "read") return StateAccess::Read;
    if (name == "write") return StateAccess::Write;
    throw std::invalid_argument("unknown state access: " + std::string(name));
}

std::string_view state_access_name(StateAccess access) { return access == StateAccess::Read ? "read" : "write"; }

std::vector<TokenRegion> TokenRangeRule::evaluate(std::span<const BatchMember> members) const {
    std::vector<TokenRegion> regions;
    regions.reserve(members.size());
    for (const auto & member : members) {
        TokenRegion region{ member.id, begin.evaluate(member.context_tokens, member.new_tokens), end.evaluate(member.context_tokens, member.new_tokens) };
        if (region.begin < 0 || region.end < region.begin)
            throw std::invalid_argument("token range produces an invalid request region");
        regions.push_back(std::move(region));
    }
    return regions;
}

std::vector<PackedSlice> RowPacking::bind(std::span<const BatchMember> members, const Parameters & parameters, std::span<const std::int64_t> shape) const {
    if (shape.empty() || shape.front() < 0) throw std::invalid_argument("packed rows require a leading tensor dimension");
    const auto regions = range.evaluate(members);
    if (!std::cmp_equal(regions.size(), member_count.evaluate(parameters)))
        throw std::invalid_argument("packed row count differs from the number of admitted members");
    const auto width = row_extent.evaluate(parameters);
    if (width < 0) throw std::invalid_argument("packed source row extent is negative");

    std::vector<PackedSlice> slices;
    slices.reserve(regions.size());
    std::int64_t offset = 0;
    for (const auto & region : regions) {
        if (region.end > width)
            throw std::invalid_argument("packed source exceeds " + table + " row for " + region.request + ": "
                                        + std::to_string(region.end) + " > " + std::to_string(width));
        const auto length = region.end - region.begin;
        if (length > shape.front() - offset) throw std::invalid_argument("packed rows exceed the output extent");
        slices.push_back({ region.request, region.begin, region.end, offset, offset + length });
        offset += length;
    }
    if (offset != shape.front()) throw std::invalid_argument("packed rows do not fill the output extent");
    return slices;
}

void KvSlice::validate() const {
    if (token_bytes <= 0 || begin < 0 || begin >= end || end > token_bytes)
        throw std::invalid_argument("KV slice must be a nonempty byte range within one token");
}

std::vector<std::pair<std::int64_t, std::int64_t>> KvSlice::ranges(std::int64_t token_begin, std::int64_t token_end) const {
    if (token_begin < 0 || token_begin > token_end || token_end > std::numeric_limits<std::int64_t>::max() / token_bytes)
        throw std::invalid_argument("KV token range exceeds the byte address space");
    if (token_begin == token_end) return {};

    // Full-token accesses remain one interval; only partial payloads need per-token slices.
    if (begin == 0 && end == token_bytes)
        return {
            { token_begin * token_bytes, token_end * token_bytes }
        };
    std::vector<std::pair<std::int64_t, std::int64_t>> result;
    result.reserve(static_cast<std::size_t>(token_end - token_begin));
    for (auto token = token_begin; token < token_end; ++token) result.emplace_back(token * token_bytes + begin, token * token_bytes + end);
    return result;
}

} // namespace prologue
