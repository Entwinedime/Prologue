#pragma once

#include <cstddef>
#include <cstdint>
#include <compare>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

#include "core/templates/evidence_gaps.hpp"
#include "core/contracts/json.hpp"

#include "core/graph/graph.hpp"
#include "core/graph/types.hpp"
#include "core/templates/member_map.hpp"

namespace prologue {


// A caller sees a direct child's exported boundary, never its private event numbering.
struct LocalEventRef {
    std::size_t event = 0;
    auto operator<=>(const LocalEventRef &) const = default;
};
struct ImportedSlotRef {
    std::size_t slot;
    auto operator<=>(const ImportedSlotRef &) const = default;
};
struct ChildExportRef {
    std::size_t event;
    std::size_t child;
    auto operator<=>(const ChildExportRef &) const = default;
};
using TemplateReference = std::variant<LocalEventRef, ImportedSlotRef, ChildExportRef>;
[[nodiscard]] Result<TemplateReference> read_template_reference(const StructuredValue & source);
StructuredValue reference_document(const TemplateReference & reference);

struct FixedRepeat { PositiveRepeat count; };
struct SymbolicRepeat { Expression expression; };
using RepeatSpec = std::variant<FixedRepeat, SymbolicRepeat>;
[[nodiscard]] Result<PositiveRepeat> bind_repeat(const RepeatSpec & repeat, const Parameters & parameters);

struct TemplateWork {
    std::size_t resource;
    WorkKind kind;
    TemplateReference start;
    TemplateReference finish;
    std::shared_ptr<const TensorCopy> copy{};
    RepeatSpec repeat = FixedRepeat{};
};

struct TemplateInterval {
    std::size_t definition;
    std::size_t interval;
    bool legacy = true;
};

struct TemplateEdge {
    TemplateReference source;
    TemplateReference target;
    Relation kind;
    bool operator==(const TemplateEdge &) const = default;
};

struct MemberEdge {
    TemplateEdge edge;
    bool adjacent;
    bool operator==(const MemberEdge &) const = default;
};

struct TemplatePort {
    std::string name;
    Direction direction;
    PortUse use;
    Relation relation;
    TemplateReference event;
    std::optional<TensorRule> tensor;
    std::optional<StreamWait<TemplateReference>> wait{};
    std::optional<TemplateReference> rendezvous{};

    StructuredValue operand(const std::map<std::string, Expression> & arguments = {}) const;
    StructuredValue document() const;
};

struct InterfacePort {
    std::string name;
    Direction direction;
    PortUse use;
    Relation relation;
    std::size_t event;
    std::optional<TensorRule> tensor;
    std::optional<StreamWait<std::size_t>> wait{};
    std::optional<std::size_t> rendezvous{};

    StructuredValue document() const;
    bool operator==(const InterfacePort &) const = default;
};

struct TemplateInterface {
    std::string role;
    std::string implementation;
    std::set<std::string> parameters;
    std::set<std::string> fixed;
    std::vector<ResourceClass> resources;

    // Imports, exports and named ports address boundary slots; each boundary binds one resource slot.
    std::vector<std::size_t> imports;
    std::vector<std::size_t> exports;
    std::vector<std::size_t> boundaries;
    std::vector<InterfacePort> ports;

    // Caller-visible reachability is invariant across implementations sharing this interface.
    std::vector<std::pair<std::size_t, std::size_t>> causality;

    [[nodiscard]] static Result<TemplateInterface> read(const JsonCursor & cursor);
    StructuredValue document() const;
    bool operator==(const TemplateInterface &) const = default;
    std::optional<std::size_t> compatible_export(std::size_t ordinal, const TemplateInterface & other) const;
};

struct TemplateCall {
    TemplateInterface contract;
    std::map<std::string, Expression> arguments;
    std::vector<TemplateReference> imports;
    std::shared_ptr<const RowCall> row{};

