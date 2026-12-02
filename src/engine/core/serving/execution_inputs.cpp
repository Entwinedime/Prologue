#include "core/serving/execution_inputs.hpp"

#include <algorithm>
#include <fstream>
#include <set>
#include <tuple>
#include <utility>

#include "core/contracts/checked_duration.hpp"
#include "core/contracts/context_values.hpp"
#include "core/graph/graph.hpp"
#include "core/serving/execution/observer.hpp"
#include "core/serving/observer.hpp"

namespace prologue {
namespace {

using Json = StructuredValue;
using Array = Json::Array;
using Object = Json::SortedObject;
constexpr std::size_t max_stream_bytes = 256 * 1024 * 1024;
constexpr std::string_view schema = "prologue.execution_inputs.v2";

Result<TimeWindow> window(const JsonCursor & record) {
    auto fields = record.as<Object>();
    if (!fields) return std::unexpected(fields.error());
    if (auto known = require_fields(**fields, {"begin_ns", "end_ns"}, record.pointer()); !known)
        return std::unexpected(std::move(known.error()));
    auto begin = record.read<std::int64_t>("begin_ns");
    if (!begin) return std::unexpected(begin.error());
    auto end = record.read<std::int64_t>("end_ns");
    if (!end) return std::unexpected(end.error());
    if (*begin < 0 || *end < *begin) return invalid_value("execution condition needs ordered nonnegative nanoseconds", record.pointer());
    return TimeWindow{*begin, *end};
}

Result<ServiceDuration> service(const JsonCursor & record) {
    auto field = record.field("service_ns");
    if (!field) return std::unexpected(field.error());
    if (field->value().is_null()) return std::nullopt;
    auto time = field->read<std::int64_t>();
    if (!time) return std::unexpected(time.error());
    if (*time < 0) return invalid_value("execution service must be nonnegative nanoseconds or unknown", field->pointer());
    return *time;
}

using StateSlot = std::tuple<std::size_t, std::string, std::string>;

Result<StateSlot> state_slot(const JsonCursor & slot, std::size_t scope_count) {
    auto scope = slot.read<std::size_t>("owner_scope");
    if (!scope) return std::unexpected(scope.error());
    auto domain = slot.read<std::string>("state_domain");
    if (!domain) return std::unexpected(domain.error());
    auto name = slot.read<std::string>("slot_name");
    if (!name) return std::unexpected(name.error());
    if (*scope >= scope_count || domain->empty() || name->empty()) return invalid_value("invalid action layout state slot identity", slot.pointer());
    return StateSlot{*scope, *std::move(domain), *std::move(name)};
}

Result<const Json *> validate_layout(const JsonCursor & envelope) {
    auto identity = envelope.field("identity");
    if (!identity) return std::unexpected(identity.error());
    auto digest = content_id(DigestDomain::layout, identity->value());
    if (!digest) return std::unexpected(digest.error());
    if (envelope.value().size() != 2 || envelope.value().find("layout_id") == nullptr ||
        *envelope.value().find("layout_id") != Json(*digest))
        return std::unexpected(Diagnostic{ErrorCode::conflict, envelope.pointer() + "/layout_id", "action layout digest differs"});
    auto version = identity->read<std::string>("schema_version");
    if (!version) return std::unexpected(version.error());
    if (*version != "prologue.action_layout.v2") return invalid_value("unsupported action layout version", identity->pointer());
    auto scopes = identity->as<Array>("scopes");
    if (!scopes) return std::unexpected(scopes.error());
    auto slots = identity->as<Array>("state_slots");
    if (!slots) return std::unexpected(slots.error());
    std::map<StateSlot, std::set<StateAccess>> declared;
    for (const auto & value : **slots) {
        const JsonCursor slot(value, identity->pointer() + "/state_slots");
        auto key = state_slot(slot, (**scopes).size());
        if (!key) return std::unexpected(key.error());
        auto [where, inserted] = declared.try_emplace(*std::move(key));
        if (!inserted) return invalid_value("duplicate action layout state slot", slot.pointer());
        auto permissions = slot.read<std::vector<std::string>>("permissions");
        if (!permissions) return std::unexpected(permissions.error());
        for (const auto & permission : *permissions) {
            auto kind = state_access(permission);
            if (!kind) return std::unexpected(kind.error());
            if (!where->second.insert(*kind).second) return invalid_value("duplicate action layout state permission", slot.pointer());
        }
    }
    auto accesses = identity->as<Array>("state_accesses");
    if (!accesses) return std::unexpected(accesses.error());
    for (const auto & value : **accesses) {
        const JsonCursor access(value, identity->pointer() + "/state_accesses");
        auto slot = access.field("state_slot").and_then([&](const auto & row) { return state_slot(row, (**scopes).size()); });
        if (!slot) return std::unexpected(slot.error());
        auto kind = access.read<std::string>("kind").and_then(state_access);
        if (!kind) return std::unexpected(kind.error());
        auto permission = access.read<std::string>("permission");
        if (!permission) return std::unexpected(permission.error());
        const auto found = declared.find(*slot);
        if (found == declared.end() || *permission != state_access_name(*kind) || !found->second.contains(*kind))
            return std::unexpected(Diagnostic{ErrorCode::invalid_reference, access.pointer(), "undeclared or unauthorized action layout state access"});
    }
    return &identity->value();
}

class RecordReader {
public:
    explicit RecordReader(std::istream & stream) : stream_(stream) {}

