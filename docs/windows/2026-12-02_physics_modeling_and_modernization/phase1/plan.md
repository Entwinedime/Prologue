# Phase 1 详细执行计划 — Ascend 910B 物理规律摸底与真实标尺建立

**状态**　Step 3 已把关定稿（`p1-guard-gemini`），可供 Step 4 执行（`p1-impl-gpt-r1`）。

**规划基线**　`physics-modeling-and-modernization` @ `96b518f`。引擎、探针和共享契约相对 `4bd4bca` 无源码差异。[Phase 1 指导](../phases/phase-1-ascend-physics-probing.md) · [窗口纲领](../outline.md) · [协作规程](../swarm-workflow.md) · [AGENTS.md](../../../../AGENTS.md)

## 一、范围与产出

Phase 1 在 Ascend 910B3 上摸底原语、通信、Host 调度与长流延迟。四组实验分别提供物理公式和共享作用域的证据、Host 粗化的量化依据以及独立的端到端参考。主仓源码闭包（`src/`、`example/`、`docker/`、`CMakeLists.txt`、`third_party/`）及既有归档均只读，临时脚本与实验数据写入 `/home/prologue/data/physics-probing/phase1/`（gitignored，不造长期维护框架），版本受控交付物为 `phase1/report.md`。严禁读取或触碰 `.personal/` 与 `docs/note.md`；Step 4 严禁自行执行 `git commit`/`push`（由 Step 7 `coordinator` 负责）。

CPU 预检和离线分析使用 `--runtime runc --network none`。独立 NPU 探针及物理录制使用 `--runtime ascend`。拟合仅使用事前划定的训练样本，冻结公式和参数后再查看留出误差。端到端参考只用于独立对账，保留失败、异常和覆盖缺口。

## 二、宿主环境与可复用资产

以下基线已在规划阶段只读核验设备状态、NUMA 拓扑、Docker 镜像元数据及相关镜像文件、模型配置、CLI 入口与归档布局。新一轮预测、录制与设备算子计时由 Step 4 执行，实测指纹随结果归档至 `manifest.json`。

### 1. 硬件与放置

- 本机有 8 张 Ascend 910B3（`IT21HMDC_Bin6`，每张 HBM `65536 MB`），驱动 `25.3.rc1`、板卡固件 `7.8.0.2.212`。`npu-smi info -t topo` 显示所有不同卡对均为 HCCS。CPU 为 Kunpeng 920 5250，192 个在线 CPU、8 个 NUMA 节点。
- `WorkerPlacement.select` 按同 NUMA 节点的全部物理卡分配 CPU，进程启动时设置 CPU 亲和与 `MPOL_BIND`。本机映射为 NPU 0/1 → NUMA 6（`144-155` / `156-167`），2/3 → NUMA 4（`96-107` / `108-119`），4/5 → NUMA 0（`0-11` / `12-23`），6/7 → NUMA 2（`48-59` / `60-71`）。独立探针复用这些绑核范围，Exp 2B 的远端内存对照单独指定内存节点。 [placement.py](../../../../src/python/prologue/integrations/platforms/ascend/placement.py)
- 用 `npu-smi info` 检查占用，用 `npu-smi info -t common -i <card>` 记录预热前、运行中和结束后的频率、温度、功耗。规划前在 NPU 0 读到额定 AI Core 频率 `1800 MHz`、空闲当前频率 `800 MHz`。以实际稳态采样标记测量条件，保留负载下的变频及降频样本。既有 NUMA 带宽差异是 Exp 2B 的对照动机，最终结论以本轮实测为准。

### 2. 镜像与启动入口

| 用途 | 镜像与指纹 |
| --- | --- |
| 物理录制与探针 | `prologue-sglang:stage2-packet-restricted`（`7afd4c7e4534`）。Python `3.11.15`、`torch 2.10.0+cpu`、`torch_npu 2.10.0`、CANN `9.0.0`，含 `flash_attn_npu_v3` 和 `sgl_kernel_npu`，镜像声明 `ASCEND_USE_FA=true`、`ASCEND_USE_FIA=false`。 |
| CPU SGLang 控制面 | `prologue-control:stage2-qualified-hooks`（`8fd5e23ea2f1`），`SGLANG_USE_CPU_ENGINE=1`。 |
| CPU 建模与宿主 CLI | `prologue-modeling:ubuntu24.04`（`714f7f2cf777`）。使用既有 Release 引擎 `/home/prologue/build/baseline-4bd4bca/prologue`，记录其 SHA-256。 |

两张 SGLang 镜像的 `org.prologue.sglang.revision` 标签与子模块均为 `4e155ecc31af486c2878af4943a41c8378f69525`。NPU 镜像的 `capture.sh`、`native_session.py`、`host_timing.py`、`plugin.py`、Ascend Attention 实现以及控制面镜像的 `broker.py` 已与相应源码逐文件比对。运行时记录完整 Image ID；禁止回退到 CLI 默认的旧版 `*:ubuntu22.04` 镜像（早于 `4bd4bca`）或已回滚的 `prologue-stage2-r2-*` 镜像，所有正式 CLI 调用必须显式传入上表镜像名。 [SGLang Dockerfile](../../../../docker/images/sglang/Dockerfile) · [control Dockerfile](../../../../docker/images/control/Dockerfile)

