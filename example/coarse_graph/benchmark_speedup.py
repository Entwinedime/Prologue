"""Measure the CPU-only serving and verification paths on immutable evidence."""

import argparse
import csv
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass, replace
from datetime import timedelta
from itertools import islice
from pathlib import Path

from azure_workload import convert, trace_time
from benchmark_stage2 import ResidentBenchmark
from holdout import digest
from prologue.common.io import DigestDomain, content_id, decode_json, read_json, write_json
from prologue.host.libraries.release import LibraryRelease
from prologue.host.runtime.native import NativeEngineRunner, configure_binary
from prologue.verification.autonomous.seal import PredictionSeal


@dataclass(frozen=True)
class Case:
    name: str
    root: Path
    domain: dict
    target: dict
    images: dict
    binary: Path
    input: Path
    library: Path
    blind: dict

    @classmethod
    def frozen(cls, root, stage, binary=None):
        freeze = root / "freeze" / stage
        matrix = read_json(freeze / "matrix.json")
        environment = read_json(freeze / "environment.json")
        images = environment["images"]
        engine = configure_binary(binary or environment.get("binary")).absolute()
        blind = read_json(root / "results" / stage / "blind.json")

        for domain in matrix["domains"]:
            for target in domain["targets"]:
                seal = blind[target["id"]]
                yield cls(domain["id"], root, domain, target, images, engine,
                          root / target["prediction_input"], Path(seal["libraries"]), seal)

    def model_arguments(self):
        return ("--binary", self.binary)

    def prediction_arguments(self):
        return (*self.model_arguments(), "--control-image", self.images["control"], "--timeout", 1800)


