"""Observe routed model work on the same native expert placement as serving."""

from collections.abc import Callable, Sequence
from contextlib import AbstractContextManager, nullcontext
from functools import partial, update_wrapper
from typing import TYPE_CHECKING, Any

import torch

from prologue.common.capture import CapturedCall, JsonObject
from prologue.common.workload import ExpertRoutes, RoutedContent, WorkloadContent
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.observation.primitives import moe_grouped_gemm
from prologue.integrations.frameworks.sglang.observation.worker_layout import ModuleStructure
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors, RoutedCacheKeys
from prologue.integrations.frameworks.sglang.shared.layouts import ExpertBatch

if TYPE_CHECKING:
    from prologue.integrations.frameworks.sglang.observation.observers import SGLangObservation


class ExpertScopes:
    def __init__(self, observation: "SGLangObservation", modules: dict[str, Any]) -> None:
        import os

        self.observation = observation
        self.sites = []
        self.implementations = {}
        geometry = observation.routing.geometry

        if geometry.size > 1 and os.environ.get("DEEP_USE_ALLTOALL_MODE") != "1":
            raise ValueError("expert geometry requires the native DeepEP normal AllToAll layout")
        observation.implementation["expert_layout"] = geometry.layout

        for path, module in modules.items():
            self.sites.append(path)

            # Equal initialized modules may share local bodies; their concrete layer/weight bindings remain on each
            # call.
            self.implementations[path] = {
                "layout": geometry.layout, "module": ModuleStructure.read(module, {module.layer_id: 0}, {}),
            }
            original = module.forward
            module.forward = update_wrapper(partial(self.forward, path, module, original), original)
            original = module.run_moe_core
            module.run_moe_core = update_wrapper(partial(self.compute, module, original), original)

    def forward(
        self, path: str, module: Any, original: Callable[..., Any], hidden_states: torch.Tensor, topk_output: Any,
    ) -> Any:
        owner = self.observation
        if not owner.active or not owner.selected:
            return original(hidden_states, topk_output)

        enclosing = owner.capture.scopes[owner.capture.current.get()]
        parameters, relations = owner.routing.geometry.scope(enclosing, module.layer_id)
        parameters["expert_input_tokens"] = parameters["model_tokens"] // module.moe_ep_size
        relations["expert_input_tokens"] = ["floor_div", "model_tokens", module.moe_ep_size]

        with owner.capture.call(
            "experts", path, f"{type(module).__module__}.{type(module).__qualname__}",
            parameters=parameters, arguments=relations, constants=enclosing["constants"], device=True,
            bindings={
                "weights": [name for name, _ in module.named_parameters(recurse=False)],
                "local_implementation": self.implementations[path],
            },
        ) as call:
            self.port(call, "hidden_states", "input", hidden_states, "expert_input_tokens")
            self.port(call, "topk_ids", "input", topk_output.topk_ids, "expert_input_tokens")
            self.port(call, "topk_weights", "input", topk_output.topk_weights, "expert_input_tokens")
            result = original(hidden_states, topk_output)
            self.port(call, "hidden_states", "output", result, "expert_input_tokens")

            return result

    def compute(self, module: Any, original: Callable[..., Any], dispatch_output: Any) -> Any:
        owner = self.observation
        if not owner.active or not owner.selected:
            return original(dispatch_output)

        rows = owner.routing.geometry.compute_rows
        steps = []
        if isinstance(module.quant_method, resolve(SYMBOLS.unquantized_fused_moe_method)):
            import torch_npu

            w13, w2 = module.w13_weight, module.w2_weight
            layout = {2: "ND", 29: "FRACTAL_NZ"}.get(torch_npu.get_npu_format(w13))
            if layout is not None:
                steps.append(moe_grouped_gemm(layout, f"{list(w13.shape[1:])}/{list(w2.shape[1:])}"))
        with owner.call("expert_compute", original, device=True, primitives=steps) as call:
            self.port(call, "hidden_states", "input", dispatch_output.hidden_states, rows)
            if dispatch_output.hidden_states_scale is not None:
                self.port(call, "scales", "input", dispatch_output.hidden_states_scale, rows)

            result = original(dispatch_output)
            self.port(call, "hidden_states", "output", result.hidden_states, rows)
            return result

    def port(self, call: CapturedCall, name: str, direction: str, tensor: torch.Tensor, rows: str) -> None:
        owner = self.observation
        with owner.tensors.metadata():
            shape = [rows, *tensor.shape[1:]]
            call.port(name, direction, owner.tensors.observe(tensor, shape), use="device")


