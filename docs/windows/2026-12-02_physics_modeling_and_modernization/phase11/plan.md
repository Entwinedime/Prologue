# Phase 11 执行合同：复杂调度、长流压力与轻量探针诊断（封版前终审）

> **合同版本**：`v1`（`AUTONOMOUS` 冻结可执行合同，由 `p11-plan-merge` 基于 `HEAD = 0d9432c` 实时源码仲裁定稿）  
> **轨道性质**：诊断轨（封版前最后一个可修代码/机制的诊断窗口；**严禁触碰 Phase 12–13 留出盲测集**；收官冻结代码 SHA、Release 二进制与三镜像，为 Phase 12 零代码回调盲测定锚）  
> **硬件与预算**：Ascend 910B3 同 NUMA 6 物理卡 **`[0, 1]`**（CPUs `144–167`），`Qwen3-8B` BF16（36 层，TP2，`page_size=16`，`attention_backend="ascend"`）；单阶段物理卡时硬上限 **`28,800 card-s`**（双卡 4 小时）

---

## 一、定位、经核验基线与不可逾越红线

### 1.1 经实时核验的起点基线（`HEAD = 0d9432c`）

| 资产 | 路径 / 标识 | 核验摘要 |
| :--- | :--- | :--- |
| **Git 基线** | `physics-modeling-and-modernization` @ `0d9432c` | Phase 1–10 全票 `PASS`（R2+R4 均 `0 Must Fix`），工作区干净 |
| **Release 二进制** | `data/phase10/build/prologue` | `sha256:dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734` |
| **本地三镜像** | `prologue-sglang:ubuntu22.04` / `prologue-control:ubuntu22.04` / `prologue-modeling:ubuntu24.04` | `cea8dd1ce3f9` / `c554e5a1afbd` / `714f7f2cf777` |
| **Phase 10 终版库** | `data/phase10/store-s04-clean/`（release `a6d377948395481e908db5afa3537980`） | 8 项 Tier 1（`hardware_global`）+ 4 项 Tier 2（`topology_link`）+ `config_id="qwen3-8b-tp2-p10"` 的 4 项 Tier 3 设备模型（`embedding` ×2、`paged_attention` ×2）+ base TP2 worker binding 与按 worker `domain` 隔离的 `host_interval` / `config_residual` |

### 1.2 实时源码关键契约锚点（`HEAD = 0d9432c`）

1. **结构域与有状态重放**：`NativeConfiguration.structure()`（`sglang/shared/configuration.py:72-80`）以 `prefix_cache`、`chunked_prefill`（`prefill_chunk_tokens > 0`）、`mixed_batches` 区分结构域，而 `max_total_tokens` / `max_prefill_tokens` / `max_running_requests` 为目标参数；`bootstrap_episodes()`（`sglang/acquisition/local_recipes.py:38-98`）已内置 `episode-chunk` 与 `episode-prefix`，且有状态切面通过 `preparation.replay` 强制原生重放（`local_recipes.py:364-367`）。
2. **`eviction → allocation_member` 触发机理**：`ASCEND.paged_extend_kernel_limit = 200` 页（`platforms/ascend/spec.py:15`，`page_size=16` 下即 **`>= 3200` tokens**），单请求超限时进入 `paged_alloc_extend_naive`，经 `AllocationIndices`（`sglang/shared/selection.py:118-212`）发射 `allocation_member` 及 `allocation_parts`（`existing_page` / `full_pages` / `last_page`）。
3. **两级因果 Host 粗化证据**：`coarsen_host_bursts()`（`src/engine/core/graph/coarsen.cpp:545-551`）先后执行 Level 1（`control` 线程）与 Level 2（`submission` 线程）折叠；`capture project --product graphs --keep-intermediates` 底层执行 `prologue project --evidence`，在 `work/{0,1}-graph.json` 写出 `evidence.work_bursts`、`evidence.folded_events` 与 `evidence.events`（`graph_io.cpp:601-636`）。
4. **轻量探针输出契约**：`capture run --performance-timing` 启用 `AscendLightweightProfile`（`enable_structure(0)` + `ProfilerActivity.NPU` + `Level0` + `AiCoreNone` + `ClockCheckpoints`）与 `BatchTiming`（仅挂 `select` / `run_batch` / `process_result` 三粗钩子，`observation/timing.py:780-891`、`profiling.py:360-401`），产物 `record.json` 含 `performance_profile`（单数，`{"profile": ..., "clocks": "clocks.json"}`）、`batch_timing.calls` 与 `specialization_loads`；注意 `deployment.py:102` 保留 `LD_PRELOAD` 供 `NativeBridge` 禁结构录并采时钟。
5. **机审验证契约**：
   - `verify structure`：`result.json` 顶层 `status == "structure_matched"`、`comparison_status == "actions_matched"`、`training.status == "separate"`、`timing.clock_realization.nudged == 0`；`comparison/actions.json` 中 `counts == {}`、`actions_compared > 0`（`verification/common.py:20`、`structure.py:233-278`）。
   - `verify autonomous --sealed-prediction <seal.json>`：`seal.json` 须在离线无卡预测后由 `PredictionSeal.create(input_path, deployment, LibraryRelease(release_dir), result_path)` 生成（`verification/autonomous.py:44-46`）；机审通过时返回 `status == "compared"`、`training.status == "separate"`、`reference_status == "qualified"`、`native.specialization_loads == []`。

