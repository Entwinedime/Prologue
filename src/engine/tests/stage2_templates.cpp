#include "core/templates/library.hpp"
#include "core/templates/guard.hpp"
#include "core/templates/selection.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <set>
#include <source_location>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace prologue;
using Json = StructuredValue;

void require(bool condition, const std::source_location location = std::source_location::current()) {
    if (!condition) throw std::runtime_error("Stage 2 template fixture assertion failed at line " + std::to_string(location.line()));
}

TemplateReference endpoint(std::size_t event) { return {event, {}, false}; }
TemplateReference exported(std::size_t event) { return {event, 0, false}; }

TemplateDefinition leaf(bool ordered) {
    TemplateDefinition body;
    body.role = "query";
    body.implementation = "fixture";
    body.resources = {{ResourceKind::Thread, "control", true}};
    body.events = {0, 0, 0, 0};
    body.ports = {
        {"i", Direction::Input, PortUse::Control, Relation::Control, endpoint(0), {}},
        {"i", Direction::Output, PortUse::Control, Relation::Control, endpoint(0), {}},
        {"a", Direction::Output, PortUse::Control, Relation::Control, endpoint(1), {}},
        {"b", Direction::Output, PortUse::Control, Relation::Control, endpoint(2), {}},
        {"x", Direction::Input, PortUse::Control, Relation::Control, endpoint(3), {}},
    };
    body.exports = {endpoint(1), endpoint(2)};
    body.edges = {{endpoint(0), endpoint(1), Relation::Control},
                  {endpoint(ordered ? 1 : 0), endpoint(2), Relation::Control},
                  {endpoint(2), endpoint(3), Relation::Control}};
    return body;
}

TemplateFrame frame(std::size_t definition, std::size_t ports) {
    TemplateFrame result;
    result.definition = definition;
    result.bindings = Json::object();
    result.resources = {0};
    result.tensors.resize(ports);
    result.guard.extents = Expression::read(1);
    return result;
}

void four_way(TemplateLibrary & library, const TemplateFrame & binding) {
    const auto preimage = library.interface_preimage(binding);
    require(preimage.size() == 9 && preimage.at("boundary_aliases").size() >= 1);
    const std::vector<std::vector<std::size_t>> edges{{1}, {2}, {3}, {}};
    const auto & body = *library.definitions.at(binding.definition);
    const auto & closure = preimage.at("causality");
    for (const auto & port : body.ports) {
        std::set<std::size_t> reached;
        auto pending = edges.at(port.event.event);
        while (!pending.empty()) {
            const auto next = pending.back();
            pending.pop_back();
            if (!reached.insert(next).second) continue;
            for (const auto successor : edges.at(next)) pending.push_back(successor);
        }
        for (const auto & peer : body.ports) {
            const Json pair{{"from_boundary", Json{{"name", port.name}, {"direction", direction_name(port.direction)}}},
                            {"to_boundary", Json{{"name", peer.name}, {"direction", direction_name(peer.direction)}}}};
            bool actual = false;
            for (const auto & row : closure) actual |= row == pair;
            require(actual == reached.contains(peer.event.event));
        }
    }
}

void composition(TemplateLibrary & library, std::size_t child, bool cyclic, bool missing = false) {
    auto bound = frame(child, 5);
    auto contract = library.call_interface(bound);
    if (missing) {
        contract.boundaries.push_back(0);
        contract.causality.emplace_back(contract.boundaries.size() - 1, 0);
    }
    TemplateDefinition parent;
    parent.role = "query";
    parent.implementation = "fixture";
    parent.resources = {{ResourceKind::Thread, "control", true}};
    parent.children.push_back({std::move(contract), {}, {}});
    parent.exports = {exported(0), exported(1)};
    parent.edges = {{exported(1), exported(0), Relation::Control}};
    const auto index = library.definitions.size();
    library.definitions.push_back(TemplateDefinition::freeze(std::move(parent)));
    auto caller = frame(index, 0);
    caller.children.push_back(std::move(bound));
    try {
        library.call_interface(caller);
    } catch (const DiagnosticError & failure) {
        require((cyclic && failure.diagnostic().code == ErrorCode::cycle)
                || (missing && failure.diagnostic().code == ErrorCode::invalid_reference));
        return;
    }
    require(!cyclic && !missing);
}

void guards_and_permissions() {
    const auto x_equals_y = Expression::read(Json::array({"eq", "x", "y"}));
    const auto sum_one = Expression::read(Json::array({"eq", Json::array({"add", "x", "y"}), 1}));
    const auto unconstrained = Expression::read(1);
    const auto x_one = Expression::read(Json::array({"eq", "x", 1}));
    const auto same = [](const Parameters &) { return true; };
    const auto compare = [](const Parameters & point) { return point.at("x") == 1; };
    require(prove_overlap(x_equals_y, sum_one, {{"x", {0, 1}}, {"y", {0, 1}}}, same, 0).result
            == GuardOverlap::disjoint);
    require(prove_overlap(x_one, unconstrained, {{"x", {0, 1024}}}, compare, 1).result
            == GuardOverlap::equivalent);
    const auto conflict = prove_overlap(unconstrained, unconstrained, {{"x", {0, 1024}}}, compare, 1);
    require(conflict.result == GuardOverlap::ambiguous_template && conflict.witness->at("x") == 0);
    require(prove_overlap(unconstrained, unconstrained, {{"x", {0, 1024}}}, same, 1).result
            == GuardOverlap::unproven_template);
    try {
        require_linear_guard(Json::array({"eq", Json::array({"mul", "x", "y"}), 1}));
        throw std::runtime_error("nonlinear guard was accepted");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code == ErrorCode::invalid_value);
    }

    const std::set read{StateAccess::Read};
    const std::set write{StateAccess::Write};
    const std::set both{StateAccess::Read, StateAccess::Write};
    const auto delegated = RebindingCertificate{read}.attenuate(read, both, both);
    require(delegated == read);
    try {
        RebindingCertificate{write}.attenuate(write, delegated, both);
        throw std::runtime_error("delegated read was escalated to write");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code == ErrorCode::unauthorized_rebinding);
    }
}

