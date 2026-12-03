"""Select native observation hooks when the worker activates its framework plugin."""

import ctypes
from contextlib import nullcontext
from pathlib import Path

from prologue.common.io import write_json
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS
from prologue.integrations.platforms.ascend.runtime.profiling import (
    AscendHostProfile,
    AscendLightweightProfile,
    AscendMarkers,
    AscendProfiling,
    AscendSpecializations,
)
from prologue.integrations.platforms.ascend.spec import ASCEND


def install(description):
    device_api = f"torch.{ASCEND.device_type}"
    shard_transport = None

    if description["local_shards"]:
        from prologue.integrations.frameworks.sglang.observation.staging import ShardTransport

        shard_transport = ShardTransport

    # A latency-only worker must start without the observer bridge or a device profiler.
    if description["latency_only"]:
        from prologue.integrations.frameworks.sglang.observation.host_timing import NativeTiming


        if description["performance_timing"]:
            timing = NativeTiming(description, lightweight_profile=AscendLightweightProfile,
                                  specializations=AscendSpecializations())
        elif description["host_timing"]:
            timing = NativeTiming(description, host_profile=AscendHostProfile)
        elif "attention_sites" in description:
            from prologue.integrations.frameworks.sglang.observation.model_samples import (
                DecodeAttentionObservation,
            )

            timing = NativeTiming(description, attention=DecodeAttentionObservation)
        else:
            if getattr(ctypes.CDLL(None), "prologue_set_runtime_enabled", None) is not None:
                raise ValueError("latency measurement requires the native observer to be unloaded")
            timing = NativeTiming(description, specializations=AscendSpecializations())

        if shard_transport is not None:
            auxiliary = timing.host.auxiliary if timing.host is not None else nullcontext
            record = timing.host.local_exchange if timing.host is not None else None
            shard_transport(description["output"], auxiliary, record).install(description)

        timing.install(device_api)
        return

    from prologue.integrations.frameworks.sglang.observation.observers import SGLangObservation

    HookTable.group(AscendProfiling.hooks()).install()
    markers = AscendMarkers()
    observation = SGLangObservation(description, markers)
    observation.install(device_api, shard_transport)

    from prologue.integrations.frameworks.sglang.observation.host_timing import RequestTiming

    requests = RequestTiming(observation.content.aliases)
    requests.install()
    window = 0

    def publish_timing(original, scheduler, *args, **kwargs):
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
