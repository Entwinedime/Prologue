# Phase 4 执行计划：C++23 仿真引擎全核心收口闭包（Closure C）

> **文档状态**：Step 3 定稿（由 `p4-plan-merge-gemini` 独立对照源码、隔离容器工具链与 `AGENTS.md`/`swarm-workflow.md` §4.1 逐条核验并精选合入 Step 2 建议，已删除临时建议稿 `plan.gpt-suggestions.md`，可进入 Step 4 实施）
> **基线仓库**：`/home/prologue`，分支 `physics-modeling-and-modernization`，`HEAD = 0b441f0`（Phase 1–3 已封版推送）
> **工作闭环**：**Closure C（基线 77 文件 / 10,859 行 → 收口 75 文件，含 73 实现/构建文件 + 2 新增测试文件，`git ls-files` 精确核对）** + 显式交接的 Phase 2/3 C++ 接缝收口（零侵占 Phase 5–6 Python 闭包）
> - `src/engine/core/contracts/`（7 文件 / 765 行）
> - `src/engine/core/templates/`（15 文件 / 3,387 行）
> - `src/engine/core/serving/`（35 文件 / 4,214 行）
> - `src/engine/adapters/`（10 文件 / 1,206 行）
> - `src/engine/tools/`（8 文件 / 1,182 行）
> - `CMakeLists.txt` + `src/engine/CMakeLists.txt`（2 文件 / 105 行）
> - 显式交接的 Phase 2/3 C++ 接缝：`src/engine/core/graph/`（清零 3 处 `shared_ptr<const nlohmann::json>` 过渡缝与补齐 `WorkKind : std::uint8_t`）、`src/engine/core/performance/`（清理 `WorkCoordinates::by_scope_`、吸收 Phase 2 S-5/S-6、`WorkFeatures` 零 JSON 热路径与 `GapCollector`）、`src/probes/ascend/CMakeLists.txt`（仅最小适配顶层 `add_subdirectory`，保持独立构建不变）
> **工具链真值（隔离容器实测核验）**：
> - `prologue-modeling:ubuntu24.04`（aarch64 Ubuntu 24.04，`--runtime runc --network none`）：**GCC 13.3.0** / CMake 3.28.3 / Ninja / `nlohmann-json3-dev 3.11.3` / OpenSSL 3.0 / Python 3.12.3 / `libasan8` / `libubsan1` / `libtsan2`（无 `/usr/local/Ascend`，宿主机 `/usr/local/Ascend/cann-8.5.0/aarch64-linux/include` 可只读挂载用于探针 observer 编译与 CTest 验证）
> - `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4.0 / CMake 3.22.1）：探针完整独立构建回归验证环境（复现 `docker/images/sglang/Dockerfile` 的 `observer` + `weights` + `gloo` 与默认 `LD_PRELOAD` 下 CTest）
> - `prologue-control:stage2-qualified-hooks`（Python 3.11.15）：无卡端到端预测回归控制端容器

---

## 1. Top-Down Big Picture 与根因诊断

### 1.1 系统定位与 Phase 4 双主线目标

Phase 2（Closure A：`core/performance/`）与 Phase 3（Closure B：`core/graph/` + `src/probes/`）已经完成了物理机制性能层与因果保真 Host 粗化/探针硬化。Phase 4 承接全仓剩余全部 C++ 代码（Closure C，77 文件 / 10,859 行），一次性达成 **全仓 100% C++ 代码（`src/engine/` + `src/probes/`）现代化收官**，并在双主线上交付四大核心成果：

1. **剥离编译期元数据与在线运行期热路径（含明确校验所有权迁移）**：让在线仿真动作实例化只构建轻薄的执行骨架（资源、事件、因果边、同步/状态边界、共享绑定、预计算代价特征索引与运行期必须的动态不变量），彻底停止在每个动作的 300+ 嵌套作用域里重复拷贝编译期表达式树、整块绑定 JSON 并重跑静态全图拓扑+可达性校验。
2. **达成 100% `core/` 纯领域头文件与非 I/O 源文件零 `nlohmann` 渗透（连同 `json_fwd.hpp` 清零）**：效仿 Phase 2 `performance_io` 与 Phase 3 `graph_io`，将 `contracts/`、`templates/`、`serving/` 的全部 JSON 编解码与规范字节生成收拢到 5 个边缘 `*_io.{hpp,cpp}`；以强类型 C++23 结构体、`std::variant` + `std::visit` 与 `std::expected` 取代核心热路径 676 处 `.at()` 键查找与 270+ 处混用异常。
3. **补齐低开销单轨迹缺口扫描（`--collect-gaps`）与修复引擎边界缺陷**：提供不中断、零图拷贝、按共享域去重、显式声明轨迹覆盖边界且绝不伪造预测结果的 `--collect-gaps` 扫描模式，为 Phase 6 宿主批量补采奠定引擎底座；同步修复 `execution_inputs.cpp` 实测条件布局/因果上界传播缺陷与 `StreamPeer` 分片/`EINTR`/`SIGPIPE` 及 `serve-batch` 显式复位握手缺陷。
4. **结构瘦身、去兄弟猜忌防御与统一构建纳管纯 CPU/Observer 探针测试**：拆除单实现 `adapters/registry` 虚表、合并 3 份薄 observer 头文件、收口 `core/contracts/` 与 `core/templates/` 碎文件；顶层 `CMakeLists.txt` 统一纳管 `prologue_gloo` 与 `src/probes/ascend` 测试/observer 构型及 ASan/UBSan/TSan 开关，同时 100% 保留既有 CLI、Python `PredictionSession`/`StructureVerification` 与 GCC 11.4 Docker 独立构建契约（不破坏 Phase 5–6 调用方）。

### 1.2 五大实证根因诊断（基于 `HEAD = 0b441f0` 逐文件源码审计）

| 根因编号 | 现状规模与实证数据 | 精确代码锚点 | 深层架构根因 |
| :--- | :--- | :--- | :--- |
| **RC-1：在线实例化携带编译期重包袱并重复静态全图校验** | Closure C 在线仿真热路径每动作实例化 300+ `GraphScope` 时，逐 scope 深拷贝 `constants`、`arguments`（在线读次 = 0）、`guards`、`bindings`（每 scope `make_shared<json>` 整树深拷贝）、`shape_rule`、`KvAccess::rule`（在线与 `--trace` 读次均为 0），且在 `instantiate()` 末尾**每动作重跑 `CoarseGraph::validate()`**（完整 Kahn 拓扑排序 + 全区间可达性 DFS）及 `Timeline::insert` $O(R^2)$ 资源查找；`WorkFeatures` 每动作重遍历 `shape_rule`/`guards` 提取参数名并解析 JSON `members`。 | `core/templates/instance.cpp:36-59,74-90,124-258`；`core/graph/graph.cpp:37-250`；`core/performance/work_features.cpp:76-120`；`core/serving/execution/timeline.cpp:117-160` | 离线观测/模板编译图与在线仿真图共用同一重型构造路径，缺乏 `Runtime` vs `Full` 实例化分层、静态特征索引预计算（`ScopeCostSpec`）以及“静态库校验 vs 逐调用动态约束”的清晰单所有权切分。 |
| **RC-2：`nlohmann::json` 深度渗入全部剩余核心与热路径字符串查表** | Closure C 现存 **24 个头文件**直接包含 `<nlohmann/json.hpp>`（含 `contracts/serving.hpp`、`templates/{library,selection}.hpp`、`serving/` 下 11 个头文件），且 `work_features.cpp`/`selection.cpp`/`families.cpp`/`production.cpp`/`supplement.cpp` 均在核心算法中直接构造 JSON 文档做键/等价比较；Closure C `.cpp` 共计 **676 处 `.at()`**（`library.cpp` 107、`native.cpp` 79、`supplement.cpp` 79、`execution_inputs.cpp` 68、`workers.cpp` 58、`serving.cpp` 55、`cpu_messages.cpp` 49、`service.cpp` 30）与 **270+ 处 `throw`**；`core/graph/` 尚留 3 处 `shared_ptr<const nlohmann::json>` 过渡缝（Phase 3 S-3）。 | `core/contracts/{context_values,expression,serving}.hpp`；`core/templates/{library,selection}.hpp`；`core/templates/{selection,families,production,supplement}.cpp`；`core/performance/work_features.cpp:14-73`；`core/serving/` 下 11 头；`core/graph/{types,observation,graph}.hpp` | 缺少清晰的边缘 I/O 隔离层（`template_io`、`serving_io`）与强类型内部领域模型，IPC 帧、模板结构、传输键、资源 RPC、动作输出均以裸 `nlohmann::json` 贯穿核心，且把预期业务分支（`TemplateGap`/`CostGap`）与内部逻辑错误混用异常抛出。 |
| **RC-3：缺少低开销单轨迹全缺口扫描能力** | `ServiceTimes::action` 与 `ServiceTimes::external` 遇首个缺失模型即抛 `CostGap` 中止整个控制会话，`WorkCosts::timing(stop_at_gap=false)` 仅记 `first_gap` 且多步 descriptor 遇首步缺口即早退，无法在一次仿真轨迹中摸清长流/多并发场景（如 Phase 2 的 5 场多并发作业停于首缺口 `VocabParallelEmbedding` `interval=67`）所访问到的全部缺口。 | `core/serving/service_times.cpp:34-69`；`core/performance/work_costs.cpp:108-211`；`tools/commands.cpp:356-386`；`tools/serving.cpp:144-244` | 性能求值层仅支持单点 `first_gap` 早停，缺乏按共享域去重、intern 共享定义表且遵守“占位推进不冒充真实预测”的轻量扫描器。 |
| **RC-4：引擎边缘边界缺陷与浅层单实现冗余** | (1) `execution_inputs.cpp:56-62,188-231,249-285`：`ExecutionInputs` 构造期未检 `"layout"` 存在性与越界、`endpoints`/`services` 在 `peer_handoffs` 双形态下缺少一致校验、`measured_timing` 对无实测服务而终结于逻辑边界的 work 未独立传播因果上界（且直接调用 `GraphTiming::conditioned` 会因重复 event 撞 `Timeline::insert:137` 或破坏 `consumed_inputs.py` 的 `source_event` 见证语义）、`host_tails` 缺失时裸抛 JSON 异常；(2) `tools/serving.cpp:32-94,178-200`：`StreamPeer` 基于 `FILE*` `getline`/`fwrite` 无法安全恢复部分读写/`EINTR` 且对断链写会触发 `SIGPIPE` 终止进程，`run_job` 在 `catch` 内发布 gap、在 `try` 外发布 result，且若 `Publication` 抛错会跳过 `peer.reset()` 或误中断后续 batch 作业；(3) `adapters/registry.{hpp,cpp}` 为唯一实现 `sglang` 维护 7 函数指针表与 `LocalWorkerBindings` 虚基类；`serving/` 存在 3 份 28–32 行零散 observer 头与 `contracts/{context_values.hpp,serving.cpp}` 碎文件。 | `core/serving/execution_inputs.cpp:56-62,188-231,249-285`；`core/serving/execution/{timing.cpp:20-50,timeline.cpp:130-146}`；`tools/serving.cpp:32-94,178-200`；`adapters/registry.{hpp,cpp}`；`core/serving/{observer,execution/observer,resources/observer}.hpp` | 历史原型迭代留下的单实现假想抽象、碎片化小头与不完整的外部输入/OS 边界及批处理协议握手处理。 |
| **RC-5：顶层构建未纳管 `src/probes/` 测试与 sanitizer 门禁** | 根 `CMakeLists.txt` 仅 `add_subdirectory(src/engine)`，未纳入 `src/probes/{pytorch,ascend}`，也无统一 sanitizer 构建选项；Phase 2 S-5/S-6 与 Phase 3 S-3（`WorkKind : std::uint8_t`、`WorkCoordinates::by_scope_`）待收口。 | `CMakeLists.txt`；`src/engine/CMakeLists.txt`；`core/graph/types.hpp:20`；`core/performance/{work_features.{hpp,cpp},performance_io.cpp:56-65,489-492}` | 探针与引擎构建割裂，常规 CPU CI/构建无法自动守护探针编译与并发测试。 |

### 1.3 目标总体架构（纯 C++23 零 JSON 核心 + 薄边缘 I/O + 统一构建）

```mermaid
flowchart LR
    subgraph EdgeIn["Outer Shell & Thin I/O Edges (ONLY place with nlohmann::json / yyjson)"]
        CLI["tools/commands.cpp + main.cpp\nstd::array CLI + --collect-gaps / --gap-fallback-ns"]
        SRVIO["tools/serving.cpp (UniqueFd/MSG_NOSIGNAL/Explicit Reset)\n+ core/serving/serving_io.{hpp,cpp}\nIPC Codec + ExecutionInputs + Result/GapReport JSON"]
        TPLIO["core/templates/template_io.{hpp,cpp}\nTemplateLibrary / Digest / Query / Evidence / Supplement JSON"]
        GRPIO["core/graph/graph_io.{hpp,cpp}\nNativeObservation / CoarseGraph / ActionLayout JSON"]
        PRFIO["core/performance/performance_io.{hpp,cpp}\nCostLibrary / TransportKey / GapReport / Points JSON (S-5, S-6)"]
        TRACE["tools/execution_trace.cpp + local_graphs.cpp\nTyped Observer -> JSONL (--trace) & Local Expansion"]
    end

    subgraph Core["100% Zero-JSON Pure C++23 Core (.hpp & non-*_io.cpp, GCC 13.3)"]
        CON["core/contracts/{expression,serving}\nExpressionOp + CanonicalJson + ServingAction + InvocationBindings"]
        GRP["core/graph/{state,types,observation,graph,projection,coarsen}\nWorkKind:uint8_t + ScopeWork + ScopeBindings + ScopeCostSpec"]
        TPL["core/templates/{entries,library,production,instance,selection,families,local,validation}\nInstantiationMode::{Runtime, Full} + std::expected Selection"]
        PRF["core/performance/{catalog,service_model,work_features,work_costs}\nZero-JSON Hot WorkFeatures + TransportIdentity + GapCollector"]
        SRV["core/serving/{observer,session,service_times,execution_inputs,controller/*,execution/*,resources/*}\nstd::variant ResourceService/NativeController + Fast Timeline"]
    end

    subgraph Adapter["Direct Concrete Adapter (prologue_sglang, no registry vtable)"]
        SGL["adapters/sglang/{templates,workers,actions,serving}\nZero-JSON Runtime Action/Worker Binding"]
    end

    subgraph Build["Unified Root CMakeLists.txt + CTest + PROLOGUE_SANITIZER"]
        T1["Engine CTests (4): performance + graph + templates + serving"]
        T2["Probes (PROLOGUE_BUILD_PROBES=ON, tests-only): prologue_gloo + runtime_timing_test\n(+ prologue_ascend_observer & native_calls_test when SDK include given)"]
    end

    CLI --> SRVIO & TPLIO & GRPIO & PRFIO
    SRVIO --> SRV & SGL
    TPLIO --> TPL
    GRPIO --> GRP
    PRFIO --> PRF
    CON --> GRP & TPL & SRV
    GRP --> TPL & PRF & SRV
    TPL --> SGL & SRV
    PRF --> SRV
    SGL --> SRV
    SRV -->|"Typed Observers"| TRACE
