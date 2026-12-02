#include "tools/serving.hpp"

#include <array>
#include <atomic>
#include <cerrno>
#include <deque>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <poll.h>
#include <set>
#include <stop_token>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>

#include "adapters/registry.hpp"
#include "adapters/sglang/contract.hpp"
#include "core/serving/controller/worker_protocol.hpp"
#include "core/templates/evidence_gaps.hpp"
#include "core/templates/expand_action.hpp"
#include "core/serving/execution/poll_margins.hpp"
#include "core/serving/service_times.hpp"
#include "core/serving/sglang_session.hpp"
#include "tools/command_io.hpp"
#include "tools/execution_trace.hpp"
#include "tools/job_protocol.hpp"

namespace prologue {
namespace {

using Json = StructuredValue;

std::unexpected<Diagnostic> cancelled() {
    return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
}

std::unexpected<Diagnostic> conflict(std::string pointer, std::string detail) {
    return std::unexpected(Diagnostic{ErrorCode::conflict, std::move(pointer), std::move(detail)});
}

Json receipt(const OutputReceipt & published, bool role = true) {
    Json row{{"path", published.path.string()}, {"sha256", published.sha256},
        {"bytes", static_cast<std::int64_t>(published.bytes)}, {"complete", published.complete}};
    if (role) row["role"] = published.role;
    return row;
}

struct LoadedTemplates {
    std::map<std::size_t, TemplateLibrary> libraries;
    Json imports = Json::object();
};

class ResidentAssets {
public:
    Result<std::shared_ptr<const TemplateLibrary>> expansion(const std::filesystem::path & path) {
        const auto bytes = read_json_bytes(path);
        if (!bytes) return std::unexpected(bytes.error());
        const auto digest = sha256(*bytes);
        if (!digest) return std::unexpected(digest.error());
        if (const auto existing = expansions_.find(*digest); existing != expansions_.end()) return existing->second;
        const auto document = JsonDocument::parse(*bytes);
        if (!document) return std::unexpected(document.error());
        auto library = selection_value(sglang::read_library(root_view(*document)));
        if (!library) return std::unexpected(library.error());
        if (expansions_.size() >= 8) expansions_.clear();
        return expansions_.emplace(*digest, std::make_shared<const TemplateLibrary>(*std::move(library))).first->second;
    }

