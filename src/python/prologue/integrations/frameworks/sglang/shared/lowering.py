"""Lower recorded SGLang observations and replay queries on the host."""

import json
from collections import defaultdict
from collections.abc import Callable, Sequence
from pathlib import Path

from prologue.common.cost import WorkCatalog
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS

from .batches import BatchTensors, DecisionClocks
from .configuration import ServingInput
from .resources import CacheInputs, ResourceInputs


def bind_location_rows(scope: dict, slots: list[int], writes: list[dict]) -> None:
    members = scope["work"]["members"]
    owners = {slot: member["id"] for slot, member in zip(slots, members, strict=True)}

    output, = (port["tensor"] for port in scope["ports"]
               if port["name"] == "cache_locations" and port["direction"] == "output")

    # The native row selects its request. The template keeps the packing rule, independently of physical slots.
    output["packing"] = {
        "table": "request_to_token",
        "member_count": "members", "row_extent": "sequence_capacity",
        "range": {"begin": "context_tokens", "end": ["add", "context_tokens", "new_tokens"]},
        "slices": [{"request": owners[row["slot"]], "source": row["source"], "target": row["target"]}
                   for row in writes],
    }


def model_padding_guards(parameters: dict[str, int]) -> list[list[str]]:
    # Padding zero rows and materializing a positive tail run different native work.
    dimensions = (("input_tokens", "model_tokens"), ("members", "model_members"))
    return [["eq" if parameters[actual] == parameters[padded] else "lt", actual, padded]
            for actual, padded in dimensions]


def lower_resource_scopes(scopes: list[dict], environment: dict) -> list[dict]:
    # Native records retain the enclosing observation; only formal inputs cross a resource call boundary.
    owners = {}
    enabled = not environment["implementation"]["cache"]["disabled"]
    for scope in scopes:
        operation = scope["bindings"].get("segment", {}).get("owner")
        if operation in ResourceInputs.declarations:
            owners[scope["id"]] = operation
            owners[scope["parent"]] = operation

    result = []
    for scope in scopes:
        if scope["id"] in owners:
            operation = owners[scope["id"]]
            parameters = ResourceInputs.bind(operation, scope["parameters"], enabled)
            if enabled and operation in CacheInputs.operations:
                scope = {**scope, "guards": CacheInputs.guards(operation, parameters)}

            scope = {**scope, "parameters": parameters,
                     "constants": {name: value for name, value in scope["constants"].items() if name in parameters},
                     "arguments": {name: value for name, value in scope["arguments"].items() if name in parameters}}

        result.append(scope)

    return result


def stream_declarations(recording: dict) -> tuple[dict[int, str], dict[int, dict[str, str]]]:
    declarations, waits = [], {}
    for scope in recording["scopes"]:
        context = scope["work"].get("context", {})
        if scope["role"] == "signal_record":
            port, = (port for port in scope["ports"] if port["use"] == "signal" and port["direction"] == "output")
            declarations.append((port["point"], context["record_stream"]))
        elif scope["role"] == "signal_wait":
            port, = (port for port in scope["ports"] if port["use"] == "signal" and port["direction"] == "input")
            declarations.append((port["point"], context["producer"]["record_stream"]))
            if context["device_wait"]:
                declarations.append((scope["device_entry"], context["wait_stream"]))
        elif scope["role"] == "stream_wait":
            waits[scope["id"]] = context["streams"]
            declarations.append((scope["device_entry"], context["streams"]["target"]))

    for query in recording["state_queries"]:
        if query["kind"] == "event":
            context = recording["scopes"][query["scope"]]["work"]["context"]
            declarations.append((query["point"], context["producer"]["record_stream"]))

    return dict(declarations), waits


