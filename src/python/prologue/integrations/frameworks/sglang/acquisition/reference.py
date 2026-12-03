"""Expose native source facts and protocol contracts to independent verification."""


from prologue.integrations.frameworks.sglang.shared.configuration import CaptureInput, ServingInput
from prologue.integrations.frameworks.sglang.shared.layouts import KvBufferAddresses, MhaKvLayout
from prologue.integrations.frameworks.sglang.shared.lowering import SourceLayout
from prologue.integrations.runtimes.pytorch.protocol import CpuProtocolWork
from prologue.integrations.runtimes.pytorch.shared import CpuTransfer

capture_input = CaptureInput
serving_input = ServingInput
cpu_protocol = CpuProtocolWork
cpu_transfer = CpuTransfer


def observed_scopes(raw, layouts):
    return SourceLayout(raw["environment"], layouts).lower(raw["scopes"])


def kv_buffers(recording):
    native = recording["registration"]
    return KvBufferAddresses(MhaKvLayout.read(recording["layout"]), recording["page_size"],
                             native["pointers"], native["lengths"], native["page_bytes"])