```

### 1.4 关键 Seam 的 Design-It-Twice 方案对比

#### Seam A：编译期模板元数据与在线运行期执行图拆分

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 A1（推荐）** | **单一 `CoarseGraph` 结构 + `InstantiationMode::{Runtime, Full}` + 预计算 `ScopeCostSpec` + 共享不可变 `ScopeBindings`/`ScopeWork`**：(1) 将 `ScopeInfo::bindings` 与 `ScopeInfo::work` 强类型化为不可变 `std::shared_ptr<const ScopeBindings>` 与 `std::shared_ptr<const ScopeWork>`（在线零深拷贝、零 JSON 解析，`ScopeWork::members` 用 `std::optional` 区分省略与空数组 `[]`）；(2) 在 `TemplateSelection::FamilyIndex` 构建期对每个候选最终选中的 `(candidate.definition, *candidate.guard, candidate.bindings->constants)` 一次性预计算 `std::shared_ptr<const ScopeCostSpec>` 并挂入运行期 `GraphScope`；(3) `TemplateLibrary::instantiate(..., InstantiationMode::Runtime)` 彻底跳过静态全图校验 `CoarseGraph::validate()` 与编译期元数据（`arguments`/`constants`/`guards`/`row_call`/`shape_rule`/`buffer`/`KvAccess::rule`/`environment`），同时保留在线必须的 `TensorObservation::allocation` 与逐调用动态不变量校验（声明 `packing` 时的动态行宽范围检查与 `WorkerBindings::bind` 实时通信路由校验，但 `Runtime` 校验后不保留 `PackedRows` 导出结构）；仅当 `--trace`、`--execution-inputs`、`instantiate` 或 `prologue_local_graphs` 需要完整结构对照时切换 `InstantiationMode::Full`。 | 1. **零双轨代码重复**：`Timeline`、`GraphDependencies`/`CommunicationLinks`/`WorkCosts`/`prologue execute` 全部共用同一 `CoarseGraph`；2. **热路径彻底减负且语义无漏洞**：每动作消除 300+ 次 JSON/map/Expression 深拷贝、100+ 次 `read_token_members` 重解析与整图 Kahn+DFS 重复校验，同时守住逐调用动态行切分与 live 通信路由不变量；3. **100% 兼容 `StructureVerification`（`--trace`）**：开启 `--trace` 时 `Full` 模式输出逐字段等价 JSONL，不破坏现有验证体系。 | **采纳** |
| 方案 A2 | 另起一套独立的 `ExecutionGraph` 类型，复制一份 `Timeline`/`GraphDependencies`/`CommunicationLinks`/`WorkCosts` 消费 `ExecutionGraph`。 | 制造双图双轨实现，`execute`/`work-costs`/`--trace`/`--execution-inputs` 仍需 `CoarseGraph`，导致千余行核心逻辑被迫模板化或双份维护，违背 `ponytail` 与单契约原则。 | 否决 |
| 方案 A3 | 保留现有 `instantiate()` 无条件填充全部 7 个编译字段并每次运行 `graph_.validate()`，仅做局部语法润色。 | 未触及核心内存分配与计算瓶颈，背离 Phase 4 核心架构目标。 | 否决 |

#### Seam B：100% `core/` 领域头零 `nlohmann` 策略（不造伪 JSON AST）

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 B1（推荐）** | **固定模式全强类型化 + 三分 JSON 表示职责 + 5 个边缘 `*_io.{hpp,cpp}` 隔离全部 `nlohmann::json`**：(1) 所有核心结构（`Expression`、`ActionOutput`、`BatchMember`、`ScopeWork`、`ScopeBindings`、`TransportIdentity`、`InterfacePort`、`StateContract`、`ParameterBindError`、`PayloadCoverage`、`InvocationBindings`、`CpuMessageKey`/`CpuDescriptor`/`CpuProtocolSummary`、`ResourceRequest`/`ResourceReply`、`PeerMessage`/`PeerCommand`、`ServingResult`、`GapReport`）全部用原生 C++23 `struct`/`std::variant`/`std::expected` 表达；(2) 核心仅做相等/透传的框架不透明载荷（`domain`/`local_domain`/`condition`/`environment`/`expert_routes`）以轻量 `CanonicalJson` 持有，并在边缘明确区分三类表示所有者：**值相等比较键**（`json_io` 归一整值浮点后紧凑序列化）、**内容寻址发布字节**（`template_io`/`tools/serving.cpp` 沿用 `dump(-1, ' ', true)` + SHA-256）、**Trace 原始数值回写**（`tools/execution_trace.cpp` 沿用 `ContextOrder`）；(3) 热路径 IPC `"action"` 消息在 `serving_io.cpp` 直接用 `yyjson` 一次解码为拥有所有权的强类型 `ServingAction`（含 `members`/`phase`/`rank`/`slot_members`/嵌套 `bindings.transport_order`/`observation_context` 等全部活动字段），在线运行期零 JSON 二次解析。 | 1. `src/engine/core/` 下 **100% 全部非 `*_io.hpp` 领域头与非 `*_io.cpp` 领域源文件**对 `nlohmann`（含 `json_fwd.hpp`）直接与传递包含数严格归 **`0`**；2. 绝不手写劣质 JSON AST；3. 彻底消除 676 处散落 `.at()`、核心内 `.document()` 键构造与内部兄弟猜忌，同时 100% 保持已发布模板 SHA-256 与 trace 数值保真。 | **采纳** |
| 方案 B2 | 在 `core/contracts/` 手写一套通用 `Value = std::variant<null, bool, int64, double, string, vector<Value>, map<string, Value>>` 替代 `nlohmann::json`。 | 典型“为形式而造轮子”，比 `nlohmann::json` 更慢、更脆、代码膨胀，严重违背 `ponytail` 与 `codebase-design`。 | 否决 |
| 方案 B3 | 保留 `<nlohmann/json_fwd.hpp>` 与 `std::shared_ptr<const nlohmann::json>` 在核心头文件中。 | 未关闭 Phase 3 S-3 显式留下的 3 处过渡缝，也无法达到 `core/` 零 JSON 传递门禁。 | 否决 |

#### Seam C：`--collect-gaps` 轻量全缺口扫描与物理诚实性

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 C1（推荐）** | **去重 intern `GapCollector` + 显式透明 `gap_fallback_ns`（默认 `100,000 ns`）+ 严禁有缺口时产出伪 `result.json` 与 `--trace`**：(1) 在 `core/performance/` 实现纯 C++23 `GapCollector`，先查重后捕获（复用每图 `WorkCoordinates`/`FeatureVector` 暂存，重复命中仅 `++count` 不拷贝 `CostGapInfo` 也不触发 invocation 捕获），intern 共享 `domains`/`definitions` 并按三档统计；(2) 在 `ServiceTimes::action`（支持遍历整图全部区间及多步 descriptor 全部失败步）与 `ServiceTimes::external`（覆盖 CPU post/wait/readiness 与 PD 通知）遇缺口时记入 `GapCollector` 并以 `gap_fallback_ns`（默认 `100,000 ns`，可通过 `--gap-fallback-ns` 覆写）继续推进时间线，占位时长绝不计入 `ExtrapolationLedger`；(3) 诚实声明扫描仅覆盖“指定 `gap_fallback_ns` 与外推策略下该条控制轨迹实际访问到的全部缺口”，并禁止与 `--trace` 同用；(4) 完整跑完且 `unique_gaps == 0` 才写 `result.json` + `gaps.json`（`status="complete"`）；`unique_gaps > 0` **绝不写 `result.json`**，原子写 `gaps.json`（`status="gaps_found"`）并退出 `0`（`serve-batch` 回执 `status="gaps_collected"`）；若中途遇 `TemplateGap`，即使已收集缺口为 `0` 也先落盘 `gaps.json`（`status="truncated"`, `truncated_by="template_gap"`）再报 `template-gap.json` 并退出 `1`。 | 1. 物理口径完全诚实：承认控制面具有轨迹依赖性，占位扫描绝不伪装成预测时延、外推台账或执行 trace；2. 内存仅随唯一缺口与 intern 表增长，重复命中稳态零增长；3. 每条缺口记录沿用 `gap_document`/`feature_document` 字段，经 `domains`/`definitions` 索引展开后可直接喂给 `CostRequirements.gap()` 与 `prologue cost-points`。 | **采纳** |
| 方案 C2 | 遇缺口以 `0 ns` 推进时间线。 | 若整步工作缺失则请求在 `t=0` 瞬间完成全部 decode，并发度坍缩为 1，漏检全部多并发 batch 缺口。 | 否决 |
| 方案 C3 | 遇缺口静默无界外推既有模型并输出 `result.json`。 | 违背 `AGENTS.md` §3（严禁静默无界外推与伪造预测结果），且无界外推可能溢出或产出负耗时。 | 否决 |

#### Seam D：单实现适配器与 `core/serving/` 浅壳整并

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 D1（推荐）** | **保持 `prologue_core` 与 `prologue_sglang` 静态库物理分层，但删除单实现 `adapters/registry.{hpp,cpp}`**：`tools/` 直接调用 `prologue::sglang::*`（在外部输入边校验 `framework == "sglang"`），`sglang::WorkerBindings` 去掉多余虚基类 `LocalWorkerBindings` 变为值语义类；同时在 `core/serving/` 保持 `controller/`、`execution/`、`resources/` 三大清晰子目录，仅合并 3 份 28–32 行 observer 头文件为单一 `core/serving/observer.hpp`，并将 `ResourceService` 改为强类型 `std::variant` + `std::visit`。 | 兼顾架构清晰度（`prologue_core` 仍零框架依赖，未来接 vLLM 只需加 `adapters/vllm/` 并按需引入分发）与 `ponytail` 极简纪律（不保留单实现 7 函数指针虚表与 3 份微型转发头）。 | **采纳** |
| 方案 D2 | 保留 `adapters/registry.{hpp,cpp}` 与 `LocalWorkerBindings` 虚基类以防未来接第二个框架。 | 典型单实现过早抽象，违反 `codebase-design` Principle 2。 | 否决 |
| 方案 D3 | 把 `adapters/sglang/` 全部并入 `core/`，取消 `prologue_sglang` 库边界。 | 破坏 `docs/design/architecture.md` 确立的“核心框架无关”护城河与单元测试隔离性。 | 否决 |

#### Seam E：顶层 CMake 纳管 `src/probes/` 与双编译器兼容

| 备选方案 | 设计描述 | 权衡分析 | 结论 |
| :--- | :--- | :--- | :--- |
| **方案 E1（推荐）** | 在根 `CMakeLists.txt` 增加 `PROLOGUE_SANITIZER`（`none`/`asan_ubsan`/`tsan`）、`PROLOGUE_BUILD_PROBES`（默认 `ON`）与 `PROLOGUE_ASCEND_INCLUDE_DIR`（默认空）：默认纯 CPU 构型下，自动 `add_subdirectory(src/probes/pytorch)`（常年编译 `prologue_gloo`）与 `add_subdirectory(src/probes/ascend)`（在 CMake 3.20+ `CMP0077` 下置局部 `PROLOGUE_PROBE_TESTS_ONLY=ON`，常年编跑 `runtime_timing_test`）；传入 `PROLOGUE_ASCEND_INCLUDE_DIR` 时同步编跑 `prologue_ascend_observer` + `native_calls_test`（共 6 项 CTest）。两份探针子工程各自显式设定 C++20，不受顶层 C++23 侵入；依赖 Torch+`ascendcl` 的 `prologue_ascend_weights` 与独立 `profiler` 维持在 `sglang` 镜像内以 GCC 11.4 同构独立构建回归。 | 零新增第三方工具链，一次 `cmake && ctest` 在纯 CPU 建模容器内即可守护全仓引擎 + `prologue_gloo` + `runtime_timing_test` + ASan/UBSan/TSan；挂入 CANN 头文件后即进一步覆盖 `prologue_ascend_observer` 与 `native_calls_test`，且不虚报覆盖依赖 Torch 的 weights/profiler 目标。 | **采纳** |
| 方案 E2 | 在纯 CPU 容器里伪造假 `<acl/acl_rt.h>` / `ascend_hal.h` stub 头文件放进仓库以编译 `native_calls.cpp`。 | 维护伪供应商头文件会与真实 CANN SDK 原型漂移（如 Phase 3 刚发现的 `noexcept` 与 `__u64` 差异），制造假安全感。 | 否决 |

---

## 2. 核心架构与关键机制精确规范

### 2.1 编译期 vs 运行期图元数据分离与 `ScopeCostSpec` 预计算等价性

#### 2.1.1 字段生命周期精确切分（100% 源码实证审计）

| `CoarseGraph` 字段 | 离线观察/编译期（`project`/`templates`） | `--trace` / `local_graphs` / `instantiate`（`InstantiationMode::Full`） | 在线自主仿真热路径（`InstantiationMode::Runtime`） | 落地结构与热路径开销 |
| :--- | :---: | :---: | :---: | :--- |
| `CoarseGraph::environment` | 读（`NativeTemplates::describe/compile`） | 仅 `instantiate` / `local_graphs actions` 输出（`--trace` 省略） | **不构建 / 读次 = 0** | `std::shared_ptr<const CanonicalJson>`；`Runtime` 置 `nullptr`（0 拷贝） |
| `ScopeInfo::arguments` | 读（`production.cpp:331`） | 仅离线观测图对比（`GraphContents.snapshot` 不读） | **不构建 / 读次 = 0** | `Runtime` 保持空 map（0 分配） |
| `ScopeInfo::constants` | 读（`production.cpp:232,258`、`work_features.cpp:83`） | 离线保留 | **由 `ScopeCostSpec` 预折叠，运行期不拷贝** | `Runtime` 保持空 map（0 拷贝） |
| `ScopeInfo::guards` | 读（`production.cpp:244`、`work_features.cpp:95`） | 离线保留 | **由 `ScopeCostSpec` 预折叠，运行期不拷贝** | `Runtime` 保持空 vector（0 表达式拷贝） |
| `ScopeInfo::row_call` | 读（`production.cpp`、`entries.cpp`） | `--trace` `GraphContents.snapshot` 读取 | **不构建 / 读次 = 0** | `Runtime` 置 `nullptr` |
| `TensorObservation::shape_rule` | 读（`production.cpp`、`work_features.cpp:15,92`） | 离线保留 | **由 `ScopeCostSpec` 预折叠，运行期不拷贝** | `Runtime` 置 `std::nullopt`（0 表达式拷贝） |
| `TensorObservation::packing` | 读（`production.cpp:307`） | `--trace` `GraphContents.snapshot` 读取 | **动态行切分在声明 `packing` 时即时校验，校验后不保留 `PackedRows`** | `Runtime` 对声明了 `packing` 的端口执行轻量 `RowPacking::bind` 几何校验后置 `nullptr`（不存导出切分表） |
| `TensorObservation::allocation` | 读（`production.cpp`、`graph.cpp:117`） | `--trace` 保留 | **运行期必须保留（`dependencies.cpp:140` 排除未暴露的 invocation-local storage）** | `Runtime` 完整保留（仅 1 个 `std::optional<std::size_t>`） |
| `TensorObservation::buffer` | 读（`production.cpp:220`） | `--trace` `GraphContents.snapshot` 读取 | **不拷贝**（`NativeActionGraphs::bind_buffers` 直接读 `TemplateFrame::tensors`） | `Runtime` 置空串 |
| `KvAccess::rule` | 读（`production.cpp:271-276`） | **`GraphContents.snapshot` 显式剔除** | **不拷贝 / 读次 = 0** | `Runtime` 置 `std::nullopt`（消除每步 100+ 表达式树拷贝） |
| `ScopeInfo::bindings` | 全字段（含 `action`/`condition`/`segment`/`source_scopes` 等） | `weights`/`cpu_protocol` 经 `raw_json` 保留 | **零拷贝共享 `std::shared_ptr<const ScopeBindings>`** | 仅 1 次引用计数递增，0 JSON 深拷贝；`local_backend` $O(1)$ 直读 |
| `ScopeInfo::work` | 全字段（含 `members`/`phase`/`rank`/`continuation`/`context`） | `--trace` 编码 `raw_json` | **零拷贝共享 `std::shared_ptr<const ScopeWork>`** | `members` 用 `std::optional<std::vector<BatchMember>>` 区分“省略 `members`”与显式空数组 `[]`；`row_call` 投影仅携带单个已选成员与父层 `phase`/`rank` |

#### 2.1.2 `ScopeCostSpec` 预计算与逐位数学等价保证

在 `core/graph/types.hpp`（或 `core/performance/work_features.hpp` 共用轻量结构体）定义纯值类型：

```cpp
struct ScopeCostSpec {
    bool has_members_parameter = false;
    bool all_tensors_have_shape_rule = true;
    // !has_members_parameter: sorted names of (selected_definition.parameters \ recipient_constants)
    //  has_members_parameter: sorted union of selected_definition Data-port shape_rule variables and selected_guard.branches variables
    std::vector<std::string> parameter_axes;
};
```

- **构造时机与唯一所有权（严格绑定已选 body，而非 recipient 原定义）**：在 `TemplateSelection::FamilyIndex` 构建每个候选时，必须按**最终选中的 `(candidate.definition, *candidate.guard, candidate.bindings->constants)`** 计算 `std::shared_ptr<const ScopeCostSpec>`（注意：`families.cpp:63-76,124-130` 中 donor 替换候选的 `candidate.definition` 与 `candidate.guard` 来自 donor，`candidate.bindings->constants` 来自 recipient，绝不可误取 `candidate.bindings->definition` 或 recipient 原 `frame.guard`）；对直接传入的 `TemplateEntry` 若缺省则按需计算一次，挂入实例化 `GraphScope::cost_spec`（仅指针复制）。
- **与既有 `WorkFeatures`（`work_features.cpp:76-120`）的严格等价性**：
  1. `transport_operand(scope, axes)` 检查 `const bool missing_rule = scope.cost_spec ? !scope.cost_spec->all_tensors_have_shape_rule : std::ranges::any_of(...)` — 模板实例化的张量端口 100% 具 `TensorRule`，故 `all_tensors_have_shape_rule == true` 严格一致；
  2. `!info.parameters.contains("members")` 分支：模板 `frame.bind()` 保证 `info.parameters` 键集合恒等于最终选定 `definition.parameters`，遍历 `cost_spec->parameter_axes` 等价于遍历 `parameters \ recipient_constants`；
  3. `info.parameters.contains("members")` 分支：`cost_spec->parameter_axes` 为最终选定 `definition` 的 `Data` 端口 `shape_rule` 变量集与最终选定 `guard.branches` 变量集的有序并集，与原代码在热路径动态构造 `std::set<std::string> geometry` 产出完全相同的 `"parameter." + name` 键集合与值；
  4. `batch.*` 特征：当 `!scope.info.work->members.has_value()`（原 JSON 省略 `"members"` 字段）时**直接早退、不产出 `phase` 与 `batch.*` 轴**；当 `members.has_value()`（含显式空数组 `[]`）时设置 `phase` 并建立 `batch.members` / `batch.query_tokens`，再按相同浮点加法顺序累加成员特征（并继续严格遵守 Phase 3 `reads_kv = kind != WorkKind::Host && ...` 约束）；`row_call` 子作用域的 `ScopeWork` 仅投影单个已选成员与父层 `phase`/`rank`。
  5. 离线观察图（`work-identities`、`work-costs`）`cost_spec == nullptr` 时自然走 `info.constants` / `shape_rule` / `info.guards` 兼容计算路径，确保离线与在线结果 100% 一致。

#### 2.1.3 校验所有权精准迁移（静态库校验 vs 逐调用动态不变量）

`Runtime` 模式撤除每动作 `CoarseGraph::validate()` 并非放弃约束，而是按来源把校验清晰归口给唯一所有者（杜绝重复全图扫描，也不漏掉静态守卫无法推导的动态几何约束）：

1. **静态模板结构与组合不变式（模板加载与 `FamilyIndex` 构建期唯一守门）**：
   - `read_coarse_graph`（外部文件）、`TemplateDefinition::freeze`、`TemplateLibrary::validate()`、`FamilyIndex` 契约校验（`families.cpp:74,88-96,120`）一次性建立无环拓扑、事件/边/端口/状态引用合法性、`row_call` 静态端口/writer/storage/dtype 及 `destination.event -> packed.event` 因果顺序；`TemplateSelection::select` 唯一负责 `guard.evaluate(parameters)` 与 `accepts_state(state_inputs)`。
2. **资源类兼容性的来源证明**：
   - `NativeActionGraphs`（`adapters/sglang/serving.cpp:139-143`）的 `local_resources` 直接由 `library.resources` 派生，仅改写 `identity` 与 `rank`，结构上必然满足 `(kind, role, serial)` 不变——因此 `Runtime` 模式无需逐 scope 循环复查 `definition.resources[slot]`；
   - 外部 `prologue instantiate`（`tools/commands.cpp:287-310`）读入外部 `resources` 数组，走 `InstantiationMode::Full` 并在其外部入口校验资源类匹配。
3. **逐调用动态不变量（由各自生产端建立一次，不靠静态全图 `validate()` 兜底）**：
   - **实时通信路由（`WorkerBindings::bind` 生产端）**：`adapters/sglang/workers.cpp:102-160` 绑定动态 `transfer` 路由或 `expert_traffic` `peer_rows` 后，在生产端立即执行一次 `communication->validate()`（确保通道非空、成员/必需 peer 合法且包含本 rank、`ordered_service` 匹配 `transfer`），取代事后 `CoarseGraph::validate_ports`/`validate_edges` 才报错；
   - **动态行切分几何（实例化生产端）**：编译产生的 `extent guard`（`production.cpp:314`）仅区分维数 `== 0` 与 `> 0`，无法证明成员数、源行宽 `row_extent` 与目标 `shape[0]` 的逐次调用和关系；因此对声明了 `description.tensor->packing` 的端口，实例化时执行 `RowPacking::bind` 几何检查（验证成员数、源行容量、目标 extent 填满及子 `row_call` 切片长度匹配），`Runtime` 模式校验通过后无需保留 `PackedRows` 导出结构，同时跳过 Kahn 拓扑排序、全区间可达性 DFS 及静态 `writer`/`storage`/`dtype` 复查。
   - **外部存储版本溢出**：保留 `instance.cpp:226` 的 `int64_t` 溢出防护。
4. **双模式回归覆盖**：在 `prologue_templates_tests` 与 `prologue_serving_tests` 中对同一真实模板分别跑 `Runtime` 与 `Full`，针对候选替换（donor body）、有/无/空 `members`、行拆分、带 KV 读、collective 与 copy 断言事件/工作/边/端口/KV/Slot/通信、`WorkFeatures`、描述符、绑定、纳秒与外推台账逐项一致，并补齐负例（通过 shape guard 但目标行宽越界、非法 live transfer route）。

---

### 2.2 100% C++23 核心零 JSON、强类型边层与错误语义三分

#### 2.2.1 5 个唯一 JSON I/O 边缘模块（与 100% 领域头 + 非 I/O 核心源 Zero-JSON 门禁）

全 `src/engine/core/` 仅允许以下 **5 个边缘 I/O 模块**（`*_io.{hpp,cpp}`）包含 `<nlohmann/json.hpp>`（其余全部 core 领域头文件**以及全部非 `*_io.cpp` 核心源文件**——含 `work_features.cpp`、`selection.cpp`、`families.cpp`、`production.cpp`、`supplement.cpp` 等——对 `nlohmann` 含 `json_fwd.hpp` 的直接与传递包含计数必须严格为 **`0`**）：

| 边缘模块 | 唯一负责的 JSON / 线协议边界 |
| :--- | :--- |
| `core/contracts/json_io.{hpp,cpp}` | `yyjson`/`nlohmann` 底层读写（保重复键末值与 signed int64 语义）、`Publication` 原子硬链发布、`sha256`、`canonical_json`（值相等比较键归一）、`read_integer`/`read_nonnegative_integer`/`read_parameters`/`read_expression`/`expression_json`/`read_requests`、`ContextValues` |
| `core/graph/graph_io.{hpp,cpp}` | `NativeObservation`、`CoarseGraph`、`ProjectionEvidence`、`ActionLayout`、`HostTail`、`ScopeWork`、`ScopeBindings` JSON 编解码 |
| `core/performance/performance_io.{hpp,cpp}` | `CostLibrary`、`DomainContext`、`TransportIdentity` 规范键解/编码、`WorkFeatures`/`WorkDescriptor`、`ExtrapolationLedger`、`CostGapInfo`、`GapCollector`（`gap_report_document`）、`evaluate_points` JSON 编解码 |
| `core/templates/template_io.{hpp,cpp}` | `TemplateLibrary`、`TemplateDefinition`（含 `definition_digest` ASCII 规范 SHA-256）、`TemplateFrame`、`StateBindings`、`TemplateGapInfo`/`TemplateGap`、`query`/`evidence`/`supplement` JSON 编解码 |
| `core/serving/serving_io.{hpp,cpp}` | `ControlPeer` JSONL 线协议编解码（热路径 `yyjson` 直解强类型 `ServingAction` + `InvocationBindings` + `ResourceRequest` + `CpuMessages`）、`execution-inputs.json` 双形态解码、`ingress` 解码、`ServingResult`/`TimingSummary`/`CpuProtocolSummary` JSON 编码 |

#### 2.2.2 关键强类型契约、三类表示所有者与核心键构造去 JSON

1. **三类 JSON 表示职责严格分治（杜绝混用）**：
   - **值相等比较键（`CanonicalJson`）**：用于 `condition`、`domain`、`local_domain`、`contract` 等离散逻辑键；在 `json_io.cpp` 经 `canonical_json(const Json&)` 递归将处于精确 `int64_t` 区间内的整值有限浮点归一为整数（与 Python `common/cost.py:cost_identity` 及既有 `nlohmann::json` `1 == 1.0` 值相等语义一致）后按排序键紧凑 `dump()` 生成；
   - **内容寻址发布字节（`definition_digest`）**：归 `template_io.cpp` / `tools/serving.cpp` 独占，严格沿用 `body.dump(-1, ' ', true)`（ASCII 转义非 ASCII 字符）计算 SHA-256，与磁盘已发布模板资产逐字节一致；
   - **Trace 数值原样回写**：归 `tools/execution_trace.cpp`（`ExecutionTrace::ContextOrder`）独占，继续显式区分 `1`、`1.0` 与 `-0.0`。
2. **`core/contracts/expression.hpp`（精确锁定规范比较与求值语义）**：
   - `enum class ExpressionOp : std::uint8_t { Add, Mul, FloorDiv, Mod, Min, Max, Eq, Lt, Le, And, Or };`
   - `Expression` 提供 `Expression(std::int64_t)`、`Expression(std::string)`、`Expression::make(ExpressionOp, std::vector<Expression>)`、`operator==`/`operator<=>`；
   - 严格保持 `expression.cpp:47-182` 全部既有数学与序列化语义：精确 arity 约束、`Add(0)`/`Mul(1)` 单位元与 `FloorDiv(1)` 右单位元化简（**不折叠乘数 `0`** 以免掩盖溢出/除零）、仅对二元（`size == 2`）`Add`/`Mul`/`Eq` 做规范交换且排序规则与既有 `nlohmann::json` 文档序一致（`Operation < String < Int64`，保证已发布 `TemplateDefinition` SHA-256 逐位不变；多操作数不重排以保溢出顺序）、左到右**对全部操作数求值**（包括 `And`/`Or` 两侧不短路）、checked 溢出与 Python 风格负整除/取模。
3. **`core/contracts/serving.hpp`（完整 IPC 活动字段与 `InvocationBindings` 覆盖优先级）**：
   - `struct CanonicalJson { std::string raw; auto operator<=>(const CanonicalJson &) const = default; bool empty() const noexcept { return raw.empty(); } };`
   - `struct ActionOutput { std::size_t request; std::int64_t generated_tokens; bool finished; bool emits_output; };`
   - `struct TransferRoute { std::string channel; std::vector<std::int64_t> members; };`
   - `struct InvocationBindings { std::vector<std::string> transport_order; bool empty() const noexcept { return transport_order.empty(); } };` — `execution-inputs.json` 的 `InvocationInput::bindings()` 与实时 `"action"` 帧 `work["bindings"]`（如 `pd.py:347` 的 `{"transport_order": [...]}`）在边缘均解为同一 `InvocationBindings` 类型，`ServingSession` 严格保持既有覆盖优先级：**`InvocationInput::bindings()` 优先，其次采用实时 `action.work.bindings`**。
   - `struct ActionRuntimeInputs`：在 `serving_io.cpp` 单帧 `yyjson` 解析结束前一次性接管全部字符串与向量所有权（复用 `JsonValue` 重复键末值与 signed int64 范围语义，零悬垂 `string_view`），完整解码：
     - 顶层 `ScopeWork` 活动字段：`std::optional<std::vector<BatchMember>> members`、`std::string phase`、`std::optional<std::int64_t> rank`、`std::map<std::string, std::vector<std::string>, std::less<>> slot_members`（动态 `access.members` 键）；
     - 动作执行绑定字段：`live_batches`、`batch`、`live_values`、`live_signals`、`values`、`allocations`、`pools`、`signals`、嵌套 `bindings`（`InvocationBindings`，含 `transport_order`）、`transfer`（`TransferRoute`）、`expert_traffic`（`std::map<std::string, PeerRows>`）；
     - 观察/匹配/缺口上下文：`observation_context`（`ExecutionInputs::work_identity` 必需）、`context`、`callers`、`continuation`、`preparation`（以及仅在 `--trace`/`--execution-inputs` 开启时物化的 `trace_work_json`），使在线 `NativeActionGraphs::build`、`WorkerBindings` 与 `ExecutionInputs` 均无需再次解析裸 JSON。
4. **`core/graph/types.hpp` 与 `core/performance/work_features.hpp`（核心零 JSON 传输键）**：
   - `enum class WorkKind : std::uint8_t { Host, Device, Transfer, Communication, Collective, Wait, Boundary };`（关闭 Phase 3 S-3 交接缝）。
   - `struct BatchMember { std::string id; std::int64_t context_tokens = 0; std::int64_t new_tokens = 0; bool operator==(const BatchMember &) const = default; };`（统一 `TokenMember`，`TokenRangeRule::evaluate(std::span<const BatchMember>)` 直接按字段求值，消除每成员构造 `std::map<std::string, int64_t>`）。
   - `struct ScopeWork { std::optional<std::vector<BatchMember>> members{}; std::string phase{}; std::optional<std::int64_t> rank{}; std::map<std::string, std::vector<std::string>, std::less<>> slot_members{}; std::string raw_json{}; };`
   - `struct ScopeBindings { std::string collective_group{}; std::string required_peers{}; std::string local_backend{}; CanonicalJson local_implementation{}; std::string state_input{}; std::string raw_json{}; ... };`
   - `TransportIdentity`（纯 C++23 `std::variant<std::monostate, CollectiveTransport, LocalCopyTransport, ExternalTransport>` 或紧凑值结构体）：`work_features.cpp` 构造强类型 `CollectiveTransport` / `LocalCopyTransport`（不再包含 `<nlohmann/json.hpp>`），`performance_io.cpp` 在读入 `costs.json` 与写出 `feature_document`/`gap_document` 时于唯一 I/O 边完成与 JSON 传输键的双向匹配；`core/templates/{selection,families,production}.cpp` 直接对强类型 C++23 结构体（`TemplateDefinition`、`TemplateFrame`、`TemplateInterface`、`StateContract`、`TensorBinding`、`CanonicalJson`）执行相等与归并比较，彻底移除核心算法里的 `.document()` 序列化，`supplement.cpp` 的 JSON 读写与 `definition_digest` 统一经 `template_io.cpp` 完成。
5. **`core/serving/resources/service.hpp`**：
   - 以关闭集合 `std::variant` 建模 `ResourceRequest`（`DeclareResources`、`StateSlotsOp`、`FreeSlotsQuery`、`CapacityQuery`、`PrefixMatch`/`PrefixInsert`/`PrefixLock`/`PrefixEvict`、`AllocateSlots`、`BindPrefix`、`ReleaseRequest`、`ReleasePages`）与 `ResourceReply`，在 `ResourceService::apply` 内以 `std::visit` 穷举派发，彻底消除 `if (kind == ...)` 与 30 处 `.at()`。
6. **`core/serving/controller/{control_peer,cpu_messages,native}.hpp`**：
   - `CpuMessageKey`（5 字段结构体 `operator<=> = default`）、`CpuDescriptor`、`CpuExecution`、`CpuProtocolSummary`、`NotificationKey`、`PeerCallPayload`（`std::variant`）、`PeerCommand`（`std::variant`）；`NativeController` 与 `CpuMessages` 全量改用 `std::visit`，彻底消除 128 处 `.at()` 与 JSON 运行时类型盘查。

#### 2.2.3 错误语义严格三分

- **预期业务结果 → `std::expected` / `std::optional`**：
  - `TemplateDefinition::bind(...) -> std::expected<Parameters, ParameterBindError>`
  - `TemplateSelection::select(...) -> std::expected<TemplateEntry, TemplateGapInfo>`
  - `ServiceTimes::action(...) -> std::expected<GraphTiming, CostGapInfo>`
  - `ServiceTimes::external(...) -> std::expected<ServiceDuration, ExternalGapInfo>`
  - `ServingSession::run() -> std::expected<ServingResult, ServingGap>`（其中 `ServingGap = std::variant<TemplateGapInfo, CostGapInfo, ExternalGapInfo>`）
  - 仅在最外层 CLI 入口 `tools/serving.cpp` 将未处理的 `ServingGap` 原子写出 `cost-gap.json` / `template-gap.json` 并返回退出码 `1`（或写入 `serve-batch` 回执）。
- **外部输入 / OS / IPC 故障 → 边缘显式报错**：CLI 参数、用户 `task.json`、`execution-inputs.json`、`templates.json`、`costs.json`、Unix socket `EINTR`/断链、文件落盘失败在边缘清晰报错退出。
- **同仓内部兄弟违约 → `assert` / fail-fast**：删除内部模块间重复校验（如 `instance.cpp` 复查 `TemplateLibrary` 资源兼容、`Timeline::insert` 复查已验证 `CoarseGraph`、`NativeActionGraphs::build` 复查 `action.task.group != group_`），出错修生产者。

---

### 2.3 低开销单轨迹缺口扫描（`--collect-gaps`）精确规范

#### 2.3.1 核心数据结构、两类身份与多步/外部求值（`core/performance/work_costs.{hpp,cpp}`）

```cpp
struct GapCollectionConfig {
    std::int64_t fallback_ns = 100'000; // 显式透明占位时长，默认 100 us（单轨迹推进占位，不计入外推支持或训练样本）
};

