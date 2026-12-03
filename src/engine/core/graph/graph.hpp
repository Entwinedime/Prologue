#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/graph/state.hpp"
#include "core/graph/types.hpp"

namespace prologue {

template <class Event> struct BoundaryPort {
    std::string name;
    Direction direction;
    PortUse use;
    Relation relation;
    Event event;
    std::optional<TensorObservation> tensor;
    std::optional<StreamWait<Event>> wait{};
    std::optional<Event> rendezvous{};
    std::string signal{};
};

template <class Access, class Event> struct BoundedAccess {
    Access value;
    Event start;
    Event finish;
};

using GraphPort = BoundaryPort<std::size_t>;
using GraphKvAccess = BoundedAccess<KvAccess, std::size_t>;
using GraphSlotAccess = BoundedAccess<SlotAccess, std::size_t>;

struct GraphScope {
    ScopeInfo info;
    std::vector<GraphPort> ports;
    std::vector<GraphKvAccess> kv_accesses{};
    std::optional<CommunicationGroup> communication{};
    std::vector<GraphSlotAccess> slot_accesses{};

    std::shared_ptr<const ScopeCostSpec> cost_spec{};

    const GraphPort & port(std::string_view name, Direction direction) const;
};

// Events are boundaries, not charged operations; dependencies can gate entry or completion.
struct GraphEvent {
    std::size_t scope;
    std::size_t resource;
};

struct GraphWork {
    std::size_t scope;
    std::size_t resource;
    WorkKind kind;
    std::size_t start;
    std::size_t finish;
    std::shared_ptr<const TensorCopy> copy{};
    std::vector<PrimitiveStepSpec> primitives{};
};

struct GraphEdge {
    std::size_t source;
    std::size_t target;
    Relation kind;

    auto operator<=>(const GraphEdge &) const = default;
};

class CoarseGraph {
public:
    void validate() const;

    // Parent scopes precede their children; shared boundaries belong to their common scope.
    std::size_t common_scope(std::size_t left, std::size_t right) const;
    bool contains(std::size_t scope, std::size_t descendant) const;

    std::shared_ptr<const CanonicalJson> environment;
    std::vector<Resource> resources;
    std::vector<GraphScope> scopes;
    std::vector<GraphEvent> events;
    std::vector<GraphWork> work;
    std::vector<GraphEdge> edges;
};

} // namespace prologue
