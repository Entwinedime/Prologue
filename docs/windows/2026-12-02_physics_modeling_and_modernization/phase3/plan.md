# Phase 3 执行计划：Graph 因果聚合、Native Probes 安全硬化与平台运行时全闭环现代化

> **文档状态**：Step 3 定稿（由 `p3-plan-merge-gemini` 对照全仓源码、GCC 11.4/13.3 工具链及容器镜像真值逐条独立核验 Step 2 建议，精选吸收并删除临时建议稿；可直接进入 Step 4 实施）
> **基线仓库**：`/home/prologue`，分支 `physics-modeling-and-modernization`，`HEAD = 875f400`（Phase 1 & Phase 2 已封版推送）
> **工作闭环**：**Closure B（56 文件 / 10,582 行，`git ls-files` 精确核对）** + 最小必要外部调用/构建适配
> - `src/engine/core/graph/`（11 文件 / 2,106 行）
> - `src/probes/`（13 文件 / 1,551 行）
> - `src/python/prologue/integrations/platforms/`（27 文件 / 5,985 行）
> - `src/python/prologue/integrations/runtimes/`（5 文件 / 940 行）
> **工具链真值（隔离容器实测核验）**：
> - `src/engine/`（`prologue-modeling:ubuntu24.04`）：**GCC 13.3.0** / CMake 3.28.3 / Python 3.12.3（纯 stdlib，支持完整 C++23 `std::expected` / `std::format`）
> - `src/probes/`（`prologue-cohesion-sglang:ubuntu22.04`，arm64 Ubuntu 22.04）：**GCC 11.4.0** / CMake 3.22.1 / Python 3.11.15（**无 `<format>`、无 `<expected>`**；arm64 `perf_event_mmap_page::data_head` 为 `__u64` 而非 `std::uint64_t`；`<acl/acl_rt.h>` 声明无 `noexcept`；镜像现装 `libnpu_profiler.so` 未打 `dumper.patch`，详见 §2.2.1 & §4.3.2）
> - 硬件环境：8 × Ascend 910B3（NPU 0–7），本地模型 `/models/{Qwen3-8B,Qwen3-32B,Llama-2-7b-hf,DeepSeek-R1-w8a8-q4km}`

---

## 1. Top-Down Big Picture 与根因诊断

### 1.1 系统定位与 Phase 3 战略目标

Phase 1 建立了全仓库 77,316 行静态基线与 910B/TP2 端到端预测基线；Phase 2 完成了 Closure A（`core/performance/` + `host/performance/` + `src/shared/`）物理机制代价建模与 C++23/Python 3.11 现代化。Phase 3 承接 Phase 2 的代价底座，直击当前系统的**三大上游架构瓶颈**，并以同等优先级完成 Closure B 的现代工程闭环：

1. **图表示与 Host 碎片化瓶颈**：逐发射切分使粗粒度图膨胀 70–82% 成为逐 kernel 细粒度 CPU 碎片，既拖累时间线仿真与模板库规模，又在拟合时破坏 Host/Device 双机制边界。
2. **原生探针安全隐患、热路径锁竞争与长窗漂移**：`src/probes/` 存在未处理的 POSIX/C-ABI 未定义行为与析构 `abort()` 风险、每次运行时调用抢占全局 `std::mutex`、`poll()` 超时逻辑错误，以及 `AscendHostProfile` 两点常偏移时钟校准在长窗必然失配；同时全量结构采集（`TorchDispatchMode` + `CPU+NPU Level1` + 逐 API JSONL）带来 >2× 延迟失真，缺乏后模板时代的轻量性能采集模式。
3. **平台/运行时与图领域代码债务**：`core/graph/` 5 个领域头文件全量耦合 `<nlohmann/json.hpp>`；`integrations/{platforms,runtimes}/` 32 个文件（6,945 行）充斥裸 `dict`、浅层拆分（如 8 行 `abi/`、98 行 `boundaries.py`、3 级单线继承 `reference/`）与大量内部兄弟互查防御代码。

Phase 3 交付后，系统将获得：**紧凑且因果等价的聚合粗粒度图**、**安全且热路径无锁的双模原生探针与长窗分段仿射时钟校准**、以及**零 JSON 领域头 + 强类型纯核/薄壳分离的 Closure B 代码库**，为 Phase 4 `src/engine/` 100% 闭环奠定稳固契约。

### 1.2 四大核心根因诊断（代码锚点与实证数据）

| 根因编号 | 现象与实测规模 | 精确代码锚点 | 深层架构根因 |
| :--- | :--- | :--- | :--- |
| **RC-1：Host 异步发射碎片化与特征污染** | 7 组真实多拓扑图（TP2 / PD / PP3 / MoE）中 Host interval 占全图 work 的 **70–82%**（如 `pd-1-decode` 70,675/84,519、`moe-0` 23,378/29,116）；Phase 2 实测 `RadixAttention` 的 `host_interval` 误携带 `batch.max_context_tokens` 等设备 KV 轴。 | `src/engine/core/graph/projection.cpp:136-243`；`src/engine/core/performance/work_features.cpp:104-119,132` | (1) `CoarseProjection` 按每次 `Enqueue/Dequeue/halSqTaskSend` 切出独立 `GraphEvent` 与 `WorkKind::Host`，未在两级异步发射链上做无同步 burst 折叠；(2) `WorkCoordinates::index` 仅区分 `Collective` vs 非 `Collective`，导致 `WorkKind::Host` 盲目继承所在 scope 的 `kv_accesses` 设备注意力量纲。 |
| **RC-2：`core/graph/` 领域头与 JSON 强耦合** | 5/6 头文件全部 `#include <nlohmann/json.hpp>`，内嵌 `::read()`/`::document()`/`::write()`；`PackedRows::slices` 直接存储裸 `nlohmann::json`；大量内部构造态仍反复做高开销防御校验。 | `core/graph/{state,types,observation,graph,projection}.hpp`；`types.hpp:151-154` | 缺乏独立边层 I/O 模块（对比 Phase 2 的 `performance_io.{hpp,cpp}`），导致编译传播重、领域类型无法独立测试，也阻滞 Phase 4 清理引擎核心 JSON 依赖。 |
| **RC-3：Native Probes 安全/并发缺陷与长窗常偏移失配** | (1) `~RuntimeLog()` 关闭 fd 失败调 `std::abort()`，`write` 不重试 `EINTR`；(2) `dl_iterate_phdr` 与 `dlsym` 拦截对空指针构造 `std::string_view`（UB，且 `dlsym` 先将空指针传入原 resolver）；(3) `RuntimeSample::finish` 与 `queue_mark` 每次加全局 `std::mutex` 且缺少会话代际隔离；(4) `thread_activity.cpp` `poll() <= 0` 仍扫描陈旧 `revents`，C-ABI 入口未约束 `layouts`/`wake` 合法组合；(5) `AscendHostProfile` 仅取首尾 2 点解单一常偏移，长窗晶振漂移 >2 µs 即抛 `ValueError`，且 `FwkFileParser.get_task_queue_data()` 丢弃 start bean 原 counter；(6) 热路径每次调 `std::getenv`；(7) 自有 C-ABI 导出缺 `noexcept`/空指针检查，`prologue_gloo_capture` 返回 `void` 无法报告异常。 | `src/probes/ascend/native_calls.cpp:95-112,143,178-187,391-401`；`runtime_timing.cpp:38-82`；`thread_activity.cpp:284,418-426,442-451`；`pytorch/gloo_timing.cpp:124-173`；`ascend/runtime/profiling.py:224-283` | 探针层按早期原型脚本方式编写：将文件 I/O、全局互斥锁、未检查的 C-ABI 指针直接放入 `LD_PRELOAD` 热路径；且假设 Host `cntvct_el0` 与 `CLOCK_MONOTONIC_RAW` 在整个长窗口内偏移恒定，忽略了 `DeviceCalibration` 已采用的 piecewise-affine 物理校准思路。 |
| **RC-4：平台/运行时层类型缺失、结构破碎与防御冗余** | 32 文件 / 6,945 行中，核心分析路径全用裸 `dict` 传参；单文件大而混（`trace_store.py` 643L、`commands.py` 608L、`spans.py` 582L、`profiling.py` 481L、`capture.py` 459L），同时存在 8 行 `abi/`、98 行 `boundaries.py`、3 层单线继承 `reference/{recording,work_evidence,checks}.py` 等浅层碎片与大量重复兄弟校验。 | `integrations/platforms/ascend/**`（27 文件）；`integrations/runtimes/pytorch/**`（5 文件） | 缺少清晰的强类型领域契约与纯核/薄壳切分；内部模块彼此不信任（例如 `ObservedServices`、`StreamEffects`、`WorkEvidence`、`HostCuts` 反复校验内部构造对象），却在部分真正外部边（SDK/C-ABI/长窗校准）缺少结构化解码。 |

### 1.3 目标总体架构（三大支柱）

```mermaid
flowchart LR
    subgraph PillarB["Pillar B: Native Probes (GCC 11.4, LD_PRELOAD)"]
        P1["native_calls.cpp\nRAII UniqueFd + EINTR + Vendor-safe C-ABI\nCached env + Fast-path atomic & dir gate"]
        P2["runtime_timing.cpp\nEpoch-based Lock-free thread_local Buffer\nseq_cst Dekker admission + retired harvest"]
        P3["thread_activity.cpp & gloo_timing.cpp\npoll() fix + deduced atomic_ref + C-ABI guards"]
    end

    subgraph PillarC["Pillar C: Ascend Platform & PyTorch Runtime (Python 3.11)"]
        C1["ascend/clock.py (Pure Core)\nHostClockCalibration + HostCounter + AscendClock\n(DeviceCalibration stays in common/observation.py)"]
        C2["ascend/runtime/profiling.py (Shell)\nFull Structural Mode vs\nLightweight Performance Mode"]
        C3["ascend/trace_store.py + analysis/*\nTyped dataclasses + Pure graph/span builders\n(boundaries.py folded)"]
        C4["ascend/host/* + reference/*\nTyped alignment/services + Consolidated\nrecording.py & verification.py"]
        C5["runtimes/pytorch/{shared,capture,control}.py\nContainer-split preserved, fully typed"]
    end

    subgraph PillarA["Pillar A: C++23 core/graph (GCC 13.3)"]
        A1["graph_io.{hpp,cpp}\nSingle JSON Edge\n(Only header with nlohmann/json.hpp)"]
        A2["state / types / observation / graph / dependency_order\nZero-JSON Domain Headers\nTyped PackedSlice + uint8_t enums"]
        A3["projection.{hpp,cpp} + coarsen.{hpp,cpp}\nCausal Host Async Burst Coarsening\n[u_first_sub, u_last_sub] + Source-proven tail Order\n+ work_bursts & folded_events evidence"]
        A4["work_features.cpp (Minimal Fix)\nCut device KV-read axes on WorkKind::Host"]
    end

    P1 --> C2
    P2 --> C2
    P3 --> C2
    C2 --> C1
    C1 --> C3
    C3 -->|"facts.json"| A1
    A1 --> A2
    A2 --> A3
    A3 -->|"graph.json + evidence"| A1
    A3 --> A4
    A1 -->|"Coarsened graph + burst/folded evidence"| C4
```

### 1.4 关键 Seam 的 Design-It-Twice 方案对比

#### Seam A：Host 异步发射聚合落点、连边契约与活跃时长标注

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 A1（推荐）** | 将 `coarsen_host_bursts` 作为 `core/graph/coarsen.{hpp,cpp}` 纯图变换，**直接内聚在 `CoarseProjection::project` 末尾**（单一当前契约）；严格按 **`[u_first_sub, u_last_sub]` 真实发射跨度锚定 burst**（不向前跨越首个释放前的 pre-launch，不向后裹入末次释放后的 post-launch）、先 Control 后 Submission 并要求提交链合并单元具有**完全相同的入向 `Submission` 根集合**；采用**头端 `Submission` 重连 + 尾端仅向 `u_end` 原发射目标补纯 `Relation::Order`（仅表达源证据已成立的先后序）**的双端连边；在最终 `ProjectionEvidence` 中同时记录 `work_bursts` 与 `folded_events` 供活跃时长保守核算、`SourceEvidence` 与 `SdkRecording` 独立对账。 | 1. 单一契约，零遗留双轨；2. 逐命令队列接受前置条件与逐 wait 实际队列前沿与 `Timeline` 精确等价（杜绝跨根混并改变 `command.pending`）；3. 尾端纯 `Order` 仅基于源证据已成立的 `u_end -> target` 关系，绝不捏造 post-launch 因果边、不破坏固定观测窗 `execute` 与 `ActionExtraction` 切图；4. 合并后 submission burst 跨 dequeue 空隙的真实 CPU 服务时间严格保守不虚增。 | **采纳** |
| 方案 A2 | 保留非聚合输出为默认，新增 CLI `--coarsen` 开关与双轨后端。 | 违反 `AGENTS.md` 单契约原则，制造长期维护双轨和模板/代价不一致的隐蔽分叉。 | 否决 |
| 方案 A3 | 尾端连边采用 `Relation::Submission` 或连到 `d_last.finish`，或不做尾端连边仅保头端。 | (a) 若尾端用 `Submission`，`timeline.cpp:365-380` 会把 `c_end`/`s_end` 纳入 `SubmissionRoots(d_last)`，破坏 `StreamWait`；(b) 若连到 `d_last.finish` 则允许设备在提交完成前提前启动 `d_last`；(c) 若无尾边则 Host-bound 场景丢失 $H_c+D_k$/$H_s+D_k$ 下界。 | 否决 |

