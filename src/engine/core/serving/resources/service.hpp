#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>

#include <variant>
#include <vector>

#include "core/serving/resources/changes.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/slot_pool.hpp"

namespace prologue {

struct DeclareResources {
    std::set<std::string> fields;
    std::size_t slots;
    PageReuse reuse;
};
struct DeclareSlots {
    std::string field;
    std::size_t capacity;
};
struct AvailableSlots {
    std::string field;
};
struct ReserveSlot {
    std::string field;
};
struct BindSlot {
    std::string field;
    std::size_t request;
    std::size_t slot;
};
struct ReleaseSlot {
    std::string field;
    std::size_t slot;
};
struct FreeSlotsQuery {};
enum class CapacityQuery : std::uint8_t { Slots, Pages, EvictableTokens, ProtectedTokens };
struct MatchPrefix {
    std::vector<std::int64_t> tokens;
};
struct InsertPrefix {
    std::vector<std::int64_t> tokens;
    std::vector<std::size_t> pages;
};
struct LockPrefix {
    std::size_t node;
    bool acquire;
};
struct EvictPrefix {
    std::int64_t tokens;
};
struct BindPrefix {
    std::size_t request;
    std::size_t node;
    std::int64_t tokens;
};
struct AllocateSlots {
    std::vector<KvDemand> demands;
    std::vector<BindPrefix> prefixes;
    bool slots_only;
};
struct ReleaseRequest {
    std::size_t request;
};
struct ReleasePages {
    std::vector<std::size_t> pages;
};

using ResourceRequest = std::variant<DeclareResources, DeclareSlots, AvailableSlots, ReserveSlot, BindSlot, ReleaseSlot, FreeSlotsQuery, CapacityQuery,
                                     MatchPrefix, InsertPrefix, LockPrefix, EvictPrefix, BindPrefix, AllocateSlots, ReleaseRequest, ReleasePages>;

struct MatchedPrefix {
    PrefixMatch match;
    std::vector<std::size_t> pages;
};
struct AllocatedMember {
    std::size_t slot;
    std::vector<std::size_t> new_pages;
    std::vector<std::int64_t> indices;
};
struct AllocatedSlots {
    std::vector<AllocatedMember> members;
    std::optional<PageOrdering> ordering;
    bool slots_only;
};
using ResourceReply = std::variant<std::monostate, std::size_t, std::int64_t, bool, std::vector<std::size_t>, MatchedPrefix, PrefixInsertion,
                                   std::vector<std::vector<std::size_t>>, AllocatedSlots>;

// Native control requests ownership changes; graph execution receives the returned physical pages.
class ResourceService {
public:
    explicit ResourceService(KvPool & pool);
    ResourceReply apply(const ResourceRequest & request);
    ResourceChanges take_changes();
    std::size_t free_pages() const;
    std::size_t slot(const std::string & field, std::size_t request) const;
    const std::set<std::string> & request_fields() const;

private:
    KvPool & pool_;
    ResourceChanges changes_;
    std::set<std::string> request_fields_;
    std::map<std::string, SlotPool> fields_;
};

} // namespace prologue