    Result<bool> next(std::string & line) {
        line.clear();
        for (;;) {
            if (cursor_ == available_) {
                stream_.read(buffer_.data(), static_cast<std::streamsize>(buffer_.size()));
                if (stream_.bad()) return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot read execution inputs"});
                cursor_ = 0;
                available_ = static_cast<std::size_t>(stream_.gcount());
                if (!available_) return !line.empty();
            }
            const std::string_view block(buffer_.data() + cursor_, available_ - cursor_);
            const auto newline = block.find('\n');
            const auto size = std::min(newline, block.size());
            const auto room = max_json_bytes - line.size();
            line.append(block.substr(0, std::min(size, room)));
            if (size > room)
                return std::unexpected(Diagnostic{ErrorCode::limit, "", "execution input record exceeds byte budget"});
            cursor_ += size;
            if (newline != block.npos) {
                ++cursor_;
                return true;
            }
        }
    }

    bool exhausted() const { return cursor_ == available_ && stream_.eof(); }

private:
    std::istream & stream_;
    std::array<char, 8192> buffer_;
    std::size_t cursor_ = 0, available_ = 0;
};

Result<Json> read_stream(RecordReader & reader, const Json & header, std::size_t header_bytes) {
    const JsonCursor version(header, "/header");
    auto fields = version.as<Object>();
    if (!fields) return std::unexpected(fields.error());
    if (auto known = require_fields(**fields, {"kind", "schema_version", "basis", "actors", "context_values",
                                               "layouts", "ingress_instances"}, "/header"); !known)
        return std::unexpected(std::move(known.error()));
    auto name = version.read<std::string>("schema_version");
    if (!name) return std::unexpected(name.error());
    auto basis = version.read<std::string>("basis");
    if (!basis) return std::unexpected(basis.error());
    if (*name != schema || *basis != "measured") return invalid_value("execution input stream must declare the measured v2 basis", "/header/basis");
    auto groups = version.read_or("actors", std::vector<std::string>{});
    if (!groups) return std::unexpected(groups.error());
    auto actors = Json::object();
    for (const auto & group : *groups) {
        if (group.empty() || !actors.members().try_emplace(group, Json{{"steps", Json::array()}}).second)
            return invalid_value("execution input stream repeats an invalid actor", "/header/actors");
    }
    auto ingress = Json::object();
    const auto instances = version.read_or("ingress_instances", std::vector<std::string>{});
    if (!instances) return std::unexpected(instances.error());
    for (const auto & instance : *instances) {
        if (!ingress.members().try_emplace(instance, Json::array()).second)
            return invalid_value("execution input stream repeats an ingress instance", "/header/ingress_instances");
    }
    auto notifications = Json::array();
    auto transfers = Json::array();
    auto contexts = version.read_or("context_values", Array{});
    if (!contexts) return std::unexpected(contexts.error());
    auto layouts = version.read_or("layouts", Array{});
    if (!layouts) return std::unexpected(layouts.error());
    bool complete = false;
    std::size_t bytes = header_bytes;
    std::string line;
    for (;;) {
        auto next = reader.next(line);
        if (!next) return std::unexpected(next.error());
        if (!*next) break;
        if (line.size() + 1 > max_stream_bytes - bytes)
            return std::unexpected(Diagnostic{ErrorCode::limit, "", "measured execution input stream exceeds byte budget"});
        bytes += line.size() + 1;
        if (complete) return invalid_value("record after execution input end");
        auto parsed = JsonDocument::parse(line);
        if (!parsed) return std::unexpected(parsed.error());
        const JsonCursor row(root_view(*parsed));
        auto kind = row.read<std::string>("kind");
        if (!kind) return std::unexpected(kind.error());
        if (*kind == "end") {
            auto valid = row.read<bool>("complete");
            if (!valid) return std::unexpected(valid.error());
            if (!*valid || row.value().size() != 2) return invalid_value("incomplete execution input stream", "/complete");
            complete = true;
            continue;
        }
        auto record = row.read<Json>("record");
        if (!record) return std::unexpected(record.error());
        if (*kind == "context_value" || *kind == "layout") {
            const auto context = *kind == "context_value";
            auto & dictionary = context ? *contexts : *layouts;
            const auto id = row.read<std::size_t>("id");
            if (!id) return std::unexpected(id.error());
            if (*id != dictionary.size() || row.value().size() != 3 ||
                header.contains(context ? "context_values" : "layouts"))
                return invalid_value("execution input dictionary IDs must be sequential", "/id");
            dictionary.push_back(*std::move(record));
        } else if (*kind == "ingress" || *kind == "step") {
            const auto step = *kind == "step";
            const auto field = row.field(step ? "actor" : "instance");
            if (!field) return std::unexpected(field.error());
            auto owner = [&]() -> Result<std::string> {
                if (field->value().is_type<std::string>()) {
                    auto owner_name = field->read<std::string>();
                    if (owner_name->empty()) return invalid_value("empty execution input record owner", field->pointer());
                    return owner_name;
                }
                auto ordinal = field->read<std::size_t>();
                if (!ordinal) return std::unexpected(ordinal.error());
                const auto & catalog = step ? *groups : *instances;
                if (*ordinal >= catalog.size()) return invalid_value("unknown execution input record owner", field->pointer());
                return catalog[*ordinal];
            }();
            if (!owner) return std::unexpected(owner.error());
            if (row.value().size() != 3) return invalid_value("invalid execution input record fields");
            if (!step) {
                if (header.contains("ingress_instances") && !ingress.contains(*owner))
                    return invalid_value("undeclared execution input ingress instance", field->pointer());
                if (!record->is_object()) return invalid_value("ingress row must contain one round", "/ingress");
                auto & rounds = ingress.members().try_emplace(*std::move(owner), Json::array()).first->second;
                rounds.push_back(*std::move(record));
            } else {
                if (!groups->empty() && !actors.contains(*owner)) return invalid_value("undeclared execution input actor");
                auto & actor = actors.members().try_emplace(*std::move(owner), Json{{"steps", Json::array()}}).first->second;
                actor["steps"].push_back(*std::move(record));
            }
        } else if (row.value().size() == 2 && *kind == "notification") {
            notifications.push_back(*std::move(record));
        } else if (row.value().size() == 2 && *kind == "transfer") {
            transfers.push_back(*std::move(record));
        } else return invalid_value("unsupported execution input record", "/kind");
    }
    if (!complete) return invalid_value("missing complete execution input end record");
    const bool has_ingress = header.contains("ingress_instances") || !ingress.empty();
    Json document{{"actors", std::move(actors)}, {"ingress", has_ingress ? std::move(ingress) : Json{}},
        {"context_values", *std::move(contexts)}, {"notifications", std::move(notifications)},
        {"transfers", std::move(transfers)}};
    if (!layouts->empty() || header.contains("layouts")) document["layouts"] = *std::move(layouts);
    return document;
}

} // namespace

Result<ExecutionInputs> ExecutionInputs::read(const std::filesystem::path & path, ControlObserver * observer) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::unexpected(Diagnostic{ErrorCode::io, "", "cannot open execution inputs " + path.string()});
    std::string line;
    RecordReader reader(stream);
    auto next = reader.next(line);
    if (next && !*next) return invalid_value("empty execution inputs");
    if (!next) return std::unexpected(next.error());
    auto parsed = JsonDocument::parse(line);
    if (parsed && (root_view(*parsed).contains("schema_version") || root_view(*parsed).contains("kind"))) {
        const auto & header = root_view(*parsed);
        if (!header.contains("kind") || header.at("kind") != "header")
            return invalid_value("expected an execution input stream header", "/header/kind");
        auto streamed = read_stream(reader, header, line.size() + 1);
        if (!streamed) return std::unexpected(streamed.error());
        return read(*streamed, observer);
    }
    if (parsed && root_view(*parsed).contains("actors") && line.size() < max_json_bytes &&
        stream.peek() == std::char_traits<char>::eof() && reader.exhausted()) return read(root_view(*parsed), observer);
    auto document = JsonDocument::read(path);
    if (!document) return std::unexpected(document.error());
    return read(root_view(*document), observer);
}

