"""Bind native PD admission, transfer peers and metadata visibility."""

from collections.abc import Callable, Sequence
from functools import partial
from typing import Any

import torch
from torch.overrides import TorchFunctionMode

from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors
from prologue.integrations.frameworks.sglang.shared.calls import ActionCall

from .calls import CallSegments


class NativeKvTopology:
    def __init__(self, tp: int, pp: int, rank: int, stage: int) -> None:
        self.attn_tp_size = tp
        self.attn_cp_size = 1
        self.attn_cp_rank = 0
        self.pp_size = pp
        self.pp_rank = stage
        self.enable_all_cp_ranks_for_transfer = False
        self.is_mla_backend = False
        self.kv_args = resolve(SYMBOLS.kv_args)()
        self.kv_args.engine_rank = rank

    def prefill_sources(self, tp: int, pp: int, page_size: int, kv_dtype: str) -> Any:
        info = resolve(SYMBOLS.prefill_server_info)(tp, 1, 1, pp, page_size, kv_dtype, False)
        resolve(SYMBOLS.common_kv_manager)._resolve_rank_mapping(self, info)
        return info


class PdPeerBindings:
    def __init__(self, workers: dict[int, dict]) -> None:
        self.workers = workers
        self.sources = {}
        self.destinations = {rank: {} for rank, row in workers.items() if row["mode"] == "prefill"}
        self.infos = {}
        prefill = next(row for row in workers.values() if row["mode"] == "prefill")["parallel"]
        ordered = sorted(
            workers, key=lambda rank: (workers[rank]["parallel"]["pp_rank"], workers[rank]["parallel"]["tp_rank"])
        )

        for target in ordered:
            row = workers[target]
            if row["mode"] != "decode":
                continue

            parallel = row["parallel"]
            mapping = NativeKvTopology(
                parallel["logical_tp"], parallel["logical_pp"], parallel["tp_rank"], parallel["pp_rank"]
            )
            info = mapping.prefill_sources(
                prefill["logical_tp"], prefill["logical_pp"], row["page_size"], row["layout"]["dtype"]
            )
            self.infos[target] = info
            self.sources[target] = [
                rank for tp_rank in info.target_tp_ranks for pp_rank in reversed(info.target_pp_ranks)
                for rank in ordered if workers[rank]["mode"] == "prefill"
                and workers[rank]["parallel"]["tp_rank"] == tp_rank and workers[rank]["parallel"]["pp_rank"] == pp_rank
            ]

            for source in self.sources[target]:
                peers = self.destinations[source]
                peers[target] = f"destination/{len(peers)}"

    def layouts(self, source: int) -> dict[str, dict]:
        return {
            binding: {
                "layout": self.workers[target]["layout"],
                "tp": self.workers[target]["parallel"]["logical_tp"],
                "pp": self.workers[target]["parallel"]["logical_pp"],
            }
            for target, binding in self.destinations.get(source, {}).items()
        }

    def signature(self, local: int) -> list[tuple[Any, ...]]:
        pairs = (
            [(local, target) for target in self.destinations[local]]
            if self.workers[local]["mode"] == "prefill"
            else [(source, local) for source in self.sources[local]]
        )
        result = []

        for source, target in pairs:
            peer = target if source == local else source
            layout = dict(self.workers[peer]["layout"])
            layout.update(start_layer=0, end_layer=layout["end_layer"] - layout["start_layer"])

            # Group position distinguishes unequal-TP shard duties even when every local tensor has the same shape.
            destinations = list(self.destinations[source])
            origins = self.sources[target]
            result.append((
                origins.index(source), len(origins), destinations.index(target), len(destinations), layout,
                self.workers[source]["registration"]["metadata"]["row_bytes"],
                self.workers[target]["registration"]["metadata"]["row_bytes"],
            ))

        return result


