#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "core/serving/resources/changes.hpp"

namespace prologue {

struct StructuredValue;

struct KvPageRange;

// Observers receive the committed resource changes and resolved physical bindings.
class ResourceObserver {
public:
    virtual ~ResourceObserver() = default;
    virtual void applied(std::string_view group, const StructuredValue & operation, const StructuredValue & result, const ResourceChanges & changes,
                         std::int64_t time_ns) = 0;
    virtual void bound(std::size_t invocation, std::string_view pool, std::string_view request, std::optional<std::size_t> slot, std::int64_t begin,
                       std::span<const KvPageRange> ranges) = 0;
    virtual void state_bound(std::size_t invocation, std::string_view pool, std::string_view field, std::string_view request, std::size_t slot) = 0;
};

} // namespace prologue
