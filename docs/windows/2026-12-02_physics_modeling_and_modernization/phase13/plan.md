# Phase 13 权威执行合同（`plan.md`）：跨模型/跨并行拓扑选型排序与三档共享降本盲测

> **合同版本**：`v1.0`（由 `p13-plan-merge` 对独立草案 `plan.a.md` / `plan.b.md` 逐项实地查码与硬件核验后仲裁定稿）  
> **适用轨道**：**两阶段强隔离协议** —— **Stage A（非留出极短诊断冒烟排雷 + Class 1 / 中小型 Class 2 根因修复）→ 🔒 不可变冻结屏障（`data/phase13/freeze-manifest.json`）→ Stage B（零代码/镜像/库回调、密码学先封后解跨模型/跨拓扑盲测主线 A + 三档共享降本与 `--local-shards` 实证主线 B）**  
> **起点基线**：分支 `physics-modeling-and-modernization`，Phase 11 冻结代码 `cd50eb7f007aedf00167f98f0a16dfe1bacd3434`，冻结二进制 `data/phase11/build/prologue`（`sha256:dcd548e6...`），冻结三镜像（`prologue-sglang:bf38e78e74ac` / `prologue-control:d38a2175cc23` / `prologue-modeling:714f7f2cf777`），冻结共享库 `data/phase11/store`（Release `f11668fe0988446ea84d080a20c1e4dc`，**全程严格只读，Phase 13 仅在克隆副本 `data/phase13/store/` 上写入**）  
> **物理平台与硬预算红线**：8× Ascend 910B3 全空闲全互联 HCCS；**硬上限 `28,800 card-s`**（按 `N_cards × wall_s` 严格计费），软预警 **`22,000 card-s`**，预计全 7 配置闭环实耗 **`~20,625 card-s`**（余量 `~28.4%`），Stage B2 前置硬门控保留 **`>= 1,300 card-s`** 绝对安全垫  
> **铁律与红线**：严格遵守 [AGENTS.md](../../../AGENTS.md)（§1 双支柱工程哲学、§3 零 fudging 诚实建模、§5 红线）与 [swarm-workflow.md](../swarm-workflow.md) §4（四层质量宪法）；**绝不修改 `data/phase10/`、`data/phase11/`、`data/phase12/`、`data/physics-probing/`**；**绝不读取/修改/暂存 `.personal/` 与 `docs/note.md`**；Worker 严禁执行 `git commit` / `git push`（仅双独立审查 `PASS` 后由 Coordinator 按 [status.md](../status.md) 的 `AUTO_LOCAL_COMMIT_ON_PASS` 执行显式本地提交）。

---

## 一、实时硬件、模型与代码库核验结论（零假设，全部实地查证）

以下事实均由本机硬件、磁盘目录、镜像与 `src/` 源码直接核实，作为本合同的刚性前提：

### 1.1 物理 8× Ascend 910B3 硬件与 NUMA/HCCS 放置规则
- **硬件状态**：8 张 Ascend 910B3（单卡 65,536 MiB HBM，基础系统占用 ~3.4 GiB，`mem_fraction_static=0.8` 约可用 ~48–50 GiB/卡）当前 8/8 空闲，**8×8 全互联 HCCS**。
- **NUMA 亲和域**（每卡 12 核 Kunpeng-920，`WorkerPlacement.select()` 自动 `MPOL_BIND`）：
  - `NPU [0, 1]` → **NUMA 6**（`CPUs 144–167`）；`NPU [2, 3]` → **NUMA 4**（`CPUs 96–119`）；
  - `NPU [4, 5]` → **NUMA 0**（`CPUs 0–23`）；`NPU [6, 7]` → **NUMA 2**（`CPUs 48–71`）。
