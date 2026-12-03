# Phase 5 执行计划（定稿）：验证层与公开示例彻底清场重建

**窗口**：`2026-12-02_physics_modeling_and_modernization`  
**基线提交**：`a320e4f`（分支 `physics-modeling-and-modernization`）  
**负责闭包**：`src/python/prologue/verification/`（56 文件 / 13,520 行）+ `example/`（9 文件 / 1,998 行）+ `src/python/prologue/host/cli/commands/verify.py`（1 文件 / 160 行），合计 **66 文件 / 15,678 行**  
**遵循宪法**：[AGENTS.md](../../../../AGENTS.md) · [swarm-workflow.md](../swarm-workflow.md) §4 四层宪法 · [phase-5-verification-examples-rebuild.md](../phases/phase-5-verification-examples-rebuild.md) · `python-dev` / `codebase-design` / `ponytail`

---

## 一、第一层（Big Picture）：顶层架构与双主线收敛

### 1.1 系统定位与双主线抽象

Prologue 的核心护城河在于**无卡运行原生推理框架控制面（SGLang）+ 自动投影因果执行图 + 时间线动态闭环驱动**。围绕这一本质，验证层收敛且仅收敛为两条正交、科学诚实的主线，外加 `example/coarse_graph/` 中 3 个极简常青示例：

1. **结构保真主线（`prologue verify structure`）**——当时间线由实测执行条件驱动时，无卡控制面 + 模板展开 + C++ 时间线引擎是否忠实复现了真机多卡执行结构？
   - 完整覆盖 **TP / EP / PP（含 Gloo CPU P2P）/ PD（Prefill/Decode 分离通知与远端 KV 池）**四大并行拓扑；
   - 聚焦四项真正跨运行的观测事实，彻底剥离影子引擎与兄弟猜忌自审：
     1. **动作身份与 1-to-1 配对**：通过 `condition_used`（`operation == "action"` 的 `source["scope"]`）精确 1-to-1 配对原生 `(rank, native_scope)`（缺 `condition_used` 时兜底唯一已锚定 `logical_key`），校验无漏无多、无 `rejected_layout`、执行完整终结（`ended`、`terminal_records == 1`、声明事件全部完成）；
     2. **展开内容与动作内边界签名**：逐配对动作比对 `GraphContents.snapshot()`（scope 树、相对 storage/channel/resource 别名、ports/tensors、KV/slot 访问、通信描述与工作多重集）与 `BoundarySignature`（命名边界前驱位图 + 按资源组归类的 work 放置）；
     3. **全 rank 配对边界因果偏序**：将双方全卡因果 DAG 经 `GraphProjection` 无损投影至已配对命名边界，校验事件别名划分一致与双向最小覆盖可达等价（含 `witness` 诊断路径）；
     4. **请求结果、外部输入投递与控制查询结果**：比对已配对动作的 `progress`/`publication`、各实例外部 `request_ingress` 接收轮次与时间，以及已配对非时钟 `state_query` 返回值（~18 行直接值比对，零自审）。
   - 保留单阶段 `--compare-only`（配 `--graphs` 与 `--execution`）离线直比模式，复用完全同一套纯核 `compare_structure()`，支持在纯 CPU 容器内快速复核 TP2 / PD / PP3 轨迹。

2. **独立自主盲测主线（`prologue verify autonomous`）**——零真机时序喂入的前提下，由独立物理成本模型驱动的自主预测，相对独立无插桩真机参考（`--latency-only`）的端到端延迟与吞吐精度如何？
   - 严守训练/评估隔离：同时核查模板 `recordings` 与 Phase 2 v2 `costs.json`（兼顾 `sources`/`sample_recordings` 以及 `primitive_sources`/`primitive_training` 溯源）；
   - 双执行模式：支持**在线预测**（经 `PredictionOptions` 透传 `--extrapolation`、`--max-extrapolation-ratio`、`--topology-context`）与**离线 `PredictionSeal` 密码学封印核验**（`--sealed-prediction`）；
   - 严格准入真机参考：仅接受 `joint_execution` 且纯 `--latency-only` 采集（显式拒绝 `host_timing`、`batch_timing`、`performance_timing`、`service_reference`、`attention_sites`）、无 `specialization_loads`、输入/会话一致、到达时刻与提交序未篡改；
   - 输出逐请求 TTFT / TPOT MAPE、P95 TTFT 与 tokens/s 吞吐误差，并从预测 `result.json` 透出紧凑的 `extrapolation` 摘要（不倾倒原始大体积 `axes` 明细）。

### 1.2 目标数据流全景

```text
                       prologue verify (verify.py — 单阶段 argparse，零 configure=)
                          │                                        │
         ┌────────────────┴────────────────┐      ┌────────────────┴────────────────┐
         ▼                                 ▼      ▼                                 ▼
 [verify structure]                               [verify autonomous]
  ├─ (--compare-only) 直入 compare_structure       1. ReferenceRecording 模板 + v2 成本隔离检查
  └─ 全流程：                                      2. 预测获取：
     1. ReferenceRecording 输入一致性 + 模板隔离      ├─ 在线：PredictionProcess(--costs, 可选外推/拓扑)
     2. NativeCase.load(capture, graphs)              └─ 离线：PredictionSeal.read(seal, input, deploy, release)
        ├─ Per-rank GraphContents + ActionIdentity 3. qualify_reference(纯 --latency-only, 无特化加载, 序一致)
        ├─ 跨卡 model comm / PD / PP(Gloo) 因果边   4. NativeLatencyMetrics 读取 instances/*/latency.json
        └─ 联合全卡 CausalIndex + DeviceCalibration 5. compare_request_metrics + 紧凑 extrapolation 摘要
     3. extract_execution_inputs()                    ──▶ result.json
        ├─ C++ `action-layouts` 获取精确布局
        ├─ realize_clocks() 纯 stdlib O(V+E) 钳位
        └─ 写出 execution-inputs.json (services: [])
     4. PredictionProcess(--execution-inputs --trace)
     5. compare_structure(case, execution.jsonl)
        ──▶ comparison/actions.json + result.json
```

### 1.3 关键架构决策与实时基线实证依据

1. **纯 stdlib O(V+E) 两遍拓扑钳位 `realize_clocks()`（取代 503 行 `scipy`/`sympy` LP）**
   - **物理与引擎约束**：`capture project` 以 `DeviceCalibration` 中点线性插值写入设备事件 `time_ns`（逻辑省略的等待事件为 `None`）。在 `m1-tp2` 实测中，Host→Device `submission` 边存在最大 `6,396 ns` 的名义倒挂（完全落在 ~20–40 µs 标定窗内）；而 C++ `Timeline::schedule()`（`src/engine/core/serving/execution/timeline.cpp:308`）对点窗 `[t, t]` 严格要求 `ready_ns <= latest_ns`。
   - **精确算法（~35 行纯标准库）**：对已拓扑排序的全 rank 联合 `CausalIndex`（含可选负号 CPU protocol 点 `cpu_times`）：
     1. **初始化**：Host/非 `stream` 节点与 `cpu_times` 节点设 `lo = hi = nom = raw_ns`；Device `stream` 节点（`time_ns is not None`）设 `nom = time_ns`、`lo, hi = clocks[rank].bounds(time_ns)`；未测逻辑边界（`time_ns is None`）设 `nom = None, lo = 0, hi = INF`。
     2. **逆拓扑遍（Pass 1）**：`hi[u] = min(hi[u], min_{u->v} hi[v])`，将下游截止时间反传至全部上游（穿透 `None` 节点）。
     3. **正拓扑遍（Pass 2）**：维护每个节点从前驱传播来的下界 `lower[v]`；对节点 `u` 取 `cur_lo = max(lower[u], lo[u])`，若 `cur_lo > hi[u]` 则存在真实物理因果冲突并显式 `raise ValueError`；若 `nom[u] is not None`，令 `assigned[u] = min(max(nom[u], cur_lo), hi[u])` 且 `out_lo = assigned[u]`，否则（`None` 逻辑节点）不写入 `assigned` 但令 `out_lo = cur_lo` 继续向下游传播 `lower[v] = max(lower[v], out_lo)`（**关键正确性细节**：确保跨 `None` 节点的传递边 `u -> None -> v` 同样满足 `assigned[u] <= assigned[v]`）。
   - **实时基线实证（`a320e4f`，`prologue-modeling:ubuntu24.04` 零 `scipy`/`sympy`）**：
     - `m1-tp2`：`170,922` 节点（含 `2` 个 `None`）、**0 冲突、0 倒挂边**，仅微调 `1,496` 点（最大 `6,396 ns`）；
     - `m2-pd`：`118,307` 节点、`0` 冲突、`0` 倒挂边、`0` 偏移；
     - `m2-pp3`：`124,831` 节点（含 `296` 个 `None`）、**0 冲突、0 倒挂边**、`0` 偏移。

