# Phase 1 实测报告 · p1-impl-gpt-r2

基线为 physics-modeling-and-modernization@96b518f。当前有 24/24 次正式独立参考。

## 1. 硬件、测量与有效缓存

本机 8 张 Ascend 910B3（IT21HMDC_Bin6），每卡 HBM 65536 MiB，驱动 25.3.rc1，固件 7.8.0.2.212。不同卡对为 HCCS。NPU 0/1、2/3、4/5、6/7 分别位于 NUMA 6、4、0、2。绑核复用 WorkerPlacement 的 12 CPU 范围，内存为 MPOL_BIND。 [板卡指纹](/home/prologue/data/physics-probing/phase1/raw/npu-board.txt) [拓扑](/home/prologue/data/physics-probing/phase1/raw/npu-topology.txt) [处理器和 NUMA](/home/prologue/data/physics-probing/phase1/raw/platform.txt)

独立探针和真机录制使用 Ascend runtime。CPU 控制面和建模使用 runc、network none。真机镜像为 prologue-sglang:stage2-packet-restricted，Python 3.11.15、PyTorch 2.10.0+cpu、torch_npu 2.10.0、CANN 9.0.0。控制面 prologue-control:stage2-qualified-hooks，建模 prologue-modeling:ubuntu24.04。 [镜像完整 ID](/home/prologue/data/physics-probing/phase1/raw/images.txt) [Python 和 CANN ABI](/home/prologue/data/physics-probing/phase1/raw/source-abi.txt) [引擎 SHA-256](/home/prologue/data/physics-probing/phase1/raw/baseline.sha256)

已结束容器共 34456.6 卡秒，独立探针 5947.0，正式入口 及小试 28509.6。设备计时使用 torch.npu.Event，保存 Host wall 和逐窗口数据。默认预热 16 次、32 个窗口，计算每窗口通常 8 次，校准 64 次，同步拷贝和通信 1 次。带 lead 的 wall 包含窗口前排队操作。 [清单、绑核、种子和产物](/home/prologue/data/physics-probing/phase1/manifest.json)

| 设备中位数 µs | 64 MiB | 96 MiB | 128 MiB | 192 MiB | 256 MiB | 512 MiB | 1024 MiB |
| --- | --- | --- | --- | --- | --- | --- | --- |
| cache 256 | 3.569 | 3.781 | 4.013 | 4.070 | 4.104 | 4.097 | 3.953 |
| cache 512 | 4.052 | 4.096 | 4.081 | 4.727 | 5.178 | 5.154 | 4.952 |
| cache_copy 1 | 4.018 | 4.175 | 4.338 | 4.387 | 4.422 | 4.411 | 4.326 |
| cache_copy 4 | 5.398 | 5.393 | 5.405 | 6.042 | 6.725 | 6.928 | 6.746 |

小 GEMM 和 1 MiB 连续拷贝在 64–128 MiB 上升，2 MiB GEMM 和 4 MiB 拷贝的转折延伸到 128–256 MiB。有效工作集随核变化。采用 512 MiB 冷轮换目标，hot 使用固定地址。逐元素和 Embedding 冷组先排队一段 512 MiB 独立读取来驱逐旧数据，热组在共同 lead 后预热同一地址。初始校准被宿主发射限制，排队后才分辨出拐点。 [排队校准](/home/prologue/data/physics-probing/phase1/raw/cache-queued/rank-0.jsonl) [初始对照](/home/prologue/data/physics-probing/phase1/raw/cache-r3/rank-0.jsonl)

## 2. 四个物理假设与逐元素对照

### Dense GEMM

Qwen TP2/4 冷组 190 点。以训练误差选择 M=128 分段，对比加性模型和竞争 roofline。FLOPs 为 2*M*N*K，权重 2*N*K 字节，激活读写 2*M*(N+K) 字节。同一 N、K 的重复实测单列，留出组按模型和 TP 报告。

| 组 | 候选 | 全部 n | 中位 / p95 % | 轴范围内 n | 范围内中位 / p95 % |
| --- | --- | --- | --- | --- | --- |
| holdout | linear | 293 | 10.13 / 52.09 | 181 | 7.23 / 18.77 |
| holdout | roofline | 293 | 13.38 / 70.45 | 210 | 9.89 / 36.73 |
| holdout | split_low | 163 | 13.68 / 61.74 | 103 | 9.10 / 16.29 |
| holdout | split_high | 130 | 5.99 / 34.48 | 60 | 3.68 / 13.99 |
| repeated_geometry | linear | 88 | 7.04 / 18.63 | 88 | 7.04 / 18.63 |
| repeated_geometry | roofline | 88 | 7.71 / 30.24 | 88 | 7.71 / 30.24 |
| repeated_geometry | split_low | 48 | 7.03 / 19.69 | 48 | 7.03 / 19.69 |
| repeated_geometry | split_high | 40 | 5.41 / 13.63 | 40 | 5.41 / 13.63 |
| mistral-tp2 | linear | 51 | 8.53 / 21.94 | 50 | 8.64 / 22.25 |
| mistral-tp2 | roofline | 51 | 11.86 / 38.25 | 50 | 12.41 / 38.40 |
| mistral-tp2 | split_low | 31 | 11.46 / 15.16 | 31 | 11.46 / 15.16 |
| mistral-tp2 | split_high | 20 | 5.45 / 12.73 | 10 | 4.82 / 13.90 |
| mistral-tp4 | linear | 44 | 8.27 / 18.40 | 44 | 8.27 / 18.40 |
| mistral-tp4 | roofline | 44 | 9.65 / 34.88 | 44 | 9.65 / 34.88 |
| mistral-tp4 | split_low | 24 | 9.45 / 16.48 | 24 | 9.45 / 16.48 |
| mistral-tp4 | split_high | 20 | 3.29 / 14.07 | 20 | 3.29 / 14.07 |
| moe-tp4 | linear | 66 | 42.47 / 71.85 | 0 | — / — |
| moe-tp4 | roofline | 66 | 57.30 / 86.54 | 15 | 13.38 / 63.82 |
| moe-tp4 | split_low | 36 | 47.99 / 75.79 | 0 | — / — |
| moe-tp4 | split_high | 30 | 17.72 / 41.11 | 0 | — / — |
| qwen-tp1 | linear | 66 | 8.92 / 18.20 | 65 | 9.00 / 18.20 |
| qwen-tp1 | roofline | 66 | 9.59 / 36.86 | 65 | 9.45 / 36.88 |
| qwen-tp1 | split_low | 36 | 9.29 / 15.65 | 36 | 9.29 / 15.65 |
| qwen-tp1 | split_high | 30 | 4.01 / 13.31 | 20 | 4.35 / 13.02 |
| qwen-tp8 | linear | 66 | 6.89 / 50.33 | 22 | 4.49 / 8.41 |
| qwen-tp8 | roofline | 66 | 8.57 / 64.28 | 36 | 6.40 / 22.52 |
| qwen-tp8 | split_low | 36 | 5.22 / 52.42 | 12 | 4.50 / 5.86 |
| qwen-tp8 | split_high | 30 | 7.49 / 25.88 | 10 | 2.72 / 21.55 |

Qwen TP2 GateUp 的 M=128→160 耗时 105.06→161.21 µs。同 M/N/K 的 Mistral/Qwen 冷组 88 对，实测比 1.0000 [0.9940, 1.0270]。训练权重范围 8–593.5 MiB。MoE 的 0.5–5 MiB 全部越界。Dense 冷/热比 1.48 [0.60, 3.37]，CV 33.58%。小权重 MoE O 的热组慢于冷组，原协议热组有额外预置调用，当前证据不足以将倒挂归因于缓存。保留该异常及队列协议边界。 [Dense 原始测点](/home/prologue/data/physics-probing/phase1/raw/dense/rank-0.jsonl) [系数和支持域](/home/prologue/data/physics-probing/phase1/raw/frozen-coefficients.json) [留出与重复测点](/home/prologue/data/physics-probing/phase1/raw/micro-analysis.json)

### Paged Attention

FA3 使用 page_size=16。以下拟合的是 API 窗口包络，包括 FA3 内部同步及 CPU 时间。训练头型为 TP2/4，头型留出为 TP1/8 及 MoE，两者均使用 uniform。偏斜以等总量实测单列。

| 包络候选 | 留出 n | 绝对误差中位 / p95 % | 截距 µs | 零系数 |
| --- | --- | --- | --- | --- |
| decode-False | 144 | 2.67 / 18.22 | 429.87 | — |
| decode-True | 144 | 2.67 / 18.22 | 429.87 | members、max_context_times_kv_heads |
| extend-False | 288 | 0.52 / 1.41 | 16219.31 | kv_bytes |
| extend-True | 288 | 0.52 / 1.40 | 16218.19 | kv_bytes、max_context_times_kv_heads |

B=4、Hq/Hkv=16/4 的 Decode 在 0.5–64 MiB 范围为 433.8–445.1 µs。Decode 附加的成员数、最长上下文头数系数均为零，只说明 uniform 包络拟合未辨识这两轴。B=32、Hq/Hkv=32/8 的 128–1024 MiB 进入上升区，256 MiB 以上相邻点增量 2.26–2.30 µs/MiB。该增量是大工作集的物理带宽线索，缺乏小工作集独立设备核延迟。

原生 TP2 的逐层轨迹中，Prefill attention 作用域 18.66 ms，调用线程最长连续在核运行 16.96 ms。Decode 作用域 876.2 µs，在 +444.2、+567.8 µs 出现流同步及紧随的 memcpy。Extend-False 的 ~16.2 ms 截距稀释相对误差，KV 系数为零。同步活动与包络说明 ~430 µs Decode 地板和 ~16 ms Extend 地板均不可作为设备启动项。 [原生作用域记录](/home/prologue/data/physics-probing/phase1/raw/host/host-prompt-32/controlled/attempts/1/source/instances/0/timing/rank-0/record.json) [线程和同步片段](/home/prologue/data/physics-probing/phase1/raw/fa3-host-evidence.json)

等总长度非均匀组相对均匀组 0.991–1.056，共 30 对。 [Decode FA3 扫描](/home/prologue/data/physics-probing/phase1/raw/attention/rank-0.jsonl) [Extend FA3 扫描](/home/prologue/data/physics-probing/phase1/raw/attention-extend/rank-0.jsonl)

| CANN 冷组 | B / q / ctx | 页大小 | query 形状 | 事件中位 µs |
| --- | --- | --- | --- | --- |
| decode | 4 / 1 / 128 | 16 | [4, 16, 128] | 70.06 |
| decode | 4 / 1 / 2048 | 16 | [4, 16, 128] | 106.33 |
| extend | 1 / 128 / 128 | 128 | [128, 2048] | 151.80 |
| extend | 2 / 256 / 1280 | 128 | [512, 2048] | 218.63 |

