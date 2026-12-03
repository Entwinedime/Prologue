"""Model, serving and worker layout shared by native capture and prediction."""

from dataclasses import dataclass
from typing import Any

from prologue.common.workload import WorkloadContent, is_integer
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.platforms.ascend.spec import ASCEND


def _unique_name(value: Any, identities: set[str], field: str) -> str:
    identity = NativeConfiguration.name(value, field)
    if identity in identities:
        raise ValueError(f"{field}s must be unique")
    identities.add(identity)
    return identity


class NativeConfiguration:
    """Validate a serving configuration before binding reusable structure or live scheduler settings."""

    capacities = ("max_running_requests", "max_total_tokens", "max_prefill_tokens", "page_size")
    numeric_options = (*capacities, "tp", "pp", "microbatch_requests", "prefill_chunk_tokens")
    defaults = {"pp": 1, "prefill_chunk_tokens": 0, "mixed_batches": False, "prefix_cache": False}

    def __init__(self, source: dict) -> None:
        self.values = self.defaults | source

        for name in self.numeric_options:
            if name != "microbatch_requests" or name in self.values:
                minimum = 0 if name == "prefill_chunk_tokens" else 1
                self.number(self.values[name], minimum, name)

        if self.values["max_total_tokens"] < self.values["page_size"]:
            raise ValueError("native token capacity must contain at least one KV page")
        for name in ("mixed_batches", "prefix_cache"):
            self.boolean(self.values[name], name)
        if self.values["mixed_batches"] and not self.values["prefill_chunk_tokens"]:
            raise ValueError("mixed batches require chunked prefill")
        self.name(self.values["attention_backend"], "attention_backend")

        self.tp, self.pp = self.values["tp"], self.values["pp"]
        expert = self.values.get("ep")
        self.ep = 1
        if "ep" in self.values:
            self.name(expert["id"], "EP topology ID")
            self.ep = self.number(expert["size"], 1, "EP size")

    @staticmethod
    def name(value: Any, field: str) -> str:
        if not isinstance(value, str) or not value:
            raise ValueError(f"{field} must be a nonempty string")
        return value

    @staticmethod
    def boolean(value: Any, field: str) -> bool:
        if not isinstance(value, bool):
            raise TypeError(f"{field} must be a boolean")
        return value

    @staticmethod
    def number(value: Any, minimum: int, field: str) -> int:
        if not is_integer(value) or not minimum <= value < 1 << 63:
            raise ValueError(f"{field} must be a signed 64-bit integer of at least {minimum}")
        return value

    @staticmethod
    def batch_capacity(configuration: dict) -> int:
        slots = configuration["max_running_requests"]

        # Scheduler initializes the default per PP stage; admission also checks the shared request pool.
        microbatch = configuration.get("microbatch_requests", max(slots // configuration.get("pp", 1), 1))
        return min(slots, microbatch)

    def routes(self, workload: dict) -> dict | None:
        if "ep" not in self.values:
            return None
        return workload["ep_routes"][self.values["ep"]["id"]]

    def structure(self) -> dict:
        # Capacities and chunk length are target parameters; changing the native mechanism needs another source.
        return {
            "tp": self.tp, "pp": self.pp, "ep": self.ep,
            "attention_backend": self.values["attention_backend"], "page_size": self.values["page_size"],
            "prefix_cache": self.values["prefix_cache"],
            "chunked_prefill": self.values["prefill_chunk_tokens"] > 0,
            "mixed_batches": self.values["mixed_batches"],
        }

    def settings(self) -> dict:
        names = (*self.capacities, "prefill_chunk_tokens", "microbatch_requests")
        return {name: self.values[name] for name in names if name in self.values}

    def runner_options(self, model: dict[str, str]) -> dict[str, Any]:
        values = self.values
        options = {
            "model_path": model["path"],
            "dtype": model["dtype"],
            "device": ASCEND.device_type,
            "tp_size": self.tp,
            "pp_size": self.pp,
            "attention_backend": values["attention_backend"],
            **{key: values[key] for key in self.capacities},
            "chunked_prefill_size": values["prefill_chunk_tokens"] or -1,
            "enable_mixed_chunk": values["mixed_batches"],
            "disable_radix_cache": not values["prefix_cache"],
            "disable_overlap_schedule": True,
            "disable_cuda_graph": True,
            "skip_tokenizer_init": True,
            "load_format": "dummy",
            "sleep_on_idle": True,
            "trust_remote_code": True,
            "mem_fraction_static": 0.8,
            "log_level": "warning",
        }

        if "microbatch_requests" in values:
            options["pp_max_micro_batch_size"] = values["microbatch_requests"]
        if self.ep > 1:
            options.update(ep_size=self.ep, moe_a2a_backend="deepep", deepep_mode="normal")

        return options

    def control(self) -> dict:
        return {
            "mixed_batches": self.values["mixed_batches"], "disable_radix_cache": not self.values["prefix_cache"],
            "moe_a2a_backend": "deepep" if self.ep > 1 else "none", "deepep_mode": "normal" if self.ep > 1 else "auto",
        }


@dataclass(frozen=True, slots=True)
class InstanceConfiguration:
    identity: str
    mode: str
    configuration: NativeConfiguration
    ranks: range


class ServingInput:
    """Normalize model, workload and instances; each entrypoint owns its execution options."""

    def __init__(self, source: dict) -> None:
        self.model = source["model"]
        if self.model["dtype"] not in ("float16", "bfloat16", "float32"):
            raise ValueError("serving model dtype must be explicit float16, bfloat16 or float32")

        self.instances = []
        self.worker_count = 0
        identities = set()
        for description in source["instances"]:
            identity = _unique_name(description["id"], identities, "instance ID")
            configuration = NativeConfiguration(description["configuration"])

            # Each PP stage owns one TP group. EP partitions that group on the same workers.
            ranks = range(self.worker_count, self.worker_count + configuration.pp * configuration.tp)
            self.instances.append(InstanceConfiguration(identity, description["mode"], configuration, ranks))
            self.worker_count = ranks.stop

        modes = [instance.mode for instance in self.instances]
        if modes != ["null"] and sorted(modes) != ["decode", "prefill"]:
            raise ValueError("serving requires one ordinary instance or one prefill/decode pair")
        if len({instance.configuration.values["page_size"] for instance in self.instances}) != 1:
            raise ValueError("native PD transfer requires equal page sizes")

        self.workload = self.workload_input(source["workload"])
        self.content = WorkloadContent(self.workload["requests"], self.workload["prefixes"])

    @staticmethod
    def workload_input(source: dict) -> dict:
        workload = dict(source)

        workload.setdefault("prefixes", [])
        requests = workload["requests"]
        if not isinstance(requests, list) or not requests:
            raise ValueError("serving needs a nonempty request array")

        identities = set()
        for request in requests:
            identity = _unique_name(request["id"], identities, "request ID")
            for name in ("arrival_ns", "prompt_tokens", "output_tokens"):
                minimum = 0 if name == "arrival_ns" else 1
                NativeConfiguration.number(request[name], minimum, f"{identity}.{name}")

            if request["prompt_tokens"] + request["output_tokens"] - 1 >= 1 << 63:
                raise ValueError(f"request token length overflows: {identity}")

        return workload


class CaptureInput(ServingInput):
    def __init__(self, source: dict) -> None:
        self.observe_all_workers = NativeConfiguration.boolean(source["observe_all_workers"], "observe_all_workers")
        super().__init__(source)
        if "warmup" in source and self.workload_input(source["warmup"]) != self.workload:
            raise ValueError("native warmup must use the observed workload and submission groups")

        identities = [request["id"] for request in self.workload["requests"]]
        self.submission_groups = source.get("submission_groups", [identities])
        match self.submission_groups:
            case list() if all(group and isinstance(group, list) for group in self.submission_groups):
                members = [identity for group in self.submission_groups for identity in group]
            case _:
                members = []
        if len(members) != len(identities) or set(members) != set(identities):
            raise ValueError("capture submission groups must partition the workload requests")


class ParallelGroups:
    def __init__(self) -> None:
        import torch.distributed as distributed
        get_parallel = resolve(SYMBOLS.get_parallel)

        parallel = get_parallel()
        self.groups = {"default": distributed.group.WORLD}
        for name in ("world", "tp", "pp", "attn_tp", "attn_cp", "moe_dp", "moe_ep", "moe_tp"):
            group = getattr(parallel, name + "_group")
            self.groups[name] = group.device_group
            self.groups[name + "_cpu"] = group.cpu_group

    def name(self, group: Any) -> str:
        # Native aliases share the same process-group object, not merely the same participants.
        for name, candidate in self.groups.items():
            if candidate is group:
                return name
        raise ValueError("native communication uses a group outside the declared parallel topology")

    def is_cpu(self, group: Any) -> bool:
        # Device-free control also stores device metadata on CPU; native group roles retain the distinction.
        return any(candidate is group for name, candidate in self.groups.items() if name.endswith("_cpu"))

    def document(self, rank_offset: int) -> dict[str, dict]:
        import torch.distributed as distributed

        return {
            name: {
                "role": self.name(group),
                "channel": f"collective/{group.group_name}",
                "members": [rank_offset + rank for rank in distributed.get_process_group_ranks(group)],
            }
            for name, group in self.groups.items()
        }


class WorkerRoles:
    role_fields = ("parallel", "kv_layout", "expert_layers", "kv_peers")

    @classmethod
    def bind_worker(cls, domain: dict, role: dict) -> dict:
        return domain | {name: role[name] for name in cls.role_fields if name in role}

    @staticmethod
    def rank(domain: dict) -> int:
        matches = [role["parallel"]["rank"] for role in domain["worker_roles"].values()
                   if all(role["parallel"].get(key) == value for key, value in domain["parallel"].items())]
        rank, = matches
        return rank
