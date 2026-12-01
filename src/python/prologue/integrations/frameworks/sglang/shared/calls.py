"""Segment native work at host reads, pipeline messages and collective boundaries."""

from collections.abc import Callable
from contextlib import contextmanager, nullcontext
from contextvars import ContextVar
from dataclasses import dataclass, field
from typing import Any

from prologue.integrations.frameworks.sglang.shared.pipeline_calls import PipelineABI


def native_implementation(original: Callable[..., Any]) -> str:
    return getattr(original, "prologue_implementation", None) or f"{original.__module__}.{original.__qualname__}"


@dataclass(slots=True)
class ActionCall:
    operation: str
    parameters: dict[str, int]
    work: dict[str, Any]
    inputs: dict[str, Any] = field(default_factory=dict)
    outputs: dict[str, Any] = field(default_factory=dict)
    condition: dict[str, Any] = field(default_factory=dict)
    guards: tuple = ()
    input_use: str = "device"
    materializer: str | None = None
    implementation: str | None = None


@dataclass(slots=True)
class CallFrame:
    operation: str
    original: Any
    parameters: dict[str, int]
    work: dict[str, Any]
    inputs: Any = None
    guards: tuple = ()
    host_only: bool = False
    outputs: list[dict[str, Any]] = field(default_factory=list)
    entry: str = "call.enter"
    exit: str = ""
    entry_context: dict = field(default_factory=dict)
    exit_context: dict = field(default_factory=dict)
    segment: Any = None
    values: dict = field(default_factory=dict)
    observations: list[int] = field(default_factory=list)
    tensor_inputs: dict = field(default_factory=dict)
    metadata_inputs: dict = field(default_factory=dict)
    tensor_allocations: dict = field(default_factory=dict)
    tensor_outputs: dict = field(default_factory=dict)
    condition: dict = field(default_factory=dict)
    segment_facts: dict = field(default_factory=dict)
    host_inputs: dict = field(default_factory=dict)
    local_copies: dict = field(default_factory=dict)
    local_upload: str | None = None
    device_tail: bool = False
    prebuilt_members: list[dict[str, Any]] = field(default_factory=list)
    prebuilt_index: dict = field(default_factory=dict)
    prebuilt_next: int = 0

    @property
    def terminal(self):
        return self.exit == "call.return"

    @property
    def host_fragment(self):
        return self.host_only or self.device_tail and not self.terminal

    @property
    def observed_condition(self):
        return self.condition | self.segment_facts

    @property
    def continuation(self):
        return {
            "owner": self.operation, "entry": self.entry, "exit": self.exit,
            "entry_context": self.entry_context, "exit_context": self.exit_context,
        }

    def child(self, work):

        # Preserve the caller's logical position, not a run-local call counter or resource binding.
        for key in ("observation_context", "preparation"):
            if key in self.work:
                work.setdefault(key, self.work[key])
        work["callers"] = [*self.work.get("callers", ()), {
            "owner": self.operation, "context": self.work.get("context", {}),
            "entry": self.entry, "entry_context": self.entry_context,
        }]