struct GapInvocationSummary {
    std::string action;
    CanonicalJson condition;
    Parameters parameters;
    std::string work_context_json; // 仅在首次命中唯一缺口键时捕获 {members, context, callers, continuation, preparation}
};

struct CollectedGap {
    std::size_t domain_index;
    std::size_t definition_index; // intern 表索引（涵盖普通 template definition 与 external definition）
    std::size_t interval;
    std::string site;
    std::string action_site;
    std::string scope;
    std::string implementation;
    std::string resource;
    WorkKind kind;
    StepGap failure;
    WorkFeatures features;
    std::optional<WorkDescriptor> descriptor;
    std::optional<GapInvocationSummary> first_invocation;
    std::size_t count = 1;
};

class GapCollector {
public:
    // 先查重后分配：命中已有 GapKey 时直接 ++count，不拷贝 CostGapInfo、不触发模板惰性回调 CaptureInvocation
    template <class MakeDetail, class CaptureInvocation>
    void record_interval(std::string_view domain_key, std::string_view definition_key, std::size_t interval, WorkKind kind,
                         const WorkFeatures & features, const std::optional<WorkDescriptor> & descriptor, const StepGap & failure,
                         MakeDetail && make_detail, CaptureInvocation && capture_invocation);

    void record_external(std::string_view domain_key, std::string_view identity_key, std::string_view site,
                         WorkKind kind, const WorkFeatures & features, const StepGap & failure);

