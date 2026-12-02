#include "core/serving/sglang_session.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "adapters/sglang/actions.hpp"
#include "adapters/sglang/templates.hpp"
#include "core/contracts/checked_duration.hpp"
#include "core/contracts/serving.hpp"
#include "core/serving/action_graphs.hpp"
#include "core/serving/controller/worker_protocol.hpp"
#include "core/serving/controller/native.hpp"
#include "core/serving/execution/dependencies.hpp"
#include "core/serving/execution/timeline.hpp"
#include "core/serving/resources/kv_pool.hpp"
#include "core/serving/resources/service.hpp"
#include "core/serving/execution_inputs.hpp"
#include "core/serving/service_times.hpp"
#include "core/serving/session.hpp"
#include "core/templates/selection.hpp"

namespace prologue::sglang {
namespace {

class SessionActionGraphs final : public ActionGraphs {
public:
    SessionActionGraphs(NativeActionGraphs native, const KvPool & pool, std::span<const Request> requests)
        : native_(std::move(native)), pool_(pool), requests_(requests) {}

    Result<ActionOutcome> build(const ServingAction & action, const StructuredValue & bindings,
                      std::vector<TemplateInterval> * origins, std::stop_token stop) override {
        auto built = native_.build(action, bindings, origins, stop);
        if (!built) return std::unexpected(built.error());
        if (auto * gap = std::get_if<SelectionGap>(&*built); gap && gap->structural) {
            if (auto qualified = qualify_gap(*gap, action); !qualified)
                return std::unexpected(qualified.error());
            return std::move(*gap->structural);
        }
        return selection_value(std::move(built)).transform([](CoarseGraph graph) -> ActionOutcome { return graph; });
    }

    Result<std::map<std::string, TensorLayout>> outputs(std::string_view action, const StructuredValue & condition,
                                                const Parameters & parameters) const override {
        return selection_value(native_.outputs(action, condition, parameters));
    }

    Result<std::optional<StructuralGap>> probe(const ServingAction & action, const StructuredValue & bindings) const override {
        auto gap = native_.probe(action, bindings);
        if (!gap) return std::unexpected(gap.error());
        if (!*gap) return std::nullopt;
        if (auto qualified = qualify_gap(**gap, action); !qualified) return std::unexpected(qualified.error());
        return std::move((*gap)->structural);
    }

    [[nodiscard]] Result<void> qualify_bindings(const StructuredValue & bindings, const StructuredValue & work) const override {
        return native_.qualify_bindings(bindings, work);
    }

    void append_retained_bindings(std::vector<std::string_view> & bindings) const override {
        native_.append_retained_bindings(bindings);
    }

private:
    Result<void> qualify_gap(SelectionGap & selection, const ServingAction & action) const {
        auto & gap = *selection.structural;
        if (auto geometry = qualify_geometry(gap, action); !geometry) return geometry;
        if (selection.details.is_object()) {
            StructuredValue::SortedObject recipe;
            for (const auto key : {"status", "action", "condition", "parameters", "domain", "members",
                                   "prebuilt_members", "context", "callers", "continuation", "cut"}) {
                if (const auto * value = selection.details.find(key)) recipe.emplace(key, *value);
            }
            if (recipe.contains("domain")) {
                auto encoded = wire_json(recipe);
                if (!encoded) return std::unexpected(encoded.error());
                if (encoded->size() > 1'048'576)
                    return std::unexpected(Diagnostic{ErrorCode::limit, "/work", "current cut exceeds the structural recipe limit"});
                gap.state_summary.emplace("recipe", std::move(recipe));
            }
        }
        return {};
    }

