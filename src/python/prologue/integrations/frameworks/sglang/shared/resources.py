"""Bind native cache and allocator calls to their observed resource layout."""

import inspect
from contextvars import ContextVar
from functools import partial, update_wrapper

from prologue.common.io import I64_LIMIT
from prologue.common.sglang_contract import sglang_contract
from prologue.integrations.frameworks.sglang.abi.hooks import HookTable
from prologue.integrations.frameworks.sglang.abi.registry import symbols
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors
from prologue.integrations.frameworks.sglang.shared.calls import ActionCall


class CacheInputs:
    """Describe the request-owned inputs to RadixCache bookkeeping."""

    fields = ("page_size", "cache_tokens", "protected_tokens", "cache_aligned_tokens",
              "cache_tail_tokens", "cache_pages")
    operations = {"cache.finished", "cache.unfinished"}

    @staticmethod
    def native(operation, owner, request):
        tokens = len(request.get_fill_ids()) if operation == "cache.unfinished" else request._cache_commit_len()
        return CacheInputs.coordinates({"page_size": owner.page_size, "cache_tokens": tokens,
                                        "protected_tokens": request.cache_protected_len})

    @staticmethod
    def aligned(tokens, page):
        if type(tokens) is not int or type(page) is not int or not 0 <= tokens < I64_LIMIT or not 0 < page < I64_LIMIT:
            raise ValueError("invalid int64 paging coordinates")
        tail = tokens % page
        return tokens - tail, tail

    @staticmethod
    def coordinates(values):
        aligned, tail = CacheInputs.aligned(values["cache_tokens"], values["page_size"])
        if type(values["protected_tokens"]) is not int or not 0 <= values["protected_tokens"] <= aligned:
            raise ValueError("native cache inputs have an invalid protected prefix")
        return {**values, "cache_aligned_tokens": aligned, "cache_tail_tokens": tail,
                "cache_pages": aligned // values["page_size"]}

    @staticmethod
    def paging_guard(prefix, page):
        if type(page) is not int or not 0 < page < I64_LIMIT:
            raise ValueError("invalid int64 page size")
        names = ("tokens", "aligned_tokens", "tail_tokens", "pages")
        total, aligned, tail, pages = (f"{prefix}_{field}" for field in names)
        return [["eq", "page_size", page], ["le", 0, pages], ["le", pages, (I64_LIMIT - 1) // page],
                ["eq", aligned, ["mul", page, pages]], ["le", 0, tail], ["lt", tail, page],
                ["le", aligned, ["add", I64_LIMIT - 1, ["mul", -1, tail]]],
                ["eq", ["add", aligned, tail], total]]

    @staticmethod
    def guards(operation, parameters):
        page, _, protected, aligned, remainder, _ = (parameters[name] for name in CacheInputs.fields)
        extent, tail = "cache_aligned_tokens", "cache_tail_tokens"
        guards = [*CacheInputs.paging_guard("cache", page),
                  ["eq", extent, 0] if aligned == 0 else ["lt", 0, extent]]
        if operation == "cache.unfinished":
            guards.append(["eq", tail, 0] if remainder == 0 else ["lt", 0, tail])
            guards.append(
                ["eq", extent, "protected_tokens"] if aligned == protected else ["lt", "protected_tokens", extent]
            )

        return guards


class ResourceInputs:
    """Scalar inputs owned by the resource ABI; request context travels separately in work."""

    declarations = {
        "eviction": ("eviction_tokens",),
        "cache.finished": (),
        "cache.unfinished": (),
        "slots.free": (),
        "pages.free": ("page_size", "release_tokens", "release_grouped", "release_index_bytes", "released_pages"),
        "pages.flush": ("page_size", "release_calls", "release_tokens"),
        "pages.sort": ("page_size", "ready_pages", "released_pages"),
    }

    @classmethod
    def bind(cls, operation, values, cache_enabled):
        fields = cls.declarations[operation]
        if cache_enabled and operation in CacheInputs.operations:
            values = CacheInputs.coordinates(values)
            fields = CacheInputs.fields
        return {name: values[name] for name in fields}

    @classmethod
    def scopes(cls, scopes, environment):

        # Native records retain the enclosing observation; only formal inputs cross a resource call boundary.
        owners = {}
        enabled = not environment["implementation"]["cache"]["disabled"]
        for scope in scopes:
            operation = scope["bindings"].get("segment", {}).get("owner")
            if operation in cls.declarations:
                owners[scope["id"]] = operation
                owners[scope["parent"]] = operation

        result = []
        for scope in scopes:
            if scope["id"] in owners:
                operation = owners[scope["id"]]
                parameters = cls.bind(operation, scope["parameters"], enabled)
                if enabled and operation in CacheInputs.operations:
                    scope = {**scope, "guards": CacheInputs.guards(operation, parameters)}

                scope = {**scope, "parameters": parameters,
                         "constants": {name: value for name, value in scope["constants"].items() if name in parameters},
                         "arguments": {name: value for name, value in scope["arguments"].items() if name in parameters}}

            result.append(scope)

        return result


class ResourceCalls:
    """Use the same semantic resource declarations in observation and virtual control."""

    def __init__(self, calls) -> None:
        self.calls = calls
        self.in_resource = ContextVar("native_resource_implementation", default=False)
        self.prefix_split = ContextVar("native_prefix_split", default=None)

    def read(self, description, unit, original, *args, **kwargs):
        if not self.calls.enabled or self.in_resource.get():
            return original(*args, **kwargs)

        with self.calls.auxiliary():
            parent = self.calls.current.get()
            work = self.calls.scheduler_work() if parent is None else dict(parent.work)
        with self.calls.read("resource", original, work, read=description) as query:
            result = self.calls.native_read(query, original, *args, **kwargs)

            # The native allocator reports tokens; the common resource service reports whole pages.
            query["result"] = int(result) // unit
        return result

    def bind_reader(self, owner, method, description, unit=1):
        original = getattr(owner, method)
        setattr(owner, method, update_wrapper(partial(self.read, description, unit, original), original))

    def internal(self, original, *args, **kwargs):
        previous = self.in_resource.set(True)
        try:
            return original(*args, **kwargs)
        finally:
            self.in_resource.reset(previous)

    def bind_internal(self, owner, methods):
        for method in methods:
            original = getattr(owner, method)
            setattr(owner, method, update_wrapper(partial(self.internal, original), original))

    def allocate(self, allocator, original, decode, *args, **kwargs):
        result = self.internal(original, *args, **kwargs)
        frame = self.calls.current.get()
        if frame is not None and frame.operation == "allocation":

            # The allocator has executed on this continuation. Prefix construction and eviction return independently.
            frame.segment_facts["allocation"] = allocator._prologue_allocation.branch(
                frame.work["members"], allocator.page_size, decode
            )
        return result

    def bind_field(self, field, allocator):
        self.bind_reader(allocator, "available_size", {"kind": "state_slots", "field": field, "operation": "available"})
        self.bind_internal(allocator, ("alloc", "free"))

    def evict(self, original, tree_cache, num_tokens):
        if self.calls.current.get() is None:
            return original(tree_cache, num_tokens)

        # The scalar resource check owns its CPU loop; nested page releases retain their own execution graphs.
        with self.calls.call("eviction", original, parameters={"eviction_tokens": num_tokens}, host_only=True):
            return original(tree_cache, num_tokens)

    def release(self, owner, original, signature, native, *args, **kwargs):
        parent = self.calls.current.get()
        if parent is None:
            original(*args, **kwargs)
            return

        arguments = signature.bind(*args, **kwargs)
        indices = arguments.arguments[next(iter(signature.parameters))]
        tokens = int(indices.numel())
        grouped = int(not owner.is_not_in_free_group)
        width = indices.element_size() if tokens and not grouped else 0
        parameters = {"page_size": owner.page_size, "release_tokens": tokens,
                      "release_grouped": grouped, "release_index_bytes": width}
        guards = [["eq", "release_tokens", 0] if tokens == 0 else ["lt", 0, "release_tokens"],
                  ["eq", "release_grouped", grouped]]

        if width:
            guards.append(["eq", "release_index_bytes", width])
        else:
            parameters["released_pages"] = 0

        copies = {}
        upload = None
        if width and native:
            copies["free_index"] = indices, ["release_tokens"], "torch.Tensor.cpu"
            upload = "released_pages"

        with self.calls.call("pages.free", original, parameters=parameters, work=parent.work, guards=tuple(guards),
                             local_copies=copies, local_upload=upload) as frame:
            released = original(*args, **kwargs)
            if width and not native:
                frame.parameters["released_pages"] = released

    def invoke(self, operation, owner, original, signature, *args, **kwargs):
        parent = self.calls.current.get()
        if parent is None:
            return original(*args, **kwargs)

        parameters = {}
        if "page_size" in ResourceInputs.declarations[operation]:
            parameters["page_size"] = owner.page_size
        work = dict(parent.work)
        guards = []
        cache_enabled = operation in CacheInputs.operations and not owner.disable

        if operation in CacheInputs.operations:
            request = signature.bind(*args, **kwargs).arguments["req"]
            work["context"] = {"request": self.calls.progress((request,))[0]}
            if cache_enabled:
                parameters.update(CacheInputs.native(operation, owner, request))

        if operation == "pages.flush":
            parameters.update(
                release_calls=len(owner.free_group),
                release_tokens=sum(int(indices.numel()) for indices in owner.free_group),
            )
        elif operation == "pages.sort":

            # Native calls expose array lengths; the control view receives the core's actual ordering result.
            ordering = (
                args[0] if args else {"ready_pages": len(owner.free_pages), "released_pages": len(owner.release_pages)}
            )
            parameters.update(ordering)
            guards = [["lt", 0, "released_pages"] if ordering["released_pages"] else ["eq", "released_pages", 0]]

        with self.calls.call(
            operation,
            original,
            parameters=ResourceInputs.bind(operation, parameters, cache_enabled),
            work=work,
            guards=tuple(guards),
        ):
            return original(*args, **kwargs)

    def record_split(self, prefix, suffix):
        if self.prefix_split.get() is not None:
            self.prefix_split.set((prefix, suffix))

    def split_node(self, original, key, child, split_len):
        self.record_split(split_len, len(key) - split_len)
        return original(key, child, split_len)

    def prefix(self, operation, owner, original, params):
        sglang_contract().require_action(operation)
        parent = self.calls.current.get()
        if not self.calls.enabled or parent is None:
            return self.internal(original, params)

        inserting = operation == "cache_insert"
        tokens = len(params.key)
        boundary = ActionCall(
            operation,
            {"query_tokens": tokens, "page_size": owner.page_size},
            self.calls.work(None),
        )
        request = None if inserting else params.req
        boundary.work["context"] = (
            {"request": self.calls.progress((request,))[0]}
            if request is not None
            else dict(parent.work.get("context", {}))
        )

        with self.calls.separate(boundary.operation, boundary.work), self.calls.boundary(original, boundary):
            previous = self.prefix_split.set((0, 0))
            try:
                result = self.internal(original, params)
                prefix, suffix = self.prefix_split.get()
            finally:
                self.prefix_split.reset(previous)

            if inserting:
                boundary.parameters["existing_tokens"] = result.prefix_len
                aligned, tail = CacheInputs.aligned(tokens, owner.page_size)
                boundary.parameters.update(query_aligned_tokens=aligned, query_tail_tokens=tail,
                                           query_pages=aligned // owner.page_size)
                if not 0 <= result.prefix_len <= aligned:
                    raise ValueError("prefix insertion exceeds aligned query length")
                guard = ["and", *CacheInputs.paging_guard("query", owner.page_size),
                         ["lt" if result.prefix_len < aligned else "eq", "existing_tokens", "query_aligned_tokens"]]
            else:
                matched = int(result.device_indices.numel())
                boundary.parameters["matched_tokens"] = matched
                guard = ["lt", 0, "matched_tokens"] if matched else ["eq", "matched_tokens", 0]

            # A split copies both sides of an existing node; an insertion can also copy a new suffix.
            boundary.guards = (guard,)
            if not owner.disable:
                boundary.parameters.update(split_prefix_tokens=prefix, split_suffix_tokens=suffix)
                boundary.guards += (["lt", 0, "split_prefix_tokens"] if prefix else ["eq", "split_prefix_tokens", 0],)

        return result

    def bind(self, cache, allocator, slots, *, native=True) -> None:
        operations = {"match_prefix": "cache_match"}
        if not cache.disable:
            operations["insert"] = "cache_insert"
            if native:
                split = cache._split_node
                cache._split_node = update_wrapper(partial(self.split_node, split), split)
            else:
                cache.record_split = self.record_split

        for name, operation in operations.items():
            original = getattr(cache, name)
            setattr(cache, name, update_wrapper(partial(self.prefix, operation, cache, original), original))

        for owner, method, resource, unit in (
            (slots, "available_size", "slots", 1),
            (allocator, "available_size", "pages", allocator.page_size),
            (cache, "evictable_size", "evictable_tokens", 1),
            (cache, "protected_size", "protected_tokens", 1),
        ):
            self.bind_reader(owner, method, {"kind": "capacity", "resource": resource}, unit)

        # The core owns these resource implementations; their internal checks are not native scheduling reads.
        for owner, methods in (
            (slots, ("alloc",)),
            (cache, ("inc_lock_ref", "dec_lock_ref", "evict")),
        ):
            self.bind_internal(owner, methods)

        for method in ("alloc", "alloc_extend", "alloc_decode"):
            original = getattr(allocator, method)
            wrapper = partial(self.allocate, allocator, original, method == "alloc_decode")
            setattr(allocator, method, update_wrapper(wrapper, original))

        # Select the actual objects through their shared ABI, rather than enumerating concrete cache classes.
        free = allocator.free
        allocator.free = update_wrapper(partial(self.release, allocator, free, inspect.signature(free), native), free)
        for owner, methods in (
            (cache, {"cache_finished_req": "cache.finished", "cache_unfinished_req": "cache.unfinished"}),
            (allocator, {"free_group_end": "pages.flush", "merge_and_sort_free": "pages.sort"}),
            (slots, {"free": "slots.free"}),
        ):
            for name, operation in methods.items():
                original = getattr(owner, name)
                wrapper = partial(self.invoke, operation, owner, original, inspect.signature(original))
                setattr(owner, name, update_wrapper(wrapper, original))

    def install(self):

        # Register before the framework applies hooks; cache objects are bound later during worker construction.
        HookTable.around(symbols().evict_from_tree_cache, self.evict)


class PoolCoordinates:
    """SGLang reserves native slot and page zero. Core coordinates start at the first usable item."""

    @staticmethod
    def logical(native, reserved=1):
        return native - reserved

    @staticmethod
    def native(logical):
        return logical + 1

    @staticmethod
    def page(token_locations, page_size):
        return PoolCoordinates.logical(token_locations // page_size)


class SourceLayout:
    relay_ports = {"run_batch": "output", "output_prepare": "input"}

    model_calls = {"launch", "run_batch", "model"}
    prebuilt_maps = {
        "prebuilt_prepare": {"input": "members"},
        "prebuilt_commit": {"input": "prebuilt_members", "branch_field": "branch",
                            "flags": {"accepted_token": 1, "aborted_grammar": 2}},
        "prebuilt_result": {"input": "prebuilt_members", "branch_field": "branch", "flags": {"releases_request": 1}},
    }

    def __init__(self, environment, platform_layouts):

        # Each entry comes from the native decoder's layout at its observation boundary.
        self.position_layouts = {
            symbols().qwen3_decoder_layer: {"prefill", "mixed", "first_decode"},
            symbols().qwen3_moe_decoder_layer: {"first_decode"},
            symbols().llama_decoder_layer: {"first_decode"},
        }
        self.packed_value_layouts = {
            symbols().llama_decoder_layer: {"prefill", "mixed"},
            symbols().qwen2_moe_decoder_layer: {"decode"},
        }
        self.layouts = platform_layouts(environment)
        self.environment = environment
        self.backend = environment["implementation"]["attention_backend"]
        self.first_layer = str(environment["parallel"]["layer_range"][0])

    @staticmethod
    def resource_bindings(facts):
        resources = facts["resources"]
        if facts["environment"]["parallel"]["logical_pp"] != 1:
            return resources

        # Native call markers identify the caller's stream even when collectives also use private streams.
        lanes = {facts["spans"][port["at"]["span"]]["resource"] for scope in facts["scopes"] for port in scope["ports"]
                 if port["name"] in {"device.enter", "device.complete"}}
        if len(lanes) == 1:
            lane, = lanes
            if resources[lane]["kind"] == "stream":
                resources = resources.copy()
                resources[lane] = resources[lane] | {"binding": "synchronous_caller"}

        return resources

    def layout_operand(self, scope, scopes):
        direction = self.relay_ports.get(scope["role"])
        if direction and any(access["field"] == "output_token" and access["access"] == "write"
                             for access in scope.get("state_accesses", ())):

            # FutureMap writes these values through Python indexed assignment, which strips leading unit axes.
            return "next_token_ids", direction
        if (scope["implementation"] == symbols().alloc_for_decode
                and scope["role"] == "segment" and scope["work"]["continuation"]["exit"] == "call.return"):
            return "cache_locations", "output"

        role = scope["role"]
        if role not in {"layer", "attention"} or not self.layouts:
            return None

        phase = scope["work"]["phase"]
        if role == "attention":
            layer = scopes[scope["parent"]]["implementation"]
            if "packed_value" in self.layouts and phase in self.packed_value_layouts.get(layer, ()):

                # The native packed value slice materializes its row gap only for a multirow cache write.
                return "argument.v", "input"

            return None

        local_phase = phase
        if phase == "decode" and scope["site"].rsplit(".", 1)[-1] == self.first_layer:
            local_phase = "first_decode"
        if "positions" in self.layouts and local_phase in self.position_layouts.get(scope["implementation"], ()):
            return "argument.positions", "input"

        return None

    def lower(self, scopes):
        result = []
        for scope in ResourceInputs.scopes(scopes, self.environment):
            guards = list(scope.get("guards", ()))
            if "page_table" in scope:
                table = scope["page_table"]
                BatchTensors.bind_location_rows(scope, table["slots"], table["writes"])

            member_map = self.prebuilt_maps.get(scope["bindings"].get("segment", {}).get("owner"))
            if member_map is not None:
                scope = {**scope, "bindings": {**scope["bindings"], "prebuilt_map": member_map}}
            if scope["role"] in self.model_calls:
                layout = BatchTensors.attention_layout(self.backend, scope["parameters"], scope["work"]["members"])
                if layout:
                    scope = {**scope, "parameters": scope["parameters"] | layout}
                    if scopes[scope["parent"]]["role"] in self.model_calls:
                        scope["arguments"] = scope["arguments"] | {name: name for name in layout}

                if scope["role"] == "model":
                    guards.extend(["eq", name, value] for name, value in layout.items())
                    guards.extend(BatchTensors.model_padding_guards(scope["parameters"]))

            operand = self.layout_operand(scope, scopes)
            if operand is not None:
                tensor, = (port["tensor"] for port in scope["ports"] if (port["name"], port["direction"]) == operand)
                size = tensor["shape"][0]
                extent = tensor["shape_rule"][0]
                guards.append(["eq", extent, 1] if size == 1 else ["lt", 1, extent])

            result.append({**scope, "guards": guards} if guards else scope)

        return result
