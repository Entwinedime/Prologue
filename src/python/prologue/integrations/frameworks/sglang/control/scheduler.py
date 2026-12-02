"""Drive the native scheduler from core arrivals, pipeline signals and work boundaries."""

from dataclasses import replace
from functools import partial
from pathlib import Path

import torch
from torch.utils.weak import WeakIdKeyDictionary

from prologue.common.workload import ExpertRoutes
from prologue.integrations.bindings import platform_domain
from prologue.integrations.frameworks.sglang.abi.registry import resolve, symbols
from prologue.integrations.frameworks.sglang.control.flow import FlowExecution
from prologue.integrations.frameworks.sglang.control.pipeline_signals import PipelineSignals
from prologue.integrations.frameworks.sglang.control.requests import NativeRequestReceiver, RequestInput
from prologue.integrations.frameworks.sglang.control.resources import AllocationDemand, MetadataRunner, PrefixCache
from prologue.integrations.frameworks.sglang.shared.batches import (
    BatchTensors,
    RequestStateCalls,
)
from prologue.integrations.frameworks.sglang.shared.expert_layout import ExpertBatch
from prologue.integrations.frameworks.sglang.shared.pipeline_calls import PipelineABI, PipelineMessages
from prologue.integrations.runtimes.pytorch.control import TensorValues

_compute_parallelism_ranks = resolve(symbols().compute_parallelism_ranks)


LogitsProcessorOutput = resolve(symbols().logits_processor_output)


scheduler_module = resolve(symbols().scheduler_module)


Scheduler = resolve(symbols().scheduler)


GenerationBatchResult = resolve(symbols().generation_batch_result)


register_radix_cache_backend = resolve(symbols().register_radix_cache_backend)


model_runner = resolve(symbols().model_runner_module)


PPProxyTensors = resolve(symbols().pp_proxy_tensors)


PortArgs = resolve(symbols().port_args)


ServerArgs = resolve(symbols().server_args)