Result<ExecutionInputs> ExecutionInputs::read(const Json & source, ControlObserver * observer) {
    const JsonCursor document(source);
    auto fields = document.as<Object>();
    if (!fields) return std::unexpected(fields.error());
    if (auto known = require_fields(**fields, {"actors", "context_values", "notifications", "transfers", "ingress", "layouts"}, ""); !known)
        return std::unexpected(std::move(known.error()));
    auto contexts = document.as<Array>("context_values");
    if (!contexts) return std::unexpected(contexts.error());
    ExecutionInputs result;
    result.context_values_ = **contexts;
    result.observer_ = observer;
    if (const auto * ingress = source.find("ingress")) {
        if (!ingress->is_null() && !ingress->is_object()) return invalid_value("ingress must be an instance mapping", "/ingress");
        if (ingress->is_object()) {
            for (const auto & [instance, value] : ingress->members()) {
                const auto pointer = append_json_pointer("/ingress", instance);
                auto rounds = JsonCursor(value, pointer).as<Array>();
                if (!rounds) return std::unexpected(rounds.error());
                std::int64_t previous = 0;
                for (const auto & round : **rounds) {
                    const JsonCursor row(round, pointer);
                    auto time = row.read<std::int64_t>("time_ns");
                    if (!time) return std::unexpected(time.error());
                    auto requests = row.read<std::vector<std::string>>("requests");
                    if (!requests) return std::unexpected(requests.error());
                    if (*time < previous || requests->empty())
                        return invalid_value("ingress requires ordered nonnegative times and nonempty request rounds", pointer);
                    previous = *time;
                }
            }
        }
        result.ingress_ = *ingress;
    }
    if (source.contains("layouts")) {
        auto layouts = document.as<Array>("layouts");
        if (!layouts) return std::unexpected(layouts.error());
        if ((**layouts).empty()) return invalid_value("measured action layouts require a nonempty array", "/layouts");
        for (std::size_t index = 0; index < (**layouts).size(); ++index) {
            auto layout = validate_layout(JsonCursor((**layouts)[index], "/layouts/" + std::to_string(index)));
            if (!layout) return std::unexpected(layout.error());
            result.layouts_.push_back((**layouts)[index]);
        }
    }
    auto actors = document.as<Object>("actors");
    if (!actors) return std::unexpected(actors.error());
    if ((**actors).empty()) return invalid_value("execution inputs require participants", "/actors");
    for (const auto & [group, actor] : **actors) {
        const JsonCursor owner(actor, append_json_pointer("/actors", group));
        auto steps = owner.as<Array>("steps");
        if (!steps) return std::unexpected(steps.error());
        if (group.empty() || actor.size() != 1) return invalid_value("expected a named actor containing only ordered steps", owner.pointer());
        for (std::size_t index = 0; index < (**steps).size(); ++index) {
            const auto & row = (**steps)[index];
            const JsonCursor step(row, owner.pointer() + "/steps/" + std::to_string(index));
            auto op = step.read<std::string>("operation");
            if (!op) return std::unexpected(op.error());
            auto identity = step.as<Object>("identity");
            if (!identity) return std::unexpected(identity.error());
            auto observed = step.as<Object>("source");
            if (!observed) return std::unexpected(observed.error());
            if ((**observed).empty() || (*op != "action" && *op != "cpu" && *op != "input"))
                return invalid_value("execution step requires a known operation and source reference", step.pointer());
            bool bad_context = false;
            ContextValues::visit(row.at("identity"), [&](const auto & reference) {
                auto ref = JsonCursor(reference).template read<std::size_t>("context_ref");
                bad_context |= !ref || reference.size() != 1 || *ref >= result.context_values_.size();
            });
            if (bad_context) return std::unexpected(Diagnostic{ErrorCode::invalid_reference, step.pointer() + "/identity",
                "execution input refers to an undefined context value"});
            if (*op == "input") {
                auto bounds = step.field("window").and_then(window);
                if (!bounds) return std::unexpected(bounds.error());
            } else {
                if (const auto * bindings = row.find("bindings"); bindings && !bindings->is_object())
                    return invalid_value("execution invocation bindings require an object", step.pointer() + "/bindings");
                if (*op == "action") {
                    const bool ports = row.contains("boundaries");
                    if (!result.layouts_.empty()) {
                        auto layout = step.read<std::size_t>("layout");
                        if (!layout) return std::unexpected(layout.error());
                        if (*layout >= result.layouts_.size() || (!ports && row.contains("bindings")))
                            return invalid_value("strict measured layouts require valid time facts without native construction bindings", step.pointer());
                    }
                    result.has_port_actions_ |= ports;
                }
                result.has_cpu_steps_ |= *op == "cpu";
            }
        }
        result.actors_.emplace(group, Actor{**steps});
    }
    auto notifications = document.as<Array>("notifications");
    if (!notifications) return std::unexpected(notifications.error());
    for (const auto & value : **notifications) {
        const JsonCursor record(value, "/notifications");
        auto identity = record.field("identity").and_then([](const auto & node) { return notification_identity(node.value()); });
        if (!identity) return std::unexpected(identity.error());
        auto bounds = record.field("window").and_then(window);
        if (!bounds) return std::unexpected(bounds.error());
        if (!result.notifications_.emplace(*std::move(identity), Condition<TimeWindow>{*bounds}).second)
            return invalid_value("execution inputs repeat a notification", record.pointer());
    }
    auto transfers = document.as<Array>("transfers");
    if (!transfers) return std::unexpected(transfers.error());
    for (const auto & value : **transfers) {
        const JsonCursor record(value, "/transfers");
        auto posts = record.as<Array>("posts");
        if (!posts) return std::unexpected(posts.error());
        if ((**posts).empty() || (**posts).size() > 2) return invalid_value("CPU transfer requires observed in-flow post positions", record.pointer());
        std::vector<InputPosition> positions;
        for (const auto & value_post : **posts) {
            const JsonCursor post(value_post, "/transfers/posts");
            auto group = post.read<std::string>("group");
            if (!group) return std::unexpected(group.error());
            auto step = post.read<std::size_t>("step");
            if (!step) return std::unexpected(step.error());
            const auto actor = result.actors_.find(*group);
            if (actor == result.actors_.end() || *step >= actor->second.steps.size() || actor->second.steps[*step].at("operation") != Json("cpu"))
                return invalid_value("CPU transfer refers to an invalid post", post.pointer());
            auto op = JsonCursor(actor->second.steps[*step].at("identity"), post.pointer()).read<std::string>("operation");
            if (!op) return std::unexpected(op.error());
            if (*op != "send" && *op != "recv" && *op != "isend" && *op != "irecv")
                return invalid_value("CPU transfer position does not refer to a post", post.pointer());
            positions.push_back({*std::move(group), *step});
        }
        std::ranges::sort(positions);
        if (positions.size() == 2 && positions[0] == positions[1]) return invalid_value("CPU transfer repeats a post", record.pointer());
        auto ready = record.field("ready");
        if (!ready) return std::unexpected(ready.error());
        auto send = ready->field("send").and_then(window);
        if (!send) return std::unexpected(send.error());
        auto receive = ready->field("receive").and_then(window);
        if (!receive) return std::unexpected(receive.error());
        using Windows = std::array<TimeWindow, 2>;
        if (!result.transfers_.emplace(std::move(positions), Condition<Windows>{{*send, *receive}}).second)
            return invalid_value("execution inputs repeat a CPU transfer", record.pointer());
    }
    return result;
}

