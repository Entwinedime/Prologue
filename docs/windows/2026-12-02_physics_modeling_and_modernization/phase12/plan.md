# Phase 12 冻结盲测执行合同：同配置“以小搏大”外推扫描与风险诚实度审计

> **合同版本**：`v1.0（冻结定稿 · AUTONOMOUS 仲裁版）`  
> **轨道性质**：🔒 **严格冻结盲测轨（ZERO CODE CALLBACK）** —— 严禁修改 `src/`、`tests/`、`docker/`、`docs/design/`、`.agents/`、`AGENTS.md`、三套 Docker 镜像、`data/phase11/build/prologue` 或 `data/phase11/store`；严禁依据留出集误差补采、重拟、调参或剔除不利样本  
> **冻结基线**：分支 `physics-modeling-and-modernization`，代码冻结 SHA `cd50eb7f007aedf00167f98f0a16dfe1bacd3434`，文档基线 `HEAD = cae433995b627245d7fa5711f5b7a0d45b87ef51`  
> **冻结库与工件**：`data/phase11/store/releases/f11668fe0988446ea84d080a20c1e4dc`（详见 [freeze-manifest.json](../../../data/phase11/freeze-manifest.json)）  
> **物理平台与预算**：Ascend 910B3 同 NUMA 6 物理卡 **`[0, 1]`**（HCCS，CPUs `144–167`），`Qwen3-8B` BF16（`TP=2, page_size=16, attention_backend="ascend"`）；单阶段硬上限 **`28,800 card-s`**（软预警 **`20,000 card-s`**；预计实耗 **`10,380–10,860 card-s`**，占硬上限 `~37%`）

---

## 一、定位、不可变冻结基线与盲测科学纪律

### 1.1 科学目标

在 **Phase 11 冻结的极少训练锚点 + 共享原语库（并发训练上限 `max_running_requests=4`，Base `prompt <= 4119`，Chunked `chunk=256 / ctx <= 1280`，Prefix `prompt <= 2048`）** 条件下，对单配置 `Qwen3-8B` BF16 `TP=2` 执行严格**“先离线密码学封存、后真机解封核对”**的大范围外推盲测：

1. **主线 A（同配置“以小搏大”外推泛化与拐点保真）**：
   - 横扫 **并发上限**（`c1 / c4 / r4 / r8 / r16`，外推至 `4×`）、**KV 池容量与驱逐拐点**（合成 3 点 `kv16384 → kv8192 → kv4608` + 真实 Azure 32/128 请求 `kv16384 → kv8192` 驱逐悬崖）、**分块调度策略**（`chunk=0 / 256 / 512 / 1024`，外推至 `4×` 块宽）、**Prompt / Output 长度放大**（Prompt `4k → 6k → 8k → 12k` 达 `~8.9×` 二次注意力外推，Output `512` 步达 `3.2×` 解码步程）以及 **Prefix 第三结构域并发缩放**；
   - 对照 3× 无插桩 `--latency-only` 真机中位数，定量评估 P95 TTFT / Mean TPOT / Median TPOT / Tokens/s / Makespan / 请求级 MAPE 相对 `< 6%` 精度标尺与真机自然波动带（3× CV%）的表现，检验各维度拐点趋势吻合度与纯 CPU 离线仿真加速比。
2. **主线 B（物理外推机制与风险披露诚实度审计）**：
   - 跨 4 档实跑策略（`strict`、`controlled@2.0x`、`controlled@4.0x`、`controlled@unbounded`）并辅以全 $R$ 门控帕累托表，量化覆盖率与误差分布演化；
   - 实证检验 C++ `ExtrapolationLedger` 披露的 `max_extrapolation_ratio`、外推步占比、`constant_extrapolated` 占比及 `transition_band` 是否与真实留出误差放大呈诚实正相关（Spearman $\rho$ + Kendall $\tau$ + 分桶统计 + 单轴阶梯 + 四象限虚报安全反查）；
   - 零过滤单列**全部**不利样本（`>= 6%`）、高外推点、`template_gap` 与 `cost_gap`（含 `OutOfSupport`、`RatioExceeded`、`BoundedCurve` 与潜在 `ZeroAnchorViolation`）。

### 1.2 经实时源码核验的不可变冻结基线（Stage 0 与 Stage 4 双端必须 100% 一致）

| 冻结资产 | 路径 / 标识 | 不可变指纹（唯一真源） |
| :--- | :--- | :--- |
| **Git 代码冻结提交** | `physics-modeling-and-modernization` | `cd50eb7f007aedf00167f98f0a16dfe1bacd3434`（`git diff cd50eb7 -- src/ tests/ docker/ docs/design/ AGENTS.md` 必须为空） |
| **C++23 Release 二进制** | `data/phase11/build/prologue`（只读） | `sha256:dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734` |
| **建模镜像** | `prologue-modeling:ubuntu24.04` | `sha256:714f7f2cf777a60c2f1e5e9db3574b7435d72856253afe93d30204629e6a7326` |
| **原生真机镜像** | `prologue-sglang:ubuntu22.04` | `sha256:bf38e78e47ac027b1a9eee378c578f53cfabd14142b5db3acba1b6bf3fae44a7` |
| **控制面镜像** | `prologue-control:ubuntu22.04` | `sha256:d38a2175cc234e888eede9901b0c06f03710e585d44c872bd6eea2c564c10c21` |
| **冻结共享库 Release** | `data/phase11/store/releases/f11668fe0988446ea84d080a20c1e4dc`（只读） | `release_id = f11668fe0988446ea84d080a20c1e4dc`；`release_sha256 = f4b547feee0564f1b456b05426526550c032126921812841c1ccb8b50b12c0ad` |
| **拓扑上下文** | `data/phase12/inputs/topology-context.json`（复刻自 Phase 11） | `config_id = "qwen3-8b-tp2-p10"`，`members=[0, 1]`，`same_numa`，`Ascend910B3` |

