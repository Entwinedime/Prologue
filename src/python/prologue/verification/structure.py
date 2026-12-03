"""Compare action expansions and cross-worker order in independent executions."""

from collections import defaultdict
from dataclasses import dataclass
from itertools import islice
from pathlib import Path
from subprocess import CalledProcessError, TimeoutExpired

from prologue.common.io import write_json
from prologue.host.libraries.release import LibraryRelease
from prologue.host.runtime.docker import ModelingProcess
from prologue.host.workflow.options import PredictionOptions
from prologue.host.workflow.prediction import PredictionAdapter, PredictionProcess

from .case import CpuKey, NativeCase, port_event
from .causal import CausalIndex, ContextValues, Relation, TimingUnavailable, TraceReader
from .common import FindingLedger, JsonObject, ReferenceRecording, VerificationStatus, run_prediction, write_result
from .contents import ActionBoundaries, ActionIdentity, GraphContents, RankedBoundaries, compare_boundary_order
from .inputs import extract_execution_inputs


@dataclass(frozen=True, slots=True)
class Action:
    identity: JsonObject
    returned: int
    boundaries: RankedBoundaries
    snapshot: dict[str, JsonObject]


class StructureComparison:
    def __init__(self, case: NativeCase, max_examples: int) -> None:
        self.case, self.ledger = case, FindingLedger(max_examples)
        self.graph = CausalIndex()
        self.contexts = ContextValues()
        self.scopes = {(case.groups[rank], index): (rank, identity)
                       for rank, evidence in case.sources.items() for index, identity in evidence.identities.items()}
        self.pairs: dict[tuple[str, int], tuple[int, RankedBoundaries]] = {}
        self.pending: dict[str, int] = {}
        self.unconditioned: list[Action] = []
        self.completed: set[int] = set()
        self.external: set[int] = set()
        self.last_cpu: dict[str, int] = {}
        self.cpu_returns: dict[int, str] = {}
        self.cpu_posts: dict[int, int] = {}
        self.messages: dict[CpuKey, dict[int, dict[str, int]]] = defaultdict(lambda: defaultdict(dict))
        self.outputs: dict[int, JsonObject] = {}
        self.queries: dict[int, object] = {}
        self.query_returns: set[int] = set()
        self.ingress: dict[str, list[JsonObject]] = defaultdict(list)
        self.requests: list[str] = []

    def pair(self, key: tuple[str, int], action: Action) -> None:
        if key not in self.scopes or key in self.pairs:
            self.ledger.add("unmatched_predicted", action.identity, {"scope": key[1]})
            return
        rank, identity = self.scopes[key]
        native = self.case.sources[rank].contents
        for category, detail in native.differences(native.snapshot(key[1], key[0]), action.snapshot):
            self.ledger.add(category, identity, detail)
        self.pairs[key] = action.returned, action.boundaries

    def add_graph(self, row: JsonObject) -> None:
        graph, events = row["graph"], row["event_ids"]
        root = graph["scopes"][0]
        entry, exit_ = (port_event(root, name) for name in ("call.enter", "call.return"))
        entered, returned = events[entry], events[exit_]
        rank = graph["resources"][graph["events"][entry]["resource"]]["rank"]
        group = self.case.groups[rank]
        self.graph.add_events(events)
        if group in self.last_cpu:
            self.graph.connect(self.last_cpu[group], entered, Relation.CONTROL)
        if root["role"] == "cpu_service":
            self.cpu_returns[returned] = group
            for port in root["ports"]:
                if port["name"] == "transport.post":
                    self.cpu_posts[entered] = events[port["event"]]
            return

        contents = GraphContents(graph)
        contents.pools = self.case.sources[rank].contents.pools
        identity = ActionIdentity.record(root, group)
        if root["role"] == "query" and root["work"]["context"]["query"] != "clock":
            self.query_returns.add(returned)
        action = Action(identity, returned, ActionBoundaries(contents, 0, events).ranked(), contents.snapshot(0, group))
        if (scope := self.pending.pop(group, None)) is None:
            self.unconditioned.append(action)
        else:
            self.pair((group, scope), action)

    def cpu_protocol(self, group: str, record: JsonObject) -> None:
        phase = record["phase"]
        if phase == "readiness":
            self.graph.add_events([record["event"]])
        if phase not in {"post", "consumed"}:
            return
        rank, event = record["rank"], record["event"]
        if event is None:
            event = -1 - len(self.external)
            self.external.add(event)
            self.graph.add_events([event])
            if group in self.last_cpu:
                self.graph.connect(self.last_cpu[group], event, Relation.CONTROL)
            self.last_cpu[group] = event
        elif phase == "post":
            event = self.cpu_posts[event]
        self.messages[tuple(record["key"])][rank][phase] = event

    def read(self, trace: TraceReader) -> None:
        for row in trace:
            match row["kind"]:
                case "resources":
                    self.requests = [request["id"] for request in row["requests"]]
                case "condition_used" if row["operation"] == "action":
                    self.pending[row["group"]] = row["source"]["scope"]
                case "rejected_layout":
                    group = row["group"]
                    scope = self.pending.pop(group)
                    rank, identity = self.scopes[group, scope]
                    native, target = self.case.sources[rank].contents, GraphContents(row["graph"])
                    target.pools = native.pools
                    changes = native.differences(native.snapshot(scope, group), target.snapshot(0, group))
                    self.ledger.add("measured_layout_difference", identity, {"changes": list(islice(changes, 10))})

                case "graph":
                    self.add_graph(row)
                case "notification_declared":
                    self.graph.add_events([row["event"]])
                case "native_protocol":
                    self.cpu_protocol(row["group"], row["record"])
                case "edge":
                    self.graph.connect(row["source"], row["target"], Relation(row["relation"]))
                case "completion":
                    event = row["event"]
                    self.completed.add(event)
                    if (group := self.cpu_returns.pop(event, None)) is not None:
                        self.last_cpu[group] = event

                case "action_values" if "outputs" in row["values"]:
                    event = row["boundary"]
                    result = self.outputs[event] = {"progress": [], "publication": []}
                    for item in row["values"]["outputs"]:
                        value = {"id": self.requests[item["request"]], "generated_tokens": item["generated_tokens"]}
                        if item["emits_output"]:
                            result["publication"].append(value)
                        else:
                            result["progress"].append(value | {"finished": item["finished"]})
                    self.last_cpu[row["group"]] = event
                case "input_read" if row["request_indices"]:
                    self.ingress[row["identity"]["instance"]].append(
                        {"time_ns": row["time_ns"], "requests": [self.requests[i] for i in row["request_indices"]]})
                case "state_query" if row["boundary"] in self.query_returns:
                    self.queries[row["boundary"]] = row["result"]

        for peers in self.messages.values():
            if len(peers) != 2:
                continue
            for sender in peers.values():
                for receiver in peers.values():
                    post, consumed = sender.get("post"), receiver.get("consumed")
                    if post is not None and consumed is not None and post != consumed:
                        self.graph.connect(post, consumed, Relation.COMMUNICATION)
        self.graph.prepare()

    def finish(self, trace: TraceReader) -> JsonObject:
        if self.unconditioned:
            native_keys, predicted_keys = defaultdict(list), defaultdict(list)
            for key, (_, identity) in self.scopes.items():
                native_keys[ActionIdentity.logical_key(identity, self.contexts)].append(key)
            for action in self.unconditioned:
                predicted_keys[ActionIdentity.logical_key(action.identity, self.contexts)].append(action)
            for logical, actions in predicted_keys.items():
                candidates = native_keys[logical]
                if len(candidates) == len(actions) == 1 and ActionIdentity.occurrence_anchored(actions[0].identity):
                    self.pair(candidates[0], actions[0])
                    continue
                for action in actions:
                    self.ledger.add("unmatched_predicted", action.identity, {})

        for key in self.scopes.keys() - self.pairs.keys():
            self.ledger.add("unmatched_native", self.scopes[key][1], {"scope": key[1]})
        if not trace.complete:
            self.ledger.add("incomplete_execution", {}, {})
        if trace.terminal_records > 1:
            self.ledger.add("duplicate_end_record", {}, {"records": trace.terminal_records})
        if unfinished := self.graph.next.keys() - self.completed - self.external:
            self.ledger.add("unfinished_events", {}, {"events": len(unfinished)})

        actual, actions = self.case.joint_graph, []
        for key, (returned, predicted) in self.pairs.items():
            rank, identity = self.scopes[key]
            native = ActionBoundaries(self.case.sources[rank].contents, key[1]).ranked(rank)
            actions.append((identity, native, predicted))
            for category, detail in actual.signature(native).differences(self.graph.signature(predicted)):
                self.ledger.add(category, identity, detail)

            for name, native_values, trace_values in (("action_results", self.case.native_outputs, self.outputs),
                                                       ("query_outcome", self.case.native_queries, self.queries)):
                predicted_value = trace_values.get(returned)
                if key in native_values and (trace.complete or returned in trace_values) and (
                    native_values[key] != predicted_value
                ):
                    self.ledger.add(name, identity, {"native": native_values[key], "predicted": predicted_value})

        for instance in self.case.ingress_rounds.keys() | self.ingress.keys():
            expected, observed = self.case.ingress_rounds.get(instance, []), self.ingress.get(instance, [])
            if expected != observed:
                self.ledger.add("request_ingress", {"instance": instance}, {"native": expected, "predicted": observed})

        order = compare_boundary_order(actual, self.graph, actions, self.ledger)
        gaps = {"incomplete_execution", "unfinished_events", "unmatched_native"}
        status = (VerificationStatus.DIFFERENCES if self.ledger.counts.keys() - gaps or
                  (trace.complete and self.ledger.counts) else VerificationStatus.ACTIONS_MATCHED if trace.complete
                  else VerificationStatus.INCOMPLETE)
        return {"status": status, "actions_compared": len(actions), "action_order": order,
                "counts": dict(self.ledger.counts), "findings": self.ledger.examples()}


