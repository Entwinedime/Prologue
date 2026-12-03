"""Reuse measured host intervals across compatible worker roles."""

from collections import defaultdict
from collections.abc import Iterable, Mapping
from dataclasses import replace
from pathlib import Path

from prologue.common.capture import JsonObject
from prologue.common.cost import cost_identity
from prologue.host.performance.requirements import CostRequirements, WorkPoint
from prologue.integrations.platforms.ascend.spec import ASCEND


class BatchHostReuse:
    @staticmethod
    def environment(domain: JsonObject) -> str:
        implementation = dict(domain["implementation"])
        implementation.pop("disaggregation_mode")
        if implementation["load_format"] == "dummy":
            implementation["model"] = dict(implementation["model"])
            implementation["model"].pop("_name_or_path", None)
        return cost_identity([domain[k] for k in ("device", "torch", ASCEND.runtime_domain_key)]
                             + [implementation])

    @staticmethod
    def local(definition: JsonObject, interval: int) -> bool:
        edges = ("children", "imports", "exports", "kv_accesses", "slot_accesses")
        return (definition.get("role") == "batch_transform" and definition["work"][interval]["kind"] == "host"
                and not any(definition[field] for field in edges))

    @classmethod
    def match(
        cls, demand: CostRequirements, missing: Iterable[WorkPoint], sources: Mapping[Path, JsonObject],
    ) -> list[JsonObject]:
        environments = {key: cls.environment(domain) for key, domain in demand.domains.items()
                        if domain["framework"] == "sglang"}
        needed = defaultdict(list)

        for point in missing:
            if point.domain in environments and cls.local(demand.definitions[point.definition], point.interval):
                key = replace(point, domain=environments[point.domain])
                needed[key].append(point)

        if not needed:
            return []
        groups, selected = {}, set()
        for path, source in sources.items():
            domain = source["domain"]
            if domain["framework"] != "sglang" or "qualification" not in source:
                continue

            environment = cls.environment(domain)
            native_domain = cost_identity(domain)
            definitions = {index: cost_identity(definition) for index, definition in enumerate(source["definitions"])
                           if definition.get("role") == "batch_transform"}

            for index, row in enumerate(source["samples"]):
                definition = definitions.get(row["definition"])
                if definition is None or not row["observations_ns"] or "copy" in row or "collective" in row:
                    continue

                key = WorkPoint.at(environment, definition, row["interval"], row["features"])
                for point in needed.get(key, ()):
                    if point in selected or point.domain == native_domain:
                        continue

                    # Keep the observed duration on its host interval even when the same call has device work.
                    ordinals, samples = groups.setdefault(point.domain, ({}, []))
                    ordinal = ordinals.setdefault(definition, len(ordinals))
                    samples.append(row | {"definition": ordinal, "observation": {"source": str(path), "row": index}})
                    selected.add(point)

        return [{"domain": demand.domains[key], "definitions": [demand.definitions[d] for d in defs],
                 "samples": samples, "unmeasured": {}} for key, (defs, samples) in groups.items()]
