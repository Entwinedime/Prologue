#include "tools/serving.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "adapters/registry.hpp"
#include "adapters/sglang/contract.hpp"
#include "core/legacy/json_io.hpp"
#include "core/legacy/result_bridge.hpp"
#include "core/contracts/serving.hpp"
#include "core/serving/controller/control_peer.hpp"
#include "core/serving/service_times.hpp"
#include "core/templates/selection.hpp"
#include "core/serving/sglang_session.hpp"
#include "tools/execution_trace.hpp"

namespace prologue {
namespace {

using Json = nlohmann::json;

class StreamPeer final : public ControlPeer {
public:
    explicit StreamPeer(const std::filesystem::path & path) {
        if (path.empty()) return;
        sockaddr_un address{};
        const auto name = path.string();
        if (name.size() >= sizeof(address.sun_path)) throw std::invalid_argument("native control socket path is too long");
        address.sun_family = AF_UNIX;
        std::ranges::copy(name, address.sun_path);

        const auto socket = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (socket == -1) throw std::system_error(errno, std::generic_category(), "open native control socket");
        input_ = open(socket, "r");
        if (::connect(socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) == -1)
            throw std::system_error(errno, std::generic_category(), "connect native control socket");

        const auto writer = ::fcntl(socket, F_DUPFD_CLOEXEC, 0);
        if (writer == -1) throw std::system_error(errno, std::generic_category(), "duplicate native control socket");
        output_ = open(writer, "w");
    }

    Json receive() override {
        auto * stream = input_ ? input_.get() : stdin;
        std::string line;
        for (int next; (next = std::getc(stream)) != EOF;) {
            if (next == '\n') return parse_json(line);
            if (line.size() == max_frame_bytes)
                throw DiagnosticError({ErrorCode::limit, "", "native control frame exceeds byte budget"});
            line += static_cast<char>(next);
        }
        throw DiagnosticError({ErrorCode::io, "", "native control endpoint closed before a complete frame"});
    }

    void send(const Json & message) override {
        auto encoded = wire_json(structured_json(message));
        if (!encoded) throw DiagnosticError(std::move(encoded.error()));
        if (encoded->size() > max_frame_bytes)
            throw DiagnosticError({ErrorCode::limit, "", "native control frame exceeds byte budget"});
        *encoded += '\n';
        auto * stream = output_ ? output_.get() : stdout;
        if (std::fwrite(encoded->data(), 1, encoded->size(), stream) != encoded->size() || std::fflush(stream) != 0)
            throw DiagnosticError({ErrorCode::io, "", "native control endpoint cannot receive"});
    }

    void reset() {
        send({{"kind", "reset"}});
        while (receive().at("kind") != "reset_done") {}
    }

private:
    struct CloseFile {
        void operator()(std::FILE * file) const { std::fclose(file); }
    };
    using File = std::unique_ptr<std::FILE, CloseFile>;

    static File open(int descriptor, const char * mode) {
        if (auto * file = ::fdopen(descriptor, mode)) return File(file);
        const auto error = errno;
        ::close(descriptor);
        throw std::system_error(error, std::generic_category(), "open native control stream");
    }

    File input_, output_;
    static constexpr std::size_t max_frame_bytes = 8 * 1024 * 1024;
};

class PublishedTemplates {
public:
    explicit PublishedTemplates(std::filesystem::path directory) : directory_(std::move(directory)) {}

    prologue::TemplateLibrary read(std::size_t index, const nlohmann::json & header) {
        const JsonFile body(directory_ / (std::to_string(index) + ".json"));
        auto document = structured_json(root_view(body).materialize());
        if (document.contains("schema_version")) {
            auto library = unwrap_selection_or_throw(sglang::read_library(document));
            if (library.domain != structured_json(header.at("domain")))
                throw DiagnosticError({ErrorCode::invalid_reference, "/domain", "serving header disagrees with addressed library"});
            return library;
        }
        const auto environment = structured_json(header);
        auto library = unwrap_selection_or_throw(prologue::TemplateLibrary::read_result(document, &environment, [this](const auto & declaration, const auto & pointer) {
            return definition(declaration, pointer);
        }));
        for (const auto & entry : library.entries)
            if (auto valid = sglang::require_action(entry.action); !valid) throw DiagnosticError(valid.error());
        return library;
    }

private:
    std::filesystem::path directory_;
    std::map<std::string, prologue::SharedTemplateDefinition> definitions_;

    Result<SharedTemplateDefinition> definition(const StructuredValue & declaration, const std::string & pointer) {
        using prologue::TemplateDefinition;
        const auto reference = declaration.find("object");
        if (!reference) return TemplateDefinition::read(declaration, pointer).and_then(TemplateDefinition::freeze);
        const auto * key = std::get_if<std::string>(&reference->value);
        if (!key || key->size() != 64 || key->find_first_not_of("0123456789abcdef") != std::string::npos)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/definitions/object", "invalid published definition key"});
        if (const auto found = definitions_.find(*key); found != definitions_.end()) return found->second;

        // Published addresses identify the canonical JSON body, independently of each worker's definition id.
        const auto document = JsonDocument::read(directory_ / "definitions" / (*key + ".json"));
        if (!document) return std::unexpected(document.error());
        const auto & body = root_view(*document);
        const auto digest = content_id(DigestDomain::template_definition, body);
        if (!digest) return std::unexpected(digest.error());
        if (*digest != *key)
            return std::unexpected(Diagnostic{ErrorCode::invalid_value, "/definitions/object",
                "published template definition differs from its content address: " + *key});
        auto parsed = TemplateDefinition::read(body, pointer).and_then(TemplateDefinition::freeze);
        if (parsed) definitions_.emplace(*digest, *parsed);
        return parsed;
    }
};

Json input_object(const std::filesystem::path & path, std::string_view label) {
    if (path.empty()) return nullptr;
    auto document = read_json(path);
    if (!document.is_object()) throw std::invalid_argument(std::string(label) + " requires an object");
    return document;
}

void check_task_fields(const Json & task) {
    for (const auto & [field, _] : task.items()) {
        if (field != "template_sources" && field != "instances" && field != "workload" && field != "given_work_ns")
            throw std::invalid_argument("unknown serving input field: " + field);
    }
}

class ServingProgram {
public:
    ServingProgram(const std::filesystem::path & templates, const Json & setup, const std::filesystem::path & costs)
        : libraries_(load(templates, setup.at("template_sources"))), adapter_(*unwrap_or_throw(framework(libraries_))),
          imports_(unwrap_or_throw(adapter_.link(libraries_))), selections_(libraries_), costs_(costs) {}

