# Phase 7B 实施计划（定稿）：SGLang 观察层 18 原语贯通、采集配方重建与深度瘦身

> **窗口**：`2026-12-02_physics_modeling_and_modernization`  
> **基线**：分支 `physics-modeling-and-modernization`，提交 `57349b7`  
> **负责闭包**：`src/python/prologue/integrations/frameworks/sglang/{observation,acquisition}/`、`docker/images/sglang/`，以及显式登记的 11 处极薄跨闭包接缝  
> **仲裁基石**：已对照 `57349b7` 实码、Phase 1/2 物理探针实测数据与共享成本库、Phase 6 C++23 引擎与 Phase 7A 平台/ABI 契约逐项核验，严格遵守 `swarm-workflow.md` §4 四支柱宪法。

---

## 执行摘要（Top-Down First）

Phase 7B 打通 SGLang 运行时观察到 Phase 6 C++ 物理成本引擎的“最后一公里”：在不改动 `third_party/sglang` 任何一行源码的前提下，让真实推理捕获原生、零额外同步核、逐字节对齐 Phase 2 物理目录地发射 **18 类标准物理原语**；将 `observation/` 与 `acquisition/` 从 **45 个碎文件（2 个子目录、10,014 LOC）** 压平深化为 **29 个扁平深模块（0 子目录、~5,800–6,800 LOC）**；彻底删光历史双轨与同仓兄弟防御；用统一的 v2 原语微探针根治 `LocalAttention` 不等长多成员缺陷；并**完整保留、现代化精简 `--local-shards` 单卡模拟主路径**。

### 基线实测与目标校准（`57349b7` AST 精确盘点）

| 维度 | `57349b7` 基线实测 | Phase 7B 目标 | 关键说明 |
| :--- | :--- | :--- | :--- |
| **文件与目录层级** | 45 `.py`（`observation/` 28 + `acquisition/` 17，含 `probes/`、`recipes/` 2 子目录）+ 3 Docker 文件 | **29 `.py`**（`observation/` 19 + `acquisition/` 10，**0 子目录**）+ 3 Docker 文件 | 净减 16 文件、0 浅碎子目录；保持离线无 `torch` 与无 `prologue.host` 隔离 |
| **代码体量** | 10,014 LOC（`observation/` 6,905 + `acquisition/` 3,109） | **~5,800–6,800 LOC**（净减 ~32%–42%） | 删历史轨与兄弟防御优先，绝不为压行数牺牲可读性或硬件安全 |
| **18 原语贯通** | 0 个计算原语经 `NativeSpan::primitives` 发射；`buffer_exchange` 漏标 `hccl`；C++ 未归一化 `all_gather_into_tensor`/`reduce_scatter_tensor`/`all_to_all_single` | **18/18 标准原语端到端贯通**（计算/搬运原语经 `NativeSpan::primitives` + 通信原语经 `describe_communication` + 兜底 `host_interval`/`config_residual`） | 字节公式逐字节对齐 Phase 1/2；模板不硬编码硬件、拓扑或 `distribution_regime` |
| **防御性噪音** | 201 `raise`（90 + 111）/ 42 `isinstance`（38 + 4）/ 7 `type() is`（2 + 5）/ 14 `from __future__` | **`raise` ≤ 78** / **`isinstance` ≤ 18** / **`type() is` = 0** / **`from __future__` = 0** | 仅守外部 CLI/OS/进程/HTTP/NPU 真实边界、PyTorch 外部多态与诚实 `EvidenceGap` |
| **最长函数** | 134 LOC（`host_samples.py::measure`）、85 LOC（`scheduler_samples.py::worker`）、78 / 73 / 66 / 64 LOC | **≤ 55–60 LOC** | 6 个既有上帝函数强制拆解，逻辑段落充分空行 |
| **运行与语法契约** | 混用 `from __future__` 与历史模式；缺打包 `performance_catalog.json` | **严格 Python 3.11 语法**，单一事实源打包进 `prologue-sglang`，**保留 `--local-shards`** | Py3.11（`sglang`）与 Py3.12（`modeling`）双容器全通 |

### 核验确认的四条实施铁律（实码根因）

1. **叶原语 Span 完整闭合双保险（防 `projection.cpp:105` 静默丢弃 `work.primitives`）**：
   - Phase 6 `src/engine/core/graph/projection.cpp:105` 仅当 `begin == region.begin && end == region.end` 时才保留 `work.primitives`。
   - **根因 A（队列切分）**：实查真实捕获的 Qwen `facts.json` 与 `platforms/ascend/analysis/queue_dependencies.py:82` 证实，只要单个叶算子发出多条 `halSqTaskSend`（如 `embedding`、`moe_grouped_gemm`、`paged_attention`），`submissions()` 就会在 span 内部插入 `boundary` 与 `submission` 切点，导致 `begin != region.begin` 或 `end != region.end`、`primitives` 整段静默丢失。**修复**：在 `queue_dependencies.py:82` 将叶原语 span（`span.primitives` 非空）与 `collective` 同等视为闭合提交单元（`release = ("closed", owner)`）；配合 `observation.py::trim_device_boundaries()` 自动把首尾收缩至 `[first_task.begin, last_task.end]`，100% 保留首条真实 Host→Device 启动边且内部 0 切分。
   - **根因 B（子作用域与同步污染）**：实查 `third_party/sglang` 证实 `RowParallelLinear.forward` 含后续 `all_reduce`、`VocabParallelEmbedding.forward`（TP>1）含后续 `all_reduce`、`AscendAttnBackend.forward_extend`（`ascend_backend.py:1415-1423`）在 `set_kv_buffer` 与 `flash_attn_with_kvcache` 之间夹杂 `.npu()`（H2D `host_copy`）和 `.item()`（Host 同步）。**修复**：全部叶原语必须挂在无子设备/通信/Host 拷贝污染的精确内核叶边界上（见 §1.2）。
2. **Tier 2 通信原语操作名与后端双修复**：
   - `communications.py::buffer_exchange`（`all_gather_into_tensor` / `reduce_scatter_tensor`）当前漏写 `local_implementation={"backend": "hccl"}`；
   - 且 `templates_io.cpp:28` 与 `ascend/host/services.py:87` 依赖保留 SGLang 原始 `group.operation`（`"all_gather_into_tensor"` / `"reduce_scatter_tensor"` / `"all_to_all_single"`），而 `work_features.cpp:284,313` 仅匹配 `"all_gather"` / `"reduce_scatter"` / `"all_to_all"`。必须在 `work_features.cpp::describe_communication()` 加入 4 行规范操作名映射，并补齐 `buffer_exchange` 与 `p2p` 后端绑定。
3. **动态 `distribution_regime` 绝不写死进模板 `step.partition`**：
   - `work_features.cpp::describe_declared_primitives()` 仅 10 行极薄接缝即可按运行期真实 `batch->admitted_members()`（对 `paged_attention`）与 `expert_active_count` / `expert_max_load` / `expert_received_tokens`（对 `moe_grouped_gemm`）动态派生 `local["distribution_regime"]`（`"uniform"` vs `"skew"`），同时保留 `declared` 优先级，确保同一编译模板在均匀与偏斜批次间多态复用。
4. **`--local-shards` 模板模拟兼容性不可破坏**：
   - `platforms/ascend/analysis/spans.py::local_peer_services` + `commands.py:358-366` 已对 `protocol_operand` 模拟服务强制置 `time_ns = None`，Gloo 耗时天然不污染成本拟合。因此 `--local-shards` 结构捕获不得用伪后端覆盖目标通信的逻辑后端语义（否则单卡编译的模板无法用真实 Tier 2 HCCL/P2P 共享模型做多卡仿真）；硬件限制通过禁止 `--local-shards` + `--latency-only`/`--performance-timing` 及多卡采集返回 `EvidenceGap("missing_physical_peers")` 诚实守门。

---

## §1 支柱一：18 原语端到端贯通、双模隔离、`--local-shards` 与镜像打包

### 1.1 端到端数据流与单一事实源

```text
[单一事实源: src/shared/performance_catalog.json]
  ├──► docker/images/sglang (安装至 <sys.prefix>/share/prologue/performance_catalog.json)
  │      └──► prologue/common/catalog.py::load_catalog_document() (纯 stdlib, 零 prologue.host 依赖)
  └──► host/performance/catalog.py (复用同一路径解析, 对外 API 不变)

[SGLang NPU Worker (observation/, Python 3.11)]
  ├── ObservationMode.LATENCY_ONLY       ──► 空 LD_PRELOAD, 仅 RequestTiming + AscendSpecializations
  ├── ObservationMode.PERFORMANCE_TIMING ──► NPU-only Level0, enable_structure(0), 内部轻量 BatchTiming
  │                                          (绝不实例化 SGLangObservation, 零模型/原语 hook)
  ├── ObservationMode.HOST_TIMING        ──► CPU 调度段与队列切分计时
  ├── ObservationMode.STRUCTURAL / RESOURCE_TRACE
  │     ├── model.py + primitives.py     ──► 在无子作用域/无同步污染的精确叶边界发射 NativeSpan::primitives
  │     ├── communications.py / pipeline.py ──► 补齐 hccl / hccl_a2a / deepep / p2p 后端绑定
  │     ├── experts.py + shared/layouts.py  ──► 暴露 expert_active_count / expert_received_tokens / expert_max_load
  │     └── staging.py (--local-shards)  ──► 单卡权重卸载 + Gloo host-staged 模拟 (结构全通, 多卡实测诚实缺口)
  └── --primitive-probe (primitive_probes.py) ──► v2 18 原语微探针 (512 MiB 冷 L2, 任意不等长 paged_attention)
                           │
                           ▼ (recording.json: scopes[].primitives)
[platforms/ascend/analysis (离线无 torch)]
  ├── spans.py::ObservedSpans.device_spans() ──► 仅附着于主设备 span (不复制至 auxiliary_stream_spans)
  ├── queue_dependencies.py::submissions()   ──► span.primitives 非空视同 collective 闭合提交单元
  └── observation.py::trim_device_boundaries() ──► 首尾收缩对齐 [first_task.begin, last_task.end]
                           │
                           ▼ (facts.json)
[Phase 6 C++23 Engine]
  └── graph_io.cpp -> projection.cpp:105 (begin==region.begin && end==region.end 100% 保留 primitives)
        -> coarsen.cpp -> templates/{production,library,instance}.cpp
        -> work_features.cpp::describe_work() (+ 动态 distribution_regime 与 canonical_operation 极薄接缝)
             ├─ Tier 1/2/3 16 类物理原语精确路由
             └─ host_interval / config_residual 诚实兜底
```

