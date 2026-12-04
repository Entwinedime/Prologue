# Phase 10 · Sprint S04 冲刺实证报告：全栈观测开销审计与极小化

- **冲刺编号**：`S04`（`AGILE` 模式；`MANUAL_ONLY`，未执行 `git commit` / `git push`）
- **实施基线**：分支 `physics-modeling-and-modernization` @ `HEAD = 0554b0c`
- **受保护资产核验**：`data/phase10/store/`（`31105fbe860842f08b2126292742778d`）、`data/phase10/store-s02-clean/`（`1acb5ad7e6e543b091313d658ddc874c`）、`data/phase10/store-s03-clean/`（`5ca6eebc7be5410795a73e99569b856e`）、`data/phase10/analysis/s04-ablation/` 与 `phase10/agile-audit.md` 零改动；S04 后置消融、空库冷启动、封印预测与真机对账全部落盘于独立目录 `data/phase10/analysis/s04-ablation-after/`、`data/phase10/store-s04-clean/` 与 `data/phase10/runs/s04-cold-clean/`。

---

## 一、核心结论：全链路零手调系数，P95 TTFT / Mean TPOT / TPS 全部收敛至 `< 3.7%`

通过物理消除观测栈 4 层开销（设备标注与 Host 记账正交解耦、热路径扁平无分配重构与 GC 隔离、C++ 运行时非对称 `membarrier` 与事件过滤、`libnpu_profiler.so` 无锁线程局部 `TimingOpMarkStore`、多卡 profiler 启动后屏障对齐），零硬编码倍率、零残差补偿表：

- **`--host-timing` 原始解码膨胀**：从 S03 的 **`+48.60%`（`129.91 ms`）** 压降至 **`+7.89%`（`96.58 ms` vs 同进程 `89.52 ms`）**（降幅 **6.2×**，`aux` 从 **`24.73 ms` → `1.86 ms`** 降幅 **13.3×**）；
- **`L2`（C++ 运行时 + OS 线程活动 + `torch_npu.profiler(CPU)`）**：Prefill **`+90 ms` 跳变完全消除**（`822.05 ms` → `730.48 ms` vs `726.32 ms`），稳态解码净残留从 **`+5.23%` → `+1.07%`（`+0.96 ms`）**；
- **全新空库冷启动端到端封印精度（`Qwen3-8B TP2`、`strict` 0 外推）**：`p10-short-c1` 与 `p10-med-c4` 的 **P95 TTFT、Mean TPOT、Tokens/s 全部落入 `0.03%–3.67%`**（对抗全新 GC 隔离 S04 真机参考：**TPOT `+0.13% / +1.47%`、TPS `+0.09% / -0.28%`、P95 TTFT `-0.45% / -3.02%`**）。

### 1. S03 vs S04 端到端封印精度全量对比（`Qwen3-8B TP2`，严格 `strict` 零外推）

| 负载与指标 | S03 封印后原生参考 | **S04 封印后新原生参考（GC 隔离）** | S03 预测（优化前） | **S04 预测（优化后）** | S03 vs S03 参考误差 | **S04 vs S03 参考误差** | **S04 vs S04 新参考误差** |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| **`p10-short-c1` P95 TTFT (ms)** | `726.609` | `723.626` | `722.150` | **`720.382`** | `-0.61%` | **`-0.86%`** (`-6.23 ms`) | **`-0.45%`** (`-3.24 ms`) |
| **`p10-short-c1` Mean TPOT (ms)** | `90.731` | `90.587` | `98.762` | **`90.703`** | `+8.85%` | **`-0.03%`** (`-0.03 ms`) | **`+0.13%`** (`+0.12 ms`) |
| **`p10-short-c1` Tokens/s** | `7.663` | `7.682` | `7.261` | **`7.689`** | `-5.25%` | **`+0.34%`** | **`+0.09%`** |
| **`p10-med-c4` P95 TTFT (ms)** | `751.160` | `749.960` | `726.098` | **`727.275`** | `-3.34%` | **`-3.18%`** (`-23.89 ms`) | **`-3.02%`** (`-22.69 ms`) |
| **`p10-med-c4` Mean TPOT (ms)** | `89.533` | `91.473` | `98.776` | **`92.821`** | `+10.32%` | **`+3.67%`** (`+3.29 ms`) | **`+1.47%`** (`+1.35 ms`) |
| **`p10-med-c4` Tokens/s** | `34.155` | `33.635` | `32.022` | **`33.541`** | `-6.24%` | **`-1.80%`** | **`-0.28%`** |