2. **Layout 模式直出 `services: []`，彻底移除 `*-facts.json` 与 `ascend/reference/` 依赖**
   - 经核验 C++ `execution_inputs.cpp:78-97`、`timing.cpp:14-53`、`timeline.cpp:196-209` 与 `communication.cpp:40,98`：严格 layout 模式下每个可测事件已有精确点窗 `[t, t]`，`services: []` 使 `work_ns` 为 `nullopt`（delay 0），事件仍精确于 `t_finish` 完成，与传入 `measured_service_pairs` **纳秒级完全等价**。由此彻底移除 `*-facts.json` 读取，连同移除 `device_coordinates`/`device_effects` 后，完全切断对 `platforms/ascend/reference/` 的所有引用。

3. **静态导入切断 `route()` 与 `sglang/acquisition/reference.py`；修正 Phase 3 后 PP Gloo 契约**
   - 经在 `prologue-modeling:ubuntu24.04`（无环境变量、无 PyTorch）实测：直接静态导入 `CaptureInput` / `ServingInput`（`prologue.integrations.frameworks.sglang.shared.configuration`）与 `CpuTransfer`（`prologue.integrations.runtimes.pytorch.shared`）完全成功，彻底解除 `verification/` 对 `integrations/bindings.py`（`route()`）与 `sglang/acquisition/reference.py` 的全部耦合；
   - **实证修正（重要）**：`a320e4f` 中 `runtimes/pytorch/shared.py` 已在 Phase 3 重构为 `ProtocolWorkRecord` / `TransportPost`，旧 `cpu_protocol.py` 调用的 `.transport()` / `.ready_window()` / `.post_operations()` 已不存在。PP Gloo 抽取应直接读取 `protocol/rank-{r}.json` 中的 `post.get("transport")`（`post_raw_ns` 与 `completion_raw_ns: [begin, end]`），用 `begin = max(comp[0], last_post)`、`end = min(comp[1], consumed_end)`（若有 `consumed`）直接计算就绪窗，并用 `CpuTransfer.identity` 归一化 `cpu_transfer` 身份。
   - **PP3 预测侧非流内点保真（重要）**：`m2-pp3` 的 `execution.jsonl` 包含 `80` 条 `event is None` 的非流内（`in_flow == False`）`native_protocol` `post`/`consumed` 记录（其中 `50` 条位于首个动作之后）。`compare_structure()` 用 ~18 行维护 `last_cpu[rank]`，为 `event is None` 的 `post`/`consumed` 分配负号点并与对端相连，即可保证 PP3 全卡因果偏序零误报。

4. **为 Phase 6 / 7A / 7B / 8 释放无兼容收割条件（本阶段零越界）**
   - 清场完成后，`replay`、`prologue_local_graphs`、`platforms/ascend/reference/`、`--service-reference`、`sglang/acquisition/reference.py`、`local_core` 在验证层与示例中的引用全部归零，留待对应 Phase 一步收割。

---

## 二、第二层（高门槛删减）：零历史兼容删除总账与 66/66 逐文件处置表

### 2.1 高门槛删除清单（整块清除，零兼容壳）

1. **废弃验证轨道、CLI 子命令与模式开关**：
   - `verification/fixed/` 全包（8 文件 / 2,418 行）及 `verify fixed-graph`（含 `--work-groups`）；
   - `verify source`（含 `--from-session`、`--cache`）、`verify envelope`、`verify inputs`、`verify local-graphs`；
   - `verify structure --peer-handoffs` 与 `--details`（固定每类保留至多 10 条代表样例，删除 `actions.md` 散文生成）；
   - `verify autonomous --metrics-only`、`--schedule-diff`、`--details`（连同 `detailed_boundaries`、`publication_marks`、`FixedPublications`）。
2. **纯兄弟猜忌自审模块**：
   - `core/source.py`（724）、`core/source_cache.py`（98）、`structure/consumed_inputs.py`（382）、`structure/execution_times.py`（73）、`core/pd_payload.py`（345）、`core/batch_sync.py`（115）、`core/metadata.py`（80）、`core/cpu_payloads.py`（55）、`core/pd_prediction.py`（277）、`structure/state_values.py:StateValueComparison`（202）、`core/action_identity.py:QueryResults` 自审主体（168）、`core/actions.py:validate_*`/`native_communication`（~320）、`core/graph_contents.py:declared_control`/`control_key`/`structure_key`/`serial_tails`/`completion_boundaries`/`host_tails`/`boundary_event`/`invocation_bindings`。
3. **冗余影子模拟器与多余抽象**：
   - `structure/stream_queues.py`（140）、`core/resource_effects.py`（421）、`core/state.py`（262）、`core/state_lifetime.py`（344）、`core/pd_polling.py`（228）；
   - `core/source_clock.py`（503，彻底删除 `scipy`/`sympy` LP）、`core/adapters.py`（36）、`structure/checks/`（3 文件 / 45）、`runner.py`（43）、`engine.py:ReportBuilder` 与 `ActionOrderComparison.compare_repeated` / `CausalIndex.frontiers`。
4. **过时历史示例脚手架（`example/` 整删 6/9 文件，1,786 行）**：
   - 删除 `acceptance.py`、`benchmark_speedup.py`、`benchmark_stage2.py`、`holdout.py`、`matrix.py`、`prepare_matrix.py`。

### 2.2 全闭包 100% 逐文件处置台账（66 / 66 文件，基线 `a320e4f`）

#### A. `src/python/prologue/verification/`（56 文件 / 13,520 行 → 扁平 8 生产文件 + 1 单测文件）

