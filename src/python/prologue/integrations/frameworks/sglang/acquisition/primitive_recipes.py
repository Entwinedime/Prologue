"""Plan independent calibration for the shared physical primitive library."""

from typing import Any

from prologue.common.capture import JsonObject
from prologue.common.io import read_json
from prologue.host.acquisition.recording import PublishedCapture, SessionCapture
from prologue.host.acquisition.rules import EvidenceGap
from prologue.host.libraries.release import asset_path
from prologue.integrations.frameworks.sglang.observation.primitive_probes import (
    PEER_PRIMITIVES,
    PrimitiveProbePlan,
)
from prologue.integrations.platforms.ascend.host.deployment import AscendDeployment

from .contracts import LocalCut, LocalRule, SGLangPlacement


class LocalPrimitive(LocalRule):
    name = "sglang.ascend.primitive_probe"
    worker = "--primitive-probe"
    priority = 10
    runtime_trace = False
    conditions = ("physical_participants", "hardware")

    @staticmethod
    def matches(query: JsonObject) -> bool:
        primitive = query.get("primitive")
        return primitive is not None and primitive not in {"host_interval", "config_residual"}

    @staticmethod
    def point(query: JsonObject) -> PrimitiveProbePlan:
        try:
            return PrimitiveProbePlan.read({
                key: query[key] for key in ("primitive", "partition", "geometry", "repeats", "split") if key in query
            })
        except (KeyError, TypeError, ValueError) as error:
            raise EvidenceGap("unbound_primitive_geometry", detail=str(error)) from error

    @classmethod
    def session_key(cls, query: JsonObject, deployment: JsonObject) -> tuple[tuple[int, ...], str]:
        plan = cls.point(query)
        ranks = tuple(query.get("ranks", range(plan.peers)))
        if plan.primitive in PEER_PRIMITIVES:
            if len(ranks) != plan.peers:
                raise EvidenceGap("unbound_physical_peers", required=plan.peers)
            SGLangPlacement.check_local_placement({
                "work": "collective", "features": {"transport": {"required": list(ranks)}}, "domain": {},
            }, deployment)
        platform = AscendDeployment(deployment, max(ranks, default=0) + 1, False)
        return tuple(platform.card(rank) for rank in ranks), str(plan.partition["hardware"])

    def cut(
        self, queries: list[JsonObject], session: tuple[tuple[int, ...], str],
        deployment: JsonObject, arguments: Any,
    ) -> LocalCut:
        cards, _ = session
        plans = [self.point(query).document() for query in queries]
        return LocalCut({"points": plans, "physical_workers": len(cards)}, list(cards), None)

    def qualify(
        self, queries: list[JsonObject], recording: PublishedCapture | SessionCapture, timeout: float | None = None,
    ) -> tuple[dict[str, JsonObject], list[JsonObject]]:
        name = "primitive-samples.json"
        product = read_json(asset_path(recording.source, recording.manifest["primitive_samples"]))
        return self.asset(name, product, [{"status": "qualified", "asset": name} for _ in queries])


rules = (LocalPrimitive,)
