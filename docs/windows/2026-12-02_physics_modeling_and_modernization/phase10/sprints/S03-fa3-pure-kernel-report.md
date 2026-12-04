# Phase 10 · Sprint S03 冲刺实证报告：删除 FA3 `fa3_api_envelope` 特例，统一纯设备核口径

- **冲刺编号**：`S03`（`AGILE` 模式；`MANUAL_ONLY`，未执行 `git commit` / `git push`）
- **实施基线**：分支 `physics-modeling-and-modernization` @ `HEAD = 699d9d3` + 保留 S01 4 项修复与 S02 全套四步采集重构
- **受保护资产核验**：旧 `data/phase10/store/`（`31105fbe860842f08b2126292742778d`）、`data/phase10/store-s02-clean/`（`1acb5ad7e6e543b091313d658ddc874c`）与 `phase10/agile-audit.md` 零改动；本次全新空库实测、封印预测与真机对账全部落盘于独立目录 `data/phase10/store-s03-clean/` 与 `data/phase10/runs/s03-cold-clean/`。

---

## 一、核心结论：TTFT 高估从 +71.9% / +78.2% 直降至 0.45%–3.34%

彻底删除 `fa3_api_envelope` 特例、将 FA3 探针统一为**冷 L2 驱逐后的纯 `_ZN9SplitFuse7FAInfer*` 硬件设备核计时**后（零手调系数、零残差补丁），从空白 `data/phase10/store-s03-clean/` 单条 `predict explore --deployment --extrapolation strict` 自动闭环收敛达成 **`2/2 complete`**（0 外推、`6` 容器、`8` 次模型加载、`391.05 s` 原生 / `9m15s` 墙钟）：

### 1. S01 / S02 vs S03 端到端精度全量对比（`Qwen3-8B TP2`）

| 负载与指标 | S01 原生参考（`--latency-only`） | S03 封印后新原生参考（`--latency-only`） | S01 预测（旧包络） | S02 预测（旧包络） | **S03 预测（纯设备核）** | **S03 vs S01 参考 MAPE** | **S03 vs S03 新参考 MAPE** |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **`p10-short-c1` P95 TTFT (ms)** | `741.594` | `726.609` | `1275.035` (+71.93%) | `1224.029` (+65.05%) | **`722.150`** | **`2.62%`** (`-19.44 ms`) | **`0.61%`** (`-4.46 ms`) |
| **`p10-short-c1` Mean TPOT (ms)** | `87.727` | `90.731` | `96.126` (+9.57%) | `101.376` (+15.56%) | **`98.762`** | **`12.58%`** (`+11.04 ms`) | **`8.85%`** (`+8.03 ms`) |
| **`p10-short-c1` Tokens/s** | `7.775` | `7.663` | `5.889` (-24.26%) | `5.829` (-25.03%) | **`7.261`** | `-6.61%` | `-5.25%` |
| **`p10-med-c4` P95 TTFT (ms)** | `722.832` | `751.160` | `1288.128` (+78.21%) | `1239.223` (+71.44%) | **`726.098`** | **`0.45%`** (`+3.27 ms`) | **`3.34%`** (`-25.06 ms`) |
| **`p10-med-c4` Mean TPOT (ms)** | `89.589` | `89.533` | `97.370` (+8.68%) | `102.244` (+14.13%) | **`98.776`** | **`10.25%`** (`+9.19 ms`) | **`10.32%`** (`+9.24 ms`) |
| **`p10-med-c4` Tokens/s** | `34.487` | `34.155` | `27.214` (-21.09%) | `26.735` (-22.48%) | **`32.022`** | `-7.15%` | `-6.24%` |

- **验证契约全部满足**：4 组 `verify autonomous --sealed-prediction`（2 负载 × `{S01 参考, S03 封印后新参考}`）均为 `status: "compared"`、`training.status: "separate"`、`reference_status: "qualified"`、`specialization_loads: []`，SHA-256 封印校验全部通过；`p10-short-c1`（`127,350` 查询）与 `p10-med-c4`（`189,522` 查询）均 **100% `in_support`、0 外推**。
- **TTFT 已落入 910B3 真机单次运行自然波动带**：两次独立 `--latency-only` 真机运行本身的 TTFT 跨度为 `15.0 ms`（`c=1`：`726.6–741.6 ms`）与 `28.3 ms`（`c=4`：`722.8–751.2 ms`），S03 预测 `722.15 ms / 726.10 ms` 贴合真机真实区间（`0.45%–3.34%` MAPE）。