| # | 原路径（`verification/...`） | 原行数 | 处置 | 目标落点 / 删除理由 |
| :-: | :--- | --: | :---: | :--- |
| 1 | `__init__.py` | 0 | **REWRITE** | 导出双主线公共入口（`VerificationStatus`, `StructureVerification`, `AutonomousVerification`, `PredictionSeal`, `compare_structure`） |
| 2 | `engine.py` | 453 | **DELETE** | 图算法/签名/投影/`ContextValues`/`TraceReader` 精简迁入 `causal.py`；`FindingLedger` 迁入 `common.py`；删 `ReportBuilder`/`frontiers`/`measured_dependencies` |
| 3 | `runner.py` | 43 | **DELETE** | 仅服务 2 个类的浅继承壳，由 `common.py` 组合替代 |
| 4 | `autonomous/__init__.py` | 0 | **DELETE** | 拍平目录，消除子包 |
| 5 | `autonomous/autonomous.py` | 124 | **DELETE** | 重建至 `autonomous.py`（补齐外推/拓扑透传与 `extrapolation` 摘要） |
| 6 | `autonomous/latency_metrics.py` | 176 | **DELETE** | 删 `detailed_boundaries` 与 `compare_publications`；仅留 `--latency-only` 标尺读取并入 `autonomous.py` |
| 7 | `autonomous/schedule.py` | 178 | **DELETE** | 退役 `--schedule-diff` |
| 8 | `autonomous/seal.py` | 50 | **DELETE** | 升级强类型 `SealedPrediction` + `PredictionSeal` 并入 `autonomous.py` |
| 9–16 | `fixed/{__init__,fixed_boundaries,fixed_context,fixed_graph,fixed_reference,fixed_services,fixed_timeline,host_queues}.py` | 2,418 | **DELETE** | 整包删除废弃 `fixed-graph` 轨道（8 文件） |
| 17 | `core/__init__.py` | 284 | **DELETE** | `RecordedSubmissions`/`ReferenceRecording` 迁入 `common.py`（兼容 v2 `costs.json`）；`compare_request_metrics` 迁入 `autonomous.py`；删 `FixedPublications`/`publication_marks` |
| 18 | `core/action_identity.py` | 273 | **DELETE** | 删 `QueryResults` 自审；精简 `ActionIdentity` 迁入 `contents.py` |
| 19 | `core/action_order.py` | 207 | **DELETE** | 删 `compare_repeated`；`RankedBoundaries`/`ActionBoundaries`/`compare_boundary_order` 迁入 `contents.py` |
| 20 | `core/actions.py` | 403 | **DELETE** | 删全部 `validate_*` 与 `native_communication`；仅留索引与 `bind_pipeline_placements`（~35 行）并入 `contents.py` |
| 21 | `core/adapters.py` | 36 | **DELETE** | 彻底拆除 `route()` 与 `ascend/reference` 桥接，改静态导入 |
| 22 | `core/batch_sync.py` | 115 | **DELETE** | 纯兄弟猜忌自审 |
| 23 | `core/connections.py` | 386 | **DELETE** | 删数据/信号/导出自审；~25 行跨卡模型通信边抽取并入 `case.py` |
| 24 | `core/cpu_payloads.py` | 55 | **DELETE** | 纯兄弟猜忌线载几何自审 |
| 25 | `core/cpu_protocol.py` | 624 | **DELETE** | 删 500+ 行协议自审；~70 行 PP Gloo 原生提取与就绪窗计算（适配 Phase 3 `transport` 字典）并入 `case.py` |
| 26 | `core/device_communication.py` | 427 | **DELETE** | 删 400 行自审；频道拓扑配对并入 `case.py` |
| 27 | `core/envelope.py` | 65 | **DELETE** | 退役 `verify envelope` |
| 28 | `core/graph_contents.py` | 355 | **DELETE** | 删 `declared_control`/`control_key`/`structure_key`/`serial_tails`/`host_tails`/`completion_boundaries`/`boundary_event`/`invocation_bindings`；核心 `GraphContents` 并入 `contents.py` |
| 29 | `core/ingress.py` | 231 | **DELETE** | 删 `attempts`/`compare_reads` 自审；原生 `input` 抽取与非空接收轮次比对分别并入 `case.py` 与 `structure.py` |
| 30 | `core/metadata.py` | 80 | **DELETE** | 纯兄弟猜忌自审 |
| 31 | `core/native_case.py` | 333 | **DELETE** | 重建为扁平 `case.py`（零自审、零 `*-facts.json`、零 `ascend/reference`） |
| 32 | `core/pd_payload.py` | 345 | **DELETE** | 纯采集侧字节矩形自审 |
| 33 | `core/pd_polling.py` | 228 | **DELETE** | 冗余影子 SGLang 轮询状态机 |
| 34 | `core/pd_prediction.py` | 277 | **DELETE** | 纯兄弟猜忌 PD 通知自审 |
| 35 | `core/protocol.py` | 359 | **DELETE** | 删 300 行区间/读自审；~45 行 PD 通知窗与原生因果观察边抽取并入 `case.py` |
| 36 | `core/resource_effects.py` | 421 | **DELETE** | 冗余影子 KV/slot/前缀树模拟器 |
| 37 | `core/source.py` | 724 | **DELETE** | 退役 `verify source` 及 SDK/粗化自审 |
| 38 | `core/source_cache.py` | 98 | **DELETE** | 仅服务 `verify source` |
| 39 | `core/source_clock.py` | 503 | **DELETE** | 整删 `scipy`/`sympy` LP；由 `causal.py` ~35 行 `realize_clocks()` 替代 |
| 40 | `core/state.py` | 262 | **DELETE** | 冗余影子物理页/槽别名追踪 |
| 41 | `core/state_lifetime.py` | 344 | **DELETE** | 冗余影子内存冲突检测 |
| 42 | `structure/__init__.py` | 0 | **DELETE** | 拍平目录，消除子包 |
| 43 | `structure/action_report.py` | 137 | **DELETE** | 删除 `actions.md` 散文与 15 项自审汇总；JSON 直接在 `structure.py` 落盘 |
| 44–46 | `structure/checks/{__init__,pd_readiness,termination}.py` | 45 | **DELETE** | 删除多余 `contributions` 插件机制；1 行 `terminal_records != 1` 内联至 `structure.py` |
| 47 | `structure/compare_actions.py` | 374 | **DELETE** | 剔除 10+ 套自审后重建核心 4 项比对至 `structure.py` |
| 48 | `structure/consumed_inputs.py` | 382 | **DELETE** | 382 行 C++ 自审 → 6 行 `condition_used` 作用域配对并入 `structure.py` |
| 49 | `structure/execution_inputs.py` | 367 | **DELETE** | 删 `--peer-handoffs`/非 layout 分支/`facts.json`；精简为 `inputs.py` |
| 50 | `structure/execution_times.py` | 73 | **DELETE** | 纯兄弟猜忌 C++ 时钟自审 |
| 51 | `structure/invocations.py` | 268 | **DELETE** | 删结构类与重复调用统计；1-to-1 配对与快照/签名比对并入 `structure.py` |
| 52 | `structure/local_graphs.py` | 186 | **DELETE** | 退役 `verify local-graphs`；被拒布局的局部快照差异（~15 行）并入 `structure.py` |
| 53 | `structure/state_values.py` | 293 | **DELETE** | 删 `StateValueComparison`；~30 行 `progress`/`publication` 比对并入 `structure.py` |
| 54 | `structure/stream_queues.py` | 140 | **DELETE** | 冗余影子 C++ 流队列模拟器 |
| 55 | `structure/structure.py` | 166 | **DELETE** | 去 `ProductionEvidence` 与 `--peer-handoffs` 后并入 `structure.py` |
| 56 | `structure/trace_events.py` | 212 | **DELETE** | 简化为单遍 `match row["kind"]:` 流式解码并入 `structure.py` |

#### B. `src/python/prologue/host/cli/commands/verify.py`（1 文件 / 160 行 → 1 文件 / ~85 行）

| # | 原路径 | 原行数 | 处置 | 目标摘要 |
| :-: | :--- | --: | :---: | :--- |
| 57 | `host/cli/commands/verify.py` | 160 | **REWRITE** | 单阶段标准 `argparse`（零 `configure=`），仅注册 `structure`（支持可选 `--compare-only`）与 `autonomous`（支持可选 `--sealed-prediction` 及外推/拓扑透传） |

#### C. `example/`（9 文件 / 1,998 行 → 3 文件 / ~165 行）

| # | 原路径 | 原行数 | 处置 | 目标摘要 |
| :-: | :--- | --: | :---: | :--- |
| 58 | `example/coarse_graph/input.json` | 51 | **KEEP** | 保持原样，与 `README.md` 示例一致 |
| 59 | `example/coarse_graph/run.py` | 85 | **REWRITE** | 删 `TaskCommands` 与 `AscendDeployment` 耦合；标准 `argparse` `--help` 无需 Docker 即可离线运行；聚焦隔离容器运行 `predict explore`（~55 行） |
| 60 | `example/coarse_graph/azure_workload.py` | 76 | **REWRITE** | 移除 `ServingInput` / `prologue.common.io` 依赖，成为纯 Python 3.11 标准库独立转换脚本（~60 行） |
| 61–66 | `example/coarse_graph/{acceptance,benchmark_speedup,benchmark_stage2,holdout,matrix,prepare_matrix}.py` | 1,786 | **DELETE** | 整删写死归档路径与废弃 `fixed`/`source`/`local_core` 的 6 个历史脚本 |

---

## 三、第三层：代码精简度硬预算与单一责任边界

### 3.1 量化瘦身硬指标（对照 `a320e4f` 实测基线）

| 指标 | 基线（`a320e4f`） | Phase 5 硬红线 | 净变化 |
| :--- | --: | --: | :--- |
| 闭包生产文件数（不含单测） | 66 | **12**（`verification/` 8 + `verify.py` 1 + `example/` 3） | **-82%** |
| 闭包总文件数（含 `verification/tests.py`） | 66 | **13** | **-80%** |
| 闭包生产代码总行数 | 15,678 | **≤ 1,950**（目标 ~1,650–1,850；含单测 ≤ 2,150） | **-87%+** |
| 闭包生产 `raise` 数量（全闭包 / `verification/`） | 434 / 375 | **≤ 25**（全闭包生产代码） | **-94%+** |
| 闭包生产 `isinstance(` 数量 | 60 / 58 | **≤ 6**（仅递归 JSON diff / `ContextValues.transform`） | **-90%+** |
| 闭包生产 `type(...) is` 数量 | 49 / 49 | **0** | **-100%** |
| 禁用依赖（`scipy`/`sympy`/`ascend.reference`/`acquisition.reference`/`integrations.bindings`/`contributions(`） | 多处 | **0** | **-100%** |

### 3.2 单一责任与信任边界（严禁兄弟猜忌与畸形负例测试）

