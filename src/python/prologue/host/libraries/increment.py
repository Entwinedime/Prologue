"""Qualify one local recording for persistent structure or service-cost publication."""

from collections import defaultdict
from collections.abc import Mapping
from contextlib import nullcontext
from dataclasses import dataclass
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Annotated, Any, Literal, Protocol

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.common.io import DigestDomain, content_id, read_json, write_json
from prologue.common.schema import Discriminator, JsonValue, NonEmptyStr, NonNegInt, Sha256Hex, parse_as
from prologue.host.libraries.release import asset_path
from prologue.host.libraries.templates import TemplatePublication
from prologue.host.performance.fitting import FittedCosts
from prologue.host.performance.requirements import CostRequirements, MeasuredWork


@dataclass(frozen=True, slots=True, kw_only=True)
class _QualifiedAnswer:
    status: Literal["qualified"]
    asset: NonEmptyStr
    support: tuple[NonEmptyStr, ...] = ()
    observations: NonNegInt | None = None
    rank: NonNegInt | None = None


def _untriggered_detail(value: JsonValue) -> bool:
    return isinstance(value, (str, Mapping)) and bool(value)


@dataclass(frozen=True, slots=True, kw_only=True)
class _UntriggeredAnswer:
    status: Literal["untriggered"]
    detail: Annotated[JsonValue, _untriggered_detail] = None
    missing: NonEmptyStr | None = None
    selection: Mapping[str, JsonValue] | None = None


_Answer = Annotated[_QualifiedAnswer | _UntriggeredAnswer, Discriminator("status")]


@dataclass(frozen=True, slots=True, kw_only=True)
class _ReceiptAnswers:
    queries: tuple[Sha256Hex, ...]
    answers: tuple[_Answer, ...]
    rule: NonEmptyStr
    assets: Mapping[NonEmptyStr, Sha256Hex] | None = None


@dataclass(frozen=True, slots=True, kw_only=True)
class _EvidenceContribution:
    queries: frozenset[Sha256Hex] = frozenset()
    supports: frozenset[Sha256Hex] = frozenset()

    def join(self, other: "_EvidenceContribution") -> "_EvidenceContribution":
        return _EvidenceContribution(queries=self.queries | other.queries, supports=self.supports | other.supports)


@dataclass(frozen=True, slots=True, kw_only=True)
class _PublicationProduct:
    native_recordings: tuple[NonEmptyStr, ...]
    acquisition_rule: NonEmptyStr


def _answers(receipt: _ReceiptAnswers) -> dict[str, tuple[int, _Answer]]:
    if len(receipt.queries) != len(receipt.answers):
        raise ContractError(ErrorCode.INVALID_VALUE, "local rule must answer each original query", "/answers")
    acquired = {}
    for index, (key, answer) in enumerate(zip(receipt.queries, receipt.answers, strict=True)):
        if key in acquired:
            raise ContractError(ErrorCode.CONFLICT, "duplicate query digest", f"/queries/{index}")
        if isinstance(answer, _UntriggeredAnswer):
            evidence = sum(value is not None for value in (answer.detail, answer.missing, answer.selection))
            if evidence != 1:
                raise ContractError(ErrorCode.INVALID_VALUE, "expected one untriggered reason", f"/answers/{index}")
            if answer.selection is not None:
                parse_as(NonEmptyStr, answer.selection.get("status"), f"/answers/{index}/selection/status")
        acquired[key] = index, answer
    return acquired


class NativeRecording(Protocol):
    """The publication boundary carries the selected source and its associated capture metadata."""

    directory: Path
    session: Path
    attempt_id: str
    inputs: dict
    source: Path
    manifest: dict

    receipt: dict


class EvidenceQualifier(Protocol):
    def requalify(self, recording: NativeRecording, queries: list[dict]) -> tuple[dict, list[dict]]: ...
    def template_resources(self, facts: dict) -> list[dict]: ...


