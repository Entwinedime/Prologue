"""Static Ascend capabilities shared by capture, analysis and CPU control."""

from dataclasses import dataclass
from types import MappingProxyType


@dataclass(frozen=True, slots=True)
class AscendSpec:
    name: str = "ascend"
    device_type: str = "npu"
    runtime_domain_key: str = "torch_npu"
    collective_backend: str = "hccl"
    strided_attention: tuple[str, ...] = ("ascend",)
    pd_transfer: str = "ascend"
    paged_extend_kernel_limit: int = 200
    image_tag: str = "ubuntu22.04"
    profile_glob: str = "*_ascend_pt"

    @property
    def expert_environment(self) -> MappingProxyType[str, str]:
        return MappingProxyType({
            "DEEP_USE_ALLTOALL_MODE": "1",
            "DEEPEP_HCCL_BUFFSIZE": "1024",
            "HCCL_BUFFSIZE": "1024",
        })


ASCEND = AscendSpec()
