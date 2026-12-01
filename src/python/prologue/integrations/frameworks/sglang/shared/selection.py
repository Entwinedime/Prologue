"""Identify native scheduling, allocation and batch-construction branches."""

from contextlib import contextmanager

from prologue.integrations.bindings import platform_domain
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.native_callbacks import allocation_callbacks
from prologue.integrations.frameworks.sglang.abi.registry import resolve, symbols
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors
from prologue.integrations.frameworks.sglang.shared.calls import ActionCall


class AllocationABI:
    def __init__(self, implementation: str) -> None:
        if implementation != symbols().paged_allocator:
            raise ValueError(f"allocation structure has no declared implementation: {implementation}")
        self.implementation = implementation

    def branch(self, members, page_size, decode):
        if page_size == 1:
            return "token"
        pages = sum(
            (member["context_tokens"] + member["new_tokens"] + page_size - 1) // page_size
            - (member["context_tokens"] + page_size - 1) // page_size
            for member in members
        )

        if decode:
            return "decode_pages" if pages else "decode_tail"

        return self.extend_branch(pages)

    @staticmethod
    def extend_branch(pages):
        limit = platform_domain().paged_extend_kernel_limit
        return "extend_kernel" if limit is None or pages < limit else "extend_naive"


class AllocationCapture:
    def __init__(self, calls, frame):
        self.calls = calls
        self.frame = frame
        self.parts = None

    def prefix(self, native, index, prefix, batch):
        work = {**self.frame.work, "context": {"member": self.frame.work["members"][index]}}
        with self.calls.call("allocation_prefix", resolve(symbols().alloc_for_extend), parameters={}, work=work,
                             condition={"cached": len(prefix) > 0}):
            return native()

    @contextmanager
    def member(self, index, output):
        work = dict(self.frame.work)
        work["context"] = {"member": work["members"][index]}
        inputs = {name: value for name, value in self.frame.tensor_inputs.items() if name != "cache_locations"}
        outputs = {**inputs, "cache_locations": (output, ["input_tokens"])}
        metadata = {"cache_locations": outputs["cache_locations"]}
        allocations = {"cache_locations": output} if index == 0 else {}
        with self.calls.call(
            "allocation_member", resolve(symbols().paged_alloc_extend_naive), work=work, tensor_inputs=inputs,
            metadata_inputs=metadata, tensor_outputs=outputs, allocations=allocations,
            condition={"allocation_parts": []},
        ) as frame:
            self.parts = frame.condition["allocation_parts"]
            try:
                frame.tensor_outputs = outputs
                yield
            finally:
                self.parts = None

    def part(self, part):
        self.parts.append(part)

    def choice(self, pages):
        self.frame.segment_facts["allocation"] = AllocationABI.extend_branch(pages)


class BatchPreparation(ActionCall):
    def __init__(self, calls, batch, mode) -> None:
        if mode == "decode":
            contexts = batch.seq_lens_cpu.tolist()
            lengths = [1] * len(batch.reqs)
        else:
            contexts = [len(req.prefix_indices) for req in batch.reqs]
            lengths = [req.extend_range.length for req in batch.reqs]

        members = [
            {"id": req.rid, "context_tokens": context, "new_tokens": tokens, "phase": mode}
            for req, context, tokens in zip(batch.reqs, contexts, lengths, strict=True)
        ]
        super().__init__(
            "preparation", BatchTensors.parameters(batch, sum(lengths)),
            calls.work(batch, members, phase=mode),
        )
        self.batch = batch

    def complete(self):
        self.outputs = BatchTensors.boundaries(self.batch)