| 边界性质 | 允许保留的校验（极简、直接、失败快速） | 严禁出现的防御噪音（审查 `Must Fix` 红线） |
| :--- | :--- | :--- |
| **外部 CLI / 用户文件边界** | `verify.py` 互斥/缺失参数检查（`parser.error`）；`azure_workload.py` 检查 CSV 表头、时间戳非递减、正整数 token 与行数；`PredictionSeal.read` 校验 SHA-256 绑定与 `duration_basis == "independent_service_costs"` | 内部函数参数再做 `isinstance`、`type(x) is int`、字段白名单或非空盘查 |
| **物理 / 数学不变量边界** | `CausalIndex.prepare` 判环；`realize_clocks` 检测超出 `DeviceCalibration.bounds()` 的真实因果矛盾；`verify autonomous` 核查训练隔离、纯 `--latency-only` 与无特化加载 | 重跑 `SourceLayout` 复审 `graph.json`；复审 C++ `ExecutionInputs`/`Timeline` 消费与流队列；影子模拟 KV/slot/轮询状态机 |
| **同仓兄弟产物（无条件信任）** | 直接解构 `graph.json`、`rank-{r}.json`、`execution.jsonl`、`action-layouts`、`latency.json`、`request-delivery.json`、`costs.json`，让 `KeyError` 自然暴露 bug | 严禁宽泛 `except (KeyError, TypeError, IndexError)` 吞掉内部 bug（仅在 `PredictionSeal.read` 外部封印损坏或外部子进程 `TimeoutExpired`/`CalledProcessError`/`RuntimeError` 处精确捕获并转为领域状态） |

- **单测反膨胀纪律**：`src/python/prologue/verification/tests.py`（~180 行，`unittest`，`< 1s`）**只测试核心算法与关键领域不变量**（`realize_clocks` 含跨 `None` 节点传播与真冲突检测、`CausalIndex` + `GraphProjection` + `compare_boundary_order`、`GraphContents.snapshot`/`differences`、`BoundarySignature`、`compare_request_metrics`、`PredictionSeal`、v2 `costs.json` 含纯原语库训练隔离、`azure_workload.convert`）。**严禁**编写任何“传非法类型/畸形 JSON 应抛某段错误文案”的负例测试。

---

## 四、第四层：目标扁平深模块契约与现代 Python 3.11 规范

### 4.1 语言基线与段落空行可读性规范（全闭包硬要求）

- **Python 3.11 兼容基线**（同时运行于 3.11 `prologue-control` 与 3.12 `prologue-modeling`）：
  - 使用 `enum.StrEnum`、`@dataclass(frozen=True, slots=True)`、内置泛型（`list[T]`/`dict[K, V]`/`tuple[T, ...]`）、`X | Y`、`match`/`case` + `typing.assert_never`、`datetime.UTC`、`pathlib.Path`（显式 `encoding="utf-8"`）；
  - **禁用 Python 3.12+ 语法**：PEP 695 `type X = ...` / `def f[T]`、`typing.override`、PEP 701 嵌套同引号 f-string、`itertools.batched`、`Path.walk`；
  - 避免不必要的 `from __future__ import annotations`（偶发前向引用用引号或 `Self`）；公共与内部函数均标注准确类型（`JsonObject: TypeAlias = dict[str, Any]` 仅限 JSON 边缘）；
  - **视觉呼吸感**：导入块后空两行、类/顶层函数间空两行、函数体内部按自然语义阶段（准备输入 / 核心计算 / 汇总返回）留空行分隔，杜绝 15–20 行以上挤成一团的代码墙；单函数保持聚焦，注释仅在必要处一行解释 *why*。

### 4.2 目标 12 生产文件 + 1 单测文件详细契约

```text
src/python/prologue/
├── verification/
│   ├── __init__.py          # ~15 行：导出公共入口
│   ├── common.py            # ~160 行：VerificationStatus、FindingLedger、RecordedSubmissions、ReferenceRecording、write_result
│   ├── causal.py            # ~260 行（纯核）：Relation、BoundarySignature、CausalIndex、GraphProjection、realize_clocks、ContextValues、TraceReader
│   ├── contents.py          # ~210 行（纯核）：ActionIdentity、RankedBoundaries、ActionBoundaries、GraphContents、compare_boundary_order
│   ├── case.py              # ~220 行：NativeCpuCall、NativeCase（TP/EP/PP/PD 原生加载与跨卡因果边）
│   ├── inputs.py            # ~140 行：build_execution_inputs（纯核）+ extract_execution_inputs（薄壳）
│   ├── structure.py         # ~260 行：compare_structure（纯核）+ StructureVerification（薄壳）
│   ├── autonomous.py        # ~250 行：SealedPrediction、PredictionSeal、NativeLatencyMetrics、compare_request_metrics、AutonomousVerification
│   └── tests.py             # ~180 行：unittest 纯核不变量快测（< 1s）
└── host/cli/commands/
    └── verify.py            # ~85 行：单阶段 `verify structure` + `verify autonomous`

example/coarse_graph/
├── input.json               # 51 行（保持原样）
├── run.py                   # ~55 行：隔离容器运行 `predict explore`
└── azure_workload.py        # ~60 行：纯 stdlib Azure 2024 CSV → Prologue workload 转换器
```

#### 1. `src/python/prologue/verification/__init__.py`（~15 行）
- 导出 `AutonomousVerification`、`PredictionSeal`、`StructureVerification`、`VerificationStatus`、`compare_structure`。

#### 2. `src/python/prologue/verification/common.py`（~160 行）
- `class VerificationStatus(StrEnum)`：统一定义双主线终端状态（`COMPARED`, `STRUCTURE_MATCHED`, `ACTIONS_MATCHED`, `DIFFERENCES`, `INCOMPLETE`, `TEMPLATE_GAP`, `COST_GAP`, `INPUT_MISMATCH`, `TRAINING_USED_REFERENCE`, `TRAINING_ORIGIN_UNVERIFIED`, `SEAL_MISMATCH`, `PREDICTION_FAILED`, `PREDICTION_NO_TRACE`, `MEASURED_LAYOUT_DIFFERENCE`, `ACTION_LAYOUT_UNAVAILABLE`, `TIMING_UNAVAILABLE`, `REFERENCE_REQUIRES_LATENCY_CAPTURE`, `REFERENCE_REQUIRES_JOINT_EXECUTION`, `REFERENCE_MISSING_SPECIALIZATION`, `REFERENCE_LOADED_SPECIALIZATIONS`, `REFERENCE_CHANGED_ARRIVALS`, `REFERENCE_REORDERED_SUBMISSIONS`）。
- `class FindingLedger`：计数 + 固定样例上限（默认 `limit: int = 10`），提供 `add(category, work, detail)`、`examples()` 与 `counts`。
- `class RecordedSubmissions`：读取 `instances/{i}/request-delivery.json` + `session.json`，提供 `origin_ns`、`requests`、`aliases`、`by_request` 与 `receives(records)`（仅保留必要时间序与请求全覆盖检查）。
- `class ReferenceRecording(PublishedCapture)`：
  - **静态导入** `CaptureInput`、`ServingInput`（`prologue.integrations.frameworks.sglang.shared.configuration`）；
  - 提供 `input_difference(job, target)`、`sessions(source, instances)`、`session_difference(source, instances, sessions)`；
  - `training(*, templates=None, costs: Path | None = None) -> dict[str, Any]`：
    - 校验 `self.attempt_id` 不在 `templates.recordings` 中；
    - 对 v2 `costs.json`：
      - 读取 `sources = asset.get("sources", [])`、`origins = asset.get("sample_recordings", [])`、`primitive_sources = asset.get("primitive_sources", [])`；
      - 若 `not sources and not primitive_sources`：标记 `unknown`（`training_origin_unverified`）；
      - 若 `sources` 非空：校验 `len(origins) == len(sources)` 且每项为非空录制列表，若包含 `self.attempt_id` 记为 `shared`；
      - 遍历 `shared_models` 各 tier 与 `domains` 中所有模型的 `primitive_training`：若 `row.get("provenance", {}).get("native_recording") == self.attempt_id` 记为 `shared`；
    - 返回 `status`（`"reference_used_for_training"` / `"training_origin_unverified"` / `"separate"`）及清晰计数。
- `def write_result(output: Path, status: VerificationStatus, report: dict[str, Any], success: set[VerificationStatus]) -> bool`：写 `output / "result.json"`（`indent=2`）并返回 `status in success`。

#### 3. `src/python/prologue/verification/causal.py`（~260 行，**100% 纯核，零 `scipy`/`sympy`**）
- `class Relation(StrEnum)`：`ORDER`, `SUBMISSION`, `DATA`, `SIGNAL`, `CONTROL`, `STATE`, `COMMUNICATION`, `OBSERVATION`。
- `@dataclass(frozen=True, slots=True) class BoundarySignature`：命名边界前驱位图 + 按资源组归类的 work `Counter`；`differences(predicted)` 产出 `boundary_set` / `boundary_order` / `work_placement`。
- `class CausalIndex`（`EventId: TypeAlias = int | tuple[int, int]`）：`observed(graph)`、`joined(graphs, dependencies)`、`add_events()`、`connect()`、`prepare()`（Kahn 拓扑排序 + 判环）、`reaches()`、`witness()`、`propagate()`、`signature(action)`、`projected(anchors)`。
- `class GraphProjection`：精确最小覆盖投影（transitive reduction）。
- `@dataclass(frozen=True, slots=True) class ClockRealizationSummary`（`events`, `measured`, `logical_boundaries`, `nudged`, `max_nudge_ns`）与 `def realize_clocks(clocks: dict[int, DeviceCalibration], graphs: dict[int, dict[str, Any]], joint_graph: CausalIndex, cpu_times: dict[tuple[int, int], int] | None = None) -> tuple[dict[tuple[int, int], int], ClockRealizationSummary]`：实现 §1.3 两遍拓扑钳位（含跨 `None` 节点上/下界传播与 `cpu_times` 固定点）。
- `class ContextValues`（去除 `type(index) is not int` 盘查）与 `class TraceReader`（流式解码 `execution.jsonl`，识别未闭合尾行，累计 `terminal_records`，按 `match row["kind"]:` 解码 `context_value` / `graph` / `input_read`）。

