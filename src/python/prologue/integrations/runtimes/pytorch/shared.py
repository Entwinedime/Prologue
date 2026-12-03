"""Inspect native CPU point-to-point transfers at the PyTorch boundary."""

import inspect
from collections.abc import Callable, Iterator, Sequence
from functools import partial
from operator import itemgetter
from typing import Any

Transfer = dict[str, Any]


class CpuTransfer:
    """Read the original native operands before the backend serializes them."""

    operations = {"send": "dst", "recv": "src", "isend": "dst", "irecv": "src"}
    route = staticmethod(itemgetter("group", "source", "target", "tag"))

    def __init__(self, world: Sequence[int] | None = None) -> None:
        self.world = world

    @staticmethod
    def identity(description: Transfer) -> Transfer:
        # Private object serialization can change byte counts without changing the native control operation.
        return {name: description[name] for name in ("group", "source", "target", "tag", "receiving", "dtype")}

    @classmethod
    def hooks(cls, invoke: Callable[..., Any]) -> Iterator[tuple[str, Callable[..., Any]]]:
        import torch.distributed as distributed

        for name in cls.operations:
            hook = partial(invoke, name, inspect.signature(getattr(distributed, name)))
            for module in ("torch.distributed", "torch.distributed.distributed_c10d"):
                yield f"{module}.{name}", hook

    def native(
        self, name: str, signature: inspect.Signature, args: tuple, kwargs: dict,
    ) -> tuple[Transfer, Any] | None:
        import torch.distributed as distributed

        bound = signature.bind(*args, **kwargs)
        bound.apply_defaults()
        values = bound.arguments
        tensor = values["tensor"]

        if tensor.device.type != "cpu":
            return None

        group = distributed.group.WORLD if values["group"] is None else values["group"]
        endpoint = self.operations[name]
        return self.describe(tensor, group, values["tag"], values[endpoint], values.get("group_" + endpoint),
                             endpoint == "src"), group

    def describe(
        self, tensor: Any, group: Any, tag: int, endpoint: int | None,
        group_endpoint: int | None, receiving: bool,
    ) -> Transfer:
        import torch.distributed as distributed

        group = distributed.group.WORLD if group is None else group
        if group_endpoint is not None:
            endpoint = distributed.get_global_rank(group, group_endpoint)
        if endpoint is None:
            raise ValueError("Native metadata receive requires an explicit sender")

        world = self.world if self.world is not None else range(distributed.get_world_size())
        local = distributed.get_rank()
        source, target = (endpoint, local) if receiving else (local, endpoint)
        return {
            "group": group.group_name, "source": world[source], "target": world[target],
            "tag": tag, "receiving": receiving, "dtype": str(tensor.dtype), "shape": list(tensor.shape),
            "elements": tensor.numel(), "element_bytes": tensor.element_size(),
        }
