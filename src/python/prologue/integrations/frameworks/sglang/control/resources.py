"""Expose core-owned slots, pages and cache state to the native scheduler and model runner."""

from collections.abc import Callable, Iterator, Sequence
from contextlib import contextmanager
from functools import cache
from typing import TYPE_CHECKING, Any, NoReturn

import torch

from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.shared.batches import RequestSubmissions
from prologue.integrations.frameworks.sglang.shared.layouts import MhaKvLayout
from prologue.integrations.frameworks.sglang.shared.resources import PoolCoordinates
from prologue.integrations.frameworks.sglang.shared.selection import AllocationABI

if TYPE_CHECKING:
    from .workers import WorkerPeer


class AllocationDemand:
    def __init__(self) -> None:
        for method, hook in (("alloc_for_extend", self.for_extend), ("alloc_for_decode", self.for_decode)):
            HookTable.around(SYMBOLS.common + "." + method, hook)
        HookTable.around(SYMBOLS.pre_alloc, self.preallocate)

    @staticmethod
    @contextmanager
    def demand(allocator: Any, requests: Sequence[Any], tokens: Sequence[int]) -> Iterator[None]:
        allocator.demand = [
            {"request": RequestSubmissions.index(req.rid), "tokens": count}
            for req, count in zip(requests, tokens, strict=True)
        ]
        try:
            yield
        finally:
            allocator.demand = None

    def for_extend(self, original: Callable[..., Any], batch: Any) -> Any:
        with self.demand(batch.token_to_kv_pool_allocator, batch.reqs, batch.extend_lens):
            return original(batch)

    def for_decode(self, original: Callable[..., Any], batch: Any, token_per_req: int) -> Any:
        with self.demand(batch.token_to_kv_pool_allocator, batch.reqs, [token_per_req] * len(batch.reqs)):
            return original(batch, token_per_req)

    def preallocate(
        self, original: Callable[..., Any], queue: Any, req: Any, prefix_indices: torch.Tensor | None = None,
        prefix_len: int | None = None, total_prefix_len: int | None = None,
    ) -> Any:
        prefix_len = 0 if prefix_len is None else prefix_len
        total_prefix_len = prefix_len if total_prefix_len is None else total_prefix_len
        if total_prefix_len != prefix_len:
            raise ValueError("Decode preallocation requires resident prefixes; tiered loadback is not implemented")

        tokens = len(req.origin_input_ids) + max(len(req.output_ids) - 1, 0) - total_prefix_len
        slots = queue.req_to_token_pool

        # Native preallocation assigns req.prefix_indices after allocating; use its call argument for slot binding.
        slots.prefix_bindings[RequestSubmissions.index(req.rid)] = (
            {"node": req.last_node, "tokens": prefix_len} if prefix_len else None
        )

        try:
            with self.demand(queue.token_to_kv_pool_allocator, [req], [tokens]):
                return original(queue, req, prefix_indices, prefix_len, total_prefix_len)
        finally:
            del slots.prefix_bindings[RequestSubmissions.index(req.rid)]


class RequestSlots:
    def __init__(self, peer: "WorkerPeer", size: int, context: int, extra: int) -> None:
        self.peer = peer
        self.prefix_bindings = {}
        self.size = size
        self.pre_alloc_size = extra
        self._alloc_size = size + extra + 1
        self.max_context_len = context
        self.device = "cpu"

        # This is the native tensor view of core allocation results, not an independent allocator.
        self.req_to_token = torch.zeros((self._alloc_size, context), dtype=torch.int32)

    def available_size(self) -> int:
        return self.peer.call("capacity", resource="slots")

    @property
    def free_slots(self) -> list[int]:
        return [PoolCoordinates.native(slot) for slot in self.peer.call("free_slots")]

    def alloc(self, reqs: Sequence[Any]) -> list[int]:
        members = []
        for req in reqs:
            member = {"request": RequestSubmissions.index(req.rid)}

            # The opaque core handle supplies cached pages; any uncached tail remains request-owned.
            prefix = self.prefix_bindings.get(
                RequestSubmissions.index(req.rid),
                {"node": req.last_node, "tokens": len(req.prefix_indices)} if req.last_node is not None else None,
            )

            if prefix is not None:
                member["prefix"] = prefix
            members.append(member)

        bindings = self.peer.call("slots", members=members)
        for req, binding in zip(reqs, bindings, strict=True):
            req.req_pool_idx = PoolCoordinates.native(binding["slot"])
        return [req.req_pool_idx for req in reqs]

    def write(self, indices: Any, values: Any) -> None:
        self.req_to_token[indices] = values

    def free(self, req: Any) -> None:
        self.peer.call("release_request", request=RequestSubmissions.index(req.rid))
        req.req_pool_idx = None