### 1.3 不可逾越红线

- **受保护资产只读**：**严禁修改、覆盖或清空 `data/phase10/` 任何目录**（含全部 `store*`、`compiler-cache/`、`runs/`、`references/`、`verify/`、`analysis/`）及 `data/physics-probing/phase1/`；Phase 11 所有产物严格限定于 `data/phase11/`。
- **Phase 12–13 留出集零污染**：**严禁运行、补采、拟合或引用**以下留出负载：
  - Phase 12 单配置留出（Phase 1 已封存 24/24 参考与扫点）：`long-decode-c1`、`long-decode-c4`、`long-prompt`、`long-prompt-chunk256`、`var-concurrency-r4`/`r8`、以及来自 `AzureLLMInferenceTrace_conv_1week.csv`（2024-05-12）行 `1..256` 的 `azure-{32,128,256}-kv{8192,16384}`；
  - Phase 13 多拓扑留出：`TP4`、`Mistral-7B`、`PP`、`PD`、`MoE-EP`。
- **双标尺与零 fudging**：精度目标保持 **`< 6%`**（TTFT / TPOT / Tokens/s，零硬编码倍率、零残差补偿表、零看参考调参）；任何源码/测试改动严格贯彻 `AGENTS.md §1` 与 `swarm-workflow.md §4` 四层宪法，正式单测统一落入根 `tests/`（禁止在 `src/` 留测试文件）。
- **环境与仓库红线**：CPU 编译、检查、单测、离线预测封存与 `verify` 一律在 `--runtime runc --network none` 执行；物理 910B3 采集显式使用 `--runtime ascend` 且仅用物理卡 `[0, 1]`；严禁读写 `.personal/` 或 `docs/note.md`；`Impl` Worker 严禁执行 `git commit` 或 `git push`。

---

## 二、隔离工作区与务实资产复用（`中庸之道`）

### 2.1 `data/phase11/` 目录布局

```text
data/phase11/
├── run_prologue.sh          # 复刻 data/phase10/run_prologue.sh（runc --network none 入口）
├── build/                   # 起点 cp -a 自 data/phase10/build/prologue；若 C++ 改动则原地重编覆盖
├── compiler-cache/          # 起点 cp -a 自 data/phase10/compiler-cache（76 MB，热 Triton 缓存且零回写 phase10）
├── store/                   # 起点 cp -a 自 data/phase10/store-s04-clean（30 MB，保持库内硬链且零污染 phase10）
├── store-final/             # [按需] 仅当 Class 1/2 改动影响历史样本/模板口径时构建的纯净封版库
├── inputs/                  # deployment.json, topology-context.json, target-*.json, capture-*.json, explore-*.json
├── runs/                    # Stage 0 preflight + Stage 1 四波次 predict explore 会话
├── references/              # 独立 --latency-only（3×）与 --resource-trace / --performance-timing 录制
├── sealed/                  # 离线无卡预测 result.json + seal.json（PredictionSeal）
├── verify/                  # verify structure 与 verify autonomous --sealed-prediction 输出
├── analysis/                # 一次性分析脚本与机读账本（coarsening.json, probe_efficiency.json, accuracy.json, budget.json）
└── freeze-manifest.json     # Phase 11 封版冻结清单
```