    Result<std::shared_ptr<const LoadedTemplates>> templates(const std::filesystem::path & directory,
        const Json::Array & headers, std::stop_token stop) {
        auto preimage = wire_json(Json(headers));
        if (!preimage) return std::unexpected(preimage.error());
        std::vector<std::string> sources;
        sources.reserve(headers.size());
        for (std::size_t index = 0; index < headers.size(); ++index) {
            if (stop.stop_requested()) return cancelled();
            auto bytes = read_json_bytes(directory / (std::to_string(index) + ".json"));
            if (!bytes) return std::unexpected(bytes.error());
            const auto digest = sha256(*bytes);
            sources.push_back(*std::move(bytes));
            if (!digest) return std::unexpected(digest.error());
            *preimage += *digest;
        }
        auto key = sha256(*preimage);
        if (!key) return std::unexpected(key.error());
        if (auto found = templates_.find(*key); found != templates_.end()) return found->second;

        LoadedTemplates loaded;
        std::map<std::string, SharedTemplateDefinition> definitions;
        const auto read_definition = [&](const Json & declaration, const std::string & pointer) -> Result<SharedTemplateDefinition> {
            if (stop.stop_requested()) return cancelled();
            const auto * reference = declaration.find("object");
            if (!reference) return TemplateDefinition::read(declaration, pointer).and_then(TemplateDefinition::freeze);
            const auto * address = std::get_if<std::string>(&reference->value);
            if (!address || address->size() != 64 || address->find_first_not_of("0123456789abcdef") != std::string::npos)
                return invalid_value("invalid published definition key", pointer);
            if (const auto found = definitions.find(*address); found != definitions.end()) return found->second;
            const auto document = JsonDocument::read(directory / "definitions" / (*address + ".json"));
            if (!document) return std::unexpected(document.error());
            const auto & body = root_view(*document);
            const auto digest = content_id(DigestDomain::template_definition, body);
            if (!digest) return std::unexpected(digest.error());
            if (*digest != *address) return invalid_value("published template definition differs from its content address", pointer);
            auto parsed = TemplateDefinition::read(body, pointer).and_then(TemplateDefinition::freeze);
            if (parsed) definitions.emplace(*digest, *parsed);
            return parsed;
        };
        for (std::size_t index = 0; index < headers.size(); ++index) {
            if (stop.stop_requested()) return cancelled();
            const auto file = JsonDocument::parse(sources[index]);
            if (!file) return std::unexpected(file.error());
            const auto & body = root_view(*file);
            const auto & header = headers[index];
            auto library = body.contains("schema_version") ? selection_value(sglang::read_library(body))
                : selection_value(TemplateLibrary::read_result(body, &header, read_definition));
            if (!library) return std::unexpected(library.error());
            const auto domain = JsonCursor(header).field("domain");
            if (!domain) return std::unexpected(domain.error());
            if (library->domain != domain->value())
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/domain", "template source domain differs from header"});
            for (const auto & entry : library->entries)
                if (auto known = sglang::require_action(entry.action); !known) return std::unexpected(known.error());
            loaded.libraries.emplace(index, *std::move(library));
        }
        if (!headers.empty()) {
            const auto adapter = framework(loaded.libraries);
            if (!adapter) return std::unexpected(adapter.error());
            auto imports = (*adapter)->link(loaded.libraries);
            if (!imports) return std::unexpected(imports.error());
            loaded.imports = *std::move(imports);
        }
        if (templates_.size() >= 8) {
            costs_.clear();
            templates_.clear();
        }
        return templates_.emplace(*std::move(key), std::make_shared<const LoadedTemplates>(std::move(loaded))).first->second;
    }

    Result<ServiceCosts *> costs(const std::filesystem::path & path, const std::shared_ptr<const LoadedTemplates> & source) {
        if (path.empty()) return &no_costs_;
        const auto bytes = read_json_bytes(path);
        if (!bytes) return std::unexpected(bytes.error());
        const auto digest = sha256(*bytes);
        if (!digest) return std::unexpected(digest.error());
        auto key = std::pair{*digest, source};
        if (auto found = costs_.find(key); found != costs_.end()) return &found->second;
        if (costs_.size() >= 8) costs_.clear();
        auto asset = JsonDocument::parse(*bytes);
        if (!asset) return std::unexpected(asset.error());
        return &costs_.try_emplace(std::move(key), *std::move(asset)).first->second;
    }

    Result<WorkerProtocol *> broker(const std::filesystem::path & path, int cancel_fd) {
        if (path.empty()) {
            retire("no worker required");
            return static_cast<WorkerProtocol *>(nullptr);
        }
        if (worker_ && path == worker_path_) return &*worker_;
        retire("broker changed");
        auto peer = WorkerProtocol::connect(path, cancel_fd);
        if (!peer) return std::unexpected(peer.error());
        worker_.emplace(*std::move(peer));
        worker_path_ = path;
        return &*worker_;
    }

    Result<void> reset() {
        if (!worker_) return {};
        auto result = worker_->reset();
        if (!result) worker_.reset();
        return result;
    }

