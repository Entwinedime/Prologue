"""Read a fixed, portable pair of template and service-cost publications."""

import re
from collections import Counter
from dataclasses import dataclass
from functools import cached_property
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from uuid import uuid4

from prologue.common.cost import cost_identity
from prologue.common.io import DigestDomain, canonical_utf8, content_id, read_json, write_json
from prologue.common.sglang_contract import sglang_contract


def asset_path(directory, name):
    path = Path(name)
    resolved = (directory / path).resolve()
    if path.is_absolute() or not resolved.is_relative_to(directory):
        raise ValueError(f"asset reference escapes its library: {name}")
    return resolved


def template_projection(template):
    try:
        return _template_projection(template)
    except (KeyError, IndexError, AttributeError, TypeError) as error:
        raise ValueError("invalid template library fields or references") from error


def _template_projection(template):
    if "schema_version" not in template:
        for entry in template["entries"]:
            sglang_contract().require_action(entry["action"])
        return template
    if template.keys() != {"kind", "schema_version", "sglang_contract_digest", "objects", "entry_index", "bindings",
                           "import_receipts"}:
        raise ValueError("template library fields differ from the schema")
    if (type(template["schema_version"]) is not int or template["schema_version"] != 2
            or template.get("kind") != "template_library"
            or template["sglang_contract_digest"] != sglang_contract().shared_digest):
        raise ValueError("unsupported template library or SGLang declaration")

    objects = template["objects"]
    domains = {"definitions": DigestDomain.TEMPLATE, "interfaces": DigestDomain.INTERFACE,
               "frames": DigestDomain.TEMPLATE_FRAME, "entries": DigestDomain.MANIFEST}
    if objects.keys() != domains.keys():
        raise ValueError("template library object tables differ from the schema")
    fields = {
        "definitions": {"schema_version", "interface_id", "parameters", "graph", "child_slots"},
        "interfaces": {"schema_version", "parameters", "ports", "resource_slots", "state_slots", "comm_groups",
                       "boundary_effects", "boundary_aliases", "causality"},
        "frames": {"schema_version", "definition_id", "interface_id", "resource_slots", "pool_slots", "group_slots",
                   "child_bindings"},
        "entries": {"kind", "abi_id", "action_kind", "branch_tag", "interface_id", "guard", "frame_id"},
    }
    for table, domain in domains.items():
        for address, document in objects[table].items():
            if document.keys() != fields[table] or content_id(domain, document) != address:
                raise ValueError(f"template object differs from its content address: {address}")
    if template["entry_index"] != sorted(objects["entries"]):
        raise ValueError("template entry index differs from its object table")
    for frame in objects["frames"].values():
        if objects["definitions"][frame["definition_id"]]["interface_id"] != frame["interface_id"]:
            raise ValueError("template frame and definition have different interfaces")
        if frame["interface_id"] not in objects["interfaces"]:
            raise ValueError("template frame has an unknown interface")
        if any(child["frame_id"] not in objects["frames"] for child in frame["child_bindings"]):
            raise ValueError("template frame has an unknown child binding")
    for entry in objects["entries"].values():
        frame = objects["frames"][entry["frame_id"]]
        if entry["kind"] != "template_entry" or frame["interface_id"] != entry["interface_id"]:
            raise ValueError("template entry and frame have different interfaces")
    bindings = template["bindings"]
    if bindings.keys() != {"sources", "overlaps", "member_interfaces", "projection_entries", "projection_digest",
                           "legacy_projection"}:
        raise ValueError("template bindings differ from the schema")
    projection = bindings["legacy_projection"]
    if content_id(DigestDomain.SHARED, projection) != bindings.get("projection_digest"):
        raise ValueError("template projection differs from its content digest")
    _check_projection(projection, objects, bindings)
    _check_receipts(template["import_receipts"], objects)
    return projection


