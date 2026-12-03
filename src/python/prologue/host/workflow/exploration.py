"""Predict each requested configuration and workload against the same immutable release."""

import subprocess
import time
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from dataclasses import replace
from datetime import UTC, datetime
from itertools import product
from pathlib import Path

from prologue.common.io import read_json, write_json
from prologue.host.acquisition.replenishment import Replenishment
from prologue.host.libraries.release import LibraryRelease
from prologue.host.runtime.docker import DockerImage
from prologue.host.runtime.limits import OperationLimit, Usage, retained_bytes
from prologue.host.runtime.workspace import claim_workspace, file_digest, file_lock
from prologue.host.workflow.latency import RequestLatency
from prologue.host.workflow.options import ExplorationOptions, PredictionOptions
from prologue.host.workflow.prediction import PredictionAdapter, PredictionProcess


class ExplorationTask:
    def __init__(self, args: ExplorationOptions, adapter: PredictionAdapter, framework: str, source: dict) -> None:
        stamp = datetime.now(UTC).strftime("%Y%m%dT%H%M%S.%fZ")
        self.root = (args.output or Path("data") / f"{stamp}_exploration").resolve()
        self.release = LibraryRelease(args.libraries)
        self.adapter = adapter
        self.binary = args.binary.resolve(strict=True)
        self.source = source

        if (
            self.source.keys() != {"framework", "model", "configurations", "workloads"}
            or self.source["framework"] != framework
        ):
            raise ValueError(f"exploration requires a {framework} model, configurations and workloads")
        if self.root.is_relative_to(self.release.root) or self.release.root.is_relative_to(self.root):
            raise ValueError("exploration output and published libraries must be separate")
        if args.storage_bytes is not None and args.storage_bytes < (0 if args.deployment else 1):
            raise ValueError("prediction requires a valid storage allowance")

        collect_gaps = args.collect_gaps or (args.deployment is not None and not args.details)
        self.configurations = self.named("configurations")
        self.workloads = self.named("workloads")
        self.prediction_workers = args.prediction_workers
        if self.prediction_workers < 1:
            raise ValueError("prediction workers must be positive")
        if any(row.keys() != {"id", "instances"} for row in self.configurations):
            raise ValueError("each configuration needs an id and serving instances")

        self.limit = (
            OperationLimit(self.root, args.storage_bytes)
            if args.storage_bytes is not None and not args.deployment
            else OperationLimit()
        )
        self.runtime = {
            "control_image": DockerImage.id(args.control_image),
            "modeling_image": DockerImage.id(args.modeling_image),
        }
        self.run_options = PredictionOptions(
            output=self.root,
            binary=self.binary,
            timeout=args.timeout,
            execution_trace=args.details,
            extrapolation=args.extrapolation,
            max_extrapolation_ratio=args.max_extrapolation_ratio,
            topology_context=args.topology_context,
            collect_gaps=collect_gaps,
            gap_fallback_ns=args.gap_fallback_ns,
            **self.runtime,
        )

    def named(self, key: str) -> list[dict]:
        match self.source[key]:
            case [*rows] if rows:
                names = [row["id"] for row in rows]
                if all(isinstance(name, str) and name for name in names) and len(set(names)) == len(names):
                    return rows
        raise ValueError(f"{key} must be a nonempty array with unique nonempty IDs")

    def prepare(self, acquisition: Replenishment | None) -> None:
        options = self.run_options
        identity = {
            "input": self.source,
            "libraries": str(self.release.directory),
            "release_id": self.release.identity,
            "images": self.runtime,
            "binary": file_digest(self.binary),
            "details": options.execution_trace,
            "extrapolation": options.extrapolation,
            "max_extrapolation_ratio": options.max_extrapolation_ratio,
            "topology_context": file_digest(options.topology_context) if options.topology_context is not None else None,
            "collect_gaps": options.collect_gaps,
            "gap_fallback_ns": options.gap_fallback_ns,
        }
        if acquisition is not None:
            identity.update(
                libraries=str(self.release.root),
                deployment=acquisition.deployment,
                source_image=acquisition.source_image,
            )
            del identity["release_id"]

        claim_workspace(self.root, "inputs/task.json", identity)

    def explore(self, acquisition: Replenishment | None) -> "ExplorationReport":
        targets = []
        for index, (configuration, workload) in enumerate(product(self.configurations, self.workloads)):
            source = {"model": self.source["model"], "instances": configuration["instances"], "workload": workload}
            target = ExplorationTarget(self.root, index, source, configuration["id"])
            targets.append(target)

        with ThreadPoolExecutor(max_workers=self.prediction_workers) as workers:
            while True:
                pending = []
                for target in targets:
                    basis = (
                        PredictionProcess.basis(target.source, self.release, self.adapter, self.run_options)
                        if acquisition
                        else self.release.identity
                    )
                    pending.append(
                        workers.submit(target.predict, self.adapter, self.run_options, self.release, self.limit, basis)
                    )

                # Every target reads the same frozen release. Only the coordinator can schedule acquisition or
                # publish the next one.
                rows = [future.result() for future in pending]
                updated = acquisition.advance(rows, self.release) if acquisition else None
                if updated is None:
                    break

                self.release = updated

        usage = (
            acquisition.budget.document()
            if acquisition
            else {**Usage().document(), "retained_bytes": retained_bytes(self.root)}
        )

        return ExplorationReport(rows, self.release.directory, usage)

    def run(self, acquisition: Replenishment | None = None) -> bool:
        with file_lock(self.root / ".lock"):
            self.prepare(acquisition)
            if acquisition:
                self.release = acquisition.open()

            result = self.root / "result.json"
            if acquisition or not result.is_file():
                report = self.explore(acquisition)
                (self.root / "summary.md").write_text(report.markdown(), encoding="utf-8")
                write_json(result, report.document(), indent=2)

        print(self.root / "summary.md")
        return read_json(result)["status"] == "complete"