### 1.2 叶原语精确隔离与零图扰动不变量

1. **`LinearBase` 与 `all_reduce` / `all_gather` 分离（`dense_gemm`）**：
   - 在 `third_party/sglang/python/sglang/srt/layers/linear.py` 中，`QKVParallelLinear`、`ColumnParallelLinear`、`MergedColumnParallelLinear`、`RowParallelLinear`（L1540，位于 L1557 `tensor_model_parallel_all_reduce` 之前）与 `ReplicatedLinear` 均经 `self.quant_method.apply(self, x, bias)` 执行矩阵乘。
   - 在 `STRUCTURAL` 模式下仅拦截 `UnquantizedLinearMethod.apply`（`layers/quantization/unquant.py:139`），天然与 `all_reduce`/`all_gather` 分离；量化方法自动跳过并诚实落入 `config_residual`。
   - `LogitsProcessor._compute_lm_head`（`logits_processor.py:874`，位于 L856 `tensor_model_parallel_all_gather` 之前）已在 `ModelScopes.logits` 挂钩，直接为其包裹独立叶 scope 发射 `dense_gemm`。
2. **`kv_cache_write` 与 `paged_attention` 分离（规避 FA3 Extend `.npu()` / `.item()` 污染）**：
   - `RadixAttention.forward` 仅作外层容器 scope（`role="attention"`，**不挂 `primitives`**）；维护轻量的当前 attention 上下文（`layer`, `forward_batch`, `page_size`, `phase`）。
   - `NPUMHATokenToKVPool.set_kv_buffer` 发射叶 scope（`role="kv_cache_write"`，`primitives=[kv_cache_write]`）。
   - 底层 Attention 核调用点（`flash_attn_npu_v3.flash_attn_with_kvcache`、`torch_npu._npu_paged_attention`、`torch_npu._npu_flash_attention_qlens`、`torch_npu.npu_fused_infer_attention_score[_v2]`）发射叶 scope（`role="paged_attention"`，`primitives=[paged_attention]`），彻底将 `ascend_backend.py:1415-1423` 中的 `.npu()` / `.item()` 留在外层 `attention` 容器中。
3. **`VocabParallelEmbedding`（TP>1）与 `all_reduce` 分离（`embedding`）**：
   - 在 `vocab_parallel_embedding.py:495-529` 中，TP=1 无通信直接为单叶 scope；TP>1 依次执行 `get_masked_input_and_mask` → `quant_method.embedding` → `masked_fill_` → `all_reduce`。
   - 在 `call_ports.py` / `observers.py` 引入约 6 行轻量机制 `close_pre_collective_leaf()`：TP>1 时 `VocabParallelEmbedding.forward` 打开 `embedding` 容器与 `embedding.local` 叶 scope（标记为 pre-collective leaf）；`communications.py` 进入 `all_reduce` 前调用 `close_pre_collective_leaf()` 干净闭合 `embedding.local`（若提前返回则在 `finally` 闭合）。由此 `embedding.local` 完整覆盖 mask + gather + `masked_fill_`（100% 对齐 Phase 1 `r2-embedding` `tp_local` 口径），且与 `all_reduce` 严格相邻不嵌套。
4. **零图扰动不变量**：
   - 构造 `primitives` 仅读取模块属性、静态权重形状、`torch_npu.get_npu_format()`（纯元数据查询不发核）、输入符号形状及宿主机批参数；**严禁**插入 `torch.unique`、`.item()`、`.cpu()` 等任何触发 NPU 发核或 D2H 同步的调用。

### 1.3 18 类标准物理原语精确映射矩阵（逐字节对齐 Phase 2）

> 记 `B = dtype_bytes[dtype]`（源自 `performance_catalog.json`）；`M` 为当前作用域的输入行符号表达（普通层通常为 `"model_tokens"` 或 `LayerCommunication` 的符号行表达式；`_compute_lm_head` 匹配 `"model_members"`）。所有符号变量均属 `scope.parameters` 或 C++ `templates/library.cpp:311` 白名单 `batch.*` 变量。**绝不在 `step.partition` 中硬编码 `hardware`、`config_id`、`topology_link`、`link_class`、`group_size` 或 `distribution_regime`**。

