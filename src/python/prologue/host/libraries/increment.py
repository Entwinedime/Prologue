"""Qualify one local recording for persistent structure or service-cost publication."""

from collections import defaultdict
from collections.abc import Iterable, Sequence
from pathlib import Path
from tempfile import TemporaryDirectory
from typing import Protocol

from prologue.common.io import content_id, read_json, write_json
from prologue.host.libraries.release import asset_path
from prologue.host.libraries.templates import TemplatePublication
from prologue.host.performance.catalog import load_catalog
from prologue.host.performance.fitting import load_primitive_records, merge_fitted_costs
from prologue.host.performance.requirements import MeasuredWork, ModelRunner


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
    def template_resources(self, facts: dict) -> list[dict]: ...


class ResidualMeasurements(Protocol):
    def product(self, recording: NativeRecording, query: dict) -> str | None: ...
    def extract(
        self,
        session: Path,
        recording: NativeRecording,
        queries: Sequence[dict],
        model: ModelRunner,
        scratch: Path,
    ) -> dict: ...


class LocalLibraryIncrement:
    """Compile and fit only the assets attributable to this qualified local session, then publish their release
    together.
    """

    def __init__(
        self,
        recording: NativeRecording,
        queries: Iterable[dict],
        qualifier: EvidenceQualifier,
        model: ModelRunner,
        cost_source: ResidualMeasurements,
        *,
        measured: dict | None = None,
    ) -> None:
        self.recording = recording
        self.session = recording.session
        self.receipt = receipt = recording.receipt
        self.qualifier, self.model, self.cost_source = qualifier, model, cost_source
        self.measured = measured
        acquired = dict(zip(receipt["queries"], receipt["answers"], strict=True))

        self.derived = set()
        self.questions = defaultdict(dict)
        self.support = defaultdict(set)

        for query in queries:
            key = content_id(query)
            if key in acquired:
                answer = acquired[key]
                name = answer["asset"] if answer["status"] == "qualified" else None
                for related in answer.get("support", ()):
                    self.support[related].add(key)
            else:
                name = cost_source.product(recording, query) if "work" in query else None
                if name is not None:
                    self.derived.add(name)

            if name is None:
                raise ValueError(f"the recording did not qualify query {key}")
            self.questions[name][key] = query

        self.identities = {
            name: content_id([recording.attempt_id, name]) for name in self.questions.keys() | self.support.keys()
        }

    def applied(self, receipts: dict) -> bool:
        return all(
            identity in receipts
            and self.questions.get(name, {}).keys() <= set(receipts[identity]["queries"])
            and self.support.get(name, set()) <= set(receipts[identity].get("supports", ()))
            for name, identity in self.identities.items()
        )

    def products(self, scratch: Path) -> dict[str, dict]:
        products = {
            name: read_json(asset_path(self.session, name)) for name in sorted(self.identities.keys() - self.derived)
        }
        for name in sorted(self.derived):
            queries = list(self.questions[name].values())
            if self.measured is not None:
                products[name] = self.measured
                continue

            table = self.cost_source.extract(self.session, self.recording, queries, self.model, scratch)
            if MeasuredWork(table).uncovered(queries, self.model, scratch):
                raise ValueError("the recording has no qualified measurement of the requested interval")
            products[name] = table
        return products

    def apply(self, candidate: Path, receipts: dict) -> None:
        with TemporaryDirectory(dir=candidate) as temporary:
            scratch = Path(temporary)
            products = self.products(scratch)
            native = self.recording
            structure, costs = {}, {}

            for name, product in products.items():
                destination = costs if "records" in product or "samples" in product else structure
                destination[name] = product

            if structure:
                update = TemplatePublication(
                    candidate / "templates",
                    scratch,
                    self.model,
                    native.attempt_id,
                    native.inputs["deployment"],
                    self.qualifier.template_resources,
                )
                ordered = sorted(
                    structure.items(),
                    key=lambda item: (
                        not any(q.get("status") == "missing_worker_binding" for q in self.questions[item[0]].values())
                    ),
                )
                for name, facts in ordered:
                    update.observe(self.identities[name], facts, self.questions[name].values())
                update.publish()

            if costs:
                self.costs(candidate / "performance", costs)

            for name, product in products.items():
                identity = self.identities[name]
                prior = receipts.get(identity, {})
                related = self.support.get(name, set()) | set(prior.get("supports", ()))
                receipts[identity] = {
                    "product": name,
                    "queries": sorted(self.questions[name].keys() | set(prior.get("queries", ()))),
                    "recordings": product["native_recordings"],
                    "rule": self.receipt["rule"],
                    "deployment": native.inputs["deployment"],
                    "physical_devices": native.inputs["physical_devices"],
                    "image": native.inputs["image"],
                }
                if related:
                    receipts[identity]["supports"] = sorted(related)

    def costs(self, directory: Path, products: dict[str, dict]) -> None:
        previous = read_json(directory / "costs.json")
        sources = dict.fromkeys(previous["sources"])
        primitive_sources = set(previous["primitive_sources"])

        for product in products.values():
            folder = "primitive-samples" if "records" in product else "samples"
            path = f"{folder}/{content_id(product)}.json"
            if not (directory / path).exists():
                write_json(directory / path, product, replace=False)
            if folder == "primitive-samples":
                primitive_sources.add(path)
            else:
                sources[path] = None

        has_records = primitive_sources != set(previous["primitive_sources"])
        has_samples = len(sources) != len(previous["sources"])
        if not (has_records or has_samples):
            return

        catalog = load_catalog()
        records = (
            load_primitive_records(
                (asset_path(directory, path) for path in sorted(primitive_sources)),
                catalog,
                base=directory,
            )
            if has_records
            else ()
        )
        fitted = merge_fitted_costs(
            previous,
            sources={path: read_json(asset_path(directory, path)) for path in sources} if has_samples else None,
            primitive_records=records,
            catalog=catalog,
        )
        fitted["primitive_sources"] = sorted(set(fitted["primitive_sources"]) | primitive_sources)
        write_json(directory / "costs.json", fitted)
