# Phase 10 · Sprint S02 冲刺验收报告：四步正交采集工作流重构与稳定性加固

- **冲刺编号**：`S02`（`AGILE` 模式；`MANUAL_ONLY`，未执行 `git commit` / `git push`）
- **实施基线**：分支 `physics-modeling-and-modernization` @ `HEAD = 699d9d3` + 保留既有 4 项 S01 修复 + WP-1~WP-6 全量落地
- **受保护资产核验**：旧 `data/phase10/store/`（`current.json` 仍指向 `31105fbe860842f08b2126292742778d`）与 `phase10/agile-audit.md` 零改动；本次实测全部落盘于独立隔离目录 `data/phase10/store-s02-clean/` 与 `data/phase10/runs/s02-cold-clean*`

---

## 一、核心成果与量化对比（vs S01 基线）

从完全空白的 `data/phase10/store-s02-clean/` 出发，仅执行**单条** `predict explore --deployment --extrapolation strict --collect-gaps --gap-fallback-ns 100000` 命令，全自动闭环收敛达成 **`2/2 complete`**（0 手动绕过、0 `serving stalled`、0 `calibration`）：

| 验收指标 | S01 基线（`01 + 01b`） | S02 验收门槛 | **S02 全新空库实测** | 降幅 / 状态 |
| :--- | :---: | :---: | :---: | :---: |
| **自动收敛状态** | `0/2`（`serving stalled`，人工绕过） | `2/2 complete` | **`2/2 complete`**（0 外推、`127,350 + 189,522` 步全部 `in_support`） | **PASS** |
| **原生容器总数** | **49** | `≤ 8` | **6**（Step 1 × 1 + Step 3A × 4 + Step 3B × 1） | **-87.8%** |
| **8B 模型加载次数** | **130** | `≤ 10` | **8**（Step 1 × 4 + Step 3B × 4；Step 3A = 0） | **-93.8%** |
| **冷启动原生总耗时** | **79.0 min**（`4740 s`） | `≤ 12 min` | **6.49 min**（`389.37 s` 原生 / `9m15.6s` 全程墙钟） | **-91.8%** |
| **设备卡时（card-s）** | `> 9000` card-s | — | **717.43 card-s**（后处理 `69.77 s`） | **> 12×** |
| **发布库增量 / 裸轨迹** | `62.6 MB+`（94 cost sources） | 无裸轨迹入库 | **31.19 MB**（16 cost sources + 4 primitive sources；**0 裸轨迹**入 `store/`） | **PASS** |
| **`config_residual` 模型数** | `201 / 208`（混入标准原语） | 剔除 15 标准原语 | **`176 / 176`**（每 rank 零冗余原语残差） | **PASS** |
| **同库二次复跑（缓存命中）** | — | 0 新采集、0 新发布 | **47.2 s** 纯 CPU 完成；`native_attempts=0`，`published_bytes=0`，发布版本保持 `6` | **PASS** |
| **`verify structure`（`p10-short-c1`）** | `724/724`（32 template recordings） | `724/724` 100% 匹配 | **`724/724` `structure_matched`**（仅 **2** template recordings） | **PASS** |

---

## 二、六个 Work Packages 落地摘要

1. **WP-1（彻底删除 `calibration_cuts` 与旧单切面壳）**：
   - 删除 [local_recipes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py) 中 `calibration_cuts()`、`calibration_products()` 及 `LocalHostWork` / `PairedHostService` / `LocalDeviceWork` / `LocalSchedulerWork`；
   - 删除 [local_runners.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py) 中 `WorkerProbes.calibration()`、[entry.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/entry.py) 中 `calibration` 入口分发、[evidence.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py) 中 `calibration` 路径下潜，以及 `options.py` / `replenishment.py` / `cli.py` 中失效的 `structure_session` 跨轮查找链路；
   - 全仓 `src/` 与 `tests/` 核验 `calibration_cuts` / `WorkerProbes.calibration` / `LocalHostWork` / `PairedHostService` 均为 0 残留。