    bool retire(std::string_view reason) {
        const bool confirmed = !worker_ || worker_->teardown(reason).has_value();
        worker_.reset();
        return confirmed;
    }

private:
    std::map<std::string, std::shared_ptr<const TemplateLibrary>, std::less<>> expansions_;
    std::map<std::string, std::shared_ptr<const LoadedTemplates>, std::less<>> templates_;
    std::map<std::pair<std::string, std::shared_ptr<const LoadedTemplates>>, ServiceCosts> costs_;
    ServiceCosts no_costs_;
    std::filesystem::path worker_path_;
    std::optional<WorkerProtocol> worker_;
};

enum class JobPhase { running, cancelling, publishing };

bool begin_publication(std::atomic<JobPhase> & phase) {
    auto running = JobPhase::running;
    return phase.compare_exchange_strong(running, JobPhase::publishing);
}

Result<Json> run_expansion(const ExpandJob & job, ResidentAssets & assets, std::stop_token stop, std::atomic<JobPhase> & phase) {
    StorageBudget budget(job.storage_bytes, "/body/input/storage_bytes");
    if (job.storage_bytes == 0 && !job.output.empty()) return std::unexpected(budget.exhausted());
    const auto library = assets.expansion(job.structure);
    if (!library) return std::unexpected(library.error());
    if (stop.stop_requested()) return cancelled();
    const auto input = JsonDocument::read(job.action);
    if (!input) return std::unexpected(input.error());
    const auto graph = instantiate_graph(**library, root_view(*input), stop);
    if (!graph) return std::unexpected(graph.error());
    if (stop.stop_requested()) return cancelled();
    const auto layout = graph->action_layout();
    if (!layout) return std::unexpected(layout.error());
    const auto identity = content_id(DigestDomain::layout, layout->identity);
    if (!identity) return std::unexpected(identity.error());
    auto document = graph->document();
    if (stop.stop_requested()) return cancelled();
    if (job.output.empty()) {
        if (!begin_publication(phase)) return cancelled();
        return Json{{"layout_id", *identity}, {"graph", std::move(document)}};
    }
    auto output = Publication::open(job.output, "result", budget);
    if (!output) return std::unexpected(output.error());
    if (auto written = output->append(document); !written) return std::unexpected(written.error());
    if (auto staged = output->prepare(); !staged) return std::unexpected(staged.error());
    if (!begin_publication(phase)) return cancelled();
    auto saved = output->finish();
    if (!saved) return std::unexpected(saved.error());
    return Json{{"layout_id", *identity}, {"output", receipt(*saved, false)}};
}

std::string_view basis_name(InputBasis basis) {
    switch (basis) {
        case InputBasis::measured: return "measured";
        case InputBasis::modeled: return "modeled";
        case InputBasis::nominal: return "nominal";
    }
    std::unreachable();
}

struct Terminal {
    std::string_view status;
    Json result;
};

Terminal interrupted(const Diagnostic & reason, Json partial, const std::optional<Json> & margins, bool retired) {
    Json body{{"diagnostic", diagnostic_document(reason)}, {"cleanup_confirmed", retired}, {"partial_outputs", std::move(partial)}};
    if (margins) body["poll_margins"] = *margins;
    return {reason.code() == ErrorCode::timeline_stalled ? "stalled" : "cancelled", std::move(body)};
}

Result<Terminal> run_simulation(const SimulateJob & job, const std::string & id, ResidentAssets & assets,
                                std::stop_token stop, int cancel_fd, std::atomic<JobPhase> & phase) {
    StorageBudget budget(job.storage_bytes, "/body/input/limits/storage_bytes");
    std::optional<ExecutionTrace> trace;
    std::optional<ExecutionInputsWriter> inputs;
    std::optional<Publication> staged;
    std::optional<PollMargins> margins;
    if (job.poll_margins) margins.emplace();
    std::optional<Json> snapshot;
    bool retired = true;
    bool used_worker = false;
    const auto run = [&]() -> Result<Terminal> {
        if (job.storage_bytes == 0 && (!job.result.empty() || !job.trace.empty() || !job.execution_inputs.empty() || !job.gaps.empty()))
            return std::unexpected(budget.exhausted());
        if (!job.trace.empty()) {
            auto publication = Publication::open(job.trace, "trace", budget);
            if (!publication) return std::unexpected(publication.error());
            trace.emplace(*std::move(publication));
        }
        std::optional<ExecutionInputs> measured;
        if (!job.measured.empty()) {
            auto conditions = ExecutionInputs::read(job.measured);
            if (!conditions) return std::unexpected(conditions.error());
            measured.emplace(*std::move(conditions));
        }
        if (!job.execution_inputs.empty()) {
            auto writer = measured ? measured->stream(job.execution_inputs, budget, stop)
                : ExecutionInputsWriter::open(job.execution_inputs, budget, job.basis, {});
            if (!writer) return std::unexpected(writer.error());
            inputs.emplace(*std::move(writer));
        }
        if (stop.stop_requested()) return cancelled();
        const auto task = JsonDocument::read(job.task);
        if (!task) return std::unexpected(task.error());
        const auto headers = JsonCursor(root_view(*task)).field("template_sources");
        if (!headers) return std::unexpected(headers.error());
        const auto rows = headers->as<Json::Array>();
        if (!rows) return std::unexpected(rows.error());
        auto loaded = assets.templates(job.structure, **rows, stop);
        if (!loaded) return std::unexpected(loaded.error());
        auto costs = assets.costs(job.performance, *loaded);
        if (!costs) return std::unexpected(costs.error());
        if (stop.stop_requested()) return cancelled();
        TemplateSelections selections((*loaded)->libraries);
        const auto connect_worker = [&] {
            used_worker = true;
            return assets.broker(job.broker, cancel_fd);
        };

        std::int64_t now = 0;
        auto * observer = trace ? &*trace : nullptr;
        auto result = sglang::simulate(selections, root_view(*task), measured ? &*measured : nullptr, **costs, connect_worker,
            observer, observer, observer, {job.basis, margins ? &*margins : nullptr, margins ? &snapshot : nullptr,
                &now, job.max_same_ns_events, stop, cancel_fd, id,
                inputs && !measured ? &*inputs : nullptr, job.scan_gaps});
        if (margins && !snapshot) snapshot = margins->document();

        auto gaps = Json::array();
        if (!result) return std::unexpected(result.error());
        const auto * scan = std::get_if<GapScan>(&*result);
        if (scan) for (const auto & gap : scan->gaps) gaps.push_back(gap.document());
        if (!scan && used_worker) {
            if (auto reset = assets.reset(); !reset) {
                retired = false;
                return std::unexpected(reset.error());
            }
        } else if (used_worker) {
            retired = assets.retire("template_gap");
        }
        auto outputs = Json::array();
        auto summary = scan ? Json{{"requests", wire_ordinal(scan->requests)},
            {"completed_requests", wire_ordinal(scan->completed_requests)}}
            : std::get<Json>(*std::move(result));
        summary["basis_mode"] = basis_name(job.basis);
        summary["template_imports"] = (*loaded)->imports;
        if (job.scan_gaps) {
            summary["scan_basis"] = "committed_prerequisites";
            summary["scan_visit_bound"] = 1024;
            summary["scan_truncated"] = scan && scan->truncated;
            summary["remaining_frontier"] = scan ? Json(scan->frontier) : Json::array();
        }
        if (gaps.empty() ? !job.result.empty() : !job.gaps.empty()) {
            auto opened = gaps.empty() ? Publication::open(job.result, "result", budget)
                                       : Publication::open(job.gaps, "gaps", budget);
            if (!opened) return std::unexpected(opened.error());
            staged.emplace(*std::move(opened));
            if (auto appended = staged->append(gaps.empty() ? summary : gaps); !appended) return std::unexpected(appended.error());
        }
        if (trace) if (auto prepared = trace->prepare(); !prepared) return std::unexpected(prepared.error());
        if (inputs) if (auto prepared = inputs->prepare(); !prepared) return std::unexpected(prepared.error());
        if (staged) if (auto prepared = staged->prepare(); !prepared) return std::unexpected(prepared.error());
        if (!begin_publication(phase)) return cancelled();
        std::optional<OutputReceipt> trace_receipt, inputs_receipt, document_receipt;
        if (trace) {
            auto saved = trace->finish(true);
            if (!saved) return std::unexpected(saved.error());
            trace_receipt = *std::move(saved);
        }
        if (inputs) {
            auto saved = inputs->finish(true);
            if (!saved) return std::unexpected(saved.error());
            inputs_receipt = *std::move(saved);
        }
        if (staged) {
            auto saved = staged->finish(true, true);
            if (!saved) return std::unexpected(saved.error());
            document_receipt = *std::move(saved);
        }
        if (trace) trace->commit();
        if (inputs) inputs->commit();
        if (staged) staged->commit();
        if (gaps.empty() && document_receipt) outputs.push_back(receipt(*document_receipt));
        if (trace_receipt) outputs.push_back(receipt(*trace_receipt));
        if (inputs_receipt) outputs.push_back(receipt(*inputs_receipt));
        if (!gaps.empty() && document_receipt) outputs.push_back(receipt(*document_receipt));

        Json body{{"now_ns", now}, {"summary", std::move(summary)}, {"outputs", std::move(outputs)}, {"gap_count", wire_ordinal(gaps.size())}};
        if (snapshot) body["poll_margins"] = *std::move(snapshot);
        const auto status = gaps.empty() ? "done" : "gap";
        if (!gaps.empty() && job.gaps.empty()) body["gaps"] = std::move(gaps);
        return Terminal{status, std::move(body)};
    };

    auto completed = run();
    if (completed) return completed;
    if (phase.load() == JobPhase::running) begin_publication(phase);
    const auto reason = phase.load() == JobPhase::cancelling ? cancelled().error() : completed.error();
    const bool confirmed = (!used_worker || assets.retire(error_name(reason.code()))) && retired;
    if (reason.code() != ErrorCode::cancelled && reason.code() != ErrorCode::timeline_stalled)
        return std::unexpected(reason);

    staged.reset();
    auto partial = Json::array();
    if (trace && trace->prepare(false)) {
        if (auto saved = trace->finish(); saved) partial.push_back(receipt(*saved));
    }
    if (inputs && inputs->prepare(false)) {
        if (auto saved = inputs->finish(); saved) partial.push_back(receipt(*saved));
    }
    if (margins && !snapshot) snapshot = margins->document();
    return interrupted(reason, std::move(partial), snapshot, confirmed);
}

Result<Json> run_job(const RunRequest & job, ResidentAssets & assets, std::stop_token stop, int cancel_fd, std::atomic<JobPhase> & phase) {
    auto completed = std::visit(Overloaded{
        [&](const ExpandJob & expand) { return run_expansion(expand, assets, stop, phase).transform([](Json graph) { return Terminal{"done", std::move(graph)}; }); },
        [&](const SimulateJob & simulate) { return run_simulation(simulate, job.id, assets, stop, cancel_fd, phase); }
    }, job.input);
    if (!completed && std::holds_alternative<ExpandJob>(job.input)) {
        if (phase.load() == JobPhase::running) begin_publication(phase);
        if (phase.load() == JobPhase::cancelling)
            completed = interrupted(cancelled().error(), Json::array(), std::nullopt, true);
    }
    if (!completed) return std::unexpected(completed.error());
    return Json{{"job_id", job.id}, {"status", completed->status}, {"result", std::move(completed->result)}};
}

struct ClientConnection {
    FramedUdsPeer peer;
    std::int64_t request = 0;
    std::size_t max_frame = kMaxFrameCeilingBytes;
    bool hello = false;
    std::set<std::string, std::less<>> finished;
    std::deque<std::pair<std::int64_t, std::uint64_t>> queued{};
    std::set<std::int64_t> queued_ids{};