| # | 原语 ID | Tier | SGLang Ascend 真实挂载叶边界 | `step.partition` / `local` 固定键（动态键来源） | 符号 `Expression` 特征（逐字节对齐 Phase 1/2） | 诚实边界与消费路径 |
| :-: | :--- | :---: | :--- | :--- | :--- | :--- |
| 1 | `dense_gemm` | T1 | `UnquantizedLinearMethod.apply`（`LinearBase` 全部子类）+ `LogitsProcessor._compute_lm_head` | `dtype`, `layout`（`format==2→"dense_nd"`, `29→"fractal_nz"`）；动态：`hardware` | `m: M`<br>`weight_bytes: B * N * K`<br>`act_bytes: ["mul", B * (N + K), M]`<br>`flops: ["mul", 2 * N * K, M]` | 量化路径与未知 NPU format 不强挂，诚实落 `config_residual`；`_compute_lm_head` 默认 `M="model_members"`（全 token 展开时为 `"model_tokens"`）→ `describe_declared_primitives` |
| 2 | `rmsnorm` | T1 | `RMSNorm.forward_npu`（`residual is None`，含首/末层 norm 及分离式 3D `q_norm`/`k_norm`） | `dtype`, `eps_bucket=str(variance_epsilon)`, `layout="dense_nd"`；动态：`hardware` | 记 2D 时 `R = M`，3D `(M, heads, H)` 时 `R = ["mul", M, heads]`：<br>`logical_bytes: ["add", ["mul", 2 * B * H + 4, R], B * H]` | 含 input/output/weight + fp32 `rstd`，对齐 `r2-ew`（`m=4,H=4096 → 73744`）→ `describe_declared_primitives` |
| 3 | `add_rmsnorm` | T1 | `RMSNorm.forward_npu`（`residual is not None` 且 `post_residual_addition is None`） | `dtype`, `eps_bucket=str(variance_epsilon)`, `layout="dense_nd"`；动态：`hardware` | `logical_bytes: ["add", ["mul", 4 * B * H + 4, M], B * H]` | 含双残差读/写 + weight + fp32 `rstd`，对齐 `r2-ew`（`m=4,H=4096 → 139280`）；`post_residual_addition` 非空诚实留 `config_residual` → `describe_declared_primitives` |
| 4 | `swiglu` | T1 | `SiluAndMul.forward_npu`（`torch_npu.npu_swiglu`） | `dtype`, `layout="dense_nd"`；动态：`hardware` | 记 `I = input_last_dim // 2`：<br>`logical_bytes: ["mul", 3 * B * I, M]` | 对齐 `r2-ew`（`m=1,I=768,B=2 → 4608`）→ `describe_declared_primitives` |
| 5 | `rope` | T1 | ① `split_qkv_rmsnorm_rope`（Qwen3/Llama/MoE 融合路径）<br>② `RotaryEmbedding.forward_npu`（分离路径） | `dtype`, `layout="dense_nd"`, `fused_mode`（`split_qkv_rmsnorm_rope` 有 `q_weight→"fused_qk_norm"`，无→`"fused"`；`RotaryEmbedding.forward_npu→"separate"`）；动态：`hardware` | `logical_bytes: ["mul", B * (head_dim * (hq + 2 * hkv) + 2 * head_dim), M]` | 分离路径下 `q_norm`/`k_norm` 已各自发射 `rmsnorm`，此处标 `"separate"` 绝不重复计费；对齐 `r2-rope`（`32/8/128 → 12800`, `16/4/128 → 6656`）→ `describe_declared_primitives` |
| 6 | `kv_cache_write` | T1 | `NPUMHATokenToKVPool.set_kv_buffer`（`save_kv_cache=True` 且 `phase ∈ {"decode","prefill"}`） | `dtype`, `page_size`（`int`）, `phase`（`"prefill"→"extend"`, `"decode"→"decode"`）；动态：`hardware` | `write_bytes: ["mul", k_token_bytes + v_token_bytes, M_kv]`（`M_kv="batch.query_tokens"` 或 padded `"model_tokens"`） | `"mixed"` 批、MLA 与量化 KV 诚实留 `config_residual` → `describe_declared_primitives` |
| 7 | `local_d2d` | T1 | `TensorCopy(direction="device_to_device")` | 由 `describe_copy` 查 `context.attributes["cache_regime"]`，或仅在可证冷缓存路径显式发射 `cache_regime="cold"` | `payload_bytes`（单份载荷；有效 2x 流量由 Phase 2 统一） | **诚实红线**：无法证明冷缓存的零星 D2D 拷贝绝不伪标 `"cold"` → `describe_copy` / `config_residual` |
| 8 | `hccl_allreduce` | T2 | `communications.py`（`GroupCoordinator.all_reduce` / `dist.all_reduce`） | `local_implementation.backend="hccl"`，`operation="all_reduce"`；动态：`hardware`, `topology_link`, `group_size`, `dtype` | `rank_input_bytes`（C++ 自动推导） | 拓扑未声明诚实落 `config_residual` → `describe_communication` |
| 9 | `hccl_allgather` | T2 | `communications.py`（`all_gather` + **修复** `buffer_exchange` 的 `all_gather_into_tensor` 补齐 `backend="hccl"`） | `local_implementation.backend="hccl"`；C++ `canonical_operation` 归一化 `all_gather_into_tensor→all_gather` | `input_shard_bytes`（C++ 自动推导） | 修复 `buffer_exchange` 漏绑后端与操作名失配双缺陷 → `describe_communication` |
| 10 | `hccl_reducescatter` | T2 | `communications.py`（**修复** `buffer_exchange` 的 `reduce_scatter_tensor` 补齐 `backend="hccl"`） | `local_implementation.backend="hccl"`；C++ `canonical_operation` 归一化 `reduce_scatter_tensor→reduce_scatter` | `output_shard_bytes = rank_input_bytes / group_size`（C++ 自动推导） | 同上 → `describe_communication` |
| 11 | `p2p_transfer` | T2 | `pipeline.py`（合入原 `tensor_transfers.py` 的 `isend`/`irecv`） | `operation="transfer"` + **补齐** `local_implementation={"backend": "p2p"}`；动态：`hardware`, `link_class`, `dtype` | `payload_bytes`（C++ 从输入或输出端口自动推导） | 显式 `backend="p2p"` 同时覆盖 send/receive → `describe_communication` |
| 12 | `ep_alltoall` | T2 | `communications.py`（HCCL `all_to_all_single` vs `DeepEPDispatcher`） | HCCL `all_to_all_single` 绑 `backend="hccl_a2a"`（C++ 归一化 `all_to_all_single→all_to_all`）；`DeepEPDispatcher` 显式绑 `backend="deepep"` | `remote_total_rows`, `peak_remote_send_rows`, `peak_remote_recv_rows`, 诊断 `local_rows`（C++ 排除自环） | **严禁**把 DeepEP 融合 `dispatch`/`combine` 伪标为 `hccl_a2a`，诚实留缺口 / `config_residual` → `describe_communication` |
| 13 | `host_transfer` | T2 | `TensorCopy(direction∈{"host_to_device","device_to_host"})` | 仅当 `direction`, `memory_kind`（`is_pinned()`）, `sync_mode`（`non_blocking`）, `timing_basis`, `numa_locality`（pinned 标 `"unknown_pinned"`；pageable 仅可证时标 `same_numa`/`cross_numa`）全可证时显式发射 | `payload_bytes` | **诚实红线**：不可证 NUMA 驻留的普通 pageable 传输绝不伪标 `same_numa`，留给 `describe_copy` / `config_residual` |
| 14 | `paged_attention` | T3 | 底层 Attention 核叶边界（`flash_attn_with_kvcache`→`"fa3"`, `_npu_paged_attention`/`_npu_flash_attention_qlens`→`"cann"`, `npu_fused_infer_attention_score[_v2]`→`"fia"`） | `backend`, `phase`（`"decode"`/`"extend"`）, `page_size`, `head_geometry=f"{hq}:{hkv}:{d}"`, `timing_basis`（`fa3→"fa3_api_envelope"` 否则 `"device_event"`）；动态：`hardware`, `config_id`, **`distribution_regime`**（C++ 实时判定） | **Decode**：`kv_bytes=["mul", 2*B*hkv*d, ["add", "batch.context_tokens", "batch.query_tokens"]]`, `members="batch.members"`, `max_context_kv_heads=["mul", hkv, ["add", "batch.max_context_tokens", 1]]`<br>**Extend**：`kv_bytes` 同上, `members="batch.members"`, `causal_head_pairs=["mul", hq, "batch.attention_pairs"]`, `query_heads=["mul", hq, "batch.query_tokens"]` | `"mixed"`、MLA、Cross-Attention、Alibi、Native SDPA 不强挂，诚实落 `config_residual` → `describe_declared_primitives` |
| 15 | `moe_grouped_gemm` | T3 | `experts.py`（`FusedMoE.run_moe_core`，仅限 `UnquantizedFusedMoEMethod`） | `weight_layout`（`format==29→"FRACTAL_NZ"` else `"ND"`）, `expert_shape=f"{list(w13.shape[1:])}/{list(w2.shape[1:])}"`；动态：`hardware`, `config_id`, **`distribution_regime`**（C++ 实时判定） | `active_experts="expert_active_count"`, `local_routes="expert_received_tokens"`, `max_expert_load="expert_max_load"`（由 `shared/layouts.py::ExpertBatch` 在观察与仿真侧对称绑定） | 量化 MoE 诚实落 `config_residual` → `describe_declared_primitives` |
| 16 | `embedding` | T3 | `VocabParallelEmbedding.forward`（不含 `ParallelLMHead`；TP=1 单叶，TP>1 为 `embedding.local` 兄弟叶） | `tp_path`（`"tp1"`/`"tp_local"`）, `shard_position`（`"first"`/`"middle"`/`"last"`）；动态：`hardware`, `config_id` | `output_bytes=["mul", B*H, "model_tokens"]`<br>`row_bytes=["mul", B*H, ["min", "model_tokens", vocab_shard_size]]`（零同步符号上界；微探针记录精确 `unique_rows * B * H`） | 绝不插 `torch.unique` 触发 D2H 同步；中段 shard 诚实标 `"middle"` → `describe_declared_primitives` |
| 17 | `host_interval` | T3 | C++ 原生接管全部 `WorkKind::Host` 区间 | 无需发射 `primitives`，由 C++ `WorkCosts::interval` 自动路由 | 动态宿主小基组 | 保持既有契约不变 |
| 18 | `config_residual` | T3 | 未标注设备胶水算子（`Sampler`、`TopK`、`view`/`reshape`、mask、`cos`/`sin` 索引、量化/MLA 未覆盖核） | 不发射 `primitives`，由 C++ `WorkCosts::interval` 诚实接管 | 局部作用域特征 | 宁可诚实留 `config_residual` / `CostGap`，绝不误归物理原语 |

### 1.4 观测模式强类型收口与 `--performance-timing` 零重型回调不变量

将分散的布尔组合收口为单一 `ObservationMode(StrEnum)`（`STRUCTURAL`、`RESOURCE_TRACE`、`PERFORMANCE_TIMING`、`LATENCY_ONLY`、`HOST_TIMING`），由 `plugin.py` 与 `native_session.py` 使用 `match` + `assert_never` 穷举装配：

- `PERFORMANCE_TIMING`（`--performance-timing`）：NPU-only Level0、`enable_structure(0)`，仅安装 `NativeTiming` + `AscendLightweightProfile` + 私有内聚在 `timing.py` 中的 `BatchTiming` + `RequestTiming` + `AscendSpecializations`；**绝对不实例化 `SGLangObservation`，`model.py`/`experts.py` 不安装任何算子或原语 hook**。
- `LATENCY_ONLY`（`--latency-only`）：空 `LD_PRELOAD`，仅 `RequestTiming` + `AscendSpecializations`。
- 彻底删除独立外部 CLI 模式 `--batch-timing` 与 `--attention` / `--attention-sites`。

### 1.5 统一 v2 原语微探针与不等长 `paged_attention` 根治

1. **`observation/primitive_probes.py`（取代 `model_samples.py`）**：
   - 通过 `entry.py capture --primitive-probe` 驱动，复用 Phase 1/2 已验证的 **512 MiB 冷 L2 驱逐 + `queued_single_v2` 队列事件计时协议**，直接输出符合 `src/shared/performance_catalog.json` v2 契约的 `primitive-samples.json`（`schema_version: 2`, `records: [{primitive, partition, features, observations_ns, split, provenance}]`），可直接喂给 `prologue cost fit --primitive-samples`。
   - **根治 `LocalAttention` 不等长缺陷**：引入冻结契约 `AttentionMember(context_tokens: int, query_tokens: int)` 与 `PagedAttentionProbePoint(members: tuple[AttentionMember, ...], phase, backend, page_size, head_geometry)`，直接接收任意 `B >= 1` 均一或偏斜/不等长成员列表（覆盖 `decode` 与 `extend`、`fa3`/`cann`/`fia`），自动判定 `distribution_regime`（`"uniform"` vs `"skew"`）并精确计算 `kv_bytes`、`max_context_kv_heads`、`causal_head_pairs`、`query_heads`。
   - 覆盖单卡 Tier 1（`dense_gemm`, `rmsnorm`, `add_rmsnorm`, `swiglu`, `rope`, `kv_cache_write`, `local_d2d`）、单卡 Tier 3（`paged_attention`, `moe_grouped_gemm`, `embedding` 含精确 `unique_rows`）与真实多卡 Tier 2（`hccl_allreduce`, `hccl_allgather`, `hccl_reducescatter`, `p2p_transfer`, `ep_alltoall`, `host_transfer`）。
