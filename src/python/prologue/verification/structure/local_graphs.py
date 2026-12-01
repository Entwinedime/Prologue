"""Compare given-action expansion with observed local contents, separately from control and execution."""

import json
from collections import Counter
from collections.abc import Mapping
from dataclasses import dataclass
from typing import Literal

from prologue.common.io import read_jsonl
from prologue.common.schema import JsonValue, NonEmptyStr, NonNegInt, parse_as
from prologue.verification.core.action_identity import ActionIdentity
from prologue.verification.core.action_order import ActionBoundaries
from prologue.verification.core.graph_contents import GraphContents
from prologue.verification.core.graph_ids import root_scope
from prologue.verification.core.native_case import NativeCase
from prologue.verification.engine import CausalIndex, require_graph, require_object


@dataclass(frozen=True, slots=True, kw_only=True)
class _LocalSummary:
    kind: Literal["local_summary"]
    attempted: NonNegInt
    built: NonNegInt


@dataclass(frozen=True, slots=True, kw_only=True)
class _LocalGraph:
    kind: Literal["local_graph"]
    source_scope: NonNegInt
    graph: Mapping[str, JsonValue] | None = None
    error: JsonValue = None


class LocalActionComparison:
    def __init__(self):
        self.counts, self.findings = Counter(), []

    def finding(self, category, rank, scope, detail):
        self.counts[category] += 1
        if self.counts[category] <= 3:
            self.findings.append({"category": category, "rank": rank, "scope": scope, **detail})

    def intrinsic(self, dependencies, contents, paths, retained):
        waits = {(port["event"], port["wait"]["resource"])
                 for scope in paths for port in contents.scope_by_id[scope]["ports"] if port.get("wait")}
        signal = 1 << CausalIndex.relations.index("signal")
        local = CausalIndex()
        local.add_events(retained)

        for source in retained:
            for target, relations in dependencies.next[source].items():
                if target not in retained:
                    continue

                # A target invocation supplies its actual stream frontier; all other local relations remain checked.
                if relations & signal and (target, contents.event_by_id[source]["resource"]) in waits:
                    relations &= ~signal
                    self.counts["stream_frontier_relations_deferred"] += 1
                if relations:
                    local.next[source][target] = relations

        # Serial resources retain their native order across omitted foreign cuts; no cross-resource order is inferred.
        ordered = sorted((lane, contents.event_evidence[event]["order"], event) for event in retained
                         if contents.resource_by_id[(lane := contents.event_by_id[event]["resource"])]["serial"])
        previous = {}
        for resource, _, event in ordered:
            if resource in previous:
                local.connect(previous[resource], event, "order")
            previous[resource] = event

        local.prepare()
        return local

    def compare(self, case, rank, scope, predicted):
        source = case.sources[rank][0]
        group = case.groups[rank]
        target = GraphContents(predicted)
        target.pools = source.pools
        observed, predicted_snapshot = source.snapshot(scope, group), target.snapshot(target.root, group)
        differences = list(GraphContents.differences(observed, predicted_snapshot))
        self.counts["contents_checked"] += 1
        self.counts["contents_matched"] += not differences

        for category, detail in differences:
            self.finding(category, rank, scope, detail)

        paths = source.paths(scope)
        native = ActionBoundaries(source, scope)
        generated = ActionBoundaries(target, target.root)
        retained = {event for scope in paths for event in source.events[scope]}
        retained.update(native.events.values())
        retained.update(event for _, start, finish in native.work for event in (start, finish))
        local = self.intrinsic(case.dependencies[rank], source, paths, retained)
        expected = local.signature(native)
        actual = CausalIndex.observed(predicted).signature(generated)
        changes = list(expected.differences(actual))
        self.counts["dependencies_checked"] += 1
        self.counts["dependencies_matched"] += not changes

        for category, detail in changes:
            self.finding(category, rank, scope, detail)


