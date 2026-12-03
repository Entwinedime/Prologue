"""Observe scheduler, page-table and disaggregated KV lifecycles."""

from collections.abc import Callable, Iterable, Iterator
from contextlib import AbstractContextManager, contextmanager, nullcontext
from typing import TYPE_CHECKING, Any

import torch
from torch.overrides import TorchFunctionMode

from prologue.common.capture import JsonObject
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors, DecisionClocks
from prologue.integrations.frameworks.sglang.shared.calls import ActionCall, CallFrame, CallSegments
from prologue.integrations.frameworks.sglang.shared.configuration import ParallelGroups
from prologue.integrations.frameworks.sglang.shared.disaggregated_calls import DisaggregatedCalls
from prologue.integrations.frameworks.sglang.shared.resources import ResourceCalls
from prologue.integrations.frameworks.sglang.shared.selection import AllocationABI, BatchSelection
from prologue.integrations.frameworks.sglang.shared.transport import HostReads, MetadataCollectives
from prologue.integrations.runtimes.pytorch.capture import TensorUpload

if TYPE_CHECKING:
    from prologue.integrations.frameworks.sglang.observation.call_ports import NativeModelObservation


class ReceiverTableCopies(TorchFunctionMode):
    cut = ("row_copy", "request_to_token.row_copy", "torch.Tensor.__setitem__")

    def __init__(self, cuts: "ServingCuts", batch: Any, work: JsonObject) -> None:
        self.cuts = cuts
        self.table = batch.req_to_token_pool.req_to_token
        self.work = work
        self.writes: list[JsonObject] = []

    def geometry(self, target: torch.Tensor, index: slice, source: torch.Tensor) -> tuple[JsonObject, int, int]:

        slot, begin = divmod(source.storage_offset() - self.table.storage_offset(), self.table.stride(0))
        start, end, _ = index.indices(target.numel())
        count = source.numel()

        position = len(self.writes)
        return {"slot": slot, "source": [begin, begin + count], "target": [start, end]}, count, position

    def __torch_function__(
        self, operation: Callable[..., Any], types: tuple[type, ...], args: tuple[Any, ...] = (),
        kwargs: dict[str, Any] | None = None,
    ) -> Any:
        keywords = {} if kwargs is None else kwargs
        if operation is not torch.Tensor.__setitem__:
            return operation(*args, **keywords)

        target, index, source = args
        with self.cuts.receiver_metadata():
            from_table = (isinstance(source, torch.Tensor)
                          and source.untyped_storage()._cdata == self.table.untyped_storage()._cdata)
            if from_table:
                write, count, position = self.geometry(target, index, source)
                work = {key: self.work[key] for key in ("phase", "rank")}
                work["members"] = [self.work["members"][position]]
                parameters = {"elements": count}

        if not from_table:
            return operation(*args, **keywords)

        result = self.cuts.receiver_row(operation, args, keywords, work, parameters, position)
        with self.cuts.receiver_metadata():
            self.writes.append(write)
        return result

    def readback(self) -> JsonObject:
        return {"slots": [write["slot"] for write in self.writes], "writes": self.writes}


