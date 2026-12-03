"""Host contracts for native worker domains, placement, recording and local acquisition."""

from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path
from typing import Self

from prologue.common.capture import JsonObject
from prologue.common.catalog import load_catalog_document
from prologue.common.io import read_json
from prologue.host.acquisition.capture import NativeAttempt
from prologue.host.acquisition.options import LocalAcquisitionOptions, QualificationOptions
from prologue.host.acquisition.recording import PublishedCapture, SessionCapture
from prologue.host.acquisition.rules import AcquisitionContext, EvidenceGap, missing_root
from prologue.host.libraries.release import asset_path
from prologue.host.runtime.docker import DockerImage, ModelingProcess
from prologue.host.runtime.limits import OperationLimit
from prologue.integrations.frameworks.sglang.abi.symbols import SGLANG_REVISION
from prologue.integrations.frameworks.sglang.observation.primitive_probes import (
    PrimitiveProbePlan as PrimitiveProbePlan,
)
from prologue.integrations.frameworks.sglang.observation.primitives import (
    AttentionMember,
    ObservationMode,
    PagedAttentionProbePoint,
)
from prologue.integrations.frameworks.sglang.shared.configuration import (
    CaptureInput,
    WorkerRoles,
)
from prologue.integrations.platforms.ascend.host.deployment import AscendDeployment
from prologue.integrations.platforms.ascend.spec import ASCEND

__all__ = [
    "AttentionMember", "LocalCut", "LocalRule", "ObservationMode", "PagedAttentionProbePoint",
    "PrimitiveProbePlan", "SGLangPlacement", "WorkerDomain", "batch_cost_axes", "is_physical_primitive",
    "runtime_identity", "scheduler_batch_rule",
]


def is_physical_primitive(query: JsonObject) -> bool:
    primitive = query.get("primitive", query.get("failure", {}).get("primitive"))
    return (
        primitive is not None
        and primitive not in {"host_interval", "config_residual"}
        and primitive in load_catalog_document()["primitives"]
    )