| Extend 数值对照 B / q / ctx | 页大小 | 通过 | max abs CANN−FA3 | RMSE | max abs CANN−FP32 SDPA |
| --- | --- | --- | --- | --- | --- |
| 1 / 128 / 128 | 16 | False | 1.000000 | 0.126782 | 1.000000 |
| 2 / 256 / 1280 | 16 | False | 0.086914 | 0.019731 | 0.086838 |
| 1 / 128 / 128 | 128 | True | 0.000000 | 0.000000 | 0.002589 |
| 2 / 256 / 1280 | 128 | True | 0.000488 | 0.000031 | 0.000330 |

原生 CANN Extend 使用二维 query/out 与 BF16 上三角 mask。两组 page_size=16 的数值比较失败，因此只采用 page_size=128 的通过测点，页大小 16 的 Extend fallback 留作覆盖缺口。CANN Decode 使用三维 query/out，无 lead 的窗口 settle=0。KV 写每窗口先执行 512 MiB 独立 D2D 读驱逐，再单次更新实际 slot。metadata 以 batch 上传为合成对照，Extend 另包含 query 长度转换及 .max().item()，Decode 仅上传。两相位 metadata 事件中位分别为 Decode 250.55 µs、Extend 741.48 µs。这些元数据窗口不用于逐层 Decode 累加。 [修正后的写入及元数据](/home/prologue/data/physics-probing/phase1/raw/r2-attention/rank-0.jsonl) [CANN fallback 与等价核验](/home/prologue/data/physics-probing/phase1/raw/r2-cann/rank-0.jsonl) [上游 ATB 探针的 128 页大小与 mask](https://github.com/Ascend/op-plugin/blob/master/test/test_custom_ops/test_atb_flash_attention_qlens.py)

### Grouped GEMM

| 分布 | 计数向量 | 对数 | 相对均匀 Δ 范围 % | 单专家最大行范围 | 模型残差中位 % | 轴范围内 n |
| --- | --- | --- | --- | --- | --- | --- |
| hot50 | duplicates | 13 | -1.22…0.32 | 1–4096 | 4.35 | 13 |
| hot50 | distinct | 42 | -15.33…17.54 | 4–2048 | 3.92 | 42 |
| hot80 | duplicates | 13 | -1.56…0.23 | 1–4096 | 3.73 | 13 |
| hot80 | distinct | 42 | -8.21…28.70 | 5–3277 | 4.78 | 42 |

FRACTAL_NZ 的均匀组训练使用有效专家数和本地路由。重复向量仅反映重复性。真实偏斜的等路由、等有效专家组包括 4096 行、32 专家，峰值 128→2048→3277 行，与均匀相比延迟分别增加约 17.5% 和 28.7%。峰值是偏斜证据，现有组不足以确定独立的峰值系数。 [NZ 原始记录](/home/prologue/data/physics-probing/phase1/raw/moe-direct/rank-0.jsonl) [ND 对照](/home/prologue/data/physics-probing/phase1/raw/moe/rank-0.jsonl)

### Norm、SwiGLU 与融合 RoPE

| 原语 | 训练点 | 启动 µs | µs/MiB | 线性训练误差中位 / p95 % | 按 M 留出 n / 中位 / p95 % |
| --- | --- | --- | --- | --- | --- |
| rms | 16 | 2.90 | 1.80 | 20.15 / 45.01 | 12 / 22.59 / 46.05 |
| add_rms | 16 | 2.58 | 1.50 | 20.52 / 47.95 | 12 / 20.28 / 47.55 |
| swiglu | 32 | 3.24 | 1.19 | 18.38 / 52.58 | 24 / 17.84 / 51.52 |

| 模型 | M | separate / fused 中位与范围 |
| --- | --- | --- |
| qwen | 1 | 4.11 [3.55, 5.27]，CV 15.05% |
| qwen | 16 | 6.98 [5.43, 7.51]，CV 10.53% |
| qwen | 64 | 5.28 [2.83, 8.58]，CV 39.45% |
| qwen | 256 | 2.58 [1.14, 4.64]，CV 48.96% |
| qwen | 1024 | 1.05 [0.47, 2.08]，CV 54.03% |
| qwen | 4096 | 0.48 [0.28, 0.92]，CV 44.73% |
| mistral | 1 | 2.51 [2.40, 2.62]，CV 4.32% |
| mistral | 16 | 3.47 [3.44, 3.50]，CV 0.98% |
| mistral | 64 | 3.20 [2.90, 3.49]，CV 9.30% |
| mistral | 256 | 1.69 [1.38, 1.99]，CV 18.08% |
| mistral | 1024 | 0.82 [0.65, 1.00]，CV 21.30% |
| mistral | 4096 | 0.53 [0.44, 0.63]，CV 17.19% |

EW 冷/热 1.11 [0.99, 1.75]，CV 14.45%，RoPE 与 epsilon=1e-5 norm 组 1.08 [0.94, 1.54]，CV 8.51%。冷、热均用相同两段 GEMM lead 和一次计时调用。热组预热同址，冷组读过无关 512 MiB。字节线性模型使用 M=4/64/1024 的独立留出。融合收益随 M 和头型变化，分离和融合各有物理适用域。 [EW 原始测点](/home/prologue/data/physics-probing/phase1/raw/r2-ew/rank-0.jsonl) [RoPE 原始测点](/home/prologue/data/physics-probing/phase1/raw/r2-rope/rank-0.jsonl)

### Embedding 词表和局部性

| 路径 | Mistral 留出 n | 绝对误差中位 / p95 % | 零系数 |
| --- | --- | --- | --- |
| tp1 | 14 | 25.44 / 52.27 | table_bytes |
| tp_local | 84 | 9.29 / 19.87 | row_bytes、table_bytes |

| 词表 | TP | ID 分布 | shard | 相对 Qwen 同配置中位 [min, max] |
| --- | --- | --- | --- | --- |
| mistral | 1 | uniform | first | 0.97 [0.87, 0.99]，CV 3.93% |
| mistral | 1 | zipf | first | 0.95 [0.80, 1.00]，CV 7.09% |
| mistral | 2 | uniform | first | 0.99 [0.97, 1.04]，CV 2.27% |
| mistral | 2 | uniform | last | 1.00 [0.97, 1.03]，CV 1.95% |
| mistral | 2 | zipf | first | 0.99 [0.97, 1.00]，CV 1.25% |
| mistral | 2 | zipf | last | 1.00 [0.97, 1.00]，CV 1.38% |
| mistral | 4 | uniform | first | 1.00 [0.97, 1.06]，CV 3.02% |
| mistral | 4 | uniform | last | 1.00 [0.96, 1.08]，CV 3.78% |
| mistral | 4 | zipf | first | 1.00 [0.97, 1.08]，CV 3.36% |
| mistral | 4 | zipf | last | 1.01 [0.97, 1.06]，CV 3.04% |
| mistral | 8 | uniform | first | 1.00 [0.99, 1.03]，CV 1.04% |
| mistral | 8 | uniform | last | 1.00 [0.99, 1.03]，CV 1.07% |
| mistral | 8 | zipf | first | 1.00 [0.99, 1.02]，CV 0.75% |
| mistral | 8 | zipf | last | 1.00 [0.99, 1.02]，CV 0.94% |
| synthetic | 1 | uniform | first | 1.03 [0.99, 1.26]，CV 8.99% |
| synthetic | 1 | zipf | first | 1.00 [0.98, 1.01]，CV 0.86% |
| synthetic | 2 | uniform | first | 0.99 [0.94, 1.00]，CV 1.84% |
| synthetic | 2 | uniform | last | 0.99 [0.97, 1.01]，CV 1.49% |
| synthetic | 2 | zipf | first | 0.99 [0.98, 1.02]，CV 1.41% |
| synthetic | 2 | zipf | last | 0.99 [0.97, 1.00]，CV 1.27% |
| synthetic | 4 | uniform | first | 1.00 [0.97, 1.10]，CV 4.46% |
| synthetic | 4 | uniform | last | 1.01 [0.97, 1.12]，CV 4.91% |
| synthetic | 4 | zipf | first | 1.00 [0.98, 1.13]，CV 4.72% |
| synthetic | 4 | zipf | last | 1.00 [0.98, 1.10]，CV 4.27% |
| synthetic | 8 | uniform | first | 1.01 [0.99, 1.02]，CV 1.25% |
| synthetic | 8 | uniform | last | 1.01 [0.99, 1.02]，CV 1.05% |
| synthetic | 8 | zipf | first | 1.00 [0.97, 1.03]，CV 1.74% |
| synthetic | 8 | zipf | last | 1.00 [0.98, 1.03]，CV 1.58% |

| 词表（TP8, M=4096） | ID 分布 | shard | 命中 | 置零行 | 独立行 | 冷组 µs |
| --- | --- | --- | --- | --- | --- | --- |
| qwen | uniform | 0 | 516 | 3580 | 513 | 364.68 |
| qwen | uniform | 7 | 480 | 3616 | 471 | 362.23 |
| qwen | zipf | 0 | 3746 | 350 | 1208 | 247.49 |
| qwen | zipf | 7 | 27 | 4069 | 28 | 382.42 |
| mistral | uniform | 0 | 516 | 3580 | 490 | 368.93 |
| mistral | uniform | 7 | 480 | 3616 | 452 | 365.99 |
| mistral | zipf | 0 | 3663 | 433 | 909 | 251.28 |
| mistral | zipf | 7 | 35 | 4061 | 36 | 390.68 |
| synthetic | uniform | 0 | 516 | 3580 | 502 | 360.53 |
| synthetic | uniform | 7 | 480 | 3616 | 463 | 357.88 |
| synthetic | zipf | 0 | 3703 | 393 | 1058 | 245.50 |
| synthetic | zipf | 7 | 32 | 4064 | 33 | 378.34 |

TP1 为直接查表。TP>1 复用原生 ID 映射和 output mask，AllReduce 独立记录。表宽 4096，按 64 行 padding。拟合包含输出、独立行和本地表字节。首尾 shard 的 Zipf 命中差异同时改变置零负载和独立行，NNLS 的零系数没有辨识出独立字节代价。同文 tokenizer 对照缺少匹配 Mistral tokenizer。TP1 冷/热 1.12 [1.00, 4.59]，CV 56.57%。 TP-local 冷/热 1.07 [0.96, 1.16]，CV 4.43%。 [Embedding 原始测点](/home/prologue/data/physics-probing/phase1/raw/r2-embedding/rank-0.jsonl)

补测 3 行，原窗口存在 lead 提前完成。 [队列补测](/home/prologue/data/physics-probing/phase1/raw/r2-embedding-queue-retry/rank-0.jsonl)

### 同步多卡与满机持续负载

| 短时卡组 | 物理卡顺序 | GEMM M=4 的 rank 中位 µs | GEMM M=1024 的 rank 中位 µs | FA3 API 的 rank 中位 µs |
| --- | --- | --- | --- | --- |
| load-0 | 0 | 93.79 | 473.28 | 449.07 |
| load-2 | 2 | 94.87 | 472.36 | 423.98 |
| load-4 | 4 | 93.15 | 472.37 | 445.10 |
| load-01 | 0/1 | 93.55 / 93.46 | 473.69 / 474.55 | 476.06 / 446.85 |
| load-0123 | 0/1/2/3 | 94.56 / 92.47 / 93.82 / 93.89 | 473.66 / 474.25 / 473.52 / 476.69 | 447.22 / 474.52 / 461.98 / 469.98 |

| 满机阶段 | 原语 | 卡 0–7 中位 µs | 对同卡单跑 Δ%（0 / 2 / 4） |
| --- | --- | --- | --- |
| before | GEMM M=4 | 92.37 / 92.91 / 93.97 / 93.07 / 94.06 / 93.09 / 93.43 / 93.51 | -1.52 / -0.94 / 0.98 |
| before | GEMM M=1024 | 472.68 / 474.49 / 472.82 / 475.12 / 472.62 / 474.83 / 475.50 / 473.90 | -0.13 / 0.10 / 0.05 |
| before | FA3 API | 463.84 / 496.41 / 462.38 / 489.67 / 483.03 / 474.26 / 481.27 / 469.31 | 3.29 / 9.06 / 8.52 |
| during | GEMM M=4 | 92.49 / 92.82 / 93.90 / 93.10 / 93.90 / 93.17 / 93.36 / 93.56 | -1.40 / -1.02 / 0.80 |
| during | GEMM M=1024 | 472.74 / 474.39 / 472.87 / 475.24 / 472.76 / 474.70 / 475.53 / 473.91 | -0.11 / 0.11 / 0.08 |
| during | FA3 API | 463.30 / 477.50 / 474.18 / 463.92 / 468.85 / 473.20 / 475.72 / 477.07 | 3.17 / 11.84 / 5.34 |
| after | GEMM M=4 | 92.39 / 92.80 / 93.96 / 93.16 / 94.03 / 93.26 / 93.41 / 93.51 | -1.50 / -0.96 / 0.95 |
| after | GEMM M=1024 | 472.64 / 474.33 / 472.71 / 475.14 / 472.72 / 474.64 / 475.57 / 473.87 | -0.13 / 0.07 / 0.07 |
| after | FA3 API | 449.55 / 454.96 / 464.86 / 490.03 / 468.95 / 475.49 / 470.88 / 460.31 | 0.11 / 9.64 / 5.36 |

| 卡 | 混合负载秒 | 活动窗遥测点 | MHz | °C | W |
| --- | --- | --- | --- | --- | --- |
| 0 | 30.01 | 6 | 1800.0–1800.0 | 45.0–56.0 | 287.7–323.3 |
| 1 | 30.01 | 6 | 1800.0–1800.0 | 39.0–54.0 | 219.5–307.1 |
| 2 | 30.01 | 6 | 1800.0–1800.0 | 42.0–55.0 | 202.4–315.1 |
| 3 | 30.01 | 6 | 1800.0–1800.0 | 47.0–55.0 | 295.4–330.0 |
| 4 | 30.02 | 5 | 1800.0–1800.0 | 51.0–61.0 | 310.0–321.1 |
| 5 | 30.02 | 5 | 1800.0–1800.0 | 51.0–59.0 | 310.8–322.1 |
| 6 | 30.01 | 5 | 1800.0–1800.0 | 52.0–60.0 | 313.6–323.8 |
| 7 | 30.01 | 5 | 1800.0–1800.0 | 51.0–59.0 | 300.7–319.0 |

满机 5 段约 6 s 的连续混合负载包含两种 GEMM 和 FA3，每段末尾在同一工作阶段同步抽样，最后一段后立即再测。窗口起止与每卡遥测读出时间采用同一 Unix 时钟，期间窗口距最近遥测读出的中位 / 最大间隔 1311.96 / 2970.13 ms。活动窗采样频率范围 1800–1800 MHz，未观测到降频。同卡 GEMM 偏移小于 FA3 API 包络偏移。FA3 包含同步宿主，现有测量无法独立归因共享资源或 Host 竞争。 [满机逐 rank 窗口与遥测](/home/prologue/data/physics-probing/phase1/raw/r2-load-full) [时间对齐和同卡比值](/home/prologue/data/physics-probing/phase1/raw/micro-analysis.json)

## 3. 原语、物理驱动量和共享候选

| 原语 | 原生路径 | 工作量及条件 | Phase 2 交接 |
| --- | --- | --- | --- |
| Dense GEMM | F.linear / torch.matmul（LM Head） | 权重与激活字节、FLOPs、M 分段 | Tier 1 同形状重复支持共享。TP8 和小权重 MoE 越界需要独立验证 |
| Grouped GEMM | npu_grouped_matmul → swiglu_quant → npu_grouped_matmul | 路由数、有效专家、最大组负载和实际触达字节 | Tier 3 暂限测得的 NZ 几何和路由范围。真实偏斜尾部可达 +28.7% |
| Paged Attention | flash_attn_with_kvcache / CANN fallback | KV、最长上下文、成员、本地头和因果 pair | Tier 3 的 FA3 API 条件包络。独立设备核及 page16 CANN Extend 待验证 |
| Norm、SwiGLU、RoPE | npu_rms_norm、npu_add_rms_norm、npu_swiglu、split_qkv_rmsnorm_rope | 形状、epsilon、字节斜率和启动项 | Tier 1 候选，受 epsilon、布局、M 和融合交叉范围约束 |
| TP 和 PP | HCCL AllReduce、AllGather、ReduceScatter、isend/irecv | 输入/输出/分片字节、最慢 rank、启动项、分段带宽 | Tier 2，卡 0/1 与 0/2 分拟合，P2P 链路分开 |
| EP 变长交换 | all_to_all_single | 总行数、本地行、对端峰值与热点方向 | Tier 2 候选，DeepEP 路由和重排待独立验证 |
| 搬运 | Tensor.copy_ | 载荷、NUMA、pinned/pageable、提交与完成 | D2D 冷组三卡 Tier 1 候选。H2D/D2H 按 NUMA 与 pinned/pageable 划分 Tier 2 |
| Embedding | 原生 ID 和 mask、F.embedding、output mask | 本地表、访问行、输出字节和局部性 | Tier 3，按 TP 路径和 shard 局部性。零系数未识别独立词表代价 |
| Host | scheduler 调用、dispatch、enqueue/dequeue | 成员、输入、ctx、KV 页、线程与调用坐标 | Tier 3，按原生功能和线程语义 |

插值限实际同类别测点及支持域。各轴 min–max 只给出轴向范围。超出范围的物理外推单独标记，以可解释的字节和 FLOPs 检查斜率。无实测的路径、布局和拓扑保留证据缺口。

## 4. 通信、搬运和 Host

### HCCL、EP 与 P2P

| 组 | 原语 | 每 rank 字节或总行 | 模式 | 最慢 rank 中位 µs |
| --- | --- | --- | --- | --- |
| ep-0123 | ep | 1024 | receive | 124.86 |
| ep-0123 | ep | 1024 | send | 120.90 |
| ep-0123 | ep | 1024 | uniform | 105.29 |
| ep-0123 | ep | 4096 | receive | 222.36 |
| ep-0123 | ep | 4096 | send | 222.78 |
| ep-0123 | ep | 4096 | uniform | 149.30 |
| hccl-01 | all_gather | 4096 |  | 38.17 |
| hccl-01 | all_gather | 67108864 |  | 3598.09 |
| hccl-01 | all_reduce | 4096 |  | 38.09 |
| hccl-01 | all_reduce | 67108864 |  | 3268.40 |
| hccl-01 | reduce_scatter | 4096 |  | 39.45 |
| hccl-01 | reduce_scatter | 67108864 |  | 1947.65 |
| hccl-0123 | all_gather | 4096 |  | 99.20 |
| hccl-0123 | all_gather | 67108864 |  | 3745.38 |
| hccl-0123 | all_reduce | 4096 |  | 75.36 |
| hccl-0123 | all_reduce | 67108864 |  | 1760.55 |
| hccl-0123 | reduce_scatter | 4096 |  | 86.37 |
| hccl-0123 | reduce_scatter | 67108864 |  | 1040.89 |
| hccl-01234567 | all_gather | 4096 |  | 83.03 |
| hccl-01234567 | all_gather | 67108864 |  | 3780.58 |
| hccl-01234567 | all_reduce | 4096 |  | 78.24 |
| hccl-01234567 | all_reduce | 67108864 |  | 998.88 |
| hccl-01234567 | reduce_scatter | 4096 |  | 82.46 |
| hccl-01234567 | reduce_scatter | 67108864 |  | 584.41 |
| hccl-02 | all_gather | 4096 |  | 39.91 |
| hccl-02 | all_gather | 67108864 |  | 3599.67 |
| hccl-02 | all_reduce | 4096 |  | 49.11 |
| hccl-02 | all_reduce | 67108864 |  | 3253.78 |
| hccl-02 | reduce_scatter | 4096 |  | 45.99 |
| hccl-02 | reduce_scatter | 67108864 |  | 1926.73 |
| p2p-45 | p2p | 8192 |  | 45.90 |
| p2p-45 | p2p | 65536 |  | 60.58 |
| p2p-45 | p2p | 524288 |  | 91.74 |
| p2p-45 | p2p | 4194304 |  | 253.03 |
| p2p-45 | p2p | 33554432 |  | 1718.38 |
| p2p-56 | p2p | 8192 |  | 40.69 |
| p2p-56 | p2p | 65536 |  | 37.10 |
| p2p-56 | p2p | 524288 |  | 67.18 |
| p2p-56 | p2p | 4194304 |  | 234.15 |
| p2p-56 | p2p | 33554432 |  | 1715.76 |

最慢 rank 按每次通信窗口取最大。AllReduce 以每 rank 输入/输出字节计。AllGather 以输入分片计，TP8 的 64 MiB 输入分片对应每 rank 512 MiB 输出。ReduceScatter 以每 rank 输入计，TP8 的 64 MiB 输入对应 8 MiB 输出分片。分段斜率按这些载荷口径折算为有效速率。EP 每行 BF16 2048 元素（4096 B），表中使用全组总行数，self-copy 和对端峰值见 rank 记录。

| 组 | 原语 / 模式 | 训练分界（字节或总行） | 低 / 高启动 µs | 低 / 高斜率 | 留出中位误差低 / 高 % |
| --- | --- | --- | --- | --- | --- |
| hccl-01 | all_gather | 262144 | 39.46 / 51.73 | 27.76 GB/s / 19.04 GB/s | 1.10 / 1.81 |
| hccl-01 | all_reduce | 262144 | 38.13 / 73.50 | 4.56 GB/s / 21.21 GB/s | 4.99 / 3.92 |
| hccl-01 | reduce_scatter | 1048576 | 41.16 / 66.16 | 13.82 GB/s / 35.97 GB/s | 8.86 / 0.98 |
| hccl-0123 | all_gather | 262144 | 91.48 / 86.13 | 77.83 GB/s / 18.63 GB/s | 4.50 / 1.34 |
| hccl-0123 | all_reduce | 65536 | 74.33 / 87.40 | 5.62 GB/s / 39.15 GB/s | 1.68 / 3.00 |
| hccl-0123 | reduce_scatter | 1048576 | 76.05 / 92.08 | 90.72 GB/s / 72.80 GB/s | 7.07 / 4.05 |
| hccl-01234567 | all_gather | 1048576 | 82.39 / 83.09 | 14.39 GB/s / 18.32 GB/s | 6.41 / 1.15 |
| hccl-01234567 | all_reduce | 262144 | 81.50 / 120.10 | 11.93 GB/s / 73.27 GB/s | 6.65 / 4.97 |
| hccl-01234567 | reduce_scatter | 262144 | 81.64 / 87.74 | 26.02 GB/s / 131.49 GB/s | 2.96 / 3.38 |
| hccl-02 | all_gather | 16384 | 35.98 / 45.28 | 1.04 GB/s / 19.60 GB/s | 4.41 / 6.35 |
| hccl-02 | all_reduce | 262144 | 49.45 / 56.66 | 26.58 GB/s / 21.33 GB/s | 10.46 / 0.85 |
| hccl-02 | reduce_scatter | 262144 | 48.07 / 55.94 | 100.77 GB/s / 36.54 GB/s | 14.79 / 2.41 |

| 组 | 原语 / 模式 | 单段启动 µs | 单段斜率 | 留出中位误差 % |
| --- | --- | --- | --- | --- |
| ep-0123 | ep receive | 91.98 | 0.0349 µs/行 | 4.01 |
| ep-0123 | ep send | 92.78 | 0.0361 µs/行 | 5.10 |
| ep-0123 | ep uniform | 95.66 | 0.0122 µs/行 | 2.47 |
| p2p-45 | p2p | 49.21 | 19.16 GB/s | 9.54 |
| p2p-56 | p2p | 40.45 | 19.97 GB/s | 12.42 |

同 NUMA 的卡 0→1 与跨 NUMA 的卡 0→2 分别拟合。分界来自独立交替训练载荷的误差最小点，仅作算法转换候选。EP 同总量的 uniform、hot send、hot receive 分列。该证据覆盖变长 HCCL 搬运，DeepEP 实际路由、重排与融合仍缺覆盖。 [传输拟合、留出、局部增量及 EP 同总量差值](/home/prologue/data/physics-probing/phase1/raw/transport-analysis.json)

### D2D 和跨 NUMA 拷贝

| 物理卡 | 缓存 | ≤256 KiB 中位 / IQR / p95 µs | 大载荷拟合启动 µs | 大载荷拟合 GB/s | 64 / 256 MiB 事件 µs | 64 / 256 MiB 读写 GB/s |
| --- | --- | --- | --- | --- | --- | --- |
| 0 | hot | 0.78 / 0.21 / 1.11 | 4.02 | 5088.12 GB/s | 30.40 / 427.94 | 4415.06 / 1254.55 |
| 0 | cold | 0.76 / 0.20 / 1.11 | 3.05 | 1271.13 GB/s | 108.64 / 427.62 | 1235.44 / 1255.49 |
| 2 | hot | 0.83 / 0.18 / 1.11 | 4.21 | 5565.20 GB/s | 28.33 / 428.06 | 4737.65 / 1254.20 |
| 2 | cold | 0.78 / 0.17 / 1.11 | 3.01 | 1265.38 GB/s | 109.08 / 429.16 | 1230.45 / 1250.98 |
| 4 | hot | 0.78 / 0.18 / 1.12 | 4.08 | 5340.79 GB/s | 29.21 / 427.75 | 4594.92 / 1255.10 |
| 4 | cold | 0.78 / 0.21 / 1.10 | 2.80 | 1231.57 GB/s | 111.78 / 430.55 | 1200.73 / 1246.94 |

D2D 统一排队与单次窗口。热组同址，冷组使用 512 MiB 独立读驱逐。按读写合计 2×载荷计带宽。小拷贝启动和大拷贝带宽分开看，热组 64 MiB 的有效带宽受 L2 影响。Phase 2 的 HBM 斜率使用冷组。 [卡 0 队列验证](/home/prologue/data/physics-probing/phase1/raw/r2-d2d-0/rank-0.jsonl) [卡 2](/home/prologue/data/physics-probing/phase1/raw/r2-d2d-2/rank-0.jsonl) [卡 4](/home/prologue/data/physics-probing/phase1/raw/r2-d2d-4/rank-0.jsonl)

| 卡/NUMA | 路径 | 非阻塞 Host 缓冲 | MiB | 抽样页节点 | 事件 µs | wall µs | wall GB/s |
| --- | --- | --- | --- | --- | --- | --- | --- |
| copy-0-0 | h2d | pageable | 64 | [0, 0, 0] | 3194.93 | 3282.18 | 20.45 |
| copy-0-0 | d2h | pageable | 64 | [0, 0, 0] | 3368.62 | 3452.11 | 19.44 |
| copy-0-0 | d2h | pageable | 256 | [0, 0, 0] | 12969.35 | 13084.66 | 20.52 |
| copy-0-0 | h2d | pinned | 64 | [-14, -14, -14] | 3416.86 | 3918.00 | 17.13 |
| copy-0-0 | d2h | pinned | 64 | [-14, -14, -14] | 3033.02 | 3506.43 | 19.14 |
| copy-0-4 | h2d | pageable | 64 | [4, 4, 4] | 3215.00 | 3319.51 | 20.22 |
| copy-0-4 | d2h | pageable | 64 | [4, 4, 4] | 3390.08 | 3487.14 | 19.24 |
| copy-0-4 | d2h | pageable | 256 | [4, 4, 4] | 12958.45 | 13064.78 | 20.55 |
| copy-0-4 | h2d | pinned | 64 | [-14, -14, -14] | 3648.50 | 5132.58 | 13.08 |
| copy-0-4 | d2h | pinned | 64 | [-14, -14, -14] | 3355.23 | 4833.23 | 13.88 |
| copy-0-6 | h2d | pageable | 64 | [6, 6, 6] | 2917.74 | 2998.82 | 22.38 |
| copy-0-6 | d2h | pageable | 64 | [6, 6, 6] | 2549.01 | 2631.29 | 25.50 |
| copy-0-6 | d2h | pageable | 256 | [6, 6, 6] | 9610.29 | 9704.34 | 27.66 |
| copy-0-6 | h2d | pinned | 64 | [-14, -14, -14] | 3392.70 | 3905.35 | 17.18 |
| copy-0-6 | d2h | pinned | 64 | [-14, -14, -14] | 3336.86 | 4790.40 | 14.01 |
| copy-2-4 | h2d | pageable | 64 | [4, 4, 4] | 2921.49 | 3004.47 | 22.34 |
| copy-2-4 | d2h | pageable | 64 | [4, 4, 4] | 2563.03 | 2644.46 | 25.38 |
| copy-2-4 | d2h | pageable | 256 | [4, 4, 4] | 9588.09 | 9674.97 | 27.75 |
| copy-2-4 | h2d | pinned | 64 | [-14, -14, -14] | 3399.81 | 3895.41 | 17.23 |
| copy-2-4 | d2h | pinned | 64 | [-14, -14, -14] | 3006.89 | 3499.30 | 19.18 |
| copy-4-0 | h2d | pageable | 64 | [0, 0, 0] | 2927.24 | 3012.77 | 22.27 |
| copy-4-0 | d2h | pageable | 64 | [0, 0, 0] | 2562.75 | 2645.93 | 25.36 |
| copy-4-0 | d2h | pageable | 256 | [0, 0, 0] | 9590.47 | 9676.24 | 27.74 |
| copy-4-0 | h2d | pinned | 64 | [-14, -14, -14] | 3401.80 | 3905.42 | 17.18 |
| copy-4-0 | d2h | pinned | 64 | [-14, -14, -14] | 3032.26 | 3509.49 | 19.12 |

固定物理卡 0、绑核不变时，pageable 64 MiB 非阻塞 D2H 的远端 NUMA 4/0 wall 增加约 31–33%，256 MiB 也出现惩罚。相邻本地卡对照接近。Pinned 页的 move_pages 返回 -14（-EFAULT），因此物理页驻留未知。按 API 和放置分别建模。wall 包含 staging，完整同步/非阻塞扫点见原始数据。 [搬运装置与全扫点](/home/prologue/data/physics-probing/phase1/raw/transport-analysis.json)

### Host 调用与发射碎片

| 发布成本库 | Host 模型数 | 常见轴和条数 |
| --- | --- | --- |
| qwen8-tp4 | 3958 | constant (2588)、batch.members (793)、batch.query_tokens (253)、parameter.extent_0 (87) |
| qwen8-tp8 | 7882 | constant (5325)、batch.members (1665)、batch.query_tokens (382)、parameter.extent_0 (175) |
| mistral7-tp2 | 1916 | constant (1240)、batch.members (429)、batch.query_tokens (108)、parameter.extent_0 (37) |
| qwen8-tp2 | 1980 | constant (1361)、batch.members (380)、batch.query_tokens (117)、parameter.extent_0 (39) |
| qwen30-tp4-ep4 | 7818 | constant (5037)、batch.members (2284)、batch.query_tokens (156)、parameter.model_tokens (61) |

| 实验 | rank | 计时 scope | runtime 发射 | queue commands | queue marks |
| --- | --- | --- | --- | --- | --- |
| refreshed-host | 0 | 8798 | 45405 | 49380 | 197520 |
| refreshed-host | 1 | 8539 | 45405 | 49382 | 197528 |
| azure-long-anchors | 0 | 3931 | 20597 | 22413 | 89652 |
| azure-long-anchors | 1 | 3823 | 20597 | 22413 | 89652 |
| host-long | 0 | 11645 | 60237 | 66584 | 266336 |
| host-long | 1 | 11425 | 60237 | 66587 | 266348 |
| host-members-1 | 0 | 765 | 4104 | 4734 | 18936 |
| host-members-1 | 1 | 745 | 4104 | 4734 | 18936 |
| host-members-2 | 0 | 805 | 4108 | 4460 | 17840 |
| host-members-2 | 1 | 785 | 4108 | 4460 | 17840 |
| host-members-4 | 0 | 885 | 4110 | 4460 | 17840 |
| host-members-4 | 1 | 865 | 4110 | 4460 | 17840 |
| host-members-8 | 0 | 1045 | 4114 | 4463 | 17852 |
| host-members-8 | 1 | 1025 | 4114 | 4463 | 17852 |
| host-prompt-1024 | 0 | 407 | 2236 | 2401 | 9604 |
| host-prompt-1024 | 1 | 393 | 2236 | 2401 | 9604 |
| host-prompt-256 | 0 | 407 | 2236 | 2401 | 9604 |
| host-prompt-256 | 1 | 393 | 2236 | 2401 | 9604 |
| host-prompt-32 | 0 | 407 | 2236 | 2399 | 9596 |
| host-prompt-32 | 1 | 393 | 2236 | 2399 | 9596 |
| host-prompt-4096 | 0 | 410 | 2278 | 2497 | 9988 |
| host-prompt-4096 | 1 | 396 | 2278 | 2497 | 9988 |

| 受控场景 | rank / thread | 相位 / 步数 | 成员 / 新 token / 总 ctx | run_batch 中位 / IQR / p95 ms | 线程运行中位 ms | enqueue / dequeue / runtime 次数中位 |
| --- | --- | --- | --- | --- | --- | --- |
| host-long | 0 / 99 | prefill / 1 | 4 / 256 / 0 | 760.18 / 0.00 / 760.18 | 752.35 | 1441 / 1441 / 1278 |
| host-long | 0 / 99 | decode / 63 | 4 / 4 / 256–504 | 107.52 / 3.05 / 136.49 | 106.79 | 949 / 949 / 919 |
| host-long | 1 / 100 | prefill / 1 | 4 / 256 / 0 | 759.47 / 0.00 / 759.47 | 750.32 | 1442 / 1442 / 1278 |
| host-long | 1 / 100 | decode / 63 | 4 / 4 / 256–504 | 107.45 / 2.86 / 136.82 | 106.64 | 949 / 949 / 919 |
| host-members-1 | 0 / 99 | prefill / 1 | 1 / 64 / 0 | 730.11 / 0.00 / 730.11 | 721.85 | 1280 / 1279 / 1278 |
| host-members-1 | 0 / 99 | decode / 3 | 1 / 1 / 64–66 | 103.29 / 1.12 / 104.36 | 102.49 | 946 / 945 / 916 |
| host-members-1 | 1 / 100 | prefill / 1 | 1 / 64 / 0 | 730.59 / 0.00 / 730.59 | 723.64 | 1280 / 1279 / 1278 |
| host-members-1 | 1 / 100 | decode / 3 | 1 / 1 / 64–66 | 103.68 / 1.10 / 104.72 | 102.15 | 946 / 945 / 917 |
| host-members-2 | 0 / 99 | prefill / 1 | 2 / 128 / 0 | 770.95 / 0.00 / 770.95 | 763.42 | 1315 / 1315 / 1278 |
| host-members-2 | 0 / 99 | decode / 3 | 2 / 2 / 128–132 | 110.65 / 0.24 / 111.08 | 109.97 | 949 / 949 / 919 |
| host-members-2 | 1 / 100 | prefill / 1 | 2 / 128 / 0 | 769.64 / 0.00 / 769.64 | 748.47 | 1315 / 1315 / 1278 |
| host-members-2 | 1 / 100 | decode / 3 | 2 / 2 / 128–132 | 111.07 / 0.25 / 111.49 | 110.56 | 949 / 949 / 919 |
| host-members-4 | 0 / 99 | prefill / 1 | 4 / 256 / 0 | 774.14 / 0.00 / 774.14 | 764.76 | 1303 / 1303 / 1278 |
| host-members-4 | 0 / 99 | decode / 3 | 4 / 4 / 256–264 | 104.28 / 0.30 / 104.36 | 103.29 | 949 / 949 / 919 |
| host-members-4 | 1 / 100 | prefill / 1 | 4 / 256 / 0 | 773.97 / 0.00 / 773.97 | 766.59 | 1303 / 1303 / 1278 |
| host-members-4 | 1 / 100 | decode / 3 | 4 / 4 / 256–264 | 104.65 / 0.34 / 104.80 | 103.83 | 949 / 949 / 919 |
| host-members-8 | 0 / 99 | prefill / 1 | 8 / 512 / 0 | 772.93 / 0.00 / 772.93 | 743.60 | 1317 / 1317 / 1278 |
| host-members-8 | 0 / 99 | decode / 3 | 8 / 8 / 512–528 | 109.99 / 1.25 / 111.41 | 109.35 | 949 / 949 / 919 |
| host-members-8 | 1 / 100 | prefill / 1 | 8 / 512 / 0 | 773.35 / 0.00 / 773.35 | 765.16 | 1317 / 1317 / 1278 |
| host-members-8 | 1 / 100 | decode / 3 | 8 / 8 / 512–528 | 110.19 / 1.26 / 111.72 | 109.39 | 949 / 949 / 919 |
| host-prompt-1024 | 0 / 99 | prefill / 1 | 1 / 1024 / 0 | 752.89 / 0.00 / 752.89 | 739.76 | 1324 / 1324 / 1278 |
| host-prompt-1024 | 0 / 99 | decode / 1 | 1 / 1 / 1024 | 113.52 / 0.00 / 113.52 | 112.70 | 946 / 945 / 916 |
| host-prompt-1024 | 1 / 100 | prefill / 1 | 1 / 1024 / 0 | 752.46 / 0.00 / 752.46 | 744.72 | 1324 / 1324 / 1278 |
| host-prompt-1024 | 1 / 100 | decode / 1 | 1 / 1 / 1024 | 113.79 / 0.00 / 113.79 | 112.92 | 946 / 946 / 917 |
| host-prompt-256 | 0 / 99 | prefill / 1 | 1 / 256 / 0 | 740.51 / 0.00 / 740.51 | 733.09 | 1324 / 1324 / 1278 |
| host-prompt-256 | 0 / 99 | decode / 1 | 1 / 1 / 256 | 103.36 / 0.00 / 103.36 | 102.55 | 946 / 945 / 916 |
| host-prompt-256 | 1 / 100 | prefill / 1 | 1 / 256 / 0 | 740.83 / 0.00 / 740.83 | 733.16 | 1324 / 1324 / 1278 |
| host-prompt-256 | 1 / 100 | decode / 1 | 1 / 1 / 256 | 103.73 / 0.00 / 103.73 | 102.79 | 946 / 946 / 917 |
| host-prompt-32 | 0 / 99 | prefill / 1 | 1 / 32 / 0 | 773.11 / 0.00 / 773.11 | 765.35 | 1298 / 1298 / 1278 |
| host-prompt-32 | 0 / 99 | decode / 1 | 1 / 1 / 32 | 101.87 / 0.00 / 101.87 | 101.03 | 946 / 946 / 917 |
| host-prompt-32 | 1 / 100 | prefill / 1 | 1 / 32 / 0 | 772.50 / 0.00 / 772.50 | 747.97 | 1298 / 1297 / 1278 |
| host-prompt-32 | 1 / 100 | decode / 1 | 1 / 1 / 32 | 101.58 / 0.00 / 101.58 | 100.85 | 946 / 945 / 916 |
| host-prompt-4096 | 0 / 99 | prefill / 1 | 1 / 4096 / 0 | 969.27 / 0.00 / 969.27 | 805.20 | 1345 / 1345 / 1278 |
| host-prompt-4096 | 0 / 99 | decode / 1 | 1 / 1 / 4096 | 103.10 / 0.00 / 103.10 | 102.43 | 946 / 946 / 917 |
| host-prompt-4096 | 1 / 100 | prefill / 1 | 1 / 4096 / 0 | 969.21 / 0.00 / 969.21 | 777.39 | 1345 / 1345 / 1278 |
| host-prompt-4096 | 1 / 100 | decode / 1 | 1 / 1 / 4096 | 102.63 / 0.00 / 102.63 | 101.92 | 946 / 945 / 917 |

| 受控场景 rank 0 | 相位 | 作用域 | 角色 / 父角色 | 成员 / 新 token / 总 ctx / kv_pages | n | 中位 / IQR / p95 µs |
| --- | --- | --- | --- | --- | --- | --- |
| host-long | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 4 / 256 / 0 / 512 | 1 | 4795.27 / 0.00 / 4795.27 |
| host-long | prefill | ScheduleBatch.prepare_for_extend | segment / invocation | 4 / 256 / 0 / 512 | 2 | 756.51 / 17.17 / 771.96 |
| host-long | prefill | Scheduler.process_batch_result | invocation / window | 4 / 256 / 0 / 512 | 1 | 2919.34 / 0.00 / 2919.34 |
| host-long | prefill | Scheduler.process_batch_result | segment / invocation | 4 / 256 / 0 / 512 | 11 | 84.03 / 58.38 / 286.93 |
| host-long | prefill | HostReads.invoke | host_read / invocation | 4 / 256 / 0 / 512 | 1 | 105.83 / 0.00 / 105.83 |
| host-long | prefill | SenderWrapper.send_output | invocation / invocation | 4 / 256 / 0 / 512 | 1 | 177.94 / 0.00 / 177.94 |
| host-long | prefill | SenderWrapper.send_output | segment / invocation | 4 / 256 / 0 / 512 | 1 | 152.77 / 0.00 / 152.77 |
| host-long | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 4 / 4 / 256–504 / 512 | 63 | 1548.53 / 106.88 / 1728.11 |
| host-long | decode | ScheduleBatch.prepare_for_decode | segment / invocation | 4 / 4 / 256–504 / 512 | 126 | 86.61 / 123.16 / 165.26 |
| host-long | decode | Scheduler.process_batch_result | invocation / window | 4 / 4 / 256–504 / 512 | 63 | 1108.49 / 25.30 / 1569.56 |
| host-long | decode | Scheduler.process_batch_result | segment / invocation | 4 / 4 / 256–504 / 512 | 270 | 94.73 / 75.06 / 327.69 |
| host-long | decode | HostReads.invoke | host_read / invocation | 4 / 4 / 256–504 / 512 | 63 | 103.64 / 3.73 / 107.88 |
| host-long | decode | SenderWrapper.send_output | invocation / invocation | 4 / 4 / 256–504 / 512 | 63 | 183.82 / 10.20 / 198.60 |
| host-long | decode | SenderWrapper.send_output | segment / invocation | 4 / 4 / 256–504 / 512 | 63 | 151.90 / 8.14 / 163.91 |
| host-members-1 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 1 / 64 / 0 / 512 | 1 | 3904.24 / 0.00 / 3904.24 |
| host-members-1 | prefill | Scheduler.process_batch_result | invocation / window | 1 / 64 / 0 / 512 | 1 | 2044.51 / 0.00 / 2044.51 |
| host-members-1 | prefill | HostReads.invoke | host_read / invocation | 1 / 64 / 0 / 512 | 1 | 116.77 / 0.00 / 116.77 |
| host-members-1 | prefill | SenderWrapper.send_output | invocation / invocation | 1 / 64 / 0 / 512 | 1 | 156.22 / 0.00 / 156.22 |
| host-members-1 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 1 / 1 / 64–66 / 512 | 3 | 1507.77 / 99.15 / 1666.92 |
| host-members-2 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 2 / 128 / 0 / 512 | 1 | 4206.14 / 0.00 / 4206.14 |
| host-members-2 | prefill | Scheduler.process_batch_result | invocation / window | 2 / 128 / 0 / 512 | 1 | 2330.13 / 0.00 / 2330.13 |
| host-members-2 | prefill | HostReads.invoke | host_read / invocation | 2 / 128 / 0 / 512 | 1 | 110.36 / 0.00 / 110.36 |
| host-members-2 | prefill | SenderWrapper.send_output | invocation / invocation | 2 / 128 / 0 / 512 | 1 | 162.99 / 0.00 / 162.99 |
| host-members-2 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 2 / 2 / 128–132 / 512 | 3 | 1526.54 / 167.01 / 1811.45 |
| host-members-4 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 4 / 256 / 0 / 512 | 1 | 4707.55 / 0.00 / 4707.55 |
| host-members-4 | prefill | Scheduler.process_batch_result | invocation / window | 4 / 256 / 0 / 512 | 1 | 2924.46 / 0.00 / 2924.46 |
| host-members-4 | prefill | HostReads.invoke | host_read / invocation | 4 / 256 / 0 / 512 | 1 | 109.50 / 0.00 / 109.50 |
| host-members-4 | prefill | SenderWrapper.send_output | invocation / invocation | 4 / 256 / 0 / 512 | 1 | 182.09 / 0.00 / 182.09 |
| host-members-4 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 4 / 4 / 256–264 / 512 | 3 | 1484.10 / 77.89 / 1622.89 |
| host-members-8 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 8 / 512 / 0 / 512 | 1 | 5822.14 / 0.00 / 5822.14 |
| host-members-8 | prefill | Scheduler.process_batch_result | invocation / window | 8 / 512 / 0 / 512 | 1 | 4093.12 / 0.00 / 4093.12 |
| host-members-8 | prefill | HostReads.invoke | host_read / invocation | 8 / 512 / 0 / 512 | 1 | 103.92 / 0.00 / 103.92 |
| host-members-8 | prefill | SenderWrapper.send_output | invocation / invocation | 8 / 512 / 0 / 512 | 1 | 202.94 / 0.00 / 202.94 |
| host-members-8 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 8 / 8 / 512–528 / 512 | 3 | 1546.88 / 63.47 / 1608.77 |
| host-prompt-1024 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 1 / 1024 / 0 / 512 | 1 | 4349.60 / 0.00 / 4349.60 |
| host-prompt-1024 | prefill | Scheduler.process_batch_result | invocation / window | 1 / 1024 / 0 / 512 | 1 | 2012.89 / 0.00 / 2012.89 |
| host-prompt-1024 | prefill | HostReads.invoke | host_read / invocation | 1 / 1024 / 0 / 512 | 1 | 102.03 / 0.00 / 102.03 |
| host-prompt-1024 | prefill | SenderWrapper.send_output | invocation / invocation | 1 / 1024 / 0 / 512 | 1 | 155.25 / 0.00 / 155.25 |
| host-prompt-1024 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 1 / 1 / 1024 / 512 | 1 | 1690.65 / 0.00 / 1690.65 |
| host-prompt-256 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 1 / 256 / 0 / 512 | 1 | 4357.45 / 0.00 / 4357.45 |
| host-prompt-256 | prefill | Scheduler.process_batch_result | invocation / window | 1 / 256 / 0 / 512 | 1 | 2058.41 / 0.00 / 2058.41 |
| host-prompt-256 | prefill | HostReads.invoke | host_read / invocation | 1 / 256 / 0 / 512 | 1 | 105.64 / 0.00 / 105.64 |
| host-prompt-256 | prefill | SenderWrapper.send_output | invocation / invocation | 1 / 256 / 0 / 512 | 1 | 156.82 / 0.00 / 156.82 |
| host-prompt-256 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 1 / 1 / 256 / 512 | 1 | 1674.15 / 0.00 / 1674.15 |
| host-prompt-32 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 1 / 32 / 0 / 512 | 1 | 4353.83 / 0.00 / 4353.83 |
| host-prompt-32 | prefill | Scheduler.process_batch_result | invocation / window | 1 / 32 / 0 / 512 | 1 | 2054.97 / 0.00 / 2054.97 |
| host-prompt-32 | prefill | HostReads.invoke | host_read / invocation | 1 / 32 / 0 / 512 | 1 | 110.87 / 0.00 / 110.87 |
| host-prompt-32 | prefill | SenderWrapper.send_output | invocation / invocation | 1 / 32 / 0 / 512 | 1 | 159.39 / 0.00 / 159.39 |
| host-prompt-32 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 1 / 1 / 32 / 512 | 1 | 1762.56 / 0.00 / 1762.56 |
| host-prompt-4096 | prefill | ScheduleBatch.prepare_for_extend | invocation / invocation | 1 / 4096 / 0 / 512 | 1 | 7002.92 / 0.00 / 7002.92 |
| host-prompt-4096 | prefill | Scheduler.process_batch_result | invocation / window | 1 / 4096 / 0 / 512 | 1 | 2223.76 / 0.00 / 2223.76 |
| host-prompt-4096 | prefill | HostReads.invoke | host_read / invocation | 1 / 4096 / 0 / 512 | 1 | 111.05 / 0.00 / 111.05 |
| host-prompt-4096 | prefill | SenderWrapper.send_output | invocation / invocation | 1 / 4096 / 0 / 512 | 1 | 163.90 / 0.00 / 163.90 |
| host-prompt-4096 | decode | ScheduleBatch.prepare_for_decode | invocation / invocation | 1 / 1 / 4096 / 512 | 1 | 1721.45 / 0.00 / 1721.45 |

| host-long rank / thread | 边界 | 操作 | n | 中位 / IQR / p95 µs |
| --- | --- | --- | --- | --- |
| 0 / 99 | queue_delay | record_event | 14208 | 143.27 / 155.62 / 179.62 |
| 0 / 148 | dequeue | HcclAllreduce | 4672 | 150.89 / 18.72 / 176.13 |
| 0 / 99 | enqueue | aclnnMatmul | 9280 | 9.69 / 2.61 / 13.32 |
| 0 / 148 | dequeue | aclnnMatmul | 9280 | 10.64 / 1.44 / 13.92 |
| 0 / 148 | runtime | halSqTaskSend | 57933 | 0.64 / 0.21 / 0.99 |
| 0 / 99 | runtime | halSqTaskSend | 2304 | 1.58 / 0.41 / 1.90 |
| 0 / 99 | auxiliary | — | 27636 | 9.78 / 10.42 / 70.73 |
| 1 / 100 | queue_delay | record_event | 14208 | 138.54 / 157.33 / 187.63 |
| 1 / 142 | dequeue | HcclAllreduce | 4672 | 151.46 / 17.30 / 178.36 |
| 1 / 100 | enqueue | aclnnMatmul | 9280 | 9.61 / 3.10 / 13.57 |
| 1 / 142 | dequeue | aclnnMatmul | 9280 | 10.75 / 5.25 / 18.83 |
| 1 / 142 | runtime | halSqTaskSend | 57933 | 0.61 / 0.23 / 0.95 |
| 1 / 100 | runtime | halSqTaskSend | 2304 | 1.57 / 0.29 / 1.86 |
| 1 / 100 | auxiliary | — | 26728 | 9.81 / 11.89 / 67.25 |

固定 64 token 的成员扫描中，Prefill process_batch_result 对 1/2/4/8 成员约为 2.04/2.33/2.92/4.09 ms。单成员 32–4096 token 约为 2.01–2.22 ms，因而成员驱动有独立对照。prepare_for_extend 随成员增长，并在 4096 token 提升至约 7.00 ms，适合再验证长度与成员的交互。prepare_for_decode、HostReads 和 send_output 在受控范围内相对稳定。Decode 的上下文变化与运行顺序相关。子 scope 的 kv_pages=512 保持固定，run_batch 缺该坐标，均无法识别独立 KV 页斜率。Phase 3 可复用 scheduler 调用、作用域父子关系、发射/出队边界及设备依赖。线程运行时长由调度切换相交积分，活动数据丢失时留空。 [按坐标、父作用域、rank 和线程的统计](/home/prologue/data/physics-probing/phase1/raw/host-axes.json) [完整 scope 与发射分布](/home/prologue/data/physics-probing/phase1/raw/host-analysis.json) [发布库模型](/home/prologue/data/physics-probing/phase1/raw/host-archive-models.json)

## 5. 四场 Decode 逐步对账

| 场景 | 层 | 诊断步 | 请求×重复 | 非 FA3 设备 ms | FA3 API 包络 ms | 扣两项后残差 ms | 缺项 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| long-decode-c1 | 36 | 510 | 6 | 11.67–11.70 | 15.99–16.39 | 62.54–71.60 | 见逐步记录 |
| long-decode-c4 | 36 | 510 | 24 | 12.19–12.22 | 15.77–16.02 | 64.78–68.78 | 见逐步记录 |
| qwen8-tp4-long-decode-c4 | 36 | 510 | 24 | 11.29–11.32 | 15.89–16.19 | 64.36–74.61 | 见逐步记录 |
| mistral7-tp2-long-decode-c4 | 32 | 510 | 24 | 11.09–11.09 | 14.02–14.24 | 52.10–59.64 | 见逐步记录 |

| 场景 | 观察到的 Decode 批宽与步数 |
| --- | --- |
| long-decode-c1 | {'1': 510} |
| long-decode-c4 | {'4': 510} |
| qwen8-tp4-long-decode-c4 | {'4': 510} |
| mistral7-tp2-long-decode-c4 | {'4': 510} |

Qwen 36 层、Mistral 32 层。非 FA3 栏合计 QKV/O、QK Norm/RoPE、经驱逐验证的 KV 写入、残差及 Norm、GateUp/Down、SwiGLU，另计 Embedding、final norm、LM Head、TP AllReduce 和 logits AllGather 的慢 rank。FA3 栏按本地头与成员上下文使用第 2 节 API 包络，含同步宿主及设备读核，纯 FA3 设备核服务未知。均匀邻点给条件区间，请求步数吻合时按各请求经历的步数求均值。

受控 host-long 的 63 个 Decode 步中，rank 0 run_batch 中位 107.52 ms，线程在核 106.79 ms，每步 enqueue 中位 949。正式参考中扣除两栏后的请求残差区间中心中位为 67.43 ms。轨迹显示宿主执行、同步及派发足以形成显著开销。Host 模式有插桩且是独立场景，其总时长不直接分摊给 latency-only 残差。采样、logits cast/layout、旋转位置表、其余 Host 和重叠分别待归因。 [逐步形状、分量和请求对账](/home/prologue/data/physics-probing/phase1/raw/decode-reconciliation.json) [Host 轨迹分布](/home/prologue/data/physics-probing/phase1/raw/host-axes.json)

## 6. CPU 预检、无重型插桩参考与自检

CPU 预检 35 次，template_covered 6、template_gap 9、execution_failure 20。given_work_ns=100000 用于该调度路径上的模板可达性。两个 Stage 4 release 的非分块运行触发 coarse work crosses an unsplit serial resource boundary。分块特例得到 missing_worker_binding。完整原始缺口含 action、condition、domain 及可用的成员和坐标。 [预检路径、哈希和首缺口](/home/prologue/data/physics-probing/phase1/preflight/template-preflight.json)

| 配置 | M1 | Stage 4 long | Stage 4 structure | 预测 SHA-256 前缀 |
| --- | --- | --- | --- | --- |
| azure-128-kv16384 | 缺口 · no_declared_candidates · eviction → allocation_member | 执行失败 | 执行失败 | 3673492c449e |
| azure-128-kv8192 | 缺口 · no_declared_candidates · eviction → allocation_member | 执行失败 | 执行失败 | e8972a0cdbb4 |
| azure-256-kv16384 | 缺口 · no_declared_candidates · eviction → allocation_member | 执行失败 | 执行失败 | dbf36286d764 |
| azure-32-kv16384 | 缺口 · no_declared_candidates · eviction → allocation_member | 执行失败 | 执行失败 | dec91d5862c1 |
| azure-32-kv8192 | 缺口 · no_declared_candidates · eviction → allocation_member | 执行失败 | 执行失败 | bf29ace71705 |
| long-decode-c1 | 覆盖 | 执行失败 | 执行失败 | f4d2f95ed28c |
| long-decode-c4 | 覆盖 | 执行失败 | 执行失败 | ea5560727210 |
| long-prompt | 缺口 · no_declared_candidates · eviction → allocation_member | 执行失败 | 执行失败 | 9f910afd27d2 |
| long-prompt-chunk256 | 缺口 · missing_worker_binding | 缺口 | 缺口 | e97ec6613b03 |
| mistral7-tp2-long-decode-c4 | 覆盖 | — | — | 56fe9a91093b |
| qwen8-tp4-long-decode-c4 | 覆盖 | — | — | be8fcb2f9724 |
| var-concurrency-r4 | 覆盖 | 执行失败 | 执行失败 | 6d44da8655cc |
| var-concurrency-r8 | 覆盖 | 执行失败 | 执行失败 | 061cc9faf6b3 |

真机参考的 ground truth 是该原生调度配置下的执行与发布时间。模型使用 BF16、load_format=dummy、skip_tokenizer_init=True，关闭 overlap scheduling 和 CUDA graph。合成输入按长度生成 token IDs，Azure 保留归档请求长度与 arrival_ns。正式录制空 LD_PRELOAD，只启用 ingress/publication 和 specialization 观察。

| 独立诊断 | 配置槽位上限 | Prefill 实际批宽 | Decode 实际批宽 | 提交至首次批次 ms |
| --- | --- | --- | --- | --- |
| long-decode-c1 | 4 | {'1': 2} | {'1': 510} | 5.51 [5.28, 5.73]，CV 4.08% |
| long-decode-c4 | 4 | {'3': 2, '1': 2} | {'4': 510} | 12972.33 [6.11, 25903.26]，CV 98.50% |
| mistral7-tp2-long-decode-c4 | 4 | {'3': 2, '1': 2} | {'4': 510} | 11112.27 [6.17, 22102.48]，CV 98.26% |
| qwen8-tp4-long-decode-c4 | 4 | {'3': 2, '1': 2} | {'4': 510} | 13151.11 [7.36, 26272.25]，CV 98.52% |
| var-concurrency-r4 | 4 | {'1': 3, '3': 3, '4': 1} | {'4': 252} | 11093.45 [5.00, 21800.07]，CV 72.52% |

提交至首次批次包含 ingress。该诊断单独采集。 [逐请求调度压力与批宽](/home/prologue/data/physics-probing/phase1/raw/scheduling-diagnostics.json)

| 场景 | 冻结配置 | 通过重复 | p95 TTFT ms | 中位 TPOT ms | token/s | 结束 s |
| --- | --- | --- | --- | --- | --- | --- |
| long-decode-c1 | long-decode-c1 | 3/3 | 735.96 [732.39, 767.28]，CV 2.10% | 92.66 [92.03, 98.77]，CV 3.22% | 9.73 [9.46, 9.83]，CV 1.60% | 52.60 [52.11, 54.12]，CV 1.62% |
| long-decode-c4 | long-decode-c4 | 3/3 | 26706.64 [26544.90, 26799.95]，CV 0.39% | 96.09 [95.86, 96.25]，CV 0.17% | 40.45 [40.37, 40.62]，CV 0.26% | 50.63 [50.42, 50.74]，CV 0.26% |
| qwen8-tp4-long-decode-c4 | qwen8-tp4-long-decode-c4 | 3/3 | 26872.18 [26800.94, 27485.10]，CV 1.14% | 97.36 [94.78, 98.89]，CV 1.75% | 39.42 [38.80, 40.65]，CV 1.94% | 51.95 [50.38, 52.79]，CV 1.93% |
| mistral7-tp2-long-decode-c4 | mistral7-tp2-long-decode-c4 | 3/3 | 22587.59 [22182.76, 23168.97]，CV 1.79% | 81.63 [79.93, 83.83]，CV 1.95% | 46.91 [46.42, 48.33]，CV 1.71% | 43.65 [42.38, 44.12]，CV 1.70% |
| long-prompt | long-prompt | 3/3 | 5889.45 [5725.30, 6165.02]，CV 3.06% | 155.56 [153.26, 160.50]，CV 1.93% | 12.34 [11.86, 12.65]，CV 2.63% | 7.78 [7.59, 8.09]，CV 2.65% |
| var-concurrency | var-concurrency-r4 | 3/3 | 22351.58 [22047.24, 23211.52]，CV 2.19% | 96.70 [92.48, 97.65]，CV 2.35% | 35.75 [34.79, 36.18]，CV 1.63% | 28.64 [28.30, 29.43]，CV 1.64% |
| azure-32 | azure-32-kv16384 | 3/3 | 79328.35 [78825.04, 79810.84]，CV 0.51% | 100.70 [96.41, 102.41]，CV 2.53% | 29.42 [29.19, 29.56]，CV 0.52% | 113.00 [112.45, 113.88]，CV 0.52% |
| azure-128 | azure-128-kv16384 | 3/3 | 386453.77 [384742.22, 390467.52]，CV 0.62% | 102.51 [101.96, 104.22]，CV 0.94% | 28.79 [28.46, 28.87]，CV 0.61% | 464.44 [463.21, 469.78]，CV 0.61% |

| Azure 容量对照 | 状态 | 完成请求 | 输出 tokens | 最后发布 s | token/s | 证据 |
| --- | --- | --- | --- | --- | --- | --- |
| azure-32-kv8192 | 稳态 | 32 | 3324 | 165.66 | 20.07 | [试次与输入哈希](/home/prologue/data/physics-probing/phase1/references/azure-32-kv8192/capacity-trial.summary.json) |
| azure-128-kv8192 | 稳态 | 128 | 13371 | 697.20 | 19.18 | [试次与输入哈希](/home/prologue/data/physics-probing/phase1/references/azure-128-kv8192/capacity-trial-retry.summary.json) |
| azure-128-kv8192 | rc=1 | — | — | — | — | [试次与输入哈希](/home/prologue/data/physics-probing/phase1/references/azure-128-kv8192/capacity-trial.summary.json) |

Azure-128 的 8192 对照在预算调整时主动终止旧启动，rc=137，elapsed_ns=788279820。独立对照预算修订为 3000 s。 [预算调整记录](/home/prologue/data/physics-probing/phase1/raw/azure-128-capacity-budget.txt) [终止的尝试](/home/prologue/data/physics-probing/phase1/references/azure-128-kv8192/capacity-trial/execution.json)

- long-decode-c1 用卡 [0, 1]，输入 SHA-256 c4e512f434b5f9522d04871937b1666e31269dff6e98d5b061050a4a2553bddf。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/long-decode-c1/capture.json)
  - rep-1。p95 TTFT 732.39 ms，scheduler TTFT 中位 729.04 ms，TPOT 中位 92.03 ms，9.73 token/s，结束 52.60 s。启动 / 预热 / 采集 21.82 / 107.34 / 53.61 s。先后提交重叠对数 0，峰值已提交未结束 1。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-decode-c1/rep-1.summary.json)
  - rep-2。p95 TTFT 767.28 ms，scheduler TTFT 中位 762.64 ms，TPOT 中位 98.77 ms，9.46 token/s，结束 54.12 s。启动 / 预热 / 采集 21.96 / 106.52 / 55.13 s。先后提交重叠对数 0，峰值已提交未结束 1。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-decode-c1/rep-2.summary.json)
  - rep-3。p95 TTFT 735.96 ms，scheduler TTFT 中位 728.34 ms，TPOT 中位 92.66 ms，9.83 token/s，结束 52.11 s。启动 / 预热 / 采集 22.09 / 107.39 / 53.12 s。先后提交重叠对数 0，峰值已提交未结束 1。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-decode-c1/rep-3.summary.json)