### 1.3 冻结库物理支持盒与快速失败边界（已实查 `costs.json` 与 `service_model.cpp`）

Phase 12 外推阶梯直接锚定冻结发布 `f11668fe0988446ea84d080a20c1e4dc` 的真实支持盒：

- **Tier 1–3 共享物理原语支持盒**：
  - `dense_gemm`（`piecewise_affine`）：低段 `m ∈ [1, 367]`，高段 `m ∈ [374, 4119]`（过渡带 `(367, 374)` 记入 `transition_band`）；
  - `kv_cache_write`：`decode` `write_bytes ∈ [2048, 8192]`（1–4 成员），`extend` `[131072, 8435712]`；
  - `hccl_allgather`（`same_numa, TP=2`）：`input_shard_bytes ∈ [151936, 607744]`（1–4 成员，`r8/r16` 分别触发 `2×/4×` 外推）；`hccl_allreduce` / `embedding` `[8192, 33742848]`（至 `4119` tokens）；
  - `paged_attention`（`fa3, 16:4:128`）：`decode` `members ∈ [1, 4]`、`kv_bytes <= 12.68 MiB`（`uniform`）/ `19.21 MiB`（`skew`）、`max_context_kv_heads <= 8,252` / `16,708`；`extend` `causal_head_pairs <= 135,762,240`（`uniform`, `prompt ≈ 4119`）/ `4,396,032`（`skew`）；
  - `host_transfer`：`D2H` `[8, 37528]`（affine），`H2D` `[4, 2348]`（**constant**，超界记入 `constant_extrapolated`）。
- **三观测结构域站点支持盒（均 `mixed_batches=false`）**：
  - **`base`**（`prefix_cache=false, chunked_prefill=false`）：`batch.members ∈ [1, 4]`、`batch.query_tokens ∈ [1, 4119]`、`batch.attention_pairs ∈ [2080, 8,485,140]`，`bounded_curve = 0`、`zero_upper = 0`；
  - **`chunked`**（`prefix_cache=false, chunked_prefill=true`）：`batch.members ∈ [1, 4]`、**`batch.query_tokens ∈ [1, 256]`**、`batch.context_tokens ∈ [0, 1280]`、`batch.attention_pairs ∈ [2080, 360,576]`、`parameter.query_tokens ∈ [63, 1535]`，`bounded_curve = 0`、`zero_upper = 0`；
  - **`prefix`**（`prefix_cache=true, chunked_prefill=false`）：`batch.members ∈ [1, 4]`、`batch.query_tokens ∈ [1, 2048]`、`parameter.cache_tokens ∈ [64, 2063]`、`parameter.split_prefix_tokens ∈ [48, 512]`；含 **1 个 `bounded_curve`**（rank 1 `definition=60, interval=0`，`parameter.cache_tokens` 节点 `[65, 2063]`）与 **每 rank 9 个 `[0, 0]` 零上界锚点**（`parameter.release_grouped ∈ [0, 0]`）。
- **引擎四类硬拒止机制（`service_model.cpp:66-134`）**：① 未观测结构域 → `template_gap`（`missing_worker_binding`）；② `BoundedCurveModel` 越界 → 即使 `controlled` 亦报 `OutOfSupport`（`cost_gap`）；③ 零锚点越界 → `ZeroAnchorViolation`（`cost_gap`）；④ 指定 `--max-extrapolation-ratio R` 且 `ratio > R` → `RatioExceeded`（`cost_gap`）。

### 1.4 Phase 1 已封存无插桩参考兼容性核验与复用规程

已对 `data/physics-probing/phase1/references/` 全部 24 份正式参考与容量试次完成只读机审验证：

1. **20 份 `Qwen3-8B TP2` 参考 100% 合格且与训练集严格不相交**：
   - 6 组完整 3× 正式参考（18/24）：`long-decode-c1`、`long-decode-c4`、`var-concurrency-r4`、`long-prompt`、`azure-32-kv16384`、`azure-128-kv16384`；
   - 2 份合格 1× 容量试次：`azure-32-kv8192/capacity-trial` 与 `azure-128-kv8192/capacity-trial-retry`（注意：`azure-128-kv8192/capacity-trial` 无成功终态，**仅复用 `capacity-trial-retry`**）；
   - 全部 20 份在当前冻结库下满足 `binding=True`、`latency_only=True`、`observe_all_workers=True`、`training.status == "separate"`、`input_difference == None`；同主机 910B3 卡 `[0, 1]`、同 SGLang `4e155ecc` / PyTorch `2.10.0+cpu` / `torch_npu 2.10.0` / CANN `9.0.0`；Phase 1 Azure 请求 ID（`azure-1..128`）与 Phase 11 训练集（`azure-1009..1020`）零交集；
   - 其余 6/24 正式参考（`qwen8-tp4-long-decode-c4` 3× 与 `mistral7-tp2-long-decode-c4` 3×）归属 **Phase 13**，本阶段零触碰。
2. **复用策略与强制跨镜像基线校准**：
   - 直接复用上述 6 组 3× 正式参考 + `azure-128-kv8192/capacity-trial-retry`（显式标注 `repeats = 1, cv_pct = null`），共 19 份，免去 **`> 22,000 card-s`** 重复长流采集；
   - `azure-32-kv8192` 在冻结镜像 `prologue-sglang:ubuntu22.04` 补齐新鲜 3× 参考，并与 Phase 1 `capacity-trial` 交叉核对；
   - **强制 3× vs 3× 跨镜像基线一致性锚点 `p12-parity-long-prompt`**：Stage 2 首个真机任务即用与 Phase 1 `long-prompt` 逐字节一致的输入在冻结镜像跑 3× `--latency-only`，核验双镜像（`stage2-packet-restricted` vs `ubuntu22.04`）3× 中位 P95 TTFT / Mean TPOT / Tokens/s 偏差并落盘 `data/phase12/analysis/parity_check.json`。