    [[nodiscard]] bool empty() const noexcept { return gaps_.empty(); }
    [[nodiscard]] std::size_t unique_count() const noexcept { return gaps_.size(); }
    [[nodiscard]] std::size_t total_hits() const noexcept { return total_hits_; }
    [[nodiscard]] std::size_t fallback_intervals() const noexcept { return fallback_intervals_; }
    [[nodiscard]] const std::array<std::size_t, kShareTierNames.size()> & by_tier() const noexcept { return by_tier_; }
    [[nodiscard]] std::span<const std::string> domains() const noexcept { return domains_; }
    [[nodiscard]] std::span<const std::string> definitions() const noexcept { return definitions_; }
    [[nodiscard]] std::span<const CollectedGap> gaps() const noexcept { return gaps_; }
private:
    ...
};
```

- **明确区分两类身份与还原重查契约**：
  - **聚合去重键（`GapKey`）**：
    - 原语步缺口（`descriptor.has_value()`）：`(domain_index, failure.primitive, failure.partition, step_axes, failure.model.has_value(), reason_tag)`（对多步 descriptor 额外区分其完整 descriptor/step 失败坐标或保留可还原的代表 `(definition_index, interval, work, features)`；注意 `cost-points` 对携带 `features.steps` 的点直接求值 `steps`）；
    - 残余区间缺口（`!descriptor`）：`(domain_index, definition_index, interval, kind, features.phase, features.transport, features.axes, failure.model.has_value(), reason_tag)`；
    - 外部服务缺口（`CpuMessages` post/wait/readiness 与 `NativeController` PD 通知，均经 `ServiceTimes::external` 统一录入）：`(domain_index, definition_index, 0, kind, features.phase, {}, features.axes, failure.model.has_value(), reason_tag)`，其 `definition_key` 为规范 `{"external": <identity>, "work": [{"kind": <work_name(kind)>}]}`。
  - **可还原重查的报告行 Schema**：每条 `gaps[i]` 沿用 `gap_document` 与 `feature_document` 字段（`site`、`action_site`、`scope`、`implementation`、`resource`、`work`、`domain_index`、`definition_index`、`interval`、`features` [含 `phase`/`axes`/可选 `transport`/可选 `steps`]、`status`、`sample_bounds`、`failure`、`count` 及首次触发 `invocation`），**不能**直接把未展开的 `gaps[i]` 或整份报告传给 `CostRequirements.gap()`；调用方（Phase 6 与 Phase 4 验证脚本）按统一展开规则 `{**row, "domain": report["domains"][row["domain_index"]], "definition": report["definitions"][row["definition_index"]]}` 还原单条缺口，即可直接喂给既有 `CostRequirements.gap()` 与 `prologue cost-points` 精确重查（原语行通过代表点重查 `steps` 并返回一致缺口状态）。
- **整图多缺口与多步 Descriptor 遍历**：
  - `WorkCosts::timing(..., GapCollector * collector, std::int64_t fallback_ns)` 在 `collector != nullptr` 时遍历整张图全部工作区间（**不再**像当前 `work_costs.cpp:191` 仅存 `first_gap`），复用每图 `WorkCoordinates`/`FeatureVector` 暂存；
  - 对合法多步 `WorkDescriptor`，收集模式下在同一 evaluator 内遍历全部 `steps`，把每个失败 step 全部记入 `GapCollector`（递增 `total_gap_hits`），同时该工作区间仅计一次 `fallback_work_intervals` 并以单一 `fallback_ns` 推进时间线；占位结果**严禁**写入 `ExtrapolationLedger`（`in_support`/`extrapolated`/`constant_extrapolated`/`transition_band` 仅统计真实成功求值）；
  - **稳态内存口径**：内存随唯一缺口数与 interned `domains`/`definitions` 表增长；重复命中同一 `GapKey` 时在构造 `CostGapInfo`、捕获 invocation 与序列化之前直接 `++count` 返回（重复命中稳态零增长），Layer 2 实测同时记录唯一点数与峰值 RSS。

#### 2.3.2 CLI 入口、互斥校验与诚实落盘契约

- **`prologue serve` 新增选项**：
  - `--collect-gaps <gaps.json>`：开启单轨迹全缺口扫描并原子独占发布 `<gaps.json>`；
  - `--gap-fallback-ns <ns>`：可选非负 signed 64-bit 占位耗时（默认 `100000`）。
- **`prologue serve-batch` 新增选项**：
  - `--collect-gaps`（布尔开关）：为每个作业开启单轨迹缺口扫描，原子独占写入 `<job_dir>/cost-gaps.json`；
  - `--gap-fallback-ns <ns>`：同上。
- **CLI 边界互斥与输出路径预检**：
  - `--collect-gaps` 必须配合 `--costs`，**严禁**与 `--execution-inputs`、`task.json` 中的 `given_work_ns` 或 **`--trace`** 同用（现有 `execution.jsonl` schema 无占位标识，防止将占位时延伪装为真实轨迹发布）；
  - `--gap-fallback-ns` 必须配合 `--collect-gaps` 且为非负 signed 64-bit 整数；
  - `prologue serve --collect-gaps <gaps.json>` 启动前必须校验 `<gaps.json>` 与 `<result.json>` 为互异目标路径（经规范路径比对），两者均继续走 `Publication` 独占硬链发布（拒绝静默覆盖既有文件）。
- **单轨迹诚实覆盖声明、落盘与退出语义**：
  - `gaps.json` 必须包含显式 `scope` 字段，声明本报告仅覆盖“在指定 `gap_fallback_ns` 与 `ExtrapolationPolicy` 所驱动的该条控制轨迹上实际访问到的全部缺口；改变占位时长可能跨越到达/轮询边界从而改变并发批形态或触发其他路径，占位值不构成真实性能预测或外推支持”；
  - **既有模式 100% 兼容**：未启用 `--collect-gaps` 时，单缺口文件名（`cost-gap.json`/`template-gap.json`）、退出码与 `serve-batch` 回执（`complete`/`cost_gap`/`template_gap`/`failed`）保持零改动，确保现有 Python `PredictionSession`（`prediction.py:354-358`）零破坏；`gaps_collected` 回执仅在显式开启 `serve-batch --collect-gaps` 时出现（Phase 6 再扩展宿主对接）。
  1. **完整完成且 `unique_gaps == 0`**：全程未动用占位耗时，属于真实独立成本预测 → 原子发布 `<gaps.json>`（`status: "complete"`, `unique_gaps: 0`, `fallback_work_intervals: 0`）与 `<result.json>`（常规 `duration_basis: "independent_service_costs"`），均成功后退出 `0`（`serve-batch` 回执 `{"run": id, "status": "complete"}`）；
  2. **完整完成且 `unique_gaps > 0`**：动用了 `gap_fallback_ns` 占位推进 → **严禁生成 `<result.json>`**，仅原子发布 `<gaps.json>`（`schema_version: 1`, `status: "gaps_found"`, `scope`, `gap_fallback_ns`, `total_work_queries`, `fallback_work_intervals`, `total_gap_hits`, `unique_gaps`, `by_tier`, `domains`, `definitions`, `gaps`, `extrapolation` [仅成功模型], `actions`/`completed_events`/`work_intervals`），退出 `0`（`serve-batch` 回执 `{"run": id, "status": "gaps_collected", "unique_gaps": K, "total_gap_hits": H}`）；
  3. **中途遭遇 `TemplateGap`（结构缺失无法推演）**：**即使当前 `unique_gaps == 0` 亦属截断而非 `complete`** → 先将已收集的成本缺口原子发布 `<gaps.json>`（`status: "truncated"`, `truncated_by: "template_gap"`），再发布 `template-gap.json` 并按既有语义退出 `1`（`serve-batch` 回执 `{"run": id, "status": "template_gap"}`）。

---

### 2.4 引擎边界缺陷修复规格

1. **`core/serving/execution_inputs.{hpp,cpp}` + `execution/timing.{hpp,cpp}` + `execution/timeline.cpp` + `tools/execution_trace.cpp`（双形态布局校验与逻辑边界因果上界独立传播）**：
   - **保留双形态布局匹配优先级（`serving_io.cpp` 唯一解码边）**：核对 `verification/structure/execution_inputs.py:72-79,145-152` 可知，当 `"layouts"` 存在时（含 `peer_handoffs` 模式同时带 `"boundaries"` 与 `"host_tails"` 的情形），每个 `"action"` step **均**包含无符号 `"layout"`（校验 `< layouts.size()`）、`"endpoints"` 与 `"services"`，并优先在 `layout.identity == layouts[step.layout]` 时走 `measured_timing`（并在选中后校验 `endpoints.size() == layout.events.size()` 与 `services` 索引越界）；仅当存在 `"boundaries"` 且布局不匹配时才回退语义边界模式（`"host_tails"` 存在时校验、缺失时明确报错或按形态处理，绝不裸抛 JSON 越界）；当 `"layouts"` 不存在时按纯 `"boundaries"` 形态解码。
   - **保留逻辑端点 `source_event` 见证并独立传播因果上界**：修复若直接调用既有 `GraphTiming::conditioned` 会向同一 `event` 追加第二条 `BoundaryCondition`（导致 `Timeline::insert:137` 抛 `"duplicate invocation boundary condition"`），或若就地覆写窗口会带出 `source_event` 导致 Python `consumed_inputs.py:160` 拒绝非点时间窗口的双重冲突——在 `BoundaryCondition`（每个 event 仍保持唯一生效条目）中分离**实测见证**（`measured_window` + `source_event`）与**因果推导上界**（`derived_window`，无 `source_event`）：
     - `GraphTiming::conditioned` 对无实测服务且终结于逻辑边界（仅有 `source_event`、无 `measured_window`）的 work 计算因果后继最小上界并挂入该 event 的 `derived_window`（若无任何因果上界仍按原语义 fail-fast 报错）；
     - `Timeline::insert` 保持每个 event 唯一条目并应用有效时间窗（`measured_window` 或 `derived_window`）；
     - `ExecutionTrace::conditioned` 对同时持有 `source_event`（无 `measured_window`）与 `derived_window` 的 event，先写出原 `{"kind": "logical_boundary", "event": ..., "source_event": ...}` 见证，再写出无 `source_event` 的 `{"kind": "boundary_time", "event": ..., "begin_ns": 0, "end_ns": upper}`，使 Python `consumed_inputs.py:152-171` 与 `execution_times.py:30-56` 同时 100% 兼容。
   - 明确保留 `action-layouts`、`--execution-inputs`、`--trace`、`prologue_local_graphs` 与 `replay`（服务于现役 `StructureVerification` 与 Phase 6 待处置的 `verification/fixed/`），绝不在 Phase 4 越界破坏 Python 验证调用方。

2. **`tools/serving.cpp`（POSIX fd 帧传输、`SIGPIPE`/`EINTR` 安全与 `serve-batch` 显式复位握手）**：
   - **帧传输层（替换 `FILE*` `fdopen`/`dup`/`getline`/`fwrite`）**：`StreamPeer` 使用极简 RAII `UniqueFd` 管理 `AF_UNIX` 套接字 fd（stdio 单作业模式非拥有地使用 `STDIN_FILENO`/`STDOUT_FILENO` 并忽略/安全处理 `SIGPIPE`）：
     - 接收侧维护成员接收缓冲 `rx_buffer_`，循环 `::read` 并在 `errno == EINTR` 时从当前缓冲进度继续，凑齐完整 `\n` 换行帧后才交由 `serving_io` 解码；EOF、不可恢复读错或坏帧均置 `connected_ = false` 并作为连接故障抛出；
     - 发送侧循环按精确字节偏移发送完整帧（socket 模式使用 `::send(fd, ptr, remaining, MSG_NOSIGNAL)` 彻底杜绝 `SIGPIPE` 杀进程，stdio 模式安全处理 `EPIPE`），遇 `EINTR` 从当前偏移续传，失败置 `connected_ = false`。
   - **显式复位协议握手（留在正常控制流，绝不放在析构函数内）**：核对 `workers.py:213-226` 可知，`control_failure` 是**仍可通信**的作业级失败帧（Python 发送 `control_failure` 后继续阻塞等待 `reset` 并回 `reset_done`）。`run_job()` 按清晰三段式执行：
     1. **执行与捕获 `JobOutcome`**：捕获业务 `CostGap`/`TemplateGap`/`gaps_collected` 与作业级可恢复错误（含 `control_failure`），区分致命对端断链（`!peer.connected()`）；
     2. **显式复位握手**：只要 `peer.connected()`，发送**唯一一次** `{"kind": "reset"}` 并循环读取直至收到 `{"kind": "reset_done"}`，丢弃上一作业的合法尾帧（若等待期间收到迟到的 `control_failure`，仅当本作业尚未记录错误时保存其错误信息，**绝不**提前退出循环也**绝不**重发 `reset` 造成双 `reset_done` 串帧）；若握手期间遇 EOF/写错/坏帧则置 `connected_ = false` 并向上中止 `serve_batch` 非零退出，绝不向未复位对端发送下一 `source`（整体等待受宿主 `prediction.py:264-284` 既有 deadline 约束）；
     3. **按作业边界独立发布**：在 `reset_done` 确认之后，根据 `JobOutcome` 在单作业 `try/catch` 内执行 `Publication` 落盘，将单作业可恢复发布失败（如目标文件已存在）转为 `{"status": "failed", "error": ...}` 回执，保持后续批处理作业继续可用。

3. **Phase 2 S-5 / S-6（非阻塞交接清理）与 Phase 3 S-3 显式交接缝精确修复**：
   - 注：Phase 2 `review-r3.md:46-49,76-81` 已查明 S-5 与 S-6 均仅在手工构造外部 JSON 时触发，属顺手在改造 `performance_io.cpp` 时收口的非阻塞外部边界清理（Phase 4 严守不改 Python `catalog.py`）：
   - **Phase 2 S-5**（`core/performance/performance_io.cpp:489-492`）：在 `evaluate_points` 外部 CLI 解码边，当 `declared.contains("external")` 且输入点同时提供了非空 `features.transport` 且与 `transport_identity(*external)` 不等时，显式抛 `std::invalid_argument("external cost point transport disagrees with its definition")`，省略 `features.transport` 或一致时原行为不变；
   - **Phase 2 S-6**（`core/performance/performance_io.cpp:56-65`）：在 `partition_value` 统一解码入口（同时覆盖 `decode_cost_library` 模型、`read_descriptor` 查询点与 `read_domain_context` 拓扑属性），先检查 `value.is_boolean()` 保持 `bool` 与数值严格隔离；若为有限浮点 `v` 且 `std::trunc(v) == v && v >= -9223372036854775808.0 && v < 9223372036854775808.0`（先界限检查再转换，杜绝 `2^63` UBSan 溢出），统一归一为 `static_cast<std::int64_t>(v)`，消除外部手写 JSON `2.0` vs `2` 失配；
   - **Phase 3 S-3**：补齐 `enum class WorkKind : std::uint8_t`（`core/graph/types.hpp` 与 `core/performance/work_features.hpp` 同步）；将 `WorkCoordinates::by_scope_` 改为清晰的 `std::vector<std::optional<std::size_t>>`（大小 `graph.scopes.size() * kWorkKindCount`，删除 `(N*7+1)/2` pair-pack 技巧）；彻底移除 `core/graph/` 3 处 `shared_ptr<const nlohmann::json>` 与 `<nlohmann/json_fwd.hpp>`。

---

### 2.5 统一构建体系（`CMakeLists.txt` + `src/engine/CMakeLists.txt`）

1. **根 `/home/prologue/CMakeLists.txt`**：
   ```cmake
   cmake_minimum_required(VERSION 3.20)
   project(prologue LANGUAGES C CXX)

   set(CMAKE_CXX_STANDARD 23)
   set(CMAKE_CXX_STANDARD_REQUIRED ON)
   set(CMAKE_CXX_EXTENSIONS OFF)
   set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
   set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")

   set(PROLOGUE_SANITIZER "none" CACHE STRING "Sanitizer preset: none, asan_ubsan, tsan")
   set_property(CACHE PROLOGUE_SANITIZER PROPERTY STRINGS none asan_ubsan tsan)
   option(PROLOGUE_BUILD_PROBES "Build native probes and CPU probe tests" ON)
   set(PROLOGUE_ASCEND_INCLUDE_DIR "" CACHE PATH "Optional Ascend CANN include directory for observer probe")

   if(PROLOGUE_SANITIZER STREQUAL "asan_ubsan")
       add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
       add_link_options(-fsanitize=address,undefined)
   elseif(PROLOGUE_SANITIZER STREQUAL "tsan")
       add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
       add_link_options(-fsanitize=thread)
   elseif(NOT PROLOGUE_SANITIZER STREQUAL "none")
       message(FATAL_ERROR "Unsupported PROLOGUE_SANITIZER: ${PROLOGUE_SANITIZER}")
   endif()

   enable_testing()
   add_subdirectory(src/engine)

   if(PROLOGUE_BUILD_PROBES)
       add_subdirectory(src/probes/pytorch)
       set(PROLOGUE_PROBE_TESTS_ONLY ON)
       add_subdirectory(src/probes/ascend)
   endif()
   ```
   - **关键兼容性与目标矩阵核对**：
     - 根 `CMakeLists.txt` 设 `cmake_minimum_required(VERSION 3.20)` 启用 `CMP0077`，`set(PROLOGUE_PROBE_TESTS_ONLY ON)` 仅在顶层生效且不污染独立构建；`src/probes/{pytorch,ascend}/CMakeLists.txt` 各自显式设 `CMAKE_CXX_STANDARD 20`，确保顶层 C++23 不侵入 GCC 11.4；
     - `src/probes/ascend/CMakeLists.txt` 在独立构建（`sglang/Dockerfile` GCC 11.4）时 `PROLOGUE_PROBE_TESTS_ONLY` 保持 `OFF`，照常构建 `libprologue_ascend_{observer,weights}.so`；`src/probes/ascend/profiler/` 依赖 `torch_npu` 源码与 Docker `profiler/install.sh` 入口，保持独立构建；
     - 在顶层构建下，纯 CPU 建模容器无需任何 Ascend SDK 即可编译 `prologue_gloo` + 编跑 `runtime_timing_test`（5/5 CTest）；传入 `-DPROLOGUE_ASCEND_INCLUDE_DIR=/usr/local/Ascend/cann-8.5.0/aarch64-linux/include` 时同步编译 `prologue_ascend_observer` + 编跑 `native_calls_test`（6/6 CTest，受 `src/probes/ascend/CMakeLists.txt:44` `return()` 边界约束，不包含需 Torch+`ascendcl` 的 `prologue_ascend_weights`）；
     - 在 `src/probes/ascend/CMakeLists.txt` 仅需极小检查（确认 `target_link_options` / 输出路径在顶层 `CMAKE_RUNTIME_OUTPUT_DIRECTORY` 下 `test_ascend_hal` 与 `native_calls_test` 仍能经 `$<TARGET_FILE_DIR:test_ascend_hal>` 正常定位，保留 `native_calls_test` 自身清零 `LD_PRELOAD=` 与设置 `LD_LIBRARY_PATH` 的设定，零影响独立构建）。
2. **`src/engine/CMakeLists.txt`**：
   - 维持单一 `prologue_core` 静态库（不拆多库避免无谓构建目标膨胀），在 `add_library(prologue_core ...)` 中按注释**清晰分组纯领域 `.cpp` 与 5 个边缘 `*_io.cpp`**；同步删除已合并/移除的 4 个 `.cpp`（`core/contracts/serving.cpp`、`core/templates/{bindings,interface}.cpp`、`adapters/registry.cpp`），加入 `core/templates/template_io.cpp` 与 `core/serving/serving_io.cpp`；
   - 保持 `service_model.cpp` 的 `-ffp-contract=off`；
   - 统一对全部引擎目标与单测应用 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`；
   - 维护 **4 套引擎 CTest**：`prologue_performance_tests`、`prologue_graph_tests`、新增 `prologue_templates_tests`（`core/templates/tests.cpp`）、新增 `prologue_serving_tests`（`core/serving/tests.cpp`）。