### 2.2 务实复用与零浪费策略

1. **热库起步 + 共享设备原语**：`data/phase11/store/` 以 `cp -a` 克隆自 `store-s04-clean`（release `a6d377948395481e908db5afa3537980`），立刻免去 ~720 card-s 冷启基建与 12 项 Tier 1/2 微探针重采。`topology-context.json` 沿用 `attributes.config_id = "qwen3-8b-tp2-p10"`：经核验 `costs.json` 中 `config_id` 域仅存 Tier 3 设备模型（`embedding`、`paged_attention`），而 `host_interval` 与 `config_residual` 按含 `cache`/`scheduling` 的完整 worker `domain` 自动隔离，因此在同物理 `Qwen3-8B TP2 page_size=16` 下复用设备模型既物理精确又大幅提速。
2. **避免 `predict explore` 笛卡尔积浪费**：`ExplorationTask.explore()`（`workflow/exploration.py:108`）按 `configurations × workloads` 笛卡尔积展开目标，因此 Stage 0/1 拆为 **4 份单配置输入清单**（精准对应 7 个目标，零多余组合）：
   - `explore-base-kv8192.json`（1 配置 × 3 负载：`p11-long-decode`、`p11-var-queue`、`p11-online-kv8192`）
   - `explore-base-long-prompt.json`（1 配置 × 1 负载：`p11-long-prompt`）
   - `explore-prefix.json`（1 配置 × 2 负载：`p11-prefix-hit`、`p11-kv8192-evict`）
   - `explore-chunk256.json`（1 配置 × 1 负载：`p11-chunk256`）
3. **三向对照零重复采集**：`p11-long-decode` 与 `p11-var-queue` 的 3× `--latency-only` 与 `--resource-trace` 录制同时服务于 **B1（粗化/结构）、B3（轻量探针三向对比）与 B4（封印精度）**，严禁重复采集同场景同模式参考。
4. **按需纯净重建**：若 Phase 11 未修改观测/探针/拟合口径，直接以 `data/phase11/store/` 最新 release 封版；若 Class 1/2 修复改变了观测口径、模板语义或引擎计时逻辑，必须在重编受影响二进制/镜像后对受影响资产执行最小范围纯净重采（写入 `data/phase11/store-final/`）并回归验证。

---

## 三、主线 A：复杂调度与长流压力矩阵（7 场景，零留出重叠）

全部场景基于 `Qwen3-8B` BF16（TP2，`page_size=16`，`attention_backend="ascend"`，物理卡 `[0, 1]`），与 Phase 1 / Phase 12–13 留出集 **100% 互斥**。