    Json run(const Json & task, const Json & timing, ControlPeer & peer, const std::filesystem::path & trace_path = {}) {
        std::unique_ptr<ExecutionTrace> trace;
        if (!trace_path.empty()) trace = std::make_unique<ExecutionTrace>(trace_path);
        auto result = sglang::serve(selections_, task, timing, costs_, peer, trace.get(), trace.get(), trace.get());
        result["template_imports"] = imports_;
        if (trace) trace->finish();
        return result;
    }

private:
    static std::map<std::size_t, TemplateLibrary> load(const std::filesystem::path & directory, const Json & headers) {
        std::map<std::size_t, TemplateLibrary> libraries;
        PublishedTemplates published(directory);
        for (const auto & header : headers.get_ref<const Json::array_t &>()) {
            const auto index = libraries.size();
            libraries.emplace(index, published.read(index, header));
        }
        if (libraries.empty()) throw std::invalid_argument("serving needs a template source");
        return libraries;
    }

    std::map<std::size_t, TemplateLibrary> libraries_;
    const Framework & adapter_;
    const Json imports_;
    TemplateSelections selections_;
    ServiceCosts costs_;
};

Json run_job(ServingProgram & program, StreamPeer & peer, const std::filesystem::path & directory) {
    Json receipt = {{"status", "complete"}};
    Json output;
    try {
        const auto task = read_json(directory / "task.json");
        check_task_fields(task);
        if (task.contains("template_sources")) throw std::invalid_argument("batch workload cannot replace the loaded templates");
        output = program.run(task, nullptr, peer);
    } catch (const CostGap & gap) {
        receipt = {{"status", "cost_gap"}};
        Publication(directory / "cost-gap.json").write(gap.details());
    } catch (const TemplateGap & gap) {
        receipt = {{"status", "template_gap"}};
        Publication(directory / "template-gap.json").write(gap.details());
    } catch (const DiagnosticError & error) {
        receipt = {{"status", "failed"}, {"error", diagnostic_json(error.diagnostic())}};
    } catch (const std::exception & error) {
        receipt = {{"status", "failed"}, {"error", diagnostic_json({ErrorCode::invalid_value, "", error.what()})}};
    }

    // The next workload can start only after the native world and its pipes have closed.
    peer.reset();
    if (receipt.at("status") == "complete") Publication(directory / "result.json").write(output);
    return receipt;
}

} // namespace

Json serve_one(const std::filesystem::path & templates, const std::filesystem::path & task_path,
               const std::filesystem::path & output, const ServingOptions & options) {
    if (!options.timing.empty() && !options.costs.empty())
        throw std::invalid_argument("select either measured execution inputs or independent costs");

    StreamPeer peer(options.socket);
    try {
        const auto task = read_json(task_path);
        check_task_fields(task);
        ServingProgram program(templates, task, options.costs);
        return program.run(task, input_object(options.timing, "execution inputs"), peer, options.trace);
    } catch (const CostGap & gap) {
        Publication(output.parent_path() / "cost-gap.json").write(gap.details());
        throw;
    } catch (const TemplateGap & gap) {
        Publication(output.parent_path() / "template-gap.json").write(gap.details());
        throw;
    }
}

void serve_batch(const std::filesystem::path & templates, const std::filesystem::path & setup,
                 const std::filesystem::path & jobs, const std::filesystem::path & costs, const std::filesystem::path & socket) {
    if (socket.empty()) throw std::invalid_argument("serve-batch requires a separate native control socket");
    StreamPeer peer(socket);
    const auto task = read_json(setup);
    check_task_fields(task);
    ServingProgram program(templates, task, costs);
    std::size_t next = 0;

    std::string line;
    char next_byte;
    while (std::cin.get(next_byte)) {
        if (next_byte != '\n') {
            if (line.size() == 128) throw std::invalid_argument("batch request exceeds its byte budget");
            line += next_byte;
            continue;
        }
        const auto identity = read_nonnegative_integer(parse_json(line), "batch workload identity");
        line.clear();
        if (static_cast<std::uint64_t>(identity) != next++) throw std::invalid_argument("batch workload identities must increase from zero");
        auto receipt = run_job(program, peer, jobs / std::to_string(identity));
        receipt["run"] = identity;
        std::cout << receipt.dump() << '\n' << std::flush;
        if (!std::cout) throw std::runtime_error("batch command endpoint disconnected");
    }
    if (!line.empty() || !std::cin.eof()) throw std::invalid_argument("batch request is incomplete");
    peer.send({{"kind", "close"}});
}

} // namespace prologue