Result<void> ExecutionInputs::bind(std::span<const std::string> participants) const {
    if (participants.size() != actors_.size() || std::ranges::any_of(participants, [&](const auto & group) { return !actors_.contains(group); }))
        return invalid_value("execution input actors differ from the actual serving participants", "/actors");
    return {};
}

Json ExecutionInputs::work_identity(const Json & work) {
    auto members = Json::array();
    if (const auto * source = work.find("members")) {
        if (source->is_array()) {
            for (const auto & member : *source) {
                if (!member.is_object()) {
                    members.push_back(member);
                    continue;
                }
                auto progress = Json::object();
                for (const auto & [field, value] : member.members())
                    if (field != "slot") progress.members().emplace(field, value);
                members.push_back(std::move(progress));
            }
        } else members = *source;
    }
    const auto field = [&](std::string_view name, Json fallback = {}) { const auto * found = work.find(name); return found ? *found : std::move(fallback); };
    return {{"members", std::move(members)}, {"context", field("context")}, {"callers", field("callers", Json::array())},
        {"continuation", field("continuation")}, {"observation_context", field("observation_context")}};
}

Json ExecutionInputs::action_identity(const ServingAction & action) {
    return {{"action", action.name}, {"parameters", action.parameters}, {"work", work_identity(action.work)}};
}

