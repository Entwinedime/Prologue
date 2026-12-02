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

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "adapters/registry.hpp"
#include "core/contracts/json_io.hpp"
#include "core/contracts/serving.hpp"
#include "core/serving/controller/control_peer.hpp"
#include "core/serving/service_times.hpp"
#include "core/templates/selection.hpp"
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

        const auto writer = ::dup(socket);
        if (writer == -1) throw std::system_error(errno, std::generic_category(), "duplicate native control socket");
        output_ = open(writer, "w");
    }

    ~StreamPeer() override { std::free(line_); }

    Json receive() override {
        const auto count = ::getline(&line_, &capacity_, input_ ? input_.get() : stdin);
        if (count < 0) throw std::runtime_error("native control endpoint closed");
        const std::string_view line(line_, static_cast<std::size_t>(count));
        try {
            return parse_json(line);
        } catch (const std::invalid_argument & error) {
            throw std::runtime_error("invalid native control frame: " + std::string(line.substr(0, 160)) + " (" + error.what() + ")");
        }
    }

    void send(const Json & message) override {
        const auto frame = message.dump() + '\n';
        auto * stream = output_ ? output_.get() : stdout;
        if (std::fwrite(frame.data(), 1, frame.size(), stream) != frame.size() || std::fflush(stream) != 0)
            throw std::runtime_error("native control endpoint cannot receive");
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
    char * line_ = nullptr;
    std::size_t capacity_ = 0;
};

class PublishedTemplates {
public:
    explicit PublishedTemplates(std::filesystem::path directory) : directory_(std::move(directory)) {}

    prologue::TemplateLibrary read(std::size_t index, const nlohmann::json & header) {
        const JsonFile body(directory_ / (std::to_string(index) + ".json"));
        return prologue::TemplateLibrary::read(body.root(), &header, [this](const auto & declaration) {
            return definition(declaration);
        });
    }

private:
    std::filesystem::path directory_;
    std::map<std::string, prologue::SharedTemplateDefinition> definitions_;

    prologue::SharedTemplateDefinition definition(const nlohmann::json & declaration) {
        using prologue::TemplateDefinition;
        const auto reference = declaration.find("object");
        if (reference == declaration.end()) return TemplateDefinition::freeze(TemplateDefinition::read(declaration));
        const auto & key = reference->get_ref<const std::string &>();
        if (key.size() != 64 || key.find_first_not_of("0123456789abcdef") != std::string::npos)
            throw std::invalid_argument("invalid published template definition key");
        if (const auto found = definitions_.find(key); found != definitions_.end()) return found->second;

        // Published addresses identify the canonical JSON body, independently of each worker's definition id.
        const auto body = read_json(directory_ / "definitions" / (key + ".json"));
        const auto digest = prologue::sha256(body.dump(-1, ' ', true));
        if (digest != key) throw std::invalid_argument("published template definition differs from its content address: " + key);
        auto parsed = TemplateDefinition::freeze(TemplateDefinition::read(body));
        definitions_.emplace(digest, parsed);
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
    ServingProgram(const std::filesystem::path & templates, const Json & setup, const ServingOptions & options)
        : libraries_(load(templates, setup.at("template_sources"))), adapter_(framework(libraries_)),
          imports_(adapter_.link(libraries_)), selections_(libraries_), costs_(options.costs, options.policy, read_domain_context(options.topology_context)) {}

    Json run(const Json & task, const Json & timing, ControlPeer & peer, const std::filesystem::path & trace_path = {}) {
        std::unique_ptr<ExecutionTrace> trace;
        if (!trace_path.empty()) trace = std::make_unique<ExecutionTrace>(trace_path);
        auto result = adapter_.serve(selections_, task, timing, costs_, peer, trace.get(), trace.get(), trace.get());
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
    } catch (const std::exception & error) {
        receipt = {{"status", "failed"}, {"error", error.what()}};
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
        ServingProgram program(templates, task, options);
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
                 const std::filesystem::path & jobs, const ServingOptions & options) {
    if (options.socket.empty()) throw std::invalid_argument("serve-batch requires a separate native control socket");
    StreamPeer peer(options.socket);
    const auto task = read_json(setup);
    check_task_fields(task);
    ServingProgram program(templates, task, options);
    std::size_t next = 0;

    std::string line;
    while (std::getline(std::cin, line)) {
        const auto identity = read_nonnegative_integer(Json::parse(line), "batch workload identity");
        if (static_cast<std::uint64_t>(identity) != next++) throw std::invalid_argument("batch workload identities must increase from zero");
        auto receipt = run_job(program, peer, jobs / std::to_string(identity));
        receipt["run"] = identity;
        std::cout << receipt.dump() << '\n' << std::flush;
        if (!std::cout) throw std::runtime_error("batch command endpoint disconnected");
    }
    peer.send({{"kind", "close"}});
}

} // namespace prologue