宿主正式入口为 `PYTHONPATH=/home/prologue/src/python python3 -B -m prologue`，安装包的等价入口为 `prologue-cli`。本机系统 `python3` 为 3.9，仓库要求 3.11 及以上。Step 4 可用建模镜像（Python 3.12）启动 CLI 调度子容器：以 `runc --network none` 启动并挂载宿主 `/usr/bin/docker` 与 `/var/run/docker.sock`，仓库、库、输出及二进制使用宿主同名绝对路径以便宿主 daemon 解析子容器 bind mount；宿主机先创建 `/home/prologue/data/physics-probing/phase1` 再单独 `:rw` 挂载在 `:ro` 仓库之上。容器默认可见 `/sys` PCI/NUMA 拓扑，物理录制的 CLI 容器另需同路径只读挂载 `/models`、`/root/models`、`/usr/local/Ascend/driver`、`/etc/ascend_install.info`、`/etc/hccn.conf`。纯离线分析无需 Docker socket。 [pyproject.toml](../../../../pyproject.toml) · [CLI](../../../../src/python/prologue/host/cli/cli.py) · [建模镜像](../../../../docker/images/modeling/Dockerfile)

独立探针保留镜像默认 Entrypoint（自动 source CANN/ATB 环境），显式传入 `-e LD_PRELOAD=`、卡可见性及 NUMA 约束。单卡以 `ASCEND_VISIBLE_DEVICES=<physical_id>` 暴露并使用容器逻辑设备 0。多卡按正式 full placement 的可见性和逻辑 rank 映射启动，先核对每个 rank 的物理卡及 CPU 亲和。驱动挂载复用 `/usr/local/Ascend/driver`、`/etc/ascend_install.info`、`/etc/hccn.conf` 只读路径。正式 capture 的 `AscendDeployment.options` 未设置 Compose 中的 `ASCEND_CUSTOM_OPP_PATH`（batch-invariant），独立探针默认亦不注入该变量以对齐正式录制算子环境。 [deployment.py](../../../../src/python/prologue/integrations/platforms/ascend/host/deployment.py) · [inference.yml](../../../../docker/compose/inference.yml)

### 3. 模型与归档

表中几何来自本机的 `config.json`，Mistral 的 `head_dim` 由 `hidden_size / num_attention_heads` 得出。Qwen3-8B 目录含权重与 tokenizer。Mistral 和 Qwen3-30B-A3B 的 `markov-next` 目录仅有配置与来源说明，可用于 BF16 合成探针和正式入口的 dummy-load 路径。

| 模型 | 宿主路径 | 层数 | 隐藏维 | 中间维 | Q/KV heads（head dim） | 词表 |
| --- | --- | ---: | ---: | ---: | --- | ---: |
| Qwen3-8B | `/models/Qwen3-8B` | 36 | 4096 | 12288 | 32/8（128） | 151936 |
| Mistral-7B-v0.3 | `/root/models/markov-next/Mistral-7B-v0.3` | 32 | 4096 | 14336 | 32/8（128） | 32768 |
| Qwen3-30B-A3B | `/root/models/markov-next/Qwen3-30B-A3B` | 48 | 2048 | 专家 768，128 专家，top-8 | 32/4（128） | 151936 |

以下路径均相对 `/home/prologue`，每个候选发布库单独使用：

- M1 模板与成本库为 `data/deprecated/multi-config-prediction/holdout/m1/freeze/m1/libraries/{qwen8-tp2,qwen8-tp4,qwen8-tp8,mistral7-tp2}/`。M2 的 MoE 成本与结构诊断用 `data/deprecated/multi-config-prediction/holdout/m2/freeze/m2/libraries/qwen30-tp4-ep4/`。发布目录的 `release.json` 指向 `templates/index.json` 与 `performance/costs.json`。
- Qwen3-8B TP2 的 Stage 4 补充库分别为 `data/deprecated/performance-optimization/stage4-revalidation/azure-long-anchors/release/` 和同一 `azure-long-anchors/` 下的 `coverage/structure-reuse-256/release/`。
- 编译缓存按模型与拓扑分目录，位于 `data/deprecated/multi-config-prediction/holdout/m1/compiled-kernels/{qwen8-tp2,qwen8-tp4,mistral7-tp2}/`。M2 同层 `compiled-kernels/qwen30-tp4-ep4/` 供 MoE 环境对照。
- Azure 2024 原始长度与到达 Trace 位于 `data/deprecated/large-scale-validation/dev/l0/AzureLLMInferenceTrace_conv_1week.csv`。本轮复用 `data/deprecated/performance-optimization/stage4-revalidation/azure-scan/kv8192/{32,128,256}/input.json` 的请求与到达间隔，保留 ID `azure-1` 起的窗口及原始文件哈希。该目录的历史 `result.json` 是旧版扫描结果，可据其定位 `azure-17` 的 `eviction -> allocation_member` 缺口。

