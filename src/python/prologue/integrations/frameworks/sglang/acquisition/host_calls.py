"""Pair native host calls and PD notifications before measuring their service intervals."""

from collections import defaultdict
from collections.abc import Iterable, Iterator, Mapping, Sequence

from prologue.common.capture import JsonObject
from prologue.common.cost import cost_identity

from .contracts import batch_cost_axes

BatchGeometry = tuple[str, tuple[tuple[int, str], ...]]
CallSite = tuple[str, str, str]
CallIdentity = tuple[str, str, str, str]
LocalCallIdentity = tuple[str, str, str, BatchGeometry]


class NativeHostCalls:
    batch_roles = {"run_batch", "launch", "output_prepare", "output_skip"}
    local_batch_axes = {"batch.members", "batch.query_tokens"}

    def __init__(self, scopes: Sequence[JsonObject]) -> None:
        self.scopes = scopes
        self.calls = {0: None}
        self.children = defaultdict(list)
        self.batch_of = {0: None}
        self.batches = defaultdict(list)
        self.batch_geometry = {}
        self.dimensions = {0: {}}

        for scope in scopes[1:]:
            identity, parent = scope["id"], scope["parent"]
            if parent not in self.calls or "service" in scope or scope.get("device_only"):
                continue

            self.calls[identity] = self.identity(scope)
            self.children[parent].append(identity)
            self.batch_of[identity] = self.batch_of[parent]
            dimensions = self.dimensions[parent]
            self.dimensions[identity] = dimensions | scope["dimensions"] if "dimensions" in scope else dimensions

            if scope["role"] == "run_batch":
                self.batch_of[identity] = identity
                self.batches[self.batch_key(scope)].append(identity)
                self.batch_geometry[identity] = batch_cost_axes(scope["work"]["members"])

    @staticmethod
    def batch_key(scope: JsonObject) -> BatchGeometry:
        work = scope["work"]
        members = tuple((row["new_tokens"], row["phase"]) for row in work["members"])
        return work["phase"], members

    @classmethod
    def identity(cls, scope: JsonObject) -> CallIdentity:
        role, work = scope["role"], scope["work"]
        detail = None
        if role in cls.batch_roles:
            detail = [work["phase"], [{k: v for k, v in m.items() if k != "slot"} for m in work["members"]]]

        elif role == "segment":
            detail = [work["continuation"], scope["bindings"]["condition"]]
        elif role in {
            "invocation",
            "query",
            "host_read",
            "batch_transform",
            "cache_match",
            "cache_insert",
            "kv_reservation",
        }:
            detail = work.get("context")
        elif role == "metadata_collective":
            detail = [scope["parameters"], scope["bindings"]["condition"], work["context"].get("poll_requests")]
        elif role in {"transfer_send", "transfer_receive"}:
            detail = [work["context"]["message"], scope["bindings"]["dtype"]]
        elif role in {"transfer_send_wait", "transfer_receive_wait", "signal_wait"}:
            context = work["context"]
            producer = context["producer"]
            detail = [
                context["device_wait"],
                context.get("wait_stream"),
                producer.get("record_stream"),
                producer["message"],
            ]
        elif role == "stream_wait":
            detail = work["context"]["streams"]
        elif role == "signal_record":
            detail = work["context"]["record_stream"]
        elif role == "gather":
            detail = scope["bindings"].get("collective")

        return role, scope["implementation"], scope["site"], cost_identity(detail)

    def index(
        self,
        paths: dict[tuple[int, CallSite | CallIdentity], int],
        typed: set[CallSite],
    ) -> dict[tuple[int, CallIdentity, str | CallIdentity | None, tuple[CallIdentity, ...]], list[int]]:
        routes = {0: 0}
        indexed = defaultdict(list)
        for identity, call in self.calls.items():
            if identity == 0:
                continue
            scope = self.scopes[identity]
            parent = scope["parent"]

            # Exact matches retain the enclosing batch context as part of the call route.
            component = call if scope["role"] in self.batch_roles else call[:3]
            route = routes[identity] = paths.setdefault((routes[parent], component), len(paths) + 1)
            arguments = cost_identity(scope.get("parameters")) if call[:3] in typed else self.calls[parent]
            indexed[route, call, arguments, self.child_keys(identity)].append(identity)

        return indexed

    def local_call(self, identity: int) -> CallIdentity | LocalCallIdentity:
        call = self.calls[identity]
        if call[0] in self.batch_roles:
            return *call[:3], self.batch_key(self.scopes[identity])
        return call

    def child_keys(self, identity: int, *, local: bool = False) -> tuple[CallIdentity | LocalCallIdentity, ...]:
        key = self.local_call if local else self.calls.__getitem__
        return tuple(key(child) for child in self.children[identity])

    def exact_pairs(self, observed: "NativeHostCalls") -> tuple[dict[int, int], int]:
        paths = {}
        typed = {(s["role"], s["implementation"], s["site"]) for s in observed.scopes if "parameters" in s}
        measured = observed.index(paths, typed)

        # Polling may change multiplicity. Each physical call can service at most one detailed call.
        pairs = {
            left: right
            for key, source in self.index(paths, typed).items()
            for left, right in zip(source, measured.get(key, ()), strict=False)
        }
        return pairs, len(self.calls) - 1 - len(pairs)

    def local_pairs(self, observed: "NativeHostCalls", exact: dict[int, int]) -> dict[int, int]:
        used_source = {self.batch_of[scope] for scope in exact}
        used_target = {observed.batch_of[scope] for scope in exact.values()}
        pairs = {}
        for key, source in self.batches.items():
            targets = observed.batches.get(key, ())
            left = (scope for scope in source if scope not in used_source)
            right = (scope for scope in targets if scope not in used_target)
            for original, timed in zip(left, right, strict=False):
                self.pair_subtree(observed, original, timed, pairs)

        # Match local leaf work independently of the scheduling identities around it.
        source = self.leaf_operands(exact.keys() | pairs.keys())
        targets = observed.leaf_operands(set(exact.values()) | set(pairs.values()))
        for key, scopes in source.items():
            pairs.update(zip(scopes, targets.get(key, ()), strict=False))
        return pairs

    def leaf_operands(self, used: set[int]) -> dict[tuple[CallSite, CallSite | None, tuple[object, ...]], list[int]]:
        indexed = defaultdict(list)
        for identity, call in self.calls.items():
            if identity in used or call is None or self.children[identity]:
                continue

            scope = self.scopes[identity]
            parent = self.calls[scope["parent"]]
            if call[0] == "batch_transform":
                operands = scope["work"]["context"]["operation"], cost_identity(scope["parameters"])
            elif call[0] == "host_read":
                condition = scope["bindings"].get("condition")
                if condition is None:
                    continue
                operands = self.detached_batch(scope), cost_identity(condition), cost_identity(scope["parameters"])
            elif call[0] == "segment":
                geometry = self.detached_batch(scope)
                parameters = scope.get("parameters")
                if geometry is None and not parameters:
                    continue

                boundary = scope["work"]["continuation"]
                physical = geometry if geometry is not None else cost_identity(parameters)
                operands = (
                    boundary["owner"],
                    boundary["entry"],
                    boundary["exit"],
                    cost_identity(scope["bindings"]["condition"]),
                    physical,
                )
            elif call[0] == "query":
                context = scope["work"].get("context")
                if not isinstance(context, dict) or "query" not in context or "read" not in context:
                    continue
                operands = (
                    context["query"],
                    cost_identity(context["read"]),
                    cost_identity(scope.get("parameters") or {}),
                )
            else:
                continue

            indexed[call[:3], parent[:3] if parent else None, operands].append(identity)
        return indexed

    def detached_batch(self, scope: JsonObject) -> BatchGeometry | None:
        if scope["role"] == "host_read":
            return self.batch_key(scope)

        parent = self.scopes[scope["parent"]]
        work = parent["work"]
        members = work.get("members")
        if (
            self.batch_of[scope["id"]] is None
            and parent["role"] == "invocation"
            and "phase" in work
            and members
            and all({"new_tokens", "phase"} <= member.keys() for member in members)
        ):
            return self.batch_key(parent)
        return None

    def pair_subtree(self, observed: "NativeHostCalls", original: int, timed: int, pairs: dict[int, int]) -> None:
        work = [(original, timed)]
        for source, target in work:
            if self.local_call(source) != observed.local_call(target) or self.child_keys(
                source, local=True
            ) != observed.child_keys(target, local=True):
                continue

            measured = observed.scopes[target]
            if "parameters" in measured and measured["parameters"] != self.scopes[source].get("parameters"):
                continue
            pairs[source] = target
            work.extend(zip(self.children[source], observed.children[target], strict=True))

    def local_features(
        self,
        scope: JsonObject,
        features: JsonObject,
        observed: "NativeHostCalls",
        aligned_scopes: dict[int, int],
    ) -> JsonObject | None:
        sources = scope["bindings"]["source_scopes"]
        if len(sources) != 1 or sources[0] not in aligned_scopes:
            return None

        (source,) = sources
        timed = aligned_scopes[source]
        measured_scope = observed.scopes[timed]
        slots = {
            access["members"]: access["requests"]
            for access in scope["slot_accesses"]
            if (access["space"], access["pool"]) == ("slot", "local")
        }

        # Runtime pairing proves timing ownership. Mutable operands also need a native witness on both sides.
        if len(slots) != len(scope["slot_accesses"]) or slots != measured_scope.get("slot_operands", {}):
            return None

        axes = features["axes"]
        stateful = bool(scope["kv_accesses"])
        if not axes and not stateful:
            return features

        # The timing trace records both enclosing tensor sizes and explicit local operands.
        parameters = observed.dimensions[timed] | measured_scope.get("parameters", {})
        param_axes = {"parameter." + name: value for name, value in parameters.items()}
        if axes and not stateful and axes.items() <= param_axes.items():
            return features

        source_batch = self.batch_of[source]
        target_batch = observed.batch_of[timed]
        if source_batch is None:
            geometry = (
                observed.detached_batch(measured_scope) if measured_scope["role"] in {"segment", "host_read"} else None
            )
            if stateful or geometry is None:
                return None

            phase, members = geometry
            tokens = sum(count for count, _ in members)
            measured = {
                "batch.members": len(members),
                "batch.query_tokens": tokens,
                "parameter.members": len(members),
                "parameter.input_tokens": tokens,
            }
            return features if axes and phase == features["phase"] and axes.items() <= measured.items() else None

        if target_batch is None or not self.local_batch_axes <= axes.keys():
            return None

        original = self.scopes[source_batch]["work"]
        measured = observed.scopes[target_batch]["work"]
        if features["phase"] != original["phase"] or original["phase"] != measured["phase"]:
            return None

        geometry = self.batch_geometry[source_batch]
        if stateful and not geometry.keys() <= axes.keys():
            return None
        if not axes.items() <= (param_axes | geometry).items():
            return None

        # Runtime-aligned calls publish their own batch coordinates, including the measured KV context.
        timed_axes = param_axes | observed.batch_geometry[target_batch]
        return features | {"axes": {name: timed_axes[name] for name in axes}}


