# Phase 3 Round 2 最终审查报告（Step 7 定稿）

**审查基线**：仓库 `/home/prologue`，分支 `physics-modeling-and-modernization`，`HEAD = 875f400`（`git diff --numstat 875f400` 计 73 个已跟踪文件 `+3,027 / -3,232` 行，含 `phase3/plan.md`；另新增 11 个未追踪实现/测试文件，不含评审报告）  
**权威依据**：[AGENTS.md](file:///home/prologue/AGENTS.md)、[outline.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/outline.md)、[swarm-workflow.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/swarm-workflow.md)（§4.1–§4.2）、[phase-3-graph-probes-platform-closure.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phases/phase-3-graph-probes-platform-closure.md)、定稿 [phase3/plan.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase3/plan.md)、[review-r1.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase3/reviews/review-r1.md) 及四份项目技能文档。

---

## 1. 总体结论（Overall Verdict）

**结论：`REDO`**

Round 2 在 4 项 Round 1 阻塞项中彻底关闭了 **MF-2、MF-3**，并完成了 **MF-4 的核心轨迹解码强类型迁移**（仅原始证据核验覆盖缺口归并至 MF-6 跟踪）：
- **MF-2 已关闭**：[sampling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py) 已全面切换至 `NativeBridge` 并校验返回码与字节路径编码，双版本 Python 单测通过；
- **MF-3 已关闭**：[native_calls.cpp](file:///home/prologue/src/probes/ascend/native_calls.cpp) 与新增 [fd.hpp](file:///home/prologue/src/probes/ascend/fd.hpp) 建立了完整的 ARM64 `release`/`acquire` 发布链（`directories` 字符串 → `runtime_directory` → `observation`）与冷启动 `unpublished_directory` 生命周期发现机制，[native_calls_test.cpp](file:///home/prologue/src/probes/ascend/tests/native_calls_test.cpp) 与 `runtime_timing_test` 在 GCC 13.3 TSan 与 ASan/UBSan 下 0 race / 0 leak / 0 UB 全绿；
- **MF-4 核心轨迹解码迁移完成（原始证据核验覆盖缺口由 MF-6 跟踪）**：[trace_store.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py) 一次性解码 `SdkTask`/`SdkApi`/`SdkQueue`/`SdkNotification`/`HostMarker`/`NativeCall`，核心分析消费者 [trace.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/trace.py)、[commands.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/commands.py)、[spans.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/spans.py)、[queue_dependencies.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py) 已清零裸 SDK/驱动 wire 键访问，830 MB 扩展 910B 双 rank `facts.json` 重算 SHA-256 逐字节一致。

但经双轮独立源码审计、只读隔离反事实/跨 invocation 实证与真实归档拓扑复测，确认存在 **2 项真阻塞缺陷（Must Fix）**，必须修复并完成轻量离线回归（**无需**占用 910B 重采原始数据）后方可封版：
1. **MF-5（MF-1 架构级未收敛 + 跨 invocation 角色豁免漏洞）**：[coarsen.cpp](file:///home/prologue/src/engine/core/graph/coarsen.cpp) 存在三处耦合缺陷——(a) 为迎合 [action_timelines.cpp:L63,L79](file:///home/prologue/data/physics-probing/phase3/round2/action_timelines.cpp#L63-L79) 在人工合成 `Host=7ns / Device=3ns` 下对 `completed_commands_ ∪ queued_` 全集相等的过严断言，引入 `service_cut` + `protected_positions`（`L150-L203`）误封 64.7%–95.2% 可证明安全的控制发射点并引发多组真实图边数净膨胀；(b) 图级全局 `waiters`（`L73,L101,L146-L149`）在 `moe-0` 上跨 action 误伤 4,563 个控制发射点，令 `moe-0` 跨 dequeue burst 降为 `0` 且边数反增 `+2.48%`；(c) `independent_thread`（`L208-L211,L278`）仅靠字符串角色 `descriptor.role != "submission"` 盲目放行空入根控制段，独立实测复现对未串行 `submission` 线程的跨 invocation 等待结果由 `28 ns` 偏移为 `53 ns`；
2. **MF-6（新检出实测必崩回归，同时闭环 MF-4 遗漏的原始证据核验覆盖）**：[verification.py:L695,L730](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py#L695-L730) 的 `NativeEffectEvidence.inspect_stream_roles` 与 `wait_matches` 残留继承改组合时的 `self.waits`，在进入命名流等待或事件信号等待匹配分支时必然抛出 `AttributeError: 'NativeEffectEvidence' object has no attribute 'waits'`（已在归档 `pp3-0` 与 `moe-0` 上隔离实测双分支复现）。

---

## 2. Round 1 阻塞项关闭复核（MF-1..MF-4）

| Round 1 编号 | 复核状态 | 独立核验事实与依据 |
| :---: | :---: | :--- |
| **MF-1** | **PARTIAL / NOT CLOSED（精化为 MF-5）** | 已落地 Pass 1 → Pass 2 两阶段框架、`submissions_out.empty()` 放行、拓扑势函数无环不变量（[coarsen.cpp:L133-L136,L286](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L286)）、`ActionExtraction` 边界护栏（`L177-L179`）、`burst_tail` 推进保护（`L227,L264`）、[source.py](file:///home/prologue/src/python/prologue/verification/core/source.py) 对齐、[action_timelines.cpp](file:///home/prologue/data/physics-probing/phase3/round2/action_timelines.cpp) 候选集完整性检查与 [samples.py](file:///home/prologue/data/physics-probing/phase3/round2/samples.py) `submission=True` 空隙剔除验证；**但 `service_cut`+`protected_positions`、图级全局 `waiters` 与 `independent_thread` 字符串角色盲豁免导致安全合并被大量误封、多组真实图边数净增且存在跨 invocation `submission` 等待违约，详见 MF-5**。 |
| **MF-2** | **CLOSED** | [sampling.py:L314,L335-L356](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/sampling.py#L314-L356) 改用 `NativeBridge` 并校验 `timing_start()` 与 `timing_stop(os.fsencode(path), os.fsencode(os.devnull))` 非零抛 `RuntimeError`，`qualify_observations`（`L296`）同步改用 `NativeCall.read`；全仓 `grep` 确认零残留 `AscendRuntimeTiming` 导入；Python 3.11/3.12 隔离复跑 [test_copy_sampling.py](file:///home/prologue/data/physics-probing/phase3/round2/test_copy_sampling.py) 3/3 子用例全过。 |
| **MF-3** | **CLOSED** | [native_calls.cpp:L42-L90,L461-L472](file:///home/prologue/src/probes/ascend/native_calls.cpp#L42-L90) 建立 `directories` 构造 → `runtime_directory.store(release)` → `observation.store(release)` 与热路径 `observation.load(acquire)` → `runtime_directory.load(acquire)` 完整 ARM64 happens-before 链；通过 `unpublished_directory` 哨兵使冷启动 `halSqCqAllocate` 可延迟发现 `PROLOGUE_NATIVE_RUNTIME_DIR`，同时在轻量模式 `prologue_set_runtime_enabled(0)` 后置空指针短路后续生命周期调用；[native_calls_test.cpp](file:///home/prologue/src/probes/ascend/tests/native_calls_test.cpp) 覆盖冷启动 `Allocate -> Send`、8 线程并发发布竞争与轻量模式抑制，GCC 13.3 TSan 与 ASan/UBSan 均 2/2 全绿零告警。 |
| **MF-4** | **核心轨迹解码迁移完成（原始证据核验缺口由 MF-6 跟踪）** | [trace_store.py:L109-L231,L373-L398,L456-L583](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py#L109-L231) 统一解码强类型 `SdkTask`/`SdkApi`/`SdkQueue`/`SdkNotification`/`HostMarker`/`NativeCall` 并以泛型 `Interval[Record]` 暴露；[trace.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/trace.py)、[commands.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/commands.py)、[spans.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/spans.py)、[queue_dependencies.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py) 核心路径清零裸 SDK/驱动 wire 键查找；扩展 910B 双 rank `0-facts.json`（`d7a75aec46d66515...`）与 `1-facts.json`（`de0e2cd4ed2465d1...`）独立重算 SHA-256 逐字节一致。但 [qualify_native_layer2.py:L21-L34](file:///home/prologue/data/physics-probing/phase3/round2/qualify_native_layer2.py#L21-L34) 仅运行了 `inspect_elided_waits`（7/7 pass）、`StreamEffects.inspect`、`inspect_host_fences` 与 `inspect_boundaries`（2 组 `pass`、5 组复现既有归档错误 `same_archived_error`），未覆盖 `inspect_stream_roles`/`inspect_signals`，对应 `NativeEffectEvidence` 缺口交由 MF-6 闭环。 |

---

## 3. Must Fix（阻塞项，共 2 项）

### MF-5：`coarsen.cpp` 的 `service_cut`/`protected_positions`、全局 `waiters` 与 `independent_thread` 角色盲豁免破坏 Host 粗化机制正确性与完整性

- **精确文件与行号**：
  - [coarsen.cpp:L73-L84,L100-L105](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L73-L105)（图级全局 `waiters[resource]` 聚合）
  - [coarsen.cpp:L142-L203](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L142-L203)（`observed_service`、`service_cut` 与 `protected_positions` 全图扩散封杀）
  - [coarsen.cpp:L208-L211,L278](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L208-L211)（`independent_thread` 凭 `descriptor.role != "submission"` 盲豁免所有 `submission` 线程）
  - 对应测试与校验驱动：[tests.cpp:L104-L136](file:///home/prologue/src/engine/core/graph/tests.cpp#L104-L136)、[action_timelines.cpp:L60-L81](file:///home/prologue/data/physics-probing/phase3/round2/action_timelines.cpp#L60-L81)
- **第一性原理根因分析与实测反例**：
  1. **`service_cut` + `protected_positions` 为迎合过严本地断言而封杀大量可证明安全的合并，并造成真实图边数净膨胀**：
     - 对串行设备流 $d_0 \to d_1 \to \dots \to d_k$，当 `StreamWait` 位于**同一串行 `control` 线程**且在提交段 $[c_0, c_k]$ 之后时（`wait.begin` 本身为硬切点），[timeline.cpp:L338-L350](file:///home/prologue/src/engine/core/serving/execution/timeline.cpp#L338-L350) 在 `wait.begin` 激活时同时连接 `completed_commands_[stream]`（已完工前沿）与 `queued_[stream]`（排队命令）到 `wait.finish`。
     - 粗化 $[c_0, c_k]$ 合法允许中间 kernel $d_1 \dots d_{k-1}$ 提早启动。在 [action_timelines.cpp:L32](file:///home/prologue/data/physics-probing/phase3/round2/action_timelines.cpp#L32) 人工构造的 Host-bound 合成耗时（`Host = 7 * count ns`, `Device = 3 ns`）下，提前启动使前缀命令在 `wait.begin` 前即完工并推进 `completed_commands_[stream]`；如 [wait-diagnostic.log:L2,L6,L9,L14](file:///home/prologue/data/physics-probing/phase3/round2/layer2/wait-diagnostic.log#L2-L14) 所示，`pp3-0` action 120 仅由 `[537, 539, 541, 543, 547, 549]` 变为 `[539, 541, 543, 547, 549]`、`tp2-f1` action 519 仅由 `[5585, 5587, 5589, 5591, ...]` 变为 `[5591, ...]`——仅去掉了同一串行流上已被保留尾部传递覆盖的已完成前缀冗余 `Signal` 边，**逐命令队列接受序（`accepted_in_order`）与真实队列前沿（`wait_frontiers`）100% 恒等**。
     - 为使 [action_timelines.cpp:L79](file:///home/prologue/data/physics-probing/phase3/round2/action_timelines.cpp#L79) 的 `waits == exact` 在 `zero=false` 下成立，[coarsen.cpp:L150-L203](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L150-L203) 将同一 action 内任何 `StreamWait` 之前的全部提交置为 `service_cut = true`，再以 `protected_positions` 按 `(role, site, implementation, pos)` 向全图无 wait 的同类作用域传染，直接封杀了 `tp2-f1` 95.2%（`2,239/2,352`）、`pd-0-prefill` 94.1%（`769/817`）、`pp3-0` 82.6%（`436/528`）与 `pd-1-decode` 64.7%（`1,210/1,870`）的可安全合并控制发射点。
     - 按 [phase3/plan.md:L452](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase3/plan.md#L452) 纪律，压缩比始终作为**客观观察值**（非硬数字门槛）；但该错误机制导致实际观察值明显异常退化：`tp2-f1` Host 仅 `8,834 → 8,770`（`0.9928×`），且 `pd-1-decode`（`15,416 → 15,672`，`1.0166×`）、`moe-0`（`39,252 → 40,226`，`1.0248×`）与 910B `layer3/extended` rank 0（Host `1,600,874 → 1,511,222` / `0.9440×`，Edges `2,598,682 → 2,664,776` / `1.0254×`，净增 `+66,094` 条边）均出现**边数净膨胀**。
  2. **图级全局 `waiters[resource]` 在 `moe-0` 上跨 action 误伤 4,563 个控制发射点**：
     - 在 `moe-0` 中，`thread/193`（`submission`）上仅存在 3 处 `stream/84` 等待：`12475`（action 2，`Scheduler.get_next_batch_to_run`）、`22839`（action 506）与 `31916`（action 994）。独立图拓扑可达性核查证实，三处等待均被本 action 的 `control` 链严格包夹（`177 →* 12475 →* 184`、`6959 →* 22839 →* 6966`、`12350 →* 31916 →* 12357`；仅各自 action 内存在 6 个并发控制事件 `[178..183]`/`[6960..6965]`/`[12351..12356]` 需由 `action_waits` 保护），**不可能与其他 action（如 `Scheduler.run_batch`）的 `control` 并发**。
     - 但 [coarsen.cpp:L73,L101,L146-L149](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L146-L149) 将 `waiters[stream/84]` 做成全图单一槽位并因 `control != submission` 置为 `absent`，毒化了 `Scheduler.run_batch` 内全部 `4,563` 个控制发射点，致使 `moe-0` 跨 dequeue burst 降为 **`0`** 且边数反增 `+2.48%`（`+974` 条）。
  3. **`independent_thread` 凭字符串角色 `descriptor.role != "submission"` 盲目豁免，导致跨 invocation 独立 `submission` 线程观察到错误入队前沿**：
     - [coarsen.cpp:L208-L211,L278](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L208-L211) 仅按字符串 `descriptor.role != "submission"` 判断图中是否存在可能跨 invocation 并发等待的独立线程，而非核验该线程的真实结构串行关系与目标流可见性。
     - 在 `prologue-modeling:ubuntu24.04`（GCC 13.3 只读隔离容器）直接链接当前 `coarsen.cpp` 实测复现 [tests.cpp:L104](file:///home/prologue/src/engine/core/graph/tests.cpp#L104) 场景（`launches()` 中 `control` 直接向 `stream` 发射，另含 1 个未参与首轮 invocation 的串行线程资源，推进至 `3 ns` 后在该线程插入 `StreamWait`）：
       - 仅将等待线程角色设为 `"waiter"`：`work_removed = 0`，`orig(3) = 28 ns == coarse(3) = 28 ns`；
       - 仅将同一等待线程角色改为 `"submission"`：`work_removed = 1`，**`orig(3) = 28 ns` vs `coarse(3) = 53 ns`**（粗化提前接受第二条命令，尾端 `Order` 仅延迟服务启动却无法阻止已入队命令被等待捕获；两图均通过 `CoarseGraph::validate()`）。
     - **关键结构对照（防止矫枉过正再次封死真实拓扑）**：同容器实测 [tests.cpp:L150](file:///home/prologue/src/engine/core/graph/tests.cpp#L150) 的两级异步发射 `dequeues()`（`control -> submission -> stream`）在 `3 ns` 向 `submission` 线程插入独立 `StreamWait` 时：`work_removed = 5`，**`orig(3) = 105 ns == coarse(3) = 105 ns`**——因 `submission` 线程本身承载首轮发射，其串行尾事件 `tails_[submission]` 因果后继于 `control` 末次释放，[timeline.cpp:L231-L237](file:///home/prologue/src/engine/core/serving/execution/timeline.cpp#L231-L237) 自动将后续 invocation 串行于其后。进一步核查全部 7 组真实拓扑证实：(a) 全部 `542/542` 个顶层 action 均含 `control` 线程（0 个无 `control` 的 action）；(b) 在 `pp3-0..2`/`moe-0`/`tp2-f1`/`pd-1-decode` 6 组拓扑中，所有含多发射 `control` burst 的 action 均驱动唯一 `submission` 线程（无未触达额外线程）；(c) `pd-0-prefill` 存在第二个 `submission` 线程 `res 1`（`thread/323`，Mooncake KV 发送线程），其在全图仅在 action 292 出现 8 个事件且全部面向 `service:kv_transport`（`0` 条 stream 边、`0` 个 stream wait），不涉及 `stream:execution`。因此绝不可简单删除 `role != "submission"` 把所有 `submission` 线程一刀切视作独立观察者（否则会把 7 拓扑 Pass 1 控制粗化再次清零），而须按真实结构/因果关系判定。
  4. **只读隔离反事实对照（压缩比仅作客观观察值，严格区分 action / 整图 / 跨 invocation 口径）**：
     - 在只读隔离容器内移除 `service_cut`/`protected_positions` 并将 `moe-0` 被本 action 严格包夹的 `submission` 等待局部化后，**7 拓扑全部通过 `CoarseGraph::validate()`、`prologue templates`（7/7）、`SourceEvidence.validate_mapping()`（7/7）、`prologue_graph_tests`（2/2）；7 拓扑 action 口径在 `zero=true` 下 `exact_wait_dependencies = 2,459/2,459`、`wait_frontiers = 2,459/2,459`、`accepted_in_order = 13,456/13,456` 100% 一致，`zero=false` 下 `wait_frontiers = 2,459/2,459` 与 `accepted_in_order = 13,456/13,456` 100% 一致（差异 100% 为同串行流已完成前缀），整图口径 6/7 通过（`pd-1-decode` 非零服务止于基线既有环 `(lane=2, order=3401)`）**：

| 拓扑图（客观观察值） | Round 2 现状（Host / Edges / xdq） | 反事实去除 `service_cut` + 局部化跨线程 wait（Host / Edges / xdq） | 反事实 action 口径（`wait_frontiers` / `accepted`） |
| :--- | :---: | :---: | :---: |
| `pp3-0` | `0.9675×` / `0.9869×` / `7` | `0.776×` / `0.943×` / `91` | `134/134` & `537/537`（zero & nonzero 均 100%） |
| `pp3-1` | `0.9696×` / `0.9878×` / `7` | `0.773×` / `0.943×` / `99` | `145/145` & `576/576`（zero & nonzero 均 100%） |
| `pp3-2` | `0.9633×` / `0.9861×` / `10` | `0.771×` / `0.943×` / `102` | `145/145` & `602/602`（zero & nonzero 均 100%） |
| `moe-0` | `0.9583×` / **`1.0248×`** / **`0`** | `0.680×` / `0.927×` / `1,211` | `964/964` & `6,722/6,722`（action 与整图均 100%） |
| `tp2-f1` | `0.9928×` / `0.9968×` / `7` | `0.722×` / `0.903×` / `379` | `624/624` & `2,428/2,428`（75/75 nonzero diff 全为连续前缀缩减） |
| `pd-0-prefill` | `0.9798×` / `0.9894×` / `3` | `0.652×` / `0.870×` / `149` | `273/273` & `846/846`（zero & nonzero 均 100%） |
| `pd-1-decode` | `0.9592×` / **`1.0166×`** / `8` | `0.819×` / `0.976×` / `307` | `174/174` & `1,745/1,745`（整图零服务 100%，非零服务止于基线环） |

- **影响范围**：Phase 3 第一核心支柱（RC-1 宿主异步发射粗化）在真实工作负载上被错误约束抵消并引入边数净膨胀，且跨 invocation `submission` 线程等待存在边界违约。
- **归属生产者**：[coarsen.cpp](file:///home/prologue/src/engine/core/graph/coarsen.cpp)（同步更新 [tests.cpp](file:///home/prologue/src/engine/core/graph/tests.cpp) 与离线验证驱动 [action_timelines.cpp](file:///home/prologue/data/physics-probing/phase3/round2/action_timelines.cpp)）。
- **最小修复边界**：
  1. 删除 [coarsen.cpp:L150-L203](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L150-L203) 中针对同线程串行 `StreamWait` 的 `observed_service`、`service_cut` 与 `protected_positions` 整段逻辑（保留 `signal[target]` 与 `ActionExtraction` 的 `retained_by` 保护 `L174-L181`）；
  2. 对非 `control` 线程上的 `StreamWait`（如 `moe-0` `thread/193`），仅当该 `wait.begin` **未被**其所属 action 的 `[control_enter, control_exit]` 因果链严格包夹（无法证明 `action_control_enter →* wait.begin →* action_control_exit`）时才纳入图级全局 `waiters`；被本 action 严格包夹的 `submission` 等待仅作用于 `action_waits[action]`，完整守护本 action 内并发等待与 `submission_thread_wait`/`cross_thread_wait`；
  3. 废弃 [coarsen.cpp:L208-L211](file:///home/prologue/src/engine/core/graph/coarsen.cpp#L208-L211) 的 `descriptor.role != "submission"` 字符串豁免，改按**抽取后在独立 `Timeline::insert` 下仍成立的串行资源顺序与目标流可见性**判定跨 invocation 独立观察者：若存在其他 `Thread` 资源 $T' \neq T$ 在图中无事件（未知外部线程，同时拦住 `"waiter"` 与 B1 的未触达 `"submission"` 反例）、或非 `submission` 角色、或涉及目标流而其所属 action 的串行尾事件未因果后继于 burst 尾端 `tail`，则保留原提交根；对仅操作非流 `service`（如 `pd-0-prefill` 的 `thread/323` `service:kv_transport`，全图 0 stream 边/0 stream wait）或串行尾事件已严格后继于 burst 尾端（如 `dequeues()` 与其余 6 组真实拓扑）的 `submission` 线程正常放行。同步在 [tests.cpp:L104-L136](file:///home/prologue/src/engine/core/graph/tests.cpp#L104-L136) 将 `wait_observes_the_previous_invocation` 扩展至 `"waiter"` 与 `"submission"` 两种角色，并补一条 `dequeues()` 两级发射跨 invocation `submission` 等待正向等价用例；
  4. 校准 [action_timelines.cpp:L60-L81](file:///home/prologue/data/physics-probing/phase3/round2/action_timelines.cpp#L60-L81) 验收口径并在报告中明确与 `plan.md` §6.2 `100% EXACT_MATCH` 的对齐说明：
     - `zero=true`：保持严格逐项相等 `waits == exact && waits == frontiers && commands == accepted`；
     - `zero=false`：严格断言 `waits == frontiers && commands == accepted`，且每处 `candidate != snapshot` 必须满足**同一串行流上的连续末尾后缀关系**（`!candidate.empty() && candidate.size() <= snapshot.size() && std::equal(candidate.rbegin(), candidate.rend(), snapshot.rbegin())`，且全部被省去的前缀命令与 `*candidate.begin()` 位于同一串行流并按流因果序严格先于 `*candidate.begin()`，绝不采用会误放 `{4, 6}` 对 `{4, 5, 6}` 的 `std::includes + *rbegin()`）；
  5. 离线重跑 Layer 2 七拓扑回归（分列 action 口径、整图口径及 `pd-1-decode` 基线环、跨 invocation `tests.cpp`、`SourceEvidence`、`StreamEffects`、`samples.py` 与 `fitted.json`）及 Layer 3 已封存 910B Run 2/4 离线重投影与 `HostCostSamples` 跨 dequeue 对齐（**无需**占用 910B 重采）。

---

### MF-6：`reference/verification.py` 的 `NativeEffectEvidence.inspect_stream_roles` 与 `wait_matches` 访问不存在的 `self.waits` 导致进入分支即崩 `AttributeError`

- **精确文件与行号**：
  - [verification.py:L27-L35](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py#L27-L35)（`NativeEffectEvidence.__init__` 改为组合 `self.recording = SdkRecording(...)` 后未透出 `waits`）
  - [verification.py:L688-L700](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py#L688-L700)（`inspect_stream_roles` `L695`：`if row.api in self.waits:`）
  - [verification.py:L726-L743](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py#L726-L743)（`wait_matches` `L730`：`if row.api in self.waits:`，由 `inspect_signals` `L824` 调用）
  - 对应 `SdkRecording.waits` 定义与生产调用链：[recording.py:L243-L246](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/recording.py#L243-L246)、[source.py:L536-L565](file:///home/prologue/src/python/prologue/verification/core/source.py#L536-L565)
- **真实触发路径与实测反例**：
  - Round 1 将 `NativeEffectEvidence` 从继承 `SdkRecording` 改为组合 `self.recording`，但 `L695` 与 `L730` 两处 `self.waits` 漏迁。因 Qwen3-8B TP2 的 `stream_wait_declarations = 0` 且 `signal_waits = 0`，同时 [qualify_native_layer2.py:L21-L34](file:///home/prologue/data/physics-probing/phase3/round2/qualify_native_layer2.py#L21-L34) 未调用 `inspect_stream_roles`/`inspect_signals`（生产入口 `ProductionEvidence.observe_rank` 亦先执行前置 effect/boundary/service/submission/payload 核验，随后才在 `L563-L564` 调用这两条检查），该缺陷在 R1/R2 漏网。
  - 在 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）对真实归档拓扑直接触发两条分支实测复现：
    ```text
    pp3-0: points=12, decls=3, wait_gens=12
      inspect_stream_roles EXC: AttributeError: 'NativeEffectEvidence' object has no attribute 'waits'
      wait_matches         EXC: AttributeError: 'NativeEffectEvidence' object has no attribute 'waits'
    moe-0: points=0, decls=0, wait_gens=974
      inspect_stream_roles OK: {'named_streams': 0, 'point_declarations': 0, 'stream_wait_declarations': 0}
      wait_matches         EXC: AttributeError: 'NativeEffectEvidence' object has no attribute 'waits'
    ```
- **影响范围**：任何实际进入 `inspect_stream_roles` 命名流等待分支（`owner in declarations`）或 `inspect_signals -> wait_matches` 事件信号等待匹配分支的 Ascend 捕获均必然崩溃，并导致 R1 MF-4 要求的独立原始证据核验未全路径闭环。
- **归属生产者**：[verification.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py)（`NativeEffectEvidence`）。
- **最小修复边界**：
  1. 将 [verification.py:L695](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py#L695) 与 [verification.py:L730](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py#L730) 的 `self.waits` 修正为 `recording.waits`（`L695`）与 `self.recording.waits`（`L730`），直接复用已有的 `SdkRecording.waits`；
  2. 在回归验证（如 `qualify_native_layer2.py` 或单测）中以归档输入（如 `pp3-0` 命名声明与真实 wait generation、`moe-0` wait generation）分别触达 `inspect_stream_roles` 与 `wait_matches` 两条分支，同时保留 5 组归档数据的既有 `same_archived_error` 基线口径。

---

## 4. Suggestions（非阻塞建议，共 4 项）

1. **S-1：在 `src/probes/ascend/CMakeLists.txt` 中为 `native_calls_test` CTest 入口显式清理 `LD_PRELOAD`**
   - 隔离复测发现，在默认设置 `LD_PRELOAD=/opt/prologue/lib/libprologue_ascend_observer.so:/opt/prologue/lib/libprologue_gloo.so` 的 `prologue-cohesion-sglang:ubuntu22.04` 镜像中直接运行 `ctest` 会因加载旧版预装库（`prologue_set_runtime_enabled` 签名不兼容）导致 `native_calls_test` 误崩 `cannot enable structural recording`；清零 `LD_PRELOAD=` 后立即 0.02 s 通过。建议在 [src/probes/ascend/CMakeLists.txt:L41-L42](file:///home/prologue/src/probes/ascend/CMakeLists.txt#L41-L42) 的 `add_test` 中增加 `"LD_PRELOAD="` 以保证开箱即跑。
2. **S-2：延续 R1 工程打磨项（低成本顺手收敛）**
   - [reference/verification.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/reference/verification.py) 精简逐方法 `recording = self.recording` 样板并补齐 Closure B 剩余公开方法类型注解；[profiling.py:L438-L452](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L438-L452) 缓存 `libascendcl.so` / `CDLL(None)` 句柄；[runtime_timing.cpp:L130-L131,L250-L251](file:///home/prologue/src/probes/ascend/runtime_timing.cpp#L130-L131) 与 [native_calls.cpp:L153](file:///home/prologue/src/probes/ascend/native_calls.cpp#L153) 顺手升级 `registration_failure` 内存序与 `open(2)` `EINTR` 重试。
3. **S-3：延续 R1 `dumper.patch` 与 Phase 4 交接备忘**
   - 未来升级 `dumper.patch` 时记录 `RingBuffer::Push` 失败计数并随 `timing_stop` 回传；Phase 4 统一收口 [work_features.cpp:L126-L137](file:///home/prologue/src/engine/core/performance/work_features.cpp#L126-L137) 2-slot 打包缓存、`WorkKind : std::uint8_t` 与 `types.hpp` 过渡构造。
4. **S-4：隔离验证脚本兼容只读源码挂载**
   - [test_clocks_and_services.py:L111](file:///home/prologue/data/physics-probing/phase3/round2/test_clocks_and_services.py#L111) 与 [test_sdk_queue_clock.py:L15](file:///home/prologue/data/physics-probing/phase3/layer1/test_sdk_queue_clock.py#L15) 在只读挂载 `-v /home/prologue:/repo:ro` 下会尝试向源码/构建树写文件，后续沉淀到受控测试目录时建议默认使用 `TemporaryDirectory()`。

---

## 5. 验证复核（Verification Summary）

### 5.1 构建、静态检查与三层实测复核

以下验证项由 Step 5–7 在只读挂载与隔离容器（`--runtime runc --network none`）下独立复跑或核验原始产物完成（未改动任何仓库源码与数据资产）：

| 验证项 | 独立复核环境与执行方式 | 复核结果 |
| :--- | :--- | :--- |
| **Zero-JSON 领域头传递门禁** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0）：对 7 个领域头与 `graph_io.hpp` 执行 `g++ -std=c++23 -x c++ -E -H` | **PASS**：`dependency_order`/`state`/`types`/`observation`/`graph`/`coarsen`/`projection` 全为 `0` 命中；仅 `graph_io.hpp` 为 `1` 命中。 |
| **C++23 引擎 Release + Debug ASan/UBSan + CTest** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，`--runtime runc --network none`）：独立构建两构型并运行 `ctest` | **PASS**：两构型 0 error / 0 warning；`prologue_performance_tests` 与 `prologue_graph_tests`（含 4 项新增粗化单测）2/2 全过（Debug ASan/UBSan 2.61 s）。 |
| **Native Probes GCC 11.4 编译与单测** | `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4.0，`--runtime runc --network none`）：全量编 `ascend`（observer + weights）与 `pytorch`（gloo）并运行 CTest | **PASS（含环境注记 S-1）**：0 error / 0 编译器 warning，产出 `libprologue_ascend_{observer,weights}.so` 与 `libprologue_gloo.so`；`runtime_timing_test`（0.13 s）通过；`native_calls_test` 在清 `LD_PRELOAD=` 后通过（默认镜像旧 `LD_PRELOAD` 下因旧 `.so` 符号签名冲突而失败，见 S-1）。 |
| **Native Probes TSan & ASan/UBSan** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，挂载 `/usr/local/Ascend/.../include:ro`，`-DPROLOGUE_PROBE_TESTS_ONLY=ON`） | **PASS**：TSan（0.78 s）2/2 通过、0 data race；ASan/UBSan（1.34 s）2/2 通过、0 leak / 0 UB（含 `runtime_timing_test` + `native_calls_test`）。 |
| **Ruff Lint 与残留导入检查** | 宿主机 `ruff 0.15.20` 覆盖全部 Closure B 与外部适配文件；全仓 `grep` 检查已删符号/模块 | **PASS**：`All checks passed!`；0 处残留旧导入。 |
| **Python 3.11 / 3.12 编译、单测与 `control` 隔离** | `prologue-modeling`（3.12.3）、`prologue-cohesion-sglang`（3.11.15，`LD_PRELOAD=`）、`prologue-cohesion-control`（`--entrypoint python3`） | **PASS（MF-2 闭环）**：29 模块双版本 `py_compile` 通过；`CopySamplingTest` 1/1（3 子用例）、`ClockTests` + `ServiceTests` 5/5、`SDKQueueClock` 3/3 全过；`control` 镜像无 `torch_npu` 洁净导入 `shared` + `control` 通过。 |
| **Closure B 原始证据核验与 MF-6 实测** | AST 扫描全部 29 个 Closure B Python 文件 + 在 `prologue-modeling` 隔离容器内对 `pp3-0` 与 `moe-0` 实测 `NativeEffectEvidence.inspect_stream_roles` 与 `wait_matches` | **FAIL（MF-6）**：现有 `qualify_native_layer2.py` 仅跑 `elided_waits`（7/7 pass）与 `StreamEffects`/`host_fences`/`boundaries`（2 组 `pass`、5 组 `same_archived_error`）；独立实测确认 `pp3-0` 上 `inspect_stream_roles` 与 `wait_matches` 均抛 `AttributeError: ... 'waits'`，`moe-0` 上 `inspect_stream_roles` 返回零计数、`wait_matches` 抛同一 `AttributeError`。 |
| **Layer 2 七拓扑回归、跨 invocation 反例、代价覆盖与 24 组漂移** | 独立核验 `round2/layer2/` 全部产物（`topology-results.json`、`timelines.json`、`pd-cycle.json`、`sample-coverage.json`、`fitted.json`、`drift-results.json`）；隔离容器实测 B1 跨 invocation 反例与反事实粗化 | **FAIL（MF-5）**：(1) **既有通过项与覆盖**：7/7 通过 `SourceEvidence`、无/有 evidence 一致性、24/24 漂移（线性 0 ns、非线性最大 834 ns vs 7.5 ms）；**action 口径** 7 拓扑在零/非零服务下均匹配 `2,459/2,459` waits 与 `13,456/13,456` commands；**整图口径** 6 拓扑（`2,285` waits / `11,711` commands）零/非零均过，`pd-1-decode` 零服务 `174/174` & `1,745/1,745` 通过，非零服务止于基线/候选共有的动态等待环 `(lane=2, order=3401)`（隔离重放匹配环前 10 条命令）；**代价采样与拟合（§6.2）**：[fitted.json](file:///home/prologue/data/physics-probing/phase3/round2/layer2/fitted.json) 含 `2,182` 个 `host_interval` 与 `1,289` 个 `config_residual` 拟合项，[sample-coverage.json](file:///home/prologue/data/physics-probing/phase3/round2/layer2/sample-coverage.json) 覆盖 `34,076` 条有同跑标签 Host 区间与 `15,162` 条缺失，42 个跨 dequeue burst 中 11 个有同跑前缀、31 个缺失，全部 42 个 / 142 处空隙通过 `submission=True` 隔离空隙剔除（0 ns 偏差）；(2) **阻塞失败项**：现状受 `service_cut`+全局 `waiters` 误封导致 `moe-0` 0 条跨 dequeue 且 `moe-0`/`pd-1-decode` 边数净增；**跨 invocation 口径**独立复现 `launches(submission)` `28 ns → 53 ns` 违约（对照 `dequeues(submission wait)` `105 == 105`）。 |
| **Layer 3 910B 四模式基线、离线重投影与强类型 SHA-256** | 独立核验 `layer3/extended/{metrics,device-metrics}.json`、`round2/layer3/work/{0,1}-facts.json` SHA-256、`round2/layer3/{host-long-final,extended}/{0,1}-host-qualification.json` 与 `extended/work/0-graph.json` 规模 | **PARTIAL（MF-4 核心 PASS / 受 MF-5 牵连）**：(1) **§6.3 四模式基线与轻量读回**：同口径 `extended` 中位请求 E2E 基线 `35.919 s`、Structural `262.580 s`（`3,557,021,585 B`）、Lightweight `38.518 s`（`446,579,028 B`、0 个 JSONL，设备导出含 `38,036` 条 HCCL 与 `253,077` 条 kernel）；(2) **强类型解码与跨 dequeue 离线对齐**：双 rank `facts.json` SHA-256 逐字节一致；Run 2/4 离线重投影后，单 rank `mapping=consistent`、`timing=compatible` 通过（默认 Run 2 无 `--resource-trace`，联合 `native_case` 仍诚实标注 `incomplete`），短窗跨 dequeue 两 rank 各 `192/192` exact（0 missing，各剔除 602 空隙），长窗 rank 0 `1,543/1,544` exact（1 missing，4,851 空隙）、rank 1 `1,544/1,544` exact（0 missing，4,852 空隙）；(3) **受 MF-5 牵连**：`extended` rank 0 现状 Host 仅 `1,600,874 → 1,511,222`（`0.9440×`）且总边数由 `2,598,682` 增至 `2,664,776`（`1.0254×`，净增 `+66,094` 条边）。 |

### 5.2 Step 7 独立核验吸收与处置摘要

经对照源码、隔离编译实测及 Layer 2/3 原始 JSON 产物逐条独立核验 Step 6 补充建议，全部 5 项均经核实具备真实价值，按 `swarm-workflow.md` §4.2 纪律精准吸收并界定边界（零引入冗余防御或吹毛求疵项）：
- **吸收并精准界定进 MF-5（2 项）**：
  - **B1（补入跨 invocation `submission` 等待反例，并补齐防矫枉过正结构边界）**：独立在 GCC 13.3 隔离容器复现 `launches(submission)` `28 ns → 53 ns` 违约，同时对照复测 `dequeues(submission wait)` `105 == 105` 并核验全部 7 拓扑 action/thread 结构（`542/542` 顶层 action 均含 `control`、`pd-0-prefill` `thread/323` 仅交互 `service:kv_transport`），吸收为 MF-5 根因第 3 点与最小修复步骤 3（去除角色字符串盲豁免、改按结构串行与目标流可见性判定，并扩展 `wait_observes_the_previous_invocation` 覆盖双角色，同时避免误杀 7 拓扑 Pass 1 粗化）；
  - **B2（修正 MF-5 观察值口径、后缀等价判据与验证范围分层）**：(a) 按 `plan.md:L452` 明确受保护发射点与净边膨胀为根因、压缩比作观察值；(b) 核实初稿 `std::includes + *rbegin()` 会误放 `{4, 6}` 对 `{4, 5, 6}`，修正为同一串行流连续末尾后缀校验并与 `plan.md` §6.2 `EXACT_MATCH` 对齐；(c) 在 §5.1 明确切分 action、整图（含 `pd-1-decode` 环前 10 命令隔离重放）与跨 invocation 三套口径。
- **吸收进 MF-4 / MF-6 闭环表述（1 项）**：
  - **B3**：独立核验 `qualify_native_layer2.py` 覆盖范围及 `pp3-0` / `moe-0` 双分支实测结果，修正 §1–§2 的 MF-4 闭环表述（核心解码迁移完成、原始证据核验缺口归 MF-6 跟踪），并在 MF-6 精确写明 `inspect_stream_roles` 与 `wait_matches` 各自触发条件与 `ProductionEvidence.observe_rank` 前置执行顺序。
- **吸收进 §5.1 验证复核事实（2 项，不膨胀为新 Suggestion）**：
  - **非阻塞 1 & 2**：独立核对 `fitted.json`、`sample-coverage.json`、`layer3/extended/{metrics,device-metrics}.json` 及 `round2/layer3/*-host-qualification.json` 全部原始数字吻合，直接补记入 §5.1 Layer 2 代价覆盖与 Layer 3 四模式基线及跨 dequeue 缺测统计，保持 §4 Suggestions 精简（仍为 S-1..S-4）。