void semantic_overlap() {
    TemplateLibrary library;
    library.domain = {{"framework", "sglang"}};
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "output_skip";
    body.implementation = "fixture";
    body.parameters = {"x"};
    body.resources = {{ResourceKind::Thread, "control", true}};
    body.events = {0, 0};
    body.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    auto symbolic = body;
    symbolic.work.front().repeat = Expression::read("x");
    library.definitions.push_back(TemplateDefinition::freeze(std::move(symbolic)));
    library.definitions.push_back(TemplateDefinition::freeze(body));
    for (std::size_t index = 0; index < 2; ++index) {
        auto binding = frame(index, 0);
        binding.guard.branches.push_back(Expression::read(Json::array({"eq", "x", 1})));
        library.entries.push_back({"output_skip", Json::object(), std::move(binding), {{{{"x", 1}}, {}}}});
    }
    const auto chosen = TemplateSelection(library).select("output_skip", Json::object(), {{"x", 1}});
    require(library.frame_address(chosen.frame) == std::min(library.frame_address(library.entries[0].frame),
                                                           library.frame_address(library.entries[1].frame)));
    require(library.entries[0].observations.size() == 1 && library.entries[1].observations.size() == 1);
    const auto proof = library.overlap_qualifications({"a", "b"});
    require(proof.size() == 1 && proof.at(0).at("status") == Json("equivalent"));
    body.work.front().repeat_count = 2;
    library.definitions[1] = TemplateDefinition::freeze(std::move(body));
    try {
        TemplateSelection(library).select("output_skip", Json::object(), {{"x", 1}});
        throw std::runtime_error("different overlap was accepted");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code == ErrorCode::ambiguous_template);
    }
}

void optional_fixed_overlap() {
    for (const bool shared_fixed_name : {false, true}) {
        TemplateLibrary library;
        library.domain = {{"framework", "sglang"}};
        library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
        for (const auto width : {16, 32}) {
            TemplateDefinition body;
            body.role = "output_skip";
            body.implementation = "fixture";
            body.parameters = {"x"};
            body.resources = {{ResourceKind::Thread, "control", true}};
            body.events = {0, 0};
            body.work = {{0, WorkKind::Host, endpoint(0), endpoint(1), {}, width}};
            auto binding = frame(library.definitions.size(), 0);
            if (shared_fixed_name || width == 32) {
                body.parameters.insert("width");
                body.fixed.insert("width");
                binding.constants["width"] = width;
            }
            library.definitions.push_back(TemplateDefinition::freeze(std::move(body)));
            library.entries.push_back({"output_skip", Json::object(), std::move(binding), {}});
        }
        const auto check = [](const auto & operation) {
            try {
                operation();
            } catch (const DiagnosticError & error) {
                require(error.diagnostic().code == ErrorCode::ambiguous_template);
                return;
            }
            throw std::runtime_error("public call ambiguity was hidden");
        };
        check([&] { library.overlap_qualifications({"a", "b"}); });
        library.entries.front().observations.insert({{{"x", 1}}, {}});
        check([&] { TemplateSelection(library).select("output_skip", Json::object(), {{"x", 1}}); });
    }
}

void visible_slot_effects() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    auto body = leaf(true);
    body.ports = {
        {"state", Direction::Input, PortUse::Control, Relation::State, endpoint(0), {}},
        {"state", Direction::Output, PortUse::Control, Relation::State, endpoint(3), {}},
    };
    body.slot_accesses = {{"token", StateAccess::Read, "selected", endpoint(1), endpoint(2), {}}};
    library.definitions.push_back(TemplateDefinition::freeze(body));
    body.slot_accesses.at(0).access = StateAccess::Write;
    library.definitions.push_back(TemplateDefinition::freeze(body));
    auto binding = frame(0, 2);
    binding.state.slots = {"local"};
    binding.state_slots = {{0, "local", "slot:token", {StateAccess::Read, StateAccess::Write}}};
    const auto read = library.interface_preimage(binding);
    binding.definition = 1;
    const auto write = library.interface_preimage(binding);
    require(read.at("boundary_effects").at(0).at("mode") == Json("read"));
    require(write.at("boundary_effects").at(0).at("mode") == Json("write"));
    require(content_id(DigestDomain::interface, read).value() != content_id(DigestDomain::interface, write).value());

    auto child = binding;
    const auto parent_read = [&] {
        TemplateDefinition parent;
        parent.role = "query";
        parent.implementation = "fixture";
        parent.resources = body.resources;
        parent.children.push_back({library.call_interface(child), {}, {}});
        const auto index = library.definitions.size();
        library.definitions.push_back(TemplateDefinition::freeze(std::move(parent)));
        auto owner = frame(index, 0);
        owner.state_slots = binding.state_slots;
        owner.children.push_back(child);
        return library.interface_preimage(owner);
    };
    const auto child_write = parent_read();
    child.definition = 0;
    const auto child_read = parent_read();
    require(child_read.at("boundary_effects").at(0).at("mode") == Json("read"));
    require(child_write.at("boundary_effects").at(0).at("mode") == Json("write"));
    require(content_id(DigestDomain::interface, child_read).value() != content_id(DigestDomain::interface, child_write).value());
}

