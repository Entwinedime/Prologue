"""Check a candidate library against declared flows and their known work coordinates."""

from prologue.common.cost import WorkCatalog
from prologue.common.io import read_json, write_json
from prologue.host.performance.requirements import CostRequirements
from prologue.host.runtime.native import NativeEngineRunner


class EnvelopeVerification:
    def __init__(self, args):
        self.arguments = args
        self.directory = args.input.resolve().parent
        self.release = args.release
        self.work = CostRequirements()

    def inspect_flow(self, flow):
        target = read_json(self.directory / flow["input"])
        task = self.arguments.adapters.prediction(target, self.release.templates)
        name = flow["id"]
        for graph, work in flow.get("demand", ()):
            self.work.graph(name, WorkCatalog(self.directory / graph, self.directory / work))
        for point in flow.get("gaps", ()):
            evidence = read_json(self.directory / point)
            if evidence.get("status") == "cost_diagnostic":
                raise ValueError("envelope verification requires independently declared work coordinates")
            self.work.gap(name, evidence)
        if flow.get("demand") and flow.get("gaps"):
            self.work.targets[name] = "observed_graph_and_prediction_gaps"

        return {
            "input": str((self.directory / flow["input"]).resolve()),
            "worker_template": "bound" if task.binding is not None else "missing",
            "missing_workers": task.missing_workers() if task.binding is None else [],
        }

    def run(self):
        args = self.arguments
        flows = args.source["flows"]
        names = [row["id"] for row in flows]
        if not names or any(not name for name in names) or len(set(names)) != len(names):
            raise ValueError("an envelope requires uniquely named flows")

        selected = {row["id"]: self.inspect_flow(row) for row in flows}
        costs = read_json(self.release.costs)["domains"] if self.release.costs is not None else []
        output = args.output.resolve()
        if output.is_relative_to(self.release.root):
            raise ValueError("the envelope report must be outside the candidate library")
        output.parent.mkdir(parents=True, exist_ok=True)
        model = NativeEngineRunner(args.binary, args.timeout)
        counts, missing, _ = self.work.check(model, costs, output.parent)
        for name, flow in selected.items():
            if flow["worker_template"] == "missing":
                flow["status"] = "template_gap"
            elif name not in counts or not counts[name]:
                flow["status"] = "work_not_declared"
            elif any(status != "covered" for status in counts[name]):
                flow["status"] = "cost_gap"
            else:
                flow["status"] = "declared_points_covered"

        passed = all(row["status"] == "declared_points_covered" for row in selected.values())
        write_json(output, {
            "status": "declared_envelope_covered" if passed else "declared_envelope_unqualified",
            "release": self.release.identity, "flows": selected, "cost_coverage": self.work.report(counts, missing),
            "scope": "Worker bindings and supplied work coordinates. Unreached controller branches are unknown.",
        }, indent=2, replace=False)
        return 0 if passed else 1