class NativeExpertRoutes:
    def __init__(
        self, description: JsonObject, aliases: dict[str, str], *,
        metadata: Callable[[], AbstractContextManager[None]] = nullcontext,
        auxiliary: Callable[[], AbstractContextManager[None]] = nullcontext,
    ) -> None:
        self.metadata, self.auxiliary = metadata, auxiliary
        self.input = description["serving_input"]
        settings = self.input["configuration"]
        topology = settings["ep"]
        self.size = topology["size"]
        self.source = self.input["ep_routes"][topology["id"]]

        self.aliases = aliases

        self.members: list[dict[str, Any]] | None = None

    def configure(self, experts: dict[str, Any], layers: list[JsonObject], model_layers: int) -> None:
        get_moe_ep_group = resolve(SYMBOLS.get_moe_ep_group)
        get_parallel = resolve(SYMBOLS.get_parallel)

        self.conditions = ExpertRoutes(
            self.source, self.input["requests"], layers, model_layers, get_parallel().attn_tp_size - 1
        )
        self.geometry = ExpertBatch(self.conditions, self.size, get_moe_ep_group().rank_in_group)

        # A module pre-hook runs before the observation wrapper snapshots the expert's input ports.
        for module in experts.values():
            module.register_forward_pre_hook(self.expert, with_kwargs=True)

    def run_batch(self, original: Any, scheduler: Any, batch: Any, *args: Any, **kwargs: Any) -> Any:

        # Representative warmup and capture share the supplied logical choices.
        if not batch.reqs or batch.reqs[0].rid not in self.aliases:
            return original(scheduler, batch, *args, **kwargs)

        previous = self.members
        with self.metadata():
            self.members = BatchTensors.members(batch)
            for member in self.members:
                member["id"] = self.aliases[member["id"]]

        try:
            return original(scheduler, batch, *args, **kwargs)
        finally:
            self.members = previous

    def expert(self, experts: Any, args: tuple[Any, ...], kwargs: dict[str, Any]) -> None:
        if self.members is None:
            return

        result = args[1] if len(args) > 1 else kwargs["topk_output"]

        # DeepEP partitions padded tokens; a local expert group retains the entire token vector.
        with self.auxiliary():
            group = resolve(SYMBOLS.get_moe_ep_group)()
            rows = self.conditions.batch_rows(
                self.members, experts.layer_id, result.topk_ids.shape[0] * group.world_size
            )

            selected = torch.tensor(rows, dtype=result.topk_ids.dtype, device="cpu").tensor_split(group.world_size)[
                group.rank_in_group
            ]
            selected = selected.to(result.topk_ids.device)
            location = (
                resolve(SYMBOLS.expert_location_dispatch_info).init_new(experts.layer_id)
                if resolve(SYMBOLS.get_global_server_args)().ep_dispatch_algorithm is not None
                else None
            )

            if location is not None:
                selected = resolve(SYMBOLS.topk_ids_logical_to_physical)(selected, location)
            result.topk_ids.copy_(selected)

    def install(self) -> None:
        HookTable.around(SYMBOLS.scheduler_run_batch, self.run_batch)


class NativeContent(RoutedCacheKeys):
    def __init__(
        self, description: JsonObject, auxiliary: Callable[[], AbstractContextManager[None]] = nullcontext,
    ) -> None:
        source = description["content"]
        self.content = WorkloadContent(source["requests"], source["prefixes"])
        self.aliases = {
            native: request["id"]
            for native, request in zip(description["source_requests"], source["requests"], strict=True)
        }
        self.execution_aliases = {
            native: identity for phase in description["request_groups"]
            for native, identity in zip(description[f"{phase}_requests"], self.aliases.values(), strict=True)
        }
        self.auxiliary = auxiliary
        self.tokens = None
        self.routing = None
        self.route_assignments = None
        serving = description["serving_input"]

        if "ep" in serving["configuration"]:
            settings = serving["configuration"]
            if settings.get("prefix_cache", False):
                routes = serving["ep_routes"][settings["ep"]["id"]]
                self.route_assignments = routes["assignments"]

    def configure(self, workers: Sequence[JsonObject]) -> None:
        if self.route_assignments is not None:

            # Cache identity covers the whole model, including expert layers on other PP stages.
            layers = {layer["layer"] for worker in workers for layer in worker["expert_layers"]}
            self.routing = RoutedContent(self.content, self.route_assignments, layers)

    def request(self, original: Callable[..., Any], req: Any, *args: Any, **kwargs: Any) -> None:
        original(req, *args, **kwargs)
        if req.rid in self.execution_aliases:
            req.extra_key = self.execution_aliases[req.rid]

    def run_batch(self, original: Callable[..., Any], scheduler: Any, batch: Any, *args: Any, **kwargs: Any) -> Any:
        previous = self.tokens
        aliases = self.execution_aliases
        self.tokens = (
            [self.content.output_token(aliases[req.rid]) for req in batch.reqs]
            if batch.reqs and batch.reqs[0].rid in aliases
            else None
        )

        try:
            return original(scheduler, batch, *args, **kwargs)
        finally:
            self.tokens = previous

    def supply_tokens(self, tensor: torch.Tensor) -> None:
        if self.tokens is not None:
            with self.auxiliary():
                tensor.copy_(torch.tensor(self.tokens, dtype=tensor.dtype, device=tensor.device))

    def sample(self, original: Callable[..., Any], runner: Any, *args: Any, **kwargs: Any) -> torch.Tensor:
        result = original(runner, *args, **kwargs)
        self.supply_tokens(result)
        return result

    def relay(
        self, original: Callable[..., None], future: Any, indices: torch.Tensor, payload: Any,
    ) -> None:
        # The non-overlapped scheduler relays the same tensor consumed by publication.
        self.supply_tokens(payload.bonus_tokens)
        original(future, indices, payload)

    def install(self, *, relay_tokens: bool = False) -> None:
        HookTable.around(SYMBOLS.scheduler_run_batch, self.run_batch)
        if relay_tokens:
            HookTable.around(SYMBOLS.future_map_stash, self.relay)
        else:
            HookTable.around(SYMBOLS.model_runner_sample, self.sample)
        if self.route_assignments is not None:
            HookTable.around(SYMBOLS.req_init, self.request)
            self.install_cache_keys()