void geometry_overlap() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    auto body = leaf(true);
    body.parameters = {"width"};
    body.fixed = body.parameters;
    const auto width = Expression::read("width");
    const TokenRangeRule range{Expression::read(0), Expression::read("new_tokens")};
    const auto packing = std::make_shared<const RowPacking>(RowPacking{"table", Expression::read(1), width, range});
    const auto conflict = [&] {
        try {
            library.overlap_qualifications({"a", "b"});
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code == ErrorCode::ambiguous_template);
            return;
        }
        throw std::runtime_error("different resolved geometry was equivalent");
    };
    const auto put = [&](const TemplateDefinition & definition, std::int64_t first, std::int64_t second) {
        library.definitions = {TemplateDefinition::freeze(definition)};
        auto a = frame(0, definition.ports.size());
        a.constants = {{"width", first}};
        auto b = a;
        b.constants["width"] = second;
        library.entries = {{"output_skip", Json::object(), a, {}}, {"output_skip", Json::object(), b, {}}};
    };
    const auto copy = std::make_shared<const TensorCopy>(TensorCopy{"payload", {"fp16", {Expression::read(4), width}},
                                                                    2, "runner", "fixture", "h2d"});
    body.work = {{0, WorkKind::Transfer, endpoint(0), endpoint(1), copy}};
    put(body, 64, 128);
    require(copy->bytes({{"width", 64}}) == 512 && copy->bytes({{"width", 128}}) == 1024);
    conflict();
    require(copy->bytes({{"width", 0}}) == 0);
    put(body, 64, INT64_MAX);
    require(library.overlap_qualifications({"a", "b"}).at(0).at("status") == Json("unproven_template"));
    put(body, -1, 64);
    require(library.overlap_qualifications({"a", "b"}).at(0).at("status") == Json("unproven_template"));
    body.fixed.clear();
    put(body, 0, 0);
    for (auto & entry : library.entries) entry.frame.constants.clear();
    require(library.overlap_qualifications({"a", "b"}).at(0).at("status") == Json("unproven_template"));
    body.fixed = body.parameters;
    body.work.clear();
    body.ports[0].use = PortUse::Data;
    body.ports[0].tensor = TensorRule{"fp16", {Expression::read(17)}, packing};
    put(body, 16, 32);
    require(library.overlap_qualifications({"a", "b"}).at(0).at("status") == Json("unproven_template"));
    const Json rows{{"members", Json::array({Json{{"id", "row"}, {"context_tokens", 0}, {"new_tokens", 17}}})}};
    bool bounded = false;
    try { packing->bind(rows, {{"width", 16}}, {17}); }
    catch (const std::invalid_argument &) { bounded = true; }
    require(bounded && packing->bind(rows, {{"width", 32}}, {17}).size() == 1);
    body.ports[0].tensor->shape = {Expression::read(33)};
    put(body, 16, 32);
    require(library.overlap_qualifications({"a", "b"}).at(0).at("status") == Json("unproven_template"));
    body.ports[0].tensor->shape = {Expression::read(16)};
    put(body, 16, 32);
    conflict();

    body.ports[0].tensor.reset();
    body.ports[0].use = PortUse::Control;
    body.fixed.clear();
    put(body, 0, 0);
    for (auto & entry : library.entries) entry.frame.constants.clear();
    library.entries[0].frame.guard.extents = Expression::read(Json::array({"le", 1, "width"}));
    library.entries[1].frame.guard.extents = Expression::read(Json::array({"le", 2, "width"}));
    const auto address = [&] {
        return library.frame_address(TemplateSelection(library).select("output_skip", Json::object(), {{"width", 2}}).frame);
    };
    const auto expected = std::min(library.frame_address(library.entries[0].frame), library.frame_address(library.entries[1].frame));
    require(address() == expected);
    std::ranges::reverse(library.entries);
    require(address() == expected);
}

void anonymous_exits() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    auto body = leaf(true);
    body.ports.clear();
    library.definitions.push_back(TemplateDefinition::freeze(body));
    std::ranges::reverse(body.exports);
    library.definitions.push_back(TemplateDefinition::freeze(body));
    auto first = library.call_interface(frame(0, 0));
    auto second = library.call_interface(frame(1, 0));
    require(!first.compatible_export(0, second));
    require(!first.compatible_export(1, second));
    first.exports.pop_back();
    second.exports.pop_back();
    require(first.compatible_export(0, second) == 0);
}

void member_causality() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Service, "member", false}, 0, "fixture"}};
    TemplateDefinition child;
    child.role = "member";
    child.implementation = "fixture";
    child.resources = {library.resources[0]};
    child.events = {0, 0};
    child.exports = {endpoint(0), endpoint(1)};
    child.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    child.ports = {{"call.enter", Direction::Input, PortUse::Control, Relation::Control, endpoint(0), {}},
                   {"call.return", Direction::Output, PortUse::Control, Relation::Control, endpoint(1), {}}};
    library.definitions.push_back(TemplateDefinition::freeze(child));
    child.work.clear();
    library.definitions.push_back(TemplateDefinition::freeze(child));
    auto root = frame(2, 2);
    root.children = {frame(0, 2), frame(1, 2)};
    TemplateDefinition body = child;
    body.exports.clear();
    for (const auto & binding : root.children) body.children.push_back({library.call_interface(binding), {}, {}});
    const Json a{{"child_slot", 0}, {"guard", Json::array({"eq", "row.branch", 0})}, {"results", Json::object()}};
    const Json b{{"child_slot", 1}, {"guard", Json::array({"eq", "row.branch", 1})}, {"results", Json::object()}};
    Json document{{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
                  {"body", Json::array({a, b})}, {"results", Json::object()}, {"reductions", Json::object()}};
    body.member_edges = {{{endpoint(0), {0, 0, false}, Relation::Order}, false},
                         {{{1, 0, false}, endpoint(1), Relation::Order}, false}};
    body.map_members = MapMembers::read(document);
    library.definitions.push_back(TemplateDefinition::freeze(body));
    const auto rejects = [&](ErrorCode wanted) {
        try { library.call_interface(root); }
        catch (const DiagnosticError & error) { require(error.diagnostic().code == wanted); return; }
        throw std::runtime_error("mapped interface overstated branch causality");
    };
    rejects(ErrorCode::unproven_template);
    body.edges.push_back({endpoint(1), endpoint(0), Relation::Control});
    library.definitions[2] = TemplateDefinition::freeze(body);
    rejects(ErrorCode::cycle);

    body.edges.clear();
    document["body"] = Json::array({a});
    body.map_members = MapMembers::read(document);
    library.definitions[2] = TemplateDefinition::freeze(body);
    rejects(ErrorCode::unproven_template); // K=1 connects in/out, but two parallel occurrences have no adjacency.

    auto alternate = *library.definitions[0];
    alternate.ports[0].name = "b.enter";
    alternate.ports[1].name = "b.return";
    library.definitions[1] = TemplateDefinition::freeze(alternate);
    body.children[1].contract = library.call_interface(root.children[1]);
    document["body"] = Json::array({a, b});
    body.map_members = MapMembers::read(document);
    body.member_edges[1].edge.source.child = 1;
    body.member_edges.push_back({{{1, 0, false}, {0, 1, false}, Relation::Order}, true});
    body.edges.push_back({endpoint(1), endpoint(0), Relation::Control});
    library.definitions[2] = TemplateDefinition::freeze(body);
    rejects(ErrorCode::cycle); // Only the mixed [A, B] sequence closes the reverse root edge.

    library.resources[0].serial = true;
    auto serial = *library.definitions[0];
    serial.resources[0].serial = true;
    library.definitions[0] = TemplateDefinition::freeze(serial);
    root.children.resize(1);
    body.children.resize(1);
    body.children[0].contract = library.call_interface(root.children[0]);
    body.resources[0].serial = true;
    body.edges.clear();
    body.member_edges = {{{endpoint(0), {0, 0, false}, Relation::Order}, false},
                         {{{1, 0, false}, endpoint(1), Relation::Order}, false}};
    document["body"] = Json::array({a});
    body.map_members = MapMembers::read(document);
    Json work{{"members", Json::array()}};
    for (auto id : {"first", "second"})
        work["members"].push_back({{"id", id}, {"branch", 0}, {"new_tokens", 1}, {"context_tokens", 0}});
    for (auto adjacent : {false, true}) {
        if (adjacent) body.member_edges.push_back({{{0, 0, false}, {0, 0, false}, Relation::Order}, true});
        library.definitions[2] = TemplateDefinition::freeze(body);
        try {
            library.expand_members(root, work);
            throw std::runtime_error("invalid serial member chain was accepted");
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code == ErrorCode::invalid_reference);
        }
    }
    body.member_edges.back().edge.source.event = 1;
    library.definitions[2] = TemplateDefinition::freeze(body);
    require(library.expand_members(root, work).children.size() == 2);
}