class ExplorationTarget:
    def __init__(self, task: Path, index: int, source: dict, configuration: str) -> None:
        self.task = task
        self.root = task / "targets" / str(index)
        self.source = source
        self.identity = {"configuration": configuration, "workload": source["workload"]["id"]}

    def predict(
        self,
        adapter: PredictionAdapter,
        options: PredictionOptions,
        release: LibraryRelease,
        limit: OperationLimit,
        basis: str | None,
    ) -> dict:
        if release.costs is None:
            options = replace(options, collect_gaps=False, gap_fallback_ns=None)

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
            PredictionProcess.recover(output)
            if previous["basis"] == basis:
                process = PredictionProcess(replace(options, output=output), release, self.source, adapter, limit)
                result, evidence = self.evidence(process)

        if result is None:
            number = previous["number"] + 1 if previous else 0
            output = self.root / "attempts" / str(number)
            previous = {"number": number, "basis": basis, "release": release.identity}
            write_json(journal, previous)
            start = time.monotonic_ns()

            try:
                process = PredictionProcess(replace(options, output=output), release, self.source, adapter, limit)
                process.run()
                result, evidence = self.evidence(process)
                assert result is not None
            except (ValueError, RuntimeError, subprocess.SubprocessError, TimeoutError) as failure:
                timed_out = isinstance(failure, (subprocess.TimeoutExpired, TimeoutError))
                result = {"status": "prediction_timeout" if timed_out else "prediction_failed", "message": str(failure)}

            elapsed = time.monotonic_ns() - start

        row = {
            **self.identity,
            **result,
            "basis": basis,
            "release": previous["release"],
            "directory": str(output.relative_to(self.task)),
            "elapsed_ns": elapsed,
        }
        if evidence is not None:
            row["evidence"] = str(evidence.relative_to(self.task))

        write_json(outcome, row, indent=2)
        return row

    def evidence(self, process: PredictionProcess) -> tuple[dict | None, Path | None]:
        output = process.arguments.output
        result = output / "result.json"
        if result.is_file():
            metrics = RequestLatency.predicted(read_json(result), self.source["workload"]["requests"]).report()
            write_json(output / "request-latency.json", metrics.pop("requests"))
            return {"status": "predicted", **metrics}, result
        if gap := process.gap():
            status, path = gap
            detail = {"status": status}
            if path.name == "cost-gaps.json":
                report = read_json(path)
                detail.update(unique_gaps=report["unique_gaps"], by_tier=report["by_tier"])
            return detail, path
        return None, None


