"""Validate origins and native signatures before using the static callbacks."""

import os
import sys
from contextlib import contextmanager
from hashlib import sha256
from importlib import import_module
from inspect import Parameter, signature, unwrap
from pathlib import Path

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.integrations.frameworks.sglang.abi.patch_4e155ecc import FILES, PATCH_ID, REVISION
from prologue.workers.registry import activation_failure

_failure = None
_verified = None
_schedule_module = "sglang.srt.managers.schedule_batch"
_patched_modules = tuple("sglang.srt." + name.removesuffix(".py").replace("/", ".") for name in FILES)
_modules = (*_patched_modules, _schedule_module)
_watched = (
    ("sglang.srt.mem_cache.common", "alloc_for_extend"),
    ("sglang.srt.managers.schedule_batch", "alloc_for_extend"),
    ("sglang.srt.mem_cache.allocator.paged", "alloc_extend_naive"),
    ("sglang.srt.hardware_backend.npu.allocator_npu", "alloc_extend_naive"),
    ("sglang.srt.hardware_backend.npu.allocator_npu", "NPUPagedTokenToKVPoolAllocator", "alloc_extend"),
    *(("sglang.srt.managers.scheduler_pp_mixin", "SchedulerPPMixin", name) for name in (
        "event_loop_pp", "event_loop_pp_disagg_prefill", "event_loop_pp_disagg_decode", "_pp_launch_batch")),
    *(("sglang.srt.disaggregation.decode_schedule_batch_mixin", "ScheduleBatchDisaggregationDecodeMixin", name)
      for name in ("prepare_for_prebuilt", "process_prebuilt")),
    ("sglang.srt.managers.scheduler_components.batch_result_processor", "SchedulerBatchResultProcessor",
     "process_batch_result_prebuilt"),
)


def raise_if_failed():
    failure = _failure if _failure is not None else activation_failure()
    if failure is not None:
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, failure)


def remember_failure(detail):
    global _failure
    if _failure is None:
        _failure = detail


@contextmanager
def activation():
    raise_if_failed()
    try:
        yield
    except Exception as error:
        remember_failure(str(error))
        if isinstance(error, ContractError) and error.code == ErrorCode.UNSUPPORTED_ABI:
            raise
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, str(error)) from error

def require(condition, detail):
    if not condition:
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, detail)


def patched_source_root():
    require(os.environ.get("PROLOGUE_SGLANG_REVISION") == REVISION, "SGLang revision differs from the patch profile")
    package = Path(import_module("sglang").__file__).resolve().parent
    root = package / "srt"
    for name, (_, expected) in FILES.items():
        path = root / name
        try:
            actual = sha256(path.read_bytes()).hexdigest()
        except OSError as error:
            raise ContractError(ErrorCode.UNSUPPORTED_ABI, f"native source unavailable for {name}") from error
        require(actual == expected, f"native source digest differs for {name}")
    return root


def native_function(module, value, parameters, *, defaults=None):
    value = unwrap(value)
    origin = getattr(getattr(value, "__code__", None), "co_filename", "")
    actual = tuple((item.name, item.kind, item.default) for item in signature(value).parameters.values())
    defaults = {} if defaults is None else defaults
    expected = tuple((name, Parameter.POSITIONAL_OR_KEYWORD, defaults.get(name, Parameter.empty))
                     for name in parameters)
    require(Path(origin).resolve() == Path(module.__file__).resolve()
            and getattr(value, "__module__", None) == module.__name__ and actual == expected
            and not getattr(value, "__kwdefaults__", None),
            f"native owner or signature differs in {module.__name__}")
    return value