class NativeScheduler(Scheduler):
    """Run the upstream scheduler's decision paths with the simulated resource view and virtual time."""

    def __init__(self, peer, settings, model_path: str, source, rank: int, workload, workers, local) -> None:
        self.peer = peer
        self.clock_epoch_ns = settings["clock_epoch_ns"]
        self.world_epoch = settings["world_epoch"]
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
        model_runner.ModelRunner = partial(
            MetadataRunner, peer=peer, rendezvous=Path(model_path, "group").as_uri(),
            kv_layout=worker["kv_layout"], allocator=source["allocator"],
        )

        cache = source["cache"]
        register_radix_cache_backend("prologue", partial(PrefixCache.build, expected=cache))
        scheduler_module.create_scheduler_watchdog = self.workflow_watchdog
        args = self.control_args(model_path, source, settings, cache)

        if (args.tp_size, args.pp_size, args.ep_size) != (source["tp"], source["pp"], source["ep"]):
            raise ValueError("native configuration changed the supplied parallel topology")
        cp_rank, moe_dp_rank, ep_rank = _compute_parallelism_ranks(args, rank % source["tp"])
        if ep_rank != worker["ep_rank"]:
            raise ValueError("template expert rank differs from native parallel initialization")

        self.experts = None
        has_experts = any(worker["expert_layers"] for worker in source["workers"])
        if has_experts != (settings["expert_routes"] is not None):
            raise ValueError("native model and supplied expert route conditions disagree")

        if has_experts:
            routes = ExpertRoutes(
                settings["expert_routes"], workload["requests"], worker["expert_layers"],
                source["model_config"]["num_hidden_layers"], source["tp"] - 1,
            )
            self.experts = ExpertBatch(routes, source["ep"], ep_rank, args.moe_a2a_backend, args.deepep_mode)

            if source["expert_layout"] != self.experts.layout:
                raise ValueError("native control and source expert layout differ")

        super().__init__(
            args,
            PortArgs.init_new(args),
            gpu_id=0,
            tp_rank=rank % source["tp"],
            moe_ep_rank=ep_rank,
            pp_rank=rank // source["tp"],
            attn_cp_rank=cp_rank,
            moe_dp_rank=moe_dp_rank,
            dp_rank=None,
        )

        if settings["mixed_batches"] != self.is_mixed_chunk:
            raise ValueError("native configuration did not retain the requested mixed-batch mode")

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
            self.pipeline_messages = PipelineMessages(self.calls, wire_device=platform_domain().device_type)
            self.signals.install()

    @staticmethod
    def control_args(model_path, source, settings, cache):
        depth = settings.get("pp_async_batch_depth", 0)
        if type(depth) is not int or not 0 <= depth < (1 << 63) - source["pp"]:
            raise ValueError("invalid native pipeline slot range")
        return ServerArgs(
            model_path=model_path,
            dtype=source["dtype"].removeprefix("torch."),
            tp_size=source["tp"],
            ep_size=source["ep"],
            pp_size=source["pp"],
            pp_async_batch_depth=depth,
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

    def handle_generate_request(self, request):

        # Native initialization binds this method into its dispatcher before call instrumentation is installed.
        self.calls.input(request)
        return super().handle_generate_request(request)

    def description(self, batch):
        if batch is None:
            return {}, self.batch_names.describe(None)
        members = BatchTensors.members(batch)
        work = self.calls.work(batch, members, phase=BatchTensors.phase(batch))
        return BatchTensors.parameters(batch, sum(member["new_tokens"] for member in members)), work

    def action(
        self,
        name,
        parameters,
        work,
        outputs=(),
        *,
        condition=None,
        tensor_inputs=None,
        tensor_outputs=None,
        allocations=None,
    ):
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

    def model_work(self, batch):
        parameters, work = self.description(batch)
        parameters.update(BatchTensors.model_parameters(batch, parameters["input_tokens"]))
        parameters.update(BatchTensors.attention_layout(self.attention_backend, parameters, work["members"]))
        if self.experts is not None:
            work.update(self.experts.bind_batch(parameters, work["members"]))
        return parameters, work

    def run_batch(self, batch, *args, **kwargs):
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

    def _pp_launch_batch(self, mb_id, pp_proxy_tensors, mb_metadata, last_rank_comm_queue):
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

    def _pp_prep_batch_result(self, batch, mb_metadata, pp_outputs):
        parameters, work = self.description(batch)
        work["observation_context"] = {"pipeline": PipelineABI.control_context(self.calls)}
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

    def _pp_make_skip_output_result(self, batch, mb_metadata):
        parameters, work = self.description(batch)
        with self.signals.producing():
            outputs, result, event = super()._pp_make_skip_output_result(batch, mb_metadata)
        work["signals"] = {"completion": event._prologue_signal.identity}
        work["observation_context"] = {"pipeline": event._prologue_signal.context["pipeline"]}
        self.action("output_skip", parameters, work, tensor_outputs={"next_token_ids": result.next_token_ids})
        return outputs, result, event

    def next_tokens(self, batch):
        return torch.tensor([self.request_input.output_token(req.rid) for req in batch.reqs], dtype=torch.int64)

    def bind_state(self, work, accesses):
        work.update({
            name: [self.request_input.request_id(identity) for identity in requests]
            for name, requests in accesses.members.items()
        })

    def model_result(self, batch, **kwargs):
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

            if not tensors:
                raise ValueError("pipeline launch template has no intermediate tensor outputs")

            # Intermediate names and geometry come from the captured template, not model-family guesses.
            return GenerationBatchResult(pp_hidden_states_proxy_tensors=PPProxyTensors(tensors))

        # These token values drive native request bookkeeping; their device production belongs to the action graph.
        return GenerationBatchResult(
            logits_output=LogitsProcessorOutput(next_token_logits=None),
            next_token_ids=self.next_tokens(batch),
        )

    @staticmethod
    def workflow_watchdog(*args, **kwargs):

        # Workflow owns wall-clock deadlines; native watchdog diagnostics would race the synchronous resource channel.
        return None

    def process_batch_result(self, batch, result):
        self.calls.process(super().process_batch_result, batch, result)

    def drain_failure(self) -> str | None:
        if not self.is_fully_idle():
            return "native scheduler queues are still active"
        if PipelineABI.pending_model_sends(self) or not self.metadata_transport.drained():
            return "native PP sends are still pending"
        if self.pd is not None and (self.pd.published or self.pd.senders or self.pd.receivers or self.pd.reservations):
            return "native PD publications or transfers are still pending"
        return None

    def on_idle(self):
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

    def describe(self, batch):
        if batch is not None and batch not in self.names:
            self.names[batch] = self.sequence
            self.sequence += 1
        return {"batch": self.names[batch] if batch is not None else None}

    def live(self):
        return list(self.names.values())
