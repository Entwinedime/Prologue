#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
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
#include <variant>
#include <vector>

#include "core/graph/graph.hpp"
#include "core/graph/types.hpp"

namespace prologue {

enum class InstantiationMode : std::uint8_t { Runtime, Full };

// A caller sees a direct child's exported boundary, never its private event numbering.
struct TemplateReference {
    std::size_t event;
    std::optional<std::size_t> child;
    bool imported;

    auto operator<=>(const TemplateReference &) const = default;
};

struct TemplateWork {
    std::size_t resource;
    WorkKind kind;
    TemplateReference start;
    TemplateReference finish;
    std::shared_ptr<const TensorCopy> copy{};

    std::strong_ordering operator<=>(const TemplateWork & other) const;
    bool operator==(const TemplateWork & other) const;
};

struct TemplateEdge {
    TemplateReference source;
    TemplateReference target;
    Relation kind;
    auto operator<=>(const TemplateEdge &) const = default;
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

    auto operator<=>(const TemplatePort &) const = default;
};

struct InterfacePort {
    std::string name;
    Direction direction;
    PortUse use;
    Relation relation;
    std::size_t event;
    std::optional<TensorRule> tensor;
    std::optional<StreamWait<std::size_t>> wait;
    std::optional<std::size_t> rendezvous;

    auto operator<=>(const InterfacePort &) const = default;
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

    auto operator<=>(const TemplateInterface &) const = default;
};

struct TemplateCall {
    TemplateInterface contract;
    std::map<std::string, Expression> arguments;
    std::vector<TemplateReference> imports;
    std::shared_ptr<const RowCall> row{};

    std::strong_ordering operator<=>(const TemplateCall & other) const;
    bool operator==(const TemplateCall & other) const;

    struct Inputs {
        Parameters parameters;
        std::span<const BatchMember> members;
    };
    Inputs bind(const Parameters & parent, std::span<const BatchMember> members) const;
};

struct TemplateKvAccess {
    StateAccess access;
    TokenRangeRule rule;
    TemplateReference start;
    TemplateReference finish;
    auto operator<=>(const TemplateKvAccess &) const = default;
};

struct TemplateSlotAccess {
    std::string field;
    StateAccess access;
    std::string members;
    TemplateReference start;
    TemplateReference finish;
    std::string publication;
    auto operator<=>(const TemplateSlotAccess &) const = default;
};

struct ParameterBindError {
    struct Fixed {
        std::string name;
        std::int64_t expected;
        std::int64_t actual;
    };
    struct Names {
        std::vector<std::string> missing;
        std::vector<std::string> unexpected;
    };
    std::variant<Fixed, Names> detail;
};

struct TemplateDefinition {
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

    static std::shared_ptr<const TemplateDefinition> freeze(TemplateDefinition definition);
    std::expected<Parameters, ParameterBindError> bind(Parameters arguments, const Parameters & constants) const;

    auto operator<=>(const TemplateDefinition &) const = default;

private:
    void validate() const;
};

using SharedTemplateDefinition = std::shared_ptr<const TemplateDefinition>;

struct TemplateGuard;
std::shared_ptr<const ScopeCostSpec> scope_cost_spec(const TemplateDefinition & definition, const TemplateGuard & guard, const Parameters & constants);

// Concrete sites, model constants and aliases are bindings, never part of shared identity.
struct TensorBinding {
    std::string value;
    std::string storage;
    std::int64_t version;
    bool external;

    // A pre-existing allocation may still receive its current value inside this action.
    std::optional<std::vector<std::size_t>> writer;
    std::string buffer;

    auto operator<=>(const TensorBinding &) const = default;
};

struct KvBinding {
    std::string pool;
    std::int64_t layer;
    KvSlice slice;

    auto operator<=>(const KvBinding &) const = default;
};

// Access rules are shared; pool identities and byte placement belong to each invocation.
struct StateContract {
    struct Kv {
        std::size_t pool;
        std::int64_t layer;
        std::int64_t begin;
        std::int64_t token_bytes;
        std::int64_t bytes;

        auto operator<=>(const Kv &) const = default;
    };
    std::vector<Kv> kv;
    std::vector<std::size_t> slots;

    auto operator<=>(const StateContract &) const = default;
};

struct StateBindings {
    std::vector<KvBinding> kv;
    std::vector<std::string> slots;

    StateContract contract() const;
    auto operator<=>(const StateBindings &) const = default;
};

struct TemplateGuard {
    std::vector<Expression> branches;
    Expression extents;

    auto operator<=>(const TemplateGuard &) const = default;

    bool evaluate(const Parameters & parameters) const;
    std::set<std::string> variables() const;
};

struct ObservedArguments {
    Parameters parameters;
    std::vector<std::pair<std::int64_t, std::int64_t>> member_extents;