2. **`acquisition/primitive_recipes.py`（取代 `recipes/attention.py` + `LocalEmbedding`）**：
   - 实现既有 `LocalRule` / `EvidenceRule` 协议，供 `SGLangLaunch.local_acquisition` 挂载并支持独立原语标定网格规划；
   - 遇到任意不等长 `paged_attention` 或其余物理原语缺口时构造规范 `PrimitiveProbePlan`；遇到单卡 `--local-shards` 且需物理多卡 Tier 2 通信实测时，通过 `check_local_placement` 显式抛出 `EvidenceGap("missing_physical_peers", ...)`。
3. **`acquisition/local_recipes.py` + `observation/local_runners.py`**：
   - 保留并瘦身面向 `host_interval`、PD receiver 预构建表与不可拆解 `config_residual` 的本地切分配方：**明确保留 `LocalPrebuilt` / `LocalPrebuiltHost`（原位于 `recipes/models.py`）**、`LocalWorkerBinding`、`LocalSchedulerBatch`、`LocalHostWork`、`LocalDeviceWork`、`LocalPeerWork` 与 `PairedHostService`，与 `local_runners.py`（合并 `scheduler_samples.py` + `receiver_samples.py`）完整配对。

### 1.6 `--local-shards` 单卡模拟能力的保留、精简与诚实降级契约

- **完整保留主路径**：`observation/staging.py`（`LayerWeights`, `ShardWeights`, `StagedWork`, `ShardTransport`, `run_staged_scheduler`，完整对接 `libprologue_ascend_weights.so` 与 `libprologue_gloo.so` + `fcntl.flock` + `deep_ep.Buffer.__init__` 垫片）、`entry.py capture --local-shards`、`window.py`（`NativeProfiles.windows` / `ProfileWindow(replay=True)`）、`native_session.py`、`acquisition/contracts.py`（`SGLangPlacement.local_shards`、`LocalCut.workers`、`check_local_placement`）。
- **结构模板兼容性**：`--local-shards` 结构捕获全程支持 18 原语符号发射与多 rank 重放；`spans.py::local_peer_services` + `commands.py:358-366` 已对 Gloo 模拟通信强制置 `time_ns = None`（零污染拟合），同时保持逻辑集体通信后端元数据，使单卡编译的模板可直接用于多卡共享成本仿真。
- **显式硬件边界**：`SGLangPlacement.worker_options()` 继续在启动前拒绝 `--local-shards` 组合 `--latency-only` / `--performance-timing`；单卡遇多卡物理 Tier 2 采集需求时显式返回 `EvidenceGap("missing_physical_peers", ...)`。

### 1.7 `docker/images/sglang/` 打包与镜像隔离

1. **`docker/images/sglang/Dockerfile`**：
   - 新增 `COPY src/shared/performance_catalog.json ./share/prologue/performance_catalog.json`；
   - 合并整理 `platforms/ascend/{__init__,spec,trace_store,clock,placement}.py` 分散的 `COPY` 行；
   - 保持 `libprologue_ascend_{observer,weights}.so`、`libprologue_gloo.so`、`ASCEND_USE_FA=true ASCEND_USE_FIA=false` 及 `install_sglang.sh` 不动；确保零拷贝 `prologue/host/`。
2. **`docker/images/sglang/pyproject.toml`**：
   - 新增 `[tool.setuptools.data-files]`：`"share/prologue" = ["share/prologue/performance_catalog.json"]`，与根 `pyproject.toml` 同构，安装至 `<sys.prefix>/share/prologue/performance_catalog.json`。

---

## §2 支柱二：高门槛删减清单（彻底零历史兼容、零双轨）

| 删减项 | 精确路径 / 符号 | 基线规模 | 删减依据与替代去向 |
| :--- | :--- | :---: | :--- |
| **废弃 CLI 模式与选项** | `observation/entry.py`: `--attention`、`sampling-cuts`；`host/cli/commands/capture.py`: `--attention-sites`、`--batch-timing`；`acquisition/bindings.py` / `observation/{native_session,plugin}.py`: `attention_sites`、`batch_timing`；`verification/autonomous.py`: L149/151 死键 | ~100 LOC | 被原生 18 原语发射 + `primitive_probes.py` 与 `PERFORMANCE_TIMING` 内部 `BatchTiming` 彻底取代 |
| **旧单点模型探针** | `observation/model_samples.py`（`DecodeAttentionObservation`, `AttentionRunner`, `EmbeddingRunner`） | 569 LOC | 替换为 v2 统一 `observation/primitive_probes.py` |
| **浅碎子目录 `observation/probes/`** | `probes/{__init__,batch_timing,model,paired_host,scheduler}.py`（5 文件） | 246 LOC | 11–91 行薄壳全部压平至 `entry.py`、`timing.py`、`local_runners.py` |
| **薄转发 `observation/layout.py`** | `observation/layout.py`（`observed_graph`, `serving_facts`, `publish_cuts`） | 34 LOC | 删 `publish_cuts`；剩余 15 行 `observed_graph`/`serving_facts` 内聚入 `entry.py` |
| **旧 Attention 与 Embedding 配方** | `acquisition/recipes/attention.py`（`LocalAttention` 255 LOC）+ `acquisition/recipes/models.py::LocalEmbedding`（101 LOC）+ `acquisition/sampling.py` 中 `SourceRuleWindow` / `self.attention` / `sampling_sources` / `local_windows`（~120 LOC） | ~476 LOC | 根治 `members >= 3` 不等长缺陷；替换为 `acquisition/primitive_recipes.py`（注意保留 `recipes/models.py` 中 `LocalPrebuilt`/`LocalPrebuiltHost` 并迁入 `local_recipes.py`） |
| **浅碎子目录 `acquisition/recipes/`** | `recipes/{__init__,attention,models,paired_host,scheduler,services}.py`（6 文件） | 1,214 LOC | 删旧配方后压平重构为 `acquisition/primitive_recipes.py` + `acquisition/local_recipes.py` |
| **死工具与薄转发壳** | `acquisition/endpoints.py`（44 LOC：`copy_sizes` 已 0 调用，`outside_edges` 仅旧 `LocalAttention` 用）+ `acquisition/reference.py`（23 LOC：薄别名转发） | 67 LOC | 零信息量死代码与薄壳；直接引用目标符号 |
| **跨闭包历史死代码** | `sglang/shared/lowering.py::AttentionCatalog`（51 LOC）+ `platforms/ascend/analysis/commands.py::ScopedTasks` 整类（142 LOC，仅迁出 9 行 `scoped_profile` 至 `runtime/profiling.py`）+ `host/acquisition/{adapters,production}.py` 中 `sampling_input`/`sampling_cuts`（~38 LOC） | ~231 LOC | 全仓已 grep 确认零其他调用方，一次性清净 |
| **全闭包 `from __future__` 与 `type() is`** | `observation/` 14 处 `from __future__ import annotations` + 全闭包 7 处 `type(...) is` | — | Python 3.11 原生泛型与强类型 `match` 全面取代 |

---

## §3 支柱三：去防御瘦身与同仓信任边界

### 3.1 坚决裁撤（同仓兄弟猜忌）vs 严守不松（真外部边界）

- **坚决裁撤（预计裁减 ~125+ 处内部 `raise` 与 ~24+ 处冗余 `isinstance`）**：
  1. `observation/kv_scopes.py`（合并原 `kv_evidence.py`，基线 16+2=18 `raise` → 目标 **2–3 `raise`**）：`NativeKvScopes` 与 `NativeKvFacts` 合并为同一模块所有者后，彻底移除消费侧对同仓 `native_kv_chunk`、`source_pages`、`room`、`row_bytes`、重复 session、块覆盖的逐项二次盘查。
  2. `acquisition/evidence.py`（合并原 `readback.py`，基线 10+13=23 `raise` → 目标 **4–6 `raise`**）：移除 `BatchReadback` / `WorkerCapture` 对同仓刚产出的 `boundary`/`facts`/`graph`/`WorkCatalog` JSON 字段的逐层防御性抛错。
  3. `acquisition/local_recipes.py`（合并原 `recipes/{models(Prebuilt),scheduler,services,paired_host}.py`，基线 42+ `raise` + 4 `type() is` → 目标 **10–14 `raise` + 0 `type() is`**）：用冻结 `@dataclass` 域契约取代 `type(x) is not int`、重复字段复查与 `AttentionCatalog.from_catalog` 死分支。
  4. `acquisition/{contracts,host_samples,target}.py`（基线 30 `raise` → 目标 **10–14 `raise`**）：入口一次解析为不可变类型，移除下游内部对象二次检查。
  5. `observation/{native_session,local_runners,model,worker_layout,call_ports,experts}.py`：`isinstance(` 仅保留用于 PyTorch/SGLang 第三方动态对象边界（如 `torch.Tensor`、`nn.Module` 子类），清零对自有 `dict`/`tuple`/`int` 的类型探针；**同步消除 `scheduler_samples.py:34-43` 的模块导入期 `resolve()` 副作用**。
- **严守不松（Never Cut）**：
  1. **OS / NPU 硬件 / 子进程 / 网络 / 文件锁边界**：`NativeRendezvous` 端口握手、子进程异常退出与 `SIGKILL` 清理、`activate_device()` 可见设备数校验、`LD_PRELOAD` 校验、`EngineSubmissions.check_responses()`、HTTP/超时/取消、`fcntl.flock`、权重桥与 NPU OOM/驱动状态检查；
  2. **外部 CLI / 部署输入边界**：`entry.py`、`SGLangPlacement`（含拒绝 `--local-shards` + `--latency-only`/`--performance-timing`）；
  3. **诚实领域结果**：`EvidenceGap`（`missing_physical_peers`、`capture_failed`、`unsupported_backend` 等），绝不混用为 `RuntimeError`。