class Benchmark:
    def __init__(self, repository, root, azure, first_row, stage, *, binary=None, images=None):
        self.repository, self.root, self.azure = repository, root, azure
        self.first_row, self.stage = first_row, stage
        self.output = root / "runs" / stage
        self.binary, self.images = binary, images or {}
        holdout = repository / "data/multi-config-prediction/holdout"
        self.cases = {case.name: self.with_runtime(case)
                      for name in ("m1", "m2", "m2-pd") for case in Case.frozen(holdout / name, name, binary)}

    def with_runtime(self, case):
        return replace(case, binary=self.binary or case.binary, images=case.images | self.images)

    @staticmethod
    def timed(path, *command, engine=None):
        path.parent.mkdir(parents=True, exist_ok=True)
        receipt = path.with_suffix(".wall.json")
        argv = list(map(str, command if engine is None else (engine, *command)))
        if receipt.is_file():
            previous = read_json(receipt)
            if previous["command"] != argv:
                raise ValueError(f"benchmark command changed at {receipt}")
            return previous

        start = time.perf_counter_ns()
        wall_start = time.time_ns()
        with path.with_suffix(".log").open("x") as log:
            if engine is None:
                code = subprocess.run(argv, stdout=log, stderr=subprocess.STDOUT, check=False).returncode
            else:
                runner = NativeEngineRunner(engine, 6600)
                with runner.start(*command, stdout=log, stderr=subprocess.STDOUT) as process:
                    code = process.wait(timeout=runner.remaining())

        elapsed = {"command": argv, "exit_code": code, "wall_ns": time.perf_counter_ns() - start,
                   "started_ns": wall_start, "finished_ns": time.time_ns()}
        write_json(receipt, elapsed, replace=False)
        return elapsed

    @staticmethod
    def prologue(path, *arguments):
        return Benchmark.timed(path, sys.executable, "-m", "prologue", *arguments)

    @staticmethod
    def semantic_prediction(result):
        payload = {key: value for key, value in result.items() if key != "cost_query_ns"}
        return content_id(DigestDomain.BUILD_STEP, payload)

    @staticmethod
    def container_times(output, wall):
        path = output / "containers.json"
        if not path.is_file():
            return {}

        names = read_json(path)
        since, until = (f"{value // 10**9}.{value % 10**9:09d}"
                        for value in (wall["started_ns"], wall["finished_ns"]))
        filters = [argument for name in names for argument in ("--filter", f"container={name}")]
        command = ["docker", "events", "--since", since, "--until", until, *filters, "--format", "{{json .}}"]
        events = subprocess.check_output(command, text=True).splitlines()
        timestamps = {(row["Actor"]["Attributes"]["name"], row["Action"]): row["timeNano"]
                      for event in events if (row := decode_json(event))["Action"] in {"start", "die"}}

        return {name.rsplit("-", 1)[-1]: {action + "_offset_ns": timestamps[name, action] - wall["started_ns"]
                                        for action in ("start", "die") if (name, action) in timestamps}
                for name in names}

    def prediction(self, case, label, source):
        output = self.output / "predict" / label
        wall = self.prologue(output, "predict", "run", "--input", source, "--libraries", case.library,
                             "--output", output, *case.prediction_arguments())
        row = {"wall_ns": wall["wall_ns"], "exit_code": wall["exit_code"], "input_sha256": digest(source),
               "containers": self.container_times(output, wall)}
        if (log := output / "control.log").is_file():
            for line in log.read_text().splitlines():
                if line.startswith("Prologue native workers ready ns="):
                    row["control_ready_offset_ns"] = int(line.rsplit("=", 1)[-1]) - wall["started_ns"]
                if line.startswith("Prologue native workers use "):
                    row["control_start_method"] = line.split()[4].split(":")[0]

        result = output / "result.json"
        if wall["exit_code"]:
            row.update(status="failed", log=str(output.with_suffix(".log")))
            for kind in ("template", "cost"):
                if (gap := output / f"{kind}-gap.json").is_file():
                    evidence = read_json(gap)
                    row.update(status=f"{kind}_gap", evidence=str(gap), first_gap=evidence.get("status"),
                               first_gap_features=evidence.get("features"))
            return row

        actual = read_json(result)
        row.update(status="complete", output=str(result), output_sha256=digest(result),
                   semantic_sha256=self.semantic_prediction(actual), actions=actual["actions"],
                   events=actual["completed_events"], work_intervals=actual["work_intervals"],
                   cost_queries=actual["cost_queries"], cost_query_ns=actual["cost_query_ns"],
                   other_wall_ns=wall["wall_ns"] - actual["cost_query_ns"])
        return row

    def frozen_prediction(self, case):
        measured = self.prediction(case, case.name, case.input)
        if measured["status"] != "complete":
            return measured

        reference = Path(case.blind["prediction"]["report"])
        assert digest(reference) == case.blind["prediction"]["sha256"]
        measured["sealed_semantic_sha256"] = self.semantic_prediction(read_json(reference))
        measured["sealed_equivalent"] = measured["semantic_sha256"] == measured["sealed_semantic_sha256"]
        costs = read_json(case.library / "performance/costs.json")
        measured["models"] = sum(len(domain["models"]) for domain in costs["domains"])
        return measured

    def tp1(self):
        root = self.repository / "data/large-scale-validation/holdout/rounds/s05-r6"
        case = next(case for case in Case.frozen(root, "s05", self.binary) if case.target["id"] == "small-pool-32")
        return self.with_runtime(case)

    def azure_job(self, case, name, count):
        path = self.root / "inputs" / f"azure-{name}-{count}.json"
        if not path.is_file():
            if self.azure is None:
                raise FileNotFoundError(path)
            workload = convert(self.azure, self.first_row, count)
            write_json(path, read_json(case.input) | {"workload": workload}, indent=2, replace=False)

        row = self.prediction(case, f"azure-{name}-{count}", path)
        row.update(requests=count, first_row=self.first_row, trace=str(self.azure or path))
        return row

    def azure_subset(self, case, name):
        if self.azure is None:
            frozen = read_json(self.root / "stage1.json")["azure_subsets"][name]
            results = {}
            for label, record in frozen.items():
                path = self.root / "inputs" / f"{label}.json"
                if digest(path) != record["input_sha256"]:
                    raise ValueError(f"Azure replay input differs from Stage 1: {path}")
                results[label] = self.prediction(case, label, path) | {"rows": record["rows"],
                                                                     "requests": record["requests"]}
            return results

        source = read_json(case.input)
        shapes = {(r["prompt_tokens"], r["output_tokens"]) for r in source["workload"]["requests"]}
        rows = []
        with self.azure.open(newline="", encoding="utf-8") as stream:
            for index, row in enumerate(csv.DictReader(stream), 1):
                if (int(row["ContextTokens"]), int(row["GeneratedTokens"])) in shapes:
                    rows.append(index)
                if len(rows) == 32:
                    break

        return self.subset_predictions(case, name, source, rows) if rows else {}

    def subset_predictions(self, case, name, source, rows):
        with self.azure.open(newline="", encoding="utf-8") as stream:
            selected = set(rows)
            values = [(index, row) for index, row in enumerate(islice(csv.DictReader(stream), rows[-1]), 1)
                      if index in selected]
        start, fraction = trace_time(values[0][1]["TIMESTAMP"])
        requests = []
        for index, row in values:
            instant, tail = trace_time(row["TIMESTAMP"])
            arrival = (instant - start) // timedelta(microseconds=1) * 1000 + tail - fraction
            requests.append({"id": f"azure-{index}", "arrival_ns": arrival,
                             "prompt_tokens": int(row["ContextTokens"]), "output_tokens": int(row["GeneratedTokens"])})

        results = {}
        for count in sorted({min(limit, len(requests)) for limit in (1, 8, 32)}):
            label = f"azure-subset-{name}-{count}"
            path = self.root / "inputs" / f"{label}.json"
            if not path.is_file():
                workload = {"id": label, "requests": requests[:count]}
                write_json(path, source | {"workload": workload}, indent=2, replace=False)
            results[label] = self.prediction(case, label, path) | {"rows": rows[:count], "requests": count}
        return results

    def autonomous(self, case, index, capture, *, independent=False):
        suffix = "-independent" if independent else ""
        output = self.output / "autonomous" / f"{case.name}-{index}{suffix}"
        execution = case.prediction_arguments()
        if self.stage != "baseline" and not independent:
            execution = ("--sealed-prediction", self.output / "seals" / (case.name + ".json"))
        arguments = ("verify", "autonomous", "--capture", case.root / capture, "--input", case.input,
                     "--libraries", case.library, "--output", output, *execution)
        wall = self.prologue(output, *arguments)
        result = output / "result.json"
        record = read_json(result) if result.is_file() else {}
        archived = read_json(case.root / "results" / case.root.name / "autonomous.json")
        original = read_json(Path(archived[case.target["id"]]["references"][index - 1]["report"]))
        metrics = ("accuracy", "delta_from_baseline", "requests", "tokens_per_second")
        matches = all(record.get("prediction", {}).get(field) == original["prediction"][field] for field in metrics)
        return {"wall_ns": wall["wall_ns"], "exit_code": wall["exit_code"], "status": record.get("status"),
                "accuracy": record.get("prediction", {}).get("accuracy"), "training": record.get("training"),
                "matches_archived_metrics": matches, "output": str(result)}

    def seal(self, case):
        stage = case.root.name
        directory = case.root / "freeze" / stage
        source = directory / "source-manifest.json"
        archived = read_json(source)
        draw = read_json(case.root / "results" / stage / "draw-integrity.json")
        deployment = case.root / case.domain["deployment"]
        release = LibraryRelease(case.library)
        result = Path(case.blind["prediction"]["report"])
        assert digest(source) == draw["freeze_sha256"]
        assert digest(case.input) == draw["inputs"][case.target["prediction_input"]]
        assert digest(deployment) == archived["deployment"][str(deployment.relative_to(directory / "deployments"))]
        assert release.identity == case.blind["final_release"] and digest(result) == case.blind["prediction"]["sha256"]

        path = self.output / "seals" / (case.name + ".json")
        sealed = PredictionSeal.create(case.input, read_json(deployment), release, result)
        if not path.exists():
            write_json(path, sealed, replace=False)
        assert read_json(path) == sealed

    def source_matrix(self, directory, case):
        matrix = directory / "matrix.json"
        domains = []
        for row in self.cases.values():
            if row.root.name == "m1":
                continue
            actual = row.domain | {key: str(row.root / row.domain[key]) for key in ("deployment", "libraries")}
            domains.append(actual)

        if not matrix.is_file():
            write_json(matrix, {"id": "sources", "status": "frozen", "domains": domains}, replace=False)
            budget = {"card_seconds": 0, "native_attempts": 0, "processing_seconds": 60000,
                      "operation_seconds": 6600, "task_seconds": 1800, "retained_bytes": 4 << 30}
            write_json(directory / "environment.json", {"images": case.images, "validation_budget": budget,
                                                                  "binary": str(case.binary)})
        return matrix

    def sources(self, case):
        python = self.repository / "src/python/prologue"
        driver = Path(__file__).with_name("matrix.py")
        sources = [driver, *sorted(python.rglob("*.py"))]
        fingerprint = content_id(DigestDomain.BUILD_STEP, [digest(path) for path in sources])
        directory = self.output / "source-checks" / fingerprint[:16]
        matrix = self.source_matrix(directory, case)
        arguments = (sys.executable, driver, "--root", directory, "--matrix", matrix, "--phase", "sources")
        if self.stage != "baseline":
            arguments += ("--workers", 4)
        job = self.timed(directory / "driver", *arguments)
        report = directory / "results/sources/sources.json"
        rows = self.source_readouts(directory, report) if report.is_file() else {}
        return {"wall_ns": job["wall_ns"], "exit_code": job["exit_code"], "output": str(report), "reports": rows}

    def source_readouts(self, directory, report):
        rows = {}
        for name, domain in read_json(report).items():
            case = self.cases[name]
            original = read_json(case.root / "results" / case.root.name / "sources.json")[name]["checks"]
            for index, (actual, expected) in enumerate(zip(domain["checks"], original, strict=True)):
                path = Path(actual["report"])
                row = {"output": str(path), "matches_archived": read_json(path) == read_json(Path(expected["report"]))}
                if self.stage != "baseline":
                    row["warm"] = self.warm_source(case, index, directory, path)
                rows[f"{name}-{index}"] = row
        return rows

    def warm_source(self, case, index, directory, cold):
        native = case.domain["template_observations"][index]
        observed = read_json(cold)
        output = directory / "warm" / f"{case.name}-{index}"
        job = self.prologue(output, "verify", "source", "--production", native["production"],
                            "--capture", observed["capture"], "--libraries", case.root / case.domain["libraries"],
                            "--cache", directory / "results/source-cache", "--output", output)
        path = output / "source-evidence.json"
        return {"wall_ns": job["wall_ns"], "exit_code": job["exit_code"], "output": str(path),
                "matches_cold": path.is_file() and read_json(path) == observed}

    def production(self, case):
        observation = case.domain["template_observations"][0]
        prior = Path(observation["production"])
        inputs = read_json(prior / "production.json")["inputs"]
        output = self.output / "production"
        external = output.with_suffix(".wall")
        if external.is_file():
            for _ in range(3300):
                if external.stat().st_size:
                    break
                time.sleep(2)
            wall = {"wall_ns": round(float(external.read_text().splitlines()[-1]) * 1e9)}
        else:
            image = self.images.get("source", inputs["images"]["source"])
            wall = self.prologue(output, "capture", "project", "--capture", observation["capture"],
                                 "--output", output, "--source-image", image,
                                 "--budget-seconds", 6600, *case.model_arguments(),
                                 *(["--keep-intermediates"] if self.stage == "stage2" else []))

        state = read_json(output / "production.json")
        assert state["inputs"]["capture_path"] == inputs["capture_path"] and not state["error"]
        return {"wall_ns": wall["wall_ns"], "output": str(output / "result.json"),
                "published": read_json(output / "result.json"), "comparison_basis": "same archived native recording"}

    def project(self, case):
        production = Path(case.domain["template_observations"][0]["production"])
        facts = production / "work/0-facts.json"
        output = self.output / "project"
        output.mkdir(parents=True, exist_ok=True)
        wall = self.timed(output, "project", facts, output / "graph.json", "--evidence", engine=case.binary)
        return {"wall_ns": wall["wall_ns"], "exit_code": wall["exit_code"], "facts_sha256": digest(facts),
                "graph_sha256": digest(output / "graph.json") if not wall["exit_code"] else None}

    def run(self):
        moe = self.cases["qwen30-tp4-ep4"]
        azure_cases = {"tp1": self.tp1(), "tp2": self.cases["qwen8-tp2"]}
        scoring = [case for case in self.cases.values() if case.root.name in {"m1", "m2-pd"}]
        if self.stage != "baseline":
            for case in scoring:
                self.seal(case)

        with ThreadPoolExecutor(max_workers=8) as pool:
            source = pool.submit(self.sources, moe)
            production = pool.submit(self.production, moe)
            project = pool.submit(self.project, moe)
            subset = {name: pool.submit(self.azure_subset, case, name) for name, case in azure_cases.items()}
            frozen = {name: pool.submit(self.frozen_prediction, case) for name, case in self.cases.items()}
            azure = {f"{name}-{count}": pool.submit(self.azure_job, case, name, count)
                     for name, case in azure_cases.items() for count in (32, 128, 256)}
            autonomous = {f"{case.name}-{index}": pool.submit(self.autonomous, case, index, capture)
                          for case in scoring
                          for index, capture in enumerate(case.target["latency_observations"], 1)}
            independent = None
            if self.binary is not None:
                case = self.cases["qwen8-tp2"]
                independent = pool.submit(self.autonomous, case, 1, case.target["latency_observations"][0],
                                          independent=True)

            predictions = {name: job.result() for name, job in frozen.items()}
            resident = self.resident(predictions) if self.stage == "stage2" else {}

        report = {"stage": self.stage, "predictions": predictions,
                "azure": {name: job.result() for name, job in azure.items()},
                "azure_subsets": {name: job.result() for name, job in subset.items()},
                "sources": source.result(), "production": production.result(), "project": project.result(),
                "autonomous": {name: job.result() for name, job in autonomous.items()}}
        if independent:
            report["independent_autonomous"] = independent.result()
        return report | resident

    def resident(self, cold):
        measurements = ResidentBenchmark(self)
        timing = {}
        for name, case in self.cases.items():
            timing[name] = measurements.case(case, cold[name])

        tp1 = self.tp1()
        reference = Path(tp1.blind["report"])
        original, = read_json(reference)["targets"]
        recorded = read_json(reference.parent / original["evidence"])
        interval = (recorded["completed_ns"] // 1_000_000_000 + 1) * 1_000_000_000
        return {"resident": timing, "request_scaling": measurements.scaling(tp1, interval)}

    @staticmethod
    def compare(before, after):
        stage = after["stage"]
        return {
            "all_frozen_equivalent": all(
                end.get("sealed_equivalent")
                and end["semantic_sha256"] == before["predictions"][name]["semantic_sha256"]
                for name, end in after["predictions"].items()
            ),
            "autonomous": {
                name: {"baseline_ns": before["autonomous"][name]["wall_ns"], stage + "_ns": row["wall_ns"],
                       "equivalent": row["matches_archived_metrics"] and row["training"]["status"] == "separate"}
                for name, row in after["autonomous"].items()
            },
            "sources": {"baseline_ns": before["sources"]["wall_ns"], stage + "_ns": after["sources"]["wall_ns"]},
        }

    def stage_comparison(self, report):
        stage0 = read_json(self.root / "stage0.json")
        baseline = read_json(self.root / "baseline.json")
        timing = {"baseline": baseline, "stage0": stage0, self.stage: report}
        if self.stage == "stage2":
            timing["stage1"] = read_json(self.root / "stage1.json")
        prior_stages = [value for name, value in timing.items() if name != self.stage]
        actual = report["production"]
        prior = stage0["comparison"]["production_template_sha256"]
        actual_template_bytes = {name: digest(Path(actual["output"]).parent / name) for name in prior}

        return {
            "predictions": {name: {stage: measurements["predictions"][name]["wall_ns"]
                                   for stage, measurements in timing.items()} for name in self.cases},
            "production_wall_ns": {stage: row["production"]["wall_ns"] for stage, row in timing.items()},
            "production_speedup": stage0["production"]["wall_ns"] / actual["wall_ns"],
            "production_template_sha256": actual_template_bytes,
            "production_bytes_equal": all(actual_template_bytes == row["comparison"]["production_template_sha256"]
                                          for row in prior_stages if row["stage"] != "baseline"),
            "project_wall_ns": {stage: row["project"]["wall_ns"] for stage, row in timing.items()},
            "projection_bytes_equal": all(report["project"][key] == row["project"][key]
                                          for key in ("facts_sha256", "graph_sha256") for row in prior_stages),
            "azure_tp1_equivalent": {
                name: row.get("semantic_sha256") is not None
                and all(row["semantic_sha256"] == item["azure_subsets"]["tp1"][name]["semantic_sha256"]
                        for item in prior_stages)
                for name, row in report["azure_subsets"]["tp1"].items()
            },
            "frozen_semantic_equals": {name: all(row.get("semantic_sha256") is not None and
                                                 row["semantic_sha256"] == item["predictions"][name]["semantic_sha256"]
                                                 for item in prior_stages)
                                       for name, row in report["predictions"].items()},
        }


def main():
    repository = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage", choices=("baseline", *(f"stage{index}" for index in range(5))), required=True)
    parser.add_argument("--output", type=Path, default=repository / "data/performance-optimization/benchmarks")
    parser.add_argument("--azure", type=Path, help="CSV input (Stage 2 can replay archived workloads)")
    parser.add_argument("--first-row", type=int, default=1)
    parser.add_argument("--binary", type=Path)
    for role in ("source", "control"):
        parser.add_argument(f"--{role}-image")
    args = parser.parse_args()
    if args.first_row <= 0:
        parser.error("the starting row must be positive")
    if args.azure is None and args.stage != "stage2":
        parser.error("--azure is required for fresh trace selection")

    images = {role: getattr(args, role + "_image") for role in ("source", "control")
              if getattr(args, role + "_image")}
    if args.stage not in ("baseline", "stage0") and (args.binary is None or len(images) != 2):
        parser.error("optimized stages require the rebuilt binary and source and control image identities")

    binary = args.binary.absolute() if args.binary else None
    azure = args.azure.resolve(strict=True) if args.azure else None
    benchmark = Benchmark(repository, args.output.resolve(), azure,
                          args.first_row, args.stage, binary=binary, images=images)
    report = benchmark.run()
    if args.stage != "baseline":
        report["comparison"] = benchmark.compare(read_json(benchmark.root / "baseline.json"), report)
    if args.stage not in ("baseline", "stage0"):
        report["comparison"].update(benchmark.stage_comparison(report))
    write_json(benchmark.root / f"{args.stage}.json", report, indent=2, replace=False)
    print(f"Created {benchmark.root / (args.stage + '.json')}")


if __name__ == "__main__":
    main()
