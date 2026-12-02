#include "core/serving/controller/worker_protocol.hpp"

#include <algorithm>

#include "adapters/sglang/contract.hpp"
#include "core/contracts/sha256.hpp"

namespace prologue {
namespace {

using Json = StructuredValue;

Result<void> closed(const JsonCursor & row, std::initializer_list<std::string_view> keys) {
    return row.as<Json::SortedObject>().and_then([&](const auto * fields) { return require_fields(*fields, keys, row.pointer()); });
}

bool is_rank_operation(const std::string & name) {
    static const auto operations = [] {
        std::set<std::string, std::less<>> names;
        for (const auto & entry : sglang::contract().at("ipc").at("worker_opcodes"))
            if (entry.at("role") == "rank_call") names.insert(entry.at("op").get<std::string>());
        return names;
    }();
    return operations.contains(name);
}

Json call_id(std::int64_t epoch, std::int64_t rank, std::int64_t sequence) {
    return Json::array({epoch, rank, sequence});
}

Result<WorkerCall> parse_call(const Json & frame, std::int64_t epoch,
                              std::map<std::int64_t, std::int64_t> & sequences, std::size_t index, std::optional<WorkerCall> & correlated) {
    const JsonCursor row(frame, "/body/calls/" + std::to_string(index));
    if (auto shape = closed(row, {"call_id", "rank", "seq", "op", "args"}); !shape) return std::unexpected(shape.error());
    const auto rank = row.read<std::int64_t>("rank");
    if (!rank) return std::unexpected(rank.error());
    const auto sequence = row.read<std::int64_t>("seq");
    if (!sequence) return std::unexpected(sequence.error());
    const auto registered = sequences.find(*rank);
    if (registered == sequences.end()) return invalid_value("undeclared rank", row.pointer() + "/rank");
    if (*sequence != registered->second || *sequence == INT64_MAX)
        return invalid_value("nonconsecutive rank call sequence", row.pointer() + "/seq");
    const auto identity = row.field("call_id");
    if (!identity) return std::unexpected(identity.error());
    if (identity->value() != call_id(epoch, *rank, *sequence))
        return invalid_value("call identity differs from epoch, rank and sequence", identity->pointer());
    ++registered->second;
    correlated.emplace(WorkerCall{*rank, *sequence, {}, {}});
    auto op = row.read<std::string>("op");
    if (!op) return std::unexpected(op.error());
    if (!is_rank_operation(*op)) return invalid_value("unknown rank operation", row.pointer() + "/op");
    const auto args = row.as<Json::SortedObject>("args");
    if (!args) return std::unexpected(args.error());
    return WorkerCall{*rank, *sequence, *std::move(op), **args};
}

} // namespace

Result<StructuredValue> resource_operation(const StructuredValue & value) {
    const JsonCursor row(value, "/args");
    if (auto shape = closed(row, {"call", "operation", "args"}); !shape) return std::unexpected(shape.error());
    auto call = row.read<std::string>("call");
    if (!call) return std::unexpected(call.error());
    const auto op = row.field("operation");
    if (!op) return std::unexpected(op.error());
    const auto arguments = row.as<Json::SortedObject>("args");
    if (!arguments) return std::unexpected(arguments.error());
    if ((**arguments).contains("kind") || (**arguments).contains("operation") || (**arguments).contains("group"))
        return invalid_value("resource payload has a reserved field", "/args/args");
    const auto unit = Json{{"type", "unit"}, {"value", nullptr}};
    const auto & operation = op->value();
    const auto & calls = sglang::contract().at("resource_calls");
    const auto same_call = [&](const auto & declared) { return declared.at("op") == *call; };
    if (std::ranges::none_of(calls, same_call)) return invalid_value("unknown resource call", "/args/call");
    if (std::ranges::none_of(calls, [&](const auto & declared) {
            if (!same_call(declared)) return false;
            const auto & expected = declared.at("operation");
            return expected.is_null() ? operation == unit : operation == expected;
        })) return invalid_value("resource operation is outside the declared call", "/args/operation");
    auto result = **arguments;
    result.emplace("kind", *std::move(call));
    if (operation.is_type<std::string>()) result.emplace("operation", operation);
    return Json(std::move(result));
}

Result<WorkerProtocol> WorkerProtocol::connect(const std::filesystem::path & path, int cancel_fd) {
    return FramedUdsPeer::connect(path, cancel_fd).transform([](FramedUdsPeer peer) { return WorkerProtocol(std::move(peer)); });
}

Result<StructuredValue> WorkerProtocol::turn(StructuredValue command, int cancel_fd, int timeout_ms) {
    if (!settled_) {
        // An interrupted exchange may still have one reply in flight. Only closing is safe.
        return std::unexpected(Diagnostic{ErrorCode::control_teardown_failed, "", "worker turn did not settle"});
    }
    if (turn_ == INT64_MAX) return invalid_value("worker turn counter exhausted", "/turn");
    const auto number = ++turn_;
    settled_ = false;
    const Json outgoing{{"v", 2}, {"job_id", job_}, {"world_epoch", epoch_}, {"turn", number}, {"kind", "turn"},
        {"body", Json{{"command", std::move(command)}, {"replies", std::exchange(replies_, {})}}}};
    auto frame = peer_.exchange(outgoing, cancel_fd, timeout_ms);
    if (!frame) return std::unexpected(frame.error());
    settled_ = true;
    const JsonCursor row(*frame);
    if (auto shape = closed(row, {"v", "job_id", "world_epoch", "turn", "kind", "body"}); !shape) return std::unexpected(shape.error());
    for (const auto & [name, expected] : Json::SortedObject{
         {"v", 2}, {"job_id", job_}, {"world_epoch", epoch_}, {"turn", number}, {"kind", "reply"}}) {
        const auto value = row.field(name);
        if (!value) return std::unexpected(value.error());
        if (value->value() != expected) return invalid_value("worker reply does not match outstanding turn", value->pointer());
    }
    const auto body = row.field("body");
    if (!body) return std::unexpected(body.error());
    if (body->value().contains("error")) {
        const auto op = outgoing.at("body").at("command").at("op");
        if (op != "advance" && op != "await_progress") return invalid_value("unexpected Worker failure", "/body/error");
        if (auto shape = closed(*body, {"error"}); !shape) return std::unexpected(shape.error());
        const auto error = body->field("error");
        if (auto shape = closed(*error, {"code", "pointer", "detail"}); !shape) return std::unexpected(shape.error());
        const auto code = error->read<std::string>("code");
        if (!code) return std::unexpected(code.error());
        if (*code != "io") return invalid_value("unknown Worker failure", "/body/error/code");
        const auto pointer = error->read<std::string>("pointer");
        if (!pointer) return std::unexpected(pointer.error());
        const auto detail = error->read<std::string>("detail");
        if (!detail) return std::unexpected(detail.error());
        settled_ = false;
        return std::unexpected(Diagnostic{ErrorCode::io, *pointer, *detail});
    }
    if (auto shape = closed(*body, {"progress", "calls", "ack"}); !shape) return std::unexpected(shape.error());
    return body->value();
}

Result<StructuredValue> WorkerProtocol::acknowledgement(StructuredValue command, int cancel_fd, int timeout_ms) {
    const auto op = command.at("op").get<std::string>();
    auto body = turn(std::move(command), cancel_fd, timeout_ms);
    if (!body) return std::unexpected(body.error());
    const JsonCursor row(*body, "/body");
    const auto calls = row.as<Json::Array>("calls");
    if (!calls) return std::unexpected(calls.error());
    const auto progress = row.read<std::string>("progress");
    if (!progress) return std::unexpected(progress.error());
    if (!(**calls).empty() || *progress != "quiescent") return invalid_value("ack requires a quiescent, empty reply", "/body");
    const auto ack = row.field("ack");
    if (!ack) return std::unexpected(ack.error());
    const auto actual = ack->read<std::string>("op");
    if (!actual) return std::unexpected(actual.error());
    if (*actual != op) return invalid_value("unexpected worker acknowledgement", "/body/ack/op");
    const auto ok = ack->read<bool>("ok");
    if (!ok) return std::unexpected(ok.error());
    if (!*ok) {
        if (auto valid = closed(*ack, {"op", "ok", "error"}); !valid) return std::unexpected(valid.error());
        const auto error = ack->field("error");
        if (!error) return std::unexpected(error.error());
        if (auto valid = closed(*error, {"code", "pointer", "detail"}); !valid) return std::unexpected(valid.error());
        const auto code = error->read<std::string>("code");
        if (!code) return std::unexpected(code.error());
        const auto pointer = error->read<std::string>("pointer");
        if (!pointer) return std::unexpected(pointer.error());
        const auto detail = error->read<std::string>("detail");
        if (!detail) return std::unexpected(detail.error());
        if (op == "reset" && *code == "control_reset_failed")
            return std::unexpected(Diagnostic{ErrorCode::control_reset_failed, *pointer, *detail});
        if (op == "teardown" && (*code == "control_teardown_failed" || *code == "control_timeout"))
            return std::unexpected(Diagnostic{*code == "control_timeout" ? ErrorCode::control_timeout : ErrorCode::control_teardown_failed,
                *pointer, *detail});
        return invalid_value("unexpected worker diagnostic", "/body/ack/error/code");
    }
    if (op == "hello") {
        if (auto valid = closed(*ack, {"op", "ok", "plan_nonce"}); !valid) return std::unexpected(valid.error());
    } else if (op == "reset") {
        if (auto valid = closed(*ack, {"op", "ok", "next_epoch"}); !valid) return std::unexpected(valid.error());
    } else if (auto valid = closed(*ack, {"op", "ok"}); !valid) return std::unexpected(valid.error());
    return ack->value();
}

Result<void> WorkerProtocol::hello(std::string job, int cancel_fd, const StructuredValue & roles) {
    job_ = std::move(job);
    cancel_fd_ = cancel_fd;
    const auto nonce = sha256(job_ + "/" + std::to_string(epoch_));
    if (!nonce) return std::unexpected(nonce.error());
    const auto digest = sha256(sglang::contract_bytes());
    if (!digest) return std::unexpected(digest.error());
    for (const auto & role : roles) {
        const auto rank = role.at("rank").get<std::int64_t>();
        if (!next_seq_.emplace(rank, 0).second) return invalid_value("duplicate rank", "/rank_roles");
    }
    const auto ack = acknowledgement({{"op", "hello"}, {"abi_id", "sglang"}, {"sglang_contract_digest", *digest},
        {"rank_roles", roles}, {"plan_nonce", *nonce}}, cancel_fd_, 60'000);
    if (!ack) return std::unexpected(ack.error());
    const auto returned = JsonCursor(*ack, "/body/ack").read<std::string>("plan_nonce");
    if (!returned) return std::unexpected(returned.error());
    if (*returned != *nonce) return invalid_value("worker did not echo plan nonce", "/body/ack/plan_nonce");
    handshaked_ = true;
    return {};
}

Result<WorkerTurn> WorkerProtocol::advance(bool waiting) {
    const auto body = turn({{"op", waiting ? "await_progress" : "advance"}}, cancel_fd_, 60'000);
    if (!body) return std::unexpected(body.error());
    const JsonCursor row(*body, "/body");
    const auto calls = row.as<Json::Array>("calls");
    if (!calls) return std::unexpected(calls.error());
    if (body->contains("ack")) return invalid_value("unexpected worker acknowledgement", "/body/ack");
    const auto progress = row.read<std::string>("progress");
    if (!progress) return std::unexpected(progress.error());
    if ((**calls).empty()) {
        if (*progress == "waiting") return WorkerTurn{WorkerProgress::waiting, {}};
        if (*progress == "quiescent") return WorkerTurn{WorkerProgress::quiescent, {}};
        return invalid_value("empty worker reply must be waiting or quiescent", "/body/progress");
    }
    if (*progress != "ready") return invalid_value("worker calls require ready progress", "/body/progress");

    WorkerTurn batch{WorkerProgress::ready, {}};
    batch.calls.reserve((**calls).size());
    auto next = next_seq_;
    std::vector<WorkerCall> invalid;
    std::optional<Diagnostic> failure;
    for (std::size_t index = 0; index < (**calls).size(); ++index) {
        std::optional<WorkerCall> correlated;
        auto call = parse_call((**calls)[index], epoch_, next, index, correlated);
        if (call) {
            batch.calls.push_back(*std::move(call));
        } else {
            if (!failure) failure = call.error();
            if (correlated) invalid.push_back(*std::move(correlated));
        }
    }
    if (failure) {
        for (const auto & call : batch.calls) fail(call, *failure);
        for (const auto & call : invalid) fail(call, *failure);
        return std::unexpected(*failure);
    }
    next_seq_ = std::move(next);
    return batch;
}

void WorkerProtocol::reply(const WorkerCall & call, StructuredValue value, std::string_view type) {
    if (type == "value" && value.is_null()) type = "unit";
    replies_.push_back(Json{{"call_id", call_id(epoch_, call.rank, call.seq)}, {"ok", true},
        {"result", Json{{"type", type}, {"value", std::move(value)}}}});
}

void WorkerProtocol::fail(const WorkerCall & call, const Diagnostic & diagnostic) {
    replies_.push_back(Json{{"call_id", call_id(epoch_, call.rank, call.seq)}, {"ok", false},
        {"error", diagnostic_document(diagnostic)}});
}

Result<void> WorkerProtocol::reset() {
    if (!settled_)
        return std::unexpected(Diagnostic{ErrorCode::control_reset_failed, "", "worker turn did not settle"});
    if (!handshaked_) {
        if (turn_ == 0) return {};
        return std::unexpected(Diagnostic{ErrorCode::control_reset_failed, "", "worker handshake did not complete"});
    }
    if (epoch_ == INT64_MAX) return invalid_value("worker epoch counter exhausted", "/world_epoch");
    const auto ack = acknowledgement({{"op", "reset"}, {"next_epoch", epoch_ + 1}}, -1, 3'000);
    if (!ack) return std::unexpected(ack.error());
    const auto next = JsonCursor(*ack, "/body/ack").read<std::int64_t>("next_epoch");
    if (!next) return std::unexpected(next.error());
    if (*next != epoch_ + 1) return invalid_value("worker reset acknowledged wrong epoch", "/body/ack/next_epoch");
    handshaked_ = false;
    ++epoch_;
    turn_ = 0;
    next_seq_.clear();
    return {};
}

Result<void> WorkerProtocol::teardown(std::string_view reason) {
    if (!settled_)
        return std::unexpected(Diagnostic{ErrorCode::control_teardown_failed, "", "worker turn did not settle"});
    if (!handshaked_ && turn_ == 0 && epoch_ == 1) return {};
    std::erase_if(replies_, [](const auto & reply) { return reply.at("ok") == true; });
    return acknowledgement({{"op", "teardown"}, {"reason", reason}}, -1, 3'000).transform([](const Json &) {});
}

} // namespace prologue