- long-decode-c4 用卡 [0, 1]，输入 SHA-256 76f63bbda23ed6c4d7def3e68e570ae9e535ce934015a6355e8ac0bc30224f7a。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/long-decode-c4/capture.json)
  - rep-1。p95 TTFT 26706.64 ms，scheduler TTFT 中位 13430.75 ms，TPOT 中位 96.09 ms，40.45 token/s，结束 50.63 s。启动 / 预热 / 采集 22.10 / 111.50 / 51.64 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-decode-c4/rep-1.summary.json)
  - rep-2。p95 TTFT 26544.90 ms，scheduler TTFT 中位 13351.71 ms，TPOT 中位 95.86 ms，40.62 token/s，结束 50.42 s。启动 / 预热 / 采集 21.99 / 105.00 / 51.43 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-decode-c4/rep-2.summary.json)
  - rep-3。p95 TTFT 26799.95 ms，scheduler TTFT 中位 13472.01 ms，TPOT 中位 96.25 ms，40.37 token/s，结束 50.74 s。启动 / 预热 / 采集 22.04 / 106.70 / 51.75 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-decode-c4/rep-3.summary.json)
- qwen8-tp4-long-decode-c4 用卡 [0, 1, 2, 3]，输入 SHA-256 3ab99cfd5edfd978a30b51fad4cd335000ac165f7c210222834387376d27c3ed。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/qwen8-tp4-long-decode-c4/capture.json)
  - rep-1。p95 TTFT 26872.18 ms，scheduler TTFT 中位 13511.33 ms，TPOT 中位 97.36 ms，39.42 token/s，结束 51.95 s。启动 / 预热 / 采集 23.44 / 116.74 / 52.96 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/qwen8-tp4-long-decode-c4/rep-1.summary.json)
  - rep-2。p95 TTFT 27485.10 ms，scheduler TTFT 中位 13793.03 ms，TPOT 中位 98.89 ms，38.80 token/s，结束 52.79 s。启动 / 预热 / 采集 23.28 / 109.01 / 53.85 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/qwen8-tp4-long-decode-c4/rep-2.summary.json)
  - rep-3。p95 TTFT 26800.94 ms，scheduler TTFT 中位 13472.56 ms，TPOT 中位 94.78 ms，40.65 token/s，结束 50.38 s。启动 / 预热 / 采集 22.59 / 107.56 / 51.39 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/qwen8-tp4-long-decode-c4/rep-3.summary.json)