class MetadataCalls(TorchFunctionMode):
    def __init__(self, calls: CallSegments, queue: Any) -> None:
        self.calls = calls
        self.buffer = queue.metadata_buffers.bootstrap_room
        self.storage = self.buffer.untyped_storage()._cdata
        self.requests = {entry.metadata_buffer_index: entry.req for entry in queue.queue}

    def __torch_function__(
        self, operation: Callable[..., Any], types: tuple[type, ...],
        args: tuple[Any, ...] = (), kwargs: dict[str, Any] | None = None,
    ) -> Any:
        keywords = {} if kwargs is None else kwargs
        if operation is torch.Tensor.item and args[0].untyped_storage()._cdata == self.storage:
            tensor = args[0]
            row, column = divmod(tensor.storage_offset() - self.buffer.storage_offset(), self.buffer.stride(0))
            if column != 0:
                raise ValueError("native metadata gate reads outside the room field")
            return self.access("read", self.requests[row], operation, args, keywords)
        if operation is torch.Tensor.__setitem__ and args[0] is self.buffer:
            return self.access("write", self.requests[args[1]], operation, args, keywords)
        return operation(*args, **keywords)

    def access(
        self, direction: str, request: Any, operation: Callable[..., Any],
        arguments: tuple[Any, ...], keywords: dict[str, Any],
    ) -> Any:
        work = self.calls.request_work(request)

        # The admission gate inspects current visibility; an ordinary data-read edge would turn it into a wait.
        if direction == "read":
            with self.calls.read("metadata", self.access, work) as query:
                result = operation(*arguments, **keywords)
                query["result"] = bool(result)
                return result

        # Observe the real scalar read or row reset; native code still decides when and how often it runs.
        with self.calls.call(f"metadata.{direction}", self.access, parameters={"members": 1}, work=work):
            self.calls.request_state.note("metadata", direction, [request])
            return operation(*arguments, **keywords)

    # The read and write share this published implementation across adapter package moves.
    access.prologue_implementation = "prologue.integrations.frameworks.sglang.disaggregated_calls.MetadataCalls.access"


