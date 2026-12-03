"""Score independently modeled predictions against native serving latency."""

import json
from collections.abc import Callable
from dataclasses import dataclass
from hashlib import sha256
from pathlib import Path
from statistics import mean
from typing import TYPE_CHECKING, TypeAlias

from prologue.common.io import content_id, read_json
from prologue.common.observation import CapturedWorkers
from prologue.host.libraries.release import LibraryRelease, TemplateCatalog
from prologue.host.runtime.workspace import file_digest
from prologue.host.workflow.latency import RequestLatency, percentile95
from prologue.host.workflow.options import PredictionOptions
from prologue.host.workflow.prediction import PredictionProcess

from .common import (
    JsonObject,
    RecordedSubmissions,
    ReferenceRecording,
    VerificationStatus,
    run_prediction,
    write_result,
)

if TYPE_CHECKING:
    from prologue.integrations.frameworks.sglang.acquisition.target import SGLangTask


PredictionAdapter: TypeAlias = Callable[[JsonObject, TemplateCatalog], "SGLangTask"]


@dataclass(frozen=True, slots=True)
class SealedPrediction:
    result_path: Path
    document: JsonObject


class PredictionSeal:
    @staticmethod
    def inputs(source: Path, deployment: JsonObject, release: LibraryRelease) -> JsonObject:
        if release.identity is None:
            raise ValueError("sealing requires a published library release")
        assets = {str(path.relative_to(release.directory)): file_digest(path)
                  for path in release.directory.rglob("*") if path.is_file()}
        return {"input_sha256": file_digest(source), "deployment_sha256": content_id(deployment),
                "release_id": release.identity, "release_sha256": content_id(assets)}

    @classmethod
    def create(cls, source: Path, deployment: JsonObject, release: LibraryRelease, result: Path) -> JsonObject:
        result = result.resolve(strict=True)
        return cls.inputs(source, deployment, release) | {"result": str(result), "result_sha256": file_digest(result)}

    @classmethod
    def read(cls, path: Path, source: Path, deployment: JsonObject, release: LibraryRelease) -> SealedPrediction:
        seal = read_json(path)
        expected = cls.inputs(source, deployment, release)
        if any(seal.get(field) != value for field, value in expected.items()):
            raise ValueError("sealed prediction input, deployment or library release differs")
        result = Path(seal["result"]).resolve(strict=True)
        data = result.read_bytes()
        if sha256(data).hexdigest() != seal["result_sha256"]:
            raise ValueError("sealed prediction result digest differs")
        document = json.loads(data)
        if document["duration_basis"] != "independent_service_costs":
            raise ValueError("sealed prediction requires independently modeled service costs")
        return SealedPrediction(result, document)


class NativeLatencyMetrics:
    def __init__(self, source: Path, instances: list[JsonObject], sessions: list[JsonObject]) -> None:
        deliveries = RecordedSubmissions.read(source, sessions)
        measured = [read_json(source / row["latency"]) for row in instances]
        roles = {row["mode"]: i for i, row in enumerate(instances)}
        ingress, emitter = (roles["null"], roles["null"]) if "null" in roles else (roles["prefill"], roles["decode"])
        self.intake, self.output = deliveries[ingress], deliveries[emitter]
        self.received, self.published = ({row["id"]: row for row in measured[index]["requests"]}
                                         for index in (ingress, emitter))
        loads = [row.get("specialization_loads") for row in measured]
        self.specializations = None if None in loads else [item for group in loads for item in group]

    def report(self) -> JsonObject:
        origin = self.intake.origin_ns
        requests = []
        for identity in self.intake.requests:
            published, delivery = self.published[identity], self.intake.by_request[identity]
            count, submitted = published["output_tokens"], delivery["submitted_ns"]
            if count != self.intake.requests[identity]["output_tokens"]:
                raise ValueError(f"native request {identity} has incomplete output")
            arrival = self.received[identity]["ingress_raw_ns"] - origin
            first, last = (published[f"{side}_publication_raw_ns"] - origin for side in ("first", "last"))
            row = {"id": identity, "output_tokens": count, "declared_ns": delivery["scheduled_ns"],
                   "submitted_ns": submitted, "ingress_ns": arrival, "last_publication_ns": last,
                   "ttft_ns": first - submitted, "scheduler_ttft_ns": first - arrival,
                   "tpot_ns": (last - first) / (count - 1) if count > 1 else None}
            if self.intake is not self.output:
                row["decode_submitted_ns"] = self.output.by_request[identity]["submitted_ns"]
            requests.append(row)

        total = sum(row["output_tokens"] for row in requests)
        elapsed = max(row["last_publication_ns"] for row in requests)
        return {"output_tokens": total, "tokens_per_second": total * 1e9 / elapsed if elapsed else None,
                "p95_ttft_ns": percentile95(row["ttft_ns"] for row in requests),
                "requests": requests, "specialization_loads": self.specializations}