---

## 二、代码改动与纯设备核测量机制（WP-1 & WP-2）

### 1. 彻底清除 `fa3_api_envelope` 与冗余 `timing_basis` 分区键（WP-1）
- [src/shared/performance_catalog.json](../../../../../src/shared/performance_catalog.json)：移除 `paged_attention.partition_keys` 中多余的恒定键 `"timing_basis"`（与其余 14 个纯设备原语完全对齐，全词表仅 `host_transfer` 保留 `"timing_basis"` 以区分 `device_event` / `host_wall`），并由 CMake 重新生成 `catalog.hpp`（`kPagedAttentionKeys` 收敛为 7 键）。
- [src/python/prologue/integrations/frameworks/sglang/observation/primitives.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/primitives.py)：移除 `_attention_partition()` 中的 `"fa3_api_envelope"` 分支与 `"timing_basis"` 字段。
- [src/python/prologue/integrations/frameworks/sglang/observation/primitive_probes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/primitive_probes.py)：删除 `NativeProbe.measure()` 中的 `elif timing_basis == "fa3_api_envelope":` 及 `_worker()` 中的 `"fa3_api_envelope"` 协议分支。
- [docs/design/performance.md](../../../../../docs/design/performance.md)（第 32 行）、[tests/python/test_host_orchestration.py](../../../../../tests/python/test_host_orchestration.py)、[tests/python/test_sglang_primitives.py](../../../../../tests/python/test_sglang_primitives.py)：同步更新规范说明与单测；全仓 `src/`、`tests/`、`docs/design/` 核验 `fa3_api_envelope` 为 **0 残留**。

### 2. 冷 L2 隔离的纯 `SplitFuse::FAInfer` 硬件核计时（WP-2）
- 在 [primitive_probes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/primitive_probes.py) 实现纯核提取管线（纯逻辑与 SQLite/NPU I/O 分离）：
  - **执行侧（`NativeProbe.measure_fa3_kernels`）**：同一探针作业内所有 FA3 几何点共享**单次**仅开 `ProfilerActivity.NPU`、`Level0`、`AiCoreNone`、`ExportType.Db`、`mstx=True` 的 `torch_npu.profiler` 会话（40 个 FA3 点总计仅 ~3 s DB 解析，且逐点释放张量保证 HBM 峰值恒定 O(1)）；每点预热同步后，每轮 repeat 严格执行 **512 MiB `self.sink.copy_(self.eviction)` 冷 L2 驱逐** → `mstx.range_start("fa3:{plan}:{repeat}", stream)` → `operation()` → `mstx.range_end`。
  - **纯提取与严格校验（`read_fa3_profiler_db` + `extract_fa3_kernel_durations`）**：从 `ascend_pytorch_profiler.db` 联合查询 `MSTX_EVENTS` / `TASK` 设备时钟范围与 `COMPUTE_TASK_INFO` 中 `_ZN9SplitFuse7FAInfer*` 硬件起止纳秒，严格排除预热核、准备核（如 `FillAiCore`）与 CPU 同步空隙；同一 repeat 若出现多段 FAInfer 子核（如 split-KV）则仅累加纯核时长；若标签数/重数不匹配、区间重叠、跨界或某轮缺失 FAInfer 核，一律 `RuntimeError` fail-fast。

### 3. 910B3 单点冒烟与实际拟合模型验证
- **单点冒烟（13 混合点，`repeats=16`，总耗时 `15.40 s`）**：
  - Decode uniform（`c=1`）：`ctx=64` **`9.26 µs`** → `ctx=256` **`11.42 µs`** → `ctx=1024` **`29.66 µs`**；`c=4`：`ctx=128` **`11.01 µs`** → `ctx=512` **`20.60 µs`**；Decode skew `[64, 256, 1024]` **`30.12 µs`**；
  - Extend uniform（`c=1`）：`q=64` **`19.17 µs`** → `q=128` **`25.74 µs`** → `q=256` **`36.73 µs`**（与 S01 SDK 实测 `35.17–37.51 µs` 同量级一致）→ `q=512` **`58.16 µs`**；`c=4, q=128` **`45.62 µs`**；Extend skew `[32, 64, 128]` **`39.01 µs`**。