    struct Inputs {
        Parameters parameters;
        std::span<const StructuredValue> members;
    };
    [[nodiscard]] Result<Inputs> bind(const Parameters & parent, std::span<const StructuredValue> members) const;
};

struct SerialMemberEnds {
    std::set<std::size_t> head;
    std::set<std::size_t> tail;
};

using SerialMemberLanes = std::map<std::size_t, SerialMemberEnds>;

struct TemplateKvAccess {
    StateAccess access;
    TokenRangeRule rule;
    TemplateReference start;
    TemplateReference finish;
    bool operator==(const TemplateKvAccess &) const = default;
};

struct TemplateSlotAccess {
    std::string field;
    StateAccess access;
    std::string members;
    TemplateReference start;
    TemplateReference finish;
    std::string publication;
    bool operator==(const TemplateSlotAccess &) const = default;
};

struct TemplateDefinition {
    std::optional<std::size_t> member_export(const TemplateReference & reference, std::size_t slot, Relation relation) const;
    bool orders_members(std::size_t left, std::size_t right, const SerialMemberEnds & from, const SerialMemberEnds & to) const;
    std::string role;
    std::string implementation;
    std::set<std::string> parameters;
    std::set<std::string> fixed;
    std::vector<ResourceClass> resources;
    std::vector<std::size_t> events;
    std::vector<std::size_t> imports;
    std::vector<TemplateReference> exports;
    std::vector<TemplateWork> work;
    std::vector<TemplateEdge> edges;
    std::vector<TemplatePort> ports;
    std::vector<TemplateCall> children;
    std::vector<TemplateKvAccess> kv_accesses;
    std::vector<TemplateSlotAccess> slot_accesses;
    std::optional<MapMembers> map_members{};
    std::vector<MemberEdge> member_edges{};
    bool empty_members_no_effects = false;

    [[nodiscard]] static Result<TemplateDefinition> read(const StructuredValue & source, std::string pointer = "/definitions");
    [[nodiscard]] static Result<std::shared_ptr<const TemplateDefinition>> freeze(TemplateDefinition definition);
    StructuredValue document() const;
    StructuredValue graph_document() const;
    std::expected<Parameters, StructuredValue> bind(Parameters arguments, const Parameters & constants,
                                                    const std::set<std::string> & unavailable = {}) const;

private:
    [[nodiscard]] Result<void> validate() const;
};

using SharedTemplateDefinition = std::shared_ptr<const TemplateDefinition>;

// Concrete sites, model constants and aliases are bindings, never part of shared identity.
struct TensorBinding {
    std::string value;
    std::string storage;
    std::int64_t version;
    bool external;

    // A pre-existing allocation may still receive its current value inside this action.
    std::optional<std::vector<std::size_t>> writer;
    std::string buffer;

    StructuredValue document() const;
    bool operator==(const TensorBinding &) const = default;
};

struct KvBinding {
    std::string pool;
    std::int64_t layer;
    KvSlice slice;

    auto operator<=>(const KvBinding &) const = default;
};

struct StateContract {
    struct Slice {
        std::size_t pool;
        std::int64_t layer;
        std::int64_t begin;
        std::int64_t token_bytes;
        std::int64_t width;
        bool operator==(const Slice &) const = default;
    };
    std::vector<Slice> kv;
    std::vector<std::size_t> slots;
    bool operator==(const StateContract &) const = default;
};

// Access rules are shared; pool identities and byte placement belong to each invocation.
struct StateBindings {
    std::vector<KvBinding> kv;
    std::vector<std::string> slots;

    [[nodiscard]] static Result<StateBindings> read(const StructuredValue & source);
    StructuredValue document() const;
    StateContract contract() const;
    auto operator<=>(const StateBindings &) const = default;
};

struct TemplateGuard {
    std::vector<Expression> branches;
    Expression extents;

    [[nodiscard]] Result<bool> evaluate(const Parameters & parameters) const;
    [[nodiscard]] Result<GuardTruth> evaluate_partial(const Parameters & parameters,
                                                     const std::set<std::string> & unavailable) const;
    std::set<std::string> variables() const;
    StructuredValue document() const;
    [[nodiscard]] static Result<TemplateGuard> read(const StructuredValue & source);
    bool operator==(const TemplateGuard &) const = default;
};

struct ObservedArguments {
    Parameters parameters;
    std::vector<std::pair<std::int64_t, std::int64_t>> member_extents;
    std::map<std::string, std::vector<Parameters>> member_inputs{};

    auto operator<=>(const ObservedArguments &) const = default;
    [[nodiscard]] static Result<ObservedArguments> read(StructuredValue source);
    [[nodiscard]] static Result<ObservedArguments> capture(const Parameters & parameters, std::span<const StructuredValue> members);
    [[nodiscard]] Result<bool> matches(const Parameters & arguments, const StructuredValue & work) const;
    StructuredValue document() const;
    StructuredValue work() const;
};

struct StateDelegation {
    StateSlot grant;
    std::set<StateAccess> source_delegable;
    std::set<StateAccess> target_grant;
    bool operator==(const StateDelegation &) const = default;
};

struct RebindingCertificate {
    std::set<StateAccess> permissions;
    std::vector<StateDelegation> states{};
    std::vector<Resource> source_resources{};
    std::vector<Resource> target_resources{};
    std::map<std::string, std::int64_t> pool_generations{};
    StructuredValue communication{};
    bool operator==(const RebindingCertificate &) const = default;

