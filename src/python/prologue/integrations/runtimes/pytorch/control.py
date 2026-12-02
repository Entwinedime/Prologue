"""Execute CPU metadata operations and keep native tensors bound to simulated producers."""

from itertools import count

import torch
import torch.distributed as distributed
from torch.multiprocessing.reductions import StorageWeakRef

from prologue.integrations.runtimes.pytorch.shared import CpuTransfer


class MetadataWork:
    def __init__(self, peer, handle: object, tensor: torch.Tensor | None, wait_operation: str, *, context=None) -> None:
        self.peer = peer
        self.handle = handle
        self.tensor = tensor
        self.wait_operation = wait_operation
        self.context = context
        self.finished = False

    def wait(self) -> bool:
        if self.handle is not None and not self.finished:
            message = self.handle
            if self.wait_operation == "metadata_wait":
                execution = self.context.get() if self.context is not None else None
                message = {"key": self.handle, "execution": execution}
            values = self.peer.exchange(self.wait_operation, message)
            if self.tensor is not None:
                self.tensor.copy_(torch.tensor(values, dtype=self.tensor.dtype).reshape_as(self.tensor))
            self.finished = True
        return True


class TensorValues:
    def __init__(self, namespace) -> None:
        self.namespace = namespace
        self.sequence = count()
        self.bindings = {}

    def allocate(self, tensor):
        storage = tensor.untyped_storage()
        entry = self.bindings.get(storage._cdata)
        if entry is None or entry[0].expired():
            binding = {"identity": f"native-storage/{self.namespace}/{next(self.sequence)}", "version": 0}
        else:
            binding = {**entry[1], "version": entry[1]["version"] + 1}
        self.bindings[storage._cdata] = StorageWeakRef(storage), binding
        return binding

    def binding(self, tensor, name):
        entry = self.bindings.get(tensor.untyped_storage()._cdata)
        if entry is not None and not entry[0].expired():
            return entry[1]
        if tensor.numel() != 0:
            raise ValueError(f"native tensor has no live core producer: {name}")

        # Empty buffers carry geometry without requiring transport or a producer.
        return self.allocate(tensor)

    def alias(self, source, target):
        self.publish({"value": target}, {"value": self.binding(source, "value")})

    def inputs(self, tensors):
        return {name: self.binding(tensor, name) for name, tensor in tensors.items()}

    def publish(self, tensors, values):
        for name, tensor in tensors.items():
            storage = tensor.untyped_storage()

            # References do not retain native allocations or make their simulated contents ready.
            self.bindings[storage._cdata] = StorageWeakRef(storage), values[name]

    def live(self):
        self.bindings = {key: entry for key, entry in self.bindings.items() if not entry[0].expired()}
        return sorted({entry[1]["identity"] for entry in self.bindings.values()})


def install_distributed(bridge, names):
    for name in names:
        operation = getattr(bridge, name)
        setattr(distributed, name, operation)
        setattr(distributed.distributed_c10d, name, operation)


class CpuCollectives:
    """Return the virtual protocol's collective result to native control at its existing collective boundary."""

    def __init__(self, peer, world, groups) -> None:
        self.peer = peer
        self.world = world
        self.groups = groups

    @classmethod
    def install(cls, peer, world, groups) -> None:
        install_distributed(cls(peer, world, groups), ("broadcast", "all_gather_into_tensor", "all_reduce"))

    def exchange(self, kind, tensor, output, group, async_op, **parameters):
        if tensor.device.type != "cpu" or output.device.type != "cpu":
            raise ValueError("Native metadata collectives require CPU tensors")

        # Gloo returns locally for an empty reduction; posting it would introduce a peer rendezvous.
        handle = None
        if kind != "minimum" or tensor.numel() != 0:
            group = distributed.group.WORLD if group is None else group
            members = tuple(self.world[rank] for rank in distributed.get_process_group_ranks(group))
            handle = self.peer.exchange(
                "collective_post",
                {
                    "group": self.groups.name(group), "members": members, "kind": kind,
                    "dtype": str(tensor.dtype), "shape": list(tensor.shape),
                    "bytes": tensor.numel() * tensor.element_size(), "values": tensor.flatten().tolist(), **parameters,
                },
            )

        work = MetadataWork(self.peer, handle, output, "collective_wait")
        if async_op:
            return work
        work.wait()

    def broadcast(self, tensor, src=None, group=None, async_op=False, group_src=None):
        if group_src is not None:
            src = distributed.get_process_group_ranks(group)[group_src]
        return self.exchange("broadcast", tensor, tensor, group, async_op, source=self.world[src])

    def all_gather_into_tensor(self, output_tensor, input_tensor, group=None, async_op=False):
        return self.exchange("gather", input_tensor, output_tensor, group, async_op)

    def all_reduce(self, tensor, op=distributed.ReduceOp.SUM, group=None, async_op=False):
        if op != distributed.ReduceOp.MIN:
            raise ValueError("Native metadata polling requires a MIN reduction")
        return self.exchange("minimum", tensor, tensor, group, async_op)


class CpuPointToPoint(CpuTransfer):
    def __init__(self, peer, world, context, groups) -> None:
        super().__init__(world)
        self.peer, self.context, self.groups = peer, context, groups
        self.outside_flow_sends: list[MetadataWork] = []

    def install(self) -> None:
        install_distributed(self, CpuTransfer.operations)

    def post(self, tensor, group, tag, endpoint, group_endpoint, receiving):
        if tensor.device.type != "cpu":
            raise ValueError(
                "Native metadata transport requires CPU tensors; device transfers belong to graph execution"
            )

        execution = self.context.get()
        if execution is None:
            raise ValueError("CPU metadata post requires its native protocol context")
        group = distributed.group.WORLD if group is None else group
        message = self.describe(tensor, group, tag, endpoint, group_endpoint, receiving)
        message["group"] = self.groups.name(group)
        message["members"] = tuple(self.world[rank] for rank in distributed.get_process_group_ranks(group))

        if not receiving:
            message["values"] = tensor.flatten().tolist()
        handle = self.peer.exchange("metadata_post", {**message, "execution": execution})
        # Blocking send/recv consume the interval already measured at post.
        wait_context = self.context if execution["operation"] in {"isend", "irecv"} else None
        work = MetadataWork(self.peer, handle, tensor if receiving else None, "metadata_wait", context=wait_context)
        if not receiving and execution["operation"] == "isend" and not execution["in_flow"]:
            self.outside_flow_sends = [pending for pending in self.outside_flow_sends if not pending.finished]
            self.outside_flow_sends.append(work)
        return work

    def drain(self) -> None:
        for work in self.outside_flow_sends:
            work.wait()
        self.outside_flow_sends.clear()

    def drained(self) -> bool:
        return all(work.finished for work in self.outside_flow_sends)

    def isend(self, tensor, dst=None, group=None, tag=0, group_dst=None):
        return self.post(tensor, group, tag, dst, group_dst, False)

    def irecv(self, tensor, src=None, group=None, tag=0, group_src=None):
        return self.post(tensor, group, tag, src, group_src, True)

    def send(self, tensor, dst=None, group=None, tag=0, group_dst=None):
        self.isend(tensor, dst, group, tag, group_dst).wait()

    def recv(self, tensor, src=None, group=None, tag=0, group_src=None):
        work = self.irecv(tensor, src, group, tag, group_src)
        work.wait()
        return self.world.index(work.handle["key"][1])
