"""Fit service models and publish their portable training evidence."""

import json
from collections import defaultdict
from collections.abc import Iterable, Mapping, Sequence
from dataclasses import dataclass
from itertools import chain
from math import isfinite
from pathlib import Path

from prologue.common.cost import cost_identity
from prologue.common.io import content_id, read_json, write_json

from .catalog import Axes, Partition, PerformanceCatalog, ShareTier, Wire, load_catalog, model_document
from .solver import fit_service, measurements

SHARED_TIERS = (ShareTier.HARDWARE_GLOBAL, ShareTier.TOPOLOGY_LINK)


def cost_asset() -> Wire:
    return {
        "schema_version": 2,
        "shared_models": {tier: [] for tier in SHARED_TIERS},
        "domains": [],
        "sources": [],
        "sample_recordings": [],
        "reused": [],
        "primitive_sources": [],
    }


@dataclass(frozen=True, slots=True)
class PrimitiveRecord:
    primitive: str
    partition: Partition
    features: Axes
    observations_ns: tuple[int, ...]
    provenance: Wire
    source: str
    row: int


def load_primitive_records(paths: Iterable[Path], catalog: PerformanceCatalog) -> list[PrimitiveRecord]:
    result = []
    for path in dict.fromkeys(path.resolve(strict=True) for path in paths):
        document = read_json(path)
        if document["schema_version"] != catalog.version or not isinstance(document["records"], list):
            raise ValueError(f"invalid primitive sample schema: {path}")
        for index, row in enumerate(document["records"]):
            spec = catalog.primitives[row["primitive"]]
            partition = spec.partition(row["partition"])
            values, observations = row["features"], row["observations_ns"]
            candidates = set(spec.candidates(partition))
            if not spec.dynamic_axes:
                missing_regime = spec.regime_axis is not None and spec.regime_axis not in values
                if not candidates.intersection(values) or missing_regime:
                    raise ValueError(f"missing primitive driver coordinates at {path}:{index}")
                if values.keys() - (candidates | set(spec.diagnostic_axes) | {spec.regime_axis}):
                    raise ValueError(f"invalid primitive features at {path}:{index}")
            if any(type(value) not in (int, float) or not isfinite(value) or value < 0 for value in values.values()):
                raise ValueError(f"invalid primitive features at {path}:{index}")
            if not observations or any(type(ns) is not int or not 0 <= ns < 2**63 for ns in observations):
                raise ValueError(f"invalid primitive durations at {path}:{index}")
            provenance = row["provenance"]
            if not {"campaign", "file", "row"} <= provenance.keys():
                raise ValueError(f"incomplete primitive provenance at {path}:{index}")
            match row["split"]:
                case "train":
                    result.append(
                        PrimitiveRecord(spec.name, partition, values, tuple(observations), provenance, str(path), index)
                    )
                case "holdout":
                    pass
                case split:
                    raise ValueError(f"unknown primitive sample split {split} at {path}:{index}")
    return result


def fit_primitive_records(records: Iterable[PrimitiveRecord], catalog: PerformanceCatalog) -> Wire:
    groups: dict[tuple[str, Partition], list[PrimitiveRecord]] = defaultdict(list)
    for record in records:
        groups[record.primitive, record.partition].append(record)
    result = cost_asset()
    private: dict[str, Wire] = {}
    for (primitive, partition), rows in groups.items():
        spec = catalog.primitives[primitive]
        dimensions = dict(zip(spec.partition_keys, partition, strict=True))
        axes = tuple(axis for axis in spec.candidates(partition) if all(axis in row.features for row in rows))
        if not spec.dynamic_axes and not axes:
            raise ValueError(f"no common primitive driver coordinates for {primitive} {dimensions}")
        points = measurements([(row.features, row.observations_ns) for row in rows])
        fitted = fit_service(points, axes, regime=spec.regime_axis)
        assert fitted is not None
        model = {
            "primitive": primitive,
            "partition": dimensions,
            **model_document(fitted.model),
            "zero_coeff_axes": fitted.zero_coeff_axes,
            "primitive_training": [
                {"source": row.source, "row": row.row, "provenance": row.provenance} for row in rows
            ],
        }
        if spec.tier == ShareTier.CONFIG_PRIVATE:
            config = dimensions["config_id"]
            domain = private.setdefault(config, {"domain": {"config_id": config}, "definitions": [], "models": []})
            domain["models"].append(model)
        else:
            result["shared_models"][spec.tier].append(model)
    result["domains"] = list(private.values())
    return result