class SourceLayout:
    relay_ports = {"run_batch": "output", "output_prepare": "input"}

    model_calls = {"launch", "run_batch", "model"}
    prebuilt_batches = {"prebuilt_prepare", "prebuilt_commit", "prebuilt_result"}

    def __init__(self, environment: dict, platform_layouts: Callable[[dict], set[str]]) -> None:
        # Each entry comes from the native decoder's layout at its observation boundary.
        self.position_layouts = {
            SYMBOLS.qwen3_decoder_layer: {"prefill", "mixed", "first_decode"},
            SYMBOLS.qwen3_moe_decoder_layer: {"first_decode"},
            SYMBOLS.llama_decoder_layer: {"first_decode"},
        }
        self.packed_value_layouts = {
            SYMBOLS.llama_decoder_layer: {"prefill", "mixed"},
            SYMBOLS.qwen2_moe_decoder_layer: {"decode"},
        }
        self.layouts = platform_layouts(environment)
        self.environment = environment
        self.backend = environment["implementation"]["attention_backend"]
        self.first_layer = str(environment["parallel"]["layer_range"][0])

    @staticmethod
    def resource_bindings(facts: dict) -> list[dict]:
        resources = facts["resources"]
        if facts["environment"]["parallel"]["logical_pp"] != 1:
            return resources

        # Native call markers identify the caller's stream even when collectives also use private streams.
        lanes = {facts["spans"][port["at"]["span"]]["resource"] for scope in facts["scopes"] for port in scope["ports"]
                 if port["name"] in {"device.enter", "device.complete"}}
        if len(lanes) == 1:
            lane, = lanes
            if resources[lane]["kind"] == "stream":
                resources = resources.copy()
                resources[lane] = resources[lane] | {"binding": "synchronous_caller"}

        return resources

    def layout_operand(self, scope: dict, scopes: list[dict]) -> tuple[str, str] | None:
        direction = self.relay_ports.get(scope["role"])
        if direction and any(access["field"] == "output_token" and access["access"] == "write"
                             for access in scope.get("state_accesses", ())):

            # FutureMap writes these values through Python indexed assignment, which strips leading unit axes.
            return "next_token_ids", direction
        if (scope["implementation"] == SYMBOLS.alloc_for_decode
                and scope["role"] == "segment" and scope["work"]["continuation"]["exit"] == "call.return"):
            return "cache_locations", "output"

        role = scope["role"]
        if role not in {"layer", "attention"} or not self.layouts:
            return None

        phase = scope["work"]["phase"]
        if role == "attention":
            layer = scopes[scope["parent"]]["implementation"]
            if "packed_value" in self.layouts and phase in self.packed_value_layouts.get(layer, ()):

                # The native packed value slice materializes its row gap only for a multirow cache write.
                return "argument.v", "input"

            return None

        local_phase = phase
        if phase == "decode" and scope["site"].rsplit(".", 1)[-1] == self.first_layer:
            local_phase = "first_decode"
        if "positions" in self.layouts and local_phase in self.position_layouts.get(scope["implementation"], ()):
            return "argument.positions", "input"

        return None

    def lower(self, scopes: list[dict]) -> list[dict]:
        result = []
        for scope in lower_resource_scopes(scopes, self.environment):
            guards = list(scope.get("guards", ()))
            if "page_table" in scope:
                table = scope["page_table"]
                bind_location_rows(scope, table["slots"], table["writes"])

            # Native prebuilt batches prepare KV indices, relay tokens and finish requests one member at a time.
            if scope["bindings"].get("segment", {}).get("owner") in self.prebuilt_batches:
                guards.append(["eq", "members", scope["parameters"]["members"]])
            if scope["role"] in self.model_calls:
                layout = BatchTensors.attention_layout(self.backend, scope["parameters"], scope["work"]["members"])
                if layout:
                    scope = {**scope, "parameters": scope["parameters"] | layout}
                    if scopes[scope["parent"]]["role"] in self.model_calls:
                        scope["arguments"] = scope["arguments"] | {name: name for name in layout}

                if scope["role"] == "model":
                    guards.extend(["eq", name, value] for name, value in layout.items())
                    guards.extend(model_padding_guards(scope["parameters"]))

            operand = self.layout_operand(scope, scopes)
            if operand is not None:
                tensor, = (port["tensor"] for port in scope["ports"] if (port["name"], port["direction"]) == operand)
                size = tensor["shape"][0]
                extent = tensor["shape_rule"][0]
                guards.append(["eq", extent, 1] if size == 1 else ["lt", 1, extent])

            result.append({**scope, "guards": guards} if guards else scope)

        return result


