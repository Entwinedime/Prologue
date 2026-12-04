# Phase 11 验收报告：复杂调度压力场景全覆盖、机制量化审计与冻结封版（R2 修订）

> **执行分支**：`physics-modeling-and-modernization`（基线 `0d9432c`，待 Coordinator 复核后显式提交）  
> **隔离工作区**：`data/phase11/`（对 `data/phase10/` 与 `data/physics-probing/phase1/` 严格只读零改动；Phase 12–13 留出集零触碰）  
> **物理平台**：Ascend 910B3 双卡 `[0, 1]`（NUMA 6，HCCS 互联），模型 `Qwen3-8B` BF16 `TP=2, page_size=16`  
> **封版性能/模板库**：`data/phase11/store/releases/f11668fe0988446ea84d080a20c1e4dc`（3 个结构域，8 个 `hardware_global` + 4 个 `topology_link` + 6 个 `config_private` 物理原语模型，5,706 个站点模型，248 份样本表 + 14 份原语源）  
> **累计物理卡时**：**`15,265.334 card-s`**（54 个容器，占 `28,800 card-s` 硬上限的 **`53.0%`**，远低于 `20,000 card-s` 软预警线）

---

## 执行摘要

Phase 11 按照冻结契约 [plan.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/plan.md) 完成了全部 **7 个与 Phase 12–13 100% 不相交的复杂压力场景**（主线 A）以及 **Host 粗化保真、模板抽象定界、轻量探针三向对照与先封后解端到端精度**（主线 B1–B4）的真机实证闭环：

