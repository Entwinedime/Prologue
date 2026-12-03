#include "tools/serving.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <expected>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "adapters/sglang/serving_io.hpp"
#include "adapters/sglang/templates_io.hpp"
#include "core/contracts/json_io.hpp"
#include "core/contracts/serving.hpp"
#include "core/performance/performance_io.hpp"
#include "core/serving/controller/control_peer.hpp"
#include "core/serving/service_times.hpp"
#include "core/serving/serving_io.hpp"
#include "core/templates/selection.hpp"
#include "core/templates/template_io.hpp"
#include "tools/execution_trace.hpp"

namespace prologue {
namespace {

using Json = nlohmann::json;

class StreamPeer final : public ControlPeer {
public:
    explicit StreamPeer(const std::filesystem::path & path) {
        if (path.empty()) {
            if (std::signal(SIGPIPE, SIG_IGN) == SIG_ERR) throw std::system_error(errno, std::generic_category(), "ignore SIGPIPE for native control streams");
            return;
        }
        sockaddr_un address{};
        const auto name = path.string();
        if (name.size() >= sizeof(address.sun_path)) throw std::invalid_argument("native control socket path is too long");
        address.sun_family = AF_UNIX;
        std::ranges::copy(name, address.sun_path);

        socket_.fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (socket_.fd == -1) throw std::system_error(errno, std::generic_category(), "open native control socket");
        if (::connect(socket_.fd, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == -1)
            throw std::system_error(errno, std::generic_category(), "connect native control socket");
    }

    bool connected() const { return connected_; }

    void diagnostics(bool trace, bool measured) {
        decode_.trace = trace;
        decode_.measured = measured;
    }

    PeerMessage receive() override {
        const auto input = socket_.fd == -1 ? STDIN_FILENO : socket_.fd;
        std::array<char, 8'192> buffer;
        auto newline = rx_buffer_.find('\n');
        while (newline == std::string::npos) {
            const auto count = ::read(input, buffer.data(), buffer.size());
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) {
                connected_ = false;
                if (count < 0) throw std::system_error(errno, std::generic_category(), "read native control frame");
                throw std::runtime_error("native control endpoint closed");
            }
            const auto offset = rx_buffer_.size();
            rx_buffer_.append(buffer.data(), static_cast<std::size_t>(count));
            newline = rx_buffer_.find('\n', offset);
        }

        try {
            auto message = read_peer_message(std::string_view(rx_buffer_).substr(0, newline), decode_);
            rx_buffer_.erase(0, newline + 1);
            return message;
        }
        catch (const std::exception & error) {
            connected_ = false;
            throw std::runtime_error("invalid native control frame: " + std::string(error.what()));
        }
    }

    void send(const PeerCommand & message) override {
        const auto frame = encode_peer_command(message);
        for (std::size_t offset = 0; offset < frame.size();) {
            const auto * data = frame.data() + offset;
            const auto size = frame.size() - offset;
            const auto count = socket_.fd == -1 ? ::write(STDOUT_FILENO, data, size) : ::send(socket_.fd, data, size, MSG_NOSIGNAL);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) {
                connected_ = false;
                if (count < 0) throw std::system_error(errno, std::generic_category(), "send native control frame");
                throw std::runtime_error("native control endpoint cannot receive");
            }
            offset += static_cast<std::size_t>(count);
        }
    }

    std::optional<std::string> reset() {
        send(PeerReset{});
        std::optional<std::string> failure;
        while (true) {
            const auto frame = receive();
            if (std::holds_alternative<PeerResetDone>(frame)) return failure;
            if (const auto * error = std::get_if<PeerFailure>(&frame); error && !failure) failure = error->error;
        }
    }

private:
    struct UniqueFd {
        UniqueFd() = default;
        ~UniqueFd() {
            if (fd != -1) ::close(fd);
        }
        UniqueFd(const UniqueFd &) = delete;
        UniqueFd & operator=(const UniqueFd &) = delete;

        int fd = -1;
    };