void positional_member_causality() {
    TemplateLibrary library;
    library.domain = {{"implementation", Json::object()}};
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "member", false}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "member";
    body.implementation = "fixture";
    body.resources = {library.resources[0]};
    body.events = {0, 0};
    body.exports = {endpoint(0), endpoint(1)};
    body.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    library.definitions.push_back(TemplateDefinition::freeze(body));
    body.work.clear();
    auto root = frame(1, 0);
    root.children = {frame(0, 0), frame(0, 0)};
    for (const auto & binding : root.children) body.children.push_back({library.call_interface(binding), {}, {}});
    const auto branch = [](Json slot, Json guard) {
        return Json{{"child_slot", std::move(slot)}, {"guard", std::move(guard)}, {"results", Json::object()}};
    };
    Json document{{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
                  {"results", Json::object()}, {"reductions", Json::object()}};
    const auto initial = Json::array({"eq", "i", 0}), subsequent = Json::array({"le", 1, "i"});
    const MemberEdge incoming{{endpoint(0), {0, 1, false}, Relation::Control}, false};
    const MemberEdge outgoing{{{1, 0, false}, endpoint(1), Relation::Control}, false};
    body.edges = {{endpoint(1), endpoint(0), Relation::Control}};
    body.member_edges = {incoming, outgoing, {{{1, 1, false}, {0, 0, false}, Relation::Control}, true}};
    library.definitions.push_back(nullptr);
    library.entries.push_back({"query", Json::object(), root, {}});
    const auto install = [&](Json branches) {
        document["body"] = std::move(branches);
        body.map_members = MapMembers::read(document);
        library.definitions[1] = TemplateDefinition::freeze(body);
    };
    const auto rejects = [&](ErrorCode wanted) {
        try { TemplateLibrary::read(library.document()); }
        catch (const DiagnosticError & error) { require(error.diagnostic().code == wanted); return; }
        throw std::runtime_error("mapped interface accepted inconsistent causality");
    };
    install(Json::array({branch(0, initial), branch(1, subsequent)}));
    auto accepted = TemplateLibrary::read(library.document());
    const Parameters parameters;
    const auto environment = std::make_shared<const Json>(Json::object());
    Json work{{"members", Json::array()}};
    for (int size = 1; size <= 3; ++size) {
        work["members"].push_back({{"id", std::to_string(size)}, {"new_tokens", 1}, {"context_tokens", 0}});
        const auto selected = TemplateSelection(accepted).select("query", Json::object(), parameters, {}, work);
        const GraphInvocation invoke{parameters, accepted.resources, std::make_shared<const Json>(work), "position",
                                     environment, accepted.domain, {}};
        require(accepted.instantiate(selected, invoke).scopes.size() == static_cast<std::size_t>(size + 1));
    }
    install(Json::array({branch(1, initial), branch(0, subsequent)}));
    rejects(ErrorCode::cycle);
    install(Json::array({branch(nullptr, initial), branch(1, Json::array({"eq", "i", 1})),
                         branch(0, Json::array({"le", 2, "i"}))}));
    rejects(ErrorCode::unproven_template);

    body.edges.clear();
    body.member_edges = {incoming, {{{1, 1, false}, endpoint(1), Relation::Control}, false}};
    install(Json::array({branch(nullptr, initial), branch(1, subsequent)}));
    require(body.map_members->expand(work).children.front().index == 1);
    rejects(ErrorCode::unproven_template); // A later input can emit the first member and add a root path.
    install(Json::array({branch(1, 1)}));
    rejects(ErrorCode::unproven_template);
    body.member_edges.clear();
    install(Json::array({branch(1, 1)}));
    accepted = TemplateLibrary::read(library.document());
    require(accepted.call_interface(root).causality.empty());
    body.children.pop_back();
    library.entries[0].frame.children.pop_back();
    body.member_edges = {{{endpoint(0), {0, 0, false}, Relation::Control}, false},
                         {{{1, 0, false}, endpoint(1), Relation::Control}, false}};
    body.empty_members_no_effects = true;
    install(Json::array({branch(0, 1)}));
    accepted = TemplateLibrary::read(library.document());
    require(accepted.call_interface(accepted.entries[0].frame, true).causality.empty());
    require(accepted.call_interface(accepted.entries[0].frame).causality.size() == 1);
}

