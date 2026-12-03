"""Reference qualification and verification reports."""

from collections import Counter
from collections.abc import Iterable
from enum import StrEnum
from pathlib import Path
from subprocess import CalledProcessError, TimeoutExpired
from typing import Self

from prologue.common.capture import JsonObject as JsonObject
from prologue.common.io import read_json, write_json
from prologue.host.acquisition.recording import PublishedCapture
from prologue.host.libraries.release import BoundTemplates
from prologue.host.workflow.prediction import PredictionProcess
from prologue.integrations.frameworks.sglang.shared.configuration import CaptureInput, ServingInput


class VerificationStatus(StrEnum):
    COMPARED = "compared"
    STRUCTURE_MATCHED = "structure_matched"
    ACTIONS_MATCHED = "actions_matched"
    DIFFERENCES = "differences"
    INCOMPLETE = "incomplete"
    TEMPLATE_GAP = "template_gap"
    COST_GAP = "cost_gap"
    INPUT_MISMATCH = "input_mismatch"
    TRAINING_USED_REFERENCE = "reference_used_for_training"
    TRAINING_ORIGIN_UNVERIFIED = "training_origin_unverified"
    SEAL_MISMATCH = "sealed_prediction_mismatch"
    PREDICTION_FAILED = "prediction_failed"
    PREDICTION_NO_TRACE = "prediction_no_trace"
    MEASURED_LAYOUT_DIFFERENCE = "measured_layout_difference"
    ACTION_LAYOUT_UNAVAILABLE = "action_layout_unavailable"
    TIMING_UNAVAILABLE = "timing_unavailable"
    REFERENCE_REQUIRES_LATENCY_CAPTURE = "reference_requires_latency_capture"
    REFERENCE_REQUIRES_JOINT_EXECUTION = "reference_requires_joint_execution"
    REFERENCE_MISSING_SPECIALIZATION = "reference_missing_specialization_evidence"
    REFERENCE_LOADED_SPECIALIZATIONS = "reference_loaded_specializations"
    REFERENCE_CHANGED_ARRIVALS = "reference_changed_arrivals"
    REFERENCE_REORDERED_SUBMISSIONS = "reference_reordered_submissions"


class FindingLedger:
    def __init__(self, limit: int = 10) -> None:
        self.limit = limit
        self.counts: Counter[str] = Counter()
        self.samples: list[JsonObject] = []

    def add(self, category: str, work: JsonObject, detail: JsonObject) -> None:
        self.counts[category] += 1
        if self.counts[category] <= self.limit:
            self.samples.append({"category": category, "work": work, **detail})

    def examples(self) -> list[JsonObject]:
        return self.samples


class RecordedSubmissions:
    clock = "monotonic_raw_ns"

    @classmethod
    def read(cls, capture: Path, sessions: Iterable[JsonObject]) -> list[Self]:
        return [cls(session, read_json(capture / f"instances/{index}/request-delivery.json")["capture"][0])
                for index, session in enumerate(sessions)]

    def __init__(self, session: JsonObject, delivery: JsonObject) -> None:
        if delivery["clock"] != self.clock:
            raise ValueError("native submissions require the shared RAW clock")
        self.origin_ns: int = delivery["origin_ns"]
        requests = session["content"]["requests"]
        self.requests: dict[str, JsonObject] = {row["id"]: row for row in requests}
        self.aliases: dict[str, str] = dict(zip(session["source_requests"], self.requests, strict=True))
        pairs = [(index, row) for row in delivery["submissions"] for index in row["requests"]]
        if sorted(index for index, _ in pairs) != list(range(len(requests))):
            raise ValueError("native submissions must cover each request once")
        self.by_request: dict[str, JsonObject] = {requests[index]["id"]: row for index, row in pairs}

    def receives(self, records: Iterable[JsonObject]) -> list[JsonObject]:
        rounds = [{"time_ns": row["received_raw_ns"] - self.origin_ns,
                   "requests": [self.aliases[name] for name in row["requests"]]} for row in records if row["requests"]]
        times = [row["time_ns"] for row in rounds]
        received = [name for row in rounds for name in row["requests"]]
        if times != sorted(times) or any(row["time_ns"] < self.by_request[name]["submitted_ns"]
                                         for row in rounds for name in row["requests"]):
            raise ValueError("native receives must follow submission and preserve time order")
        if len(received) != len(self.requests) or set(received) != self.requests.keys():
            raise ValueError("native receives must cover each request once")
        return rounds