#### 4. `src/python/prologue/verification/contents.py`（~210 行，**100% 纯核，零 I/O**）
- `class ActionIdentity`：`selected(index, scope)`、`work_identity(work)`（剥离 `slot`，零 `isinstance` 防御）、`record(scope, group)`、`logical_key(record, contexts)`、`occurrence_anchored(record)`、`group(graph, instance)`。
- `@dataclass(frozen=True, slots=True) class RankedBoundaries` + `class ActionBoundaries`：提取作用域树中全部非 `resource.{enter,exit}/` 命名端口（含 `wait.begin`、`rendezvous`）、`kv_accesses`/`slot_accesses` 起止边界及 work 区间，提供 `.ranked(rank)`。
- `class GraphContents`：
  - 索引 `children`、`work`、`events`、`source_ids`（`{scope["bindings"]["source_scopes"][0]: i for i, scope in enumerate(graph["scopes"])}` 当存在 `source_scopes` 时）、`placements`、`pools`；
  - `bind_pipeline_placements(raw)`（~35 行，保留 PP `observation_context` 继承）；
  - `observed_pools(raw, registered_ranks, groups)`（5 行映射 `destination/i -> group`，零自审）；
  - `record(index, group)`（附加 `placements` 继承的 `observation_context`）；
  - `paths(root)`、`snapshot(root, group)`、`differences(native, predicted, limit=3)`。
  - **零** `validate_*`、**零** `declared_control`/`control_key`/`structure_key`、**零** `serial_tails`/`host_tails`/`completion_boundaries`。
- `def compare_boundary_order(actual: CausalIndex, predicted: CausalIndex, actions: list[tuple[dict[str, Any], RankedBoundaries, RankedBoundaries]], contexts: ContextValues, ledger: FindingLedger) -> dict[str, int]`：校验命名边界集合一致、别名划分无冲突（`action_order_alias`）以及双向 `GraphProjection` 覆盖等价（`missing_order` / `extra_order`，首例附 `witness`）。

#### 5. `src/python/prologue/verification/case.py`（~220 行）
- `@dataclass(frozen=True, slots=True) class NativeCpuCall`（`key`, `phase`, `entered`, `posted`, `returned`, `execution`）：提供 `identity()`（静态调用 `CpuTransfer.identity`）与 `source()`。
- `class NativeCase`：
  - `@classmethod def load(cls, capture: Path, graphs: Path) -> "NativeCase"`：
    - 若 `(capture / "execution.json").is_file()` 则经 `PublishedCapture(capture).source` 解析 raw 源目录，否则直接视作包含 `capture.json` 的 raw 目录；
    - 要求 `CapturedWorkers(manifest["instances"]).joint_execution`；
    - 读取各 rank `{rank}-graph.json` 与 `rank-{rank}.json`：建立 `GraphContents`（调用 `bind_pipeline_placements(raw)`）、`identities`、单卡 `CausalIndex.observed(graph)`、`DeviceCalibration(raw["device_clock"])`、每动作原生结果 `native_outputs[group, scope]`（`progress` 与非 prefill `publication`）、非时钟查询基线 `native_queries[group, scope]`；
    - 跨卡模型通信边：按 `(instance, channel)` 依单卡拓扑序 + `order` 配对，生成 `required` 参与者的 `(ready -> complete, "communication")` 边；
    - 可选 PD（当存在 `kv-pools/*.json` 或 `native_transfer` 时）：填充 `contents.observed_pools(...)`，直接按 `protocol_states` 区间交集产出 `pd_notifications`（`kv_ready` / `kv_success` / `kv_reservation_received`）与 `pd_links`（`reservation.ready` / `service.complete` → `transport query call.return`）；
    - 可选 PP Gloo CPU 协议（当 `(source / "protocol" / f"rank-{rank}.json").is_file()` 时）：读取全部 `posts` 分配负号点与 `cpu_times`，按线程 counter 序连接原生线程边界，2-peer 消息加 `(posted -> consumed, "communication")` 边，记录 `in_flow` `NativeCpuCall` 及 `cpu_messages`（含直接从 `post.get("transport")` 提取的 `post_raw_ns` / `completion_raw_ns`）；
    - 外部请求 `ingress`：从 `RecordedSubmissions` + `raw["request_ingress"]` / `raw["request_input_attempts"]` 提取 `origin_ns`、`ingress_rounds[instance]` 与 `native_input_reads[group]`；
    - 合并全部单卡图、跨卡边与可选 CPU 负号点构建全 rank 联合 `joint_graph: CausalIndex`。
  - 提供 `input_difference(source)`（核验 `model` 与 `ReferenceRecording.session_difference`）。

#### 6. `src/python/prologue/verification/inputs.py`（~140 行）
- `def build_execution_inputs(case: NativeCase, layouts_by_rank: dict[int, dict[str, Any]]) -> tuple[dict[str, Any], dict[str, Any]]`（**纯核**）：
  - 调用 `realize_clocks(case.clocks, raw_graphs, case.joint_graph, case.cpu_times)` 得到全卡单调时间戳与 `ClockRealizationSummary`；
  - 对每个 rank 的所有观测动作构建严格 layout 步：`operation="action"`, `identity=contexts.encode(...)`, `source={"scope": index}`, `layout=layout_values.intern(layout["identity"])`, `endpoints=[[ev, None if ev not in realized else max(realized[ev] - origin_ns, 0)], ...]`, **`services=[]`**；
  - 合并可选 `cpu` 步（`in_flow` `NativeCpuCall`，含 `call.enter`、`call.return` 与可选 `transport.post` 点窗）与 `input` 步（`request_input_attempts`），按原生 `begin_raw_ns` 严格排序组装 `actors`；
  - 组装 `notifications`（PD，转相对 `origin_ns` 窗）与 `transfers`（PP，由 `post["transport"]` 计算 `send`/`receive` 就绪窗）；
  - 返回 `(execution_inputs_doc, report_doc)`（`status="extracted"`，附 `clock_realization` 摘要与步数统计）。
- `def extract_execution_inputs(case: NativeCase, output: Path, modeling: ModelingProcess) -> dict[str, Any]`（**薄壳**）：
  - 在临时目录调用 `modeling.run_model("action-layouts", layouts / f"{rank}-layouts.json", case.graphs / f"{rank}-graph.json")`；
  - 调用 `build_execution_inputs()` 写出 `output / "execution-inputs.json"` 与 `output / "execution-inputs-report.json"`。

#### 7. `src/python/prologue/verification/structure.py`（~260 行）
- `def compare_structure(case: NativeCase, execution: Path, output: Path, *, max_examples: int = 10) -> dict[str, Any]`（**纯核比对 + 落盘 `actions.json`**）：
  - 单遍流式消费 `TraceReader(execution)`，用 `match row["kind"]:` 分派：
    - `resources`：记录 `requests` 列表；
    - `condition_used`（6 行）：当 `row["operation"] == "action"` 时记录 `pending_scope[row["group"]] = row["source"]["scope"]`；
    - `rejected_layout`：记录首个被拒动作并用 `GraphContents.differences(native_snapshot, pred_snapshot)` 产出诊断差异，计 `measured_layout_difference`；
    - `graph`：注册 `event_ids` 至预测 `CausalIndex`；若 `last_cpu[rank]` 存在则连 `(last_cpu[rank], call.enter)`；若 `role == "cpu_service"` 则登记其 `call.return`；否则取出 `pending_scope.pop(group, None)`、收集配对动作、`call.return`（用于 `action_values` 与非时钟 `query`）；
    - `notification_declared` / `native_protocol`：对 `phase == "readiness"` 注册外部事件；对 `phase in {"post", "consumed"}` 且 `event is None` 的非流内 PP CPU P2P 分配负号点、连 `last_cpu[rank]` 并登记 2-peer 消息；
    - `edge`：连接同卡或跨卡边；
    - `completion`：计数已完成事件，若为 `cpu_service` 返回点则更新 `last_cpu[rank]`；
    - `action_values`（`"outputs"`）：记录预测 `progress`/`publication` 并更新 `last_cpu[rank]`；
    - `input_read`：记录非空接收批次；
    - `state_query`：若命中已登记的非时钟查询返回点则记录 `predicted_queries[group, entered] = row["result"]`。
  - 轨迹读完后执行 4 项主线核验：
    1. 动作 1-to-1 配对（优先 `condition_used` 作用域，缺省时兜底唯一已锚定 `logical_key`）、完整度（`unmatched_native` / `unmatched_predicted` / `incomplete_execution` / `duplicate_end_record` / `unfinished_events`）、每对 `GraphContents.differences` 与 `BoundarySignature.differences`；
    2. 组装预测全卡 `CausalIndex`（含非流内 CPU P2P 2-peer `posted -> consumed` 边）并执行 `compare_boundary_order`；
    3. 比对已配对动作 `progress`/`publication`（`action_results`）、各实例非空 `ingress` cohorts 与时间（`request_ingress`）及已配对非时钟 `state_query` 结果（`query_outcome`）；
    4. 汇总 `status`（`VerificationStatus.ACTIONS_MATCHED` / `DIFFERENCES` / `INCOMPLETE`）并仅写出 `output / "actions.json"`（无 `actions.md`）。