def compare_request_metrics(reference: JsonObject, predicted: JsonObject) -> JsonObject:
    actual = {row["id"]: row for row in reference["requests"]}
    estimates = {row["id"]: row for row in predicted["requests"]}
    if actual.keys() != estimates.keys():
        raise ValueError("latency metrics require the same request identities")
    differences: dict[str, JsonObject] = {identity: {"id": identity} for identity in actual}
    accuracy = {}
    for metric in ("ttft_ns", "tpot_ns"):
        errors = []
        zero = missing = 0
        for identity, row in actual.items():
            observed, estimate = row[metric], estimates[identity][metric]
            if observed is None:
                missing += 1
                differences[identity][metric] = None
                continue
            delta = differences[identity][metric] = estimate - observed
            if observed:
                errors.append(abs(delta) / observed)
            else:
                zero += 1
        accuracy[metric] = {"mape_percent": mean(errors) * 100 if errors else None, "requests": len(errors),
                            "total_requests": len(actual), "not_applicable": missing, "zero_denominators": zero}

    observed_rate, predicted_rate = reference["tokens_per_second"], predicted["tokens_per_second"]
    rate_delta = None if observed_rate is None or predicted_rate is None else predicted_rate - observed_rate
    return {"accuracy": accuracy, "delta_from_baseline": {
        "requests": list(differences.values()), "p95_ttft_ns": predicted["p95_ttft_ns"] - reference["p95_ttft_ns"],
        "tokens_per_second": rate_delta,
    }}


class AutonomousVerification:
    def __init__(self, capture: Path, source: JsonObject, release: LibraryRelease, adapter: PredictionAdapter) -> None:
        self.recording = ReferenceRecording(capture)
        self.source, self.release, self.adapter = source, release, adapter

    def qualify_reference(self, report: JsonObject) -> VerificationStatus | None:
        recording = self.recording
        recorded, instances = recording.inputs, recording.manifest["instances"]
        timed = ("host_timing", "batch_timing", "performance_timing", "service_reference")
        if (not recorded.get("latency_only") or any(recorded.get(flag) for flag in timed)
                or "attention_sites" in recorded["job"] or not all("latency" in instance for instance in instances)):
            return VerificationStatus.REFERENCE_REQUIRES_LATENCY_CAPTURE
        if not CapturedWorkers(instances).joint_execution:
            return VerificationStatus.REFERENCE_REQUIRES_JOINT_EXECUTION

        sessions = recording.sessions(recording.source, instances)
        difference = (recording.input_difference(recorded["job"], self.source)
                      or recording.session_difference(self.source, instances, sessions))
        if difference:
            report["input_difference"] = difference
            return VerificationStatus.INPUT_MISMATCH

        native = report["native"] = NativeLatencyMetrics(recording.source, instances, sessions).report()
        loads = native["specialization_loads"]
        if loads != []:
            return (VerificationStatus.REFERENCE_MISSING_SPECIALIZATION if loads is None
                    else VerificationStatus.REFERENCE_LOADED_SPECIALIZATIONS)
        rows = native["requests"]
        expected = {row["id"]: row["arrival_ns"] for row in self.source["workload"]["requests"]}
        if expected != {row["id"]: row["declared_ns"] for row in rows}:
            return VerificationStatus.REFERENCE_CHANGED_ARRIVALS

        fields = {"submitted_ns", "decode_submitted_ns"} & rows[0].keys()
        order = sorted(rows, key=lambda row: row["declared_ns"])
        if any(order != sorted(rows, key=lambda row: row[field]) for field in fields):
            return VerificationStatus.REFERENCE_REORDERED_SUBMISSIONS
        return None

    def run(self, output: Path, input_path: Path, *, options: PredictionOptions | None = None,
            seal: Path | None = None) -> bool:
        output.mkdir(parents=True)
        report: JsonObject = {"input": str(input_path), "native_task": str(self.recording.directory),
                              "libraries": str(self.release.directory)}

        def finish(status: VerificationStatus) -> bool:
            return write_result(output, status, report, {VerificationStatus.COMPARED})

        process = None if options is None else PredictionProcess(options, self.release, self.source, self.adapter)
        task = self.adapter(self.source, self.release.templates) if process is None else process.task
        if task.binding is None:
            report["gap"] = task.missing_workers()
            return finish(VerificationStatus.TEMPLATE_GAP)
        training = report["training"] = self.recording.training(templates=task.binding, costs=self.release.costs)
        if training["status"] != "separate":
            return finish(training["status"])

        if seal is not None:
            try:
                sealed = PredictionSeal.read(seal, input_path, self.recording.inputs["deployment"], self.release)
            except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
                report["error"] = str(error)
                return finish(VerificationStatus.SEAL_MISMATCH)
            path, document = sealed.result_path, sealed.document
            report["prediction_seal"] = str(seal)
        else:
            assert process is not None
            if status := run_prediction(process, report):
                return finish(status)
            path = process.arguments.output / "result.json"
            document = read_json(path)

        reference = self.qualify_reference(report)
        report["reference_status"] = reference or "qualified"
        if reference is not None:
            return finish(reference)

        predicted = RequestLatency.predicted(document, self.source["workload"]["requests"]).report()
        accuracy = compare_request_metrics(report["native"], predicted)
        report["prediction"] = {"result": str(path), **predicted, **accuracy}
        if "extrapolation" in document:
            extrap = document["extrapolation"]
            report["prediction"]["extrapolation"] = {
                **{name: extrap[name] for name in ("work_queries", "step_evaluations", "max_extrapolation_ratio")},
                "extrapolated_axes": len(extrap["axes"]),
            }
        return finish(VerificationStatus.COMPARED)