class DisaggregatedCalls:
    def __init__(self, calls: CallSegments) -> None:
        self.calls = calls

    @staticmethod
    def create_sender(original: Callable[..., Any], queue: Any, req: Any, num_kv_heads: int | None) -> Any:
        result = original(queue, req, num_kv_heads)
        if result:
            req.disagg_kv_sender._prologue_request = req
        return result

    @staticmethod
    def create_receiver(original: Callable[..., Any], queue: Any, req: Any) -> Any:
        result = original(queue, req)

        # The native queue owns this association; keep the same request through reservation and transfer.
        result.kv_receiver._prologue_request = req
        return result

    def queue(
        self, operation: str, original: Callable[..., Any], owner: Any, *args: Any, host_only: bool=False,
        **kwargs: Any,
    ) -> Any:
        if not self.calls.enabled:
            return original(owner, *args, **kwargs)
        with self.calls.call(operation, original, parameters={}, work=self.calls.scheduler_work(), inputs=owner,
                             host_only=host_only) as frame:
            result = original(owner, *args, **kwargs)
            if operation == "prefill_finish":
                frame.outputs = self.calls.completed(result)
            return result

    def poll(self, original: Callable[..., Any], pollers: Sequence[Any], *args: Any, **kwargs: Any) -> list[int]:
        calls = self.calls
        parent = calls.current.get()
        if not calls.enabled or (parent is not None and parent.operation == "protocol_poll"):
            return original(pollers, *args, **kwargs)

        work = calls.scheduler_work()
        work["context"]["poll_requests"] = [calls.request_id(poller._prologue_request.rid) for poller in pollers]

        # TP/CP polling nests the single-group helper; one envelope retains both reductions without double counting.
        with calls.call("protocol_poll", original, parameters={}, work=work, host_only=True):
            return original(pollers, *args, **kwargs)

    def transferred(self, original: Callable[..., Any], queue: Any, *args: Any, **kwargs: Any) -> Any:
        if not self.calls.enabled:
            return original(queue, *args, **kwargs)

        # The queue retains its entries through gate, commit and reset, so row ownership is stable for this call.
        with (
            self.calls.call(
                "decode_receive", original, parameters={}, work=self.calls.scheduler_work(), host_only=True
            ),
            MetadataCalls(self.calls, queue),
        ):
            return original(queue, *args, **kwargs)

    def preallocate(
        self, original: Callable[..., Any], queue: Any, req: Any, prefix_indices: torch.Tensor | None=None,
        prefix_len: int | None=None, total_prefix_len: int | None=None,
    ) -> Any:
        if not self.calls.enabled:
            return original(queue, req, prefix_indices, prefix_len, total_prefix_len)
        prefix = 0 if prefix_len is None else prefix_len
        total = prefix if total_prefix_len is None else total_prefix_len
        fill = len(req.origin_input_ids) + max(len(req.output_ids) - 1, 0)
        parameters = {
            **BatchTensors.capacity(queue.token_to_kv_pool_allocator, queue.req_to_token_pool),
            "members": 1, "input_tokens": fill - total, "prefix_tokens": prefix, "total_prefix_tokens": total,
        }
        work = self.calls.request_work(req, total, fill)

        with self.calls.call(
            "preallocate", original, parameters=parameters, work=work,
            guards=(["lt", 0, "prefix_tokens"] if prefix else ["eq", "prefix_tokens", 0],),
        ):
            return original(queue, req, prefix_indices, prefix_len, total_prefix_len)

    def read_reservation_indices(self, original: Callable[..., Any], tensor: Any, *args: Any, **kwargs: Any) -> Any:
        calls = self.calls
        frame = calls.current.get()
        if not calls.enabled or frame is None or frame.operation != "decode_reserve":
            return original(tensor, *args, **kwargs)

        slots = frame.inputs.req_to_token_pool.req_to_token
        if tensor.untyped_storage()._cdata != slots.untyped_storage()._cdata:
            return original(tensor, *args, **kwargs)

        # Native serving copies this slice to the host; device-free control sees the same slice in its CPU view.
        work = dict(frame.work)
        parameters = {"elements": tensor.numel(), "element_bytes": tensor.element_size()}
        boundary = ActionCall(
            "reservation_indices", parameters, work, input_use="host",
            implementation="prologue.integrations.frameworks.sglang.disaggregated_calls."
                           "DisaggregatedCalls.read_reservation_indices",
        )

        with calls.separate(boundary.operation, work), calls.boundary(self.read_reservation_indices, boundary):
            return original(tensor, *args, **kwargs)

    def receive(self, original: Callable[..., Any], queue: Any, decode_req: Any) -> Any:
        if not self.calls.enabled:
            return original(queue, decode_req)
        req = decode_req.req
        parameters = {"members": 1}
        work = self.calls.request_work(req)

        with (
            self.calls.request_state.receive(decode_req),
            self.calls.call("kv_commit", original, parameters=parameters, work=work),
        ):
            before = len(req.output_ids)
            result = original(queue, decode_req)
            self.calls.request_state.metadata_values(
                "read", req, req.output_ids[-1] if len(req.output_ids) == before + 1 else None
            )

            return result

    def prepare(self, original: Callable[..., Any], batch: Any) -> Any:
        if not self.calls.enabled:
            return original(batch)
        members = [
            {"id": req.rid, "context_tokens": len(req.prefix_indices), "new_tokens": req.extend_range.length}
            for req in batch.reqs
        ]
        work = self.calls.work(batch, members)
        parameters = BatchTensors.parameters(batch, sum(member["new_tokens"] for member in members))

        with self.calls.call("prebuilt_prepare", original, parameters=parameters, work=work, inputs=batch) as frame:
            result = original(batch)
            frame.tensor_outputs = BatchTensors.boundaries(batch)
        return result

    def batch(
        self, operation: str, original: Callable[..., Any], batch: Any,
        arguments: tuple[Any, ...], keywords: dict[str, Any], *,
        host_only: bool=False, device_tail: bool=False,
    ) -> Any:
        if not self.calls.enabled:
            return original(*arguments, **keywords)
        members = BatchTensors.members(batch)
        parameters = BatchTensors.parameters(batch, sum(member["new_tokens"] for member in members))

        with self.calls.request_state.members(batch), self.calls.call(
            operation, original, parameters=parameters, work=self.calls.work(batch, members),
            host_only=host_only, device_tail=device_tail,
        ) as frame:
            result = original(*arguments, **keywords)
            if operation == "prebuilt_result":
                frame.outputs = self.calls.completed(batch.reqs)

            return result

    def commit(self, original: Callable[..., Any], batch: Any, *args: Any, **kwargs: Any) -> Any:
        # Native cache calls interrupt a CPU loop; token materialization and relay writes follow its last iteration.
        return self.batch("prebuilt_commit", original, batch, (batch, *args), kwargs, device_tail=True)

    def result(self, original: Callable[..., Any], processor: Any, batch: Any) -> Any:
        return self.batch("prebuilt_result", original, batch, (processor, batch), {}, host_only=True)

    def send(
        self, original: Callable[..., Any], scheduler: Any, req: Any, last_chunk: bool=False,
        end_idx: int | None=None,
    ) -> Any:
        if not self.calls.enabled:
            return original(scheduler, req, last_chunk, end_idx)
        limit = min(req.extend_range.end, len(req.origin_input_ids)) if end_idx is None else end_idx
        parameters = {
            "chunk_start": req.start_send_idx, "chunk_limit": limit, "last_chunk": int(last_chunk),
            "page_size": scheduler.token_to_kv_pool_allocator.page_size,
        }

        with self.calls.call(
            "kv_prepare", original, parameters=parameters, work=self.calls.request_work(req), inputs=req,
            guards=(["eq", "last_chunk", int(last_chunk)],),
        ):
            return original(scheduler, req, last_chunk, end_idx)

    def install(self, mode: str) -> None:
        scheduler = SYMBOLS.scheduler + "."
        for name in ("poll_and_all_reduce", "poll_and_all_reduce_attn_cp_tp_group"):
            HookTable.around(f"{SYMBOLS.utils}.{name}", self.poll)

        if mode == "prefill":
            hooks = (
                (SYMBOLS.prefill_bootstrap_queue_create_sender, self.create_sender),

                # Preparation, cache, batch transforms and KV submission are separate child actions.
                (
                    scheduler + "get_next_disagg_prefill_batch_to_run",
                    partial(self.queue, "prefill_select", host_only=True),
                ),
                (scheduler + "get_new_batch_prefill", self.calls.selection.select),
                (scheduler + "process_prefill_chunk", partial(self.queue, "prefill_chunk", host_only=True)),

                # Resource releases and publication are child actions; the remaining loop is CPU work.
                (
                    scheduler + "process_disagg_prefill_inflight_queue",
                    partial(self.queue, "prefill_finish", host_only=True),
                ),
                (scheduler + "send_kv_chunk", self.send),
            )
        else:
            hooks = (
                (
                    SYMBOLS.create_receiver_and_enqueue,
                    self.create_receiver,
                ),
                (
                    scheduler + "get_next_disagg_decode_batch_to_run",
                    partial(self.queue, "decode_select", host_only=True),
                ),
                (scheduler + "update_running_batch", self.calls.selection.select),
                (scheduler + "process_decode_queue", partial(self.queue, "decode_queue")),

                # Cache matching, tensor preparation and commit are child actions; admission only selects requests.
                (scheduler + "get_new_prebuilt_batch", partial(self.queue, "prebuilt_admit", host_only=True)),
                (
                    SYMBOLS.decode_prealloc_queue_pop_preallocated,
                    partial(self.queue, "decode_reserve"),
                ),
                (SYMBOLS.decode_transfer_queue_pop_transferred, self.transferred),
                (SYMBOLS.pre_alloc, self.preallocate),
                ("torch.Tensor.cpu", self.read_reservation_indices),
                (SYMBOLS.commit_transfer_to_req, self.receive),
                (SYMBOLS.schedule_batch_prepare_for_prebuilt, self.prepare),
                (SYMBOLS.schedule_batch_process_prebuilt, self.commit),
                (
                    SYMBOLS.scheduler_batch_result_processor_process_batch_result_prebuilt,
                    self.result,
                ),
            )

        for target, hook in hooks:
            HookTable.around(target, hook)