- `class StructureVerification`（**薄壳**）：
  - 解析 `ReferenceRecording(args.capture)`、`graphs_dir = args.reference / "work" if (args.reference / "work").is_dir() else args.reference`；
  - 校验 `--input` 与采集一致 → 绑定模板（缺则返回 `TEMPLATE_GAP`）→ 校验模板训练隔离 → `NativeCase.load(recording.source, graphs_dir)` + `case.input_difference(source)` → `extract_execution_inputs()` → `PredictionProcess(..., execution_inputs=..., execution_trace=True)` → `compare_structure()` → 写出 `result.json`（匹配即返回 `VerificationStatus.STRUCTURE_MATCHED`，退出码 0）。

#### 8. `src/python/prologue/verification/autonomous.py`（~250 行）
- `@dataclass(frozen=True, slots=True) class SealedPrediction`（`result_path: Path`, `document: dict[str, Any]`）与 `class PredictionSeal`（`inputs`/`create`/`read`，校验 `input_sha256`、`deployment_sha256`、`release_id`、`release_sha256`、`result_sha256` 及 `duration_basis == "independent_service_costs"`）。
- `class NativeLatencyMetrics`：仅读取 `--latency-only` 的 `instance["latency"]` 与 `RecordedSubmissions`（支持普通单实例 `{"null"}` 与 PD `{"prefill", "decode"}`），计算 `ttft_ns`、`scheduler_ttft_ns`、`tpot_ns`、`p95_ttft_ns`、`tokens_per_second` 与 `specialization_loads`。
- `def compare_request_metrics(reference: dict[str, Any], predicted: dict[str, Any]) -> dict[str, Any]`：纯函数，计算 `ttft_ns`/`tpot_ns` MAPE（显式统计单 token `not_applicable` 与 `zero_denominators`）及 `p95_ttft_ns`/`tokens_per_second` 差值。
- `class AutonomousVerification`：
  - 校验模板绑定与双向训练隔离（`recording.training(templates=task.binding, costs=release.costs)`）；
  - 分支执行：
    - 在线预测：构造 `PredictionOptions`（透传 `extrapolation`、`max_extrapolation_ratio`、`topology_context`，`execution_trace=False`），运行 `PredictionProcess`；
    - 离线封印：调用 `PredictionSeal.read(args.sealed_prediction, args.input, recording.inputs["deployment"], release)`；
  - 参考准入 `qualify_reference()`：检查 `latency_only` 为真且 `host_timing` / `batch_timing` / `performance_timing` / `service_reference` 均为假、无 `attention_sites`、全实例含 `"latency"`、`CapturedWorkers(instances).joint_execution`、输入/会话一致、`specialization_loads == []`、到达时刻与提交顺序未篡改；
  - 调用 `RequestLatency.predicted(document, workload).report()` + `compare_request_metrics`，并在 `document` 包含 `"extrapolation"` 时写入紧凑摘要：`{"work_queries": ..., "step_evaluations": ..., "max_extrapolation_ratio": ..., "extrapolated_axes": len(extrap["axes"])}`；写出 `result.json`（成功返回 `VerificationStatus.COMPARED`）。

#### 9. `src/python/prologue/host/cli/commands/verify.py`（~85 行）
- 单阶段注册，**彻底消除全部 `configure=`**：
  - `prologue verify structure`：
    - 必选：`--capture`、`--output`；
    - 离线直比可选：`--compare-only`（`action="store_true"`）、`--graphs`、`--execution`；
    - 全流程可选：`--reference`、`--libraries`、`--input`、`modeling(parser, required=False)`、`control(parser)`、`--timeout`（`type=float`）；
    - CLI 边界检查（`args.parser.error`）：`--compare-only` 时要求 `--graphs` 与 `--execution`；否则要求 `--reference`、`--libraries`、`--input`、`--binary`、`--timeout`。
  - `prologue verify autonomous`：
    - 必选：`--capture`、`--libraries`、`--input`、`--output`；
    - 可选：`--sealed-prediction`、`modeling(parser, required=False)`、`control(parser)`、`--timeout`（`type=float`）、`--extrapolation`（`choices=("strict", "controlled")`）、`--max-extrapolation-ratio`（`type=float`）、`--topology-context`（`type=Path`）；
    - CLI 边界检查：未提供 `--sealed-prediction` 时要求 `--binary` 与 `--timeout`。

#### 10. `example/coarse_graph/`（3 文件 / ~165 行）
- `input.json`（51 行）：保持原样。
- `run.py`（~55 行）：标准 `argparse`（`--help` 离线可用，无需 Docker），移除 `TaskCommands` 与 `AscendDeployment`，直接用 `docker run --rm --init -i --runtime runc --network none` 挂载只读源码与用户路径调用 `python3 -m prologue predict explore`（透传其余未知参数）。
- `azure_workload.py`（~60 行）：纯 Python 3.11 标准库（删除 `ServingInput` 与 `prologue.common.io` 导入），保留 9 位纳秒精度 `trace_time()` 与 CSV 边界检查，输出 `{"id": ..., "prefixes": [], "requests": [...]}` 并以 `open("x", encoding="utf-8")` 原子防覆写落盘。

#### 11. `src/python/prologue/verification/tests.py`（~180 行）
- 基于标准库 `unittest`，运行时间 `< 1s`，覆盖 §3.2 列出的 8 组纯核算法与领域不变量（零人工畸形负例测试）。

---

## 五、跨闭包接缝登记与零越界声明

本阶段**严格零越界**：除 Phase 5 闭包内的 `src/python/prologue/verification/`、`src/python/prologue/host/cli/commands/verify.py` 与 `example/` 之外，**不修改任何其他文件**。

| 只读消费的上游模块（本阶段不改） | 消费符号 | `a320e4f` 核验结果 |
| :--- | :--- | :--- |
| `prologue.common.io` | `content_id`, `read_json`, `write_json` | 纯 stdlib，已核验 |
| `prologue.common.observation` | `CapturedWorkers`, `DeviceCalibration` | 纯 stdlib，已核验 |
| `prologue.host.acquisition.recording` | `PublishedCapture` | 纯 stdlib，已核验 |
| `prologue.host.libraries.release` | `LibraryRelease` | 纯 stdlib，已核验 |
| `prologue.host.runtime.docker` | `ModelingProcess` | 纯 stdlib，已核验 |
| `prologue.host.runtime.workspace` | `file_digest` | 纯 stdlib，已核验 |
| `prologue.host.workflow.{latency,options,prediction}` | `RequestLatency`, `percentile95`, `PredictionOptions`, `PredictionProcess` | 纯 stdlib，已核验 |
| `prologue.host.cli.arguments` | `command`, `control`, `modeling`, `paths` | `cli.py`/`registry.py` 原生无缝兼容无 `configure=` 命令，无需修改 |
| `prologue.integrations.frameworks.sglang.shared.configuration` | `CaptureInput`, `ServingInput` | 已在无 PyTorch/无环境变量 `prologue-modeling` 容器实测可静态导入 |
| `prologue.integrations.runtimes.pytorch.shared` | `CpuTransfer` | 同上 |

**明确不碰（留给后续 Phase）**：`src/engine/`、`src/probes/`、`src/shared/`、`platforms/ascend/reference/`、`sglang/`、`host/cli/cli.py`、`host/registry.py`、`docker/`、`docs/design/`、`README.md`。

---