class BatchTransform(ActionCall):
    @staticmethod
    def private(operation, members):

        # Native filter_batch returns before accessing tensors when its input batch is empty.
        return operation == "filter" and members == 0

    def __init__(self, calls, operation, batch, other=None) -> None:
        super().__init__(
            "batch_transform",
            {
                **BatchTensors.capacity(batch.token_to_kv_pool_allocator, batch.req_to_token_pool),
                "left_members": len(batch.reqs), "right_members": 0 if other is None else len(other.reqs),
                "members": len(batch.reqs),
            },
            calls.work(batch),
        )
        self.calls = calls
        self.transformation = operation
        self.batch = batch
        self.work["context"] = {"operation": operation, "left": self.work["context"]["members"]}

        if other is not None:
            self.work["context"]["right"] = calls.progress(other.reqs)
        for side, value in (("left", batch), ("right", other)):
            if value is None or not value.reqs:
                continue
            self.inputs.update({
                f"{side}.{name}": (tensor, [f"{side}_members"])
                for name, (tensor, _) in BatchTensors.boundaries(value).items()
                if name in {"request_slots", "sequence_lengths"}
            })

            if operation == "mix":
                self.parameters[f"{side}_tokens"] = int(value.out_cache_loc.numel())
                self.inputs[f"{side}.cache_locations"] = value.out_cache_loc, [f"{side}_tokens"]

        if operation == "mix":
            self.parameters["input_tokens"] = self.parameters["left_tokens"] + self.parameters["right_tokens"]

    def complete(self):
        before, after = self.parameters["left_members"], len(self.batch.reqs)
        self.parameters["members"] = after
        outcome = self.filter_outcome(before, after) if self.transformation == "filter" else self.transformation
        self.condition = {"transformation": {"operation": self.transformation, "outcome": outcome}}

        # Replace the context: the caller's preceding fragment retains the original input snapshot.
        self.work["context"] = {**self.work["context"], "result": self.calls.progress(self.batch.reqs)}

        # Native early returns neither read batch tensors nor produce new ones, even when stale tensors remain.
        if outcome in {"empty", "unchanged"}:
            self.inputs.clear()
            return

        self.outputs = {
            name: item for name, item in BatchTensors.boundaries(self.batch).items()
            if self.transformation == "mix" or name in {"request_slots", "sequence_lengths"}
        }

    @staticmethod
    def filter_outcome(before, after):
        return "unchanged" if after == before else "empty" if after == 0 else "subset"


class BatchAllocation(ActionCall):
    def __init__(self, calls, batch, decode) -> None:
        parent = calls.current.get()
        super().__init__("allocation", dict(parent.parameters), dict(parent.work))
        self.inputs = {"sequence_lengths": (batch.seq_lens, ["members"])}
        if decode:
            self.inputs["request_slots"] = batch.req_pool_indices, ["members"]

        # Extend creates lengths here; Decode borrows tensors that allocation reads first.
        if not decode:
            parent.tensor_outputs.update(self.inputs)

    def complete(self, result, decode):
        self.outputs.update(self.inputs)
        self.outputs["cache_locations"] = (result if decode else result[0]), ["input_tokens"]
        if not decode:
            self.outputs["request_slots"] = result[1], ["members"]