| 场景 ID | 配置（`mr / kv / mpt / chunk / pfx`） | 确定性负载规格（均与留出集互斥） | 核心压力与验证目的 |
| :--- | :--- | :--- | :--- |
| **`p11-long-prompt`** | `4 / 16384 / 512 / 0 / false` | 4 请求到达 `0, 150, 300, 450 ms`，`prompt=[768, 1536, 3328, 3690]`，`output=16`（总 KV `9386 <= 16384`） | 独立隔离长 Prompt 建模；`3328`（208 页对齐）与 `3690`（230 页+10 尾）双向跨越 `200` 页阈值，直击 `paged_alloc_extend_naive` 与 `eviction → allocation_member`（`full_pages` / `last_page`） |
| **`p11-long-decode`** | `4 / 8192 / 512 / 0 / false` | 4 请求到达 `0, 0, 200, 200 ms`，`prompt=[128, 192, 128, 192]`，`output=160`（共 `640` tokens、~165 Decode 步） | 长流误差漂移、高频异步发射下 Host 粗化压缩比与残差占比稳定性、轻探针核心对照 |
| **`p11-var-queue`** | `4 / 8192 / 512 / 0 / false` | 10 请求分 4 波突发（`0×4, 100ms×2, 800ms×2, 1800ms×2`），异构 `prompt=[96, 160, 256, 384, 128, 320, 192, 352, 112, 288]`、`output=[24, 64, 40, 80, 32, 72, 48, 88, 28, 60]`（总 `536` tokens） | 超额并发排队（`10 > mr=4`）、高频 `filter_batch` / `merge_batch`、异构上下文 `skew` `paged_attention` 与排队主导 P95 TTFT |
| **`p11-prefix-hit`** | `4 / 8192 / 2048 / 0 / true` | 声明 `prefixes: [{"id":"p0","tokens":512}, {"id":"p1","tokens":256,"parent":"p0"}]`（`p0=512, p1=768`）；6 请求分 3 波（`0 / 3000 / 6000 ms`，波间留足 `~2.1 s` 完工落盘进 RadixCache）：Wave 1 冷插 `p1(prompt=896,out=16)`；Wave 2 命中+分裂 `p0(640,16)` 与全命中 `p1(960,16)`；Wave 3 混发 `p0(704,24)`、`p1(896,24)` 与冷 miss（无 `prefix_id`，`320,24`） | 检验 `prefix_cache=true` 自动建档（`episode-prefix`）、`cache_match`/`cache_insert`/`_split_node` 与前缀命中加速预测 |
| **`p11-kv8192-evict`** | `4 / 8192 / 2048 / 0 / true` | 6 请求分 2 波、无共享前缀：Wave 1（`0 ms` ×3，`prompt=2048, out=16`，完工后留存 `6192` 可驱逐 tokens 于 RadixCache）；Wave 2（`6000 ms` ×3，`prompt=1536, out=16`，需 `4656` tokens > 剩余 `2000`） | 在 `kv8192 + RadixCache` 下真实触发 **`evict_from_tree_cache` LRU 驱逐**（`>= 2656` tokens，`pages.free/flush/sort`）与背压 |
| **`p11-chunk256`** | `4 / 8192 / 512 / 256 / false` | 4 请求到达 `0, 100, 350, 700 ms`，`prompt=[384, 640, 1024, 1536]`（跨越 2/3/4/6 分块），`output=24` | 直击 Phase 1 `chunk256 missing_worker_binding`，检验 `episode-chunk` 自动建档、多段分块续传（`context_tokens > 0`）与 `preparation.replay` |
| **`p11-online-kv8192`** | `4 / 8192 / 512 / 0 / false` | 容器内用 `example/coarse_graph/azure_workload.py` 从 **2023-11-16 独立轨迹** `data/deprecated/architecture-acquisition-performance/rounds/17/trace-source/AzureLLMInferenceTrace_conv.csv` 抽取 **`--first-row 1009 --requests 12`**（span `2.04 s`，`prompt=[165..4119]` 含 `4082/4079/4119` 三个 `>=3200` 长输入，`output=[49..409]` 总 `1791` tokens，`max(p+o)=4178 <= 8192`） | 真实线上重尾分布 + 突发排队 + `kv8192` 容量背压（双 `4082/4079` 叠加超 `8192`）+ 自然触发 `extend_naive`；与 Phase 1/12 的 2024 `conv_1week` 轨迹 100% 物理互斥 |

> **输入生成约束**：`azure_workload.py` 使用 Python 3.10+ 语法，须在 `prologue-modeling:ubuntu24.04`（Py3.12）内执行；`prefixes` 使用 `common/workload.py` 规范字段（`id`、`tokens`、`parent`，请求侧引用 `prefix_id`）。

---

## 四、主线 B：四大核心机制压力检验规程

### B1. 因果两级 Host 异步发射粗化检验（落盘 `data/phase11/analysis/coarsening.json`）

