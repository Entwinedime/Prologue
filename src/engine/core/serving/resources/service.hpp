#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>

#include "core/contracts/json.hpp"
#include "core/serving/resources/changes.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/slot_pool.hpp"

namespace prologue {

enum class ResourceRole { PoolOwner, Observer };

class ResourceService {
    struct Allocation {
        bool allocating;
        KvPool::AllocationPlan plan;
    };
    struct Declaration {
        std::set<std::string> fields;
        std::size_t slots;
        PageReuse reuse;
    };
public:
    explicit ResourceService(KvPool & pool);
    [[nodiscard]] Result<StructuredValue> call(const StructuredValue & message, const std::set<std::size_t> & delivered,
                                               ResourceRole role);
    struct Applied {
        StructuredValue result;
        ResourceChanges changes;
    };

    class Prepared {
    public:
        Prepared(Prepared &&) noexcept;
        ~Prepared();
        std::vector<Applied> commit();

    private:
        friend class ResourceService;
        explicit Prepared(ResourceService & owner);
        ResourceService * owner_;
        std::unique_ptr<KvPool> pool_;
        std::unique_ptr<ResourceService> staged_;
        std::vector<Applied> applied_;
        std::optional<Allocation> allocation_;
        std::optional<Declaration> declaration_;
    };

    [[nodiscard]] Result<Prepared> prepare(std::span<const StructuredValue * const> operations,
        const std::set<std::size_t> & delivered);
    [[nodiscard]] Result<KvAllocation> allocate(std::span<const KvDemand> demands, const std::set<std::size_t> & delivered);
    [[nodiscard]] Result<void> release_pages(std::span<const PageReturn> pages, const std::set<std::size_t> & delivered);
    ResourceChanges take_changes();
    std::size_t free_pages() const;
    bool request_field(const std::string & field) const { return request_fields_.contains(field); }
    [[nodiscard]] Result<SlotLease> slot(const std::string & field, std::size_t request) const;

private:
    [[nodiscard]] Result<Allocation> read_allocation(const JsonCursor & row, bool allocating,
        const std::set<std::size_t> & delivered) const;
    [[nodiscard]] Result<Declaration> read_declaration(const JsonCursor & row) const;
    StructuredValue apply(Allocation allocation);
    StructuredValue apply(Declaration declaration);
    [[nodiscard]] Result<StructuredValue> state_slots(const JsonCursor & row, const std::set<std::size_t> & delivered, ResourceRole role);
    [[nodiscard]] Result<StructuredValue> prefix(const JsonCursor & row, const std::set<std::size_t> & delivered);
    KvPool & pool_;
    ResourceChanges changes_;
    std::set<std::string> request_fields_;
    std::map<std::string, SlotPool> fields_;
    std::map<std::string, std::map<std::size_t, SlotLease>> issued_slots_;
    std::map<std::size_t, EvictionGrant> pending_evictions_;
};

} // namespace prologue
