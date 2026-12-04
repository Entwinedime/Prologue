# Phase 10 阶段收官报告：冷启动最小全链路闭环与物理对齐诊断

- **阶段结论**：**`PASS`**（独立双审与仲裁全票通过，[review-r2.md](reviews/review-r2.md) + [review-r4.md](reviews/review-r4.md) 均为 `0 Must Fix`）
- **日期与基线**：2026-12-04 至 2026-12-05，分支 `physics-modeling-and-modernization`（起点 `699d9d3`，经 S01–S03 提交 `0554b0c` 与 S04 收口本地提交）
- **验证拓扑与硬件**：`Qwen3-8B`（BF16，36 层，TP2），Ascend 910B3 物理卡 `[0, 1]`（同 NUMA 6，CPUs `144–167`）

---

## 一、核心成果总览（S01 → S02 → S03 → S04 递进闭环）

Phase 10 围绕单配置空库冷启动最小全链路，从首轮暴露的 4 项实现 Bug、79 分钟采集开销、FA3 `+78%` TTFT 跨域双计与 `--host-timing` `+48%` 观测膨胀出发，全程坚持零 fudging（零硬编码乘子、零残差补偿表、零看留出调参），经四次聚焦冲刺与两轮双独立四层审查彻底清债收官：

| 维度 | S01 初始基线（`store/`） | S02 采集重构（`store-s02-clean/`） | S03 纯核 FA3（`store-s03-clean/`） | **S04 全栈观测减负（`store-s04-clean/`）** | 总体改善 |
| :--- | ---: | ---: | ---: | ---: | :--- |
| **空库冷启原生容器数** | `49` | `6` | `6` | **`6`** | **`-87.8%`** |
| **8B 模型加载次数** | `130` | `8` | `8` | **`8`** | **`-93.8%`** |
| **空库冷启原生耗时 / 墙钟** | `79.0 min` | `6.49 min` / `9m16s` | `6.52 min` / `9m15s` | **`6.55 min` (`393.18 s`) / `9m14s`** | **`-91.7%`** |
| **物理设备卡时** | `9,415.8 card-s` | `717.4 card-s` | `717.0 card-s` | **`721.3 card-s`** | **`-92.3%`** |
| **`--host-timing` 解码 Raw 膨胀** | `+48.6%` | `+48.6%` | `+48.6%` | **`+7.89%`（R4 复测 `+9.12%`）** | **`aux` 降 `13.3×`** |
| **`p10-short-c1` P95 TTFT 误差** | `+71.93%` | `+71.9%` | `-0.61%` | **`-0.45%`**（vs S03 `-0.86%`） | **稳定 `< 1%`** |
| **`p10-short-c1` Mean TPOT 误差** | `+9.57%` | — | `+8.85%` | **`+0.13%`**（vs S03 `-0.03%`） | **直降 `~9%`** |
| **`p10-short-c1` Tokens/s 误差** | — | — | `-5.25%` | **`+0.09%`**（vs S03 `+0.34%`） | **收敛至 `< 0.4%`** |
| **`p10-med-c4` P95 TTFT 误差** | `+78.21%` | `+78.2%` | `-3.34%` | **`-3.02%`**（vs S03 `-3.18%`） | **稳定 `< 3.2%`** |
| **`p10-med-c4` Mean TPOT 误差** | `+8.68%` | — | `+10.32%` | **`+1.47%`**（vs S03 `+3.67%`） | **稳定 `< 3.7%`** |
| **`p10-med-c4` Tokens/s 误差** | — | — | `-6.24%` | **`-0.28%`**（vs S03 `-1.80%`） | **稳定 `< 1.8%`** |
| **`verify structure` 动作匹配** | `724/724` | `724/724` | — | **`724/724`（`nudged = 0`）** | **100% 且 0 修正** |
| **外推查询占比（`strict`）** | `0%` | `0%` | `0%` | **`0%`（查询量降 `~19.7%`）** | **100% 支持域内** |

---

## 二、问题三分类最终台账（Class 1 / Class 2 / Class 3）

### 1. Class 1（代码与并发实现缺陷 — 全部根治并补根 `tests/` 回归）
1. **S01 4 项修复**（[agile-audit.md](agile-audit.md)）：`common/timing.py` 独占核零切换窗口丢失、`replenishment.py` 波次内 `WorkPoint` 未去重、`sglang` 轻量 Host 计时漏装叶子钩子、`shared/resources.py` / `observation/timing.py` 漏录 `released_pages`。
2. **S02 稳定性与异步尾修复**（[S02-report](sprints/S02-acquisition-workflow-report.md)）：`src/engine/core/serving/{controller/native,session}.cpp` 异步设备尾误报 `serving stalled`（5 行根因修复 + `serving_test.cpp` 回归）；`SchedulerRunner` 统一 `NativeRendezvous` + 90 s 初始化看门狗抓栈；`native_calls.cpp` 跨 cut 目录切换物理 inode 去重与 SQ 生命周期重放（R1 `MF-1` 闭环）。
3. **R3→R4 并发与代码质量闭环**（[review-r3.md](reviews/review-r3.md) → [review-r4.md](reviews/review-r4.md)）：提取单源 `src/probes/ascend/profiler/timing_op_mark_store.hpp`，以 RAII `WriteGuard`（`memory_order_release`）、`seq_cst` 停窗、`getpid()` 跨 `fork()` 重注册与 `SYS_membarrier` 失败 Dekker 回退消除 ARM64 内存序隐患，并补齐 `tests/probes/timing_op_mark_store_test.cpp`；收敛 `NativeHostSamples` 9 处样板为单一 `_timed_call`（`-125` 行）、统一 `_sync_parent` 读写所有权、理顺 `DeviceCollectiveCuts` 公开契约并恢复 `ModelScopes.attention_{layer,call}_supported` 与 `BatchTensors.members()` 单源；修复 `AscendThreadActivity` 按 `checkpoints.thread.native_id` 精确排除时钟线程并移除零调用 `RuntimeSample::enter()`。