    bool enqueue(std::int64_t id, std::string_view payload) {
        if (!peer.queue(payload)) return false;
        queued.emplace_back(id, peer.sent_bytes() + peer.queued_bytes());
        queued_ids.insert(id);
        return true;
    }

    bool write() {
        if (!peer.write()) return false;
        while (!queued.empty() && peer.sent_bytes() >= queued.front().second) {
            queued_ids.erase(queued.front().first);
            queued.pop_front();
        }
        return true;
    }
};

void signal(int fd) {
    while (::eventfd_write(fd, 1) < 0 && errno == EINTR) {}
}

struct ActiveJob {
    std::uint64_t owner;
    std::int64_t request;
    std::string identity;
    UniqueFd cancel;
    std::atomic<JobPhase> phase{JobPhase::running};
    std::string outcome;
    std::jthread worker;

    ActiveJob(std::uint64_t connection, std::int64_t request_id, std::string job_id, UniqueFd cancel_fd)
        : owner(connection), request(request_id), identity(std::move(job_id)), cancel(std::move(cancel_fd)) {}

    bool stop() {
        auto running = JobPhase::running;
        if (phase.compare_exchange_strong(running, JobPhase::cancelling)) {
            worker.request_stop();
            signal(cancel.get());
            return true;
        }
        return running == JobPhase::cancelling;
    }
};

class ManagementReactor {
public:
    ManagementReactor(UniqueFd listener, UniqueFd done, std::string digest)
        : listener_(std::move(listener)), done_(std::move(done)), digest_(std::move(digest)) {}