## 六、有序实施切片（Ordered Implementation Slices）

1. **Slice 1 — 整包清场旧轨与废弃示例**：
   - 删除 `verification/{fixed,autonomous,core,structure}/` 全部子目录及 `engine.py`、`runner.py`；
   - 删除 `example/coarse_graph/{acceptance,benchmark_speedup,benchmark_stage2,holdout,matrix,prepare_matrix}.py`。
2. **Slice 2 — 公共契约与纯核底座**：
   - 实现 `verification/common.py`、`verification/causal.py`（含 `realize_clocks` 与 `TraceReader`）、`verification/contents.py`。
3. **Slice 3 — 自主盲测主线**：
   - 实现 `verification/autonomous.py`（含 `PredictionSeal`、`NativeLatencyMetrics`、`compare_request_metrics`、`AutonomousVerification`）。
4. **Slice 4 — 结构保真主线**：
   - 实现 `verification/case.py`、`verification/inputs.py`、`verification/structure.py` 与 `verification/__init__.py`。
5. **Slice 5 — 单阶段 CLI、常青示例与纯核快测**：
   - 重写 `host/cli/commands/verify.py`、`example/coarse_graph/{run,azure_workload}.py`；
   - 编写 `verification/tests.py`。
6. **Slice 6 — 全维度门禁验证与 Diff 自审**：
   - 执行第七节全部 5 道验证门禁，清理 `/tmp/p5-*`，通读全量 `git diff` 核对瘦身硬红线与段落空行质量。

---

## 七、主线验证门禁（Verification Gates）

> 所有隔离执行统一使用 `--runtime runc --network none`；临时产物统一写入 `/tmp/p5-*`（绝不污染 `build/` 或 `data/`）；所有参考路径与容器镜像均已在 `a320e4f` 实机核实。

### Gate 1：静态规范、双版本 Python 3.11/3.12 单测、CLI 路由与瘦身红线审计

```bash
# 1. Ruff (py311) 零告警
ruff check --no-cache src example

# 2. 双运行时纯净单测 + CLI 帮助与旧子命令拒收核验
for img in prologue-control:stage2-qualified-hooks prologue-modeling:ubuntu24.04; do
  docker run --rm --runtime runc --network none \
    -v /home/prologue:/home/prologue:ro -w /home/prologue \
    -e PYTHONPATH=src/python -e PYTHONDONTWRITEBYTECODE=1 \
    --entrypoint python3 "$img" -c '
import subprocess, sys, unittest
suite = unittest.defaultTestLoader.loadTestsFromName("prologue.verification.tests")
res = unittest.TextTestRunner(verbosity=2).run(suite)
assert res.wasSuccessful()
out = subprocess.run([sys.executable, "-m", "prologue", "verify", "--help"],
                     capture_output=True, text=True, check=True).stdout
assert "structure" in out and "autonomous" in out
for dead in ("source", "fixed-graph", "envelope", "inputs", "local-graphs"):
    assert subprocess.run([sys.executable, "-m", "prologue", "verify", dead, "--help"],
                          capture_output=True).returncode != 0, dead
for sub in ("structure", "autonomous"):
    subprocess.run([sys.executable, "-m", "prologue", "verify", sub, "--help"],
                   capture_output=True, check=True)
print("OK:", sys.version.split()[0])
'
done

# 3. 瘦身红线与禁用引用审计
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue:ro -w /home/prologue \
  prologue-modeling:ubuntu24.04 python3 -B -c '
import pathlib, re
all_files = [
    *sorted(pathlib.Path("src/python/prologue/verification").rglob("*.py")),
    *sorted(pathlib.Path("example").rglob("*")),
    pathlib.Path("src/python/prologue/host/cli/commands/verify.py"),
]
all_files = [p for p in all_files if p.is_file()]
prod_files = [p for p in all_files if p.name != "tests.py"]
prod_py = [p for p in prod_files if p.suffix == ".py"]
text = "\n".join(p.read_text(encoding="utf-8") for p in prod_py)
for bad in ("scipy", "sympy", "ascend.reference", "acquisition.reference",
            "integrations.bindings", "contributions(", "peer_handoffs", "schedule_diff", "metrics_only"):
    assert bad not in text, f"forbidden reference remains: {bad}"
prod_lines = sum(len(p.read_text(encoding="utf-8").splitlines()) for p in prod_files)
total_lines = sum(len(p.read_text(encoding="utf-8").splitlines()) for p in all_files)
raises = len(re.findall(r"\braise\b", text))
isinst = len(re.findall(r"\bisinstance\s*\(", text))
typeis = len(re.findall(r"\btype\s*\([^)]+\)\s*(?:is|is\s+not|not\s+in)\b", text))
print(f"prod_files={len(prod_files)} total_files={len(all_files)} prod_lines={prod_lines} "
      f"total_lines={total_lines} raise={raises} isinstance={isinst} type_is={typeis}")
assert len(prod_files) == 12 and len(all_files) == 13
assert prod_lines <= 1950 and total_lines <= 2150
assert raises <= 25 and isinst <= 6 and typeis == 0
'
```

### Gate 2：真实多拓扑离线 `verify structure --compare-only`（TP2 + PD + PP3，纯 CPU 无 `scipy`/`sympy`）

```bash
mkdir -p /tmp/p5-verify
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue:ro -v /tmp/p5-verify:/out \
  -w /home/prologue -e PYTHONPATH=src/python -e PYTHONDONTWRITEBYTECODE=1 \
  prologue-modeling:ubuntu24.04 bash -lc '
    set -euo pipefail
    rm -rf /out/struct-tp2 /out/struct-pd /out/struct-pp3

    # 1. TP2 (1,102 actions, 含 2 个 elided wait)
    python3 -m prologue verify structure --compare-only \
      --capture data/deprecated/multi-config-prediction/holdout/m1/native-reference/qwen8-tp2-short-stream/detailed \
      --graphs data/deprecated/multi-config-prediction/holdout/m1/targets/m1/graphs/a87987c1cab8f639ef5b0d287a233362588661b179e86a397b73f656c607d3f8/work \
      --execution data/physics-probing/phase4/round2/structure-final/execution.jsonl \
      --output /out/struct-tp2

    # 2. PD TP1+TP2 (8,545 actions)
    python3 -m prologue verify structure --compare-only \
      --capture data/deprecated/multi-config-prediction/holdout/m2-pd/native-reference/qwen8-pd-tp1-tp2-short-stream/detailed \
      --graphs data/deprecated/multi-config-prediction/holdout/m2-pd/targets/m2-pd/graphs/ca7726f1869601befdd5dad86b6db3d09c3e3194491b78567339bb079014b933/work \
      --execution data/deprecated/multi-config-prediction/holdout/m2-pd/results/m2-pd/cases/qwen8-pd-tp1-tp2-short-stream/prediction/execution.jsonl \
      --output /out/struct-pd

    # 3. PP3 with Gloo CPU protocol (3,737 actions, 含 296 个 elided wait 与 80 条非流内 CPU protocol)
    python3 -m prologue verify structure --compare-only \
      --capture data/deprecated/multi-config-prediction/holdout/m2/native-reference/mistral7-pp3-short-stream/detailed \
      --graphs data/deprecated/multi-config-prediction/holdout/m2/targets/m2/graphs/c94d2178ec511b6492bb064c5bb75a83b3f31dffced58a4aa4a918c5afb2d117/work \
      --execution data/deprecated/multi-config-prediction/holdout/m2/results/m2/cases/mistral7-pp3-short-stream/prediction/execution.jsonl \
      --output /out/struct-pp3

    python3 -c "
import json
for name, expected in ((\"struct-tp2\", 1102), (\"struct-pd\", 8545), (\"struct-pp3\", 3737)):
    r = json.load(open(f\"/out/{name}/actions.json\"))
    print(name, r[\"status\"], \"compared=\", r[\"actions_compared\"], \"findings=\", len(r[\"findings\"]))
    assert r[\"status\"] == \"actions_matched\" and r[\"actions_compared\"] == expected and not r[\"findings\"], r
"
  '
```

### Gate 3：真实离线 `verify autonomous --sealed-prediction`（Phase 1 无插桩参考 + Phase 2 v2 成本发布）

> 注：Phase 2 目录原有 `seal.json` 绑定的是另一份 `deployment` 摘要（`8fe164...`），而 `rep-1/execution.json` 摘要为 `878aa2...`，故本门禁使用 `PredictionSeal.create()` 基于 `rep-1` 真实 `deployment` 生成匹配封印后执行离线验证。