    UniqueFd socket_;
    std::string rx_buffer_;
    bool connected_ = true;
    PeerDecode decode_{ [](std::string_view action, JsonValue facts) { return sglang::NativeTemplates::condition(action, facts); }, false, false };
};

class ServingProgram {
public:
    ServingProgram(const std::filesystem::path & templates, const Json & setup, const ServingOptions & options)
        : libraries_(load(templates, setup.at("template_sources"))),
          imports_(sglang::link_serving_libraries(libraries_)),
          selections_(libraries_),
          costs_(options.costs.empty() ? std::nullopt : std::optional(read_cost_library(options.costs)), options.policy,
                 read_domain_context(options.topology_context)) {
        if (costs_.available()) {
            for (auto & [_, library] : libraries_) {
                library.definition_keys.reserve(library.definitions.size());
                for (const auto & definition : library.definitions) library.definition_keys.push_back(template_document(*definition).dump());
            }
        }
    }

    std::expected<Json, ServingGap> run(const Json & task, const Json & timing, StreamPeer & peer, GapCollector * collector,
                                        const std::filesystem::path & trace_path = {}) {
        std::unique_ptr<ExecutionTrace> trace;
        if (!trace_path.empty()) trace = std::make_unique<ExecutionTrace>(trace_path);
        peer.diagnostics(trace != nullptr, !timing.is_null());
        auto output = sglang::serve(selections_, sglang::read_serving_task(selections_, task, timing), costs_, peer, trace.get(), trace.get(), collector);
        if (!output) return std::unexpected(std::move(output.error()));

        auto result = serving_result_document(output->result);
        result.update(timing_document(output->timing, costs_));
        result["cpu_protocol"] = cpu_summary_document(output->cpu);
        if (output->observed_ingress) result["arrival_basis"] = "supplied_ingress";
        result["template_imports"] = imports_;
        if (trace) trace->finish();
        return result;
    }

    Json gap_report(const GapCollector & collector, bool truncated, const Json & result) const {
        auto report = gap_report_document(costs_.library(), collector, costs_.policy(), truncated);
        if (!truncated) {
            for (const auto field : { "actions", "completed_events", "work_intervals" }) report[field] = result.at(field);
        }
        return report;
    }

    Json publish_gap(const std::filesystem::path & directory, const ServingGap & gap) const {
        return std::visit(Overloaded{
                              [&](const TemplateGapInfo & details) {
                                  auto document = template_document(details);
                                  Publication(directory / "template-gap.json").write(document);
                                  return document;
                              },
                              [&](const auto & details) {
                                  auto document = serving_cost_gap_document(costs_.library(), details);
                                  Publication(directory / "cost-gap.json").write(document);
                                  return document;
                              },
                          },
                          gap);
    }

private:
    static std::map<std::size_t, TemplateLibrary> load(const std::filesystem::path & directory, const Json & headers) {
        std::map<std::size_t, TemplateLibrary> libraries;
        std::map<std::string, SharedTemplateDefinition> definitions;
        const auto definition = [&](const Json & declaration) {
            const auto reference = declaration.find("object");
            if (reference == declaration.end()) return TemplateDefinition::freeze(read_template_definition(declaration));
            const auto & key = reference->get_ref<const std::string &>();
            const auto [found, fresh] = definitions.try_emplace(key);
            if (fresh) found->second = TemplateDefinition::freeze(read_template_definition(read_json(directory / "definitions" / (key + ".json"))));
            return found->second;
        };
        for (const auto & header : headers) {
            const auto index = libraries.size();
            const JsonFile body(directory / (std::to_string(index) + ".json"));
            libraries.emplace(index, read_template_library(body.root(), &header, definition));
        }
        return libraries;
    }