def _check_receipts(receipts, objects):
    keys = {"source_library_digest", "source_entry_id", "target_binding_id", "interface_id", "certificate_digest",
            "imported_entry_id"}
    if not isinstance(receipts, list):
        raise ValueError("expected an array of import receipts")
    for row in receipts:
        if (not isinstance(row, dict) or row.keys() != keys | {"schema_version"}
                or type(row["schema_version"]) is not int or row["schema_version"] != 2
                or any(not isinstance(row[key], str) or not re.fullmatch(r"[0-9a-f]{64}", row[key]) for key in keys)):
            raise ValueError("malformed version 2 import receipt")
        entry = objects["entries"][row["imported_entry_id"]]
        frame = objects["frames"][row["target_binding_id"]]
        if (entry["frame_id"] != row["target_binding_id"] or entry["interface_id"] != row["interface_id"]
                or "rebinding" not in frame["pool_slots"]):
            raise ValueError("import receipt has no matching local certified entry")


def _index(value, count):
    if type(value) is not int or not 0 <= value < count:
        raise ValueError("template index is outside its local table")
    return value


def _strict_equal(left, right):
    if type(left) is not type(right):
        return False
    if isinstance(left, dict):
        return left.keys() == right.keys() and all(_strict_equal(value, right[key]) for key, value in left.items())
    if isinstance(left, list):
        return len(left) == len(right) and all(_strict_equal(a, b) for a, b in zip(left, right, strict=True))
    return left == right


def _check_definition(definition):
    def endpoint(row):
        child, imported = row["child"], row["imported"]
        if type(imported) is not bool or (imported and child is not None):
            raise ValueError("invalid local template endpoint")
        if child is None:
            count = len(definition["imports" if imported else "events"])
        else:
            count = len(definition["children"][_index(child, len(definition["children"]))]["contract"]["exports"])
        _index(row["event"], count)

    lanes = len(definition["resources"])
    for resource in (*definition["events"], *definition["imports"]):
        _index(resource, lanes)
    for row in definition["exports"]:
        endpoint(row)
    for row in definition["work"]:
        _index(row["resource"], lanes)
    for table, start, finish in (("work", "start", "finish"), ("kv_accesses", "start", "finish"),
                                 ("slot_accesses", "start", "finish"), ("edges", "source", "target"),
                                 ("member_edges", "source", "target")):
        for row in definition.get(table, ()):
            endpoint(row[start])
            endpoint(row[finish])
    for port in definition["ports"]:
        endpoint(port["event"])
        if "rendezvous" in port:
            endpoint(port["rendezvous"])
        if "wait" in port:
            _index(port["wait"]["resource"], lanes)
            endpoint(port["wait"]["begin"])
    for call in definition["children"]:
        for row in call["imports"]:
            endpoint(row)
    mapped = definition.get("map_members")
    if mapped is not None:
        slots = {_index(row["child_slot"], len(definition["children"])) for row in mapped["body"]
                 if row["child_slot"] is not None}
    else:
        slots = set()
    if definition.get("empty_members_no_effects") is True and (
        mapped is None or len(slots) != len(definition["children"])
    ):
        raise ValueError("empty member semantics require a map without fixed children")