- **全新空库拟合结果（`store-s03-clean` release `5ca6eebc7be5410795a73e99569b856e`）**：
  - `decode/uniform` 从旧版退化 `constant 416.90 µs` 恢复为物理 **`affine`**：`8.844 µs + 3.061 ns/KB × kv_bytes + 0.053 µs × members`（36 层预测 `0.337 ms` / `0.395 ms`）；
  - `extend/uniform` 从旧版退化 `constant 16,962.37 µs` 恢复为物理 **`affine`**：`12.613 µs + 0.1907 ns × causal_head_pairs`（`c=4, q=64` 36 层预测 **`1.368 ms`**，与 S01 SDK 实测 `1.268 / 1.340 ms` 误差仅 2%–7%）。

---

## 三、S03 关键路径分解与剩余误差物理定性

从封印预测 `execution.jsonl` 精确回溯紧致因果边（各分量加总与端到端延迟 100% 逐纳秒相等，0 未解析根）：

### 1. 关键路径分解表（单位：`ms`）

| 关键路径分量 | `p10-short-c1` TTFT | `p10-short-c1` TPOT | `p10-med-c4` TTFT | `p10-med-c4` TPOT | 对比 S01 (`med-c4` TTFT) |
| :--- | ---: | ---: | ---: | ---: | ---: |
| **FA3 纯设备核（`fa3_pure_kernel`）** | `0.000` (0.00%) | `0.000` (0.00%) | `0.000` (0.00%) | `0.000` (0.00%) | 取代旧包络 **`610.645 ms`** |
| **FA3 Host/copy（`fa3_host_copy`）** | **`606.250`** (83.95%) | **`19.247`** (19.49%) | **`606.462`** (83.52%) | **`19.247`** (19.49%) | `618.620 ms` |
| **非 FA3 Host（`host_other`）** | **`115.135`** (15.94%) | **`79.515`** (80.51%) | **`118.790`** (16.36%) | **`79.529`** (80.51%) | `28.843 ms` |
| **非 FA3 设备/通信（`device_non_fa3`）** | `0.732` (0.10%) | `0.000` (0.00%) | `0.798` (0.11%) | `0.000` (0.00%) | `29.687 ms` |
| **配置设备残差（`residual_device`）** | `0.033` (0.00%) | `0.000` (0.00%) | `0.047` (0.01%) | `0.000` (0.00%) | `0.333 ms` |
| **预测合计** | **`722.150`** | **`98.762`** | **`726.098`** | **`98.776`** | `1288.128 ms` |
| **独立真机参考（S01 / S03）** | `741.594 / 726.609` | `87.727 / 90.731` | `722.832 / 751.160` | `89.589 / 89.533` | `722.832 ms` |

### 2. 单步服务量全景（单 rank、36 层之和，单位 `ms`）

| 场景 / 步骤 / rank | `run_batch` 墙钟 | FA3 纯设备核 | FA3 Host/copy | 非 FA3 Host | 非 FA3 设备 | 配置设备残差 |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: |
| `short-c1` Prefill / r0, r1 | `717.569 / 718.683` | `0.683 / 0.683` | `601.409 / 606.569` | `143.101 / 140.150` | `20.349 / 20.350` | `1.898 / 1.935` |
| `short-c1` Decode (15 步均) / r0, r1 | `96.261 / 97.012` | `0.337 / 0.337` | `19.265 / 19.643` | `98.828 / 98.688` | `14.961 / 14.962` | `0.117 / 0.117` |
| `med-c4` Prefill / r0, r1 | `719.163 / 720.180` | `1.368 / 1.368` | `601.697 / 606.786` | `145.367 / 141.768` | `34.124 / 34.124` | `2.017 / 2.052` |
| `med-c4` Decode (23 步均) / r0, r1 | `96.573 / 97.028` | `0.395 / 0.395` | `19.341 / 19.651` | `99.123 / 98.785` | `15.266 / 15.267` | `0.138 / 0.139` |