Result<Json> ExecutionInputs::notification_identity(const Json & value) {
    const JsonCursor record(value);
    auto group = record.read<std::string>("group");
    if (!group) return std::unexpected(group.error());
    auto name = record.read<std::string>("name");
    if (!name) return std::unexpected(name.error());
    auto work = record.as<Object>("work");
    if (!work) return std::unexpected(work.error());
    if (group->empty() || name->empty() || (**work).empty()) return invalid_value("notification requires a participant, name and logical work identity");
    return Json{{"group", *std::move(group)}, {"name", *std::move(name)}, {"work", value.at("work")}};
}

const Json * ExecutionInputs::next_action(const ServingAction & action) const {
    const auto actor = actors_.find(action.task.group);
    if (actor == actors_.end() || actor->second.next == actor->second.steps.size()) return nullptr;
    const auto & step = actor->second.steps[actor->second.next];
    if (step.at("operation") != "action" ||
        !ContextValues::matches(step.at("identity"), action_identity(action), context_values_)) return nullptr;
    return &step;
}

Result<const Json *> ExecutionInputs::take(const std::string & group, const std::string & operation, const Json & identity) {
    const auto found = actors_.find(group);
    if (found == actors_.end()) return invalid_value("unknown execution input actor " + group, "/actors");
    auto & actor = found->second;
    if (actor.next == actor.steps.size())
        return invalid_value("execution input exhausted for " + group + " before " + operation, "/actors");
    const auto & expected = actor.steps[actor.next];
    if (expected.at("operation") != Json(operation) || !ContextValues::matches(expected.at("identity"), identity, context_values_)) {
        auto detail = canonical_utf8({{"group", group}, {"step", wire_ordinal(actor.next)}, {"expected", expected},
            {"actual", {{"operation", operation}, {"identity", identity}}}});
        if (!detail) return std::unexpected(detail.error());
        return invalid_value("first execution input divergence: " + *detail, "/actors");
    }
    if (observer_) observer_->condition_used(group, actor.next, operation, expected.at("source"));
    ++actor.next;
    return &expected;
}

Result<InvocationInput> ExecutionInputs::invocation(const std::string & group, const std::string & operation, const Json & identity) {
    auto record = take(group, operation, identity);
    if (!record) return std::unexpected(record.error());
    ++graph_count_;
    const Json * layout = nullptr;
    if (operation == "action" && !layouts_.empty()) layout = &layouts_[static_cast<std::size_t>((**record).at("layout").get<std::int64_t>())].at("identity");
    return InvocationInput{**record, {group, actors_.find(group)->second.next - 1}, layout};
}

const Json * InvocationInput::bindings() const { return record.find("bindings"); }