```bash
mkdir -p /tmp/p5-verify
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue:ro -v /tmp/p5-verify:/out \
  -w /home/prologue -e PYTHONPATH=src/python -e PYTHONDONTWRITEBYTECODE=1 \
  prologue-modeling:ubuntu24.04 bash -lc '
    set -euo pipefail
    rm -rf /out/auto-sealed /out/seal.json

    python3 -c "
from pathlib import Path
from prologue.common.io import read_json, write_json
from prologue.host.libraries.release import LibraryRelease
from prologue.verification import PredictionSeal

cap = Path(\"data/physics-probing/phase1/references/long-decode-c1/rep-1\")
inp = Path(\"data/physics-probing/phase1/inputs/long-decode-c1/base.json\")
rel = LibraryRelease(Path(\"data/physics-probing/phase2/libraries/qwen8-tp2/release\"))
res = Path(\"data/physics-probing/phase2/predictions/current/long-decode-c1/result.json\")
deploy = read_json(cap / \"execution.json\")[\"inputs\"][\"deployment\"]
write_json(Path(\"/out/seal.json\"), PredictionSeal.create(inp, deploy, rel, res))
"

    python3 -m prologue verify autonomous \
      --capture data/physics-probing/phase1/references/long-decode-c1/rep-1 \
      --libraries data/physics-probing/phase2/libraries/qwen8-tp2/release \
      --input data/physics-probing/phase1/inputs/long-decode-c1/base.json \
      --sealed-prediction /out/seal.json \
      --output /out/auto-sealed

    python3 -c "
import json
r = json.load(open(\"/out/auto-sealed/result.json\"))
ext = r[\"prediction\"][\"extrapolation\"]
print(r[\"status\"], r[\"training\"][\"status\"], r[\"reference_status\"], ext)
assert r[\"status\"] == \"compared\"
assert r[\"training\"][\"status\"] == \"separate\"
assert r[\"reference_status\"] == \"qualified\"
assert ext[\"max_extrapolation_ratio\"] > 9.0 and isinstance(ext[\"extrapolated_axes\"], int)
"
  '
```

### Gate 4：完整实时端到端验证（新鲜 Release C++ 引擎 + `verify structure` TP2 & PD + `verify autonomous` 在线预测）

```bash
# 1. 在纯 CPU 隔离容器编译当前 Release C++ 引擎至 /tmp/p5-engine/prologue
mkdir -p /tmp/p5-engine /tmp/p5-verify
docker run --rm --runtime runc --network none \
  -v /home/prologue:/workspace/prologue:ro -v /tmp/p5-engine:/build \
  prologue-modeling:ubuntu24.04 bash -lc '
    cmake -S /workspace/prologue -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release
    cmake --build /build --target prologue --parallel
  '

# 2. 端到端实时运行 verify structure (TP2 + PD) 与 verify autonomous (在线 controlled 外推)
rm -rf /tmp/p5-verify/live-struct-tp2 /tmp/p5-verify/live-struct-pd /tmp/p5-verify/live-autonomous
docker run --rm --init --runtime runc --network none \
  -v /home/prologue:/home/prologue:ro -v /tmp/p5-engine:/tmp/p5-engine:ro -v /tmp/p5-verify:/tmp/p5-verify \
  -v /var/run/docker.sock:/var/run/docker.sock -v /usr/bin/docker:/usr/bin/docker:ro \
  -w /home/prologue -e PYTHONPATH=src/python -e PYTHONDONTWRITEBYTECODE=1 \
  prologue-modeling:ubuntu24.04 bash -lc '
    set -euo pipefail

    # 2A. TP2 全链路 (action-layouts → realize_clocks → services:[] → PredictionProcess → compare_structure)
    python3 -m prologue verify structure \
      --capture data/deprecated/multi-config-prediction/holdout/m1/native-reference/qwen8-tp2-short-stream/detailed \
      --reference data/deprecated/multi-config-prediction/holdout/m1/targets/m1/graphs/a87987c1cab8f639ef5b0d287a233362588661b179e86a397b73f656c607d3f8 \
      --libraries data/deprecated/multi-config-prediction/holdout/m1/results/m1/blind/qwen8-tp2-short-stream/libraries/releases/9aa483736c0b4f848e437458724e15bd \
      --input data/deprecated/multi-config-prediction/holdout/m1/inputs/independent/m1/qwen8-tp2-short-stream/prediction.json \
      --binary /tmp/p5-engine/prologue \
      --modeling-image prologue-modeling:ubuntu24.04 \
      --control-image prologue-control:stage2-qualified-hooks \
      --timeout 600 \
      --output /tmp/p5-verify/live-struct-tp2

    # 2B. PD 全链路 (验证 PD notifications、pool 映射与跨实例因果偏序)
    python3 -m prologue verify structure \
      --capture data/deprecated/multi-config-prediction/holdout/m2-pd/native-reference/qwen8-pd-tp1-tp2-short-stream/detailed \
      --reference data/deprecated/multi-config-prediction/holdout/m2-pd/targets/m2-pd/graphs/ca7726f1869601befdd5dad86b6db3d09c3e3194491b78567339bb079014b933 \
      --libraries data/deprecated/multi-config-prediction/holdout/m2-pd/results/m2-pd/blind/qwen8-pd-tp1-tp2-short-stream/libraries/releases/1c07b04632014b45b9f7736a72bfcb1c \
      --input data/deprecated/multi-config-prediction/holdout/m2-pd/inputs/independent/m2-pd/qwen8-pd-tp1-tp2-short-stream/prediction.json \
      --binary /tmp/p5-engine/prologue \
      --modeling-image prologue-modeling:ubuntu24.04 \
      --control-image prologue-control:stage2-qualified-hooks \
      --timeout 600 \
      --output /tmp/p5-verify/live-struct-pd

    # 2C. 在线自主盲测 (验证 --extrapolation controlled 透传与 Gate 3 精度逐字节一致)
    python3 -m prologue verify autonomous \
      --capture data/physics-probing/phase1/references/long-decode-c1/rep-1 \
      --libraries data/physics-probing/phase2/libraries/qwen8-tp2/release \
      --input data/physics-probing/phase1/inputs/long-decode-c1/base.json \
      --binary /tmp/p5-engine/prologue \
      --modeling-image prologue-modeling:ubuntu24.04 \
      --control-image prologue-control:stage2-qualified-hooks \
      --extrapolation controlled \
      --timeout 600 \
      --output /tmp/p5-verify/live-autonomous

    python3 -c "
import json
for name, acts in ((\"live-struct-tp2\", 1102), (\"live-struct-pd\", 8545)):
    r = json.load(open(f\"/tmp/p5-verify/{name}/result.json\"))
    print(name, r[\"status\"], r[\"actions_compared\"])
    assert r[\"status\"] == \"structure_matched\" and r[\"actions_compared\"] == acts, r
live = json.load(open(\"/tmp/p5-verify/live-autonomous/result.json\"))
sealed = json.load(open(\"/tmp/p5-verify/auto-sealed/result.json\"))
assert live[\"status\"] == \"compared\" and live[\"prediction\"][\"accuracy\"] == sealed[\"prediction\"][\"accuracy\"]
assert live[\"prediction\"][\"extrapolation\"] == sealed[\"prediction\"][\"extrapolation\"]
print(\"live-autonomous OK:\", live[\"prediction\"][\"accuracy\"])
"
  '
```

### Gate 5：示例脚本、Diff 卫生与红线守门

```bash
# 1. 独立纯 stdlib 运行 azure_workload.py（不设 PYTHONPATH）与 run.py --help / py_compile
docker run --rm --runtime runc --network none \
  -v /home/prologue:/home/prologue:ro -v /tmp/p5-verify:/out \
  -w /home/prologue prologue-modeling:ubuntu24.04 bash -euxo pipefail -c '
    rm -f /out/azure.csv /out/workload.json
    printf "TIMESTAMP,ContextTokens,GeneratedTokens\n2024-05-16 00:00:00.1234567+00:00,64,16\n2024-05-16 00:00:01.2234567+00:00,128,32\n" > /out/azure.csv
    python3 -B example/coarse_graph/azure_workload.py /out/azure.csv /out/workload.json --first-row 1 --requests 2
    python3 -B -c "import json; d=json.load(open(\"/out/workload.json\")); assert d[\"prefixes\"]==[] and len(d[\"requests\"])==2 and d[\"requests\"][1][\"arrival_ns\"]==1100000000"
    python3 -B example/coarse_graph/run.py --help
    python3 -B -m py_compile example/coarse_graph/run.py example/coarse_graph/azure_workload.py
  '

# 2. 清理临时目录，核查工作树仅含 Phase 5 闭包改动、零空白错误、零红线文件触碰
rm -rf /tmp/p5-verify /tmp/p5-engine
git diff --check -- src/python/prologue/verification example src/python/prologue/host/cli/commands/verify.py
git status --short
```