- **验证契约全部满足**：4 组 `verify autonomous --sealed-prediction`（2 负载 × `{S03 参考, S04 封印后新参考}`）均为 `status: "compared"`、`reference_status: "qualified"`、`training.status: "separate"`、`specialization_loads: []`，SHA-256 封印均在采集任何 S04 新参考之前落盘。
- **零外推与仿真轻量化**：`p10-short-c1`（`102,356` 次查询，较 S03 `127,350` 减少 `19.6%`）与 `p10-med-c4`（`152,274` 次查询，较 S03 `189,522` 减少 `19.7%`）均 **100% `in_support`、0 外推**。
- **结构等价验证（`verify structure`）**：基于全新 S04 `--resource-trace` 采集的 `p10-short-c1` 结构校验达成 **`status: "structure_matched"`、`comparison_status: "actions_matched"`、`actions_compared: 724`（100% 动作匹配）**，且 `clock_realization` 事件数由 `187,690` 精简为 `162,664`（`-13.3%`）、**`nudged: 0`、`max_nudge_ns: 0`**（S02 为 `177` 次 / `267 µs`）。

---

## 二、910B3 分层消融对比（优化前 vs 优化后）

测试条件：`Qwen3-8B TP2`、`c=4`、`64 -> 16`、`CPUs 144-167 (NUMA 6)`、`OMP_NUM_THREADS=1`，取稳态解码 `step 4..15` 均值与中位数（单位：`ms`）。

### 1. 同进程 5 阶段零漂移消融（消除高负载宿主机跨容器基线漂移）

| 阶段 | Prefill (ms) | Decode Raw (ms) | Decode Med (ms) | Raw 膨胀 | Aux (ms) | Obs (ms) | **Decode Net (ms)** | **Net 残留** |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `A_bare_no_hooks`（基线） | `726.32` | `89.52` | `89.00` | `+0.00%` | `0.00` | `0.00` | `89.52` | `+0.00%` |
| `B_l2_profiler_no_hooks`（`runtime_timing` + `thread_activity` + `torch_npu.profiler CPU`） | **`730.48`** | `91.95` | `91.79` | **`+2.71%`** | `0.00` | `1.47` | **`90.48`** | **`+0.96 ms (+1.07%)`** |
| `C_hooks_installed_disabled`（钩子就绪但关闭） | `753.18` | `90.06` | `89.65` | `+0.60%` | `0.00` | `0.00` | `90.06` | `+0.54 ms (+0.60%)` |
| `D_l3a_hooks_enabled`（解耦 Python 钩子，无 profiler） | `750.18` | `93.87` | `93.00` | **`+4.86%`** | **`1.85`** | `0.00` | **`92.01`** | **`+2.49 ms (+2.78%)`** |
| **`E_l3b_full_host_timing`（完整 `--host-timing`）** | `772.80` | **`96.58`** | **`95.90`** | **`+7.89%`** | **`1.86`** | **`1.36`** | **`93.36`** | **`+3.84 ms (+4.29%)`** |

### 2. 三容器全分层消融（S03 优化前 `s04-ablation/` vs S04 优化后 `s04-ablation-after/`）