    std::map<std::size_t, TemplateLibrary> libraries_;
    const Json imports_;
    TemplateSelections selections_;
    ServiceCosts costs_;
};

Json run_job(ServingProgram & program, StreamPeer & peer, const std::filesystem::path & directory, const std::optional<GapCollectionConfig> & collection) {
    std::optional<GapCollector> collector;
    if (collection) collector.emplace(*collection);
    const auto failed = [](std::string_view error) {
        return Json{
            { "status", "failed" },
            {  "error",    error }
        };
    };
    std::expected<Json, ServingGap> result;
    try {
        result = program.run(read_json(directory / "task.json"), nullptr, peer, collector ? &*collector : nullptr);
    }
    catch (const std::exception & error) {
        if (!peer.connected()) throw;
        peer.reset();
        return failed(error.what());
    }

    // The next workload can start only after the native world and its pipes have closed.
    auto control_failure = peer.reset();
    try {
        if (!result) {
            const auto & gap = result.error();
            const bool truncated = std::holds_alternative<TemplateGapInfo>(gap);
            if (collector && truncated) Publication(directory / "cost-gaps.json").write(program.gap_report(*collector, true, nullptr));
            program.publish_gap(directory, gap);
            return {
                { "status", truncated ? "template_gap" : "cost_gap" }
            };
        }
        if (control_failure) return failed(*control_failure);

        if (collector) {
            Publication(directory / "cost-gaps.json").write(program.gap_report(*collector, false, *result));
            if (collector->unique_count()) {
                return {
                    {         "status",          "gaps_collected" },
                    {    "unique_gaps", collector->unique_count() },
                    { "total_gap_hits",   collector->total_hits() }
                };
            }
        }
        Publication(directory / "result.json").write(*result);
        return {
            { "status", "complete" }
        };
    }
    catch (const std::exception & error) {
        return failed(error.what());
    }
}
} // namespace

std::expected<std::optional<Json>, Json> serve_one(const std::filesystem::path & templates, const std::filesystem::path & task_path,
                                                   const std::filesystem::path & output, const ServingOptions & options) {
    if (!options.timing.empty() && !options.costs.empty()) throw std::invalid_argument("select either measured execution inputs or independent costs");

    if (options.collection) {
        const auto gaps = std::filesystem::weakly_canonical(options.collect_gaps);
        if (gaps == std::filesystem::weakly_canonical(output) || gaps == std::filesystem::weakly_canonical(output.parent_path() / "template-gap.json"))
            throw std::invalid_argument("--collect-gaps requires a distinct output path");
    }

    StreamPeer peer(options.socket);
    const auto task = read_json(task_path);
    ServingProgram program(templates, task, options);
    std::optional<GapCollector> collector;
    if (options.collection) collector.emplace(*options.collection);
    const auto timing = options.timing.empty() ? Json{} : read_json(options.timing);
    auto result = program.run(task, timing, peer, collector ? &*collector : nullptr, options.trace);
    if (!result) {
        const auto & gap = result.error();
        if (collector && std::holds_alternative<TemplateGapInfo>(gap)) Publication(options.collect_gaps).write(program.gap_report(*collector, true, nullptr));
        return std::unexpected(program.publish_gap(output.parent_path(), gap));
    }
    if (collector) {
        Publication(options.collect_gaps).write(program.gap_report(*collector, false, *result));
        if (collector->unique_count()) return std::nullopt;
    }
    return std::move(*result);
}

void serve_batch(const std::filesystem::path & templates, const std::filesystem::path & setup, const std::filesystem::path & jobs,
                 const ServingOptions & options) {
    if (options.socket.empty()) throw std::invalid_argument("serve-batch requires a separate native control socket");
    StreamPeer peer(options.socket);
    const auto task = read_json(setup);
    ServingProgram program(templates, task, options);

    std::string line;
    while (std::getline(std::cin, line)) {
        const auto identity = read_nonnegative_integer(Json::parse(line), "batch workload identity");
        auto receipt = run_job(program, peer, jobs / std::to_string(identity), options.collection);
        receipt["run"] = identity;
        std::cout << receipt.dump() << '\n' << std::flush;
        if (!std::cout) throw std::runtime_error("batch command endpoint disconnected");
    }
    peer.send(PeerClose{});
}
} // namespace prologue