void copy_candidate_selection() {
    constexpr auto large = std::int64_t{1} << 60;
    TemplateLibrary library;
    library.domain = {{"implementation", Json::object()}};
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Service, "copy", false}, 0, "fixture"}};
    TemplateDefinition plain;
    plain.role = "query";
    plain.implementation = "fixture";
    plain.resources = {library.resources[0]};
    plain.events = {0, 0};
    plain.parameters = {"width"};
    auto copy = plain;
    copy.work = {{0, WorkKind::Transfer, endpoint(0), endpoint(1), std::make_shared<const TensorCopy>(
        TensorCopy{"payload", {"fp16", {Expression::read(4), Expression::read("width")}, {}},
                   2, "runner", "fixture", "h2d"})}};
    library.definitions = {TemplateDefinition::freeze(plain), TemplateDefinition::freeze(copy)};
    auto guarded = frame(0, 0);
    guarded.guard.extents = Expression::read(Json::array({"le", "width", 16}));
    copy.children = {{library.call_interface(guarded), {{"width", Expression::read("width")}}, {}}};
    library.definitions.push_back(TemplateDefinition::freeze(copy));
    auto a = frame(2, 0), b = frame(0, 0);
    a.guard.extents = Expression::read(Json::array({"le", 0, "width"}));
    b.guard.extents = Expression::read(Json::array({"le", large, "width"}));
    a.children = {guarded};
    const Parameters small{{"width", 4}}, wide{{"width", large}};
    library.entries = {{"query", Json::object(), a, {}}, {"query", Json::object(), b, {{wide, {}}}}};
    const auto select = [&](const TemplateLibrary & from, const Parameters & width, const Json & work = Json::object()) {
        return TemplateSelection(from).select("query", Json::object(), width, {}, work).frame.definition;
    };
    const auto read = [&] { return TemplateLibrary::read(library.document()); };
    auto valid = read();
    require(select(valid, wide) == b.definition && select(valid, small) == a.definition);
    library.entries[0].frame.children[0].guard.extents = Expression::read(1);
    require(select(read(), wide) == b.definition); // Same-family fallback after root copy overflow.
    library.entries[1].frame.site = "fallback";
    require(select(read(), wide) == b.definition); // Different root family.

    auto map = plain;
    map.children = {{library.call_interface(a), {{"width", Expression::read("new_tokens")}}, {}}};
    map.map_members = MapMembers::read({{"input", "members"}, {"member_slot", "row"}, {"index_slot", "i"},
        {"body", Json::array({Json{{"child_slot", 0}, {"guard", 1}, {"results", Json::object()}}})},
        {"results", Json::object()}, {"reductions", Json::object()}});
    library.definitions.push_back(TemplateDefinition::freeze(map));
    library.entries[0].frame = frame(3, 0);
    auto & mapped = library.entries[0].frame.children.emplace_back(a);
    const Json members = Json::array({Json{{"id", "a"}, {"new_tokens", large}, {"context_tokens", 0}}});
    const Json work{{"members", members}};
    library.entries[1].observations = {ObservedArguments::capture(wide, members.elements())};
    valid = read();
    require(std::holds_alternative<TemplateGap>(TemplateSelection(valid).select_result("query", Json::object(), small, {}, work)));
    mapped.children[0].guard.extents = Expression::read(1);
    require(select(read(), wide, work) == b.definition); // An emitted member's copy cannot disqualify its sibling root.

    library.entries = {{"query", Json::object(), frame(1, 0), {}}};
    try { select(read(), wide); }
    catch (const DiagnosticError & error) {
        require(error.diagnostic().code == ErrorCode::overflow && error.diagnostic().pointer == "/copy/operand_bytes");
        return;
    }
    throw std::runtime_error("sole overflowing copy was accepted");
}

void fixed_child_overlap() {
    TemplateLibrary library;
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    TemplateDefinition child;
    child.role = "member";
    child.implementation = "fixture";
    child.resources = {{ResourceKind::Thread, "control", true}};
    child.events = {0, 0};
    child.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    library.definitions.push_back(TemplateDefinition::freeze(child));
    child.work[0].repeat_count = 2;
    library.definitions.push_back(TemplateDefinition::freeze(child));
    TemplateDefinition parent;
    parent.role = "output_skip";
    parent.implementation = "fixture";
    parent.resources = child.resources;
    parent.children.push_back({library.call_interface(frame(0, 0)), {}, {}});
    library.definitions.push_back(TemplateDefinition::freeze(parent));
    for (std::size_t index = 0; index != 2; ++index) {
        auto root = frame(2, 0);
        root.children.push_back(frame(index, 0));
        library.entries.push_back({"output_skip", Json::object(), std::move(root), {}});
    }
    try {
        library.overlap_qualifications({"a", "b"});
    } catch (const DiagnosticError & error) {
        require(error.diagnostic().code == ErrorCode::ambiguous_template);
        library.entries[1].frame.children[0].guard.extents = Expression::read(0);
        require(library.overlap_qualifications({"a", "b"}).at(0).at("status") == Json("unproven_template"));
        return;
    }
    throw std::runtime_error("fixed child ambiguity was not checked");
}