class BatchSelection:
    def __init__(self, calls, *, retain_preparation=False) -> None:
        self.calls = calls
        self.retain_preparation = retain_preparation
        self.prepared = None
        self.steps = 0
        self.admissions = {}

    def select(self, original, scheduler, *args, **kwargs):
        if not self.calls.enabled:
            return original(scheduler, *args, **kwargs)

        work = self.calls.scheduler_work()
        queues = work["context"]
        preparation = None
        if self.retain_preparation:

            # Selection can mutate the previous ScheduleBatch in place. Start a new preparation lifetime.
            self.prepared = None
            for request in queues["waiting"]:
                self.admissions.setdefault(request["id"], self.steps)

            replay = {"steps": self.steps, "admissions": list(self.admissions.items())}
            preparation = queues | {"replay": replay}
            work["preparation"] = preparation

        # Native admission and loops choose child actions; the envelope has no second execution graph.
        with self.calls.call("selection", original, parameters={}, work=work, host_only=True):
            batch = original(scheduler, *args, **kwargs)

        # A selection without a batch can still release finished requests before the next attempt.
        if self.retain_preparation:
            self.steps += 1
            if batch is not None:
                self.prepared = batch, preparation
        return batch

    def preparation(self, batch):
        if self.prepared is not None and self.prepared[0] is batch:
            return self.prepared[1]

    def prepare(self, original, batch):
        if not self.calls.enabled:
            return original(batch)
        mode = {"prepare_for_extend": "prefill", "prepare_for_decode": "decode", "prepare_for_idle": "idle"}[
            original.__name__
        ]
        boundary = BatchPreparation(self.calls, batch, mode)

        with self.calls.call(
            boundary.operation, original, parameters=boundary.parameters, work=boundary.work,
            tensor_inputs=boundary.inputs,
        ) as frame:

            # Allocation and resource calls own their work; preparation resumes with their published tensors.
            result = original(batch)
            boundary.complete()
            frame.tensor_outputs = boundary.outputs

        return result

    def allocate(self, original, batch, token_per_req=None):
        decode = token_per_req is not None
        arguments = (batch, token_per_req) if decode else (batch,)
        if not self.calls.enabled or self.calls.current.get() is None:
            return original(*arguments)

        boundary = BatchAllocation(self.calls, batch, decode)
        with self.calls.call(
            boundary.operation, original, parameters=boundary.parameters, work=boundary.work,
            tensor_inputs=boundary.inputs, tensor_outputs=boundary.outputs,
        ) as frame:

            # Eviction remains an independent resource action inside the allocation lifecycle.
            previous = allocation_callbacks.set(AllocationCapture(self.calls, frame))
            try:
                result = original(*arguments)
            finally:
                allocation_callbacks.reset(previous)
            boundary.complete(result, decode)
            frame.tensor_outputs = boundary.outputs

        return result

    def transform(self, operation, original, batch, arguments, keywords, other=None):
        parent = self.calls.current.get()
        if (not self.calls.enabled or parent is None
                or parent.host_only and BatchTransform.private(operation, len(batch.reqs))):
            return original(batch, *arguments, **keywords)

        boundary = BatchTransform(self.calls, operation, batch, other)
        with self.calls.separate(boundary.operation, boundary.work), self.calls.boundary(original, boundary):

            # mix owns its nested merge; independently submitting it would count the same work twice.
            result = original(batch, *arguments, **keywords)
            boundary.complete()

        return result

    def filter(self, original, batch, *args, **kwargs):
        return self.transform("filter", original, batch, args, kwargs)

    def merge(self, original, batch, other):
        return self.transform("merge", original, batch, (other,), {}, other)

    def mix(self, original, batch, other):
        return self.transform("mix", original, batch, (other,), {}, other)

    def synchronize(self, original, adapter, batch):
        if not self.calls.enabled or self.calls.current.get() is None:
            return original(adapter, batch)
        work = self.calls.work(batch)

        # An idle participant has an observed empty batch, not an unknown logical context.
        if batch is None:
            work["context"] = {"members": []}

        with self.calls.call("batch_sync", original, parameters={}, work=work):
            return original(adapter, batch)

    def gather(self, original, info, device, group):
        if not self.calls.enabled or self.calls.current.get() is None:
            return original(info, device, group)
        work = self.calls.current.get().work
        observing = self.calls.request_state.observe
        inputs = None

        if observing:
            inputs = {name: getattr(info, name) for name in (
                "num_tokens", "num_tokens_for_logprob", "can_cuda_graph", "is_extend_in_batch",
                "local_can_run_tbo", "local_forward_mode", "can_run_breakable_cuda_graph",
            )}

        with self.calls.call("batch_sync_exchange", original, parameters={}, work=work) as frame:
            result = original(info, device, group)
            if observing:
                get_tp_group = resolve(symbols().get_tp_group)

                # Native all_gather already materialized these Python results; observation performs no device read.
                frame.values["batch_sync"] = {
                    "group": self.calls.groups.name(group),
                    "layout": [info.dp_size, info.tp_size, info.cp_size],
                    "active": get_tp_group().active_ranks_cpu.tolist(),
                    "input": inputs,
                    "output": {
                        "global_num_tokens": list(info.global_num_tokens),
                        "global_num_tokens_for_logprob": list(info.global_num_tokens_for_logprob),
                        **{name: getattr(info, name) for name in (
                            "can_cuda_graph", "is_extend_in_batch", "can_run_breakable_cuda_graph",
                        )},
                    },
                }

            return result

    def install(self) -> None:
        HookTable.around(symbols().mlp_sync_batch_info_all_gather, self.gather)
        owner = symbols().schedule_batch + "."

        for method, hook in (
            ("prepare_for_extend", self.prepare),
            ("prepare_for_decode", self.prepare),
            ("prepare_for_idle", self.prepare),
            ("filter_batch", self.filter),
            ("merge_batch", self.merge),
            ("mix_with_running", self.mix),
        ):
            HookTable.around(owner + method, hook)

        for method in ("alloc_for_extend", "alloc_for_decode"):
            HookTable.around(symbols().common + "." + method, self.allocate)
        HookTable.around(symbols().scheduler_get_next_batch_to_run, self.select)
        HookTable.around(symbols().scheduler_dp_attn_adapter_prepare_mlp_sync_batch, self.synchronize)
