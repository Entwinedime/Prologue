"""Instrument native PD registration, reservation and transfer ownership."""

import inspect
from contextvars import ContextVar, copy_context
from functools import partial
from time import CLOCK_MONOTONIC_RAW, clock_gettime_ns

from prologue.common.sglang_contract import sglang_contract
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.registry import resolve, symbols


class ObservedExecutor:
    def __init__(self, executor) -> None:
        self.executor = executor

    def submit(self, operation, *args, **kwargs):

        # Native workers remain native; only the observed caller identity follows each submitted job.
        return self.executor.submit(copy_context().run, operation, *args, **kwargs)


class ReservationSocket:
    def __init__(self, owner, socket, receiver, peer) -> None:
        self.owner, self.socket, self.receiver, self.peer = owner, socket, receiver, peer

    def send_multipart(self, *args, **kwargs):
        return self.owner.send_reservation(self.socket.send_multipart, self.receiver, self.peer, args, kwargs)


class NativeKvScopes:
    def __init__(self, calls, observation=None) -> None:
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

    def update_status(self, original, manager, bootstrap_room, status):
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

    def connect_reservation(self, original, cls, peer):
        socket, lock = original(cls, peer)
        receiver = self.reservation.get()
        if receiver is not None:
            socket = ReservationSocket(self, socket, receiver, peer)
        return socket, lock

    def receive_reservation(self, original, cls, message):
        result = original(cls, message)
        owner = self.observation
        request = owner.description["protocol_requests"].get(str(result.room))
        if owner.selected and request is not None:

            # The receiver inserts the parsed contribution before reading the next reservation.
            self.receipts.append({"request": request, "session": result.mooncake_session_id,
                                  "received_raw_ns": clock_gettime_ns(CLOCK_MONOTONIC_RAW)})
        return result

    def send_reservation(self, original, receiver, peer, args, kwargs):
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
                scope["ports"].append(sglang_contract().signal_boundary(
                    "reservation.ready", scope=scope["id"], interval="call", side="begin",
                ))
                publication = {"request": work["context"]["request"]["id"],
                    "target": [peer["rank_ip"], peer["rank_port"]]}
                scope["reservation_publication"] = publication

                with owner.capture.runtime.service_scope(publication):
                    return original(*args, **kwargs)

    def poll(self, original, transport):
        if not self.calls.enabled:
            return original(transport)

        work = self.calls.request_work(transport._prologue_request)
        with self.calls.read("transport", original, work) as query:
            result = original(transport)
            query["result"] = result
        return result

    def reserve(self, original, receiver, kv_indices, aux_index=None, state_indices=None, decode_prefix_len=None):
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

    def metadata(self, original, buffers, req):
        aliases = self.observation.content.aliases
        if req.bootstrap_room is not None and req.rid in aliases:
            self.reservations[str(req.bootstrap_room)] = {"request": aliases[req.rid],
                "index": req.metadata_buffer_index}
        if self.observation.resource_history is not None:
            self.observation.resource_history.state_binding("metadata", req, req.metadata_buffer_index)
        return original(buffers, req)

    def metadata_allocator(self, original, allocator, size):
        original(allocator, size)
        owner = self.observation
        if owner is not None and owner.resource_history is not None:
            owner.resource_history.bind_field("metadata", allocator)
        self.calls.resources.bind_field("metadata", allocator)

    def manager_init(self, original, manager, *args, **kwargs):
        result = original(manager, *args, **kwargs)
        self.manager = manager
        return result

    def send_chunk(self, original, scheduler, req, *args, **kwargs):
        previous = self.request.set((req, scheduler.token_to_kv_pool_allocator.page_size))
        try:
            return original(scheduler, req, *args, **kwargs)
        finally:
            self.request.reset(previous)

    def enqueue(self, original, queue, item):
        TransferKVChunk = resolve(symbols().transfer_kv_chunk)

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

    def dequeue(self, original, queue):
        self.chunk.set(None)
        item = original(queue)
        if hasattr(item, "_prologue_transfer_key"):
            self.chunk.set(item)
        return item

    @staticmethod
    def transfer_operand(original, values, chunk):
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

    def transfer(self, signature, original, manager, *args, **kwargs):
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
    def payload(scope):
        transfer = scope["native_transfer"]
        transferred_bytes = sum(length for _, _, length in transfer["blocks"])
        scope["service"]["payload"] = {"bytes": transferred_bytes, "direction": "peer_device"}
        scope["parameters"] = {"transfer_bytes": transferred_bytes}

        # State is indexed by logical tokens; the physical transport sends full pages or fixed metadata rows.
        pages = len(transfer.get("source_pages", ()))
        if pages:
            page_bytes, tail = divmod(transferred_bytes, pages)
            if tail or not page_bytes:
                raise ValueError("native KV transport has no complete per-page byte extent")

            scope["arguments"] = {"transfer_bytes": ["mul", "transfer_pages", page_bytes]}
            scope["constants"] = {}
        else:
            scope["arguments"] = {}
            scope["constants"] = {"transfer_bytes": transferred_bytes}

    def transfer_data(self, original, engine, session_id, buffers, peer_buffer_addresses, lengths):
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

    def registration(self):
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

    def timing_document(self):
        if self.manager is not None:
            return {"session": self.manager.engine.session_id, "calls": self.transfer_timings}
        return None

    def install(self):
        HookTable.group({
            symbols().req_to_metadata_idx_allocator_init: self.metadata_allocator,
            symbols().connect_to_bootstrap_server: self.connect_reservation,
            symbols().mooncake_kv_sender_poll: self.poll,
            symbols().mooncake_kv_receiver_poll: self.poll,
            symbols().scheduler_send_kv_chunk: self.send_chunk,
            symbols().mooncake_kv_receiver_send_metadata: self.reserve,
            symbols().fast_queue_put: self.enqueue,
            symbols().fast_queue_get: self.dequeue,
            symbols().mooncake_kv_manager_init: self.manager_init,
        }).install()

        manager = resolve(symbols().device_kv_manager)
        mooncake = resolve(symbols().mooncake_kv_manager)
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
                symbols().common_kv_manager_update_status: self.update_status,
                symbols().transfer_info_from_zmq: self.receive_reservation,
                symbols().metadata_buffers_set_buf: self.metadata,
                symbols().mooncake_transfer_engine_batch_transfer_sync: self.transfer_data,
            }).install()