    auto operator<=>(const ObservedArguments &) const = default;
    static ObservedArguments capture(const Parameters & parameters, std::span<const BatchMember> members);
    bool matches(const Parameters & arguments, std::span<const BatchMember> members) const;
    std::vector<BatchMember> members() const;
};

struct ObservedBranch;

struct TemplateFrame {

    // Implementation selection belongs to this call; the shared caller only specifies its interface.
    std::size_t definition = 0;
    TemplateGuard guard;
    std::string site;
    std::shared_ptr<const ScopeBindings> bindings;
    Parameters constants;
    std::vector<std::size_t> resources;
    std::vector<std::optional<TensorBinding>> tensors;
    std::vector<TemplateFrame> children;
    StateBindings state;
    std::optional<std::string> state_input;
    std::optional<CommunicationGroup> communication;
    std::set<std::string> allocations{};
    std::vector<ObservedBranch> alternatives;
    std::shared_ptr<const ScopeCostSpec> cost_spec{};

    std::strong_ordering operator<=>(const TemplateFrame & other) const;
    bool operator==(const TemplateFrame & other) const;
    Parameters bind(const TemplateDefinition & body, Parameters arguments) const;
    bool accepts_state(const std::map<std::string, StateBindings> & inputs) const;
    std::map<std::string, StateBindings> state_inputs() const;
};

// A measured alternative qualifies this call only. Its ancestors gain no new whole-action observation.
struct ObservedBranch {
    TemplateFrame frame;
    ObservedArguments input;
    auto operator<=>(const ObservedBranch &) const = default;
};

struct GraphInvocation {
    const Parameters & parameters;
    std::span<const Resource> resources;
    std::shared_ptr<const ScopeWork> work;
    std::string identity;
    std::shared_ptr<const CanonicalJson> environment;
    const CanonicalJson & domain;
    std::map<std::string, StorageBinding> storage;
    std::map<std::string, std::string> signals{};
    std::map<std::string, std::string> pools{};
    std::map<std::string, StateBindings> state_inputs{};
};

struct TemplateEntry {
    std::string action;
    CanonicalJson condition;
    TemplateFrame frame;

    // Distinct source parameter points qualify selection. Imported actions have no observations in this library.
    std::set<ObservedArguments> observations;
};

struct LocalContract {
    enum class Writer : std::uint8_t { Absent, Local, Outside };

    struct Tensor {
        std::size_t value;
        std::size_t storage;
        std::int64_t version;
        bool external;
        Writer writer;
        std::string buffer;
        bool allocates;

        auto operator<=>(const Tensor &) const = default;
    };
    struct Communication {
        std::string operation;
        std::size_t size;
        std::optional<std::vector<std::int64_t>> required;
        std::vector<PayloadAgreement> agreements;

        auto operator<=>(const Communication &) const = default;
    };

    TemplateInterface interface;
    CanonicalJson bindings;
    Parameters constants;
    std::vector<std::optional<Tensor>> tensors;
    std::optional<Communication> communication;

    auto operator<=>(const LocalContract &) const = default;
};

// A local implementation carries no caller tensor identities, communication ranks or physical resources.
struct LocalImplementation {
    LocalContract contract;
    std::size_t definition;
    TemplateGuard guard;
};

class TemplateLibrary {
public:
    std::expected<void, Resource> join_observation(const TemplateLibrary & observed);
    void validate_observations() const;
    void validate() const;
    void validate_selection() const;
    void validate_replacement_schedules(const std::map<const TemplateFrame *, std::set<std::size_t>> & replacements) const;
    TemplateInterface call_interface(const TemplateFrame & frame) const;
    std::optional<LocalContract> local_contract(const TemplateFrame & frame, const std::vector<std::size_t> & position) const;
    void collect_local_implementations();
    static void link_local_implementations(std::span<TemplateLibrary *> libraries);

    CoarseGraph instantiate(const TemplateEntry & entry, const GraphInvocation & invocation, std::vector<TemplateInterval> * origins = nullptr,
                            InstantiationMode mode = InstantiationMode::Full) const;

    CanonicalJson domain;
    CanonicalJson local_domain;
    std::vector<Resource> resources;
    std::vector<SharedTemplateDefinition> definitions;
    std::vector<std::string> definition_keys;
    std::vector<TemplateEntry> entries;
    std::vector<LocalImplementation> implementations;
};

std::expected<std::optional<std::size_t>, Resource> match_template_resource(const Resource & lane, std::span<const Resource> observed,
                                                                            std::span<const Resource> known);

class TemplateLeafImports {
public:
    explicit TemplateLeafImports(TemplateLibrary & target);

    // The adapter binds operation resources; the core preserves resource types and aliasing.
    std::optional<std::size_t> add(SharedTemplateDefinition body, const TemplateEntry & source, std::span<const std::size_t> resource_bindings);

private:
    TemplateLibrary & target_;
    std::map<TemplateDefinition, std::size_t> definitions_;
    std::set<std::tuple<std::string, CanonicalJson, TemplateFrame>> calls_;
};

} // namespace prologue