def _check_projection(projection, objects, bindings):
    definitions = projection["definitions"]
    resources = projection["resources"]
    abi = projection["domain"]["implementation"]["framework_revision"]

    for definition in definitions:
        _check_definition(definition)

    def check_frame(projected, address, *, root=False):
        frame = objects["frames"][address]
        definition = definitions[_index(projected["definition"], len(definitions))]
        if not root and "map_members" in definition:
            raise ValueError("member maps are supported only at the root")
        for index in projected["resources"]:
            _index(index, len(resources))
        if any(type(value) is bool for value in _expression_tokens(projected["guard"]["extents"])) or any(
            type(value) is bool for rule in projected["guard"]["branches"] for value in _expression_tokens(rule)
        ):
            raise ValueError("template guard requires integer expressions")
        definition_object = objects["definitions"][frame["definition_id"]]
        keys = {"definition", "communication", "children"}
        local = {key: value for key, value in projected.items() if key not in keys}
        graph = {key: value for key, value in definition.items() if key not in {"parameters", "children"}}
        if not all(_strict_equal(left, right) for left, right in (
            (frame["pool_slots"], local), (frame["resource_slots"], projected["resources"]),
            (frame["group_slots"], projected.get("communication", {})), (definition_object["graph"], graph),
            (definition_object["parameters"], definition["parameters"]),
        )):
            raise ValueError("template projection disagrees with the addressed frame or definition")
        children = zip(projected["children"], frame["child_bindings"], definition["children"],
                       definition_object["child_slots"], strict=True)
        for index, (child, bound, call, declared) in enumerate(children):
            name = f"child/{index}"
            child_object = objects["frames"][bound["frame_id"]]
            expected = {"name": name, "interface_id": child_object["interface_id"],
                        **{key: call[key] for key in ("arguments", "imports", "contract")}}
            if "row_call" in call:
                expected["member"] = call["row_call"]
            if (not _strict_equal(expected, declared) or bound["name"] != name
                    or not _strict_equal(bound.get("rebinding"), child.get("rebinding"))):
                raise ValueError("template projection disagrees with an addressed child")
            check_frame(child, bound["frame_id"])

    sources = {}
    groups = {}
    member_cases = {}
    for projected, address in zip(projection["entries"], bindings["projection_entries"], strict=True):
        entry = objects["entries"][address]
        sglang_contract().require_action(projected["action"])
        if (not _strict_equal(entry["abi_id"], abi) or entry["action_kind"] != projected["action"]
                or not _strict_equal(entry["branch_tag"], projected["condition"])
                or not _strict_equal(entry["guard"], projected["frame"]["guard"])):
            raise ValueError("template projection disagrees with the addressed entry")
        check_frame(projected["frame"], entry["frame_id"], root=True)
        groups.setdefault((entry["action_kind"], canonical_utf8(entry["branch_tag"])), []).append(address)
        definition = definitions[projected["frame"]["definition"]]
        if definition.get("empty_members_no_effects") is True:
            member_cases[address] = (definition["map_members"]["input"], entry["interface_id"])
        sources.setdefault(address, set()).update(
            content_id(DigestDomain.SHARED, row) for row in projected["observations"]
        )
    expected_sources = {
        address: {content_id(DigestDomain.SHARED, row) for row in rows} for address, rows in bindings["sources"].items()
    }
    if sources != expected_sources or sources.keys() != objects["entries"].keys():
        raise ValueError("template projection disagrees with the addressed entry sources")
    _check_overlap(bindings["overlaps"], groups)
    cases = bindings["member_interfaces"]
    if cases.keys() != member_cases.keys():
        raise ValueError("template member interfaces differ from the projected entries")
    for address, (input_name, interface) in member_cases.items():
        empty, populated = cases[address]
        for row, flag in ((empty, True), (populated, False)):
            if (row.keys() != {"input", "empty", "interface_id"} or row["empty"] is not flag
                    or row["input"] != input_name or row["interface_id"] not in objects["interfaces"]):
                raise ValueError("invalid addressed member interface")
        if populated["interface_id"] != interface:
            raise ValueError("nonempty member interface differs from the entry")


def _expression_tokens(value):
    if isinstance(value, list):
        for nested in value:
            yield from _expression_tokens(nested)
    else:
        yield value


