# Phase 10 Round 3 权威审查定稿（`review-r3.md`）

- **仲裁者**：`p10-rev-merge-r3`（独立仲裁，基于 `review-r3.a.md`、`review-r3.b.md` 与实时源码/容器核验定稿）
- **审查对象**：分支 `physics-modeling-and-modernization` 上 `HEAD = 0554b0c` 之后的全部未提交改动（Sprint S04 全栈观测开销减负 + 双维度工程规范升级，`35 files changed, +1586 / -469` 及 `S04` 计划与实证报告）
- **审查基准**：[AGENTS.md](../../../../AGENTS.md) §1、[swarm-workflow.md](../swarm-workflow.md) §4（四层审查宪法）、[plan.md](../plan.md)（v2 收口合同）、[S04-plan](../sprints/S04-observation-overhead-plan.md) 与 [S04-report](../sprints/S04-observation-overhead-report.md)

---

## 1. 总体结论（Overall Verdict）

**`REDO`**（**2 项 `Must Fix`**，**4 项 `Suggestions`**）

S04 的宏观物理与架构方向扎实且无任何 fudging：`device_only` 设备标注与 Host 记账正交解耦、窗口级 `GcIsolation`、多卡 `profiler.start()` 后屏障对齐、`runtime_timing.cpp` 非对称 `SYS_membarrier`、事件生命周期 API 裁剪与 256 页 `perf` 环缓冲共同将 `--host-timing` 原始解码膨胀从 `+48.60%` 压降至 `+7.89%`，清除了 `L2` `+90 ms` 启动偏斜，使 `Qwen3-8B TP2` 空库冷启动封印精度全部收敛至 `0.03%–3.67%`（零外推）。

但经对照实时源码穿透核验，存在 **2 项真实四层阻塞缺陷** 必须在 Phase 10 正式收口、本地提交与 Phase 11–13 镜像冻结前修复：
1. **`dumper.patch`（`TimingOpMarkStore`）存在真实 ARM64 / C++ 内存序数据竞争、退化路径 Dekker 同步失效与 `fork()` 隐患**（与同仓已写正确的 `runtime_timing.cpp` 形成鲜明对照），需修正并重建镜像内 `libnpu_profiler.so`；
2. **`timing.py` / `communications.py` / `model.py` 存在 9 处 20 行样板复制代码墙、`_sync_parent`/`_parent_id`/`_thread_id` 状态所有权自相矛盾、跨层访问私有方法与 Pass A/B 单源契约复制漂移**，同时触发四层宪法第 1、2、3、4 层阻塞。

---

## 2. 四层质量审计摘要（Four-Layer Quality Audit Summary）

### 第一层（逻辑设计 · 核心：目的感、真实工作流与宏/中/底层逻辑贯通）

- **已立住的真实运行机制**：
  - **Pass A / Pass B 正交解耦**：6 类纯异步 NPU 叶子（`dense_gemm`、`rmsnorm`、`add_rmsnorm`、`swiglu`、`rope`、`kv_cache_write`）在 Pass A 中以 `device_only=True`（`model.py:52-54,179-181` → `call_ports.py:105-115` → `capture.py:189-204`）仅插入设备流 `device_entry`/`device_return` 而不修改 `SemanticCapture.current` 或发射 `prologue.scope/<id>`；`TensorBoundaries.__torch_dispatch__` 仍将张量读写归属到持有完整 Host/Device 端口的外层作用域，`ObservedPorts`（`observation.py:105`）与 `NativeHostCalls`（`host_calls.py:29`）据此跳过 `device_only` 叶子实现与 Pass B 的 1:1 精确配对（`1,034/1,034` host bursts 匹配，`verify structure` `724/724 actions_matched` 且 `nudged=0`），C++ 引擎 `src/engine/` 零改动原生兼容。
  - **C++ 运行时 / 线程活动 / Gloo 探针与启动屏障**：`runtime_timing.cpp` 完整正确地实现了 `SYS_membarrier(MEMBARRIER_CMD_PRIVATE_EXPEDITED)` 非对称协议（退出 `memory_order_release`、停窗 `exchange(0, seq_cst)` + `quiesce_membarrier()` + `acquire/seq_cst` 轮询、按 `pid` 防 `fork()` 失效、锁外预分配 `32768/65536`）；`native_calls.cpp` 仅在计时模式跳过 `alignment.py` 未消费的 `aclrtRecordEvent`/`aclrtDestroyEvent` 并合并 `!record_` 邻接时间戳；`thread_activity.cpp`（256 页 `1 MiB` 环、`poll` `100 ms`）达成全量 `lost=0`；`gloo_timing.cpp` 原子票据与锁外采样无竞态；`SchedulerBatch` 启动后屏障与 `GcIsolation` 覆盖全部 5 类观测窗口且无死锁路径。
  - **物理诚实度**：`store-s04-clean` 发布库全为纯物理模型（零乘子/残差表）、封印严格早于 S04 参考落盘、全部封印误差 `0.03%–3.67%` 且 `0` 外推。
