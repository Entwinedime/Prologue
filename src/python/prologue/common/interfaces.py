"""The platform contract shared by device capture, host analysis and CPU-only control."""

from collections.abc import Callable
from dataclasses import dataclass
from typing import Any, Protocol


@dataclass(frozen=True)
class PlatformDomain:
    name: str
    device_type: str
    runtime_domain_key: str
    collective_backend: str
    strided_attention: tuple[str, ...]
    pd_transfer: str
    paged_extend_kernel_limit: int | None
    native_symbols: tuple[tuple[str, str, str], ...] = ()


class DeviceAPI(Protocol):
    def device_count(self) -> int: ...
    def set_device(self, index: int) -> None: ...
    def synchronize(self) -> None: ...
    def current_stream(self) -> Any: ...
    def Event(self, *, enable_timing: bool = False) -> Any: ...


class DeviceRuntime(Protocol):
    domain: PlatformDomain
    api: DeviceAPI
    markers: type
    profiling: type
    host_profile: type
    lightweight_profile: type
    specializations: type
    export: type
    copy_sampler: type
    scoped_tasks: type
    observation: type
    tensor_layouts: Callable
    expert_environment: dict[str, str]

    def bind_worker(self, logical_device: int) -> None: ...
    def kv_token_layout(self, key, value) -> tuple[str, int, int]: ...
    def load_weight_bridge(self) -> None: ...
    def move_weight(self, tensor, backing, to_device: bool) -> None: ...


class Deployment(Protocol):
    driver_mounts: tuple[str, ...]

    @staticmethod
    def source_docker_runtime() -> str: ...

    @staticmethod
    def capture_entrypoint() -> str: ...


class PlatformBackend(Protocol):
    deployment: type[Deployment]
    host_alignment: type
    collectives: type
    transport_profile: type
    observed_services: type
    trace: type
    interval: type
    thread_intervals: type
    recording: type
    reference_evidence: type
    stream_effects: type
    profile_glob: str
    image_tag: str