- mistral7-tp2-long-decode-c4 用卡 [0, 1]，输入 SHA-256 d29cedd23a0cf46b62fb78d342a4a62fe3aeee5e6152f67bf57306ad67842d2e。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/mistral7-tp2-long-decode-c4/capture.json)
  - rep-1。p95 TTFT 22182.76 ms，scheduler TTFT 中位 11141.56 ms，TPOT 中位 79.93 ms，48.33 token/s，结束 42.38 s。启动 / 预热 / 采集 22.07 / 97.33 / 43.39 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/mistral7-tp2-long-decode-c4/rep-1.summary.json)
  - rep-2。p95 TTFT 23168.97 ms，scheduler TTFT 中位 11661.93 ms，TPOT 中位 83.83 ms，46.42 token/s，结束 44.12 s。启动 / 预热 / 采集 21.88 / 90.91 / 45.13 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/mistral7-tp2-long-decode-c4/rep-2.summary.json)
  - rep-3。p95 TTFT 22587.59 ms，scheduler TTFT 中位 11337.21 ms，TPOT 中位 81.63 ms，46.91 token/s，结束 43.65 s。启动 / 预热 / 采集 21.97 / 90.07 / 44.66 s。先后提交重叠对数 22，峰值已提交未结束 8。 [重复记录](/home/prologue/data/physics-probing/phase1/references/mistral7-tp2-long-decode-c4/rep-3.summary.json)