    [[nodiscard]] Result<std::set<StateAccess>> attenuate(const std::set<StateAccess> & need,
                                    const std::set<StateAccess> & source_delegable,
                                    const std::set<StateAccess> & target_grant) const;
    StructuredValue document() const;
    [[nodiscard]] static Result<RebindingCertificate> read(const StructuredValue & value);
    static StructuredValue group(const TemplateDefinition & body, const struct TemplateFrame & frame);
    [[nodiscard]] static Result<void> verify_resources(std::span<const Resource> source, std::span<const Resource> target);
};

struct TemplateFrame {

    // Implementation selection belongs to this call; the shared caller only specifies its interface.
    std::size_t definition = 0;
    TemplateGuard guard;
    std::string site;
    StructuredValue bindings;
    Parameters constants;
    std::vector<std::size_t> resources;
    std::vector<std::optional<TensorBinding>> tensors;
    std::vector<TemplateFrame> children;
    StateBindings state;
    std::vector<StateSlot> state_slots;
    std::optional<std::string> state_input;
    std::optional<CommunicationGroup> communication;
    std::set<std::string> allocations{};
    std::map<std::string, std::int64_t> pool_generations{};
    std::optional<RebindingCertificate> rebinding{};

    StructuredValue pool_document() const;
    StructuredValue document() const;
    [[nodiscard]] Result<Parameters> bind(const TemplateDefinition & body, Parameters arguments) const;
    bool accepts_state(const std::map<std::string, StateBindings> & inputs) const;
    [[nodiscard]] Result<std::map<std::string, StateBindings>> state_inputs() const;
    std::set<StateAccess> state_need(const TemplateDefinition & body, const StateSlot & slot) const;
};

struct GraphInvocation {
    const Parameters & parameters;
    std::span<const Resource> resources;
    std::shared_ptr<const StructuredValue> work;
    std::string identity;
    std::shared_ptr<const StructuredValue> environment;
    const StructuredValue & domain;
    std::map<std::string, StorageBinding> storage;
    std::map<std::string, std::string> signals{};
    std::map<std::string, std::string> pools{};
    std::map<std::string, StateBindings> state_inputs{};
    std::map<std::string, std::string> verified_pool_owners{};
    std::stop_token stop{};
};

struct QualifiedPacking {
    std::shared_ptr<const RowPacking> rule;
    std::int64_t count;
    std::int64_t extent;
    std::optional<StructuredValue> slices;

    bool operator==(const QualifiedPacking & other) const;
};

struct QualifiedTensor {
    TensorLayout layout;
    std::optional<QualifiedPacking> packing;
    bool operator==(const QualifiedTensor &) const = default;
};

struct QualifiedCopy {
    std::int64_t bytes;
    QualifiedTensor tensor;
    bool operator==(const QualifiedCopy &) const = default;
};

struct QualifiedGeometry {
    bool empty;
    std::vector<PositiveRepeat> repeats;
    std::vector<std::optional<QualifiedCopy>> copies;
    std::vector<std::optional<QualifiedTensor>> ports;
    bool operator==(const QualifiedGeometry &) const = default;
};

[[nodiscard]] Result<QualifiedGeometry> qualify_geometry(const TemplateDefinition & body, const Parameters & parameters,
                                                        const StructuredValue * work);
StructuredValue single_member_work(const StructuredValue & parent, const StructuredValue & member);

struct FrameProof {
    const TemplateDefinition * definition;
    Parameters parameters;
    Parameters supplied;
    QualifiedGeometry geometry;
    std::optional<StructuredValue> packing_input;
    std::vector<std::shared_ptr<const FrameProof>> children;
    std::vector<std::shared_ptr<const FrameProof>> members;

    [[nodiscard]] bool applies(const TemplateDefinition & body, const Parameters & bound, const StructuredValue & work, bool empty) const;
};

struct TemplateEntry {
    std::string action;
    StructuredValue condition;
    TemplateFrame frame;