## 三、实测矩阵

### 通用计时与 L2 校准（微实验 0）

使用 `torch_npu.npu.Event(enable_timing=True)` 在执行流建立设备时间边界，结束事件同步后读取 elapsed ms 并换算为每次调用的 us。预分配和随机初始化在测量窗口外，另记录 Host wall time。以约 15 次预热、30–50 个采样窗口起步，按试跑的计时分辨率与分布调整。窗口内连续 `k` 次调用，保留 `k`、原始窗口时间、median、p10、p90、CV%、设备字节/算力口径。对同步 API 或 Host staging 另记同步到完成的 wall time，明确设备事件覆盖范围。

先用小 BF16 GEMM 权重（从 1–4 MiB 级开始）轮换独立、实际访问的缓冲，将有效工作集从单份热复用连续扫至至少 `512–1024 MiB`（直至进入高工作集 HBM 平台），并用另一种形状或连续读校核曲线。记录热复用、工作集拐点区间及高工作集平台，按实测平台选择后续冷组轮换量。热组固定地址，冷组在每次调用间换权重/KV/输入，保证再次使用前的访问量达到已校准范围。分配字节与实际被触达字节分别记录，大形状若单份已超过缓存（如 `lm_head`），按固定地址复用描述热组条件。拐点受核、布局及占用影响，按有效工作集报告，记录测不出稳定转折的组合。

### 实验组 1 — 计算、缓存及多卡并发

#### Exp 1A — Dense BF16 GEMM

沿 `UnquantizedLinearMethod.apply` 使用 `F.linear(x, weight)`，`x=[M,K]`、`weight=[N,K]`。本机 Qwen3 配置为 `attention_bias=false`。记录 NPU 实际布局、bias、工作集与所用 API 路径，分块或核切换的归因以观测为准。 [unquant.py](../../../../third_party/sglang/python/sglang/srt/layers/quantization/unquant.py)

| 投影 | `(N,K)` 与 TP 口径 |
| --- | --- |
| Qwen3-8B `qkv_proj` | TP1/2/4/8 分别为 `(6144,4096)`、`(3072,4096)`、`(1536,4096)`、`(768,4096)` |
| Qwen3-8B `o_proj` | `(4096,4096/TP)` |
| Qwen3-8B `gate_up_proj` / `down_proj` | `(24576/TP,4096)` / `(4096,12288/TP)` |
| Mistral-7B TP2/4 | QKV 与 O 几何与同 TP 的 Qwen3-8B 相同，GateUp / Down 为 `(28672/TP,4096)` / `(4096,14336/TP)` |
| Qwen3-30B-A3B TP4 | QKV `(1280,2048)`，O `(2048,1024)`，replicated router `(128,2048)` |
| `lm_head` | Qwen3-8B TP2/4 为 `(75968,4096)`、`(37984,4096)`，Mistral TP2 为 `(16384,4096)`。对齐 logits 路径与实际本地输出宽度。 |

- `M ∈ {1,2,4,8,12,16,24,32,48,64,96,128,160,192,256,384,512,768,1024,1536,2048,4096}`，`lm_head` 扫 `{1,2,4,8,16,32,64}`。在每个计时窗口内按已校准的重用距离轮换权重，报告 Decode 与 Prefill 的冷/热比值及分块跳变。
- 训练采用 Qwen3-8B TP2/4 的冷组。比较启动项 + 访存/算力候选模型（可加线性 `c0 + c_w·weight_bytes + c_a·act_bytes + c_f·FLOPs` 与竞争 roofline `t0 + max(bytes/BW, FLOPs/P)`）以及有实测机制依据的分段族。留出 TP1/8、Mistral TP2/4（GateUp/Down/`lm_head`）、Qwen3-30B-A3B TP4 的独立几何。同 dtype/布局/算子配置的相同 `(N,K)`（如 Mistral 与 Qwen3-8B 的同 TP QKV/O）单列为重复性或实现一致性证据，不计入未见几何留出。报告误差与特征支持范围，支持不足的跨模型档位标记证据缺口。

#### Exp 1B — MoE BF16 Grouped GEMM 与路由

以 Qwen3-30B-A3B `TP=4, EP=4`、`moe_tp=1`、`E_local=32`、`top_k=8` 为几何。真实 EP 配置选择 `deepep_mode="normal"`，从 `UnquantizedFusedMoEMethod._forward_npu_deepep` 进入 `npu_fused_moe_without_routing_weights_bf16`。单卡探针复用 dispatch 后的本地 BF16 路径，输入连续按专家排列，`group_list` 为 `int64` 的每专家计数，`group_list_type=1`、`group_type=0`、`split_item=2`。计时 `npu_grouped_matmul → swiglu_quant(need_quant=False) → npu_grouped_matmul`，权重按 NPU 加载后的布局构造，逻辑转置几何 `w13=[32,2048,1536]`、`w2=[32,768,2048]`，记录实际 ND/NZ 格式。非 DeepEP 的 `npu_moe_init_routing_v2` 与 `npu_moe_finalize_routing` 路径如作对照单列，EP dispatch/combine 与 Exp 2A 关联。 [unquant.py](../../../../third_party/sglang/python/sglang/srt/layers/quantization/unquant.py) · [fused_moe_method_npu.py](../../../../third_party/sglang/python/sglang/srt/hardware_backend/npu/quantization/fused_moe_method_npu.py)

