"""Observe native model calls, module cuts, expert routes and tensor ports."""

import inspect
from collections.abc import Callable, Iterable, Mapping
from contextlib import ExitStack
from dataclasses import dataclass
from functools import partial, update_wrapper
from math import prod
from typing import TYPE_CHECKING, Any

from prologue.common.capture import CapturedCall, JsonObject, ShapeRule
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.observation import primitives
from prologue.integrations.frameworks.sglang.observation.call_ports import (
    AttentionCachePorts,
    NativeModelObservation,
    enabled_hook,
    tensor_ports,
)
from prologue.integrations.frameworks.sglang.observation.worker_layout import LayerCommunication, vocab_shard_position
from prologue.integrations.platforms.ascend.spec import ASCEND

if TYPE_CHECKING:
    import torch


@dataclass(frozen=True, slots=True)
class ModuleBinding:
    rows: dict[str, ShapeRule]
    expert_layer: int | None
    role: str
    signature: inspect.Signature
    implementation: str
    weights: list[str]
    module: Any


class ModelScopes:
    token_arguments = {
        "input_ids",
        "positions",
        "input_embeds",
        "hidden_states",
        "residual",
        "post_residual_addition",
        "captured_last_layer_outputs",
        "pp_proxy_tensors",
        "input_",
        "q",
        "k",
        "v",
    }
    attention_kernels: tuple[tuple[str, primitives.AttentionBackend], ...] = (
        (SYMBOLS.flash_attn_with_kvcache, "fa3"),
        ("torch_npu._npu_paged_attention", "cann"),
        ("torch_npu._npu_flash_attention_qlens", "cann"),
        ("torch_npu.npu_fused_infer_attention_score", "fia"),
        ("torch_npu.npu_fused_infer_attention_score_v2", "fia"),
    )
    # Pure-async NPU primitive leaves annotate the device stream without splitting host billing scopes.
    device_only_primitives: frozenset[str] = frozenset(
        {
            "dense_gemm",
            "rmsnorm",
            "add_rmsnorm",
            "swiglu",
            "rope",
            "kv_cache_write",
        }
    )

    @staticmethod
    def install_batch_hooks(observer: NativeModelObservation) -> None:
        hooks = {
            SYMBOLS.scheduler_run_batch: observer.run_batch,
            SYMBOLS.model_runner_forward: observer.forward,
            SYMBOLS.model_runner_sample: observer.sample,
        }
        HookTable.group({target: enabled_hook(observer, callback) for target, callback in hooks.items()}).install()

    @staticmethod
    def selected(modules: dict[str, Any]) -> dict[str, str]:
        import torch

        RadixAttention = resolve(SYMBOLS.radix_attention)
        PPMissingLayer = resolve(SYMBOLS.pp_missing_layer)
        ParallelLMHead = resolve(SYMBOLS.parallel_lm_head)
        VocabParallelEmbedding = resolve(SYMBOLS.vocab_parallel_embedding)

        selected = {"": "model_body"}
        containers = [name for name, module in modules.items() if isinstance(module, torch.nn.ModuleList)]
        outer = [
            name
            for name in containers
            if not any(name.startswith(parent + ".") for parent in containers if parent != name)
        ]

        for container in outer:
            for name, layer in modules[container].named_children():
                if not isinstance(layer, PPMissingLayer):
                    path = f"{container}.{name}" if container else name
                    selected[path] = "layer"

        for name, module in modules.items():
            if isinstance(module, RadixAttention):
                selected[name] = "attention"
            elif isinstance(module, VocabParallelEmbedding) and not isinstance(module, ParallelLMHead):
                selected[name] = "embedding"

        return selected

    @staticmethod
    def expert_structure(modules: dict[str, Any]) -> tuple[dict[str, Any], list[JsonObject]]:
        FusedMoE = resolve(SYMBOLS.fused_mo_e)
        TopK = resolve(SYMBOLS.top_k)

        experts = {name: module for name, module in modules.items() if isinstance(module, FusedMoE)}
        layers = []
        for path, module in experts.items():
            # The enclosing MoE block pairs its routing module with the expert executor; executor top_k is optional.
            (router,) = [child for child in modules[path.rpartition(".")[0]].children() if isinstance(child, TopK)]
            layers.append(
                {
                    "layer": module.layer_id,
                    "experts": module._num_global_routed,
                    "top_k": router.topk_config.top_k,
                }
            )

        return experts, layers

    def __init__(self, observation: NativeModelObservation) -> None:
        self.observation = observation
        self.bindings: dict[str, ModuleBinding] = {}
        self.attention: tuple[Any, AttentionCachePorts] | None = None
        self.dtype_bytes = primitives.dtype_bytes()
        self.fused_rope_signature: inspect.Signature | None = None

    def attach_model(self, model: Any) -> None:
        LogitsProcessor = resolve(SYMBOLS.logits_processor)

        modules = dict(model.named_modules())
        self.experts, self.expert_layers = self.expert_structure(modules)
        experts = set(self.experts.values())
        for module in modules.values():
            if isinstance(module, LogitsProcessor):
                original = module._compute_lm_head
                module._compute_lm_head = update_wrapper(partial(self.logits, original), original)

        for path, role in self.selected(modules).items():
            module = modules[path]
            expert_layers = (
                {child.layer_id for child in module.modules() if child in experts} if role == "layer" else set()
            )

            if len(expert_layers) > 1:
                raise ValueError("decoder scope contains multiple expert layers with independent routes")
            self.attach(path, role, module, next(iter(expert_layers), None))

        # A pipeline input enters the first local decoder with that decoder's native token partition.
        first_layer = next(spec for spec in self.bindings.values() if spec.role == "layer")
        self.proxy_rows = first_layer.rows["input"]

    def attach(self, path: str, role: str, module: Any, expert_layer: int | None = None) -> None:
        original = module.forward
        rows = {"input": "model_tokens", "output": "model_tokens"}
        if role == "layer" and (communicator := LayerCommunication.read(module)) is not None:
            rows = communicator.observe(self.observation)

        self.bindings[path] = ModuleBinding(
            rows,
            expert_layer,
            role,
            inspect.signature(original),
            f"{type(module).__module__}.{type(module).__qualname__}",
            [name for name, _ in module.named_parameters(recurse=False)],
            module,
        )

        # Native capability checks inspect forward's signature after instrumentation is installed.
        module.forward = update_wrapper(partial(self.invoke, path, original), original)

    def install_leaves(self) -> None:
        hooks: dict[str, Callable[..., Any]] = {
            f"{SYMBOLS.unquantized_linear_method}.apply": self.linear,
            f"{SYMBOLS.rms_norm}.forward_npu": self.norm,
            f"{SYMBOLS.silu_and_mul}.forward_npu": self.activation,
            f"{SYMBOLS.rotary_embedding}.forward_npu": self.rotary,
            SYMBOLS.split_qkv_rmsnorm_rope: self.fused_rope,
            f"{SYMBOLS.mha_pool}.set_kv_buffer": self.kv_write,
        }
        for kernel, backend in self.attention_kernels:
            hooks[kernel] = partial(self.attention_kernel, backend)

        HookTable.group({target: self.selected_leaf(callback) for target, callback in hooks.items()}).install()

    def selected_leaf(self, callback: Callable[..., Any]) -> Callable[..., Any]:
        def invoke(original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
            if self.observation.active and self.observation.selected and self.observation.capture.current.get():
                return callback(original, *args, **kwargs)
            return original(*args, **kwargs)

        return invoke

    def leaf(
        self,
        step: primitives.PrimitiveStep,
        original: Callable[..., Any],
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        role = step["primitive"]
        with self.observation.call(
            role,
            original,
            device=True,
            device_only=role in self.device_only_primitives,
            primitives=[step],
        ):
            return original(*args, **kwargs)

    @staticmethod
    def gemm_layout(
        weight: "torch.Tensor",
        tensor: "torch.Tensor",
        dtype_bytes: Mapping[str, int],
    ) -> tuple[str, str] | None:
        import torch_npu

        dtype = str(weight.dtype).removeprefix("torch.")
        if tensor.dtype != weight.dtype or dtype not in dtype_bytes or tensor.ndim != 2:
            return None
        layout = {2: "dense_nd", 29: "fractal_nz"}.get(torch_npu.get_npu_format(weight))
        return None if layout is None else (dtype, layout)

    @staticmethod
    def logits_supported(original: Callable[..., Any], lm_head: Any) -> bool:
        return (
            getattr(lm_head, "weight", None) is not None
            and not original.__self__.use_fp32_lm_head
            and not hasattr(lm_head, "apply_lora")
        )

    @staticmethod
    def attention_layer_supported(layer: Any) -> bool:
        return (
            not layer.is_cross_attention
            and getattr(layer, "alibi_slopes", None) is None
            and layer.qk_head_dim == layer.v_head_dim
            and layer.tp_k_head_num == layer.tp_v_head_num
        )

    @staticmethod
    def attention_call_supported(backend: str, kwargs: dict[str, Any]) -> bool:
        return kwargs.get("query_rope") is None and (backend != "fia" or kwargs.get("input_layout") == "TND")

    @classmethod
    def attention_supported(cls, layer: Any, backend: str, kwargs: dict[str, Any]) -> bool:
        return cls.attention_layer_supported(layer) and cls.attention_call_supported(backend, kwargs)

    def gemm(
        self,
        weight: "torch.Tensor",
        tensor: "torch.Tensor",
        rows: ShapeRule | None,
    ) -> primitives.PrimitiveStep | None:
        if rows is None or (resolved := self.gemm_layout(weight, tensor, self.dtype_bytes)) is None:
            return None
        dtype, layout = resolved
        return primitives.dense_gemm(dtype, layout, *weight.shape, rows)

    def linear(
        self,
        original: Callable[..., Any],
        method: Any,
        layer: Any,
        x: "torch.Tensor",
        bias: "torch.Tensor | None" = None,
    ) -> Any:
        step = self.gemm(layer.weight, x, self.observation.symbolic_dim(x))
        if step is None:
            return original(method, layer, x, bias)
        return self.leaf(step, original, method, layer, x, bias)

    def logits(
        self, original: Callable[..., Any], hidden_states: "torch.Tensor", lm_head: Any, *args: Any, **kwargs: Any
    ) -> Any:
        owner = self.observation
        if not owner.active or not owner.selected:
            return original(hidden_states, lm_head, *args, **kwargs)

        parameters = owner.capture.scopes[owner.capture.current.get()]["parameters"]
        rows = (
            "model_members"
            if hidden_states.shape[0] == parameters["model_members"]
            else owner.symbolic_dim(hidden_states)
        )
        step = self.gemm(lm_head.weight, hidden_states, rows) if self.logits_supported(original, lm_head) else None
        if step is None:
            result = original(hidden_states, lm_head, *args, **kwargs)
        else:
            result = self.leaf(step, original, hidden_states, lm_head, *args, **kwargs)

        if rows is not None:
            with owner.tensors.metadata():
                owner.tensors.declare_shape(result, [rows, result.shape[1]])
        return result

    def norm(
        self,
        original: Callable[..., Any],
        module: Any,
        x: "torch.Tensor",
        residual: "torch.Tensor | None" = None,
        post_residual_addition: "torch.Tensor | None" = None,
    ) -> Any:
        dtype = str(x.dtype).removeprefix("torch.")
        if post_residual_addition is not None or dtype not in self.dtype_bytes:
            return original(module, x, residual, post_residual_addition)

        rows = self.observation.symbolic_dim(x)
        if rows is None and x.ndim == 2:
            capture = self.observation.capture
            tokens = capture.scopes[capture.current.get()]["parameters"].get("model_tokens", 0)
            if tokens > 0 and x.shape[0] % tokens == 0:
                rows = primitives.product(x.shape[0] // tokens, "model_tokens")
        if rows is None:
            return original(module, x, residual, post_residual_addition)

        rows = primitives.product(prod(x.shape[1:-1]), rows)
        step = primitives.rmsnorm(dtype, x.shape[-1], module.variance_epsilon, rows, residual=residual is not None)
        return self.leaf(step, original, module, x, residual, post_residual_addition)

    def activation(self, original: Callable[..., Any], module: Any, x: "torch.Tensor") -> Any:
        dtype = str(x.dtype).removeprefix("torch.")
        rows = self.observation.symbolic_dim(x)
        if rows is None or dtype not in self.dtype_bytes:
            return original(module, x)
        step = primitives.swiglu(dtype, x.shape[-1] // 2, rows)
        return self.leaf(step, original, module, x)

    def rotary(
        self,
        original: Callable[..., Any],
        module: Any,
        positions: "torch.Tensor",
        query: "torch.Tensor",
        key: "torch.Tensor",
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        dtype = str(query.dtype).removeprefix("torch.")
        rows = self.observation.symbolic_dim(query)
        if rows is None or dtype not in self.dtype_bytes:
            return original(module, positions, query, key, *args, **kwargs)
        head = module.head_size
        step = primitives.rope(
            dtype, "separate", prod(query.shape[1:]) // head, prod(key.shape[1:]) // head, head, rows
        )
        return self.leaf(step, original, module, positions, query, key, *args, **kwargs)

    def fused_rope(
        self,
        original: Callable[..., Any],
        qkv: "torch.Tensor",
        sin: "torch.Tensor",
        cos: "torch.Tensor",
        q_size: int,
        kv_size: int,
        head_dim: int,
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        dtype = str(qkv.dtype).removeprefix("torch.")
        rows = self.observation.symbolic_dim(qkv)
        if rows is None or dtype not in self.dtype_bytes:
            return original(qkv, sin, cos, q_size, kv_size, head_dim, *args, **kwargs)
        if self.fused_rope_signature is None:
            self.fused_rope_signature = inspect.signature(original)
        bound = self.fused_rope_signature.bind(qkv, sin, cos, q_size, kv_size, head_dim, *args, **kwargs)
        mode = "fused_qk_norm" if bound.arguments.get("q_weight") is not None else "fused"
        step = primitives.rope(dtype, mode, q_size // head_dim, kv_size // head_dim, head_dim, rows)
        return self.leaf(step, original, qkv, sin, cos, q_size, kv_size, head_dim, *args, **kwargs)

    def phase(self) -> primitives.AttentionPhase | None:
        scope = self.observation.capture
        match scope.scopes[scope.current.get()]["work"].get("phase"):
            case "prefill":
                return "extend"
            case "decode":
                return "decode"
            case _:
                return None

    def kv_write(
        self,
        original: Callable[..., Any],
        pool: Any,
        layer: Any,
        loc_info: Any,
        cache_k: "torch.Tensor",
        cache_v: "torch.Tensor",
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        if (
            self.attention is None
            or self.phase() is None
            or cache_k.dtype != pool.dtype
            or pool.store_dtype != pool.dtype
        ):
            return original(pool, layer, loc_info, cache_k, cache_v, *args, **kwargs)
        _, cache = self.attention
        rows = self.observation.symbolic_dim(cache_k)
        dtype = str(pool.dtype).removeprefix("torch.")
        if rows is None or dtype not in self.dtype_bytes:
            return original(pool, layer, loc_info, cache_k, cache_v, *args, **kwargs)
        step = primitives.kv_cache_write(dtype, pool.page_size, cache.token_bytes, rows)
        return self.leaf(step, original, pool, layer, loc_info, cache_k, cache_v, *args, **kwargs)

    def attention_kernel(
        self,
        backend: primitives.AttentionBackend,
        original: Callable[..., Any],
        *args: Any,
        **kwargs: Any,
    ) -> Any:
        phase = self.phase()
        if self.attention is None or phase is None:
            return original(*args, **kwargs)
        layer, cache = self.attention
        if not self.attention_supported(layer, backend, kwargs):
            return original(*args, **kwargs)
        step = primitives.paged_attention(
            cache.layout.dtype.removeprefix("torch."),
            phase,
            backend,
            cache.page_size,
            layer.tp_q_head_num,
            layer.tp_k_head_num,
            layer.head_dim,
        )
        return self.leaf(step, original, *args, **kwargs)

    def embedding(self, module: Any, original: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
        weight = getattr(module, "weight", None)
        if weight is None or str(weight.dtype).removeprefix("torch.") not in self.dtype_bytes:
            return original(*args, **kwargs)
        rows = "model_tokens"
        position = vocab_shard_position(module)
        step = primitives.embedding(
            weight.shape[1] * weight.element_size(),
            rows,
            ["min", rows, weight.shape[0]],
            "tp1" if module.tp_size == 1 else "tp_local",
            position,
        )
        owner = self.observation
        if module.tp_size == 1:
            owner.capture.scopes[owner.capture.current.get()]["primitives"] = [step]
            return original(*args, **kwargs)

        leaf = owner.capture.call("embedding.local", original.__qualname__, type(module).__qualname__, device=True)
        leaf.record["primitives"] = [step]
        with ExitStack() as boundary:
            boundary.enter_context(leaf)
            owner.pre_collective_leaf = boundary
            try:
                return original(*args, **kwargs)
            finally:
                owner.pre_collective_leaf = None

    def shape(self, spec: ModuleBinding, name: str, tensor: "torch.Tensor", *, output: bool) -> list[ShapeRule] | None:
        if not output and name.split(".", 2)[1] not in self.token_arguments:
            return self.observation.tensors.declared_shape(tensor)
        if output and spec.role == "model_body":
            # The model wrapper forwards layer/logits results; it cannot replace their producer geometry.
            declared = self.observation.tensors.declared_shape(tensor)
            if declared is not None:
                return declared

        shape: list[Any] = list(tensor.shape)
        if not shape:
            return shape

        # The decoder ABI is flat-token based; logits select one row per request, independently of token count.
        axis = "model_members" if output and ".next_token_" in name else "model_tokens"
        if not output and name.startswith("argument.pp_proxy_tensors."):
            axis = self.proxy_rows
        if spec.role == "layer" and (
            output or name.split(".", 2)[1] in {"hidden_states", "residual", "post_residual_addition"}
        ):
            axis = spec.rows["output" if output else "input"]

        shape[0] = axis
        return shape

    def proxy_shape(self, tensor: "torch.Tensor") -> list[ShapeRule]:
        return [self.proxy_rows, *tensor.shape[1:]]

    @staticmethod
    def bound_arguments(signature: inspect.Signature, args: tuple[Any, ...], kwargs: JsonObject) -> JsonObject:
        bound = signature.bind(*args, **kwargs)
        bound.apply_defaults()
        return bound.arguments

    @staticmethod
    def model_dimensions(arguments: JsonObject) -> dict[str, int]:
        tokens = arguments["input_ids"]
        if tokens is None:
            tokens = arguments["pp_proxy_tensors"].tensors["hidden_states"]
        return {"model_tokens": int(tokens.shape[0]), "model_members": int(arguments["forward_batch"].batch_size)}

    def invoke(self, path: str, original: Any, *args: Any, **kwargs: Any) -> Any:
        owner = self.observation
        if not owner.active or not owner.selected:
            return original(*args, **kwargs)

        spec = self.bindings[path]
        arguments = self.bound_arguments(spec.signature, args, kwargs)
        if spec.role == "model_body":
            owner.model_geometry(self.model_dimensions(arguments))

        inputs = []
        for name, value in arguments.items():
            if name == "forward_batch":
                continue
            inputs.extend(tensor_ports(value, f"argument.{name}"))

        cache = None
        if spec.role == "attention":
            cache = AttentionCachePorts(owner.tensors, spec.module, arguments)

        scope = {}
        if spec.role == "embedding":
            tokens = arguments["input_"]
            scope = {
                "parameters": {"model_tokens": int(tokens.shape[0])},
                "arguments": {"model_tokens": "model_tokens"} if owner.capture.current.get() else {},
            }
        elif spec.role == "layer" and owner.routing is not None:
            enclosing = owner.capture.scopes[owner.capture.current.get()]
            parameters, relations = owner.routing.geometry.scope(enclosing, spec.expert_layer)
            scope = {"parameters": parameters, "arguments": relations, "constants": enclosing["constants"]}

        with owner.capture.call(
            spec.role,
            path,
            spec.implementation,
            bindings={"weights": spec.weights},
            device=True,
            **scope,
        ) as call:
            self.ports(call, spec, "input", inputs, cache)
            if cache is not None:
                previous = self.attention
                self.attention = spec.module, cache
                try:
                    result = original(*args, **kwargs)
                finally:
                    self.attention = previous
            elif spec.role == "embedding":
                result = self.embedding(spec.module, original, *args, **kwargs)
            else:
                result = original(*args, **kwargs)

            self.ports(call, spec, "output", tensor_ports(result, "result"), cache)
            return result

    def ports(
        self,
        call: CapturedCall,
        spec: ModuleBinding,
        direction: str,
        tensors: Iterable[tuple[str, "torch.Tensor"]],
        cache: AttentionCachePorts | None,
    ) -> None:
        if cache is not None:
            cache.ports(call, direction)
        for name, tensor in tensors:
            rule = self.shape(spec, name, tensor, output=direction == "output")
            use = "device" if tensor.device.type == ASCEND.device_type else "host"
            call.port(name, direction, self.observation.tensors.observe(tensor, rule), use=use)