class ExplorationReport:
    def __init__(self, targets: list[dict], libraries: Path, usage: dict) -> None:
        self.targets, self.libraries, self.usage = targets, libraries, usage

    def rankings(self) -> dict:
        workloads = defaultdict(list)
        for row in self.targets:
            if row["status"] == "predicted":
                workloads[row["workload"]].append(row)

        rankings = {}
        for workload, rows in workloads.items():
            metrics = {}
            for metric, reverse in (("p95_ttft_ns", False), ("mean_tpot_ns", False), ("tokens_per_second", True)):
                groups = defaultdict(list)
                for row in rows:
                    if row[metric] is not None:
                        groups[row[metric]].append(row["configuration"])

                metrics[metric] = [
                    {"value": value, "configurations": groups[value]} for value in sorted(groups, reverse=reverse)
                ]

            rankings[workload] = metrics

        return rankings

    def document(self) -> dict:
        return {
            "status": "complete" if all(row["status"] == "predicted" for row in self.targets) else "partial",
            "qualification": "modeled_predictions",
            "targets": self.targets,
            "rankings": self.rankings(),
            "libraries": str(self.libraries),
            "usage": self.usage,
        }

    @staticmethod
    def cell(value: object) -> str:
        return str(value).replace("|", "\\|").replace("\n", " ").replace("\r", " ")

    def markdown(self) -> str:
        completed = sum(row["status"] == "predicted" for row in self.targets)
        lines = [
            "# Configuration Performance Exploration",
            "",
            f"Completed {completed} of {len(self.targets)} target predictions. Rankings compare predictions for the "
            "same workload.",
            f"Native capture used {self.usage['native_attempts']} attempts and charged "
            f"{self.usage['native_charged_ns'] / 1e9:.2f} s. "
            f"Source and cost processing took {self.usage['postprocessing_ns'] / 1e9:.2f} s.",
            "",
            "| Configuration | Workload | Status | P95 TTFT (ms) | Mean TPOT (ms) | Tokens/s |",
            "| --- | --- | --- | ---: | ---: | ---: |",
        ]

        if "card_ns" in self.usage:
            lines.insert(
                4,
                f"Physical devices used {self.usage['card_ns'] / 1e9:.2f} card-seconds. "
                f"This task added {self.usage['published_bytes']} bytes to the shared libraries.",
            )

        for row in self.targets:
            values = [row["configuration"], row["workload"], row["status"]]
            for metric, scale in (("p95_ttft_ns", 1e6), ("mean_tpot_ns", 1e6), ("tokens_per_second", 1)):
                value = row.get(metric)
                values.append("-" if value is None else f"{value / scale:.3f}")

            lines.append("| " + " | ".join(self.cell(value) for value in values) + " |")

        lines.extend(
            (
                "",
                "`result.json` includes each target's evidence, capture usage, and ties in each metric's rankings.",
                "",
            )
        )
        for row in self.targets:
            if "unique_gaps" in row:
                counts = ", ".join(f"{tier} {count}" for tier, count in row["by_tier"].items())
                lines.append(
                    f"- {self.cell(row['configuration'])} / {self.cell(row['workload'])} "
                    f"has {row['unique_gaps']} unique gaps ({counts})."
                )
            if answer := row.get("acquisition"):
                lines.append(
                    f"- {self.cell(row['configuration'])} / {self.cell(row['workload'])}: {self.cell(answer['status'])}"
                )

        return "\n".join(lines)