3. **⚠️ 精确输入与 `PredictionSeal` 绑定契约（已核验 `autonomous.py:35-61, 191`）**：
   - 所有复用场景的 `target-<scenario>.json` 必须直接由 `data/physics-probing/phase1/inputs/<p1_name>/capture.json` **仅剥离 `observe_all_workers`** 生成，保留原 `model` / `instances` / `workload`（严禁补写 `workload.id`、`workload.prefixes` 或 `configuration.prefix_cache`），以确保 `ReferenceRecording.input_difference == None`；
   - `verify autonomous --sealed-prediction` 校对 `PredictionSeal.read(seal, input_path, self.recording.inputs["deployment"], self.release)`：
     - **复用 Phase 1 参考的 7 个场景**封印时绑定只读输入元数据 `data/physics-probing/phase1/inputs/qwen8-tp2-deployment.json`（已验 `content_id = 878aa27313fe6130d07846a9c86f05c027b36009ca246dcd132eab2e8fb29c5d`，与 20/20 Phase 1 参考一致；**严禁写入 `data/physics-probing/phase1/cache/qwen8-tp2`**）；
     - **Phase 12 新鲜采集场景**封印时绑定 `data/phase12/inputs/deployment.json`；
     - `p12-azure-32-kv8192` 对同一份冻结 `result.json` 同时生成 `seal.json`（绑定 Phase 12 `deployment.json`）与 `seal-p1ref.json`（绑定 Phase 1 `qwen8-tp2-deployment.json`）；`p12-parity-long-prompt` 复用 `target-p12-long-prompt.json` 与 `p12-long-prompt` 冻结 `result.json` 生成绑定 Phase 12 `deployment.json` 的 `seal.json`。

### 1.5 绝对不可逾越红线

| 类别 | 硬性约束 |
| :--- | :--- |
| **零代码/镜像/库回调** | 严禁改动 `src/`、`tests/`、`docker/`、`docs/design/`、`AGENTS.md`、`.agents/`、三镜像、`data/phase11/build/prologue` 或 `data/phase11/store`；严禁运行 `predict explore --deployment`、`library acquire/bootstrap/publish` 或 `cost fit` |
| **先封存、后解封** | Stage 1（全部 25 项纯 CPU 离线预测 + `PredictionSeal.create()` + 落盘含 `sealed_at_utc` 与全部 SHA-256 的 `seal-manifest.json`）必须 **100% 完工**后，才允许进入 Stage 2（新采集）或 Stage 3（读取参考与 `verify autonomous`）；Stage 1 期间严禁读取任何 Phase 1 延迟指标文件 |
| **受保护资产绝对只读** | `data/phase10/`、`data/phase11/`、`data/physics-probing/phase1/` 与 Phase 13 留出配置（TP4 / Mistral / PP / PD / MoE-EP）零写入；本阶段一切新产物隔离于 `data/phase12/` 与 `docs/windows/.../phase12/report.md` |
| **零筛选与仓库红线** | 完整原样保留全部高误差（`>= 6%`）、瞬态抖动、高外推点及 `template_gap`/`cost_gap`；严禁读写 `.personal/` 或 `docs/note.md`；Worker 严禁执行 `git commit` 或 `git push` |

---

## 二、盲测实验矩阵（主线 A + 主线 B，共 25 项）

全部场景固定为 `Qwen3-8B` BF16（`TP=2, page_size=16, attention_backend="ascend"`，卡 `[0, 1]`）。所有新鲜采集输入 `capture-<scenario>.json` 统一设置 **`"observe_all_workers": true`**（与 Phase 1 / Phase 11 无插桩基线一致）。

### 2.1 全景矩阵总表（21 真机对照点 + 1 离线扩展审计 + 3 纯 CPU 诚实拒止探针）

