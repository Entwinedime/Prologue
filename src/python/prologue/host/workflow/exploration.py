"""Predict each requested configuration and workload against the same immutable release."""

import math
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack
from contextvars import copy_context
from datetime import UTC, datetime
from itertools import product
from pathlib import Path

from prologue.common.io import read_json, write_json
from prologue.host.libraries.release import LibraryRelease
from prologue.host.runtime.docker import DockerImage
from prologue.host.runtime.limits import OperationLimit, Usage, retained_bytes
from prologue.host.runtime.native import NativeEngineRunner, configure_binary
from prologue.host.runtime.workspace import TaskWorkspace, file_lock
from prologue.host.workflow.options import ExplorationOptions, PredictionOptions
from prologue.host.workflow.prediction import PredictionSession, ResidentPrediction
from prologue.host.workflow.report import ExplorationReport
from prologue.host.workflow.targets import ExplorationTarget


class ExplorationTask:
    def __init__(self, args: ExplorationOptions, adapter, framework: str, source):
        stamp = datetime.now(UTC).strftime("%Y%m%dT%H%M%S.%fZ")
        self.root = (args.output or Path("data") / f"{stamp}_exploration").resolve()
        self.release = LibraryRelease(args.libraries)
        self.adapter = adapter
        self.binary = configure_binary(args.binary).absolute()
        self.source = source

        if (
            self.source.keys() != {"framework", "model", "configurations", "workloads"}
            or self.source["framework"] != framework
        ):
            raise ValueError(f"exploration requires a {framework} model, configurations and workloads")
        if self.root.is_relative_to(self.release.root) or self.release.root.is_relative_to(self.root):
            raise ValueError("exploration output and published libraries must be separate")
        if (not math.isfinite(args.timeout) or args.timeout <= 0
                or (args.storage_bytes is not None and args.storage_bytes < (0 if args.deployment else 1))):
            raise ValueError("prediction needs a positive timeout and a valid storage allowance")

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
        }
        self.run_options = PredictionOptions(
            output=self.root,
            binary=self.binary,
            timeout=args.timeout,
            execution_trace=args.details,
            **self.runtime,
        )

    def named(self, key):
        rows = self.source[key]
        if not isinstance(rows, list) or not rows:
            raise ValueError(f"{key} must be a nonempty array")
        names = [row["id"] for row in rows]
        if any(not isinstance(name, str) or not name for name in names) or len(set(names)) != len(names):
            raise ValueError(f"{key} require unique nonempty IDs")
        return rows

    def prepare(self, acquisition):
        directory = self.root / "inputs"
        manifest = directory / "task.json"
        engine = NativeEngineRunner(self.binary, self.run_options.timeout)
        identity = {"input": self.source, "libraries": str(self.release.directory), "release_id": self.release.identity,
                    "images": self.runtime, "binary": engine.sha256, "details": self.run_options.execution_trace}

        if acquisition:
            identity.update(
                libraries=str(self.release.root),
                deployment=acquisition.deployment,
                source_image=acquisition.source_image,
            )
            del identity["release_id"]

        with TaskWorkspace(self.root).initialize(directory.name) as draft:
            if draft is not None:
                inputs = draft / directory.name
                inputs.mkdir()
                write_json(inputs / manifest.name, identity, indent=2)

                return

        if read_json(manifest) != identity:
            raise ValueError("exploration input, release or runtime changed; use a new output directory")

    def explore(self, acquisition):
        for ledger in self.root.glob("targets/*/attempts/*/containers.json"):
            ResidentPrediction.recover(ledger.parent)
        for ledger in self.root.glob("sessions/*/containers.json"):
            ResidentPrediction.recover(ledger.parent)
            ledger.unlink()

        targets = []
        for index, (configuration, workload) in enumerate(product(self.configurations, self.workloads)):
            source = {"model": self.source["model"], "instances": configuration["instances"], "workload": workload}
            target = ExplorationTarget(self.root, index, source, configuration["id"])
            targets.append(target)

        slot_count = min(self.prediction_workers, len(targets))
        with ExitStack() as resources:
            sessions = [resources.enter_context(PredictionSession(
                self.root / "sessions" / str(slot) / "containers.json",
            )) for slot in range(slot_count)]
            workers = resources.enter_context(ThreadPoolExecutor(max_workers=slot_count))
            while True:
                release = self.release
                bases = [ResidentPrediction.basis(target.source, release, self.adapter) if acquisition
                         else release.identity for target in targets]

                def predict_slot(slot: int, session: PredictionSession, release: LibraryRelease,
                                 bases: list[str]) -> list[dict]:
                    return [
                        targets[index].predict(
                            self.adapter, self.run_options, release, self.limit, bases[index], session,
                        )
                        for index in range(slot, len(targets), slot_count)
                    ]

                pending = [workers.submit(copy_context().run, predict_slot, slot, session, release, bases)
                           for slot, session in enumerate(sessions)]
                rows = [{} for _ in targets]
                for slot, future in enumerate(pending):
                    rows[slot::slot_count] = future.result()
                updated = acquisition.advance(rows, self.release) if acquisition else None
                if updated is None:
                    break

                self.release = updated

        usage = (
            acquisition.budget.document()
            if acquisition
            else {**Usage().document(), "retained_bytes": retained_bytes(self.root)}
        )

        return ExplorationReport(
            rows, self.release.directory, usage, acquisition.unresolved_services if acquisition else {}
        )

    def run(self, acquisition=None):
        with file_lock(self.root / ".lock"):
            self.prepare(acquisition)
            if acquisition:
                self.release = acquisition.open()

            result = self.root / "result.json"
            if acquisition or not result.is_file():
                report = self.explore(acquisition)
                (self.root / "summary.md").write_text(report.markdown())
                write_json(result, report.document(), indent=2)

        print(self.root / "summary.md")
        return read_json(result)["status"] == "complete"