### 3.2 分域校准目标

| 子域 | 基线文件 / LOC | 目标文件 / LOC | 基线 `raise` | 目标 `raise` | 基线 `isinstance` / `type is` | 目标 `isinstance` / `type is` |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `observation/` | 28 / 6,905 | **19 / ~3,900–4,600** | 90 | **≤ 42** | 38 / 2 | **≤ 15 / 0** |
| `acquisition/` | 17 / 3,109 | **10 / ~1,900–2,200** | 111 | **≤ 36** | 4 / 5 | **≤ 3 / 0** |
| **合计** | **45 / 10,014** | **29 / ~5,800–6,800** | **201** | **≤ 78** | **42 / 7** | **≤ 18 / 0** |

---

## §4 支柱四：深度扁平化架构、Python 3.11 规范与上帝函数拆解

### 4.1 扁平深模块目录树（45 → 29 `.py` 文件，0 子目录）

```text
src/python/prologue/integrations/frameworks/sglang/
├── observation/                     # 28 files (1 subdir) -> 19 flat files (0 subdirs)
│   ├── __init__.py                  # 包标记（零导入副作用）
│   ├── entry.py                     # 统一 worker CLI (capture / interpret / export)；吸收 layout.py 与 probes/*；新增 --primitive-probe；零顶层 torch
│   ├── plugin.py                    # ObservationMode(StrEnum) + match 分发；严守 PERFORMANCE_TIMING 零重型回调；零顶层 torch
│   ├── native_session.py            # 拆解 78 行 run()；保留 local_shards；删 attention_sites/batch_timing；零顶层 torch
│   ├── window.py                    # ObservationWindow / NativeProfiles / EngineSubmissions / LocalProbe；零顶层 torch
│   ├── primitives.py                # [NEW] 纯逻辑零 torch：基于 common/catalog.py 的 18 原语符号构造与 Phase 2 字节公式
│   ├── model.py                     # [REWRITE] STRUCTURAL 模式叶原语 hooks (dense_gemm/rmsnorm/add_rmsnorm/swiglu/rope/kv_write/paged_attn/embedding)
│   ├── worker_layout.py             # 拆解 73 行 ModuleStructure.read()；0 type() is；零顶层 torch
│   ├── call_ports.py                # 调用端口、张量符号 shape_rule、primitives 透传与 close_pre_collective_leaf()
│   ├── communications.py            # HCCL/EP 通信 hooks（修 buffer_exchange hccl、区分 hccl_a2a vs deepep、触发 close_pre_collective_leaf）
│   ├── pipeline.py                  # [MERGE] 合并 tensor_transfers.py：统一 PP stage 与 isend/irecv (p2p_transfer, backend="p2p")
│   ├── experts.py                   # FusedMoE.run_moe_core (moe_grouped_gemm) + NativeExpertRoutes + NativeContent
│   ├── kv_scopes.py                 # [MERGE] 合并 kv_evidence.py：PD KV 作用域 + NativeKvFacts（零顶层 torch，拆解 66 行 accesses()，清 16 处兄弟防御）
│   ├── serving.py                   # ServingCuts / FlowScopes / ReceiverTableCopies
│   ├── observers.py                 # [MERGE] 合并 resource_history.py：统一 SGLangObservation 与 NativeResourceHistory
│   ├── timing.py                    # [RENAME+MERGE] 原 host_timing.py + 私有 BatchTiming（仅限 PERFORMANCE_TIMING 内部使用）
│   ├── staging.py                   # [PRESERVE+MODERNIZE] --local-shards 单卡模拟核心（权重卸载桥 + flock + Gloo + DeepEP 垫片）
│   ├── primitive_probes.py          # [NEW] 取代 model_samples.py：v2 18 原语微探针 + 512 MiB 冷 L2 + 任意不等长 paged_attention
│   └── local_runners.py             # [NEW] 合并 scheduler_samples.py + receiver_samples.py + probes/scheduler.py（拆解 85 行 worker()，消导入期 resolve）
│
└── acquisition/                     # 17 files (1 subdir) -> 10 flat files (0 subdirs，全目录零 torch)
    ├── __init__.py                  # 包标记
    ├── bindings.py                  # HostAdapter + SGLangLaunch（删 sampling_input/sampling_cuts/attention_sites/batch_timing）
    ├── contracts.py                 # StrEnum + @dataclass(frozen=True, slots=True)：ObservationMode/AttentionMember/PrimitiveProbePlan；保留 local_shards 与 check_local_placement
    ├── target.py                    # SGLangTask（保持 verification/autonomous.py 导入路径不变）
    ├── evidence.py                  # [MERGE] 合并 readback.py（删 reference.py），清 20+ 处同仓回读防御
    ├── host_calls.py                # 宿主请求/服务调用采样，保留真实 HTTP/进程边界守卫
    ├── host_samples.py              # 拆解 134 行 god 函数 measure()
    ├── sampling.py                  # 仅留 HostWindow / SGLangSampling / BatchHostReuse（彻底砍掉 SourceRuleWindow / LocalAttention）
    ├── primitive_recipes.py         # [NEW] 取代 recipes/attention.py + LocalEmbedding：v2 18 原语采集配方 + 任意不等长 attention + local-shards 显式 EvidenceGap
    └── local_recipes.py             # [NEW] 合并 recipes/{models(LocalPrebuilt,LocalPrebuiltHost),scheduler,services,paired_host}.py（删 recipes/ 与 endpoints.py）
```

> **离线导入硬隔离**：`observation/{entry,plugin,native_session,window,primitives,worker_layout,kv_scopes}.py` 与 `acquisition/*.py` **严禁任何顶层 `import torch` / `torch_npu` 及导入期 `resolve()`**；`observation/` 全目录 **严禁任何 `prologue.host` 导入**。

### 4.2 六大上帝函数强制拆解计划（每函数目标 ≤ 55 LOC）

1. `acquisition/host_samples.py::HostCostSamples.measure()`（134 LOC）→ `_load_inputs()` + `_align_host_intervals()` + `_attach_external_work()` + `_assemble_samples()`；
2. `observation/local_runners.py`（原 `scheduler_samples.py::worker()`, 85 LOC）→ `_init_runtime()` + `_build_batch()` + `_record_window()` + `_write_record()`；
3. `observation/native_session.py::NativeServingInstance.run()`（78 LOC）→ `_prepare_session()` + `_run_passes()` + `_publish_result()`；
4. `observation/worker_layout.py::ModuleStructure.read()`（73 LOC）→ `_module_fields()` + `_module_tensors()` + `read()`；
5. `observation/kv_scopes.py`（原 `kv_evidence.py::accesses()`, 66 LOC）→ `_normalize_page_positions()` + `_merge_kv_intervals()` + `accesses()`；
6. `observation/plugin.py::install()`（64 LOC）→ `match mode:` 分发至 `_install_latency_or_timing()` / `_install_structural()`。
- 新增 `observation/model.py` 按原语家族拆为 `_install_linear_hooks()`、`_install_norm_and_activation_hooks()`、`_install_rope_hooks()`、`_install_attention_hooks()`、`_install_embedding_hooks()`，杜绝巨型闭包。

### 4.3 Python 3.11 语法红线与视觉排版

- **必须使用**：内置泛型（`list[T]`、`dict[K, V]`）、`X | Y`、`enum.StrEnum`、`@dataclass(frozen=True, slots=True)`、`match`/`case` + `assert_never`、`typing.TypeAlias`、`typing.Self`、`pathlib.Path`（显式 `encoding="utf-8"`）。
- **严禁使用（Python 3.12+ 专属）**：PEP 695 `type X = ...` / `def f[T](...)`、`@typing.override`、PEP 701 嵌套同引号或含反斜杠的 f-string、`itertools.batched`、`Path.walk`，以及任何 `from __future__ import annotations`。
- **类型注解与呼吸感**：所有模块级与类内函数/方法 100% 补齐精准类型注解（`Any` 仅限第三方 SGLang/PyTorch 动态对象边界）；导入/类型/逻辑段落/返回前保留恰当空行，杜绝 >25 行无空行代码墙；仅写解释“物理/因果约束原因”的单行注释。

---

## §5 100% 全量文件级处置清单与跨闭包接缝注册表

### 表 5A：`observation/`（28 旧文件 → 19 目标文件，100% 覆盖）