namespace {

Result<std::size_t> boundary(const CoarseGraph & graph, const JsonCursor & selector) {
    const auto & root = graph.scopes().front();
    auto resource_field = selector.optional_field("resource");
    if (!resource_field) return std::unexpected(resource_field.error());
    const auto & identity = *resource_field ? **resource_field : selector;
    if (identity.value().size() != 2 || (*resource_field && selector.value().size() != 1))
        return invalid_value("execution boundary requires a named port or a semantic resource interface", selector.pointer());
    std::optional<std::size_t> resource;
    std::optional<ResourceKind> resource_type;
    std::string role;
    if (identity.value().contains("port")) {
        auto name = identity.read<std::string>("port");
        if (!name) return std::unexpected(name.error());
        auto direction = identity.read<std::string>("direction").and_then(direction_kind);
        if (!direction) return std::unexpected(direction.error());
        auto port = root.port(*name, *direction);
        if (!port) return std::unexpected(port.error());
        if (!*resource_field) return (**port).event;
        resource = graph.events()[(**port).event].resource;
    } else {
        auto kind = identity.read<std::string>("kind").and_then(resource_kind);
        if (!kind) return std::unexpected(kind.error());
        resource_type = *kind;
        auto name = identity.read<std::string>("role");
        if (!name) return std::unexpected(name.error());
        role = *std::move(name);
    }
    std::optional<std::size_t> result;
    for (const auto & port : root.ports) {
        if (!port.name.starts_with("resource.exit/")) continue;
        const auto index = graph.events()[port.event].resource;
        if (!resource && std::ranges::any_of(root.ports, [&](const auto & named) {
                return !named.name.starts_with("resource.enter/") && !named.name.starts_with("resource.exit/") &&
                    graph.events()[named.event].resource == index;
            })) continue;
        const auto & descriptor = graph.resources()[index];
        const bool matches = resource ? *resource == index : descriptor.kind == resource_type && descriptor.role == role;
        if (!matches) continue;
        if (result) return invalid_value("execution resource tail has an ambiguous semantic interface", selector.pointer());
        result = port.event;
    }
    if (!result) return invalid_value("required resource tail is absent at " + root.info.site, selector.pointer());
    return *result;
}

Result<GraphTiming> measured_timing(const CoarseGraph & graph, const ActionLayout & layout, const JsonCursor & record) {
    auto endpoints = record.as<Array>("endpoints");
    if (!endpoints) return std::unexpected(endpoints.error());
    if ((**endpoints).size() != layout.event_bindings.size()) return invalid_value("measured action layout has an incomplete endpoint list");
    GraphTiming result{std::vector<ServiceDuration>(graph.work().size()), {}};
    result.boundaries.reserve((**endpoints).size());
    std::set<std::size_t> native_events;
    for (std::size_t index = 0; index < (**endpoints).size(); ++index) {
        const JsonCursor row((**endpoints)[index], "/endpoints/" + std::to_string(index));
        if (!row.value().is_array() || row.value().size() != 2)
            return invalid_value("full timing needs a source event and its timing condition", row.pointer());
        auto source = row.element(0).and_then([](const auto & field) { return field.template read<std::size_t>(); });
        if (!source) return std::unexpected(source.error());
        if (!native_events.insert(*source).second) return invalid_value("full timing repeats a native event", row.pointer());
        std::optional<TimeWindow> observed;
        const auto & selected = row.value()[1uz];
        if (!selected.is_null()) {
            auto time = JsonCursor(selected, row.pointer() + "/1").read<std::int64_t>();
            if (!time) return std::unexpected(time.error());
            if (*time < 0) return invalid_value("measured endpoint time must be nonnegative", row.pointer());
            observed = TimeWindow{*time, *time};
        }
        result.boundaries.push_back({layout.event_bindings[index].event_id, observed, *source});
    }
    auto intervals = record.as<Array>("services");
    if (!intervals) return std::unexpected(intervals.error());
    std::map<std::pair<std::size_t, std::size_t>, std::int64_t> services;
    for (const auto & raw : **intervals) {
        auto pair = JsonCursor(raw, "/services").read<std::vector<std::size_t>>();
        if (!pair) return std::unexpected(pair.error());
        if (pair->size() != 2 || (*pair)[0] >= result.boundaries.size() || (*pair)[1] >= result.boundaries.size())
            return invalid_value("observed service requires two valid endpoint positions", "/services");
        const auto & start = result.boundaries[(*pair)[0]];
        const auto & finish = result.boundaries[(*pair)[1]];
        if (!start.window || !finish.window) return invalid_value("observed service requires measured start and finish", "/services");
        const auto elapsed = finish.window->begin_ns - start.window->begin_ns;
        if (elapsed < 0 || !services.emplace(std::pair{start.event, finish.event}, elapsed).second)
            return invalid_value("observed service reverses time or repeats an interval", "/services");
    }
    for (std::size_t index = 0; index < graph.work().size(); ++index) {
        const auto & work = graph.work()[index];
        if (auto measured = services.extract({work.start, work.finish}); !measured.empty()) result.work_ns[index] = measured.mapped();
    }
    if (!services.empty()) return invalid_value("observed service has no matched work", "/services");
    return result;
}

Result<void> bind_host_tails(const CoarseGraph & graph, const JsonCursor & record, std::vector<BoundaryCondition> & conditions) {
    auto observed = record.as<Array>("host_tails");
    if (!observed) return std::unexpected(observed.error());
    const auto candidates = graph.action_host_tails();
    for (const auto & tail : candidates) {
        if (std::ranges::count(candidates, tail.identity, &HostTail::identity) != 1) continue;
        const auto match_identity = [&](const auto & row) {
            const auto * identity = row.find("identity");
            return identity && *identity == tail.identity;
        };
        if (std::ranges::count_if(**observed, match_identity) != 1) continue;
        const JsonCursor row(*std::ranges::find_if(**observed, match_identity), "/host_tails");
        auto time = row.field("window").and_then(window);
        if (!time) return std::unexpected(time.error());
        auto event = row.read<std::size_t>("event");
        if (!event) return std::unexpected(event.error());
        if (time->begin_ns != time->end_ns) return invalid_value("matched host tail requires measured source event and time", row.pointer());
        conditions.push_back({tail.event, *time, *event});
    }
    return {};
}

} // namespace

Result<GraphTiming> InvocationInput::timing(const CoarseGraph & graph, ExecutionObserver * observer) const {
    const JsonCursor row(record);
    if (layout) {
        auto actual = graph.action_layout();
        if (!actual) return std::unexpected(actual.error());
        if (actual->identity == *layout) return measured_timing(graph, *actual, row);
        if (!record.contains("boundaries")) {
            if (observer) observer->rejected_layout(graph, position.group, position.step);
            const auto identifier = [](std::string_view name) {
                auto size = std::min(name.size(), 256uz);
                while (size < name.size() && (static_cast<unsigned char>(name[size]) & 0xc0) == 0x80) --size;
                return name.substr(0, size);
            };
            auto rejected = Json{{"group", identifier(position.group)}, {"step", wire_ordinal(position.step)},
                {"site", identifier(graph.scopes().front().info.site)}};
            auto expected_id = content_id(DigestDomain::layout, *layout);
            if (!expected_id) return std::unexpected(expected_id.error());
            auto actual_id = content_id(DigestDomain::layout, actual->identity);
            if (!actual_id) return std::unexpected(actual_id.error());
            rejected["expected_layout_id"] = *std::move(expected_id);
            rejected["actual_layout_id"] = *std::move(actual_id);
            constexpr std::size_t witness_bytes = 8192;
            auto encoded = wire_json(Json{{"expected", *layout}, {"actual", actual->identity}});
            if (encoded && encoded->size() <= witness_bytes) {
                rejected["expected"] = *layout;
                rejected["actual"] = std::move(actual->identity);
            }
            auto detail = wire_json(Json{{"reason", "first measured action layout divergence"}, {"rejected_layout", std::move(rejected)}});
            if (!detail) return std::unexpected(detail.error());
            return invalid_value(*std::move(detail), "/layouts");
        }
    }

    std::map<std::size_t, TimeWindow> times;
    std::set<std::pair<std::string, Direction>> names;
    std::set<Json> selectors;
    auto supplied = row.as<Array>("boundaries");
    if (!supplied) return std::unexpected(supplied.error());
    for (const auto & raw : **supplied) {
        const JsonCursor condition(raw, "/boundaries");
        auto selector = condition.field("at");
        if (!selector) return std::unexpected(selector.error());
        if (!selectors.insert(selector->value()).second) return invalid_value("execution input repeats a boundary selector", selector->pointer());
        if (selector->value().contains("port")) {
            auto name = selector->read<std::string>("port");
            if (!name) return std::unexpected(name.error());
            auto direction = selector->read<std::string>("direction").and_then(direction_kind);
            if (!direction) return std::unexpected(direction.error());
            if (layout && name->starts_with("resource.")) return invalid_value("different action layouts require semantic port timing", selector->pointer());
            names.emplace(*std::move(name), *direction);
        } else if (layout) {
            return invalid_value("different action layouts require semantic port timing", selector->pointer());
        }
        auto time = condition.field("window").and_then(window);
        if (!time) return std::unexpected(time.error());
        auto event = boundary(graph, *selector);
        if (!event) return std::unexpected(event.error());
        auto [found, inserted] = times.emplace(*event, *time);
        if (!inserted) {
            found->second.begin_ns = std::max(found->second.begin_ns, time->begin_ns);
            found->second.end_ns = std::min(found->second.end_ns, time->end_ns);
            if (found->second.begin_ns > found->second.end_ns) return invalid_value("aliased execution conditions conflict", selector->pointer());
        }
    }
    if (!names.contains({"call.enter", Direction::Input}) || !names.contains({"call.return", Direction::Output}))
        return invalid_value("controlled invocation requires its actual CPU entry and return conditions");
    std::vector<BoundaryCondition> boundaries;
    for (const auto & [event, value] : times) boundaries.push_back({event, value});
    if (layout) {
        if (auto bound = bind_host_tails(graph, row, boundaries); !bound) return std::unexpected(bound.error());
    }
    auto duration = service(row);
    if (!duration) return std::unexpected(duration.error());
    return GraphTiming::conditioned(graph, std::vector<ServiceDuration>(graph.work().size(), *duration), std::move(boundaries));
}

