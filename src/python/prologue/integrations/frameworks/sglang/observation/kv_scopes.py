"""Instrument native PD registration, reservation and transfer ownership."""

import inspect
from collections import defaultdict
from collections.abc import Callable, Mapping, Sequence
from concurrent.futures import Executor, Future
from contextlib import AbstractContextManager
from contextvars import ContextVar, copy_context
from functools import partial
from inspect import Signature
from pathlib import Path
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns
from typing import TYPE_CHECKING, Any, TypeVar

from prologue.common.capture import JsonObject
from prologue.common.io import read_json
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.shared.layouts import KvBufferAddresses, MhaKvLayout

if TYPE_CHECKING:
    import zmq

    from prologue.integrations.frameworks.sglang.observation.observers import SGLangObservation
    from prologue.integrations.frameworks.sglang.observation.serving import ServingCuts


T = TypeVar("T")


class ObservedExecutor:
    def __init__(self, executor: Executor) -> None:
        self.executor = executor

    def submit(self, operation: Callable[..., T], *args: Any, **kwargs: Any) -> Future[T]:

        # Native workers remain native; only the observed caller identity follows each submitted job.
        return self.executor.submit(copy_context().run, operation, *args, **kwargs)


class ReservationSocket:
    def __init__(self, owner: "NativeKvScopes", socket: "zmq.Socket", receiver: Any, peer: JsonObject) -> None:
        self.owner, self.socket, self.receiver, self.peer = owner, socket, receiver, peer

    def send_multipart(self, *args: Any, **kwargs: Any) -> Any:
        return self.owner.send_reservation(self.socket.send_multipart, self.receiver, self.peer, args, kwargs)