---

## 3. 第二重点：全闭包 100% 逐文件现代化、合并瘦身与去防御总账

> **收口净增减总账**：Closure C 基线 **77 文件 / 10,859 行**（`contracts` 7 + `templates` 15 + `serving` 35 + `adapters` 10 + `tools` 8 + `CMake` 2）→ 删除 **8 文件**（`serving.cpp`、`context_values.hpp`、`bindings.cpp`、`interface.cpp`、`execution/observer.hpp`、`resources/observer.hpp`、`registry.{hpp,cpp}`）+ 新增 **4 个边缘 I/O 文件**（`template_io.{hpp,cpp}`、`serving_io.{hpp,cpp}`）+ 新增 **2 个单测文件**（`templates/tests.cpp`、`serving/tests.cpp`）= **收口 75 文件**（分项 `5 + 16 + 36 + 8 + 10`，即 **73 实现/构建文件 + 2 新增测试文件**；§3.6 显式限界的 Phase 2/3 C++ 交接缝另计，不并入 Closure C 计数）。以下逐文件清单覆盖 Closure C **77 / 77 基线文件（100% 零遗漏）**。

### 3.1 `src/engine/core/contracts/`（基线 7 文件 / 765 行 → 收口 5 文件）

| 基线文件 | 行数 | 处置 | 现代化、结构瘦身与极简防线要点 |
| :--- | ---: | :--- | :--- |
| `expression.hpp` | 42 | **重构（Zero-JSON）** | 移除 `<nlohmann/json_fwd.hpp>` 与 JSON 方法；新增 `ExpressionOp : std::uint8_t`、纯值构造与规范 `<=>`。 |
| `expression.cpp` | 215 | **重构（纯核）** | 移除 `<nlohmann/json.hpp>`；纯 C++23 算术/代换/规范比较；锁定 arity、单位元化简（不折 0 乘数）、二元规范序（对齐已发布 SHA-256）、全操作数求值、溢出与负整除/取模安全。 |
| `serving.hpp` | 63 | **重构（Zero-JSON）** | 移除 `<nlohmann/json.hpp>`；新增 `CanonicalJson`、`ActionOutput`、`TransferRoute`、`InvocationBindings`、`ActionRuntimeInputs`；`ServingSettings` 轻量内联构造；`Request::read` 迁至 `json_io`。 |
| `serving.cpp` | 59 | **删除（合入）** | `read_integer`/`read_nonnegative_integer`/`Request::read` 迁入 `json_io.cpp`；消除薄源文件。 |
| `context_values.hpp` | 71 | **删除（合入）** | 仅被 `serving_io.cpp` 与 `execution_trace.cpp` 使用的 JSON 快照去重工具并入 `json_io.{hpp,cpp}`。 |
| `json_io.hpp` | 104 | **深化（唯一 JSON 边）** | 统一声明底层 `JsonValue`/`JsonFile`/`Publication`/`sha256`、`canonical_json`、`Expression`/`Request`/`Parameters` 编解码与 `ContextValues`。 |
| `json_io.cpp` | 211 | **深化（外部边界守门）** | 保留外部 JSON/文件/重复键末值/signed int64/原子硬链发布防线；落地 `canonical_json` 整值浮点归一比较键；吸收原 `serving.cpp`、`expression.cpp` 与 `context_values.hpp` 的 JSON 逻辑。 |