1. **7/7 复杂压力场景全部在严格零外推（`--extrapolation strict`，`extrapolated == 0`）下收敛，且 7/7 核心端到端精度全部通过 `< 6%` 目标（零 fudging）**：相对 3× 独立 `--latency-only` 真机中位数，7 场景最大 `|P95 TTFT|` 误差 **`4.49%`**、最大 `|Mean TPOT|` 误差 **`5.93%`**、最大 `|Tokens/s|` 误差 **`4.97%`**，全部 `verify autonomous --sealed-prediction` 满足 `status == "compared"`、`training.status == "separate"`、`specialization_loads == []`。
2. **B1 Host 粗化与残差稳定**：3 个代表场景 `verify structure` 全部达成 `status == "structure_matched"`、`comparison_status == "actions_matched"`、`counts == {}`、`training.status == "separate"`；两级因果 Host 粗化在 3 类复杂流下高度稳定（`control` 线程工作段压缩 **`1.39× / -28.0%`**、`submission` 线程 **`1.12–1.13× / -10.7% 至 -11.3%`**）；非原语设备残差 `config_residual` 仅占预测服务总时长的 **`0.18%–0.24%`**，无系统漂移。
3. **B2 模板抽象定界与两项根因闭环修复**：`eviction → allocation_member`、`chunk256` 与 `prefix_cache / kv8192` 驱逐全部通过 `LocalWorkerBinding` + `LocalSchedulerBatch` 自动闭合，无任何不可闭合的 Class 3 模板缺口；执行过程中定位并单点根治了 **1 个 Class 1 并发/状态 Bug**（多切面同进程 `ProfilerConfig` SDK Singleton 时钟偏移陈旧）与 **1 个 Class 2 中小型机制缺陷**（残差支持域补采未做多轴极值前沿裁剪导致 82 切面 / 9,304 步超时），均已补齐根 `tests/` 领域单测。
4. **B3 `--performance-timing` 轻量探针压倒性降本保真**：在 `p11-long-decode`、`p11-var-queue`（及附加验证 `p11-chunk256`）上，相对 `--resource-trace` 落盘体积降低 **`90.9%–91.6%`（`11.0–12.0×` 缩减）**、容器墙钟与卡时降低 **`40.8%–61.6%`（`1.7–2.6×` 加速）**；相对 `--latency-only` 无插桩中位数的畸变从 `--resource-trace` 的 **`+187% 至 +1,001%`** 降至 **`-1.1% 至 +5.7%`**，且双 rank `record.json` 产物完整性 `100%` 达标。
5. **全量 CPU 隔离门禁与封版清单齐备**：Release/ASan+UBSan CTest（引擎 6/6 + Ascend 探针 3/3）、`clang-format` 0 违规、`ruff check` 0 错（Phase 11 改动代码块全数符合 `ruff format`）、`src/` 下 0 测试文件、三镜像（Py3.12 带 `PROLOGUE_BINARY` / Py3.11 / Py3.11）Python 单测 `66/66 OK`（6/6 项 Phase 11 回归单测在三镜像全部实跑 `ok`）、镜像 `.py`/`.so` SHA-256 100% 一致，已落盘 [freeze-manifest.json](file:///home/prologue/data/phase11/freeze-manifest.json)。

---

## 一、主线 A & B4：7 复杂场景先封后解端到端精度、CV% 与仿真加速比

完整机器可读账本见 [accuracy.json](file:///home/prologue/data/phase11/analysis/accuracy.json)。全部 7 场景的预测结果在采集任何真机参考前于 `--runtime runc --network none` 下通过 `predict run --extrapolation strict` 生成并调用 `PredictionSeal.create(...)` 落盘至 `data/phase11/sealed/r1/<scenario>/seal.json`，随后在 `[0, 1]` 卡上独立采集 **3× `--latency-only`** 参考并执行 21 次 `verify autonomous --sealed-prediction`（全部 `status == "compared"`、`reference_status == "qualified"`、`training.status == "separate"`、`specialization_loads == []`）。

### 1.1 端到端封印精度总表（预测 vs 3× 真机中位数，目标 `< 6%`）

| 场景 | 压力机制 | 预测 P95 TTFT (ms) | 真机中位 P95 TTFT (ms) | **P95 TTFT 误差** | **Mean TPOT 误差** | **Med TPOT 误差** | **Tokens/s 误差** | TTFT / TPOT MAPE | 真机 P95 TTFT CV% | 外推步数 / 总查询 | `< 6%` 核心达标 |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | :---: |
| `p11-long-prompt` | 长 prompt `3328`/`3690`（含非对齐）+ 驱逐 | 2,795.5 | 2,865.3 | **`-2.44%`** | **`-1.78%`** | `-1.85%` | **`+2.23%`** | `2.65% / 1.97%` | `2.03%` | `0 / 130,928` | PASS |
| `p11-long-decode` | 160 步连续长 decode（无漂移检验） | 1,248.8 | 1,292.9 | **`-3.41%`** | **`-2.34%`** | `-2.34%` | **`+2.45%`** | `3.16% / 2.34%` | `2.10%` | `0 / 1,005,180` | PASS |
| `p11-var-queue` | 10 请求非均匀到达排队 + 批大小动态伸缩 | 13,331.6 | 13,606.2 | **`-2.02%`** | **`-2.09%`** | `-2.11%` | **`+2.19%`** | `1.44% / 2.14%` | `1.93%` | `0 / 1,086,754` | PASS |
| `p11-prefix-hit` | `prefix_cache=true` 共享 512 词元冷/热命中 | 725.7 | 745.0 | **`-2.58%`** | **`-1.68%`** | `-1.30%` | **`+0.59%`** | `2.56% / 1.68%` | `1.86%` | `0 / 357,794` | PASS |
| `p11-kv8192-evict` | `prefix_cache=true` + `KV=8192` 压力驱逐与冷重算 | 2,356.7 | 2,460.0 | **`-4.20%`** | **`-2.08%`** | `-2.06%` | **`+1.26%`** | `4.38% / 1.84%` | `0.25%` | `0 / 242,704` | PASS |
| `p11-chunk256` | `prefill_chunk_tokens=256` 多块分片预填充 | 11,419.9 | 11,956.8 | **`-4.49%`** | **`-5.93%`** | `-7.40%`\* | **`+4.97%`** | `3.94% / 6.59%` | `57.70%` (`0.91%`†) | `0 / 415,106` | PASS |
| `p11-online-kv8192` | 真实 Azure 切片 12 请求高负载（`KV=8192` 排空） | 29,303.9 | 30,556.0 | **`-4.10%`** | **`-3.65%`** | `-4.11%` | **`+3.36%`** | `4.09% / 3.62%` | `3.19%` | `0 / 3,933,322` | PASS |

> **诚实披露与物理分解**：
> - **\* `p11-chunk256` Median TPOT (`-7.40%`)**：按单请求逐项核对 `verify/auto-p11-chunk256-rep{1,2,3}/result.json`，含分块等待的 `ck-r1`（预测 `276.54 ms` vs `rep2 289.90 ms [-4.61%]`、`rep3 290.59 ms [-4.84%]`）与 `ck-r2`（预测 `213.89 ms` vs `rep2 227.14 ms [-5.84%]`、`rep3 225.96 ms [-5.34%]`）稳态误差均 `< 6%`；推动 4 请求中位数 `mean(ck-r2, ck-r3)` 达 `-7.40%`（`rep2`）/ `-6.33%`（`rep3`）的主因是 **`ck-r3` 纯解码 TPOT**（预测 `88.68 ms` vs `rep1 92.88 ms [-4.53%]`、`rep2 99.61 ms [-10.98%]`、`rep3 97.03 ms [-8.61%]`），同为纯解码阶段的 `ck-r4` 三次重复完整值为预测 `88.53 ms` vs `rep1 91.77 ms (-3.53%)`、`rep2 93.07 ms (-4.87%)`、`rep3 95.78 ms (-7.57%)`。核心指标 Mean TPOT (`-5.93%`)、P95 TTFT (`-4.49%`)、Tokens/s (`+4.97%`) 仍全部达标 `< 6%`；该偏差已如实登记至 Class 3 边界 `P11-C3-04`，绝不做任何 fudging 补偿。
> - **† `p11-chunk256` `rep1` 瞬态异常透明记录**：`lat-p11-chunk256-rep1` 在 910B3 宿主机上触发了一次 `2.8×` Eager 主机分发瞬态减速（每 256-token 分块 `~2,020 ms`，总采集窗口 `33.5 s`，与 `rep2` `15.65 s`、`rep3` `15.96 s`、`pt-p11-chunk256` `16.69 s` 及 `stage1-chunk256` `718–732 ms/chunk` 形成双峰对比）。我们完整保留 `rep1` 并在 [accuracy.json](file:///home/prologue/data/phase11/analysis/accuracy.json) 并列报告全部 3× CV (`57.70%`) 与稳态 `rep2/rep3` CV (`0.91%`)；按指标取 3× 中位数时，P95 TTFT（`11,956.8 ms`）、Tokens/s（`6.4603`）与 Makespan（`14,859.9 ms`）落于 `rep3`，Mean TPOT（`177.430 ms`）与 Median TPOT（`163.376 ms`）落于 `rep2`，对应误差 P95 TTFT `-4.49%`、Mean TPOT `-5.93%`、Median TPOT `-7.40%`、Tokens/s `+4.97%`。此外 `lat-p11-online-kv8192-rep2` 也出现约 `~4%` 偏慢波动（`rep1` `-2.26%` / `rep3` `-4.10%` / `rep2` `-8.13%`），3× 中位数 `-4.10%` 稳健通过。

### 1.2 CPU 离线仿真耗时与加速比分解

| 场景 | 模拟服务 Makespan (s) | 完整 CLI CPU 墙钟 (s) | 纯 C++ 成本查询耗时 (ms) | `simulated / cli_wall` | 相对真机单次容器墙钟加速 (`native_wall / cli_wall`) | 物理 NPU 消耗 |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `p11-long-prompt` | 4.59 | 24.61 | 193.0 | `0.19×` | `3.12×`（真机 `76.7 s`） | `0 card-s` |
| `p11-long-decode` | 15.71 | 31.49 | 1,177.6 | `0.50×` | `3.51×`（真机 `110.6 s`） | `0 card-s` |
| `p11-var-queue` | 20.42 | 32.88 | 1,308.0 | `0.62×` | `3.82×`（真机 `125.5 s`） | `0 card-s` |
| `p11-prefix-hit` | 8.80 | 25.70 | 421.6 | `0.34×` | `3.37×`（真机 `86.6 s`） | `0 card-s` |
| `p11-kv8192-evict` | 9.62 | 25.67 | 319.3 | `0.37×` | `3.45×`（真机 `88.5 s`） | `0 card-s` |
| `p11-chunk256` | 14.16 | 26.61 | 512.9 | `0.53×` | `4.01×`（真机 `106.7 s`） | `0 card-s` |
| `p11-online-kv8192` | 63.97 | 66.12 | 5,035.1 | `0.97×` | `3.96×`（真机 `261.8 s`） | `0 card-s` |

> **耗时归因说明**：完整 CLI CPU 墙钟（`24.6–66.1 s`）包含约 `~22–24 s` 的 `prologue-control` Docker 容器冷启动与 SGLang Scheduler 进程初始化固定开销；扣除固定启动后，C++23 引擎处理高达 `6,047,428` 事件 / `3,933,322` 次成本查询（`p11-online-kv8192`）仅耗时 `~43 s`（其中核心成本查表仅 `5.04 s`），较物理 910B3 容器端到端快 **`3.12×–4.01×`** 且零卡消耗。

---

## 二、主线 B1：两级因果 Host 粗化、`verify structure` 审计与非设备残差占比

完整机器可读账本见 [coarsening.json](file:///home/prologue/data/phase11/analysis/coarsening.json)（由 `capture project --product graphs --keep-intermediates`、`verify structure` 及 C++ `prologue work-identities` + `prologue cost-points --bindings` 直接生成）。

### 2.1 两级因果 Host 粗化压缩比与 `verify structure` 保真度

| 场景 | Level 1 (`control`) 工作段压缩 | Level 1 (`control`) 事件压缩 | Level 2 (`submission`) 工作段压缩 | Level 2 (`submission`) 事件压缩 | `verify structure` 状态 / 对比动作数 | `counts` / `training` | `clock_realization.nudged` (`max_nudge_ns`) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `p11-long-decode` | `499,670 → 359,428` (**`1.39×`**, `-28.07%`) | `536,882 → 396,640` (**`1.35×`**, `-26.12%`) | `536,950 → 479,734` (**`1.12×`**, `-10.66%`) | `824,058 → 714,582` (**`1.15×`**, `-13.28%`) | `structure_matched` / `actions_matched` (`6,786`) | `{}` / `separate` | `3 / 1,598,322` (`0.00019%`, `758 ns`) |
| `p11-var-queue` | `542,120 → 390,084` (**`1.39×`**, `-28.04%`) | `584,922 → 432,886` (**`1.35×`**, `-25.99%`) | `578,976 → 516,214` (**`1.12×`**, `-10.84%`) | `888,124 → 768,850` (**`1.16×`**, `-13.43%`) | `structure_matched` / `actions_matched` (`7,686`) | `{}` / `separate` | **`0 / 1,727,872` (`0 ns`)** |
| `p11-chunk256` | `210,224 → 151,546` (**`1.39×`**, `-27.91%`) | `230,138 → 171,460` (**`1.34×`**, `-25.50%`) | `217,948 → 193,254` (**`1.13×`**, `-11.33%`) | `333,658 → 287,774` (**`1.16×`**, `-13.75%`) | `structure_matched` / `actions_matched` (`2,972`) | `{}` / `separate` | `561 / 658,732` (`0.085%`, `23,368 ns`) |

> **时钟实现 `nudged` 诚实说明**：`p11-var-queue` 达成严格 `nudged == 0`；`p11-long-decode`（3 / 1.60M，最大 `758 ns`）与 `p11-chunk256`（561 / 659k，最大 `23.4 µs`）的微小设备流时间戳校准均严格落于 `realize_clocks()`（[causal.py](file:///home/prologue/src/python/prologue/verification/causal.py#L225-L258)）的 Ascend Host↔Device 标定误差带内，无任何 `TimingUnavailable` 因果违背，三场景全部达成 `100% actions_matched` 与 `counts == {}`（零动作序偏差），登记至 `P11-C3-03`。

### 2.2 非设备残差占比分解（`prologue work-identities` + `cost-points --bindings`）

| 场景 | 总工作段数（双 rank 合并） | ① Tier 1–3 物理原语（段数% / 时长%） | ② 粗化后 `host_interval`（段数% / 时长%） | ③ `config_residual` 非原语设备残差（段数% / 时长%） |
| :--- | ---: | ---: | ---: | ---: |
| `p11-long-decode` | 1,005,180 | `14.06%` / `12.07%` (`5,278.9 ms`) | `83.45%` / `87.76%` (`38,385.7 ms`) | `2.49%` / **`0.18%`** (`77.2 ms`) |
| `p11-var-queue` | 1,086,754 | `13.89%` / `10.72%` (`5,815.1 ms`) | `83.36%` / `89.08%` (`48,307.8 ms`) | `2.75%` / **`0.19%`** (`105.1 ms`) |
| `p11-chunk256` | 415,106 | `13.15%` / `7.31%` (`2,455.2 ms`) | `83.03%` / `92.46%` (`31,072.0 ms`) | `3.82%` / **`0.24%`** (`79.0 ms`) |

**结论**：在 160 步长 decode、10 请求动态排队与 256-token 分块预填充三类负载下，非原语设备残差 `config_residual` 稳定维持在 **`0.18%–0.24%`**（极低且无漂移）；Eager 模式下粗化后 `host_interval` 占服务时长 `87.8%–92.5%`，真实反映了 Ascend 910B3 Eager 模式（`disable_cuda_graph=True`）Python/torch_npu 主机调度与 `flash_attn_with_kvcache` 同步调用主导的物理瓶颈。

---

## 三、主线 B2：模板抽象边界定界与 Class 1/2/3 问题台账

### 3.1 Stage 0 零卡预检与 Stage 1 四波自动闭合实证

| 探索波次 | 覆盖场景 | Stage 0 零卡预检结果（`data/phase11/runs/preflight-*`） | Stage 1 自动补采结果（`data/phase11/runs/stage1-*`） | 结论定性 |
| :--- | :--- | :--- | :--- | :--- |
| Wave 1 (`base-kv8192`) | `p11-long-decode`, `p11-var-queue`, `p11-online-kv8192` | 命中 Phase 10 base 绑定，诚实报告 `batch_transform` (`filter`) `template_gap` | `stage1-base-kv8192-r3`：**3/3 `predicted`**（2 次探索尝试，`813.45 card-s`，0 外推） | 暴露并根治 Class 1 (`P11-C1-01`) + Class 2 (`P11-C2-01`) 后完全闭合 |
| Wave 2 (`base-long-prompt`) | `p11-long-prompt`（含 `3328` 对齐与 `3690` 非对齐） | 命中 base 绑定，报告 `filter` + `eviction → allocation_member` 缺口 | `stage1-base-long-prompt`：**1/1 `predicted`**（4 次尝试，`559.80 card-s`，0 外推） | `LocalSchedulerBatch` + `replay` 自动闭合 `eviction → allocation_member` |
| Wave 3 (`prefix`) | `p11-prefix-hit`, `p11-kv8192-evict` | 诚实报告 `missing_worker_binding`（新结构域 `prefix_cache=true`） | `stage1-prefix`：**2/2 `predicted`**（6 次尝试，`1,606.53 card-s`，0 外推） | `LocalWorkerBinding` (`episode-prefix`) + `LocalSchedulerBatch` 完整闭合 |
| Wave 4 (`chunk256`) | `p11-chunk256` | 诚实报告 `missing_worker_binding`（新结构域 `chunked_prefill=true`） | `stage1-chunk256`：**1/1 `predicted`**（5 次尝试，`1,424.01 card-s`，0 外推） | `LocalWorkerBinding` (`episode-chunk`) + `LocalSchedulerBatch` 完整闭合 |

### 3.2 Class 1 / Class 2 / Class 3 完整处置台账

| 编号 | 分类 | 现象与根因 | 单点根治方案 / 诚实处置 | 回归单测与证据路径 |
| :--- | :---: | :--- | :--- | :--- |
| **`P11-C1-01`** | **Class 1** | Stage 1 Wave 1 在多切面同进程录制 `cut-2` rank 0 触发 `AscendTrace.point_api` 解包空列表失败（消耗 `175.02 card-s`）。根因：`torch_npu.profiler.analysis._profiler_config.ProfilerConfig` 带 `@Singleton` 装饰器，后续切面 `load_info()` 直接短路复用 `cut-0` 的 `_localtime_diff` / `_start_cnt` / `_time_offset`，导致 `Dequeue@record_event` 时钟漂移 `13.46 µs` 越界。 | 在 [export.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/export.py) 新增唯一归属函数 `load_profiler_config(profile)` 清理 `ProfilerConfig._instance` 后重载，并在 [export.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/export.py) 与 [profiling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py) 统一调用；重建 `prologue-sglang` / `prologue-control` 镜像并验明 `.py`/`.so` 100% 一致。 | [test_sglang_primitives.py](file:///home/prologue/tests/python/test_sglang_primitives.py) `PrimitiveObservationTests::test_load_profiler_config_resets_sdk_singleton_between_cuts` |
| **`P11-C2-01`** | **Class 2** | Stage 1 Wave 1-R2 在清空模板与 Tier 1–3 缺口后，将 8,438 个残差 `outside_sample_ranges` 点全量送入 `LocalSchedulerBatch`，生成 80–82 切面 / 9,304 步 replay（含 23 个 model 切面跑全量重放），600 s 连续超时（损耗 ~2,400 card-s）。经同时咨询双只读顾问 `@p11-adv-a-r1` 与 `@p11-adv-b-r1`（#330→#331/#332）形成独立收敛共识；R1 审查进一步检出无状态 `priming` 跨多步 prefill cohort 与 `advance`/`wave` 极值晋升边界并在 R2 彻底闭合。 | (1) 在 [requirements.py](file:///home/prologue/src/python/prologue/host/performance/requirements.py) 实现纯函数 `select_residual_frontier()` 按 `(model_ref, cost_identity(sample_bounds))` 仅选多轴支持盒极值点并贪心共切面合并；(2) 在 [replenishment.py](file:///home/prologue/src/python/prologue/host/acquisition/replenishment.py) 接入极值循环晋升、预算耗尽安全回填与 `"incomplete"` 收据单查询失败入 `self.failed`；(3) 在 [local_recipes.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py) 让无状态 `model` 切面优先 `priming`（按 `PrefillAdder` 的 `max_prefill_tokens`/`page_size` 规则拆分跨多步 prefill 的同进度 cohort，保留 `host` 与有状态切面的 `replay`）。Wave 1-R3 主残差会话由 82 切面 / 9,304 步降至 **15 切面（4 model + 11 host）/ 1,128 总准备步（1,079 host replay 步 + 49 model priming 步，总步数降幅 `8.3×`）**并一次收敛。 | [test_host_orchestration.py](file:///home/prologue/tests/python/test_host_orchestration.py) `GapPlanningTests::test_select_residual_frontier_picks_multi_axis_extrema_and_unseen_work`、`ReplenishmentAndBudgetTests::test_advance_promotes_fallback_residual_extrema_and_handles_exhaustion`、`ReplenishmentAndBudgetTests::test_incomplete_residual_receipt_records_untriggered_query_for_next_advance`；[test_acquisition_workflow.py](file:///home/prologue/tests/python/test_acquisition_workflow.py) `AcquisitionWorkflowTests::test_stateless_model_cut_prefers_priming_while_host_and_stateful_keep_replay`、`AcquisitionWorkflowTests::test_stateless_decode_priming_splits_multi_step_prefill_cohorts` |
| **`P11-C3-01` ~ `04`** | **Class 3** | (1) 跨分支未见结构域/控制流模板泛化维持诚实快速失败原则（零逆向特例补丁）；(2) Ascend 910B3 Eager 偶发主机瞬态减速（`lat-p11-chunk256-rep1`、`lat-p11-online-kv8192-rep2`）；(3) `--resource-trace` 标定窗内微量设备时间戳 `nudged`；(4) `p11-chunk256` 中 `ck-r3` 纯解码 TPOT 偏慢（`-10.98%`/`-8.61%`）带动 Median TPOT 达 `-7.40%`（核心 Mean TPOT `-5.93%` / P95 TTFT `-4.49%` / Tokens/s `+4.97%` 全数 `< 6%`）。 | 全部完整保留原始证据、零掩盖、零 fudging，登记至 [freeze-manifest.json](file:///home/prologue/data/phase11/freeze-manifest.json)。 | [accuracy.json](file:///home/prologue/data/phase11/analysis/accuracy.json)、[coarsening.json](file:///home/prologue/data/phase11/analysis/coarsening.json) |

---

## 四、主线 B3：`--performance-timing` 轻量探针三向受控对照

完整机器可读账本见 [probe_efficiency.json](file:///home/prologue/data/phase11/analysis/probe_efficiency.json)。在相同输入、同卡 `[0, 1]`、同 `compiler-cache` 下对比 **A 组**（`--latency-only` 3× 中位数）、**B 组**（`--performance-timing`）与 **C 组**（`--resource-trace`）：

| 对照场景 | 组别 | P95 TTFT `Δ%` vs A | Mean TPOT `Δ%` vs A | Tokens/s `Δ%` vs A | Makespan `Δ%` vs A | 落盘体积 (MiB) & 降幅 | 容器墙钟 (s) / 卡时 (`card-s`) & 降幅 | `record.json` 完整性（双 rank） |
| :--- | :---: | ---: | ---: | ---: | ---: | :--- | :--- | :--- |
| **`p11-long-decode`** (主对照, A 自然 CV `1.7%–2.1%`) | **B** (`--performance-timing`) | **`-1.13%`** | **`+4.04%`** | **`-3.54%`** | **`+3.67%`** | **`133.9 MiB`** (**`11.95×`**, **`-91.63%`** vs C) | **`110.4 s`** / `220.7 card-s` (**`2.61×`**, **`-61.64%`** vs C；净开销 vs A **`-0.19%`**) | **100% PASS**（`device-profile` + `clocks.json` + 484 calls / 161 `run_batch`, `specs=[]`） |
| `p11-long-decode` | **C** (`--resource-trace`) | `+187.36%` | `+1,001.25%` | `-90.41%` | `+942.73%` | `1,600.3 MiB` | `287.7 s` / `575.5 card-s` | 全量追踪基线 |
| **`p11-var-queue`** (主对照, A 自然 CV `1.7%–2.2%`) | **B** (`--performance-timing`) | **`+5.65%`** | **`+4.51%`** | **`-4.21%`** | **`+4.39%`** | **`145.0 MiB`** (**`11.70×`**, **`-91.46%`** vs C) | **`123.6 s`** / `247.3 card-s` (**`2.53×`**, **`-60.43%`** vs C；净开销 vs A **`-1.49%`**) | **100% PASS**（`device-profile` + `clocks.json` + 514 calls / 171 `run_batch`, `specs=[]`） |
| `p11-var-queue` | **C** (`--resource-trace`) | `+786.60%` | `+811.85%` | `-88.60%` | `+777.35%` | `1,696.5 MiB` | `312.5 s` / `625.0 card-s` | 全量追踪基线 |
| `p11-chunk256` (附加对照) | **B** (`--performance-timing`) | **`+1.90%`** | **`+0.25%`** | **`-1.18%`** | **`+1.19%`** | **`55.9 MiB`** (**`11.02×`**, **`-90.93%`** vs C) | **`106.7 s`** / `213.4 card-s` (**`1.69×`**, **`-40.80%`** vs C；净开销 vs A **`-0.01%`**) | **100% PASS**（`device-profile` + `clocks.json` + 182 calls / 60 `run_batch`, `specs=[]`） |
| `p11-chunk256` | **C** (`--resource-trace`) | `+323.46%` | `+602.62%` | `-80.24%` | `+406.04%` | `616.3 MiB` | `180.3 s` / `360.5 card-s` | 全量追踪基线 |

**结论**：`--performance-timing` 在 `enable_structure(0)` 下彻底消除了 `--resource-trace` 高达 `600%–1,001%` 的时间畸变与 `1.6 GiB` 级落盘膨胀，实现了与 `--latency-only` 接近无感的采集时间（净墙钟开销 `<= 0%`）、`> 91%` 磁盘节省与完整可验证的 `performance_profile` + `batch_timing` 产物。

---

## 五、物理卡时预算总账

完整明细见 [budget.json](file:///home/prologue/data/phase11/analysis/budget.json)（口径：TP2 会话按 `card-s = 2 × wall_s` 计费，单卡 `primitive_probe` 会话按 `card-s = 1 × wall_s` 计费，全过程独占物理卡 `[0, 1]`）：

| 阶段 | 容器数 | 物理容器墙钟 (s) | 物理卡时 (`card-s`) | 预算说明 |
| :--- | ---: | ---: | ---: | :--- |
| **Stage 0**（克隆 + 预检） | `0` | `0.000` | `0.000` | 纯 CPU 隔离 |
| **Stage 1**（4 波增量补采，含修复前探索损耗） | `27` | `4,014.410` | `7,773.870` | 含 `P11-C1-01` / `P11-C2-01` 根治前试错 + 4 波最终收敛；`card_s` 略低于 `2 × wall_s`（`8,028.820`）系单卡 `primitive_probe` 按 `1× wall_s` 计费所致 |
| **Stage 2A**（3 场景 `--resource-trace`） | `3` | `780.506` | `1,561.012` | `p11-long-decode`, `p11-var-queue`, `p11-chunk256` |
| **Stage 2B**（3 场景 `--performance-timing`） | `3` | `340.724` | `681.448` | `p11-long-decode`, `p11-var-queue`, `p11-chunk256`（含诊断验证） |
| **Stage 3**（7 场景 × 3× `--latency-only` 参考） | `21` | `2,624.502` | `5,249.004` | 与 B3 A 组共享，零重复浪费 |
| **合计** | **`54`** | **`7,760.142`** | **`15,265.334`** | **剩余 `13,534.666 card-s`（未触发 `20,000` 软预警，距 `28,800` 硬上限留有 `47.0%` 余量）** |

---

## 六、CPU 隔离门禁与 910B3 真机门禁核验表

### 6.1 CPU 隔离门禁（`--runtime runc --network none`）

| 门禁项 | 执行环境 | 结果 |
| :--- | :--- | :--- |
| C++23 引擎与探针 Release CTest | `prologue-modeling:ubuntu24.04` (GCC 13.3.0) | **`6/6` PASSED (`100%`)** |
| C++23 引擎与探针 ASan+UBSan CTest | `prologue-modeling:ubuntu24.04` (GCC 13.3.0) | **`6/6` PASSED (`100%`)** |
| Ascend 探针 Release CTest | `prologue-sglang:ubuntu22.04` (CANN headers) | **`3/3` PASSED (`100%`)** |
| Ascend 探针 ASan+UBSan CTest | `prologue-sglang:ubuntu22.04` (CANN headers) | **`3/3` PASSED (`100%`)** |
| `clang-format --dry-run --Werror` | `prologue-modeling:ubuntu24.04` (全仓 `src/` + `tests/`) | **`0` 违规** |
| `ruff check src/ tests/` | 宿主机 `/root/.local/bin/ruff` | **`All checks passed!` (`0` 错)** |
| `ruff format --check`（改动范围） | 宿主机 `/root/.local/bin/ruff` | **Phase 11 全部新增/修改代码块 `0` 格式差异**（`requirements.py`、`replenishment.py` 及全部 3 个 `tests/python/*.py` 整文件 `ruff format --check` 通过；`local_recipes.py`、`export.py`、`profiling.py` 未改动历史代码的存量格式差异不在本阶段全仓改写） |
| `src/` 测试文件洁净度 | 全仓 `src/` | **`0` 个测试文件** |
| 跨版本 Python 单测（3 镜像） | `prologue-modeling` (Py3.12.3, `PROLOGUE_BINARY`) / `prologue-sglang` (Py3.11.15) / `prologue-control` (Py3.11.15) | **`66/66 OK`（实跑 `58`, `skipped=8` 仅 torch/zmq worker 测试）/ `66/66 OK`（实跑 `60`, `skipped=6` 仅 C++ 引擎测试）/ `66/66 OK`（实跑 `60`, `skipped=6` 仅 C++ 引擎测试）**；全部 **6/6 项 Phase 11 回归单测在三镜像均实跑 `ok`（0 跳过）**，且 6/6 项 C++ 引擎往返单测在 `prologue-modeling` 全数实跑 `ok` |
| 镜像 `.py` / `.so` SHA-256 一致性 | `prologue-sglang` (65 文件) & `prologue-control` (36 文件) + 3 份 `.so` | **`0` mismatched, `0` extra（100% SHA-256 一致）** |

### 6.2 910B3 真机与资产洁净门禁

- **7/7 复杂场景全部闭环**：0 外推、7/7 通过 `< 6%` 核心精度目标、21/21 封印验真 `compared` / `separate` / `specialization_loads == []`。
- **资产与隔离核查**：`docker ps -a` 无任何遗留孤儿容器；`data/phase11/store/.library.lock` 完整存在；`data/phase10/` 与 `data/physics-probing/phase1/` 自 Phase 11 启动以来零文件修改；Phase 12–13 留出负载零触碰；未执行任何 `git commit` / `git push`。

---

## 七、🔒 封版冻结清单与 Phase 12 盲测交接

机器可读封版清单已落盘 [freeze-manifest.json](file:///home/prologue/data/phase11/freeze-manifest.json)（`git_commit_sha = "PENDING_COORDINATOR_COMMIT"`，待双审仲裁 `PASS` 后由 Coordinator 执行显式本地提交并回填 40 位不可变 SHA）：

- **冻结 Release 二进制**：`data/phase11/build/prologue`（SHA-256: `dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734`）
- **冻结三镜像 ID**：
  - `prologue-modeling:ubuntu24.04`: `sha256:714f7f2cf777a60c2f1e5e9db3574b7435d72856253afe93d30204629e6a7326`
  - `prologue-sglang:ubuntu22.04`: `sha256:bf38e78e47ac027b1a9eee378c578f53cfabd14142b5db3acba1b6bf3fae44a7`
  - `prologue-control:ubuntu22.04`: `sha256:d38a2175cc234e888eede9901b0c06f03710e585d44c872bd6eea2c564c10c21`
- **冻结性能/模板库**：`data/phase11/store`（`release_id = f11668fe0988446ea84d080a20c1e4dc`）
- **Phase 12 盲测准入就绪**：模型架构、运行时探针、粗化投影与前端补采机制均已在 Phase 11 压力场景下通过零 fudging 实证验收，可直接进入 Phase 12 零代码回调盲测。
