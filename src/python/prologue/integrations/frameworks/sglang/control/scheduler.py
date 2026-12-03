"""Drive the native scheduler from core arrivals, pipeline signals and work boundaries."""

from collections.abc import Sequence
from dataclasses import replace
from functools import cache, partial
from pathlib import Path
from typing import TYPE_CHECKING, Any

import torch
from torch.utils.weak import WeakIdKeyDictionary

from prologue.common.workload import ExpertRoutes
from prologue.integrations.frameworks.sglang.abi.symbols import SYMBOLS, resolve
from prologue.integrations.frameworks.sglang.control.flow import FlowExecution, NativeRequestReceiver, RequestInput
from prologue.integrations.frameworks.sglang.control.pipeline import PipelineSignals
from prologue.integrations.frameworks.sglang.control.resources import AllocationDemand, resource_types
from prologue.integrations.frameworks.sglang.shared.batches import BatchTensors, RequestStateCalls, StateRecord
from prologue.integrations.frameworks.sglang.shared.layouts import ExpertBatch
from prologue.integrations.frameworks.sglang.shared.transport import PipelineABI, PipelineMessages
from prologue.integrations.platforms.ascend.spec import ASCEND
from prologue.integrations.runtimes.pytorch.control import TensorValues

if TYPE_CHECKING:
    from .pd import WorkerSpec
    from .workers import WorkerPeer