本地路由对数扫 `{8,16,32,64,128,256,512,1024,2048,4096}`，活跃专家数扫 `{1,4,8,16,24,32}`。每个合法组合对比均匀及 50%/80% 热点分配，保留实际整数计数、最大专家负载、热复用/轮换权重的触达字节与核耗时。

#### Exp 1C — Ascend Paged Attention

按 `AscendAttnBackend` 的 BF16 FA3 分支记时，`page_size=16`、`head_dim=128`，K 与 V 各为 `[num_blocks,16,H_kv,128]`。Decode 调用 `flash_attn_npu_v3.flash_attn_with_kvcache`，Q 为 `[B,1,H_q,128]`，传入 `page_table`、`cache_seqlens`、`softmax_scale`。Extend 采用展平 Q `[sum(q_len),H_q,128]`，另传设备 `cu_seqlens_q`、`max_seqlen_q`、`causal=True` 及服务分支的 window 参数。先测 FA3 调用本体，再对照 KV 写入、页表/序列元数据准备和 Extend 的 `max().item()` 等边界开销。另在 4 个代表点量测 CANN fallback（Decode `_npu_paged_attention`、Extend `_npu_flash_attention_qlens`），分别记录核路径。 [ascend_backend.py](../../../../third_party/sglang/python/sglang/srt/hardware_backend/npu/attention/ascend_backend.py)

- 头数 `(H_q,H_kv)` 扫 `(32,8),(16,4),(8,2),(4,1)`（Qwen3-8B TP1/2/4/8）与 `(8,1)`（Qwen3-30B-A3B TP4）。Decode 均匀长度扫 `B={1,2,4,8,16,32}`、`ctx={64,128,256,512,1024,2048,4096,8192}`。
- Decode 等总长度对照使用 `B=4,sum=4096` 的 `4×1024`、`[2048,1024,512,512]`、`[3584,256,128,128]`、`[3904,64,64,64]`，以及 `B=8,sum=8192` 的 `8×1024`、`[4096,1024,1024,512,512,512,256,256]`、`[6144,512,512,256,256,256,128,128]`。额外对照 `4×4096` 与 `[12288,2048,1024,1024]`，单列超出常规扫点的最长上下文。
- Prefill/Extend 扫 `B={1,2,4}`、`q_len={16,64,128,256,512,1024,2048,4096}`、`prefix_len={0,256,1024,2048}`，`cache_seqlens` 取含当前 query 的总 KV 长度。模型特征分别记录 KV 访问量、最长上下文、成员数与因果 pair 数 `Σ[q_i·prefix_i + q_i·(q_i+1)/2]`。
- 热组复用物理页，冷组轮换互不重叠的实际访问页。按实测 HBM 可用量分批执行，记录无法分配或超出核支持的组合。以 TP2/4 为训练，TP1/8 和 MoE 头数为留出，量化长度偏斜与头数缩放。

#### Exp 1D — 逐元素、归一与融合算子

测 `torch_npu.npu_rms_norm`、`npu_add_rms_norm`（`H={128,2048,4096}`）、`npu_swiglu`（输入宽 `{1536,3072,6144,7168,12288,14336,24576,28672}`），以及 Qwen3 的 `split_qkv_rmsnorm_rope` 和 Extend 的分离 QK Norm、RoPE。Mistral 继承 Llama 的 NPU Decode 融合路径，满足 rotary buffer 条件时调用同一入口，参数省去 Q/K Norm 权重，Extend 则分离 RoPE。按实际 dtype、头数、epsilon、读写量和布局对比。`M={1,4,16,64,256,1024,4096}`，在冷/热条件下检验启动项加字节线性模型并量化融合差异。 [qwen3.py](../../../../third_party/sglang/python/sglang/srt/models/qwen3.py) · [mistral.py](../../../../third_party/sglang/python/sglang/srt/models/mistral.py) · [llama.py](../../../../third_party/sglang/python/sglang/srt/models/llama.py)

#### Exp 1E — 单卡与多卡同步负载

选冷组 Decode GEMM（`M=4, N=12288, K=4096`）、Prefill GEMM（`M=1024`，同权重几何）及 Paged Attention（`B=4,ctx=2048,H_q=16,H_kv=4`）。单卡分别测 NPU `0`、`2`、`4`，再测 `[0,1]`、`[0,1,2,3]`、`[0..7]` 同步执行。各 rank 在计时窗口外同步起跑，保持相同本地工作量与放置，报告各 rank 分布及相对单卡偏移。满机连续负载约 30 秒并采样温频、功耗，区分热态、降频与可能的争用，保留未能归因的偏移。

