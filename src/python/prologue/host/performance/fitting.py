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
from prologue.common.workload import is_nonnegative_int64

from .catalog import Axes, Partition, PerformanceCatalog, ShareTier, Wire, load_catalog, model_document
from .solver import fit_service, measurements

SHARED_TIERS = (ShareTier.HARDWARE_GLOBAL, ShareTier.TOPOLOGY_LINK)


def cost_asset() -> Wire:
    return {
        "schema_version": load_catalog().version,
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


def _nonnegative_number(value: object) -> bool:
    match value:
        case bool():
            return False
        case int() | float():
            return isfinite(value) and value >= 0
        case _:
            return False


def load_primitive_records(
    paths: Iterable[Path], catalog: PerformanceCatalog, *, base: Path | None = None
) -> list[PrimitiveRecord]:
    result = []
    base = base.resolve() if base is not None else None
    for path in dict.fromkeys(path.resolve(strict=True) for path in paths):
        source = str(path.relative_to(base) if base is not None else path)
        document = read_json(path)
        if document["schema_version"] != catalog.version or not isinstance(document["records"], list):
            raise ValueError(f"invalid primitive sample schema: {path}")

        for index, row in enumerate(document["records"]):
            spec = catalog.primitives[row["primitive"]]
            partition = spec.partition(row["partition"])
            values, observations = row["features"], row["observations_ns"]
            candidates = set(spec.candidates(partition))
            if not spec.dynamic_axes and (
                not candidates.intersection(values)
                or (spec.regime_axis is not None and spec.regime_axis not in values)
                or values.keys() - (candidates | set(spec.diagnostic_axes) | {spec.regime_axis})
            ):
                raise ValueError(f"invalid primitive feature coordinates at {path}:{index}")

            if any(not _nonnegative_number(value) for value in values.values()):
                raise ValueError(f"invalid primitive feature values at {path}:{index}")
            if not observations or any(not is_nonnegative_int64(ns) for ns in observations):
                raise ValueError(f"invalid primitive durations at {path}:{index}")
            provenance = row["provenance"]
            if not {"campaign", "file", "row"} <= provenance.keys():
                raise ValueError(f"incomplete primitive provenance at {path}:{index}")

            match row["split"]:
                case "train":
                    result.append(
                        PrimitiveRecord(spec.name, partition, values, tuple(observations), provenance, source, index)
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
    version = load_catalog().version
    result = []
    for path in dict.fromkeys(path.resolve(strict=True) for path in paths):
        source = read_json(path)
        if source["schema_version"] != version:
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


def _residual_partition(
    primitive: str,
    config_id: str,
    definition: Wire,
    interval: int,
    phase: str,
    transport: str,
) -> Wire:
    definition_key = content_id(definition)
    if primitive == "host_interval":
        return {
            "config_id": config_id,
            "role": definition.get("role", ""),
            "implementation": definition.get("implementation", ""),
            "interval_key": f"{definition_key}/{interval}",
            "phase": phase,
        }
    return {
        "config_id": config_id,
        "definition_key": definition_key,
        "interval": interval,
        "phase": phase,
        "transport": transport or cost_identity(definition.get("external")),
    }


def _collect_domain_groups(sources: Mapping[str, Wire], reused: Iterable[Wire]) -> list[Wire]:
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

    return list(domains.values())


def _fit_domain_group(group: Wire, catalog: PerformanceCatalog) -> Wire:
    definitions = group["definitions"]
    models, unmodeled = [], []
    config_id = content_id(group["domain"])

    for (index, interval, phase, transport), rows in sorted(group["groups"].items()):
        definition = definitions[index]
        primitive = residual_kind(definition, interval)
        partition = _residual_partition(primitive, config_id, definition, interval, phase, transport)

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
    return document


def fit_domain_costs(sources: Mapping[str, Wire], reused: Iterable[Wire], catalog: PerformanceCatalog) -> list[Wire]:
    return [_fit_domain_group(group, catalog) for group in _collect_domain_groups(sources, reused)]


def primitive_origins(asset: Wire) -> Iterable[Wire]:
    models = chain(
        *(asset["shared_models"][tier] for tier in SHARED_TIERS), *(domain["models"] for domain in asset["domains"])
    )
    for model in models:
        yield from model.get("primitive_training", ())


def _replace_models(previous: Iterable[Wire], fresh: Iterable[Wire]) -> list[Wire]:
    models = {(model["primitive"], cost_identity(model["partition"])): model for model in chain(previous, fresh)}
    return [models[key] for key in sorted(models)]


def merge_fitted_costs(
    previous: Wire,
    *,
    sources: Mapping[str, Wire] | None = None,
    sample_recordings: list[list[str]] | None = None,
    primitive_records: Iterable[PrimitiveRecord] = (),
    catalog: PerformanceCatalog | None = None,
) -> Wire:
    catalog = load_catalog() if catalog is None else catalog
    records = list(primitive_records)
    fresh = fit_primitive_records(records, catalog)
    shared = {
        tier: _replace_models(previous["shared_models"][tier], fresh["shared_models"][tier]) for tier in SHARED_TIERS
    }

    private = {group["domain"]["config_id"]: group for group in previous["domains"] if "config_id" in group["domain"]}
    for group in fresh["domains"]:
        key = group["domain"]["config_id"]
        private[key] = {**group, "models": _replace_models(private.get(key, {}).get("models", ()), group["models"])}

    if sources is not None:
        residuals = fit_domain_costs(sources, previous["reused"], catalog)
        if sample_recordings is None:
            sample_recordings = [source.get("native_recordings", []) for source in sources.values()]
    else:
        residuals = [group for group in previous["domains"] if "config_id" not in group["domain"]]

    merged = {
        **previous,
        "shared_models": shared,
        "domains": [*(private[key] for key in sorted(private)), *residuals],
        "sources": previous["sources"] if sources is None else list(sources),
        "sample_recordings": previous["sample_recordings"] if sample_recordings is None else sample_recordings,
    }
    merged["primitive_sources"] = sorted(
        set(previous.get("primitive_sources", ()))
        | {row["source"] for row in primitive_origins(merged)}
        | {r.source for r in records}
    )
    return merged


class FittedCosts:
    """Keep the ordered sample tables and shared models in one versioned snapshot."""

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
        self.asset["primitive_sources"] = sorted({row["source"] for row in primitive_origins(self.asset)})

    def document(self) -> Wire:
        return self.asset

    @staticmethod
    def publish(directory: Path, asset: Path | None) -> None:
        fitted = cost_asset() if asset is None else read_json(asset)
        version = load_catalog().version
        if fitted["schema_version"] != version:
            raise ValueError(f"publication requires a v{version} costs snapshot")
        if asset is not None:
            names = {}
            for index, (name, recordings) in enumerate(
                zip(fitted["sources"], fitted["sample_recordings"], strict=True)
            ):
                path = asset.parent / name
                content = read_json(path)
                if content.get("native_recordings", []) != recordings:
                    raise ValueError(f"invalid training source in fitted cost asset: {path}")
                relative = f"samples/{index}.json"
                write_json(directory / relative, content)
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
            for row in primitive_origins(fitted):
                row["source"] = primitive_sources[row["source"]]
            fitted["primitive_sources"] = list(primitive_sources.values())

        write_json(directory / "costs.json", fitted, replace=False)
