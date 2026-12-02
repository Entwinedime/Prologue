"""Recover one prediction or publish its metrics and first concrete evidence gap."""

import subprocess
import time
from dataclasses import replace

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import read_json, write_json
from prologue.host.runtime.limits import AllowanceExhausted
from prologue.host.workflow.latency import RequestLatency
from prologue.host.workflow.prediction import PredictionSession, ResidentPrediction


class ExplorationTarget:
    def __init__(self, task, index, source, configuration):
        self.task = task
        self.root = task / "targets" / str(index)
        self.source = source
        self.identity = {"configuration": configuration, "workload": source["workload"]["id"]}

    def predict(self, adapter, options, release, limit, basis, session: PredictionSession):
        outcome = self.root / "outcome.json"
        if outcome.is_file():
            row = read_json(outcome)
            if row["basis"] == basis:
                return row

        input_path = self.root / "input.json"
        if not input_path.is_file():
            write_json(input_path, self.source, indent=2, replace=False)
        journal = self.root / "attempt.json"
        previous = read_json(journal) if journal.is_file() else None
        result, evidence, elapsed = None, None, None

        if previous:
            output = self.root / "attempts" / str(previous["number"])
            if session.broker_output != output:
                ResidentPrediction.recover(output)
            if previous["basis"] == basis:
                process = ResidentPrediction(replace(options, output=output), release, self.source, adapter, limit)
                result, evidence = self.evidence(process)

        if result is None:
            number = previous["number"] + 1 if previous else 0
            output = self.root / "attempts" / str(number)
            previous = {"number": number, "basis": basis, "release": release.identity}
            write_json(journal, previous)
            start = time.monotonic_ns()

            try:
                process = ResidentPrediction(replace(options, output=output), release, self.source, adapter, limit)
                process.run(session)
                result, evidence = self.evidence(process)
            except AllowanceExhausted:
                raise
            except ContractError as failure:
                if failure.code is ErrorCode.ALLOWANCE_EXHAUSTED:
                    raise AllowanceExhausted(str(failure)) from failure
                status = "prediction_timeout" if failure.code is ErrorCode.CONTROL_TIMEOUT else "prediction_failed"
                result = {"status": status, "message": str(failure), "diagnostic": failure.document()}
            except (ValueError, RuntimeError, subprocess.SubprocessError, OSError, EOFError) as failure:
                timed_out = isinstance(failure, (subprocess.TimeoutExpired, TimeoutError))
                result = {"status": "prediction_timeout" if timed_out else "prediction_failed", "message": str(failure)}

            elapsed = time.monotonic_ns() - start

        row = {**self.identity, **result, "basis": basis, "release": previous["release"],
               "directory": str(output.relative_to(self.task)), "elapsed_ns": elapsed}
        if evidence is not None:
            row["evidence"] = str(evidence.relative_to(self.task))

        write_json(outcome, row, indent=2)
        return row

    def evidence(self, process):
        output = process.arguments.output
        result = output / "result.json"
        if result.is_file():
            metrics = RequestLatency.predicted(read_json(result), self.source["workload"]["requests"]).report()
            write_json(output / "request-latency.json", metrics.pop("requests"))
            return {"status": "predicted", **metrics}, result
        if gap := process.gap():
            status, path = gap
            return {"status": status}, path
        if process.outcome is not None:
            if process.outcome["status"] == "cost_diagnostic":
                return {"status": "cost_diagnostic", "diagnostic": process.outcome["error"]}, None
            result = process.outcome["result"]
            return {"status": process.outcome["status"], "diagnostic": result.get("diagnostic")}, None
        return None, None