Result<std::optional<TimeWindow>> ExecutionInputs::input(const std::string & group, const Json & identity, bool in_flow) {
    const auto found = actors_.find(group);
    if (found == actors_.end()) return invalid_value("unknown execution input actor " + group, "/actors");
    const auto & actor = found->second;
    if (!in_flow && (actor.next == actor.steps.size() || actor.steps[actor.next].at("operation") != Json("input"))) return std::nullopt;
    auto record = take(group, "input", identity);
    if (!record) return std::unexpected(record.error());
    ++input_count_;
    return JsonCursor(**record).field("window").and_then(window).transform([](auto time) { return std::optional(time); });
}

Result<TimeWindow> ExecutionInputs::notification(const Json & identity) {
    const auto condition = notifications_.find(identity);
    if (condition == notifications_.end() || std::exchange(condition->second.consumed, true))
        return invalid_value("notification condition missing or consumed twice", "/notifications");
    return condition->second.value;
}

Result<std::array<TimeWindow, 2>> ExecutionInputs::transfer(std::span<const InputPosition> posts) {
    std::vector<InputPosition> positions(posts.begin(), posts.end());
    std::ranges::sort(positions);
    for (const auto & post : positions) {
        const auto actor = actors_.find(post.group);
        if (actor == actors_.end() || actor->second.next <= post.step) return invalid_value("CPU transfer precedes its checked input post", "/transfers");
    }
    const auto condition = transfers_.find(positions);
    if (condition == transfers_.end() || std::exchange(condition->second.consumed, true))
        return invalid_value("CPU transfer condition missing or consumed twice", "/transfers");
    return condition->second.value;
}

Result<Json> ExecutionInputs::finish() const {
    for (const auto & [group, actor] : actors_) {
        if (actor.next != actor.steps.size())
            return invalid_value("execution ended before input stream drained: " + group + " at " + std::to_string(actor.next));
    }
    for (const auto & [_, condition] : notifications_)
        if (!condition.consumed) return invalid_value("execution ended with an unused completion condition", "/notifications");
    for (const auto & [_, condition] : transfers_)
        if (!condition.consumed) return invalid_value("execution ended with an unused completion condition", "/transfers");
    const bool strict = !layouts_.empty() && !has_port_actions_;
    const bool full = strict && !has_cpu_steps_;
    std::string_view scope = "supplied_conditions_and_earliest_causal_realization_not_cost_accuracy";
    if (full) scope = "measured_work_and_event_coverage";
    else if (strict) scope = "measured_action_endpoints_and_checked_cpu_protocol_bounds";
    else if (!layouts_.empty()) scope = "measured_action_layouts_and_shared_boundaries";
    return Json{{"duration_basis", full ? "fully_matched_native_endpoints" : "checked_causal_execution_inputs"},
        {"timed_invocations", wire_ordinal(graph_count_)}, {"timed_input_reads", wire_ordinal(input_count_)},
        {"timed_notifications", wire_ordinal(notifications_.size())}, {"timed_cpu_transfers", wire_ordinal(transfers_.size())},
        {"timing_scope", scope}};
}

