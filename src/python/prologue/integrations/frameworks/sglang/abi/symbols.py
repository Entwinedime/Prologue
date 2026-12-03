"""Native symbols for the pinned SGLang revision and Ascend runtime."""

import os
from dataclasses import dataclass
from pkgutil import resolve_name
from typing import Any

SGLANG_REVISION = "4e155ecc31af486c2878af4943a41c8378f69525"

_PD = "sglang.srt.disaggregation"
_SCHEDULER_COMPONENTS = "sglang.srt.managers.scheduler_components"
_DISTRIBUTED = "sglang.srt.distributed"


@dataclass(frozen=True, slots=True)
class NativeSymbols:
    # Memory and KV
    alloc_extend_naive: str = "sglang.srt.mem_cache.allocator.alloc_extend_naive"
    alloc_for_decode: str = "sglang.srt.mem_cache.common.alloc_for_decode"
    alloc_for_extend: str = "sglang.srt.mem_cache.common.alloc_for_extend"
    base_token_to_kv_pool_allocator: str = "sglang.srt.mem_cache.allocator.base.BaseTokenToKVPoolAllocator"
    build_kv_cache: str = "sglang.srt.mem_cache.kv_cache_builder.build_kv_cache"
    cache_init_params: str = "sglang.srt.mem_cache.cache_init_params.CacheInitParams"
    chunk_cache: str = "sglang.srt.mem_cache.chunk_cache.ChunkCache"
    common: str = "sglang.srt.mem_cache.common"
    dec_lock_ref_result: str = "sglang.srt.mem_cache.base_prefix_cache.DecLockRefResult"
    default_radix_cache_factory: str = "sglang.srt.mem_cache.registry.default_radix_cache_factory"
    evict_from_tree_cache: str = "sglang.srt.mem_cache.common.evict_from_tree_cache"
    evict_result: str = "sglang.srt.mem_cache.base_prefix_cache.EvictResult"
    get_req_to_token_extra_context_len: str = "sglang.srt.mem_cache.common.get_req_to_token_extra_context_len"
    inc_lock_ref_result: str = "sglang.srt.mem_cache.base_prefix_cache.IncLockRefResult"
    insert_result: str = "sglang.srt.mem_cache.base_prefix_cache.InsertResult"
    match_result: str = "sglang.srt.mem_cache.base_prefix_cache.MatchResult"
    paged_alloc_extend_naive: str = "sglang.srt.mem_cache.allocator.paged.alloc_extend_naive"
    radix_cache: str = "sglang.srt.mem_cache.radix_cache.RadixCache"

    # Memory and KV (continued)
    radix_key_init: str = "sglang.srt.mem_cache.radix_cache.RadixKey.__init__"
    register_radix_cache_backend: str = "sglang.srt.mem_cache.registry.register_radix_cache_backend"

    # Runtime configuration
    api_server_req_time_stats: str = "sglang.srt.observability.req_time_stats.APIServerReqTimeStats"
    compute_parallelism_ranks: str = "sglang.srt.entrypoints.engine._compute_parallelism_ranks"
    cpu_topology: str = "sglang.srt.utils.common.parse_lscpu_topology"
    dynamic_grad_mode: str = "sglang.srt.utils.common.DynamicGradMode"
    engine: str = "sglang.srt.entrypoints.engine.Engine"
    envs: str = "sglang.srt.environ.envs"
    expert_location_dispatch_info: str = "sglang.srt.eplb.expert_location_dispatch.ExpertLocationDispatchInfo"
    get_attention_tp_group: str = "sglang.srt.layers.dp_attention.get_attention_tp_group"
    get_attn_tp_context: str = "sglang.srt.layers.communicator.get_attn_tp_context"
    get_global_server_args: str = "sglang.srt.server_args.get_global_server_args"
    get_parallel: str = "sglang.srt.runtime_context.get_parallel"
    initialize_dp_attention: str = "sglang.srt.layers.dp_attention.initialize_dp_attention"
    layer_communicator: str = "sglang.srt.layers.communicator.LayerCommunicator"
    load_config: str = "sglang.srt.configs.load_config.LoadConfig"
    logits_processor: str = "sglang.srt.layers.logits_processor.LogitsProcessor"
    logits_processor_output: str = "sglang.srt.layers.logits_processor.LogitsProcessorOutput"
    maybe_tbo_deep_ep_dispatcher: str = "sglang.srt.batch_overlap.two_batch_overlap.MaybeTboDeepEPDispatcher"
    model_config: str = "sglang.srt.configs.model_config.ModelConfig"

    # Runtime configuration (continued)
    one_batch: str = "sglang.benchmark.one_batch"
    parallel_lm_head: str = "sglang.srt.layers.vocab_parallel_embedding.ParallelLMHead"
    port_args: str = "sglang.srt.server_args.PortArgs"
    pp_missing_layer: str = "sglang.srt.layers.utils.common.PPMissingLayer"
    radix_attention: str = "sglang.srt.layers.radix_attention.RadixAttention"
    req_time_stats: str = "sglang.srt.observability.req_time_stats"
    row_parallel_linear_forward: str = "sglang.srt.layers.linear.RowParallelLinear.forward"
    sampling_params: str = "sglang.srt.sampling.sampling_params.SamplingParams"
    server_args: str = "sglang.srt.server_args.ServerArgs"
    set_global_server_args_for_scheduler: str = "sglang.srt.server_args.set_global_server_args_for_scheduler"
    speculative_algorithm: str = "sglang.srt.speculative.spec_info.SpeculativeAlgorithm"
    topk_ids_logical_to_physical: str = "sglang.srt.eplb.expert_location_dispatch.topk_ids_logical_to_physical"
    vocab_parallel_embedding: str = "sglang.srt.layers.vocab_parallel_embedding.VocabParallelEmbedding"
    get_masked_input_and_mask: str = "sglang.srt.layers.vocab_parallel_embedding.get_masked_input_and_mask"
    swiglu_quant: str = "sgl_kernel_npu.activation.swiglu_quant.swiglu_quant"
    vocab_parallel_embedding_init: str = "sglang.srt.layers.vocab_parallel_embedding.VocabParallelEmbedding.__init__"

    # Disaggregation
    base_kv_manager: str = f"{_PD}.base.BaseKVManager"
    commit_transfer_to_req: str = f"{_PD}.decode.DecodeTransferQueue._commit_transfer_to_req"
    common_kv_manager: str = f"{_PD}.common.conn.CommonKVManager"
    common_kv_manager_update_status: str = f"{_PD}.common.conn.CommonKVManager.update_status"
    common_kv_receiver: str = f"{_PD}.common.conn.CommonKVReceiver"
    conn: str = f"{_PD}.common.conn"
    connect_to_bootstrap_server: str = f"{_PD}.common.conn.CommonKVReceiver._connect_to_bootstrap_server"
    create_receiver_and_enqueue: str = f"{_PD}.decode.DecodePreallocQueue._create_receiver_and_enqueue"
    decode: str = f"{_PD}.decode"
    decode_prealloc_queue: str = f"{_PD}.decode.DecodePreallocQueue"
    decode_prealloc_queue_pop_preallocated: str = f"{_PD}.decode.DecodePreallocQueue.pop_preallocated"
    decode_req_to_token_pool: str = f"{_PD}.decode.DecodeReqToTokenPool"
    decode_transfer_queue_pop_transferred: str = f"{_PD}.decode.DecodeTransferQueue.pop_transferred"
    disaggregation_mode: str = f"{_PD}.utils.DisaggregationMode"
    fast_queue_get: str = f"{_PD}.common.utils.FastQueue.get"
    fast_queue_put: str = f"{_PD}.common.utils.FastQueue.put"
    kv_args: str = f"{_PD}.base.KVArgs"
    kv_class_type: str = f"{_PD}.utils.KVClassType"

    # Disaggregation (continued)
    kv_poll: str = f"{_PD}.base.KVPoll"
    metadata_buffers_get_buf: str = f"{_PD}.utils.MetadataBuffers.get_buf"
    metadata_buffers_set_buf: str = f"{_PD}.utils.MetadataBuffers.set_buf"
    mooncake_conn: str = f"{_PD}.mooncake.conn"
    mooncake_kv_manager: str = f"{_PD}.mooncake.conn.MooncakeKVManager"
    mooncake_kv_manager_init: str = f"{_PD}.mooncake.conn.MooncakeKVManager.__init__"
    mooncake_kv_receiver: str = f"{_PD}.mooncake.conn.MooncakeKVReceiver"
    mooncake_kv_receiver_poll: str = f"{_PD}.mooncake.conn.MooncakeKVReceiver.poll"
    mooncake_kv_receiver_send_metadata: str = f"{_PD}.mooncake.conn.MooncakeKVReceiver.send_metadata"
    mooncake_kv_sender: str = f"{_PD}.mooncake.conn.MooncakeKVSender"
    mooncake_kv_sender_poll: str = f"{_PD}.mooncake.conn.MooncakeKVSender.poll"
    pre_alloc: str = f"{_PD}.decode.DecodePreallocQueue._pre_alloc"
    prefill: str = f"{_PD}.prefill"
    prefill_bootstrap_queue_create_sender: str = f"{_PD}.prefill.PrefillBootstrapQueue.create_sender"
    prefill_server_info: str = f"{_PD}.common.conn.PrefillServerInfo"
    req_to_metadata_idx_allocator_init: str = f"{_PD}.utils.ReqToMetadataIdxAllocator.__init__"
    transfer_info_from_zmq: str = f"{_PD}.mooncake.conn.TransferInfo.from_zmq"
    transfer_kv_chunk: str = f"{_PD}.common.utils.TransferKVChunk"

    # Disaggregation (continued)
    utils: str = f"{_PD}.utils"

    # Request and batch messages
    batch_token_id_output: str = "sglang.srt.managers.io_struct.BatchTokenIDOutput"
    batch_tokenized_generate_req_input: str = "sglang.srt.managers.io_struct.BatchTokenizedGenerateReqInput"
    profile_req_output: str = "sglang.srt.managers.io_struct.ProfileReqOutput"
    profile_req_type: str = "sglang.srt.managers.io_struct.ProfileReqType"
    sock_recv: str = "sglang.srt.managers.io_struct.sock_recv"
    tokenized_generate_req_input: str = "sglang.srt.managers.io_struct.TokenizedGenerateReqInput"

    # Experts
    deep_ep_dispatcher: str = "sglang.srt.layers.moe.token_dispatcher.deepep.DeepEPDispatcher"
    fused_mo_e: str = "sglang.srt.layers.moe.fused_moe_triton.layer.FusedMoE"
    standard_dispatcher: str = "sglang.srt.layers.moe.token_dispatcher.standard.StandardDispatcher"
    top_k: str = "sglang.srt.layers.moe.topk.TopK"

    # Model loading
    default_model_loader_load_model: str = "sglang.srt.model_loader.loader.DefaultModelLoader.load_model"
    dummy_model_loader_load_model: str = "sglang.srt.model_loader.loader.DummyModelLoader.load_model"
    loader: str = "sglang.srt.model_loader.loader"

    # Scheduler support
    future_map_stash: str = "sglang.srt.managers.overlap_utils.FutureMap.stash"
    generation_batch_result: str = "sglang.srt.managers.utils.GenerationBatchResult"
    resolve_forward_inputs: str = "sglang.srt.managers.overlap_utils.resolve_forward_inputs"

    # Model execution
    get_attn_backend: str = "sglang.srt.model_executor.forward_context.get_attn_backend"
    memory_pool_config: str = "sglang.srt.model_executor.pool_configurator.MemoryPoolConfig"
    model_runner_module: str = "sglang.srt.model_executor.model_runner"
    model_runner_forward: str = "sglang.srt.model_executor.model_runner.ModelRunner.forward"
    model_runner_load_model: str = "sglang.srt.model_executor.model_runner.ModelRunner.load_model"
    model_runner: str = "sglang.srt.model_executor.model_runner.ModelRunner"
    model_runner_sample: str = "sglang.srt.model_executor.model_runner.ModelRunner.sample"
    pp_proxy_tensors: str = "sglang.srt.model_executor.forward_batch_info.PPProxyTensors"

    # Parallel groups and pipeline
    get_moe_ep_group: str = f"{_DISTRIBUTED}.parallel_state.get_moe_ep_group"
    get_pp_indices: str = f"{_DISTRIBUTED}.utils.get_pp_indices"
    get_tp_group: str = f"{_DISTRIBUTED}.parallel_state.get_tp_group"
    get_world_group: str = f"{_DISTRIBUTED}.get_world_group"
    group_coordinator: str = f"{_DISTRIBUTED}.parallel_state.GroupCoordinator"
    group_coordinator_all_gather: str = f"{_DISTRIBUTED}.parallel_state.GroupCoordinator.all_gather"
    model_runner_init_torch_distributed: str = (
        "sglang.srt.model_executor.model_runner.ModelRunner.init_torch_distributed"
    )
    mooncake_transfer_engine_batch_transfer_sync: str = (
        f"{_DISTRIBUTED}.device_communicators.mooncake_transfer_engine.MooncakeTransferEngine."
        "batch_transfer_sync"
    )
    parallel_state: str = f"{_DISTRIBUTED}.parallel_state"
    tensor_metadata: str = f"{_DISTRIBUTED}.parallel_state.TensorMetadata"

    # Hooks and plugins
    hook_propagation: str = "sglang.srt.plugins.hook_registry._propagate_patch"
    hook_registry: str = "sglang.srt.plugins.hook_registry.HookRegistry"
    hook_type: str = "sglang.srt.plugins.hook_registry.HookType"
    load_plugins: str = "sglang.srt.plugins.load_plugins"

    # Model layers
    linear_base: str = "sglang.srt.layers.linear.LinearBase"
    unquantized_linear_method: str = "sglang.srt.layers.quantization.unquant.UnquantizedLinearMethod"
    unquantized_fused_moe_method: str = "sglang.srt.layers.quantization.unquant.UnquantizedFusedMoEMethod"
    rms_norm: str = "sglang.srt.layers.layernorm.RMSNorm"
    silu_and_mul: str = "sglang.srt.layers.activation.SiluAndMul"
    rotary_embedding: str = "sglang.srt.layers.rotary_embedding.base.RotaryEmbedding"
    split_qkv_rmsnorm_rope: str = "sgl_kernel_npu.norm.split_qkv_rmsnorm_rope.split_qkv_rmsnorm_rope"
    flash_attn_with_kvcache: str = "flash_attn_npu_v3.flash_attn_with_kvcache"
    llama_decoder_layer: str = "sglang.srt.models.llama.LlamaDecoderLayer"
    model_registry: str = "sglang.srt.models.registry.ModelRegistry"
    qwen2_moe_decoder_layer: str = "sglang.srt.models.qwen2_moe.Qwen2MoeDecoderLayer"
    qwen3_decoder_layer: str = "sglang.srt.models.qwen3.Qwen3DecoderLayer"
    qwen3_moe_decoder_layer: str = "sglang.srt.models.qwen3_moe.Qwen3MoeDecoderLayer"

    # Scheduler lifecycle
    mlp_sync_batch_info_all_gather: str = f"{_SCHEDULER_COMPONENTS}.dp_attn.MLPSyncBatchInfo.all_gather"
    pp_send_dict_to_next_stage: str = "sglang.srt.managers.scheduler.Scheduler._pp_send_dict_to_next_stage"
    pull_raw_reqs: str = f"{_SCHEDULER_COMPONENTS}.request_receiver.SchedulerRequestReceiver._pull_raw_reqs"
    run_scheduler_process: str = "sglang.srt.managers.scheduler.run_scheduler_process"
    scheduler_module: str = "sglang.srt.managers.scheduler"
    scheduler_batch_result_processor_process_batch_result_prebuilt: str = (
        f"{_SCHEDULER_COMPONENTS}.batch_result_processor.SchedulerBatchResultProcessor."
        "process_batch_result_prebuilt"
    )
    scheduler_dp_attn_adapter_prepare_mlp_sync_batch: str = (
        f"{_SCHEDULER_COMPONENTS}.dp_attn.SchedulerDPAttnAdapter.prepare_mlp_sync_batch"
    )
    scheduler_flush_cache: str = "sglang.srt.managers.scheduler.Scheduler.flush_cache"
    scheduler_flush_wrapper_init: str = f"{_SCHEDULER_COMPONENTS}.flush_wrapper.SchedulerFlushWrapper.__init__"
    scheduler_get_next_batch_to_run: str = "sglang.srt.managers.scheduler.Scheduler.get_next_batch_to_run"
    scheduler_handle_generate_request: str = "sglang.srt.managers.scheduler.Scheduler.handle_generate_request"
    scheduler_on_idle: str = "sglang.srt.managers.scheduler.Scheduler.on_idle"
    scheduler_process_batch_result: str = "sglang.srt.managers.scheduler.Scheduler.process_batch_result"
    scheduler_profiler_manager: str = f"{_SCHEDULER_COMPONENTS}.profiler_manager.SchedulerProfilerManager"
    scheduler_request_receiver: str = f"{_SCHEDULER_COMPONENTS}.request_receiver.SchedulerRequestReceiver"
    scheduler_run_batch: str = "sglang.srt.managers.scheduler.Scheduler.run_batch"
    scheduler: str = "sglang.srt.managers.scheduler.Scheduler"
    scheduler_send_kv_chunk: str = "sglang.srt.managers.scheduler.Scheduler.send_kv_chunk"

    # Scheduler execution and output
    sender_wrapper_send_output: str = f"{_SCHEDULER_COMPONENTS}.output_sender.SenderWrapper.send_output"

    # Batches
    req: str = "sglang.srt.managers.schedule_batch.Req"
    req_init: str = "sglang.srt.managers.schedule_batch.Req.__init__"
    schedule_batch: str = "sglang.srt.managers.schedule_batch.ScheduleBatch"
    schedule_batch_prepare_for_prebuilt: str = "sglang.srt.managers.schedule_batch.ScheduleBatch.prepare_for_prebuilt"
    schedule_batch_process_prebuilt: str = "sglang.srt.managers.schedule_batch.ScheduleBatch.process_prebuilt"

    # Ascend platform
    communicator_attribute: str = "npu_communicator"
    device_kv_manager: str = f"{_PD}.ascend.conn.AscendKVManager"
    mha_pool: str = "sglang.srt.hardware_backend.npu.memory_pool_npu.NPUMHATokenToKVPool"
    paged_allocator: str = "sglang.srt.hardware_backend.npu.allocator_npu.NPUPagedTokenToKVPoolAllocator"


SYMBOLS = NativeSymbols()


def image_revision() -> str:
    return os.environ.get("PROLOGUE_SGLANG_REVISION", SGLANG_REVISION)


def resolve(path: str) -> Any:
    return resolve_name(path)