    Result<void> qualify_geometry(StructuralGap & gap, const ServingAction & action) const {
        const bool supplied_geometry = !gap.page_table_geometry.empty();
        gap.page_table_geometry.clear();
        const auto & work = action.work;
        const bool requires_slot = action.name == "run_batch" || action.name == "kv_enqueue" ||
            action.name == "kv_transfer" || action.name == "host_read";
        auto members_result = admitted_members(work);
        if (!members_result) return std::unexpected(members_result.error());
        const auto members = *std::move(members_result);
        if (supplied_geometry && members.empty())
            return invalid_value("page geometry requires a referenced request", "/work/page_table_geometry");
        for (std::size_t index = 0; index < members.size(); ++index) {
            const JsonCursor member(members[index], "/work/members/" + std::to_string(index));
            const auto id = member.read<std::string>("id");
            if (!id) return std::unexpected(id.error());
            const auto found = std::ranges::find(requests_, *id, &Request::id);
            if (found == requests_.end())
                return std::unexpected(Diagnostic{ErrorCode::invalid_reference, member.pointer() + "/id", "unknown request"});
            const auto request = static_cast<std::size_t>(found - requests_.begin());
            auto resident_result = pool_.residence(request);
            if (!resident_result) return std::unexpected(resident_result.error());
            const auto * resident = *std::move(resident_result);
            if (!resident->slot) {
                if (requires_slot || supplied_geometry || member.value().contains("slot"))
                    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, member.pointer() + "/slot", "request has no live slot"});
                continue;
            }
            if (supplied_geometry || member.value().contains("slot")) {
                const auto slot = member.read<std::size_t>("slot");
                if (!slot) return std::unexpected(slot.error());
                if (*slot != resident->slot->slot)
                    return std::unexpected(Diagnostic{ErrorCode::invalid_reference, member.pointer() + "/slot", "slot differs from the live request slot"});
            }
            const auto lengths = member_parameters(member.value(), member.pointer());
            if (!lengths) return std::unexpected(lengths.error());
            auto tokens_result = checked_add(lengths->at("context_tokens"), lengths->at("new_tokens"), member.pointer());
            if (!tokens_result) return std::unexpected(tokens_result.error());
            const auto tokens = *std::move(tokens_result);
            if (tokens > resident->allocated_tokens)
                return invalid_value("action extent exceeds allocated tokens", member.pointer());
            auto pages_result = pool_.ranges(request, 0, tokens);
            if (!pages_result) return std::unexpected(pages_result.error());
            const auto pages = *std::move(pages_result);
            if (pages.size() > 65'536 - gap.page_table_geometry.size())
                return std::unexpected(Diagnostic{ErrorCode::limit, "/work/page_table_geometry", "active page geometry exceeds the evidence budget"});
            for (const auto & page : pages) {
                auto generation_result = StructuredValue::checked_integer(page.generation);
                if (!generation_result) return std::unexpected(generation_result.error());
                const auto generation = *std::move(generation_result);
                gap.page_table_geometry.push_back({{"member", wire_ordinal(index)}, {"page", wire_ordinal(page.page)},
                    {"begin", page.begin}, {"end", page.end}, {"generation", generation}});
            }
        }
        return {};
    }

    NativeActionGraphs native_;
    const KvPool & pool_;
    std::span<const Request> requests_;
};

struct Participant {
    Participant(NativeActionGraphs native, const ServingSettings & capacity, std::span<const Request> requests, ResourceObserver * observer)
        : pool(requests.size(), capacity),
          resources(pool),
          graphs(std::move(native), pool, requests),
          dependencies(pool, resources, requests, observer) {}

    KvPool pool;
    ResourceService resources;
    SessionActionGraphs graphs;
    GraphDependencies dependencies;
};

} // namespace