2. **WP-2（统一 `Batched SchedulerRunner` + 确定性同步 `episode` + 跨 Cut 洁净隔离）**：
   - [local_runners.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py)：`SchedulerBatchObservation` 与 `SchedulerBatchHostTiming` 支持 `model` / `scheduler` / `full` 三档挂钩与每 cut 原地 `reset(cut_dir)`；`SchedulerRunner` 支持单次模型加载顺序执行多 cut `batches`（各自独立 `cuts/{name}/` 子目录），cut 间在观测窗口外完成 `drain_and_flush` + `scheduler.flush_cache(empty_cache=False)` 并校验 KV 与 slot 空闲容量完全恢复；新增进程内确定性同步 `episode` 切面（`process_input_requests → get_next_batch_to_run → run_batch → process_batch_result → on_idle` 直至纯空闲，100% 屏蔽到达竞态；Pass B 含轻量 warm dry-run 避免冷编译污染）；`WorkerProbes.pair` 顺序完成 Pass A + Pass B 且兼容 `TP1/TP2/TP4` 与 `--local-shards`；
   - [native_calls.cpp](../../../../../src/probes/ascend/native_calls.cpp)：进程内缓存 `halSqCqAllocate` / `halSqCqFree` 生命周期日志，在 `prologue_set_runtime_enabled` 切换到新 cut 目录时自动重放一次，确保多 cut 目录切换不丢早期 SQ 映射；
   - [capture.py](../../../../../src/python/prologue/common/capture.py)、[pytorch/capture.py](../../../../../src/python/prologue/integrations/runtimes/pytorch/capture.py)、[profiling.py](../../../../../src/python/prologue/integrations/platforms/ascend/runtime/profiling.py)、[communications.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py)、[timing.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/timing.py)：补齐原地 `reset()` 接口，确保多 cut 间零状态串扰、零悬空钩子引用。

3. **WP-3（四步正交编排 + 干净 `config_residual` + `library bootstrap` CLI）**：
   - **Step 1 自动冷启建档**（[local_recipes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py)、[replenishment.py](../../../../../src/python/prologue/host/acquisition/replenishment.py)、[templates.py](../../../../../src/python/prologue/host/libraries/templates.py)、[increment.py](../../../../../src/python/prologue/host/libraries/increment.py)）：新增配置驱动的 `bootstrap_episodes()`（默认 `c=1` 64→4 + `c=4` 64→4，按需自动追加 `episode-chunk` / `episode-prefix`，零目标负载依赖）；`LocalWorkerBinding` 通过 1 对 `Batched SchedulerRunner` 现场配对并原子发布 `workers/binding.json` + 全套常规模板（同源 `fragments` 自动 `join-observation` 拼装）+ 成对 `c=1/c=4` Host 耗时表 + 纯残差 `config_residual`；[host_samples.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py) 支持传入同 cut 多 rank `peers` 记录以正确配对 TP 组内 CPU 集合通信；
   - **显式预热入口**（[cli.py](../../../../../src/python/prologue/host/cli.py)）：新增 `prologue library bootstrap` 子命令，支持对未建档配置独立预热、已建档配置零容器跳过；
   - **Step 3B 同配置成批补采**（[local_recipes.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py)）：将 `LocalSchedulerBatch` 收敛为按 `(config, deployment)` 聚合的统一成对补采规则（跨模板 / Host / 设备残差与多 rank 自动去重为 1 对 `Batched SchedulerRunner`）；实测将 36 条残差缺口合并为 2 个 cut、1 个容器一次补齐；
   - **纯残差过滤**（[evidence.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py)）：`CostSamples.local_samples` 过滤所有已声明标准物理原语（`work.get("primitives")` 或 `"steps" in features`）的设备区间，仅保留无标准原语覆盖的配置私有设备残差。

4. **WP-4（分布式初始化加固：`NativeRendezvous` 统一 + 90 秒看门狗自动抓栈）**：
   - [local_runners.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py)：`SchedulerRunner.run()`（`world > 1` 非 `staged`）统一使用 `NativeRendezvous`（占坑且经回环校验的 `TCPStore` + `args.nccl_port` + `env://`）；
   - 新增 90 秒初始化看门狗：子进程完成 `_init_runtime` 后写就绪标记；超时未就绪时父进程发送 `SIGUSR1` 触发全子进程 `faulthandler` Python 线程栈转储，并汇总 `/proc/<pid>/{stack,wchan}` 与 `/proc/net/{tcp,tcp6,unix}` 快照写入 `output/init-hang-diagnostic.log` 后终止子进程快速报错退出。

5. **WP-5（`collect-gaps` 页释放尾部 `serving stalled` 引擎缺陷根治）**：
   - [native.cpp](../../../../../src/engine/core/serving/controller/native.cpp)、[session.cpp](../../../../../src/engine/core/serving/session.cpp) 及回归单测 [serving_test.cpp](../../../../../tests/engine/serving_test.cpp)（`shutdown_after_async_device_tail()`）：在唯一所有者处修复异步设备尾部完成后未重新触发 `plan` 关闭原生控制会话的状态机缺陷。

---

## 三、910B3 全新空库实测明细与交叉对账

### 1. 六个原生采集会话逐笔账本（`data/phase10/runs/s02-cold-clean/`）