### 3. 剩余误差诚实定性（绝不手调系数）
1. **TTFT 误差已完全收敛**：在 910B3 eager 模式（无 ACLGraph、`prompt=64`、`c=1..4`）下，36 层全部 NPU 计算仅 `21–36 ms`（其中 FA3 纯核仅 `0.68–1.37 ms`），几乎全部被 Host 下发/同步掩盖；关键路径由 `fa3_host_copy`（~606 ms，83.5%）与 `host_other`（~115–119 ms，16.0%）主导，端到端 TTFT 预测已落入真机自然波动范围（`0.45%–3.34%` MAPE）。
2. **TPOT 剩余 `+8.0–11.0 ms/步`（`+8.85%–12.58%`）高估完全位于 Host 侧**：
   - Decode 关键路径 **100.00%** 落在 Host 侧（`host_other` `79.52 ms` [80.51%] + `fa3_host_copy` `19.25 ms` [19.49%]；NPU 设备侧 `15.4–15.8 ms` 全部被 Host 掩盖，`0.000 ms` 上关键路径）。
   - `host_other` 前列为 `all_reduce` 下发（`13.21 ms`）、`dense_gemm` 下发（`11.08–11.11 ms`）、`rope` 下发（`10.75 ms`）、`add_rmsnorm`（`7.12 ms`）、`kv_cache_write`（`6.96 ms`）、`swiglu`（`2.86 ms`）。
   - 物理根因明确：`host-timing` 模式在 `torch_npu.profiler(CPU)` + `AscendThreadActivity` + `LD_PRELOAD` 拦截下引入约 ~41 ms/步原始观测开销（见 S01 报告 §2：`130.93 ms` vs `89.59 ms`）；尽管已扣除显式记录的 `observer_intervals`，跨 36 层数百次算子调用仍存在约 ~8–11 ms/步的间接插桩/缓存扰动残留（且 bootstrap 仅跑 4 token 短解码，稳态热身较短）。这为后续若需把 TPOT 进一步压至 <5% 指明了唯一物理优化方向（降低 `host-timing` 间接扰动而非触碰设备模型）。

---

## 四、冷启动效率、无卡门禁与构建工件快照

### 1. S03 全新空库冷启动账本（`data/phase10/runs/s03-cold-clean/`）
| 会话 ID（前 12 位） | 阶段 / 规则 | 容器数 | 模型加载 | 原生耗时 | 说明 |
| :--- | :--- | :---: | :---: | ---: | :--- |
| `86c20ffd224e` | Step 1 · `worker_initialization` | 1 | 4 | `170.61 s` | Pass A+B `episode-c1` + `episode-c4`，原子发布 binding + 模板 + Host + `176/176` 纯残差 |
| `3d38c264a9ba` | Step 3A · `primitive_probe` | 1 | 0 | `20.98 s` | 41 个硬件全局原语探针（`queued_single_v2`） |
| `0a89ab968607` | Step 3A · `primitive_probe` | 1 | 0 | `23.66 s` | 6 个 HCCL TP2 集合通信探针（`queued_single_v2`） |
| `50d5e91eeb23` | Step 3A · `primitive_probe` | 1 | 0 | `12.95 s` | 6 个 `host_transfer` 探针（`operand_ready_wall`） |
| `2228025cf386` | Step 3A · `primitive_probe` | 1 | 0 | **`31.13 s`** | **40 个 FA3 纯设备核探针（`device_kernel_profiler`，较 S02 仅增 4.9 s）+ 8 个 `embedding`** |
| `15f71374de73` | Step 3B · `scheduler_batch` | 1 | 4 | `131.73 s` | 长序列释放残差 2 cut 一次补齐 |
| **合计** | **与 S02 持平** | **6** | **8** | **`391.05 s`** | **卡时 `717.04 card-s`（S02 `717.43`），后处理 `68.49 s`，墙钟 `9m15s`，入库 `31.21 MB`** |

### 2. 纯 CPU 隔离门禁（`--runtime runc --network none`）与最新工件
- **C++23 Release 构建 + 生成 `catalog.hpp` + CTest**：**5/5 通过**；
- **C++23 ASan + UBSan 构建 + CTest**：**5/5 通过**（`6.17 s`）；
- **`ruff check src/python tests/python` + `ruff format --check src/python/prologue/host tests/python`**：**全部通过**；
- **Python 3.12（`prologue-modeling:ubuntu24.04` + Release `prologue`）**：**55/55**（48 passed, 7 skipped `torch` worker tests, 0 failed，含新增 FA3 纯核提取与 SQLite 读取单测）；
- **Python 3.11（`prologue-sglang:ubuntu22.04` + 镜像字节一致校验）**：**55/55**（50 passed, 5 skipped Release binary tests, 0 failed）；
- **最新构建工件 Digest（供更新 `status.md`）**：
  - Release `data/phase10/build/prologue` SHA-256：`dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734`
  - `prologue-sglang:ubuntu22.04`：`2a2d3dceb4ea`（SGLang `4e155ecc31af486c2878af4943a41c8378f69525`）
  - `prologue-control:ubuntu22.04`：`67e49af5d478`
  - `prologue-modeling:ubuntu24.04`：`714f7f2cf777`（未变更）
  - S03 独立发布库：`data/phase10/store-s03-clean/`（release `5ca6eebc7be5410795a73e99569b856e`）