class NativeKvScopes:
    def __init__(self, calls: "ServingCuts", observation: "SGLangObservation | None" = None) -> None:
        self.calls = calls
        self.observation = observation
        self.chunk = ContextVar("native_kv_chunk", default=None)
        self.service = ContextVar("native_kv_service", default=None)
        self.request = ContextVar("native_kv_request", default=None)
        self.reservation = ContextVar("native_kv_reservation", default=None)
        self.manager = None
        self.reservations = {}
        self.receipts = []
        self.states = []
        self.transfer_timings = []

    def update_status(self, original: Callable[..., Any], manager: Any, bootstrap_room: int, status: int) -> Any:
        owner = self.observation
        request = owner.description["protocol_requests"].get(str(bootstrap_room))
        if not owner.selected or request is None:
            return original(manager, bootstrap_room, status)

        # Source rooms are known before profiler activation; warmup rooms are absent from this submission map.
        record = {"request": request}
        with owner.capture.runtime.service_scope(record):
            record["before"] = manager.request_status.get(bootstrap_room)
            result = original(manager, bootstrap_room, status)
            record["after"] = manager.request_status.get(bootstrap_room)

        self.states.append(record)
        return result

    def connect_reservation(
        self, original: Callable[..., Any], cls: type[Any], peer: JsonObject,
    ) -> tuple["zmq.Socket | ReservationSocket", AbstractContextManager[object]]:
        socket, lock = original(cls, peer)
        receiver = self.reservation.get()
        if receiver is not None:
            socket = ReservationSocket(self, socket, receiver, peer)
        return socket, lock

    def receive_reservation(self, original: Callable[..., Any], cls: type[Any], message: list[bytes]) -> Any:
        result = original(cls, message)
        owner = self.observation
        request = owner.description["protocol_requests"].get(str(result.room))
        if owner.selected and request is not None:

            # The receiver inserts the parsed contribution before reading the next reservation.
            self.receipts.append({"request": request, "session": result.mooncake_session_id,
                                  "received_raw_ns": clock_gettime_ns(CLOCK_MONOTONIC_RAW)})
        return result

    def send_reservation(
        self, original: Callable[..., Any], receiver: Any, peer: JsonObject, args: tuple[Any, ...],
        kwargs: dict[str, Any],
    ) -> Any:
        work = self.calls.request_work(receiver._prologue_request)
        work["context"]["reservation_peer"] = receiver.bootstrap_infos.index(peer)
        owner = self.observation

        with self.calls.separate("kv_reservation", work):
            if owner is None:
                with self.calls.native_call("kv_reservation", original, work=work):
                    return original(*args, **kwargs)

            with owner.call("kv_reservation", original, parameters={}, work=work) as call:
                scope = call.record
                scope["bindings"]["action"] = True

                # Remote visibility can begin as soon as the complete payload is handed to the socket.
                scope["ports"].append({"name": "reservation.ready", "direction": "output", "use": "signal",
                                       "boundary": {"scope": scope["id"], "interval": "call", "side": "begin"}})
                publication = {"request": work["context"]["request"]["id"],
                    "target": [peer["rank_ip"], peer["rank_port"]]}
                scope["reservation_publication"] = publication

                with owner.capture.runtime.service_scope(publication):
                    return original(*args, **kwargs)

    def poll(self, original: Callable[..., Any], transport: Any) -> Any:
        if not self.calls.enabled:
            return original(transport)

        work = self.calls.request_work(transport._prologue_request)
        with self.calls.read("transport", original, work) as query:
            result = original(transport)
            query["result"] = result
        return result

    def reserve(
        self, original: Callable[..., Any], receiver: Any, kv_indices: Any, aux_index: int | None = None,
        state_indices: Any = None, decode_prefix_len: int | None = None,
    ) -> Any:
        owner = self.observation
        request = receiver._prologue_request
        if owner is not None:
            if owner.resource_history is not None:
                owner.resource_history.state_binding("metadata", request, aux_index)
            if request.rid in self.calls.aliases:
                self.reservations[str(receiver.bootstrap_room)] = {"request": self.calls.request_id(request.rid),
                    "index": aux_index}

        if not self.calls.enabled:
            return original(receiver, kv_indices, aux_index, state_indices, decode_prefix_len)

        work = {"context": {"request": self.calls.progress((request,))[0]}}
        with self.calls.call("kv_reserve", original, parameters={"transfer_pages": len(kv_indices)}, work=work):
            previous = self.reservation.set(receiver)
            try:
                return original(receiver, kv_indices, aux_index, state_indices, decode_prefix_len)
            finally:
                self.reservation.reset(previous)

    def metadata(self, original: Callable[..., Any], buffers: Any, req: Any) -> Any:
        aliases = self.observation.content.aliases
        if req.bootstrap_room is not None and req.rid in aliases:
            self.reservations[str(req.bootstrap_room)] = {"request": aliases[req.rid],
                "index": req.metadata_buffer_index}
        if self.observation.resource_history is not None:
            self.observation.resource_history.state_binding("metadata", req, req.metadata_buffer_index)
        return original(buffers, req)

    def metadata_allocator(self, original: Callable[..., Any], allocator: Any, size: int) -> None:
        original(allocator, size)
        owner = self.observation
        if owner is not None and owner.resource_history is not None:
            owner.resource_history.bind_field("metadata", allocator)
        self.calls.resources.bind_field("metadata", allocator)

    def manager_init(self, original: Callable[..., Any], manager: Any, *args: Any, **kwargs: Any) -> Any:
        result = original(manager, *args, **kwargs)
        self.manager = manager
        return result

    def send_chunk(self, original: Callable[..., Any], scheduler: Any, req: Any, *args: Any, **kwargs: Any) -> Any:
        previous = self.request.set((req, scheduler.token_to_kv_pool_allocator.page_size))
        try:
            return original(scheduler, req, *args, **kwargs)
        finally:
            self.request.reset(previous)

    def enqueue(self, original: Callable[..., Any], queue: Any, item: Any) -> Any:
        TransferKVChunk = resolve(SYMBOLS.transfer_kv_chunk)

        owner = self.observation
        if not self.calls.enabled or not isinstance(item, TransferKVChunk):
            return original(queue, item)
        request, page_size = self.request.get()
        begin = request.start_send_idx // page_size * page_size
        end = min(begin + len(item.prefill_kv_indices) * page_size, len(request.origin_input_ids))
        work = self.calls.request_work(request, begin, end)
        parameters = {"transfer_pages": len(item.prefill_kv_indices), "transfer_tokens": end - begin,
            "last_chunk": int(item.is_last_chunk)}

        # FastQueue uses a reentrant condition: publish the completed marker before a consumer can take the task.
        with queue._cond:
            with self.calls.auxiliary():
                item._prologue_transfer_key = [self.calls.request_id(request.rid), begin, end, bool(item.is_last_chunk)]

            with self.calls.call(
                "kv_enqueue", original, parameters=parameters, work=work,
                guards=(
                    ["eq", "last_chunk", parameters["last_chunk"]],
                    ["lt", 0, "transfer_pages"] if len(item.prefill_kv_indices) else ["eq", "transfer_pages", 0],
                ),
            ):
                if owner is not None:
                    call = owner.capture.scopes[owner.capture.current.get()]
                    item._prologue_submission = call["id"]
                    call["native_kv_chunk"] = {
                        "room": item.room, "source_pages": item.prefill_kv_indices.tolist(),
                        "metadata_index": item.prefill_aux_index, "request_slot": int(request.req_pool_idx) - 1,
                    }

                return original(queue, item)

    def dequeue(self, original: Callable[..., Any], queue: Any) -> Any:
        self.chunk.set(None)
        item = original(queue)
        if hasattr(item, "_prologue_transfer_key"):
            self.chunk.set(item)
        return item

    @staticmethod
    def transfer_operand(
        original: Callable[..., Any], values: Mapping[str, Any], chunk: Any,
    ) -> tuple[str, list[object]]:
        if original.__name__ == "send_aux":
            peer = values["req"].mooncake_session_id
            geometry = [len(values["dst_aux_ptrs"])]
        else:
            peer = values["mooncake_session_id"]
            pages = (values["prefill_kv_indices"], values["dst_kv_indices"])

            # Absolute pool positions can differ. Preserve the shape that controls page coalescing.
            geometry = [(indices - indices[0]).tolist() if len(indices) else [] for indices in pages]
            geometry.append(len(values["dst_kv_ptrs"]))
            peer_fields = ("dst_tp_rank", "dst_attn_tp_size", "dst_kv_item_len")
            geometry.extend(values[name] for name in peer_fields if name in values)

        return peer, [*chunk._prologue_transfer_key, original.__qualname__, geometry]

    def transfer(
        self, signature: Signature, original: Callable[..., int], manager: Any, *args: Any, **kwargs: Any,
    ) -> int:
        owner = self.observation
        chunk = self.chunk.get()
        active = self.calls.enabled if owner is None else owner.active and owner.selected
        if not active or chunk is None:
            return original(manager, *args, **kwargs)

        arguments = signature.bind(manager, *args, **kwargs)
        arguments.apply_defaults()
        values = arguments.arguments
        peer, key = self.transfer_operand(original, values, chunk)
        if owner is None:
            begin = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
            result = original(manager, *args, **kwargs)
            end = clock_gettime_ns(CLOCK_MONOTONIC_RAW)
            if result == 0:
                self.transfer_timings.append({"session": peer, "key": key, "interval_ns": [begin, end]})
            return result

        if "executor" in values:
            values["executor"] = ObservedExecutor(values["executor"])

        with owner.capture.call(
            "kv_transfer", original.__qualname__, f"{original.__module__}.{original.__qualname__}",
            parent=chunk._prologue_submission, service={"kind": "transfer", "role": "kv_transport", "executions": []},
        ) as call:
            call.record["submitted_by"] = chunk._prologue_submission
            call.record["native_transfer"] = {
                "kind": "metadata" if original.__name__ == "send_aux" else "kv", "blocks": [],
                "session": peer, "timing_key": key,
            }

            if original.__name__ != "send_aux":
                call.record["native_transfer"].update(
                    source_pages=values["prefill_kv_indices"].tolist(), target_pages=values["dst_kv_indices"].tolist(),
                )
            else:
                call.record["native_transfer"].update(
                    room=values["req"].room, source_index=values["prefill_aux_index"],
                        target_index=values["req"].dst_aux_index,
                )

                # The submitted request owns both metadata endpoints; interpretation only resolves their physical rows.
                member, = call.record["work"]["members"]
                call.record["work"].update({f"metadata/{mode}": [member["id"]] for mode in ("read", "write")})

            previous = self.service.set(call.record)
            try:
                result = original(*arguments.args, **arguments.kwargs)
                if result != 0:
                    raise RuntimeError(f"native KV service failed: {original.__qualname__}: {result}")
            finally:
                self.service.reset(previous)

        # Publish observed geometry after the measured service returns so processing the evidence adds no cost.
        self.payload(call.record)
        return result

    @staticmethod
    def payload(scope: JsonObject) -> None:
        transfer = scope["native_transfer"]
        transferred_bytes = sum(length for _, _, length in transfer["blocks"])
        scope["service"]["payload"] = {"bytes": transferred_bytes, "direction": "peer_device"}
        scope["parameters"] = {"transfer_bytes": transferred_bytes}

        # State is indexed by logical tokens; the physical transport sends full pages or fixed metadata rows.
        pages = len(transfer.get("source_pages", ()))
        if pages:
            page_bytes = transferred_bytes // pages

            scope["arguments"] = {"transfer_bytes": ["mul", "transfer_pages", page_bytes]}
            scope["constants"] = {}
        else:
            scope["arguments"] = {}
            scope["constants"] = {"transfer_bytes": transferred_bytes}

    def transfer_data(
        self, original: Callable[..., int], engine: Any, session_id: str, buffers: Sequence[int],
        peer_buffer_addresses: Sequence[int], lengths: Sequence[int],
    ) -> int:
        call = self.service.get()
        if call is None:
            return original(engine, session_id, buffers, peer_buffer_addresses, lengths)

        execution = {}
        with self.observation.capture.lock:
            call["native_transfer"]["blocks"].extend([
                [int(source), int(target), int(length)]
                for source, target, length in zip(buffers, peer_buffer_addresses, lengths, strict=True)
            ])
            call["service"]["executions"].append(execution)

        with self.observation.capture.runtime.service_execution(call["id"], execution):
            return original(engine, session_id, buffers, peer_buffer_addresses, lengths)

    def registration(self) -> JsonObject | None:
        if self.manager is None:
            return None
        args = self.manager.kv_args
        return {
            "session": self.manager.engine.session_id,
            "control_endpoint": [self.manager.local_ip, self.manager.rank_port],
            "pointers": [int(value) for value in args.kv_data_ptrs],
            "lengths": [int(value) for value in args.kv_data_lens],
            "page_bytes": [int(value) for value in args.kv_item_lens],
            "metadata": {
                "pointers": [int(value) for value in args.aux_data_ptrs],
                "lengths": [int(value) for value in args.aux_data_lens],
                "row_bytes": [int(value) for value in args.aux_item_lens],
                "reservations": self.reservations,
            },
        }

    def timing_document(self) -> JsonObject | None:
        if self.manager is not None:
            return {"session": self.manager.engine.session_id, "calls": self.transfer_timings}
        return None

    def install(self) -> None:
        HookTable.group({
            SYMBOLS.req_to_metadata_idx_allocator_init: self.metadata_allocator,
            SYMBOLS.connect_to_bootstrap_server: self.connect_reservation,
            SYMBOLS.mooncake_kv_sender_poll: self.poll,
            SYMBOLS.mooncake_kv_receiver_poll: self.poll,
            SYMBOLS.scheduler_send_kv_chunk: self.send_chunk,
            SYMBOLS.mooncake_kv_receiver_send_metadata: self.reserve,
            SYMBOLS.fast_queue_put: self.enqueue,
            SYMBOLS.fast_queue_get: self.dequeue,
            SYMBOLS.mooncake_kv_manager_init: self.manager_init,
        }).install()

        manager = resolve(SYMBOLS.device_kv_manager)
        mooncake = resolve(SYMBOLS.mooncake_kv_manager)
        for cls, method in (
            (manager, "send_kvcache"),
            (mooncake, "send_kvcache_slice"),
            (mooncake, "send_aux"),
        ):
            HookTable.around(
                f"{cls.__module__}.{cls.__qualname__}.{method}",
                partial(self.transfer, inspect.signature(getattr(cls, method))),
            )

        if self.observation is not None:
            HookTable.group({
                SYMBOLS.common_kv_manager_update_status: self.update_status,
                SYMBOLS.transfer_info_from_zmq: self.receive_reservation,
                SYMBOLS.metadata_buffers_set_buf: self.metadata,
                SYMBOLS.mooncake_transfer_engine_batch_transfer_sync: self.transfer_data,
            }).install()