#### Seam B：`core/graph/` Zero-JSON 领域拆分与 Phase 4 接缝

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 B1（推荐）** | 效仿 Phase 2 `performance_io.{hpp,cpp}`：将全部 JSON 编解码（`read`/`document`/`write`、`ActionLayout`/`action_layout`、`HostTail`/`action_host_tails`、`evidence_document`）抽离到 `core/graph/graph_io.{hpp,cpp}`；`core/graph/` 其余 7 个领域头**直接与传递零 `#include <nlohmann/json.hpp>`**（仅 `state`/`types`/`observation`/`graph` 对 Phase 4 尚持有的 `environment`/`ScopeInfo::{work,bindings}` 与 `Expression` 用 `<nlohmann/json_fwd.hpp>` + `std::shared_ptr<const nlohmann::json>`，其中 `NativeObservation::environment` 在解码边界一次性创建共享指针移交）；`RowPacking::bind` 与 `PackedRows::slices` 立刻强类型化为 `std::vector<PackedSlice>`。 | 1. 彻底实现 `core/graph/` 领域头 Zero-JSON 传递编译门禁；2. `core/templates/`、`core/serving/`、`adapters/`、`tools/` 及 `core/performance/tests.cpp` 仅需机械性补充 `#include "core/graph/graph_io.hpp"`、替换静态/成员编解码调用并在可变 `bindings` 构造点局部改写后发布不可变 `shared_ptr`，**零逻辑侵占 Phase 4**；3. Phase 4 只需进一步替换 3 个 opaque payload 与 `Expression` 即可全引擎零 JSON。 | **采纳** |
| 方案 B2 | 在 Phase 3 同时重写 `ScopeInfo::work`/`bindings` 与 `core/templates/` 全量去 JSON。 | 越界侵占 Phase 4 闭环（10+ 模板/仿真文件），破坏分期边界与单期审查收敛性。 | 否决 |
| 方案 B3 | 保留 `::read()`/`::document()` 在 `graph.hpp`/`types.hpp` 上以减少外部一行改动。 | 无法完成 Phase 3 明确的"`core/graph/` 零 JSON 领域头文件"闭环标准。 | 否决 |

#### Seam C：探针双模分离（Structural vs Lightweight Performance）与长窗 Host 时钟校准

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 C1（推荐）** | C++ 侧沿用并硬化 `Observation::{Off, Structure, Timing}` 状态机，将 `runtime_timing.cpp` 改为**同一会话代际（`session_epoch` + `seq_cst` Dekker 准入）的每线程无锁 `thread_local ThreadTimingBuffer`**；Python 侧在 `ascend/clock.py` 承载纯核 `HostClockCalibration`（保留 `DeviceCalibration` 原归属 `common/observation.py` 不跨闭包动刀，单一 SDK 解码边读取成对 `OP_MARK` 原始起止 `cntvct_el0` + 周期 checkpoint + 有理数 `Fraction` 分段仿射插值），并在 `AscendLightweightProfile` 提供**轻量性能模式**（保持 observer bridge 加载供时钟采样但置 `Observation::Off` 且不设 `PROLOGUE_NATIVE_RUNTIME_DIR` 彻底关闭包括 SQ 生命周期在内的全部 JSONL、零 `TorchDispatchMode`、NPU-only `Level0`、`AiCoreNone` + `BatchTiming` 粗粒度调度器调用 + 轻量 NPU 耗时读回）。 | 1. 复用已有 `LD_PRELOAD` 与 `torch_npu` 设施，零外部依赖，严格兼容 GCC 11.4 与供应商 SDK 原型；2. 从根源消除 `--host-timing` 全局锁竞争、停采竞态、跨代污染与长窗漂移崩盘；3. 保留结构模式 warmup 的 SQ 分配记录（`QueueSlots` 不断），同时使轻量模式实现零结构日志与独立 NPU 耗时读回。 | **采纳** |
| 方案 C2 | 轻量性能模式直接写一套新内核驱动/eBPF 收集器替代 `torch_npu.profiler`。 | 过度设计、强依赖宿主机内核权限与未验证内核 ABI，违背 `ponytail` 与可移植性原则。 | 否决 |
| 方案 C3 | 仅放宽 `AscendHostProfile` 两点常偏移容差阈值（如 ±50 µs 强行取中值）。 | 属于指标作弊/掩盖物理漂移，长窗（>60s）时钟误差将无界累积导致跨线程区间错位。 | 否决 |

#### Seam D：`integrations/{platforms,runtimes}/` 模块整并与 `reference/` 处置

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 D1（推荐）** | 外部调用者对 `platforms/ascend/` 100% 通过 `backend.py` 路由（已实证 grep 核验），因此在包内做精准深模块整并：(1) 8 行 `abi/__init__.py` 折叠入 `backend.py`；(2) 98 行 `analysis/boundaries.py` 折叠入 `analysis/observation.py`；(3) 从 643 行 `trace_store.py` 抽出纯核 `ascend/clock.py` 承载 `HostClockCalibration`、`HostCounter` 与 `AscendClock`（`DeviceCalibration` 保持在 `common/observation.py` 不越界）；(4) 将 3 级单线继承的 `reference/{recording,work_evidence,checks,stream_effects}.py`（4 文件 1,330 行）合并精简为 `reference/recording.py` + `reference/verification.py`（2 文件，继续支撑 `verification/core/{adapters,native_case,source}.py`，不越界删除 Phase 6 的 `verification/fixed/`）；全包由 27 文件整并为 **24 文件**（23 整并现存 + 1 新增 `clock.py`，净减 3 文件）；(5) `runtimes/pytorch/{shared,capture,control}.py` 保留受 `sglang`/`control` 双镜像边界约束的 3 文件物理划分，内部全量强类型化与去冗余防御。 | 既切实消除浅层碎片与膨胀文件，又零破坏外部调用接口，严格遵守双容器镜像边界与 Phase 5/6 分期边界。 | **采纳** |
| 方案 D2 | 直接删除 `ascend/reference/` 或合并 `pytorch/{capture,control}.py` 为单文件。 | 删除 `reference/` 会立即打断 `verification/core/adapters.py` 结构验证；合并 `capture.py` 与 `control.py` 会将 NPU/采集依赖泄漏进无 NPU 的 `control` 容器镜像。 | 否决 |

---

## 2. 核心能力与关键机制精确规范

### 2.1 因果 Host 异步发射聚合（`core/graph/coarsen.{hpp,cpp}`）

#### 2.1.1 物理模型与问题定义

在 Ascend + SGLang 异步执行模型中，单次 host scope 内常见如下两级发射链：
- **控制线程（`thread/control`）**：依次执行多个轻量子块 $c_1, \dots, c_k$，在中间边界产生向 `thread/submission`（或直接向 `stream`）的 `Relation::Submission` 边；
- **提交线程（`thread/submission`）**：对每次 dequeue 执行 2–3 个子块（前处理 / `halSqTaskSend` / 后处理），相邻 dequeue 之间存在空闲 `Relation::Order` 间隔，接收来自控制线程的 `Submission`，并向 `stream` 发射 `Submission` 到设备任务起点 $d_1.\text{start}, \dots, d_k.\text{start}$。

逐发射保留独立节点既制造海量碎片，又不改变任何设备同步语义。因果聚合的目标是在**不改变任何同步快照、设备先后序、或 Host/Device 双机制关键路径**的前提下，将同一 `(resource, scope)` 内无同步阻断的连续 `WorkKind::Host` 发射序列折叠为单个粗粒度 Host burst 区间。

#### 2.1.2 严格不可跨越的切分点与锚定不变量（8 条硬约束）

对于序列资源（`resource.serial == true`）且 `resource.kind == ResourceKind::Thread` 上的拓扑有序事件链 $e_0, e_1, \dots, e_m$，定义事件 $e$ 为**硬切分点（Hard Cut Point）**或 burst 边界截断条件当且仅当满足以下任一条件：

1. **端口引用**：$e$ 被任意 `GraphPort` 的 `event`、`wait->begin` 或 `rendezvous` 引用（含 `call.enter`/`call.return`/`resource.enter/*`/`resource.exit/*`）。
2. **状态访问引用**：$e$ 被任意 `GraphKvAccess` 或 `GraphSlotAccess` 的 `start` 或 `finish` 引用。
3. **非 Host 邻接**：$e$ 紧邻非 `WorkKind::Host` 的工作区间（如 `Transfer`、`Wait`、`Collective`、`Communication` 或携带 `TensorCopy` 的 interval）。
4. **Scope 变更**：$e$ 两侧的 `WorkKind::Host` interval 属于不同 `scope`（确保跨 scope 边界永不跨越）。
5. **非 Submission 跨资源边**：$e$ 存在任意跨资源边（`source` 与 `target` 属于不同 `resource`），其类型**不是** `Relation::Submission`（即 `Signal`、`Data`、`Control`、`State`、`Communication`、`Observation` 或跨资源 `Order` 均不可跨越）。
6. **逻辑流等待/信号同步发射锚定（双端保护）**：若 $e$ 发出的某条 `Relation::Submission` 边指向的目标 stream 事件 $d$ 同时具有入向 `Relation::Signal` 边（elided `aclrtStreamWaitEvent` 同步点），则 $e$ 为硬切分点，且**绝不迁移 $e \xrightarrow{\text{Submission}} d$ 的源端点**（同时守住跨流同步边界与 `StreamEffects.inspect_elided_waits` 对原提交 `(thread, begin)` 坐标的独立核验）。
7. **逐命令队列接受前置条件等价（`SubmissionRoots` 零混并 + `wait.begin` 保护）**：
   - 在 `thread/submission` 侧，仅允许合并**入向 `Relation::Submission` 根集合完全相同**的发射事件（按先 Control 后 Submission 顺序执行后，同一控制 burst 触发的提交事件共享唯一入向根 `{c_start}`）；凡遇到入向 `Submission` 来自不同独立源（如不同控制 burst 或另一线程 `c1 != c0`）的事件，必须立即切分，严禁将不同来源的入向 `Submission` 汇入同一 `s_start`（否则会改变 `Timeline::insert` 中 `command.pending` 与跨线程 `StreamWait` 看到的队列前沿）；
   - 任意作为 `wait.begin` 的事件**不得**作为 burst 起点吸纳新 `Submission`（`timeline.cpp:328-343` 在同一事件先处理 `enqueues` 再处理 `waits`）；若存在跨线程 `StreamWait` 可区分同一 burst 内不同命令的入队先后，保留该可区分入队切点。
8. **真实发射跨度锚定 `[u_first_sub, u_last_sub]`、源见证尾边与联合无环约束**：
   - 携带跨资源 `Submission` 的 burst 严格锚定于**首个发射点 `u_first_sub` 至末个发射点 `u_last_sub`**：首个发射点之前的纯 pre-launch CPU 工作不并入发射 burst（避免将 `d_1` 提前释放），末个发射点之后的纯 post-launch CPU 收尾不并入受尾边约束的 burst（避免捏造原先不存在的 `post-launch -> d_last.start` 因果边而破坏重叠并行或固定测量窗 `Timeline::execute`）；
   - 若同一 `(resource, scope)` 内存在不含任何 `Submission` 边的纯连续 Host 片段且中间无上述切分点，可直接折叠且无需尾边；
   - 候选尾端 `Relation::Order` 边仅表达源图中已经成立的先后关系，且须在**最终合并图**上联合验证整体无环以及 `ActionExtraction`（`entries.cpp:161-180`）切图不产生未声明的跨 action `Order` 边；否则在该边界截断回缩。

#### 2.1.3 折叠与双端连边规则（两阶段：先 Control 后 Submission）

按 **Pass 1：`thread/control` → Pass 2：`thread/submission`** 的固定顺序执行（控制线程要求连续 `Host` interval 紧邻、不跨空闲 `Order` 间隙；提交线程在入向 `Submission` 根集合一致且无任何硬切分点阻断的前提下，允许跨越同一 burst 内相邻 dequeue 之间的纯本地空闲 `Order` 间隙，将 `[post_1, post_k]` 折叠为单个 burst 区间 $[s_{\text{start}}, s_{\text{end}}]$）：

1. **区间折叠**：保留锚定起点 $u_{\text{start}}$（即 `u_first_sub`）与终点 $u_{\text{end}}$（即 `u_last_sub`），移除 burst 内纯内部事件与内部 `Host`/本地 `Order` 边，发射单条 `GraphWork{scope, resource, WorkKind::Host, u_start, u_end}`。
2. **头端连边（Head Rewiring）**：
   - burst 内所有入向 `Relation::Submission`（在规则 7 约束下具同一根集合）归并至 `source -> u_start`（去重）；
   - burst 内所有可折叠的出向 `Relation::Submission`（排除规则 6 钉死的 elided wait 边）重定向为 `u_start -> target`（去重）。
   - **不变量保持**：`timeline.cpp:157,205-218` 要求每条 stream work 及无 timed work 的 `EVENT_RECORD`/`EVENT_WAIT` 命令均有明确入向 `Submission`；由于规则 7 禁止跨不同提交根混并，burst 内每条设备命令的队列接受前置条件（`enqueues` 成员与 `command.pending`）及每个 `StreamWait` 的实际队列前沿与原图精确等价。
3. **尾端连边（Source-Proven Tail Ordering）**：
   - 仅从 $u_{\text{end}}$（即 `u_last_sub`）向**原本即由 $u_{\text{end}}$ 发射的目标端点**（对提交线程为 `post_k` 发射的末尾设备命令起点 $d_{\text{last}}.\text{start}$；对控制线程为 `c_k` 发射的对应提交端点或直接设备命令起点）添加纯 **`Relation::Order`** 边（**严禁**使用 `Relation::Submission`，**严禁**连到 `finish`，**严禁**向更早提交的其他流或将 `u_last_sub` 之后的 post-launch 收尾强行连到 $d_{\text{last}}.\text{start}$）：
     - $u_{\text{end}} \xrightarrow{\text{Order}} \text{target}(u_{\text{end}})$
   - **源证据与切图保证**：由于原图已存在 $u_{\text{end}} \xrightarrow{\text{Submission}} \text{target}(u_{\text{end}})$，该尾端 `Order` 边 100% 为源观测已成立的因果先后序——既不会在固定测量窗下触发 `Timeline::schedule` 的 `ready_ns > latest_ns` 冲突，也天然与 `entries.cpp:161-180` 的 action 切图边界一致。
   - **双机制物理假设与包络说明**：设 $t_0$ 为 `u_first_sub` 触发时刻，在连续异步发射、中间无突发宿主长停顿排空设备队列的常规突发假设下，burst 中末尾设备命令完成时刻满足双机制包络：
     $$T(d_k^{\text{end}}) = \max\!\Big(t_0 + \underbrace{\sum_{i=1}^{k} D_i}_{\text{Device-bound}},\;\; t_0 + \underbrace{H_c + D_k}_{\text{Control-Host-bound}},\;\; t_0 + \underbrace{H_s + D_k}_{\text{Submission-Host-bound}}\Big)$$
     （其中 leading pre-launch 位于 $t_0$ 之前、trailing post-launch 位于 $u_{\text{end}}$ 之后，均保持原因果精确性；中间各次释放的微秒级交错由粗化 burst 抽象承载，作为显式建模假设文档化，避免将其夸大为对任意中段突发长停顿的逐点代数恒等式。）

