"""Validate origins and native signatures before using the static callbacks."""

import os
import sys
from collections.abc import Callable, Iterator, Mapping
from contextlib import contextmanager
from dataclasses import dataclass
from hashlib import sha256
from importlib import import_module
from inspect import Parameter, getattr_static, signature, unwrap
from pathlib import Path
from types import ModuleType
from typing import Any

from prologue.common.diagnostic import ContractError, ErrorCode
from prologue.integrations.frameworks.sglang.abi.patch_4e155ecc import FILES, PATCH_ID, REVISION
from prologue.workers.registry import activation_failure


@dataclass(slots=True)
class _Verification:
    failure: BaseException | None = None
    snapshot: tuple[object, ...] | None = None


_verification = _Verification()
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


class ActivationFailed(RuntimeError):
    """Activation was interrupted by an unexpected failure and cannot be retried."""


def raise_if_failed() -> None:
    failure = _verification.failure
    if failure is None:
        failure = activation_failure()
    if isinstance(failure, ContractError) and failure.code is ErrorCode.UNSUPPORTED_ABI:
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, str(failure), failure.pointer) from failure
    if failure is not None:
        raise ActivationFailed("native activation previously failed") from failure


def remember_failure(error: BaseException) -> None:
    if _verification.failure is None:
        _verification.failure = error


@contextmanager
def activation() -> Iterator[None]:
    raise_if_failed()
    try:
        yield
    except BaseException as error:
        remember_failure(error)
        raise


def require(condition: bool, detail: str) -> None:
    if not condition:
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, detail)


def import_native(name: str) -> ModuleType:
    try:
        return import_module(name)
    except ModuleNotFoundError as error:
        if error.name and (name == error.name or name.startswith(error.name + ".")):
            raise ContractError(ErrorCode.UNSUPPORTED_ABI, f"missing native module {name}") from error
        raise


def native_attribute(owner: Any, name: str) -> Any:
    missing = object()
    require(getattr_static(owner, name, missing) is not missing, f"missing native symbol {name}")
    value = getattr(owner, name)
    require(value is not None, f"missing native symbol {name}")
    return value


def resolve_native(path: str) -> Any:
    first, *names = path.split(".")
    owner = import_native(first)
    module_path = first
    for index, name in enumerate(names):
        module_path += "." + name
        try:
            owner = import_module(module_path)
        except ModuleNotFoundError as error:
            if error.name != module_path:
                raise
            for attribute in names[index:]:
                owner = native_attribute(owner, attribute)
            return owner
    return owner


def origin_path(module: ModuleType) -> Path:
    origin = getattr(module, "__file__", None)
    require(isinstance(origin, str) and bool(origin), f"missing native origin for {module.__name__}")
    try:
        return Path(origin).resolve()
    except OSError as error:
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, f"native origin unavailable for {module.__name__}") from error


def patched_source_root() -> Path:
    require(os.environ.get("PROLOGUE_SGLANG_REVISION") == REVISION, "SGLang revision differs from the patch profile")
    package = origin_path(import_native("sglang")).parent
    root = package / "srt"
    for name, (_, expected) in FILES.items():
        path = root / name
        try:
            actual = sha256(path.read_bytes()).hexdigest()
        except OSError as error:
            raise ContractError(ErrorCode.UNSUPPORTED_ABI, f"native source unavailable for {name}") from error
        require(actual == expected, f"native source digest differs for {name}")
    return root


def native_function(module: ModuleType, value: object, parameters: tuple[str, ...], *,
                    defaults: Mapping[str, object] | None = None) -> Callable[..., Any]:
    try:
        value = unwrap(value)
    except ValueError as error:
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, f"invalid native wrapper in {module.__name__}") from error
    require(callable(value), f"missing native callable in {module.__name__}")
    origin = getattr(getattr(value, "__code__", None), "co_filename", "")
    try:
        native_signature = signature(value)
    except (TypeError, ValueError) as error:
        raise ContractError(ErrorCode.UNSUPPORTED_ABI, f"invalid native signature in {module.__name__}") from error
    actual = tuple((item.name, item.kind, item.default) for item in native_signature.parameters.values())
    defaults = {} if defaults is None else defaults
    expected = tuple((name, Parameter.POSITIONAL_OR_KEYWORD, defaults.get(name, Parameter.empty))
                     for name in parameters)
    require(Path(origin).resolve() == origin_path(module)
            and getattr(value, "__module__", None) == module.__name__ and actual == expected
            and not getattr(value, "__kwdefaults__", None),
            f"native owner or signature differs in {module.__name__}")
    return value