class StateSlots:
    def __init__(self, size: int, *, peer: "WorkerPeer", field: str) -> None:
        self.peer, self.field = peer, field
        self.size = size
        self.call("declare", capacity=size)

    def call(self, operation: str, **values: Any) -> Any:
        return self.peer.call("state_slots", field=self.field, operation=operation, **values)

    def available_size(self) -> int:
        return self.call("available")

    def alloc(self) -> int | None:
        return self.call("allocate")

    def bind(self, request: Any, slot: int) -> None:
        self.call("bind", request=RequestSubmissions.index(request.rid), slot=slot)

    def free(self, slot: int) -> None:
        self.call("release", slot=slot)


class KvStorage:
    def __init__(self, size: int, page_size: int, layout: dict | None) -> None:
        self.size = size
        self.page_size = page_size
        self.buffers = None
        if layout is not None:
            descriptor = MhaKvLayout.read(layout)
            self.start_layer, self.end_layer = descriptor.start_layer, descriptor.end_layer
            self.head_num = descriptor.head_num
            self.buffers = descriptor.buffers(size, page_size)

    def get_contiguous_buf_infos(self) -> tuple[list[int], list[int], list[int]]:
        return self.buffers.native_infos()

    def maybe_get_custom_mem_pool(self) -> None:
        return None


class PageAllocator:
    def __init__(self, peer: "WorkerPeer", size: int, page_size: int, layout: dict | None, implementation: str) -> None:
        self.peer = peer
        base = resolve(SYMBOLS.base_token_to_kv_pool_allocator)
        self.free_group_begin = base.free_group_begin.__get__(self)
        self.free_group_end = base.free_group_end.__get__(self)
        self._prologue_allocation = AllocationABI(implementation)
        self.size = size
        self.page_size = page_size
        self.device = "cpu"
        self.storage = KvStorage(size, page_size, layout)
        self.is_not_in_free_group = True
        self.free_group = []
        self.demand = None

    def available_size(self) -> int:
        return self.peer.call("capacity", resource="pages") * self.page_size

    def get_kvcache(self) -> KvStorage:
        return self.storage

    def reserve(self) -> list[dict]:
        allocation = self.peer.call("allocate", members=self.demand)
        if allocation["ordering"] is not None:
            self.merge_and_sort_free(allocation["ordering"])
        return allocation["members"]

    def merge_and_sort_free(self, ordering: dict[str, int]) -> None:
        # The core already ordered the pages; ResourceCalls exposes this native operation's execution graph.
        return None

    def allocate(self, dtype: torch.dtype) -> torch.Tensor:
        return self.indices(self.reserve(), dtype)

    def indices(self, bindings: Sequence[dict], dtype: torch.dtype) -> torch.Tensor:
        # SGLang reserves physical page zero; the core uses zero-based page identities.
        indices = [index + self.page_size for binding in bindings for index in binding["indices"]]
        return torch.tensor(indices, dtype=dtype)

    def page_indices(self, pages: Sequence[int]) -> torch.Tensor:
        starts = PoolCoordinates.native(torch.tensor(pages, dtype=torch.int64)) * self.page_size
        return (starts[:, None] + torch.arange(self.page_size, dtype=torch.int64)).flatten()

    def alloc(self, need_size: int) -> torch.Tensor:
        return self.allocate(torch.int64)

    def alloc_extend(
        self, prefix_lens: torch.Tensor, prefix_lens_cpu: Any, seq_lens: torch.Tensor, seq_lens_cpu: Any,
        last_loc: torch.Tensor, extend_num_tokens: int, num_new_pages: int | None = None,
    ) -> torch.Tensor:
        alloc_extend_naive = resolve(SYMBOLS.alloc_extend_naive)

        # The declared allocator returns int32 from its paged entry points, unlike alloc().
        bindings = self.reserve()
        result = self.indices(bindings, torch.int32)
        pages = [PoolCoordinates.native(page) for binding in bindings for page in binding["new_pages"]]
        if self._prologue_allocation.extend_branch(len(pages)) == "extend_naive":
            # Replay only index computation over core-owned pages; the helper never allocates or frees them.
            free_pages = torch.tensor(pages, dtype=torch.int64)
            alloc_extend_naive(prefix_lens, seq_lens, last_loc, free_pages, result, self.page_size, "cpu")

        return result

    def alloc_decode(self, seq_lens: torch.Tensor, seq_lens_cpu: Any, last_loc: torch.Tensor) -> torch.Tensor:
        return self.allocate(torch.int32)

    def free(self, indices: torch.Tensor) -> tuple[bool, int] | None:
        if indices.numel() == 0:
            return None
        if not self.is_not_in_free_group:
            self.free_group.append(indices)
            return None
        pages = torch.unique(PoolCoordinates.page(indices, self.page_size)).tolist()
        destination_empty = self.peer.call("release_pages", pages=pages)
        return destination_empty, len(pages)