#### 2.1.4 多拓扑预演参考数据（Step 1 原型基线）与 Step 4 正式核验要求

Step 1 规划阶段曾在 `prologue-modeling:ubuntu24.04` 容器内对 7 组真实多拓扑图（源自 `data/deprecated/architecture-acquisition-performance/f1/` 下 `tp2-collection`、`pd-shards`、`pp3-shards`、`expert-shards` 的 `*-facts.json`）运行初版原型，获得以下参考观察值（7 拓扑 `StreamWait` 计数加总为 **4,186**）：

| 拓扑图（Step 1 原型观察） | Events 压缩 | Work 压缩 | Host 压缩 | Edges 压缩 | `StreamWait` 快照一致性 | C++ `validate + templates` |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `tp2-f1` (TP2) | `10,318 → 6,171` (`0.60×`) | `7,010 → 3,652` (`0.52×`) | `5,171 → 1,813` (`0.35×`) | `7,925 → 5,992` (`0.76×`) | **346 / 346 `EXACT_MATCH`** | `OK` |
| `pd-0-prefill` (PD Prefill) | `23,372 → 15,055` (`0.64×`) | `14,148 → 7,550` (`0.53×`) | `10,778 → 4,180` (`0.39×`) | `18,330 → 13,739` (`0.75×`) | **819 / 819 `EXACT_MATCH`** | `OK` |
| `pd-1-decode` (PD Decode) | `138,578 → 75,599` (`0.55×`) | `84,519 → 34,615` (`0.41×`) | `70,675 → 20,771` (`0.29×`) | `117,155 → 88,666` (`0.76×`) | **1,633 / 1,633 `EXACT_MATCH`** | `OK` |
| `pp3-0` (PP3 Stage 0) | `4,281 → 2,646` (`0.62×`) | `2,752 → 1,417` (`0.51×`) | `0.35×` | `3,424 → 2,707` (`0.79×`) | **134 / 134 `EXACT_MATCH`** | `OK` |
| `pp3-1` (PP3 Stage 1) | `4,586 → 2,821` (`0.62×`) | `2,953 → 1,513` (`0.51×`) | `0.36×` | `3,678 → 2,898` (`0.79×`) | **145 / 145 `EXACT_MATCH`** | `OK` |
| `pp3-2` (PP3 Stage 2) | `4,667 → 2,843` (`0.61×`) | `3,025 → 1,536` (`0.51×`) | `0.36×` | `3,740 → 2,932` (`0.78×`) | **145 / 145 `EXACT_MATCH`** | `OK` |
| `moe-0` (MoE EP) | `44,704 → 21,793` (`0.49×`) | `29,116 → 11,086` (`0.38×`) | `23,378 → 5,336` (`0.23×`) | `39,252 → 27,010` (`0.69×`) | **964 / 964 `EXACT_MATCH`** | `OK` |

> **定稿口径说明**：上表为 Step 1 初版原型摸底，正式实现按 Step 3 补齐规则 6–8（elided wait 源端点钉死、入向 `Submission` 根隔离、`[u_first_sub, u_last_sub]` 锚定与源见证尾边）后，压缩比允许如实微调并作为**客观观察值**记录（绝不为凑原型数字牺牲因果正确性）；Step 4 Layer 2 须固定每行 `facts` 精确路径、输入 SHA-256、基线/新版引擎 SHA-256、host `StreamWait` 与 elided device wait 细分计数，并通过现役 `prologue project --evidence`、`prologue templates` 与真实 `Timeline` 回归完整核验。

#### 2.1.5 活跃服务时长保守性、`ProjectionEvidence` 完整契约与双消费者接线

当提交线程上的 burst 合并了跨空闲 `Order` 间隙的多个 dequeue 子区间 $[b_1, e_1], \dots, [b_k, e_k]$ 时，其真实 CPU 服务成本是**活跃子区间服务时间之和** $\sum_{j=1}^k \text{service}(b_j, e_j)$，绝非包含空闲等待的墙钟跨度 $e_k - b_1$；同时下游独立核验器（`SourceEvidence`、`SdkRecording.release_evidence`、`StreamEffects.inspect_elided_waits`）需要按原始 `(resource, span, order)` 坐标对账原生提交端点与原分区：

1. **单一最终索引的结构化 `ProjectionEvidence`（`core/graph/projection.hpp` + `graph_io.cpp`）**：
   - `CoarseProjection::project` 先投影并执行 `coarsen_host_bursts`，再**一次性产出最终 event/work 索引下的 `ProjectionEvidence`**（并保证带 `--evidence` 与不带 `--evidence` 输出的粗化图结构逐项一致）：
     - `events`：与最终 `graph.events` 1-to-1 对应的 `{span, order, time_ns}`；
     - `work_spans`：与最终 `graph.work` 1-to-1 对应的代表 `span` 索引；
     - `work_bursts`：映射发生合并的最终 `work` 索引 → 有序原始原子 Host 子区间列表 `[{span, start_order, finish_order}, ...]`；
     - `folded_events`：记录每个被折叠移除的内部原生坐标 `{span, order}` 及其归属 `{work, head_event, tail_event}`（原始 `Submission` 见证坐标仍可从 `facts["dependencies"]` 独立重建并对照归属 burst）。
2. **下游双 Host 消费者一致接线**：
   - **成对采样消费链（`host_samples.py` → `ascend/host/alignment.py` `HostCuts`）**：为 `HostCuts.duration(scope, thread, begin, end, submission, *, sub_intervals=None)` 新增可选 `sub_intervals` 接口；对合并 work，按同一条成对路径（全组走 `exact` 或全组走 `local`，严禁混拼）逐个子区间校验线程/作用域归属与 `ThreadService.unavailable` 可用性（避免整段查询误撞空闲间隙里的 `unavailable` 而丢弃本可测量的全部有效片段），全组匹配后求和，缺任一子区间即返回 `None` 诚实留下缺口；保留 `direct_native_call`（`direct_reads`）现有资格语义（仅单原语直接读匹配为真，合并 burst 不误标）。
   - **同跑服务消费链（`ascend/host/services.py` `ObservedServices` ← `verification/fixed/fixed_services.py:31`）**：`ObservedServices.__init__` 将 `evidence.work_bursts` 按 `(resource, start, finish)` 建索引（在合法粗化图中唯一），使既有单参签名 `ObservedServices.host_service(piece)` 透明优先按子区间前缀差求和（退化为单区间时与原逻辑恒等），**零改动兼容 `FixedServices`**。
3. **独立结构核验对账（`SourceEvidence` & `SdkRecording`）**：
   - `SourceEvidence.validate_mapping()` 先从 `facts` 独立重建原分区与原依赖，再核验保留事件、`folded_events`、`work_bursts` 及粗化后的头端/尾端边变换，保留对原生 post、读写、wait 和同步拷贝的独立对账；
   - `SdkRecording.release_evidence()`（`recording.py:140`）在查找 `(f"thread/{post.thread}", post.begin)` 时，对保留事件直取坐标、对 `folded_events` 解析至其归属 burst 的 `head_event`，消除 `KeyError` 同时保持原始 `facts` 提交见证检查不放松。

#### 2.1.6 切断 `WorkKind::Host` 的设备特征污染（`work_features.cpp`）

在 `src/engine/core/performance/work_features.cpp` 做精确单点修复：
- `L104`：`const bool reads_kv = kind != WorkKind::Host && std::ranges::any_of(scope.kv_accesses, ...);` — `WorkKind::Host` 仅执行 CPU 启动与调度组织，不执行设备端 $O(q \cdot c)$ KV 读计算，严禁继承 `batch.context_tokens`、`batch.max_context_tokens`、`batch.max_query_tokens`、`batch.attention_pairs`。
- `L132`：将 `by_scope_` 缓存键从 `bool (kind == Collective)` 改为按 `WorkKind` 索引（`std::array<std::optional<std::size_t>, 7>`），使同一 scope 下的 `Host`、`Device`、`Collective` 各自持有干净的物理特征坐标。

---

### 2.2 Native Probes 安全硬化、无锁 Timing、分段仿射校准与双模分离

#### 2.2.1 双编译器与目标 UAPI 基线规范（实测硬约束）

| 代码目录 | 编译容器 | 编译器 & CMake | 允许标准与明确禁区 |
| :--- | :--- | :--- | :--- |
| `src/engine/` | `prologue-modeling:ubuntu24.04` | **GCC 13.3.0** / CMake 3.28.3 | 完整 C++23（`-std=c++23 -Wall -Wextra -Wpedantic -Wconversion -Wshadow`），可使用 `std::expected`、`std::format`、`std::ranges` 等。 |
| `src/probes/` | `prologue-cohesion-sglang:ubuntu22.04`（arm64 Ubuntu 22.04） | **GCC 11.4.0** / CMake 3.22.1 | `-std=c++20`（`-Wall -Wextra -Wpedantic -Wconversion -Wshadow`），使用 `std::jthread`、`std::span`、`std::string_view`、`std::optional`、`std::array`、`std::atomic_ref`、`std::scoped_lock`、`std::unique_ptr`、`std::to_chars`/`snprintf`；**严禁使用 `<format>`、`std::format`、`<expected>`、`std::expected`、`std::println`**（GCC 11.4 缺失）；**禁止**直接写 `std::atomic_ref<std::uint64_t>(ring_->data_head)`（arm64 Linux UAPI `data_head` 为 `__u64`，非 `std::uint64_t`，应以 `decltype(ring_->data_head)` 推导并断言 `is_always_lock_free` 或沿用 `__atomic_load_n`/`__atomic_store_n`）；**禁止**给供应商 SDK 原型（`<acl/acl_rt.h>`、`ascend_hal.h`）或 Gloo C++ 代理函数加与原声明冲突的 `noexcept`（已在镜像内实测会报 `different exception specifier` 编译失败）。 |

#### 2.2.2 逐文件缺陷修复与同一代际无锁并发设计

1. **`src/probes/ascend/native_calls.cpp`**：
   - **RAII `UniqueFd` 与并发安全 `EINTR` I/O**：替换裸 `int fd_` + `std::abort()`。新增内部 `UniqueFd`（移动语义、析构调用 `::close(fd_)` 忽略 `EINTR`、永不 `abort()`）；`RuntimeLog::append` 在 `write(2)` 返回 `-1 && errno == EINTR`（0 字节已写）时安全重试，若发生真实部分写（`0 < written < size`）则**严禁**盲目二次 `O_APPEND` 写残片导致同 PID 多线程 JSONL 行交错，改为置故障态并向 stderr 报错降级（不 `abort()`）。
   - **消除空指针 UB 与 `dlsym` 短路顺序**：`dl_iterate_phdr` 回调（L143）判空 `module->dlpi_name == nullptr`；拦截的 `dlsym(void* handle, const char* name)`（L391）在调用原 `resolve` **之前**短路 `if (name == nullptr) return nullptr;`（避免向供应商/glibc resolver 传入空指针）；所有 interposer 自身解引用与对外导出入口（`eventfd_read`、`aclrtCreateEvent*`、`halSqCqAllocate`、`halSqCqFree`、`halSqTaskSend`、`prologue_sample_host*`、`prologue_sample_device`）均在边界判空。
   - **按供应商声明区分 C-ABI 异常契约**：自有 ctypes / weak-export 边界（`prologue_*`）标 `noexcept` + `try/catch(...)` + 明确返回状态码；供应商 SDK 拦截函数（`aclrt*`、`hal*`、`drv*`、`eventfd_*`）严格保持原头文件声明（**不强加冲突的 `noexcept`**），仅将观测端前置/后置代码包在 `try { ... } catch (...)` 内，确保观测故障只降级观测产物，**原始被代理调用严格执行一次并原样保留返回值与 `errno`**。
   - **消除热路径 `std::getenv` 并区分结构/轻量双模生命周期**：在 `prologue_set_runtime_enabled(int)` 及一次性初始化中缓存 `PROLOGUE_NATIVE_RUNTIME_DIR`（若环境变量未设置或为空则置空指针）；**保留结构模式 warmup 阶段（`Observation::Off` 且 `PROLOGUE_NATIVE_RUNTIME_DIR` 非空时）对 `halSqCqAllocate`/`halSqCqFree`（`lifecycle == true`）的记录**（`QueueSlots` 依赖该历史定位物理 SQ）；轻量性能模式通过不设置 `PROLOGUE_NATIVE_RUNTIME_DIR` 使 `lifecycle` 与全部常规拦截在 `Observation::Off` 下统一走零锁、零分配、零 I/O 的单原子快路径。替换 `RuntimeLog` 的 `va_list` 脆弱手工拼接，保留 `pthread_key_t`（或等效安全析构托管，兼容线程析构后期 native 清理）与定长 `std::array` 缓冲。

2. **`src/probes/ascend/runtime_timing.{hpp,cpp}`**：
   - **彻底移除热路径全局 `std::mutex`，建立同一代际无锁协议（`session_epoch` + `seq_cst` Dekker 准入）**：
     - 维护单调递增 64 位 `std::atomic<std::uint64_t> session_epoch{0}`（`0` = 关闭，正值 `ep` = 当前采集会话代际）以及每线程 `thread_local ThreadTimingBuffer` 槽位（各自持有独立 `std::vector<Interval>`、`std::vector<QueueMark>` 与 `std::atomic<std::uint64_t> busy_epoch{0}`）。
     - **会话绑定与线性化准入**：`RuntimeSample` 构造时读取并绑定入口 `epoch_ = session_epoch.load(std::memory_order_acquire)`；热路径写入（`RuntimeSample::finish` 携带 `expected_epoch = epoch_`，`prologue_ascend_queue_mark_recorded` 读当前 `ep`）先以 relaxed 快退判断 `ep == 0`，首次使用时在冷路径加 `registry_mutex` 注册槽位，随后在热路径无锁执行：① `slot->busy_epoch.store(ep, std::memory_order_seq_cst)`；② 复核 `session_epoch.load(std::memory_order_seq_cst) == ep`（不匹配则立即清零 `busy_epoch` 返回）；③ 向本线程专属 vector 追加记录；④ `slot->busy_epoch.store(0, std::memory_order_release)`。该 Dekker 配对彻底封死“读到 `Timing` 但尚未置 `busy` 被 `stop()` 抢跑”的竞态，同时令跨 `stop()/start()` 才返回的旧代 `RuntimeSample` 自动失效不污染新代。
     - **停采与线程退出退休**：`prologue_runtime_timing_stop(path, mark_path)` 先以 `session_epoch.store(0, std::memory_order_seq_cst)` 与 `observation.store(Off)` 关闭准入，再加冷路径 `registry_mutex` 等待所有已注册槽 `busy_epoch.load(std::memory_order_acquire) != ep` 全部静止，合并活跃槽与已退休槽内属于该 `ep` 的记录、以 `EINTR` 安全写盘清空；线程提前退出时 `thread_local` 析构加 `registry_mutex` 将缓冲 `std::move` 进 `retired` 并注销槽位。
     - **明确截止与故障语义**：`stop()` 时仍在执行尚未返回 `finish()` 的 API 自然不计入该代；`path == nullptr || mark_path == nullptr`、内存分配或写盘失败时清理状态并返回 `-1`（`noexcept` + `catch (...)`）。