| # | 基线文件 | LOC | 基线 (`raise`/`isins`/`type is`/`fut`) | 处置 | 目标文件与核心改动 |
| :-: | :--- | :-: | :---: | :--- | :--- |
| 1 | `__init__.py` | 1 | 0/0/0/0 | `KEEP` | `__init__.py` |
| 2 | `call_ports.py` | 285 | 1/6/0/1 | `KEEP+EXTEND` | 支持 `primitives` 挂接与 `close_pre_collective_leaf()`；提供 `symbolic_dim`；去 `future` 与冗余 `isinstance` |
| 3 | `communications.py` | 472 | 5/0/0/1 | `KEEP+FIX` | 修 `buffer_exchange` 补 `backend="hccl"`；区隔 `hccl_a2a` vs `deepep`；进入 collective 前调用 `close_pre_collective_leaf()`；去 `future` |
| 4 | `entry.py` | 95 | 0/0/0/0 | `REWRITE` | 吸收 `layout.py`（`observed_graph`/`serving_facts`）与 `probes/*`；删 `--attention`/`sampling-cuts`；增 `--primitive-probe`；留 `--local-shards` |
| 5 | `experts.py` | 253 | 6/2/0/1 | `KEEP+EXTEND` | `FusedMoE.run_moe_core` 对未量化 MoE 发射 `moe_grouped_gemm`；对接 `ExpertBatch` 新符号参数；去 `future` 与多余 `raise` |
| 6 | `host_timing.py` | 511 | 1/3/0/1 | `RENAME+MERGE` | 重命名为 `timing.py`，内聚私有 `BatchTiming` 专供 `PERFORMANCE_TIMING`；去 `future` |
| 7 | `kv_evidence.py` | 267 | 16/0/0/1 | **`MERGE -> kv_scopes.py`** | 合并入 `kv_scopes.py`；砍 16 处同级 `raise` 至 2–3 处，拆解 66 行 `accesses()`，去 `future` |
| 8 | `kv_scopes.py` | 368 | 2/1/0/0 | `MERGE+MODERNIZE` | 吸收 `kv_evidence.py`；保持零顶层 `torch`；为可证 H2D/D2H/D2D 拷贝透传 `memory_kind`/`sync_mode` |
| 9 | `layout.py` | 34 | 0/0/0/1 | **`DELETE`** | 删 `publish_cuts`；剩余 15 行 `observed_graph`/`serving_facts` 并入 `entry.py` |
| 10 | `model.py` | 226 | 3/8/0/1 | `REWRITE` | 结构模式 18 原语核心 hook 层（`dense_gemm`/`rmsnorm`/`add_rmsnorm`/`swiglu`/`rope`/`kv_cache_write`/`paged_attention`/`embedding`）；仅 `STRUCTURAL`/`RESOURCE_TRACE` 安装 |
| 11 | `model_samples.py` | 569 | 11/0/1/0 | **`DELETE -> primitive_probes.py`** | 彻底删除旧 `DecodeAttentionObservation`/`AttentionRunner`/`EmbeddingRunner` |
| 12 | `native_session.py` | 540 | 12/0/0/1 | `KEEP+DECOMPOSE` | 改用 `ObservationMode`；删 `attention_sites`/`batch_timing`；保留 `local_shards`；拆解 78 行 `run()`；去 `future` |
| 13 | `observers.py` | 279 | 1/0/0/1 | `MERGE+MODERNIZE` | 吸收 `resource_history.py`；去 `future` |
| 14 | `pipeline.py` | 145 | 0/0/0/1 | `MERGE+FIX` | 吸收 `tensor_transfers.py`；为 `NativeTransfers.submit` 补齐 `local_implementation={"backend": "p2p"}`；去 `future` |
| 15 | `plugin.py` | 83 | 1/0/0/0 | `REWRITE` | `ObservationMode` + `match` 分发；拆解 64 行 `install()`；保证 `PERFORMANCE_TIMING` 零重型回调；留 `local_shards` |
| 16 | `probes/__init__.py` | 39 | 0/0/0/0 | **`DELETE`** | 随 `probes/` 目录删除，折叠入 `entry.py` |
| 17 | `probes/batch_timing.py` | 81 | 0/0/0/0 | **`DELETE`** | 删独立 CLI 模式；私有 `BatchTiming` 并入 `timing.py` |
| 18 | `probes/model.py` | 24 | 0/0/0/0 | **`DELETE`** | 随旧 `model_samples.py` 删除 |
| 19 | `probes/paired_host.py` | 11 | 0/0/0/0 | **`DELETE`** | 折叠入 `entry.py` / `local_runners.py` |
| 20 | `probes/scheduler.py` | 91 | 1/0/0/0 | **`MERGE -> local_runners.py`** | `WorkerProbes` 与本地 cut 入口并入 `local_runners.py` |
| 21 | `receiver_samples.py` | 229 | 3/0/0/0 | **`MERGE -> local_runners.py`** | 并入 `local_runners.py`，改用 `runtime/profiling.py::scoped_profile` |
| 22 | `resource_history.py` | 277 | 1/3/0/1 | **`MERGE -> observers.py`** | 并入 `observers.py`，去 `future` 与冗余 `isinstance` |
| 23 | `scheduler_samples.py` | 545 | 11/1/0/0 | **`MERGE -> local_runners.py`** | 并入 `local_runners.py`，拆解 85 行 `worker()`，消导入期 `resolve()`，改用 `scoped_profile` |
| 24 | `serving.py` | 366 | 5/3/0/0 | `KEEP+MODERNIZE` | 保持调度/批次/页表观测，规范化强类型与空行，清理内部 `raise` |
| 25 | `staging.py` | 301 | 2/2/0/0 | `KEEP+MODERNIZE` | **显式保留 `--local-shards` 单卡模拟核心**（权重卸载桥 + flock + Gloo + DeepEP 垫片），强类型现代化 |
| 26 | `tensor_transfers.py` | 139 | 2/0/0/1 | **`MERGE -> pipeline.py`** | 并入 `pipeline.py`，去 `future` |
| 27 | `window.py` | 379 | 6/0/0/1 | `KEEP+MODERNIZE` | 保留 `ProfileWindow(replay=True)` 对 `--local-shards` 支持；改用 `entry.py::observed_graph`；去 `future` |
| 28 | `worker_layout.py` | 295 | 0/9/1/1 | `KEEP+DECOMPOSE` | 拆解 73 行 `ModuleStructure.read()`；清零 `type() is`、`future` 与冗余 `isinstance`；保持零顶层 `torch` |
| **NEW** | `primitives.py` | ~320 | — | **`CREATE`** | 纯无 `torch`：经 `common/catalog.py` 构造 18 原语符号 `Expression` 与 Phase 2 精确字节公式 |
| **NEW** | `primitive_probes.py` | ~420 | — | **`CREATE`** | 取代 `model_samples.py`：v2 18 原语微探针 + 512 MiB 冷 L2 + 任意不等长 `paged_attention` + 输出 `primitive-samples.json` |
| **NEW** | `local_runners.py` | ~480 | — | **`CREATE`** | 合并 `scheduler_samples` + `receiver_samples` + `probes/scheduler` |

### 表 5B：`acquisition/`（17 旧文件 → 10 目标文件，100% 覆盖）

| # | 基线文件 | LOC | 基线 (`raise`/`isins`/`type is`/`fut`) | 处置 | 目标文件与核心改动 |
| :-: | :--- | :-: | :---: | :--- | :--- |
| 29 | `__init__.py` | 1 | 0/0/0/0 | `KEEP` | `__init__.py` |
| 30 | `bindings.py` | 116 | 3/3/0/0 | `KEEP+SLIM` | 删 `sampling_input`/`sampling_cuts`/`attention_sites`/`batch_timing`；挂载 `primitive_recipes` 与 `local_recipes` |
| 31 | `contracts.py` | 245 | 12/0/0/0 | `KEEP+MODERNIZE` | 冻结 `@dataclass(frozen=True, slots=True)` + `StrEnum`（`ObservationMode`, `AttentionMember`, `PrimitiveProbePlan`）；**保留 `SGLangPlacement.local_shards`、`worker_options` 与 `check_local_placement`** |
| 32 | `endpoints.py` | 44 | 0/1/1/0 | **`DELETE`** | 死模块（`copy_sizes` 0 调用，`outside_edges` 随 `LocalAttention` 删除） |
| 33 | `evidence.py` | 239 | 10/0/0/0 | `MERGE+SLIM` | 吸收 `readback.py`；保留 `EvidenceGap` 与外部边界校验，裁撤 20+ 处同仓回读防御 |
| 34 | `host_calls.py` | 344 | 5/0/0/0 | `KEEP+MODERNIZE` | 强类型注解与分段空行，保留真实 HTTP/子进程边界守卫 |
| 35 | `host_samples.py` | 346 | 12/0/0/0 | `KEEP+DECOMPOSE` | 强制拆解 134 行 `measure()` 为 4 个内聚阶段函数；裁撤兄弟防御 `raise` |
| 36 | `readback.py` | 174 | 13/0/0/0 | **`MERGE -> evidence.py`** | 并入 `evidence.py`，直用 `SourceLayout` 消除 `reference.py` |
| 37 | `reference.py` | 23 | 0/0/0/0 | **`DELETE`** | 薄转发壳，彻底删除 |
| 38 | `sampling.py` | 252 | 3/0/0/0 | `KEEP+SLIM` | 删 `SourceRuleWindow`/`self.attention`/`runner_input`/`sampling_sources`/`local_windows`；保留 `HostWindow`/`SGLangSampling`/`BatchHostReuse` |
| 39 | `target.py` | 111 | 6/0/0/0 | `KEEP+MODERNIZE` | 保留 `SGLangTask` 路径兼容 `verification/autonomous.py`，清理同仓断言 |
| 40 | `recipes/__init__.py` | 1 | 0/0/0/0 | **`DELETE`** | 随 `recipes/` 子目录删除 |
| 41 | `recipes/attention.py` | 255 | 5/0/1/0 | **`DELETE -> primitive_recipes.py`** | 彻底删除有不等长缺陷的 `LocalAttention` |
| 42 | `recipes/models.py` | 294 | 14/0/3/0 | **`SPLIT -> DELETE + MERGE`** | 删除 `LocalEmbedding`（101 LOC）；**保留 `LocalPrebuilt` 与 `LocalPrebuiltHost` 并迁入 `local_recipes.py`** |
| 43 | `recipes/paired_host.py` | 57 | 0/0/0/0 | **`MERGE -> local_recipes.py`** | 并入 `local_recipes.py` |
| 44 | `recipes/scheduler.py` | 433 | 25/0/0/0 | **`MERGE -> local_recipes.py`** | 删 `AttentionCatalog.from_catalog`（L405–412）与 20+ 处内部防御，并入 `local_recipes.py` |
| 45 | `recipes/services.py` | 174 | 3/0/0/0 | **`MERGE -> local_recipes.py`** | 并入 `local_recipes.py` |
| **NEW** | `primitive_recipes.py` | ~240 | — | **`CREATE`** | v2 18 原语微探针规划与 `LocalRule` 集成（任意不等长 `paged_attention` + `--local-shards` 显式 `EvidenceGap`） |
| **NEW** | `local_recipes.py` | ~420 | — | **`CREATE`** | 合并 `LocalPrebuilt`、`LocalPrebuiltHost`、`LocalWorkerBinding`、`LocalSchedulerBatch`、`LocalHostWork`、`LocalDeviceWork`、`LocalPeerWork`、`PairedHostService` |