class BatchOperands:
    queues = ("running", "previous", "waiting", "chunked")
    replay_phases = {"prefill", "decode", "mixed", "scheduler"}

    @classmethod
    def queue_input(cls, query: dict) -> dict[str, list[dict]] | None:
        contexts = [parent["context"] for parent in query.get("callers", ()) if parent["owner"] == "selection"]
        contexts.append(query.get("context", {}))
        for context in contexts:
            if all(name in context for name in cls.queues):
                return {name: context[name] for name in cls.queues}

    @staticmethod
    def result_geometry(progress: Sequence[dict]) -> Sequence[dict]:
        members = []
        for request in progress:
            end = request["committed_tokens"]
            if request["generated_tokens"]:

                # Decode advances the native KV position by one without updating the previous extend range.
                phase, begin = "decode", end - 1
            else:
                extent = request["extend"]
                if extent is None or extent[1] != end:
                    return ()

                phase, begin = "prefill", extent[0]
            if not 0 <= begin < end:
                return ()

            members.append({"id": request["id"], "phase": phase, "context_tokens": begin, "new_tokens": end - begin})

        return members

    @staticmethod
    def queue_cut(queues: dict[str, list[dict]]) -> tuple[str, list[dict]]:
        members = {member["id"]: member for queue in queues.values() for member in queue}
        return "scheduler", list(members.values())

    @classmethod
    def cut(cls, query: dict) -> tuple[str, Sequence[dict]] | None:
        action = query.get("action")
        condition = query.get("condition", {})
        members = query.get("members", ())
        callers = query.get("callers", ())
        owners = {parent["owner"] for parent in callers}

        if action == "segment":
            owners.add(condition.get("owner"))

        # A call inside selection owns local operands, but its preparation can depend on all live queues.
        if "selection" in owners and query.get("preparation", {}).get("replay"):
            if queues := cls.queue_input(query):
                return cls.queue_cut(queues)

        # Cache bookkeeping may own only one request. Recreate its enclosing batch from the result entry.
        if not members and "result" in owners:
            result = next((parent for parent in reversed(callers) if parent["owner"] == "result"), None)
            if result is not None:
                members = cls.result_geometry(result["context"]["members"])

        if members and (action in {"run_batch", "host_read"} or owners & {"preparation", "result", "publication"}):
            phases = {member["phase"] for member in members}
            if phases <= {"prefill", "decode"}:
                return (next(iter(phases)) if len(phases) == 1 else "mixed"), members

        context = query.get("context", {})
        if action == "batch_transform" and context.get("left") and context.get("operation") in {"filter", "merge"}:
            return "selection", [*context["left"], *context.get("right", [])]
        consumer = condition.get("read", {}).get("consumer")

        if (
            action == "query"
            and consumer == f"{SYMBOLS.req_time_stats}.{DecisionClocks.wait_queue_entry}"
            and condition.get("query") == "clock"
            and context.get("waiting")
            and all(context.get(key) == [] for key in ("running", "previous", "chunked"))
        ):
            return "admission", context["waiting"]

        # Nested decisions carry the queue at entry to native selection. A request may also be in the previous batch.
        if (queues := cls.queue_input(query)) is not None:
            return cls.queue_cut(queues)

    @classmethod
    def bind(cls, query: dict, serving: ServingInput, domain: dict) -> bool:
        cut = cls.cut(query)
        if cut is None:
            return False

        mode = domain["implementation"]["disaggregation_mode"]
        instance, = (item for item in serving.instances if item.mode == mode)
        content = serving.content

        def request(identity: str) -> dict:
            return {
                "id": identity,
                "prompt": content.prompt_runs(identity),
                "next_token": content.output_token(identity),
                "output_tokens": content.requests[identity]["output_tokens"],
            }

        phase, members = cut
        expected = {member["id"]: request(member["id"]) for member in members}
        native = {"configuration": instance.configuration.values, "requests": list(expected.values())}
        if phase in cls.replay_phases and (replay := query.get("preparation", {}).get("replay")):
            native["prior_requests"] = [request(identity) for identity, _ in replay["admissions"]
                                        if identity not in expected]
        query["native_inputs"] = native
        return True


class AttentionCatalog:
    @staticmethod
    def runner(job: dict) -> dict | None:
        instances = job["instances"]
        if len(instances) == 1 and instances[0]["mode"] == "null":
            settings = instances[0]["configuration"]
            if settings.get("pp", 1) == 1 and "ep" not in settings:
                return {"model": job["model"], "configuration": settings}
        return None

    @classmethod
    def extract(
        cls, source: Path, work: Path, rank: int, identities: Path, runner: dict,
        task_reader: Callable[[Path, Path, int, WorkCatalog, dict[int, int], dict], dict],
    ) -> dict:
        catalog = WorkCatalog(work / f"{rank}-graph.json", identities)
        facts = json.loads((work / f"{rank}-facts.json").read_bytes())
        return cls.from_catalog(source, work / f"{rank}-sdk/trace.json", rank, catalog, facts, runner, task_reader)

    @staticmethod
    def from_catalog(
        source: Path, trace: Path, rank: int, catalog: WorkCatalog, facts: dict, runner: dict,
        task_reader: Callable[[Path, Path, int, WorkCatalog, dict[int, int], dict], dict],
    ) -> dict:
        scopes = {}
        for piece, definition, _, features in catalog:
            scope = piece["scope"]
            if (
                piece["kind"] == "device"
                and features["phase"] == "decode"
                and catalog.definitions[definition]["role"] == "attention"
                and not catalog.definitions[definition]["children"]
            ):
                scopes[scope] = definition

        observed = task_reader(source, trace, rank, catalog, scopes, facts) if scopes else {}

        # A shared definition can bind without a layer selector only when its source instances agree on ownership.
        groups = defaultdict(list)
        for scope, definition in scopes.items():
            groups[definition].append(scope)
        cuts = []

        for index, instances in groups.items():
            first = instances[0]
            parts = observed.get(first)
            if parts and all(observed.get(scope) == parts for scope in instances):
                cuts.append({"definition": catalog.definitions[index], "site": catalog.graph["scopes"][first]["site"],
                             "parts": parts, "source_calls": len(instances)})

        return {"domain": catalog.domain, "runner": runner, "cuts": cuts}