3. **`src/probes/ascend/thread_activity.cpp`**：
   - **修复 `poll()` 逻辑 bug（L418-426）**：`if (result <= 0) continue;`（超时或 `EINTR` 时严禁继续扫描陈旧 `revents`）。
   - **RAII、C-ABI 组合校验与 arm64 安全原子内存序**：用 `UniqueFd` 托管 `traces_` 与 perf_event fd；遵循 `AGENTS.md` 边界守卫原则，在 `prologue_thread_activity_start` 唯一外部 C-ABI 入口校验参数组合（`(layouts == nullptr) == (wake == nullptr)`、`count > 0 → threads != nullptr`、`wake != nullptr → cpus != nullptr && cpu_count > 0`），使内部 `publish()` 的 `wakes.at(thread_.kernel)` 继续安全信任上游契约而非在内部打补丁；`PerfBuffer::drain` 使用 `std::atomic_ref(ring_->data_head)`（按字段实际类型推导并 `static_assert(..., is_always_lock_free)`，或保留既有 `__atomic_load_n`/`__atomic_store_n`）；所有自有 `extern "C"` 入口补 `noexcept` + `catch (...)` 与空指针检查。

4. **`src/probes/pytorch/gloo_timing.cpp`**：
   - 保持 4 个 mangled name C++ Gloo interposer 原型（**不加 `noexcept`**，仅将观测追踪逻辑包在 `try/catch(...)` 内，确保原 Gloo 调用执行一次并保留其自身异常传播）；
   - 将自有导出 `prologue_gloo_capture` 返回值由 `void` 升级为 `int`（`0` 正常、`-1` 参数空指针或异常，同步更新 `runtimes/pytorch/capture.py:349` ctypes `restype = c_int` 与状态检查，清晰区分采集失败与合法未完成 completion）；自有 `prologue_gloo_*` 导出加 `noexcept` + `catch (...)`；`std::lock_guard` → `std::scoped_lock`；`clock_gettime` 失败不再 `std::abort()`。

#### 2.2.3 长窗 Host 时钟分段仿射校准（`ascend/clock.py`）与时钟归属

- **归属与边界纪律**：现有 `DeviceCalibration` 定义在 `src/python/prologue/common/observation.py:231-302`（Closure D，且被 `verification/core/source_clock.py:78` `ClockConstraints` 直接继承）。Phase 3 **保留 `DeviceCalibration` 原归属不跨闭包迁移**；新增纯标准库 `platforms/ascend/clock.py`（零 `torch_npu`/I/O）承载 `HostClockCalibration`、`HostCounter`（从 `trace_store.py` 迁出）及 `AscendClock(DeviceCalibration)`。
- **单一 SDK 解码边界（成对读取原始 `OP_MARK` 起止 counter）**：实测镜像内 `torch_npu` 2.10.0 `_fwk_file_parser.py:46-81` 的 `get_task_queue_data()` 仅保留结束 bean（其 `ts`/`dur` 已按启动单点换算，且丢弃了开始 bean 的原始 `cntvct_el0`）。因此新增单一 SDK 解码边界直接调用 `FwkFileParser(str(profile)).get_file_data_by_tag(FileTag.OP_MARK)`，严格复现原生 `is_enqueue_start/end`、`is_dequeue_start/end` 配对语义，同时提取开始与结束两端的原始 `_constant_data[OpMarkEnum.TIME_NS.value]` 并分别校准。
- **两种 SDK 时钟坐标与显式不可校准保护**：
  - 当 `configuration._syscnt_enable == True`：以精确整数与 `fractions.Fraction` 构建 `HostClockCalibration`（给定单调有序的 `(counter, begin_raw_ns, end_raw_ns)` 周期 checkpoint 序列，默认每 **2.0 秒** 采样一次且首尾强制采样），按所属段 $[K_i, K_{i+1}]$ 计算分段仿射插值；外推时对负权重显式交换上下界（`min(a, b)` / `max(a, b)`）并施加有界外推护栏；`recorder_intervals` 上界采用有方向整数舍入（`ceil`），下界采用 `floor`。
  - 当 `configuration._syscnt_enable == False`：镜像 `_profiler_config.py:96-104` 显示 `get_timestamp_from_syscnt` 为恒等映射再加 `_localtime_diff`；在解码边界核验其实际单位与时钟源，若对应原生 RAW 语义则走对应 RAW 路径，否则显式报不可校准错误，绝不静默套用 `cntvct_el0` 计数换算。
- **诚实不确定度与结构模式口径**：锚点 bracket 严格包络分段线性漂移，若段内存在任意非线性晶振漂移则误差由 2 s 节点间距控制（非绝对数学包络），元数据如实输出段数、每段斜率与最大残差；长窗分段校准承诺明确覆盖 `--host-timing` 与 `--performance-timing` 路径，全量结构模式的 `HostCounter` 保留既有单锚点 `cntvct` 网格（若未来采集附带周期 host 锚点亦可平滑复用 `HostClockCalibration`）。

#### 2.2.4 Dual-Mode 双模分离（Structural Mode vs Lightweight Performance Mode）

| 维度 | Mode 1：Full Structural Mode（首次建模板/结构核验） | Mode 2A：Lightweight Performance Mode（后模板轻量性能采集，新增 `--performance-timing`） | Mode 2B：Hardened Host-Timing Mode（`--host-timing` CPU 切分采样） | 基线：`--latency-only`（无插桩真值对照） |
| :--- | :--- | :--- | :--- | :--- |
| `LD_PRELOAD` / Native Observer | 加载，`Observation::Structure` + 设置 `PROLOGUE_NATIVE_RUNTIME_DIR`（warmup 期间 `Off` 保留 SQ 生命周期记录） | **保留 observer 加载**（供 `prologue_sample_device`/`prologue_sample_host_clock` 查符号），但 **`Observation::Off` 且不设置 `PROLOGUE_NATIVE_RUNTIME_DIR`**（包括 SQ 生命周期在内的全部 JSONL 为零，单原子快路径跳过，`dumper.patch` per-mark 回调零触发） | 加载，**同一代际无锁 `Observation::Timing`**（`ThreadTimingBuffer` + patched `libnpu_profiler.so` 触发 `queue_mark`） | `LD_PRELOAD=""`（未加载） |
| `TorchDispatchMode` | 开启（逐 ATen op 张量/版本追踪） | **完全关闭** | **完全关闭** | **完全关闭** |
| `torch_npu.profiler` | `CPU + NPU`，`Level1`，`AiCoreNone` | **`NPU`-only，`Level0`，`AiCoreNone`**（零 CPU ATen/OP_MARK 追踪；Layer 3 实测确认实际导出 kernel/HCCL 字段） | `CPU`-only（`_enable_record_function(False)`，仅队列 mark） | **完全关闭** |
| `AscendThreadActivity` | 可选（`--service-reference` 开 `detailed=True`） | 默认关闭（保留可选 switch-only；若启用则单卡路径同步在 `deployment.py` 授予 `PERFMON` + `memlock`） | switch-only（`detailed=False`） | 关闭 |
| 时钟校准与调度记录 | `DeviceCalibration`（每 1s checkpoint） | 周期 `HostClockCalibration` + `DeviceCalibration`（每 2s）+ 复用 `BatchTiming` 围住的 scheduler 调用 + 共享 `latency.json` | 周期 `HostClockCalibration`（每 2s） | `CLOCK_MONOTONIC_RAW` 直接计时 + `latency.json` |
| 产物与读回路径 | 完整图/模板提取（`CaptureProduction`）与结构验证 | 请求 `latency.json` + `BatchTiming` + 每 rank NPU-only `Level0` 目录与时钟引用 + **独立轻量 NPU 设备耗时读回路径**（不走拒绝 `latency_only` 的结构 `CaptureProduction`） | 精确对标聚合图 Host burst 活跃 CPU 服务时间，零锁竞争、支持长窗 | 端到端 TTFT/TPOT/E2E 真值基线 |

---

## 3. Closure B 56 文件全量处置矩阵（100% 覆盖）

> **统计核对（`git ls-files` 精确核验）**：`core/graph/`（11 现有 / 2,106L + 5 新增）+ `src/probes/`（13 现有 / 1,551L + 1 新增单测）+ `integrations/platforms/`（27 现有 / 5,985L → 删 5 加 2 整并为 **24 文件**，即 23 整并现存 + 1 新增 `clock.py`，净减 3 文件）+ `integrations/runtimes/`（5 现有 / 940L）= **全部 56 个现有 Closure B 文件（10,582 行）100% 显式落位**。

### 3.1 `src/engine/core/graph/`（现有 11 文件 + 新增 5 文件）