- **规范物理放置与链路标签（全阶段唯一标准，杜绝同义词分裂）**：
  - 1 卡配置（`TP1`）：固定 `[0]`（NUMA 6），`topology_links: []`；
  - 2 卡配置（`TP2`、`Mistral-7B TP2`、`PP2`、`PD-1P1D`、`MoE-EP2`）：统一固定 **`[0, 1]`**（同 NUMA 6 HCCS），`topology_links` 统一标为 **`"same_numa"`**（与 Phase 11 冻结库完全一致；C++ 引擎 [work_features.cpp](../../../src/engine/core/performance/work_features.cpp#L203-L206) 同时将其绑定为 `topology_link` 与 `p2p_transfer` 的 `link_class`）；
  - 4 卡配置（`TP4`）：统一固定 **`[0, 1, 2, 3]`**（跨 NUMA 6+4 全互联 HCCS），`topology_links` 统一标为 **`"cross_numa_hccs"`**；
  - `host_transfer`：因每个 worker 均由 `WorkerPlacement` 绑定至所属物理卡的 NUMA 节点，全部配置 `numa_locality` 恒为 **`"same_numa"`**，**100% 复用 Phase 11 的 Tier 2 `host_transfer` 模型**；
  - 所有真机基准与校准容器**严格串行运行**，消除宿主 CPU/PCIe 并发干扰。

### 1.2 本地模型资产与 `load_format="dummy"` 运行时事实
- **核心代码事实**：[configuration.py](../../../src/python/prologue/integrations/frameworks/sglang/shared/configuration.py#L101-L102) 与 [scheduler.py](../../../src/python/prologue/integrations/frameworks/sglang/control/scheduler.py#L133-L134) 无条件传入 **`load_format="dummy"` + `skip_tokenizer_init=True`**；Prologue 全部原生捕获、微探针、无卡控制与 `--latency-only` 真机参考均由 SGLang 依据 `config.json` 构造真实几何与 dtype 的 NPU 张量，不读取 `.safetensors` 磁盘权重。
- **挂载契约事实**：[contracts.py](../../../src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py#L127-L131) 在宿主 CLI 容器内执行 `Path(model).resolve(strict=True)` 并透传给子容器 bind mount；因此 Phase 13 包装脚本 **`data/phase13/run_prologue.sh` 必须在沿用 `--runtime runc --network none` 与 `-v /models:/models:ro` 的基础上，新增 `-v /root/models:/root/models:ro`**（与 [docker/compose/inference.yml](../../../docker/compose/inference.yml#L23) 保持一致）。
- **磁盘可用模型裁定**（镜像 `prologue-sglang:ubuntu22.04` 已证实内置 `mistral.py`、`qwen2_moe.py`、`qwen3_moe.py`、`mixtral.py`、`llama.py`、`olmoe.py`）：
  1. **`/models/Qwen3-8B`**（`Qwen3ForCausalLM`, BF16, 36L, `H=4096, I=12288, Q=32, KV=8, head_dim=128, eps=1e-6`, `fused_qk_norm`）：**同模型 5 拓扑主轴**（`TP1 / TP2 / TP4 / PP2 / PD-1P1D`）。
  2. **`/root/models/markov-next/Mistral-7B-v0.3`**（`MistralForCausalLM`, **BF16**, 32L, `H=4096, I=14336, Q=32, KV=8, vocab=32768, eps=1e-5, sliding_window=null`, `separate` RoPE；附 `markov-source.json` 官方 HF commit 溯源）：**跨架构稠密首选（`TP2`）**。精准对应宏观文档 `Mistral-7B (TP2)`，原生 BF16 最大化复用 Phase 11 Tier 1/2 共享库，同时跨 `MistralForCausalLM` 架构、`separate` RoPE、`eps=1e-5` 与小词表。（*Stage A 备选*：仅当上游 `mistral.py` 因缺失非 `config.json` 元数据或容器依赖在 Stage A 拒止时，按序诚实回退 `/root/models/markov-next/Meta-Llama-3.1-8B-Instruct` BF16 → `/models/Llama-2-7b-hf` 并如实标注，绝不伪称 Mistral。）
  3. **`/root/models/markov-next/Qwen1.5-MoE-A2.7B`**（`Qwen2MoeForCausalLM`, **BF16**, 24L, `H=2048, moe_I=1408, shared_I=5632, Q=16, KV=16, 60 experts, top-4, eps=1e-6, sliding_window=32768`）：**MoE 首选（`TP2+EP2 @ [0,1]`，仅占 2 卡，每卡 ~14.3 GiB）**；若 Stage A 暴露 `sliding_window=32768` 或 `shared_expert` 兼容问题，**立即无摩擦切换至 `/root/models/markov-next/Qwen3-30B-A3B`**（`Qwen3MoeForCausalLM`, **BF16**, 48L, `H=2048, moe_I=768, Q=32, KV=4, head_dim=128, 128 experts, top-8, eps=1e-6, sliding_window=null`, 无 shared expert；优先 `TP2+EP2 @ [0,1]` ~30.5 GiB/卡，HBM 紧张则 `TP4+EP4 @ [0,1,2,3]` ~15.5 GiB/卡），次选 `/root/models/markov-next/Mixtral-8x7B-v0.1`。
  4. **明确排除**：`/models/DeepSeek-R1-w8a8-q4km`（`w8a8_dynamic` 量化 + MLA，[model.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/model.py#L204-L210) 与 [layouts.py](../../../src/python/prologue/integrations/frameworks/sglang/shared/layouts.py#L27-L28) 诚实拒止）；`/models/Llama-2-7b-hf` 原生 `float16` 不作为首选；`/models/Qwen3-32B`（62 GiB, 4 卡）不纳入必选盲测主矩阵（避免 4 卡重资产挤压预算，仅保留为 Mainline B.2 的可选 Priority-3 `ShardWeights` 权重泊车验证加项）。
  - *诚实披露条款*：报告中必须如实说明全部 `markov-next` 模型使用 `config.json` + Prologue 标准 `load_format="dummy"` 运行。

### 1.3 代码库多拓扑通道与实查关键风险点（Stage A 靶向靶心）
1. **冻结库基线（`data/phase11/store` Release `f11668fe0988446ea84d080a20c1e4dc`）**：
   - **Tier 1 `hardware_global`（8 分区）**：`dense_gemm(bf16,dense_nd)`、`rmsnorm(bf16,1e-6)`、`add_rmsnorm(bf16,1e-6)`、`swiglu(bf16)`、`rope(bf16,{fused_qk_norm,separate})`、`kv_cache_write(bf16,p16,{decode,extend})`；
   - **Tier 2 `topology_link`（4 分区）**：`hccl_allreduce/allgather(same_numa,g=2,bf16)`、`host_transfer(same_numa,pageable,blocking,host_wall,{d2h,h2d})`；
   - **Tier 3 `config_private`（`qwen3-8b-tp2-p10`）**：`embedding`、`paged_attention` 与 3 结构域。
2. **两条正式建库通道（复用现有架构，严禁为 Phase 13 临时重写通用框架）**：
   - **稠密单阶段自动入库通道（`TP1`、`TP4`、`Mistral-7B TP2`）**：`WorkerDomain.dense_worker()`（[contracts.py](../../../src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py#L76-L79)）天然支持 `pp=1, ep=1, mode="null"`，直接通过 `library bootstrap` + `predict explore --deployment` 增量合入克隆库 `data/phase13/store/`。
   - **高阶拓扑生产链（`PP2`、`PD-1P1D`、`MoE-EP2`）**：通过仓库已有公开 CLI 完成：`capture run` + `capture run --host-timing` → `capture project --product templates --keep-intermediates` → `cost extract-device`（PD 含 `--transport-only`）+ `cost extract-host` → `library acquire`（增量微探针：`p2p_transfer` / `moe_grouped_gemm` / 显式 `ep_alltoall` 探针计划 / 新 `config_id` Tier 3 原语）→ **`cost fit --shared <data/phase13/store/releases/<dense_final>/performance/costs.json>`**（直接继承温库 Tier 1+2）→ `library publish --from-production --costs` 发布至 `data/phase13/releases/<cfg>/`。
3. **实地查码锁定 4 个高价值靶向核查点（Stage A 必检）**：
   - **🎯 `W-TP4-01`（已证实高概率 Class 1 Bug）**：`VocabParallelEmbedding` 仅在 `self.shard_indices`（dataclass）保存分片位置，而 [worker_layout.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py#L137-L156) 的 `ModuleStructure._module_fields` 跳过自定义对象，且 `WorkerRolePlan`（[worker_layout.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py#L261-L271)）仅以 `tp_rank == 0` 区分角色。在 `TP4` 下，rank 3（`model.py:354` 发出 `shard_position="last"`）可能被错误折叠到 rank 1（`shard_position="middle"`）的代表角色中！Stage A A1 冒烟后立即核查 `role-plan.json` 与编译模板，若命中按单点归属在 `worker_layout.py` 干净修复并补根 `tests/` 回归单测。
   - **🎯 `W-PD-01`（已证实配置契约）**：[services.py](../../../src/python/prologue/integrations/platforms/ascend/host/services.py#L119-L132) 要求 `deployment.json` **必须显式写出 `"transfer_protocol": "sdma"` 与 `"store_url": "tcp://127.0.0.1:29580"`**，否则 `--transport-only` 提取将抛出 `ValueError`。PD 执行期间使用无卡轻量容器（`--runtime runc --network host`）拉起镜像内置的 `memfabric_hybrid/launch_ascend_mf_store.py`（或 `create_config_store`），`0 card-s`，完跑即销毁。
   - **🎯 `W-MOE-01`（已证实探针与标签约束）**：[primitive_recipes.py](../../../src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L272-L273) 禁止从单 rank 缺口反演 `ep_alltoall`，必须向 `library acquire` 提交显式 `PrimitiveProbePlan`（含均衡与偏斜 `peer_rows` 矩阵）；同时核查 [communications.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L559) 的 `backend="deepep"` 与 `observation_scope` 分区键在 `predict run` 与探针采集间是否严格对齐。
   - **🎯 `W-LS-01`（已证实存储隔离约束）**：[templates.py](../../../src/python/prologue/host/libraries/templates.py#L101-L107) 按 `acquisition_mode` 隔离聚合 `single_device` 与 `full` 模板分片，因此 `--local-shards` 实验必须在独立目录 **`data/phase13/local-shards-store/`** 进行，并通过独立 Release 组合单卡结构模板与真实多卡物理成本库。

---

## 二、测试配置矩阵与留出盲测负载设计

### 2.1 七配置核心矩阵（统一公共调度参数，消除混杂变量）

统一公共调度配置：`page_size=16, attention_backend="ascend", max_running_requests=8, max_total_tokens=16384, max_prefill_tokens=4096, prefill_chunk_tokens=0, prefix_cache=false`。

| 配置 ID | 模型（BF16） | 并行拓扑 | 物理卡（NUMA） | `topology-context` 关键字段 | 建库通道 | 预期 Tier 1 / Tier 2 共享收益 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`qwen3-8b-tp2`** | `Qwen3-8B` | `tp=2`（温库锚点） | `[0,1]` @ NUMA6 | `config_id: qwen3-8b-tp2-p10`, `[0,1]: same_numa` | **0 卡秒直接复用 Phase 11 冻结库** | **T1 + T2 + T3 100% 复用** |
| **`qwen3-8b-tp1`** | `Qwen3-8B` | `tp=1` | `[0]` @ NUMA6 | `config_id: qwen3-8b-tp1-p13`, `links: []` | 自动补采入 `phase13/store` | **T1: 8/8 全复用**；**T2: `host_transfer` 全复用**（0 HCCL） |
| **`qwen3-8b-tp4`** | `Qwen3-8B` | `tp=4` | `[0,1,2,3]` @ NUMA6+4 | `config_id: qwen3-8b-tp4-p13`, `[0,1,2,3]: cross_numa_hccs` | 自动补采入 `phase13/store` | **T1: 8/8 全复用**；T2: 复用 `host_transfer`，新增 `hccl_*(cross_numa_hccs, g=4)` |
| **`mistral-7b-tp2`** | `Mistral-7B-v0.3` | `tp=2`（跨架构） | `[0,1]` @ NUMA6 | `config_id: mistral-7b-tp2-p13`, `[0,1]: same_numa` | 自动补采入 `phase13/store` | **T1: 复用 `dense_gemm`/`swiglu`/`rope(sep)`/`kv_cache_write`**，仅补 `eps=1e-5` norm；**T2: 4/4 全复用**（含 `hccl g=2`） |
| **`qwen3-8b-pp2`** | `Qwen3-8B` | `tp=1, pp=2, mb=2` | `[0,1]` @ NUMA6 | `config_id: qwen3-8b-pp2-p13`, `[0,1]: same_numa` | 生产链 + `cost fit --shared` | **T1: 8/8 全复用**；T2: 复用 `host_transfer`，仅补 `p2p_transfer(same_numa)` |
| **`qwen3-8b-pd-1p1d`** | `Qwen3-8B` | `1P(tp=1) + 1D(tp=1)` | `[0,1]` @ NUMA6 (SDMA) | `config_id: qwen3-8b-pd-1p1d-p13`, `[0,1]: same_numa` | 生产链 + `cost fit --shared` | **T1: 8/8 全复用**；T2: 复用 `host_transfer`；T3: PD KV 传输与接收残差 |
| **`moe-ep2`** | `Qwen1.5-MoE-A2.7B` *(备选 `Qwen3-30B-A3B`)* | `tp=2, ep=2` | `[0,1]` @ NUMA6 | `config_id: <moe>-ep2-p13`, `[0,1]: same_numa` | 生产链 + 显式 EP 探针 + `--shared` | **T1: 复用 `dense_gemm`/`rmsnorm`/`add_rmsnorm`/`swiglu`/`rope`/`kv_cache_write`**；**T2: 复用 `hccl g=2` + `host_transfer`**，新增 `ep_alltoall(same_numa, g=2)` |

> **矩阵设计优势**：① 同一 `Qwen3-8B` 覆盖 **5 种并行形态**（含等 2 卡对决 `TP2` vs `PP2` vs `PD-1P1D` 与 `1×/2×/4×` 卡数扩展阶梯），加上跨架构 `Mistral-7B TP2` 构成 **$n=6$ 高分辨排序与三决策面帕累托前沿**（$n=6$ 时 $\rho=1.0$ 精确双侧 $p = 0.0028$）；② 仅 1 个 4 卡配置（`TP4`），其余 6 配置均为 1–2 卡，在保持全量 3 负载 × 3× 真机参考的前提下稳留 `~28.4%` 卡时安全垫。

### 2.2 留出盲测负载矩阵（全部 `p13-*` 前缀，与校准集及 Phase 11–12 100% 互斥）

所有留出负载文件**在 Stage A 冻结完成前严禁生成**；最大单请求长度 `<= 2,584 < 4,096`（全候选模型合法，且避免撞向 Phase 12 已披露的 `> 8k` 二次注意力外推崖边），单次真机 Makespan 控制在 `~10–20 s`：

| 负载 ID | 适用配置 | 确定性请求构造 | 核心物理区分机制 |
| :--- | :--- | :--- | :--- |
| **`W1-prefill-heavy`** | 全部 6 稠密配置 + `tp4-local-shards` | 4 并发齐发（`arrival_ns=0`），`prompt_tokens = [1536, 2048, 2560, 2048]`，`output_tokens = [24, 24, 24, 24]` | 计算受限 TTFT 梯度：`TP4 < Mistral-TP2 ~ TP2 < PP2 < TP1 ~ PD-1P1D` |
| **`W2-mixed-staggered`** | 全部 6 稠密配置 + `tp4-local-shards` | 8 条交错到达请求（`0–4.5 s` 内每 `0.6–0.7 s` 抵达 1–2 条），`prompt_tokens ∈ [512, 1536]`，`output_tokens ∈ [48, 64]` | **共置 Prefill 抢占 Decode 痛点**：拉开 `PD-1P1D` 解码 TPOT 稳定性与 `PP2` 微批重叠优势 |
| **`W3-decode-concurrency`** | 全部 6 稠密配置 + `tp4-local-shards` | 8 并发齐发（`arrival_ns=0`），`prompt_tokens ∈ [256, 512]`，长解码 `output_tokens = 96`（共 768 output tokens） | 解码带宽、HCCL 延迟与能效比帕累托前沿（`TP4` 总吞吐 vs `PP2/TP2/TP1` 卡均吞吐） |
| **`W4a-moe-uniform`** | `moe-ep2`（若准入） | 复用 `W1` 长度与到达分布，附显式**均匀路由** `ep_routes` + `padding`（各 rank 专家均衡） | 验证 MoE `EP2` 在 `distribution_regime=uniform` 下的端到端精度 |
| **`W4b-moe-skew`** | `moe-ep2`（若准入） | 6 并发 × `prompt ∈ [256, 512]` × `output = 64`，附显式**偏斜热点路由** `ep_routes`（70% 路由集中于 rank 0 专家）+ `padding` | 验证 MoE `EP2` 在 `distribution_regime=skew` + 非对称 `ep_alltoall` 下的端到端精度 |

---

## 三、两阶段详细执行规程

### Stage A：极短非留出诊断冒烟排雷与不可变冻结（预算上限 `5,600 card-s`）

#### A0. 隔离建场与环境预检（`0 card-s`）
1. 创建工作区 `data/phase13/`（`inputs/`, `smoke/`, `smoke-store/`, `store/`, `releases/`, `local-shards-store/`, `sealed/`, `references/`, `verify/`, `analysis/`, `compiler-cache/`），编写 `data/phase13/run_prologue.sh`（沿用 Phase 12 隔离规范并新增 `-v /root/models:/root/models:ro`）；
2. 记录 `data/phase10/`、`data/phase11/`、`data/phase12/`、`data/physics-probing/phase1/` 的只读前置指纹快照 `(relpath, size, mtime_ns)`；将 `data/phase11/store` 复制（硬链接或独立目录复制）至 `data/phase13/smoke-store/`，复制 `data/phase11/compiler-cache` 至 `data/phase13/compiler-cache/` 加速 Triton 编译；
3. 验证 8× 910B3 全空闲、`/root/models/markov-next/*/config.json` 容器内可读，以及无卡容器启动/销毁 `memfabric_hybrid` config store（`tcp://127.0.0.1:29580`）0 残留；
4. 构造极短非留出诊断负载 `smoke-diag`（2 请求：`smk-1`/`smk-2`，`prompt=64, output=4, arrival=[0, 10ms]`；MoE 附带合法 `ep_routes` + `padding`）。

#### A1–A5. 按风险递增串行短冒烟（附单项熔断上限）
| 步骤 | 目标与物理卡 | 冒烟闭环与靶向核查项 | 通过判据 | 单项熔断上限 |
| :--- | :--- | :--- | :--- | :---: |
| **A1** | `Qwen3-8B TP1` (`[0]`)、`Qwen3-8B TP4` (`[0,1,2,3]`)、`Mistral-7B-v0.3 TP2` (`[0,1]`) | 在 `smoke-store` 执行 `library bootstrap` + `predict explore --deployment`（`smoke-diag`）。**必查 `W-TP4-01`**：检查 TP4 `role-plan.json` 的 `representatives` / `observed_roles` 与编译模板，确认 rank 3 `shard_position="last"` 未被误折入 rank 1 `"middle"`！ | 3 配置均无崩溃收敛 `predicted`（0 未解缺口）；`W-TP4-01` 确认无误或修复闭环。 | `2,100 card-s` |
| **A2** | `Qwen3-8B TP4 --local-shards`（单卡 `[0]`） | 以 `acquisition_mode="single_device", physical_devices=[0]` 在隔离目录执行 `capture run` + `capture project --product templates`（`smoke-diag`）。 | 4 逻辑分片单卡无 OOM/死锁完成，`placement == "single_device"`，模板完整产出。 | `500 card-s` |
| **A3** | `Qwen3-8B PP2`（`tp=1, pp=2, mb=2` @ `[0,1]`） | 生产链极短冒烟：`capture run` + `--host-timing` → `capture project --product templates --keep-intermediates` → `cost extract-*` → `library acquire`（`p2p_transfer`）→ `cost fit --shared` → `library publish --from-production` → `predict run`。 | `predict run` 成功收敛输出 `result.json`（确认 `PipelineScopes`、`p2p_transfer(same_numa)` 与 PP 调度全通）。 | `1,000 card-s` |
| **A4** | `Qwen3-8B PD-1P1D`（`1P+1D` @ `[0,1]`, SDMA） | 拉起临时无卡 `mf_store` 容器（`0 card-s`），`deployment-pd.json` 显式写 `"store_url"` + **`"transfer_protocol": "sdma"`**（`W-PD-01`）；走完整生产链（含 `cost extract-device --transport-only`）→ `predict run`；即刻销毁临时 `mf_store`。 | `predict run` 成功收敛输出 `result.json`，无残留容器。 | `1,000 card-s` |
| **A5** | `MoE-EP2`（首选 `Qwen1.5-MoE-A2.7B @ [0,1]`；若上游不兼容按序切换 `Qwen3-30B-A3B` → `Mixtral-8x7B-v0.1`） | 走完整生产链 + 显式 `library acquire`（`moe_grouped_gemm` + 显式 `peer_rows` `ep_alltoall`）→ `cost fit --shared` → `library publish --from-production` → `predict run`。**必查 `W-MOE-01`**（`deepep` 标签、`observation_scope`、`FusedMoE` 挂钩与 `sliding_window`/`shared_expert`）。 | `predict run` 成功收敛输出 `result.json`。 | `1,000 card-s` |

#### A6. 缺陷分级处置（四层宪法守门）与 Stage A → Stage B 不可变冻结屏障
- **Class 1（局部 Bug，如 `W-TP4-01` 角色键、协议/标签/挂钩小错）与中小型 Class 2（有界跨层机制接缝缺陷）**：
  - 按 [AGENTS.md](../../../AGENTS.md) §1 与 [swarm-workflow.md](../swarm-workflow.md) §4 在唯一所有权模块做最小根因修复（零兄弟猜忌防御、零历史兼容壳、零指标乘子）；遇高不确定性跨层机制权衡时，同时 `@p13-adv-a-rN` & `@p13-adv-b-rN` 获取双路独立只读意见；所有长期回归单测统一落在根目录 `tests/`（严禁污染 `src/`）。
  - **改动任何代码后必过全量 CPU 隔离门禁（`--runtime runc --network none`）**：重建 Release 二进制（落盘 `data/phase13/build/prologue`）与受影响 Docker 镜像；Release + ASan/UBSan CTest（引擎 `6/6` + Ascend 探针 `3/3`）全绿；`clang-format --dry-run --Werror` 0 违规；`ruff check src/ tests/` 与改动文件 `ruff format --check` 0 错；`src/` 下 0 测试文件；三镜像跨版本 Python 单测全绿且 `.py`/`.so` SHA-256 100% 一致；并在对应冒烟步复测通过。
- **Class 3 / 重大架构推翻 / 上游不支持 / 触及单项熔断上限**：
  - 严禁修改上游 SGLang/CANN 源码或打特例补丁强拉。立即停止在该拓扑继续烧卡，完整留存报错日志与根因分析，在 `freeze-manifest.json` 与 `report.md` 诚实登记为 `excluded_with_root_cause`，继续推进其余准入配置。
  - **Stage B 最低准入门槛**：至少 `Qwen3-8B TP2/TP1/TP4` + 跨架构 `Mistral-7B TP2`（或核验备选）+ 至少 1–2 个高阶拓扑（`PP2` / `PD-1P1D` / `MoE-EP2`）+ `--local-shards` 准入；若基础稠密 `TP4` 或跨架构模型触发重大架构推翻，立即触发停机护栏回报 `@coordinator`。
- **🔒 不可变冻结屏障**：Stage A 收敛后立即落盘 **`data/phase13/freeze-manifest.json`**（锁定生效代码基线/修改文件 SHA-256、Release 二进制与三镜像不可变 Image ID 及 `.py`/`.so` 校验、Stage A 分诊台账、准入与排除名单及前置历史快照）。**此后进入 Stage B，绝对禁止修改任何源码、镜像或二进制！**

---

### Stage B：冻结多拓扑盲测（主线 A + 主线 B）

#### Stage B0：温库级联建库 & 主线 B.1（三档共享降本精确核计）
1. **隔离克隆与非留出小校准集**：
   - 将只读 `data/phase11/store/` 完整克隆至 **`data/phase13/store/`**（核验初始 Release `f11668fe0988446ea84d080a20c1e4dc`），全程严禁改动 `data/phase11/store/`。
   - 仅使用非留出小尺度合成校准负载 `cal-train`（ID 前缀 `p13-cal-*`，与 `W1..W4` 100% 互斥，如 `c1(128→8)`、`c4(128→8)`、`c2(512→16)` 及适配 `PP2/PD/MoE` 的 4 请求短交错流），复用 Stage A 已合格结构资产避免无效重复采集：
     - **稠密组按序入库 `data/phase13/store/`**：`qwen3-8b-tp1` → `qwen3-8b-tp4` → `mistral-7b-tp2`（`library bootstrap` + `predict explore --deployment --extrapolation strict`），每次记录新增 Release ID 与新增样本明细；
     - **高阶组基于最终稠密温库 `--shared` 发布不可变 Release**至 `data/phase13/releases/{pp2,pd-1p1d,moe-ep2}/`（`capture run` + `--host-timing` → `capture project` → `cost extract-*` → `library acquire` 增量差量探针 → `cost fit --shared <phase13/store/.../costs.json>` → `library publish --from-production --costs`）。
   - B0 结束立即记录并锁定 `data/phase13/store/` 最终 Release ID 与全部 `data/phase13/releases/*` 的 `release_sha256`，此后**禁止任何库写入**。
2. **主线 B.1：三档共享降本双口径硬账本（`data/phase13/analysis/shared_library_savings.json`）**：
   - **口径一：精确反事实微探针点数节余（纯 CPU，0 card-s）**：对每个新配置 $C_k$，在相同已绑定模板与校准/盲测负载下，分别对 **(a) 空成本库（Tier 1 & Tier 2 为空）** 与 **(b) 接入时刻温库（仅含既有 Tier 1 + Tier 2，不含 $C_k$ 私有 Tier 3）** 运行 `predict run --collect-gaps --extrapolation strict`，按 `primitive × partition × unique_coordinate` 精确去重输出 $(N_{\text{cold}}^{T1}, N_{\text{cold}}^{T2}, N_{\text{cold}}^{T3})$ vs $(N_{\text{warm}}^{T1}, N_{\text{warm}}^{T2}, N_{\text{warm}}^{T3})$，精确计算逐配置与全序列累计的 Tier 1、Tier 2、Tier 1+2 及总原语探针点数省掉比例，并从 `costs.json` 的 `primitive_sources` 机审复核共享溯源。
   - **口径二：真机实测 NPU 卡秒节余（双证据闭环，零虚标）**：
     - 实录每个配置温启动接入中每次 `LocalPrimitive` 与建库会话的真实 `card-s`；
     - **1 组实测冷启动对照锚点（`Mistral-7B-v0.3 TP2`，仅耗 `~180 card-s`）**：在独立会话中实跑 1 次被温库跳过的全部 Tier 1（`dense_gemm`, `swiglu`, `rope(sep)`, `kv_cache_write`）+ Tier 2（`hccl_allreduce/allgather g=2`, `host_transfer`）微探针，直接量出真实 910B3 上避免的精确 `card-s`；其余配置结合 Phase 10 `store-s04-clean`（`721.3 card-s`）及本阶段 `TP4` `g=4` HCCL 实测参数核算反事实卡秒，并在账本中**显式区分「实测直比」与「实测参数反事实」两列，绝不混写**。

#### Stage B0.5：主线 B.2（`--local-shards` 单卡结构捕获受控 A/B 实证）
产物落盘 **`data/phase13/analysis/local_shards_audit.json`**，主实验对象为 **`Qwen3-8B TP4`**（4 逻辑 rank → **1 张物理卡 `[0]`** vs **4 张物理卡 `[0, 1, 2, 3]`**），运行于隔离目录 **`data/phase13/local-shards-store/`**（遵守 `W-LS-01`）：
1. **可用性与诚实边界验证**：以 `acquisition_mode="single_device", physical_devices=[0]` 完成 `Qwen3-8B TP4` 结构捕获与模板编译，记录 `placement == "single_device"`、`profile_windows`、单卡峰值 HBM 与 `weight-residency/*.json`；同时验证单卡模式对多卡集合计时与多卡 `--latency-only` 参考的诚实拒止（`missing_physical_peers` / `ValueError`）。
2. **结构等价性验证**：对照 1 卡 `--local-shards` 与 4 卡 `full` 模板的 `worker_roles`、代表 rank、模板定义数及原语覆盖，并在同一负载上运行 **`verify structure`** 核验 `status == "structure_matched"`、`comparison_status == "actions_matched"`（`counts == {}`）。
3. **端到端预测保真等价性**：将 **1 卡 `--local-shards` 模板** 与 **物理共享成本库（Tier 1/2/3）**组合发布至 `data/phase13/releases/qwen3-8b-tp4-local-shards/`，纳入 Stage B1 密码学封印，在 Stage B3 与 4 卡 `full` 模板预测逐指标对比，并双双对照 **4 卡 3× `--latency-only` 真机参考**验证 `< 6%` 核心精度。
4. **成本收益透明账本**：并列报告峰值物理卡降幅（`4 卡 → 1 卡, -75%`）、单容器墙钟倍率与净物理卡秒对比（`1 × wall_single` vs `4 × wall_full`），绝不粉饰墙钟代价。
5. *可选 Priority-3 加项（仅当 B0+B0.5 实耗较预算上限余量 `>= 1,000 card-s` 时执行，上限 `350 card-s`）*：对 `/models/Qwen3-32B`（`TP4`, 62 GiB > 单卡静态配额）运行 1 次 `single_device` 极短捕获，实证 `ShardWeights`（`libprologue_ascend_weights.so`）主机内存泊车（`parked_bytes > 0`）。

#### Stage B1：纯 CPU 离线预测、反事实缺口与不可逆密码学封印（`0 card-s`）
1. 在 `--runtime runc --network none` 纯 CPU 下，对全部准入 `(config, workload)`（含 `qwen3-8b-tp4-local-shards`）运行：
   - 主评测档：`predict run --extrapolation controlled --topology-context topology-<cfg>.json`；
   - 外推诚实度伴随诊断：`predict run --extrapolation strict` 与 `--max-extrapolation-ratio 2.0`，完整保留 `ExtrapolationLedger`（`max_extrapolation_ratio`, `extrapolated_step_fraction`, `constant_extrapolated_fraction`）。
2. 对每一份盲测预测调用 `PredictionSeal.create(input, deployment, release, result)` 并自验 `PredictionSeal.read()`，落盘 `data/phase13/sealed/<cfg>/<workload>/seal.json`，汇总 **`data/phase13/sealed/seal-manifest.json`**（记录最晚封存 UTC 时间戳 `T_seal_max`）；
3. **提前封印离线选型排序与三大帕累托前沿**至 **`data/phase13/sealed/predicted_rankings.json`**，在观测到任何真机留出延迟之前即不可篡改锁定全部预测排序结论。

#### Stage B2：前置预算门控 + 独立 3× `--latency-only` 真机参考采集
1. **前置硬预算门控（机械执行，严禁透支）**：
   - 依据 Stage A + B0 + B0.5 累计实耗 `S_pre`，计算可用真机参考余额 `R_B2 = 28,800 - S_pre - 1,300`（强制保留 `1,300 card-s` 硬安全垫）；
   - 按 B0 实测单容器墙钟估算 60 容器（或实际准入数）总需求，若 `est <= R_B2` 则全量执行；若超额则严格按第四节「确定性优雅降级阶梯」裁剪工作负载优先级，**绝不把 3× 降为 1×，绝不事后挑样本**。
2. **采集铁律**：
   - 每个准入 `(config, workload)` 严格串行执行 **3× 独立新鲜容器 `--latency-only`** 采集（PD 运行期间启停临时 `mf_store` 容器，完即清理），零复跑删点，原样保留任何瞬态抖动并如实计入 `CV%`；
   - 逐容器记录墙钟与 `card-s = N_cards × wall_s` 至 **`data/phase13/analysis/budget.json`**；
   - 记录首个真机参考容器启动时间 `T_ref_min`，机审验证 **`T_seal_max < T_ref_min`**。

#### Stage B3：解封评分、选型排序与全量不可变终审（`0 card-s`）
1. 对全部 `(config, workload, repeat)` 运行 **`prologue verify autonomous --sealed-prediction`**，硬性机审 **100% `status == "compared"`、`reference_status == "qualified"`、`training.status == "separate"`、`specialization_loads == []`、0 封印失配**；
2. **主线 A 端到端精度账本（`data/phase13/analysis/accuracy.json`）**：对比 3× 真机中位数，零过滤汇报全部单元的 `P95 TTFT`、`Mean TPOT`、`Median TPOT`、`Tokens/s`、`Makespan`、`TTFT/TPOT MAPE`、$E_{\max}$、3× `CV%`、全部单次重复误差及 `ExtrapolationLedger` 全字段；以 `< 6%` 为核心三指标标尺，对任何 `>= 6%` 单元附只读物理归因，绝不隐瞒或回改；
3. **主线 A 跨配置选型排序与帕累托前沿账本（`data/phase13/analysis/ranking_pareto.json`）**：
   - 分负载（`W1`, `W2`, `W3`）及跨负载聚合、以及同模型 `Qwen3-8B` 5 拓扑子集，计算四大选型指标（`P95 TTFT ↓`, `Mean TPOT ↓`, `Tokens/s ↑`, `Tokens/s per Card ↑`）的 **Spearman $\rho$**（精确置换双侧 $p$ 值）与 **Kendall $\tau_b$**（双侧 $p$ 值）、**Top-1 / Top-2 命中率**、**成对逆序率与逆序-CV 对照审计**（区分 `< 3%` 噪声带近乎打平 vs 实质误排）；
   - 在三大真实选型决策面——**F1 `(P95 TTFT ↓, Tokens/s ↑)`**、**F2 `(Mean TPOT ↓, Tokens/s ↑)`**、**F3 `(P95 TTFT ↓, Tokens/s/Card ↑)`**——计算预测帕累托集 vs 真机中位帕累托集的 **Precision、Recall、Jaccard** 与 **选型遗憾值（Pareto Regret %）**；
4. **不可变与隔离终审（`data/phase13/analysis/isolation_audit.json`）**：验证 Stage B 期间源码/二进制/三镜像/冻结库 0 变更、`data/phase10..12` 与 `data/physics-probing/phase1` 0 变更、`docker ps -a` 0 孤儿容器、`src/` 0 测试文件、0 触碰 `.personal/` 与 `docs/note.md`。

---

## 四、分项物理 NPU 卡秒预算总账与降级策略（硬上限 `28,800 card-s`）

计费口径严格对齐 Phase 11–12：**`card-s = N_physical_cards × container_wall_s`**（单卡探针/TP1/单卡分片按 `1×`、2 卡按 `2×`、4 卡按 `4×`；所有离线预测、拟合与验真 `0 card-s`）。单容器墙钟锚定 Phase 12 实测（`Qwen3-8B TP2` 短中流 `~84–115 s`）：

| 阶段 / 账目 | 物理卡数 ($N$) | 预计容器数 | 预计墙钟 (s) | **预计实耗 (`card-s`)** | **分项上限 (`card-s`)** |
| :--- | :---: | ---: | ---: | ---: | ---: |
| **Stage A（极短诊断冒烟 + Class 1/2-小修复复测缓冲）** | | | | | |
| A0：环境 / 挂载 / `mf_store` 预检 | `0` | `0` | `0` | `0` | `0` |
| A1：稠密冒烟（`TP1` / `TP4`+`W-TP4-01` / `Mistral-TP2`） | `1 / 4 / 2` | `6` | `~580` | `~1,300` | `2,100` |
| A2：`TP4 --local-shards` 单卡冒烟 | `1` | `1` | `~240` | `~240` | `500` |
| A3：`Qwen3-8B PP2` 冒烟 | `2` | `2–3` | `~270` | `~540` | `1,000` |
| A4：`Qwen3-8B PD-1P1D` 冒烟 | `2` | `2–3` | `~300` | `~600` | `1,000` |
| A5：`MoE-EP2` 冒烟 | `2` | `2–3` | `~320` | `~640` | `1,000` |
| **Stage A 小计** | — | `13–16` | `~1,710` | **`~3,320`** | **`5,600`** |
| **Stage B0 & B0.5（温库建库 + 主线 B.1/B.2 实证）** | | | | | |
| B0：`Qwen3-8B TP2`（直接复用 Phase 11 冻结库） | `0` | `0` | `0` | **`0`** | **`0`** |
| B0：`Qwen3-8B TP1` 温启接入 | `1` | `3` | `~260` | `~260` | `450` |
| B0：`Qwen3-8B TP4` 温启接入（含 `g=4` HCCL 探针） | `4 / 1` | `5` | `~480` | `~1,450` | `2,100` |
| B0：`Mistral-7B-v0.3 TP2` 温启接入 | `2 / 1` | `4` | `~380` | `~680` | `1,000` |
| B0-ColdAnchor：`Mistral-7B` 冷启跳过探针实测对照 | `1 / 2` | `2` | `~120` | `~180` | `350` |
| B0：`Qwen3-8B PP2` 校准 + `p2p_transfer` / T3 探针 | `2 / 1` | `4` | `~390` | `~720` | `1,050` |
| B0：`Qwen3-8B PD-1P1D` 校准 + 传输 / T3 探针 | `2 / 1` | `4` | `~430` | `~800` | `1,150` |
| B0：`MoE-EP2` 校准 + `moe_grouped_gemm` / 显式 `ep_alltoall` | `2 / 1` | `5` | `~490` | `~900` | `1,300` |
| B0.5：`TP4 --local-shards` 单卡结构捕获实证 *(可选 32B 泊车 `+320`)* | `1` | `2` | `~360` | `~360` | `600` |
| **Stage B0 + B0.5 小计** | — | `29` | `~2,910` | **`~5,350`** | **`8,000`** |
| **Stage B1（纯 CPU 离线预测、反事实缺口与密码学封印）** | `0` | `0` | `0` | **`0`** | **`0`** |
| **Stage B2（全 7 配置 × 3× `--latency-only` 独立真机参考）** | | | | | |
| `Qwen3-8B TP2`（`W1/W2/W3` × 3×） | `2` | `9` | `~810` | `~1,620` | `1,950` |
| `Qwen3-8B TP1`（`W1/W2/W3` × 3×） | `1` | `9` | `~855` | `~855` | `1,050` |
| `Qwen3-8B TP4`（`W1/W2/W3` × 3×） | `4` | `9` | `~810` | `~3,240` | `3,800` |
| `Mistral-7B-v0.3 TP2`（`W1/W2/W3` × 3×） | `2` | `9` | `~765` | `~1,530` | `1,850` |
| `Qwen3-8B PP2`（`W1/W2/W3` × 3×） | `2` | `9` | `~855` | `~1,710` | `2,050` |
| `Qwen3-8B PD-1P1D`（`W1/W2/W3` × 3×） | `2` | `9` | `~900` | `~1,800` | `2,150` |
| `MoE-EP2`（`W4a/W4b` × 3×） | `2` | `6` | `~600` | `~1,200` | `1,500` |
| **Stage B2 小计（全 7 配置准入）** | — | **`60`** | **`~5,595`** | **`~11,955`** | **`14,350`** |
| **Stage B3（纯 CPU 解封验真与全量统计审计）** | `0` | `0` | `0` | **`0`** | **`0`** |
| **全阶段总计** | — | **`102–105`** | **`~10,215 s`** | **`~20,625 card-s`**（`71.6%`） | **软预警 `22,000` / 硬停 `27,500` / 硬上限 `28,800`** |

### 确定性止损与优雅降级策略
1. **不可妥协底线**：① 所有入围真机参考点**一律保持完整 3× `--latency-only`**（严禁降为 1×）；② **一律坚持先封后解**；③ **一律完整交付主线 B.1（共享降本）与主线 B.2（`--local-shards`）**。
2. **按序确定性降级阶梯**（仅当 Stage B2 前置门控预计超额或触发 `22,000 card-s` 软预警时启用）：
   - **第 0 级（自然释放）**：若某高阶拓扑在 Stage A 诚实排除，自动释放 `~2,500–3,000 card-s`；跳过可选 Priority-3 `Qwen3-32B` 泊车加项；
   - **第 1 级**：将 `MoE-EP2` 精简为单负载 `W4b-moe-skew`（省 `~600 card-s`）；
   - **第 2 级**：将稠密 6 配置由 3 负载精简为最具物理区分力的 2 负载 **`W1-prefill-heavy` + `W2-mixed-staggered`**（省 `~3,600 card-s`，保留完整 6 配置排序与帕累托前沿，`W3` 离线预测原样保留并诚实标注预算门控裁剪）；
   - **硬停红线**：累计实耗一旦逼近 **`27,500 card-s`**（距 `28,800` 硬顶保底 `1,300 card-s`），立即停止派发新物理容器、完整归档已采数据并回报 `@coordinator`。

---

## 五、可机审验收门禁（G1–G8）与最终交付物

| 门禁 | 检验维度 | 客观机审通过标准 |
| :---: | :--- | :--- |
| **G1** | **Stage A 排雷合规与冻结完整性** | 全部候选拓扑有完整冒烟记录（准入或诚实排除）；`W-TP4-01`、`W-PD-01`、`W-MOE-01` 全部实查落袋；如有代码修复，须符合 `AGENTS.md §1` + `swarm-workflow.md §4` 四层宪法，且全套 CPU 隔离门禁（Release & ASan/UBSan CTest `6/6` + Ascend `3/3`、`clang-format`、`ruff check`/`format`、`src/` 0 测试、三镜像 Py 单测全绿与 `.py`/`.so` 100% SHA-256 一致）全绿，并落盘 `data/phase13/freeze-manifest.json`。 |
| **G2** | **Stage B 零回调与先封后解纪律** | Stage B 全程源码/二进制/三镜像/冻结库 0 变更；`seal-manifest.json` 最晚封存时间 `T_seal_max < T_ref_min`（Stage B2 首个容器启动时间）；**100%** `verify autonomous --sealed-prediction` 达成 `status == "compared"`、`reference_status == "qualified"`、`training.status == "separate"`、`specialization_loads == []`、0 封印失配。 |
| **G3** | **主线 A：端到端精度与外推诚实度** | `accuracy.json` 零过滤列出全部准入 `(config, workload)` 对 3× 真机中位数的 `P95 TTFT`、`Mean TPOT`、`Tokens/s` 与辅助指标；核心三指标以 `< 6%` 为目标，所有 `>= 6%` 单元与高外推暴露区均附 `ExtrapolationLedger` 与只读物理归因，零 fudging、零删点。 |
| **G4** | **主线 A：跨配置选型排序与帕累托前沿** | `ranking_pareto.json` 与预先封印的 `predicted_rankings.json` 对齐，完整报告逐负载、聚合及同模型子集的 Spearman $\rho$、Kendall $\tau_b$（含精确 $p$ 值）、Top-1/Top-2 命中率、成对逆序-CV 对照，以及 F1/F2/F3 三决策面帕累托 Precision / Recall / Jaccard / Regret（选型实用参考标尺 $\rho \ge 0.85$ / $\tau_b \ge 0.75$，如实报告实测值）。 |
| **G5** | **主线 B.1：三档共享降本硬账本** | `shared_library_savings.json` 精确给出每新配置与全序列累计的 Tier 1 / Tier 2 避免微探针点数（反事实精确计数）与避免 NPU `card-s`（含 `Mistral-7B` 实测冷启探针对照锚点，实测直比与参数反事实分列），且 `costs.json` 溯源可机审复核。 |
| **G6** | **主线 B.2：`--local-shards` 单卡实证** | `local_shards_audit.json` 实证 `Qwen3-8B TP4` 单卡 `[0]` 可用性、`verify structure` `actions_matched`（`counts == {}`）、组合真实物理成本后的盲测预测与 4 卡模板及 4 卡 3× 真机参考等价性、诚实拒止多卡通信测量，以及峰值卡数（`4→1`）/墙钟/净 `card-s` 透明账本。 |
| **G7** | **历史资产隔离、预算红线与现场洁净** | `isolation_audit.json` 证实 `data/phase10/`、`data/phase11/`（含 `data/phase11/store/`）、`data/phase12/`、`data/physics-probing/phase1/` **0 文件变更**；`budget.json` 累计实耗 **`<= 28,800 card-s`**；`docker ps -a` 无 `prologue` 或临时 `mf_store` 残留容器。 |
| **G8** | **红线与阶段报告收口** | 零触碰 `.personal/` 与 `docs/note.md`；Worker 零 `git commit`/`push`；完整落盘 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase13/report.md` 及全部机器可读账本。 |

### 明确不做项与强制停机护栏
- **明确不做项**：不修改上游 SGLang/CANN/DeepEP 源码；不改造量化/MLA（`DeepSeek-R1-w8a8-q4km` 诚实排除）；不为 Phase 13 临时将 `PP/PD/MoE` 重构成通用 `LocalWorkerBinding`；绝不为迎合 `< 6%` 或排序系数引入乘子、特例分支、残差补偿或删除抖动重复；分析脚本统一放在 `data/phase13/analysis/`，严禁污染 `src/`。
- **强制停机护栏**（命中任一条立即保全现场并回报 `@coordinator`）：① Stage A 暴露重大架构推翻或基础稠密 `TP4` / 跨架构模型核心前提不成立；② 累计卡时逼近 `27,500 card-s` 硬停线或前置门控下连核心 2 负载矩阵均无法落袋；③ 宿主机 NPU/HCCS/驱动不可恢复故障；④ 主干模型配额耗尽或同一合同连续 `REDO > 2` 轮。

### 最终交付物清单
- **冻结与隔离账本**：`data/phase13/run_prologue.sh`、`data/phase13/freeze-manifest.json`、`data/phase13/sealed/seal-manifest.json`、`data/phase13/sealed/predicted_rankings.json`、`data/phase13/analysis/isolation_audit.json`、`data/phase13/analysis/budget.json`；
- **主线 A/B 机审数据**：`data/phase13/analysis/accuracy.json`、`data/phase13/analysis/ranking_pareto.json`、`data/phase13/analysis/shared_library_savings.json`、`data/phase13/analysis/local_shards_audit.json`；
- **收官报告**：`docs/windows/2026-12-02_physics_modeling_and_modernization/phase13/report.md`。