| 层级 | S03 Prefill | S04 Prefill | S03 Decode Raw | S04 Decode Raw | S03 Aux / Obs | S04 Aux / Obs | S03 Decode Net | **S04 Decode Net** |
| :--- | ---: | ---: | ---: | ---: | :---: | :---: | ---: | ---: |
| `L0_native` | `741.38` | `723.82` / `728.29` (GC) | `87.42` | `87.58` / `85.95` (GC) | `0.00 / 0.00` | `0.00 / 0.00` | `87.42` | `87.58` / `85.95` |
| `L1a_ldpreload_idle` | `726.17` | `746.07` | `87.06` | `89.21` | `0.00 / 0.00` | `0.00 / 0.00` | `87.06` | `89.21` |
| `L1b_runtime_timing_only` | `729.94` | `743.53` | `90.00` | `91.46` | `0.00 / 0.00` | `0.00 / 0.00` | `90.00` | `91.46` |
| `L1c_plus_thread_activity` | `729.80` | `749.93` | `90.65` | `88.23` | `0.00 / 0.00` | `0.00 / 0.00` | `90.65` | `88.23` |
| **`L2_plus_torch_npu_profiler_cpu`** | **`822.05`** (`+81 ms`) | **`748.62`**（消除） | `93.59` | **`88.94`** | `0.00 / 1.60` | `0.00 / 1.48` | `91.99` | **`87.46`**（与 L1c 持平） |
| **`L3a_python_hooks_no_profiler`** | `780.65` | `760.36` | `131.77` (`+50.7%`) | `99.06`（同进程 `93.87`） | `24.45 / 0.00` | **`2.14 / 0.00`** | `107.33` | `96.92`（同进程 `92.01`） |
| **`L3b_full_host_timing`** | **`805.09`** | **`759.12`** | **`129.91`** (`+48.6%`) | **`97.20`**（同进程 `96.58`） | **`24.73 / 1.72`** | **`2.00 / 1.60`** | **`103.46`** | **`93.59`**（同进程 `93.36`） |

- **逐层关键数据完整性**：`L2` 与 `L3b` 所有 rank 均达成 `lost = 0`（`60`/`57` 线程，256 页 `perf` 环缓冲零丢包）、`unpaired = 0`（`16,906` 条队列命令、`67,624` 条 `observer_intervals` 100% 完整）；Step 1 `worker_initialization` 全部 4 组 rank/episode 达成 **`1,034 / 1,034` Host 爆发段精确配对（`missing = 0`、`excluded_cold_scopes = []`）**。
- **单步钩子开销分解（Step 5 中位数）**：`layer` 入/出 `14.39 / 3.91 µs` → **`1.51 / 1.41 µs`**，`attention` `13.42 / 5.03 µs` → **`2.01 / 1.53 µs`**，`paged_attention` `34.55 / 8.61 µs` → **`5.42 / 2.76 µs`**，`communication` `59.95 / 6.97 µs` → **`8.39 / 2.51 µs`**；6 个纯异步叶子原语 331 次 Python 钩子 + 145 次 `torch_npu.get_npu_format()` C++ 调用从 Pass B 彻底移除。
- **根因备注（`L2` Prefill `+90 ms` 跳变与宿主机抖动）**：诊断 `s04-ablation/r{0,1}_l2` 定位到 Rank 0 完成 `AscendHostProfile.start()` 耗时 `13.82 ms` 而 Rank 1 耗时 `102.25 ms`（`88.43 ms` 启动偏斜），此前 `dist.barrier()` 位于 `prof.start()` 之前，导致 Rank 0 提前进入 `layer 0 FA3` 在 `aclrtSynchronizeStream` 阻塞 `87.67 ms`；在 `SchedulerBatch` / `SchedulerRunner` 增加 `prof.start()` 后屏障对齐后彻底消除。此外，在单步解码中仍可见偶发一次 `+5–7 ms` 的单层 `all_reduce` 主动休眠尖峰，经 `L0_native_gc_isolated`（无 `LD_PRELOAD`、已禁 GC）复现确认为 910B3 原生 HCCL 运行时抖动而非 Python GC。

---

## 三、4 层核心代码改动清单（WP-1 ~ WP-4）