def merge_shared_models(assets: Sequence[Wire], catalog: PerformanceCatalog) -> Wire:
    result = {tier: [] for tier in SHARED_TIERS}
    for tier in SHARED_TIERS:
        models: dict[tuple[str, str], Wire] = {}
        for asset in assets:
            for source in asset[tier]:
                primitive = catalog.primitives[source["primitive"]]
                if primitive.tier != tier:
                    raise ValueError(f"model is stored in the wrong sharing tier: {primitive.name}")
                primitive.partition(source["partition"])
                key = primitive.name, cost_identity(source["partition"])
                existing = models.get(key)
                if existing is None:
                    models[key] = {**source, "primitive_training": list(source.get("primitive_training", ()))}
                    continue
                metadata = {"primitive_training", "zero_coeff_axes"}
                if {k: v for k, v in existing.items() if k not in metadata} != {
                    k: v for k, v in source.items() if k not in metadata
                }:
                    raise ValueError(f"conflicting shared models for {tier}/{key[0]} {key[1]}")
                existing["primitive_training"].extend(source.get("primitive_training", ()))
        for key in sorted(models):
            model = models[key]
            evidence = {cost_identity(row): row for row in model["primitive_training"]}
            model["primitive_training"] = [evidence[name] for name in sorted(evidence)]
            result[tier].append(model)
    return result


def load_shared_models(paths: Iterable[Path]) -> list[Wire]:
    result = []
    for path in dict.fromkeys(path.resolve(strict=True) for path in paths):
        source = read_json(path)
        if source["schema_version"] != 2:
            raise ValueError(f"unsupported shared cost asset: {path}")
        shared = source["shared_models"]
        for model in chain.from_iterable(shared[tier] for tier in SHARED_TIERS):
            for row in model.get("primitive_training", ()):
                row["source"] = str((path.parent / row["source"]).resolve(strict=True))
        result.append(shared)
    return result


def normalize_features(features: Wire) -> Wire:
    transport = features.get("transport")
    if not transport or "row_axes" not in transport:
        return features
    prefix = f"collective.peer.{transport['rank']}."
    return {
        **features,
        "axes": {name: value for name, value in features["axes"].items() if not name.startswith(prefix)},
        "transport": {**transport, "row_axes": [name for name in transport["row_axes"] if not name.startswith(prefix)]},
    }


Location = tuple[int, int]


@dataclass(frozen=True, slots=True)
class Observation:
    location: Location
    axes: Axes
    observations_ns: tuple[int, ...]
    payload: tuple | None
    radius: int | None
    priority: int


def _observation(location: Location, row: Wire, *, corrected: bool) -> Observation:
    axes = normalize_features(row["features"])["axes"]
    payload, radius = None, None
    if "copy" in row:
        payload = ("copy", row["copy"]["bytes"], row["copy"]["direction"])
    if "collective" in row:
        op = row["collective"]
        payload = ("collective", op["dtype"], op["algorithm"], op["elements"])
        radius = op["max_clock_radius_ns"]
    priority = 2 if row.get("direct_native_call") else int(corrected)
    return Observation(location, axes, tuple(row["observations_ns"]), payload, radius, priority)


def _qualified(rows: list[Observation]) -> tuple[list[Observation], int]:
    best: dict[tuple, int] = {}
    payloads: dict[tuple, set[tuple]] = defaultdict(set)
    keyed = [(tuple(sorted(row.axes.items())), row) for row in rows]
    for coordinate, row in keyed:
        key = coordinate, row.payload
        best[key] = max(best.get(key, 0), row.priority)
        if row.payload is not None:
            payloads[coordinate].add(row.payload)
    return (
        [
            row
            for coordinate, row in keyed
            if len(payloads[coordinate]) <= 1 and row.priority == best[coordinate, row.payload]
        ],
        sum(len(payloads[coordinate]) > 1 for coordinate in payloads),
    )


def residual_kind(definition: Wire, interval: int) -> str:
    return "host_interval" if definition["work"][interval]["kind"] == "host" else "config_residual"