| # | 现有文件 | 行数 | 处置动作 | 目标文件 | 核心改造要点 | 防御策略（Cut vs Keep） |
| :---: | :--- | :---: | :--- | :--- | :--- | :--- |
| 1 | `core/graph/dependency_order.hpp` | 61 | **现代优化** | 同路径 | 保持 Zero-JSON；`EventAdjacency` 改用 `std::span` 接口与显式类型别名，优化 `kahn` 拓扑排序分配与 `[[nodiscard]]` 标注。 | **Keep**：环检测（有向无环图数学不变量）。**Cut**：无冗余。 |
| 2 | `core/graph/state.hpp` | 108 | **重写（Zero-JSON）** | 同路径 | 移除 `#include <nlohmann/json.hpp>` 改为 `<nlohmann/json_fwd.hpp>`（仅用于 Phase 4 过渡 helper）；`enum class StateAccess : std::uint8_t`；新增强类型 `struct PackedSlice { std::string request; std::int64_t source_begin; std::int64_t source_end; std::int64_t target_begin; std::int64_t target_end; }`；移除全部成员 `::read`/`::document`。 | **Keep**：`KvSlice::validate` 物理范围不变量（`token_bytes > 0`, `0 <= begin < end <= token_bytes`）。**Cut**：移走全部 JSON 解码到 `graph_io.cpp`。 |
| 3 | `core/graph/state.cpp` | 224 | **重写（纯领域逻辑）** | 同路径 | 剥离全部 JSON `read`/`document` 到 `graph_io.cpp`；保留纯领域求值 `TokenRangeRule::evaluate`、`RowPacking::bind`（直接产出 `std::vector<PackedSlice>`，由 `graph_io.cpp` 负责与 wire 字段/值的精确往返比较）、`KvSlice::ranges`、`state_access` 枚举转换。 | **Keep**：表达式求值与范围单调性检查。**Cut**：去掉内部 JSON 类型重查。 |
| 4 | `core/graph/types.hpp` | 178 | **重写（Zero-JSON）** | 同路径 | 移除 `#include <nlohmann/json.hpp>` 改为 `<nlohmann/json_fwd.hpp>`；所有枚举指定 `: std::uint8_t`；`ScopeInfo::bindings` 改为 `std::shared_ptr<const nlohmann::json>`（与 `ScopeInfo::work` 统一；可变调用方 `adapters/sglang/templates.cpp` 与 `core/performance/tests.cpp` 局部改写后发布不可变值）；`PackedRows::slices` 改为 `std::vector<PackedSlice>`；移除所有 `::read`/`::document`。 | **Keep**：`CommunicationGroup::validate` 群体/rank 集合不变量、`TensorCopy::bytes` 溢出保护。**Cut**：移走 JSON 编解码与重复边界防御。 |
| 5 | `core/graph/types.cpp` | 319 | **重写（纯领域逻辑）** | 同路径 | 仅保留纯枚举名映射、`CommunicationGroup::{bind_rows,validate}`、`TensorRule::evaluate`、`TensorCopy::bytes`、`TensorObservation::bind_rows`；使用 `std::array` 查找表与 `__builtin_mul_overflow`（或安全 checked mul）替代手写重复循环。 | **Keep**：维度非负与乘法溢出检查。**Cut**：移除内部构造后对兄弟对象重复校验。 |
| 6 | `core/graph/observation.hpp` | 118 | **重写（Zero-JSON）** | 同路径 | 移除 `#include <nlohmann/json.hpp>` 改为 `<nlohmann/json_fwd.hpp>`；`NativeObservation::environment` 改为 `std::shared_ptr<const nlohmann::json>`（解码边一次创建、投影直接 `std::move` 移交 `CoarseGraph::environment`）；移除 `NativeObservation::read`（迁入 `graph_io.hpp`）；`NativeRange`/`NativeAnchor` 精简为纯聚合类型。 | **Keep**：资源-坐标有序二分查找前提。**Cut**：移除头内 JSON 耦合。 |
| 7 | `core/graph/observation.cpp` | 146 | **重写（纯领域逻辑）** | 同路径 | 剥离全部 yyjson/JSON 解析到 `graph_io.cpp`；仅保留 `NativeResource::has_payload` 与 `NativeMeasurements::time` 两个纯二分查找方法（`std::ranges::lower_bound`/`upper_bound`）。 | **Keep**：有序范围边界语义。**Cut**：移除 JSON 解析逻辑。 |
| 8 | `core/graph/graph.hpp` | 120 | **重写（Zero-JSON）** | 同路径 | 移除 `#include <nlohmann/json.hpp>` 改为 `<nlohmann/json_fwd.hpp>`；移除 `CoarseGraph::{read,document,write}` 及 `ActionLayout`/`HostTail`/`action_layout`/`action_host_tails`（整体迁入 `graph_io.hpp`，固定在线匹配身份与比较规则）；保留纯图数据结构与 `validate()`/`common_scope()`/`contains()`/`port()`。 | **Keep**：图核心不变量接口。**Cut**：去除 JSON 成员方法与 `<iosfwd>` 耦合。 |
| 9 | `core/graph/graph.cpp` | 535 | **重写（瘦身纯化）** | 同路径 | 剥离全部 JSON `read`/`document`/`write` 与 `action_layout`/`action_host_tails` 到 `graph_io.cpp`；保留 `CoarseGraph::validate()`（聚焦真正拓扑/因果/资源串行连续性/范围不变量），优化 `validate_ports` 直接读取强类型 `PackedSlice`。 | **Keep**：DAG 无环、串行资源链连续性、端口/状态区间因果可达、集合通信参与约束（外部输入/反序列化守门）。**Cut**：清理重复线性查表与低效 `std::set` 冗余拷贝。 |
| 10 | `core/graph/projection.hpp` | 24 | **重写（Zero-JSON）** | 同路径 | **彻底移除 `<nlohmann/json.hpp>` 且无需 `<nlohmann/json_fwd.hpp>`**；定义强类型 `ProjectionEventEvidence`、`ProjectionBurstSpan`、`ProjectionWorkBurst`、`ProjectionFoldedEvent`、`ProjectionEvidence` 与 `ProjectedGraph { CoarseGraph graph; std::optional<ProjectionEvidence> evidence; }`；声明 `CoarseProjection::project(NativeObservation, bool include_evidence)`。 | **Keep**：清晰值语义所有权。**Cut**：彻底清除 `std::optional<nlohmann::json>` 裸证据。 |
| 11 | `core/graph/projection.cpp` | 273 | **重构** | 同路径 | 纯化投影流程：从 `NativeObservation` 生成初始 `CoarseGraph`（直接移交 `observation.environment` 共享指针）与内部锚点，再调用 `coarsen_host_bursts` 同步更新图与最终索引下的强类型 `ProjectionEvidence`（含 `work_bursts` 与 `folded_events`；确保有无 `include_evidence` 输出图结构 100% 相同），最后运行 `result.graph.validate()`；移除一切 `nlohmann::json` 构造代码。 | **Keep**：源坐标语义归属（`common_scope`）、串行区间切分正确性。**Cut**：移走 JSON 拼接逻辑到 `graph_io.cpp`。 |
| *N1* | *(新增)* | — | **新增** | `core/graph/coarsen.hpp` | 100% Zero-JSON 纯图变换头：声明 `CoarsenStats`、`coarsen_host_bursts(CoarseGraph &, ProjectionEvidence * = nullptr)`。 | 纯算法无 I/O。 |
| *N2* | *(新增)* | — | **新增** | `core/graph/coarsen.cpp` | 实现 §2.1 全部 8 条规则（先 Control 后 Submission、入向 `Submission` 根集合隔离、elided wait 源端点钉死、`[u_first_sub, u_last_sub]` 发射跨度锚定、头端 `Submission` 重连、尾端源见证纯 `Relation::Order`、最终合并图联合无环检验、`work_bursts` + `folded_events` 同步更新与事件索引紧凑重排）。 | **Keep**：所有因果/同步/防环硬不变量。**Cut**：信任上游 `CoarseProjection` 已保证的索引合法性，不重复验证。 |
| *N3* | *(新增)* | — | **新增** | `core/graph/graph_io.hpp` | `core/graph/` **唯一允许 `#include <nlohmann/json.hpp>` 的头文件**；声明 `ActionLayout`、`HostTail` 与自由函数：`read_native_observation`、`read_coarse_graph`、`graph_document`、`write_graph`、`evidence_document`、`action_layout`、`action_host_tails` 以及各子类型 `read_*`/`*_document`（含 `admitted_members`/`member_parameters` 供 Phase 4 过渡）。 | 集中承担全部外部 JSON 边界解码校验。 |
| *N4* | *(新增)* | — | **新增** | `core/graph/graph_io.cpp` | 统一承载全部 yyjson + nlohmann::json 编解码、`action_layout`/`action_host_tails`、流式 `write_graph`（含 `evidence.work_bursts` 与 `evidence.folded_events` 写出）及 `PackedSlice` wire 往返核对，严格校验外部 JSON 类型与范围。 | **Keep**：所有外部 wire/file JSON 边界校验（缺字段/越界/类型错 fail-fast）。**Cut**：消除各域类内部的重复解码代码。 |
| *N5* | *(新增)* | — | **新增** | `core/graph/tests.cpp` | 新增 CTest 目标 `prologue_graph_tests`：覆盖 Zero-JSON 领域求值、8 类切分/锚定规则、真实 `Timeline` 队列接受条件与 wait 前沿等价（跨线程 wait、零时长同时间戳重排、无 timed work 的 `EVENT_RECORD`/`EVENT_WAIT`、前一 invocation 排队命令）、两任务 pre-launch 与 post-launch 收尾回归、联合无环与 `ActionExtraction` 切图复核、固定测量窗 `Timeline::execute`、`--evidence` 结构一致性、`work_bursts`/`folded_events` 与 `graph_io` 往返。 | 确定性纯内存单测。 |

### 3.2 `src/probes/`（现有 13 文件 + 新增 1 单测）

> **强制约束**：本节所有 C++ 文件均须通过 `prologue-cohesion-sglang:ubuntu22.04`（**GCC 11.4.0**）与 `prologue-modeling:ubuntu24.04`（**GCC 13.3.0**）双编译器严格编译检查（`-Wall -Wextra -Wpedantic`）。

| # | 现有文件 | 行数 | 处置动作 | 目标文件 | 核心改造要点 | 防御策略（Cut vs Keep） |
| :---: | :--- | :---: | :--- | :--- | :--- | :--- |
| 12 | `src/probes/ascend/CMakeLists.txt` | 24 | **优化** | 同路径 | 显式设置 `CMAKE_CXX_STANDARD 20`（GCC 11.4 兼容基线）+ `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`（覆盖 observer 与 weights）；新增独立开关 `PROLOGUE_PROBE_TESTS_ONLY`（跳过 CANN/Torch 查找，供 `prologue-modeling:ubuntu24.04` 直接编出无 SDK 依赖的 `runtime_timing_test` 跑 TSan/ASan）。 | **Keep**：明确目标 flags 与零告警。 |
| 13 | `src/probes/ascend/native_calls.cpp` | 545 | **深度硬化重构** | 同路径 | 引入 `UniqueFd` RAII + 并发安全 `EINTR` 写盘（部分写标记故障态绝不交错续写，析构零 `abort()`）；修复 `dl_iterate_phdr` 空指针与 `dlsym` 在调 resolver **之前**短路 `name == nullptr`；缓存 `PROLOGUE_NATIVE_RUNTIME_DIR`（保留结构模式 warmup `lifecycle` 记录，轻量模式不设该变量则连 `lifecycle` 一并走单原子零 I/O 快路径）；供应商拦截函数严格保持原头文件签名（不加冲突 `noexcept`，仅观测段 `try/catch(...)` 确保原调用恰好执行一次并保留返回值/`errno`），自有 `prologue_*` 导出加 `noexcept` + 状态码 + 空指针检查。 | **Keep**：全部 C-ABI / OS / POSIX / 动态链接边界防御。**Cut**：清理热路径环境变量查找、脆弱 `va_list` 拼接与析构 `abort()`。 |
| 14 | `src/probes/ascend/runtime_timing.hpp` | 26 | **重构** | 同路径 | `enum class Observation : std::uint8_t { Off, Structure, Timing }`；`RuntimeSample` 绑定入口 `epoch_`；声明同一代际无锁 `ThreadTimingBuffer` 接口与可控屏障测试挂钩。 | 保持最小稳定内部头接口。 |
| 15 | `src/probes/ascend/runtime_timing.cpp` | 120 | **同一代际无锁重写** | 同路径 | 彻底移除热路径 `samples_mutex`；实现单调 64 位 `session_epoch` + `seq_cst` Dekker 准入的 `thread_local ThreadTimingBuffer`（解决“读到 Timing 未占槽”与“旧代 API 跨 stop/start 返回”两类竞态）+ 线程退出冷路径退休移交 + `stop()` 静止栅栏回收与 `EINTR` 安全写盘；全部自有 `extern "C"` 补空指针检查与 `noexcept`/`catch (...)`。 | **Keep**：跨线程代际安全、空路径检查、POSIX 写盘重试。**Cut**：移除热路径全局锁。 |
| 16 | `src/probes/ascend/thread_activity.cpp` | 464 | **缺陷修复与硬化** | 同路径 | 修复 `poll()` `if (result <= 0) continue;` 缺陷；用 `UniqueFd` 托管 perf/trace fd；在 `prologue_thread_activity_start` 外部 C-ABI 边界校验 `(layouts == nullptr) == (wake == nullptr)` 与非空数组组合（保持内部 `wakes.at(thread_.kernel)` 信任契约）；`PerfBuffer::drain` 使用 `std::atomic_ref(ring_->data_head)`（按 `decltype` 推导并 `static_assert` 无锁，或沿用 `__atomic_load_n`/`__atomic_store_n`）；自有 C-ABI 入口加空指针检查、`EINTR` 安全写盘与 `noexcept`/`catch (...)`。 | **Keep**：perf ring 内存序、POSIX fd/syscall 边界、C-ABI 入口组合守卫。**Cut**：删除脆弱手写资源清理重复分支，不在 `publish()` 内部堆防御补丁。 |
| 17 | `src/probes/ascend/weight_storage.cpp` | 37 | **审查微调** | 同路径 | 核验 `-Wall -Wextra -Wpedantic` 零告警、Torch C++ API 边界参数合法性检查完整，保持极简（`ponytail` 原则）。 | **Keep**：Torch tensor 边界校验。 |
| 18 | `src/probes/ascend/profiler/CMakeLists.txt` | 23 | **保持验证** | 同路径 | 核验编译选项干净、与 `dumper.patch` 兼容，无多余改动。 | 不动上游第三方构建约定。 |
| 19 | `src/probes/ascend/profiler/dumper.patch` | 90 | **保持审查 + 实测核验** | 同路径 | 确认 `prologue_ascend_host_timing_active`/`prologue_ascend_queue_mark_recorded` 弱符号与新版无锁 `runtime_timing.cpp` 100% 兼容，且轻量模式不触发 per-mark 回调；实测镜像 `prologue-cohesion-sglang:ubuntu22.04` 现装 `libnpu_profiler.so` **未打此补丁**，须在 Layer 3 前按 §4.3.2 补建安装并做 `readelf` 核验。 | **Keep**：C-ABI 二进制向后兼容。 |
| 20 | `src/probes/ascend/profiler/install.sh` | 22 | **审查微调** | 同路径 | 保持 `set -euo pipefail`；支持可选本地源码路径环境变量（如 `PROLOGUE_TORCH_NPU_SRC`，核验与已装 `torch_npu/version.py` `git_version` 一致）以便离线复现补丁构建，默认联网行为不变。 | **Keep**：脚本外部命令失败快退。 |
| 21 | `src/probes/ascend/scripts/capture.sh` | 8 | **保持验证** | 同路径 | 检查 `set -euo pipefail` 与参数引号安全，保持精简。 | 外部 shell 入口引号安全。 |
| 22 | `src/probes/ascend/scripts/export.sh` | 8 | **保持验证** | 同路径 | 检查 `set -euo pipefail` 与 `LD_LIBRARY_PATH` 设定，保持精简。 | 外部 shell 入口引号安全。 |
| 23 | `src/probes/pytorch/CMakeLists.txt` | 11 | **优化** | 同路径 | 显式设置 `CMAKE_CXX_STANDARD 20` + `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`。 | 编译警告零容忍。 |
| 24 | `src/probes/pytorch/gloo_timing.cpp` | 173 | **安全硬化** | 同路径 | 保持 4 个 mangled C++ Gloo interposer 原型（不加 `noexcept`，仅观测段 `try/catch(...)` 确保原调用执行一次且保留原异常传播）；将 `prologue_gloo_capture` 返回值升级为 `int`（同步更新 `pytorch/capture.py` ctypes 签名与状态检查）并校验 `count > 0 && (tickets == nullptr || output == nullptr)`；自有 `prologue_gloo_*` 加 `noexcept` + `catch (...)`；`std::lock_guard` → `std::scoped_lock`；`clock_gettime` 失败不再 `std::abort()`。 | **Keep**：C-ABI / `dlopen` / `clock_gettime` 边界检查与原调用语义保真。 |
| *N6* | *(新增)* | — | **新增** | `src/probes/ascend/tests/runtime_timing_test.cpp` | 独立于 Ascend SDK 的并发确定性+压测可执行用例：(1) 3 组可控屏障交错测试（读到 `Timing` 但未占槽被 `stop` 抢跑、旧代 `RuntimeSample` 跨 `stop/start` 返回、线程退出移交与 `stop` 并发）逐代核对已接纳记录与失败状态；(2) 8 线程高频 `RuntimeSample` + `queue_mark` + 中途退出 + 反复 `start`/`stop` 压力测试；在 GCC 13.3 下开 **TSan** 与 **ASan+UBSan** 运行验证。 | 验证同一代际无锁协议正确性。 |

### 3.3 `src/python/prologue/integrations/platforms/`（现有 27 文件 / 5,985 行 → 整并现代化为 24 文件：23 整并现存 + 1 新增纯核 `clock.py`，净减 3 文件）