Result<SimulationOutcome> simulate(TemplateSelections & selections, const StructuredValue & task,
                     ExecutionInputs * timing, ServiceCosts & costs, const std::function<Result<WorkerProtocol *>()> & connect_worker,
                     ExecutionObserver * execution_observer,
                     ResourceObserver * resource_observer, ControlObserver * control_observer, ServingExecutionOptions options) {
    const JsonCursor document(task);
    const auto fields = document.as<StructuredValue::SortedObject>();
    if (!fields) return std::unexpected(fields.error());
    if (auto closed = require_fields(**fields, {"workload", "instances", "template_sources"}, ""); !closed)
        return std::unexpected(closed.error());
    const auto workload = document.field("workload");
    if (!workload) return std::unexpected(workload.error());
    const auto workload_requests = workload->field("requests");
    if (!workload_requests) return std::unexpected(workload_requests.error());
    const auto prefixes = workload->as<StructuredValue::SortedObject>("prefixes");
    if (!prefixes) return std::unexpected(prefixes.error());
    const auto descriptions = document.as<StructuredValue::Array>("instances");
    if (!descriptions) return std::unexpected(descriptions.error());

    const auto request_rows = workload_requests->as<StructuredValue::Array>();
    if (!request_rows) return std::unexpected(request_rows.error());
    std::vector<Request> requests;
    if (!(**request_rows).empty() || !(**descriptions).empty()) {
        auto parsed = read_requests(workload_requests->value(), "/workload/requests");
        if (!parsed) return std::unexpected(parsed.error());
        requests = *std::move(parsed);
    }

    if (timing) timing->observe_with(control_observer);
    ServiceTimes service_times(options.basis, timing, execution_observer);
    const auto ingress = timing ? timing->ingress() : StructuredValue{};
    if (!ingress.is_null() && !ingress.is_object()) return invalid_value("ingress must be an instance mapping", "/ingress");
    if ((**descriptions).empty()) {
        if (!requests.empty()) return invalid_value("workload requires a serving participant", "/instances");
        auto summary = service_times.finish();
        if (!summary) return std::unexpected(summary.error());
        summary->members().merge(StructuredValue::SortedObject{{"completed_ns", 0}, {"requests", 0},
            {"completed_requests", 0}, {"outputs", StructuredValue::array()}});
        return *std::move(summary);
    }
    std::vector<Resource> resources;
    std::map<std::string, std::unique_ptr<Participant>> participants;
    std::map<std::string, ServingParticipant> execution;
    std::vector<NativeInstance> instances;
    std::set<std::string> instance_ids;
    auto sources = StructuredValue::array();

    for (const auto & description : **descriptions) {
        if (options.stop.stop_requested()) return std::unexpected(Diagnostic{ErrorCode::cancelled, "", "job cancelled"});
        const JsonCursor row(description, "/instances/" + std::to_string(instances.size()));
        const auto id_result = row.read<std::string>("id");
        if (!id_result) return std::unexpected(id_result.error());
        const auto & id = *id_result;
        const auto settings_result = row.read<Parameters>("settings");
        if (!settings_result) return std::unexpected(settings_result.error());
        const auto & settings = *settings_result;
        for (const auto key : {"max_running_requests", "max_total_tokens", "page_size", "max_prefill_tokens", "prefill_chunk_tokens"})
            if (!settings.contains(key)) return invalid_value("missing instance setting", append_json_pointer(row.pointer() + "/settings", key));
        const auto control_policy = row.as<StructuredValue::SortedObject>("control");
        if (!control_policy) return std::unexpected(control_policy.error());
        const auto participants_input = row.as<StructuredValue::Array>("participants");
        if (!participants_input) return std::unexpected(participants_input.error());
        const auto policy_row = row.field("control");
        for (const auto key : {"mixed_batches", "disable_radix_cache"}) {
            auto flag = policy_row->read<bool>(key);
            if (!flag) return std::unexpected(flag.error());
        }
        for (const auto key : {"moe_a2a_backend", "deepep_mode"}) {
            auto value = policy_row->field(key);
            if (!value) return std::unexpected(value.error());
        }
        const auto mode = row.read<std::string>("mode");
        if (!mode) return std::unexpected(mode.error());
        if (auto routes = row.field("expert_routes"); !routes) return std::unexpected(routes.error());
        if (id.empty() || !instance_ids.insert(id).second) return invalid_value("serving instance identities must be unique and nonempty");
        auto capacity_result = ServingSettings::make(settings.at("max_running_requests"),
                                       settings.at("max_total_tokens"),
                                       settings.at("page_size"),
                                       settings.at("max_prefill_tokens"));
        if (!capacity_result) {
            const auto & error = capacity_result.error();
            return std::unexpected(Diagnostic{error.code(), row.pointer() + "/settings" + error.pointer(), error.detail()});
        }
        const auto capacity = *std::move(capacity_result);
        const auto & policy = description.at("control");
        std::optional<std::int64_t> microbatch_requests;
        if (const auto found = settings.find("microbatch_requests"); found != settings.end()) {
            if (found->second <= 0) return invalid_value("microbatch_requests must be positive when specified");
            microbatch_requests = found->second;
        }

        // Unspecified microbatch capacity is computed by the native scheduler for its actual pipeline depth.
        instances.push_back({ id,
                              capacity,
                              microbatch_requests,
                              {},
                              settings.at("prefill_chunk_tokens"),
                              policy.at("mixed_batches").get<bool>(),
                              description.at("expert_routes"),
                              *mode });
        auto & instance = instances.back();
        if (const auto depth = settings.find("pp_async_batch_depth"); depth != settings.end())
            instance.pp_async_batch_depth = depth->second;
        StructuredValue implementation;
        StructuredValue runtime;
        std::vector<std::size_t> ranks;
        auto workers = StructuredValue::array();
        std::int64_t tp = 0, pp = 0, ep = 0;
        for (const auto & binding : **participants_input) {
            const JsonCursor binding_row(binding, "/instances/participants");
            const auto group_result = binding_row.read<std::string>("id");
            if (!group_result) return std::unexpected(group_result.error());
            const auto & group = *group_result;
            const auto env_row = binding_row.field("environment");
            if (!env_row) return std::unexpected(env_row.error());
            const auto implementation_row = env_row->field("implementation");
            if (!implementation_row) return std::unexpected(implementation_row.error());
            const auto parallel_row = env_row->field("parallel");
            if (!parallel_row) return std::unexpected(parallel_row.error());
            for (const auto key : {"logical_tp", "logical_pp", "logical_ep", "tp_rank", "pp_rank", "ep_rank", "rank"}) {
                auto value = parallel_row->read<std::int64_t>(key);
                if (!value) return std::unexpected(value.error());
            }
            for (const auto key : {"framework_revision", "model", "allocator", "attention_backend", "dtype",
                                   "page_size", "cache", "disaggregation_mode", "scheduling"}) {
                auto value = implementation_row->field(key);
                if (!value) return std::unexpected(value.error());
            }
            const auto cache = implementation_row->field("cache");
            if (auto disabled = cache->read<bool>("disabled"); !disabled) return std::unexpected(disabled.error());
            if (auto torch = env_row->read<std::string>("torch"); !torch) return std::unexpected(torch.error());
            if (group.empty() || participants.contains(group)) return invalid_value("serving participant identities must be unique and nonempty");
            const auto source_index = binding_row.read<std::size_t>("template");
            if (!source_index) return std::unexpected(source_index.error());
            const auto template_source = *source_index;
            const auto selected = selections.get(template_source);
            if (!selected) return std::unexpected(selected.error());
            const auto & selection = **selected;
            const auto & library = selection.library();
            const auto & environment = binding.at("environment");
            const auto & parallel = environment.at("parallel");

            if (ranks.empty()) {
                implementation = environment.at("implementation");
                runtime = { { "framework_revision", implementation.at("framework_revision") }, { "torch", environment.at("torch") } };
                tp = parallel.at("logical_tp").get<std::int64_t>();
                pp = parallel.at("logical_pp").get<std::int64_t>();
                ep = parallel.at("logical_ep").get<std::int64_t>();
                if (tp <= 0 || pp <= 0 || ep <= 0 || ep > tp || tp % ep != 0) return invalid_value("invalid native parallel topology");
                if (instance.pp_async_batch_depth < 0 || instance.pp_async_batch_depth > INT64_MAX - pp)
                    return invalid_value("pp_async_batch_depth exceeds the native pipeline slot range");
            }
            if (environment.at("implementation") != implementation || parallel.at("logical_tp") != tp || parallel.at("logical_pp") != pp
                || parallel.at("logical_ep") != ep || implementation.at("page_size") != capacity.page_size || environment.at("torch") != runtime.at("torch"))
                return invalid_value("native participants disagree on their instance implementation");
            const auto local = static_cast<std::int64_t>(ranks.size());
            if (parallel.at("tp_rank") != local % tp || parallel.at("pp_rank") != local / tp)
                return invalid_value("participants must follow their native TP/PP rank order");
            const auto rank_input = binding_row.read<std::int64_t>("rank");
            if (!rank_input) return std::unexpected(rank_input.error());
            const auto rank = *rank_input;
            if (rank < 0 || parallel.at("rank") != rank) return invalid_value("participant rank must match its nonnegative environment rank");

            ranks.push_back(static_cast<std::size_t>(rank));
            workers.push_back({
                { "rank", rank },
                { "group", group },
                { "ep_rank", parallel.at("ep_rank") },
                { "expert_layers", environment.get_or("expert_layers", StructuredValue::array()) },
                { "kv_layout", environment.get_or("kv_layout", StructuredValue()) },
                { "kv_peers", environment.get_or("kv_peers", StructuredValue::object()) }
            });
            auto local_resources = library.resources;
            for (std::size_t index = 0; index < local_resources.size(); ++index) {
                local_resources[index].identity = group + "/resource/" + std::to_string(index);
                local_resources[index].rank = rank;
            }
            resources.insert(resources.end(), local_resources.begin(), local_resources.end());
            const auto control_count = std::ranges::count_if(local_resources, [](const auto & resource) {
                return resource.kind == ResourceKind::Thread && resource.role == "control";
            });

            if (control_count != 1) return invalid_value("native CPU services require one declared control thread per participant");
            const auto control_thread = *std::ranges::find_if(local_resources, [](const auto & resource) {
                return resource.kind == ResourceKind::Thread && resource.role == "control";
            });
            auto native = NativeActionGraphs::make(selection, environment, std::move(local_resources), group, id);
            if (!native) return std::unexpected(native.error());
            auto & participant = *participants.emplace(group, std::make_unique<Participant>(
                *std::move(native), capacity, requests, resource_observer)).first->second;
            const auto & worker_role = library.domain.at("worker_roles").at(std::to_string(rank));
            instance.participants.push_back({group, static_cast<std::size_t>(rank), control_thread,
                participant.resources, participant.graphs, participant.dependencies,
                worker_role.get_or("groups", StructuredValue()), environment.get_or("kv_layout", StructuredValue()),
                environment.get_or("kv_peers", StructuredValue::object())});
            if (costs.available()) {
                const auto domain = NativeTemplates::domain(environment);
                if (!domain) return std::unexpected(domain.error());
                auto model = costs.bind(template_source, *domain, library.definitions);
                if (!model) return std::unexpected(model.error());
                service_times.bind(group, **model);
            }
            execution.emplace(group, ServingParticipant{ participant.graphs, participant.dependencies });
        }
        if ((tp == 0 || ranks.size() % static_cast<std::size_t>(tp) != 0 || ranks.size() / static_cast<std::size_t>(tp) != static_cast<std::size_t>(pp))
            || std::set(ranks.begin(), ranks.end()).size() != ranks.size() || ranks.empty())
            return invalid_value("native instance requires exactly one participant for each rank");

        instance.tensor_width = static_cast<std::size_t>(tp);
        instance.expert_width = static_cast<std::size_t>(ep);

        // Requested control policy must use the implementation actually observed in the source.
        if (implementation.at("cache").at("disabled") != policy.at("disable_radix_cache") || implementation.at("disaggregation_mode") != description.at("mode"))
            return invalid_value("native instance control differs from its observed cache or disaggregation mode");
        const StructuredValue scheduling{
            { "chunked_prefill", settings.at("prefill_chunk_tokens") > 0 },
            {   "mixed_batches",              policy.at("mixed_batches") }
        };
        if (implementation.at("scheduling") != scheduling)
            return invalid_value("native instance scheduling mechanisms differ from the observed implementation");

        sources.push_back({
            { "id", id },
            { "runtime", std::move(runtime) },
            { "model_config", implementation.at("model") },
            { "allocator", implementation.at("allocator") },
            { "attention_backend", implementation.at("attention_backend") },
            { "expert_layout", implementation.get_or("expert_layout", StructuredValue()) },
            { "dtype", implementation.at("dtype") },
            { "tp", tp },
            { "pp", pp },
            { "ep", ep },
            { "workers", std::move(workers) },
            { "mode", description.at("mode") },
            { "moe_a2a_backend", policy.at("moe_a2a_backend") },
            { "deepep_mode", policy.at("deepep_mode") },
            { "cache", implementation.at("cache") }
        });
    }
    const auto event_limit = same_ns_event_limit(options.max_same_ns_events);
    if (!event_limit) return std::unexpected(event_limit.error());
    Timeline timeline(std::move(resources), execution_observer, options.poll_margins, *event_limit);
    struct TerminalState {
        Timeline & timeline;
        const ServingExecutionOptions & options;
        ~TerminalState() {
            timeline.revoke();
            if (options.terminal_poll_margins) *options.terminal_poll_margins = timeline.poll_snapshot();
            if (options.terminal_time) *options.terminal_time = timeline.now_ns();
        }
    } terminal{timeline, options};
    NativeController control(std::move(requests), timeline, service_times, resource_observer, control_observer,
        options.execution_inputs);
    const StructuredValue source{{"instances", std::move(sources)}};
    if (auto initialized = control.initialize(instances, **prefixes, ingress, source, std::move(options.job_id),
        options.cancel_fd, connect_worker, options.stop); !initialized) {
        control.fail_pending(initialized.error());
        return std::unexpected(initialized.error());
    }
    auto result = ServingSession(control, timeline, service_times, std::move(execution)).run(options.stop, options.execution_inputs, options.scan_frontier);
    if (!result) {
        control.fail_pending(result.error());
        return std::unexpected(result.error());
    }
    if (auto * summary = std::get_if<StructuredValue>(&*result)) {
        auto cpu_summary = control.cpu_summary();
        summary->members().merge(cpu_summary.members());
        if (!ingress.is_null()) (*summary)["arrival_basis"] = "supplied_ingress";
    } else {
        control.fail_pending(Diagnostic{ErrorCode::template_gap, "/selection", "no matching resident action template"});
    }
    return result;
}

} // namespace prologue::sglang