1. **WP-1（Layer 1：正交作用域解耦 + 扁平零分配热路径 + 窗口 GC 隔离）**：
   - [capture.py](../../../../../src/python/prologue/common/capture.py)、[call_ports.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/call_ports.py)、[model.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/model.py)、[observation.py](../../../../../src/python/prologue/integrations/platforms/ascend/analysis/observation.py)、[host_calls.py](../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py)：将 6 个纯异步 NPU 叶子（`dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write`）在 Pass A 标记为 `device_only=True`，仅标注设备流不切分 Host 记账作用域；C++ 引擎 `src/engine/` 零改动原生兼容并经真实二进制端到端单测验证。
   - [timing.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/timing.py)、[communications.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py)、[calls.py](../../../../../src/python/prologue/integrations/frameworks/sglang/shared/calls.py)、[transport.py](../../../../../src/python/prologue/integrations/frameworks/sglang/shared/transport.py)：Pass B 移除上述 6 类叶子钩子与 `LogitsProcessor._compute_lm_head` 钩子；热路径通过单一非生成器 `_timed_call` 统一收口紧凑 tuple 录制与退出后 `document()` 物化、统一 `_sync_parent`（`ContextVar` / OS TID vs 单线程标量快路径）所有权、`_AuxiliaryInterval` 轻量上下文（无 `@contextmanager` 生成器分配）、`paged_attention` 复用 `ModelScopes.attention_layer_supported`（按 `id(layer)` 缓存）与 `attention_call_supported` 单一事实源、`DeviceCollectiveCuts` 经显式 `observe_all_reduce` 回调路由 `GroupCoordinator.all_reduce` 快路径、`CallSegments._frame_depth` 快速跳过非调度期 `ContextVar.get()`。
   - [common/timing.py](../../../../../src/python/prologue/common/timing.py)、[local_runners.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py)、[window.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/window.py)：新增 `GcIsolation` 覆盖全部 5 类实时观测窗口（`--host-timing`、`--local-host`、`--performance-timing`、`--latency-only`、`--structural`），并在多卡 `SchedulerBatch` 增加 profiler 启动后屏障对齐。
2. **WP-2（Layer 2：C++ Ascend 运行时探针）**：
   - [runtime_timing.hpp](../../../../../src/probes/ascend/runtime_timing.hpp)、[runtime_timing.cpp](../../../../../src/probes/ascend/runtime_timing.cpp)：以 `SYS_membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED)` 非对称同步替换 `append()` 热路径双 `seq_cst` 全内存屏障（带不可用内核安全回退），线程注册时在锁外预留 `intervals(32'768)` / `marks(65'536)` 并在 `clear()` 间保留容量；移除零生产调用方的 `RuntimeSample::enter()`。
   - [native_calls.cpp](../../../../../src/probes/ascend/native_calls.cpp)：计时模式下跳过 `alignment.py` 未使用的 `aclrtRecordEvent`/`aclrtDestroyEvent` 拦截（保留结构模式完整录制），非结构模式下合并相邻冗余 `now_ns()`（`begin_ = before_`）。
3. **WP-3（Layer 3：OS 线程活动与 `libnpu_profiler.so` 队列标记）**：
   - [thread_activity.cpp](../../../../../src/probes/ascend/thread_activity.cpp)、[profiling.py](../../../../../src/python/prologue/integrations/platforms/ascend/runtime/profiling.py)：每线程 `perf` 环缓冲扩容至 `page * 257`（256 数据页 = 1 MiB）、`wakeup_watermark = page * 128`、`poll()` 超时放宽至 `100 ms`，并按 `/proc/self/task/<tid>/comm` 过滤 `NPUProfiler` 线程、由 `AscendHostProfile.start()` 按 `checkpoints.thread.native_id` 精确排除 `prologue-clock` 线程。
   - [timing_op_mark_store.hpp](../../../../../src/probes/ascend/profiler/timing_op_mark_store.hpp)、[dumper.patch](../../../../../src/probes/ascend/profiler/dumper.patch)：不修改任何 `DataDumper`/`RingBuffer` C++ ABI 布局，在计时模式下将 `DataDumper::Report()` 路由至单一源头无锁线程局部 `TimingOpMarkStore`（预留 `65536` 槽位、提前丢弃非 `torch.op_mark` 载荷、RAII `memory_order_release` 退出守卫、`Stop()`/`UnInit()`/`Start()` 失败回滚 `seq_cst` 停窗、按 `getpid()` 处理 `fork()` 重注册并核验 `SYS_membarrier` 返回值及 Dekker 退化路径），彻底消除 67,624 次跨核 `RingBuffer::Push` CAS 竞争与窗口内 ~66 次落盘/TLV 编码/202,872 次 `free()`，`DataDumper::Run()`/`TraceDataDumper::Run()` 休眠周期拉长至 `25 ms`，待 `Stop()` 窗口关闭后统一一次性编码落盘。