def fit_domain_costs(sources: Mapping[str, Wire], reused: Iterable[Wire], catalog: PerformanceCatalog) -> list[Wire]:
    domains: dict[str, Wire] = {}
    source_indices = {path: index for index, path in enumerate(sources)}
    placements = {}
    for index, source in chain(enumerate(sources.values()), ((None, record) for record in reused)):
        if profile := source.get("transport_profile"):
            target = cost_identity(profile["logical_workers"])
            physical = profile["placement"], profile["source_image"]
            if placements.setdefault(target, physical) != physical:
                raise ValueError("transport profiles select different placements or runtimes for the same workers")
        key = cost_identity(source["domain"])
        group = domains.setdefault(
            key, {"domain": source["domain"], "definitions": [], "indices": {}, "groups": defaultdict(list)}
        )
        definitions, indices = group["definitions"], group["indices"]
        local = []
        for definition in source["definitions"]:
            identity = cost_identity(definition)
            if identity not in indices:
                indices[identity] = len(definitions)
                definitions.append(definition)
            local.append(indices[identity])
        corrected = source.get("qualification", {}).get("measured_observer_intervals")
        for ordinal, row in enumerate(source["samples"]):
            definition, interval = local[row["definition"]], row["interval"]
            features = normalize_features(row["features"])
            operand = features.get("transport")
            is_external = "external" in definitions[definition]
            transport = cost_identity(operand) if operand is not None and not is_external else ""
            kind = residual_kind(definitions[definition], interval)
            if index is None:
                donor = row["observation"]
                location = source_indices[donor["source"]], donor["row"]
            else:
                location = index, ordinal
            group["groups"][definition, interval, features["phase"], transport].append(
                _observation(location, row, corrected=bool(corrected and kind == "host_interval"))
            )

    output = []
    for group in domains.values():
        definitions = group["definitions"]
        models, unmodeled = [], []
        config_id = content_id(group["domain"])
        for (index, interval, phase, transport), rows in sorted(group["groups"].items()):
            definition = definitions[index]
            primitive = residual_kind(definition, interval)
            definition_key = content_id(definition)
            if primitive == "host_interval":
                partition = {
                    "config_id": config_id,
                    "role": definition.get("role", ""),
                    "implementation": definition.get("implementation", ""),
                    "interval_key": f"{definition_key}/{interval}",
                    "phase": phase,
                }
            else:
                partition = {
                    "config_id": config_id,
                    "definition_key": definition_key,
                    "interval": interval,
                    "phase": phase,
                    "transport": transport or cost_identity(definition.get("external")),
                }
            qualified, ambiguous = _qualified(rows)
            points = measurements([(row.axes, row.observations_ns) for row in qualified])
            # Peer payload and protocol geometry precede general batch coordinates.
            shapes = set().union(*(point.axes for point in points))
            peer = sorted(axis for axis in shapes if axis.startswith("collective."))
            preferred = catalog.primitives[primitive].axes
            axes = tuple(dict.fromkeys((*peer, *preferred, *sorted(shapes))))
            fitted = fit_service(points, axes, allow_curve=True)
            report = {
                "definition": index,
                "interval": interval,
                "phase": phase,
                "primitive": primitive,
                "partition": partition,
                "training_rows": sorted({row.location for row in qualified}),
                "ambiguous_coordinates": ambiguous,
            }
            if transport:
                report["transport"] = json.loads(transport)
            radius = max((row.radius for row in qualified if row.radius is not None), default=None)
            if radius is not None:
                report["max_clock_radius_ns"] = radius
            if fitted is None:
                unmodeled.append(report)
            else:
                models.append({**report, **model_document(fitted.model), "zero_coeff_axes": fitted.zero_coeff_axes})
        document = {"domain": group["domain"], "definitions": definitions, "models": models}
        if unmodeled:
            document["unmodeled"] = unmodeled
        output.append(document)
    return output


def _primitive_origins(asset: Wire) -> Iterable[Wire]:
    models = chain(
        *(asset["shared_models"][tier] for tier in SHARED_TIERS), *(domain["models"] for domain in asset["domains"])
    )
    for model in models:
        yield from model.get("primitive_training", ())


class FittedCosts:
    """Keep the ordered sample tables and shared models in one v2 snapshot."""

    def __init__(
        self,
        sources: Mapping[Path | str, Wire],
        reused: list[Wire],
        *,
        records: Iterable[PrimitiveRecord] = (),
        shared: Iterable[Wire] = (),
        catalog: PerformanceCatalog | None = None,
    ) -> None:
        if catalog is None:
            catalog = load_catalog()
        sources = {str(path): source for path, source in sources.items()}
        self.asset = fit_primitive_records(records, catalog)
        self.asset["domains"].extend(fit_domain_costs(sources, reused, catalog))
        self.asset["shared_models"] = merge_shared_models([self.asset["shared_models"], *shared], catalog)
        self.asset["sources"] = list(sources)
        self.asset["sample_recordings"] = [source.get("native_recordings", []) for source in sources.values()]
        self.asset["reused"] = reused
        self.asset["primitive_sources"] = sorted({row["source"] for row in _primitive_origins(self.asset)})

    def document(self) -> Wire:
        return self.asset

    @staticmethod
    def publish(directory: Path, asset: Path | None) -> None:
        fitted = cost_asset() if asset is None else read_json(asset)
        if fitted["schema_version"] != 2:
            raise ValueError("publication requires a v2 costs snapshot")
        if asset is not None:
            names = {}
            for index, (name, recordings) in enumerate(
                zip(fitted["sources"], fitted["sample_recordings"], strict=True)
            ):
                path = asset.parent / name
                content = path.read_bytes()
                if name in names or json.loads(content).get("native_recordings", []) != recordings:
                    raise ValueError(f"invalid training source in fitted cost asset: {path}")
                relative = f"samples/{index}.json"
                (directory / relative).parent.mkdir(parents=True, exist_ok=True)
                (directory / relative).write_bytes(content)
                names[name] = relative
            for group in fitted["reused"]:
                for sample in group["samples"]:
                    donor = sample["observation"]
                    donor["source"] = names[donor["source"]]
            fitted["sources"] = list(names.values())

            primitive_sources = {}
            for index, name in enumerate(fitted["primitive_sources"]):
                path = asset.parent / name
                relative = f"primitive-samples/{index}.json"
                (directory / relative).parent.mkdir(parents=True, exist_ok=True)
                (directory / relative).write_bytes(path.read_bytes())
                primitive_sources[name] = relative
            for row in _primitive_origins(fitted):
                row["source"] = primitive_sources[row["source"]]
            fitted["primitive_sources"] = list(primitive_sources.values())

        write_json(directory / "costs.json", fitted, replace=False)