class LocalComparison(LocalActionComparison):
    def __init__(self, capture, graphs, expanded, output):
        super().__init__()
        self.capture, self.graphs, self.expanded, self.output = capture, graphs, expanded, output

    def worker(self, case: NativeCase, rank: int) -> None:
        expected = case.sources[rank][2]
        seen, built, summary = set(), 0, None
        for index, record in enumerate(read_jsonl(self.expanded / f"rank-{rank}.jsonl")):
            at = f"/{index}"
            record_kind = require_object(record, at).get("kind")
            parse_as(NonEmptyStr, record_kind, at + "/kind")
            if summary is not None:
                raise ValueError("local graph output continues after its summary")

            if record_kind == "local_summary":
                summary = parse_as(_LocalSummary, record, at, allow_extra=True)
                continue
            row = parse_as(_LocalGraph, record, at, allow_extra=True)
            scope = row.source_scope
            if scope not in expected or scope in seen:
                raise ValueError("local output has an unknown or duplicate action")
            seen.add(scope)
            if row.error is not None:
                self.finding("generation", rank, scope, {"reason": record["error"]})
                continue

            built += 1
            graph = require_graph(record.get("graph"), at + "/graph", evidence=False)
            supplied = case.sources[rank][0].scope_by_id[scope]
            group = case.groups[rank]

            if ActionIdentity.record(supplied, group) != ActionIdentity.record(root_scope(graph), group):
                self.finding(
                    "action_input", rank, scope, {"reason": "generated root changes the given action metadata"}
                )
                continue

            self.compare(case, rank, scope, graph)

        if summary is None or summary.attempted != len(seen) or summary.built != built or seen != expected.keys():
            raise ValueError("local output is incomplete or omits actual actions")
        self.counts["given_actions"] += len(seen)
        self.counts["built_actions"] += built

    def run(self):
        self.output.mkdir(parents=True)
        report = {"status": "unverified", "capture": str(self.capture.resolve()), "graphs": str(self.graphs.resolve()),
                  "expanded": str(self.expanded.resolve())}

        try:
            case = NativeCase.read(self.capture, self.graphs)
            report["native_evidence"] = case.report(False)
            if report["native_evidence"]["status"] == "differences":
                raise ValueError("observed case has confirmed contradictions")

            for rank in sorted(case.observed_roles):
                try:
                    self.worker(case, rank)
                except (OSError, ValueError) as error:
                    self.finding("output_evidence", rank, None, {"reason": str(error)})

            issues = self.counts.keys() - {
                "given_actions", "built_actions", "contents_checked", "contents_matched", "dependencies_checked",
                "dependencies_matched", "stream_frontier_relations_deferred",
            }
            report["status"] = (
                "differences" if issues - {"output_evidence"} else "incomplete" if issues else "local_actions_matched"
            )
        except (OSError, ValueError) as error:
            report["error"] = str(error)

        report.update(
            counts=dict(self.counts),
            findings=self.findings,
            scope=(
                "Given action metadata, local contents and intrinsic dependencies only. Symbolic external "
                "values/pools/signals; no cross-graph binding, dynamic stream frontier, scheduling, execution time "
                "or held-out generalization claim."
            ),
        )

        (self.output / "local-graphs.json").write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n")
        text = [
            "# Local Graph Expansion Check",
            "",
            f"Result `{report['status']}`.",
            "",
            f"Expanded {self.counts['built_actions']} of {self.counts['given_actions']} supplied native actions.",

            f"Matched contents for {self.counts['contents_matched']} of {self.counts['contents_checked']} checks "
            "and local "
            f"dependencies for {self.counts['dependencies_matched']} of {self.counts['dependencies_checked']} checks.",
            f"Execution checks cover the {self.counts['stream_frontier_relations_deferred']} deferred dynamic "
            "stream dependencies.",
            "",
            "This check expands source templates for supplied native actions, with symbolic bindings for external "
            "values, pools, and signals. "
            "Controller behavior, cross-graph dependencies, timing, and held-out generalization require separate "
            "evidence.",
            "",
        ]

        (self.output / "local-graphs.md").write_text("\n".join(text))

        return 0 if report["status"] == "local_actions_matched" else 1