| # | 现有文件 | 行数 | 处置动作 | 目标文件 | 核心改造要点 | 防御策略（Cut vs Keep） |
| :---: | :--- | :---: | :--- | :--- | :--- | :--- |
| 25 | `platforms/__init__.py` | 0 | **保留** | 同路径 | 空包标记。 | — |
| 26 | `platforms/ascend/__init__.py` | 1 | **保留** | 同路径 | 保持极简包导出。 | — |
| 27 | `platforms/ascend/abi/__init__.py` | 8 | **合并删除** | 折入 `ascend/backend.py` | 消除仅 8 行常量的浅层子包 `ascend/abi/`；同步清理 `docker/images/sglang/Dockerfile` L50。 | 反浅层碎片。 |
| 28 | `platforms/ascend/backend.py` | 88 | **现代化改造** | 同路径 | 完整 Python 3.11 类型注解；吸收原 `abi/__init__.py` 的 `native_symbols` 常量；`AscendDeviceRuntime` 暴露 `lightweight_profile`（`AscendLightweightProfile`）与 `host_clock`；`AscendPlatformBackend` 将 `reference_evidence`/`stream_effects` 路由指向整并后的 `reference.verification`，对外属性契约 100% 稳定。 | **Keep**：`kv_token_layout` 外部 PyTorch 张量维度边界校验。**Cut**：去掉多余抽象包装。 |
| 29 | `platforms/ascend/placement.py` | 102 | **现代化改造** | 同路径 | 全量类型注解 + `dataclass(frozen=True, slots=True)` 表达拓扑亲和信息；纯化 CPU list 解析函数并与 `/sys`/`/proc` 文件读取薄壳解耦。 | **Keep**：外部 OS `/sys`/`/proc` 与用户 `ASCEND_RT_VISIBLE_DEVICES` 校验。**Cut**：去除内部重复校验。 |
| 30 | `platforms/ascend/trace_store.py` | 643 | **拆分瘦身 + 强类型化** | 同路径（~420L）+ 抽出 `ascend/clock.py` | 将 `AscendClock` 与 `HostCounter` 移至纯核 `ascend/clock.py`（`DeviceCalibration` 保留在 `common/observation.py`）；保留并强类型化 `Interval`、`ThreadIntervals`、`RuntimeQueues`、`SdkTrace`、`DeviceTaskIntervals`（`dataclass(frozen=True, slots=True)`）；清晰划分 `trace.json`/JSONL 读取壳与纯区间索引核。 | **Keep**：外部 SDK `trace.json` 与 `runtime/*.jsonl` 损坏/非法字段解码校验。**Cut**：删去对内部已建索引对象的二次校验。 |
| *N7* | *(新增)* | — | **新增（纯核）** | `platforms/ascend/clock.py` | **纯标准库时钟校准核（零 `torch_npu`/I/O）**：承载通用分段仿射 `PiecewiseAffineClock`、新增 **`HostClockCalibration`**（支持任意 $N \ge 2$ 个 RAW/counter 锚点的精确 `Fraction` 分段插值，外推负权重自动交换上下界、有方向 `floor`/`ceil` 舍入、显式处理 `_syscnt_enable=False`）、以及迁自 `trace_store.py` 的 `HostCounter` 与 `AscendClock(DeviceCalibration)`（`DeviceCalibration` 继续归属 `common/observation.py`，不越界触碰 Closure D 与 `source_clock.py`）。 | **Keep**：锚点单调性、物理因果区段合法性与有限外推守卫。 |
| 31 | `platforms/ascend/analysis/__init__.py` | 0 | **保留** | 同路径 | 空包标记。 | — |
| 32 | `platforms/ascend/analysis/boundaries.py` | 98 | **合并删除** | 折入 `analysis/observation.py` | 单一调用者（仅 `observation.py:157`），直接内聚为 `observation.py` 内纯函数，消除浅层碎片文件。 | 反浅层碎片。 |
| 33 | `platforms/ascend/analysis/trace.py` | 301 | **现代化改造** | 同路径 | 全量类型注解；使用 `DeviceTask` 等强类型 `dataclass(frozen=True, slots=True)` 替代核心裸 dict；引用 `ascend/clock.py` 的 `AscendClock`/`HostCounter`（底层 `DeviceCalibration` 保持来自 `common.observation`）；纯化同步/拷贝匹配算法。 | **Keep**：外部 SDK trace/runtime/raw 对齐边界检查。**Cut**：剥离对 `trace_store` 内部不变量的重复检查。 |
| 34 | `platforms/ascend/analysis/commands.py` | 608 | **现代化与结构清晰化** | 同路径 | 全量类型注解；为 `ScopedTasks` / `CommandRecord` / `StreamEffectRecord` 引入 `dataclass(frozen=True, slots=True)`；拆分过长方法为清晰纯子步骤（事件生成配对、任务归属、拷贝/等待语义提取），消除裸 dict 魔术键散布。 | **Keep**：CANN/SDK 事件配对、stream 一致性、同步拷贝完整性校验（真实外部 trace 边界）。**Cut**：删去与兄弟模块 `trace.py`/`spans.py` 重叠的防御性二次判重。 |
| 35 | `platforms/ascend/analysis/spans.py` | 582 | **现代化改造** | 同路径 | 全量类型注解；用类型化 `SpanDraft`/`ResourceSlot`/`AnchorRef` 承载内部图事实构造，仅在最终导出 `facts` 边界物化为 wire dict；清理重复的 scope/resource 查找逻辑。 | **Keep**：物理资源单调序与通信/拷贝语义完备性。**Cut**：信任 `AscendTrace` 与 `ScopedTasks` 内部契约，移除重复校验。 |
| 36 | `platforms/ascend/analysis/call_ports.py` | 203 | **现代化改造** | 同路径 | 全量类型注解；强类型化端口与状态访问构造；消除重复的 `raw["scopes"]` 字典嵌套访问。 | **Keep**：语义端口到物理事件的合法锚定。**Cut**：移除对 `ObservedSpans` 内部列表索引的防御性重复验证。 |
| 37 | `platforms/ascend/analysis/queue_dependencies.py` | 232 | **现代化改造** | 同路径 | 全量类型注解；清晰分离同步依赖（`Signal`/`Observation`/`StreamWait`）与提交依赖（`Submission`）构建；保证 elided wait 同时保留明确 `Signal` 与 `Submission` 语义以配合聚合规则 6。 | **Keep**：跨流事件记录/等待配对不变量。**Cut**：删去对内部 `ObservedSpans` 状态的冗余检查。 |
| 38 | `platforms/ascend/analysis/observation.py` | 191 | **现代化改造 + 吸收 `boundaries.py`** | 同路径 | 全量类型注解；吸收 `trim_device_boundaries` 纯函数；清晰界定外层文件读写（`activity_path`/profile glob）与纯 `facts` 组装流程。 | **Keep**：rank 一致性、流名绑定冲突检查、RAW 时间单调性。**Cut**：移除内部拼装结果的自查。 |
| 39 | `platforms/ascend/host/__init__.py` | 0 | **保留** | 同路径 | 空包标记。 | — |
| 40 | `platforms/ascend/host/deployment.py` | 118 | **现代化改造** | 同路径 | 全量类型注解 + `dataclass(frozen=True, slots=True)` 表达部署配置/容器环境变量；纯化部署参数校验与环境变量组装；支持 `performance_timing` 参数（保持 `LD_PRELOAD` 供时钟采样、若启用可选 switch-only perf 则单卡路径同步授予 `PERFMON` + `memlock`）。 | **Keep**：外部用户 deployment JSON / 设备数量与挂载边界校验。 |
| 41 | `platforms/ascend/host/alignment.py` | 241 | **现代化改造 + Burst 活跃时长支持** | 同路径 | 全量类型注解；强类型 `HostCutAnchor` / `AlignedInterval`；为 `HostCuts.duration(scope, thread, begin, end, submission, *, sub_intervals=None)` 新增 burst 子区间求和（全组沿同一 `exact` 或 `local` 路径逐片核验归属与 `unavailable`，避开空闲间隙里的误判，缺一片即返回 `None`，保留 `direct_reads` 资格语义）；纯化 `AscendHostAlignment` 对齐核。 | **Keep**：双运行序列一致性（`queue_sequence`/`runtime_sequence`）、冷启动/不可用区段剔除、归属窗口边界检查（领域语义）。**Cut**：移除冗余内部集合重建与防御拷贝。 |
| 42 | `platforms/ascend/host/collectives.py` | 282 | **现代化改造** | 同路径 | 全量类型注解 + 强类型 `CollectiveWindow`/`PeerSample`；直接从 `common.observation` 引用 `DeviceCalibration`；分离跨 rank 时钟边界解析与纯集合通信服务时长求解。 | **Keep**：跨 rank 物理到达先后与时钟一致性校验（真实物理不变量）。**Cut**：信任上游 `facts` 内部结构。 |
| 43 | `platforms/ascend/host/services.py` | 232 | **现代化改造 + Burst 活跃时长支持** | 同路径 | 全量类型注解；`ObservedServices.__init__` 按 `(resource, start, finish)` 索引 `evidence.work_bursts`，使单参签名 `ObservedServices.host_service(piece)` 透明支持聚合图子区间前缀差求和（**零改动兼容 `FixedServices`**）；清晰分离 `AscendTransportProfile` 的外部 `info.json`/`trace.json` 读盘壳与纯采样提取核。 | **Keep**：外部 `info.json` 物理 peer 区分、payload 字节守恒、非负服务时间校验。**Cut**：移除对已由引擎验证的内部 graph 结构的冗余重查。 |
| 44 | `platforms/ascend/reference/__init__.py` | 0 | **保留** | 同路径 | 空包标记。 | — |
| 45 | `platforms/ascend/reference/recording.py` | 344 | **精简重写 + 适配粗化证据** | 同路径 | 全量类型注解；复用 `ascend/clock.py` 校准与 `trace_store.py` 强类型记录；`release_evidence()`（L140）支持经 `evidence.folded_events` 解析被折叠的 `(thread/{post.thread}, post.begin)` 至归属 burst 的 `head_event`（消除 `KeyError` 同时保留原始 `facts` 提交核验）；清理与 `analysis/trace.py` 重复的 SDK 解析样板代码。 | **Keep**：外部原始 SDK/runtime 独立核验断言（verifier 的存在价值即独立于 producer 核对外部原始记录）。**Cut**：删去重复辅助封装与内部自检。 |
| 46 | `platforms/ascend/reference/work_evidence.py` | 353 | **合并精简** | 合并入 `reference/verification.py`（删除本文件） | 消除 `SdkRecording → WorkEvidence → NativeEffectEvidence` 无意义三层单线继承；在 `reference/verification.py` 中改为清晰组合（composition over inheritance），并适配聚合图（依托 `work_bursts`/`folded_events` 核验公开 scope 端口、保留工作与原生发射见证）。 | **Keep**：公开 scope 端口、设备区间 envelope、私有服务队列独立核验。**Cut**：彻底清除三层继承样板与与 `SourceEvidence` 重叠的内部断言。 |
| 47 | `platforms/ascend/reference/checks.py` | 393 | **合并精简** | 合并入 `reference/verification.py`（删除本文件） | 同上，与 `work_evidence.py` 及 `stream_effects.py` 去重整并为 `reference/verification.py`，导出 `NativeEffectEvidence` 与 `StreamEffects`（`backend.py` 透明重定向，外部零改动）。 | **Keep**：同步/拷贝/通信原始硬件证据独立核验。**Cut**：消除跨 3 文件的重复索引与防御代码。 |
| 48 | `platforms/ascend/reference/stream_effects.py` | 240 | **合并精简** | 合并入 `reference/verification.py`（删除本文件） | 将 `StreamEffects` 迁入 `reference/verification.py` 并强类型化；`inspect_elided_waits` 与聚合规则 6（源端点钉死）严格咬合。 | **Keep**：elided wait 与异步拷贝完成证据独立核验。**Cut**：去除重复 helper。 |
| 49 | `platforms/ascend/runtime/__init__.py` | 0 | **保留** | 同路径 | 空包标记。 | — |
| 50 | `platforms/ascend/runtime/profiling.py` | 481 | **现代化重构 + 双模 + 分段时钟** | 同路径 | (1) 集中封装 ctypes FFI 声明（`NativeBridge`），所有 C-ABI 调用具完整 `argtypes`/`restype` 与返回码检查；(2) `AscendHostProfile` 增加周期性后台时钟 checkpoint（每 2s），通过单一 SDK 解码边界直接读取成对 `FileTag.OP_MARK` 起止 raw `cntvct_el0`（不经丢弃 start bean 的 `get_task_queue_data()`），全面切换至纯核 `HostClockCalibration` 并显式处理 `_syscnt_enable=False`；(3) **新增 `AscendLightweightProfile`** 实现轻量性能模式（`Observation::Off` 且不设 `PROLOGUE_NATIVE_RUNTIME_DIR`、零 `TorchDispatchMode`、NPU-only `Level0`、`AiCoreNone`、周期 `HostClockCalibration` + `DeviceCalibration`、独立 NPU-only 耗时导出/读回路径）；(4) 全量类型注解。 | **Keep**：C-ABI 返回码、tracepoint `format` 解析校验、时钟单调性/采样完备性。**Cut**：移除重复 ctypes 绑定与脆弱两点常偏移硬编码。 |
| 51 | `platforms/ascend/runtime/sampling.py` | 244 | **现代化改造** | 同路径 | 全量类型注解 + 强类型 `CopySampleSpec`/`ExportStats`；清理 `AscendExport` 与 `TensorCopySamples` 的外部进程/硬件测量壳与纯数据汇总逻辑；确保与新版 `HostClockCalibration`/`NativeBridge` 无缝配合。 | **Keep**：硬件测量结果合法性与导出失败快退。**Cut**：消除内部临时 dict 拼装噪音。 |

### 3.4 `src/python/prologue/integrations/runtimes/`（全部 5 文件）

> **容器分层说明**：`docker/images/sglang/Dockerfile` 仅打包 `shared.py` + `capture.py`；`docker/images/control/Dockerfile` 仅打包 `shared.py` + `control.py`。保留该 3 文件物理边界是对双镜像依赖隔离的忠实表达，不强行合包。