class NativeKvFacts:
    def __init__(self, directory: Path, rank: int) -> None:
        self.directory = directory
        self.recording = read_json(directory / f"rank-{rank}.json")
        self.registrations = {}

    def registration(self, recording: JsonObject) -> tuple[JsonObject, KvBufferAddresses, JsonObject]:
        observed = recording["registration"]
        layout = MhaKvLayout.read(recording["layout"])
        buffers = KvBufferAddresses(
            layout, recording["page_size"], observed["pointers"], observed["lengths"], observed["page_bytes"],
        )
        return recording["parallel"], buffers, observed["metadata"]

    @staticmethod
    def metadata_accesses(parent: JsonObject, remote: str) -> list[JsonObject]:
        member, = parent["work"]["members"]

        accesses = []
        for pool, mode in (("local", "read"), (remote, "write")):
            key = f"metadata/{mode}"
            accesses.append({
                "space": "slot", "pool": pool, "field": "metadata", "access": mode,
                "members": key, "requests": [member["id"]], "interval": "service",
            })

        # Native senders independently publish the same request's first token; the receiver joins their completions.
        accesses[-1]["publication"] = "first-token"
        return accesses

    @staticmethod
    def logical_regions(
        buffers: KvBufferAddresses, address: int, length: int, pages: Mapping[int, int], member: JsonObject,
    ) -> list[tuple[int, JsonObject, int, int]]:
        page_size = buffers.page_size
        begin = member["context_tokens"]
        end = begin + member["new_tokens"]
        regions = []

        for region in buffers.regions(address, length):
            token = region["token_begin"]
            while token < region["token_end"]:
                page, offset = divmod(token, page_size)
                count = min(region["token_end"] - token, page_size - offset)
                logical = begin + pages[page] * page_size + offset
                stop = min(logical + count, end)

                if logical < stop:
                    regions.append((region["layer"], region["slice"], logical, stop))
                token += count

        return regions

    def accesses(self, scope: JsonObject) -> list[JsonObject]:
        transfer = scope["native_transfer"]
        parent = self.recording["scopes"][scope["submitted_by"]]
        target_rank, target, _ = self.registrations[transfer["session"]]
        remote = self.destinations[target_rank["rank"]]

        if transfer["kind"] == "metadata":
            return self.metadata_accesses(parent, remote)
        member, = parent["work"]["members"]
        source = self.registrations[self.recording["kv_session"]][1]
        positions = {endpoint: {int(page): index for index, page in enumerate(transfer[f"{endpoint}_pages"])}
                     for endpoint in ("source", "target")}

        intervals = defaultdict(list)
        for source_address, target_address, length in transfer["blocks"]:
            for pool, access, buffers, address, pages in (
                ("local", "read", source, source_address, positions["source"]),
                (remote, "write", target, target_address, positions["target"]),
            ):
                for layer, byte_slice, begin, end in self.logical_regions(buffers, address, length, pages, member):
                    key = pool, access, layer, byte_slice["token_bytes"], byte_slice["begin"], byte_slice["end"]
                    intervals[key].append((begin, end))

        result = []
        for (pool, access, layer, width, first, last), ranges in sorted(intervals.items()):
            for begin, end in self._merge_kv_intervals(ranges):
                value = {
                    "space": "kv", "pool": pool, "layer": layer, "access": access, "interval": "service",
                    "slice": {"token_bytes": width, "begin": first, "end": last},
                    "regions": [{"request": member["id"], "begin": begin, "end": end}],
                    "rule": {"begin": "context_tokens", "end": ["add", "context_tokens", "new_tokens"]},
                }
                adjacent = result and all(
                    result[-1][key] == value[key] for key in ("pool", "layer", "access", "regions")
                )
                if adjacent and result[-1]["slice"]["token_bytes"] == width and result[-1]["slice"]["end"] == first:
                    result[-1]["slice"]["end"] = last
                else:
                    result.append(value)

        return result

    @staticmethod
    def _merge_kv_intervals(ranges: list[tuple[int, int]]) -> list[tuple[int, int]]:
        merged: list[tuple[int, int]] = []
        for begin, end in sorted(ranges):
            if merged and begin <= merged[-1][1]:
                merged[-1] = merged[-1][0], max(merged[-1][1], end)
            else:
                merged.append((begin, end))
        return merged

    def connect_metadata(self, facts: JsonObject) -> None:
        raw = self.recording["scopes"]
        transfers = [scope for scope in raw if scope.get("native_transfer", {}).get("kind") == "metadata"]
        if not transfers:
            return

        writers = defaultdict(list)
        for scope in facts["scopes"]:
            for access in scope["slot_accesses"]:
                if (access["pool"], access["field"], access["access"]) == ("local", "metadata", "write"):
                    for request in access["requests"]:
                        writers[request].append(access["finish"])

        for transfer in transfers:
            reader, = [access for access in facts["scopes"][transfer["id"]]["slot_accesses"]
                       if access["pool"] == "local" and access["access"] == "read"]
            request, = reader["requests"]
            completed, = writers[request]

            # This registered row consumes the invocation's data; the edge declares dataflow, not a runtime fence.
            facts["dependencies"].append({"source": completed, "target": reader["start"], "kind": "state"})

    def document(self) -> JsonObject:
        transfers = [scope for scope in self.recording["scopes"] if "native_transfer" in scope]
        if not transfers:
            return self.recording

        # The target registration is independent native evidence; source pointer arithmetic cannot invent its layout.
        pools = self.directory / self.recording.get("kv_pool_directory", "kv-pools")
        for path in sorted(pools.glob("*.json")):
            recording = read_json(path)
            session = recording["registration"]["session"]
            self.registrations[session] = self.registration(recording)

        # Canonical peer positions come from actual transfer endpoints, not a second run of native routing code.
        targets = {scope["native_transfer"]["session"] for scope in transfers}
        ordered = sorted(
            (self.registrations[session][0] for session in targets),
            key=lambda parallel: (parallel["pp_rank"], parallel["tp_rank"]),
        )
        self.destinations = {parallel["rank"]: f"destination/{index}" for index, parallel in enumerate(ordered)}

        for scope in transfers:
            scope["state_accesses"] = self.accesses(scope)

        # KV and metadata have different inputs; retain each service and expose only the chunk's final completion.
        chunks = defaultdict(list)
        for scope in transfers:
            chunks[scope["submitted_by"]].append(scope)
        for parent, services in chunks.items():
            services.sort(key=lambda scope: scope["host_interval"]["begin_counter"])

            self.recording["scopes"][parent]["ports"].append({
                "name": "transfer.complete", "direction": "output", "use": "signal",
                "boundary": {"scope": services[-1]["id"], "interval": "service", "side": "end"},
            })

        return self.recording

    def protocol_timings(self) -> JsonObject | None:
        recording = self.recording
        if (
            recording["environment"]["implementation"]["disaggregation_mode"] == "null"
            or recording["kv_session"] is None
        ):
            return None

        reservations, transfers = [], []
        for scope in recording["scopes"]:
            if "reservation_publication" in scope:
                reservations.append(scope["reservation_publication"])
            if "native_transfer" in scope:
                parent = scope["submitted_by"]
                member, = recording["scopes"][parent]["work"]["members"]
                transfer = scope["native_transfer"]
                transfers.append({
                    "request": member["id"], "chunk": parent, "kind": transfer["kind"],
                    "destination": transfer["session"], "end_raw_ns": scope["host_interval"]["end_raw_ns"],
                })

        return {
            "session": recording["kv_session"], "endpoint": recording["kv_endpoint"],
            "states": recording["protocol_states"], "reservations": reservations, "transfers": transfers,
            "receipts": recording["reservation_receipts"],
        }
