# Phase 3 Round 1 最终审查报告（Step 7 定稿）

**审查基线**：仓库 `/home/prologue`，分支 `physics-modeling-and-modernization`，`HEAD = 875f400`（`git diff --numstat 875f400` 计 73 个已跟踪文件 `+2,511 / -2,892` 行，含 `phase3/plan.md`；另新增 9 个未追踪实现文件共 2,932 行，实现与计划合计 82 条路径，不含本审查报告）  
**权威依据**：[AGENTS.md](file:///home/prologue/AGENTS.md)、[outline.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/outline.md)、[swarm-workflow.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/swarm-workflow.md)（§4.1–§4.2）、[phase-3-graph-probes-platform-closure.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phases/phase-3-graph-probes-platform-closure.md)、定稿 [phase3/plan.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase3/plan.md) 及四份项目技能文档。

---

## 1. 总体结论（Overall Verdict）

**结论：`REDO`**

Round 1 已在多个关键维度建立扎实基础：
- `src/engine/core/graph/` 完成 Zero-JSON 领域拆分（7 个领域头直接与传递 `#include <nlohmann/json.hpp>` 均为 0，唯一 JSON 边固定在 [graph_io.hpp](file:///home/prologue/src/engine/core/graph/graph_io.hpp) / [graph_io.cpp](file:///home/prologue/src/engine/core/graph/graph_io.cpp)），[work_features.cpp](file:///home/prologue/src/engine/core/performance/work_features.cpp) 精准切断 `WorkKind::Host` 对设备 KV 读特征轴的盲目继承，外部 Phase 4 调用点仅作最小机械适配，Release 与 ASan/UBSan 构建全绿零告警；
- [runtime_timing.cpp](file:///home/prologue/src/probes/ascend/runtime_timing.cpp) 的同一代际无锁 `session_epoch` + `seq_cst` Dekker 协议、[thread_activity.cpp](file:///home/prologue/src/probes/ascend/thread_activity.cpp) 的 `poll()` 修复与 C-ABI 边界守卫、[gloo_timing.cpp](file:///home/prologue/src/probes/pytorch/gloo_timing.cpp) 硬化与 GCC 11.4 零告警编译及 TSan/ASan 验证表现可靠；
- [clock.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/clock.py) 分段仿射 `HostClockCalibration`、双模轻量性能采集（`--performance-timing` + 独立 NPU-only `Level0` 读回，真机同镜像长流 E2E 仅 +7.24%、较全量降 85.33%、落盘降 87.45%、0 JSONL）以及单 dequeue 发射 burst 端到端真机 exact 配对（两 rank 各 514/514）数据扎实。

但经双轮独立源码与实测核验，确认存在 **4 项阻塞级缺陷（Must Fix）**，必须修复并完成回归后方可封版：
1. **MF-1（第一支柱 RC-1 核心缺口）**：[coarsen.cpp](file:///home/prologue/src/engine/core/graph/coarsen.cpp) 当前仅对同根单 dequeue 发射段生效（Layer 2 共 113 条、Layer 3 每 rank 514 条，均仅含单个原生 span），**Pass 1 控制根粗化（0 条）、Pass 2 跨 dequeue 粗化（0 条）与规则 8 联合无环/切图回缩均未落地**，7 组真实拓扑 Host 压缩比停留在 `0.9958×–0.9995×`；
2. **MF-2（Closure B 内部断链必然崩溃）**：[sampling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py) 仍导入已被删除的 `AscendRuntimeTiming`，调用 `TensorCopySamples.sample()` 必然抛出 `ImportError`；
3. **MF-3（ARM64 弱序发布竞争与冷启动生命周期丢失）**：[native_calls.cpp](file:///home/prologue/src/probes/ascend/native_calls.cpp) 对 `runtime_directory` 与 `observation` 均以 `memory_order_relaxed` 发布/读取，存在跨线程数据竞争与结构模式读到旧空目录的窗口，且冷启动调用 `prologue_set_runtime_enabled` 前的 `halSqCqAllocate` 会被静默跳过；
4. **MF-4（第二支柱 Closure B 核心解码边界未收口）**：[trace_store.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py) 的 `Interval.record` 与 [trace.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/trace.py) 的 `DeviceTask.record` 仍将裸 SDK/驱动 wire 字典透传进 `QueueSlots`、`AscendTrace`、`CommandPositions`、`StreamCommands`、`ObservedSpans` 与 `QueueDependencies` 核心归属计算，未达成定稿计划要求的单边界类型化收口。

---

## 2. Must Fix（阻塞项，共 4 项）

### MF-1：Host 异步发射粗化缺失 Pass 1 控制根粗化、Pass 2 跨 dequeue 粗化与规则 8 联合无环/切图回缩

- **精确文件与行号**：
  - [coarsen.cpp:L88-L98](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L88-L98)、[coarsen.cpp:L115-L124](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L115-L124)、[coarsen.cpp:L166-L179](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L166-L179)、[coarsen.cpp:L229-L243](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L229-L243)、[coarsen.cpp:L301-L307](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L301-L307)
  - [source.py:L134-L145](file:///home/prologue/src/python/prologue/verification/core/source.py#L134-L145)、[source.py:L269-L285](file:///home/prologue/src/python/prologue/verification/core/source.py#L269-L285)
  - [tests.cpp:L89-L136](file:///home/prologue/src/engine/core/graph/tests.cpp#L89-L136)
- **真实触发路径与实测证据**：
  1. **当前已交付范围（精确口径）**：Round 1 已实现**单 dequeue 内共享同一上游根**的 `thread/submission` 发射折叠——Layer 2 七拓扑共产生 **113 条**此类发射 burst（PP3 三 rank 各 3 条、MoE 98 条、TP2 3 条、PD prefill 1 条、PD decode 2 条；均带头端 `Submission` 与尾端跨资源 `Order` 边，且每条仅含 1 个原生 span，例如 [tp2-f1-graph.json](file:///home/prologue/data/physics-probing/phase3/layer2/qualified/tp2-f1-graph.json) `scope=73` `work[5353]` 将 span `791` 内同根 `268` 的旧 `6417..6420` 折叠为 `6417 -> 12556 Submission` + `6418 -> 12556 Order`）；Layer 3 同镜像长流两 rank 各完成 **514 条**同类单 span 发射 burst 的 exact 路径真机配对（如 rank 0 [0-graph.json](file:///home/prologue/data/physics-probing/phase3/layer3/extended/production/work/0-graph.json) `work[757939]` 的 `817819 -> 2157097 Submission` + `817820 -> 2157097 Order`，详见 [host-qualification-summary.json](file:///home/prologue/data/physics-probing/phase3/layer3/extended/host-qualification-summary.json)）。
  2. **Pass 1（`thread/control` 控制根粗化）仍为 0 条**：[coarsen.cpp:L168](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L168) 对 Pass 1 与 Pass 2 一刀切要求 `!links[start].submissions_in.empty()`。在全部 7 组真实拓扑中，`thread/control` 为提交链根节点（如 [tp2-f1-baseline.json](file:///home/prologue/data/physics-probing/phase3/layer2/qualified/tp2-f1-baseline.json) 与 [tp2-f1-templates.json](file:///home/prologue/data/physics-probing/phase3/layer2/qualified/tp2-f1-templates.json) `scope=69` 中 `ev 212..217 -> (6341,6342)..(6356,6357)` 的入向 `submissions_in` 均为空），导致 Pass 1 折叠 0 条控制发射 burst，下游相邻 `thread/submission` dequeue 的 `submissions_in` 因而仍指向互不相同的控制事件（`{212} != {213} != ...`），Pass 2 跨 dequeue 合并随之在 `L173` 全部中断（Layer 2 与 Layer 3 `multi_span` burst 均为 **0**，7 拓扑 Host 压缩比停留在 `0.9958×–0.9995×`，详见 [topology-results.json](file:///home/prologue/data/physics-probing/phase3/layer2/qualified/topology-results.json)）。
  3. **Pass 2（`thread/submission` 跨 dequeue 粗化）存在第二道阻断与两阶段尾边约束**：即便 Pass 1 放行并将 `212..217` 归并至根 `{212}`，[coarsen.cpp:L95-L97](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L95-L97) 对 `submissions_out.empty() && !submissions_in.empty()` 无条件置 `cut = true`，会把每个 dequeue 入口事件（如 `6344`/`6347`/`6350`/`6353`，`in_sub=[212], out_sub=[]`）标为硬切点而阻断跨 dequeue 合并。同时，若 Pass 1 保留尾端边 `217 -> 6356 Order` 与 `217 -> 6357 Order`（跨资源 `Order` 在 [coarsen.cpp:L88-L89](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L88-L89) 形成切点），Pass 2 须在 `6356` 前正确截断（最后一次 dequeue 的发射点为 `6357`），且 [source.py:L139-L141](file:///home/prologue/src/python/prologue/verification/core/source.py#L139-L141) 当前用未重映射的 `target` 检查尾端 `Order`，两阶段目标规则须严格一致。
  4. **关于 `late-wait` 跨 invocation 反例的精确边界**：独立核验 [late-wait.jsonl](file:///home/prologue/data/physics-probing/phase3/layer2/late-wait.jsonl)、[tests.cpp:L104-L136](file:///home/prologue/src/engine/core/graph/tests.cpp#L104-L136) 与 [timeline.cpp:L13-L37,L205-L237,L326-L344](file:///home/prologue/src/engine/core/serving/execution/timeline.cpp#L13-L37) 确认，对任意两个合法 `Timeline::insert` 调用，若图外存在未与 `thread/control` 串行的独立线程（如 `thread/waiter`）在 `3 ns` 插入 `StreamWait`，直接改接头端确实会把等待完成时刻从 `28 ns` 变为 `53 ns`（`Order` 仅推迟服务启动、不能撤销已进入 `queued_` 的队列成员）。但全 7 组真实拓扑线程资源核查显示：7 拓扑均仅含 1 个 `control` 线程与 1–2 个 `submission` 线程（无外部独立 waiter 线程），其中 6 组拓扑的 `StreamWait` 100% 位于串行 `control` 自身，`moe-0` 仅有 3 处 `submission` 线程（`thread/193`）上的跨线程 wait（[moe-0-baseline.json](file:///home/prologue/data/physics-probing/phase3/layer2/qualified/moe-0-baseline.json) event `12475`、`22839`、`31916`，均观察 `stream/84`）。因此不应靠一刀切封杀 `submissions_in.empty()` 放弃控制根粗化，而应保留 `late-wait` 语义断言，并将控制根聚合资格建立在**可证明的资源/action 归属与最终目标流可见性**上。
  5. **缺失规则 8 联合无环与 `ActionExtraction` 切图回缩**：[coarsen.cpp:L301-L307](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L301-L307) 未在尾端 `Order` 合入后对候选边界执行联合无环与 [entries.cpp:L161-L181](file:///home/prologue/src/engine/core/templates/entries.cpp#L161-L181) 跨 action `Order` 校验及截断回缩（当前依赖外层 `graph.validate()` 事后抛异常）。另需注意：[coarsen.cpp:L115-L124,L178](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L115-L124) 以半开区间 `[head, tail)` 声明已合并工作，当前未发生 `tail` 重复入组，但在 Round 2 引入规则 8 提前截断后，须确保已作为前一个发射 burst 尾端的 `tail` 不会再次成为下一个发射 burst 的 `head`，同时保持 `tail` 之后的纯 Host work 在扫描中可达。
- **影响范围**：Phase 3 第一核心支柱（RC-1 两级 Host 异步发射粗化）未完成目标交付；Layer 2 跨 dequeue 空闲间隙剔除（`samples.py:L39` 当前仅以同源前缀替身跑 `submission=False`）与 Layer 3 真实跨 dequeue burst 对齐尚未获实证检验。
- **归属生产者**：[coarsen.cpp](file:///home/prologue/src/engine/core/graph/coarsen.cpp)（同步对齐 [source.py](file:///home/prologue/src/python/prologue/verification/core/source.py) 与 [tests.cpp](file:///home/prologue/src/engine/core/graph/tests.cpp)）。
- **最小修复边界**：
  1. 在 [coarsen.cpp](file:///home/prologue/src/engine/core/graph/coarsen.cpp) 落地定稿 `plan.md` §2.1 完整两阶段语义：
     - **Pass 1（`thread/control`）**：将控制根折叠资格建立在明确的资源/action 归属契约上——若图中存在未与该控制线程串行的非 `submission` 独立线程资源（如 `tests.cpp` `late-wait` 的 `thread/waiter`），保留独立提交根以守住跨 invocation wait 语义；若图内存在跨线程 `StreamWait`（如 `tests.cpp` `cross_thread_wait` 或 `moe-0` `thread/193` 在 `12475`/`22839`/`31916` 对 `stream/84` 的 wait），沿最终 `Submission` 链追至目标流并在可区分入队边界切分；对满足可证明归属且无硬切点的连续 `[u_first_sub, u_last_sub]` 发射段正常执行 Pass 1 折叠与源见证尾端 `Order`。
     - **Pass 2（`thread/submission`）**：要求 `submissions_in` 非空且全组一致（共享 Pass 1 归并后的同一上游根），修正 `L96` 使仅具相同 `submissions_in` 且 `submissions_out` 为空的内部 dequeue 入口事件不被误标为硬切点，同时严格遵守 Pass 1 尾端跨资源 `Order` 落点（如 TP2 `6356`）切分边界。
     - **规则 8 联合回缩与扫描推进**：在应用候选 burst 前后核验联合无环性与 `ActionExtraction` 切图合法性（不合法则在该边界截断回缩）；保证截断后的 `tail` 不被二次用作发射 burst 的 `head`，且 `tail` 之后的纯 Host 片段仍可被 `add_pure` 访问。
  2. 在 [source.py:L134-L145,L269-L285](file:///home/prologue/src/python/prologue/verification/core/source.py#L134-L145) 同步对齐两阶段验证规则：允许 Pass 1 控制发射 burst 的 `roots(start)` 为空、Pass 2 内部同根 `dequeue.begin` 无 `outgoing`，并与 `coarsen.cpp` 明确一致的尾端 `Order` 目标端点规则。
  3. 回归验证补强：
     - [tests.cpp](file:///home/prologue/src/engine/core/graph/tests.cpp)：**保留** `wait_observes_the_previous_invocation`（`28 ns`/`53 ns`）、`cross_thread_wait`、`release_envelope` 与 `elided_wait` 断言，新增两级 `control -> submission -> stream` 跨 dequeue 折叠、跨线程 `submission` wait（对标 `moe-0` `stream/84`）及规则 8 尾边防环/切图回缩单测；
     - Layer 2 回归：在 [action_timelines.cpp:L54-L70](file:///home/prologue/data/physics-probing/phase3/layer2/action_timelines.cpp#L54-L70) 中补全候选图 `actions`/`snapshots`/`accepted` 集合数量完整性校验（不仅遍历基线），分口径如实报告 action 级全通过与整图 6/7 通过（单列基线即存在的 `pd-1-decode` `(lane=2, order=3401)` 非零服务动态等待环）；在 [samples.py](file:///home/prologue/data/physics-probing/phase3/layer2/samples.py) 针对跨 dequeue burst 实测 `submission=True` 空闲间隙剔除与缺样本计数；
     - Layer 3 离线复核：直接复用已有 910B Run 2 / Run 4 原始落盘数据重跑离线投影、`SourceEvidence` / `StreamEffects` / `NativeEffectEvidence` 与 `HostCostSamples` 跨 dequeue `work_bursts` 真机对齐（无需重复占用 910B 重采原始数据）。

---

### MF-2：`TensorCopySamples.sample()` 导入已被删除的 `AscendRuntimeTiming` 导致必然 `ImportError`

- **精确文件与行号**：
  - [sampling.py:L311](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py#L311)、[sampling.py:L332-L353](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py#L332-L353)
  - 对应改动文件：[profiling.py:L155-L180](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L155-L180)（重构时删除了 `AscendRuntimeTiming` 并替换为 `NativeBridge`）
- **真实触发路径与实测反例**：
  - 在 `prologue-cohesion-sglang:ubuntu22.04` 隔离容器内实测复现：`from prologue.integrations.platforms.ascend.runtime.profiling import AscendRuntimeTiming` 直接抛出 `ImportError`；且 `L336` `timing.start()` 与 `L353` `timing.finish(path, os.devnull)` 亦不匹配 `NativeBridge.timing_start()` / `NativeBridge.timing_stop(bytes, bytes)`。
- **影响范围**：彻底打断 Ascend 平台 `aclrtMemcpy` 隔离拷贝采样入口（Closure B 内部跨文件接口断链）。
- **归属生产者**：[sampling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py)（与 [profiling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py) 对齐）。
- **最小修复边界**：在 [sampling.py:L311-L354](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py#L311-L354) 改用 `NativeBridge`（校验 `timing_start() == 0` 与 `timing_stop(os.fsencode(path), os.fsencode(os.devnull)) == 0`，非零抛 `RuntimeError`），并补充导入与启停契约单测。

---

### MF-3：`native_calls.cpp` 存在 ARM64 弱序发布竞争（`runtime_directory` + `observation`）与冷启动 `halSqCqAllocate` 生命周期丢失

- **精确文件与行号**：
  - [native_calls.cpp:L42](file:///home/prologue/src/probes/ascend/native_calls.cpp#L42)、[native_calls.cpp:L205-L220](file:///home/prologue/src/probes/ascend/native_calls.cpp#L205-L220)、[native_calls.cpp:L249-L291](file:///home/prologue/src/probes/ascend/native_calls.cpp#L249-L291)、[native_calls.cpp:L293-L318](file:///home/prologue/src/probes/ascend/native_calls.cpp#L293-L318)、[native_calls.cpp:L427-L446](file:///home/prologue/src/probes/ascend/native_calls.cpp#L427-L446)
  - 受影响的真实上游初始化窗口：[scheduler_samples.py:L436-L451](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/scheduler_samples.py#L436-L451)、[probes/__init__.py:L18-L23](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/probes/__init__.py#L18-L23)、[native_session.py:L279-L287](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/native_session.py#L279-L287)
- **真实触发路径与实测证据**：
  1. **ARM64 弱序双重发布竞争**：`prologue_set_runtime_enabled`（`L435-L440`）先将新构造的堆字符串 `.c_str()` 以 `memory_order_relaxed` 写入 `runtime_directory`，再以 `memory_order_relaxed` 写入 `observation = Structure`；热路径（`L207/215`、`L283/253`、`L298`）先以 `relaxed` 读 `observation`，再以 `relaxed` 读 `runtime_directory` 并立即解引用字符串（`L111`）。仅给 `runtime_directory` 加 `release`/`acquire` 只能保护已读到的指针内容，**无法保证读到新 `Observation::Structure` 的线程一定能看见对应的新目录指针**（仍可能读到旧 `nullptr` 静默丢记录）；两者必须建立完整 happens-before 链或以单一不可变状态指针原子发布。
  2. **冷启动 `halSqCqAllocate` 生命周期静默丢失**：`runtime_directory` 初始为 `nullptr`（`L42`），仅在首次显式调用 `prologue_set_runtime_enabled` 时才读取 `PROLOGUE_NATIVE_RUNTIME_DIR`。在 [scheduler_samples.py:L444-L451](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/scheduler_samples.py#L444-L451)（先设环境变量、紧接 `activate_device()` 触发默认流 `halSqCqAllocate`，至 `L451` 才首次调 `prologue_set_runtime_enabled(0)`）以及 [probes/__init__.py:L18-L23](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/probes/__init__.py#L18-L23) 路径下，初始化期 `halSqCqAllocate` 发生在 `runtime_directory == nullptr` 窗口内而被跳过，后续 [trace_store.py:L229](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py#L229)（`driver_submissions` 查 `queues[key]`）将因缺少 SQ 分配记录失败。
- **影响范围**：910B（ARM64）并发观测内存安全、结构窗口开启瞬间的记录完整性，以及早于 `AscendMarkers.__init__` 建流路径的物理 SQ 归属完整性。
- **归属生产者**：[native_calls.cpp](file:///home/prologue/src/probes/ascend/native_calls.cpp)（如需在进程入口显式发布，须严格限定在最小边界内且不破坏局部探针冷启动语义）。
- **最小修复边界**：
  1. 在 [native_calls.cpp](file:///home/prologue/src/probes/ascend/native_calls.cpp) 建立完整的发布同步：确保 `runtime_directory`（`release`/`acquire`）先于 `observation`（`release`/`acquire`）发布与观察（或合并为单一原子发布的不可变状态指针），彻底消除字符串字节竞争与 `Structure` 看见旧空目录的窗口。
  2. 解决 `Observation::Off` 冷启动 `lifecycle == true` 路径的目录可见性（例如抽取 `resolve_lifecycle_directory()`：在未显式禁用前允许 `DriverCall(name, /*lifecycle=*/true)` 感知晚设的 `PROLOGUE_NATIVE_RUNTIME_DIR`，而在轻量模式显式 `prologue_set_runtime_enabled(0)` 且环境变量为空后短路后续生命周期调用，保持全部非生命周期热路径零 `std::getenv`、零锁、单原子快路径且轻量模式 0 JSONL）。
  3. 补充确定性回归用例，实证 `halSqCqAllocate`（冷启动 `Off` 窗口）→ `prologue_set_runtime_enabled(1)` → `halSqTaskSend` 的 `Allocate -> Send` 完整对账落盘，并复跑 GCC 11.4 编译与 TSan/ASan 验证。

---

### MF-4：Closure B 轨迹解码边界与核心分析层仍透传裸 SDK/驱动 wire 字典

- **精确文件与行号**：
  - 解码边界：[trace_store.py:L104-L118](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py#L104-L118)、[trace_store.py:L326-L448](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py#L326-L448)、[trace_store.py:L450-L540](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py#L450-L540)
  - 核心分析消费者：[analysis/trace.py:L179-L235](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/trace.py#L179-L235)、[analysis/commands.py:L68-L281](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/commands.py#L68-L281)、[analysis/spans.py:L342-L627](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/spans.py#L342-L627)、[analysis/queue_dependencies.py:L44-L251](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py#L44-L251)
- **真实触发路径与源码证据**：
  - `git diff 875f400` 显示 [analysis/trace.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/trace.py)（仅 ±15 行）与 [analysis/commands.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/commands.py)（仅 ±18 行）几乎停留在原裸字典实现：`Interval.record` 与 `DeviceTask.record` 继续携带原始 `dict[str, Any]`，导致 `record["args"]["connection_id"]`、`record["args"]["Physic Stream Id"]`、`record["args"]["Task Type"]`、`record["args"]["correlation_id"]`、`record["args"]["id"]` 以及驱动调用的 `record["api"]`/`record["tasks"]`/`record["stream"]`/`record["stream_status"]`/`record["bytes"]`/`record["direction"]` 跨越解码边界散布于 `QueueSlots`、`AscendTrace`、`CommandPositions`、`StreamCommands`、`ObservedSpans` 与 `QueueDependencies` 的核心提交、拷贝和等待归属计算中。
  - 这直接未达成 [AGENTS.md](file:///home/prologue/AGENTS.md) §1（单边界类型化）、[python-dev/SKILL.md](file:///home/prologue/.agents/skills/python-dev/SKILL.md) §2 与定稿 [phase3/plan.md:L308,L312-L316](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase3/plan.md#L308) 明确的 Closure B 第二支柱收口标准（Phase 3 封版后，后续 Phase 4–6 不再回头重构 `integrations/platforms/ascend/`）。
- **影响范围**：Closure B 核心 Python 轨迹分析流水线的边界清晰度、类型安全与长期可维护性。
- **归属生产者**：[trace_store.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py)（单一解码边界）及其核心消费者 `analysis/{trace,commands,spans,queue_dependencies}.py`（同步保持 `reference/{recording,verification}.py` 兼容）。
- **最小修复边界**：
  1. 在 [trace_store.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py) 解码边界一次性将 SDK 任务（stream/batch/task/subtask/task_type/connection_id/name/ts）、SDK API 调用（connection_id/api_id）、队列记录（correlation_id/name）及原生驱动/运行时调用（api/result/stream/stream_status/tasks/bytes/direction/source/destination/event/service/raw_ns）解码为不可变强类型字段或轻量 `@dataclass(frozen=True, slots=True)`；
  2. 将 `QueueSlots`、`AscendTrace`、`CommandPositions`、`StreamCommands`、`ObservedSpans` 与 `QueueDependencies` 的上述核心归属路径迁离裸 wire 键访问，复用既有独立原始证据核验（`SourceEvidence` / `NativeEffectEvidence`）在全部 7 组拓扑产物上确认投影与核验结果完全一致；
  3. 其余非关键公开方法类型注解与 `reference/verification.py` 样板精简保留为非阻塞项 S-1，避免无谓扩散改动面。

---

## 3. Suggestions（非阻塞建议，共 5 项）

1. **S-1：补齐其余 Closure B 公开签名类型注解并精简 `reference/verification.py` 样板**
   - [reference/verification.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py) 虽已用组合替代 3 层继承，但当前 1,080 行较被删 3 文件总和（986 行）净增 94 行，主要因逐方法重复书写 `recording = self.recording` 与样板未去重；另 [backend.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/backend.py)、[analysis/commands.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/commands.py)（`ScopedTasks`）、[analysis/call_ports.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/call_ports.py)、[host/collectives.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/host/collectives.py)、[host/services.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/host/services.py)、[reference/recording.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/recording.py) 与 [runtimes/pytorch/capture.py](file:///home/prologue/src/python/prologue/integrations/runtimes/pytorch/capture.py) 仍有公开签名缺类型注解及非必需 `from __future__ import annotations`。建议顺手收敛，不阻塞本轮合入。
2. **S-2：后续可为 `DataDumper::Report` 入环失败补充可观测计数（原 GPT B1 降级）**
   - 核验确认 [dumper.patch:L57-L61](file:///home/prologue/src/probes/ascend/profiler/dumper.patch#L57-L61) 与固定版 SDK [ring_buffer.h:L64-L92](file:///home/prologue/build/phase3/sdk/torch_npu/csrc/toolkit/profiler/common/ring_buffer.h#L64-L92) 共用 `Push` 成功门槛：若极端高并发下 ring 满或 CAS 达 1024 次上限返回 `false`，同一 `OP_MARK` 会同时从 SDK 与 recorder 消失，若整组 correlation 共同丢失则 [profiling.py:L350-L384](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L350-L384) 仍会输出 `unpaired=0`（不过下游 `AscendHostAlignment.cuts` 会通过 `queue_sequence` 序列校验拦截作用域内丢命令）。鉴于该行为系 `HEAD 875f400` 原有补丁协议、定稿 `plan.md:L291` 明确保持 `dumper.patch` C-ABI 稳定，且 910B 实测 427 万条 mark 未出现异常（`queue_marks == 4 × commands` 且 514/514 批次全匹配），不值得在 Round 2 修改上游 C++ 补丁、新增弱符号并重编 `libnpu_profiler.so` 与重采真机；留待未来升级 `dumper.patch` 时顺手记录 `Push` 失败计数并随 `timing_stop` 回传即可。
3. **S-3：探针与 FFI 小幅打磨**
   - [profiling.py:L438-L452](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L438-L452) `AscendMarkers.sample_clock` 每次 1–2 s checkpoint 均重新调用 `ctypes.CDLL("libascendcl.so")` 与 `ctypes.CDLL(None)`，可缓存句柄复用；
   - [runtime_timing.cpp:L130-L131,L268](file:///home/prologue/src/probes/ascend/runtime_timing.cpp#L130-L131) 对 `registration_failure` 建议改用 `memory_order_acq_rel`/`memory_order_acquire`，且 `open(2)`（`L250-L251` 及 [native_calls.cpp:L116](file:///home/prologue/src/probes/ascend/native_calls.cpp#L116)）可顺手补 `EINTR` 重试。
4. **S-4：沉淀 Closure B 纯 Python 单测到受控目录**
   - 当前 `ClockTests`、`ServiceTests`、`SDKQueueClock` 仅存于 gitignored 的 `data/physics-probing/phase3/layer1/`；后续结合 Phase 5/6 统一规划 Python 受控单测目录，避免时钟/对齐回归随临时目录丢失。
5. **S-5：Phase 4 交接清理备忘**
   - [work_features.cpp:L126-L143](file:///home/prologue/src/engine/core/performance/work_features.cpp#L126-L143) 的 2-slot 打包缓存、[types.hpp:L20](file:///home/prologue/src/engine/core/graph/types.hpp#L20) 未加 `: std::uint8_t` 的 `WorkKind` 及 [types.hpp:L124-L127](file:///home/prologue/src/engine/core/graph/types.hpp#L124-L127) 为兼容 `cpu_messages.cpp` 保留的 `nlohmann::json` 值参构造函数均系尊重外部编辑边界的合理权衡，留待 Phase 4 收口清理。

---

## 4. 验证复核（Verification Summary）

### 4.1 构建、静态检查与三层实测复核

| 验证项 | 复核方式与环境 | 复核结果 |
| :--- | :--- | :--- |
| **Zero-JSON 领域头传递门禁** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`-v /home/prologue:/repo:ro`）：对 7 个领域头执行 `g++ -std=c++23 -x c++ -E -H` | **PASS**：`dependency_order` / `state` / `types` / `observation` / `graph` / `coarsen` / `projection` 全部 0 命中；仅 `graph_io.hpp` 包含完整 `nlohmann/json.hpp`。 |
| **C++23 引擎 Release & Debug ASan/UBSan + CTest** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`--runtime runc --network none`）：独立构建两构型并运行 `ctest --output-on-failure` | **PASS**：两构型均 0 error、0 warning；`prologue_performance_tests` 与 `prologue_graph_tests` 2/2 通过（Release 0.01 s；ASan/UBSan 1.68 s）。 |
| **Native Probes GCC 11.4 编译** | `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4.0，`--runtime runc --network none`）：编译 `src/probes/ascend` 与 `src/probes/pytorch` | **PASS**：0 error、0 编译器 warning，产出 `libprologue_ascend_{observer,weights}.so` 与 `libprologue_gloo.so`（仅上游 `TorchConfig.cmake` 提示可选 Kineto 静态库缺失）。 |
| **无锁探针 TSan & ASan/UBSan** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`-DPROLOGUE_PROBE_TESTS_ONLY=ON`）：编跑 `runtime_timing_test` | **PASS**：TSan（0.80 s）0 data race、ASan/UBSan（1.30 s）0 leak / 0 UB（含 3 组可控屏障交错与 8 线程压测）。 |
| **Ruff Lint** | 宿主机 `ruff 0.15.20` 检查全部 Closure B Python 目录及改动外部文件 | **PASS**：`All checks passed!`（0 告警）。 |
| **Python 3.11 / 3.12 编译导入、`control` 隔离与单测** | `prologue-modeling`（3.12.3）、`prologue-cohesion-sglang`（3.11.15）、`prologue-cohesion-control`（3.11.15，`--runtime runc --network none`） | **PARTIAL（MF-2）**：29 模块双版本编译通过；`control` 无 `torch_npu` 隔离导入通过；`SDKQueueClock` 3/3 与纯核时钟/服务单测通过；**但实测复现 [sampling.py:L311](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py#L311) 导入 `AscendRuntimeTiming` 抛出 `ImportError`**。 |
| **Layer 2 7 拓扑回归与 24 组漂移产物** | 独立核验 `topology-results.json`、7 组 `*-graph.json`、`*-actions-active-time.jsonl`、`timeline-with-observed-signals.json`、`pd-stall-diagnosis.jsonl`、`sample-coverage.json`、`drift-results.json` 与 `late-wait.jsonl` | **FAIL（MF-1）**：(1) 24/24 漂移用例通过（线性误差 0 ns，非线性最大 834 ns vs 两点 7.5 ms），elided wait 7/7 通过，5 例归档 SDK 失败已证与基线一致；(2) action 级 replay 在零/非零合成服务下各匹配 `2,459/2,459` wait 快照与 `13,456/13,456` 命令（但脚本仅遍历基线未验候选集完整性）；整图口径 6/7 完成，`pd-1-decode` 非零服务下基线与新版共享同一动态等待环 `(lane=2, order=3401)`；(3) 113 条 burst 全部为单 span `thread/submission` 发射 burst（101 条有前缀且双消费者 0 ns 一致、12 条无前缀，且脚本以 `submission=False` 运行未实测跨 dequeue 空隙剔除）；**控制根粗化 0 条、跨 dequeue 粗化 0 条，Host 压缩比仅 `0.9958×–0.9995×`（MF-1）**。 |
| **Layer 3 真实 Ascend 910B 4 组实测产物** | 核查 `elf-verified.log`、`smoke/queue-mark-spans.jsonl`、`extended/{metrics,device-metrics,source-verification,host-qualification-summary}.json`、`host-long-final/{metrics,source-verification}.json` 与 `extended/production/work/{0,1}-graph.json` | **PARTIAL（受 MF-1 牵连 + 独立范围说明）**：(1) ELF 弱/强符号闭合与 96 条冒烟 mark 确认；同镜像 4 组长流（各 2,048 tokens）全部 `exit=0`，Lightweight E2E +7.24%（较 Structural -85.33%，落盘 -87.45%，0 JSONL，导出 253,077 kernel + 38,036 HCCL）；(2) Host-timing 64.3 s / 34 checkpoint / 4,274,616 条存活 mark（两 rank 各 `2,137,312` / `2,137,304`，恰为已配对命令数 `4×`，`unpaired=0` 证明存活端点 100% 配对，最大残差 90/120 ns）；(3) 长流两 rank 各完成 514/514 条单 span 发射 burst 的 exact 配对（已测 Host 区间 `1,600,844` / `1,599,598`，缺 30 / 32），**但受 MF-1 影响尚无控制根或跨 dequeue 发射 burst 获真机对齐检验**；(4) **独立于 MF-1 的范围说明**：长、短结构运行的单 rank `mapping=consistent`、`timing=compatible` 与通信/CPU 协议核验均完成，但 [extended/source-verification.json:L187-L203](file:///home/prologue/data/physics-probing/phase3/layer3/extended/source-verification.json#L187-L203) 与 [host-long-final/source-verification.json:L142-L158](file:///home/prologue/data/physics-probing/phase3/layer3/host-long-final/source-verification.json#L142-L158) 的联合 `native_case.status` 均为 `incomplete`，原因是默认 Run 2 结构采集未开启 `--resource-trace` 因而缺 `native resource history`（见 [observers.py:L224-L230](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/observers.py#L224-L230)），按默认 Run 2 口径如实记录，如需联合资源历史验证应以 `--resource-trace` 另行限定范围。 |

### 4.2 Step 7 独立核验吸收与驳回摘要

经对照源码、固定版 SDK 源码及 Layer 2/3 原始 JSON 产物逐条独立复核 Step 6 补充建议，最终处置如下：
- **完全吸收进 Must Fix / 证据与范围修正（8 项）**：
  - **C1（修正 MF-1 事实）**：独立解析 7 组 Layer 2 图与 Layer 3 两 rank 图证实共有 113 条（Layer 2）及 514×2 条（Layer 3）单 span `thread/submission` 发射 burst 且全部带跨资源尾端 `Order` 边并完成 exact 配对，修正初稿“0 条发射 burst / 从未发射尾端 Order / 误引 `fitted.json`”三处不精确表述，并将 MF-1 精准聚焦于缺失 Pass 1 控制根粗化、Pass 2 跨 dequeue 粗化与规则 8 联合回缩；
  - **C2（修正 MF-1 修复边界）**：核实 `late-wait` 跨 invocation wait 反例在 `Timeline::insert` 下的数学真实性、`moe-0` 三处 `submission` wait（`12475`/`22839`/`31916` 观察 `stream/84`）、TP2 两阶段 `217 -> 6356 Order` 截断与 `SourceEvidence` 尾边目标规则以及 `[head, tail)` 扫描推进语义，全部吸收进 MF-1；
  - **C3（补全 MF-1 Layer 2 回归口径）**：核实 `action_timelines.cpp` 仅遍历基线未验候选集完整性、`pd-1-decode` 整图基线动态环 `(lane=2, order=3401)` 与 `samples.py` `submission=False` 局限（101/113 有前缀、12 缺前缀），全部吸收进 MF-1 与 §4.1；
  - **C4（补强 MF-3 内存序与冷启动边界）**：核实仅升级 `runtime_directory` 仍留有 `observation` relaxed 读到 `Structure` 却见旧 `nullptr` 的 ARM64 窗口，吸收进 MF-3 并明确 `Allocate -> Send` 回归要求；
  - **B2（新增 MF-4）**：核实 `analysis/{trace,commands,spans,queue_dependencies}.py` 仍大面积穿透读取 `Interval.record`/`DeviceTask.record` 裸 SDK/驱动 wire 键且 `trace.py`/`commands.py` 仅改动 15/18 行，按 `outline.md` 第二支柱与 `plan.md` §3.3 要求收窄为边界类型化交付项（MF-4），不把样板与签名整理混入阻塞；
  - **N1（Layer 3 联合验证独立范围说明）**与 **N3（工作区精确文件与行数统计）**：核实后写入文首基线与 §4.1；
  - **N2（撤除原 S-2）**：核实固定版 SDK [_op_mark_bean.py:L18-L22,L35](file:///home/prologue/build/phase3/sdk/torch_npu/profiler/analysis/prof_bean/_op_mark_bean.py#L18-L22) 已在构造时用封闭 4 态 `_OpMarkCategoryEnum` 拒绝非法值，按 `AGENTS.md` 反冗余防御纪律撤除原 S-2 建议。
- **降级为非阻塞 Suggestion（1 项）**：
  - **B1（降级为 S-2）**：`DataDumper::Report` 与 recorder 共用 `RingBuffer::Push` 成功门槛经核实属实，但属 `HEAD 875f400` 既有补丁设计（`plan.md:L291` 要求保持 `dumper.patch` C-ABI 兼容），且 910B 427 万条 mark 实测未触发且下游有 `queue_sequence` 序列核验；依 `swarm-workflow.md` §4.2 降级为非阻塞 S-2，避免在 Round 2 为极端满环场景触发跨补丁 ABI 改动、镜像重编与真机重采。