    ~ManagementReactor() {
        if (active_) {
            active_->stop();
            active_->worker.join();
        }
    }

    Result<void> run() {
        while (!closing_ || active_ || draining()) {
            std::vector<pollfd> descriptors{{listener_.get(), POLLIN, 0}, {done_.get(), POLLIN, 0}};
            std::vector<std::uint64_t> clients;
            for (const auto & [id, client] : connections_) {
                const short events = POLLIN | (client.peer.writing() ? POLLOUT : 0);
                descriptors.push_back({client.peer.fd(), events, 0});
                clients.push_back(id);
            }
            const int status = ::poll(descriptors.data(), descriptors.size(), -1);
            if (status < 0 && errno == EINTR) continue;
            if (status < 0) return std::unexpected(socket_error("poll management sockets"));
            if (descriptors[1].revents & POLLIN) settle();
            if (descriptors[0].revents & POLLIN) {
                auto accepted = FramedUdsPeer::accept(listener_.get());
                if (accepted && connections_.size() < 64)
                    connections_.emplace(next_conn_++, ClientConnection{*std::move(accepted), 0, kMaxFrameCeilingBytes, false, {}});
            }
            for (std::size_t index = 0; index < clients.size(); ++index) {
                const auto events = descriptors[index + 2].revents;
                if (events && connections_.contains(clients[index]) && !service(clients[index], events)) disconnect(clients[index]);
            }
        }
        assets_.retire("daemon closed");
        return {};
    }

private:
    bool draining() const {
        if (!shutdown_) return false;
        const auto found = connections_.find(shutdown_->first);
        return found != connections_.end() && found->second.peer.writing();
    }