def compare_structure(case: NativeCase, execution: Path, output: Path, *, max_examples: int = 10) -> JsonObject:
    comparison, trace = StructureComparison(case, max_examples), TraceReader(execution)
    comparison.read(trace)
    report = comparison.finish(trace)
    write_json(output / "actions.json", report, indent=2, replace=False)
    return report


class StructureVerification:
    def __init__(self, capture: Path, reference: Path, source: JsonObject, release: LibraryRelease,
                 adapter: PredictionAdapter) -> None:
        self.recording = ReferenceRecording(capture)
        self.graphs = reference / "work" if (reference / "work").is_dir() else reference
        self.source, self.release, self.adapter = source, release, adapter

    def run(self, options: PredictionOptions) -> bool:
        output = options.output.parent
        output.mkdir(parents=True)
        recording = self.recording
        report: JsonObject = {"capture": str(recording.directory), "graphs": str(self.graphs)}

        def finish(status: VerificationStatus) -> bool:
            return write_result(output, status, report, {VerificationStatus.STRUCTURE_MATCHED})

        if difference := recording.input_difference(recording.inputs["job"], self.source):
            report["input_difference"] = difference
            return finish(VerificationStatus.INPUT_MISMATCH)
        process = PredictionProcess(options, self.release, self.source, self.adapter)
        if process.task.binding is None:
            report["gap"] = process.task.missing_workers()
            return finish(VerificationStatus.TEMPLATE_GAP)
        training = report["training"] = recording.training(templates=process.task.binding)
        if training["status"] != "separate":
            return finish(training["status"])

        case = NativeCase.load(recording.source, self.graphs)
        if difference := case.input_difference(self.source):
            report["input_difference"] = difference
            return finish(VerificationStatus.INPUT_MISMATCH)
        assert options.execution_inputs is not None
        try:
            modeling = ModelingProcess(options.binary, options.modeling_image, options.timeout)
            report["timing"] = extract_execution_inputs(case, options.execution_inputs.parent, modeling)
        except TimingUnavailable as error:
            report["timing_error"] = str(error)
            return finish(VerificationStatus.TIMING_UNAVAILABLE)
        except (CalledProcessError, TimeoutError, TimeoutExpired, RuntimeError) as error:
            report["layout_error"] = str(error)
            return finish(VerificationStatus.ACTION_LAYOUT_UNAVAILABLE)

        status = run_prediction(process, report)
        trace = options.output / ("execution.partial.jsonl" if status else "execution.jsonl")
        if trace.is_file():
            comparison = compare_structure(case, trace, output / "comparison")
            result = comparison["status"]
            report.update(comparison_status=result, actions_compared=comparison["actions_compared"])
            if comparison["counts"].get("measured_layout_difference"):
                return finish(VerificationStatus.MEASURED_LAYOUT_DIFFERENCE)
            matched = VerificationStatus.STRUCTURE_MATCHED if result == VerificationStatus.ACTIONS_MATCHED else result
            return finish(status or matched)
        return finish(status or VerificationStatus.PREDICTION_NO_TRACE)