- **检验对象**：必选 **`p11-long-decode`** 与 **`p11-var-queue`**；若 `p11-prefix-hit` 或 `p11-chunk256` 模板收敛，追加 1 个有状态场景抽检。
- **执行链路**：独立 `capture run --resource-trace` → `capture project --product graphs --keep-intermediates`（产出带 `evidence` 的 `work/{0,1}-graph.json`）→ `verify structure`（对照独立录制与冻结 release）。
- **三项量化输出**：
  1. **两级压缩比**：解析 `work/{0,1}-graph.json` 中的 `events`、`work`、`resources`、`evidence.work_bursts` 与 `evidence.folded_events`，计算粗化前后总事件与 Host 工作段压缩比，并按线程角色拆分 **Level 1（`control`）vs Level 2（`submission`）** 贡献，验证 165 步长流下压缩比稳定不退化；
  2. **因果保真度**：`verify structure` 须达成 `status == "structure_matched"`、`comparison_status == "actions_matched"`、`training.status == "separate"`、`timing.clock_realization.nudged == 0`、`comparison/actions.json` `counts == {}`；
  3. **非设备残差占比**：使用 C++ 引擎 `prologue work-identities <graph> <work.json> --topology-context ...` + `prologue cost-points <work.json> <costs.json> <est.json> --bindings` 统计总工作段数与预测服务时长在 ① Tier 1–3 物理原语、② 粗化后 `host_interval`、③ `config_residual` 三类中的占比，核验长流下残差占比稳定可控、无系统漂移。

### B2. 模板抽象边界定界（`Class 1` / `Class 2` / `Class 3`）

对 `eviction → allocation_member`（`p11-long-prompt`、`p11-online-kv8192`）、`chunk256`（`p11-chunk256`）与 `prefix_cache` / `kv8192` 驱逐（`p11-prefix-hit`、`p11-kv8192-evict`）按两步定界：

1. **Stage 0 零卡静态预检**：对 4 份 `explore-*.json` 跑纯 CPU `predict explore --collect-gaps`（不传 `--deployment`，只读当前 release），确认所有未见域/分支均诚实快速失败并给出精确 `template-gap.json` / `cost-gaps.json`，无引擎崩溃或静默误配；
2. **Stage 1 有界自动补采检验**：加 `--deployment` 逐波运行 `predict explore`，实证 `LocalWorkerBinding`（`episode-chunk`/`episode-prefix`）与 `LocalSchedulerBatch`（含 `preparation.replay`）能否闭合各缺口；
3. **三分类处置纪律**：
   - **Class 1（实现/并发 Bug）**：如 `BatchOperands.cut` 漏抓合法切面、`replay` 状态错位、`AllocationIndices`/钩子漏字段、引擎或探针边界缺陷 → **原地根治 + 在根 `tests/` 补领域回归单测**；
   - **Class 2（物理/机制/抽象缺陷）**：支持路径内系统性缺口（如 `bootstrap_episodes` 覆盖不足、`LocalSchedulerBatch` 合法重放缺参数、Host 粗化误切动作边界、长上下文/分块/前缀物理偏差 `>= 6%`）→ **中小型机制缺陷**按 `status.md` 授权在本 Phase 闭环设计修复（遇高不确定性时同时 `@p11-adv-a-rN @p11-adv-b-rN` 咨询双只读顾问）；**若涉及重大架构推翻或物理前提不成立，立即停机汇报 `@coordinator`**；
   - **Class 3（明确搁置的跨分支模板泛化边界 / 硬件自然抖动）**：遵循 `outline.md §三.1`，**严禁手写逆向 SGLang 控制流特例补丁**；对确实落于本地重放边界之外的未见分支缺口，保存原始 `template-gap.json`、触发条件与成因，诚实登记至 `phase11/report.md` 边界台账。

### B3. `--performance-timing` 轻量探针三向受控对照（落盘 `data/phase11/analysis/probe_efficiency.json`）