- long-prompt 用卡 [0, 1]，输入 SHA-256 403bd45abc79a6097bde7ca27300aa90622163abd69a0bcba4d7a180ba14d775。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/long-prompt/capture.json)
  - rep-1。p95 TTFT 5889.45 ms，scheduler TTFT 中位 2134.49 ms，TPOT 中位 155.56 ms，12.34 token/s，结束 7.78 s。启动 / 预热 / 采集 22.06 / 24.89 / 8.79 s。先后提交重叠对数 15，峰值已提交未结束 6。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-prompt/rep-1.summary.json)
  - rep-2。p95 TTFT 6165.02 ms，scheduler TTFT 中位 2154.52 ms，TPOT 中位 160.50 ms，11.86 token/s，结束 8.09 s。启动 / 预热 / 采集 22.00 / 19.90 / 9.10 s。先后提交重叠对数 15，峰值已提交未结束 6。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-prompt/rep-2.summary.json)
  - rep-3。p95 TTFT 5725.30 ms，scheduler TTFT 中位 1995.87 ms，TPOT 中位 153.26 ms，12.65 token/s，结束 7.59 s。启动 / 预热 / 采集 21.87 / 20.00 / 8.65 s。先后提交重叠对数 15，峰值已提交未结束 6。 [重复记录](/home/prologue/data/physics-probing/phase1/references/long-prompt/rep-3.summary.json)