def batch_cost_axes(members: Sequence[JsonObject]) -> dict[str, int]:
    query = [member["new_tokens"] for member in members]
    context = [member["context_tokens"] for member in members]
    return {
        "batch.members": len(members),
        "batch.query_tokens": sum(query),
        "batch.context_tokens": sum(context),
        "batch.max_context_tokens": max(context, default=0),
        "batch.max_query_tokens": max(query, default=0),
        "batch.attention_pairs": sum(q * (2 * c + q + 1) // 2 for q, c in zip(query, context, strict=True)),
    }


class WorkerDomain(WorkerRoles):
    """Identify the serving structure and verify the worker environment used by native control."""

    @staticmethod
    def execution_domain(environment: JsonObject, state: tuple[str, ...] = ("initial_state", "closure")) -> JsonObject:
        domain = {k: v for k, v in environment.items() if k != "device_index" and k not in state}
        domain["parallel"] = {k: v for k, v in environment["parallel"].items() if k != "rank"}
        return domain

    @classmethod
    def role_plan(cls, domain: JsonObject) -> JsonObject:
        return {key: value for key, value in domain.items() if key not in cls.role_fields}

    @staticmethod
    def native_domain(domain: JsonObject) -> bool:
        return domain.get("framework") == "sglang" and ASCEND.runtime_domain_key in domain

    @classmethod
    def dense_worker(cls, domain: JsonObject) -> bool:
        return (cls.native_domain(domain) and not domain["expert_layers"]
                and domain["implementation"]["disaggregation_mode"] == "null"
                and domain["parallel"]["logical_pp"] == domain["parallel"]["logical_ep"] == 1)

    @staticmethod
    def image_revision(image: JsonObject) -> str:
        revision = (image["Config"]["Labels"] or {}).get("org.prologue.sglang.revision")
        if revision != SGLANG_REVISION:
            raise ValueError("selected framework ABI and native image revision differ")
        return revision

    @staticmethod
    def observed(libraries: Sequence[JsonObject]) -> JsonObject:
        result: JsonObject = {"instances": {}}
        for library in libraries:
            domain = library["domain"]

            implementation, parallel = domain["implementation"], domain["parallel"]
            model = {"path": implementation["model"]["_name_or_path"],
                     "dtype": implementation["dtype"].removeprefix("torch.")}
            result.setdefault("model", model)

            structure = {name: parallel["logical_" + name] for name in ("tp", "pp", "ep")}
            structure |= {k: implementation[k] for k in ("attention_backend", "page_size")}
            structure |= {"prefix_cache": not implementation["cache"]["disabled"], **implementation["scheduling"]}
            mode = implementation["disaggregation_mode"]

            result["instances"].setdefault(mode, structure)

        return result


class SGLangPlacement:
    image_revision = staticmethod(WorkerDomain.image_revision)

    @staticmethod
    def platform_runtime() -> type[AscendDeployment]:
        return AscendDeployment

    def __init__(self, job: JsonObject, deployment: JsonObject) -> None:
        self.job = job
        self.serving = CaptureInput(job)
        self.platform = self.placement(deployment)
        self.local_shards = self.platform.single_device and self.serving.worker_count > 1

    def placement(self, deployment: JsonObject) -> AscendDeployment:
        return AscendDeployment(deployment, self.serving.worker_count, len(self.serving.instances) > 1)

    def worker_options(self, *, reference: bool) -> list[str]:
        if self.local_shards and reference:
            raise ValueError("an independent multi-worker timing reference requires the physical target topology")
        return ["--local-shards"] if self.local_shards else []

    @staticmethod
    def model_mount(model: Path | str, output: Path) -> list[str]:
        path = Path(model).resolve(strict=True)
        if output.resolve().is_relative_to(path):
            raise ValueError("capture output must be outside the native model directory")
        return ["--mount", f"type=bind,src={path},dst={Path(model).absolute()},readonly"]

    @staticmethod
    def check_local_placement(query: JsonObject, deployment: JsonObject) -> None:
        platform = AscendDeployment(deployment, 1, False)
        operand = query.get("features", {}).get("transport") if query.get("work") == "collective" else None
        if operand and len(operand["required"]) > 1 and (
            platform.single_device or max(operand["required"]) >= len(deployment["physical_devices"])
        ):
            raise EvidenceGap("missing_physical_peers", required_ranks=operand["required"],
                              physical_devices=deployment["physical_devices"])
        if is_physical_primitive(query):
            return

        ranks = sorted(map(int, query.get("domain", {}).get("worker_roles", {})))
        if query.get("action") == "initialize_workers":
            ranks = [r for i in query["instances"] for r in range(i["rank_begin"], i["rank_end"])]
        if ranks and not platform.single_device and max(ranks) >= len(deployment["physical_devices"]):
            raise EvidenceGap("missing_physical_workers", required_ranks=ranks,
                              physical_devices=deployment["physical_devices"])


@dataclass(frozen=True, slots=True)
class LocalCut:
    """Inputs for one native probe. The rule chooses its operands and the device owns its timing."""

    job: JsonObject
    cards: list[int]
    revision: str | None
    model: str | None = None
    evidence: JsonObject | None = None
    worker: str | None = None
    host_timing: bool = False

    @classmethod
    def workers(cls, job: JsonObject, deployment: JsonObject, tp: int, *, domain: JsonObject | None = None) -> Self:
        if not AscendDeployment.is_single_device(deployment) and tp > len(deployment["physical_devices"]):
            raise EvidenceGap("missing_physical_workers", required_ranks=list(range(tp)),
                              physical_devices=deployment["physical_devices"])
        placement = AscendDeployment(deployment, tp, False)
        if tp > 1:
            job["single_device"] = placement.single_device
            if domain is not None:
                job["batch"]["rank"] = WorkerDomain.rank(domain)
        revision = domain["implementation"]["framework_revision"] if domain is not None else None
        return cls(job, placement.devices, revision, job["model"]["path"])


class LocalRule:
    worker = "--local-worker"
    runtime_trace = True
    conditions = None

    priority = 0

    def __init__(self, context: AcquisitionContext) -> None:
        self.context = context

    @property
    def arguments(self) -> LocalAcquisitionOptions | QualificationOptions:
        return self.context.options

    @staticmethod
    def session_key(query: JsonObject, deployment: JsonObject) -> object:
        return query

    @classmethod
    def common_session(cls, queries: Sequence[JsonObject], deployment: JsonObject) -> object:
        identity = cls.session_key(queries[0], deployment)
        if cls.conditions and any(cls.session_key(q, deployment) != identity for q in queries[1:]):
            raise EvidenceGap("different_sessions_required", conditions=list(cls.conditions))
        return identity

    @staticmethod
    def missing_action(query: JsonObject, action: str) -> bool:
        return query.get("action") == action and missing_root(query) and WorkerDomain.native_domain(query["domain"])

    def prepare(
        self, queries: list[JsonObject], deployment: JsonObject,
        arguments: LocalAcquisitionOptions, limit: OperationLimit,
    ) -> NativeAttempt:
        session = self.common_session(queries, deployment)
        cut = self.cut(queries, session, deployment, arguments)
        selection = {**deployment, "physical_devices": cut.cards}
        platform = AscendDeployment(selection, len(cut.cards), False)
        image = DockerImage.inspect(arguments.source_image)
        revision = WorkerDomain.image_revision(image)

        if cut.revision is not None and revision != cut.revision:
            raise EvidenceGap("framework_revision_mismatch", required=cut.revision, image=image["Id"])
        inputs = {"job": cut.job, "deployment": deployment, "physical_devices": platform.devices,
                  "image": image["Id"], "framework_revision": revision, **(cut.evidence or {})}
        mounts = SGLangPlacement.model_mount(cut.model, arguments.output) if cut.model is not None else []
        options = platform.options(latency_only=not self.runtime_trace, host_timing=cut.host_timing)

        return NativeAttempt(arguments, inputs, options, [cut.worker or self.worker], mounts,
                             AscendDeployment, limit)

    @staticmethod
    def asset(
        name: str, product: JsonObject, answers: list[JsonObject],
    ) -> tuple[dict[str, JsonObject], list[JsonObject]]:
        return ({name: product} if any(a["status"] == "qualified" for a in answers) else {}), answers

    @staticmethod
    def recording_part(recording: PublishedCapture | SessionCapture, key: str) -> JsonObject:
        return read_json(asset_path(recording.source, recording.manifest[key]))

    @staticmethod
    def physical_card(domain: JsonObject, deployment: JsonObject) -> int:
        ranks = sorted(map(int, domain["worker_roles"]))
        workers = ranks[-1] + 1
        if not AscendDeployment.is_single_device(deployment) and workers > len(deployment["physical_devices"]):
            raise EvidenceGap("missing_physical_workers", required_ranks=ranks,
                              physical_devices=deployment["physical_devices"])
        placement = AscendDeployment(deployment, workers, False)
        return placement.card(WorkerDomain.rank(domain))

    def binary(self) -> Path:
        if self.arguments.binary is None:
            raise EvidenceGap(self.compiler_gap, required="--binary")
        return self.arguments.binary.resolve(strict=True)

    def compiler(self, seconds: float | None) -> ModelingProcess:
        options = self.arguments
        return ModelingProcess(self.binary(), options.modeling_image,
                               options.timeout if seconds is None else min(options.timeout, seconds))


scheduler_batch_rule = "sglang.ascend.scheduler_batch"


def runtime_identity(domain: JsonObject) -> JsonObject:
    return {key: domain[key] for key in ("device", "torch", ASCEND.runtime_domain_key)}