    void disconnect(std::uint64_t owner) {
        if (active_ && active_->owner == owner) active_->stop();
        connections_.erase(owner);
    }

    bool service(std::uint64_t id, short events) {
        auto & client = connections_.at(id);
        if (events & POLLOUT) {
            if (!client.write()) return false;
        }
        if (events & POLLIN) {
            std::int64_t request = 0;
            auto frame = client.peer.read(&request);
            if (!frame || *frame) {
                if (request == 0) return false;
                if (request <= client.request) {
                    if (client.queued_ids.contains(request) ||
                        (active_ && active_->owner == id && active_->request == request) ||
                        (shutdown_ && *shutdown_ == std::pair{id, request})) return false;
                    return reply(client, request, conflict("/id", "request id must strictly increase"));
                }
                client.request = request;
                if (!frame) return reply(client, request, std::unexpected(frame.error()));
                auto command = parse_management(**frame);
                if (!command) return reply(client, request, std::unexpected(command.error()));
                return handle(client, id, request, *std::move(command));
            }
        }
        return !(events & (POLLERR | POLLHUP | POLLNVAL));
    }

    static bool reply(ClientConnection & client, std::int64_t request, Result<Json> result) {
        return client.enqueue(request, management_response(request, std::move(result), client.max_frame));
    }

