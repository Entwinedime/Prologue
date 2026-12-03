"""Describe the native paged KV and expert layouts."""

from bisect import bisect_right
from collections import Counter
from collections.abc import Sequence
from dataclasses import asdict, dataclass
from itertools import accumulate
from math import prod
from typing import Any, Self

from prologue.common.workload import ExpertRoutes, Record
from prologue.integrations.platforms.ascend.spec import ASCEND


@dataclass(frozen=True, slots=True)
class MhaKvLayout:
    start_layer: int
    end_layer: int
    head_num: int
    dtype: str
    key_token_bytes: int
    value_token_bytes: int

    @classmethod
    def from_pool(cls, pool: Any) -> Self:
        key, value = pool.k_buffer, pool.v_buffer
        if key.ndim != 5 or value.ndim != 5:
            raise NotImplementedError("KV transfer layout requires contiguous paged MHA buffers")

        # The native page and layer axes precede the per-token head dimensions.
        key_bytes, value_bytes = (prod(buffer.shape[3:]) * buffer.element_size() for buffer in (key, value))
        return cls(pool.start_layer, pool.start_layer + pool.layer_num, pool.head_num, str(key.dtype),
                   key_bytes, value_bytes)

    @classmethod
    def read(cls, value: dict) -> Self:
        return cls(**value)

    def document(self) -> dict:
        return asdict(self)

    def buffers(self, token_capacity: int, page_size: int) -> "KvBufferAddresses":
        layers = self.end_layer - self.start_layer
        widths = [self.key_token_bytes] * layers + [self.value_token_bytes] * layers
        lengths = [width * ((token_capacity // page_size + 1) * page_size) for width in widths]

        # These are disjoint coordinates for native address arithmetic, never process or device pointers.
        starts = list(accumulate(lengths, initial=1))[:-1]
        return KvBufferAddresses(self, page_size, starts, lengths, [width * page_size for width in widths])


class KvBufferAddresses:
    def __init__(
        self, layout: MhaKvLayout, page_size: int, starts: list[int], lengths: list[int], item_bytes: list[int],
    ) -> None:
        self.layout = layout
        self.page_size = page_size
        layers = layout.end_layer - layout.start_layer
        self.token_bytes = [layout.key_token_bytes] * layers + [layout.value_token_bytes] * layers
        self.starts, self.lengths, self.item_bytes = starts, lengths, item_bytes

        self.addresses = sorted((address, index) for index, address in enumerate(starts))

    def native_infos(self) -> tuple[list[int], list[int], list[int]]:
        return self.starts, self.lengths, self.item_bytes

    def locate(self, address: int, length: int) -> tuple[int, int, int]:
        position = bisect_right(self.addresses, (address, len(self.starts))) - 1
        _, index = self.addresses[position]
        if position < 0 or length < 0 or address + length > self.starts[index] + self.lengths[index]:
            raise ValueError("native KV transfer lies outside one observed buffer")
        return index, address - self.starts[index], length

    def regions(self, address: int, length: int) -> list[dict]:
        index, offset, length = self.locate(address, length)
        layers = self.layout.end_layer - self.layout.start_layer
        width = self.token_bytes[index]
        component = 0 if index < layers else self.layout.key_token_bytes
        token_bytes = self.layout.key_token_bytes + self.layout.value_token_bytes
        regions = []
        stop = offset + length

        # Only partial first/last rows split; any intervening full rows stay one range.
        while offset < stop:
            token, begin = divmod(offset, width)
            remaining = stop - offset
            if begin:
                tokens, end = 1, min(width, begin + remaining)
            elif remaining >= width:
                tokens, end = remaining // width, width
            else:
                tokens, end = 1, remaining

            regions.append({
                "layer": self.layout.start_layer + index % layers,
                "token_begin": token, "token_end": token + tokens,
                "slice": {"token_bytes": token_bytes, "begin": component + begin, "end": component + end},
            })
            offset += (end - begin) * tokens

        return regions


class ExpertBatch:
    def __init__(self, routes: ExpertRoutes, size: int, rank: int) -> None:
        self.routes = routes
        self.size = size
        self.rank = rank

        if size == 1:
            self.layout, self.compute_rows = f"{ASCEND.name}_standard", "expert_input_tokens"
        else:
            self.layout, self.compute_rows = f"{ASCEND.name}_deepep_normal_alltoall", "expert_received_tokens"

        # Parameters address the local expert-layer sequence; workload routes retain actual model layer IDs.
        self.layer_parameters = {layer: f"expert/{index}/received" for index, layer in enumerate(routes.layers)}
        if any(layer["experts"] % size for layer in routes.layers.values()):
            raise ValueError("EP group must partition the native routed experts")

    def observation_conditions(self, requests: Sequence[Record]) -> list[tuple[int, str, bool]]:
        prompts = {request["id"]: request["prompt_tokens"] for request in requests}
        conditions = set()
        for local, (layer, geometry) in enumerate(sorted(self.routes.layers.items())):
            width = geometry["experts"] // self.size
            begin, end = self.rank * width, (self.rank + 1) * width
            for identity, layers in self.routes.assignments.items():
                for first, last, experts in layers[layer]:
                    receiving = any(begin <= expert < end for expert in experts)
                    if first < prompts[identity]:
                        conditions.add((local, "prefill", receiving))

                    if last > prompts[identity]:
                        conditions.add((local, "decode", receiving))

            # Unused table positions cannot require observing an additional receiver.
            for first, _, experts in self.routes.padding_routes.get(layer, ()):
                if first < self.routes.padding_limit:
                    conditions.add((local, "padding", any(begin <= expert < end for expert in experts)))

        return sorted(conditions)

    def bind_batch(self, parameters: dict[str, int], members: Sequence[Record]) -> dict:
        """Bind local expert rows and return the peer inputs for this invocation."""
        model_tokens = parameters["model_tokens"]
        self.routes.check_batch(members, model_tokens)

        if model_tokens % self.size:
            raise ValueError("DeepEP input must be padded before splitting tokens across its group")

        traffic = {}
        for layer, key in self.layer_parameters.items():
            width = self.routes.layers[layer]["experts"] // self.size
            start = self.rank * width
            loads: Counter[int] = Counter()
            for count, experts in self.routes.batch_segments(members, layer, model_tokens):
                for expert in experts:
                    if start <= expert < start + width:
                        loads[expert] += count

            parameters[key] = sum(loads.values())
            parameters[f"{key}/active"] = len(loads)
            parameters[f"{key}/max"] = max(loads.values(), default=0)
            if self.size > 1:
                sent, received = self.combine_counts(members, model_tokens, layer)
                traffic[key] = {"send": sent, "receive": received}

        return {"expert_traffic": traffic} if traffic else {}

    def combine_counts(
        self, members: Sequence[Record], model_tokens: int, layer: int,
    ) -> tuple[list[int], list[int]]:
        width = self.routes.layers[layer]["experts"] // self.size
        rows = model_tokens // self.size
        sent, received = [0] * self.size, [0] * self.size
        position = 0

        for count, experts in self.routes.batch_segments(members, layer, model_tokens):
            receivers = Counter(expert // width for expert in experts)
            end = position + count

            # Dispatch partitions padded token order; Combine reverses exactly those peer-wise transfers.
            for sender in range(position // rows, (end - 1) // rows + 1):
                overlap = min(end, (sender + 1) * rows) - max(position, sender * rows)
                if sender == self.rank:
                    for receiver, copies in receivers.items():
                        received[receiver] += overlap * copies

                sent[sender] += overlap * receivers[self.rank]

            position = end

        return sent, received

    def scope(self, enclosing: Record, layer: int | None) -> tuple[dict[str, int], dict[str, str]]:
        parameters = {name: value for name, value in enclosing["parameters"].items() if not name.startswith("expert/")}
        arguments = {name: name for name in parameters if name not in enclosing["constants"]}
        if layer is not None:
            key = self.layer_parameters[layer]
            for name, source in (
                ("expert_received_tokens", key),
                ("expert_active_count", f"{key}/active"),
                ("expert_max_load", f"{key}/max"),
            ):
                if name not in parameters:
                    parameters[name] = enclosing["parameters"][source]
                    arguments[name] = source
        return parameters, arguments