- **阻塞级中底层运行缺陷**：
  - **`dumper.patch` ARM64 并发内存序 Bug（见 MF-1）**：`TimingOpMarkStore::record()` 退出时在 `membarrier_ready_` 路径仅用编译器屏障 `atomic_signal_fence(seq_cst)` + `slot->writing.store(false, relaxed)`（ARM64 零硬件屏障），而 `drain()` 在等待循环之前执行一次 `SYS_membarrier`；写线程若在 `SYS_membarrier` 之后完成 `push_back()` 并以 `relaxed` 置 `writing=false`，ARM64 允许该写操作重排至 `vector` 内部更新之前，与 `drain()` 的 `writing.load(acquire)` 无法建立 synchronizes-with，直接触发数据竞争 / UB。同时 `!membarrier_ready_` 退化路径（或 `SYS_membarrier` 失败且返回值被 `(void)` 丢弃）中，`Stop()`/`UnInit()` 的 `start_.store(false, release)` 后接 `writing.load(acquire)` 不满足 Dekker 所需的 StoreLoad 屏障；单例初始化也未跟踪 `getpid()` 防止 `fork()` 后 `EPERM`。
  - **`NativeHostSamples` 多上下文/线程状态所有权矛盾与 `DeviceCollectiveCuts` 接缝失真（见 MF-2）**：`NativeHostSamples` 在 `pp_size > 1` 时开启 `_sync_parent=True`、关闭 `DeviceCollectiveCuts` 的 `single_thread` 并在 11 处镜像写入 `ContextVar` `self.parent`，但内部全部读路径仍读共享标量 `self._parent_id`，且 10 处位置读 `self._thread_id or get_native_id()` 而 `scope()` 读 `get_native_id()`；同时 `DeviceCollectiveCuts.invoke_all_reduce` 把 `enter_ns is not None` 当隐式类型标签，跨层调用 `NativeHostSamples` 私有方法 `scopes._site_info(original)`。

### 第二层（逻辑设计 · 减法：高门槛必要性与单一事实源）

- **正面**：Pass B 彻底移除了 6 类纯异步叶子钩子、`LogitsProcessor._compute_lm_head` 钩子及 `batch_dimensions`/`timed_leaf`/`pre_collective_leaf` 等冗余路径，零历史兼容壳。
- **阻塞级单源漂移与死分支（见 MF-2）**：
  - `timing.py:593-601` 内联复制 `ModelScopes.attention_supported()`（`model.py:204-208`）的层与参数判定，破坏 Pass A / Pass B 单一事实源；
  - `timing.py:934-953`（`BatchTiming._snapshot_work`，每步仅调 3 次的冷钩子）替换掉原本 6 行复用 `BatchTensors.members()` 的实现，重复解析 SGLang `batch` 内部字段，Phase 11 混合/分块批次极易漂移；
  - `communications.py:130-131` 残留已被 `invoke_all_reduce` 取代的死分支。