| # | 现有文件 | 行数 | 处置动作 | 目标文件 | 核心改造要点 | 防御策略（Cut vs Keep） |
| :---: | :--- | :---: | :--- | :--- | :--- | :--- |
| 52 | `runtimes/__init__.py` | 0 | **保留** | 同路径 | 空包标记。 | — |
| 53 | `runtimes/pytorch/__init__.py` | 1 | **保留** | 同路径 | 保持极简导出。 | — |
| 54 | `runtimes/pytorch/shared.py` | 193 | **现代化改造** | 同路径 | 全量 Python 3.11 类型注解；强类型 `dataclass(frozen=True, slots=True)` 表达 `CpuTransferSpec`/`ProtocolWorkRecord`；纯化 `CpuProtocolWork` 匹配逻辑，剥离无意义的内部防御。 | **Keep**：跨 rank 传输配对守恒（`bytes`/sender-receiver 一致性，真实协议边界）。**Cut**：移除对内部构造 dict 键存在的重复检查。 |
| 55 | `runtimes/pytorch/capture.py` | 459 | **现代化改造** | 同路径 | 全量类型注解；规范 `GlooTiming` ctypes 绑定与返回码检查（对齐硬化后的 `gloo_timing.cpp`）；结构化 `TensorBoundaries`（`TorchDispatchMode`）、`TensorUpload`、`NativeSignals`、`GatherLayout`、`CpuProtocol`，清晰标注仅在 Full Structural Mode 激活 `TorchDispatchMode`，Lightweight Performance Mode 零接入；拆分冗长方法提升可读性。 | **Keep**：PyTorch dispatch/tensor storage 外部对象边界提取、C-ABI `prologue_gloo_capture` 返回码校验。**Cut**：移除 `CpuProtocol` 与 `TensorBoundaries` 内部重复防御性分支。 |
| 56 | `runtimes/pytorch/control.py` | 287 | **现代化改造** | 同路径 | 全量类型注解；强类型化 `TensorValues`/`CollectiveCalls`/`PointToPointCalls` CPU 模拟控制态；确保无任何 `torch_npu`/NPU 依赖泄漏进 `control` 容器。 | **Keep**：外部 SGLang 控制面张量/通信参数契约校验。**Cut**：删去内部兄弟辅助函数间冗余类型重查。 |

### 3.5 Minimal Defense / Anti-Bloat Cut-vs-Keep 汇总表

| 边界分类 | **MUST KEEP（严格保留并硬化）** | **MUST CUT（主动剥离零手软）** |
| :--- | :--- | :--- |
| **OS / POSIX / C-ABI / 动态链接** | `EINTR`（0 字节重试、部分写故障标记防交错）、`UniqueFd` 安全关闭、`dl_iterate_phdr` 判空与 `dlsym` 先短路 `name == nullptr`、自有 `prologue_*` `noexcept` + 状态码（供应商与 Gloo interposer 保持原原型仅观测段 `try/catch`）、ctypes `argtypes`/`restype` 与返回码检查、`prologue_thread_activity_start` 入口组合校验、perf ring 推导类型 `atomic_ref` 内存序。 | 热路径 `std::getenv` 反复查找、热路径全局 `std::mutex`、析构 `std::abort()`、在内部 `publish()` 给合法上游打防御补丁。 |
| **外部文件 / Wire JSON / SDK Trace** | `graph_io.cpp` 解码 JSON 时的字段/类型/索引/溢出校验；`trace_store.py`/`commands.py` 解码外部 CANN/SDK `trace.json`、`runtime/*.jsonl`、`info.json` 与 `format` tracepoint 时的合法性检查；`deployment.py` 外部配置校验。 | 领域头内部散落的 `::read`/`::document`；内部兄弟模块对已解码强类型对象的重复键存在/类型/非空校验。 |
| **物理 / 因果 / 数学不变量** | DAG 无环、串行资源链连续、8 条聚合硬切分/锚定约束、源见证尾端 `Order` 联合无环与逐命令队列接受/`StreamWait` 前沿等价、分段仿射时钟锚点单调性、跨 rank 到达先后序、`KvSlice` 字节范围、独立 `reference` 核验器对原始外部 trace 的交叉核验。 | 3 级单线继承的冗余封装（`reference/`）、8 行单文件子包（`abi/`）、98 行单调用者文件（`boundaries.py`）、`WorkKind::Host` 盲目继承设备 KV-read 特征轴。 |

---

## 4. 最小必要外部调用点与构建/镜像适配清单（严格止步于 Phase 3 边界）

本节所列 Closure B 之外的改动**严格限定于保持全仓编译、验证与双模采集贯通的最小必要适配**，绝不顺手重构 Phase 4/5/6 代码：

### 4.1 C++ 外部构建与最小调用适配
1. **`src/engine/CMakeLists.txt`**：
   - 将 `core/graph/coarsen.cpp` 与 `core/graph/graph_io.cpp` 加入 `prologue_core`；
   - 新增测试目标 `prologue_graph_tests`（`core/graph/tests.cpp`）并注册到 `add_test`。
2. **`src/engine/core/performance/work_features.cpp`**（~10 行精准修改）：
   - `L104` 排除 `WorkKind::Host` 继承 `reads_kv` 设备注意力坐标；`L132` 将 `by_scope_` 改为按 `WorkKind` 索引；如需读取 `ScopeInfo::bindings` 指针解引用做同步微调（`*scope.info.bindings`）。
3. **Phase 4 引擎调用点机械性适配**（仅增补 `#include "core/graph/graph_io.hpp"` 并将 `T::read(...)`/`x.document()`/`graph.write(...)`/`graph.action_layout()`/`graph.action_host_tails()`/`scope.info.bindings` 适配为自由函数调用与不可变 `shared_ptr` 读写，**零业务逻辑改动**）：
   - `src/engine/core/templates/{entries,library,bindings,families,instance,interface,local,production,selection,supplement,validation}.cpp`（按实际编译报错点精确最小修改）
   - `src/engine/core/serving/{execution_inputs,service_times,session}.cpp`、`core/serving/execution/{communication,dependencies}.cpp`
   - `src/engine/adapters/sglang/{actions,serving,templates,workers}.cpp`（`templates.cpp:218-249` 在本地 `nlohmann::json` 副本完成改写后发布不可变 `shared_ptr<const nlohmann::json>`）
   - `src/engine/core/performance/tests.cpp`（`L147-150,173` 同步改为构造不可变 `shared_ptr<const nlohmann::json>` 发布 `ScopeInfo::bindings`）
   - `src/engine/tools/{commands,execution_trace,local_graphs,serving}.cpp`

### 4.2 Python 外部最小调用适配
1. **`src/python/prologue/verification/core/source.py`**（`SourceEvidence.validate_mapping`）：
   - 适配聚合图单契约：先从 `facts` 独立重建原分区与原依赖，保留全部非聚合资源（`stream`/`service`/端口/状态访问）1-to-1 分区校验；对发生 Host async burst 聚合的区间，依托 `evidence.work_bursts` 与 `evidence.folded_events` 完整对账保留事件、被折叠原生提交端点、同 `(resource, scope)` 连续 Host 子区间覆盖、8 条硬切分/锚定约束与头尾边变换，继续保留对原生 post、读写、wait 和同步拷贝的独立核验。
2. **`src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py`**（~20 行）：
   - 读取 `graph["evidence"].get("work_bursts", {})`（按 work 索引或 `(start, finish)` 对齐）：若某 `WorkKind::Host` interval 存在合并子区间列表，沿单一成对路径（全组走 `exact` 或全组走 `local`）调用 `duration(..., sub_intervals=...)` 累加真实活跃子区间服务时间，任一子区间未匹配即诚实留缺口，同时保留 `direct_native_call` 资格语义。
3. **Lightweight Performance Mode 最小端到端接线**（仅传递模式与生命周期，不重构 SGLang 观测框架本身）：
   - `src/python/prologue/common/interfaces.py`：`DeviceRuntime` Protocol 补充 `lightweight_profile: type`；
   - `src/python/prologue/host/cli/commands/capture.py`：在互斥观测模式组中新增 `--performance-timing` 开关；
   - `src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py`：透传 `performance_timing` 到 `inputs`、`platform.options(...)`（**保留 `LD_PRELOAD` 供时钟采样**，不清空）与 worker CLI 参数；
   - `src/python/prologue/integrations/frameworks/sglang/observation/entry.py`：在 `serving_modes` 注册 `"performance-timing"` 使 worker CLI 接受并透传给 `NativeServingSession`；
   - `src/python/prologue/integrations/frameworks/sglang/observation/{native_session.py,plugin.py,host_timing.py}`：在 `ServingObservation` 新增 `performance_timing: bool`；在 `native_session.py` 中，仅结构模式设置 `PROLOGUE_NATIVE_RUNTIME_DIR`（轻量模式不设置该环境变量，从根源阻断包括 SQ 生命周期在内的全部 JSONL）；`performance_timing=True` 时走无 `TorchDispatchMode` 轻量分支，在 `NativeTiming` 的 `warmup`/`source` 生命周期内挂载 `runtime.lightweight_profile` + 复用 `BatchTiming` 围住的 scheduler 调用，输出统一 `latency.json`、`batch_timing`、每 rank NPU-only `Level0` 目录与时钟引用进 `capture.json`（并提供独立的轻量 NPU 设备耗时读回路径，不进入拒绝 `latency_only` 的结构 `CaptureProduction`）。

### 4.3 Docker 构建与离线镜像复现适配
1. **`docker/images/sglang/Dockerfile`**：
   - 删除已折叠的 `COPY src/python/prologue/integrations/platforms/ascend/abi ...`（L50）；
   - 将新增的 `src/python/prologue/integrations/platforms/ascend/clock.py` 加入 L48 `COPY` 列表；
   - 按正式 Dockerfile allowlist 核验安装态 collector（`performance-timing`、offline `export` 与无遗漏模块）。
   - （`docker/images/control/Dockerfile` 不打包 `platforms/` 与 `pytorch/capture.py`，独立验证无 `torch_npu` 条件下可洁净导入 `runtimes.pytorch.control`。）
2. **910B 实测镜像与 `libnpu_profiler.so` 补丁核验策略（实测环境真值）**：
   - 隔离容器实测核验确认：本地基础镜像 `prologue-cohesion-sglang:ubuntu22.04`（`sha256:8e44a7b3efdf...`）的 SGLang revision（`4e155ecc31af...`）与 Torch/Torch-NPU 版本一致，但原 Phase 1 tag `prologue-sglang:stage2-packet-restricted` 已不在本地，且 **`prologue-cohesion-sglang:ubuntu22.04` 现装 `torch_npu/lib/libnpu_profiler.so` 经 `readelf -W --dyn-syms` 核查不含 `prologue_ascend_host_timing_active` 与 `prologue_ascend_queue_mark_recorded` 弱符号**（现装旧版 `libprologue_ascend_observer.so` 亦缺少该两符号）。若直接复用未打补丁的 `libnpu_profiler.so`，Run 4（`--host-timing`）的 `queue-mark-spans.jsonl` 将为空并直接触发 `host queue evidence is missing recorder boundaries` 失败。
   - **强制前置步骤**：Layer 3 实测前，须在测试镜像中通过 `src/probes/ascend/profiler/install.sh`（使用与已装 wheel `torch_npu/version.py` `git_version` 一致的本地缓存 `PROLOGUE_TORCH_NPU_SRC` 或构建期拉取）**完整构建并安装 patched `libnpu_profiler.so`**，同步离线重编新版 `src/probes/{ascend,pytorch}` `.so` 覆盖 `/opt/prologue/lib/` 并按正式 Dockerfile allowlist 重装新版 `prologue` Python collector；启动 4 组实测前先记录 `libnpu_profiler.so` 与 `libprologue_ascend_observer.so` 的 ELF 身份与 `readelf -W --dyn-syms` 两端匹配符号，并跑通最小 `queue-mark-spans.jsonl` 冒烟确认回调生效。

---

## 5. 分步实施顺序（给 Step 4 实现者 `p3-impl-gpt-r1` 的路线图）

为降低返工与大范围冲突风险，按依赖层次分 **5 个原子可验证步骤** 推进：

- **Step A：`core/graph/` Zero-JSON 领域重构与 `graph_io.{hpp,cpp}` 抽离**
  1. 重构 `state.{hpp,cpp}`、`types.{hpp,cpp}`、`observation.{hpp,cpp}`、`graph.{hpp,cpp}`、`projection.{hpp,cpp}`、`dependency_order.hpp`，引入强类型 `PackedSlice`、`ProjectionEvidence`、`uint8_t` 枚举，清零领域头 `<nlohmann/json.hpp>`。
  2. 新建 `core/graph/graph_io.{hpp,cpp}` 承接全部 JSON/yyjson 编解码与 `action_layout`/`action_host_tails`。
  3. 同步更新 `src/engine/CMakeLists.txt` 及 Phase 4 外部调用点的最小 `graph_io.hpp` 适配。
  4. **步骤门禁**：`prologue-modeling:ubuntu24.04` GCC 13.3 Release + Debug ASan/UBSan 全量零告警编过；`prologue_performance_tests` 全绿；Zero-JSON 头检查脚本通过。

- **Step B：因果 Host 异步发射聚合、特征去噪与离线图单测**
  1. 实现 `core/graph/coarsen.{hpp,cpp}` 并接入 `CoarseProjection::project` 末尾（实现 §2.1 全部 8 条规则 + `work_bursts`/`folded_events` 最终索引证据，保证有无 `--evidence` 结构一致）。
  2. 修复 `core/performance/work_features.cpp`（切断 `WorkKind::Host` 继承设备 KV-read 特征轴）。
  3. 编写 `core/graph/tests.cpp` 并接入 CTest (`prologue_graph_tests`)；同步更新 `verification/core/source.py`（`SourceEvidence`）与 `sglang/acquisition/host_samples.py`。
  4. **步骤门禁**：`ctest` 全绿；在 7 组真实多拓扑图上重跑 `prologue project --evidence`、`prologue templates`、`Timeline` 队列接受/wait 前沿核验、`ActionExtraction` 与 `SourceEvidence` 全绿。