### 实验组 2 — 通信与本地搬运

#### Exp 2A — HCCL 集合通信及 P2P

- 用 `torch.distributed` 的 HCCL backend 测 AllReduce、AllGather、ReduceScatter。TP2 为 `[0,1]` 与 `[0,2]` 的同/跨 NUMA 对照，TP4 为 `[0,1,2,3]`，TP8 为 `[0..7]`。BF16 载荷扫 `{4,8,16,32,64,128,256,512} KiB` 和 `{1,2,4,8,16,32,64} MiB`。注明每 rank 的输入、输出与分片字节，设备事件计时须涵盖通信完成（异步作业先建立流等待），屏障与校验在窗口外。报告 rank 分布、每次通信的最慢 rank 和启动项、带宽、算法切换证据。
- EP4 在 `[0,1,2,3]` 用 `all_to_all_single` 做变长交换物理对照。BF16 2048 元素/行，扫每组声明的总行数 `{32,64,128,256,512,1024,2048,4096}`，对比固定总量下的均匀、单热点发、单热点收矩阵。由同一整数矩阵生成对偶 send/recv split，记录各 rank 实际行数、self-copy 和非本地最大 peer 负载。以实测证据判断总量与热点的贡献，此对照的作用域为 HCCL 变长传输，DeepEP dispatch/combine 的路由、重排与可能的融合开销另列。
- PP 所需 P2P 用配对 `send/recv` 测 `4→5`、`5→6`，扫 `{8,64,512} KiB` / `{4,32} MiB`。同链路共享结论依赖操作、通信组、路由、布局与载荷口径。异步完成语义在首组小通信验收后沿用。 [npu_communicator.py](../../../../third_party/sglang/python/sglang/srt/distributed/device_communicators/npu_communicator.py)

#### Exp 2B — H2D、D2H、D2D

载荷为 `{64,256} B`、`{1,4,16,64,256} KiB`、`{1,4,16,64,256} MiB`。D2D 做 NPU `0/2/4` 同卡搬运对照。H2D/D2H 分 pinned/pageable 及同步/非阻塞条件，绑定并 first-touch Host buffer 后计时。比较 `NPU0/NUMA6`、`NPU2/NUMA4`、`NPU4/NUMA0`，以及固定 NPU 0、固定绑核、仅切换 Host 内存到 NUMA 4/0 的远端访问。结果列出设备时间、包含 staging 的 wall time、带宽与放置条件，依据差异判定共享域。

### 实验组 3 — Embedding 与 Host 边界

#### Exp 3A — Embedding 词表与访问局部性

对照 Qwen3-8B、Mistral-7B-v0.3 和合成 `vocab=65536`，固定 `H=4096`，扫 `TP={1,2,4,8}`、`M={1,4,16,64,256,1024,4096}`。沿 `VocabParallelEmbedding.forward` 记录实际 padding 与本地有效词表范围。TP1 直接查表，TP>1 测本地 ID 映射/mask、`F.embedding` 与输出置零，通信时间另按真实 TP group 的 AllReduce 口径记录。主对照用各词表的均匀、Zipf（`s=1.1`）ID 流，保留 seed、局部性、命中比例及冷/热组。Qwen3 可另测真实分词 ID。原计划的同文跨模型分词对照需要对应版本的 Mistral tokenizer，已检查的本机模型目录和 Hugging Face 缓存缺该资产，缺失时在报告中标注证据边界。按 rank 0 与尾 rank 的实际命中偏斜，依据控制本地词表、访问局部性及 `M` 后的残余差异判定共享域。 [vocab_parallel_embedding.py](../../../../third_party/sglang/python/sglang/srt/layers/vocab_parallel_embedding.py)

#### Exp 3B — Host 调度、调用与派发

1. CPU 侧读取 §二的 M1/M2 发布成本目录。通过 `domains[].models[].definition/interval` 回连 `domains[].definitions[].work[]` 确认 Host 区间，并汇总绑定的特征轴与模型族。实际耗时分布取自 `performance/samples/` 或原始观测。阶段内可复用的原始样本入口为 `data/deprecated/multi-config-prediction/dev/m1/cases/qwen8-tp2/refreshed-host/{samples,host-timing,service-reference}/` 与 §二的 `azure-long-anchors/host/attempts/1/source/capture.json`。按 rank、thread、scope 父子关系与调用/队列边界统计可定位的发射片段数、median/IQR/p95。对发射碎片计数使用有相应切点的原始记录。
2. 在 Qwen3-8B TP2、物理卡 `[0,1]` 复用 §三 Exp 4B 的正式采集参数，选择 `--host-timing` 并写到 `raw/host/`。三组受控负载为固定 `prompt=64,output=4` 扫同到达成员 `{1,2,4,8}`，固定单成员、`output=2` 扫 `prompt={32,256,1024,4096}`，以及 `members=4,prompt=64,output=64`。成员扫描设置 `max_running_requests=8` 和足够的 Prefill 容量（例如 512 tokens），实际 `members` 按观察到的批次读回。
3. 从成功 attempt 的 `capture.json -> instances[].host_samples[<rank>]` 读 `instances/<index>/timing/rank-<rank>/record.json`，使用 `scopes[].raw_interval`、父子/线程关系、`auxiliary_intervals` 与 `timing.activity/queue_marks/queues`。按可归属的调用坐标比较 `members`、新 token、上下文和 `kv_pages`，记录轴共线、可辨识区间和缺失坐标。该模式保留用于 CPU 观测的 preload 并走 `AscendHostProfile`，其样本用于 Host 敏感性与碎片诊断。 [bindings.py](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py) · [host_timing.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/host_timing.py)