    // Distinct source parameter points qualify selection. Imported actions have no observations in this library.
    std::set<ObservedArguments> observations;
    std::shared_ptr<const FrameProof> proof{};
};

// A local implementation carries no caller tensor identities, communication ranks or physical resources.
struct LocalImplementation {
    StructuredValue contract;
    std::size_t definition;
    TemplateGuard guard;
};

struct SelectionGap {
    StructuredValue details;
    std::string pointer{"/selection"};
    std::optional<StructuralGap> structural{};
};

template<class T>
using SelectionOutcome = std::variant<T, SelectionGap>;

class TemplateLibrary {
public:
    using DefinitionLoader = std::function<Result<SharedTemplateDefinition>(const StructuredValue &, const std::string &)>;

    [[nodiscard]] static Result<TemplateLibrary> read(const StructuredValue & body, const StructuredValue * published_header = nullptr,
                                const DefinitionLoader & load_definition = {});
    [[nodiscard]] static Result<SelectionOutcome<TemplateLibrary>> read_result(const StructuredValue & body,
        const StructuredValue * published_header = nullptr, const DefinitionLoader & load_definition = {});
    StructuredValue document() const;
    [[nodiscard]] Result<StructuredValue> addressed_document(std::string_view framework_digest) const;
    [[nodiscard]] Result<StructuredValue> interface_preimage(const TemplateFrame & frame, bool empty_members = false) const;
    [[nodiscard]] Result<std::string> frame_address(const TemplateFrame & frame) const;
    [[nodiscard]] Result<std::string> entry_address(const TemplateEntry & entry) const;
    [[nodiscard]] Result<StructuredValue> overlap_qualifications(const std::vector<std::string> & entry_ids) const;
    [[nodiscard]] Result<void> import_closed_entries(const TemplateLibrary & source, std::string_view framework_digest);
    [[nodiscard]] Result<void> validate_observations() const;
    [[nodiscard]] Result<void> validate() const;
    [[nodiscard]] Result<void> verify_rebindings(const TemplateFrame & root, const GraphInvocation * invocation = nullptr) const;
    [[nodiscard]] bool has_row_writers(const TemplateFrame & owner, std::string_view packed_port) const;
    [[nodiscard]] Result<MemberExpansion> expand_members(const TemplateFrame & root, const StructuredValue & work) const;
    [[nodiscard]] Result<MemberExpansion> witness_members(const TemplateFrame & root, const Parameters & parameters,
                                                          const StructuredValue & work) const;
    [[nodiscard]] Result<SerialMemberLanes> serial_member_lanes(const TemplateFrame & frame) const;
    [[nodiscard]] Result<TemplateInterface> call_interface(const TemplateFrame & frame, bool empty_members = false) const;
    [[nodiscard]] Result<StructuredValue> local_contract(const TemplateFrame & frame, const std::vector<std::size_t> & position) const;
    [[nodiscard]] Result<void> collect_local_implementations();
    [[nodiscard]] static Result<void> link_local_implementations(std::span<TemplateLibrary *> libraries);

    [[nodiscard]] Result<CoarseGraph> instantiate(const TemplateEntry & entry, const GraphInvocation & invocation,
                            std::vector<TemplateInterval> * origins = nullptr) const;

    StructuredValue domain;
    StructuredValue local_domain;
    std::vector<Resource> resources;
    std::vector<SharedTemplateDefinition> definitions;
    std::vector<TemplateEntry> entries;
    std::vector<LocalImplementation> implementations;
    StructuredValue import_receipts = StructuredValue::array();

private:
    [[nodiscard]] static Result<SelectionOutcome<TemplateLibrary>> decode(const StructuredValue & body, const StructuredValue * header = nullptr,
                                  const DefinitionLoader & load_definition = {}, const std::string & pointer = {});
    [[nodiscard]] Result<std::optional<SelectionGap>> selection_problem() const;
};

class TemplateLeafImports {
public:
    explicit TemplateLeafImports(TemplateLibrary & target);

    // The adapter binds operation resources; the core preserves resource types and aliasing.
    [[nodiscard]] Result<std::optional<std::size_t>> add(SharedTemplateDefinition body, const TemplateEntry & source,
                                   std::span<const std::size_t> resource_bindings,
                                   std::span<const Resource> source_resources);

private:
    TemplateLibrary & target_;
    std::size_t target_entry_count_;
    std::map<StructuredValue, std::size_t> definitions_;
    std::set<std::tuple<std::string, StructuredValue, StructuredValue>> calls_;
};

} // namespace prologue