class ServingCuts(CallSegments):
    """Use the native scheduler's same cut points for structure and CPU timing."""

    def __init__(self, aliases: dict[str, str], mode: str, *, effects: bool = False) -> None:
        super().__init__()
        self.aliases = aliases
        self.mode = mode
        self.effects = effects
        self.resources = ResourceCalls(self)
        self.selection = BatchSelection(self)

    def request_id(self, native_id: str) -> str:
        return self.aliases[native_id]

    def receiver_metadata(self) -> AbstractContextManager[None]:
        return self.auxiliary()

    def receiver_rows(self, frame: CallFrame) -> ReceiverTableCopies | None:
        if frame.operation != "prebuilt_prepare":
            return None

        with self.receiver_metadata():
            return ReceiverTableCopies(self, frame.inputs, frame.work)

    def batch_work(self, batch: Any) -> JsonObject:
        return self.work(batch, BatchTensors.members(batch), phase=BatchTensors.phase(batch))

    def completed(self, requests: Iterable[Any]) -> list[JsonObject]:
        return [
            {"id": self.request_id(req.rid), "generated_tokens": len(req.output_ids), "finished": req.finished()}
            for req in requests
        ]

    def result(self, original: Callable[..., Any], scheduler: Any, batch: Any, output: Any) -> Any:
        if not self.enabled:
            return original(scheduler, batch, output)
        work = self.batch_work(batch)
        parameters = BatchTensors.parameters(batch, sum(member["new_tokens"] for member in work["members"]))

        with self.call(
            "result", original, parameters=parameters, work=work, host_inputs=HostReads.result_inputs(output)
        ) as frame:
            result = original(scheduler, batch, output)

            # A nested prebuilt result already publishes its own completion boundary.
            if self.effects and not batch.forward_mode.is_prebuilt():
                frame.outputs = self.completed(batch.reqs)
            return result

    def publication(self, original: Callable[..., Any], sender: Any, output: Any, *args: Any, **kwargs: Any) -> Any:
        BatchTokenIDOutput = resolve(SYMBOLS.batch_token_id_output)

        if self.current.get() is None or not isinstance(output, BatchTokenIDOutput) or sender.socket is None:
            return original(sender, output, *args, **kwargs)
        with self.call("publication", original) as frame:
            if self.effects:
                frame.outputs = [
                    {"id": self.request_id(request), "generated_tokens": tokens}
                    for request, tokens in zip(output.rids, output.completion_tokens, strict=True)
                ]

            return original(sender, output, *args, **kwargs)

    def bind(self, result: Any) -> None:
        allocator = result.token_to_kv_pool_allocator
        allocator_type = type(allocator)
        allocator._prologue_allocation = AllocationABI(f"{allocator_type.__module__}.{allocator_type.__qualname__}")

        self.resources.bind(result.tree_cache, allocator, result.req_to_token_pool)

    def build(self, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        result = original(*args, **kwargs)

        # Diagnostics retain the original readers before attaching the same cuts used on an initialized worker.
        if self.effects:
            self.observe_pools(result, kwargs["server_args"])
        self.bind(result)
        return result

    def install(self) -> None:
        HookTable.around(SYMBOLS.build_kv_cache, self.build)
        self.install_calls()

    def install_calls(self) -> None:
        HookTable.group({
            SYMBOLS.scheduler_process_batch_result: self.result,
            SYMBOLS.sender_wrapper_send_output: self.publication,
        }).install()
        self.selection.install()
        self.resources.install()
        DecisionClocks(self).install()
        HostReads(self).install()
        MetadataCollectives(self).install()

        if self.mode != "null":
            DisaggregatedCalls(self).install(self.mode)


class FlowScopes(ServingCuts):
    def __init__(self, observation: "NativeModelObservation") -> None:
        super().__init__(observation.aliases, observation.mode, effects=True)
        self.observation = observation
        self.request_state = observation.request_state
        self.queries = []

    @property
    def enabled(self) -> bool:
        return self.observation.active and self.observation.selected

    @property
    def protocol_enabled(self) -> bool:
        return self.observation.protocol_enabled

    @property
    def scheduler(self) -> Any:
        return self.observation.scheduler

    @property
    def groups(self) -> ParallelGroups:
        return self.observation.groups

    @property
    def rank(self) -> int:
        return self.observation.parallel["rank"]

    def receiver_metadata(self) -> AbstractContextManager[None]:
        return self.observation.tensors.metadata()

    def receiver_row(
        self, operation: Callable[..., Any], args: tuple[Any, ...], kwargs: dict[str, Any], work: JsonObject,
        parameters: dict[str, int], position: int,
    ) -> Any:
        owner = self.observation
        target, index, source = args
        with self.receiver_metadata():
            view = target[index]

        # The native assignment owns its slice. Pool readback and synchronization belong to qualification.
        with owner.capture.call(
            *ReceiverTableCopies.cut, parameters=parameters, arguments={"elements": "new_tokens"},
            work=work, device=True,
        ) as call:
            call.record["row_call"] = {"member": position, "parent_port": "cache_locations",
                                       "source_port": "source", "destination_port": "destination"}
            call.port("source", "input", owner.tensors.observe(source, ["elements"]), use="state")
            result = operation(*args, **kwargs)
            call.port("destination", "output", owner.tensors.observe(view, ["elements"]), use="device")
        return result

    @contextmanager
    def read_boundary(
        self, kind: str, original: Callable[..., Any], work: JsonObject, condition: JsonObject,
    ) -> Iterator[JsonObject]:
        owner = self.observation
        with owner.call("query", original, parameters={}, work=work) as call:
            call.record["bindings"].update(action=True, condition=condition)
            query = {"kind": kind, "scope": call.identity}
            if "read" in condition:
                query["read"] = condition["read"]
            with owner.capture.runtime.service_scope(query):
                yield query
            self.queries.append(query)

    def collective(self, original: Callable[..., Any], boundary: ActionCall, arguments: dict[str, Any]) -> Any:
        owner = self.observation
        collective = boundary.condition["collective"]
        role = collective["group"]
        descriptor = owner.worker_roles[str(owner.parallel["rank"])]["groups"][role]
        members = descriptor["members"]
        root = collective["root"]
        values, outputs = (
            MetadataCollectives.snapshot(arguments, root) if owner.resource_history is not None else (None, None)
        )

        with owner.call(boundary.operation, original, parameters=boundary.parameters, work=boundary.work) as call:
            call.record["bindings"].update(action=True, condition=boundary.condition, collective_group=role)
            call.record["communication"] = {
                "channel": descriptor["channel"], "operation": collective["operation"], "members": members,
                "required": members if root is None else [members[root]], "rank": owner.parallel["rank"], "order": 0,
            }
            result = original(**arguments)

        # Values are optional evidence outside measured work; they never become template parameters.
        if values is not None:
            values["output"] = outputs.flatten().tolist()
            owner.action_values.append({"scope": call.identity, "values": {"collective": values}})
        return result

    @contextmanager
    def boundary(self, original: Callable[..., Any], boundary: ActionCall) -> Iterator[None]:
        owner = self.observation
        with owner.call(boundary.operation, original, parameters=boundary.parameters, work=boundary.work,
                        device=boundary.input_use == "device", implementation=boundary.implementation) as call:

            # Snapshot mutation epochs before native work; an early return may later discard unused ports.
            inputs = {name: owner.tensors.observe(tensor, shape, materializer=boundary.materializer)
                      for name, (tensor, shape) in boundary.inputs.items()}
            yield
            call.record["parameters"].update(boundary.parameters)
            call.record["work"]["context"] = boundary.work["context"]
            call.record["bindings"].update(action=True, condition=boundary.condition)
            call.record["guards"] = list(boundary.guards)

            for name in boundary.inputs:
                call.port(name, "input", inputs[name], use=boundary.input_use, at_return=boundary.input_use == "host")
            for name, (tensor, shape) in boundary.outputs.items():
                call.port(name, "output", owner.tensors.observe(tensor, shape), use="device")

    @contextmanager
    def enclosing(self, frame: CallFrame) -> Iterator[None]:

        # Segments and child calls own every device operation; this envelope preserves only their nesting.
        with self.observation.call(
            "invocation", frame.original, parameters=frame.parameters, work=frame.work,
        ) as call:
            call.record["envelope"] = True
            with self.receiver_rows(frame) or nullcontext() as table:
                yield

            if table is not None:
                # The last continuation publishes the completed table; the observation spans the entire native loop.
                terminal = self.observation.capture.scopes[frame.observations[-1]]
                with self.receiver_metadata():
                    terminal["page_table"] = table.readback()

            if frame.local_upload is not None:
                call.record["parameters"][frame.local_upload] = frame.parameters[frame.local_upload]

        if frame.values:
            self.observation.action_values.append({
                "scope": frame.observations[-1], "values": {**frame.values, "segments": frame.observations},
            })

    @contextmanager
    def fragment(self, frame: CallFrame) -> Iterator[None]:
        owner = self.observation
        with owner.call(
            "segment", frame.original, device=not frame.host_only and frame.operation != "kv_enqueue"
        ) as call:
            call.record["guards"] = list(frame.guards)
            for name, (tensor, shape) in frame.tensor_inputs.items():
                call.port(name, "input", owner.tensors.observe(tensor, shape), use="device")

            for name, (tensor, shape) in frame.metadata_inputs.items():
                call.port(name, "input", owner.tensors.observe(tensor, shape), use="metadata")
            copies = {name: owner.tensors.local_copy(*operand) for name, operand in frame.local_copies.items()}
            upload = TensorUpload(owner.tensors, frame.local_upload) if frame.local_upload is not None else None

            with upload if upload is not None else nullcontext():
                yield
            if upload is not None:

                # The page count is only known after native deduplication. Bind it where the copy runs.
                parameter = frame.local_upload
                extent, = upload.operand["shape"]
                frame.parameters[parameter] = extent
                call.record["parameters"][parameter] = extent
                call.record["arguments"][parameter] = parameter
                copies[parameter] = upload.operand

            if copies:
                call.record["local_copies"] = copies
            call.record["work"]["continuation"] = frame.continuation
            call.record["bindings"]["segment"] = {
                "owner": frame.operation,
            }
            call.record["bindings"]["condition"] = frame.observed_condition

            if frame.host_fragment:
                call.record["bindings"]["segment"]["host_only"] = True
            for name, (tensor, shape) in frame.tensor_outputs.items():
                call.output(name, owner.tensors.observe(tensor, shape), use="device", preceding=frame.observations)

            if frame.terminal and frame.operation in {"result", "prebuilt_result", "prefill_finish"}:
                call.record["effects"] = frame.outputs
            if frame.terminal and frame.operation == "prebuilt_prepare" and owner.resource_history is not None:
                owner.resource_history.batch(call.record["id"], frame.inputs)

            if frame.terminal and frame.operation == "publication":
                call.record["publication"] = frame.outputs
                call.port("publication", "output", None, use="host")

        # Segment identities also connect deferred tensor outputs when optional diagnostic recording is disabled.
        frame.observations.append(call.identity)

    def observe_pools(self, result: Any, server_args: Any) -> None:
        allocator = result.token_to_kv_pool_allocator

        # A PD receiver can finish without a model call; pool geometry belongs to construction, not attention.
        self.observation.worker.pools(result, server_args)
        self.observation.kv_layout = self.observation.worker.kv_layout
        self.observation.prepare_roles()
        if self.observation.resource_history is not None:
            self.observation.resource_history.bind(result.tree_cache, allocator, result.req_to_token_pool)