### 实验组 4 — CPU 模板前沿与无重型插桩参考

#### Exp 4A — CPU 模板可达性预检

- 基础输入仅含 `model:{path,dtype}`、`instances:[{id,mode:"null",configuration}]` 与 `workload:{requests:[{id,arrival_ns,prompt_tokens,output_tokens}]}`。各预测输入在顶层增加 `"given_work_ns":100000`。`PredictionProcess` 从适配器输入中剥离该字段并写入 C++ 任务，省略 `--costs` 且与 `--execution-inputs` 互斥。引擎以固定 work 时长运行模板匹配，CLI 仍要从 `--libraries` 加载发布目录并绑定代表 worker。可达性结论关联该调度轨迹、输入和发布库，固定时长可能改变到达与批次的交错。 [prediction.py](../../../../src/python/prologue/host/workflow/prediction.py) · [C++ serving adapter](../../../../src/engine/adapters/sglang/serving.cpp)
- 从相应 M1 库起步，Qwen3-8B TP2 另用 Stage 4 两份库分别检查。绑定键包含模型路径、TP/PP/EP、后端、页大小、prefix cache、是否分块及 mixed batches。已只读核验五套 Exp 4A 候选库（M1 `qwen8-tp2`/`qwen8-tp4`/`mistral7-tp2` 与 Stage 4 两套 `qwen8-tp2` 库）的绑定与 shard 文件，均为 `page_size=16`、`attention_backend="ascend"`、`prefix_cache=false`、`chunked_prefill=false`、`mixed_batches=false`。`prefill_chunk_tokens > 0` 会在现有五套库上直接返回 `missing_worker_binding`；因此 `long-prompt` 主场景沿用 `prefill_chunk_tokens=0` 以对齐既有模板库并检验长 Prefill 物理规律（与 Azure 非分块长 Prompt 路径一致），另在 CPU 预检单附一条 `prefill_chunk_tokens=256` 边界验证记录该分块模板缺口。 [configuration.py](../../../../src/python/prologue/integrations/frameworks/sglang/shared/configuration.py) · [target.py](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/target.py)
- Azure 切片最大单请求 Prompt 为 `7194/7207/7312`，最大 Prompt + Output 为 `7249/7682/7682`。旧容量报告记录 `max_total_tokens=4096` 时的 native Prompt 拒绝边界 `4090`。8192 能容纳最长单请求的长度量级，仍需观察并发占用、主动退让和实际 admission。比较 8192 与 16384 的真实模板缺口和物理可运行性。 [capacity-preflight.json](../../../../data/deprecated/performance-optimization/stage4-revalidation/azure-scan/capacity-preflight.json)

在已准备的 CLI 环境中，`INPUT`、`RELEASE`、`OUT` 为当前用例的绝对路径，`OUT` 为发布库外新目录，`TIMEOUT` 单位为秒：

```bash
PYTHONPATH=/home/prologue/src/python python3 -B -m prologue predict run \
  --framework sglang --platform ascend \
  --input "$INPUT" --libraries "$RELEASE" --output "$OUT" --timeout "$TIMEOUT" \
  --binary /home/prologue/build/baseline-4bd4bca/prologue \
  --control-image prologue-control:stage2-qualified-hooks \
  --modeling-image prologue-modeling:ubuntu24.04
```

默认 Qwen3-8B TP2、BF16、`max_running_requests=4`、`max_total_tokens=8192`、`max_prefill_tokens=256`、`prefill_chunk_tokens=0`，其余绑定字段与归档一致。12 个配置如下：

| 场景 | 候选数 | 请求与配置 |
| --- | ---: | --- |
| `long-decode-c1` | 1 | 2 个 `prompt=64,output=256` 的请求。按小试的完成时间设置第二个请求到达间隔，冻结后核验并报告实测重叠。 |
| `long-decode-c4` | 1 | 8 个 `prompt∈[64,256],output=256` 的请求，前 4 个同到达，其余错峰补入。记录实际批宽和排队情况。 |
| `long-prompt` | 1 | 6 个请求覆盖 `prompt={512,1024,2048,4096},output=16`，沿用 `prefill_chunk_tokens=0`（与既有库对齐，检验长 Prefill 物理规律）；另在 CPU 预检单附 1 条 `prefill_chunk_tokens=256` 记录 `missing_worker_binding` 分块边界。 |
| `var-concurrency` | 2 | 16 个 `prompt∈[64,128],output=64` 的请求，低负载后突发并排队。分别设 `max_running_requests=4,8`，用同一到达序列。 |
| `azure-32`、`azure-128` | 4 | 两种请求数各用 `max_total_tokens=8192,16384`。保留归档中未启用分块的配置。 |
| `azure-256` | 1 | `max_total_tokens=16384`，仅 CPU 可达性探路。 |
| `qwen8-tp4-long-decode-c4`、`mistral7-tp2-long-decode-c4` | 2 | 复用 `long-decode-c4` 的工作负载，分别替换模型/TP 与发布库。 |