### 3.2 `src/engine/core/templates/`（基线 15 文件 / 3,387 行 → 收口 16 文件：15 实现 + `tests.cpp`）

| 基线文件 | 行数 | 处置 | 现代化、结构瘦身与极简防线要点 |
| :--- | ---: | :--- | :--- |
| `entries.hpp` | 40 | **保留精修（Zero-JSON）** | 保持零 JSON 窄接口。 |
| `entries.cpp` | 289 | **重构（Zero-JSON）** | 用 `dependency_order()` 替换 L263-282 手写拓扑排序；适配 `ScopeWork`/`ScopeBindings`；删冗余内部 `graph_.validate()` 与 `.at()`。 |
| `library.hpp` | 311 | **重构（Zero-JSON）** | 彻底移除 `<nlohmann/json.hpp>` 与 `::read`/`::document`；强类型 `InterfacePort`、`ParameterBindError`（`std::expected`）、`StateContract`、`ScopeCostSpec`、`InstantiationMode::{Runtime,Full}`、`CanonicalJson`。 |
| `library.cpp` | 424 | **重构（纯领域核心）** | 原 424 行 JSON 编解码全迁至 `template_io.cpp`；新 `library.cpp` 合并原 `bindings.cpp` + `interface.cpp` 全部纯领域算法（Zero-JSON）。 |
| `bindings.cpp` | 119 | **删除（并入 `library.cpp`）** | 改用 `std::span<const BatchMember>`、`std::expected<Parameters, ParameterBindError>` 与强类型 `StateContract` 并入 `library.cpp`。 |
| `interface.cpp` | 112 | **删除（并入 `library.cpp`）** | 改用强类型 `std::vector<InterfacePort>` 并入 `library.cpp`，消除 JSON 构造与重复 `.at()`。 |
| *（新增）* `template_io.hpp` | — | **新增（唯一 JSON 边）** | 集中声明模板库、定义（含 `definition_digest` ASCII SHA-256）、帧、缺口、查询、证据与补充的 JSON I/O 入口。 |
| *（新增）* `template_io.cpp` | — | **新增（唯一 JSON 边）** | 承接 `TemplateLibrary` JSON 编解码（一次性边界解析）、`definition_digest`（`dump(-1, ' ', true)`）、`TemplateGap` 异常序列化与 `query`/`evidence`/`supplement` 边缘解/编码。 |
| `production.hpp` | 34 | **重构（Zero-JSON）** | `EntrySpecification::condition`、`ObservedTemplateWork::domain` 改用 `CanonicalJson`。 |
| `production.cpp` | 395 | **重构（纯核 Zero-JSON）** | `Expression::make` 纯 C++ 构造 `guard.extents`；删除 L363 重复 `source.validate()`；改以强类型 `TemplateDefinition`/`TemplateEntry` 结构键去重，移除 `.document()`。 |
| `instance.cpp` | 280 | **核心重构（快路径 Zero-JSON）** | 实现 `InstantiationMode::Runtime`（跳过 7 编译字段+`KvAccess::rule` 与静态全图 `graph_.validate()`，保留 `TensorObservation::allocation` 与声明 `packing` 时的动态行切分几何校验，零拷贝共享 `ScopeBindings`/`ScopeWork`/`ScopeCostSpec`，`row_call` 投影单成员+父层 `phase`/`rank`）与 `Full`（兼容 `--trace`/`local_graphs`/`instantiate`）。 |
| `selection.hpp` | 70 | **重构（Zero-JSON）** | 移除 `<nlohmann/json.hpp>`；`select()` 返回 `std::expected<TemplateEntry, TemplateGapInfo>`；`Rejection : std::uint8_t`。 |
| `selection.cpp` | 324 | **重构（纯核 Zero-JSON）** | `same_realization` 改直接 C++ 结构比较（消除每步 JSON 序列化）；业务缺口改用 `std::expected` 返回；`query()` JSON 入口迁 `template_io.cpp`。 |
| `families.cpp` | 180 | **重构（纯核 Zero-JSON）** | 彻底移除 `.document()` 与 JSON 归并键，改用强类型 `TemplateInterface`/`StateContract`/`ScopeBindings`/`CanonicalJson`；严格按 `(candidate.definition, *candidate.guard, candidate.bindings->constants)` 预计算 `Candidate::cost_spec`。 |
| `local.cpp` | 197 | **重构（纯核 Zero-JSON）** | 适配强类型 `ScopeBindings`/`CanonicalJson`，删内部冗余 `.at()` 盘查。 |
| `supplement.cpp` | 327 | **重构（纯核 + 边缘委托）** | 保留 `join_observation`/`evidence`/`supplement` 全能力与 CLI 语义，核心算法保持 Zero-JSON，JSON 编解码与 `definition_digest` 收拢至 `template_io.cpp`。 |
| `validation.cpp` | 285 | **重构（唯一加载校验者）** | 作为 `TemplateLibrary` 加载/发布唯一静态结构校验所有权模块，适配强类型结构与 `std::expected`，消除内部 JSON 类型防御。 |
| *（新增）* `tests.cpp` | — | **新增（CTest）** | `prologue_templates_tests`：覆盖纯 `Expression`（含溢出、负整除、二元规范序、已发布模板 SHA-256 对齐）、`TemplateSelection` `std::expected`、donor 候选替换 `Runtime` vs `Full` 等价性（含省略/空/非空 `members`、`row_call`、KV 读、collective、copy）、行宽越界负例与 `template_io` 往返（含 `1`/`1.0` 与非 ASCII）。 |

### 3.3 `src/engine/core/serving/`（基线 35 文件 / 4,214 行 → 收口 36 文件：35 实现 + `tests.cpp`，全部领域头与非 I/O 源 0 `nlohmann`）

| 基线文件 | 行数 | 处置 | 现代化、结构瘦身与极简防线要点 |
| :--- | ---: | :--- | :--- |
| `observer.hpp` | 32 | **整合重构（Zero-JSON）** | 合并 `execution/observer.hpp` 与 `resources/observer.hpp`，定义 3 个纯 C++23 强类型窄观察者接口（0 `nlohmann`）。 |
| `execution/observer.hpp` | 29 | **删除（并入 `observer.hpp`）** | 消除微型独立头。 |
| `resources/observer.hpp` | 28 | **删除（并入 `observer.hpp`）** | 消除微型独立头（同步去除 `<nlohmann/json.hpp>`）。 |
| `action_graphs.hpp` | 27 | **重构（Zero-JSON）** | 接收 `ServingAction`、强类型 `ActionBindings`（`std::span<const std::string>`）与 `InstantiationMode`。 |
| `control.hpp` | 40 | **保留精修（Zero-JSON）** | 保持零 JSON 窄接口。 |
| `session.hpp` | 31 | **重构（Zero-JSON）** | 定义 `ServingResult`、`TokenPublication`、`ServingGap`；`run()` 返回 `std::expected<ServingResult, ServingGap>`。 |
| `session.cpp` | 138 | **重构（Zero-JSON）** | 消费强类型 `ActionOutput` 与 `InvocationBindings`（保持 `InvocationInput::bindings()` 优先于 live `action.work.bindings`），自动为纯自主仿真选 `InstantiationMode::Runtime`（`--trace`/`--execution-inputs` 选 `Full`），支持 `--collect-gaps` 贯穿全流。 |
| `service_times.hpp` | 60 | **重构（Zero-JSON）** | 移除 `<nlohmann/json.hpp>` 与 `performance_io.hpp`；接入 `GapCollectionConfig` / `GapCollector` 与强类型 `TimingSummary`。 |
| `service_times.cpp` | 78 | **重构（`--collect-gaps` 核心）** | 正常模式以 `std::expected` 返回 `CostGapInfo`/`ExternalGapInfo`；`--collect-gaps` 模式把整图缺口与外部缺口（CPU post/wait/readiness + PD 通知）记入 `GapCollector` 并填 `gap_fallback_ns` 继续推进（占位不入 `ExtrapolationLedger`）。 |
| `execution_inputs.hpp` | 74 | **重构（Zero-JSON）** | 移除 `<nlohmann/json.hpp>`；持有一次性由 `serving_io` 解码的双形态条件数据、`InvocationBindings` 与抽象快照匹配。 |
| `execution_inputs.cpp` | 338 | **重构 + 修复边界缺陷** | JSON 解析迁入 `serving_io.cpp`；保留 `peer_handoffs` 下 `endpoints`/`services` 布局优先匹配逻辑，修复逻辑边界因果上界独立传播与 `host_tails` 缺失处理；删运行期重复校验。 |
| *（新增）* `serving_io.hpp` | — | **新增（唯一 JSON 边）** | 声明 `ControlPeer` IPC 编解码、`execution-inputs` / `ingress` 解码与 `ServingResult`/`TimingSummary` 编码。 |
| *（新增）* `serving_io.cpp` | — | **新增（唯一 JSON 边）** | `yyjson` 热路径直解完整强类型 `"action"`（全活动字段拥有所有权）/ `"resource"` / `"cpu_*"` 帧，一次性校验双形态 `execution-inputs.json` 与 `ingress`，序列化结果与轨迹。 |
| `controller/control_peer.hpp` | 15 | **重构（Zero-JSON）** | `PeerCommand` / `PeerMessage` 强类型接口（0 `nlohmann`）。 |
| `controller/delivery.hpp` | 37 | **重构（Zero-JSON）** | 接收 `std::optional<std::vector<IngressRound>>`（0 `nlohmann`）。 |
| `controller/delivery.cpp` | 63 | **重构（Zero-JSON）** | JSON 解码校验迁入 `serving_io.cpp`，保留纯到达/轮次交付状态机。 |
| `controller/cpu_messages.hpp` | 105 | **重构（Zero-JSON）** | 强类型 `CpuMessageKey`/`CpuDescriptor`/`CpuExecution`/`CpuProtocolSummary`、`Phase : std::uint8_t`。 |
| `controller/cpu_messages.cpp` | 309 | **重构（Zero-JSON）** | 消除 49 处 `.at()` 与重复路由防御，支持 `ServiceTimes::external` `std::expected` 与 `--collect-gaps`。 |
| `controller/native.hpp` | 147 | **重构（Zero-JSON）** | 强类型 `NativeInstance`/`NotificationKey`/`PeerCallPayload`（0 `nlohmann`）。 |
| `controller/native.cpp` | 654 | **重构（Zero-JSON）** | `std::visit` 派发控制消息，消除 79 处 `.at()` 与冗余防御；保留完整 priming/idle/polling/notification/shutdown 语义。 |
| `execution/communication.hpp` | 64 | **重构（Zero-JSON）** | 返回强类型 `PayloadCoverage`（0 `nlohmann`）。 |
| `execution/communication.cpp` | 130 | **重构** | 保留跨 rank 协议载荷一致性校验，删单图内已校验重复检查。 |
| `execution/dependencies.hpp` | 76 | **精修（Zero-JSON）** | `std::less<>` 异构透明查找，清理多余包含。 |
| `execution/dependencies.cpp` | 307 | **重构** | 清除热路径冗余 `.at()` 与临时字符串键，保留完整 KV/Slot/Tensor/Signal 读写与未初始化安全语义。 |
| `execution/timeline.hpp` | 136 | **精修（Zero-JSON）** | 支持预映射资源索引（消除 $O(R^2)$ 查找），规范 `const` 访问器。 |
| `execution/timeline.cpp` | 399 | **重构** | 去除对内部兄弟（已验 `CoarseGraph`/`ServiceTimes`）的重复长度/非负校验（保留外部 `execute` 边界与 `latest_ns`/`after()` 溢出安全），保留 chunked `Events` 回收与 `StreamWait` 语义。 |
| `execution/timing.hpp` | 52 | **重构（Zero-JSON）** | `BoundaryCondition` 保持每 event 唯一并分离 `measured_window`/`source_event` 与独立 `derived_window`。 |
| `execution/timing.cpp` | 54 | **重构（Zero-JSON）** | `GraphTiming::conditioned` 对逻辑边界无测 work 独立写入 `derived_window`（不追加重复 event 亦不污染 `source_event`），保留无因果上界 fail-fast。 |
| `resources/changes.hpp` | 18 | **保留（Zero-JSON）** | 极简值结构体。 |
| `resources/kv_pool.hpp` | 97 | **精修（Zero-JSON）** | `PageReuse : std::uint8_t`。 |
| `resources/kv_pool.cpp` | 156 | **精修** | 保留页/槽位/溢出物理不变量，清除内部重复检查。 |
| `resources/prefix_index.hpp` | 69 | **精修（Zero-JSON）** | 保持紧凑接口。 |
| `resources/prefix_index.cpp` | 169 | **精修** | 清除冗余内部防御（`page_size > 0` 已由 `ServingSettings` 建立），保留前缀分裂/锁定/LRU 淘汰语义。 |
| `resources/slot_pool.hpp` | 27 | **精修（Zero-JSON）** | 保持紧凑接口，可加反向映射消除线性扫描。 |
| `resources/slot_pool.cpp` | 41 | **精修** | 精简 `bind` 唯一性维护，保留槽位安全。 |
| `resources/service.hpp` | 34 | **重构（Zero-JSON）** | 定义 `ResourceRequest` / `ResourceReply` `std::variant`，移除 `<nlohmann/json.hpp>`。 |
| `resources/service.cpp` | 180 | **重构（Zero-JSON）** | `std::visit` 取代 180 行字符串分发与 30 处 `.at()`。 |
| *（新增）* `tests.cpp` | — | **新增（CTest）** | `prologue_serving_tests`：覆盖 `ResourceService`/`KvPool`/`PrefixIndex`/`Timeline`/`GraphDependencies`、`ExecutionInputs` 双形态布局优先级与逻辑边界 `derived_window`（不撞重复 event 且保留 `source_event`）、内存假 peer `ServingSession`（含 `InvocationBindings` 覆盖顺序与跨到达边界双 `gap_fallback_ns` 轨迹验证）、`--collect-gaps` 去重/外部缺口/`TemplateGap` `truncated` 落盘。 |

### 3.4 `src/engine/adapters/`（基线 10 文件 / 1,206 行 → 收口 8 文件）

