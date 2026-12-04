# Phase 10 Round 4 权威审查定稿（`review-r4.md`）

- **仲裁者**：`p10-rev-merge-r4`（独立仲裁，基于 `review-r4.a.md`、`review-r4.b.md` 与实时源码逐项抽检定稿）
- **审查对象**：分支 `physics-modeling-and-modernization` 上 `HEAD = 0554b0c` 之后的全部未提交改动（`36 files changed, +1527 / -496` 及新增 [timing_op_mark_store.hpp](file:///home/prologue/src/probes/ascend/profiler/timing_op_mark_store.hpp)、[timing_op_mark_store_test.cpp](file:///home/prologue/tests/probes/timing_op_mark_store_test.cpp) 与 `S04` 计划/报告），重点验证 [review-r3.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/reviews/review-r3.md) 全部阻塞项（`MF-1`、`MF-2`）、建议项（`#1–#3`）及端到端全量改动
- **审查基准**：[AGENTS.md](file:///home/prologue/AGENTS.md) §1、[swarm-workflow.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/swarm-workflow.md) §4（四层审查宪法）、[review-r3.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/reviews/review-r3.md) 与 [S04-observation-overhead-report.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/sprints/S04-observation-overhead-report.md)

---

## 1. 总体结论（Overall Verdict）

**`PASS`**（**`0` 项 `Must Fix`**，**`3` 项 `Suggestions`**）

Round 4 整改将 [review-r3.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/reviews/review-r3.md) 中的 2 项四层阻塞（`MF-1`、`MF-2`）及 3 项代码建议（`#1–#3`）从根因上彻底闭环，且经两位独立审查者与仲裁者对照实时源码穿透复核，未引入新的并发、状态所有权、单源契约或性能回退：

1. **`MF-1` 根治并单源测试化**：`TimingOpMarkStore` 抽离为唯一头文件 [timing_op_mark_store.hpp](file:///home/prologue/src/probes/ascend/profiler/timing_op_mark_store.hpp)，在 ARM64 弱内存序下通过 RAII `WriteGuard`（`memory_order_release`）、`DataDumper::{UnInit,Stop,Start}` 停窗/回滚 `memory_order_seq_cst`、`getpid()` 防 `fork()` 静默失效及核验 `quiesce_membarrier()` 返回值并配 `acquire`/`seq_cst` Dekker 退化路径，彻底消除数据竞争与异常活锁；同一份头文件同时供 `dumper.patch` 重建 `libnpu_profiler.so` 与 `timing_op_mark_store_test` 在 Release + ASan/UBSan 下验证。
2. **`MF-2` 彻底收口且零热路径回退**：`NativeHostSamples` 将 9 处 20 行样板代码墙收敛至单一扁平非生成器 `_timed_call`，全链路统一单线程标量与 `pp_size > 1` `ContextVar` / OS TID 所有权，`DeviceCollectiveCuts` 改为显式 `observe_all_reduce` 回调并清除死分支，同时恢复 `ModelScopes.attention_layer_supported`/`attention_call_supported` 与 `BatchTensors.members()` 单一事实源。
3. **离线与 910B3 真机门禁全部复核通过**：三容器 `.py` / `.so` 逐字节一致，CPU 隔离 CTest（Engine+Probes `6/6`、Ascend Probes `3/3`，均 Release + ASan/UBSan）、`clang-format`、`ruff`、三容器 Python 全量单测（`60/60`）全绿，`src/` 下 `0` 测试文件；910B3 R4 同进程 5 阶段复验（`data/phase10/analysis/s04-ablation-r4/`）确认 `lost=0`、`unpaired=0`、`clock_tid_excluded=true`、`E_l3b` 原始膨胀 `+9.12%`（`< 10%` 门禁，`Decode Raw 95.70 ms` 优于 R3 `96.58 ms`），历史受保护 `store*` 完好。

---

## 2. 四层质量审计摘要（Four-Layer Quality Audit Summary）

### 第一层（逻辑设计 · 核心：目的感、真实工作流与宏/中/底层逻辑贯通）

沿 `SGLang Pass A（结构） -> Pass B（--host-timing / --local-host） -> Ascend C++ 探针（runtime_timing / native_calls / thread_activity / libnpu_profiler.so / gloo_timing） -> C++23 粗图与仿真引擎` 真实运行时路径逐层核验：

- **Pass A / Pass B 正交解耦与物理诚实度**：6 类纯异步 NPU 叶子（`dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write`）在 Pass A 标记 `device_only=True`（[model.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/model.py#L52-L54)、[L176-L183](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/model.py#L176-L183)），仅标注设备流不切分 Host 作用域；`ObservedPorts` 与 `NativeHostCalls` 原生跳过 `device_only` 实现与 Pass B 的 1:1 精确配对，`src/engine/` 零改动。全量 diff 无任何建模乘子、残差补偿或配置特判。
- **ARM64 / C++23 并发内存序闭环（`MF-1`）**：
  - **发布与准入**：`DataDumper::Start()`（[dumper.patch](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L50-L62)）先调用 `TimingOpMarks::instance().prepare()`（`mutex_` 保护下按 `getpid()` 检测进程变更并注册 `MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED`，`memory_order_release` 发布 `membarrier_ready_`），再执行 `start_.store(true, std::memory_order_release)`，与 `DataDumper::Report()`（[dumper.patch](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L119-L137)）的 `start_.load(std::memory_order_acquire)` 建立 synchronizes-with，并在 `std::move(data)` 之前读取 `OpMarkData::time_ns`；
  - **快速路径与异常安全**：[timing_op_mark_store.hpp](file:///home/prologue/src/probes/ascend/profiler/timing_op_mark_store.hpp#L53-L88) 中 `WriteGuard` 析构在每条退出路径（正常返回、未准入或 `push_back` 异常）执行 `writing.store(false, std::memory_order_release)`（ARM64 编译为轻量单条 `STLR`）；停窗端 `UnInit()` / `Stop()` / `Start()` 失败回滚均执行 `start_.store(false, std::memory_order_seq_cst)`，随后 `drain()`（[L90-L104](file:///home/prologue/src/probes/ascend/profiler/timing_op_mark_store.hpp#L90-L104)）校验 `membarrier_ready_.load(acquire) && quiesce_membarrier()`（检查返回值并保存恢复 `errno`）。IPI 完成后任何后继 `active.load(relaxed)` 必见 `false`，而此前已准入的写线程必已令 `writing=true` 可见，`drain()` 经 `writing.load(acquire)` 等至 `~WriteGuard()` 的 `release` 建立完整 synchronizes-with，覆盖新线程首次 `LocalHandle` 注册与退役路径；
  - **Dekker 退化路径**：当内核不支持或 `quiesce_membarrier()` 失败时，写端 `writing.store(true, seq_cst)` + `active.load(seq_cst)` 与停窗端 `start_.store(false, seq_cst)` + `atomic_thread_fence(seq_cst)` + `writing.load(seq_cst)` 构成严格 C++23 SC 全序 Dekker 配对；关闭顺序保持 `profiler.stop()` 先于 `stop_runtime()`（[profiling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L258-L274)），确保 `Flush()` 与在途 `record()` 的 `prologue_ascend_queue_mark_recorded` 完整闭环。
- **多上下文/线程状态所有权与中层接缝（`MF-2`）**：
  - [timing.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L159-L317)、[L430-L598](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L430-L598) 中 `_current_parent()`、`_timed_call()`、`scope()`、`collective_at_root`、`local_exchange()`、`_run_embedding_local()`、`_close_open_leaf()`、`record_auxiliary()`、`_AuxiliaryInterval` 与 `_attention_kernel_hook()` 按单一规则分派：单线程（`pp_size == 1`，`not self._sync_parent`）走 `_parent_id` + 缓存 `_thread_id` 快路径；`pp_size > 1`（`self._sync_parent == True`）读写一律走 `ContextVar` `self.parent` 且 `_thread_id == 0` 始终采真实 `get_native_id()`，并同步将 `DeviceCollectiveCuts` 置为 `single_thread=False` 保障 `CpuProtocol`/`HostPipelineScopes` 上下文隔离。
  - `_run_embedding_local()` + `_close_open_leaf()` 在内层 `all_reduce` 入口处闭合 `embedding.local`、复位父作用域至 `embedding` 并刷新 `entered` 避免 `auxiliary_intervals` 重叠，且异常路径可安全收口；910B3 `r0_l3b/host.json` 实机抽检（3,635 scopes，0 逆序区间，0 坏父指针）吻合。
  - `DeviceCollectiveCuts`（[communications.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L59-L118)）通过显式 `observe_all_reduce` 回调并由 `_guard_enclosing` 保护单张量 `all_reduce` 快路径，彻底消除跨层私有方法耦合与隐式类型推断。
  - `GcIsolation` 覆盖全部 5 类实时观测窗口、`SchedulerBatch` 启动后屏障消除多卡偏斜、`AscendHostProfile.start()` 按 `checkpoints.thread.native_id` 精确排除 `prologue-clock` 线程（[profiling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L69-L90)、[L269-L270](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L269-L270)，910B3 R4 实测 `clock_tid_excluded=true`）。

### 第二层（逻辑设计 · 减法：高门槛必要性与单一事实源）

- **单源契约全面恢复**：
  - `TimingOpMarkStore` 唯一定义于 [timing_op_mark_store.hpp](file:///home/prologue/src/probes/ascend/profiler/timing_op_mark_store.hpp)，同时被 [dumper.patch](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L17)（经 [CMakeLists.txt](file:///home/prologue/src/probes/ascend/profiler/CMakeLists.txt#L21)）与 [timing_op_mark_store_test.cpp](file:///home/prologue/tests/probes/timing_op_mark_store_test.cpp#L1) 包含；
  - [model.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/model.py#L203-L218) 拆分 `attention_layer_supported(layer)` 与 `attention_call_supported(backend, kwargs)`，由 Pass A `attention_supported()` 与 Pass B `_attention_kernel_hook()`（保留 `id(layer)` 缓存）共享；
  - `BatchTiming._snapshot_work()`（[timing.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L832-L840)）恢复直接复用 `BatchTensors.members()` 与 `BatchTensors.phase()`，消除对 SGLang `batch` 字段的重复解析。
- **死代码与无效项彻底清除**：移除零生产调用方的 `RuntimeSample::enter()`（[runtime_timing.hpp](file:///home/prologue/src/probes/ascend/runtime_timing.hpp#L12-L21)、[runtime_timing.cpp](file:///home/prologue/src/probes/ascend/runtime_timing.cpp#L221-L239)，`git grep "enter(" src/probes tests/probes` 为 0）、删除 `DeviceCollectiveCuts.invoke()` 中已被 `invoke_all_reduce` 取代的死分支（[communications.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L120-L131)）、移除 `AscendThreadActivity.observer_threads` 中 Linux 下永不命中的 `"prologue-clock"` 项（[profiling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L55)），无历史兼容壳。

### 第三层（代码实现 · 干净度：清除机械样板与工程噪音）

- `NativeHostSamples` 全部 9 处复制的状态机代码墙已收敛至单一非生成器 `_timed_call`（[timing.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L162-L191)），`auxiliary_intervals` 入队顺序在 `_timed_call`/`scope`/`_close_open_leaf` 间完全统一，同时维持紧凑 tuple 热路径与零性能回退。
- 全量 C++ 与 Python 变更均遵守单一所有权原则，无兄弟猜忌式运行时校验或多余异常兜底噪音。

### 第四层（代码实现 · 现代工艺：深模块、可读性与测试治理）

- `timing_op_mark_store.hpp`、`timing.py`（含重构后的 `attach()` 与 `_attention_kernel_hook()`）、`communications.py`、`model.py` 与 `profiling.py` 控制流自上而下直白清晰，逻辑分段与空行呼吸感良好。
- 测试治理合规：`src/` 下 `0` 测试文件；新增 [timing_op_mark_store_test.cpp](file:///home/prologue/tests/probes/timing_op_mark_store_test.cpp) 与 [test_sglang_primitives.py](file:///home/prologue/tests/python/test_sglang_primitives.py#L683-L851) 全部落位根 `tests/`，精准覆盖真实并发边界与单源契约，零假想安全审计负例。

---

## 3. Must Fix

无（`0` 项）。

---

## 4. Suggestions（非阻塞优化建议）

1. **在 [docs/design/development.md](file:///home/prologue/docs/design/development.md#L79-L86) 的 CTest 目标表中补充 `timing_op_mark_store_test`**：R4 已在 [tests/probes/CMakeLists.txt](file:///home/prologue/tests/probes/CMakeLists.txt#L38-L43) 新增并默认启用该目标，开发文档表格当前仍只列出其余 6 项（补齐后共 7 项：6 个默认目标 + 可选 `native_calls_test`），后续迭代顺手补一行保持同步即可。
2. **在终裁刷新面板时同步 [status.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/status.md#L60-L61) 的 R4 计数与流水线尾注（`coordinator` 维护项）**：第 38–42 行已更新为 R4 镜像与状态，第 60–61 行仍滞后记录 R3 时的 `Engine 5/5`、`Ascend Probes 2/2`、`Py 58/58` 与 `Phase 10 R3 双审收口`。
3. **可选：在 `TimingOpMarkStore::drain()` 上方补 1 行单活跃排空者契约注释**（[timing_op_mark_store.hpp](file:///home/prologue/src/probes/ascend/profiler/timing_op_mark_store.hpp#L90-L104)）：`drain(owner)` 自旋等待槽位级 `writing` 后提取 `owner` 条目，在 `torch_npu` 单活跃 `DataDumper` 停窗后排空的前提下完全成立；加 1 行注释明示“排空时不存在其他并发活跃写者写入同一 store”，可便于后续维护者理解设计前提。

---

## 5. 验证复核与双审仲裁摘要（Verification & Dual-Review Arbitration Summary）

### 5.1 独立验证复核汇总与 R3 闭环核验

两位独立审查者均在 `--runtime runc --network none` + `/repo:ro` 只读挂载下完整重跑全部离线门禁并抽检 910B3 R4 实证产物，结论完全一致；仲裁者已对照实时源码、`git diff --stat`（`36 files changed, +1527 / -496`）与单测逐项抽检确认：

- **C++ 构建、测试与格式**：Engine + Probes Release（`6/6`）与 ASan+UBSan（`6/6`）、Ascend Probes w/ CANN 9.0.0 headers Release（`3/3`）与 ASan+UBSan（`3/3`）全绿，0 告警/0 sanitizer 违规；LLVM `18.1.3` `clang-format --dry-run --Werror`（10 个改动/新增 C++ 文件）0 违规。
- **Python 门禁与源码洁净**：`ruff check --target-version py311` 与 `ruff format --check tests/python` 0 违规；`src/` 下 `0` 测试文件；`prologue-modeling`（Py3.12 + Release `prologue` `dcd548e6...`）、`prologue-sglang`（Py3.11 + PyTorch）、`prologue-control`（Py3.11）三容器 `tests/python` 均 **`60/60 OK`**。
- **镜像一致性与 R4 910B3 实证**：`prologue-sglang`（`cea8dd1ce3f9`，`65/65` `.py`、`15/15` native 源码及 3 个 `.so`：`ff28d619...` / `ba8eba46...` / `e5abd745...`）与 `prologue-control`（`c554e5a1afbd`，`36/36` `.py`）逐字节一致；`data/phase10/analysis/s04-ablation-r4/bisect_same_process.json` 与报告逐项吻合（`A=87.70 ms`、`B=89.98 ms / net +0.68%`、`D=92.01 ms / net +2.43%`、`E=95.70 ms / raw +9.12% / aux 2.21 ms / obs 1.60 ms`、`lost=0`、`unpaired=0`、`clock_tid_excluded=true`、`59/56` 线程）；`store/`、`store-s02-clean/`、`store-s03-clean/`、`store-s04-clean/` 及 `.library.lock` 完好。
- **R3 阻塞与建议闭环**：`MF-1`（`timing_op_mark_store.hpp` + `dumper.patch` + 重建 `libnpu_profiler.so`）、`MF-2`（`_timed_call` + `_sync_parent` 统一 + `DeviceCollectiveCuts` 显式回调删死分支 + `attention_*_supported` 与 `BatchTensors.members()` 单源）、Suggestion `#1`（`native_id` 排除 `prologue-clock` + 更正报告）、Suggestion `#2`（彻底删除 `RuntimeSample::enter()`）、Suggestion `#3`（新增 `timing_op_mark_store_test.cpp`）及 Suggestion `#4`（`status.md:38` 已同步）**全部闭环**。

### 5.2 双审仲裁记录（Draft A vs Draft B）

| 议题 | Draft A | Draft B | 仲裁裁决与依据 |
| :--- | :---: | :---: | :--- |
| **总体结论与 `Must Fix` 计数** | `PASS`（`0` Must Fix） | `PASS`（`0` Must Fix） | **一致采纳 `PASS`（`0` Must Fix）**：仲裁者逐行核验 `timing_op_mark_store.hpp`、`dumper.patch`、`timing.py`、`communications.py`、`model.py`、`profiling.py`、`runtime_timing.{hpp,cpp}` 与新增单测，确认 R3 阻塞与建议无遗留且无新引入缺陷。 |
| **`docs/design/development.md` CTest 表补录 `timing_op_mark_store_test`** | Suggestion #1 | Suggestion #1 | **共同保留为 Suggestion #1**（并核正表格为原有 6 项、补录后共 7 项）。 |
| **`status.md:60-61` R3 滞后计数尾注（`coordinator` 维护项）** | Suggestion #2 | 未提及 | **核实为真，保留为 Suggestion #2**，供 `coordinator` 在 PASS 后更新控制面板时顺手刷新。 |
| **`TimingOpMarkStore::drain()` 补 1 行单活跃排空者契约注释** | 未提及 | Suggestion #2 | **保留为可选 Suggestion #3**：属真实并发前提文档化，不要求任何防御代码或运行时改动，非阻塞。 |