- **非阻塞残余**：`profiling.py:55` 中 `observer_threads` 的 `"prologue-clock"` 经容器实测永不命中（Python `threading.Thread(name=...)` 不改写 `/proc/.../comm`）；`RuntimeSample::enter()` 无生产调用方（见 Suggestions）。

### 第三层（代码实现 · 干净度：清除机械样板与工程噪音）

- **反向硬阻塞（见 MF-2）**：`NativeHostSamples` 在 `observe_all_reduce`、`observe_expert_exchange`、`attach`（3 分支）、`_body_module`、`_attention_kernel_hook`、`forward`、`sample` 等 **9 处**（含每步仅跑 1 次的冷方法）逐字复制了约 20 行作用域状态机代码墙，净增约 150 行脆性样板，并已引发 `embedding` 辅助区间入队顺序及 `tid` 获取口径漂移。在 CPython 3.11 中统一收敛为 1 个非生成器私有辅助方法仅增加 `< 0.015 ms/step`（相对 90 ms 步长 `< 0.02%`），即可保留零 dict 紧凑 tuple 性能并彻底清零重复样板。
- C++ 探针（`runtime_timing.cpp`、`native_calls.cpp`、`thread_activity.cpp`、`gloo_timing.cpp`）整体克制、无兄弟猜忌防御噪音。

### 第四层（代码实现 · 现代工艺：深模块、可读性与测试治理）

- **正面**：`GcIsolation`、C++23 探针及 `tests/probes/`、`tests/python/test_sglang_primitives.py` 工艺优良；`src/` 下 `0` 测试文件；`clang-format` 与 `ruff check/format` 全绿。
- **需改进（随 MF-2 一并解决）**：`timing.py:420-511`（`attach`）与 `timing.py:577-627`（`_attention_kernel_hook`）呈大段无空行的密集代码墙，抽取统一辅助方法后须恢复清晰的逻辑分段与自然空行呼吸感。

---

## 3. Must Fix（真实四层阻塞项）

### MF-1：修复 `dumper.patch` 中 `TimingOpMarkStore` 的 ARM64 内存序数据竞争、退化路径同步与 `fork()` 隐患

- **位置**：
  - [src/probes/ascend/profiler/dumper.patch](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L52-L92)（`TimingOpMarkStore::record` 与 `drain`）
  - [src/probes/ascend/profiler/dumper.patch](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L112-L119) & [L165](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L165)（`membarrier_ready_` 初始化）
  - [src/probes/ascend/profiler/dumper.patch](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L179) & [L196-L208](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L196-L208)（`DataDumper::UnInit`、`Start`、`Stop`）
- **影响**：
  1. **ARM64 退出释放屏障缺失（真实运行时 UB / 数据竞争）**：`membarrier_ready_` 路径第 60–61 行在 `slot->entries.push_back(...)` 后仅做 `atomic_signal_fence(seq_cst)`（ARM64 无硬件指令）+ `slot->writing.store(false, relaxed)`。若写线程在 `drain()` 发出 `SYS_membarrier` 时正处于 `push_back()` 内，退出时弱内存序允许 `writing=false` 重排到 `vector` 扩容指针/长度/元素写入之前，导致 `drain()` 第 85 行 `writing.load(acquire)` 缺乏 synchronizes-with 并在第 88 行 `extract_from()` 读到撕裂或未初始化的 `std::unique_ptr<BaseReportData>`，甚至丢失 `torch.op_mark` 边界。
  2. **退化路径 Dekker 同步失效**：`UnInit()`（第 179 行）与 `Stop()`（第 207 行）用 `start_.store(false, release)`，`drain()` 第 85 行用 `writing.load(acquire)`，在 `!membarrier_ready_` 或第 80 行 `SYS_membarrier` 失败（返回值被 `(void)` 丢弃）时允许 StoreLoad 重排，无法与写端 `seq_cst` 准入配对。
  3. **`fork()` 后静默 `EPERM` 与异常残留**：单例仅在构造时注册一次 `MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED` 而不跟踪 `getpid()`（Linux 跨 `fork()` 重置 `mm->membarrier_state`），且 `push_back` 无异常保护（异常时会把 `writing` 永久留在 `true` 造成 `drain()` 活锁）。