### 2. Class 2（抽象与物理机制问题 — 全部经设计根治并实证收口）
1. **四步正交采集工作流（S02）**：整删 `calibration_cuts` 与 `LocalHostWork`/`PairedHostService`/`structure_session` 旧双轨，以统一批处理 `SchedulerRunner` + 确定性同步 `episode` 切面 + 自动 Step 1 冷启建档 + Step 3B 同配置成批补采 + 纯残差过滤替代，冷启加速 `12×` 且 `0` 裸轨迹入库。
2. **FA3 纯设备核计时统一（S03，[S03-report](sprints/S03-fa3-pure-kernel-report.md)）**：彻底删除全仓唯一违背 CPU/设备分离原则的特例 `fa3_api_envelope` 及冗余键 `paged_attention.timing_basis`，改以冷 L2 `512 MiB` 驱逐 + MSTX 精准提取 `_ZN9SplitFuse7FAInfer*` 硬件核时长，TTFT 误差由 `+71.9% / +78.2%` 降至 `0.45%–3.34%`。
3. **全栈观测开销正交解耦与减负（S04，[S04-report](sprints/S04-observation-overhead-report.md)）**：将 6 类纯异步 NPU 原语叶子（`dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write`）解耦为 `device_only` 标注，从 Pass B 移除 331 次/步 Python 钩子与 145 次/步 `torch_npu.get_npu_format()` 查询；落地扁平零分配热路径、全模式 `GcIsolation`、C++ `SYS_membarrier` 非对称同步、无效事件拦截裁剪、256 页 `perf` 环、`TimingOpMarkStore` 与多卡 `profiler.start()` 后屏障对齐（根除 `L2` Prefill `+90 ms` 偏斜），TPOT 误差由 `8.85%–10.32%` 降至 `0.13%–1.47%`（vs S04 新参考）。

### 3. Class 3（确认的物理/平台自然边界 — 诚实留档）
- 910B3 多卡原生解码中在无 `LD_PRELOAD` 且已禁 GC 下仍偶发单次 `+5–7 ms` 的单层 `all_reduce` HCCL 运行时抖动（`L0_native_gc_isolated` 实测确认），属物理硬件/通信栈自然方差，不作任何人为平滑或系数修正。

---

## 三、验证门禁与交接资产快照（Phase 11 起点基线）

- **CPU 隔离门禁（`--runtime runc --network none`）全绿**：
  - C++23 引擎 + 探针 CTest：Release **`6/6`**、ASan+UBSan **`6/6`**；
  - Ascend 探针（GCC 11.4 + CANN 头文件）：Release **`3/3`**、ASan+UBSan **`3/3`**；
  - 静态与格式：`clang-format --dry-run --Werror` 0 违规、`ruff check` / `ruff format --check` 0 错、`src/` 下 `0` 测试文件；
  - Python 跨版本单测：`prologue-modeling`（Py3.12）、`prologue-sglang`（Py3.11）、`prologue-control`（Py3.11）均 **`60/60 OK`**。
- **已验证交付工件**：
  - Release 二进制 `data/phase10/build/prologue`：`sha256:dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734`
  - `prologue-sglang:ubuntu22.04`：`cea8dd1ce3f9`（65/65 `.py` 一致；`libprologue_ascend_observer.so` `ff28d619...`、`libprologue_gloo.so` `ba8eba46...`、`libnpu_profiler.so` `e5abd745...`）
  - `prologue-control:ubuntu22.04`：`c554e5a1afbd`（36/36 `.py` 一致）
  - `prologue-modeling:ubuntu24.04`：`714f7f2cf777`
- **受保护历史对照库**：`data/phase10/store/`、`store-s02-clean/`、`store-s03-clean/`、`store-s04-clean/`（release `a6d377948395481e908db5afa3537980`）均完整保留。
- **Phase 11 交接**：按合同本地显式提交 Phase 10 收口改动（不推送），立即基于最新 `HEAD` 与上述基线独立启动 **Phase 11（复杂调度、长流压力与轻量探针诊断）** 的双独立规划（`p11-plan-a` || `p11-plan-b` → `p11-plan-merge`）。
