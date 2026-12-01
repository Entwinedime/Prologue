"""Store measured template fragments and compose initialized workers in their observed domains."""


from prologue.common.io import DigestDomain, content_id, read_json, write_json
from prologue.host.libraries.release import TemplateCatalog


class TemplatePublication:
    """Package compiled outputs alongside the observation identities needed for later source qualification."""

    def __init__(self, directory, scratch, model, origin, deployment, template_resources):
        self.directory, self.scratch, self.model = directory, scratch, model
        self.template_resources = template_resources
        self.origin = origin
        self.index = read_json(directory / "index.json")
        self.catalog = TemplateCatalog(directory, self.index)
        self.observations = self.index["observations"]
        self.observation = self.observations.setdefault(origin, {"deployment": deployment, "shards": []})
        self.added, self.initialized, self.checks = [], set(), []

    def observe(self, identity, facts, queries):
        if "participants" in facts:
            for worker in facts["participants"]:
                rank = worker["environment"]["parallel"]["rank"]
                self.observe(f"{identity}-{rank}", worker, queries)

            return

        shards = self.observation["shards"]
        shard = next((row for row in shards if row["product"] == identity), None)
        if shard is None:
            template = self.compile(self.model, self.scratch, identity, facts, self.template_resources)
            shard = self.catalog.write_shard(self.directory, f"observed/{identity}.json", template,
                                             sampling=facts.get("sampling"))
            shard["product"] = identity
            shards.append(shard)
            self.added.append((self.origin, shard))

        # Only a qualified initialization can introduce serving participants. A leaf can be stored before its
        # worker exists.
        for query in queries:
            if query.get("status") != "missing_worker_binding":
                self.checks.append((query, shard))
                continue

            shard["initialization"] = {key: facts[key] for key in ("initial_state", "capacity", "configured_settings")}
            if self.catalog.select(query["domain"]) is None:
                self.index["bindings"].append({"domain": query["domain"], "workers": self.origin, "imports": []})
                self.initialized.add(content_id(DigestDomain.WORK, query["domain"]))
                self.catalog = TemplateCatalog(self.directory, self.index)
            self.checks.append((self.observed_call(shard), shard))

    def observed_call(self, shard):
        projection = self.catalog.read_manifest(shard, projection=True)
        entry = next(row for row in projection["entries"] if row["observations"])
        point = dict(entry["observations"][0])
        work = {"members": [{"context_tokens": context, "new_tokens": added}
                            for context, added in point.pop("member_extents", ())]}
        work.update(point.pop("member_inputs", {}))
        inputs = {}
        frames = [entry["frame"]]
        for frame in frames:
            if frame.get("state_input") is not None:
                inputs[frame["state_input"]] = frame["state"]
            frames.extend(frame["children"])
        return {"domain": projection["domain"], "action": entry["action"], "condition": entry["condition"],
                "parameters": point, "work": work, "state_inputs": inputs}

    @staticmethod
    def compile(model, scratch, identity, facts, resources):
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
    def same_worker(first, second):
        a, b = first["header"], second["header"]
        return (a["domain"] == b["domain"] and a["local_domain"] == b["local_domain"]
                and a["resources"][0]["rank"] == b["resources"][0]["rank"])

    def assemble(self, binding):
        workers = self.observations[binding["workers"]]
        domain = content_id(DigestDomain.WORK, binding["domain"])
        fragments = self.added

        if domain in self.initialized:
            fragments = [
                (origin, shard) for origin, observation in self.observations.items() for shard in observation["shards"]
            ]

        mode = workers["deployment"]["acquisition_mode"]
        fragments = [(origin, shard) for origin, shard in fragments if origin != binding["workers"]
                     and self.observations[origin]["deployment"]["acquisition_mode"] == mode]
        effective = list(binding.get("compiled", workers["shards"]))
        candidates = []

        for position, primary in enumerate(effective):
            inputs = [(origin, shard) for origin, shard in fragments if self.same_worker(primary, shard)]
            current = self.export(primary, f"worker-{domain}-{position}")
            for origin, shard in inputs:
                observed = self.export(shard, "observed")
                joined = self.scratch / "joined.json"
                self.model.run_model("import-templates", joined, current, observed)
                joined.replace(current)
                sources = binding.setdefault("sources", [])

                if origin not in sources:
                    sources.append(origin)

            candidates.append(str(current))

        sources, destination = self.scratch / f"link-{domain}.json", self.scratch / f"linked-{domain}"
        write_json(sources, candidates)
        self.model.run_model("link-templates", destination, sources)
        for position, primary in enumerate(effective):
            rank = primary["header"]["resources"][0]["rank"]
            linked = read_json(destination / f"{rank}.json")
            effective[position] = self.catalog.write_shard(self.directory, f"workers/{domain}/{position}.json", linked)
        binding["compiled"] = effective

    def export(self, shard, name):
        path = self.scratch / (name + ".json")
        if "manifest" in shard:
            write_json(path, self.catalog.read_manifest(shard))
            return path
        body = self.catalog.read_shard(shard)
        body["definitions"].sort(key=lambda definition: definition["id"])
        for position, definition in enumerate(body["definitions"]):
            if definition.pop("id") != position:
                raise ValueError("incremental compilation requires contiguous local definition positions")
        write_json(path, body | shard["header"])
        return path

    def publish(self):
        for binding in self.index["bindings"]:
            self.assemble(binding)

        # Recheck both the saved fragment and any assembled worker now using it.
        for number, (query, shard) in enumerate(self.checks):
            programs = [shard]
            for binding in self.index["bindings"]:
                if binding["workers"] == self.origin or self.origin in binding.get("sources", ()):
                    programs.extend(program for program in binding["compiled"] if self.same_worker(shard, program))

            request = self.scratch / "request.json"
            write_json(request, query)
            for index, program in enumerate(programs):
                library = self.export(program, "readback")
                answer = self.scratch / f"answer-{number}-{index}.json"
                self.model.run_model("query-template", answer, library, request)
                selected = read_json(answer)

                if selected["status"] != "covered" or "observation" not in selected:
                    raise ValueError(f"published program does not answer its original template query: {selected}")

        TemplateCatalog(self.directory, self.index)
        write_json(self.directory / "index.json", self.index)