| 组别 | 场景 ID | 结构域 | 配置（`mr / kv / mpt / chk / pfx`） | 负载规格（确定性输入） | 预期物理外推机制 | 真机参考来源 | 预计卡时 (`card-s`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | ---: |
| **F0 跨镜像锚点** | `p12-parity-long-prompt` | `base` | `4 / 8192 / 256 / 0 / false` | 同 P1 `long-prompt`（6 req, `512..4096`, `o=16`） | 同 `p12-long-prompt`；验证 P1 vs 冻结镜像 3× 一致性 | **新鲜 3×** | `360` |
| **F1 并发扫描** | `p12-long-decode-c1` | `base` | `4 / 8192 / 256 / 0 / false` | P1 原输入：2 req 串行 `p=64, o=256`，间隔 `28.04 s` | 支持域内 / 极低外推（`c1` 锚点） | **复用 P1 3×** | `0` |
| **F1 并发扫描** | `p12-long-decode-c4` | `base` | `4 / 8192 / 256 / 0 / false` | P1 原输入：8 req `p=64..256, o=256`，`0..150 ms` | 支持域内 / 低外推（`c4` 锚点） | **复用 P1 3×** | `0` |
| **F1 并发扫描** | `p12-var-concurrency-r4` | `base` | `4 / 8192 / 256 / 0 / false` | P1 原输入：16 req `p=64..128, o=64`，`0..420 ms` | `r4→r8→r16` 并发阶梯 `1×` 基线 | **复用 P1 3×** | `0` |
| **F1 并发扫描** | `p12-var-concurrency-r8` | `base` | **`8`** `/ 8192 / 256 / 0 / false` | P1 原输入（同 `r4` 16 req，单变量 `mr=8`） | **`2.0×` 并发外推**（`members` / `kv_write` / `allgather` / `host`） | **新鲜 3×** | `600` |
| **F1 并发扫描** | `p12-var-concurrency-r16` | `base` | **`16`** `/ 8192 / 256 / 0 / false` | 同 `r4/r8` 16 req（单变量 `mr=16`） | **`4.0×` 高并发外推**（全 16 请求同波解码） | **新鲜 3×** | `510` |
| **F2 KV 拐点** | `p12-long-prompt-kv16384` | `base` | `4 /` **`16384`** `/ 256 / 0 / false` | 同 P1 `long-prompt`（总需 `12,896`, 0 驱逐） | 合成 3 点 KV 拐点宽松基线 | **新鲜 3×** | `360` |
| **F2 KV 拐点** | `p12-long-prompt` | `base` | `4 /` **`8192`** `/ 256 / 0 / false` | P1 原输入：6 req `p=[512,1024,2048,4096,1024,4096], o=16` | `base` 贴近上界（`4096 <= 4119`）；兼作 F3 `chunk=0` / F4 `4k` 基线 | **复用 P1 3×** | `0` |
| **F2 KV 拐点** | `p12-long-prompt-kv4608` | `base` | `4 /` **`4608`** `/ 256 / 0 / false` | 同 P1 `long-prompt`（单最大 `4112 <= 4608`，强串行驱逐） | 合成强 KV 容量挤压与驱逐拐点 | **新鲜 3×** | `450` |
| **F2 KV+长流** | `p12-azure-32-kv16384` | `base` | `4 /` **`16384`** `/ 256 / 0 / false` | P1 原输入：Azure 32 req（`azure-1..32`），`p=156..7194, o=3..457` | `~1.75×` 线性 + **`~3.05×` 二次注意力外推** | **复用 P1 3×** | `0` |
| **F2 KV+长流** | `p12-azure-32-kv8192` | `base` | `4 /` **`8192`** `/ 256 / 0 / false` | P1 原输入：同 `azure-32`（实测吞吐降 `-31.8%` 悬崖） | 真实线上 KV 驱逐拐点 + **交叉核对 P1 1× `capacity-trial`** | **新鲜 3×** (+P1 1×) | `3,360` |
| **F2 KV+长流** | `p12-azure-128-kv16384` | `base` | `4 /` **`16384`** `/ 256 / 0 / false` | P1 原输入：Azure 128 req（`azure-1..128`），`p=53..7207, o=3..610` | 超长流（464 s）+ `~3.06×` 二次注意力外推无漂移检验 | **复用 P1 3×** | `0` |
| **F2 KV+长流** | `p12-azure-128-kv8192` | `base` | `4 /` **`8192`** `/ 256 / 0 / false` | P1 原输入：同 `azure-128`（697 s，吞吐降 `-33.4%`） | 超长流重度 KV 驱逐拐点对照 | **复用 P1 1×\*** | `0` |
| **F3 分块调度** | `p12-long-prompt-chunk256` | `chunked` | `4 / 8192 / 256 /` **`256`** `/ false` | P1 原输入（同 `long-prompt` 6 req，开 `chunk=256`） | 单块在域内，`context` 外推 `3.0×`（`3840 / 1280`） | **新鲜 3×** | `780` |
| **F3 分块调度** | `p12-long-prompt-chunk512` | `chunked` | `4 / 8192 / 512 /` **`512`** `/ false` | 同 `long-prompt`（`mpt=chk=512`） | **`2.0×` 分块宽度外推**（`512 / 256`）+ 上下文外推 | **新鲜 3×** | `630` |
| **F3 分块调度** | `p12-long-prompt-chunk1024` | `chunked` | `4 / 8192 / 1024 /` **`1024`** `/ false` | 同 `long-prompt`（`mpt=chk=1024`） | **`4.0×` 分块宽度外推**（`1024 / 256`）+ 上下文外推 | **新鲜 3×** | `510` |
| **F4 长度放大** | `p12-prompt-scale-6k` | `base` | `4 / 16384 / 512 / 0 / false` | 4 req `p=[2048, 4096, 5120, 6144], o=16`, `arrival=[0, 200, 400, 600] ms` | Prompt 阶梯：`~1.49×` 线性 / **`~2.23×` 二次注意力** | **新鲜 3×** | `570` |
| **F4 长度放大** | `p12-prompt-scale-8k` | `base` | `4 / 16384 / 512 / 0 / false` | 2 req `p=[6144, 8192], o=16`, `arrival=[0, 200] ms`（峰值 KV `14,368`） | Prompt 阶梯：`~1.99×` 线性 / **`~3.96×` 二次注意力** | **新鲜 3×** | `480` |
| **F4 长度放大** | `p12-prompt-scale-12k` | `base` | `4 / 16384 / 512 / 0 / false` | 2 req `p=[8192, 12288], o=16`, `arrival=[0, 5000] ms`（错峰 KV `<= 12,304`） | 极端 Prompt 探针：`~2.98×` 线性 / **`~8.90×` 二次注意力** | **新鲜 3×** | `570` |
| **F4 长度放大** | `p12-decode-scale-512` | `base` | `4 / 16384 / 512 / 0 / false` | 4 req `p=[256, 384, 512, 640], o=512`, `arrival=[0, 50, 100, 150] ms` | **`3.2×` 长解码步程**（vs P11 160 步），检验长程误差累积 | **新鲜 3×** | `1,200` |
| **F5 前缀并发** | `p12-prefix-scale-r8` | `prefix` | **`8`** `/ 8192 / 2048 / 0 /` **`true`** | 前缀 `p0=512`；`r1 @ 0 ms`（`p=768, o=16` 预热）+ `r2..r9 @ 3000..3350 ms`（步长 `50 ms`, `p=[768,896,768,1024,768,896,1024,896], o=32`，全部引用 `p0`） | 第 3 冻结结构域真实 `2.0×` 并发外推（单 req `cache_tokens <= 1056 <= 2063` 留在 `bounded_curve` 内；若触发 `ZeroAnchorViolation` 则 `0 card-s` 归入主线 B） | **条件新鲜 3×†** | `0–480` |
| **F6 离线扩展** | `p12-azure-256-kv16384` | `base` | `4 / 16384 / 256 / 0 / false` | P1 原输入：Azure 256 req（`p=51..7312, o=2..860`, 29,649 输出 tokens） | 超长 256 请求离线 CPU 仿真耗时、扩展性与账本稳定性审计 | **纯 CPU 离线** | `0` |
| **F6 拒止探针** | `p12-boundary-mixed-chunk256` | *(未观测)* | `4 / 8192 / 256 / 256 / false`, **`mixed=true`** | 同 `long-prompt`（或前 2 req） | 实证未观测结构域诚实快速失败 **`template_gap` (`missing_worker_binding`)** | **纯 CPU 离线** | `0` |
| **F6 拒止探针** | `p12-boundary-prefix-chunk256` | *(未观测)* | `4 / 8192 / 256 / 256 /` **`true`** | 同 `p12-prefix-scale-r8` 前 2 req | 实证未观测结构域诚实快速失败 **`template_gap` (`missing_worker_binding`)** | **纯 CPU 离线** | `0` |
| **F6 拒止探针** | `p12-boundary-prefix-bounded-curve` | `prefix` | `4 / 8192 / 4096 / 0 /` **`true`** | 前缀 `p0=512`；2 req `p=[2560, 2560], o=32`, `arrival=[0, 3000] ms`（均引用 `p0`，`cache_tokens = 2591 > 2063`） | 实证 `BoundedCurveModel` 即使在 `--extrapolation controlled` 下仍诚实拒止 **`cost_gap` (`OutOfSupport`)** | **纯 CPU 离线** | `0` |
| **合计** | **25 项（21 真机对照 + 1 扩展 + 3 探针）** | 3 观测 + 2 未观测 | — | 覆盖 5 大单配置缩放轴 + 真实长流 | `ratio = 0` → `2×` → `4×` → `8.9×` + 全类显式缺口 | 19 复用 + `39–42` 新容器 | **`10,380–10,860`** |

> **表注**：
> - **\*** `p12-azure-128-kv8192` 复用 Phase 1 合格 `1×` 参考（`capacity-trial-retry`），所有报表与 JSON 明确标注 `repeats = 1, cv_pct = null`，不与 3× 场景混同。
> - **† 零浪费前置拦截规则（不违背盲测纪律）**：Stage 1 全部离线预测严格先于 Stage 2 完成。若 `p12-prefix-scale-r8`（或任一标为新鲜采集的场景）在 Stage 1 `--extrapolation controlled` 下即触发 `template_gap` / `cost_gap` 无法产出预测，则 **严禁修改代码或输入**，Stage 2 直接跳过该场景采集（节省 `card-s`），并由 `--collect-gaps` 完整落盘缺口证据记入主线 B 台账。

### 2.2 主线 B：4 档外推策略对照与风险诚实度统计协议

1. **4 档实跑策略梯度 + 完整 $R$ 门控帕累托表（Stage 1 纯 CPU，`0 card-s`）**：
   - 对全部 22 个可绑定场景（21 真机对照点 + `p12-azure-256-kv16384`，另含 3 拒止探针跑 `strict` 与 `controlled`）执行 4 档实跑策略：
     - **Rung 0 (`strict`)**：`--extrapolation strict`
     - **Rung 1 (`controlled-r2`)**：`--extrapolation controlled --max-extrapolation-ratio 2.0`
     - **Rung 2 (`controlled-r4`)**：`--extrapolation controlled --max-extrapolation-ratio 4.0`
     - **Rung 3 (`controlled`)**：`--extrapolation controlled`（无倍率上限，仍受 `BoundedCurve` / `ZeroAnchorViolation` 硬约束）
   - *去重提速（物理等价）*：`service_model.cpp` 在支持域内不触发外推，若某场景 `strict` 已成功（`extrapolated == 0`），仅需抽检 1 个场景实跑 `controlled` 验证 `result.json` 比特一致，其余支持域内场景的 Rung 1–3 可直接继承已验证 `strict` 封印；**凡 `strict` 失败者必须实跑 Rung 1 / Rung 2 / Rung 3** 产出真实 `result.json` 或 `cost-gap.json`（含 `RatioExceeded` 实跑拒止证据）。
   - 对每个在 `strict`（或 `controlled`）下返回 `cost_gap` 的场景，额外执行 1 次纯 CPU `predict run --collect-gaps`（落盘 `cost-gaps.json`）提取全路径越界原因（`OutOfSupport` / `RatioExceeded` / `ZeroAnchorViolation` / `MissingAxis`）与分层归属。
   - 在全部完成真机核对的集合上，基于实跑 4 档与 `ExtrapolationLedger.max_extrapolation_ratio` 汇总 $R \in \{1.0\text{ (strict)}, 1.5, 2.0, 3.0, 4.0, 5.0, 10.0, \infty\}$ 的**覆盖率—误差帕累托前沿**（并核对 `1.0 / 2.0 / 4.0 / ∞` 与实跑 Rung 100% 吻合）。
2. **风险披露诚实度定量指标（纯 Python 标准库计算，写入 `data/phase12/analysis/extrapolation_audit.json`）**：
   - 提取每个已预测场景 `result.json["extrapolation"]`：`work_queries`、`step_evaluations.{in_support, extrapolated, constant_extrapolated, transition_band}`、`max_extrapolation_ratio`、`axes[]`（按 `hardware_global` / `topology_link` / `config_private` / `host_interval` / `config_residual` 汇总 Top-5 主导外推轴）；定义 `extrapolated_step_fraction = extrapolated / (in_support + extrapolated)` 与 `constant_extrapolated_fraction = constant_extrapolated / (in_support + extrapolated)`；
   - 定义每场景最大核心误差 $E_{\max} = \max(|\Delta\text{P95 TTFT}|, |\Delta\text{Mean TPOT}|, |\Delta\text{Tokens/s}|)$（%），计算 **Spearman 秩相关系数 $\rho$**（含精确/置换显著性）、**Kendall $\tau$** 及 **Pearson $r$**：
     - `max_extrapolation_ratio` / `extrapolated_step_fraction` / `constant_extrapolated_fraction` 分别对 $E_{\max}$、$|\Delta\text{P95 TTFT}|$、$|\Delta\text{Mean TPOT}|$、$|\Delta\text{Tokens/s}|$、TTFT MAPE、TPOT MAPE；
   - **4 档风险分桶统计**：`Bucket 0 (ratio == 0, strict)`、`Bucket 1 (1 < ratio <= 2)`、`Bucket 2 (2 < ratio <= 4)`、`Bucket 3 (ratio > 4)` —— 报告每桶样本数、误差中位数/P95/最大值、`< 6%` 通过率与 `|err%| / native_cv%` 倍数；
   - **3 条干净单轴阶梯单调性**：并发阶梯（`r4 → r8 → r16`）、Prompt 阶梯（`4k → 6k → 8k → 12k`）、分块阶梯（`chunk 0 → 256 → 512 → 1024`）；
   - **四象限诊断与虚报安全反查（False-Safety Audit）**：
     - ① 支持域内达标（`strict` 且 $E_{\max} < 6\%$）；② 物理有效外推（`ratio > 1` 且 $E_{\max} < 6\%$，账本仍诚实标出倍率）；③ 诚实风险预警（`ratio > 1` 且 $E_{\max} \ge 6\%$）；④ **虚报安全盲区（False-Safe）**（`strict` 或 `ratio <= 1.2` 但 $E_{\max} \ge 6\%$，醒目单列并结合 `ExtrapolationLedger` 给出纯只读物理归因，严禁回调代码）。
3. **零过滤不利样本与边界缺口全表（内嵌于 `extrapolation_audit.json` 与 `report.md` 专章）**：
   - 原样保留所有任一核心指标 `|err%| >= 6%` 的场景（含单请求异常与重复间抖动）、所有 `max_extrapolation_ratio > 2.0` 或触发 `constant_extrapolated > 0` / `transition_band > 0` 的场景，以及全部 `template_gap` / `cost_gap`（附原始 `reason`、`primitive`、`axis`、`observed_range`、`queried_range` 证据路径）。

---

## 三、隔离工作区布局与五阶段执行规程（`data/phase12/`）

### 3.1 目录契约

```text
data/phase12/
├── run_prologue.sh                          # 复刻 data/phase11/run_prologue.sh（runc --network none 建模容器壳）
├── compiler-cache/                          # cp -a 自 data/phase11/compiler-cache（零回写 phase11）
├── inputs/
│   ├── deployment.json                      # 新鲜采集配置：acquisition_mode="full", physical_devices=[0,1], compiler_cache=/home/prologue/data/phase12/compiler-cache
│   ├── topology-context.json                # 复刻 data/phase11/inputs/topology-context.json
│   ├── target-<scenario>.json               # 全部 25 项离线预测目标（Phase 1 复用场景仅剥离 observe_all_workers）
│   └── capture-<scenario>.json              # 新鲜采集场景输入（target + observe_all_workers=true）
├── predictions/
│   ├── strict/<scenario>/                   # Rung 0: result.json 或 cost-gap.json / template-gap.json
│   ├── controlled-r2/<scenario>/            # Rung 1: --max-extrapolation-ratio 2.0
│   ├── controlled-r4/<scenario>/            # Rung 2: --max-extrapolation-ratio 4.0
│   ├── controlled/<scenario>/               # Rung 3: --extrapolation controlled
│   └── gaps/<scenario>/                     # 失败场景的 --collect-gaps 输出（cost-gaps.json）
├── sealed/
│   ├── seal-manifest.json                   # Stage 1 锁定的全量封印清单（含 sealed_at_utc、deployment 绑定与全 SHA-256）
│   └── <rung>/<scenario>/seal*.json         # PredictionSeal.create() 输出（含 azure-32-kv8192 双绑定 seal-p1ref.json）
├── references/
│   └── lat-<scenario>-rep{1,2,3}/           # Stage 2 独立 3× --latency-only 新鲜真机参考
├── verify/
│   └── auto-<rung>-<scenario>-rep<k>/       # Stage 3 verify autonomous --sealed-prediction 机审报告
└── analysis/
    ├── scripts/                             # 一次性只读统计脚本（严禁放入 src/ 或 tests/）
    ├── freeze_audit.json                    # Stage 0 (pre) + Stage 4 (post) 不可变冻结与受保护目录核验
    ├── parity_check.json                    # F0 跨镜像 3× vs 3× 基线一致性 + azure-32-kv8192 3× vs 1× 交叉对比
    ├── accuracy.json                        # 主线 A 全场景 × 档位精度、3× CV%、CPU 加速比与四大拐点趋势账本
    ├── extrapolation_audit.json             # 主线 B 4 档覆盖、R 帕累托、Spearman/Kendall/Pearson、分桶、四象限与全量不利/缺口台账
    └── budget.json                          # 全物理容器墙钟、card-s（2 × wall_s）与预算上限实时总账
```

### 3.2 严格串行执行规程（精确对齐已核验 CLI 契约）

1. **Stage 0（冻结校验与建场 · `0 card-s`）**：
   - 校验 `git diff cd50eb7 -- src/ tests/ docker/ docs/design/ AGENTS.md` 为空、Release 二进制 SHA-256、三镜像 ID、`release_sha256`（`f4b547feee0564f1b456b05426526550c032126921812841c1ccb8b50b12c0ad`）及 `data/phase10/`、`data/phase11/`、`data/physics-probing/phase1/` 目录快照，写入 `data/phase12/analysis/freeze_audit.json`（`stage = "pre"`）；
   - 复制 `run_prologue.sh`、`topology-context.json`，`cp -a data/phase11/compiler-cache data/phase12/compiler-cache`；生成全部 25 项输入 JSON 并校验与 Phase 11 训练集零交集。**此时严禁读取任何 Phase 1 参考延迟结果。**
2. **Stage 1（全量离线预测与密码学封存 · `0 card-s` · 不可逆时间屏障）**：
   - 经 `data/phase12/run_prologue.sh`（`--runtime runc --network none`）对全部 25 项执行 4 档离线预测（常规场景 `--timeout 600`，`azure-128-*` 与 `azure-256-*` 用 `--timeout 1800`；可开 2–3 个独立容器并发加速）：
     ```bash
     data/phase12/run_prologue.sh predict run \
       --input data/phase12/inputs/target-<scenario>.json \
       --libraries data/phase11/store/releases/f11668fe0988446ea84d080a20c1e4dc \
       --binary data/phase11/build/prologue \
       --topology-context data/phase12/inputs/topology-context.json \
       --extrapolation <strict|controlled> [--max-extrapolation-ratio <2.0|4.0>] \
       --timeout <600|1800> \
       --output data/phase12/predictions/<rung>/<scenario>
     ```
   - 对每个触发 `cost_gap` 的场景追加 1 次 `--collect-gaps` 落盘 `data/phase12/predictions/gaps/<scenario>/cost-gaps.json`；记录每场景纯 CPU CLI 墙钟与纯引擎耗时；
   - 对每个产出 `result.json` 的 `(rung, scenario)`，在 `prologue-modeling` 容器内调用 `PredictionSeal.create(target_path, bound_deployment, LibraryRelease(frozen_release), result_path)` 落盘 `seal.json`（复用场景绑定 `data/physics-probing/phase1/inputs/qwen8-tp2-deployment.json`，新鲜场景绑定 `data/phase12/inputs/deployment.json`，`azure-32-kv8192` 双绑定）；
   - 汇总全部 `seal.json` / `result.json` 路径、SHA-256、deployment 绑定与 UTC ISO-8601 时间戳 **`sealed_at_utc`**（注：`PredictionSeal.create()` 本身不含时间戳字段，须由封存脚本显式记录）锁盘至 `data/phase12/sealed/seal-manifest.json`。
3. **Stage 2（独立新鲜 3× `--latency-only` 真机采集 · 仅卡 `[0, 1]`）**：
   - **前置门禁**：确认 `seal-manifest.json` 已完整落盘；
   - **先跑跨镜像锚点 `p12-parity-long-prompt`（3×）**，立即核对与 Phase 1 `long-prompt` 3× 中位数并写入 `parity_check.json`（若双镜像偏差 `> 5%`，立即排查宿主机状态并在报告醒目披露）；
   - 按小开销优先顺序依次采集 Stage 1 `controlled` 成功的新鲜场景：F1（`r8`, `r16`）→ F2 合成（`kv16384`, `kv4608`）→ F3 分块（`chunk256`, `chunk512`, `chunk1024`）→ F4 长度（`6k`, `8k`, `12k`, `decode-512`）→ F5 前缀（`prefix-scale-r8`，仅当 Stage 1 `complete`）→ F2 长流（`azure-32-kv8192`）：
     ```bash
     data/phase12/run_prologue.sh capture run --latency-only \
       --input data/phase12/inputs/capture-<scenario>.json \
       --deployment data/phase12/inputs/deployment.json \
       --source-image prologue-sglang:ubuntu22.04 \
       --timeout <360|600|1200> --budget-seconds <420|660|1260> --attempt-limit 1 \
       --output data/phase12/references/lat-<scenario>-rep<k>
     ```
     （`azure-32-kv8192` 用 `1200 / 1260`，`decode-scale-512` 用 `600 / 660`，其余用 `360 / 420`）；
   - 每结束 1 个容器立即按 `card_s = 2 × wall_s` 追加 `data/phase12/analysis/budget.json`；任何瞬态硬件抖动原样保留（遵循 Phase 11 `P11-C3-02` 诚实纪律）。
4. **Stage 3（先封后解端到端机审验真 · `0 card-s`）**：
   - 在 `--runtime runc --network none` 下，对全部有封印预测且有真机参考（19 份复用 P1 + 1 份 P1 `azure-32-kv8192` 交叉对照 + 39–42 份新鲜采集）的 `(rung, scenario, repeat)` 逐一运行：
     ```bash
     data/phase12/run_prologue.sh verify autonomous \
       --capture <ref_dir> \
       --libraries data/phase11/store/releases/f11668fe0988446ea84d080a20c1e4dc \
       --input data/phase12/inputs/target-<scenario>.json \
       --sealed-prediction data/phase12/sealed/<rung>/<scenario>/seal.json \
       --output data/phase12/verify/auto-<rung>-<scenario>-rep<k>
     ```
   - 校验全部输出均满足 `status == "compared"`、`reference_status == "qualified"`、`training.status == "separate"`、`native.specialization_loads == []`，0 次 `sealed_prediction_mismatch`。
5. **Stage 4（定量统计、终态冻结核验与报告撰写 · `0 card-s`）**：
   - 运行 `data/phase12/analysis/scripts/` 只读聚合脚本生成 `accuracy.json`、`extrapolation_audit.json` 与终态 `budget.json`；
   - 复跑不可变冻结审计写入 `freeze_audit.json`（`stage = "post"`），核查 `docker ps -a` 无孤儿容器、源码树零改动；
   - 撰写最终收口报告 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase12/report.md`。

---

## 四、物理卡时预算表（硬上限 `28,800 card-s`）

| 批次 | 场景 | 新鲜容器数 | 预计单次墙钟 (s) | 预计卡时 (`card-s`) | 分项上限 (`card-s`) |
| :--- | :--- | ---: | ---: | ---: | ---: |
| **Stage 0 & 1** | 建场 + 25 项 4 档离线预测 + 封印 + `--collect-gaps` | `0` | — | `0` | `0` |
| **Stage 2-F0** | `p12-parity-long-prompt` (3×) | `3` | `~60` | `360` | `700` |
| **Stage 2-F1** | `p12-var-concurrency-r8` (3×), `r16` (3×) | `6` | `85–100` | `1,110` | `1,800` |
| **Stage 2-F2 合成** | `p12-long-prompt-kv16384` (3×), `kv4608` (3×) | `6` | `60–75` | `810` | `1,400` |
| **Stage 2-F3 分块** | `p12-long-prompt-chunk{256,512,1024}` (9×) | `9` | `85–130` | `1,920` | `3,000` |
| **Stage 2-F4 长度** | `p12-prompt-scale-{6k,8k,12k}` (9×), `decode-scale-512` (3×) | `12` | `80–200` | `2,820` | `4,200` |
| **Stage 2-F5 前缀** | `p12-prefix-scale-r8` (条件 3×，仅当 Stage 1 `complete`) | `0–3` | `~80` | `0–480` | `900` |
| **Stage 2-F2 长流** | `p12-azure-32-kv8192` (3×) | `3` | `~560` | `3,360` | `4,800` |
| **Stage 3 & 4** | 全量 `verify autonomous` + 统计与报告 | `0` | — | `0` | `0` |
| **合计** | **全阶段（含 Phase 1 零卡复用 19 份）** | **`39–42`** | — | **`10,380–10,860`** | **软预警 `20,000` / 硬上限 `28,800`** |

> **预算护栏**：若累计触达 `20,000 card-s` 软预警线，立即暂停评估并保全已开展批次的 3× 完整性；触及或逼近 `28,800 card-s` 立即停止启动新容器并回报 `@coordinator`。

---

## 五、可机审出口门禁、强制停机护栏与交付物清单

### 5.1 强制可机审出口门禁（全项 `PASS` 方可收口）

| 编号 | 门禁项 | 机器校验判据 |
| :--- | :--- | :--- |
| **G1** | **严格零代码/镜像/库回调** | `git diff cd50eb7 -- src/ tests/ docker/ docs/design/ AGENTS.md` 为空；`freeze_audit.json` pre/post 的 Release 二进制 SHA-256、三镜像 ID 与 `release_sha256`（`f4b547feee...c0ad`）100% 一致；`data/phase10/`、`data/phase11/`、`data/physics-probing/phase1/` 修改文件数 `== 0` |
| **G2** | **密码学先封后解纪律** | `seal-manifest.json` 覆盖全部已预测 `(rung, scenario)` 且全部 `sealed_at_utc` 严格早于 Stage 2 全部容器启动时间与 Stage 3 全部验真输出时间；全部 `verify autonomous --sealed-prediction` 返回 `status == "compared"`、`reference_status == "qualified"`、`training.status == "separate"`、`native.specialization_loads == []`、0 次 `sealed_prediction_mismatch` |
| **G3** | **跨镜像基线一致性** | `parity_check.json` 完整记录 `p12-parity-long-prompt`（3× 冻结镜像）vs Phase 1 `long-prompt`（3×）以及 `p12-azure-32-kv8192`（3× 新采）vs Phase 1 `capacity-trial`（1×）的中位指标偏差与 CV% |
| **G4** | **主线 A 扫描与拐点覆盖** | `accuracy.json` 完整覆盖 F1（`c1/c4/r4/r8/r16`）、F2（`long-prompt` `16k/8k/4.6k` + `azure-32/128` `16k/8k` 驱逐拐点）、F3（`chunk 0/256/512/1024`）、F4（Prompt `4k/6k/8k/12k` + Decode `512`）、F5（`prefix-scale-r8` 实测或诚实缺口）及 `azure-256` 离线扩展耗时；逐场景并列报告 3× 中位误差、3× CV%、`< 6%` 核心达标状态与 CPU 加速比 |
| **G5** | **主线 B 外推与风险诚实度** | `extrapolation_audit.json` 完整落盘 4 档实跑覆盖与误差分布、全 $R$ 门控帕累托表（含 live `RatioExceeded`）、Spearman $\rho$ / Kendall $\tau$ / Pearson $r$ 相关性、4 档风险分桶、3 条单轴阶梯单调性、四象限虚报安全反查，以及**零过滤不利样本与全量 `template_gap` / `cost_gap` 台账**（含全部 3 个拒止探针与 `--collect-gaps` 根因） |
| **G6** | **卡时与现场洁净** | `budget.json` 累计 `card-s <= 28,800` 且仅使用物理卡 `[0, 1]`；`docker ps -a` 0 孤儿容器；`src/` 下 0 测试或脚本；未触碰 `.personal/` 或 `docs/note.md`；未执行 `git commit` / `git push` |

### 5.2 无人值守强制停机护栏（命中任一立即停机回报 `@coordinator`）

- 检测到任何冻结资产（代码 SHA、二进制、三镜像、`data/phase11/store`）发生非预期变更或指纹不匹配；
- 累计物理卡时逼近/触及 `28,800 card-s` 或主干模型配额耗尽；
- 宿主机 Ascend 驱动 / HCCS 故障、磁盘耗尽或容器连续非模型原因崩溃；
- 同一合同连续 `REDO > 2` 轮未收敛。

> **关键科学边界**：在 Phase 12 冻结盲测轨中，**观测到外推区高误差（`>= 6%`）、`template_gap`、`cost_gap` 或虚报安全盲区均属于核心科学实证结果，绝不构成停机修代码或回调库的理由**——必须原样定量披露，留待双审与窗口总账客观评判。

### 5.3 最终交付物与明确不做项

- **最终交付物**：
  1. 阶段收口报告：`docs/windows/2026-12-02_physics_modeling_and_modernization/phase12/report.md`（含执行摘要、冻结与先封后解审计、跨镜像基线一致性、主线 A 全表与四大拐点趋势、主线 B 4 档策略对比与 `ExtrapolationLedger` 相关性定量审计、零过滤不利样本与 `template_gap`/`cost_gap` 全表、物理卡时总账及对 Phase 13 的启示）；
  2. 机器可读账本：`data/phase12/sealed/seal-manifest.json` 及 `data/phase12/analysis/{freeze_audit,parity_check,accuracy,extrapolation_audit,budget}.json`。
- **明确不做项**：不修改任何源码/测试/镜像/二进制/`data/phase11/store`；不运行任何补采/拟合/发布命令；不采集多余 `--resource-trace` 或对 `azure-256` 跑高耗卡真机重复；不触碰 Phase 13 跨模型/跨拓扑配置；不过滤任何不利样本或边界缺口；不由 Worker 执行 `git commit` / `git push`。