统一保存生成后的请求与纳秒到达序列。若试跑调整合成负载，保存新输入及哈希，并对将进入 Exp 4B 的配置重新完成预检。根据退出码和产物汇总 `template-preflight.json`。成功且请求完成记为 `template_covered`，`template-gap.json` 记为 `template_gap`，保留原始 `status`、`domain`，以及存在时的 `action`、`condition`、`parameters`、`members` / `native_inputs`。`missing_worker_binding` 发生在初始化，后续所需上下文未必存在。超时、启动、配置或协议错误单列为执行失败。可选 `--execution-trace` 仅用于首缺口或对账诊断，预检的延迟值仅用于模板路径解释。

#### Exp 4B — 真机参考录制与指标

正式入口 `capture run --latency-only` 由 `AscendDeployment` 启动真实卡组，自动注入 `LD_PRELOAD=`，使用轻量 ingress/publication 边界和 specialization 观测，不开启 CANN/msprof。`NativeConfiguration.runner_options` 固定 `load_format="dummy"`、`skip_tokenizer_init=True`、关闭 overlap scheduling 和 CUDA graph。输入是按长度与前缀规则生成的 token ID，Azure 复用真实长度和到达时间。此处的 ground truth 指这些配置下真实 NPU 的执行时间及原生调度器边界。 [configuration.py](../../../../src/python/prologue/integrations/frameworks/sglang/shared/configuration.py) · [plugin.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/plugin.py)

- 同一基础输入派生 capture job，加入必需的 `"observe_all_workers":true`，省略 `submission_groups` 后默认所有请求组成一组并保持各自 `arrival_ns`。`--latency-only` 要求一组，native session 自动以该工作负载预热，异步到达序列还会有 prime pass。省略 `warmup`；若显式提供，须与 observed workload 相同。Capture job 不带 `given_work_ns`。 [configuration.py](../../../../src/python/prologue/integrations/frameworks/sglang/shared/configuration.py) · [native_session.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/native_session.py)
- Deployment JSON 使用 `{"acquisition_mode":"full","physical_devices":[0,1],"compiler_cache":"/home/prologue/data/physics-probing/phase1/cache/qwen8-tp2"}` 一类配置。TP4 使用 `[0,1,2,3]`。将 §二对应的归档缓存复制到 Phase 1 的可写目录，旧缓存只读。`compiler_cache` 是宿主绝对路径，正式入口将其以可写 bind 作为 `TRITON_CACHE_DIR`。每配置串行复用缓存，保留预热和实际 specialization 记录。 [deployment.py](../../../../src/python/prologue/integrations/platforms/ascend/host/deployment.py)

设 `JOB`、`DEPLOYMENT`、`REP_DIR` 为绝对路径，单次 `TIMEOUT` 与累计 `BUDGET_SECONDS` 依据小试设置并记录，二者均涵盖启动、预热与采集：

```bash
PYTHONPATH=/home/prologue/src/python python3 -B -m prologue capture run \
  --framework sglang --platform ascend --latency-only \
  --input "$JOB" --deployment "$DEPLOYMENT" --output "$REP_DIR" \
  --source-image prologue-sglang:stage2-packet-restricted \
  --timeout "$TIMEOUT" --budget-seconds "$BUDGET_SECONDS" --attempt-limit 1
```

核心参考为 Qwen3-8B TP2 的 `long-decode-c1`、`long-decode-c4`、`long-prompt`（`prefill_chunk_tokens=0`）、`var-concurrency`、`azure-32`、`azure-128`，以及 Qwen3-8B TP4 与 Mistral TP2 的 `long-decode-c4`。在 Exp 4A 后冻结每场景的配置、输入哈希、物理卡及 `rep-1/2/3` 目录。变并发与 Azure 优先采用可运行且模板覆盖的档位，若覆盖不全仍保留可运行的参考及其模板边界。记录容量与排队情况，并保留三次独立会话的原始证据。超时、admission 拒绝与非空 specialization 记录为失败或非稳态尝试，修复可复现的执行条件后用新目录补录并链接原失败证据。

