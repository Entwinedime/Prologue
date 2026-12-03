"""Read a fixed, portable pair of template and service-cost publications."""

from collections import Counter
from collections.abc import Callable, Iterator, Mapping, Sequence
from dataclasses import dataclass
from functools import cached_property
from hashlib import sha256
from pathlib import Path
from shutil import copytree
from tempfile import TemporaryDirectory
from typing import Self
from uuid import uuid4

from prologue.common.cost import cost_identity
from prologue.common.io import content_id, read_json, write_json
from prologue.host.performance.fitting import FittedCosts, _primitive_origins, cost_asset


def asset_path(directory: Path, name: str | Path) -> Path:
    path = Path(name)
    resolved = (directory / path).resolve()
    if path.is_absolute() or not resolved.is_relative_to(directory):
        raise ValueError(f"asset reference escapes its library: {name}")
    return resolved


@dataclass(frozen=True, slots=True)
class BoundTemplates:
    """Keep the chosen template files and their action layouts together for one prediction."""

    paths: list[Path]
    definitions: Path | None
    headers: list[dict]
    worker_count: int
    worker_deployment: dict
    recordings: tuple[str, ...]


class TemplateCatalog:
    """Resolve worker bindings and compatible reusable templates against the released observation catalog."""

    def __init__(self, directory: Path, index: dict) -> None:
        self.directory = directory
        self.observations = index["observations"]
        self.body_digests = {}
        self.bindings = {cost_identity(binding["domain"]): binding for binding in index["bindings"]}

    @staticmethod
    def write_shard(directory: Path, name: str, template: dict) -> dict:
        header = {key: template[key] for key in ("domain", "local_domain", "resources")}
        body = {key: value for key, value in template.items() if key not in header and key != "definitions"}
        references = []

        for position, definition in enumerate(template["definitions"]):
            key = content_id(definition)
            path = directory / "definitions" / (key + ".json")
            if not path.exists():
                write_json(path, definition, replace=False)

            references.append({"id": position, "object": key})

        # Frames keep their observed positions; equivalent roles point to one immutable definition.
        write_json(directory / name, body | {"definitions": references})
        return {"body": name, "header": header}

    def read_shard(self, shard: dict) -> dict:
        body = read_json(asset_path(self.directory, shard["body"]))
        for position, definition in enumerate(body["definitions"]):
            if "object" in definition:
                key = definition["object"]
                path = asset_path(self.directory / "definitions", key + ".json")
                value = read_json(path)
                body["definitions"][position] = value | {"id": definition["id"]}
        return body

    @classmethod
    def publish(
        cls,
        directory: Path,
        observations: Mapping[str, tuple[dict, Sequence[dict]]],
        bindings: list[dict],
    ) -> None:
        records = {}
        for ordinal, (identity, (deployment, templates)) in enumerate(observations.items()):
            shards = [
                cls.write_shard(directory, f"bodies/{ordinal}/{role}.json", template)
                for role, template in enumerate(templates)
            ]
            records[identity] = {"deployment": deployment, "shards": shards}

        write_json(directory / "index.json", {"bindings": bindings, "observations": records}, replace=False)

    def select(self, domain: dict) -> BoundTemplates | None:
        binding = self.bindings.get(cost_identity(domain))
        if binding is None:
            return None

        workers = self.observations[binding["workers"]]
        recordings = tuple(dict.fromkeys((binding["workers"], *binding.get("sources", ()), *binding["imports"])))

        # Only an initialized worker supplies participants. Local observations can extend its effective program.
        primary = binding.get("compiled", workers["shards"])
        shards = [*primary, *(shard for name in binding["imports"] for shard in self.observations[name]["shards"])]
        definitions = self.directory / "definitions"
        return BoundTemplates(
            [asset_path(self.directory, shard["body"]) for shard in shards],
            definitions if definitions.is_dir() else None,
            [shard["header"] for shard in shards],
            len(workers["shards"]),
            workers["deployment"],
            recordings,
        )

    def program_identity(self, binding: BoundTemplates) -> list:
        for path in binding.paths:
            if path not in self.body_digests:
                self.body_digests[path] = sha256(path.read_bytes()).hexdigest()

        # The body includes the content addresses of its definitions. The header supplies the worker's initial state.
        return [
            binding.worker_count,
            binding.worker_deployment,
            binding.headers,
            [self.body_digests[path] for path in binding.paths],
        ]