- var-concurrency 用卡 [0, 1]，输入 SHA-256 0fec3701789d2b1af412a098c58595b86614ac5245fda453977a82c38b38a63e。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/var-concurrency-r4/capture.json)
  - rep-1。p95 TTFT 22047.24 ms，scheduler TTFT 中位 11194.51 ms，TPOT 中位 92.48 ms，36.18 token/s，结束 28.30 s。启动 / 预热 / 采集 21.92 / 61.21 / 29.31 s。先后提交重叠对数 75，峰值已提交未结束 16。 [重复记录](/home/prologue/data/physics-probing/phase1/references/var-concurrency-r4/rep-1.summary.json)
  - rep-2。p95 TTFT 22351.58 ms，scheduler TTFT 中位 11227.86 ms，TPOT 中位 96.70 ms，35.75 token/s，结束 28.64 s。启动 / 预热 / 采集 22.08 / 63.04 / 29.65 s。先后提交重叠对数 75，峰值已提交未结束 16。 [重复记录](/home/prologue/data/physics-probing/phase1/references/var-concurrency-r4/rep-2.summary.json)
  - rep-3。p95 TTFT 23211.52 ms，scheduler TTFT 中位 11839.34 ms，TPOT 中位 97.65 ms，34.79 token/s，结束 29.43 s。启动 / 预热 / 采集 21.86 / 61.08 / 30.44 s。先后提交重叠对数 75，峰值已提交未结束 16。 [重复记录](/home/prologue/data/physics-probing/phase1/references/var-concurrency-r4/rep-3.summary.json)