    bool handle(ClientConnection & client, std::uint64_t conn, std::int64_t request, ManagementOperation command) {
        if (auto * hello = std::get_if<HelloRequest>(&command)) {
            if (client.hello) return reply(client, request, conflict("/op", "hello already negotiated"));
            auto payload = wire_json(Json{{"v", 2}, {"id", request}, {"ok", true},
                {"body", Json{{"role", "engine"}, {"nonce", std::move(hello->nonce)},
                    {"engine_sha256", digest_}, {"max_frame", wire_ordinal(hello->max_frame)}}}});
            if (!payload) return reply(client, request, std::unexpected(payload.error()));
            if (payload->size() > hello->max_frame)
                return reply(client, request, std::unexpected(Diagnostic{
                    ErrorCode::frame_too_large, "", "response exceeds negotiated max_frame"}));
            if (!client.enqueue(request, *payload)) return false;
            client.hello = true;
            client.max_frame = hello->max_frame;
            client.peer.set_limit(hello->max_frame);
            return true;
        }
        if (!client.hello) return reply(client, request, invalid_value("hello must be the first operation", "/op"));
        if (closing_) return reply(client, request, conflict("/op", "daemon is closing"));
        if (auto * job = std::get_if<RunRequest>(&command)) {
            if (active_) return reply(client, request, conflict("/body/job_id", "a job is already active"));
            if (client.finished.contains(job->id)) return reply(client, request, conflict("/body/job_id", "job id was already used"));
            UniqueFd cancel_fd(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC));
            if (cancel_fd.get() < 0) return reply(client, request, std::unexpected(socket_error("open cancellation event")));
            active_.emplace(conn, request, job->id, std::move(cancel_fd));
            auto & state = *active_;
            state.worker = std::jthread([this, &state, input = *std::move(job), limit = client.max_frame](std::stop_token stop) {
                auto result = run_job(input, assets_, stop, state.cancel.get(), state.phase);
                state.outcome = management_response(state.request, std::move(result), limit);
                signal(done_.get());
            });
            return true;
        }
        if (active_ && active_->owner != conn) return reply(client, request, conflict(std::holds_alternative<CancelRequest>(command) ? "/body/job_id" : "/op", "job belongs to another connection"));
        if (const auto * cancel = std::get_if<CancelRequest>(&command)) {
            if (active_ && active_->identity == cancel->id) {
                const auto state = active_->stop() ? "cancelling" : "already_finished";
                return reply(client, request, Json{{"job_id", cancel->id}, {"state", state}});
            }
            if (client.finished.contains(cancel->id))
                return reply(client, request, Json{{"job_id", cancel->id}, {"state", "already_finished"}});
            return reply(client, request, std::unexpected(Diagnostic{ErrorCode::invalid_reference, "/body/job_id", "unknown job"}));
        }
        closing_ = true;
        listener_ = UniqueFd{};
        shutdown_ = std::pair{conn, request};
        if (active_) {
            active_->stop();
            return true;
        }
        return reply(client, request, Json{{"state", "closed"}});
    }

    void settle() {
        eventfd_t value = 0;
        static_cast<void>(::eventfd_read(done_.get(), &value));
        if (!active_) return;
        auto & job = *active_;
        job.worker.join();
        if (const auto client = connections_.find(job.owner); client != connections_.end()) {
            client->second.finished.insert(job.identity);
            if (!client->second.enqueue(job.request, job.outcome)) disconnect(job.owner);
        }
        active_.reset();
        if (shutdown_) {
            const auto client = connections_.find(shutdown_->first);
            if (client != connections_.end() && !reply(client->second, shutdown_->second, Json{{"state", "closed"}}))
                disconnect(shutdown_->first);
        }
    }

    UniqueFd listener_, done_;
    std::string digest_;
    std::uint64_t next_conn_ = 1;
    std::map<std::uint64_t, ClientConnection> connections_;
    ResidentAssets assets_;
    std::optional<ActiveJob> active_;
    std::optional<std::pair<std::uint64_t, std::int64_t>> shutdown_;
    bool closing_ = false;
};

} // namespace

Result<void> serve_resident(const std::filesystem::path & socket) {
    auto digest = sha256_file("/proc/self/exe");
    if (!digest) return std::unexpected(digest.error());
    auto listener = FramedUdsPeer::listen(socket);
    if (!listener) return std::unexpected(listener.error());
    struct SocketCleanup {
        const std::filesystem::path & socket;
        ~SocketCleanup() { ::unlink(socket.c_str()); }
    } cleanup{socket};
    UniqueFd done(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC));
    if (done.get() < 0) return std::unexpected(socket_error("open job completion event"));
    std::cout << "ready\n" << std::flush;
    return ManagementReactor(*std::move(listener), std::move(done), *std::move(digest)).run();
}

} // namespace prologue
