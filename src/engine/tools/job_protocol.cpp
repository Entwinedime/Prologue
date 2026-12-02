#include "tools/job_protocol.hpp"

#include "core/serving/controller/control_peer.hpp"

namespace prologue {
namespace {

using Json = StructuredValue;

Result<JsonCursor> object(const JsonCursor & cursor, std::initializer_list<std::string_view> fields) {
    const auto body = cursor.as<Json::SortedObject>();
    if (!body) return std::unexpected(body.error());
    if (auto closed = require_fields(**body, fields, cursor.pointer()); !closed) return std::unexpected(closed.error());
    return cursor;
}

Result<JsonCursor> object(const JsonCursor & owner, std::string_view key, std::initializer_list<std::string_view> fields) {
    return owner.field(key).and_then([&](const JsonCursor & cursor) { return object(cursor, fields); });
}

Result<std::string> nonempty(const JsonCursor & cursor, std::string_view key) {
    auto text = cursor.read<std::string>(key);
    if (text && text->empty()) return invalid_value("expected nonempty string", append_json_pointer(cursor.pointer(), key));
    return text;
}

Result<std::filesystem::path> path(const JsonCursor & cursor, std::string_view key, bool optional = false) {
    if (optional && !cursor.value().contains(key)) return std::filesystem::path{};
    return nonempty(cursor, key).transform([](std::string text) { return std::filesystem::path(std::move(text)); });
}

Result<ExpandJob> expand_job(const JsonCursor & body) {
    const auto input = object(body, "input", {"structure_path", "action_path", "storage_bytes", "result_path"});
    if (!input) return std::unexpected(input.error());
    auto structure = path(*input, "structure_path");
    if (!structure) return std::unexpected(structure.error());
    auto action = path(*input, "action_path");
    if (!action) return std::unexpected(action.error());
    const auto bytes = input->read<std::uint64_t>("storage_bytes");
    if (!bytes) return std::unexpected(bytes.error());
    auto output = path(*input, "result_path", true);
    if (!output) return std::unexpected(output.error());
    return ExpandJob{*std::move(structure), *std::move(action), *std::move(output), *bytes};
}

Result<SimulateJob> simulate_job(const JsonCursor & body) {
    const auto input = object(body, "input", {"task_path", "structure_path", "broker_socket", "basis", "limits",
                                              "scan_gaps", "poll_margins", "outputs"});
    if (!input) return std::unexpected(input.error());

    SimulateJob job{};
    for (const auto & [key, destination] : {
        std::pair{"task_path", &job.task}, {"structure_path", &job.structure}}) {
        auto value = path(*input, key);
        if (!value) return std::unexpected(value.error());
        *destination = *std::move(value);
    }
    auto broker = input->read<std::string>("broker_socket");
    if (!broker) return std::unexpected(broker.error());
    job.broker = *std::move(broker);
    const auto basis = input->field("basis");
    if (!basis) return std::unexpected(basis.error());
    const auto mode = basis->read<std::string>("mode");
    if (!mode) return std::unexpected(mode.error());
    if (*mode == "measured") {
        if (auto closed = object(*basis, {"mode", "measured_input_path"}); !closed) return std::unexpected(closed.error());
        auto measured = path(*basis, "measured_input_path");
        if (!measured) return std::unexpected(measured.error());
        job.measured = *std::move(measured);
        job.basis = InputBasis::measured;
    } else if (*mode == "modeled" || *mode == "nominal") {
        if (auto closed = object(*basis, {"mode", "performance_path"}); !closed) return std::unexpected(closed.error());
        auto performance = path(*basis, "performance_path", *mode == "nominal");
        if (!performance) return std::unexpected(performance.error());
        job.performance = *std::move(performance);
        job.basis = *mode == "modeled" ? InputBasis::modeled : InputBasis::nominal;
    } else return invalid_value("unknown simulation basis", "/body/input/basis/mode");

    const auto limits = object(*input, "limits", {"storage_bytes", "max_same_ns_events"});
    if (!limits) return std::unexpected(limits.error());
    const auto bytes = limits->read<std::uint64_t>("storage_bytes");
    if (!bytes) return std::unexpected(bytes.error());
    job.storage_bytes = *bytes;
    const auto events = limits->read<std::int64_t>("max_same_ns_events");
    if (!events) return std::unexpected(events.error());
    if (*events <= 0) return invalid_value("expected positive event limit", "/body/input/limits/max_same_ns_events");
    job.max_same_ns_events = *events;

    const auto scan = input->read<bool>("scan_gaps");
    if (!scan) return std::unexpected(scan.error());
    job.scan_gaps = *scan;
    const auto margins = input->read<bool>("poll_margins");
    if (!margins) return std::unexpected(margins.error());
    job.poll_margins = *margins;

    const auto outputs = object(*input, "outputs", {"result_path", "trace_path", "execution_inputs_path", "gaps_path"});
    if (!outputs) return std::unexpected(outputs.error());
    for (const auto & [key, destination] : {std::pair{"result_path", &job.result}, {"trace_path", &job.trace},
                                            {"execution_inputs_path", &job.execution_inputs}, {"gaps_path", &job.gaps}}) {
        auto value = path(*outputs, key, true);
        if (!value) return std::unexpected(value.error());
        *destination = *std::move(value);
    }
    return job;
}

} // namespace

std::optional<std::int64_t> request_id(const StructuredValue & frame) {
    const auto id = JsonCursor(frame).read<std::int64_t>("id");
    if (id && *id > 0) return *id;
    return std::nullopt;
}

Result<ManagementOperation> parse_management(const StructuredValue & frame) {
    const auto header = object(JsonCursor(frame), {"v", "id", "op", "body"});
    if (!header) return std::unexpected(header.error());
    if (!request_id(frame)) return invalid_value("expected positive request id", "/id");
    const auto version = header->read<std::int64_t>("v");
    if (!version) return std::unexpected(version.error());
    if (*version != 2) return std::unexpected(Diagnostic{ErrorCode::unsupported_version, "/v", "expected protocol v2"});
    const auto op = header->read<std::string>("op");
    if (!op) return std::unexpected(op.error());
    if (*op == "hello") {
        const auto body = object(*header, "body", {"role", "nonce", "max_frame"});
        if (!body) return std::unexpected(body.error());
        const auto role = body->read<std::string>("role");
        if (!role) return std::unexpected(role.error());
        if (*role != "host") return invalid_value("expected host role", "/body/role");
        auto nonce = nonempty(*body, "nonce");
        if (!nonce) return std::unexpected(nonce.error());
        if (nonce->size() > 64) return invalid_value("nonce exceeds 64 UTF-8 bytes", "/body/nonce");
        const auto escaped = wire_json(Json(*nonce));
        if (!escaped || escaped->size() > 66)
            return invalid_value("nonce exceeds 64 JSON-escaped bytes", "/body/nonce");
        const auto max_frame = body->read<std::size_t>("max_frame");
        if (!max_frame) return std::unexpected(max_frame.error());
        if (*max_frame < kMinNegotiatedFrameBytes || *max_frame > kMaxFrameCeilingBytes)
            return invalid_value("max_frame must be between 256 and 8388608", "/body/max_frame");
        return HelloRequest{*std::move(nonce), *max_frame};
    }
    if (*op == "cancel_job") {
        const auto body = object(*header, "body", {"job_id"});
        if (!body) return std::unexpected(body.error());
        auto id = nonempty(*body, "job_id");
        if (!id) return std::unexpected(id.error());
        return CancelRequest{*std::move(id)};
    }
    if (*op == "shutdown") {
        const auto body = object(*header, "body", {});
        if (!body) return std::unexpected(body.error());
        return ShutdownRequest{};
    }
    if (*op == "run_job") {
        const auto body = object(*header, "body", {"job_id", "kind", "input"});
        if (!body) return std::unexpected(body.error());
        auto id = nonempty(*body, "job_id");
        if (!id) return std::unexpected(id.error());
        const auto kind = body->read<std::string>("kind");
        if (!kind) return std::unexpected(kind.error());
        if (*kind == "expand_action") {
            auto input = expand_job(*body);
            if (!input) return std::unexpected(input.error());
            return RunRequest{*std::move(id), *std::move(input)};
        }
        if (*kind == "simulate") {
            auto input = simulate_job(*body);
            if (!input) return std::unexpected(input.error());
            return RunRequest{*std::move(id), *std::move(input)};
        }
        return invalid_value("unknown job kind", "/body/kind");
    }
    return invalid_value("unknown management operation", "/op");
}

std::string management_response(std::int64_t id, Result<StructuredValue> result, std::size_t limit) {
    const auto envelope = result
        ? Json{{"v", 2}, {"id", id}, {"ok", true}, {"body", *std::move(result)}}
        : Json{{"v", 2}, {"id", id}, {"ok", false}, {"error", diagnostic_document(result.error())}};
    auto payload = wire_json(envelope);
    if (payload && payload->size() <= limit) return *std::move(payload);
    return "{\"v\":2,\"id\":" + std::to_string(id) +
        ",\"ok\":false,\"error\":{\"code\":\"frame_too_large\",\"pointer\":\"\",\"detail\":\"response exceeds negotiated max_frame\"}}";
}

} // namespace prologue