class ReferenceRecording(PublishedCapture):
    @staticmethod
    def input_difference(job: JsonObject, target: JsonObject) -> str | None:
        if difference := next((name for name in ("model", "instances", "workload") if job[name] != target[name]), None):
            return difference
        capture = CaptureInput(job)
        order = [row["id"] for row in capture.workload["requests"]]
        return None if capture.submission_groups == [order] else "native submission groups"

    @staticmethod
    def sessions(capture: Path, instances: Iterable[JsonObject]) -> list[JsonObject]:
        return [read_json(capture / f"instances/{index}/session.json") for index, _ in enumerate(instances)]

    @staticmethod
    def session_difference(source: JsonObject, instances: list[JsonObject], sessions: list[JsonObject]) -> str | None:
        target = ServingInput(source)
        if len(instances) != len(target.instances):
            return "instances"
        for observed, session, instance in zip(instances, sessions, target.instances, strict=True):
            captured = dict(session["serving_input"])
            if ((observed["id"], observed["mode"]) != (instance.identity, instance.mode)
                    or captured.pop("configuration") != instance.configuration.values):
                return f"instance:{instance.identity}"
            if session["content"] != target.workload or captured != target.workload:
                return "workload"
        return None

    def training(self, *, templates: BoundTemplates | None = None, costs: Path | None = None) -> JsonObject:
        records = templates.recordings if templates is not None else ()
        shared = [{"template_recording": self.attempt_id}] if self.attempt_id in records else []
        unknown, sources, primitive_sources = [], [], []
        if costs is not None:
            asset = read_json(costs)
            sources, origins, primitive_sources = (asset.get(k, []) for k in
                                                   ("sources", "sample_recordings", "primitive_sources"))
            if (not sources and not primitive_sources) or len(origins) != len(sources):
                unknown.append({"cost_asset": str(costs), "reason": "sample recordings unavailable"})
            for source, recordings in zip(sources, origins, strict=False):
                match recordings:
                    case [*entries] if self.attempt_id in entries:
                        shared.append({"source": source})
                    case [_, *_]:
                        pass
                    case _:
                        unknown.append({"source": source})

            models = [*asset.get("shared_models", {}).values(), *(domain["models"] for domain in asset["domains"])]
            shared.extend({"primitive_recording": self.attempt_id, "source": row.get("source")}
                          for tier in models for model in tier for row in model.get("primitive_training", [])
                          if row.get("provenance", {}).get("native_recording") == self.attempt_id)

        status = (VerificationStatus.TRAINING_USED_REFERENCE if shared else
                  VerificationStatus.TRAINING_ORIGIN_UNVERIFIED if unknown else "separate")
        return {"status": status, "target_attempt": self.attempt_id, "template_recordings": len(records),
                "sample_files": len(sources), "primitive_sources": len(primitive_sources),
                "shared": shared, "unknown": unknown}


def write_result(output: Path, status: VerificationStatus, report: JsonObject,
                 success: set[VerificationStatus]) -> bool:
    write_json(output / "result.json", {**report, "status": status}, indent=2, replace=False)
    return status in success


def run_prediction(process: PredictionProcess, report: JsonObject) -> VerificationStatus | None:
    try:
        if process.run():
            return None
    except (RuntimeError, TimeoutError, TimeoutExpired, CalledProcessError) as error:
        report["prediction_error"] = str(error)

    if gap := process.gap():
        status, evidence = gap
        report["evidence"] = str(evidence)
        return VerificationStatus(status)
    return VerificationStatus.PREDICTION_FAILED