- 每次读取 `REP_DIR/result.json` 的 `source` 字段定位 `REP_DIR/attempts/<n>/source`，保留 `execution.json`、`attempts/<n>/capture.log`、`capture.json`、实例内的 `session.json`、`request-delivery.json` 及 `capture.json -> instances[].latency`。用 `python3 -B -m prologue verify autonomous --metrics-only --capture "$SOURCE" --output "$METRICS"`（同一 `PYTHONPATH`）调用 `NativeLatencyMetrics.from_source(...).report()`。汇总前确认请求及输出 token 全部完成且 `specialization_loads == []`。 [capture.py](../../../../src/python/prologue/host/acquisition/capture.py) · [latency_metrics.py](../../../../src/python/prologue/verification/autonomous/latency_metrics.py)
- TTFT 为实际提交到第一次 scheduler publication，另保留 `scheduler_ttft_ns`（ingress 到首次发布）。TPOT 为 `(last-first)/(output_tokens-1)`，单输出 token 的 TPOT 为 null。保留 `last_publication_ns`、`p95_ttft_ns`、`tokens_per_second`、总时长（相对测量 origin 的最后发布时刻），并按每次聚合指标报告三次重复的 median、min–max 与 CV%。单列启动时间、预热时间与采集 wall time。

#### 底向上 Decode 对账

对四个长 Decode 参考（Qwen3-8B TP2 的 c1 与 c4、Qwen3-8B TP4 c4、Mistral TP2 c4）以有证据的 batch、上下文和本地 rank 形状做逐步核算。按 36/32 层各自的 QKV/O、QK Norm/RoPE、KV 读写、Norm/残差、GateUp/Down、SwiGLU 和 TP collective 拓扑，累加已覆盖的串行设备服务，按通信完成的慢 rank 对齐。补列 Embedding 及其 AllReduce、final norm、LM Head、logits AllGather 与采样的覆盖情况。需要真实批次明细时单独用 `--batch-timing` 诊断或采用有来源的代表区间，基线使用原三次 `--latency-only`。将步级估计按请求经历的 Decode 步归集，与 `tpot_ns` 对账，列出缺项、融合、重叠、缓存与 Host 残差。并发或上下文实际分布不明时报告条件区间，不将整段请求 TPOT 当成单个 kernel 串行时间。

## 四、顺序与资源记录

| 顺序 | 执行内容 | 当步保留的证据 |
| --- | --- | --- |
| 1 | 环境指纹、Exp 4A、Exp 3B 归档诊断（CPU） | 镜像和输入哈希，模板/执行结果与 archive 样本路径 |
| 2 | 微实验 0 与 Exp 1A–1D（NPU 0） | 缓存曲线、算子小试与全矩阵，设备时间、布局及资源占用 |
| 3 | Exp 1E、2A、2B（选定物理卡组） | rank 与 NUMA 映射，通信、搬运和满机温频记录 |
| 4 | Exp 3A、3B 真机受控扫描 | Embedding 局部性及 Host 调用/队列原始证据 |
| 5 | Exp 4B（按场景和重复运行） | 输入冻结清单，八场景三次参考和尝试日志 |
| 6 | CPU 物理拟合、对账与报告 | 训练/留出边界、实测支持域、共享档位建议及可复查索引 |

先小试一个计算形状、一组通信和一个短 capture 确认 API、计时和输出，再用实测初始化/预热/采集耗时估算其余预算，按容器实际占用汇总卡秒。参考在选定物理卡组上串行录制，录制期间避开共享 NUMA 的并发及满机探针。

## 五、交付与自检

`/home/prologue/data/physics-probing/phase1/` 下保留 `manifest.json`、`scripts/`、`inputs/`、`cache/`、`raw/`、`preflight/` 和 `references/`。manifest 记录硬件/固件/驱动、镜像完整 ID 和 ABI、引擎哈希、NUMA 绑核与内存策略、预热/测量参数、随机种子及原始资产路径。`preflight/` 按场景和 release 存证，`references/` 按场景/重复保留正式 capture 与指标。

`phase1/report.md` 提供以下六项交接：

1. 硬件、缓存拐点、冷/热比、多卡偏移及 NUMA 搬运差异的证据与局限。
2. 四个物理假设的实测结论（GEMM 分区与留出误差、Attention 长度及偏斜、Embedding 词表残差、多卡负载偏移）。
3. 原语名、真实算子路径、物理工作量和有效特征、候选模型族/分段，以及 Tier 1 跨模型硬件共享、Tier 2 同拓扑共享、Tier 3 本模型/配置独享的实测依据。覆盖不足的档位标记待验证，明确域内插值及域外物理外推边界。
4. Host 区间的调用/发射碎片统计、可辨识的驱动轴及 Phase 3 可复用的观测边界。
5. 四场 Decode 的逐步对账与实测残差区间，附计算依据、遗漏项和支持域。
6. 八场参考及 CPU 预检矩阵，列绝对路径、输入哈希、镜像、部署、每次指标与重复波动。保留首模板缺口及未完成或非稳态录制的状态。

Step 4 用 `git status --short` 确认主仓 `src/`、`example/`、`docker/`、`CMakeLists.txt`、`third_party/` 零改动且受控目录仅新增/更新 `phase1/report.md`，逐项回查报告引用的原始产物、全部采纳参考的请求完整性与 `specialization_loads == []`、以及冷/热标记，供 Step 5/6 复核。
