"""Segment native work at host reads, pipeline messages and collective boundaries."""

from collections.abc import Callable, Iterator, Sequence
from contextlib import AbstractContextManager, contextmanager, nullcontext
from contextvars import ContextVar
from dataclasses import dataclass, field
from typing import Any


def native_implementation(original: Callable[..., Any]) -> str:
    return getattr(original, "prologue_implementation", None) or f"{original.__module__}.{original.__qualname__}"


@dataclass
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


@dataclass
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

    @property
    def terminal(self) -> bool:
        return self.exit == "call.return"

    @property
    def host_fragment(self) -> bool:
        return self.host_only or (self.device_tail and not self.terminal)

    @property
    def observed_condition(self) -> dict:
        return self.condition | self.segment_facts

    @property
    def continuation(self) -> dict:
        return {
            "owner": self.operation, "entry": self.entry, "exit": self.exit,
            "entry_context": self.entry_context, "exit_context": self.exit_context,
        }

    def child(self, work: dict) -> None:
        # Preserve the caller's logical position, not a run-local call counter or resource binding.
        for key in ("observation_context", "preparation"):
            if key in self.work:
                work.setdefault(key, self.work[key])
        work["callers"] = [*self.work.get("callers", ()), {
            "owner": self.operation, "context": self.work.get("context", {}),
            "entry": self.entry, "entry_context": self.entry_context,
        }]


class CallSegments:
    def pipeline_context(self) -> dict:
        scheduler = self.scheduler

        # Fixed native slots identify placement, not polling rounds; absent and empty batches remain distinct.
        return {
            "current": None if scheduler.cur_batch is None else self.progress(scheduler.cur_batch.reqs),
            "slots": [None if batch is None else self.progress(batch.reqs) for batch in scheduler.mbs],
            "running_slots": [
                index for index, batch in enumerate(scheduler.running_mbs) if batch is scheduler.running_batch
            ],
        }

    def __init__(self) -> None:
        self.current = ContextVar("native_call_segments", default=None)
        self.reading = ContextVar("native_state_read", default=None)
        self.communicating = ContextVar("native_cpu_protocol", default=None)
        self._frame_depth = 0

    @property
    def protocol_enabled(self) -> bool:
        return self.enabled

    def enclosing(self, frame: CallFrame) -> AbstractContextManager[Any]:
        return nullcontext()

    def auxiliary(self) -> AbstractContextManager[None]:
        return nullcontext()

    def fragment(self, frame: CallFrame) -> AbstractContextManager[None]:
        raise NotImplementedError

    def request_id(self, native_id: str) -> str:
        raise NotImplementedError

    def read_boundary(
        self, kind: str, original: Callable[..., Any], work: dict, condition: dict,
    ) -> AbstractContextManager[dict]:
        raise NotImplementedError

    def device_collective(self, original: Callable[..., Any], arguments: dict) -> Any:
        return original(**arguments)

    @contextmanager
    def read(self, kind: str, original: Callable[..., Any], work: dict, *, read: dict | None = None) -> Iterator[dict]:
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

    def native_read(self, query: dict | None, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        return original(*args, **kwargs)

    def clock_sample(self, original: Callable[[], float], query: dict | None) -> tuple[float, int]:
        value = self.native_read(query, original)
        with self.auxiliary():
            ticks = round(value * 1_000_000_000)
        return value, ticks

    def clock_read(self, original: Callable[..., Any], description: dict) -> float:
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

    def work(self, batch: Any, members: Sequence[dict] | None = None, *, phase: str = "prefill") -> dict:
        work = {} if batch is None else {"context": {"members": self.progress(batch.reqs)}}
        if members is not None:
            work.update(
                phase=phase, rank=self.rank,
                members=[{**member, "id": self.request_id(member["id"])} for member in members],
            )
        return work

    def progress(self, requests: Sequence[Any]) -> list[dict]:
        # Logical request progress is comparable across runs; native slots and object handles are not.
        return [
            {
                "id": self.request_id(req.rid), "generated_tokens": len(req.output_ids),
                "committed_tokens": req.kv_committed_len,
                "extend": None if req.extend_range is None else [req.extend_range.start, req.extend_range.end],
            }
            for req in requests
        ]

    def request_work(self, request: Any, begin: int = 0, end: int | None = None) -> dict:
        end = len(request.origin_input_ids) if end is None else end
        work = self.work(None, [{"id": request.rid, "context_tokens": begin, "new_tokens": end - begin}])

        # Token coverage describes the graph's accesses; request progress identifies this native invocation.
        work["context"] = {"request": self.progress((request,))[0]}
        return work

    def scheduler_work(self) -> dict:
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
            work["context"]["pipeline"] = self.pipeline_context()

        return work

    def resume(
        self, frame: CallFrame, entry: str = "call.enter", context: dict | None = None,
        tensor_inputs: dict | None = None,
    ) -> None:
        with self.auxiliary():
            frame.entry = entry
            frame.entry_context = {} if context is None else context
            frame.exit = ""
            frame.exit_context = {}
            frame.segment_facts.clear()

            if entry != "call.enter" and tensor_inputs is not None:
                # A resource-only child leaves borrowed inputs live.
                frame.tensor_inputs = dict(tensor_inputs)

            frame.tensor_outputs = {}
            frame.segment = self.fragment(frame)
            frame.segment.__enter__()

    def suspend(
        self, frame: CallFrame, boundary: str, context: dict | None = None, error: BaseException | None = None,
    ) -> None:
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
    def separate(self, operation: str, work: dict) -> Iterator[None]:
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
        self, operation: str, original: Callable[..., Any], *, parameters: dict[str, int] | None = None,
        work: dict | None = None, inputs: Any = None, guards: Sequence[list] = (), host_only: bool = False,
        device_tail: bool = False, tensor_inputs: dict | None = None, tensor_outputs: dict | None = None,
        metadata_inputs: dict | None = None, allocations: dict | None = None, condition: dict | None = None,
        host_inputs: dict | None = None, local_copies: dict | None = None, local_upload: str | None = None,
    ) -> Iterator[CallFrame]:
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
            self._frame_depth += 1

        try:
            with self.enclosing(frame):
                self.resume(frame)
                try:
                    yield frame
                except BaseException as error:
                    self.suspend(frame, "call.error", error=error)
                    raise
                else:
                    self.suspend(frame, "call.return")
        finally:
            with self.auxiliary():
                self._frame_depth -= 1
                self.current.reset(previous)

        # Resume only after a successful child return; a failing call cannot publish another successful segment.
        if parent is not None:
            self.resume(parent, operation, context, tensor_outputs)