class PdNotificationSamples:
    def __init__(self, observations: Mapping[int, JsonObject]) -> None:
        addresses = {tuple(row["endpoint"]): rank for rank, row in observations.items()}
        sessions = {row["session"]: rank for rank, row in observations.items()}

        self.states, self.chunks = {}, defaultdict(dict)
        self.reservations, self.receipts = defaultdict(dict), defaultdict(dict)
        self.senders = defaultdict(set)
        self.destinations, self.published_to = defaultdict(set), defaultdict(set)

        for rank, observation in observations.items():
            self.record_states(rank, observation["states"])
            for row in observation["reservations"]:
                recipient = addresses.get(tuple(row["target"]))
                key = rank, row["request"]
                self.published_to[key].add(recipient)
                self.reservations[recipient, row["request"]][rank] = row["begin_raw_ns"]

            for row in observation["receipts"]:
                publisher = sessions.get(row["session"])
                if publisher is not None:
                    self.receipts[rank, row["request"]][publisher] = row["received_raw_ns"]

            for row in observation["transfers"]:
                key = rank, row["request"]
                ends = self.chunks[key]
                ends[row["chunk"]] = max(ends.get(row["chunk"], 0), row["end_raw_ns"])

                if row["kind"] == "metadata":
                    recipient = sessions.get(row["destination"])
                    self.destinations[key].add(recipient)
                    self.senders[recipient, row["request"]].add(rank)

    def record_states(self, rank: int, rows: Iterable[JsonObject]) -> None:
        for row in rows:
            state = row["after"]
            if state not in (2, 4) or state == row["before"]:
                continue
            key = rank, row["request"], state
            begin, end = row["begin_raw_ns"], row["end_raw_ns"]
            lower, upper = self.states.get(key, (begin, end))
            self.states[key] = max(lower, begin), min(upper, end)

    def prerequisites(self, key: tuple[int, str], state: int) -> Sequence[tuple[int, int] | None]:
        _, request = key
        if key in self.chunks:
            reservations = self.reservations[key]
            destinations = self.destinations[key]
            if not destinations or None in destinations or destinations != reservations.keys():
                return ()

            times = self.receipts[key] if state == 2 else self.chunks[key]
            if state == 2 and times.keys() != reservations.keys():
                return ()
            return [(time, time) for time in times.values()]

        if state == 4 and (senders := self.senders[key]) and senders == self.published_to[key]:
            return [self.states.get((sender, request, 4)) for sender in senders]
        return ()

    @staticmethod
    def sample(
        operation: str,
        request: str,
        completion: tuple[int, int],
        prerequisites: Sequence[tuple[int, int] | None],
        **identity: object,
    ) -> JsonObject:
        bounds = None
        if prerequisites and None not in prerequisites:
            # Both operands are observed on the same RAW clock. Subtract only the service after the latest cause.
            low = max(0, completion[0] - max(upper for _, upper in prerequisites))
            high = completion[1] - max(lower for lower, _ in prerequisites)

            bounds = low, high

        return {
            "operation": operation,
            "request": request,
            "dependencies": len(prerequisites),
            "duration_bounds_ns": bounds,
            **identity,
        }

    def intervals(self, rank: int) -> Iterator[JsonObject]:
        for (recipient, request), receipts in self.receipts.items():
            if recipient != rank:
                continue
            for publisher, received in receipts.items():
                sent = self.reservations[recipient, request].get(publisher)
                prerequisites = () if sent is None else ((sent, sent),)
                yield self.sample(
                    "kv_reservation_received", request, (received, received), prerequisites, publisher=publisher
                )

        for (actor, request, state), completion in self.states.items():
            if actor != rank or (state == 2 and (rank, request) not in self.chunks):
                continue
            operation = "kv_ready" if state == 2 else "kv_success"
            yield self.sample(operation, request, completion, self.prerequisites((rank, request), state))