- azure-32 用卡 [0, 1]，输入 SHA-256 d2cdd9094721362bd8ccee1a9a1670e2fd834eb753ba77ef3c4cdcb1c36852a0。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/azure-32-kv16384/capture.json)
  - rep-1。p95 TTFT 79810.84 ms，scheduler TTFT 中位 23637.78 ms，TPOT 中位 102.41 ms，29.19 token/s，结束 113.88 s。启动 / 预热 / 采集 22.05 / 249.18 / 114.89 s。先后提交重叠对数 496，峰值已提交未结束 32。 [重复记录](/home/prologue/data/physics-probing/phase1/references/azure-32-kv16384/rep-1.summary.json)
  - rep-2。p95 TTFT 79328.35 ms，scheduler TTFT 中位 23203.24 ms，TPOT 中位 96.41 ms，29.42 token/s，结束 113.00 s。启动 / 预热 / 采集 22.05 / 230.38 / 114.01 s。先后提交重叠对数 496，峰值已提交未结束 32。 [重复记录](/home/prologue/data/physics-probing/phase1/references/azure-32-kv16384/rep-2.summary.json)
  - rep-3。p95 TTFT 78825.04 ms，scheduler TTFT 中位 22434.55 ms，TPOT 中位 100.70 ms，29.56 token/s，结束 112.45 s。启动 / 预热 / 采集 21.89 / 227.36 / 113.46 s。先后提交重叠对数 496，峰值已提交未结束 32。 [重复记录](/home/prologue/data/physics-probing/phase1/references/azure-32-kv16384/rep-3.summary.json)