| 基线文件 | 行数 | 处置 | 现代化、结构瘦身与极简防线要点 |
| :--- | ---: | :--- | :--- |
| `registry.hpp` | 41 | **删除** | 拆除单实现 `Framework` 7 函数指针表与 `LocalWorkerBindings` 虚基类。 |
| `registry.cpp` | 34 | **删除** | 同上（外层边界直接校验 `framework == "sglang"` 并直连 `prologue::sglang::*`）。 |
| `sglang/actions.hpp` | 49 | **重构** | 实现零 JSON `ActionGraphs`，直接持有值成员 `WorkerBindings`。 |
| `sglang/actions.cpp` | 182 | **重构（零 JSON 热路径）** | 直接消费 `ServingAction::runtime_inputs` 强类型字段，支持 `InstantiationMode::{Runtime,Full}`，删除 `group` 不匹配等兄弟猜忌检查。 |
| `sglang/serving.hpp` | 28 | **重构** | 暴露显式强类型 `sglang::serve`（接入 `GapCollectionConfig` / `GapCollector` 与 `std::expected<ServingResult, ServingGap>`）。 |
| `sglang/serving.cpp` | 211 | **重构** | 收口 `task.json` 外部解码与拓扑检查，消除 55 处散落 `.at()`，透传 `--collect-gaps`。 |
| `sglang/templates.hpp` | 28 | **精修** | 适配 `CanonicalJson` 与 `template_io`，对外暴露 `NativeTemplates` 与 `link_serving_libraries`。 |
| `sglang/templates.cpp` | 437 | **重构** | 适配 `ScopeBindings`/`ScopeWork`/`CanonicalJson`，清理冗余内部检查，保留 100% 条件归一化与跨 worker 链接规则。 |
| `sglang/workers.hpp` | 32 | **重构** | 移除 `LocalWorkerBindings` 虚继承，改为值语义类；接收强类型 `ActionRuntimeInputs`。 |
| `sglang/workers.cpp` | 164 | **重构（零 JSON 热路径）** | 直读 `frame.bindings->collective_group`/`required_peers` 与强类型 `InvocationBindings`/`ActionRuntimeInputs::transfer`/`expert_traffic`，在生产端校验实时绑定的 `CommunicationGroup`，彻底去除运行期 `.at()` 查找。 |

### 3.5 `src/engine/tools/` 与顶层构建（基线 10 文件 / 1,287 行 → 收口 10 文件）

| 基线文件 | 行数 | 处置 | 现代化、结构瘦身与极简防线要点 |
| :--- | ---: | :--- | :--- |
| `tools/main.cpp` | 21 | **精修** | 保持清晰顶层错误与退出码边界。 |
| `tools/commands.hpp` | 9 | **保留** | 保持最简接口。 |
| `tools/commands.cpp` | 436 | **重构** | C 数组改 `std::array`；移除 `adapters/registry.hpp` 直连 `sglang::`；为 `serve`/`serve-batch` 新增 `--collect-gaps` 与 `--gap-fallback-ns` 及严格互斥校验（含互斥 `--trace` 与互异输出路径预检）；外部 `instantiate` 入口保留资源类校验；保留全部 16 个既有子命令 100% 兼容。 |
| `tools/execution_trace.hpp` | 64 | **重构** | 继承统一 `core/serving/observer.hpp` 强类型接口（头内可去除不必要 `nlohmann` 暴露）。 |
| `tools/execution_trace.cpp` | 244 | **重构** | 将强类型回调事件编码为 100% 现行兼容 JSONL（保 `ExecutionTrace::ContextOrder` 原始数值表示；对带 `source_event` + `derived_window` 的逻辑边界分别写 `logical_boundary` 与无 `source_event` `boundary_time`）。 |
| `tools/serving.hpp` | 25 | **精修** | `ServingOptions` 增加 `collect_gaps`、`batch_collect_gaps`、`gap_fallback_ns`。 |
| `tools/serving.cpp` | 245 | **重构 + 修复传输/复位** | `StreamPeer` 改用 POSIX `UniqueFd` + `rx_buffer_` + `::read`/`::send(MSG_NOSIGNAL)` 精确偏移 `EINTR` 续传（保 stdio 单作业入口与 `SIGPIPE` 防护）；`run_job` 在正常控制流显式单次 `reset` 握手（正确处理 `control_failure` 与迟到尾帧、遇 EOF 终止批处理）并在确认后按单作业边界捕获可恢复 `Publication` 失败；落地 `--collect-gaps` 诚实落盘与既有 `PredictionSession` 零破坏契约。 |
| `tools/local_graphs.cpp` | 138 | **重构** | 移除 `adapters/registry.hpp` 直连 `sglang::WorkerBindings` 与 `InstantiationMode::Full`，100% 保留 `actions`/`expand` CLI 与 JSONL 契约。 |
| `CMakeLists.txt` | 12 | **重构收口** | 接入 `PROLOGUE_SANITIZER`、`PROLOGUE_BUILD_PROBES`、`PROLOGUE_ASCEND_INCLUDE_DIR`，纳管 `src/probes/pytorch` 与 `PROLOGUE_PROBE_TESTS_ONLY=ON` 下的 `src/probes/ascend`。 |
| `src/engine/CMakeLists.txt` | 93 | **重构收口** | 维持单一 `prologue_core` 并按纯核 `.cpp` 与边缘 `*_io.cpp` 清晰分组，同步增删源码列表，新增 `prologue_templates_tests` 与 `prologue_serving_tests`，统一严格警告标志。 |

### 3.6 显式限界的 Phase 2 / Phase 3 C++ 交接缝（非侵占、精准收口）

| 文件 | 来源依据 | 最小精准改动 |
| :--- | :--- | :--- |
| `core/graph/{state,types,observation,graph}.{hpp,cpp}` + `graph_io.{hpp,cpp}` | Phase 3 `review-r3.md` S-3 | `WorkKind : std::uint8_t`；清零 3 处 `shared_ptr<const nlohmann::json>` + `<nlohmann/json_fwd.hpp>`（改为 `CanonicalJson`/`ScopeWork`[`optional<vector<BatchMember>>`]/`ScopeBindings`）；`GraphScope` 增加 `std::shared_ptr<const ScopeCostSpec> cost_spec`；统一 `BatchMember`/`TokenMember`；`ScopeInfo::admits_row_of` 迁回 `types.cpp`；补齐 `core/graph/` 全部 7 个领域头及非 I/O 源 0 `nlohmann` 门禁。 |
| `core/performance/{work_features,work_costs,performance_io}.{hpp,cpp}` + `tests.cpp` | Phase 2 `review-r3.md` S-5/S-6 & Phase 3 S-3 | 同步 `WorkKind : std::uint8_t`；`WorkCoordinates::by_scope_` 改为干净一维 `vector<optional<size_t>>`；`WorkFeatures` 热路径直接消费 `ScopeCostSpec`/`ScopeWork`/`ScopeBindings` 并用强类型 `TransportIdentity` 令 `work_features.cpp` 归零 `nlohmann`；新增先查重后分配的 `GapCollector`、整图多缺口与多步 descriptor 收集及 `gap_report_document`；在 `performance_io.cpp` 顺手收口 S-5 矛盾 `external`+`transport` 拒绝与 S-6 UBSan 安全整值浮点分区键归一；补齐多步 descriptor 收集与 S-5/S-6 单测。 |
| `src/probes/ascend/CMakeLists.txt` | Phase 4 构建纳管需求 | 仅当顶层 `add_subdirectory` 暴露路径/测试兼容性细节时做 1–3 行最小适配，严守 GCC 11.4 独立构建零回归。 |

### 3.7 明确不触碰的 Phase 5–6 边界

- **零越界 Python 业务闭包**：不修改 `src/python/prologue/{common,workers,integrations,host,verification}/`（含 `catalog.py`、`PredictionSession`）与 `example/`（现有全部 C++ CLI、非扫描模式批处理回执与 JSON 契约 100% 保持向后一致，`--collect-gaps` 宿主批量补采编排留待 Phase 6 正式对接）。
- **不提前删除 Phase 6 旧轨依赖**：保留 `prologue replay`、`prologue action-layouts`、`prologue_local_graphs`、`--execution-inputs`、`--trace`、`template-evidence`、`supplement-template`，确保全仓 `verification/{structure,fixed,autonomous}` 在 Phase 4 结束时均完好可跑。

---

## 4. 自底向上可编译切片实施顺序（无双轨胶水，每切片独立编绿）

由于 `prologue_core` 统一编入引擎目标，若在未迁直接调用方前先删旧接口（如 `Request::read`、`Expression::read/document`、`ContextValues`、graph JSON 指针）会立刻破坏编译。因此按 **5 个完整可编译切片（Zero Dual-Track）** 落地，每个切片同步更新其直接调用方与 `src/engine/CMakeLists.txt`，完成即在隔离容器执行 `cmake --build && ctest` 过绿：

1. **Slice 1 — 合同与图底座零 JSON + 直接调用方同步迁移**：
   - 落地 `ExpressionOp` / 纯核 `Expression`、`CanonicalJson`（含 `canonical_json` 比较键）、`ActionOutput`、`InvocationBindings`、`BatchMember`、`ScopeWork`（`optional<vector<BatchMember>>`）、`ScopeBindings`、`ScopeCostSpec`、`WorkKind : std::uint8_t`；删除 `serving.cpp` 与 `context_values.hpp`；清零 `core/graph/` 3 处 `shared_ptr<const nlohmann::json>`；同步迁移 `graph_io.cpp` 及跨层直接调用方与 CMake 文件列表，确保全目标编译通过且现有 2/2 CTest 全绿。
2. **Slice 2 — `core/templates/` 零 JSON、`Runtime`/`Full` 拆分与 `work_features` 纯核化**：
   - 抽离 `template_io.{hpp,cpp}`（含 `definition_digest` ASCII SHA-256），合并 `bindings.cpp` + `interface.cpp` 进纯核 `library.cpp`，改造 `production`/`families`/`selection`/`supplement` 消除核心 `.document()` 键构造并返 `std::expected`、`families` 按最终 `(candidate.definition, *candidate.guard, candidate.bindings->constants)` 预计算 `ScopeCostSpec`、`instance.cpp` 落地 `InstantiationMode::{Runtime, Full}` 与动态行切分校验所有权；同步改造 `work_features.{hpp,cpp}` 消费 `ScopeCostSpec`/`ScopeWork`/`ScopeBindings`/`TransportIdentity`（零 `nlohmann`）并简化 `WorkCoordinates::by_scope_`；新增 `prologue_templates_tests`，验证 3/3 CTest 全绿。
3. **Slice 3 — `core/serving/` 零 JSON、`std::variant` 派发、`adapters/` 去单实现抽象与边界缺陷修复**：
   - 合并 `observer.hpp`，新增 `serving_io.{hpp,cpp}`（`yyjson` 单帧拥有所有权解码全部 `ServingAction` 活动字段 + 双形态 `execution-inputs.json` 单边校验）；重构 `resources/service`、`controller/*`、`execution/*`、`service_times`、`session` 全零 JSON；修复 `execution_inputs` 布局优先级与 `BoundaryCondition` 逻辑边界 `derived_window` 独立传播；删除 `adapters/registry.{hpp,cpp}` 并改造 `adapters/sglang/*`（含 `WorkerBindings::bind` 生产端路由校验）；升级 `tools/{commands,serving,execution_trace,local_graphs}`（`std::array`、`StreamPeer` `UniqueFd`/`MSG_NOSIGNAL`/`EINTR` 分片帧传输、`run_job` 显式单次 `reset` 握手与按作业边界发布）；新增 `prologue_serving_tests`，验证 4/4 CTest 全绿。
4. **Slice 4 — `--collect-gaps` 全链贯穿 + S-5/S-6 收口**：
   - 在 `core/performance/` 落地先查重后分配的 `GapCollector`、整图多缺口与多步 `WorkDescriptor` 遍历及 `gap_report_document`（含 `scope`、`fallback_work_intervals`、占位与 `ExtrapolationLedger` 隔离），并在 `performance_io.cpp` 顺手关闭 S-5 与 UBSan 安全 S-6；在 `ServiceTimes`（含全部外部 CPU/PD 通知入口）、`ServingSession` 与 `tools/{commands,serving}` 贯通 `--collect-gaps` / `--gap-fallback-ns`（含互斥 `--trace`、互异路径预检与 `complete`/`gaps_found`/`truncated` 诚实落盘）；扩充 `prologue_performance_tests` 与 `prologue_serving_tests`，验证 4/4 CTest 全绿。
5. **Slice 5 — 统一 `CMakeLists.txt` 纳管探针测试 + 全量三层验证**：
   - 更新根 `CMakeLists.txt` 与 `src/engine/CMakeLists.txt`（清晰分组纯核 `.cpp` 与边缘 `*_io.cpp`），运行全套 Layer 1 & Layer 2 验证并将实证日志/报告沉淀至 `.gitignore` 忽略的 `data/physics-probing/phase4/`。

---

## 5. 分层验证与实证规划（100% 离线隔离 CPU 可复现）

所有编译、单测、对比与端到端预测均在 `--runtime runc --network none` 隔离容器内执行（**无需占用 NPU**），实验产物落于 `data/physics-probing/phase4/`（不提交 git）：

### Layer 1：编译、静态门禁、Sanitizer 与 C++23 单元测试

