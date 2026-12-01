#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/json.hpp"

#include "core/graph/state.hpp"
#include "core/graph/types.hpp"

namespace prologue {

struct GraphPort {
    std::string name;
    Direction direction;
    PortUse use;
    Relation relation;
    std::size_t event;
    std::optional<TensorObservation> tensor;
    std::optional<StreamWait<std::size_t>> wait{};
    std::optional<std::size_t> rendezvous{};
    std::string signal{};
};

struct GraphKvAccess {
    KvAccess value;
    std::size_t start;
    std::size_t finish;
};

struct GraphSlotAccess {
    SlotAccess value;
    std::size_t start;
    std::size_t finish;
};

struct GraphScope {
    ScopeInfo info;
    std::vector<GraphPort> ports;
    std::vector<GraphKvAccess> kv_accesses{};
    std::optional<CommunicationGroup> communication{};
    std::vector<GraphSlotAccess> slot_accesses{};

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
    std::int64_t repeat_count = 1;
};

struct GraphEdge {
    std::size_t source;
    std::size_t target;
    Relation kind;

    auto operator<=>(const GraphEdge &) const = default;
};

struct EventBinding {
    std::size_t event_slot;
    std::size_t event_id;
};

struct ActionLayout {
    StructuredValue identity;
    std::vector<EventBinding> event_bindings;
};

struct HostTail {
    StructuredValue identity;
    std::size_t event;
};

class CoarseGraph {
public:
    std::size_t packed_row_owner(std::size_t scope, const RowCall & row) const;
    static CoarseGraph read(const StructuredValue & source);
    StructuredValue document(bool include_environment = true) const;
    void write(std::ostream & output, const StructuredValue * evidence = nullptr) const;
    ActionLayout action_layout(std::span<const std::size_t> action_roots = {}) const;
    std::vector<HostTail> action_host_tails() const;
    std::size_t input_event_index(std::int64_t external_id) const;
    std::int64_t input_event_id(std::size_t index) const;
    std::int64_t input_scope_id(std::size_t index) const { return external_scope_ids_.at(index); }
    void validate() const;

    // Parent scopes precede their children; shared boundaries belong to their common scope.
    std::size_t common_scope(std::size_t left, std::size_t right) const;
    bool contains(std::size_t scope, std::size_t descendant) const;

    std::shared_ptr<const StructuredValue> environment;
    std::vector<Resource> resources;
    std::vector<GraphScope> scopes;
    std::vector<GraphEvent> events;
    std::vector<GraphWork> work;
    std::vector<GraphEdge> edges;

private:
    std::map<std::int64_t, std::size_t> input_event_ids_;
    std::vector<std::int64_t> external_event_ids_, external_scope_ids_;

    using OrderedIntervals = std::set<std::pair<std::size_t, std::size_t>>;
    void validate_resources() const;
    void validate_events() const;
    void validate_ports(OrderedIntervals & intervals) const;
    void validate_state_access(OrderedIntervals & intervals) const;
    void validate_edges(const OrderedIntervals & intervals) const;
};

} // namespace prologue
