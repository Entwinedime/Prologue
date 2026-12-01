"""Index observed graph scopes and their semantic dependency contents."""

import json
from collections import Counter, defaultdict
from hashlib import sha256
from itertools import islice

from prologue.common.io import canonical_utf8
from prologue.verification.core.action_identity import ActionIdentity
from prologue.verification.core.actions import ActionScopes
from prologue.verification.core.graph_ids import by_id


class GraphContents(ActionScopes):
    """Index graph scopes, ports, and causal edges for checks that compare independently built action views."""

    def __init__(self, graph):
        super().__init__(graph)
        self.pools = {}

    @classmethod
    def value_differences(cls, native, predicted, path=""):
        if isinstance(native, dict) and isinstance(predicted, dict):
            for key in sorted(native.keys() | predicted.keys()):
                if key in native and key in predicted:
                    yield from cls.value_differences(native[key], predicted[key], f"{path}/{key}")
                else:
                    yield {"field": f"{path}/{key}", "native": native.get(key), "predicted": predicted.get(key)}
        elif native != predicted:
            yield {"field": path, "native": native, "predicted": predicted}

    @classmethod
    def differences(cls, native, predicted, details=False):
        for path in sorted(native.keys() | predicted.keys()):
            if path not in native or path not in predicted:
                yield "scope_tree", {"scope": path, "native": path in native, "predicted": path in predicted}
                continue
            for field in sorted(native[path].keys() | predicted[path].keys()):
                expected, actual = native[path].get(field), predicted[path].get(field)
                if expected != actual:
                    changes = cls.value_differences(expected, actual)
                    yield field, {"scope": path, "changes": list(changes if details else islice(changes, 3))}

    def control_key(self, root, identity):
        scope = self.scope_by_id[root]
        return json.dumps({"control": {
            **{name: identity[name] for name in ("group", "action", "parameters")},
            **{name: scope[name] for name in ("site", "implementation")},
            "owner": (identity["work"]["continuation"] or {}).get("owner"),
        }}, sort_keys=True)

    def declared_control(self, root):
        scope = self.scope_by_id[root]
        if not scope["bindings"].get("segment", {}).get("host_only", False):
            return False

        ports = {(port["name"], port["direction"]): port for port in scope["ports"]}
        host_ports = len(scope["ports"]) == 2 and ports.keys() == {("call.enter", "input"), ("call.return", "output")}
        for port in scope["ports"]:
            resource = self.resource_by_id[self.event_by_id[port["event"]]["resource"]]
            host_ports &= (resource["kind"] == "thread" and resource["role"] == "control"
                           and port["use"] == "control" and port["relation"] == "control"
                           and not any(port.get(name) for name in ("tensor", "wait", "signal"))
                               and "rendezvous" not in port)

        pieces = self.work[root]
        resource = self.resource_by_id[pieces[0]["resource"]] if len(pieces) == 1 else {}

        # A native declaration licenses shared CPU contents, never hidden children, device work or resource effects.
        if (scope["role"] != "segment" or self.children[root] or not host_ports or len(pieces) != 1
                or pieces[0]["kind"] != "host" or resource.get("kind") != "thread" or resource.get("role") != "control"
                or scope.get("communication") or scope["kv_accesses"] or scope["slot_accesses"]):
            raise ValueError("native host-only declaration contains undeclared execution structure")

        return True

    def structure_key(self, root, identity, controls, contexts):
        key = self.control_key(root, identity)
        return key if key in controls else ActionIdentity.structure_key(identity, contexts)

    def observed_pools(self, raw, registrations, groups):

        # The native session identifies the actual destination independently of the predictor's routing rules.
        targets = sorted({registrations[scope["native_transfer"]["session"]]
                          for scope in raw["scopes"] if "native_transfer" in scope})
        self.pools = {f"destination/{position}": groups[rank] for position, rank in enumerate(targets)}
        bindings = {rank: f"destination/{position}" for position, rank in enumerate(targets)}

        for scope in self.graph["scopes"]:
            if scope["role"] == "kv_transfer":
                expected = set()
                for origin in scope["bindings"]["source_scopes"]:
                    transfer = by_id(raw["scopes"], origin)["native_transfer"]
                    field = "kv_accesses" if transfer["kind"] == "kv" else "slot_accesses"
                    if transfer["kind"] == "kv" and not transfer["source_pages"]:
                        continue

                    destination = bindings[registrations[transfer["session"]]]
                    expected.update(((field, "local", "read"), (field, destination, "write")))

                actual = {(field, access["pool"], access["access"])
                          for field in ("kv_accesses", "slot_accesses") for access in scope[field]}
                if actual != expected:
                    raise ValueError("coarse transfer loses or invents a native payload endpoint")

    def pool(self, name, group):
        return group if name == "local" else self.pools.get(name, name)

    def invocation_bindings(self, root, group):
        order = []
        children = [child for child in self.children[root] if self.scope_by_id[child]["role"] == "kv_transfer"]
        if "evidence" in self.graph:
            entries = {child: next(port["event"] for port in self.scope_by_id[child]["ports"]
                if port["name"] == "call.enter")
                       for child in children}

            # Native service entries are measured CPU calls; graph scope numbering is not an ordering witness.
            children.sort(key=lambda child: self.event_evidence[entries[child]]["time_ns"])

        for child in children:
            scope = self.scope_by_id[child]
            peers = {self.pool(access["pool"], group)
                     for field in ("kv_accesses", "slot_accesses") for access in scope[field]
                         if access["access"] == "write"}

            if not peers:
                continue
            peer, = peers

            # Original synchronous service order supplies a native choice, never a predicted graph or an ordinal peer
            # ID.
            if not order or order[-1] != peer:
                if peer in order:
                    raise ValueError("native transport returns to an already completed destination")
                order.append(peer)

        return {"transport_order": order} if order else {}

    def resource(self, index):
        resource = self.resource_by_id[index]
        return {name: resource[name] for name in ("kind", "role", "rank", "serial")}

    def paths(self, root, group=None):
        children, pending = {}, [root]
        for index in pending:
            children[index] = [scope for scope in self.children[index]
                               if not ActionIdentity.selected(self.scope_by_id[scope], self.root)]
            pending.extend(children[index])
        if any(len(siblings) > 1 for siblings in children.values()):
            def subtree_keys(contents):
                keys = {}
                for index in reversed(pending):
                    descendants = sorted(keys[child] for child in children[index])
                    local = contents[index]
                    keys[index] = (local["role"], local["site"], local["implementation"],
                                   sha256(canonical_utf8([local, descendants])).hexdigest())
                return keys

            # Seed reference labels without using the sibling order we are deriving.
            links = defaultdict(list)
            labels = subtree_keys(self._contents(root, dict.fromkeys(pending, "internal"), group, links=links))
            for index in pending:
                parent = self.scope_by_id[index]["parent"]
                labels[index] = sha256(canonical_utf8([labels.get(parent), labels[index]])).hexdigest()
            aliases = defaultdict(dict)
            for (kind, identity), uses in links.items():
                anchors = sorted((labels[index], port) for index, port in uses)
                aliases[kind][identity] = sha256(canonical_utf8(anchors)).hexdigest()
            keys = subtree_keys(self._contents(root, labels, group, aliases=aliases))
            for siblings in children.values():
                siblings.sort(key=keys.__getitem__)
        paths, pending = {root: "root"}, [root]
        for index in pending:
            for child, scope in enumerate(children[index]):
                paths[scope] = f"{paths[index]}/{child}"
                pending.append(scope)
        return paths

    def serial_tails(self, root):
        scopes = self.paths(root)

        retained = {event for scope in scopes for event in self.events[scope]}
        for scope in scopes:
            for work in self.work[scope]:
                retained.update((work["start"], work["finish"]))
            for port in self.scope_by_id[scope]["ports"]:
                retained.add(port["event"])
                if "wait" in port:
                    retained.add(port["wait"]["begin"])

                if "rendezvous" in port:
                    retained.add(port["rendezvous"])

            for access in self.scope_by_id[scope]["kv_accesses"] + self.scope_by_id[scope]["slot_accesses"]:
                retained.update((access["start"], access["finish"]))

        tails = {}
        for event in retained:
            resource = self.event_by_id[event]["resource"]
            if not self.resource_by_id[resource]["serial"]:
                continue

            previous = tails.get(resource)
            if (
                previous is None
                or self.event_evidence[event]["order"] > self.event_evidence[previous]["order"]
            ):
                tails[resource] = event

        return tails

    def completion_boundaries(self, root, *, named_only=False):
        ports = self.scope_by_id[root]["ports"]
        result = [{"at": {"port": port["name"], "direction": port["direction"]}, "event": port["event"]}
            for port in ports]

        if named_only:
            return result

        named_resources = {self.event_by_id[port["event"]]["resource"] for port in ports}
        tails = self.serial_tails(root)
        for resource, event in sorted(tails.items()):
            names = sorted((port["name"], port["direction"]) for port in ports
                           if self.event_by_id[port["event"]]["resource"] == resource)
            if names:
                name, direction = names[0]
                identity = {"port": name, "direction": direction}
            else:
                identity = {key: self.resource_by_id[resource][key] for key in ("kind", "role")}
                if sum(all(self.resource_by_id[peer][key] == value for key, value in identity.items())
                       for peer in tails.keys() - named_resources) != 1:
                    raise ValueError(f"scope {root} ({self.scope_by_id[root]['site']}) resource tail {identity} "
                                     "has no unique named interface or resource role")

            # A semantic resource identity selects a tail; native thread/stream IDs never cross the run boundary.
            result.append({"at": {"resource": identity}, "event": event})

        return result

    def host_tails(self, root):
        graph = self.graph
        ports = self.scope_by_id[root]["ports"]
        if "evidence" in graph:
            tails = self.serial_tails(root)
        else:
            tails = {self.event_by_id[port["event"]]["resource"]: port["event"] for port in ports
                     if port["name"].startswith("resource.exit/")}

        named = {port["event"] for port in ports
                 if not port["name"].startswith(("resource.enter/", "resource.exit/"))}
        host_finishes = {piece["finish"] for piece in self.work[root] if piece["kind"] == "host"}
        scope = tuple(self.scope_by_id[root][field] for field in ("role", "site", "implementation"))
        identities = {}

        for lane, tail in tails.items():
            resource = self.resource_by_id[lane]
            if resource["kind"] == "thread" and tail not in named and tail in host_finishes:
                identities[tail] = (*scope, resource["role"])

        return identities

    def boundary_event(self, root, selector):
        ports = self.scope_by_id[root]["ports"]
        identity = selector.get("resource", selector)
        if "port" in identity:
            port, = [port for port in ports
                if (port["name"], port["direction"]) == (identity["port"], identity["direction"])]
            if "resource" not in selector:
                return port["event"]

            resource = self.event_by_id[port["event"]]["resource"]
            candidates = [port for port in ports if port["name"].startswith("resource.exit/")
                          and self.event_by_id[port["event"]]["resource"] == resource]
        else:
            named_resources = {self.event_by_id[port["event"]]["resource"] for port in ports
                               if not port["name"].startswith(("resource.enter/", "resource.exit/"))}
            candidates = [port for port in ports if port["name"].startswith("resource.exit/")
                          and self.event_by_id[port["event"]]["resource"] not in named_resources
                          and all(self.resource_by_id[self.event_by_id[port["event"]]["resource"]][key] == value
                                  for key, value in identity.items())]

        if len(candidates) > 1:
            raise ValueError("execution resource tail has an ambiguous semantic interface")
        return candidates[0]["event"] if candidates else None

    def snapshot(self, root, group):
        paths = self.paths(root, group)
        return {paths[index]: contents for index, contents in self._contents(root, paths, group).items()}

    def _contents(self, root, paths, group, *, links=None, aliases=None):
        # Relative versions and alias partitions survive different addresses and allocation histories.
        versions = {}
        for index in paths:
            for port in self.scope_by_id[index]["ports"]:
                if port["use"] == "data" and (tensor := port.get("tensor")):
                    storage = tensor["storage"]
                    versions[storage] = min(versions.get(storage, tensor["version"]), tensor["version"])

        tables = aliases if aliases is not None else defaultdict(dict)
        channel_origins = {}
        for index in paths:
            if communication := self.scope_by_id[index].get("communication"):
                channel = communication["channel"]
                channel_origins[channel] = min(channel_origins.get(channel, communication["order"]),
                    communication["order"])

        result = {}
        for index in paths:
            if links is not None:
                tables.clear()

            def alias(kind, identity, anchor, *, index=index):
                if links is not None:
                    links[kind, identity].append((index, anchor))
                table = tables[kind]
                return table.setdefault(identity, len(table))

            def owner(identity, *, index=index):
                if (links is not None or aliases is not None) and identity == index:
                    return "self"
                return paths.get(identity, "external")

            scope = self.scope_by_id[index]
            contents = {name: scope[name] for name in ("role", "site", "implementation", "parameters")}
            if index != root and (row := scope.get("row_call")):
                contents["row_call"] = {**row, "request": scope["work"]["members"][0]["id"]}

            contents["weights"] = scope["bindings"].get("weights")
            ports = {}
            for port in sorted(scope["ports"], key=lambda value: (value["name"], value["direction"])):

                # These ports are added during action cutting; cross-action serial frontiers need their own check.
                if index == root and port["name"].startswith(("resource.enter/", "resource.exit/")):
                    continue
                boundary = {name: port[name] for name in ("use", "relation")}
                resource = self.event_by_id[port["event"]]["resource"]
                name = f"{port['direction']}:{port['name']}"
                boundary["resource"] = {**self.resource(resource), "alias": alias("resource", resource, (name, "port"))}

                if "wait" in port:
                    waited = port["wait"]["resource"]
                    boundary["wait_resource"] = {**self.resource(waited),
                                                 "alias": alias("resource", waited, (name, "wait"))}

                boundary["rendezvous"] = "rendezvous" in port
                if tensor := port.get("tensor"):
                    boundary["tensor"] = {"dtype": tensor["dtype"], "shape": tensor["shape"]}
                    if packing := tensor.get("packing"):
                        boundary["tensor"]["packing"] = {key: packing[key] for key in ("table", "slices")}

                    # Metadata describes layout; its runtime buffer lifecycle is not a graph data dependency.
                    if port["use"] == "data":
                        storage = tensor["storage"]
                        boundary["tensor"].update(
                            storage_alias=alias("storage", storage, name),
                            version=tensor["version"] - versions[storage],
                            writer=owner(tensor["writer"]), allocation=owner(tensor["allocation"]),
                            buffer=tensor["buffer"],
                        )

                ports[name] = boundary

            contents["ports"] = ports

            for field in ("kv_accesses", "slot_accesses"):
                accesses = []
                for access in scope[field]:
                    value = {name: value for name, value in access.items() if name not in {"start", "finish", "rule"}}
                    value["pool"] = self.pool(value["pool"], group)
                    accesses.append(value)

                contents[field] = accesses

            communication = scope.get("communication")
            if communication:

                # Tensor ports and execution edges supply the evidence for agreements and service order.
                communication = {name: value for name, value in communication.items()
                    if name not in {"agreements", "ordered_service"}}
                channel = communication["channel"]
                communication = {**communication, "channel": alias("channel", channel, ""),
                    "order": communication["order"] - channel_origins[channel]}

            contents["communication"] = communication
            work = Counter()
            for item in self.work[index]:
                service = {"kind": item["kind"], "resource": self.resource(item["resource"]),
                           "repeat_count": item.get("repeat_count", 1)}
                if "copy" in item:
                    service["copy"] = item["copy"]

                work[json.dumps(service, sort_keys=True)] += 1

            contents["work"] = dict(work)
            result[index] = contents

        return result