| 验证项 | 精确执行环境与命令口径 | 客观验收标准 |
| :--- | :--- | :--- |
| **100% `core/` 纯领域头 + 非 I/O 源文件零 `nlohmann` 门禁** | `prologue-modeling:ubuntu24.04` 对 `src/engine/core/{contracts,graph,performance,templates,serving}/` 下**全部非 `*_io.hpp` 头文件**及**全部非 `*_io.cpp` 实现文件**（不含 `tests.cpp`）逐一执行预处理追踪：`g++ -std=c++23 -Isrc/engine -I<build>/src/engine/generated -x c++ -E -H <file> -o /dev/null 2><trace>`，**先断言 `g++` 退出码严格为 `0`**，再统计 `<trace>` 中 `nlohmann` 命中行数（禁止 `2>&1 \| grep -c` 掩盖编译器报错） | 每个领域头与非 I/O `.cpp` 均**预处理成功（exit 0）且 `nlohmann`（含 `json_fwd.hpp`）直接与传递命中数严格为 `0`**；仅 5 个 `*_io.{hpp,cpp}` 含 `nlohmann`。 |
| **Release 全量构建 + 统一 CTest（引擎 + 纯 CPU 探针）** | `prologue-modeling:ubuntu24.04`：`cmake -S . -B /tmp/p4-rel -DCMAKE_BUILD_TYPE=Release && cmake --build /tmp/p4-rel --parallel && ctest --test-dir /tmp/p4-rel --output-on-failure` | 0 error，0 warning；`prologue_core`/`prologue_sglang`/`prologue`/`prologue_local_graphs`/`prologue_gloo` 全编通过；5/5 纯 CPU CTest 全绿（`prologue_performance_tests`、`prologue_graph_tests`、`prologue_templates_tests`、`prologue_serving_tests`、`runtime_timing_test`）。 |
| **Debug + Sanitizer 矩阵（ASan/UBSan + TSan）** | 同容器：(1) `-DCMAKE_BUILD_TYPE=Debug -DPROLOGUE_SANITIZER=asan_ubsan` 跑 5/5 纯 CPU CTest；(2) 只读挂载 `/usr/local/Ascend/cann-8.5.0/aarch64-linux/include` 并传入 `-DPROLOGUE_ASCEND_INCLUDE_DIR=...`，分别以 `asan_ubsan` 跑全量 **6/6 CTest**（含 `prologue_ascend_observer` + `native_calls_test`），以 `tsan` 重点编跑探针并发测试 `runtime_timing_test` 与 `native_calls_test`（明确记录运行列表，不虚报包含 `prologue_ascend_weights`/profiler） | 0 error，0 warning，0 ASan leak/OOB，0 UBSan UB，0 TSan race；ASan/UBSan 6/6 与 TSan 探针 2/2 全绿。 |
| **探针 GCC 11.4 独立构建与默认 `LD_PRELOAD` 回归** | `prologue-cohesion-sglang:ubuntu22.04`（GCC 11.4.0 / CMake 3.22.1，保持镜像默认 `LD_PRELOAD`），复现 `sglang/Dockerfile:23-35` 同构命令：(1) 普通 `cmake -S src/probes/ascend -DPROLOGUE_ASCEND_INCLUDE_DIR=/usr/local/Ascend/ascend-toolkit/latest/include` 编译 `libprologue_ascend_{observer,weights}.so`；(2) `cmake -S src/probes/pytorch` 编译 `libprologue_gloo.so`；(3) `cmake -S src/probes/ascend -DPROLOGUE_PROBE_TESTS_ONLY=ON -DPROLOGUE_ASCEND_INCLUDE_DIR=/usr/local/Ascend/ascend-toolkit/latest/include` 编跑 CTest（保留 `native_calls_test` 自身清零 `LD_PRELOAD=` 与设置 `LD_LIBRARY_PATH`） | 3 组独立构型均 0 error / 0 warning；探针 CTest 2/2（`runtime_timing_test` + `native_calls_test`）在镜像默认 `LD_PRELOAD` 下全绿，确保 `sglang/Dockerfile` 零回归。 |
| **Ruff 全仓静态检查** | `ruff check --no-cache src example` | `All checks passed!` |

### Layer 2：多拓扑等价性、物理一致性、端到端无卡预测、`--collect-gaps`、全命令兼容与性能客观对照

| 验证项 | 精确数据来源与对照口径 | 客观验收标准 |
| :--- | :--- | :--- |
| **7 拓扑全工具链路一致性** | 复用 `data/physics-probing/phase3/round3/layer2/` 7 组真实多拓扑（`tp2-f1`, `pd-0-prefill`, `pd-1-decode`, `pp3-0..2`, `moe-0`），以基线 `0b441f0` 二进制 vs Phase 4 新二进制分别运行 `project --evidence`、`templates`、`action-layouts`、`work-identities`、`work-costs`、`prologue_local_graphs actions + expand` | 7/7 拓扑输出与基线 **语义/逐项 100% 一致**（含 `local-graphs` `attempted == built` 全部一致，0 退化）。 |
| **16 子命令基线对照与 `verify structure`（`--execution-inputs --trace`）回归** | 基于现有归档发布/观测输入，对比基线 `0b441f0` vs Phase 4 新二进制在其余子命令（`replay`、`query-template`、`join-observation`、`link-templates`、`instantiate`、`execute`、`template-evidence`、`supplement-template`）的输出、退出码、`TemplateGap.cut`、已发布 definition SHA-256 及 trace；并对 `--execution-inputs --trace` 路径（含逻辑边界因果上界回归）经 Python `ConsumedInputs` / `ExecutionTimes` 消费者核验 | 全部 16 子命令确定性输出、退出码与已发布 SHA-256 100% 一致；`--execution-inputs --trace` 通过 Python `ConsumedInputs` 与 `ExecutionTimes` 校验无报错。 |
| **Phase 2 物理跨语言一致性 + S-5 / S-6 回归** | 复用 `data/physics-probing/phase2/check_physical_parity.py` 与 `check_contracts.py`（5,695 条跨语言查询）+ 新增 S-5（矛盾 `external`+`transport` 拒绝）与 S-6（`2.0` vs `2` 分区键等价及大浮点边界/bool 隔离）用例 | `2,566/2,566` 成功求值 `0 ns` 偏差、`3,129` 缺口一致；S-5/S-6 回归全绿。 |
| **真实长流端到端无卡自主预测（`Runtime` & `--trace` `Full` 双模式）** | 隔离运行 `prologue-control:stage2-qualified-hooks` + `prologue-modeling:ubuntu24.04`，以 `data/physics-probing/phase2/libraries/qwen8-tp2/shared-release` 跑 `long-decode-c1`（512 output tokens）及 `serve --trace` | `Runtime` 模式与 `--trace` `Full` 模式产出的全部确定性字段（`completed_ns`、`actions`、`completed_events`、`work_intervals`、`outputs` 全部 512 token 时间戳、`extrapolation`）与基线 `0b441f0` **逐纳秒 0 ns 偏差**（保留 `cost_query_ns` 字段供 Python `latency_metrics.py` 读取，不纳入逐字节比较）。 |
| **`--collect-gaps` 真实多并发单轨迹扫描与重查闭环实证** | 对 Phase 2 停于 `VocabParallelEmbedding` `interval=67` 的多并发作业（`long-decode-c4`、`var-concurrency-r4`、`var-concurrency-r8`）及 0 缺口作业（`long-decode-c1`）分别执行 `prologue serve --collect-gaps` 与 `prologue serve-batch --collect-gaps`；另用两个跨到达边界的 `--gap-fallback-ns` 值验证单轨迹依赖性，并测试 `--collect-gaps --trace` 与同路径碰撞互斥 | (1) `long-decode-c1`（0 缺口）：`status == "complete"`、`unique_gaps == 0`，同时发布确定性一致的 `result.json` 与 `gaps.json`；(2) 多并发作业：跨过首缺口 `interval=67` 跑完该占位轨迹，**不生成伪 `result.json`**，记录 `scope`/`unique_gaps`/`total_gap_hits`/`fallback_work_intervals`/`by_tier`/interned `definitions` 与峰值 RSS（占位不进 `extrapolation` 台账）；(3) 将实际报告中的 residual、primitive、external（CPU/通知）行各按 `domains`/`definitions` 索引展开后喂给 `CostRequirements.gap()` 与 `prologue cost-points`，返回缺口状态与报告 100% 一致。 |
| **`serve-batch` 真实可执行文件 `AF_UNIX` 协议复位与传输鲁棒性实证** | (1) 真实控制端 4 作业连续 `serve-batch`：`job 0 (long-decode-c1, complete)` → `job 1 (long-decode-c4, cost_gap)` → `job 2 (非法 task.json, failed)` → `job 3 (long-decode-c1, complete)`；(2) 以受控 Python `AF_UNIX` 模拟对端直接驱动正式 `prologue serve-batch` 可执行文件，覆盖：`source` 已发但 `configure` 未发前复位、活跃 worker 发 `control_failure`、等待 `reset_done` 期间收到迟到 `control_failure`、分片发送与半帧后 `EINTR` 信号、断链写（无 `SIGPIPE` 崩溃）及单作业目标文件已存在的可恢复发布失败 | (1) 4 作业按序返回准确回执，无死锁、无孤儿 worker；`job 0` 与 `job 3` 的 `result.json` 除去墙钟字段 `cost_query_ns` 外**全部确定性字段逐项一致**；(2) 全部 `AF_UNIX` 协议与传输极端场景行为严格符合 §2.4 契约（无串帧、无双 `reset`、断链安全非零退出）。 |
| **在线仿真开销与内存客观基准对照** | 在隔离容器内对 `long-decode-c1`（3 次重复，基线 `0b441f0` vs Phase 4 `Runtime` 模式，及长流高并发 `--collect-gaps` 扫描）测量引擎进程 wall-clock time、user/sys CPU time 与 `/usr/bin/time -v` Max RSS（及唯一缺口数） | 客观记录前后对比数据并归档（不设人为硬阈值，验证剥离编译期元数据与消除静态每动作 `validate()` 的真实系统收益）。 |

---

## 6. 关键风险与向 Phase 5 / Phase 6 交接契约

### 6.1 主要风险与防线

1. **三类 JSON 表示职责混淆（值相等 vs 已发布 SHA-256 vs Trace 原始数值）**：*防线*：§2.2.2 明确分治——`CanonicalJson` 比较键在 `json_io` 归一整值浮点（保证 `1 == 1.0`）；模板定义内容地址在 `template_io`/`tools/serving.cpp` 严格保留 `dump(-1, ' ', true)` ASCII SHA-256 与现有 `Expression` 二元文档序；`ExecutionTrace::ContextOrder` 保留 `1`/`1.0`/`-0.0` 原样回写；单测直接用混合数值、非 ASCII 与已发布模板资产核对往返与 SHA-256。
2. **`InstantiationMode::Runtime` 遗漏动态约束或隐蔽消费者字段**：*防线*：§2.1.1–§2.1.3 明确保留 `TensorObservation::allocation`、`ScopeWork::members` 省略/空数组区分、donor 候选 `ScopeCostSpec` 绑定以及逐调用动态约束（`WorkerBindings::bind` 实时通信路由校验 + 声明 `packing` 时的动态行切分几何校验），并由 `prologue_templates_tests` 正反例与真实 `long-decode-c1` 双模式零偏差对照兜底。
3. **`--execution-inputs` / `--trace` 双形态布局与逻辑边界回归**：*防线*：`--trace` 与 `--execution-inputs` 严格走 `InstantiationMode::Full`；`serving_io` 保留 `peer_handoffs` 下 `endpoints`/`services` 优先匹配；`BoundaryCondition` 独立携带 `derived_window` 而不污染 `source_event` 或制造重复 event，Layer 2 直接经 Python `ConsumedInputs`/`ExecutionTimes` 核验。
4. **`StreamPeer` 断链 `SIGPIPE` 与 `serve-batch` `control_failure` 握手竞态**：*防线*：`StreamPeer` 改用 POSIX `UniqueFd` + `rx_buffer_` + `::send(..., MSG_NOSIGNAL)` 偏移续传；`run_job` 在正常控制流按 `workers.py:213-226` 协议发一次 `reset` 并等待 `reset_done`（吸收迟到 `control_failure`、绝不重发 `reset`），并在确认后隔离单作业发布失败；Layer 2 直接以正式 `prologue serve-batch` 驱动 `AF_UNIX` 模拟对端全覆盖回归。

### 6.2 阶段交接契约（Handover to Phase 5 & Phase 6）

- **全仓 100% C++ 代码收官**：Phase 4 完成后，`src/engine/` 与 `src/probes/` 全部 C++ 源码 100% 完成现代化、纯核零 JSON（含 `.hpp` 与非 `*_io.cpp`）、去内部兄弟防御与统一 CMake/CTest/Sanitizer 纳管（`prologue_gloo` + `prologue_ascend_observer` + 探针 CTest；`prologue_ascend_weights`/profiler 维持 SGLang 镜像 GCC 11.4 独立回归）。
- **交接给 Phase 5（Closure D：`common` + `workers` + `sglang`）**：交付稳定、高速、强类型、无卡回归零偏差的 C++23 引擎与清晰 IPC 协议；Phase 5 可专心推进 SGLang 原语直出、拆除 `bindings.py` 动态路由与深化合并 75 文件框架树。
- **交接给 Phase 6（Closure E：`host` + `verification` + `example`）**：交付就绪的 `prologue serve --collect-gaps <gaps.json>` 与 `prologue serve-batch --collect-gaps` 单轨迹低开销缺口扫描底座（含显式 `scope`、三档统计、interned `domains`/`definitions` 与可展开重查行 Schema），等待 Phase 6 在 `host/acquisition/` 与 `host/workflow/` 中对接批量补采闭环与 `gaps_collected` 回执，并按 Phase 6 计划进一步收敛 `verification/fixed/` 后再评估是否同步下线 `prologue replay`。

### 6.3 Step 3 定稿合并核验摘要（`p4-plan-merge-gemini`）

对照真实源码、基线 `0b441f0`、Phase 2/3 终版审查与隔离容器工具链逐条独立核验了 `plan.gpt-suggestions.md` 全部 **12 项主建议 + 3 项可选精修**：
- **吸收（12 主项 + 3 可选项，均为源码实证的真实架构/协议/正确性缺口）**：补齐 `Runtime` 三来源校验所有权（动态 `RowPacking` 几何与 `WorkerBindings` live 路由）；锁定 `ScopeCostSpec` 绑定 donor 选中 body、`ScopeWork::members` `std::optional` 语义区分、`row_call` 投影与 `TensorObservation::allocation` 保留；收紧零 JSON 门禁至全部非 `*_io.{hpp,cpp}` 并修复 `g++ -E -H` 退出码掩盖，补齐 IPC 活动字段与 `InvocationBindings` 覆盖优先级；分治 `CanonicalJson` 比较键 / `definition_digest` ASCII SHA-256 / Trace 数值表示并锁定 `Expression` 求值与二元规范序；修复 `BoundaryCondition` 逻辑边界 `source_event` 与 `derived_window` 冲突及 `peer_handoffs` 布局优先级；收紧 `--collect-gaps` 单轨迹口径、互斥 `--trace`、区分 `truncated`、`WorkCosts::timing` 整图+多步遍历、外部缺口统一录入与可还原重查 Schema；落地 POSIX fd + `MSG_NOSIGNAL` + `EINTR` 分片帧传输、`serve-batch` 正常控制流单次 `reset` 握手（正确处理 `control_failure`）、复位后单作业发布隔离与 `PredictionSession` 零破坏契约；收窄 CMake 探针目标矩阵口径并补齐 GCC 11.4 同构验证；将 §4 重排为 5 个零双轨可编译切片，修正 §5 `cost_query_ns` 比较误判并补齐 16 子命令与 `verify structure` 回归；吸收 `GapCollector` 先查重后分配、UBSan 安全 S-6 范围检查及 §3 `77 → 75` 文件净账。
- **舍弃 / 收窄（拦截冗余防御与越界膨胀）**：不在 `Runtime` 重复核查已由模板加载校验锁定的静态 `writer`/`storage`/`dtype`；不将 `prologue_core` 强拆多 CMake 目标（采用单库源文件分组 + 编译验证门禁）；严守 Phase 4 边界不触碰 Python `catalog.py` 或 `PredictionSession`；不另建 16 子命令平行脚手架，仅复用现有归档数据做轻量基线对照。
