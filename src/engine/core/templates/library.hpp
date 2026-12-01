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
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "core/contracts/json.hpp"

#include "core/graph/graph.hpp"
#include "core/graph/types.hpp"
#include "core/templates/member_map.hpp"

namespace prologue {


// A caller sees a direct child's exported boundary, never its private event numbering.
struct TemplateReference {
    std::size_t event;
    std::optional<std::size_t> child;
    bool imported;

    static TemplateReference read(const StructuredValue & source);
    StructuredValue document() const;
};

struct TemplateWork {
    std::size_t resource;
    WorkKind kind;
    TemplateReference start;
    TemplateReference finish;
    std::shared_ptr<const TensorCopy> copy{};
    std::int64_t repeat_count = 1;
    std::optional<Expression> repeat{};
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
};

struct MemberEdge {
    TemplateEdge edge;
    bool adjacent;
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
    StructuredValue ports;

    // Caller-visible reachability is invariant across implementations sharing this interface.
    std::vector<std::pair<std::size_t, std::size_t>> causality;

    static TemplateInterface read(const StructuredValue & source);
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
    Inputs bind(const Parameters & parent, std::span<const StructuredValue> members) const;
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
};

struct TemplateSlotAccess {
    std::string field;
    StateAccess access;
    std::string members;
    TemplateReference start;
    TemplateReference finish;
    std::string publication;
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

    static TemplateDefinition read(const StructuredValue & source);
    static std::shared_ptr<const TemplateDefinition> freeze(TemplateDefinition definition);
    StructuredValue document() const;
    std::expected<Parameters, StructuredValue> bind(Parameters arguments, const Parameters & constants) const;

private:
    void validate() const;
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
};

struct KvBinding {
    std::string pool;
    std::int64_t layer;
    KvSlice slice;

    bool operator==(const KvBinding &) const = default;
};

// Access rules are shared; pool identities and byte placement belong to each invocation.
struct StateBindings {
    std::vector<KvBinding> kv;
    std::vector<std::string> slots;

    static StateBindings read(const StructuredValue & source);
    StructuredValue document() const;
    StructuredValue contract() const;
    bool operator==(const StateBindings &) const = default;
};

struct TemplateGuard {
    std::vector<Expression> branches;
    Expression extents;

    bool evaluate(const Parameters & parameters) const;
    std::set<std::string> variables() const;
    StructuredValue document() const;
    static TemplateGuard read(const StructuredValue & source);
};

struct ObservedArguments {
    Parameters parameters;
    std::vector<std::pair<std::int64_t, std::int64_t>> member_extents;
    std::map<std::string, std::vector<Parameters>> member_inputs{};

    auto operator<=>(const ObservedArguments &) const = default;
    static ObservedArguments read(StructuredValue source);
    static ObservedArguments capture(const Parameters & parameters, std::span<const StructuredValue> members);
    bool matches(const Parameters & arguments, const StructuredValue & work) const;
    StructuredValue document() const;
    StructuredValue work() const;
};

struct StateDelegation {
    StateSlot grant;
    std::set<StateAccess> source_delegable;
    std::set<StateAccess> target_grant;
};

struct RebindingCertificate {
    std::set<StateAccess> permissions;
    std::vector<StateDelegation> states{};
    std::vector<Resource> source_resources{};
    std::vector<Resource> target_resources{};
    std::map<std::string, std::int64_t> pool_generations{};
    StructuredValue communication{};

    std::set<StateAccess> attenuate(const std::set<StateAccess> & need,
                                    const std::set<StateAccess> & source_delegable,
                                    const std::set<StateAccess> & target_grant) const;
    StructuredValue document() const;
    static RebindingCertificate read(const StructuredValue & value);
    static StructuredValue group(const TemplateDefinition & body, const struct TemplateFrame & frame);
    static void verify_resources(std::span<const Resource> source, std::span<const Resource> target);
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

    StructuredValue local_document() const;
    StructuredValue document() const;
    Parameters bind(const TemplateDefinition & body, Parameters arguments) const;
    bool accepts_state(const std::map<std::string, StateBindings> & inputs) const;
    std::map<std::string, StateBindings> state_inputs() const;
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
};

struct TemplateEntry {
    std::string action;
    StructuredValue condition;
    TemplateFrame frame;

    // Distinct source parameter points qualify selection. Imported actions have no observations in this library.
    std::set<ObservedArguments> observations;
};

// A local implementation carries no caller tensor identities, communication ranks or physical resources.
struct LocalImplementation {
    StructuredValue contract;
    std::size_t definition;
    TemplateGuard guard;
};

class TemplateLibrary {
public:
    using DefinitionLoader = std::function<SharedTemplateDefinition(const StructuredValue &)>;

    static TemplateLibrary read(const StructuredValue & body, const StructuredValue * published_header = nullptr,
                                const DefinitionLoader & load_definition = {});
    StructuredValue document() const;
    StructuredValue addressed_document(std::string_view framework_digest) const;
    StructuredValue interface_preimage(const TemplateFrame & frame, bool empty_members = false) const;
    std::string frame_address(const TemplateFrame & frame) const;
    std::string entry_address(const TemplateEntry & entry) const;
    StructuredValue overlap_qualifications(const std::vector<std::string> & entry_ids) const;
    void import_closed_entries(const TemplateLibrary & source, std::string_view framework_digest);
    void validate_observations() const;
    void validate() const;
    void verify_rebindings(const TemplateFrame & root, const GraphInvocation * invocation = nullptr) const;
    MemberExpansion expand_members(const TemplateFrame & root, const StructuredValue & work) const;
    SerialMemberLanes serial_member_lanes(const TemplateFrame & frame) const;
    TemplateInterface call_interface(const TemplateFrame & frame, bool empty_members = false) const;
    StructuredValue local_contract(const TemplateFrame & frame, const std::vector<std::size_t> & position) const;
    void collect_local_implementations();
    static void link_local_implementations(std::span<TemplateLibrary *> libraries);

    CoarseGraph instantiate(const TemplateEntry & entry, const GraphInvocation & invocation,
                            std::vector<TemplateInterval> * origins = nullptr) const;

    StructuredValue domain;
    StructuredValue local_domain;
    std::vector<Resource> resources;
    std::vector<SharedTemplateDefinition> definitions;
    std::vector<TemplateEntry> entries;
    std::vector<LocalImplementation> implementations;
    StructuredValue import_receipts = StructuredValue::array();

private:
    static TemplateLibrary decode(const StructuredValue & body, const StructuredValue * header = nullptr,
                                  const DefinitionLoader & load_definition = {});
    void validate_selection() const;
};

class TemplateLeafImports {
public:
    explicit TemplateLeafImports(TemplateLibrary & target);

    // The adapter binds operation resources; the core preserves resource types and aliasing.
    std::optional<std::size_t> add(SharedTemplateDefinition body, const TemplateEntry & source,
                                   std::span<const std::size_t> resource_bindings,
                                   std::span<const Resource> source_resources);

private:
    TemplateLibrary & target_;
    std::size_t target_entry_count_;
    std::map<StructuredValue, std::size_t> definitions_;
    std::set<std::tuple<std::string, StructuredValue, StructuredValue>> calls_;
};

} // namespace prologue