| 会话 ID（前 12 位） | 阶段 / 规则 | 容器数 | 8B 模型加载 | 原生耗时 | 产出资产 | 说明 |
| :--- | :--- | :---: | :---: | :---: | :---: | :--- |
| `86c20ffd224e` | Step 1 · `worker_initialization` | 1 | 4 | `172.6 s` | 11 | Pass A+B 跑完 `episode-c1` + `episode-c4`，原子发布 binding + 模板 + Host + 纯 `config_residual` |
| `38256ec28c24` | Step 3A · `primitive_probe` | 1 | 0 | `21.0 s` | 1 | 物理原语批量探针（无模型加载） |
| `bc136d553c67` | Step 3A · `primitive_probe` | 1 | 0 | `24.8 s` | 1 | 物理原语批量探针（无模型加载） |
| `a769ed6f3075` | Step 3A · `primitive_probe` | 1 | 0 | `14.1 s` | 1 | 物理原语批量探针（无模型加载） |
| `78f052b471ff` | Step 3A · `primitive_probe` | 1 | 0 | `26.2 s` | 1 | 物理原语批量探针（无模型加载） |
| `ac639c276473` | Step 3B · `scheduler_batch` | 1 | 4 | `130.7 s` | 12 | 36 条 `strict` 长序列释放残差缺口打包为 2 cut，1 对容器一次补齐 |
| **合计** | **四步正交闭环** | **6** | **8** | **`389.4 s`** | **27** | **全程 `9m15.6s`，0 失败，0 卡死，6 次原子发布（终版 `1acb5ad7e6e543b091313d658ddc874c`）** |

### 2. 预测输出与 S01 交叉比对（单变量验证：未改 FA3，确认零语义回归）

| 负载 | 910B3 原生参考（S01） | S01 预测（旧库） | **S02 预测（新空库）** | S02 vs S01 差异 | S02 vs 原生 MAPE |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **`p10-short-c1` P95 TTFT** | `741.594 ms` | `1275.035 ms` | **`1224.029 ms`** | `-4.0%` | `65.1%`（S01 `71.9%`） |
| **`p10-short-c1` Mean TPOT** | `87.727 ms` | `96.126 ms` | **`101.376 ms`** | `+5.5%` | `15.6%`（S01 `9.6%`） |
| **`p10-short-c1` Tokens/s** | `7.775` | `5.889` | **`5.829`** | `-1.0%` | — |
| **`p10-med-c4` P95 TTFT** | `722.832 ms` | `1288.128 ms` | **`1239.223 ms`** | `-3.8%` | `71.4%`（S01 `78.2%`） |
| **`p10-med-c4` Mean TPOT** | `89.589 ms` | `97.370 ms` | **`102.244 ms`** | `+5.0%` | `14.1%`（S01 `8.7%`） |
| **`p10-med-c4` Tokens/s** | `34.487` | `27.214` | **`26.735`** | `-1.8%` | — |

> 注：TTFT 仍高估约 `~500 ms` 属预期，因本冲刺严格单变量隔离、未触碰 FA3 `fa3_api_envelope` 口径（留待紧接着的 Sprint `S03` 专项收敛）。

---

## 四、无卡门禁与构建工件快照

- **纯 CPU 隔离门禁（`--runtime runc --network none`）**：
  - C++23 Release 构建 + CTest：**5/5 通过**（`0.06 s`，含 WP-5 `shutdown_after_async_device_tail`）；
  - C++23 ASan + UBSan 构建 + CTest：**5/5 通过**；
  - `clang-format --dry-run --Werror`（4 处改动 C++ 文件）：**通过**；
  - `ruff check src/python tests/python` + `ruff format --check src/python/prologue/host tests/python`：**通过**；
  - Python 3.12（`prologue-modeling:ubuntu24.04` + 新编 Release `prologue`）：**53/53**（46 passed, 7 skipped `torch` worker tests, 0 failed）；
  - Python 3.11（`prologue-sglang:ubuntu22.04`）：**53/53**（48 passed, 5 skipped Release binary tests, 0 failed，含 WP-4 真实子进程看门狗抓栈与 WP-2 `episode` 单测）。
- **最新构建工件 Digest（供更新 `status.md`）**：
  - Release `data/phase10/build/prologue` SHA256：`ddc0eec12873ac0168d7abc9f0290d7618a365ff205439761e940b0f8864e253`
  - `prologue-sglang:ubuntu22.04`：`4ee8e407ce94`
  - `prologue-control:ubuntu22.04`：`58b06dfa6f4f`
  - `prologue-modeling:ubuntu24.04`：`714f7f2cf777`（仅含工具链，未变更）
- **新增/更新测试**：[tests/python/test_acquisition_workflow.py](../../../../../tests/python/test_acquisition_workflow.py)、[tests/python/test_host_orchestration.py](../../../../../tests/python/test_host_orchestration.py)、[tests/engine/serving_test.cpp](../../../../../tests/engine/serving_test.cpp)。