class CallSegments:
    def __init__(self) -> None:
        self.current = ContextVar("native_call_segments", default=None)
        self.reading = ContextVar("native_state_read", default=None)
        self.communicating = ContextVar("native_cpu_protocol", default=None)

    @property
    def protocol_enabled(self):
        return self.enabled

    def enclosing(self, frame):
        return nullcontext()

    def observe_prebuilt_member(self, frame, member, index):
        return nullcontext()

    @contextmanager
    def prebuilt_member(self, operation, request):
        with self.auxiliary():
            frame = self.current.get()
            if frame is None or frame.operation != operation:
                raise ValueError("prebuilt member is outside its native segment")
            identity = self.request_id(request.rid)
            if frame.prebuilt_next == 0:
                for position, row in enumerate(frame.work["members"]):
                    if row["id"] in frame.prebuilt_index:
                        raise ValueError("duplicate request identity in prebuilt batch")
                    frame.prebuilt_index[row["id"]] = position, row
            binding = frame.prebuilt_index.get(identity)
            if binding is None or binding[0] != frame.prebuilt_next:
                raise ValueError("native prebuilt callback is missing a member or is out of order")
            frame.prebuilt_next += 1
            member = binding[1]
            member = dict(member)
            if operation != "prebuilt_prepare":
                member["branch"] = 0
            index = len(frame.prebuilt_members)
            frame.prebuilt_members.append(member)

        with self.observe_prebuilt_member(frame, member, index):
            yield member

    def auxiliary(self):
        return nullcontext()

    def fragment(self, frame):
        raise NotImplementedError

    def request_id(self, native_id):
        raise NotImplementedError

    def read_boundary(self, kind, original, work, condition):
        raise NotImplementedError

    def device_collective(self, original, arguments):
        return original(**arguments)

    @contextmanager
    def read(self, kind, original, work, *, read=None):
        with self.auxiliary():
            work = dict(work)
            work["context"] = {**work["context"], "query": kind}
            condition = {"query": kind}

            if read is not None:
                work["context"]["read"] = read
                condition["read"] = read

        # Finish preceding CPU work before observing state; do not add a wait for the queried producer.
        with self.separate("query", work), self.read_boundary(kind, original, work, condition) as query:
            query["clocks"] = []
            previous = self.reading.set(query)
            try:
                yield query
            finally:
                self.reading.reset(previous)

    def native_read(self, query, original, *args, **kwargs):
        return original(*args, **kwargs)

    def clock_sample(self, original, query):
        value = self.native_read(query, original)
        with self.auxiliary():
            ticks = round(value * 1_000_000_000)
        return value, ticks

    def clock_read(self, original, description):
        if not self.enabled:
            return self.clock_sample(original, None)[0]
        reading = self.reading.get()

        if reading is not None:

            # A poll's internal clock belongs to that read, not to a second independently expanded query.
            value, ticks = self.clock_sample(original, reading)
            with self.auxiliary():
                reading["clocks"].append({"read": description, "result": ticks})
            return value

        with self.auxiliary():
            parent = self.current.get()
            work = self.scheduler_work() if parent is None else dict(parent.work)
        with self.read("clock", original, work, read=description) as query:
            value, query["result"] = self.clock_sample(original, query)

        return value

    def work(self, batch, members=None, *, phase="prefill"):
        work = {} if batch is None else {"context": {"members": self.progress(batch.reqs)}}
        if members is not None:
            work.update(
                phase=phase, rank=self.rank,
                members=[{**member, "id": self.request_id(member["id"])} for member in members],
            )
        return work

    def progress(self, requests):

        # Logical request progress is comparable across runs; native slots and object handles are not.
        return [
            {
                "id": self.request_id(req.rid), "generated_tokens": len(req.output_ids),
                "committed_tokens": req.kv_committed_len,
                "extend": None if req.extend_range is None else [req.extend_range.start, req.extend_range.end],
            }
            for req in requests
        ]

    def request_work(self, request, begin=0, end=None):
        end = len(request.origin_input_ids) if end is None else end
        work = self.work(None, [{"id": request.rid, "context_tokens": begin, "new_tokens": end - begin}])

        # Token coverage describes the graph's accesses; request progress identifies this native invocation.
        work["context"] = {"request": self.progress((request,))[0]}
        return work

    def scheduler_work(self):
        scheduler = self.scheduler
        queues = {
            "waiting": scheduler.waiting_queue,
            "running": scheduler.running_batch.reqs,
            "previous": scheduler.last_batch.reqs if scheduler.last_batch is not None else (),
            "chunked": (scheduler.chunked_req,) if scheduler.chunked_req is not None else (),
        }
        mode = scheduler.server_args.disaggregation_mode

        if mode == "prefill":
            queues.update(
                bootstrap=scheduler.disagg_prefill_bootstrap_queue.queue,
                transferring=scheduler.disagg_prefill_inflight_queue,
            )
        elif mode == "decode":
            prealloc = scheduler.disagg_decode_prealloc_queue
            queues.update(
                prealloc=[entry.req for entry in prealloc.queue],
                pending=[entry.req for entry in prealloc.pending_reqs],
                retracted=prealloc.retracted_queue,
                transferring=[entry.req for entry in scheduler.disagg_decode_transfer_queue.queue],
            )

        # Snapshot native membership and progress, without inventing a unique identity for repeated polls.
        work = self.work(None)
        work["context"] = {name: self.progress(requests) for name, requests in queues.items()}
        if scheduler.ps.pp_size > 1:
            work["context"]["pipeline"] = PipelineABI.control_context(self)

        return work

    def resume(self, frame, entry="call.enter", context=None, tensor_inputs=None):
        with self.auxiliary():
            frame.entry = entry
            frame.entry_context = {} if context is None else context
            frame.exit = ""
            frame.exit_context = {}
            frame.segment_facts.clear()
            frame.prebuilt_members = []

            if entry != "call.enter" and tensor_inputs is not None:

                # A resource-only child leaves borrowed inputs live.
                frame.tensor_inputs = dict(tensor_inputs)

            frame.tensor_outputs = {}
            frame.segment = self.fragment(frame)
            frame.segment.__enter__()

    def suspend(self, frame, boundary, context=None, error=None):
        with self.auxiliary():
            segment, frame.segment = frame.segment, None
            if segment is None:
                return

            frame.exit = boundary
            frame.exit_context = {} if context is None else context
            segment.__exit__(
                type(error) if error is not None else None, error, error.__traceback__ if error is not None else None
            )

    @contextmanager
    def separate(self, operation, work):
        with self.auxiliary():
            parent = self.current.get()
            context = work.get("context", {})
            if parent is not None:
                parent.child(work)
                self.suspend(parent, operation, context)

            previous = self.current.set(None)

        try:
            yield
        finally:
            with self.auxiliary():
                self.current.reset(previous)

        # Independently submitted actions must not also appear inside their caller's segment.
        if parent is not None:
            self.resume(parent, operation, context)

    @contextmanager
    def call(
        self, operation, original, *, parameters=None, work=None, inputs=None, guards=(),
        host_only=False, device_tail=False, tensor_inputs=None, tensor_outputs=None, metadata_inputs=None,
        allocations=None, condition=None, host_inputs=None, local_copies=None, local_upload=None,
    ):
        # The parent segment can still be open while the observer prepares its child.
        with self.auxiliary():
            parent = self.current.get()
            work = dict(parent.work if work is None else work)
            context = work.get("context", {})

            if parent is not None:
                parent.child(work)
                self.suspend(parent, operation, context)

            frame = CallFrame(
                operation, original,
                dict(parent.parameters if parameters is None else parameters),
                work, inputs, guards, host_only,
                tensor_inputs={} if tensor_inputs is None else tensor_inputs,
                metadata_inputs={} if metadata_inputs is None else metadata_inputs,
                tensor_allocations={} if allocations is None else allocations,
                condition={} if condition is None else condition,
                host_inputs={} if host_inputs is None else host_inputs,
                local_copies={} if local_copies is None else local_copies,
                local_upload=local_upload,
                device_tail=device_tail,
            )
            previous = self.current.set(frame)

        try:
            with self.enclosing(frame):
                self.resume(frame)
                try:
                    yield frame
                    if (operation in {"prebuilt_prepare", "prebuilt_commit", "prebuilt_result"}
                            and frame.prebuilt_next != len(frame.work.get("members", ()))):
                        raise ValueError("native prebuilt call returned before visiting every member")
                except BaseException as error:
                    self.suspend(frame, "call.error", error=error)
                    raise
                else:
                    self.suspend(frame, "call.return")
        finally:
            with self.auxiliary():
                self.current.reset(previous)

        # Resume only after a successful child return; a failing call cannot publish another successful segment.
        if parent is not None:
            self.resume(parent, operation, context, tensor_outputs)