class LibraryRelease:
    """Pin a single release for the lifetime of a reader so a concurrent publication cannot change its assets."""

    @classmethod
    def publish_from_production(
        cls,
        directory: Path,
        production: Path,
        domain_of: Callable[[Sequence[dict]], dict],
        costs: Path | None = None,
    ) -> Self:
        production = production.resolve()
        inputs = read_json(production / "production.json")["inputs"]
        result = read_json(production / "result.json")
        if inputs["product"] != "templates":
            raise ValueError("fixed release publication requires a template production")

        templates = [read_json(asset_path(production, name)) for name in result["templates"]]
        origin = inputs["recording"]
        observations = {origin: (inputs["deployment"], templates)}
        bindings = [{"domain": domain_of(templates), "workers": origin, "imports": []}]
        return cls._publish(directory, lambda target: TemplateCatalog.publish(target, observations, bindings), costs)

    @classmethod
    def publish_from_release(cls, directory: Path, source: "LibraryRelease", costs: Path) -> "LibraryRelease":
        if source.catalog is None or directory.resolve().is_relative_to(source.directory):
            raise ValueError("publication requires frozen templates and a destination outside the source")
        return cls._publish(directory, lambda target: copytree(source.catalog.parent, target), costs)

    @classmethod
    def _publish(cls, directory: Path, templates: Callable[[Path], None], costs: Path | None) -> Self:
        directory = directory.resolve()
        if directory.exists():
            raise FileExistsError(directory)
        directory.parent.mkdir(parents=True, exist_ok=True)

        # Make both libraries visible together. A failed import leaves no partially readable release.
        with TemporaryDirectory(dir=directory.parent, prefix=".publish-") as temporary:
            staged = Path(temporary) / "release"
            templates(staged / "templates")
            FittedCosts.publish(staged / "performance", costs)
            write_json(
                staged / "release.json",
                {
                    "id": uuid4().hex,
                    "templates": "templates/index.json",
                    "costs": "performance/costs.json",
                },
            )
            staged.rename(directory)

        return cls(directory)

    def __init__(self, directory: Path) -> None:
        self.root = directory.resolve()
        self.directory = self.root
        pointer = self.root / "current.json"

        if pointer.is_file():
            current = read_json(pointer)["release"]
            self.directory = asset_path(self.root, current)
        manifest = self.directory / "release.json"

        if (
            not manifest.exists()
            and self.directory == self.root
            and (
                not self.root.exists()
                or all(path.name in {".library.lock", "releases"} for path in self.root.iterdir())
            )
        ):
            self.identity = None
            self.catalog = None
            self.costs = None
            return

        published = read_json(manifest)
        self.identity = published["id"]
        self.catalog = asset_path(self.directory, published["templates"])
        self.costs = asset_path(self.directory, published["costs"])

    @cached_property
    def templates(self) -> TemplateCatalog:
        if self.catalog is None:
            return TemplateCatalog(self.directory, {"bindings": [], "observations": {}})
        return TemplateCatalog(self.catalog.parent, read_json(self.catalog))

    @cached_property
    def cost_identities(self) -> dict[str, str]:
        if self.costs is None:
            return {}
        return {
            content_id(group["domain"]): content_id([group["definitions"], group["models"]])
            for group in read_json(self.costs)["domains"]
            if "config_id" not in group["domain"]
        }

    @cached_property
    def routed_costs(self) -> tuple[dict, dict[str, list[dict]]]:
        costs = read_json(self.costs) if self.costs is not None else cost_asset()
        private = {
            group["domain"]["config_id"]: group["models"]
            for group in costs["domains"]
            if "config_id" in group["domain"]
        }
        return costs["shared_models"], private

    def routed_cost_identity(self, config_id: str | None = None) -> str | None:
        if self.costs is None:
            return None
        shared, private = self.routed_costs
        return content_id([shared, private if config_id is None else private.get(config_id)])

    def summarize(self) -> dict:
        """Describe the templates a reader can select and the ranges of the published cost models."""
        templates = self.templates
        bindings = []
        definitions = set()

        for binding in templates.bindings.values():
            selected = templates.select(binding["domain"])
            active = set()
            for path in selected.paths:
                for definition in read_json(path)["definitions"]:
                    key = definition.get("object")
                    active.add(key if key is not None else content_id(definition))

            definitions.update(active)

            workers = []
            for header in selected.headers[: selected.worker_count]:
                rank = header["resources"][0]["rank"]
                roles = header["domain"]["worker_roles"]
                workers.append(
                    {
                        "rank": rank,
                        "roles": [role["parallel"] for role in roles.values() if role["representative"] == rank],
                    }
                )

            bindings.append(
                {
                    "domain": binding["domain"],
                    "workers": workers,
                    "templates": len(active),
                    "recordings": list(selected.recordings),
                }
            )

        costs = read_json(self.costs) if self.costs is not None else cost_asset()
        coverage = [{"domain": domain["domain"], **_cost_summary(domain["models"])} for domain in costs["domains"]]
        shared = {tier: _cost_summary(models) for tier, models in costs["shared_models"].items()}
        recordings = {origin for origins in costs["sample_recordings"] for origin in origins}
        for row in _primitive_origins(costs):
            if origin := row["provenance"].get("native_recording"):
                recordings.add(origin)

        return {
            "release": self.identity,
            "template_count": len(definitions),
            "bindings": bindings,
            "cost_domains": coverage,
            "shared_models": shared,
            "sample_tables": len(costs["sample_recordings"]),
            "cost_recordings": sorted(recordings),
            "primitive_sources": len(costs["primitive_sources"]),
        }


def _cost_summary(models: list[dict]) -> dict:
    forms, primitives, support_axes = Counter(), Counter(), Counter()
    extents = {}

    def support(model: dict) -> Iterator[tuple[str, Sequence[float]]]:
        match model["form"]:
            case "constant":
                yield from model.get("observed_support", {}).items()
            case "affine":
                yield from ((term["axis"], term["support"]) for term in model["terms"])
            case "piecewise_affine":
                for segment in model["segments"]:
                    yield model["regime_axis"], segment["regime_support"]
                    yield from support(segment["body"])
            case "bounded_curve":
                yield model["axis"], (model["knots"][0][0], model["knots"][-1][0])

    for model in models:
        forms[model["form"]] += 1
        primitives[model["primitive"]] += 1
        rows = list(support(model))
        support_axes[len({axis for axis, _ in rows})] += 1
        for axis, (low, high) in rows:
            left, right = extents.get(axis, (low, high))
            extents[axis] = [min(left, low), max(right, high)]
    return {
        "models": len(models),
        "forms": forms,
        "primitives": primitives,
        "support_axis_counts": support_axes,
        "feature_extents": extents,
    }