def _snapshot():
    package = sys.modules.get("sglang")
    result = [package, getattr(package, "__file__", None), os.environ.get("PROLOGUE_SGLANG_REVISION") == REVISION]
    for name in _modules:
        module = sys.modules.get(name)
        result.extend((module, getattr(module, "__file__", None), getattr(module, "__prologue_patch__", None)))
    for name, *path in _watched:
        owner = sys.modules.get(name)
        for part in path:
            owner = getattr(owner, part, None)
            result.append(owner)
        target = unwrap(owner)
        result.append(target)
        result.extend(getattr(target, key, None) for key in ("__code__", "__module__", "__defaults__", "__signature__"))
        result.extend(item for pair in sorted((getattr(target, "__kwdefaults__", None) or {}).items()) for item in pair)
        result.append(None)
    return tuple(id(value) for value in result), tuple(result)


def verify_loaded():
    global _verified
    raise_if_failed()
    with activation():
        snapshot = _snapshot()
        if _verified is not None and _verified[0] == snapshot[0]:
            return
        _verify_loaded()
        _verified = snapshot


def verify_callback():
    raise_if_failed()
    if _verified is not None or any(name in sys.modules for name in _patched_modules):
        verify_loaded()


def _verify_loaded():
    root = patched_source_root()
    for name in FILES:
        module = sys.modules.get("sglang.srt." + name.removesuffix(".py").replace("/", "."))
        if module is not None:
            require(Path(module.__file__).resolve() == (root / name).resolve()
                    and getattr(module, "__prologue_patch__", None) == PATCH_ID,
                    f"loaded module has an unverified patch origin: {module.__name__}")

    common = sys.modules.get("sglang.srt.mem_cache.common")
    schedule = sys.modules.get(_schedule_module)
    if schedule is not None:
        require(Path(schedule.__file__).resolve() == (root / "managers/schedule_batch.py").resolve()
                and getattr(schedule, "__prologue_patch__", PATCH_ID) == PATCH_ID,
                "schedule_batch has an unverified origin")
    if common is not None:
        allocation = native_function(common, common.alloc_for_extend, ("batch",))
        if schedule is not None:
            require(unwrap(schedule.alloc_for_extend) is allocation, "schedule_batch does not share alloc_for_extend")
    paged = sys.modules.get("sglang.srt.mem_cache.allocator.paged")
    allocator = sys.modules.get("sglang.srt.hardware_backend.npu.allocator_npu")
    if paged is not None:
        naive = native_function(paged, paged.alloc_extend_naive, (
            "prefix_lens", "seq_lens", "last_loc", "free_pages", "out_indices", "page_size", "device",
        ))
        if allocator is not None:
            require(unwrap(allocator.alloc_extend_naive) is naive, "allocator_npu does not share alloc_extend_naive")
    if allocator is not None:
        native_function(allocator, allocator.NPUPagedTokenToKVPoolAllocator.alloc_extend, (
            "self", "prefix_lens", "prefix_lens_cpu", "seq_lens", "seq_lens_cpu", "last_loc",
            "extend_num_tokens", "num_new_pages",
        ), defaults={"num_new_pages": None})
    pp = sys.modules.get("sglang.srt.managers.scheduler_pp_mixin")
    if pp is not None:
        for name in ("event_loop_pp", "event_loop_pp_disagg_prefill", "event_loop_pp_disagg_decode"):
            native_function(pp, getattr(pp.SchedulerPPMixin, name), ("self",))
        native_function(pp, pp.SchedulerPPMixin._pp_launch_batch, (
            "self", "mb_id", "pp_proxy_tensors", "mb_metadata", "last_rank_comm_queue",
        ))
    prebuilt = sys.modules.get("sglang.srt.disaggregation.decode_schedule_batch_mixin")
    if prebuilt is not None:
        owner = prebuilt.ScheduleBatchDisaggregationDecodeMixin
        native_function(prebuilt, owner.prepare_for_prebuilt, ("self",))
        native_function(prebuilt, owner.process_prebuilt, ("self", "server_args", "future_map"))
    results = sys.modules.get("sglang.srt.managers.scheduler_components.batch_result_processor")
    if results is not None:
        native_function(results, results.SchedulerBatchResultProcessor.process_batch_result_prebuilt, ("self", "batch"))