class PrefixCache:
    @classmethod
    def build(cls, context: Any) -> Any:
        # Native chunk-only storage retains its request bookkeeping and never builds a content index.
        if context.disable_radix_cache and context.effective_chunked_prefill_size is not None:
            return resolve(SYMBOLS.default_radix_cache_factory)(context)
        return cls(context.params)

    def __init__(self, params: Any) -> None:
        self.disable = params.disable
        self.req_to_token_pool = params.req_to_token_pool
        self.token_to_kv_pool_allocator = params.token_to_kv_pool_allocator
        self.peer = self.token_to_kv_pool_allocator.peer
        self.page_size = params.page_size
        self.disable_finished_insert = params.disable_finished_insert
        self.is_eagle = False
        self.device = torch.device("cpu")

        # Native request methods remain inherited; no native tree, allocator or eviction state is created.
        self.root_node = 0
        self._reset_session_radix_state()
        self.match_result = resolve(SYMBOLS.match_result)
        self._empty_match_result = self.match_result(torch.empty(0, dtype=torch.int64), 0, 0, 0)

    def reset(self) -> NoReturn:
        # Each simulation starts with its own resource pool; native flush must not create a second tree.
        raise NotImplementedError("reset prefix state by starting a new simulation resource pool")

    def key_tokens(self, key: Any) -> list[int]:
        return list(key.page_aligned(self.page_size).raw_token_ids())

    def match_prefix(self, params: Any) -> Any:
        if self.disable:
            return self._empty_match_result
        result = self.peer.call("prefix", operation="match", tokens=self.key_tokens(params.key))
        self.record_split(*result["split"])

        # The core supplies the current binding, including splits; no mirrored native tree is maintained.
        indices = self.token_to_kv_pool_allocator.page_indices(result["pages"])
        node = result["node"]
        return self.match_result(indices, node, node, node)

    def insert(self, params: Any) -> Any:
        result_type = resolve(SYMBOLS.insert_result)
        if self.disable:
            return result_type(prefix_len=0)
        tokens = self.key_tokens(params.key)
        indices = params.value[: len(tokens)]
        pages = PoolCoordinates.page(indices[:: self.page_size], self.page_size).tolist()
        result = self.peer.call("prefix", operation="insert", tokens=tokens, pages=pages)
        self.record_split(*result["split"])
        return result_type(prefix_len=result["existing_tokens"], last_device_node=result["node"])

    def inc_lock_ref(self, node: int) -> Any:
        delta = 0 if self.disable else self.peer.call("prefix", operation="lock", node=node, acquire=True)
        return resolve(SYMBOLS.inc_lock_ref_result)(delta=delta)

    def dec_lock_ref(self, node: int, params: Any = None) -> Any:
        delta = 0 if self.disable else self.peer.call("prefix", operation="lock", node=node, acquire=False)
        return resolve(SYMBOLS.dec_lock_ref_result)(delta=delta)

    def evict(self, params: Any) -> Any:
        result_type = resolve(SYMBOLS.evict_result)
        if self.disable:
            return result_type()
        evicted = 0
        for pages in self.peer.call("prefix", operation="evict", tokens=params.num_tokens):
            # Keep each native leaf release separate so allocator ordering remains native-visible.
            indices = self.token_to_kv_pool_allocator.page_indices(pages)
            self.token_to_kv_pool_allocator.free(indices)
            evicted += indices.numel()
        return result_type(num_tokens_evicted=evicted)

    def cache_unfinished_req(self, req: Any, chunked: bool = False) -> None:
        super().cache_unfinished_req(req, chunked=chunked)
        if not self.disable:
            self.peer.call(
                "bind_prefix",
                request=RequestSubmissions.index(req.rid),
                node=req.last_node,
                tokens=len(req.prefix_indices),
            )

    def evictable_size(self) -> int:
        return 0 if self.disable else self.peer.call("capacity", resource="evictable_tokens")

    def protected_size(self) -> int:
        return 0 if self.disable else self.peer.call("capacity", resource="protected_tokens")