- azure-128 用卡 [0, 1]，输入 SHA-256 666b1815d42a6aadd5b13dd4c3513aba4ae50e76b5cb86400e08657929bf649f。 [冻结输入](/home/prologue/data/physics-probing/phase1/inputs/azure-128-kv16384/capture.json)
  - rep-1。p95 TTFT 390467.52 ms，scheduler TTFT 中位 166088.64 ms，TPOT 中位 102.51 ms，28.46 token/s，结束 469.78 s。启动 / 预热 / 采集 22.07 / 947.48 / 469.79 s。先后提交重叠对数 8002，峰值已提交未结束 125。 [重复记录](/home/prologue/data/physics-probing/phase1/references/azure-128-kv16384/rep-1.summary.json)
  - rep-2。p95 TTFT 384742.22 ms，scheduler TTFT 中位 164803.85 ms，TPOT 中位 101.96 ms，28.87 token/s，结束 463.21 s。启动 / 预热 / 采集 21.87 / 928.39 / 463.27 s。先后提交重叠对数 7996，峰值已提交未结束 125。 [重复记录](/home/prologue/data/physics-probing/phase1/references/azure-128-kv16384/rep-2.summary.json)
  - rep-3。p95 TTFT 386453.77 ms，scheduler TTFT 中位 164760.85 ms，TPOT 中位 104.22 ms，28.79 token/s，结束 464.44 s。启动 / 预热 / 采集 21.83 / 937.74 / 464.50 s。先后提交重叠对数 7981，峰值已提交未结束 125。 [重复记录](/home/prologue/data/physics-probing/phase1/references/azure-128-kv16384/rep-3.summary.json)

TTFT 从实际提交计至首次 scheduler publication，scheduler TTFT 从 ingress 计。TPOT 为首末 publication 的间隔除以输出 token 数减一，单输出 token 取 null。最后 publication 相对测量 origin 决定总时长与 token/s。表内按重复报告 median [min, max] 和 CV%。C1 小试完成 256 tokens，单请求最后发布 24.38 s。冻结第二次到达 28.04 s，三次正式录制均无重叠。C4 的后续请求受四个运行槽位约束，提交至首次批次的长尾体现排队。 [C1 小试](/home/prologue/data/physics-probing/phase1/references/pilot-c1/pilot/metrics.json) [重复、容量尝试及失败路径](/home/prologue/data/physics-probing/phase1/raw/reference-analysis.json)

纳入 24/24 次正式参考。纳入条件为全部请求和输出 token 齐全，specialization_loads == []，且采集模式为 latency-only。文件检查包括引擎与计划哈希、输入引用、冷热标签与主仓闭包 Git 差异。 [矩阵覆盖自检](/home/prologue/data/physics-probing/phase1/raw/coverage.json) [自检](/home/prologue/data/physics-probing/phase1/raw/self-checks.txt) [Round 2 初始工作树](/home/prologue/data/physics-probing/phase1/raw/git-before-r2.txt) [交付工作树](/home/prologue/data/physics-probing/phase1/raw/git-current.txt)

Round 1 的 Attention 与 EW 均曾 rc=137。原 FA3 主矩阵达到完整覆盖，EW 使用 Round 2，历史停止点分别记录。 [Attention stop](/home/prologue/data/physics-probing/phase1/raw/attention/stop.txt) [EW stop](/home/prologue/data/physics-probing/phase1/raw/ew/stop.txt)

Round 2 的 Attention 首次尝试完成写入和 metadata 后在 CANN 数值验收处退出。CANN 按页大小重新验收。 [Round 2 首次尝试](/home/prologue/data/physics-probing/phase1/raw/r2-attention/execution.json)

