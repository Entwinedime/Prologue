#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/json.hpp"

#include "core/contracts/expression.hpp"
#include "core/graph/state.hpp"

namespace prologue {

enum class ResourceKind { Thread, Stream, Service };
enum class WorkKind { Host, Device, Transfer, Communication, Collective, Wait, Boundary };
enum class Relation { Order, Submission, Data, Signal, Control, State, Communication, Observation };
enum class Direction { Input, Output };
enum class PortUse { Control, Data, Metadata, Signal };

// Snapshot accepted commands on the peer stream; host queueing and device submission can finish later.
template <class Boundary> struct StreamWait {
    std::size_t resource;
    Boundary begin;
    bool operator==(const StreamWait &) const = default;
};

[[nodiscard]] Result<ResourceKind> resource_kind(std::string_view name);
std::string_view resource_name(ResourceKind kind);
[[nodiscard]] Result<WorkKind> work_kind(std::string_view name);
std::string_view work_name(WorkKind kind);
[[nodiscard]] Result<Relation> relation_kind(std::string_view name);
std::string_view relation_name(Relation kind);
[[nodiscard]] Result<Direction> direction_kind(std::string_view name);
std::string_view direction_name(Direction direction);
[[nodiscard]] Result<PortUse> port_use(std::string_view name);
std::string_view port_use_name(PortUse use);

struct PayloadAgreement {
    std::string port;
    Direction direction;
    bool shape;

    StructuredValue document() const;
    bool operator==(const PayloadAgreement &) const = default;
};

struct PeerRows {
    std::vector<std::int64_t> send;
    std::vector<std::int64_t> receive;

    [[nodiscard]] static Result<PeerRows> read(const StructuredValue & source);
    StructuredValue document() const;
    bool operator==(const PeerRows &) const = default;
};

// Participants declare dependencies and any observed tensor fields that must agree across peers.
struct CommunicationGroup {
    std::string channel;
    std::string operation;
    std::vector<std::int64_t> members;
    std::vector<std::int64_t> required;
    std::int64_t rank;
    std::size_t order;
    std::vector<PayloadAgreement> agreements{};
    bool ordered_service = false;
    std::optional<PeerRows> peer_rows{};

    [[nodiscard]] static Result<CommunicationGroup> read(const StructuredValue & source);
    StructuredValue document(bool include_peer_rows = true) const;
    bool operator==(const CommunicationGroup &) const = default;
    [[nodiscard]] Result<void> bind_rows(PeerRows rows);
    [[nodiscard]] Result<void> validate() const;
};

struct ResourceClass {
    ResourceKind kind;
    std::string role;
    bool serial;

    bool operator==(const ResourceClass &) const = default;
    [[nodiscard]] static Result<ResourceClass> read(const StructuredValue & source);
    StructuredValue document() const;
};

struct Resource : ResourceClass {
    std::int64_t rank;
    std::string identity;
    std::optional<std::string> binding{};

    bool operator==(const Resource &) const = default;

    [[nodiscard]] static Result<Resource> read(const StructuredValue & source);
    StructuredValue document() const;
};

// Actual geometry is evidence; a rule is a separate declaration for template construction.
struct TensorLayout {
    std::string dtype;
    std::vector<std::int64_t> shape;

    bool operator==(const TensorLayout &) const = default;
};

struct RowSlicePort {
    PortUse use;
    std::string_view dtype;
    std::span<const std::int64_t> shape;
};

// Both template selection and graph validation qualify against slices bound by RowPacking.
[[nodiscard]] Result<std::size_t> qualify_row_slice(std::size_t ordinal, const StructuredValue & work,
    const StructuredValue & caller, const StructuredValue & owner, const StructuredValue & slices,
    RowSlicePort packed, RowSlicePort source, RowSlicePort destination);

struct TensorRule {
    std::string dtype;
    std::vector<Expression> shape;
    std::shared_ptr<const RowPacking> packing{};

    [[nodiscard]] static Result<TensorRule> read(const StructuredValue & source);
    StructuredValue document(const std::map<std::string, Expression> & arguments = {}) const;
    [[nodiscard]] Result<TensorLayout> evaluate(const Parameters & parameters) const;
    bool operator==(const TensorRule & other) const {
        return dtype == other.dtype && shape == other.shape
            && (packing && other.packing ? *packing == *other.packing : !packing && !other.packing);
    }
};

// The observed operand belongs to the service. It need not cross the scheduling boundary.
struct TensorCopy {
    std::string operand;
    TensorRule tensor;
    std::int64_t element_bytes;
    std::string caller;
    std::string implementation;
    std::string direction;

    [[nodiscard]] static Result<std::shared_ptr<const TensorCopy>> read(const StructuredValue & work);
    StructuredValue document() const;
    [[nodiscard]] Result<std::int64_t> bytes(const Parameters & parameters) const;
};

struct StorageBinding {
    std::string identity;
    std::int64_t version;
};

struct ScopeInfo {
    std::optional<std::size_t> parent;
    std::string role;
    std::string site;
    std::string implementation;
    Parameters parameters;
    Parameters constants;
    std::map<std::string, Expression> arguments;
    std::shared_ptr<const StructuredValue> work;
    StructuredValue bindings;
    std::vector<Expression> guards{};
    std::shared_ptr<const RowCall> row_call{};
    std::vector<StateSlot> state_slots{};

    [[nodiscard]] static Result<ScopeInfo> read(StructuredValue source);
    StructuredValue document() const;
};

struct PackedRows {
    std::shared_ptr<const RowPacking> rule;
    StructuredValue slices;
    bool requires_row_writers = false;
};

struct TensorObservation {
    std::string value;
    std::string storage;
    std::int64_t version;
    std::string dtype;
    std::vector<std::int64_t> shape;
    std::optional<std::vector<Expression>> shape_rule;
    std::optional<std::size_t> writer{};

    // Mutation changes the writer, never the allocation's owner.
    std::optional<std::size_t> allocation{};

    // An adapter-declared persistent storage owner, independent of the observing callsite.
    std::string buffer{};

    std::shared_ptr<const PackedRows> packing{};

    [[nodiscard]] static Result<TensorObservation> read(const StructuredValue & source, const ScopeInfo & scope);
    [[nodiscard]] Result<void> bind_rows(const std::shared_ptr<const RowPacking> & rule, const ScopeInfo & scope);
    StructuredValue document() const;
};

} // namespace prologue
