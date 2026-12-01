"""Callback points inserted into the pinned SGLang native loops."""

from collections.abc import Iterator
from contextlib import ExitStack, contextmanager, nullcontext
from contextvars import ContextVar
from dataclasses import dataclass
from types import TracebackType
from typing import Any, assert_never

from prologue.integrations.frameworks.sglang.abi.native_patch import verify_callback

allocation_callbacks = ContextVar("allocation_callbacks", default=None)
pp_callbacks = ContextVar("pp_callbacks", default=None)
prebuilt_callbacks = ContextVar("prebuilt_callbacks", default=None)
_active_slot = ContextVar("active_pp_slot", default=None)


def prefix_value(native, index, prefix, batch):
    verify_callback()
    callbacks = allocation_callbacks.get()
    return native() if callbacks is None else callbacks.prefix(native, index, prefix, batch)


def member_scope(index, output):
    verify_callback()
    callbacks = allocation_callbacks.get()
    return nullcontext() if callbacks is None else callbacks.member(index, output)


def member_part(part):
    verify_callback()
    callbacks = allocation_callbacks.get()
    if callbacks is not None:
        callbacks.part(part)


def allocator_choice(pages):
    verify_callback()
    callbacks = allocation_callbacks.get()
    if callbacks is not None:
        callbacks.choice(pages)


def prebuilt_member(operation, request):
    verify_callback()
    callbacks = prebuilt_callbacks.get()
    return nullcontext() if callbacks is None else callbacks.prebuilt_member(operation, request)


def prebuilt_branch(member, branch):
    verify_callback()
    if member is not None:
        member["branch"] = branch


@dataclass(frozen=True, slots=True)
class Pending:
    pass


@dataclass(frozen=True, slots=True)
class NoBatch:
    pass


@dataclass(frozen=True, slots=True)
class SelectedBatch:
    empty_sync: bool


Selection = Pending | NoBatch | SelectedBatch


@dataclass(slots=True)
class PipelineSlot:
    scheduler: object
    round: int
    slot: int
    pp_loop_size: int
    selection: Selection = Pending()
    retired_slot: int | None = None

    @property
    def has_batch(self) -> bool | None:
        match self.selection:
            case Pending():
                return None
            case NoBatch():
                return False
            case SelectedBatch():
                return True
        assert_never(self.selection)

    @property
    def is_empty_sync(self) -> bool | None:
        match self.selection:
            case Pending():
                return None
            case NoBatch():
                return False
            case SelectedBatch(empty_sync=empty):
                return empty
        assert_never(self.selection)


def current_slot(scheduler: object) -> PipelineSlot | None:
    slot = _active_slot.get()
    if slot is not None and slot.scheduler is scheduler:
        return slot
    return None


@contextmanager
def pp_slot(scheduler: Any, round_number: int, slot: int, size: int) -> Iterator[None]:
    verify_callback()
    pp_size = scheduler.ps.pp_size
    depth = scheduler.server_args.pp_async_batch_depth
    if pp_size <= 0 or depth < 0 or pp_size + depth != size or not 0 <= slot < size:
        raise ValueError("native PP slot disagrees with its configured loop size")
    state = PipelineSlot(scheduler, round_number, slot, size)
    callbacks = pp_callbacks.get()

    def end(_kind: type[BaseException] | None, primary: BaseException | None, _traceback: TracebackType | None) -> bool:
        try:
            callbacks.slot_end(state)
        except BaseException as cleanup:
            if primary is None:
                raise
            raise BaseExceptionGroup("pipeline slot and slot_end failed", [primary, cleanup]) from None
        return False

    with ExitStack() as stack:
        stack.callback(_active_slot.reset, _active_slot.set(state))
        if callbacks is not None:
            stack.push(end)
            callbacks.slot_begin(state)
        yield


def slot_selected(batch: Any) -> None:
    verify_callback()
    state = _active_slot.get()
    state.selection = SelectedBatch(batch.is_empty()) if batch else NoBatch()
    callbacks = pp_callbacks.get()
    if callbacks is not None:
        callbacks.slot_selected(state)


def slot_retired(slot: int) -> None:
    verify_callback()
    state = _active_slot.get()
    if slot != (state.slot + 1) % state.pp_loop_size:
        raise ValueError("native PP retirement disagrees with its next slot")
    state.retired_slot = slot


def check_launch(scheduler: object, mb_id: int) -> None:
    verify_callback()
    state = current_slot(scheduler)
    if state is None or state.slot != mb_id or not state.has_batch:
        raise ValueError("native PP launch disagrees with the selected slot")