void qualified_leaf() {
    TemplateLibrary simple;
    simple.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    TemplateDefinition body;
    body.role = "output_skip";
    body.implementation = "reader";
    body.resources = {{ResourceKind::Thread, "control", true}};
    body.events = {0, 0};
    body.slot_accesses = {{"request", StateAccess::Read, "selected", endpoint(0), endpoint(1), {}}};
    const auto read = TemplateDefinition::freeze(std::move(body));
    simple.definitions.push_back(read);
    auto frame_grant = frame(0, 0);
    frame_grant.state.slots = {"local"};
    frame_grant.state_slots = {{0, "local", "slot:request", {StateAccess::Read, StateAccess::Write}}};
    simple.entries.push_back({"grant", Json::object(), frame_grant, {}});
    const TemplateEntry source{"output_skip", Json::object(), frame_grant, {}};
    const std::vector<std::size_t> bindings{0};
    const auto imported = TemplateLeafImports(simple).add(read, source, bindings, simple.resources);
    require(imported.has_value());
    const auto & derived = simple.entries.at(*imported);
    require(derived.frame.state_slots.front().permissions == std::set{StateAccess::Read});

    auto unowned = simple;
    unowned.domain = {{"framework", "sglang"}};
    unowned.entries.back().frame.state_slots.front().owner_scope = 1;
    unowned.entries.back().frame.rebinding.reset();
    try {
        unowned.validate_observations();
        throw std::runtime_error("state access accepted a slot belonging to another scope");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code == ErrorCode::invalid_reference);
    }

    auto requested = *read;
    requested.slot_accesses.front().access = StateAccess::Write;
    const auto write = TemplateDefinition::freeze(std::move(requested));
    try {
        TemplateLeafImports(simple).add(write, derived, bindings, simple.resources);
        throw std::runtime_error("closed leaf escalated delegated read");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code == ErrorCode::unauthorized_rebinding);
    }
}

void mapped_members() {
    auto reductions = Json::object();
    for (const auto op : {"count", "sum", "min", "max", "all", "any"})
        reductions[op] = {{"op", op}, {"result", std::string_view(op) == "all" || std::string_view(op) == "any"
                                                  ? "grammar" : "value"}};
    auto branches = Json::array();
    for (std::size_t child = 0; child != 2; ++child)
        branches.push_back({{"child_slot", child}, {"guard", Json::array({"eq", "row.grammar", child})},
                            {"results", Json{{"value", "row.value"}, {"grammar", "row.grammar"}}}});
    const auto map = MapMembers::read({{"input", "members"}, {"member_slot", "row"}, {"index_slot", "index"},
                                      {"body", branches}, {"results", Json{{"value", "int64"}, {"grammar", "bool"}}},
                                      {"reductions", reductions}});
    TemplateLibrary library;
    library.domain = Json::object();
    library.resources = {{{ResourceKind::Service, "member", false}, 0, "fixture"}};
    for (const auto kind : {"grammar", "to_finish"}) {
        TemplateDefinition alternative;
        alternative.role = "allocation_member";
        alternative.implementation = kind;
        alternative.events = {0, 0};
        alternative.resources = {{ResourceKind::Service, "member", false}};
        alternative.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
        library.definitions.push_back(TemplateDefinition::freeze(std::move(alternative)));
    }
    TemplateDefinition parent;
    parent.role = "output_skip";
    parent.implementation = "fixture";
    parent.events = {0, 0};
    parent.resources = {{ResourceKind::Service, "member", false}};
    parent.map_members = map;
    TemplateEntry entry{"output_skip", Json::object(), frame(2, 0), {}};
    for (std::size_t child = 0; child < 2; ++child) {
        auto bound = frame(child, 0);
        parent.children.push_back({library.call_interface(bound), {}, {}});
        entry.frame.children.push_back(std::move(bound));
    }
    library.definitions.push_back(TemplateDefinition::freeze(std::move(parent)));
    const auto environment = std::make_shared<const Json>(Json::object());
    const Parameters parameters{};
    for (const auto size : {0, 1, 2, 4}) {
        auto work = Json{{"members", Json::array()}};
        for (int index = 0; index < size; ++index)
            work["members"].push_back({{"grammar", index % 2 == 0}, {"value", index + 1},
                                       {"id", std::to_string(index)}, {"context_tokens", 0}, {"new_tokens", 1}});
        const auto result = map.expand(work);
        require(result.children.size() == static_cast<std::size_t>(size));
        require(result.reductions.at("count") == Json(size));
        require(result.reductions.at("sum") == Json(size * (size + 1) / 2));
        require(result.reductions.at("all") == Json(size <= 1));
        require(result.reductions.at("any") == Json(size != 0));
        if (size == 0)
            require(result.reductions.at("min").is_null() && result.reductions.at("max").is_null());
        for (std::size_t index = 0; index < result.children.size(); ++index)
            require(result.children[index].index == index && result.children[index].child_slot == 1 - index % 2);
        const GraphInvocation call{parameters, library.resources, std::make_shared<const Json>(work),
                                   "member-fixture", environment, library.domain, {}};
        std::vector<TemplateInterval> origins;
        const auto graph = library.instantiate(entry, call, &origins);
        require(graph.edges.empty() && graph.work.size() == result.children.size());
        require(graph.scopes.size() == result.children.size() + 1 && origins.size() == result.children.size());
        for (std::size_t index = 0; index < origins.size(); ++index)
            require(!origins[index].legacy && origins[index].definition == result.children[index].child_slot);
    }
    auto values = Json::array();
    for (const auto value : {std::numeric_limits<std::int64_t>::max(), std::int64_t{1}, std::int64_t{-1}})
        values.push_back({{"grammar", false}, {"value", value}});
    try {
        map.expand({{"members", values}});
        throw std::runtime_error("member sum silently overflowed");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().code == ErrorCode::overflow);
    }
    auto isolated = *library.definitions.at(2);
    auto declared = map.document();
    declared["input"] = "prebuilt_members";
    isolated.map_members = MapMembers::read(declared);
    isolated.empty_members_no_effects = true;
    isolated.parameters.insert("scale");
    isolated.work = {{0, WorkKind::Host, endpoint(0), endpoint(1), {}, 1,
                      Expression::read(Json::array({"mul", 2, "scale"}))}};
    library.definitions[2] = TemplateDefinition::freeze(std::move(isolated));
    const Parameters overflow{{"scale", std::numeric_limits<std::int64_t>::max()}};
    const auto call_work = std::make_shared<const Json>(Json{{"members", Json::array({values.at(0)})},
                                                             {"prebuilt_members", Json::array()}});
    const GraphInvocation call{overflow, library.resources, call_work, "empty", environment, library.domain, {}};
    const auto graph = library.instantiate(entry, call);
    require(graph.work.empty() && graph.edges.empty() && graph.events.size() == 1);

    TemplateDefinition invalid_parent;
    invalid_parent.role = "output_skip";
    invalid_parent.implementation = "fixture";
    invalid_parent.resources = library.definitions[2]->resources;
    invalid_parent.children.push_back({library.call_interface(entry.frame), {{"scale", Expression::read(1)}}, {}});
    library.definitions.push_back(TemplateDefinition::freeze(std::move(invalid_parent)));
    auto root = frame(3, 0);
    root.children.push_back(entry.frame);
    library.domain = {{"implementation", Json::object()}};
    library.entries = {{"output_skip", Json::object(), root, {}}};
    try {
        library.validate_observations();
        throw std::runtime_error("a nested map was accepted");
    } catch (const DiagnosticError & failure) {
        require(failure.diagnostic().pointer == "/map_members");
    }
}

