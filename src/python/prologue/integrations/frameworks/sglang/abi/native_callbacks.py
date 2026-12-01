"""Callback points inserted into the pinned SGLang native loops."""

from contextlib import contextmanager, nullcontext
from contextvars import ContextVar
from dataclasses import dataclass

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


@dataclass
class PipelineSlot:
    scheduler: object
    round: int
    slot: int
    pp_loop_size: int
    has_batch: bool | None = None
    is_empty_sync: bool | None = None
    retired_slot: int | None = None


def current_slot(scheduler):
    slot = _active_slot.get()
    if slot is not None and slot.scheduler is scheduler:
        return slot
    return None


@contextmanager
def pp_slot(scheduler, round_number, slot, size):
    verify_callback()
    pp_size = scheduler.ps.pp_size
    depth = scheduler.server_args.pp_async_batch_depth
    if pp_size <= 0 or depth < 0 or pp_size + depth != size or not 0 <= slot < size:
        raise ValueError("native PP slot disagrees with its configured loop size")
    state = PipelineSlot(scheduler, round_number, slot, size)
    previous = _active_slot.set(state)
    callbacks = pp_callbacks.get()
    try:
        if callbacks is not None:
            callbacks.slot_begin(state)
        yield
    finally:
        try:
            if callbacks is not None:
                callbacks.slot_end(state)
        finally:
            _active_slot.reset(previous)


def slot_selected(batch):
    verify_callback()
    state = _active_slot.get()
    state.has_batch = bool(batch)
    state.is_empty_sync = state.has_batch and batch.is_empty()
    callbacks = pp_callbacks.get()
    if callbacks is not None:
        callbacks.slot_selected(state)


def slot_retired(slot):
    verify_callback()
    state = _active_slot.get()
    if slot != (state.slot + 1) % state.pp_loop_size:
        raise ValueError("native PP retirement disagrees with its next slot")
    state.retired_slot = slot


def check_launch(scheduler, mb_id):
    verify_callback()
    state = current_slot(scheduler)
    if state is None or state.slot != mb_id or not state.has_batch:
        raise ValueError("native PP launch disagrees with the selected slot")