def _snapshot() -> tuple[object, ...]:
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
        defaults = getattr(target, "__kwdefaults__", None)
        result.append(defaults)
        # The verified signatures never take keyword-only arguments. Reject injected keys
        # without scanning the dictionary and fingerprint only the code's declared keys.
        if defaults:
            code = target.__code__
            first = code.co_argcount
            keys = code.co_varnames[first:first + code.co_kwonlyargcount]
            require(len(defaults) <= len(keys), "native keyword defaults differ from the signature")
            for key in keys:
                if key in defaults:
                    result.extend((key, defaults[key]))
        result.append(None)
    return tuple(result)


def verify_loaded() -> None:
    raise_if_failed()
    with activation():
        snapshot = _snapshot()
        prior = _verification.snapshot
        if prior is not None and len(prior) == len(snapshot) and all(
            before is after for before, after in zip(prior, snapshot, strict=True)
        ):
            return
        _verify_loaded()
        _verification.snapshot = snapshot


def verify_callback() -> None:
    raise_if_failed()
    if _verification.snapshot is not None or any(name in sys.modules for name in _patched_modules):
        verify_loaded()


def _verify_loaded() -> None:
    root = patched_source_root()
    for name in FILES:
        module = sys.modules.get("sglang.srt." + name.removesuffix(".py").replace("/", "."))
        if module is not None:
            require(origin_path(module) == (root / name).resolve()
                    and getattr(module, "__prologue_patch__", None) == PATCH_ID,
                    f"loaded module has an unverified patch origin: {module.__name__}")

    common = sys.modules.get("sglang.srt.mem_cache.common")
    schedule = sys.modules.get(_schedule_module)
    if schedule is not None:
        require(origin_path(schedule) == (root / "managers/schedule_batch.py").resolve()
                and getattr(schedule, "__prologue_patch__", PATCH_ID) == PATCH_ID,
                "schedule_batch has an unverified origin")
    if common is not None:
        allocation = native_function(common, native_attribute(common, "alloc_for_extend"), ("batch",))
        if schedule is not None:
            require(unwrap(native_attribute(schedule, "alloc_for_extend")) is allocation,
                    "schedule_batch does not share alloc_for_extend")
    paged = sys.modules.get("sglang.srt.mem_cache.allocator.paged")
    allocator = sys.modules.get("sglang.srt.hardware_backend.npu.allocator_npu")
    if paged is not None:
        naive = native_function(paged, native_attribute(paged, "alloc_extend_naive"), (
            "prefix_lens", "seq_lens", "last_loc", "free_pages", "out_indices", "page_size", "device",
        ))
        if allocator is not None:
            require(unwrap(native_attribute(allocator, "alloc_extend_naive")) is naive,
                    "allocator_npu does not share alloc_extend_naive")
    if allocator is not None:
        owner = native_attribute(allocator, "NPUPagedTokenToKVPoolAllocator")
        native_function(allocator, native_attribute(owner, "alloc_extend"), (
            "self", "prefix_lens", "prefix_lens_cpu", "seq_lens", "seq_lens_cpu", "last_loc",
            "extend_num_tokens", "num_new_pages",
        ), defaults={"num_new_pages": None})
    pp = sys.modules.get("sglang.srt.managers.scheduler_pp_mixin")
    if pp is not None:
        owner = native_attribute(pp, "SchedulerPPMixin")
        for name in ("event_loop_pp", "event_loop_pp_disagg_prefill", "event_loop_pp_disagg_decode"):
            native_function(pp, native_attribute(owner, name), ("self",))
        native_function(pp, native_attribute(owner, "_pp_launch_batch"), (
            "self", "mb_id", "pp_proxy_tensors", "mb_metadata", "last_rank_comm_queue",
        ))
    prebuilt = sys.modules.get("sglang.srt.disaggregation.decode_schedule_batch_mixin")
    if prebuilt is not None:
        owner = native_attribute(prebuilt, "ScheduleBatchDisaggregationDecodeMixin")
        native_function(prebuilt, native_attribute(owner, "prepare_for_prebuilt"), ("self",))
        native_function(prebuilt, native_attribute(owner, "process_prebuilt"), ("self", "server_args", "future_map"))
    results = sys.modules.get("sglang.srt.managers.scheduler_components.batch_result_processor")
    if results is not None:
        owner = native_attribute(results, "SchedulerBatchResultProcessor")
        native_function(results, native_attribute(owner, "process_batch_result_prebuilt"), ("self", "batch"))