class UnexecutedModel(torch.nn.Module):
    def forward(self, *args: Any, pp_proxy_tensors: Any = None, **kwargs: Any) -> NoReturn:
        raise RuntimeError("Model execution belongs to the core graph")


class MetadataRunner:
    def __init__(
        self, *args: Any, peer: "WorkerPeer", rendezvous: str, kv_layout: dict | None, allocator: str,
        **kwargs: Any,
    ) -> None:
        self.peer = peer
        self.rendezvous = rendezvous
        self.kv_layout = kv_layout
        self.allocator_implementation = allocator
        super().__init__(*args, **kwargs)

    def load_model(self) -> None:
        self.model = UnexecutedModel()
        self.model.start_layer, self.model.end_layer = resolve(SYMBOLS.get_pp_indices)(
            self.model_config.num_hidden_layers, self.pp_rank, self.pp_size
        )
        self.dtype = self.model_config.dtype
        self.sliding_window_size = self.model_config.sliding_window_size
        self.weight_load_mem_usage = 0
        self.load_config = None

    def init_threads_binding(self) -> None:
        torch.set_num_threads(1)

    def init_torch_distributed(self) -> int:
        # Native request/control collectives run on CPU; model collectives belong to the simulated graph.
        parallel_state = resolve(SYMBOLS.parallel_state)
        parallel_state.init_distributed_environment(
            backend="gloo",
            world_size=self.tp_size * self.pp_size,
            rank=self.pp_rank * self.tp_size + self.tp_rank,
            local_rank=0,
            distributed_init_method=self.rendezvous,
        )
        parallel_state.initialize_model_parallel(
            tensor_model_parallel_size=self.tp_size,
            pipeline_model_parallel_size=self.pp_size,
            expert_model_parallel_size=self.moe_ep_size,
        )
        resolve(SYMBOLS.initialize_dp_attention)(self.server_args, self.model_config)
        self.tp_group = parallel_state.get_tp_group()
        self.pp_group = parallel_state.get_pp_group()
        self.attention_tp_group = resolve(SYMBOLS.get_attention_tp_group)()

        return 0

    def _resolve_memory_pool_config(self, pre_model_load_memory: int) -> Any:
        return resolve(SYMBOLS.memory_pool_config)(
            max_total_num_tokens=self.server_args.max_total_tokens,
            max_running_requests=self.server_args.max_running_requests,
        )

    def _init_pools(self) -> None:
        context = self.model_config.context_len + resolve(SYMBOLS.get_req_to_token_extra_context_len)(self.server_args)
        extra = (
            self.server_args.disaggregation_decode_extra_slots
            if self.server_args.disaggregation_mode == "decode" else 0
        )

        # The observed worker uses paged allocation even at page_size=1; only PD defers and sorts returned pages.
        reuse = "deferred_sorted" if self.server_args.disaggregation_mode in {"prefill", "decode"} else "prepend"
        self.peer.call("declare_resources", slots=self.max_running_requests + extra,
                       page_reuse=reuse, fields=["output_token"])
        self.req_to_token_pool = RequestSlots(self.peer, self.max_running_requests, context, extra)
        self.token_to_kv_pool_allocator = PageAllocator(
            self.peer,
            self.max_total_num_tokens,
            self.server_args.page_size,
            self.kv_layout,
            self.allocator_implementation,
        )
        self.token_to_kv_pool = self.token_to_kv_pool_allocator.storage

    def init_shared_mooncake_transfer_engine(self) -> None:
        # The transfer adapter submits graph work; prediction never opens a physical transport engine.
        self.shared_mooncake_transfer_engine = None

    def init_attention_backends(self) -> None:
        self.prefill_attention_backend_str = "torch_native"
        self.decode_attention_backend_str = "torch_native"

    def init_cuda_graphs(self, capture_decode_cuda_graph: bool = True) -> None:
        self.eager_runner = None
        self.prefill_cuda_graph_runner = None
        self.decode_cuda_graph_runner = None
        self.graph_mem_usage = 0


@cache
def resource_types() -> tuple[type[PrefixCache], type[MetadataRunner]]:
    class CorePrefixCache(PrefixCache, resolve(SYMBOLS.radix_cache)):
        pass

    class CoreMetadataRunner(MetadataRunner, resolve(SYMBOLS.model_runner)):
        pass

    return CorePrefixCache, CoreMetadataRunner
