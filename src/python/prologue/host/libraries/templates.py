"""Store measured template fragments and compose initialized workers in their observed domains."""

from collections.abc import Callable, Iterable
from pathlib import Path

from prologue.common.io import content_id, read_json, write_json
from prologue.host.libraries.release import TemplateCatalog
from prologue.host.performance.requirements import ModelRunner


class TemplatePublication:
    """Package compiled outputs alongside the observation identities needed for later source qualification."""

    def __init__(
        self,
        directory: Path,
        scratch: Path,
        model: ModelRunner,
        origin: str,
        deployment: dict,
        template_resources: Callable[[dict], list[dict]],
    ) -> None:
        self.directory, self.scratch, self.model = directory, scratch, model
        self.template_resources = template_resources
        self.origin = origin
        self.index = read_json(directory / "index.json")
        self.catalog = TemplateCatalog(directory, self.index)
        self.observations = self.index["observations"]
        self.observation = self.observations.setdefault(origin, {"deployment": deployment, "shards": []})
        self.added, self.initialized = [], set()

    def observe(self, identity: str, facts: dict, queries: Iterable[dict]) -> None:
        query_list = list(queries)
        initializing = any(query.get("status") == "missing_worker_binding" for query in query_list)
        if "participants" in facts:
            for worker in facts["participants"]:
                rank = worker["environment"]["parallel"]["rank"]
                self.observe(f"{identity}-{rank}", worker, query_list)

            return

        is_bound_origin = any(binding["workers"] == self.origin for binding in self.index["bindings"])
        bucket_name = "fragments" if (not initializing and is_bound_origin) else "shards"
        bucket = self.observation.setdefault(bucket_name, [])
        shard = next((row for row in bucket if row["product"] == identity), None)
        if shard is None:
            template = self.compile(self.model, self.scratch, identity, facts, self.template_resources)
            shard = self.catalog.write_shard(self.directory, f"observed/{identity}.json", template)
            shard["product"] = identity
            bucket.append(shard)
            self.added.append((self.origin, bucket_name, shard))

        # Only a qualified initialization can introduce serving participants. A leaf can be stored before its
        # worker exists.
        for query in query_list:
            if query.get("status") != "missing_worker_binding":
                continue

            shard["initialization"] = {key: facts[key] for key in ("initial_state", "capacity", "configured_settings")}
            if self.catalog.select(query["domain"]) is None:
                self.index["bindings"].append({"domain": query["domain"], "workers": self.origin, "imports": []})
                self.initialized.add(content_id(query["domain"]))
                self.catalog = TemplateCatalog(self.directory, self.index)

    @staticmethod
    def compile(
        model: ModelRunner, scratch: Path, identity: str, facts: dict, resources: Callable[[dict], list[dict]]
    ) -> dict:
        source, graph, library = (scratch / f"{identity}-{part}.json" for part in ("facts", "graph", "template"))
        projected = {key: value for key, value in facts.items() if key not in {"sampling", "export_site"}}
        projected["resources"] = resources(facts)
        write_json(source, projected)
        model.run_model("project", graph, source)

        options = ("--root-site", facts["export_site"]) if "export_site" in facts else ()
        model.run_model("templates", library, graph, options=options)
        return read_json(library)

    @staticmethod
    def same_worker(first: dict, second: dict) -> bool:
        a, b = first["header"], second["header"]
        return (
            a["domain"] == b["domain"]
            and a["local_domain"] == b["local_domain"]
            and a["resources"][0]["rank"] == b["resources"][0]["rank"]
        )

    def assemble(self, binding: dict) -> None:
        workers = self.observations[binding["workers"]]
        domain = content_id(binding["domain"])
        fragments = self.added

        if domain in self.initialized:
            fragments = [
                (origin, bucket, shard)
                for origin, observation in self.observations.items()
                for bucket in ("shards", "fragments")
                for shard in observation.get(bucket, ())
            ]

        mode = workers["deployment"]["acquisition_mode"]
        fragments = [
            (origin, shard)
            for origin, bucket, shard in fragments
            if (origin != binding["workers"] or bucket == "fragments")
            and self.observations[origin]["deployment"]["acquisition_mode"] == mode
        ]
        effective = list(binding.get("compiled", workers["shards"]))

        for position, primary in enumerate(effective):
            inputs = [(origin, shard) for origin, shard in fragments if self.same_worker(primary, shard)]
            if not inputs:
                continue

            current = self.export(primary, "worker")
            for origin, shard in inputs:
                observed = self.export(shard, "observed")
                joined = self.scratch / "joined.json"
                self.model.run_model("join-observation", joined, current, observed)
                joined.replace(current)
                if origin != binding["workers"]:
                    sources = binding.setdefault("sources", [])
                    if origin not in sources:
                        sources.append(origin)

            effective[position] = self.catalog.write_shard(
                self.directory, f"workers/{domain}/{position}.json", read_json(current)
            )
            binding["compiled"] = effective

    def export(self, shard: dict, name: str) -> Path:
        body = self.catalog.read_shard(shard)
        body["definitions"].sort(key=lambda definition: definition["id"])
        for definition in body["definitions"]:
            del definition["id"]
        path = self.scratch / (name + ".json")
        write_json(path, body | shard["header"])
        return path

    def publish(self) -> None:
        for binding in self.index["bindings"]:
            self.assemble(binding)

        write_json(self.directory / "index.json", self.index)
