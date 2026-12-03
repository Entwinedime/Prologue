"""Bind a target serving task to matching representative native workers."""

from collections.abc import Iterator
from functools import cached_property

from prologue.common.capture import JsonObject
from prologue.host.libraries.release import TemplateCatalog
from prologue.integrations.frameworks.sglang.shared.configuration import (
    InstanceConfiguration,
    ServingInput,
)
from prologue.integrations.frameworks.sglang.shared.lowering import BatchOperands

from .contracts import WorkerDomain


class SGLangTask:
    @property
    def control_command(self) -> tuple[str, ...]:
        return ("python3", "-m", "prologue.workers.control", "--kernel-python",
                "/opt/prologue/sglang/sgl-kernel/python")

    def execution_domains(self) -> Iterator[JsonObject]:
        return (WorkerDomain.execution_domain(w["environment"]) for i in self.instances for w in i["participants"])

    def require_control(self, image: JsonObject) -> None:
        revision = WorkerDomain.image_revision(image)
        if any(worker["domain"]["implementation"]["framework_revision"] != revision for worker in self.workers):
            raise ValueError("control image and primary source use different upstream SGLang revisions")

    def bind_gap(self, action: JsonObject, domain: JsonObject) -> bool:
        return BatchOperands.bind(action, self.serving, domain)

    def __init__(self, source: JsonObject, catalog: TemplateCatalog) -> None:
        if source.keys() != {"model", "instances", "workload"}:
            raise ValueError("prediction requires model, instances and workload")
        self.serving = ServingInput(source)
        structures = {i.mode: i.configuration.structure() for i in self.serving.instances}
        self.domain = {"model": self.serving.model, "instances": structures}
        self.binding = catalog.select(self.domain)

    @property
    def workers(self) -> list[JsonObject]:
        return self.binding.headers[:self.binding.worker_count]

    def missing_workers(self) -> JsonObject:
        instances = []
        for instance in self.serving.instances:
            implementation = ["framework_revision", "model", "dtype", "attention_backend", "load_format",
                              "disaggregation_mode", "page_size", "allocator", "cache", "scheduling"]
            roles = ["parallel", "groups", "modules", "kv_layout", "expert_layers", "representative"]

            if "ep" in instance.configuration.values:
                implementation.append("expert_layout")
            if instance.mode != "null":
                roles.append("kv_peers")

            readback = {"environment": ["framework", "torch", "device"], "implementation": implementation,
                        "worker_roles": roles, "initial_state": ["logical_kv", "workspace"]}
            instances.append({"id": instance.identity, "mode": instance.mode, "rank_begin": instance.ranks.start,
                              "rank_end": instance.ranks.stop, "settings": instance.configuration.settings(),
                              "readback": readback})

        # Capacities belong to native initialization. The binding domain names reusable structure.
        return {"status": "missing_worker_binding", "action": "initialize_workers", "domain": self.domain,
                "instances": instances}

    def participants(self, description: InstanceConfiguration) -> list[JsonObject]:
        observations = {}
        for index, header in enumerate(self.workers):
            domain = header["domain"]
            if domain["implementation"]["disaggregation_mode"] != description.mode:
                continue

            rank = header["resources"][0]["rank"]
            observations[rank] = index, domain

        domain = next(iter(observations.values()))[1]
        roles = domain["worker_roles"].values()
        participants = []
        for role in sorted(roles, key=lambda r: (r["parallel"]["pp_rank"], r["parallel"]["tp_rank"])):
            rank, representative = role["parallel"]["rank"], role["representative"]

            # Explicit observations can cover native branches absent from the representative's workload.
            observed_rank = rank if rank in observations else representative
            index, source = observations[observed_rank]
            participants.append({"id": f"{description.identity}/{rank}", "rank": rank, "template": index,
                                 "environment": WorkerDomain.bind_worker(source, role)})

        return participants

    @cached_property
    def instances(self) -> list[JsonObject]:
        instances = []
        for worker in self.serving.instances:
            config = worker.configuration
            instances.append({"id": worker.identity, "mode": worker.mode, "settings": config.settings(),
                              "control": config.control(), "expert_routes": config.routes(self.serving.workload),
                              "participants": self.participants(worker)})
        return instances

    def document(self) -> JsonObject:
        return {"instances": self.instances, "workload": self.serving.workload,
                "template_sources": self.binding.headers}