4. **WP-4（Layer 4：其余探针与工具清理）**：
   - [gloo_timing.cpp](../../../../../src/probes/pytorch/gloo_timing.cpp)：`prologue_gloo_begin_post` 无锁原子票据与 `!observing` 快路径，`prologue_gloo_begin_window` 预留 `pending`/`endpoints(1'024)`，锁外采样时间戳。
   - [profiling.py](../../../../../src/python/prologue/integrations/platforms/ascend/runtime/profiling.py)、[timing.py](../../../../../src/python/prologue/integrations/frameworks/sglang/observation/timing.py)：`AscendMarkers.sample_clock()` 缓存 `libascendcl.so` 与 ctypes 句柄；`BatchTiming`（`--performance-timing`）复用 `BatchTensors.members()` 单一事实源并以紧凑 tuple 记录计时元数据。
5. **文档同步**：同步更新 [docs/design/performance.md](../../../../design/performance.md) 与 [docs/design/development.md](../../../../design/development.md)，固化设备标注与 Host 记账正交解耦设计及观测开销门禁。

---

## 四、空库冷启动账本、CPU 隔离门禁与镜像工件快照

### 1. S04 全新空库冷启动账本（`data/phase10/runs/s04-cold-clean/`）

| 会话 ID（前 12 位） | 规则 / 阶段 | 容器数 | 模型加载 | 查询数 | 物理卡 | 原生耗时 |
| :--- | :--- | :---: | :---: | :---: | :---: | ---: |
| `86c20ffd224e` | Step 1 · `worker_initialization` | 1 | 4 | 1 | `[0, 1]` | `169.57 s` |
| `b67b5062f1fc` | Step 3A · `primitive_probe`（硬件全局原语） | 1 | 0 | 41 | `[0]` | `19.99 s` |
| `d46a121d0d23` | Step 3A · `primitive_probe`（HCCL TP2） | 1 | 0 | 6 | `[0, 1]` | `24.81 s` |
| `09c180c3f425` | Step 3A · `primitive_probe`（`host_transfer`） | 1 | 0 | 6 | `[0]` | `13.91 s` |
| `142373379be9` | Step 3A · `primitive_probe`（40 FA3 纯核 + 8 embedding） | 1 | 0 | 48 | `[0]` | `31.14 s` |
| `155e57c3827c` | Step 3B · `scheduler_batch`（残差补齐） | 1 | 4 | 35 | `[0, 1]` | `133.77 s` |
| **合计** | **`2/2 complete`，0 外推，0 原始 trace 入库** | **6** | **8** | **137** | — | **`393.18 s`** |

- **总效率**：卡时 `721.33 card-s`，后处理 **`65.63 s`**（快于 S03 `68.49 s`），冷启动墙钟 **`554 s`（`9m14s`）**，发布字节 **`30.50 MB`**（小于 S03 `31.21 MB`），发布库 `data/phase10/store-s04-clean/releases/a6d377948395481e908db5afa3537980`。

### 2. CPU 隔离门禁（`--runtime runc --network none`）与重建镜像工件（R4 整改后刷新）