- **最小改法**：
  严格对齐 [src/probes/ascend/runtime_timing.cpp](file:///home/prologue/src/probes/ascend/runtime_timing.cpp#L42-L60)、[L160-L180](file:///home/prologue/src/probes/ascend/runtime_timing.cpp#L160-L180) 与 [L263-L295](file:///home/prologue/src/probes/ascend/runtime_timing.cpp#L263-L295)：
  1. 在 `TimingOpMarkStore::record()` 中移除无效的退出 `atomic_signal_fence`，改用极简 RAII 守卫（析构执行 `slot->writing.store(false, std::memory_order_release)`；ARM64 编译为轻量单条 `STLR` 且异常安全），同时消去 4 处重复的 `writing.store(false, ...)`；
  2. 在 `DataDumper::UnInit()`（第 179 行）、`DataDumper::Stop()`（第 207 行）及 `DataDumper::Start()` 失败回滚（第 198 行）使用 `start_.store(false, std::memory_order_seq_cst)`；
  3. 用 `std::atomic<bool> membarrier_ready_{ false }` 与 `pid_t membarrier_pid_{ -1 }`（在 `DataDumper::Start()` 写 `start_.store(true, release)` 之前按需检查 `getpid()` 并注册 `MEMBARRIER_CMD_PRIVATE_EXPEDITED | MEMBARRIER_CMD_REGISTER_PRIVATE_EXPEDITED`）；`drain()` 核验 `::syscall(SYS_membarrier, MEMBARRIER_CMD_PRIVATE_EXPEDITED, 0) == 0`，成功则以 `memory_order_acquire` 轮询 `slot->writing`，否则执行 `std::atomic_thread_fence(std::memory_order_seq_cst)` 并以 `memory_order_seq_cst` 轮询；
  4. 通过 `./docker/build_inference.sh` 重建 `prologue-sglang:ubuntu22.04` 与 `prologue-control:ubuntu22.04`，核实 `libnpu_profiler.so` 及镜像 `.py` 字节一致。

### MF-2：收敛 `NativeHostSamples` 9 处样板代码墙、统一 `_sync_parent`/`_thread_id` 状态所有权、理顺 `DeviceCollectiveCuts` 接缝并恢复单源契约

- **位置**：
  - [src/python/prologue/integrations/frameworks/sglang/observation/timing.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L56-L62)、[L75-L102](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L75-L102)、[L176-L246](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L176-L246)、[L259-L699](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L259-L699)、[L934-L953](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/timing.py#L934-L953)
  - [src/python/prologue/integrations/frameworks/sglang/observation/communications.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L71-L132)
  - [src/python/prologue/integrations/frameworks/sglang/observation/model.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/model.py#L203-L208)
- **影响**：
  1. **9 处机械样板代码墙与漂移**：`observe_all_reduce`、`observe_expert_exchange`、`attach`（`layer`/`experts`/`expert_compute`、`attention`、`embedding`）、`_body_module`、`_attention_kernel_hook`、`forward`、`sample` 逐字复制同一段 ~20 行推栈/记录/退栈/双 `aux` 状态机（连每步仅跑 1 次的冷方法也复制），导致 `attach()` 与 `_attention_kernel_hook()` 形成密不透风代码墙，且已出现 `embedding` 辅助区间顺序分叉与 `scope()`/`tid` 口径不一致；
  2. **`_sync_parent` / `_thread_id` 状态所有权自相矛盾**：`pp_size > 1` 时开启 `_sync_parent=True` 并在 11 处镜像写 `self.parent`（`ContextVar`），但所有读路径（`scope`、`collective_at_root`、`local_exchange` 与 9 处副本）仍读共享标量 `self._parent_id`，且 10 处读 `self._thread_id or get_native_id()`，在多上下文/多线程触发时存在静默串栈与线程归属错误风险；
  3. **中层接缝耦合与死代码**：`communications.py:90-105` 以 `enter_ns is not None` 隐式假定 `scopes` 是 `NativeHostSamples` 并直接访问其私有方法 `scopes._site_info(original)`；`communications.py:130-131` 残留已被 `invoke_all_reduce` 取代的死分支；
  4. **单源契约复制漂移**：`timing.py:593-601` 内联复制 `ModelScopes.attention_supported()`，`timing.py:934-953`（`BatchTiming._snapshot_work`，3×/step 冷钩子）内联复制 `BatchTensors.members()`，Phase 11–13 接入新注意力变体或混合/分块批次时极易静默分叉。
- **最小改法**：
  1. **统一单一状态机辅助方法**：在 `NativeHostSamples` 中抽取 1 个扁平非生成器辅助方法（如 `_timed_call(self, role, site, implementation, enter_ns, extra, original, args, kwargs)`，不引入 `@contextmanager`/`ExitStack`/中间 `dict`，保留紧凑 tuple 热路径，增加 `< 0.015 ms/step`），由上述 9 处调用点（含 `forward`/`sample`/`_body_module`/`layer`/`attention`/`experts`/`expert_compute`/`paged_attention`/`observe_all_reduce`/`observe_expert_exchange`；`embedding` 复用同一核心入出栈或共享收尾）统一复用，并在 `attach()` / `_attention_kernel_hook()` 中保持清晰段落与自然空行；
  2. **统一父作用域与线程 ID 读写口径**：在该单一所有权方法及 `scope()`、`collective_at_root`、`local_exchange`、`_AuxiliaryInterval`、`record_auxiliary` 中，仅在 `not self._sync_parent`（单线程）时使用 `_parent_id` / `_thread_id` 标量快路径，当 `self._sync_parent` 为真时读写一律走 `self.parent`（`ContextVar`）与 `get_native_id()`，保证 `pp_size > 1` 下 `CpuProtocol` / `HostPipelineScopes` / 辅助线程的真实上下文隔离；
  3. **理顺 `DeviceCollectiveCuts` 公开契约并删死分支**：移除 `communications.py:93` 对私有 `scopes._site_info` 的访问（由 `NativeHostSamples.observe_all_reduce` 内部自行查缓存，并改用显式协议/可选方法分派而非借 `enter_ns is not None` 推断类型），同时删除 `communications.py:129-132` 失效的 `all_reduce` 快捷分支；
  4. **恢复单源契约**：
     - 在 [model.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/model.py#L203-L208) 拆分静态层判定 `ModelScopes.attention_layer_supported(layer)` 与调用参数判定 `ModelScopes.attention_call_supported(backend, kwargs)`，由 `model.py` 与 `timing.py`（保留 `id(layer)` 缓存）共享单源；
     - 在 `BatchTiming._snapshot_work()` 中恢复复用 `BatchTensors.members()`（或由 `BatchTensors` 提供单一来源的元组提取辅助函数），移除 `timing.py` 内对 SGLang `batch` 内部字段的重复解析；
  5. 重建镜像后复跑全部 CPU 隔离门禁（Engine + Ascend Probes Release/ASan+UBSan CTest、`clang-format`、`ruff check/format`、三容器 `tests/python`）并确认 `NativeHostSamples` 行为与开销无回退（无须重跑全量 910B3 冷启动，除非实测确认必要）。

---

## 4. Suggestions（非阻塞优化建议）

1. **修正 `AscendThreadActivity` 对 `prologue-clock` 线程的实际过滤**（[src/python/prologue/integrations/platforms/ascend/runtime/profiling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L54-L86)、[L254-L266](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L254-L266) 及 [S04-report.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/sprints/S04-observation-overhead-report.md#L76)）：
   - 经 `prologue-sglang:ubuntu22.04`（Python 3.11.15）实测，`threading.Thread(name="prologue-clock")` 不会改写 `/proc/self/task/<tid>/comm`（内核仍为 `"python3"`），因此 `observer_threads` 中的 `"prologue-clock"` 实际永不命中（`"NPUProfiler"` 有效）。建议由 `AscendHostProfile.start()` 将 `exclude={self.checkpoints.thread.native_id}` 传给 `self.activity.start(...)` 并从 `observer_threads` 移除无效的 `"prologue-clock"`，同时更正 `S04-report.md:76` 的相应表述。
2. **清理零生产调用方的 `RuntimeSample::enter()`**（[src/probes/ascend/runtime_timing.hpp](file:///home/prologue/src/probes/ascend/runtime_timing.hpp#L15)、[src/probes/ascend/runtime_timing.cpp](file:///home/prologue/src/probes/ascend/runtime_timing.cpp#L227-L229)）：
   - `DriverCall` 与 `RuntimeCall` 合并 `begin_ = before_` 后，`RuntimeSample::enter()` 在 `src/` 下已无任何调用方（仅剩 `tests/probes/runtime_timing_test.cpp:72,116`）。若无再次拆分需求，可整块移除保持接口极简。
3. **补充 `TimingOpMarkStore` 并发单元测试**：
   - `runtime_timing.cpp` 拥有覆盖 `membarrier` 与退化路径的 ASan/UBSan 并发测试，而 `dumper.patch` 内 `TimingOpMarkStore` 尚无对应测试；若方便抽取核心无锁逻辑或加轻量独立测试到 `tests/probes/`，可防未来回归。
4. **同步 `status.md` 快照行（`coordinator` 维护项）**（[docs/windows/2026-12-02_physics_modeling_and_modernization/status.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/status.md#L38)）：
   - 第 38 行仍滞后写着 `MANUAL_ONLY` 与 `33 files changed, +1535 / -451`（实际已于第 13 行切换为 `AUTO_LOCAL_COMMIT_ON_PASS` 且工作区为 `35 files changed, +1586 / -469`），供 `coordinator` 刷新面板时一并对齐。

---

## 5. 验证复核与双审仲裁摘要（Verification & Dual-Review Arbitration Summary）

### 5.1 独立验证复核汇总

两位独立审查者均在 `--runtime runc --network none` + 源码只读挂载 `/repo:ro` 下独立重跑了全部离线门禁并抽检了 S04 910B3 实证产物，全部通过且与报告一致：
- **C++ 构建与测试**：Engine + Probes Release（`5/5`）与 ASan+UBSan（`5/5`）、Ascend Probes w/ CANN 9.0.0 headers Release（`2/2`）与 ASan+UBSan（`2/2`）全绿，0 编译告警；8 个改动 C++ 文件 `clang-format --dry-run --Werror` 0 违规；
- **Python 门禁与源码洁净**：`ruff check` / `ruff format --check` 0 违规；`src/` 下 `0` 测试文件；`prologue-modeling`（Py3.12 + Release `prologue`）、`prologue-sglang`（Py3.11 + PyTorch）、`prologue-control`（Py3.11）三容器 `tests/python` 均 `58/58 OK`；
- **镜像与受保护数据抽检**：`prologue-sglang`（`fd5981e54b7c`，65/65 `.py`）与 `prologue-control`（`698bec507726`，36/36 `.py`）及 3 个 `.so` 与工作树/报告逐字节一致；历史 `store/`、`store-s02-clean/`、`store-s03-clean/` 完好；`s04-ablation-after`、`s04-cold-clean` 与 `store-s04-clean` 实证指标（`+7.89%` raw、`lost=0`、`unpaired=0`、`1,034/1,034` host bursts、`724/724` `actions_matched`、`0` 外推、封印先于参考、`0.03%–3.67%` 精度）核实无误；
- **仲裁者直接核验**：已逐行对照实时源码核实全部 2 项 `Must Fix` 与 4 项 `Suggestions`，并在 `prologue-sglang:ubuntu22.04` 容器中独立复现 `threading.Thread(name="prologue-clock")` 的 `/proc/self/task/<tid>/comm == "python3"` 实测结果。

### 5.2 双审分歧仲裁记录（Draft A vs Draft B）

| 议题 | Draft A | Draft B | 仲裁裁决与源码依据 |
| :--- | :--- | :--- | :--- |
| **`dumper.patch` ARM64 内存序与同步缺陷** | MF-1 | MF-1 | **共同保留为 MF-1**，合入双方精确细节（退出改 RAII `memory_order_release`、`Stop`/`UnInit`/`Start` 失败改 `seq_cst`、`getpid()` 防 `fork()` 失效、检查 `SYS_membarrier` 返回值并配 `acquire`/`seq_cst` 轮询）。 |
| **`timing.py` 9× 样板复制与 `attention_supported` 复制** | MF-2 | MF-2 | **共同保留为 MF-2**（触发 §4.0 第三层反向硬阻塞与第二层单源契约）。 |
| **`_sync_parent` / `self.parent`（`ContextVar`）修复方向** | 改用只读 `_ParentView` 读 `self._parent_id` 并删除 `ContextVar` | 保留 `self._sync_parent` 并在单一辅助方法中统一读写口径（多上下文走 `ContextVar` + `get_native_id()`） | **采纳 Draft B 方向**：`CpuProtocol` 含线程锁且从 `self.scope.get()` 读取上下文作用域，若用 `_ParentView` 直接返回共享标量 `self._parent_id`，在 `pp_size > 1` 下其他线程会错误继承主调度线程的活动作用域。收敛到单一 `_timed_call` 后，按 `self._sync_parent` 切换仅 3 行且零热路径损耗。 |
| **`communications.py` 跨层调用私有 `scopes._site_info` 与第 130 行死分支** | 纳入 MF-2 | 未提及 | **核实为真，纳入 MF-2**：`communications.py:90-105` 借 `enter_ns is not None` 隐式访问私有 `_site_info`，第 130–131 行被第 259 行 `invoke_all_reduce` 路由架空，随 MF-2 一并清理约 10 行即可理顺中层契约。 |
| **`BatchTiming._snapshot_work` 复制 `BatchTensors.members()`** | 纳入 MF-2 | Suggestion #2 | **核实并纳入 MF-2**：`git diff` 证实 S04 将原本 6 行复用 `BatchTensors.members()` 改写为 19 行重复解析 SGLang `batch` 字段（仅 3×/step 冷钩子），在即将进入 Phase 11 混合/分块批次前应随 `timing.py` 改造一并恢复单源。 |
| **`prologue-clock` 线程 `comm` 过滤无效** | Suggestion #1 | 误判有效 | **实测采纳 Draft A（Suggestion #1）**：容器实测 Python 3.11 线程 `comm` 为 `"python3"` 而非 `"prologue-clock"`。 |
| **`RuntimeSample::enter()` 零生产调用方** | Suggestion #2 | Suggestion #1 | **共同保留为 Suggestion #2**。 |
| **`TimingOpMarkStore` C++ 并发测试** | 未提及 | Suggestion #3 | **保留为 Suggestion #3**。 |
| **`local_runners.py:799` 提 `barrier` 出循环与 `GcIsolation` 扩至 `export()`** | 未提及 | Suggestion #4 | **驳回**：每批次规格仅建一次 `partial` 无实际开销，且 `export()` 放于 `GcIsolation` 之外反倒避免大 JSON 物化期间禁 GC。 |
| **`status.md:38` 滞后快照数字** | Suggestion #3 | 未提及 | **保留为 Suggestion #4（交 `coordinator` 顺手同步）**。 |
