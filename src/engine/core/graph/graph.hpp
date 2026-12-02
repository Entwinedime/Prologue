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
#include <type_traits>
#include <utility>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/json.hpp"
#include "core/contracts/checked_duration.hpp"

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

    [[nodiscard]] Result<const GraphPort *> port(std::string_view name, Direction direction) const;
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
    PositiveRepeat repeat_count{};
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

class CoarseGraph;

struct GraphBuilder {
    [[nodiscard]] Result<CoarseGraph> freeze() &&;
    [[nodiscard]] Result<void> validate() const;
    std::size_t common_scope(std::size_t left, std::size_t right) const;
    bool contains(std::size_t scope, std::size_t descendant) const;
    [[nodiscard]] Result<std::size_t> packed_row_owner(std::size_t scope, const RowCall & row) const;

    std::shared_ptr<const StructuredValue> environment;
    std::vector<Resource> resources;
    std::vector<GraphScope> scopes;
    std::vector<GraphEvent> events;
    std::vector<GraphWork> work;
    std::vector<GraphEdge> edges;

private:
    friend class CoarseGraph;
    std::map<std::int64_t, std::size_t> input_event_ids_;
    std::vector<std::int64_t> external_event_ids_, external_scope_ids_;

    using OrderedIntervals = std::set<std::pair<std::size_t, std::size_t>>;
    [[nodiscard]] Result<void> validate_resources() const;
    [[nodiscard]] Result<void> validate_events() const;
    [[nodiscard]] Result<void> validate_ports(OrderedIntervals & intervals) const;
    [[nodiscard]] Result<void> validate_state_access(OrderedIntervals & intervals) const;
    [[nodiscard]] Result<void> validate_edges(const OrderedIntervals & intervals) const;
};

class CoarseGraph {
    friend struct GraphBuilder;
    explicit CoarseGraph(GraphBuilder && builder);
    std::shared_ptr<const GraphBuilder> topology_;

public:
    [[nodiscard]] static Result<CoarseGraph> read(const StructuredValue & source);
    GraphBuilder edit() const { return *topology_; }
    StructuredValue document(bool include_environment = true) const;
    [[nodiscard]] Result<void> write(std::ostream & output, const StructuredValue * evidence = nullptr) const;
    [[nodiscard]] Result<ActionLayout> action_layout(std::span<const std::size_t> action_roots = {}) const;
    std::vector<HostTail> action_host_tails() const;
    [[nodiscard]] Result<std::size_t> input_event_index(std::int64_t external_id) const;
    std::int64_t input_event_id(std::size_t index) const;
    std::int64_t input_scope_id(std::size_t index) const { return topology_->external_scope_ids_.at(index); }

    // Parent scopes precede their children; shared boundaries belong to their common scope.
    std::size_t common_scope(std::size_t left, std::size_t right) const { return topology_->common_scope(left, right); }
    bool contains(std::size_t scope, std::size_t descendant) const { return topology_->contains(scope, descendant); }
    [[nodiscard]] Result<std::size_t> packed_row_owner(std::size_t scope, const RowCall & row) const { return topology_->packed_row_owner(scope, row); }

    const std::vector<Resource> & resources() const & noexcept { return topology_->resources; }
    const std::vector<Resource> & resources() const && = delete;
    const std::vector<GraphScope> & scopes() const & noexcept { return topology_->scopes; }
    const std::vector<GraphScope> & scopes() const && = delete;
    const std::vector<GraphEvent> & events() const & noexcept { return topology_->events; }
    const std::vector<GraphEvent> & events() const && = delete;
    const std::vector<GraphWork> & work() const & noexcept { return topology_->work; }
    const std::vector<GraphWork> & work() const && = delete;
    const std::vector<GraphEdge> & edges() const & noexcept { return topology_->edges; }
    const std::vector<GraphEdge> & edges() const && = delete;
    const std::shared_ptr<const StructuredValue> & environment() const & noexcept { return topology_->environment; }
    const std::shared_ptr<const StructuredValue> & environment() const && = delete;
};

static_assert(sizeof(CoarseGraph) == sizeof(std::shared_ptr<const void>));
static_assert(std::is_copy_assignable_v<CoarseGraph> && std::is_move_assignable_v<CoarseGraph>);

} // namespace prologue