- **Step C：`src/probes/` GCC 11.4 安全硬化与同一代际无锁并发重构**
  1. 硬化 `native_calls.cpp`（保持供应商原型、短路空 `dlsym`、保留结构模式 warmup `lifecycle`）、`runtime_timing.{hpp,cpp}`（`session_epoch` + `seq_cst` Dekker 无锁协议）、`thread_activity.cpp`（`poll()` 修复 + `UniqueFd` + 入口组合校验 + 推导类型 `atomic_ref`）、`gloo_timing.cpp`（保持 Gloo C++ 原型、`prologue_gloo_capture` 返回 `int`）、`weight_storage.cpp`、`profiler/install.sh` 与两份 `CMakeLists.txt`。
  2. 编写 `src/probes/ascend/tests/runtime_timing_test.cpp`（3 组可控屏障交错测试 + 8 线程压测）。
  3. **步骤门禁**：在 `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4）离线编出 `libprologue_ascend_{observer,weights}.so` 与 `libprologue_gloo.so` 零告警；在 `prologue-modeling:ubuntu24.04`（GCC 13.3，启用 `PROLOGUE_PROBE_TESTS_ONLY`）用 **TSan** 与 **ASan+UBSan** 跑通 `runtime_timing_test`。

- **Step D：`integrations/{platforms,runtimes}/` 全闭环现代化、分段时钟与双模采集**
  1. 抽出纯核 `ascend/clock.py`（`HostClockCalibration` + `HostCounter` + `AscendClock`，保留 `DeviceCalibration` 在 `common/observation.py`），瘦身 `trace_store.py`，折并 `abi/` 与 `analysis/boundaries.py`，整并 `reference/` 为 `recording.py` + `verification.py`（`release_evidence` 适配 `folded_events`）。
  2. 全面强类型化并去冗余防御：`analysis/*`、`host/*`（`HostCuts.duration(..., sub_intervals=...)` 与单参 `ObservedServices.host_service(piece)` 均支持 `work_bursts`）、`runtime/{profiling,sampling}.py`（实现 `AscendLightweightProfile`、单解码边读取成对 raw `OP_MARK` 与周期 checkpoint `HostClockCalibration`）、`runtimes/pytorch/{shared,capture,control}.py`（对齐 `prologue_gloo_capture` 返回码）。
  3. 最小接线 `--performance-timing` 到 `common/interfaces.py`、`host/cli/commands/capture.py`、`sglang/acquisition/bindings.py`、`sglang/observation/{entry,native_session,plugin,host_timing}.py` 并同步更新 `docker/images/sglang/Dockerfile`。
  4. 编写纯 Python 单元测试（覆盖 `HostClockCalibration` 分段仿射、非线性漂移误差、负权重外推与定向舍入、`HostCuts` / `ObservedServices` burst 活跃时长与 `unavailable` 空隙避让、类型化 `trace_store`、`CpuProtocolWork` 与 `SourceEvidence`）。
  5. **步骤门禁**：`ruff check` 零告警；Python 3.11 & 3.12 全量 `py_compile` + import（含无 `torch_npu` 环境的 `control` 隔离验证）+ 新增 Python 单测全绿。

- **Step E：三层全量验证、Patched Profiler ELF 核验与真实 910B 四组实测**
  - 按 §6 执行 Layer 1 → Layer 2 → Patched `libnpu_profiler.so` + observer ELF/冒烟核验 → Layer 3 同口径 4 组实测，收集客观可复现数据，准备 Step 5 独立审查。

---

## 6. 分层验证与客观验收计划

### 6.1 Layer 1：纯 CPU 离线构建、静态分析与内存/并发安全门禁（`--runtime runc --network none`）

| 验证项 | 执行环境与命令 | 客观通过标准 |
| :--- | :--- | :--- |
| **C++23 引擎双构型编译** | `prologue-modeling:ubuntu24.04`（GCC 13.3）：Release + Debug (`-fsanitize=address,undefined -fno-omit-frame-pointer`)，全警告开启 | 0 error、0 warning；`prologue`、`prologue_local_graphs`、`prologue_performance_tests`、`prologue_graph_tests` 全部生成。 |
| **Zero-JSON 领域头传递门禁** | 静态 grep 检查 + 对 7 个领域头执行 `g++ -std=c++23 -x c++ -E -H` 检索 `nlohmann/json.hpp`（与 Phase 2 门禁同口径） | `core/graph/{dependency_order,state,types,observation,graph,coarsen,projection}.hpp` 对完整 `nlohmann/json.hpp` 的直接与传递包含数均为 **0**；仅 `core/graph/graph_io.hpp` 允许包含。 |
| **Native Probes GCC 11.4 编译** | `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4 + `--runtime runc --network none`）：CMake 编译 `src/probes/ascend`（observer + weights）与 `src/probes/pytorch`（gloo）；另核验 `dumper.patch` + `libnpu_profiler.so` 构建配置 | 0 error、0 warning；产出 `libprologue_ascend_{observer,weights}.so` 与 `libprologue_gloo.so`，验证无 `<format>`/`<expected>` 依赖且与供应商 `<acl/acl_rt.h>` / arm64 perf UAPI 完全兼容。 |
| **同一代际无锁探针 TSan / ASan 验证** | `prologue-modeling:ubuntu24.04`（GCC 13.3，`-DPROLOGUE_PROBE_TESTS_ONLY=ON`）：以 `-fsanitize=thread` 及 `-fsanitize=address,undefined` 分别编跑 `runtime_timing_test` | 3 组可控屏障交错测试（读到 `Timing` 未占槽、旧代 API 跨 `stop/start` 返回、线程退出与 `stop` 并发）逐代精确通过；8 线程压力测试 TSan 0 data race、ASan/UBSan 0 leak / 0 UAF / 0 UB。 |
| **引擎 CTest 全量测试** | `ctest --output-on-failure`（Debug ASan/UBSan + Release） | `prologue_performance_tests` 与 `prologue_graph_tests` 100% 通过，覆盖真实 `Timeline` 队列接受与 wait 前沿等价（含跨线程 wait、零时长同时间戳重排、无 timed work 命令、前一 invocation 排队命令）、两任务 pre-launch 与 post-launch 回归、联合无环与 `ActionExtraction` 切图、固定测量窗 `execute`、`--evidence` 结构一致、`work_bursts`/`folded_events` 往返与 `WorkKind::Host` 特征去噪。 |
| **Python Lint、双版本语法与单测** | `ruff check src/python/prologue/integrations/platforms src/python/prologue/integrations/runtimes` + Python 3.11（sglang 镜像）与 3.12（modeling 镜像）`py_compile` + `unittest`（`clock.py`、`alignment.py`、`services.py`、`trace_store.py`、`pytorch/shared.py`、`source.py`） | `ruff` 0 告警；双版本 `py_compile` 0 错；`control` 镜像无 `torch_npu` 且无 `pytorch.capture` 条件下可洁净导入 `runtimes.pytorch.control`；全部 Python 单测绿。 |

### 6.2 Layer 2：多拓扑离线因果聚合、代价身份复核与长窗漂移回归（`--runtime runc --network none`）

1. **7 组真实多拓扑图全流程回归**（固定每行 `facts` 精确路径、输入 SHA-256、基线与新版引擎 SHA-256，以及 host `StreamWait` vs elided device wait 细分计数）：
   - 运行新版 C++ `prologue project <facts> <graph>` 与 `prologue project <facts> <graph> --evidence` → 核验有无 `--evidence` 产出的图结构（`events`/`work`/`edges`/`scopes`）**逐项一致**；
   - 运行 C++ `prologue templates` 提取模板并核验 `ActionExtraction` 零报错；
   - 运行独立检验脚本核验以下**硬门禁**：
     - 图严格无环且通过 `CoarseGraph::validate()`；
     - 全部 `StreamWait` 快照与逐命令队列接受前沿在真实 `Timeline` 下与非聚合基线 **100% `EXACT_MATCH`**；
     - 任一含 `Signal+Submission` 的 elided wait 保持原提交线程与 counter 端点（`StreamEffects.inspect_elided_waits` 通过）；
     - `SourceEvidence.validate_mapping()` 通过；
     - 合并后的 Host burst 活跃服务时间（同时覆盖 `ObservedServices.host_service` 与 `HostCuts.duration(..., sub_intervals=...)` 两条消费链）与合并前子区间之和误差为 `0 ns`（精确守恒）；
   - **客观记录观察值**：如实记录各拓扑的 Events / Work / Host / Edges 压缩倍数（作为观察指标，绝不设为刚性通过门槛）。
2. **新聚合图代价身份重跑与基线对照**：
   - 在同一套聚合图上端到端重跑 `templates → work-identities → samples → fit`（因聚合与 `work_features.cpp` 去噪共同改变了 Host work 身份），分别报数新生成的私有 Host 样本数与剩余缺口；
   - 保留 Phase 2 已封存的预测产物作为不动基线（Phase 2 终审已披露旧实图约 98.4% 为未标注私有 `host_interval / config_residual`）。
3. **合成长窗时钟漂移压测（纯 Python 单测）**：
   - 构造 60 s、180 s、600 s 含线性与**注入非线性**晶振漂移（±15 ppm 至 ±50 ppm，总漂移达 3–30 ms，旧 2 点校准必挂）的模拟成对 `OP_MARK`（start+end raw counter）与 `queue-mark-spans` 序列；
   - 验证 `HostClockCalibration`（2 s checkpoint）零异常完成校准，验证：(a) 分段仿射模型对线性漂移的精确括号界；(b) 非线性漂移注入下的独立真值误差分布与单调序 100% 保持；(c) 边界外推负权重自动交换上下界与显式外推越界拒绝；(d) `recorder_intervals` 有方向 `ceil`/`floor` 整数舍入；(e) `_syscnt_enable=False` 的显式分支行为。

### 6.3 Layer 3：真实 Ascend 910B 同口径四组实测与端到端回归（`--runtime ascend`）

- **前置 ELF 与安装态门禁**：在重编后的测试镜像（含新版 `libprologue_ascend_{observer,weights}.so`、`libprologue_gloo.so`、patched `libnpu_profiler.so` 与按 `sglang/Dockerfile` allowlist 安装的 Python collector）上，先记录 ELF SHA-256 与 `readelf -W --dyn-syms` 确认 `libnpu_profiler.so` 与 `libprologue_ascend_observer.so` 两端弱/强符号闭合，再做最小 `queue-mark-spans.jsonl` 冒烟确认。
- **统一测点与实验口径**：使用本地 2 张空闲 Ascend 910B3（如 NPU 0–1），模型 `/models/Qwen3-8B`（TP2），**复用 Phase 1 相同工作负载、热身与重复口径**。四组实测在**同一请求时延测点定义**下计量（统一记录 workload 驱动侧实际提交至首/末 token 发布的 TTFT / scheduler TTFT / TPOT / E2E 与输出 token 完整性，避免拿不同测点比较观察开销；报告原始测点、产物字节数与各次波动）：
  1. **Run 1 — 无插桩真值基线**（`--latency-only`，`LD_PRELOAD=""`）：获取无探针干扰的真实请求时延与吞吐基线。
  2. **Run 2 — Full Structural Mode**（默认全量采集，启用新版安全硬化探针 + `TorchDispatchMode` + `CPU+NPU Level1` + 设置 `PROLOGUE_NATIVE_RUNTIME_DIR`）：记录同口径请求时延（若存在 rank replay 则标明对应实际执行窗口）与落盘体积，并走完整离线链路（`export` → `AscendObservation` → 新版 `prologue project --evidence` 聚合 → `prologue templates` → `SourceEvidence` + `StreamEffects` + `NativeEffectEvidence` 独立结构核验）确认全链路无损贯通。
  3. **Run 3 — Lightweight Performance Mode**（新增 `--performance-timing`，保留 observer 供时钟采样但置 `Observation::Off` 且不设 `PROLOGUE_NATIVE_RUNTIME_DIR` + 零 `TorchDispatchMode` + NPU-only `Level0` + 周期 `HostClockCalibration` + `BatchTiming`）：验证**零结构/SQ 生命周期 JSONL、零 `dumper.patch` per-mark 回调、NPU-only `Level0` 实际导出 kernel/HCCL 字段并经轻量读回路径产出设备耗时**，并客观报告相对 Run 1 与 Run 2 的延迟失真与落盘字节观察值。
  4. **Run 4 — Hardened `--host-timing` 长窗实测**（启用同一代际无锁 `ThreadTimingBuffer` + patched `libnpu_profiler.so` + 2 s 周期 `HostClockCalibration` + 延长采样窗口）：验证无锁热路径稳定性、`queue-mark-spans.jsonl` 完整落盘、零时钟校准崩溃、`HostCostSamples` 经 `HostCuts.duration(..., sub_intervals=...)` 与 Run 2 聚合图 `work_bursts` 精确对齐产出干净的 Host burst 样本，并将 Run 4 的采样资格统计独立列出。
- **硬门禁 vs 客观观察值纪律（`swarm-workflow.md` §4.1）**：因果正确性、测量完整性、无竞态/无崩溃、原生工作负载等价性作为**硬门禁**；压缩倍数、延迟降幅与落盘降幅作为**客观观察值**如实汇报，绝不硬编码倍率、残差补偿表或看指标调特例。

---

## 7. 向 Phase 4 的交接契约

Phase 3 封版时向 Phase 4（`src/engine/` 剩余 100% C++ 闭环：`core/{contracts,templates,serving}/`、`adapters/`、`tools/`）交付以下稳定边界：

1. **已锁定的 `core/graph/` 领域与 I/O 边界**：
   - `core/graph/{dependency_order,state,types,observation,graph,coarsen,projection}.hpp` 均已实现直接与传递 Zero-`nlohmann/json.hpp`，唯一 JSON 入口固定在 `core/graph/graph_io.{hpp,cpp}`（含 `ActionLayout`/`action_layout` 与 `HostTail`/`action_host_tails`）；
   - `CoarseProjection::project` 恒输出经过因果 Host async burst 聚合且通过 `validate()` 的图，附带强类型 `ProjectionEvidence`（含 `work_bursts` 与 `folded_events`），且带/不带 `--evidence` 输出图结构严格一致。
2. **明确留给 Phase 4 继续清理的过渡接缝**（本阶段刻意不越界修改）：
   - 领域头仍通过 `<nlohmann/json_fwd.hpp>` 承接 3 处 opaque payload（`CoarseGraph::environment`/`NativeObservation::environment`、`ScopeInfo::work`、`ScopeInfo::bindings` 均为 `std::shared_ptr<const nlohmann::json>`）以及 `core/contracts/expression.hpp` 的 `Expression` 接口，待 Phase 4 在 `core/contracts/` 与 `core/templates/` 强类型化后彻底移除；
   - `graph_io.hpp` 中为 `core/templates/` 保留的 `admitted_members`/`member_parameters` 过渡 helper 待 Phase 4 替换为强类型 batch/member 契约；
   - `core/serving/execution/timeline.cpp` 与 `core/templates/` 内部结构现代化与防御精简由 Phase 4 完整接管。
3. **明确留给 Phase 5/6 的 Python 边界**：
   - `common/`（含保留原归属的 `common/observation.py:DeviceCalibration`）、`frameworks/sglang/`、`host/`（Phase 5）与 `verification/`、`example/`（Phase 6，含 `verification/fixed/` 退场与 `ascend/reference/` 进一步评估）均保持职责边界清晰，仅保留 §4.2 所列的最小必要兼容适配。
