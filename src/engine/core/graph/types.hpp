#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/contracts/serving.hpp"
#include "core/graph/state.hpp"
#include "core/performance/catalog.hpp"

namespace prologue {

enum class ResourceKind : std::uint8_t { Thread, Stream, Service };
enum class WorkKind : std::uint8_t { Host, Device, Transfer, Communication, Collective, Wait, Boundary };
enum class Relation : std::uint8_t { Order, Submission, Data, Signal, Control, State, Communication, Observation };
enum class Direction : std::uint8_t { Input, Output };
enum class PortUse : std::uint8_t { Control, Data, Metadata, Signal };

enum class CollectiveBackend : std::uint8_t { Unknown, Hccl, HcclAllToAll, P2p };

struct PrimitiveStepSpec {
    PrimitiveId primitive;
    std::map<std::string, PartitionValue, std::less<>> partition{};
    std::map<std::string, Expression, std::less<>> features{};

    std::strong_ordering operator<=>(const PrimitiveStepSpec & other) const;
    bool operator==(const PrimitiveStepSpec & other) const;
};

// Snapshot accepted commands on the peer stream; host queueing and device submission can finish later.
template <class Boundary> struct StreamWait {
    std::size_t resource;
    Boundary begin;

    auto operator<=>(const StreamWait &) const = default;
};

ResourceKind resource_kind(std::string_view name);
std::string_view resource_name(ResourceKind kind);
WorkKind work_kind(std::string_view name);
std::string_view work_name(WorkKind kind);
Relation relation_kind(std::string_view name);
std::string_view relation_name(Relation kind);
Direction direction_kind(std::string_view name);
std::string_view direction_name(Direction direction);
PortUse port_use(std::string_view name);
std::string_view port_use_name(PortUse use);

struct PayloadAgreement {
    std::string port;
    Direction direction;
    bool shape;

    auto operator<=>(const PayloadAgreement &) const = default;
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

    auto operator<=>(const CommunicationGroup &) const = default;
    void bind_rows(PeerRows rows);
    void validate() const;
};

struct ResourceClass {
    ResourceKind kind;
    std::string role;
    bool serial;

    auto operator<=>(const ResourceClass &) const = default;
};

struct Resource : ResourceClass {
    std::int64_t rank;
    std::string identity;
    std::optional<std::string> binding{};

    bool operator==(const Resource &) const = default;
};

// Actual geometry is evidence; a rule is a separate declaration for template construction.
struct TensorLayout {
    std::string dtype;
    std::vector<std::int64_t> shape;

    bool operator==(const TensorLayout &) const = default;
};

struct TensorRule {
    std::string dtype;
    std::vector<Expression> shape;
    std::shared_ptr<const RowPacking> packing{};

    std::strong_ordering operator<=>(const TensorRule & other) const;
    bool operator==(const TensorRule & other) const;
    TensorRule substitute(const std::map<std::string, Expression> & arguments) const;
    TensorLayout evaluate(const Parameters & parameters) const;
};

// The observed operand belongs to the service. It need not cross the scheduling boundary.
struct TensorCopy {
    std::string operand;
    TensorRule tensor;
    std::int64_t element_bytes;
    std::string caller;
    std::string implementation;
    std::string direction;

    auto operator<=>(const TensorCopy &) const = default;
    std::int64_t bytes(const Parameters & parameters) const;
};

struct ScopeWork {
    std::optional<std::vector<BatchMember>> members{};
    std::string phase{};
    std::optional<std::int64_t> rank{};
    std::map<std::string, std::vector<std::string>, std::less<>> slot_members{};
    std::string raw_json{};
    std::vector<std::string> member_records{};
    std::optional<InvocationBindings> trace_bindings{};
    bool phase_present = false;

    std::span<const BatchMember> admitted_members() const { return members ? std::span<const BatchMember>(*members) : std::span<const BatchMember>{}; }
};

struct ScopeBindings {
    std::string collective_group{};
    std::string required_peers{};
    CollectiveBackend collective_backend = CollectiveBackend::Unknown;
    CanonicalJson local_implementation{};
    std::string state_input{};
    std::string raw_json{};
    CanonicalJson comparison_key{};
};

struct TemplateInterval {
    std::size_t definition;
    std::size_t interval;
};

struct ScopeCostSpec {
    bool has_members_parameter = false;
    bool all_tensors_have_shape_rule = true;
    std::vector<std::string> parameter_axes;
};

struct ScopeInfo {
    ScopeInfo() = default;
    ScopeInfo(std::optional<std::size_t> parent, std::string role, std::string site, std::string implementation, Parameters parameters, Parameters constants,
              std::map<std::string, Expression> arguments, std::shared_ptr<const ScopeWork> work, std::shared_ptr<const ScopeBindings> bindings,
              std::vector<Expression> guards, std::shared_ptr<const RowCall> row_call = {});

    std::optional<std::size_t> parent;
    std::string role;
    std::string site;
    std::string implementation;
    Parameters parameters;
    Parameters constants;
    std::map<std::string, Expression> arguments;
    std::shared_ptr<const ScopeWork> work;
    std::shared_ptr<const ScopeBindings> bindings;
    std::vector<Expression> guards{};
    std::shared_ptr<const RowCall> row_call{};

    bool admits_row_of(const ScopeInfo & source, std::size_t member, std::string_view request) const;
};

struct PackedRows {
    std::shared_ptr<const RowPacking> rule;
    std::vector<PackedSlice> slices;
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

    void bind_rows(const std::shared_ptr<const RowPacking> & rule, std::span<const BatchMember> members, const Parameters & parameters);
};

} // namespace prologue