- **C++23 引擎 + 探针测试**：Release CTest **6/6 通过**；ASan + UBSan CTest **6/6 通过**（含新增 `timing_op_mark_store_test`；引擎源未改动，沿用 Release `data/phase10/build/prologue` SHA-256 `dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734`）。
- **Ascend 探针测试（`runtime_timing_test` + `timing_op_mark_store_test` + `native_calls_test`）**：Release **3/3 通过**；ASan + UBSan **3/3 通过**（覆盖 `TimingOpMarkStore` `SYS_membarrier`/Dekker 退化/`fork()` 重注册/多 owner 隔离、`RuntimeSample` 合并时间戳及 `aclrtRecordEvent`/`aclrtDestroyEvent` 计时跳过）。
- **代码格式与静态检查**：`clang-format --dry-run --Werror`（LLVM 18，10 个改动/新增 C++ 文件）**0 违规**；`ruff check --target-version py311 --no-cache src example tests` **0 错误**；`ruff format --check --no-cache tests/python` **通过**；`src/` 下测试文件数 **`0`**。
- **Python 跨版本全量单测（含新增 `_sync_parent`/`ContextVar` 隔离、单源 `attention_layer_supported`/`BatchTensors.members()`、`DeviceCollectiveCuts` 显式回调与 `AscendThreadActivity` `native_id` 排除单测）**：
  - Python 3.12（`prologue-modeling:ubuntu24.04` + Release `prologue`）：**60/60 OK**（8 skipped）；
  - Python 3.11（`prologue-sglang:ubuntu22.04` 含 PyTorch）：**60/60 OK**（6 skipped）；
  - Python 3.11（`prologue-control:ubuntu22.04`）：**60/60 OK**（6 skipped）。
- **重建镜像与 `.py`/`.so` 校验（R4 重建）**：
  - `prologue-sglang:ubuntu22.04`：`cea8dd1ce3f9`（`65/65` `.py` SHA-256 逐字节一致）；
    - `libprologue_ascend_observer.so`：`ff28d619fa91266b560b03abc7e08032435f01e046e2b0f42019116a5d057d82`
    - `libprologue_gloo.so`：`ba8eba46e4fcbc7d73dfb23933cc132e6c91e6d7189a688259ea9a8b41c8c39d`
    - `libnpu_profiler.so`：`e5abd7453ca31d4821443ebf9f50a3647424d4664faeb7239e345c671a9efc36`
  - `prologue-control:ubuntu22.04`：`c554e5a1afbd`（`36/36` `.py` SHA-256 逐字节一致）；
  - `prologue-modeling:ubuntu24.04`：`714f7f2cf777`（未变更）。

### 3. R4 整改后 910B3 同进程 5 阶段复验（`data/phase10/analysis/s04-ablation-r4/`）

在物理卡 `[0, 1]`（`Qwen3-8B TP2`，`c=4`，`64 -> 16`，NUMA 6 `CPUs 144-167`，GC 隔离）直接基于重建镜像 `cea8dd1ce3f9` 复跑同进程 5 阶段消融，核验 `MF-1`（`libnpu_profiler.so`）与 `MF-2`（重构 `NativeHostSamples`）零回退：

| 阶段 | Prefill (ms) | Decode Raw (ms) | Decode Med (ms) | Raw 膨胀 | Aux (ms) | Obs (ms) | **Decode Net (ms)** | **Net 残留** |
| :--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `A_bare_no_hooks` | `754.41` | `87.70` | `87.26` | `+0.00%` | `0.00` | `0.00` | `87.70` | `+0.00%` |
| `B_l2_profiler_no_hooks` | `745.64` | `89.98` | `89.29` | `+2.60%` | `0.00` | `1.68` | **`88.30`** | **`+0.68%` (`+0.60 ms`)** |
| `C_hooks_installed_disabled` | `743.07` | `88.23` | `88.06` | `+0.60%` | `0.00` | `0.00` | `88.23` | `+0.60%` |
| `D_l3a_hooks_enabled` | `729.16` | `92.01` | `91.17` | `+4.91%` | `2.18` | `0.00` | **`89.83`** | **`+2.43%`** |
| **`E_l3b_full_host_timing`** | `749.24` | **`95.70`** | **`94.85`** | **`+9.12%`** | **`2.21`** | **`1.60`** | **`91.90`** | **`+4.79%`** |

- **双卡完整性核验**：Rank 0 / Rank 1 在 `B_l2` 与 `E_l3b` 均达成 **`lost = 0`**、**`unpaired = 0`**（Rank 0 `16,906` 条命令 / `67,624` 条 `observer_intervals`；Rank 1 `16,782` 条命令 / `67,128` 条 `observer_intervals`），且 **`clock_tid_excluded = true`**（观测线程数由 `60`/`57` 降至 `59`/`56`，`prologue-clock` 线程已按 `native_id` 精确排除）。