def _check_overlap(rows, groups):
    if not isinstance(rows, list):
        raise ValueError("template overlaps must be an array")
    addresses = {}
    expected = 0
    for group, entries in groups.items():
        counts = Counter(entries)
        expected += (len(entries) ** 2 - sum(count ** 2 for count in counts.values())) // 2
        addresses.update((address, (group, count)) for address, count in counts.items())
    observed = Counter()
    budget = False
    for row in rows:
        if row == {"status": "unproven_template", "reason": "candidate pair budget"} and not budget:
            budget = True
            continue
        if row.keys() != {"first", "second", "status"} or row["status"] not in (
            "equivalent", "disjoint", "unproven_template"
        ):
            raise ValueError("invalid template overlap qualification")
        first, second = row["first"], row["second"]
        left, left_count = addresses[first]
        right, right_count = addresses[second]
        observed[first, second] += 1
        if first >= second or left != right or observed[first, second] > left_count * right_count:
            raise ValueError("overlap does not name a local candidate pair")
    if budget != (expected > 4096) or observed.total() != min(expected, 4096):
        raise ValueError("template overlaps differ from the local candidate pairs")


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

    def __init__(self, directory, index):
        self.directory = directory
        self.observations = index["observations"]
        self.body_digests = {}
        self.bindings = {}

        for binding in index["bindings"]:
            key = cost_identity(binding["domain"])
            if key in self.bindings:
                raise ValueError(f"template publication has conflicting worker bindings for {binding['domain']}")
            if {binding["workers"], *binding["imports"], *binding.get("sources", ())} - self.observations.keys():
                raise ValueError("worker binding refers to an unpublished observation")

            self.bindings[key] = binding

    @staticmethod
    def write_shard(directory, name, template, *, sampling=None):
        projection = template_projection(template)
        manifest = None
        if projection is not template:
            key = content_id(DigestDomain.MANIFEST, template)
            manifest = f"manifests/{key}.json"
            write_json(directory / manifest, template, replace=False)
        template = projection
        header = {key: template[key] for key in ("domain", "local_domain", "resources")}
        body = {key: value for key, value in template.items() if key not in header and key != "definitions"}
        references = []

        for position, definition in enumerate(template["definitions"]):
            key = content_id(DigestDomain.TEMPLATE, definition)
            path = directory / "definitions" / (key + ".json")
            write_json(path, definition, replace=False)

            references.append({"id": position, "object": key})

        # Frames keep their observed positions; equivalent roles point to one immutable definition.
        write_json(directory / name, body | {"definitions": references})
        shard = {"body": name, "header": header}
        if manifest is not None:
            shard["manifest"] = manifest
        if sampling is not None:
            shard["sampling"] = str(Path(name).with_suffix("")) + "-sampling.json"
            write_json(directory / shard["sampling"], sampling, replace=False)

        return shard

    def read_manifest(self, shard, *, projection=False):
        path = asset_path(self.directory, shard["manifest"])
        document = read_json(path)
        if content_id(DigestDomain.MANIFEST, document) != path.stem:
            raise ValueError("published template library differs from its content address")
        view = template_projection(document)
        return view if projection else document

    def read_shard(self, shard):
        body = read_json(asset_path(self.directory, shard["body"]))
        for position, definition in enumerate(body["definitions"]):
            if "object" in definition:
                key = definition["object"]
                path = asset_path(self.directory / "definitions", key + ".json")
                value = read_json(path)
                if content_id(DigestDomain.TEMPLATE, value) != key:
                    raise ValueError(f"published template definition differs from its content address: {key}")
                body["definitions"][position] = value | {"id": definition["id"]}
        return body

    @classmethod
    def publish(cls, directory, observations, bindings, *, model=None):
        records = {}
        manifests = {}
        for ordinal, (identity, (deployment, paths)) in enumerate(observations.items()):
            shards = []
            for role, (path, sampling) in enumerate(paths):
                name = f"bodies/{ordinal}/{role}.json"
                recipe = read_json(sampling) if sampling is not None else None
                shard = cls.write_shard(directory, name, read_json(path), sampling=recipe)
                shards.append(shard)
                if "manifest" in shard:
                    manifests[shard["manifest"]] = shard["header"]["domain"]

            records[identity] = {"deployment": deployment, "shards": shards}

        if manifests:
            if model is None:
                from prologue.host.runtime.native import NativeEngineRunner

                model = NativeEngineRunner(None, 60)
            with TemporaryDirectory(dir=directory) as temporary:
                scratch = Path(temporary)
                demand = scratch / "query.json"
                for index, (manifest, domain) in enumerate(manifests.items()):
                    # The native read validates the entire document before selecting an action.
                    write_json(demand, {"domain": domain, "action": "", "condition": {}, "parameters": {}})
                    model.run_model("query-template", scratch / f"{index}.json", directory / manifest, demand)

        document = {"bindings": bindings, "observations": records}
        cls(directory, document)
        write_json(directory / "index.json", document, replace=False)

    def select(self, domain):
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
            [asset_path(self.directory, shard.get("manifest", shard["body"])) for shard in shards],
            definitions if definitions.is_dir() else None, [shard["header"] for shard in shards],
            len(workers["shards"]), workers["deployment"], recordings,
        )

    def sampling_sources(self):
        for identity, observation in self.observations.items():
            for shard in observation["shards"]:
                if "sampling" in shard:
                    yield identity, read_json(asset_path(self.directory, shard["sampling"]))

    def program_identity(self, binding):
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
    def publish(cls, directory, observations, bindings, costs, *, model=None):
        from prologue.host.performance.fitting import FittedCosts

        directory = directory.resolve()
        if directory.exists():
            raise FileExistsError(directory)
        directory.parent.mkdir(parents=True, exist_ok=True)

        # Make both libraries visible together. A failed import leaves no partially readable release.
        with TemporaryDirectory(dir=directory.parent, prefix=".publish-") as temporary:
            staged = Path(temporary) / "release"
            TemplateCatalog.publish(staged / "templates", observations, bindings, model=model)
            FittedCosts.publish(staged / "performance", costs)
            write_json(staged / "release.json", {
                "id": uuid4().hex, "templates": "templates/index.json", "costs": "performance/costs.json",
            })
            staged.rename(directory)

        return cls(directory)

    def __init__(self, directory):
        self.root = directory.resolve()
        self.directory = self.root
        pointer = self.root / "current.json"

        if pointer.is_file():
            current = read_json(pointer)["release"]
            self.directory = asset_path(self.root, current)
        manifest = self.directory / "release.json"

        if not manifest.exists() and self.directory == self.root and (not self.root.exists() or all(
            path.name in {".library.lock", ".pending.json", "releases"} for path in self.root.iterdir()
        )):
            self.identity = None
            self.catalog = None
            self.costs = None
            return

        published = read_json(manifest)
        self.identity = published["id"]
        self.catalog = asset_path(self.directory, published["templates"])
        self.costs = asset_path(self.directory, published["costs"])

    @cached_property
    def templates(self):
        if self.catalog is None:
            return TemplateCatalog(self.directory, {"bindings": [], "observations": {}})
        return TemplateCatalog(self.catalog.parent, read_json(self.catalog))

    @cached_property
    def cost_identities(self):
        if self.costs is None:
            return {}
        return {
            content_id(DigestDomain.WORK, group["domain"]):
            content_id(DigestDomain.BUILD_STEP, [group["definitions"], group["models"]])
            for group in read_json(self.costs)["domains"]
        }

    def summarize(self) -> dict:
        """Describe the templates a reader can select and the ranges of the published cost models."""
        templates = self.templates
        bindings = []
        definitions = set()

        for binding in templates.bindings.values():
            selected = templates.select(binding["domain"])
            active = set()
            for path in selected.paths:
                if path.parent == templates.directory / "manifests":
                    shard = {"manifest": path.relative_to(templates.directory)}
                    document = templates.read_manifest(shard, projection=True)
                else:
                    document = template_projection(read_json(path))
                for definition in document["definitions"]:
                    key = definition.get("object")
                    active.add(key if key is not None else content_id(DigestDomain.TEMPLATE, definition))

            definitions.update(active)

            workers = []
            for header in selected.headers[:selected.worker_count]:
                rank = header["resources"][0]["rank"]
                roles = header["domain"]["worker_roles"]
                workers.append({"rank": rank, "roles": [role["parallel"] for role in roles.values()
                                                       if role["representative"] == rank]})

            bindings.append({"domain": binding["domain"], "workers": workers, "templates": len(active),
                             "recordings": list(selected.recordings)})

        costs = read_json(self.costs) if self.costs is not None else {"domains": [], "sample_recordings": []}
        coverage = []
        for domain in costs["domains"]:
            families = Counter()
            extents = {}
            for model in domain["models"]:
                families[model["family"]] += 1
                for axis, (low, high) in model["bounds"].items():
                    left, right = extents.get(axis, (low, high))
                    extents[axis] = [min(left, low), max(right, high)]

            # Extents describe the collection. Individual models retain their own possibly disjoint coverage.
            coverage.append({"domain": domain["domain"], "models": len(domain["models"]),
                             "families": dict(families), "feature_extents": extents})

        return {"release": self.identity, "template_count": len(definitions), "bindings": bindings,
                "cost_domains": coverage, "sample_tables": len(costs["sample_recordings"]),
                "cost_recordings": sorted({origin for origins in costs["sample_recordings"] for origin in origins})}