Result<ExecutionInputsWriter> ExecutionInputs::stream(std::filesystem::path destination, StorageBudget & budget,
    std::stop_token stop) const {
    std::vector<std::string> actors;
    for (const auto & [name, actor] : actors_) actors.push_back(name);
    std::vector<std::string_view> instances;
    if (ingress_.is_object())
        for (const auto & [name, _] : ingress_.members()) instances.push_back(name);
    auto writer = ExecutionInputsWriter::open(std::move(destination), budget, InputBasis::measured, actors,
        context_values_, layouts_, stop, ingress_.is_object() ? std::optional(std::span<const std::string_view>(instances)) : std::nullopt);
    if (!writer) return std::unexpected(writer.error());
    if (ingress_.is_object()) {
        for (std::size_t index = 0; index < instances.size(); ++index) {
            for (const auto & round : ingress_.at(instances[index])) {
                if (stop.stop_requested()) return writer;
                if (auto wrote = writer->append({{"kind", "ingress"}, {"instance", wire_ordinal(index)},
                                                {"record", round}}); !wrote) return std::unexpected(wrote.error());
            }
        }
    }
    std::size_t actor_index = 0;
    for (const auto & [_, data] : actors_) {
        for (const auto & step : data.steps) {
            if (stop.stop_requested()) return writer;
            if (auto wrote = writer->append({{"kind", "step"}, {"actor", wire_ordinal(actor_index)},
                                            {"record", step}}); !wrote) return std::unexpected(wrote.error());
        }
        ++actor_index;
    }
    const auto window_value = [](TimeWindow bounds) -> Json {
        return {{"begin_ns", bounds.begin_ns}, {"end_ns", bounds.end_ns}};
    };
    for (const auto & [identity, condition] : notifications_) {
        if (stop.stop_requested()) return writer;
        if (auto wrote = writer->notification({{"identity", identity}, {"window", window_value(condition.value)}}); !wrote)
            return std::unexpected(wrote.error());
    }
    for (const auto & [positions, condition] : transfers_) {
        if (stop.stop_requested()) return writer;
        auto posts = Json::array();
        for (const auto & post : positions) posts.push_back({{"group", post.group}, {"step", wire_ordinal(post.step)}});
        if (auto wrote = writer->transfer({{"posts", std::move(posts)}, {"ready",
            {{"send", window_value(condition.value[0])}, {"receive", window_value(condition.value[1])}}}}); !wrote)
            return std::unexpected(wrote.error());
    }
    return writer;
}

Result<ExecutionInputsWriter> ExecutionInputsWriter::open(std::filesystem::path path, StorageBudget & budget, InputBasis basis,
    std::span<const std::string> actors, std::span<const Json> context_values, std::span<const Json> layouts,
    std::stop_token stop, std::optional<std::span<const std::string_view>> ingress_instances) {
    auto publication = Publication::open(std::move(path), "execution_inputs", budget);
    if (!publication) return std::unexpected(publication.error());
    const auto name = basis == InputBasis::measured ? "measured" : basis == InputBasis::modeled ? "modeled" : "nominal";
    Json header{{"kind", "header"}, {"schema_version", schema}, {"basis", name},
        {"actors", Json::Array(actors.begin(), actors.end())}};
    if (ingress_instances)
        header["ingress_instances"] = Json::Array(ingress_instances->begin(), ingress_instances->end());
    ExecutionInputsWriter writer(*std::move(publication));
    if (auto appended = writer.append(header); !appended) return std::unexpected(appended.error());
    const auto dictionary = [&](std::string_view kind, std::span<const Json> values) -> Result<void> {
        for (std::size_t index = 0; index < values.size() && !stop.stop_requested(); ++index) {
            auto added = writer.append({{"kind", kind}, {"id", wire_ordinal(index)}, {"record", values[index]}});
            if (!added) return added;
        }
        return {};
    };
    if (auto added = dictionary("context_value", context_values); !added) return std::unexpected(added.error());
    if (auto added = dictionary("layout", layouts); !added) return std::unexpected(added.error());
    return writer;
}

Result<void> ExecutionInputsWriter::append(const Json & record) {
    if (failure_) return std::unexpected(*failure_);
    if (complete_) return invalid_value("execution input stream is sealed");
    auto appended = wire_json(record).and_then([&](const std::string & bytes) -> Result<void> {
        if (bytes.size() + 1 > max_stream_bytes - stream_bytes_)
            return std::unexpected(Diagnostic{ErrorCode::limit, "", "execution input record or stream exceeds byte budget"});
        auto written = output_.append_encoded_line(bytes);
        if (written) stream_bytes_ += bytes.size() + 1;
        return written;
    });
    if (!appended) failure_ = appended.error();
    return appended;
}

Result<void> ExecutionInputsWriter::ingress(std::string_view instance, const Json & record) {
    return append({{"kind", "ingress"}, {"instance", instance}, {"record", record}});
}

Result<void> ExecutionInputsWriter::step(std::string_view actor, const Json & record) {
    return append({{"kind", "step"}, {"actor", actor}, {"record", record}});
}

Result<void> ExecutionInputsWriter::notification(const Json & record) {
    return append({{"kind", "notification"}, {"record", record}});
}

Result<void> ExecutionInputsWriter::transfer(const Json & record) {
    return append({{"kind", "transfer"}, {"record", record}});
}

Result<void> ExecutionInputsWriter::prepare(bool complete) {
    if (failure_) return std::unexpected(*failure_);
    if (complete_ == complete) return output_.prepare();
    const std::string_view footer = complete ? "{\"complete\":true,\"kind\":\"end\"}\n"
                                             : "{\"complete\":false,\"kind\":\"end\"}\n";
    if (footer.size() > max_stream_bytes - stream_bytes_)
        return std::unexpected(Diagnostic{ErrorCode::limit, "", "execution input stream exceeds byte budget"});
    auto sealed = output_.seal({{"kind", "end"}, {"complete", complete}});
    if (sealed) complete_ = complete;
    return sealed;
}

Result<OutputReceipt> ExecutionInputsWriter::finish(bool transactional) {
    if (failure_) return std::unexpected(*failure_);
    if (!complete_) return invalid_value("stream must be prepared before publication");
    return output_.finish(*complete_, transactional);
}
} // namespace prologue