class LocalLibraryIncrement:
    """Compile and fit only the assets attributable to this qualified local session, then publish their release
    together.
    """

    def __init__(
        self,
        recording: NativeRecording,
        queries: list[dict],
        qualifier: EvidenceQualifier,
        model: Any,
        cost_source: Any,
        *,
        measured: dict | None = None,
    ) -> None:
        self.recording = recording
        self.session = recording.session
        self.receipt = receipt = parse_as(_ReceiptAnswers, recording.receipt, allow_extra=True)
        if receipt.assets is None and "assets" in recording.receipt:
            raise ContractError(ErrorCode.INVALID_VALUE, "expected asset digest table", "/assets")
        self.qualifier, self.model, self.cost_source = qualifier, model, cost_source
        self.measured = measured
        acquired = _answers(receipt)

        self.direct: list[tuple[dict, _QualifiedAnswer]] = []
        self.derived = set()
        self.questions = defaultdict(dict)
        self.support = defaultdict(set)

        for query in queries:
            key = content_id(DigestDomain.WORK, query)
            if key in acquired:
                ordinal, answer = acquired[key]
                if not isinstance(answer, _QualifiedAnswer):
                    raise ContractError(ErrorCode.INVALID_VALUE, "query did not qualify", f"/answers/{ordinal}/status")
                name = answer.asset
                self.direct.append((query, answer))
                for related in answer.support:
                    self.support[related].add(key)
            elif "work" in query:
                name = cost_source.product(recording, query)
                if name is None:
                    raise ValueError("the local recording has no measurement for this work or its required peers")

                self.derived.add(name)
            else:
                raise ValueError(f"structure query {key} does not belong to this native session")

            self.questions[name][key] = query

        if not self.questions:
            raise ValueError("local publication requires an original query")

        self.identities = {
            name: content_id(DigestDomain.BUILD_STEP, [recording.attempt_id, name])
            for name in self.questions.keys() | self.support.keys()
        }

    def applied(self, receipts: Mapping[str, object]) -> bool:
        for name, identity in self.identities.items():
            if identity not in receipts:
                return False
            prior = parse_as(_EvidenceContribution, receipts[identity], "/" + identity, allow_extra=True)
            questions = self.questions.get(name, {}).keys()
            if not (questions <= prior.queries and self.support.get(name, set()) <= prior.supports):
                return False
        return True

    def products(self, scratch: Path) -> dict[str, dict]:
        products = {}
        if self.direct:
            if self.receipt.assets is not None:
                for name in sorted(self.identities.keys() - self.derived):
                    product = read_json(asset_path(self.session, name))
                    if content_id(DigestDomain.BUILD_STEP, product) != self.receipt.assets.get(name):
                        raise ValueError(f"local product changed after qualification: {name}")

                    products[name] = product
            else:

                # Receipts without product digests can be qualified again from the owning native recording.
                products, answers = self.qualifier.requalify(self.recording, [query for query, _ in self.direct])
                parsed = parse_as(tuple[_Answer, ...], answers, "/answers")
                if len(parsed) != len(self.direct):
                    raise ValueError("original query failed native requalification")
                for answer, (_, recorded) in zip(parsed, self.direct, strict=True):
                    if not isinstance(answer, _QualifiedAnswer):
                        raise ValueError("original query failed native requalification")
                    if answer.asset != recorded.asset or set(answer.support) != set(recorded.support):
                        raise ValueError("native products differ from the qualified query receipts")

        for name in self.derived:
            queries = list(self.questions[name].values())
            products[name] = self.measured if self.measured is not None else self.cost_source.extract(
                self.session, self.recording, queries, self.model, scratch)

        if products.keys() != self.identities.keys():
            raise ValueError("native products differ from the qualified query receipts")
        return products

    def apply(self, candidate: Path, receipts: dict[str, dict]) -> None:
        with TemporaryDirectory(dir=candidate) as temporary:
            scratch = Path(temporary)
            products = self.products(scratch)
            structure, costs = {}, {}

            for name, product in products.items():
                source = parse_as(_PublicationProduct, product, allow_extra=True)
                if (
                    self.recording.attempt_id not in source.native_recordings
                    or source.acquisition_rule != self.receipt.rule
                ):
                    raise ValueError("local product belongs to a different native measurement")

                destination = costs if "samples" in product else structure
                destination[name] = product

            if structure:
                native = self.recording
                update = TemplatePublication(candidate / "templates", scratch, self.model, native.attempt_id,
                                             native.inputs["deployment"], self.qualifier.template_resources)

                for name, facts in structure.items():
                    update.observe(self.identities[name], facts, self.questions[name].values())
                update.publish()

            if costs:
                self.costs(candidate / "performance", scratch, receipts, costs)

            for name, product in products.items():
                identity = self.identities[name]
                prior = parse_as(_EvidenceContribution, receipts.get(identity, {}), "/" + identity, allow_extra=True)
                contribution = prior.join(_EvidenceContribution(
                    queries=frozenset(self.questions[name]), supports=frozenset(self.support.get(name, ())),
                ))
                receipts[identity] = {
                    "product": name,
                    "queries": sorted(contribution.queries),
                    "recordings": product["native_recordings"],
                    "rule": self.receipt.rule,
                    "deployment": self.recording.inputs["deployment"],
                    "physical_devices": self.recording.inputs["physical_devices"],
                    "image": self.recording.inputs["image"],
                }

                if contribution.supports:
                    receipts[identity]["supports"] = sorted(contribution.supports)

    def costs(self, directory: Path, scratch: Path, receipts: Mapping[str, dict], products: Mapping[str, dict]) -> None:
        previous = read_json(directory / "costs.json")
        sources = dict.fromkeys(previous["sources"])
        measured_tables = {
            content_id(DigestDomain.BUILD_STEP, read_json(directory / path))
            for path, origins in zip(sources, previous["sample_recordings"], strict=True)
            if self.recording.attempt_id in origins
        }
        demand = CostRequirements()

        for name, product in products.items():
            identity = self.identities[name]

            # Native work binds its exact interval. A peer profile binds a measured physical operand across graph forms.
            queries = self.questions[name].values()
            if name in self.derived and MeasuredWork(product).uncovered(queries, self.model, scratch):
                if "transport_profile" in product:
                    raise ValueError("the physical calibration does not cover the requested collective operand")
                raise ValueError("the native measurement does not contain the requested work and features")

            for query in queries:
                demand.gap(identity, query)

            # One physical measurement can answer an original query and later requests for the same worker.
            digest = content_id(DigestDomain.BUILD_STEP, product)
            if identity not in receipts and digest not in measured_tables:
                path = f"samples/{digest}.json"
                write_json(directory / path, product, replace=False)
                sources[path] = None
                measured_tables.add(digest)

        # Source indices stay stable across releases, including any qualified cross-role donor references.
        fitted = previous
        if len(sources) != len(previous["sources"]):
            fitted = FittedCosts({path: read_json(directory / path) for path in sources}, previous["reused"]).document()
        covered = demand.query(self.model, fitted["domains"], scratch, nullcontext, None)

        for status, _ in covered.values():
            if status != "covered":
                raise ValueError(f"fitted publication cannot answer original cost query: {status}")
        if fitted is not previous:
            write_json(directory / "costs.json", fitted)