- **对照对象与条件**：**`p11-long-decode`** 与 **`p11-var-queue`**（同输入、同卡 `[0, 1]`、同 `compiler-cache`）：
  - **A 组（无插桩基准）**：`capture run --latency-only`（复用 Stage 3 的 3× 独立参考，得中位数与自然 CV%）；
  - **B 组（轻量探针）**：`capture run --performance-timing`（1×–2×）；
  - **C 组（全量结构插桩）**：`capture run --resource-trace`（复用 Stage 2A 录制）。
- **四项量化验收**：
  1. **端到端畸变**：B 相对 A 中位数、C 相对 A 中位数的 `Δ%`（P95 TTFT、Mean/Median TPOT、Tokens/s、Makespan），对照自然 CV 带；
  2. **落盘体积降幅**：`du -sb` 对比 B vs C 总目录字节数与细分项（`device-profile`、JSON 记录、runtime 日志），标明倍数与降幅 %；
  3. **采集耗时与卡时降幅**：对比 B vs C 容器墙钟、采集窗口耗时与物理卡秒，以及 B 相对 A 的净开销；
  4. **产物完整性**：核验 `timing/rank-{0,1}/record.json` 含完整 `performance_profile`（`device-profile/*_ascend_pt` + `clocks.json`）、非空且步数吻合的 `batch_timing.calls` 与 `specialization_loads == []`。若暴露 `enable_structure(0)` 下 `LD_PRELOAD` 异常畸变或钩子缺陷，按 Class 1/2 根治。

### B4. 端到端封印精度（`< 6%` 目标，零 fudging）与 CPU 仿真加速比（落盘 `data/phase11/analysis/accuracy.json`）

- **先封存、后解封**：对全部收敛至 `complete` 的场景，先在 `--runtime runc --network none` 下运行 `predict run`（默认优先 `--extrapolation strict`；若触发支持域外推则并列记录 `--extrapolation controlled` 及 `extrapolation` 字段的 `max_extrapolation_ratio` / `extrapolated_axes`，绝不掩盖），调用 `PredictionSeal.create(...)` 生成 `seal.json`。
- **独立真机参考与机审**：在 `[0, 1]` 上对收敛场景采集 **3×**（状态化场景在预算紧张时不少于 2×，默认 3×）独立 `--latency-only` 参考（绝不发布入库），执行 `verify autonomous --sealed-prediction <seal.json>`，确保 `status == "compared"`、`training.status == "separate"`、`native.specialization_loads == []`。
- **精度与加速比口径**：
  - 全收敛场景对照 **`< 6%`** 标尺报告 P95 TTFT、Mean/Median TPOT、Tokens/s 相对真机中位数误差、真机自然 CV% 与每请求 MAPE；若任一支持域内场景误差 `>= 6%`，联合 `verify structure`、`BatchTiming` 与 `cost-points` 做物理分解定位并按 Class 1/2 根治（零 fudging），复测收敛后再封版；
  - 逐场景记录 CPU 仿真墙钟与仿真加速比（`simulated_makespan / cpu_sim_wall_time`）。

---

## 五、分阶段执行流与物理卡时预算账本（硬上限 `28,800 card-s`）

### 5.1 执行阶段