### 表 5C：`docker/images/sglang/`（3 文件 100% 覆盖）

| # | 文件 | LOC | 处置 | 核心改动 |
| :-: | :--- | :-: | :--- | :--- |
| 46 | `docker/images/sglang/Dockerfile` | 65 | `UPDATE` | 增 `COPY src/shared/performance_catalog.json ./share/prologue/performance_catalog.json`；整理 `platforms/ascend` 分散 `COPY` 行 |
| 47 | `docker/images/sglang/pyproject.toml` | 20 | `UPDATE` | 增 `[tool.setuptools.data-files]`：`"share/prologue" = ["share/prologue/performance_catalog.json"]` |
| 48 | `docker/images/sglang/install_sglang.sh` | 27 | `KEEP` | 保持 pinned SGLang + FA3 编译脚本不变 |

### 表 5D：显式注册的最小跨闭包接缝（共 11 处，严禁越界侵占 Phase 8 宿主机编排）

| # | 跨闭包文件 | 预计改动量 | 必要性与精确改动范围 |
| :-: | :--- | :-: | :--- |
| 1 | `src/python/prologue/common/catalog.py` + `host/performance/catalog.py` | +40 / -8 行 | 新增纯 stdlib 单一事实源加载器 `load_catalog_document()`（按 `src/shared/performance_catalog.json` → `share/prologue/performance_catalog.json` → `sys.prefix/share/prologue/performance_catalog.json` 查找）；`host/performance/catalog.py` 复用之（公开 API 不变），确保 `prologue-sglang` 零导入 `prologue.host` |
| 2 | `src/python/prologue/integrations/platforms/ascend/analysis/spans.py` | ~10 行 | `SpanDraft` 新增 `primitives: list[dict[str, Any]] | None = None` 并在 `document()` 非空序列化；`ObservedSpans.device_spans()` 仅将 `raw.get("primitives")` 附着于主设备 span（绝不复制到 `auxiliary_stream_spans`） |
| 3 | `src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py` | ~4 行 | `submissions()` L82 改为 `if span.kind == "collective" or span.primitives: release = ("closed", owner)`，防止叶原语多核提交被内部 `boundary` 撕裂导致 `projection.cpp:105` 丢弃 `primitives` |
| 4 | `src/python/prologue/integrations/platforms/ascend/analysis/commands.py` + `runtime/profiling.py` | -142 / +12 行 | 删除已死 `ScopedTasks` 整类，将其唯一存活的 9 行 `profile()` 迁入 `platforms/ascend/runtime/profiling.py` 为 `scoped_profile(root, rank)` |
| 5 | `src/engine/core/performance/work_features.cpp` + `tests.cpp` | +22 / +25 行 | ① `describe_declared_primitives` 内动态派生 `local["distribution_regime"]`（`PagedAttention` 按 `batch->admitted_members()` 的 `(context_tokens, new_tokens)` 一致性，`MoeGroupedGemm` 按 `expert_max_load * expert_active_count == expert_received_tokens`），并在 `local["phase"]` 归一化 `"prefill"→"extend"`；② `describe_communication` 内增 4 行 `canonical_operation()` 映射 `all_gather_into_tensor`/`reduce_scatter_tensor`/`all_to_all_single`；同步补单测 |
| 6 | `src/python/prologue/integrations/frameworks/sglang/abi/symbols.py` | ~18 行 | 补充 pinned SGLang NPU 算子符号（`linear_base`, `unquantized_linear_method`, `unquantized_fused_moe_method`, `rms_norm`, `silu_and_mul`, `rotary_embedding`, `split_qkv_rmsnorm_rope`, `flash_attn_with_kvcache`） |
| 7 | `src/python/prologue/integrations/frameworks/sglang/shared/lowering.py` | -52 行 | 删除 Phase 7A 交接的死类 `AttentionCatalog`（L309–359） |
| 8 | `src/python/prologue/integrations/frameworks/sglang/shared/layouts.py` | ~18 行 | `ExpertBatch.bind_batch()` 与 `scope()` 为 EP=1 和 EP>1 对称暴露 `expert_active_count`、`expert_received_tokens` 与 `expert_max_load`（同时服务 `observation` 与 `control/scheduler.py`） |
| 9 | `src/python/prologue/host/acquisition/{adapters,production}.py` | -38 行 | 删除 `ProductionAdapter` 与 `CaptureProduction` 中已废弃的 `sampling_input` / `sampling_cuts` 协议与步骤 |
| 10 | `src/python/prologue/host/cli/commands/capture.py` | -8 行 | 移除 `--attention-sites` 与 `--batch-timing` 标志及透传 |
| 11 | `src/python/prologue/verification/autonomous.py` + `tests_phase7b.py` | -2 / 新增单测 | 清理 `autonomous.py:149-151` 死键；新增 `tests_phase7b.py` 覆盖 18 原语、叶 span 闭合、不等长 attention、`--performance-timing` 隔离与 `--local-shards` 契约 |

---

## §6 有序实施切片（Slice S1–S6）

| 切片 | 目标内容 | 包含文件 | 出口检查 |
| :--- | :--- | :--- | :--- |
| **S1：单一事实源与跨闭包极薄底座** | 落地 `common/catalog.py`（`host/performance/catalog.py` 复用）、`observation/primitives.py`（纯无 `torch` 18 原语公式）、`spans.py` 透传、`queue_dependencies.py` 叶原语闭合、`commands.py`/`profiling.py` 清 `ScopedTasks`、`work_features.cpp` 极薄接缝、`abi/symbols.py`、`shared/layouts.py`、`shared/lowering.py` | 接缝 #1–#8 + `observation/primitives.py` | C++ `build/phase7b` 编译与 `ctest` 全绿；18 原语字节公式对照 Phase 1/2 误差 0 字节 |
| **S2：观察层 18 原语发射与核心压平** | 重写 `model.py`；升级 `call_ports.py`（`primitives` + `close_pre_collective_leaf`）、`communications.py`、`experts.py`；合并 `tensor_transfers→pipeline.py`、`kv_evidence→kv_scopes.py`、`resource_history→observers.py`；现代拆解 `worker_layout.py`、`serving.py` | `observation/{model,call_ports,communications,pipeline,experts,kv_scopes,observers,worker_layout,serving}.py`（删 3 合并源文件） | `ruff py311` 零告警；离线 mock 验证 18 原语叶发射与零嵌套、零 `torch` 离线导入泄漏 |
| **S3：双模隔离、入口、`--local-shards` 与本地 Runner 压平** | 重写 `plugin.py`、`native_session.py`（`ObservationMode` + 拆解 `run()`）、`entry.py`（吸收 `layout.py` 与 `probes/*`）；重命名合并 `host_timing+batch_timing→timing.py`；现代化保留 `staging.py` 与 `window.py`；合并 `scheduler_samples+receiver_samples+probes/scheduler→local_runners.py`；删 `probes/` 与 `layout.py` | `observation/{entry,plugin,native_session,window,timing,staging,local_runners}.py`（删 9 旧文件） | `entry.py --help` 干净无废弃项；`--performance-timing` 零模型 hook 单测通过；`--local-shards` 契约单测通过 |
| **S4：v2 原语微探针与 `acquisition/` 深度扁平化** | 实现 `observation/primitive_probes.py`（删 `model_samples.py`）；实现 `acquisition/primitive_recipes.py` 与 `acquisition/local_recipes.py`（删 `recipes/` 与 `endpoints.py`）；合并 `readback→evidence.py`（删 `reference.py`）；重构 `bindings`/`contracts`/`sampling`/`target`/`host_calls` 并拆解 `host_samples.py::measure()`；落地接缝 #9–#11 | `observation/primitive_probes.py`、`acquisition/*`（删 8 旧文件）、`host/*`、`verification/autonomous.py` | 不等长 `B=3,4,8` `paged_attention` 与 `--local-shards` `EvidenceGap` 单测全绿；既有 `verification/tests.py` 全绿 |
| **S5：Docker 打包与全量离线门禁** | 更新 `docker/images/sglang/{Dockerfile,pyproject.toml}`；补全 `verification/tests_phase7b.py`；运行 §7 全部离线门禁（Gate 1–4）与 AST 瘦身审计 | `docker/images/sglang/{Dockerfile,pyproject.toml}`、`verification/tests_phase7b.py` | §7 Gate 1–4 100% 通过，防御指标与打包检查全部达标 |
| **S6（可选，真机空闲时）：Ascend 910B3 实机冒烟** | 在 `--runtime ascend` 下验证真实 Qwen 结构捕获 18 原语命中、`--local-shards` 单卡 TP=2 重放、不等长 `paged_attention` 微探针与 `--performance-timing` 轻计时 | 无源码改动，仅产出验证日志 | 真实 NPU trace 命中物理原语且残差大幅下降、零崩溃 |