void recursive_certificates() {
    TemplateLibrary library;
    library.domain = {{"framework", "sglang"}};
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "control"},
                         {{ResourceKind::Thread, "control", true}, 0, "peer"}};
    const StateSlot local{0, "request-pool", "slot:token", {StateAccess::Read, StateAccess::Write}};
    auto read_only = local;
    read_only.permissions = {StateAccess::Read};
    auto proof = RebindingCertificate{};
    proof.states = {{read_only, local.permissions, local.permissions}};
    proof.source_resources = proof.target_resources = {library.resources[0]};
    proof.pool_generations = {{local.state_domain, 7}};

    TemplateDefinition read;
    read.role = "query";
    read.implementation = "recursive";
    read.resources = {library.resources[0]};
    read.events = {0, 0};
    read.work = {{0, WorkKind::Host, endpoint(0), endpoint(1)}};
    read.slot_accesses = {{"token", StateAccess::Read, "selected", endpoint(0), endpoint(1), {}}};
    library.definitions.push_back(TemplateDefinition::freeze(read));
    auto leaf = frame(0, 0);
    leaf.state.slots = {local.state_domain};
    leaf.state_slots = {read_only};
    leaf.pool_generations = proof.pool_generations;
    leaf.rebinding = proof;

    TemplateDefinition call;
    call.role = read.role;
    call.implementation = read.implementation;
    call.resources = read.resources;
    call.children.push_back({library.call_interface(leaf), {}, {}});
    library.definitions.push_back(TemplateDefinition::freeze(call));
    auto middle = frame(1, 0);
    middle.state_slots = {read_only};
    middle.pool_generations = proof.pool_generations;
    middle.rebinding = proof;
    middle.children.push_back(leaf);
    call.children.front().contract = library.call_interface(middle);
    library.definitions.push_back(TemplateDefinition::freeze(call));
    auto outer = frame(2, 0);
    outer.children.push_back(middle);
    library.entries.push_back({"query", Json::object(), outer, {}});
    library.validate_observations();
    const Parameters parameters;
    const auto work = std::make_shared<const Json>(Json{{"selected", std::vector<std::string>{"id"}}});
    const auto environment = std::make_shared<const Json>(Json{{"pool_generations", proof.pool_generations}});
    const GraphInvocation invocation{parameters, library.resources, work, "rebind", environment, library.domain, {}, {},
                                     {{local.state_domain, local.state_domain}}};
    require(library.instantiate(library.entries[0], invocation).scopes.back().slot_accesses.front().value.access == StateAccess::Read);
    auto placed = invocation;
    placed.pools[local.state_domain] = "participant/rank0";
    placed.verified_pool_owners = placed.pools;
    require(library.instantiate(library.entries[0], placed).scopes.back().slot_accesses.front().value.pool == "participant/rank0");
    const auto deny = [](const auto & function) {
        try {
            function();
        } catch (const DiagnosticError & error) {
            require(error.diagnostic().code == ErrorCode::unauthorized_rebinding);
            return;
        }
        throw std::runtime_error("unauthorized rebinding passed");
    };

    auto bad = library;
    auto inherited = library;
    auto & late = inherited.entries[0].frame.children[0].children[0];
    late.rebinding.reset();
    late.state_input = "late";
    auto local_input = invocation;
    local_input.state_inputs.emplace("late", late.state);
    inherited.validate_observations();
    require(inherited.instantiate(inherited.entries[0], local_input).scopes.back().slot_accesses.front().value.pool == local.state_domain);
    local_input.pools["other"] = "other";
    local_input.state_inputs.at("late").slots = {"other"};
    deny([&] { inherited.instantiate(inherited.entries[0], local_input); });

    auto kv = inherited;
    auto reader = *kv.definitions[0];
    reader.slot_accesses.clear();
    reader.kv_accesses = {{StateAccess::Read, {Expression::read(0), Expression::read(1)}, endpoint(0), endpoint(1)}};
    reader.exports = {endpoint(0), endpoint(1)};
    kv.definitions[0] = TemplateDefinition::freeze(reader);
    auto owning_call = *kv.definitions[1];
    owning_call.events = {0, 0};
    owning_call.kv_accesses = reader.kv_accesses;
    owning_call.edges = {{endpoint(0), exported(0), Relation::Order}, {exported(1), endpoint(1), Relation::Order}};
    owning_call.children[0].contract = kv.call_interface(frame(0, 0));
    kv.definitions[1] = TemplateDefinition::freeze(std::move(owning_call));
    auto & ancestor = kv.entries[0].frame.children[0];
    auto & dependent = ancestor.children[0];
    for (auto * owner : {&ancestor, &dependent}) {
        owner->state_slots[0].slot_name = "kv:1";
        owner->state = {{{local.state_domain, 1, {64, 16, 32}}}, {}};
    }
    ancestor.rebinding->states[0].grant = ancestor.state_slots[0];
    auto parent_body = *kv.definitions[2];
    parent_body.children[0].contract = kv.call_interface(ancestor);
    kv.definitions[2] = TemplateDefinition::freeze(parent_body);
    auto actual = invocation;
    actual.state_inputs.emplace("late", dependent.state);
    kv.verify_rebindings(kv.entries[0].frame, &actual);
    ++actual.state_inputs.at("late").kv[0].layer;
    deny([&] { kv.verify_rebindings(kv.entries[0].frame, &actual); });
    actual.state_inputs.at("late") = dependent.state;
    actual.state_inputs.at("late").kv[0].slice = {64, 32, 48};
    deny([&] { kv.verify_rebindings(kv.entries[0].frame, &actual); });
    dependent.state.kv[0].slice = {64, 32, 48};
    deny([&] { kv.verify_rebindings(kv.entries[0].frame); });
    dependent.state.kv[0].slice = {64, 16, 32};
    dependent.rebinding = ancestor.rebinding;
    actual.state_inputs.at("late") = dependent.state;
    actual.work = std::make_shared<const Json>(Json{{"members", Json::array({
        Json{{"id", "a"}, {"new_tokens", 1}, {"context_tokens", 0}}})}});
    kv.validate_observations();
    require(kv.instantiate(kv.entries[0], actual).scopes.back().kv_accesses.front().value.slice.begin == 16);
    dependent.state.kv[0].slice = {64, 32, 48};
    actual.state_inputs.at("late") = dependent.state;
    deny([&] { TemplateLibrary::read(kv.document()); });
    deny([&] { kv.instantiate(kv.entries[0], actual); });

    auto relay_body = *kv.definitions[1];
    relay_body.events.clear();
    relay_body.edges.clear();
    relay_body.kv_accesses.clear();
    relay_body.exports = {exported(0), exported(1)};
    auto relay = frame(kv.definitions.size(), 0);
    relay.state_slots = ancestor.state_slots;
    relay.pool_generations = ancestor.pool_generations;
    relay.rebinding = ancestor.rebinding;
    relay.children.push_back(dependent);
    kv.definitions.push_back(TemplateDefinition::freeze(relay_body));
    auto enclosing = *kv.definitions[1];
    enclosing.children[0].contract = kv.call_interface(relay);
    kv.definitions[1] = TemplateDefinition::freeze(enclosing);
    ancestor.children[0] = std::move(relay);
    deny([&] { TemplateLibrary::read(kv.document()); });
    deny([&] { kv.instantiate(kv.entries[0], actual); });
    auto & relayed = ancestor.children[0].children[0];
    relayed.state.kv[0].slice = {64, 16, 32};
    actual.state_inputs.at("late") = relayed.state;
    kv.validate_observations();
    require(kv.instantiate(kv.entries[0], actual).scopes.back().kv_accesses.front().value.slice.begin == 16);
    auto & rebound = bad.entries[0].frame.children[0].children[0];
    rebound.rebinding->states[0].grant.permissions = {StateAccess::Write};
    read.slot_accesses.front().access = StateAccess::Write;
    bad.definitions[0] = TemplateDefinition::freeze(read);
    deny([&] { bad.validate_observations(); });
    deny([&] { bad.instantiate(bad.entries[0], invocation); });
    const auto before = library.document();
    std::vector<TemplateLibrary *> libraries{&library, &bad};
    deny([&] { TemplateLibrary::link_local_implementations(libraries); });
    require(library.document() == before);

    auto stale = invocation;
    stale.environment = std::make_shared<const Json>(Json{{"pool_generations", Json{{local.state_domain, 8}}}});
    deny([&] { library.instantiate(library.entries[0], stale); });
    placed.environment = std::make_shared<const Json>(Json{{"pool_generations", Json{{"participant/rank0", 8}}}});
    deny([&] { library.instantiate(library.entries[0], placed); });
    rebound = leaf;
    rebound.pool_generations[local.state_domain] = 8;
    deny([&] { bad.verify_rebindings(bad.entries[0].frame); });
    const std::vector<Resource> distinct{library.resources[0], library.resources[1]};
    const std::vector<Resource> collapsed{library.resources[0], library.resources[0]};
    deny([&] { RebindingCertificate::verify_resources(distinct, collapsed); });
    deny([&] { RebindingCertificate::verify_resources(collapsed, distinct); });
    bad.definitions[0] = library.definitions[0];
    rebound = leaf;
    rebound.bindings = {{"participant_role", "sender"}, {"direction", "send"}};
    rebound.communication = CommunicationGroup{"channel", "transfer", {0, 1}, {0, 1}, 0, 0};
    rebound.rebinding->communication = RebindingCertificate::group(*bad.definitions[0], rebound);
    bad.verify_rebindings(bad.entries[0].frame);
    for (const auto field : {"participant_role", "direction"}) {
        const auto original = rebound.bindings.at(field);
        rebound.bindings[field] = "receive";
        deny([&] { bad.verify_rebindings(bad.entries[0].frame); });
        rebound.bindings[field] = original;
    }
    rebound.communication->members = {0, 2};
    rebound.communication->required = {0, 2};
    deny([&] { bad.verify_rebindings(bad.entries[0].frame); });
}

} // namespace

int main() {
    guards_and_permissions();
    semantic_overlap();
    optional_fixed_overlap();
    visible_slot_effects();
    geometry_overlap();
    anonymous_exits();
    member_causality();
    positional_member_causality();
    copy_candidate_selection();
    fixed_child_overlap();
    qualified_leaf();
    recursive_certificates();
    mapped_members();
    TemplateLibrary library;
    library.domain = {{"implementation", Json{{"framework_revision", "4e155ecc31af486c2878af4943a41c8378f69525"}}}};
    library.local_domain = Json::object();
    library.resources = {{{ResourceKind::Thread, "control", true}, 0, "fixture"}};
    library.definitions.push_back(TemplateDefinition::freeze(leaf(true)));
    library.definitions.push_back(TemplateDefinition::freeze(leaf(false)));
    const auto binding = frame(0, 5);
    four_way(library, binding);
    require(content_id(DigestDomain::interface, library.interface_preimage(binding)).value()
            != content_id(DigestDomain::interface, library.interface_preimage(frame(1, 5))).value());
    composition(library, 0, true);
    composition(library, 1, false);
    composition(library, 1, false, true);
}
