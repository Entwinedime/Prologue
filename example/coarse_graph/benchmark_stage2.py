"""Exercise resident predictions and request scaling on the frozen releases."""

import time
from statistics import median

from holdout import digest
from prologue.common.io import content_id, read_json, write_json
from prologue.host.libraries.release import LibraryRelease
from prologue.host.registry import AdapterRegistry
from prologue.host.workflow.options import PredictionOptions
from prologue.host.workflow.prediction import PredictionSession


def renamed(workload):
    ids = {request["id"]: "alternate-" + request["id"] for request in workload["requests"]}
    result = workload | {"id": "alternate-" + workload["id"], "requests": [
        request | {"id": ids[request["id"]], "arrival_ns": request["arrival_ns"] + 1}
        for request in workload["requests"]
    ]}
    if "ep_routes" in workload:
        result["ep_routes"] = {
            name: route | {"assignments": [row | {"request": ids[row["request"]]} for row in route["assignments"]]}
            for name, route in workload["ep_routes"].items()
        }
    return result


class ResidentBenchmark:
    def __init__(self, benchmark):
        self.benchmark = benchmark

    def execute(self, case, label, source, work, *, local_core=False):
        directory = self.benchmark.output / label
        report = directory / "benchmark.json"
        release = LibraryRelease(case.library)
        identity = {"local_core": local_core, "binary_sha256": digest(case.binary), "images": case.images,
                    "release": release.identity, "inputs_sha256": content_id([source, list(work.items())])}
        if report.is_file():
            existing = read_json(report)
            if any(existing.get(key) != value for key, value in identity.items()):
                raise ValueError(f"Resident benchmark inputs changed at {directory}")
            return existing

        options = PredictionOptions(output=directory, binary=case.binary, control_image=case.images["control"],
                                    modeling_image=case.images["modeling"], timeout=1800)
        before = time.perf_counter_ns()
        with AdapterRegistry.bind(source=source, release=release) as (_, adapter):
            with PredictionSession(options, release, source, adapter.prediction, local_core=local_core) as session:
                rows = {name: self.run_job(session, workload) for name, workload in work.items()}

        result = identity | {"jobs": rows, "wall_ns": time.perf_counter_ns() - before}
        write_json(report, result, indent=2, replace=False)
        return result

    def run_job(self, session, workload):
        ordinal = session.ordinal
        began = time.perf_counter_ns()
        result = session.run(workload)
        elapsed = time.perf_counter_ns() - began
        directory = session.output / "jobs" / str(ordinal)
        row = read_json(directory / "receipt.json") | {"wall_ns": elapsed, "requests": len(workload["requests"]),
                                                        "task_sha256": digest(directory / "task.json")}
        if result is not None:
            value = read_json(result)
            row.update(semantic_sha256=self.benchmark.semantic_prediction(value), output=str(result),
                       events=value["completed_events"], cost_queries=value["cost_queries"],
                       cost_query_ns=value["cost_query_ns"], actions=value["actions"])
        else:
            gap = directory / row["status"].replace("_", "-")
            row["gap"] = str(gap.with_suffix(".json"))
        return row

    def case(self, case, cold):
        source = read_json(case.input)
        original = source["workload"]
        alternate = renamed(original)
        path = self.benchmark.output / "inputs" / f"{case.name}-alternate.json"
        if not path.is_file():
            write_json(path, source | {"workload": alternate}, replace=False)

        compared = self.benchmark.prediction(case, path.stem, path)
        jobs = {"original": original, "alternate": alternate, "repeat": original}
        measured = self.execute(case, f"resident/{case.name}", source, jobs)
        rows = measured["jobs"]
        hashes = {"original": cold.get("semantic_sha256"), "alternate": compared.get("semantic_sha256"),
                  "repeat": cold.get("semantic_sha256")}
        equivalent = {name: expected is not None and rows[name].get("semantic_sha256") == expected
                      for name, expected in hashes.items()}

        return measured | {"single_alternate": compared, "matches_single": equivalent,
                           "warm_median_ns": int(median(row["wall_ns"] for name, row in rows.items()
                                                        if name != "original"))}

    def scaling(self, case, reference):
        source = read_json(case.input)
        original = source["workload"]
        curve = {f"{count}-req": repeated_cohorts(original, count, reference) for count in (32, 128, 256)}
        gap = read_json(self.benchmark.root / "inputs/azure-tp1-32.json")["workload"]
        jobs = {"warmup": original, **curve, "gap": gap, "after_gap": original}
        measured = self.execute(case, "resident/scaling", source, jobs)
        rows = measured["jobs"]
        complete = all(rows[name]["status"] == "complete" for name in curve)
        recovered = (rows["gap"]["status"] == "cost_gap" and rows["warmup"]["status"] == "complete"
                     and rows["after_gap"].get("semantic_sha256") == rows["warmup"]["semantic_sha256"])
        return measured | {"all_cost_covered": complete, "gap_recovery": recovered, "cohort_input": str(case.input),
                           "cohort_span_ns": reference, "matched_native_reference_256": None}


def repeated_cohorts(workload, count, interval):
    size = len(workload["requests"])
    if count % size != 0:
        raise ValueError("scaling sizes must repeat complete, covered request cohorts")
    if count == size:
        return workload

    requests, prefixes = [], []
    for offset in range(count // size):
        names = {prefix["id"]: f"{offset}-{prefix['id']}" for prefix in workload.get("prefixes", ())}
        for prefix in workload.get("prefixes", ()):
            changed = prefix | {"id": names[prefix["id"]]}
            if "parent" in prefix:
                changed["parent"] = names[prefix["parent"]]
            prefixes.append(changed)

        for request in workload["requests"]:
            changed = request | {"id": f"{offset}-{request['id']}",
                                 "arrival_ns": request["arrival_ns"] + offset * interval}
            if "prefix_id" in request:
                changed["prefix_id"] = names[request["prefix_id"]]
            requests.append(changed)
    return {"id": f"covered-{count}", "requests": requests, "prefixes": prefixes}
