"""Select native observation hooks when the worker activates its framework plugin."""

import ctypes
from contextlib import nullcontext
from pathlib import Path
from typing import Any, assert_never

from prologue.common.capture import JsonObject
from prologue.common.io import write_json
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS
from prologue.integrations.frameworks.sglang.observation.primitives import ObservationMode
from prologue.integrations.platforms.ascend.runtime.profiling import (
    AscendHostProfile,
    AscendLightweightProfile,
    AscendMarkers,
    AscendProfiling,
    AscendSpecializations,
)
from prologue.integrations.platforms.ascend.spec import ASCEND


def install(description: JsonObject) -> None:
    mode = ObservationMode(description["observation_mode"])
    device_api = f"torch.{ASCEND.device_type}"
    shard_transport = None
    if description["local_shards"]:
        from prologue.integrations.frameworks.sglang.observation.staging import ShardTransport

        shard_transport = ShardTransport

    match mode:
        case ObservationMode.STRUCTURAL | ObservationMode.RESOURCE_TRACE:
            _install_structural(description, device_api, shard_transport)
        case ObservationMode.LATENCY_ONLY | ObservationMode.PERFORMANCE_TIMING | ObservationMode.HOST_TIMING:
            _install_latency_or_timing(description, mode, device_api, shard_transport)
        case _:
            assert_never(mode)


def _install_latency_or_timing(
    description: JsonObject, mode: ObservationMode, device_api: str, shard_transport: Any,
) -> None:
    from prologue.integrations.frameworks.sglang.observation.timing import NativeTiming

    if mode == ObservationMode.HOST_TIMING:
        timing = NativeTiming(description, host_profile=AscendHostProfile)
    else:
        if mode == ObservationMode.LATENCY_ONLY and getattr(ctypes.CDLL(None), "prologue_set_runtime_enabled", None):
            raise ValueError("latency measurement requires the native observer to be unloaded")
        profile = AscendLightweightProfile if mode == ObservationMode.PERFORMANCE_TIMING else None
        timing = NativeTiming(description, lightweight_profile=profile, specializations=AscendSpecializations())

    if shard_transport is not None:
        auxiliary = timing.host.auxiliary if timing.host is not None else nullcontext
        record = timing.host.local_exchange if timing.host is not None else None
        shard_transport(description["output"], auxiliary, record).install(description)

    timing.install(device_api)


def _install_structural(description: JsonObject, device_api: str, shard_transport: Any) -> None:
    from prologue.integrations.frameworks.sglang.observation.observers import SGLangObservation
    from prologue.integrations.frameworks.sglang.observation.timing import RequestTiming

    HookTable.group(AscendProfiling.hooks()).install()
    observation = SGLangObservation(description, AscendMarkers())
    observation.install(device_api, shard_transport)

    requests = RequestTiming(observation.content.aliases)
    requests.install()
    window = 0

    def publish_timing(original: Any, scheduler: Any, *args: Any, **kwargs: Any) -> Any:
        nonlocal window
        result = original(scheduler, *args, **kwargs)
        if result and observation.window.drained and observation.window.phase == "source":
            rank = observation.parallel["rank"]
            directory = Path(description["instance_directory"])
            write_json(directory / f"request-timing-{window}-{rank}.json", {"requests": requests.document()},
                       replace=False)
            requests.reset()
            window += 1
        return result

    HookTable.around(SYMBOLS.scheduler_flush_cache, publish_timing)