class NativeScheduler:
    """Run the upstream scheduler's decision paths with the simulated resource view and virtual time."""

    def __init__(
        self, peer: "WorkerPeer", settings: dict, model_path: str, source: dict, rank: int, workload: dict,
        workers: Sequence["WorkerSpec"], local: int,
    ) -> None:
        self.peer = peer
        self.clock_epoch_ns = settings["clock_epoch_ns"]
        self.instance_id = source["id"]
        self.attention_backend = source["attention_backend"]
        worker = source["workers"][rank]
        self.graph_rank = worker["rank"]
        self.group = worker["group"]
        self.launching = False
        self.pd = None

        if source["mode"] != "null":
            from prologue.integrations.frameworks.sglang.control.pd import NativePdBackend

            self.pd = NativePdBackend(self, workers, local)
            self.pd.install_resources()

        self.signals = PipelineSignals(self)
        self.values = TensorValues(f"{source['id']}/{self.graph_rank}")
        self.batch_names = BatchNames()
        self.request_state = RequestStateCalls(observe=settings["observe"])
        cache_type, runner_type = resource_types()
        model_runner = resolve(SYMBOLS.model_runner_module)
        model_runner.ModelRunner = partial(
            runner_type, peer=peer, rendezvous=Path(model_path, "group").as_uri(),
            kv_layout=worker["kv_layout"], allocator=source["allocator"],
        )

        cache = source["cache"]
        resolve(SYMBOLS.register_radix_cache_backend)("prologue", cache_type.build)
        resolve(SYMBOLS.scheduler_module).create_scheduler_watchdog = self.workflow_watchdog
        args = self.control_args(model_path, source, settings, cache)

        cp_rank, moe_dp_rank, ep_rank = resolve(SYMBOLS.compute_parallelism_ranks)(args, rank % source["tp"])

        self.experts = None
        has_experts = any(worker["expert_layers"] for worker in source["workers"])
        if has_experts != (settings["expert_routes"] is not None):
            raise ValueError("native model and supplied expert route conditions disagree")

        if has_experts:
            routes = ExpertRoutes(
                settings["expert_routes"], workload["requests"], worker["expert_layers"],
                source["model_config"]["num_hidden_layers"], source["tp"] - 1,
            )
            self.experts = ExpertBatch(routes, source["ep"], ep_rank)

        super().__init__(
            args,
            resolve(SYMBOLS.port_args).init_new(args),
            gpu_id=0,
            tp_rank=rank % source["tp"],
            moe_ep_rank=ep_rank,
            pp_rank=rank // source["tp"],
            attn_cp_rank=cp_rank,
            moe_dp_rank=moe_dp_rank,
            dp_rank=None,
        )

        # Preserve native receive, dispatch, selection, result processing and idle housekeeping.
        self.request_input = RequestInput(
            peer,
            self.model_config.vocab_size,
            workload,
            settings["expert_routes"] if not cache["disabled"] else None,
            source["mode"],
            {layer["layer"] for worker in source["workers"] for layer in worker["expert_layers"]},
        )
        self.request_receiver = NativeRequestReceiver(
            replace(self.request_receiver, recv_from_tokenizer=self.request_input), self
        )

        if self.idle_sleeper is not None:
            self.idle_sleeper.poller = self.request_receiver
        self.model_worker.forward_batch_generation = self.model_result
        self.request_state.install()
        self.calls = FlowExecution(self)
        AllocationDemand()

        if self.pd is not None:
            self.pd.install_calls()

        if source["pp"] > 1:
            self.pipeline_messages = PipelineMessages(self.calls, wire_device=ASCEND.device_type)
            self.signals.install()

    @staticmethod
    def control_args(model_path: str, source: dict, settings: dict, cache: dict) -> Any:
        return resolve(SYMBOLS.server_args)(
            model_path=model_path,
            dtype=source["dtype"].removeprefix("torch."),
            tp_size=source["tp"],
            ep_size=source["ep"],
            pp_size=source["pp"],
            moe_a2a_backend=source["moe_a2a_backend"],
            deepep_mode=source["deepep_mode"],

            pp_max_micro_batch_size=settings["microbatch_requests"],
            device="cpu",
            load_format="dummy",
            skip_tokenizer_init=True,
            sleep_on_idle=True,
            max_total_tokens=settings["max_total_tokens"],
            max_running_requests=settings["max_running_requests"],
            max_prefill_tokens=settings["max_prefill_tokens"],
            page_size=settings["page_size"],

            attention_backend="torch_native",
            disable_radix_cache=cache["disabled"],
            radix_cache_backend="prologue",
            radix_eviction_policy=cache["eviction_policy"],
            chunked_prefill_size=settings["prefill_chunk_tokens"] or -1,
            enable_mixed_chunk=settings["mixed_batches"],
            disable_overlap_schedule=True,
            disable_cuda_graph=True,
            disable_custom_all_reduce=True,

            disaggregation_mode=source["mode"],
            disaggregation_decode_enable_radix_cache=source["mode"] == "decode" and not cache["disabled"],
            random_seed=13,
        )

    def handle_generate_request(self, request: Any) -> Any:
        # Native initialization binds this method into its dispatcher before call instrumentation is installed.
        self.calls.input(request)
        return super().handle_generate_request(request)

    def description(self, batch: Any) -> tuple[dict[str, int], dict]:
        if batch is None:
            return {}, self.batch_names.describe(None)
        members = BatchTensors.members(batch)
        work = self.calls.work(batch, members, phase=BatchTensors.phase(batch))
        return BatchTensors.parameters(batch, sum(member["new_tokens"] for member in members)), work

    def action(
        self,
        name: str,
        parameters: dict[str, int],
        work: dict,
        outputs: Sequence[dict] = (),
        *,
        condition: dict | None = None,
        tensor_inputs: dict | None = None,
        tensor_outputs: dict | None = None,
        allocations: dict | None = None,
    ) -> dict:
        condition = {
            "phase": work.get("phase", "idle"),
            "state_accesses": RequestStateCalls.condition(work),
            **(condition or {}),
        }

        # Child calls can create batches before their parent resumes; liveness belongs to submission time.
        work["live_batches"] = self.batch_names.live()
        work["live_signals"] = list(self.signals.live)
        if self.pd is not None:
            work["live_signals"].extend(sorted(self.pd.live_signals()))

        work["allocations"] = {name: self.values.allocate(tensor) for name, tensor in (allocations or {}).items()}
        work["values"] = self.values.inputs(tensor_inputs or {})
        work["live_values"] = self.values.live()

        # Native decisions and resource calls have run; execution must complete this return before native continues.
        returned = self.peer.call(
            "action", action=name, condition=condition, parameters=parameters, work=work, outputs=list(outputs)
        )
        self.values.publish(tensor_outputs or {}, returned["values"])
        return returned

    def model_work(self, batch: Any) -> tuple[dict[str, int], dict]:
        parameters, work = self.description(batch)
        parameters.update(BatchTensors.model_parameters(batch, parameters["input_tokens"]))
        parameters.update(BatchTensors.attention_layout(self.attention_backend, parameters, work["members"]))
        if self.experts is not None:
            work.update(self.experts.bind_batch(parameters, work["members"]))
        return parameters, work

    def run_batch(self, batch: Any, *args: Any, **kwargs: Any) -> Any:
        self.request_receiver.model_ran = True
        if self.launching:
            return super().run_batch(batch, *args, **kwargs)

        parameters, work = self.model_work(batch)
        with self.request_state.members(batch), self.request_state.record() as accesses:
            result = super().run_batch(batch, *args, **kwargs)
        self.bind_state(work, accesses)

        # The native tensor carries bookkeeping values; later reads must inherit this graph's produced storage.
        outputs = {} if result.next_token_ids is None else {"next_token_ids": result.next_token_ids}
        self.action("run_batch", parameters, work, tensor_outputs=outputs)
        return result

    def _pp_launch_batch(self, mb_id: int, pp_proxy_tensors: Any, mb_metadata: Any, last_rank_comm_queue: Any) -> tuple:
        self.request_receiver.model_ran = True
        parameters, work = self.model_work(self.cur_batch)

        # The native launch owns run_batch and its recorded completion; submit the parent graph once.
        self.launching = True
        try:
            with (
                self.signals.producing(),
                self.request_state.members(self.cur_batch),
                self.request_state.record() as accesses,
            ):
                result, event = super()._pp_launch_batch(mb_id, pp_proxy_tensors, mb_metadata, last_rank_comm_queue)
        finally:
            self.launching = False

        work["signals"] = {"completion": event._prologue_signal.identity}
        work["observation_context"] = {"pipeline": event._prologue_signal.context["pipeline"]}
        self.bind_state(work, accesses)
        inputs = (
            {}
            if pp_proxy_tensors is None
            else {f"proxy.{name}": tensor for name, tensor in PipelineABI.proxy_tensors(pp_proxy_tensors).items()}
        )

        if result.pp_hidden_states_proxy_tensors is None:
            outputs = {"next_token_ids": result.next_token_ids}
        else:
            outputs = {
                f"proxy.{name}": tensor
                for name, tensor in PipelineABI.proxy_tensors(result.pp_hidden_states_proxy_tensors).items()
            }

        self.action("launch", parameters, work, tensor_inputs=inputs, tensor_outputs=outputs)
        return result, event

    def _pp_prep_batch_result(self, batch: Any, mb_metadata: Any, pp_outputs: Any) -> Any:
        parameters, work = self.description(batch)
        work["observation_context"] = {"pipeline": self.calls.pipeline_context()}
        received = pp_outputs["next_token_ids"]
        tokens = self.next_tokens(batch)

        # Workload token values drive native bookkeeping; the received core value retains its data dependency.
        self.values.alias(received, tokens)
        pp_outputs["next_token_ids"] = tokens
        with self.request_state.members(batch), self.request_state.record() as accesses:
            result = super()._pp_prep_batch_result(batch, mb_metadata, pp_outputs)

        self.bind_state(work, accesses)
        self.action(
            "output_prepare", parameters, work, tensor_inputs={"next_token_ids": tokens},
            tensor_outputs={"next_token_ids": result.next_token_ids},
        )

        return result

    def _pp_make_skip_output_result(self, batch: Any, mb_metadata: Any) -> tuple:
        parameters, work = self.description(batch)
        with self.signals.producing():
            outputs, result, event = super()._pp_make_skip_output_result(batch, mb_metadata)
        work["signals"] = {"completion": event._prologue_signal.identity}
        work["observation_context"] = {"pipeline": event._prologue_signal.context["pipeline"]}
        self.action("output_skip", parameters, work, tensor_outputs={"next_token_ids": result.next_token_ids})
        return outputs, result, event

    def next_tokens(self, batch: Any) -> torch.Tensor:
        return torch.tensor([self.request_input.output_token(req.rid) for req in batch.reqs], dtype=torch.int64)

    def bind_state(self, work: dict, accesses: StateRecord) -> None:
        work.update({
            name: [self.request_input.request_id(identity) for identity in requests]
            for name, requests in accesses.members.items()
        })

    def model_result(self, batch: Any, **kwargs: Any) -> Any:
        batch_result = resolve(SYMBOLS.generation_batch_result)
        if not self.pp_group.is_last_rank:
            parameters, work = self.model_work(batch)
            condition = {
                "phase": work["phase"],
                "state_accesses": RequestStateCalls.condition(self.request_state.accesses.get().members),
            }
            outputs = self.peer.call("describe", action="launch", condition=condition, parameters=parameters)
            tensors = {
                name.removeprefix("proxy."): torch.empty(
                    layout["shape"], dtype=getattr(torch, layout["dtype"].removeprefix("torch.")), device="meta",
                )
                for name, layout in outputs.items() if name.startswith("proxy.")
            }

            # Intermediate names and geometry come from the captured template, not model-family guesses.
            proxy = resolve(SYMBOLS.pp_proxy_tensors)(tensors)
            return batch_result(pp_hidden_states_proxy_tensors=proxy)

        # These token values drive native request bookkeeping; their device production belongs to the action graph.
        return batch_result(
            logits_output=resolve(SYMBOLS.logits_processor_output)(next_token_logits=None),
            next_token_ids=self.next_tokens(batch),
        )

    @staticmethod
    def workflow_watchdog(*args: Any, **kwargs: Any) -> None:
        # Workflow owns wall-clock deadlines; native watchdog diagnostics would race the synchronous resource channel.
        return None

    def process_batch_result(self, batch: Any, result: Any) -> None:
        self.calls.process(super().process_batch_result, batch, result)

    def on_idle(self) -> None:
        idle = self.is_fully_idle() and not PipelineABI.pending_model_sends(self)
        if idle:
            self.calls.drained()
        super().on_idle()
        self.request_receiver.idle_reported = idle


class BatchNames:
    """Name native batch objects without keeping completed batches alive."""

    def __init__(self) -> None:
        self.names = WeakIdKeyDictionary()
        self.sequence = 0

    def describe(self, batch: Any) -> dict[str, int | None]:
        if batch is not None and batch not in self.names:
            self.names[batch] = self.sequence
            self.sequence += 1
        return {"batch": self.names[batch] if batch is not None else None}

    def live(self) -> list[int]:
        return list(self.names.values())


@cache
def scheduler_type() -> type[NativeScheduler]:
    class CoreScheduler(NativeScheduler, resolve(SYMBOLS.scheduler)):
        pass

    return CoreScheduler