1. **Stage 0（隔离建场与零卡预检，`0 card-s`）**：克隆 `data/phase11/{build,compiler-cache,store}`（`cp -a`）并复刻 `run_prologue.sh`；在 `prologue-modeling` 内生成 7 场景目标/采集/探索 JSON（校验与 Phase 1 留出集零重叠）；对 4 份 `explore-*.json` 跑纯 CPU `predict explore --collect-gaps`，汇总初始 `template_gap` / `cost_gap` 基线。
2. **Stage 1（四波增量补采与模板定界）**：依次对 `explore-base-kv8192` → `explore-base-long-prompt` → `explore-prefix` → `explore-chunk256` 运行 `predict explore --deployment data/phase11/inputs/deployment.json`；每波即时审查收据、收敛状态与 gap，对暴露的 Class 1/2/3 问题完成定性。
3. **Stage 2（机制体检：粗化 + 结构 + 轻量探针）**：对 `p11-long-decode`、`p11-var-queue`（+1 收敛状态化场景）运行 `capture run --resource-trace` → `capture project --product graphs --keep-intermediates` → `verify structure` 并做 B1 统计；对 `p11-long-decode`、`p11-var-queue` 运行 `capture run --performance-timing`。
4. **Stage 3（离线封存与独立真机解封验收）**：无卡生成全部收敛场景的 `result.json` + `seal.json`；采集独立 `--latency-only` 参考（同时补齐 B3 对照 A 组）；执行 `verify autonomous --sealed-prediction` 并汇总 B3/B4 定量账本。
5. **Stage 4（问题根治、按需重编与纯净复测）**：若 Stage 1–3 暴露 Class 1 或中小型 Class 2 缺陷，按四层宪法根因修复并补 `tests/` 领域单测；按改动层重编 Release 二进制和/或 Docker 镜像（核验 `.py`/`.so` 100% 一致），对受影响资产执行最小范围纯净重采与重新封存复测。
6. **Stage 5（全量门禁、收口报告与封版清单）**：运行全部 CPU 隔离门禁；生成 `data/phase11/freeze-manifest.json` 与 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/report.md`；复核 `data/phase10/` 零改动与无孤儿容器。

### 5.2 物理卡时预算表（`card-s = 2 × 物理容器墙钟秒`）

| 阶段 | 主要活动 | 预计容器数 | 预计卡时（`card-s`） | 分项上限（`card-s`） |
| :--- | :--- | ---: | ---: | ---: |
| **Stage 0** | 隔离克隆 + 输入生成 + 纯 CPU 预检 | `0` | `0` | `0` |
| **Stage 1** | 4 波增量补采（复用 `store-s04-clean` Tier 1/2 与 base 绑定） | `8–14` | `2,500–4,500` | `6,500` |
| **Stage 2A** | `--resource-trace`（2–3 场景） | `2–3` | `1,400–2,200` | `3,000` |
| **Stage 2B** | `--performance-timing`（2 场景） | `2` | `650–1,000` | `1,500` |
| **Stage 3** | 独立 `--latency-only` 参考（最多 7 场景 × 3 重复，与 B3 共享） | `18–21` | `5,500–7,800` | `9,500` |
| **Stage 4** | Class 1/2 修复后回归重采 / 纯净复测预备金 | `0–16` | `0–6,000` | `8,300` |
| **合计** | **全 Phase 11 累计物理卡时** | **`30–56`** | **`10,050–21,500`** | **软预警 `20,000` / 硬上限 `28,800`** |

> **预算护栏**：累计达 `20,000 card-s` 时立即盘点剩余关键路径（优先保 Stage 3 封印验收与 Stage 4 封版回归，必要时将非核心状态化场景参考重复由 3× 收敛至 2×）；逼近或触及 `28,800 card-s` 立即停止启动新容器、保全现场并汇报 `@coordinator`。

---

## 六、验收门禁与强制停机护栏

### 6.1 CPU 隔离门禁（`--runtime runc --network none`，收官必全绿）

1. **C++23 引擎与探针 CTest**（`prologue-modeling:ubuntu24.04`）：Release **`>= 6/6`**、ASan+UBSan **`>= 6/6`**；
2. **Ascend 探针 CTest**（`prologue-sglang:ubuntu22.04`，GCC 11.4 + CANN 头文件）：Release **`>= 3/3`**、ASan+UBSan **`>= 3/3`**；
3. **格式与目录洁净**：`clang-format --dry-run --Werror` 0 违规、`ruff check` / `ruff format --check` 0 错、`src/` 下 `0` 个测试文件、无遗留临时脚本；
4. **跨版本 Python 单测**：`prologue-modeling:ubuntu24.04`（Py3.12）、`prologue-sglang:ubuntu22.04`（Py3.11）、`prologue-control:ubuntu22.04`（Py3.11）均 **`>= 60/60 OK`**；
5. **镜像一致性**（若修改源码）：重建受影响镜像后，容器内全部 `.py` 文件与工作区逐文件 SHA-256 100% 一致，重建 `.so` 已更新到位。

### 6.2 910B3 真机与科学门禁（`--runtime ascend`，卡 `[0, 1]`）

1. **主线 A**：全部 7 个不相交复杂场景均给出明确闭环结论（完整收敛或经实证确认的 Class 3 边界记录）；全部收敛场景均完成 `verify autonomous --sealed-prediction`（`status == "compared"`、`training.status == "separate"`、`specialization_loads == []`），支持域内 TTFT / TPOT / Tokens/s 误差达标 **`< 6%`**（零 fudging；外推轴如实披露），附真机 CV% 与 CPU 仿真加速比。
2. **主线 B**：
   - B1：`coarsening.json` 完整列出 `control`/`submission` 两级压缩比与非设备残差占比，且代表场景 `verify structure` 达成 `status == "structure_matched"`、`timing.clock_realization.nudged == 0`、`counts == {}`；
   - B2：`eviction → allocation_member`、`chunk256`、`prefix_cache` / `kv8192` 驱逐完成清晰 Class 1/2/3 定界并附证据路径；
   - B3：`probe_efficiency.json` 完成 A/B/C 三向畸变、落盘体积降幅、采集耗时降幅与 `record.json` 完整性核验。
3. **资产洁净**：无孤儿容器、`data/phase11/store/.library.lock` 完整、`data/phase10/` 与 `data/physics-probing/phase1/` 零修改、总卡时 `<= 28,800 card-s`。

### 6.3 无人值守强制停机护栏（命中任一立即停机回报 `@coordinator`）

- 触发**重大 Class 2 架构/物理分歧**（需推翻核心抽象或零 fudging 下物理前提不成立）；
- 同一合同连续 **`REDO > 2` 轮**未收敛；
- 累计物理卡时触及 **`28,800 card-s`** 或主干模型配额耗尽；
- 宿主机 Ascend 驱动/HCCS 异常、磁盘耗尽或受保护资产校验异常。

---

## 七、🔒 Phase 11 封版冻结里程碑（Phase 12 盲测交接契约）

1. **`p11-impl` 交付物**：
   - `docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/report.md`：含 7 场景精度/CV/外推/加速比总表、Host 粗化与 `verify structure` 审计表、`--performance-timing` 三向效率表、Class 1/2/3 完整台账、卡时总账及 CPU/910B3 门禁证据；
   - `data/phase11/freeze-manifest.json`：登记冻结 Release 二进制路径与 SHA-256（`data/phase11/build/prologue`）、三镜像完整 ID/Digest 与 `.py`/`.so` 一致性摘要、封版性能/模板库路径与 `release_id`、Class 3 已知边界清单（`git_commit_sha` 置为 `"PENDING_COORDINATOR_COMMIT"`）。
2. **双审仲裁 `PASS`**：经 `p11-rev-{a,b}-rN` 与 `p11-rev-merge-rN` 裁决 `PASS`（`0 Must Fix`）。
3. **`coordinator` 最终落锚**：按 `status.md` `AUTO_LOCAL_COMMIT_ON_PASS` 策略显式分层本地 `git commit`（严禁 `git push`、严禁 `git add -A`/`.`），将落盘后的不可变 40 位冻结提交 SHA 回填至 `status.md`、`log.md` 与 `data/phase11/freeze-manifest.json`；自 **Phase 12** 起零代码回调开展盲测。

---

## 八、明确不做项（防膨胀边界）

- 不触碰 Phase 12–13 任何留出负载（Phase 1 24/24 参考与 `conv_1week` 行 `1..256`，以及 `TP4 / Mistral / PP / PD / MoE-EP`）；
- 不手写针对未见调度控制流分支的逆向特例补丁；
- 不引入任何硬编码倍率、残差补偿表、向后兼容壳或同仓兄弟防御性校验；
- 不将一次性分析脚本放入 `src/` 或 `tests/`（统一落盘 `data/phase11/analysis/`）；
- 不由 Worker 执行 `git commit` / `git push`。