---

## §7 可执行验证门禁矩阵（已实机核验镜像与工具路径）

### Gate 1 — 宿主机 `ruff --target-version py311` 静态检查

```bash
/root/.local/bin/ruff check --target-version py311 \
  src/python/prologue/common/catalog.py \
  src/python/prologue/host/performance/catalog.py \
  src/python/prologue/integrations/frameworks/sglang \
  src/python/prologue/integrations/platforms/ascend/analysis \
  src/python/prologue/integrations/platforms/ascend/runtime/profiling.py \
  src/python/prologue/host/acquisition/adapters.py \
  src/python/prologue/host/acquisition/production.py \
  src/python/prologue/host/cli/commands/capture.py \
  src/python/prologue/verification
```

### Gate 2 — Python 3.11（`prologue-phase3-sglang:local`）语法、`prologue.host` 阻断与离线零 `torch` 导入门禁

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/workspace/prologue:ro \
  -w /workspace/prologue \
  prologue-phase3-sglang:local \
  bash -lc '
    set -euo pipefail
    python3 -m compileall -q \
      src/python/prologue/common/catalog.py \
      src/python/prologue/integrations/frameworks/sglang/observation \
      src/python/prologue/integrations/frameworks/sglang/acquisition \
      src/python/prologue/integrations/platforms/ascend/analysis
    PYTHONPATH=/workspace/prologue/src/python python3 -c "
import sys
class BlockHost:
    def find_spec(self, name, path=None, target=None):
        if name == \"prologue.host\" or name.startswith(\"prologue.host.\"):
            raise ImportError(f\"forbidden host import in worker image: {name}\")
sys.meta_path.insert(0, BlockHost())
from prologue.common.catalog import load_catalog_document
cat = load_catalog_document()
assert cat[\"schema_version\"] == 2 and len(cat[\"primitives\"]) == 18
import prologue.integrations.frameworks.sglang.observation.entry
import prologue.integrations.frameworks.sglang.observation.plugin
import prologue.integrations.frameworks.sglang.observation.primitives
import prologue.integrations.frameworks.sglang.observation.kv_scopes
import prologue.integrations.frameworks.sglang.observation.worker_layout
import prologue.integrations.frameworks.sglang.observation.native_session
import prologue.integrations.frameworks.sglang.observation.window
assert \"torch\" not in sys.modules and \"torch_npu\" not in sys.modules, \"leaked torch import!\"
print(\"PY311_WORKER_ISOLATION_OK\", sys.version.split()[0], len(cat[\"primitives\"]))
"
  '
```

### Gate 3 — Python 3.12（`prologue-modeling:ubuntu24.04`）全量离线单测、零 `torch` 校验与 AST 去防御硬门禁

`tests_phase7b.py` 必须覆盖：
1. **18 原语字节精确回归**：对照 `data/physics-probing/phase1/raw/` 与 `convert_phase1.py` 验证 0 字节误差；
2. **叶原语 span 闭合回归**：多 `halSqTaskSend` 合成 trace 经 `ObservedSpans` + `QueueDependencies.submissions()` + `trim_device_boundaries()` 输出 `facts.json`，断言内部 0 `boundary` 切点、首尾精确对齐 `[first_task.begin, last_task.end]`；
3. **`--performance-timing` / `--latency-only` 零重型回调**：验证 `SGLangObservation` 未实例化、零模型/原语 hook 注册、内部 `BatchTiming` 正常工作；
4. **不等长 `paged_attention` 微探针规划**：验证 `B=3`（如 `[64, 256, 1024]`）与 `B=4` 不等长 decode/extend 序列产出合法 v2 `primitive-samples.json` schema 并通过 `load_primitive_records()`；
5. **`--local-shards` 契约与诚实降级**：验证组合 `--latency-only`/`--performance-timing` 立即报错；单卡遇多卡 Tier 2 采集返回 `EvidenceGap("missing_physical_peers")`；结构捕获与单卡原语探测畅通；
6. **残留清零断言**：`probes/`、`recipes/` 目录不存在，无 `AttentionCatalog` / `ScopedTasks` / `--attention-sites` / `--batch-timing` / `sampling-cuts` 残留；`acquisition/*` 导入不拉起 `torch`。

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/workspace/prologue:ro \
  -w /workspace/prologue \
  -e PYTHONPATH=/workspace/prologue/src/python \
  prologue-modeling:ubuntu24.04 \
  bash -lc '
    set -euo pipefail
    python3 -m unittest discover -s src/python/prologue/verification -p "tests*.py" -v
    python3 -c "
import ast, pathlib
root = pathlib.Path(\"src/python/prologue/integrations/frameworks/sglang\")
assert not (root / \"observation/probes\").exists() and not (root / \"acquisition/recipes\").exists()
files = sorted([*root.glob(\"observation/**/*.py\"), *root.glob(\"acquisition/**/*.py\")])
raises = isins = type_is = futures = loc = 0
for p in files:
    txt = p.read_text(encoding=\"utf-8\")
    loc += len(txt.splitlines())
    tree = ast.parse(txt)
    for node in ast.walk(tree):
        if isinstance(node, ast.Raise): raises += 1
        elif isinstance(node, ast.ImportFrom) and node.module == \"__future__\": futures += 1
        elif isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and node.func.id == \"isinstance\": isins += 1
        elif isinstance(node, ast.Compare) and isinstance(node.left, ast.Call) and isinstance(node.left.func, ast.Name) and node.left.func.id == \"type\": type_is += 1
print(f\"FILES={len(files)} LOC={loc} RAISE={raises} ISINSTANCE={isins} TYPE_IS={type_is} FUTURE={futures}\")
assert len(files) == 29 and futures == 0 and type_is == 0
assert raises <= 78 and isins <= 18
"
  '
```

### Gate 4 — C++23 增量构建（`build/phase7b`）、CTest、18 原语端到端 Round-Trip 与 Docker 打包校验

```bash
docker run --rm --runtime runc --network none \
  -v /home/prologue:/workspace/prologue \
  -w /workspace/prologue \
  -e PYTHONPATH=/workspace/prologue/src/python \
  prologue-modeling:ubuntu24.04 \
  bash -lc '
    set -euo pipefail
    cmake -S . -B build/phase7b -DCMAKE_BUILD_TYPE=Release
    cmake --build build/phase7b --parallel
    ctest --test-dir build/phase7b --output-on-failure
    # 在 tests_phase7b.py 中自动驱动以下 C++ Release 真实流水线并断言：
    #   ./build/phase7b/prologue project         <facts.json> <graph.json>
    #   ./build/phase7b/prologue templates       <graph.json> <templates.json>
    #   ./build/phase7b/prologue work-identities <graph.json> <ids.json> --topology-context <ctx.json>
    #   ./build/phase7b/prologue cost-points     <points.json> data/physics-probing/phase2/ascend910b3-shared-costs.json <est.json> --bindings
    # 硬断言：
    #   1) 全部叶物理原语在 graph.json 100% 保留 (0 丢失) 且通过 templates/library.cpp 符号校验；
    #   2) 同一 paged_attention / moe_grouped_gemm 模板对均匀批与偏斜批动态路由至 uniform 与 skew；
    #   3) all_gather_into_tensor / reduce_scatter_tensor / all_to_all_single / p2p_transfer 全部正确路由；
    #   4) Tier 1/2/3 原语命中 ascend910b3-shared-costs.json 并输出正整数纳秒预测，未标注胶水诚实归入 config_residual。
    PROLOGUE_BINARY=/workspace/prologue/build/phase7b/prologue \
      python3 -m unittest prologue.verification.tests_phase7b -v
  '
```

同步执行 `docker/images/sglang/` 静态打包核验：确认 `Dockerfile` 中每条 `COPY` 源路径均存在，并在隔离临时目录测试 `docker/images/sglang/pyproject.toml` 的 wheel 构建包含 `share/prologue/performance_catalog.json` 且无源码树挂载时可被 `prologue.common.catalog.load_catalog_document()` 成功读取。

### Gate 5 — 可选真机 Ascend 910B3 冒烟验证（`--runtime ascend`，硬件空闲时触发）

1. **真实 Qwen 结构捕获 → 18 原语命中**：极短 1 prefill + 2 decode 结构捕获 → `export` → `interpret` → C++ `project`/`templates`/`work-identities`/`cost-points`，核实真实 trace 命中 `dense_gemm`/`rmsnorm`/`add_rmsnorm`/`swiglu`/`rope`/`kv_cache_write`/`paged_attention`/`embedding`/`hccl_allreduce` 且无额外同步核；
2. **`--local-shards` 单卡 TP=2 模拟冒烟**（`ASCEND_RT_VISIBLE_DEVICES=0`）：确认双逻辑 rank 均成功产出 `facts.json`，且多卡物理探测请求诚实返回 `EvidenceGap("missing_physical_peers")`；
3. **不等长 `paged_attention` 原语微探针实测**：以 `B=3/4` 不等长序列（如 `[64, 256, 1024]`）运行 `--primitive-probe`，产出 v2 `primitive-samples.json` 并通过 `prologue cost fit --primitive-samples` 拟合校验；
4. **`--performance-timing` 轻计时冒烟**：确认零 `SGLangObservation` 安装与干净 NPU-only Level0 批计时输出。
