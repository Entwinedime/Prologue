"""Store measured template fragments and compose initialized workers in their observed domains."""


from dataclasses import replace
from pathlib import Path
from types import MappingProxyType
from typing import Any

from prologue.common.io import DigestDomain, content_id, read_json, write_json
from prologue.common.schema import parse_as, to_wire
from prologue.host.libraries.release import (
    TemplateCatalog,
    TemplateInitialization,
    TemplateShard,
    _Object,
    _source_members,
    _TemplateBinding,
    _TemplateIndex,
    _TemplateObservation,
)


class TemplatePublication:
    """Package compiled outputs alongside the observation identities needed for later source qualification."""

    def __init__(self, directory: Path, scratch: Path, model: Any, origin: str, deployment: dict,
                 template_resources: Any) -> None:
        self.directory, self.scratch, self.model = directory, scratch, model
        self.template_resources = template_resources
        self.origin = origin
        index = parse_as(_TemplateIndex, read_json(directory / "index.json"))
        self.catalog = TemplateCatalog(directory, index)
        self.bindings = list(index.bindings)
        self.observations = dict(index.observations)
        self.observations.setdefault(origin, _TemplateObservation(deployment=parse_as(_Object, deployment), shards=()))
        self.modes = dict(self.catalog.modes)
        self.modes[origin] = self.observations[origin].mode("/deployment")
        self.added, self.initialized, self.checks = [], set(), []

    def index(self) -> _TemplateIndex:
        return _TemplateIndex(bindings=tuple(self.bindings), observations=MappingProxyType(dict(self.observations)))

    def observe(self, identity: str, facts: dict, queries: Any) -> None:
        if "participants" in facts:
            for worker in facts["participants"]:
                rank = worker["environment"]["parallel"]["rank"]
                self.observe(f"{identity}-{rank}", worker, queries)

            return

        observation = self.observations[self.origin]
        shards = list(observation.shards)
        position = next((ordinal for ordinal, row in enumerate(shards) if row.product == identity), len(shards))
        if position == len(shards):
            template = self.compile(self.model, self.scratch, identity, facts, self.template_resources)
            shard = self.catalog.write_shard(self.directory, f"observed/{identity}.json", template,
                                             sampling=facts.get("sampling"))
            shards.append(replace(shard, product=identity))
            self.added.append((self.origin, position))

        # A leaf can arrive before a worker. Only a qualified initialization publishes a worker binding.
        for query in queries:
            if query.get("status") != "missing_worker_binding":
                self.checks.append((query, position))
                continue

            initialization = parse_as(TemplateInitialization, facts, allow_extra=True)
            shards[position] = replace(shards[position], initialization=initialization)
            if self.catalog.select(query["domain"]) is None:
                self.bindings.append(parse_as(_TemplateBinding, {"domain": query["domain"], "workers": self.origin,
                                                                 "imports": []}))
                self.initialized.add(content_id(DigestDomain.WORK, query["domain"]))
                self.observations[self.origin] = replace(observation, shards=tuple(shards))
                self.catalog = TemplateCatalog(self.directory, self.index())
            self.checks.append((self.observed_call(shards[position]), position))
        self.observations[self.origin] = replace(observation, shards=tuple(shards))

    def observed_call(self, shard: TemplateShard) -> dict:
        projection = self.catalog.read_projection(shard.manifest)
        entry = next(row for row in projection.entries if row.observations)
        point = entry.observations[0]
        members = _source_members(point, "/observations/0")
        work = {"members": [{"context_tokens": context, "new_tokens": added}
                            for context, added in members.member_extents]}
        work.update(to_wire(members.member_inputs or {}))
        inputs = {}
        frames = [entry.frame]
        for frame in frames:
            if frame.state_input is not None:
                inputs[frame.state_input] = to_wire(frame.state)
            frames.extend(frame.children)
        parameters = {name: value for name, value in point.items() if name not in ("member_extents", "member_inputs")}
        return {"domain": to_wire(projection.domain), "action": entry.action, "condition": to_wire(entry.condition),
                "parameters": parameters, "work": work, "state_inputs": inputs}

    @staticmethod
    def compile(model: Any, scratch: Path, identity: str, facts: dict, resources: Any) -> dict:
        source, graph, library = (scratch / f"{identity}-{part}.json" for part in ("facts", "graph", "template"))
        projected = {key: facts[key] for key in ("environment", "scopes", "spans", "dependencies", "measurements")
                     if key in facts}
        projected["resources"] = resources(facts)
        write_json(source, projected)
        model.run_model("project", graph, source)

        options = ("--root-site", facts["export_site"]) if "export_site" in facts else ()
        model.run_model("compile-templates", library, graph, options=options)
        return read_json(library)

    @staticmethod
    def same_worker(first: TemplateShard, second: TemplateShard) -> bool:
        a, b = first.header, second.header
        return a.domain == b.domain and a.local_domain == b.local_domain and a.rank == b.rank

    def assemble(self, binding: _TemplateBinding) -> _TemplateBinding:
        workers = self.observations[binding.workers]
        domain = content_id(DigestDomain.WORK, to_wire(binding.domain))
        fragments = [(origin, self.observations[origin].shards[position]) for origin, position in self.added]

        if domain in self.initialized:
            fragments = [
                (origin, shard) for origin, observation in self.observations.items() for shard in observation.shards
            ]

        mode = self.modes[binding.workers]
        fragments = [(origin, shard) for origin, shard in fragments if origin != binding.workers
                     and self.modes[origin] == mode]
        effective = workers.shards if binding.compiled is None else binding.compiled
        origins = dict.fromkeys(binding.sources)
        candidates = []

        for position, primary in enumerate(effective):
            inputs = [(origin, shard) for origin, shard in fragments if self.same_worker(primary, shard)]
            current = self.export(primary, f"worker-{domain}-{position}")
            for origin, shard in inputs:
                observed = self.export(shard, "observed")
                joined = self.scratch / "joined.json"
                self.model.run_model("import-templates", joined, current, observed)
                joined.replace(current)
                origins[origin] = None

            candidates.append(str(current))

        sources, destination = self.scratch / f"link-{domain}.json", self.scratch / f"linked-{domain}"
        write_json(sources, candidates)
        self.model.run_model("link-templates", destination, sources)
        compiled = []
        for position, primary in enumerate(effective):
            rank = primary.header.rank
            linked = read_json(destination / f"{rank}.json")
            compiled.append(self.catalog.write_shard(self.directory, f"workers/{domain}/{position}.json", linked))
        return replace(binding, sources=tuple(origins), compiled=tuple(compiled))

    def export(self, shard: TemplateShard, name: str) -> Path:
        path = self.scratch / (name + ".json")
        if shard.manifest is not None:
            self.catalog.export_manifest(shard.manifest, path)
            return path
        body = self.catalog.read_shard(shard)
        body["definitions"].sort(key=lambda definition: definition["id"])
        for position, definition in enumerate(body["definitions"]):
            if definition.pop("id") != position:
                raise ValueError("incremental compilation requires contiguous local definition positions")
        write_json(path, body | shard.header.document())
        return path

    def publish(self) -> None:
        self.bindings = [self.assemble(binding) for binding in self.bindings]

        # Recheck both the saved fragment and any assembled worker now using it.
        for number, (query, ordinal) in enumerate(self.checks):
            shard = self.observations[self.origin].shards[ordinal]
            programs = [shard]
            for binding in self.bindings:
                if binding.workers == self.origin or self.origin in binding.sources:
                    programs.extend(program for program in binding.compiled if self.same_worker(shard, program))

            request = self.scratch / "request.json"
            write_json(request, query)
            for index, program in enumerate(programs):
                library = self.export(program, "readback")
                answer = self.scratch / f"answer-{number}-{index}.json"
                self.model.run_model("query-template", answer, library, request)
                selected = read_json(answer)

                if selected["status"] != "covered" or "observation" not in selected:
                    raise ValueError(f"published program does not answer its original template query: {selected}")

        index = self.index()
        TemplateCatalog(self.directory, index)
        write_json(self.directory / "index.json", index.document())
