# Prologue 全仓重构目标架构蓝图 · v2.1

基线为 `refactor/clean-architecture` 的 `4bd4bca1aad8aa0ddfb5b59e276e63b1d349eb06`。本文冻结 Stage 1–6 的跨层接口、拒绝规则与验收要求。第二章的路径对应基线，标为目标的接口、文件和命令由后续阶段实现。阶段规范须在该阶段同步切换生产者、消费者和测试。Stage 0 Step 3R 以 [spec.md §三](stages/stage-00/spec.md) 与 [rulings-r1.md](stages/stage-00/rulings-r1.md) 为强制边界，三个裁决分别落实于 §3.4、§3.1/§7.1/§7.4、§6.1。

## 第一章：顶层架构公理与全仓数据流全景

### 1.1 问题定义、所有权与依赖方向

Prologue 运行原生服务控制器，依据独立观测获得的因果结构与物理服务模型，以整数纳秒预测指定工作负载的闭环行为。发布范围为 ABI、设备及运行时、拓扑、资源契约、结构谓词、成本包络的交集。结构或价格缺失时，记录可复现的需求与停止前沿，完整预测要求所有必需动作均可实例化和定价。

| 所有者 | 接收与产出 | 源码依赖与约束 |
|---|---|---|
| Control Layer | 原生调度决策、类型化 IPC、虚拟时间线、资源状态与实际交付 | 仿真组合器消费结构接口和 `estimate(WorkPoint)`。C++ 核心与 Python 原生控制器分进程，使用私有 Broker；核心管理协议独立于框架声明。资源所有权和事件寿命由 C++ 账本管理。 |
| Structure Layer | 原生事实、原子粗图、参数化模板、具名绑定 | `templates → graph → contracts`。只依赖物理工作声明的形状。图与模板不引入已拟合成本、计价分摊、模型回退或部署目录。价格无关的无损合并只允许封闭连续 Host 和经同一有效释放认证的同物理原语；无证异步保留原子工作，定价后不改图。 |
| Performance Layer | 独立计时、物理坐标、有效域与整数纳秒服务估计 | 仅依赖 `PrimitiveSignature`、`WorkKey`、`WorkFeatures` 与共享常量。模板名称和路径为证据字段。求值器无模板、控制器或 CAS 依赖。 |
| Acquisition & Verification Plane | 原始 SDK 与探针证据、声明式建库、独立对账、发布门控 | 宿主向下组合三个层，正交采集的观测入口受 ABI 限定。验证从公开协议和原始证据独立重建期望。前置来源证据可资格化采集，已发布包的验证收据仅单向引用发布。生产层无反向依赖。 |

平台适配、框架适配和工具位于核心之外。Python `common` 不依赖 host、验证或设备包。跨语言共识来自第四章列明的两个共享数据文件及类型化编解码。构建边界按 package、target 和实际 imports 检查。

### 1.2 制品流与验收边界

```mermaid
flowchart LR
    W[原生控制器与 SDK] --> S[结构录制]
    W --> T[独立计时]
    W --> L[无插桩真值]
    S --> C[CaptureManifest]
    T --> C
    C --> G[NativeObservation 与 CoarseGraph]
    G --> SL[StructureManifest]
    C --> P[物理签名与特征]
    P --> PL[PerformanceManifest]
    SL --> R[ReleaseBundle]
    PL --> R
    R --> H[宿主解析文件与常驻引擎]
    H <--> B[CPU Worker Broker]
    H --> E[结果、轨迹和缺口]
    E --> Seal[PredictionSeal]
    R --> Seal
    Seal --> L
    C --> V[独立验证]
    E --> V
    L --> V
```

| 合约流 | 生产 → 消费 | 接收门槛 |
|---|---|---|
| 原始结构事实 | SDK、ABI → `NativeObservation` → 投影与约简 → 模板库 | 类型化引用、串行链、明确因果、同域校准、保护切点和约简证据 |
| 服务证据 | 独立物理计时直接定价，跨记录归属才执行精确动作见证 → 特征、模型与包络 | 校验物理签名与几何，独立外折、实际轴范围、可审计时钟 |
| 结构/价格调用 | `ActionInvocation → SelectedEntry → CoarseGraph`，绑定 operand 形成 `WorkPoint → service_ns` | 每调用唯一语义、资源权限闭合、签名与完整轴集相同、域内求值 |
| 双库发布 | 采集清单、两个独立库清单 → `ReleaseBundle` → 宿主解析 → 引擎 | 内容摘要、ABI 和共享版本、不可变文件、宿主完成路径授权 |
| 控制与结果 | 宿主管理 + Worker Broker → C++ 时间线 → 轨迹、执行输入、就绪裕度 | 角色、作业与 epoch 对齐，完整同纳秒排空，缺口停在提交边界 |
| 验证 | SDK/独立读回、结构/预测、预封真值 → 独立证据报告 | 每项注明能力范围、观测条件、依据、拒绝原因及未决前沿 |

D1–D6 依次问问题、能力闭环、原理、架构、语义不变量与实现。上层失效限制整体门控。D7 审查时延、资源、有界性、可靠性、可复现性和其他运行属性。D8 审查变更半径、可演进 ABI 与实际成本。D9 全程以独立证据区分已证实缺陷、潜在风险及未验证结论。L1–L8 分别为运行、功能、逻辑、交互、性质、独立对照、极端条件、能力边界。编译或单路径通过只能支撑相应深度的主张。

所有受控模块按正确性、完备性、最小性、最优性与可演进性审查。每个机制须证明其必要性并通过从零设计的反事实检验。统一使用本代格式，已有数据属于冷存。物理指标只读实证，拒绝固定百分比、行数目标和针对工作负载的特例。Stage 1–6 实现、文本与构建门均为纯 CPU。Stage 7 需用户确认后，以新采集对 TP、PP、PD、MoE-EP 及 Azure 32/128/256 请求做真机盲测。

运行与构建分层：两个 Ubuntu 22.04 运行服务共享基础镜像，独立固定离线工具链构建和执行 CPU 门，宿主直接执行面向 openEuler 22.03 aarch64/glibc 2.34 的便携 ELF。目标 ELF 不能由运行镜像基础层的 ABI 推定；见 §7.1。

### 1.3 驳回方案登记

| 驳回项 | 已定方案 |
|---|---|
| C-09 16 字符浮点位串 | 可读最短往返十进制，经同一规范化得到同一预映像。 |
| C-05 固定按中点二分 | 预先固定语义保护与失败边界，在边界之间取极大段。 |
| C-08 七份 Schema 三头维护 | 两个共享声明源、双方强类型解码和黄金向量。 |
| C-07 9-RPC 微步、分页拉取 trace、引擎直读 CAS | 作业级管理、独立 Broker、文件流输出，CAS 由宿主解析。 |
| C-06 C++ 运行期任意维精确有理 `ConvexHull` | 拟合期满秩及物理域认证，运行期具名闭包络谓词。 |
| `GraphWork.parts`、`parts_ns`、`secondary_coarsening`、定价后改图 | 单原子工作、价无关无损约简、独立证据旁表，外层同锚不足以融合。 |
| 领域对象中的 `OpaqueJson` | 类型化字段与仅在编解码边界存活的 JSON 视图。 |
| 盲测真值带 `LD_PRELOAD` 或 Flow/Tensor 拦截 | 独立 `latency-only`、轻量请求点、窗口外冷编译审计。 |
| `release_target_empty` 及 `noop/staged` 作结构伪分支 | 按可证实物理原语区分，独立测试池空/非空。 |

## 第二章：全仓 357+ 跟踪文件逐模块去留与职责重划总表

### 2.1 基线逐文件裁决

七个受控子树依次为引擎 94、探针 13、共享 1、Python 224、镜像 9、示例 9、设计 7，共 357。根目录 8 个跟踪文件，其中 CMake 和 pyproject 纳入主裁决，另有 `docs/workflow.md` 与 4 个第三方索引条目。冻结路径排除在本轮分母外。每行给出主实施阶段。若同一链跨阶段，§2.2 的闭包和 §7.5 的交接要求优先。

#### src/engine

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `src/engine/CMakeLists.txt` | Merge & Rewrite | Stage 1 → `src/engine/CMakeLists.txt` | 保留需要的目标图并清理删除链和构建引用。 |
| `src/engine/adapters/registry.cpp` | Keep & Purify | Stage 2 | 注册框架组件与能力并显式选择。 |
| `src/engine/adapters/registry.hpp` | Keep & Purify | Stage 2 | 注册框架组件与能力并显式选择。 |
| `src/engine/adapters/sglang/actions.cpp` | Keep & Purify | Stage 2 | 把框架动作参数约束映射到原子调用。 |
| `src/engine/adapters/sglang/actions.hpp` | Keep & Purify | Stage 2 | 把框架动作参数约束映射到原子调用。 |
| `src/engine/adapters/sglang/serving.cpp` | Keep & Purify | Stage 2 | 服务装配保持控制和模型接口分离。 |
| `src/engine/adapters/sglang/serving.hpp` | Keep & Purify | Stage 2 | 服务装配保持控制和模型接口分离。 |
| `src/engine/adapters/sglang/templates.cpp` | Keep & Purify | Stage 2 | 模板索引、发布或装配收口到唯一开放接口。 |
| `src/engine/adapters/sglang/templates.hpp` | Keep & Purify | Stage 2 | 模板索引、发布或装配收口到唯一开放接口。 |
| `src/engine/adapters/sglang/workers.cpp` | Keep & Purify | Stage 2 | 绑定逻辑 rank、池、设备与通信角色。 |
| `src/engine/adapters/sglang/workers.hpp` | Keep & Purify | Stage 2 | 绑定逻辑 rank、池、设备与通信角色。 |
| `src/engine/core/contracts/context_values.hpp` | Merge & Rewrite | Stage 1 → `src/engine/core/contracts/context_values.hpp` | 赋予上下文声明与引用显式生命周期。 |
| `src/engine/core/contracts/expression.cpp` | Keep & Purify | Stage 1 | 保留受检整数代数、算术不变量与错误行为。 |
| `src/engine/core/contracts/expression.hpp` | Keep & Purify | Stage 1 | 保留受检整数代数、算术不变量与错误行为。 |
| `src/engine/core/contracts/json_io.cpp` | Merge & Rewrite | Stage 1 → `src/engine/core/contracts/json_io.cpp` | 合并读写、错误和发布边界并复用唯一 yyjson 后端。 |
| `src/engine/core/contracts/json_io.hpp` | Merge & Rewrite | Stage 1 → `src/engine/core/contracts/json_io.hpp` | 合并读写、错误和发布边界并复用唯一 yyjson 后端。 |
| `src/engine/core/contracts/serving.cpp` | Keep & Purify | Stage 3 | 服务装配保持控制和模型接口分离。 |
| `src/engine/core/contracts/serving.hpp` | Keep & Purify | Stage 3 | 服务装配保持控制和模型接口分离。 |
| `src/engine/core/graph/dependency_order.hpp` | Keep & Purify | Stage 1 | 从显式关系计算可重复的拓扑顺序。 |
| `src/engine/core/graph/graph.cpp` | Keep & Purify | Stage 1 | 定义粗图合法引用、布局及关系不变量。 |
| `src/engine/core/graph/graph.hpp` | Keep & Purify | Stage 1 | 定义粗图合法引用、布局及关系不变量。 |
| `src/engine/core/graph/observation.cpp` | Keep & Purify | Stage 1 | 以明确作用域与资源捕获和解释原始事实。 |
| `src/engine/core/graph/observation.hpp` | Keep & Purify | Stage 1 | 以明确作用域与资源捕获和解释原始事实。 |
| `src/engine/core/graph/projection.cpp` | Merge & Rewrite | Stage 1 → `src/engine/core/graph/projection.cpp` | 从 SDK 事实生成稳定有序的原子图。 |
| `src/engine/core/graph/projection.hpp` | Merge & Rewrite | Stage 1 → `src/engine/core/graph/projection.hpp` | 从 SDK 事实生成稳定有序的原子图。 |
| `src/engine/core/graph/state.cpp` | Keep & Purify | Stage 1 | 提供具名状态类型、版本和合法访问。 |
| `src/engine/core/graph/state.hpp` | Keep & Purify | Stage 1 | 提供具名状态类型、版本和合法访问。 |
| `src/engine/core/graph/types.cpp` | Keep & Purify | Stage 1 | 集中声明图、资源及端口的值语义。 |
| `src/engine/core/graph/types.hpp` | Keep & Purify | Stage 1 | 集中声明图、资源及端口的值语义。 |
| `src/engine/core/performance/families.hpp.in` | Keep & Purify | Stage 5 | 编译时植入共享成本族字节及摘要。 |
| `src/engine/core/performance/service_model.cpp` | Merge & Rewrite | Stage 5 → `src/engine/core/performance/service_model.cpp` | 校验完整有效域并确定性计算整数纳秒。 |
| `src/engine/core/performance/service_model.hpp` | Merge & Rewrite | Stage 5 → `src/engine/core/performance/service_model.hpp` | 校验完整有效域并确定性计算整数纳秒。 |
| `src/engine/core/performance/work_costs.cpp` | Merge & Rewrite | Stage 5 → `src/engine/core/performance/work_costs.cpp` | 按物理签名索引成本并输出缺口。 |
| `src/engine/core/performance/work_costs.hpp` | Merge & Rewrite | Stage 5 → `src/engine/core/performance/work_costs.hpp` | 按物理签名索引成本并输出缺口。 |
| `src/engine/core/performance/work_features.cpp` | Merge & Rewrite | Stage 5 → `src/engine/core/performance/work_features.cpp` | 从具名 operand 提取物理坐标。 |
| `src/engine/core/performance/work_features.hpp` | Merge & Rewrite | Stage 5 → `src/engine/core/performance/work_features.hpp` | 从具名 operand 提取物理坐标。 |
| `src/engine/core/serving/action_graphs.hpp` | Keep & Purify | Stage 3 | 保持控制动作与结构实例化的窄接口。 |
| `src/engine/core/serving/control.hpp` | Keep & Purify | Stage 3 | 限定控制操作、配置与所有权。 |
| `src/engine/core/serving/controller/control_peer.hpp` | Merge & Rewrite | Stage 3 → `src/engine/core/serving/controller/control_peer.hpp` | 统一帧编解码、断开与角色检测。 |
| `src/engine/core/serving/controller/cpu_messages.cpp` | Keep & Purify | Stage 3 | 保留匹配、持有与消息可交付生命周期。 |
| `src/engine/core/serving/controller/cpu_messages.hpp` | Keep & Purify | Stage 3 | 保留匹配、持有与消息可交付生命周期。 |
| `src/engine/core/serving/controller/delivery.cpp` | Keep & Purify | Stage 3 | 定义输入、产出和请求排空的可见性。 |
| `src/engine/core/serving/controller/delivery.hpp` | Keep & Purify | Stage 3 | 定义输入、产出和请求排空的可见性。 |
| `src/engine/core/serving/controller/native.cpp` | Keep & Purify | Stage 3 | 接合原生决策、资源、事件保活与就绪门控。 |
| `src/engine/core/serving/controller/native.hpp` | Keep & Purify | Stage 3 | 接合原生决策、资源、事件保活与就绪门控。 |
| `src/engine/core/serving/execution/communication.cpp` | Keep & Purify | Stage 3 | 配对通信端点，验证顺序和有效载荷。 |
| `src/engine/core/serving/execution/communication.hpp` | Keep & Purify | Stage 3 | 配对通信端点，验证顺序和有效载荷。 |
| `src/engine/core/serving/execution/dependencies.cpp` | Keep & Purify | Stage 3 | 登记跨工作与资源的 RAW/WAR/WAW 约束。 |
| `src/engine/core/serving/execution/dependencies.hpp` | Keep & Purify | Stage 3 | 登记跨工作与资源的 RAW/WAR/WAW 约束。 |
| `src/engine/core/serving/execution/observer.hpp` | Keep & Purify | Stage 3 | 隔离观测副作用，明确订阅及事件寿命。 |
| `src/engine/core/serving/execution/timeline.cpp` | Merge & Rewrite | Stage 3 → `src/engine/core/serving/execution/timeline.cpp` | 以多事件固定点维护时间推进和显式租约。 |
| `src/engine/core/serving/execution/timeline.hpp` | Merge & Rewrite | Stage 3 → `src/engine/core/serving/execution/timeline.hpp` | 以多事件固定点维护时间推进和显式租约。 |
| `src/engine/core/serving/execution/timing.cpp` | Keep & Purify | Stage 3 | 确定来源/模型服务时间与因果间隙的选择规则。 |
| `src/engine/core/serving/execution/timing.hpp` | Keep & Purify | Stage 3 | 确定来源/模型服务时间与因果间隙的选择规则。 |
| `src/engine/core/serving/execution_inputs.cpp` | Merge & Rewrite | Stage 3 → `src/engine/core/serving/execution_inputs.cpp` | 以稳定身份交换具名条件执行输入。 |
| `src/engine/core/serving/execution_inputs.hpp` | Merge & Rewrite | Stage 3 → `src/engine/core/serving/execution_inputs.hpp` | 以稳定身份交换具名条件执行输入。 |
| `src/engine/core/serving/observer.hpp` | Keep & Purify | Stage 3 | 隔离观测副作用，明确订阅及事件寿命。 |
| `src/engine/core/serving/resources/changes.hpp` | Keep & Purify | Stage 3 | 统一资源提交后可观察的变更。 |
| `src/engine/core/serving/resources/kv_pool.cpp` | Keep & Purify | Stage 3 | 页位图、拥有者与缓存复用一起验证。 |
| `src/engine/core/serving/resources/kv_pool.hpp` | Keep & Purify | Stage 3 | 页位图、拥有者与缓存复用一起验证。 |
| `src/engine/core/serving/resources/observer.hpp` | Keep & Purify | Stage 3 | 隔离观测副作用，明确订阅及事件寿命。 |
| `src/engine/core/serving/resources/prefix_index.cpp` | Keep & Purify | Stage 3 | 保留共享前缀查询和借用与淘汰一致性。 |
| `src/engine/core/serving/resources/prefix_index.hpp` | Keep & Purify | Stage 3 | 保留共享前缀查询和借用与淘汰一致性。 |
| `src/engine/core/serving/resources/service.cpp` | Keep & Purify | Stage 3 | 分派类型化资源调用并以原子变更回复。 |
| `src/engine/core/serving/resources/service.hpp` | Keep & Purify | Stage 3 | 分派类型化资源调用并以原子变更回复。 |
| `src/engine/core/serving/resources/slot_pool.cpp` | Keep & Purify | Stage 3 | 以代际租约管理请求 slot。 |
| `src/engine/core/serving/resources/slot_pool.hpp` | Keep & Purify | Stage 3 | 以代际租约管理请求 slot。 |
| `src/engine/core/serving/service_times.cpp` | Keep & Purify | Stage 3 | 明确价格、缺口和执行提交的边界。 |
| `src/engine/core/serving/service_times.hpp` | Keep & Purify | Stage 3 | 明确价格、缺口和执行提交的边界。 |
| `src/engine/core/serving/session.cpp` | Merge & Rewrite | Stage 3 → `src/engine/core/serving/session.cpp` | 持有单作业纳秒微步、取消收据与所有者。 |
| `src/engine/core/serving/session.hpp` | Merge & Rewrite | Stage 3 → `src/engine/core/serving/session.hpp` | 持有单作业纳秒微步、取消收据与所有者。 |
| `src/engine/core/templates/bindings.cpp` | Keep & Purify | Stage 2 | 把接口角色和真实资源显式绑定。 |
| `src/engine/core/templates/entries.cpp` | Keep & Purify | Stage 2 | 从源图提取闭合的独立动作入口。 |
| `src/engine/core/templates/entries.hpp` | Keep & Purify | Stage 2 | 从源图提取闭合的独立动作入口。 |
| `src/engine/core/templates/families.cpp` | Merge & Rewrite | Stage 2 → `src/engine/core/templates/selection.cpp` | 家族索引与候选选择共用一个排序、适用域及唯一性规则。 |
| `src/engine/core/templates/instance.cpp` | Keep & Purify | Stage 2 | 只通过已验证绑定展开一次原子图。 |
| `src/engine/core/templates/interface.cpp` | Keep & Purify | Stage 2 | 合成自由参数、端口和状态权限。 |
| `src/engine/core/templates/library.cpp` | Keep & Purify | Stage 2 | 管理不可变结构对象及已验证入口。 |
| `src/engine/core/templates/library.hpp` | Keep & Purify | Stage 2 | 管理不可变结构对象及已验证入口。 |
| `src/engine/core/templates/local.cpp` | Keep & Purify | Stage 2 | 保留闭合叶导入并重验映射权限。 |
| `src/engine/core/templates/production.cpp` | Merge & Rewrite | Stage 2 → `src/engine/core/templates/production.cpp` | 由类型化输入一次生成可追溯制品。 |
| `src/engine/core/templates/production.hpp` | Merge & Rewrite | Stage 2 → `src/engine/core/templates/production.hpp` | 由类型化输入一次生成可追溯制品。 |
| `src/engine/core/templates/selection.cpp` | Keep & Purify | Stage 2 | 通过适用域和确定性语义进行选择。 |
| `src/engine/core/templates/selection.hpp` | Keep & Purify | Stage 2 | 通过适用域和确定性语义进行选择。 |
| `src/engine/core/templates/supplement.cpp` | Delete | Stage 2 | 删除嫁接、同源凭证和手工观测合并入口，生产更新迁闭合导入。 |
| `src/engine/core/templates/validation.cpp` | Keep & Purify | Stage 2 | 复验引用闭包、重复键、状态与权限。 |
| `src/engine/tools/commands.cpp` | Keep & Purify | Stage 3 | 保持公开工具命令或原生 SDK 命令边界一致。 |
| `src/engine/tools/commands.hpp` | Keep & Purify | Stage 3 | 保持公开工具命令或原生 SDK 命令边界一致。 |
| `src/engine/tools/execution_trace.cpp` | Keep & Purify | Stage 3 | 用有界记忆流式记录显式上下文与证据。 |
| `src/engine/tools/execution_trace.hpp` | Keep & Purify | Stage 3 | 用有界记忆流式记录显式上下文与证据。 |
| `src/engine/tools/local_graphs.cpp` | Delete | Stage 6 | 独立提取由 Python 验证，纯展开由常驻引擎任务执行。 |
| `src/engine/tools/main.cpp` | Keep & Purify | Stage 3 | 只保留分派、退出状态和诊断边界。 |
| `src/engine/tools/serving.cpp` | Merge & Rewrite | Stage 3 → `src/engine/tools/serving.cpp` | 单次和批次汇入同一作业 runner 与双角色通道。 |
| `src/engine/tools/serving.hpp` | Keep & Purify | Stage 3 | 服务装配保持控制和模型接口分离。 |

#### src/probes

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `src/probes/ascend/CMakeLists.txt` | Keep & Purify | Stage 4 | 保留需要的目标图并清理删除链和构建引用。 |
| `src/probes/ascend/native_calls.cpp` | Keep & Purify | Stage 4 | 安全解析符号，保存真实运行时返回与记录。 |
| `src/probes/ascend/profiler/CMakeLists.txt` | Delete | Stage 4 | 取消私有 SDK 库覆盖编译，保留正式 SDK 导出与有证据的标记。 |
| `src/probes/ascend/profiler/dumper.patch` | Delete | Stage 4 | 取消私有 SDK 库覆盖编译，保留正式 SDK 导出与有证据的标记。 |
| `src/probes/ascend/profiler/install.sh` | Delete | Stage 4 | 取消私有 SDK 库覆盖编译，保留正式 SDK 导出与有证据的标记。 |
| `src/probes/ascend/runtime_timing.cpp` | Merge & Rewrite | Stage 4 → `src/probes/ascend/runtime_timing.cpp` | 将宿主服务与同步等待分开并无锁记录。 |
| `src/probes/ascend/runtime_timing.hpp` | Merge & Rewrite | Stage 4 → `src/probes/ascend/runtime_timing.hpp` | 将宿主服务与同步等待分开并无锁记录。 |
| `src/probes/ascend/scripts/capture.sh` | Keep & Purify | Stage 4 | 按模式和能力启动采集并登记结果资格。 |
| `src/probes/ascend/scripts/export.sh` | Keep & Purify | Stage 4 | 调用正式 SDK 导出并保存可校验原始边界。 |
| `src/probes/ascend/thread_activity.cpp` | Delete | Stage 4 | 移除全核唤醒与阻塞归因，宿主服务直接从线程 CPU 时钟获得。 |
| `src/probes/ascend/weight_storage.cpp` | Keep & Purify | Stage 4 | 仅为有独立读回资格的分层权重存储夹具，验证设备、视图与寿命。 |
| `src/probes/pytorch/CMakeLists.txt` | Keep & Purify | Stage 4 | 保留需要的目标图并清理删除链和构建引用。 |
| `src/probes/pytorch/gloo_timing.cpp` | Keep & Purify | Stage 4 | 保持实际 CPU 消息完成证据与匹配。 |

#### src/shared

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `src/shared/cost_families.json` | Merge & Rewrite | Stage 5 → `src/shared/cost_families.json` | 旧目录维持到 Stage 5，随后同批切换目录、读取器和物理查价。 |

#### src/python

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `src/python/prologue/__init__.py` | Keep & Purify | Stage 6 | 保留 `prologue` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/__main__.py` | Keep & Purify | Stage 6 | 保留统一公开 CLI 的模块入口。 |
| `src/python/prologue/common/__init__.py` | Keep & Purify | Stage 6 | 保留 `common` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/common/components.py` | Keep & Purify | Stage 6 | 保留装配层组件声明，避免隐式依赖。 |
| `src/python/prologue/common/control_peer.py` | Merge & Rewrite | Stage 3 → `src/python/prologue/common/control_peer.py` | 统一帧编解码、断开与角色检测。 |
| `src/python/prologue/common/cost.py` | Merge & Rewrite | Stage 5 → `src/python/prologue/common/cost.py` | 实现物理工作标识和联合特征验证。 |
| `src/python/prologue/common/interfaces.py` | Keep & Purify | Stage 6 | 限制装配端口与生产、验证间契约。 |
| `src/python/prologue/common/io.py` | Keep & Purify | Stage 1 | 双端规范摘要、受检读写和不可变发布同批切换。 |
| `src/python/prologue/common/observation.py` | Keep & Purify | Stage 4 | 以明确作用域与资源捕获和解释原始事实。 |
| `src/python/prologue/common/workload.py` | Keep & Purify | Stage 6 | 用具名请求、到达时间与路由记录表达负载。 |
| `src/python/prologue/host/__init__.py` | Keep & Purify | Stage 6 | 保留 `host` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/acquisition/__init__.py` | Keep & Purify | Stage 6 | 保留 `acquisition` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/acquisition/adapters.py` | Keep & Purify | Stage 6 | 将宿主或验证调用传给明确的框架/平台能力。 |
| `src/python/prologue/host/acquisition/budget.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/host/runtime/limits.py` | 额度预留与终止只维护一套账本。 |
| `src/python/prologue/host/acquisition/capture.py` | Keep & Purify | Stage 6 | 按模式和能力启动采集并登记结果资格。 |
| `src/python/prologue/host/acquisition/costs.py` | Keep & Purify | Stage 5 | Stage 5 共用批 work-points，Stage 6 归并建库编排与补采，去重复提取。 |
| `src/python/prologue/host/acquisition/fitting.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/host/performance/fitting.py` | 样本资格、拟合与独立折由同一物理模型入口处理。 |
| `src/python/prologue/host/acquisition/options.py` | Keep & Purify | Stage 6 | 保留确有消费者的显式选项，删除建模镜像字段。 |
| `src/python/prologue/host/acquisition/production.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/host/libraries/build.py` | 采集产物解释与库构建交由唯一声明式构建。 |
| `src/python/prologue/host/acquisition/recording.py` | Keep & Purify | Stage 6 | 保存不可变采集证据和资格，而非重排生产状态。 |
| `src/python/prologue/host/acquisition/replenishment.py` | Keep & Purify | Stage 6 | 只接受当前需求的有界补采与真实能力声明。 |
| `src/python/prologue/host/acquisition/rules.py` | Keep & Purify | Stage 6 | 按已声明能力选择采集器，移除特殊身份匹配。 |
| `src/python/prologue/host/cli/__init__.py` | Keep & Purify | Stage 6 | 保留 `cli` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/cli/arguments.py` | Keep & Purify | Stage 6 | 统一公开 CLI 参数与拒绝规则。 |
| `src/python/prologue/host/cli/cli.py` | Keep & Purify | Stage 6 | 注册外层命令，保留薄进程入口。 |
| `src/python/prologue/host/cli/commands/__init__.py` | Keep & Purify | Stage 6 | 保留 `commands` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/cli/commands/capture.py` | Keep & Purify | Stage 6 | 按模式和能力启动采集并登记结果资格。 |
| `src/python/prologue/host/cli/commands/cost.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/host/cli/commands/cost.py` | 实现物理工作标识和联合特征验证。 |
| `src/python/prologue/host/cli/commands/library.py` | Keep & Purify | Stage 6 | 管理不可变结构对象及已验证入口。 |
| `src/python/prologue/host/cli/commands/predict.py` | Keep & Purify | Stage 6 | 把单次或探索请求交给统一会话客户端。 |
| `src/python/prologue/host/cli/commands/verify.py` | Keep & Purify | Stage 6 | 注册三柱和覆盖报告，删除专属旧命令。 |
| `src/python/prologue/host/libraries/__init__.py` | Keep & Purify | Stage 6 | 保留 `libraries` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/libraries/increment.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/host/libraries/build.py` | 增量通过同一构建 DAG 与全因子缓存键实现。 |
| `src/python/prologue/host/libraries/release.py` | Keep & Purify | Stage 6 | 绑定不可变双库并校验共享摘要。 |
| `src/python/prologue/host/libraries/store.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/host/libraries/store.py` | 内容寻址、写一次引用、并发和中断恢复。 |
| `src/python/prologue/host/libraries/templates.py` | Keep & Purify | Stage 6 | 模板索引、发布或装配收口到唯一开放接口。 |
| `src/python/prologue/host/performance/__init__.py` | Keep & Purify | Stage 5 | 保留 `performance` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/performance/backends.py` | Keep & Purify | Stage 5 | 保留可复核物理模型求解，接受合法零值。 |
| `src/python/prologue/host/performance/fitting.py` | Merge & Rewrite | Stage 5 → `src/python/prologue/host/performance/fitting.py` | 按独立尝试进行拟合、验证及资格化。 |
| `src/python/prologue/host/performance/models.py` | Keep & Purify | Stage 5 | 独立尝试分组并绑定已证实有效域。 |
| `src/python/prologue/host/performance/registry.py` | Keep & Purify | Stage 5 | Stage 5 同批迁物理模型注册、cost_families 解析和安装资源身份。 |
| `src/python/prologue/host/performance/requirements.py` | Keep & Purify | Stage 5 | 提交完整需求向量而非位置绑定或反演。 |
| `src/python/prologue/host/registry.py` | Keep & Purify | Stage 6 | 注册框架组件与能力并显式选择。 |
| `src/python/prologue/host/runtime/__init__.py` | Keep & Purify | Stage 6 | 保留 `runtime` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/runtime/docker.py` | Keep & Purify | Stage 1 | 最初原子替换建模容器 wrapper，Stage 6 收口两运行角色。 |
| `src/python/prologue/host/runtime/limits.py` | Keep & Purify | Stage 6 | 预算语义统一为预留、结算与中断收据。 |
| `src/python/prologue/host/runtime/workspace.py` | Keep & Purify | Stage 6 | 管理事务锁和孤儿回收，消除引擎物理快照。 |
| `src/python/prologue/host/workflow/__init__.py` | Keep & Purify | Stage 6 | 保留 `workflow` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/host/workflow/exploration.py` | Merge & Rewrite | Stage 3 → `src/python/prologue/host/workflow/exploration.py` | 跨目标按实际固定输入复用引擎与控制世界。 |
| `src/python/prologue/host/workflow/latency.py` | Keep & Purify | Stage 6 | 明确各项独立延迟指标的口径。 |
| `src/python/prologue/host/workflow/options.py` | Keep & Purify | Stage 6 | 保留确有消费者的显式选项，删除建模镜像字段。 |
| `src/python/prologue/host/workflow/prediction.py` | Keep & Purify | Stage 3 | Stage 1 已直接运行本机引擎，Stage 3 合并所有预测消费者至统一会话。 |
| `src/python/prologue/host/workflow/report.py` | Keep & Purify | Stage 6 | 记录完成、缺口及收据并维护指标口径。 |
| `src/python/prologue/host/workflow/targets.py` | Keep & Purify | Stage 3 | 用显式目标配置关联可复用会话。 |
| `src/python/prologue/integrations/__init__.py` | Keep & Purify | Stage 6 | 保留 `integrations` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/bindings.py` | Keep & Purify | Stage 6 | 把接口角色和真实资源显式绑定。 |
| `src/python/prologue/integrations/frameworks/__init__.py` | Keep & Purify | Stage 6 | 保留 `frameworks` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/__init__.py` | Keep & Purify | Stage 6 | 保留 `sglang` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/abi/__init__.py` | Keep & Purify | Stage 2 | 保留 `abi` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/abi/contract.py` | Keep & Purify | Stage 2 | 版本化声明框架符号和真实可观测边界。 |
| `src/python/prologue/integrations/frameworks/sglang/abi/hooks.py` | Keep & Purify | Stage 2 | 显式安装与卸载 ABI 钩子并限定作用域。 |
| `src/python/prologue/integrations/frameworks/sglang/abi/profiles/__init__.py` | Keep & Purify | Stage 2 | 保留 `profiles` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/abi/profiles/rev_4e155ecc.py` | Keep & Purify | Stage 2 | 钉住真实 ABI 并证明 slot、allocator、分支能力。 |
| `src/python/prologue/integrations/frameworks/sglang/abi/registry.py` | Keep & Purify | Stage 2 | 注册框架组件与能力并显式选择。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/__init__.py` | Keep & Purify | Stage 6 | 保留采集注册入口并同时切换旧配方注册。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py` | Keep & Purify | Stage 6 | 把接口角色和真实资源显式绑定。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py` | Keep & Purify | Stage 6 | 类型化帧、物理角色和无需历史的采集能力。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/endpoints.py` | Keep & Purify | Stage 6 | 保留真实采集角色分配，校验能力与拓扑。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py` | Keep & Purify | Stage 6 | 追溯不可变原始证据、独立读回及资格。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py` | Delete | Stage 4 | 旧启发式跨运行宿主树配对及注册同时裁撤。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py` | Delete | Stage 4 | 旧启发式跨运行宿主树配对及注册同时裁撤。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/readback.py` | Keep & Purify | Stage 6 | 保留独立物理读回和失败证据。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/__init__.py` | Keep & Purify | Stage 6 | 保留 `recipes` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/attention.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/integrations/frameworks/sglang/acquisition/collectors.py` | 仅 host 能力、规划和持久化，向 Worker 单向交接具型计划。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/models.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/integrations/frameworks/sglang/acquisition/collectors.py` | 仅 host 能力、规划和持久化，向 Worker 单向交接具型计划。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/paired_host.py` | Delete | Stage 4 | 旧启发式跨运行宿主树配对及注册同时裁撤。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py` | Delete | Stage 6 | 资源和算子配方由实际成员输入直驱，删除历史恢复逻辑。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/services.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/integrations/frameworks/sglang/acquisition/collectors.py` | 仅 host 能力、规划和持久化，向 Worker 单向交接具型计划。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/reference.py` | Keep & Purify | Stage 6 | 仅提供独立参考事实，防止训练与盲测串线。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py` | Keep & Purify | Stage 6 | 发布真实计时尝试和物理证据，裁撤派生匹配补丁。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/target.py` | Keep & Purify | Stage 6 | 从显式能力和几何生成真实需求。 |
| `src/python/prologue/integrations/frameworks/sglang/control/__init__.py` | Keep & Purify | Stage 3 | 保留 `control` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/control/broker.py` | Merge & Rewrite | Stage 3 → `src/python/prologue/integrations/frameworks/sglang/control/broker.py` | 合并 turn 与回复，管理 rank 和 teardown。 |
| `src/python/prologue/integrations/frameworks/sglang/control/entry.py` | Keep & Purify | Stage 3 | 按显式通道、能力和模式分派原生进程入口。 |
| `src/python/prologue/integrations/frameworks/sglang/control/flow.py` | Merge & Rewrite | Stage 3 → `src/python/prologue/integrations/frameworks/sglang/control/flow.py` | 只发送本步工作、参数和条件，消除全历史树。 |
| `src/python/prologue/integrations/frameworks/sglang/control/native_declarations.py` | Keep & Purify | Stage 3 | 最小 CPU 声明，禁止伪造设备执行事实。 |
| `src/python/prologue/integrations/frameworks/sglang/control/pd.py` | Keep & Purify | Stage 3 | 按真实 PD 就绪门控、消息和 epoch 协调。 |
| `src/python/prologue/integrations/frameworks/sglang/control/pipeline_signals.py` | Keep & Purify | Stage 3 | 建立 PP 槽位共识与明确唤醒条件。 |
| `src/python/prologue/integrations/frameworks/sglang/control/requests.py` | Keep & Purify | Stage 3 | 由显式 slot 接收请求并保持虚拟时钟隔离。 |
| `src/python/prologue/integrations/frameworks/sglang/control/resources.py` | Keep & Purify | Stage 3 | 按声明的资源操作与成员、页几何记录真实效果。 |
| `src/python/prologue/integrations/frameworks/sglang/control/scheduler.py` | Keep & Purify | Stage 3 | 维持正向原生调度，避免历史重放与隐式时序。 |
| `src/python/prologue/integrations/frameworks/sglang/control/workers.py` | Keep & Purify | Stage 3 | 绑定逻辑 rank、池、设备与通信角色。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/__init__.py` | Keep & Purify | Stage 4 | 观察入口和能力由同一模式注册表暴露。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/call_ports.py` | Keep & Purify | Stage 4 | 从真实调用边界抽取具名端口。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/communications.py` | Keep & Purify | Stage 4 | 在原生通信边界验证成员、签名与完成。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/entry.py` | Keep & Purify | Stage 4 | 按显式通道、能力和模式分派原生进程入口。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/experts.py` | Keep & Purify | Stage 4 | 记录实际路由行与相应局部计算。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/host_timing.py` | Merge & Rewrite | Stage 4 → `src/python/prologue/integrations/frameworks/sglang/observation/timing.py` | 最小原生时钟归统一动作计时，历史补偿与配对裁撤。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/kv_evidence.py` | Keep & Purify | Stage 4 | 记录可独立解释的 KV 原生轨迹。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/kv_scopes.py` | Keep & Purify | Stage 4 | 标注有效页/slot 的实际访问边界。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/layout.py` | Keep & Purify | Stage 4 | 记录角色和具名布局的可比身份。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/model.py` | Keep & Purify | Stage 4 | 维护物理子模块及正式调用边界。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/model_samples.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/integrations/frameworks/sglang/observation/direct_probes.py` | 纯 Worker 侧正式构造、直接执行和读回，Stage 4 先断顶层设备导入。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/native_session.py` | Merge & Rewrite | Stage 4 → `src/python/prologue/integrations/frameworks/sglang/observation/native_session.py` | 独立组织结构、计时及盲测的资格。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/observers.py` | Keep & Purify | Stage 4 | 按有效作用域与模式注册观测器。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/pipeline.py` | Keep & Purify | Stage 4 | 记录实际 PP 状态和显式 parent slot。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/plugin.py` | Keep & Purify | Stage 4 | 把框架插件限定在许可的执行模式。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/probes/__init__.py` | Keep & Purify | Stage 4 | 保留 `probes` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/probes/batch_timing.py` | Keep & Purify | Stage 4 | 使用专用 timing worker，按物理直出或必要见证产证，去真值入口借用。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/probes/model.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/integrations/frameworks/sglang/observation/direct_probes.py` | 纯 Worker 侧正式构造、直接执行和读回，Stage 4 先断顶层设备导入。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/probes/paired_host.py` | Delete | Stage 4 | 去除与生产结构温态无关的成对探针。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/probes/scheduler.py` | Delete | Stage 6 | 历史调度采样入口由已初始化原语与批执行代替。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/receiver_samples.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/integrations/frameworks/sglang/observation/direct_probes.py` | 纯 Worker 侧正式构造、直接执行和读回，Stage 4 先断顶层设备导入。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/resource_history.py` | Keep & Purify | Stage 4 | 捕获中保留可追溯资源事实，控制帧不附带历史。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/scheduler_samples.py` | Delete | Stage 6 | 历史调度采样入口由已初始化原语与批执行代替。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/serving.py` | Keep & Purify | Stage 4 | 提纯调度器动作、接收页表拷贝与 PD 输出观察，分离三模式。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/staging.py` | Keep & Purify | Stage 4 | 复核单卡多逻辑 rank、逐层权重换出和 Gloo，保留可资格化的局部夹具。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/tensor_transfers.py` | Keep & Purify | Stage 4 | 记录来源、目的及明确的异步传输字节。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/window.py` | Keep & Purify | Stage 4 | 登记校准边界、排空和采集完整性。 |
| `src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py` | Keep & Purify | Stage 4 | 声明可验证的逻辑角色与物理放置。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/__init__.py` | Keep & Purify | Stage 2 | 保留 `shared` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/batches.py` | Keep & Purify | Stage 2 | 参数化当前成员向量与结构分支。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/calls.py` | Keep & Purify | Stage 2 | 只传有界、本次调用的 operand 和显式父槽。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/configuration.py` | Keep & Purify | Stage 2 | 集中解析稳定的部署参数。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/disaggregated_calls.py` | Keep & Purify | Stage 2 | 处理真实 PD 动作与具名成员展开。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/expert_layout.py` | Keep & Purify | Stage 2 | 保持实际专家并行映射和字节依据。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/kv_layout.py` | Keep & Purify | Stage 2 | 确定状态页布局、边界和访问几何。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/metadata_calls.py` | Keep & Purify | Stage 2 | 仅通过声明的控制端口发送元数据。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/pipeline_calls.py` | Keep & Purify | Stage 2 | 使用实际 PP rank 与 slot 发出控制操作。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/resources.py` | Keep & Purify | Stage 2 | 按声明的资源操作与成员、页几何记录真实效果。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/selection.py` | Keep & Purify | Stage 2 | 显式 ABI 分支和 allocator operand，移除 AST/trace；Stage 3 清历史 replay。 |
| `src/python/prologue/integrations/platforms/__init__.py` | Keep & Purify | Stage 6 | 保留 `platforms` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/platforms/ascend/__init__.py` | Keep & Purify | Stage 4 | 保留 `ascend` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/platforms/ascend/abi/__init__.py` | Keep & Purify | Stage 4 | 保留 `abi` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/__init__.py` | Keep & Purify | Stage 4 | 保留 `analysis` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/boundaries.py` | Keep & Purify | Stage 4 | 由 SDK 时间区间建立显式边界。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/call_ports.py` | Keep & Purify | Stage 4 | 从真实调用边界抽取具名端口。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/commands.py` | Keep & Purify | Stage 4 | 保持公开工具命令或原生 SDK 命令边界一致。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/observation.py` | Keep & Purify | Stage 4 | 以明确作用域与资源捕获和解释原始事实。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/queue_dependencies.py` | Keep & Purify | Stage 4 | 以原始提交 token 和队列关系建因果。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/spans.py` | Keep & Purify | Stage 4 | 保持 SDK span、方向与资源的核对依据。 |
| `src/python/prologue/integrations/platforms/ascend/analysis/trace.py` | Keep & Purify | Stage 4 | 提取有版本、可核对的原始 SDK 事实。 |
| `src/python/prologue/integrations/platforms/ascend/backend.py` | Keep & Purify | Stage 4 | 发布实际平台能力，删除已裁撤 probe 及配对接口。 |
| `src/python/prologue/integrations/platforms/ascend/host/__init__.py` | Keep & Purify | Stage 4 | 保留 `host` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/platforms/ascend/host/alignment.py` | Delete | Stage 4 | 跨运行树对齐由精确动作和物理证据连接取代。 |
| `src/python/prologue/integrations/platforms/ascend/host/collectives.py` | Keep & Purify | Stage 4 | 按实际 SDK 通信记录限定服务能力。 |
| `src/python/prologue/integrations/platforms/ascend/host/deployment.py` | Keep & Purify | Stage 4 | 校验平台配置、运行模式和真值环境。 |
| `src/python/prologue/integrations/platforms/ascend/host/services.py` | Keep & Purify | Stage 4 | 按用同一真源的物理动作和签名读取服务。 |
| `src/python/prologue/integrations/platforms/ascend/placement.py` | Keep & Purify | Stage 4 | 持有拓扑/物理设备与成员对应证据。 |
| `src/python/prologue/integrations/platforms/ascend/reference/__init__.py` | Keep & Purify | Stage 4 | 保留 `reference` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/platforms/ascend/reference/checks.py` | Keep & Purify | Stage 4 | 保持原始 SDK 结果与独立验证规则。 |
| `src/python/prologue/integrations/platforms/ascend/reference/recording.py` | Keep & Purify | Stage 4 | 保存不可变采集证据和资格，而非重排生产状态。 |
| `src/python/prologue/integrations/platforms/ascend/reference/stream_effects.py` | Keep & Purify | Stage 4 | 验证显式流效果和设备依赖。 |
| `src/python/prologue/integrations/platforms/ascend/reference/work_evidence.py` | Keep & Purify | Stage 4 | 保留 WorkEvidence 原始 SDK 事实装载，移除 HostReplay 及固定图专属字段。 |
| `src/python/prologue/integrations/platforms/ascend/runtime/__init__.py` | Keep & Purify | Stage 4 | 保留 `runtime` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py` | Merge & Rewrite | Stage 4 → `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py` | 登记周期时钟和专化来源，移除旧 profiler 旁路。 |
| `src/python/prologue/integrations/platforms/ascend/runtime/sampling.py` | Keep & Purify | Stage 4 | 发布真实计时尝试和物理证据，裁撤派生匹配补丁。 |
| `src/python/prologue/integrations/platforms/ascend/trace_store.py` | Merge & Rewrite | Stage 4 → `src/python/prologue/integrations/platforms/ascend/trace_store.py` | 严格记录边界、分段时钟及原始证据读取。 |
| `src/python/prologue/integrations/runtimes/__init__.py` | Keep & Purify | Stage 6 | 保留 `runtimes` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/runtimes/pytorch/__init__.py` | Keep & Purify | Stage 6 | 保留 `pytorch` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/integrations/runtimes/pytorch/capture.py` | Keep & Purify | Stage 4 | 按模式和能力启动采集并登记结果资格。 |
| `src/python/prologue/integrations/runtimes/pytorch/control.py` | Keep & Purify | Stage 3 | 限定控制操作、配置与所有权。 |
| `src/python/prologue/integrations/runtimes/pytorch/shared.py` | Keep & Purify | Stage 6 | 保留跨进程可序列化的张量与元数据语义。 |
| `src/python/prologue/verification/__init__.py` | Keep & Purify | Stage 6 | 保留 `verification` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/verification/autonomous/__init__.py` | Keep & Purify | Stage 6 | 保留 `autonomous` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/verification/autonomous/autonomous.py` | Keep & Purify | Stage 6 | 封条后读取独立无插桩真值并披露敏感度。 |
| `src/python/prologue/verification/autonomous/latency_metrics.py` | Keep & Purify | Stage 6 | 按请求对账 TTFT、TPOT、尾延迟及吞吐分布。 |
| `src/python/prologue/verification/autonomous/schedule.py` | Keep & Purify | Stage 6 | 以原生决策轨迹独立定位闭环分歧。 |
| `src/python/prologue/verification/autonomous/seal.py` | Keep & Purify | Stage 6 | 绑定预测、引擎、发布与工作负载，早于真值。 |
| `src/python/prologue/verification/core/__init__.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/verification/core/source.py` | 包初始化恢复无逻辑，来源验证由独立来源入口拥有。 |
| `src/python/prologue/verification/core/action_identity.py` | Keep & Purify | Stage 6 | 以语义身份解释对照动作，不按序号盲配。 |
| `src/python/prologue/verification/core/action_order.py` | Keep & Purify | Stage 6 | 独立核验动作顺序与跨资源可达性。 |
| `src/python/prologue/verification/core/actions.py` | Keep & Purify | Stage 6 | 把框架动作参数约束映射到原子调用。 |
| `src/python/prologue/verification/core/adapters.py` | Keep & Purify | Stage 6 | 将宿主或验证调用传给明确的框架/平台能力。 |
| `src/python/prologue/verification/core/batch_sync.py` | Keep & Purify | Stage 6 | 核对实际批同步和声明的通信关系。 |
| `src/python/prologue/verification/core/connections.py` | Keep & Purify | Stage 6 | 重建可核对的连接边与交接。 |
| `src/python/prologue/verification/core/cpu_payloads.py` | Keep & Purify | Stage 6 | 验证独立 CPU 载荷与真实成员。 |
| `src/python/prologue/verification/core/cpu_protocol.py` | Keep & Purify | Stage 6 | 验证控制协议配对和交付因果。 |
| `src/python/prologue/verification/core/device_communication.py` | Keep & Purify | Stage 6 | 独立核对设备通信和签名几何。 |
| `src/python/prologue/verification/core/envelope.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/verification/core/envelope.py` | 输出静态、名义干跑和已建模三份覆盖。 |
| `src/python/prologue/verification/core/graph_contents.py` | Keep & Purify | Stage 6 | 独立比较图工作、拓扑与引用。 |
| `src/python/prologue/verification/core/ingress.py` | Keep & Purify | Stage 6 | 核对已经公开的请求到达和消费时刻。 |
| `src/python/prologue/verification/core/metadata.py` | Keep & Purify | Stage 6 | 核对原始元数据与具名协议字段。 |
| `src/python/prologue/verification/core/native_case.py` | Keep & Purify | Stage 6 | 确定独立参考输入是否有足够证据。 |
| `src/python/prologue/verification/core/pd_payload.py` | Keep & Purify | Stage 6 | 独立核对 PD 传输的实际负载。 |
| `src/python/prologue/verification/core/pd_polling.py` | Keep & Purify | Stage 6 | 重建 PD 轮询结果与可见时刻。 |
| `src/python/prologue/verification/core/pd_prediction.py` | Keep & Purify | Stage 6 | 将 PD 预测与可见协议事实对账。 |
| `src/python/prologue/verification/core/protocol.py` | Keep & Purify | Stage 6 | 隔离独立控制、结构比较与事件约束。 |
| `src/python/prologue/verification/core/resource_effects.py` | Keep & Purify | Stage 6 | 验证页、slot 与状态变更的真实副作用。 |
| `src/python/prologue/verification/core/source.py` | Keep & Purify | Stage 6 | 按独立 SDK、分区、物理读回认证来源。 |
| `src/python/prologue/verification/core/source_cache.py` | Keep & Purify | Stage 6 | 按证据摘要缓存独立验证结果。 |
| `src/python/prologue/verification/core/source_clock.py` | Keep & Purify | Stage 6 | 用精确有理数验证校准证书及边界。 |
| `src/python/prologue/verification/core/state.py` | Keep & Purify | Stage 6 | 提供具名状态类型、版本和合法访问。 |
| `src/python/prologue/verification/core/state_lifetime.py` | Keep & Purify | Stage 6 | 验证状态访问、安全复用及独立版本。 |
| `src/python/prologue/verification/engine.py` | Keep & Purify | Stage 1 | Stage 1 同批切换布局/trace decoder，保留独立验证因果索引。 |
| `src/python/prologue/verification/fixed/__init__.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/fixed/fixed_boundaries.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/fixed/fixed_context.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/fixed/fixed_graph.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/fixed/fixed_reference.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/fixed/fixed_services.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/fixed/fixed_timeline.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/fixed/host_queues.py` | Delete | Stage 4 | 固定图及唤醒归因退场，独立时序、来源与全图证据由三柱保留。 |
| `src/python/prologue/verification/runner.py` | Keep & Purify | Stage 6 | 统一验证运行、拒绝域和收据形状。 |
| `src/python/prologue/verification/structure/__init__.py` | Keep & Purify | Stage 6 | 保留 `structure` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/verification/structure/action_report.py` | Keep & Purify | Stage 6 | 呈现最早可复现的实际动作差异。 |
| `src/python/prologue/verification/structure/checks/__init__.py` | Keep & Purify | Stage 6 | 保留 `checks` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/verification/structure/checks/pd_readiness.py` | Keep & Purify | Stage 6 | 独立核验 PD 就绪门和同纳秒边界。 |
| `src/python/prologue/verification/structure/checks/termination.py` | Keep & Purify | Stage 6 | 确认排空、取消与请求终止属性。 |
| `src/python/prologue/verification/structure/compare_actions.py` | Keep & Purify | Stage 6 | 对比展开与独立原始动作事实。 |
| `src/python/prologue/verification/structure/consumed_inputs.py` | Keep & Purify | Stage 6 | 核对资源和动作实际消费的输入。 |
| `src/python/prologue/verification/structure/execution_inputs.py` | Merge & Rewrite | Stage 6 → `src/python/prologue/verification/structure/execution_inputs.py` | 以稳定身份交换具名条件执行输入。 |
| `src/python/prologue/verification/structure/execution_times.py` | Keep & Purify | Stage 6 | 保持条件时序与比较依据隔离。 |
| `src/python/prologue/verification/structure/invocations.py` | Keep & Purify | Stage 6 | 从独立输入构造可验证动作。 |
| `src/python/prologue/verification/structure/local_graphs.py` | Keep & Purify | Stage 6 | 保留 LocalActionComparison 与 Python 独立提取，展开调用统一引擎。 |
| `src/python/prologue/verification/structure/state_values.py` | Keep & Purify | Stage 6 | 比较实际状态值、版本和生命周期。 |
| `src/python/prologue/verification/structure/stream_queues.py` | Keep & Purify | Stage 6 | 校验流队列顺序与可见因果。 |
| `src/python/prologue/verification/structure/structure.py` | Keep & Purify | Stage 6 | 比较原生和预测的完整语义、状态与通信。 |
| `src/python/prologue/verification/structure/trace_events.py` | Keep & Purify | Stage 6 | 解释已发布 trace 的具名事件和动作。 |
| `src/python/prologue/workers/__init__.py` | Keep & Purify | Stage 6 | 保留 `workers` 普通包边界，仅暴露实际使用的入口。 |
| `src/python/prologue/workers/capture.py` | Keep & Purify | Stage 6 | 按模式和能力启动采集并登记结果资格。 |
| `src/python/prologue/workers/control.py` | Keep & Purify | Stage 6 | 限定控制操作、配置与所有权。 |
| `src/python/prologue/workers/plugin.py` | Keep & Purify | Stage 6 | 把框架插件限定在许可的执行模式。 |
| `src/python/prologue/workers/registry.py` | Keep & Purify | Stage 6 | 注册框架组件与能力并显式选择。 |

#### docker

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `docker/build_inference.sh` | Keep & Purify | Stage 1 | 分离离线工具链和两个运行角色的制品，Stage 6 统一打包。 |
| `docker/compose/inference.yml` | Keep & Purify | Stage 1 | 删除 modeling 推理服务，保留两业务服务；Stage 2 同批资源打包，Stage 6 收口。 |
| `docker/images/base/sglang/Dockerfile` | Keep & Purify | Stage 1 | 固定两个运行镜像共同基础层与已验证 revision；工具链另行固定。 |
| `docker/images/base/sglang/install_batch_invariant_ops.sh` | Keep & Purify | Stage 6 | 固定实际使用的算子、来源与校验入口。 |
| `docker/images/control/Dockerfile` | Merge & Rewrite | Stage 1 → `docker/images/control/Dockerfile` | Stage 1 同一运行基础层与明确角色；Stage 2 安装共享声明；Stage 6 统一根 wheel。 |
| `docker/images/modeling/Dockerfile` | Merge & Rewrite | Stage 1 → `docker/images/modeling/Dockerfile` | 仅固定离线构建与 CPU 门，脱离运行服务，禁止 per-step 使用。 |
| `docker/images/sglang/Dockerfile` | Merge & Rewrite | Stage 1 → `docker/images/sglang/Dockerfile` | Stage 1 同一运行基础层与明确角色；Stage 2 安装共享声明；Stage 6 统一根 wheel。 |
| `docker/images/sglang/install_sglang.sh` | Keep & Purify | Stage 6 | 固定和验证严格匹配 ABI 的安装方式。 |
| `docker/images/sglang/pyproject.toml` | Delete | Stage 6 | 移除重复包描述，两个运行镜像共享根包元数据。 |

#### example

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `example/coarse_graph/acceptance.py` | Keep & Purify | Stage 6 | 更新示例验收为三个独立证据路径。 |
| `example/coarse_graph/azure_workload.py` | Keep & Purify | Stage 6 | 保持工作负载转换纯粹、显式且可复现。 |
| `example/coarse_graph/benchmark_speedup.py` | Delete | Stage 3 | 旧窗口速度实验及双预测会话调用链随常驻接口裁撤。 |
| `example/coarse_graph/benchmark_stage2.py` | Delete | Stage 3 | 旧窗口速度实验及双预测会话调用链随常驻接口裁撤。 |
| `example/coarse_graph/holdout.py` | Keep & Purify | Stage 6 | 封存预测后才获取盲测真值。 |
| `example/coarse_graph/input.json` | Keep & Purify | Stage 6 | 保持可执行最小示例及公开输入契约。 |
| `example/coarse_graph/matrix.py` | Keep & Purify | Stage 6 | 协调样例矩阵并删除固定图与建模镜像分支。 |
| `example/coarse_graph/prepare_matrix.py` | Keep & Purify | Stage 6 | 正向声明案例和独立输入，消除旧窗口依赖。 |
| `example/coarse_graph/run.py` | Keep & Purify | Stage 6 | 展示单一引擎和两个运行角色的公开入口。 |

#### docs/design

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `docs/design/architecture.md` | Keep & Purify | Stage 6 | 同步三层依赖、权责和发布流。 |
| `docs/design/development.md` | Keep & Purify | Stage 6 | 记录真实构建目标、合法 CLI 与统一 CPU 自检。 |
| `docs/design/engineering_constraints.md` | Keep & Purify | Stage 6 | 固化编解码、层方向、证据和变更门。 |
| `docs/design/performance.md` | Keep & Purify | Stage 6 | 记录物理坐标、独立外折与拒绝边界。 |
| `docs/design/templates.md` | Keep & Purify | Stage 6 | 模板索引、发布或装配收口到唯一开放接口。 |
| `docs/design/user_contract.md` | Keep & Purify | Stage 6 | 记录公开输入、预算、结果和失败契约。 |
| `docs/design/verification.md` | Keep & Purify | Stage 6 | 记录三柱、覆盖边界与阶段化证据。 |

#### 根目录

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `.clang-format` | Keep & Purify | Stage 6 | 保留现有 C++ 格式配置。 |
| `.dockerignore` | Keep & Purify | Stage 6 | 限制构建上下文并明确共享文件纳入方式。 |
| `.gitignore` | Keep & Purify | Stage 6 | 保留生成物隔离，确保新测试和声明可跟踪。 |
| `.gitmodules` | Keep & Purify | Stage 6 | 保留固定框架来源及版本管理。 |
| `CMakeLists.txt` | Merge & Rewrite | Stage 1 → `CMakeLists.txt` | 保留需要的目标图并清理删除链和构建引用。 |
| `LICENSE` | Keep & Purify | Stage 6 | 保留许可和再分发边界。 |
| `README.md` | Keep & Purify | Stage 6 | 给出实际支持的最短端到端入口。 |
| `pyproject.toml` | Merge & Rewrite | Stage 2 → `pyproject.toml` | Stage 2 增 SGLang 资源，Stage 5 换成本资源，Stage 6 统一根 wheel 和 verification extra。 |

#### 受控子树和冻结范围以外的索引

| 跟踪路径 | 裁决 | 阶段与合并目标 | 职责与理由 |
|---|---|---|---|
| `docs/workflow.md` | Keep & Purify | Stage 6 | 以不可变清单、两库和独立验证同步工作流。 |
| `third_party/sglang` | Keep & Purify | Stage 6 | 保留已钉住的上游 gitlink 与 ABI 证据边界。 |
| `third_party/yyjson/LICENSE` | Keep & Purify | Stage 6 | 保留许可和再分发边界。 |
| `third_party/yyjson/yyjson.c` | Keep & Purify | Stage 6 | 保留私有受检编解码后端。 |
| `third_party/yyjson/yyjson.h` | Keep & Purify | Stage 6 | 保留私有受检编解码后端。 |

### 2.2 消费者删除与迁移闭包

以下为基线引用与执行期的原子迁移要求。对每条链以批准阶段的提交范围检索定义、注册、构建、调用、配置、wheel、镜像、示例与文档。有效消费迁移后删除旧接口及其专有类型、选项、测试夹具和目标。每阶段以本表的引用归类为验收起点，并运行 CMake/CLI/导入的正负校验。阶段间保留仍活跃的共同能力，以缺口报告暂未可用的用例。

| 链与切换阶段 | 已验证呼叫面与原子闭包 | 后继入口与验收 |
|---|---|---|
| 固定图到内核采样，Stage 4 同批 | `src/python/prologue/host/cli/commands/verify.py:41` 的 `fixed-graph` → `src/python/prologue/verification/fixed/fixed_graph.py:163` 的 replay 消费 → `src/engine/tools/commands.cpp:93` 解析回放 → `src/engine/tools/commands.cpp:116` 调用 → `src/engine/core/serving/execution/timeline.cpp:95` 及 `src/engine/core/serving/execution/timeline.hpp:46`。删除 CLI 注册 `src/engine/tools/commands.cpp:351`、专有场景/时间边类型与八个 Python 文件，并取消 `example/coarse_graph/matrix.py:380` 的门控及 acceptance 汇总。删除 `src/python/prologue/integrations/platforms/ascend/reference/work_evidence.py:16` 的 `HostReplay` 回放职责并保留同文件 WorkEvidence；非回放调用仍经 `src/python/prologue/integrations/platforms/ascend/reference/checks.py:5–12` 和 `src/python/prologue/verification/core/source.py:432–435`。同步删 `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py:44` 的 `AscendThreadActivity` 及 service-reference 路径、线程文件/导出/分发、`src/probes/ascend/thread_activity.cpp:115` 的 perf 跟踪和 `src/probes/ascend/CMakeLists.txt:11` 源文件。同步删 `sched_switch`、`sched_waking`、`futex` 专属配置、权限和示例标志，修改 README 与设计说明。Stage 4 按 spec 先关闭整条链，Stage 6 收口三柱与其余验证资产。 | 原生小型因果时序测试、SDK 服务范围核验和完整结构/盲测承担其有效验证职责。固定图专用 `work-costs` 调用随该链删除。公开调试经 `cost-points` 与 trace 保留，Stage 5 同步迁物理查价并清理重复整图包装。CPU 上检查旧注册、链接符号、镜像权限和 Python 导入均无遗漏。 |
| 冗余模板命令，Stage 2 | `src/engine/tools/commands.cpp:248`、`src/engine/tools/commands.cpp:254`、`src/engine/tools/commands.cpp:260` 及注册表，`src/engine/core/templates/library.hpp:203` 的 `ObservedBranch` 与帧 alternatives，`src/engine/core/templates/supplement.cpp:261` 的 join 及整文件。实际生产调用在 `src/python/prologue/host/libraries/templates.py:94`，从 `src/python/prologue/host/libraries/increment.py:139` 进入。同步迁移 conditional publish、增量发布及相关证据构建，删除 CMake 源和 `docs/design/development.md:66` 三命令。合法分支改普通守卫入口。 | Stage 2 即以相同闭合导入及当前模板库生产入口处理该更新，闭合权限验收通过才移除命令。Stage 6 再将宿主编排收归声明式 builder，不保留旧 graft 实现。正测增量绑定仍生效，负测旧命令、旧帧字段和未经授权导入。 |
| stdio 与两轨预测，Stage 3 | 清理 `src/engine/tools/serving.cpp:34` 的 `StreamPeer` 回退及 `src/engine/tools/serving.cpp:234` 的作业 stdin、`src/engine/tools/commands.cpp:353` 的批命令、`src/python/prologue/integrations/frameworks/sglang/control/entry.py:29` 的无 socket 模式及批开关。把 `src/python/prologue/host/workflow/prediction.py:21`、`src/python/prologue/host/workflow/prediction.py:290` 两类消费者同时切换。示例删除 `example/coarse_graph/benchmark_speedup.py:17` 导入的旧基准与 `example/coarse_graph/benchmark_stage2.py:11`；测试以作业重用、断连与单次结果等价代替。 | 单次和批量均通过作业协议，CLI 只负责提交和读取结果。stdout 可用于用户输出日志。检查拒绝旧模式，连续两作业复用资产且隔离控制状态。 |
| 历史调度载荷，Stage 3 / 6 | Stage 3 同时删 flow 生产、selection 历史表、calls 子树透传、batches 恢复选项、scheduler 配方与 scheduler probe 的 `replay` 输入及对应快照。同步保留真实当前 operand 可运行的已有功能。依赖历史初始化的本地资格明确报缺口，整段微流继续是可用入口。Stage 6 删除历史采样专用模块及注册，先完成下述初始化与 PD 承接。见 §5.2、§7.2。 | 帧随当前成员而增长，无历史步回放、字段桥接或空结果回退。Stage 3 测试有界工作消息及明确暂未支持，Stage 6 测试直驱效果覆盖。 |
| 配对观测与 SDK 替换，Stage 4 | 同批删 `src/probes/ascend/profiler/dumper.patch`、安装脚本和私有构建、`docker/images/sglang/Dockerfile:21` 调用及队列 mark 消费。清理 `host_calls`、`host_samples`、paired-host 配方和 probe、`src/python/prologue/integrations/platforms/ascend/backend.py:73` 的 alignment 组件及 common 接口。把 host_timing 有效计时迁到 timing，原子切换 HostCostSamples 的 export/local 及 sampling 中 external_work/supports 的活跃调用。独立分类/读回留在 sampling/readback，所有 bindings、models/services/scheduler recipes 的旧导入和 paired 配置同批迁移或删除。 | 使用真实运行时 SDK、按原生提交关联及精确动作身份；测试无 profiler 覆盖、无配对启发式、SDK 无证据时拒绝。 |
| `BatchHostReuse`，Stage 5 | 删除 `src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py:213` 类及派生样本，`src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py:21` 导入和 `src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py:105` 注册；同步改 host 样本归档消费者和适配接口。 | 仅同物理签名、同 phase、同资格域共享对象并保留成员溯源。测试合法共享、跨 phase 拒绝及已证实模型不降级。 |
| `prologue_local_graphs` 与局部来源证据，Stage 6 | `src/engine/tools/local_graphs.cpp:99` 的 actions/expand 两路、构建目标和 target 循环 `src/engine/CMakeLists.txt:68`、原二进制挂载、`src/python/prologue/verification/structure/local_graphs.py:53` 的独立比较和 `src/python/prologue/host/cli/commands/verify.py:133` 的调用面同时切换。移除 `src/python/prologue/verification/core/source.py:330` 的 `LocalTemplateEvidence`，迁移 `src/python/prologue/host/cli/commands/verify.py:125` 及 `example/coarse_graph/matrix.py:161` 的来源资格调用。清除相关 CMake、说明及独立可执行文件引用。 | 保留并联测 Python LocalActionComparison，独立从观察提取动作并比较；纯模板展开是 `run_job(kind=expand_action)`。`verify source --from-session` 迁独立物理读回，`library publish --from-session` 迁建库的录制引用，各保持其证据责任。 |
| 第三运行服务隔离与本机工具，Stage 1 | 删除 `src/python/prologue/host/runtime/docker.py:42` 的 `ModelingCommand`、`src/python/prologue/host/runtime/docker.py:80` 的 `ModelingProcess`，统一更改 CLI 参数、option 数据类、报告、各 call site 和例程中的 `--modeling-image`。迁移 `src/python/prologue/host/acquisition/production.py:53` 的镜像 inspect 和 `src/python/prologue/host/acquisition/production.py:92` 的制品复制、`src/python/prologue/host/workflow/prediction.py:124` 的镜像角色与 `src/python/prologue/host/workflow/prediction.py:150` 的本机分支、`example/coarse_graph/run.py:56` 的默认标志及下游例程。同批删除该 Compose 运行服务与旧配置字段；modeling Dockerfile/构建职责改独立离线工具链，重复采集 setuptools 在 Stage 6 随根 wheel 收口。 | 只保留 sglang 与 control 运行镜像。Release 采用 §3.1 的宿主静态优先 ABI，host 直接启动固定摘要的制品。Ubuntu 共享基座仅适用于两个运行服务。根包携带两份共享声明，`verification` extra 明确 `scipy`、`sympy`。对真实本机二进制做版本/架构/动态符号/可执行 smoke，验证相同 wheel 资源。不留建模容器回退。 |

#### 删除链的基线引用索引

以下按链列出静态检索命中的文件与首个匹配位置。交叉命中按上面的所有权切换，保留真实共同能力。当前阶段只记录证据，后续阶段复跑全量搜索并处理命中。

- **固定图 / 内核**（28 个文件）
  - `README.md:52`、`docs/design/development.md:57`、`docs/design/user_contract.md:18`
  - `docs/design/verification.md:7`、`docs/workflow.md:97`、`example/coarse_graph/matrix.py:195`
  - `src/engine/core/serving/execution/timeline.cpp:95`、`src/engine/core/serving/execution/timeline.hpp:35`、`src/engine/tools/commands.cpp:96`
  - `src/probes/ascend/CMakeLists.txt:11`、`src/probes/ascend/thread_activity.cpp:115`、`src/python/prologue/host/cli/commands/capture.py:19`
  - `src/python/prologue/host/cli/commands/verify.py:1`、`src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py:59`、`src/python/prologue/integrations/frameworks/sglang/observation/entry.py:16`
  - `src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:46`、`src/python/prologue/integrations/frameworks/sglang/observation/observers.py:130`、`src/python/prologue/integrations/frameworks/sglang/observation/plugin.py:49`
  - `src/python/prologue/integrations/frameworks/sglang/observation/window.py:128`、`src/python/prologue/integrations/platforms/ascend/analysis/observation.py:30`、`src/python/prologue/integrations/platforms/ascend/reference/work_evidence.py:16`
  - `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py:44`、`src/python/prologue/verification/fixed/fixed_boundaries.py:1`、`src/python/prologue/verification/fixed/fixed_context.py:73`
  - `src/python/prologue/verification/fixed/fixed_graph.py:21`、`src/python/prologue/verification/fixed/fixed_reference.py:10`、`src/python/prologue/verification/fixed/fixed_services.py:1`
  - `src/python/prologue/verification/fixed/host_queues.py:114`

- **嫁接 / 模板**（12 个文件）
  - `docs/design/development.md:66`、`src/engine/CMakeLists.txt:46`、`src/engine/core/templates/families.cpp:79`
  - `src/engine/core/templates/library.cpp:314`、`src/engine/core/templates/library.hpp:203`、`src/engine/core/templates/local.cpp:29`
  - `src/engine/core/templates/selection.cpp:120`、`src/engine/core/templates/supplement.cpp:42`、`src/engine/core/templates/validation.cpp:107`
  - `src/engine/tools/commands.cpp:248`、`src/python/prologue/host/libraries/templates.py:94`、`src/python/prologue/host/performance/models.py:53`

- **stdio / 批轨 / 基准**（12 个文件）
  - `docs/workflow.md:85`、`example/coarse_graph/benchmark_speedup.py:17`、`example/coarse_graph/benchmark_stage2.py:11`
  - `src/engine/tools/commands.cpp:315`、`src/engine/tools/serving.cpp:32`、`src/engine/tools/serving.hpp:18`
  - `src/python/prologue/host/cli/commands/predict.py:10`、`src/python/prologue/host/workflow/exploration.py:16`、`src/python/prologue/host/workflow/prediction.py:21`
  - `src/python/prologue/host/workflow/targets.py:10`、`src/python/prologue/verification/autonomous/autonomous.py:7`、`src/python/prologue/verification/structure/structure.py:12`

- **控制历史树**（7 个文件）
  - `src/engine/tools/commands.cpp:351`、`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:220`、`src/python/prologue/integrations/frameworks/sglang/control/flow.py:40`
  - `src/python/prologue/integrations/frameworks/sglang/observation/scheduler_samples.py:268`、`src/python/prologue/integrations/frameworks/sglang/shared/batches.py:212`、`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:314`
  - `src/python/prologue/verification/fixed/fixed_graph.py:163`

- **宿主配对 / 私有 profiler**（22 个文件）
  - `docker/images/sglang/Dockerfile:21`、`docs/workflow.md:121`、`src/probes/ascend/profiler/dumper.patch:14`
  - `src/probes/ascend/profiler/install.sh:15`、`src/probes/ascend/runtime_timing.cpp:69`、`src/python/prologue/common/interfaces.py:60`
  - `src/python/prologue/host/acquisition/adapters.py:27`、`src/python/prologue/host/cli/commands/cost.py:85`、`src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py:20`
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/evidence.py:14`、`src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py:13`、`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/models.py:20`
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/paired_host.py:9`、`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:17`、`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/services.py:15`
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py:22`、`src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:113`、`src/python/prologue/integrations/frameworks/sglang/observation/probes/paired_host.py:7`
  - `src/python/prologue/integrations/frameworks/sglang/observation/probes/scheduler.py:46`、`src/python/prologue/integrations/platforms/ascend/backend.py:73`、`src/python/prologue/integrations/platforms/ascend/host/alignment.py:77`
  - `src/python/prologue/verification/fixed/fixed_graph.py:300`

- **拟合复用**（3 个文件）
  - `src/python/prologue/host/cli/commands/cost.py:89`、`src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py:21`、`src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py:213`

- **专用局部程序 / 同源资格**（12 个文件）
  - `README.md:52`、`docs/design/architecture.md:153`、`docs/design/development.md:37`
  - `docs/design/user_contract.md:14`、`docs/design/verification.md:94`、`example/coarse_graph/matrix.py:161`
  - `src/engine/CMakeLists.txt:68`、`src/engine/tools/local_graphs.cpp:99`、`src/python/prologue/host/cli/commands/library.py:30`
  - `src/python/prologue/host/cli/commands/verify.py:15`、`src/python/prologue/verification/core/source.py:330`、`src/python/prologue/verification/structure/local_graphs.py:163`

- **第三镜像及强杀**（27 个文件）
  - `README.md:17`、`docker/compose/inference.yml:65`、`docs/design/development.md:11`
  - `example/coarse_graph/benchmark_speedup.py:50`、`example/coarse_graph/benchmark_stage2.py:45`、`example/coarse_graph/holdout.py:190`
  - `example/coarse_graph/matrix.py:162`、`example/coarse_graph/run.py:56`、`src/python/prologue/host/acquisition/capture.py:111`
  - `src/python/prologue/host/acquisition/costs.py:23`、`src/python/prologue/host/acquisition/fitting.py:14`、`src/python/prologue/host/acquisition/options.py:21`
  - `src/python/prologue/host/acquisition/production.py:53`、`src/python/prologue/host/acquisition/replenishment.py:15`、`src/python/prologue/host/cli/arguments.py:31`
  - `src/python/prologue/host/cli/commands/cost.py:15`、`src/python/prologue/host/cli/commands/library.py:13`、`src/python/prologue/host/cli/commands/verify.py:8`
  - `src/python/prologue/host/runtime/docker.py:42`、`src/python/prologue/host/workflow/exploration.py:56`、`src/python/prologue/host/workflow/options.py:12`
  - `src/python/prologue/host/workflow/prediction.py:124`、`src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py:10`、`src/python/prologue/verification/autonomous/autonomous.py:84`
  - `src/python/prologue/verification/core/envelope.py:6`、`src/python/prologue/verification/fixed/fixed_graph.py:10`、`src/python/prologue/verification/structure/structure.py:10`

#### 额外活跃链与公开入口

- Stage 4 删除 `src/python/prologue/integrations/frameworks/sglang/observation/probes/scheduler.py:46` 的 --local-host-pair 调用、WorkerProbes 校准分支的成对产物与所有读取。所需 host 服务改用 §6.1 独立 timing；用事实与时钟重新资格，不能沿用配对路径的旧缓存。PD 的 --local-prebuilt / --local-prebuilt-host 暂各用原生结构/专用 timing，退出 --local-prebuilt-pair 和相应 host recipe，见 `src/python/prologue/integrations/frameworks/sglang/observation/probes/scheduler.py:70–90`。
- Stage 6 在裁撤同 probe 文件前，将 PD prebuilt 的有效结构和计时执行迁到 Worker `observation/direct_probes.py`（正式构造 receiver），host `acquisition/collectors.py` 发送具名 PD case；分别联测 prebuilt prepare/commit/result，不保留旧 pair。现有 `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:17–26` 与 `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:432` 的 LocalWorkerBinding / initialize_workers 迁到 host collectors 的 worker 初始化能力计划，Worker direct_probes 读取真实已初始化状态。同步切换 target、acquisition/contracts、service recipes 的规则比对、templates 发布与注册消费；验证缺 binding → 原生初始化 → binding 通过再删 scheduler。已删除的 host_samples 不能成为过渡依赖。
- `prologue instantiate` 与 `prologue execute` 是公开离线命令（`docs/design/development.md:67–70`、`src/engine/tools/commands.cpp:349–350`）。前者保留为薄包装调用模板展开，后者保留为薄包装把给定图与 measured timing 交统一执行核心，保留进度诊断/trace；不增加管理 RPC，不按静态调用计数删除。Stage 5 在三个活跃消费者全换 `work-points` 后删除位置型 work-identities，并同步 CMake、CLI 与文档。
- 成本批处理的唯一投影/物理点提取在 Stage 5 由 host/performance/requirements 与 engine work-points 负责；costs、production 和 SGLang readback 同批消费。Stage 6 `library build` 统一其提取/拟合生命周期，replenishment 仅按缺口提交采集计划，cost CLI 保留薄入口，不再分别重复项目/派生流程。旧通用 cost 查询若已由 cost-points 和 trace 满足，清理重复 wrapper。

### 2.3 Stage 6 目标目录

此树为接口和所有权图，具体存留以 §2.1 每行裁决及 §2.2 迁移闭包为准。

```text
src/
  engine/
    core/
      contracts/       类型、编解码、永续发布
      graph/           原始事实、投影、唯一约简、验证
      templates/       入口、编译、绑定、实例化、闭合导入
      serving/         会话、控制、时间线、通信、资源
      performance/     物理特征、有效域、整数服务估计
    adapters/sglang/   框架动作和 worker 适配
    tools/            单一引擎、离线工具、流式输出
  probes/
    ascend/           SDK 数据、无锁记录、正式导出
    pytorch/          可资格化的 Gloo 证据
  shared/
    cost_families.json
    sglang_contract.json
  python/prologue/
    common/           类型、共享常量、存储/帧边界
    host/             CLI、任务所有权、CAS、拟合和库构建
    integrations/     SGLang ABI、控制、采集与平台适配
    verification/     来源、全图结构、盲测与包络预检
    workers/          两种外层运行入口
docker/images/        sglang 与 control 两运行服务；modeling 仅离线工具链
example/coarse_graph/ 公开小流与工作负载转换
docs/design/          静态合约与构建边界
tests/cpp/            CTest 原生契约
tests/python/         独立对拍、文件和协议契约
```

## 第三章：跨语言基础契约、规范化摘要与原子粗图/粗化公理（Stage 1 详细设计契约）

### 3.1 类型、安全边界、受检时间与发布

`Diagnostic{code,pointer,detail}` 为封闭对象。code 为版本化诊断枚举，pointer 为 RFC 6901 指针（根为 `""`），detail 提供定位和原因。基础代码包括 `invalid_schema,invalid_reference,unsupported_version,unsupported_abi,overflow,cycle,io,conflict,template_gap,cost_gap,outside_sample_ranges,incomplete_evidence,cancelled,stalled`。C++ 边界返回 `Result<T> = std::expected<T,Diagnostic>`；Python 和 IPC 保持同字段。余留第三方异常由边界捕获归一，失败对象不能进入领域容器或改变状态。

只在 codec 保留 yyjson 文档、原始数字 token 和借用视图。使用 `YYJSON_READ_NUMBER_AS_RAW` 读取数值并以严格 JSON 语法、i64 或 binary64 类型单独解析，拒绝越界整数、浮点溢出及非零浮点下溢至零。逐对象按解码后键的无符号 UTF-8 序查重，数字 raw flag 无法替代此步。键和字符串拒绝嵌入 NUL（含 `"\u0000"`）、坏 UTF-8、孤 surrogate，同名转义键视为重复。封闭对象拒绝未知字段、尾随垃圾、超限/超深和坏引用。借用切片寿命至 reader 当前文档或流记录释放，禁止跨迭代、异步、缓存与返回；领域对象在提交前拥有所需字节。写入逐记录有界，只发布完整文档。Python 按显式 parse_int/parse_float/object_pairs_hook 和 Unicode 校验执行相同边界。现有双表示和 JSON 读路径见 `src/engine/core/contracts/json_io.cpp:138–156`。

**分阶段编译切换。** Stage 1 `contracts/`、`graph/` 清空 nlohmann，导出 API 使用具名类型、字节或只借用的 codec 视图；配套更新 Python 公共 I/O 与所有受影响的图、布局和 trace 读写适配，同一制品只有一个代际。Stage 2 清空 `templates/` 和其适配器，Stage 3 清空 `serving/` 与 `tools/`（含控制/执行轨迹），Stage 5 清空 `performance/` 和剩余的导入端，从 `src/engine/CMakeLists.txt:1` 删除 `find_package(nlohmann_json)` 及对应 target 链接。迁移前的调用者只在其尚未迁移的 TU 或私有边缘适配文件转换为具名对象，nlohmann 不从净室头文件或公共 target 链接接口传出。每次切换同批更新入口、消费者、制品和向量，禁止维护两个公开 schema。新领域不承载 OpaqueJson，索引用摘要和有类型内容，不用 JSON DOM 比较键。 ScopeInfo 的 work 以 `WorkDeclaration{category,operation,operand_bindings,physical_geometry}` 表示；bindings 为具名资源/状态/operand 绑定向量；CoarseGraph 的 environment 以 `CaptureEnvironment{abi_id,platform,clock_domains,topology,profile}` 封闭描述。框架私有动态值由已登记 profile 解码成命名类型后方可过净室边界。

`Expression` 用受检 i64 加乘取反；floor_div 向下取整、mod 与除数同号，除零及 MIN/-1 返回诊断。投影、粗化和时间线共享受检 i64 纳秒运算，在累加、求差、区间换算/向外取整、释放时刻加服务时长之前检查上/下界，非负时长和单调进度分别校验。溢出返回 `Diagnostic{code:"overflow",pointer,detail}`，不提交部分图或时间状态。复用 `src/engine/core/serving/execution/timeline.cpp:39–41` 的上界检查意图，扩展到负输入和下溢。

执行 trace 使用先声明后引用的 `context_def{id,value}` 和 `context_ref{id}`，有界代际及寿命。Stage 1 同批改写 `src/python/prologue/verification/engine.py:81–89` 的上下文字典读者，拒绝未定义、重定义和失效引用；Stage 3 改传输与串流管理时复用该记录语义。发布以同文件系统暂存完成全写、摘要核验、fsync、原子硬链接或不覆盖式重命名，再 fsync 父目录。相同内容幂等，不同内容冲突。

**可移植摘要和 ELF，Stage 1。** 从 `src/engine/CMakeLists.txt:2` 删除 `find_package(OpenSSL)`，从 `src/engine/CMakeLists.txt:53` 删除 OpenSSL::Crypto。以 `src/engine/core/contracts/` 内自包含 C++23 SHA-256 替换，遵从 RFC 6234 / FIPS 180-4，用 NIST 向量校验空串、abc、多块、增量/分块边界及百万 a。SHA 输出 32 字节，域分离和可读十进制保持。目标优先 `-static`。必要动态 libc 时用 ≤glibc 2.34 sysroot、`-static-libstdc++ -static-libgcc`；证明无 libcrypto，目标主机 openEuler 22.03 aarch64 裸机执行通过。§7.4 界定审计命令和验证环境。

### 3.2 Canonical Digest v2

1. 值按 JSON 类型解析。字符串、对象键采用解码后 Unicode scalar 序列，以 UTF-8 原字节输出。拒绝非法 UTF-8 或孤立 surrogate。只转义引号、反斜杠和 U+0000–U+001F 控制字符，其中五个短转义固定为 `\b`、`\t`、`\n`、`\f`、`\r`，其余控制字符用小写 `\u00xx`。可打印 ASCII 和非 ASCII 均输出原字符，无 Unicode 归一化。按无符号 UTF-8 byte 字典序排列对象键，数组保留顺序，集合由类型层排序与去重。拒绝解码后相同的键，包括字面字符与转义的同键。对象和数组无多余空格，布尔与 null 固定 JSON 拼写。
2. 原生整数 token 以 i64 无损读取，发出无前导零的最短十进制。i64 与 binary64 之间跨字段类型转换仅在值精确可表示时允许。有限 binary64 的正负零输出 `0`。binary64 以其精确二进制值判断是否为落在 `[-2^63,2^63)` 的整数，满足时同样输出 i64，例如 `1.0 → 1`，`-0.0 → 0`，`1e16 → 10000000000000000`。不得比较把 INT64_MAX 先转成 double 的结果。超出 i64 的有限浮点走下项十进制规则（例如 `1e+20 → 1e20`）；整数 token 越界直接拒绝。浮点 parse 使用 binary64 round-to-nearest ties-to-even，拒绝溢出与非零 token 舍入至零。
3. 对其余有限 binary64，取十进制 `C × 10^e`，其中 `C` 无前导或尾随零，符号独立，先最小化 `digits(C)`，再最小化与精确二进制值的绝对距离，等距选末位偶数。两端用 Ryu 或 `std::to_chars(std::chars_format::general)` 与 Python `repr(float)` 产生候选，拆去小数点、符号和指数格式，将零位折入 `e`；规范以数学选取规则为准。也允许 vendored yyjson 的 Schubfach（`third_party/yyjson/yyjson.c:7369`）。精确参照实现从 1 至 17 位扫描有效位数及与舍入区间相交的十进制量级，把区间上下界按对应 10 的幂缩放并向内取整成整数系数范围；首个非空有效位长度内选最近系数并 ties-to-even。借此确认后端候选或替换其不一致输出。不能以简单删除 `e+` 代替这一步。
4. 设 `s=e+digits(C)-1`。当 `-4 ≤ s < 16` 且不发生上项越界整数的歧义时，按十进制点 `digits(C)+e` 展开，按需填零且无无效尾随零。其余值用 `首位[.后续有效位]e[仅负号]十进制指数`，指数无前导零、无正号。保留浮点负号但零统一。这样 `0.00001`、`1e-05`、`1e-5` 都为 `1e-5`。边界 `s=-4` 为 `0.0001`，小于它使用科学计数；大数 `1e20` 必保留 e。不存在 `1.0`、`e+05` 或等价但字节不同的预映像。
5. 跨语言一致性的理由：合法 scalar 的 UTF-8 编码保持 codepoint 的词典次序，数组的稳定顺序由 schema 固定。浮点 round-trip 区间由目标 binary64 及相邻值的精确中点构成，半开/闭端点由尾数奇偶决定；最大有限值使用上溢舍入边界。最短长度、最近系数与 ties-to-even 使候选唯一。候选转写只移动点与指数，不改变该值。整棵树按结构归纳得到同一字节序列。C++ 用 unsigned byte 比较，Python 对标量字符串排序或对 UTF-8 bytes 排序结果相同。基线 `src/python/prologue/common/io.py:30` 的摘要函数与旧浮点/ASCII 转义双端都需迁移。
6. 摘要为 `lower_hex(SHA256(ASCII(domain_prefix) || canonical_utf8(value)))`，严格 64 小写 hex。域前缀含末尾冒号，无额外 NUL。固定 `prologue.template.v2:`、`prologue.template-frame.v2:`、`prologue.interface.v2:`、`prologue.layout.v2:`、`prologue.action.v2:`、`prologue.primitive.v2:`、`prologue.work.v2:`、`prologue.manifest.v2:`、`prologue.release.v2:`、`prologue.build-step.v2:`、`prologue.shared.v2:`。CaptureManifest、StructureManifest、PerformanceManifest 使用 manifest 域且预映像必含 `kind`；ReleaseBundle 的 release_id 单独使用 release 域及 §7.1 的封闭七字段；文件字节及引擎制品采用独立原始文件 SHA-256 语义。读取内容后核验摘要。

#### Stage 1 摘要黄金向量

以下均使用模板域。把同一正文以 work 域重算时摘要须不同。

| JSON 输入 | 规范字节（以 UTF-8 显示） | SHA-256 |
|---|---|---|
| `{"z":-0.0,"A":1.0,"é":"中","𐀀":1e-05}` | `{"A":1,"z":0,"é":"中","𐀀":1e-5}` | `f0b526af1c00c39772157f6238a094331865fadebb85177d27c9194aa7a3d544` |
| `[0.00001,1e-05,0.0001,1e+20,1e16]` | `[1e-5,1e-5,0.0001,1e20,10000000000000000]` | `753ecac44cb2c06ea7b92e14a3e4394fab8053ba2bd9605022b39cb2637c3854` |
| `[5e-324,2.2250738585072014e-308,1.7976931348623157e+308]` | `[5e-324,2.2250738585072014e-308,1.7976931348623157e308]` | `268f54d02162d5563942c4c62ded247eb313b63b6f79483c6671491f3256bf65` |
| `[9007199254740993,9223372036854775807,-9.223372036854776e18,9.223372036854776e18]` | `[9007199254740993,9223372036854775807,-9223372036854775808,9.223372036854776e18]` | `58bef816d79ed717fac1265ab32f5703427612ac3fe7f3975926961689902f93` |
| `{"\u00e9":"\u0001\n\t","a":"\u0041"}` | `{"a":"A","é":"\u0001\n\t"}` | `c2d58958acd3c6242e42eb6d79f7302f09bff069c020a3cfb90bd1f1e80cf362` |

负向向量包括解码后重复键 `{"é":1,"\u00e9":2}`、非法 UTF-8、孤立 `"\ud800"`、整数 token `9223372036854775808`、`1e309`、`1e-999`、NaN 和 Infinity。另用固定种子 binary64 位型、十进制指数边缘和半 ULP 邻点对拍，两端都对规范字符串做语义往返检查。

### 3.3 具名布局、稳定身份与原子图

`ActionId` 是跨运行身份，正文见 §6.1；`LayoutId` 是结构正文摘要；`EventId` 是会话/图本地不透明引用。布局为 `ActionLayout{schema_version,layout_id,actions,state_slots,resources,scopes,events,ports,work,relations,state_accesses}`。actions 行为 `{action_slot,action_id,action_kind}`；事件/作用域/端口/工作逐行明示 `owner_action_slot`，解析到唯一 `(ActionId,ActionKind)`。嵌套动作明示 `parent_scope_slot`，跨动作关系两端各保留本来归属。LayoutId 的预映像包括具名 action_slot/action_kind 与父子关系，排除实际运行的 ActionId 和本地 EventId。

`state_slot` 唯一完整命名是 `{owner_scope,state_domain,slot_name}`，owner_scope 为声明者的具名作用域引用，state_domain 为已声明的 KV/request-slot/tensor 等状态域 token，slot_name 为域内具名项；state_slots 声明类型、显式别名与权限。状态端口 operand、访问记录和别名目标引用完整三元组，接收路径不作按名补全。允许跨 scope 显式导入/导出及声明别名；重复三元组、悬空 scope/domain/slot、访问越权均结构化拒绝。

资源对象含 `{slot,kind,role,serial}`；scope 为 `{slot,parent_scope_slot,owner_action_slot,branch_tag}`；事件为 `{slot,scope_slot,owner_action_slot,resource_slot,lane_order}`，非串行省略 lane_order。端口为 `{name,scope_slot,owner_action_slot,event_slot,direction,use,operand,wait,rendezvous}`；工作为 `{scope_slot,owner_action_slot,resource_slot,kind,start_event_slot,finish_event_slot,physical_work}`；关系为 `{from_slot,to_slot,relation}`；状态访问为 `{state_slot,kind,start_event_slot,finish_event_slot,permission}`。物理声明以具名受检拷贝方向、dtype、元素/字节和几何取代隐式第 5 槽。按具名键确定排序。基线布局编码在 `src/engine/core/graph/graph.cpp:175`，输入读取接缝为 `src/engine/core/serving/execution_inputs.cpp:37`。正例两个 scope 可各自声明同名 KV 槽；删除其中被读的声明保留访问则以 `invalid_reference` 拒绝，另一槽不能代替。

`GraphWork` 仅占一个 lane、一个 `[start,finish]`、一个价格无关物理工作声明，持有一个完整 WorkPoint 的具型描述和受检正 i64 `repeat_count ≥ 1`（默认 1，记独立计价原语的次数）。端到端计时并建模的单一物理原语按其完整 WorkPoint 查价一次。观测区间、溯源、独立证书使用 ProjectionEvidence 旁表。稳定流水线 `NativeObservation → CoarseProjection → GraphCoarsening → CoarseGraph::validate` 先解析唯一具名 span、资源、作用域和端口，再建稠密索引。Kahn 拓扑使用稳定语义键（动作槽、lane 角色、局部位置、事件语义角色），不能消歧的引用拒绝；完全不可区分的节点只要求同构。串行 lane 从工作和显式 Order 建唯一链，非串行 lane 检查可达。禁止用数组次序、数值 EventId 或观测时间戳推因果。

### 3.4 固定保护切点与价格无关的无损约简

**先固定接口。** 在原始已验证 DAG 上建立各 lane 凸区间。P 包括端口、wait、rendezvous、KV/Slot 及其他状态访问端点、可查询信号、不可合并工作边界，及跨作用域或动作的 Submission/Signal/Data/State 端点。以原始作用域、动作槽、lane、物理声明及 P 构造唯一的极大候选段，检查整段内点的所有关联边，以边界语义、可达与原子载荷守恒为必要条件。拟删除的非内部关系或未匹配提交需保留。交叠先定冲突切点，原始事实及证书域固定时增 P 只保留或细化分区，证书对子段封闭，边界之外的替换可交换。拓扑输入置换、ID 重编号不会改变同构结果。

**允许的两条生产规则。**
1. 同 lane、同作用域、同声明的紧邻普通 Host 工作可加，内部封闭、无保护切点且满足下述服务和守恒条件，才以单一原子工作保存端点和可加服务。dequeue 间无载荷 `Order` 保持零成本因果边，保留两侧工作，见 `src/engine/core/graph/projection.cpp:105–119`。独立有价 lane 或有语义副作用的转交不会被折叠成一个工作。
2. 同 lane、完全相同物理 PrimitiveSignature 的多 kernel，只有结构或 ABI 证书证明同一有效释放，或证明流内零延迟连续交接且无新宿主/驱动二次延迟释放，才可闭合，并须满足下述服务和守恒条件。Stage 1 具型声明携带签名的各决定因子，信息不足便逐项保留，Stage 5 价格不进入证明。外层同锚 `first.cuts[lane] == last.cuts[lane]` 只表示共享提交祖先。缺少有效释放证书、异构序列或整段不封闭时保留原子子图和各次提交。Stage 1–6 禁止定价后重写结构。

计价闭合沿用两种形式：端到端计时的单一物理原语只查其完整 WorkPoint 一次；独立计价工作须同 lane、同有效释放、整段内部封闭，且结构阶段证实其完整 WorkPoint 相同，方可闭合。后者以受检加法合计 repeat_count；WorkPoint 不同且无独立于拟合价格的服务和守恒证明，则保留各原子 GraphWork。不同点不能通过合并坐标冒充重复计数。

**证明与向量。** 对任意非负原子服务，原时序递推 `F_i=checked_add(max(F_(i−1),r_i),d_i)`，`F_0=U`。对证书给定的同一有效释放 r，归纳得到 `F_final=checked_add(max(U,r),checked_sum(d_i))`。零延迟闭合交接的后序开始只有前序完成下界，同式成立。只有计价也守恒时，认证段才保持边界函数恒等，误差 **0 ns**。算术正例只用于单元测试。

| 测试向量 | 预期 |
|---|---|
| 同释 `r=(0,0), d=(2,10), U=0`，（仅时序算术） | 两图 12 ns；生产闭合仍须真实 ABI/结构证书和服务和守恒。 |
| 异步 `r=(0,5), d=(2,10)`，即使外层同锚 | 原图 15 ns，天真融合 12 ns；两个 GraphWork 均保留。 |
| F04 `r=(0,20,21), d=(1,1,100)` | 原图 121 ns，天真融合 102 ns；保留三个原子工作。 |
| F05 `c1<c2<c3` 且 `c2 --Submission--> X.start`，X 属别的动作 | c2 在两个相邻区间均为端点而局部检查漏出边；整段内点 c2 出界，保留边和工作。 |
| 同释两种 primitive，及两个 dequeue 之间零载荷 Order | 各自原子声明保留，且 Order 零成本。 |
| `U=INT64_MAX−1,r=(0,0),d=(1,1)` | 第二次加法显式 overflow，拒绝整个推进或无效输出。 |
| 两项同完整 WorkPoint 的 0D 工作各 10 ns，满足上述证书 | 前后均为 20 ns；闭合为 repeat_count=2。 |
| `repeat_count=2`，`estimate(WorkPoint)=INT64_MAX` | 受检乘法返回结构化 `overflow` Diagnostic。 |
| 同 PrimitiveSignature、不同完整 WorkPoint，且缺乏独立于拟合价格的守恒证明 | 保留两个未闭合原子工作。 |


## 第四章：五层参数化模板、`src/shared/` 双真源与无黑魔法框架结构降维（Stage 2 详细设计契约）

### 4.1 五层、InterfaceId 与具名权限证明

| 层 | 内容与边界 |
|---|---|
| Definition | `TemplateDefinition{schema_version,interface_id,parameters,graph,child_slots}`，以模板域寻址。图为具名参数化原子 DAG，包括 §4.3 的 member IR。时长与部署路径在对象外。 |
| Interface | `TemplateInterface{parameters,ports,resource_slots,state_slots,comm_groups,boundary_effects,boundary_aliases,causality}`。抽取与构造器由图生成闭合边界，内容以 interface 域寻址。 |
| Frame | `TemplateFrame{schema_version,definition_id,interface_id,resource_slots,pool_slots,group_slots,child_bindings}`，具名绑定作用域、参数及子调用；frame 域独立寻址。 |
| Entry | `Entry{abi_id,action_kind,branch_tag,interface_id,guard,frame_id}`，附资格证明及独立来源索引。 |
| Library | `TemplateLibrary{schema_version,sglang_contract_digest,objects,entry_index,bindings,import_receipts}`，不可变对象和候选，闭合叶独立导入。 |

InterfaceId 预映像为封闭对象 `{schema_version,parameters,ports,resource_slots,state_slots,comm_groups,boundary_effects,boundary_aliases,causality}`。port 行有 `{name,direction,use,operand_type,relation,timing}`；effect 行有 `{port,state_slot,mode,permission}`，mode 为 read/write，state_slot 使用 §3.3 三元组；alias 行 `{port,state_slot,target_port,target_state_slot}`，具名、类型相容且不得扩大权限。causality 是在闭合模板 DAG 中从全部可见边界端点出发求得的有向可达对 `{from_boundary,to_boundary}` 集合，覆盖 in→out、out→out、in→in、out→in 及间接路径，按 `(from_boundary,to_boundary)` 去重、规范排序后进入摘要。边界以稳定具名身份标识，列表顺序不产生边。所有集合按具名键去重、排序，运行地址/本地 EventId 不入摘要；需要独立获知的请求边界与叶实例可分别重算。现有接口连边与可达生产见 `src/engine/core/templates/interface.cpp:32–61`，闭合叶接口相等校验见 `src/engine/core/templates/validation.cpp:103`。

TemplateSelection 首先按 `(AbiId,ActionKind,BranchTag)` 检索；实际调用的参数与可证状态代入候选 Guard，随后核验候选 InterfaceId 的正文及所需边界与实际调用/父调用具名关系可组合。若调用方事先知道 InterfaceId 则另核对其身份，不把它设成第一次检索的必填字段。接着校验 `RebindingCertificate{source_interface_id,target_interface_id,resource_map,pool_map,comm_group_map,state_permissions}`。资源 kind、串行、方向、角色及别名许可一致；池的几何、代际和状态权限重验；通信组的实际成员、拓扑角色、方向、载荷许可重验。闭合叶所有递归引用完整、无环，映射不扩大接收方权限。定位 `src/engine/core/templates/selection.cpp:250–287`、`src/engine/core/templates/local.cpp:158`。

多个合格候选若在适用域重叠且实例语义不相容才报 `ambiguous_template`；重叠但等价按 definition/frame 摘要顺序选代表、保留来源。无候选形成 §5.5 StructuralGap。发布静态证明失败时标未证实，不将未知等同于已等价。按 §2.2 迁移活跃增量发布并删除 ObservedBranch、graft 和旧三命令。

| 向量 | 预期 |
|---|---|
| A、B 的输入 i、输出 o 及所有 port 声明相同；A 有 i→o 而 B 无路径 | A causality=`[{from_boundary:"i",to_boundary:"o"}]`，B causality=`[]`；摘要应不同，调用要求 i→o 时仅 A 合格。 |
| 叶 A 为 i→a→b，叶 B 为 i→a、i→b，a、b 均为输出 | A 的闭包多出 a→b，InterfaceId 不同；父层加 b→a 时 A 因成环被拒，B 可组合。 |
| `kv` 域的 `{owner_scope:"decode",slot_name:"p"}` 被引用，但声明只在 prefill scope | `invalid_reference`；添加正确 decode 声明并授予读权限后该读可通过。 |
| 导入闭合叶读取 `p`，目标映射为允许读的同型槽 | 通过；把叶变为写或重绑定到无写许可槽则 `unauthorized_rebinding`，原库不变。 |

### 4.2 共享声明的两个文件及原子切换

两份声明各自用 shared 域摘要，采用封闭对象、未知字段拒绝和受检整数枚举。Stage 2 **仅**切换 SGLang 声明与其消费者，根 wheel、两个镜像和 CMake 同批可取同一字节，先于 Stage 3 握手；当前成本目录及其解码器完全维持到 Stage 5。Stage 5 才原子换成本目录、代码生成、双端成本消费者及三个活跃 `work-identities` 调用，见 §7.5。Stage 6 统一根 wheel 编排时沿用已经消费的资源格式。

| 文件 | 声明字段与版本 |
|---|---|
| Stage 5 的 `src/shared/cost_families.json` | `{schema_version:2,axes,families}`。axis 为 `{id,unit,kind,minimum,maximum}`，非负 i64，单位 count/token/row/byte/pair/page/block。family 为 `{id,form,categories,required_axes,optional_axes,coefficient_units,monotone_axes}`，轴引用同源，必选与可选不交，form 为 constant/monotone_curve/affine_nnls/exact_points。运行期轴契约见 §6.2。基线解析 `src/python/prologue/host/performance/registry.py:125–140` 与 `src/engine/core/performance/service_model.cpp:127–133` 在切换前继续消费旧目录。 |
| Stage 2 新增 `src/shared/sglang_contract.json` | `{schema_version:2,framework:"sglang",framework_protocol_version,action_kinds,control_ports,signals,resource_calls,collective_payload_consistency,ipc}`。action 为 `{id,role}`，port 为 `{id,direction,use,payload}`，signal 为 `{id,port_id,gate}`，resource 为 `{op,operation,resource_kind}`，collective 为 `{operation,rule,ports}`。ipc 登记 `{management_opcodes,worker_opcodes}`，管理四码仅是校验清单，与引擎拥有的 §5.1 语义对拍。Worker op 行为 `{op,role,body_tag}`，仅声明框架适用词表。 |

C++ 由 CMake 一次读入同源字节并强类型解码，Python 由 wheel 安装资源定位到同一字节并构造不可变类型。分别校验规范摘要、version、引用、可用操作的 enum/方向、同名冲突和坏单位。核心管理 hello/run_job/cancel_job/shutdown 的 framing、kind、错误及生命周期由引擎拥有，SGLang profile 仅参与 Worker 握手、框架动作/端口/信号与资源词表验证，profile 不能改变核心管理行为。基线资源嵌入/打包接缝为 `src/engine/CMakeLists.txt:7`、`pyproject.toml:35`、`docker/images/sglang/Dockerfile:43–61`，不等到 Stage 6 才补 Stage 3 需要的资源。

首批动作词表包含 `run_batch,launch,output_prepare,output_skip,segment,query,host_read,metadata_collective,signal_record,signal_wait,stream_wait,kv_reservation,gather,embedding,prebuilt_prepare,prebuilt_commit,prebuilt_result` 与具能力证明的真实子动作。端口至少区分 `call.enter,call.return,caller.return` 和具名 data/metadata/state 方向，信号 `completion,transfer.complete,reservation.ready` 绑定 input/completed/pd_ready gate。资源、传输、空 turn 及 reset 的 wire token 见 §5.1。

**集合通信唯一拼写。** uniform 为 `all_reduce,quant_all_reduce,broadcast,all_gather,all_gather_into_tensor,reduce_scatter,reduce_scatter_tensor,reduce`；拆分规则为 `all_to_all,all_to_all_single,all_to_all_v`；专家为 `dispatch,combine`；点对点为 `transfer`。声明 token 不授予运行能力。C++ 和 Python 按 type/table 匹配并检查 dtype、方向、分割、计数、实际参与及 profile 支持。基线 C++ 列表与 Python 列表不同，见 `src/engine/adapters/sglang/templates.cpp:25–29`、`src/python/prologue/integrations/platforms/ascend/host/services.py:104–105`；Stage 4 覆盖报告消费相同拼写。

### 4.3 ABI、Guard 与 map_members

ABI 钉住实际上游 revision、profile 能力、符号/签名及 PyTorch 语义。裁撤 runtime AST/exec、sys.settrace、sys._getframe，基线定位 `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:90`、`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:151`、`src/python/prologue/integrations/frameworks/sglang/control/requests.py:102`。固定 revision 显式注册可核验边界，缺少可定位/可验证高层切点时只允许构建期固定版本的显式回调，或报 unsupported_abi。无运行时源码反射和栈窥探。

PP 每轮传 `{round,slot,pp_loop_size,has_batch}`，slot 为原生 loop 的位置，包括空槽，跨轮递增以实际 pp_loop_size 完成而非 pp_size，也不按收到动作数推进。对标准 PP、PD prefill、PD decode 分别核对固定 revision 的 loop 入口、slot 公布、轮边界和异步深度，基线三个循环见 `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:95`、`third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:223`、`third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:368`；loop_size = pp_size + pp_async_batch_depth 见 `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:541`。用每路径前/中/尾空槽、连续空轮、pp_async_batch_depth>0 标本核验 rank 一致及真值 slot；开启能力前必须全部通过。空槽仍推进 PP 顺序，是否产生原始动作由显式观察协议决定，不能通过漏记让跨次计时 occurrence 位移。

`TemplateDefinition` 的 IR 包含 `map_members{input,member_slot,index_slot,body,results,reductions}`。input 引用有序成员向量（每项至少 request_id、prefix_len、extend_len、页布局绑定）；body 为无递归的类型化子图，具有捕获显式声明、独立 per-member 状态键/拷贝及相邻边；结果按原生下标 gather。可选归约只允许确定可结合的 count、checked sum、min/max 和布尔 all/any，顺序与溢出规则固定，min/max 无值返回显式 optional。K=0 产生空序列，count/sum=0、all=true、any=false，无隐式设备或状态效果；实际可证的空输入宿主效果由 map 外的原语建模。对共享状态有重复写时，仅显式规约或可证的稳定顺序允许。 `prebuilt_*` 从向量展开，不以逐 K 常量守卫复制。测试 K=0/1/2/4、异长及真实 grammar/retraction 分支。

`Guard` 在参数、固定配置、带类型的可证状态和预计算成员归约上求值。静态可判定片段为布尔组合的有限枚举、区间和有界线性整数关系（常量系数，受检算术）；禁止任意代码、动态乘法与递归。ABI 事实只能先映射到有限枚举或有界整数，无法证明互斥/等价则报告未证实及需要的见证。定义的页声明带 page size、完整成员与页表、尾页和实际新增/释放，聚合量不足则拒绝。

`pages.free` 的空/非空采用实证规则：Stage 2 不以 `release_target_empty` 或 `noop/staged` 临时容器状态裂变；只有确定性空/非空对照表明不同真实设备或拷贝原语，才登记代表该物理差异的已证分支。静态 page_reuse 保持按真实资源协议解释，参见 `third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:261` 和 `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:180`。Stage 6 无模型微探针仍覆盖两种池状态与 RadixCache 有限分支，保留原语差异的独立物理证据。

## 第五章：单常驻仿真协议、资源状态位图、同纳秒不动点时间线与轮询裕度（Stage 3 详细设计契约）

### 5.1 四操作管理通道、Worker 形状和黄金向量

管理和 Worker 各用私有 `AF_UNIX/SOCK_STREAM`，目录 0700、验证对端所有权。C++ 引擎监听管理，Broker 监听 Worker，rank 连接属于 Broker；两进程隔离保留。帧为 4 字节大端 u32 长度加 UTF-8 JSON（1 至协商上限，最大 8 MiB），逐次处理 EINTR、短读写、EOF。失去帧同步关闭连接并取消所属作业。合法帧的 schema 错误返回 Diagnostic。协议 v2 通用请求 `{v:2,id,op,body}`，id 为连接内严格递增正 i64；响应 `{v:2,id,ok:true,body}` 或 `{v:2,id,ok:false,error:Diagnostic}`。未知字段、重复 ID、非所有者操作拒绝。

| op | body → 成功 body |
|---|---|
| hello | `{role:"host",nonce,max_frame}` → `{role:"engine",nonce,engine_sha256,max_frame}`。校验核心版本、身份、连接随机量和帧限；管理语义无需 SGLang profile。 |
| run_job | `{job_id,kind,input}`，input 严格按下表区分；终态 `{job_id,status,result}`，status 为 done/gap/cancelled/stalled。done 和可继续诊断的 simulate gap 使用下表的 kind result；cancelled/stalled 使用 `{diagnostic,cleanup_confirmed,partial_outputs}`，其中 simulate 启用轮询裕度时通过可选 `poll_margins?` 携带租约清理前的快照，只列真实 partial 输出。不可生成展开图的缺口用 Diagnostic 错误分支。 |
| cancel_job | `{job_id}` → `{job_id,state}`，state 为 cancelling/already_finished。取消请求同一 job 幂等，run_job id 保持唯一终态。 |
| shutdown | `{}` → `{state:"closed"}`。拒绝新任务、结束当前 job、等待有界 teardown 与持久化收据，再关闭。 |

| run_job.kind | 精确 input | terminal result |
|---|---|---|
| simulate | `{task_path,structure_path,broker_socket,basis,limits,scan_gaps,poll_margins,outputs}`。basis 为 `{mode:"modeled",performance_path}`、`{mode:"measured",measured_input_path}` 或 `{mode:"nominal",performance_path?}`。limits 含 storage_bytes、max_same_ns_events，均按 §5.3/§7.1 校验。outputs 可为空或含 result_path、trace_path、execution_inputs_path、gaps_path，省略即关闭。 | `{now_ns,summary,outputs,gap_count,poll_margins?,gaps?}`，outputs 每项 `{role,path,sha256,bytes,complete}`。nominal 使用固定 1ns 并标明依据，价格缺口可登记，结构缺口停前沿。poll_margins 仅按请求生成；status=gap 且省略 gaps_path 时，gaps 内联完整的带标签 EvidenceGap 列表，不按帧大小截断。 |
| expand_action | `{structure_path,action_path,storage_bytes,result_path?}`。action 是独立来源提取的具名调用；省略 result_path 时只读展开，受帧预算限制，返回内联图。 | `{layout_id,graph}`（内联）或 `{layout_id,output:{path,sha256,bytes,complete}}`（请求文件）。无性能/仿真参数。 |

`--storage-bytes 0` 的只读展开/查询和无持久输出的 simulate 探测能够内联成功，明确禁止写新库、输出、收据文件；请求持久输出时先预留并在写入前报 `allowance_exhausted`。内联 poll_margins 和 gaps 均计入完整响应 UTF-8 JSON 载荷的协商 max_frame 限额；协商上限须容纳最小错误信封，超限以唯一结构化错误 `frame_too_large` 结束，不自动换文件。文件路径由 host resolve 并授权，与 CAS 目录形状无关。trace 与 execution_inputs 以有界记录、O(1) writer 内存直接写目标暂存，按需发布；取消留下带 partial 标识的允许输出。单次 CLI（包括 execute/instantiate 及独立验证展开）复用同样的强类型 runner，必要时通过同四操作提交，禁止 stdio、微步或分页后门。连接可读 cancel/shutdown 时仍运行，断开按取消。每 job 有一个状态所有者，只在协议明确确认 reset 且新 epoch 建立后复用 Broker，持有的只读资产按内容摘要复用。

**Worker envelope。** 共用键为 `{v:2,job_id,world_epoch,turn,kind,body}`。kind 为 `turn`（引擎→Broker）或 `reply`（Broker→引擎）。同 turn 内 coalesce，turn 严增；每个 call 采用 `{call_id,rank,seq,op,args}`，call_id=(world_epoch,rank,seq)，已注册相同 ID 不能重复提交，只有一次终态。terminal reply item 为 `{call_id,ok:true,result:{type,value}}` 或 `{call_id,ok:false,error:Diagnostic}`；unit 的 type 为 unit 且 value 只能是 null，期待 unit 时读错类别直接拒绝。无响应 body 与错误的混合态。

- turn.body 为 `{command,replies}`，command 标签接受 `{op:"advance"}`、`{op:"await_progress"}`、`{op:"hello",abi_id,sglang_contract_digest,rank_roles,plan_nonce}`、`{op:"reset",next_epoch}` 或 `{op:"teardown",reason}`。hello 核对 ABI、框架表摘要、参与者、epoch 和 nonce；其 ack 为 `{op:"hello",ok:true,plan_nonce}`。
- reply.body 为 `{progress,calls,ack?}`。非空 calls 时 progress 为 ready；空 calls 且无 ack 时 progress 为 waiting（尚有活跃原生生产者/待确认而当前无可发）或 quiescent（全部参与者已在已知停驻、结束或引擎可见等待边界）。waiting 不得当成全员停驻推进虚拟时间；引擎用下一 turn 的 await_progress 等 Broker 等待原生 fd 或进程退出，Broker 仅在状态变化或有界截止后回一次；管理仍可接收 cancel。quiescent 可推进到下一个已知事件；再无进展且未结束报 stalled。不能把停驻等同于正常结束。
- reset 成功 ack 形状 `{op:"reset",ok:true,next_epoch}`，仅在旧 epoch 持有者、待发回复、消息和 rank 状态已清空后发；teardown 成功为 `{op:"teardown",ok:true}`。两者要求空 calls、progress=quiescent。失败统一 `{op,ok:false,error:Diagnostic}`，诊断为 `control_reset_failed`、`control_teardown_failed` 或 `control_timeout`，停止复用并隔离、关闭原世界。reset/teardown 与正常退出、轮次切换和断开分别测试。参考 `src/python/prologue/integrations/frameworks/sglang/control/broker.py:231`、`src/python/prologue/integrations/frameworks/sglang/control/broker.py:248`、`src/engine/core/serving/controller/native.cpp:142–149`、`src/engine/core/serving/controller/native.cpp:585`、`src/engine/tools/serving.cpp:73–76`。

**Worker 操作许可。** 每个 op 带 §4.2 表中的 body_tag，args 为封闭 tagged object。core 支持 ready/idle/input/clock/wake/describe/action/action_values/read_result/completed/observed_completion/completion_notice/protocol/stopped，按 profile 声明角色、事件/信号及 port；操作无授权、错方向、未知名称、失效引用即诊断。resource RPC 的 op 为 resource，args 为 `{call,operation,args}`，单操作 call 的 operation 为 unit；多操作用以下枚举。transport.post 与 collective 使用独立 op：

| op | 封闭 payload 及拒绝 |
|---|---|
| resource | `declare_resources{slots,fields,page_reuse}`、`free_slots{}`、`capacity{resource}`（slots/pages/evictable_tokens/protected_tokens）、`state_slots` 的 declare{field,capacity}/available{field}/allocate{field}/bind{field,request,slot}/release{field,slot}、`prefix` 的 match{tokens}/insert{tokens,pages}/lock{node,acquire}/evict{tokens}、`slots{members}`、`allocate{members}`、`bind_prefix{request,node,tokens}`、`release_request{request}`、`release_pages{pages}`。members 为唯一已交付 request 加操作所需 tokens 或 prefix 绑定；拒绝重复/越界、错池、非法权限/枚举、旧代际、未交付 request。 |
| transport.post / transport.wait | post 为 `{channel,sequence,group,peer,tag,direction,operand}`，operand 必含 dtype、shape、bytes 和具名绑定；wait 为 `{ticket}`，ticket 由合法 post 产生。检查 epoch、成员、send/receive 对向、声明通道/顺序、真实 bytes、tag、重复或孤立端点。兼容原 cpu_post/cpu_wait 消费者通过同批角色适配切换。 |
| collective | `{operation,group,sequence,operand,splits?}`；operation 必须来自 §4.2 并为当前 profile 授权，group 成员集合与传输环境必须吻合。按 uniform/split/expert/paired 规则核对 payload，禁止和不相容的第 n 次操作配对；重复提交、缺 rank 或无证支持拒绝。 |

| IPC / 配额黄金向量 | 必须看到的正负结果 |
|---|---|
| 同一 turn 的 `{progress:"waiting",calls:[]}` 与 `{progress:"quiescent",calls:[]}` | 前者保持等待，后者可推进已知事件；空缺 progress 或 ready+空数组拒绝。 |
| `command={op:"reset",next_epoch:4}`（原 epoch 3） | 清空完毕回复 `{op:"reset",ok:true,next_epoch:4}`；无法清空返回 `{op:"reset",ok:false,error:{code:"control_reset_failed",pointer:"/world_epoch",detail:"live pending reply"}}` 并关闭；teardown 等价确认或失败。 |
| unit 成功及同一 call 的错误分支 | `{call_id:[3,0,7],ok:true,result:{type:"unit",value:null}}`；`{call_id:[3,0,7],ok:false,error:{code:"invalid_reference",pointer:"/ticket",detail:"unknown ticket"}}`。result/error 同时出现非法。 |
| 批量资源、传输和集合通信 | 合法同 group 的 send/receive 复核通过；越界 page、重复 call、未声明 peer、all_reduce dtype 不同或 all_to_all_v 分割不闭合拒绝且无部分提交。 |
| `expand_action`、storage_bytes=0、无 result_path | 有限结果内联；相同输入加写出路径则 `allowance_exhausted`，严禁零配额创建文件。 |
| job 运行中被 cancel | 请求确认 cancelling，取消接管后无新业务回复，租约即时注销并清理；最终 cancelled 一次，重复取消 already_finished，下一 epoch 无偷渡事件。 |

### 5.2 控制历史、fork 与跨 rank

| 基线定位 | 原因与切换 |
|---|---|
| `src/python/prologue/integrations/frameworks/sglang/control/flow.py:36`、`src/python/prologue/integrations/frameworks/sglang/control/flow.py:73` | 删除 retain 初始化和每步 work 注入的 preparation 历史。调用只保留当前合格需求和必要参数。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:314`、`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:335` | 删除保留历史步骤、admission 树及生成路径。必要活跃 scheduler 状态仍由原生对象持有。 |
| `src/python/prologue/integrations/frameworks/sglang/shared/calls.py:81`、`src/python/prologue/integrations/frameworks/sglang/shared/batches.py:320` | 删除向子调用递归携带历史及根据 replay 恢复批查询。当前成员通过具名输入表达。 |
| `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:220`、`src/python/prologue/integrations/frameworks/sglang/observation/scheduler_samples.py:284` | 移除历史前置条件和重放消费。Stage 3 保留现行可独立初始化的能力，其他场景明确缺口；Stage 6 直驱取代整个专用路径。 |

每动作补采需求大小由活跃成员及其物理 operand 限定，不随已执行步数 T 增长。原始历史流到外部证据日志。CPU 预加载在设备、原生线程与 Broker 线程前，fork 需要同时证明语言与系统检查可见单线程；不成立用干净子进程进入同一协议或明确拒绝。父子释放无关 FD，虚拟时间仅作用于已声明的框架决策时钟，守护超时用真实单调时钟。PP 共识键为 `(world,epoch,round,slot,pp_loop_size)`，按实际需要 rank 集齐后公布结果。PD 以请求与代际映射预约、搬运、元数据和完成门控，分别校验真实角色/载荷，结束时未配对端点报告缺口或错误。

### 5.3 页状态、时间推进与取消租约

KvPool 用 O(pages) 位图保存 `FreeOrdered/FreeDeferred/Owned/Cached` 和 owner/prefix/generation；缓存借用 refs 限制淘汰。allocate 只从可用有序页转 Owned；复用前在途冲突仍由 RAW/WAR/WAW 依赖保证。cache 需要正确 Owned，pin/unpin 改 refs，evict 仅 refs=0。Prepend 回收前插 FreeOrdered；DeferredSorted 回收后附 FreeDeferred。DeferredSorted 分配先计划页数，需求超过有序前缀但总量足够时，在同事务排序/合并转 FreeDeferred → FreeOrdered 再取用，记录自动 merge；不足或非法输入全批失败。显式 flush 同样归并。锚 `src/engine/core/serving/resources/kv_pool.cpp:62–66`、`src/engine/core/serving/resources/kv_pool.cpp:148–152`。向量：ordered=[4]、deferred=[2,8]、需求 2，先得 [2,4,8] 后分配 [2,4]；需求 4 则不排序提交、不返部分分配。Prepend vs DeferredSorted 同样释放页 3，分别为前插有序、后附待排序；重释放、重复页、越界及错 owner 都拒绝。

每次页/slot/前缀批先全查集合、权限、代际、边界和借用，预留可能失败的资源，再一次提交位图、队列、radix/refs 与 Changes。PrefixIndex 分裂保持页和借用一致；SlotPool 的 Free/Reserved/Bound 带代际。GraphDependencies 以地址域/池/物理页或 slot/偏移区间追踪初始化版本，RAW 依赖最近写，WAR 依赖在途读，WAW 依赖交叠写。逻辑回收不撤销在途依赖。通信以 world/epoch/channel/sequence/operation 配对并保活。

显式 LeaseId=`(event_index,generation,owner_kind,owner_key)`，保留 PendingReturn 的 returned/caller_returned（基线 `src/engine/core/serving/session.cpp:29`、`src/engine/core/serving/session.cpp:82–89`）、未消费 observation 及 producer（`src/engine/core/serving/controller/native.cpp:543–552`、`src/engine/core/serving/controller/native.cpp:627`）、未配对通信、stream 前沿和在途状态。完成、写出或消费转换所有权后才释放；event 无队列引用且无 lease 才回收。取消在下一可中断提交边界停止生产，立刻从活动注册表撤销全部 job lease、readiness 登记及代际，待治理的进程句柄仍由 host 隔离回收，不能继续持有逻辑 event。拒绝 stale generation。tails_ 不承担保活。

同纳秒固定点：收集最早 t 的内部完成、输入到达和已登记期限；按 `(stage,kind,epoch,actor,action_id,lane_order,event_slot)` 稳定处理就绪及内部通知，反复排空零延迟后继。直到达到固定点，才发布该微步允许的外部回复。回复生成的同 t 新动作开启一个新微步，仍先清空再发布。用同 t 全部微步共享的 `max_same_ns_events` 正整数限额（配置由引擎校验，默认 1,000,000）计每次新事件注册、通知提交和微步推进，重复状态无进展或超过限额返回 stalled，包含 t、已消费预算和未决前沿。禁止以不断分配新 ID 绕过检测。t 改变才重置计数。时间/差值/预算计数依 §3.1 受检，溢出先拒。测试乱序插入、A/B 同纳秒、零延迟环不断产新 ID、pending/observation/通信保活与终止租约全清。

### 5.4 有符号轮询退出距离

`margin_ns=checked_sub(poll_ns,ready_ns)`，覆盖 input、completed、pd_ready 非阻塞 gate。就绪的判据为 margin≥0，正值已就绪、负值错过、零只在同微步固定点已提交时可见；后续微步新建的事件不能回溯入候选。all gate 取必需成员最晚时刻，any gate 取最早。已知就绪时只记录一次；miss 只选择该轮的最近候选，有多个候选时按已登记最早就绪下界和稳定 readiness_id 选择。若无可比较下界，以协议语义明确的下一个候选登记；无此候选则记无候选，不假报未来距离。时刻未知仅在真实候选生命周期回调补记，单候选只保留离就绪最近的已知未决轮询（单调时钟下最新 poll，平局按 ActionId），不额外推动仿真。

含 cancelled/stalled 的结果载体 `simulate.result.poll_margins={by_gate:[{gate,ready_min_nonnegative,miss_max_negative,poll_count,exact_ties,terminal_pending_count}]}`；极值为 null 或 `{poll_action_id,readiness_id,gate,poll_ns,ready_ns,margin_ns,pending_count}`。pending_count 是该 poll 时实际已登记未就绪候选个数；terminal_pending_count 是作业终止/取消前该 gate 上仍缺精确 ready_ns 的不同 retained 诊断候选数（清租约前取快照，清理后源容器为空）。两者不可互换，已解析或覆盖显式计数，详细路径可记 no_candidate。不开启时不分配诊断状态、不读额外时钟、不扫队列。开启复用既有时间与 gate；溢出返回结构化错误，禁止截断。向量一轮 3 未就绪候选，只登记单个最近候选，实际 ready=9,poll=8 得 miss=-1 且该记录 pending_count=3；此登记若在终止前仍未解析且仅一个登记，terminal_pending_count=1；同纳秒已可见 ready=poll=9 得 0。

终态向量：storage_bytes=0、outputs={}、poll_margins=true，取消时一个 retained 候选 → 仅一条作业终态，`poll_margins.by_gate[0].terminal_pending_count=1`、`cleanup_confirmed=true`、写盘 0 字节。
零配额结构缺口且省略 gaps_path → gap 终态内联完整带标签 EvidenceGap 于 gaps、写盘 0 字节；任一内联载荷令响应超过 max_frame → 唯一结构化 `frame_too_large` 错误。

### 5.5 结构与价格缺口的带标签交接

`EvidenceGap = StructuralGap | CostGap`，共同字段为 `{kind,action_id,reason}`。reason 为稳定枚举诊断；接收按 kind 的封闭 schema 校验。StructuralGap 由 `src/engine/core/templates/selection.cpp:264–287` 的模板未命中路径生成，body 为 `{abi_id,action_kind,branch_tag_hint,role,topology,member_lengths_vector,page_table_geometry,mask_kind,state_summary}`。branch_tag 的具体值无法判定时 branch_tag_hint 可为 null；mask_kind 仅无 mask 时 null；几何/state 不适用用空具名集合，适用但缺失则拒绝资格。StructuralGap 没有 WorkKey/PrimitiveSignature 字段。

CostGap 于 Stage 5 窄定价切换时启用，由已实例化工作的 `src/engine/core/serving/service_times.cpp:42–50` 生成，body 为 `{work_key,primitive_signature,dynamic_axes_point,bounded_member_operand_vectors}`，完整签名和轴点必需，reason 为 unmodeled/outside_sample_ranges，合法无成员原语可用空数组；缺物理量走 `missing_feature` 诊断，不伪作坐标零。向量含本次 request、prefix_len/extend_len、页长、块/碎片几何和 mask 之具名表示。两类均携带当前 operand 向量，按 ABI 最大批、页引用与帧限验证，超限拒绝或提交分开的合法 case，禁止截断及附带历史。一对 prefix (4,4)/(1,7) 合计同为 8，仍按成员与页布局区分 case；页号/碎片不同也不能折叠。完整预测在最早缺口前停止，nominal 只在图可实例化时继续并独立登记价缺；惰性扫描按当前输入及缺口 ID 有界去重，报告访问依据、截断和前沿。

## 第六章：无锁探针、分段仿射时钟区间、三模式隔离与纯物理签名性能建模（Stage 4 & Stage 5 详细设计契约）

### 6.1 Stage 4 原生记录、校准与三模式

**探针记录。** `dlsym` 在解析器调用和 string_view 构造前验证 name，拒绝空 name 且保持确定的失败语义，合法默认 handle 继续交给原生解析器。实际风险位置 `src/probes/ascend/native_calls.cpp:391` 与运行日志写 `src/probes/ascend/native_calls.cpp:102`。以每线程预留的有界块 ring/slab 和单 drain writer 取代全局 `samples_mutex`（`src/probes/ascend/runtime_timing.cpp:38`）。活跃 producer 仅写 TLS，完成块以 release/acquire 发布，冷路径登记线程和窗口，退出完成合法移交，fork 后重建记录器。块满不阻塞目标服务，记 `lost_records`、缺失序号区间与窗口失格。writer 串行拼接完整 frame，短写续写、EINTR 重试，I/O 硬错停止该证据流并标 incomplete，保留目标函数的状态、返回语义和 errno。关闭顺序为停发、producer 交还、writer 排空、footer/索引、持久化。重复 close 幂等。

自有记录采用固定 endian，头含 magic、schema_version、window_id、clock_domain、pid，记录头含 tag、flags、payload_len、tid、seq、epoch；call/submit/end 以显式 token 与行为身份配对，记录计数、payload 尺寸、完成、字节及丢失。SDK 正式导出以官方支持的带 schema 记录读入；CANN 二进制切片必须验证 magic、版本、记录头与长度、末尾 bounds、对齐和连续性。拒绝裸取模跳前缀。基线取模风险见 `src/python/prologue/integrations/platforms/ascend/trace_store.py:227`。删除私有 profiler 及全核采样闭包见 §2.2。宿主服务量为线程 `CLOCK_THREAD_CPUTIME_ID` 区间差，扣掉该时钟中由显式同步等待/阻塞拷贝所有者占用的 CPU 子区间的并集；睡眠未入 CPU 时长，不按 wall time 重扣。拷贝服务另以实际字节和 stream/host 责任登记。CPU 合成夹具验证退出排空、短写、硬错误、丢包、同步扣费重叠、空符号和 SDK 截断。

**分段仿射与认证外界。** `segments`、样本和查询均以完整 `(clock_domain,epoch)` 为键；域含实际主机/设备和所参照的 RAW 时钟身份。周期、起始、排空与结束记录 `{clock_domain,epoch,counter,raw_lo_ns,raw_hi_ns}`，检查单调、括区宽度、最大采样间隔、合法 wrap 和频率世代。跨节点裸 RAW 不能相减。段内使用有理权重 `a=(x−x_i)/(x_j−x_i)`，实测端点 t_i,t_j 不是固定点估计；可行仿射参数多面体包含每个 bracket、共享端点、独立认证的最小/最大速率及偏差界。定义 `segments:[{clock_domain,epoch,left_counter,right_counter,slope_min,slope_max,interior_error_ns,assumption}]`，有理数为 `{num,den>0}`，assumption 为 affine_with_error/rate_bounded；queries 为 `{kind,clock_domain,epoch,start_counter,end_counter,lo_ns,hi_ns}`。

按实际查询目标（时刻或两时刻之差）在整个可行域上分别计算精确有理极小和极大，或由独立可验的两个对偶证书界住极值，再向外取整并按声明精度接受。证书含输入摘要、目标函数、可行见证与 exact_min/exact_max 或两侧可回代的对偶乘子。独立 SymPy 复核有理可行性、符号、目标和外界（`src/python/prologue/verification/core/source_clock.py:189–203`、`src/python/prologue/verification/core/source_clock.py:418–448`）。一个 primal 可行点或中点不能认证区间。持续时间先组合共享端点权重再求界；同域已确立起止顺序才能把下界限制为零，必须 `duration_hi >= duration_lo >= 0`，点/时长查询不同。短时长只有在真实差分漂移率独立证实后才可收窄，普通端点拟合的误差不得自动解释为共模。越窗、无可行解、无外界证明或记录丢失拒绝，不外推。线程 CPU 必须同 tid、同进程同 epoch 的 `CLOCK_THREAD_CPUTIME_ID` 差分，排除有独立区间的同步等待/拷贝且不重复扣减。驱动提交及完成观测仅认证所覆盖层级，不能补称未观测硬件尾部。

| 时钟向量 | 认证结果 |
|---|---|
| (hostA,7) 与 (deviceB,7) 都有 counter=[0,2]，端点分别固定 [0,2] 与 [0,4] ns | counter=1 分别为 [1,1] 与 [2,2]，跨域读拒绝。 |
| 可行点时刻域 [0,100]，primal 见证 50，声称 [40,60] | 外界检查失败，极小 0 与极大 100 都不能省略。 |
| 超窗或不可认证差分斜率 | 拒绝超窗；同域可保守认证的时长仍报外界，不发明紧区间。 |

**专化、通信与模式。** 每 ABI 登记 Triton、ACLNN、ATB、HCCL 的 `{backend,operation,signature,provenance,before,after,evidence_refs}`，provenance 为 observed/inferred/unavailable。公开编译或缓存事件才 observed；workspace 与动态载入可作推断；缺观测报告 unavailable。覆盖章节使用 §4.2 同一 token：`all_reduce,quant_all_reduce,broadcast,all_gather,all_gather_into_tensor,reduce_scatter,reduce_scatter_tensor,reduce,all_to_all,all_to_all_single,all_to_all_v,dispatch,combine,transfer`。以可核验 native API/profile 验证开始/完成、group/rank、方向、dtype、实际 bytes；映射到 P2P 时统一称 transfer，未证硬件路径显式拒绝。基线专化见 `src/python/prologue/integrations/platforms/ascend/runtime/profiling.py:126`。

| 模式 | 采集与隔离 |
|---|---|
| structure | 可用原生 SDK、Flow/Tensor 及必要 probe，输出事实、ActionId/布局、状态、提交和时钟。仅具有真实因果权限的动作进入结构。 |
| timing | 无重型 profiler，输出纯原语计时或有独立归属见证的跨记录计时。下表定义来源和入库门。Stage 4 终止 `src/python/prologue/integrations/frameworks/sglang/observation/probes/batch_timing.py:75–81` 借用 latency-only 的路径，统一走专用 timing 启动器。 |
| latency-only | 仅 verify autonomous 的真值采集，启动前验证 §7.3 已持久化 PredictionSeal；强制 `LD_PRELOAD=""`、零 Flow/Tensor/采集插件。只保留请求入口、首尾 token 的最少端点时间。窗口前/后以外部、独立已资格的缓存/特化计数和进程/配置身份核验；缺清洁证据为 unverified_specialization 或 disqualified。禁止流入训练或作为内部调度轨迹。 |

| timing 样本类别 | 时钟、物理身份与合格门 |
|---|---|
| 自包含 device kernel、直驱算子/collective/transfer | 使用有实际完成凭据的原生设备时钟或双方传输时钟，匹配确切 lane、成员和带界校准；CPU Gloo 用本域且可证明的开始/完成时钟。驱动提交计时只认证驱动服务。完整 `(WorkKey,PrimitiveSignature,dynamic_axes_geometry,calibrated_duration_interval,timing_attempt_id)` 直接进入 Stage 5 提取与拟合；无 ActionId/LayoutId join。Stage 4 保留同一计时的原始适配器签名因子与几何，Stage 5 切换时从自带物理证据导出 WorkKey，无需先发布 v2 成本目录。 |
| 自包含无模型 allocator 或独立宿主原语 | 同线程 CPU 差，明确同步等待/拷贝区间，非引擎开销排除；真实操作、页/slot 效果、operand 与独立读回足以限定物理签名时直接入库。若为设备原语则采用其完成时钟。 |
| 需要结构归属的复合宿主微流/跨流记录 | 同线程 CPU 服务或可校准的实际跨流完成区间，先证可加物理范围；以 ActionId + signature + operand_geometry 精确匹配独立见证。layout_id 仅在能独立取得且对归属必要时附检。优先确定性开环/固定批，用关闭环路差异的同输入捕获，不按 action_seq 或启发式树配对。任何签名、几何、身份错位、缺见证或丢失为空成员标记都硬拒绝。 |

ActionId 的预映像为 `(namespace,profile_site,role,member_progress_vector,parent_slot,occurrence)`。member 含有序逻辑请求、prefix、extend 与进度；parent_slot 是实际轮次和语义槽；occurrence 在同父槽同站点按明示原生语义出现推进，必须用空成员标记对账。样本另有 timing_attempt_id、primitive_slot、replicate，实际布局和成员入证据。 `src/python/prologue/integrations/frameworks/sglang/observation/host_timing.py:79–107` 的现有位置/区间不足以独立证明全图布局。正例固定批 [R1,R2] 两记录具有相同父槽、出现号、签名和页/operand，复合工作可归属；省略同槽一个空成员动作引起后续 occurrence 偏移，即便后续几何偶合也判失格。Stage 4 删除异常终止模型及私有对象拼装，依公开构造／正常返回，Stage 6 只收可独立读回的 Worker 执行端。

### 6.2 唯一物理签名、坐标与批级因果几何

`PrimitiveSignature=(category,operation,implementation,dtype,layout,engine,static_geometry)`；`WorkKey=(hardware_domain,phase,topology_role,declared_axes)`。以 primitive_digest、work_digest 二元定价，WorkPoint 由签名、WorkKey、具名整数特征和值域输入组成。模型、scope/cut 名称、模板 ID 与录制位置仅作溯源。静态几何限确实改变物理工作者。通信 topology_role 必含实际 group_size、角色、传输协议和 interconnect_tier（`intra_node_hccl/inter_node_roce/cpu_gloo`）；不同层级/并行场景无同证默认。不同签名不因图切口相同而合池；复合宿主必须是独立可测、物理作用范围明确的原语，不能把未认证异质 kernel 区间封为一个定价项。

**唯一轴来源。** 已资格的 versioned primitive/operand schema 按 (物理签名,硬件域,phase,拓扑角色) 唯一选择物理轴集合，在读取运行时值和选拟合族之前固化。以共享 cost_families 的 ASCII axis id 顺序排列为 WorkKey.declared_axes；Hash 预映像含每个轴 ID，量纲和 range 由目录验证。相同物理声明和值域独立于选择的模型、记录和模板，轴规则重叠不等价直接报 invalid_schema；条件轴只能由更具体的物理签名/运行模式决定，不能由缺值或拟合结果决定。exact feature points 以该顺序提供完整 i64 坐标。旧 template/interval 定价参考 `src/engine/core/performance/work_costs.cpp:88`。

受检 i64 先提取并求和、乘积、边界和物理谓词，非负轴缺失与真实 0 严格区分。乘除可先约分或安全使用可证明范围的中间表达，最终坐标必须在 i64；溢出拒绝。价格查表/确切点匹配均在转换前，`2^53` 与 `2^53+1` 是不同坐标。只有通过所有 bound/predicate 且评估所需坐标和差值可精确转 binary64 才运行浮点模型，否则保留可证的 exact_points 或报界外。

| 类别 | 物理算式与鉴别 |
|---|---|
| Causal attention | 对实际 B 个成员，`q_i=extend_len, c_i=prefix_len, k_i=q_i+c_i`。累计 `Q=Σ_i q_i, K=Σ_i k_i, P=Σ_i[q_i c_i + q_i(q_i+1)/2]`。先按成员受检 `q_i,c_i≥0`，保留 page/block、mask、tile 几何。聚合必须有 `Q≤K` 与 `P≥Q`；仅 B=1 才可用 `2P≥Q(Q+1)`。16 个 `q_i=1,c_i=0` 得 Q=P=16、B=16，接受且 `2P=32<272`。基线逐成员累积见 `src/engine/core/performance/work_features.cpp:96–116`。 |
| MoE/集合通信 | 对发送/接收分别算 off_rank_rows=Σ(peer≠rank)rows 与 max_peer_rows；无对端则两者为 0，本 rank 不计网络、片内复制另记。真实可用对端数 B_n 下约束 max≤sum≤B_n·max，保留物理链路与角色；计算侧另取本地专家行和填充。 |
| Async transfer | 显式 bytes、方向和引擎，含有传输证据的异步 DMA／PD KV；0 合法，未知 missing_feature。 |
| Host/其他 | 只用具因果证据的页、行数、调用数和字节。池容量仅在已证明直接构成实际扫描量时作为对应物理坐标，等待不是额外服务。 |

### 6.3 回归资格、跨语言求值与包络

采集尝试保留 `timing_attempt_id`、原始样本摘要及实际成员。外折按独立尝试与共享原始计时证据的等价组切分，复用只读结构的不同尝试仍独立。先对方案中对等样本组建立留出方案，再选择最小可资格化模型。每折验证点需在该折支持域内，标明有效/无可比折。多轴带截距线性模型 d 个自由轴，每个训练折至少 d+1 个不同支撑点，总 n≥d+2；拟合期归一化轴并用 QR/SVD 验证带截距设计矩阵满秩和 condition number 小于预声明限，对每折重算。秩和物理不等式分别必要，两点 (0,0)、(10,10) 即使重复测量也秩缺，禁止宣称覆盖二维轴矩形。

候选为真正 0D constant、一维非负单调分段、非负多元 affine、exact_points。截距、次要斜率、坐标均可合法为 0。求解保持物理非负、局部分段非降，采用独立留出误差，按预先声明的容差 `|y−y_hat|/max(|y|,noise_floor_ns)` 及明确的绝对误差条款准入，报有符号偏差和重复测定区间。避免用对称零偏差设硬否决。优先在通过资格的族中选择自由度最少且达到物理误差目标的模型；泛化不足发布实际支持点与其误差，能力缺口不触发无限自动补采。不同 phase 不混池，保留每样本、每成员与折的独立溯源，同签名模型共享需资格一致且不覆盖已证实模型。基线的已声明轴区间与绝对误差逻辑见 `src/python/prologue/host/performance/models.py:38`、`src/python/prologue/host/performance/models.py:88`；旧窗口零偏差门禁属于禁止重引入的历史。

服务和：先将单个完整 WorkPoint 的 estimate 求为整数纳秒，再对独立计价的同点原子闭合执行 `checked_mul(repeat_count, estimate(WorkPoint))`，有符号 i64 溢出返回结构化 `overflow` Diagnostic。两项 10 ns 的 0D 工作得 20 ns；同点 affine `b+a*x` 的两项保留两个截距，代数和为 `2b+2a*x`，整数运算遵循逐项舍入后的求和语义。端到端计时的单个原语只查价一次。

模型字段 `{primitive_digest,work_digest,family,used_axes,coefficients,knots,points,bounds,domain_predicates,provenance}`，按 family 拒绝互斥字段。affine 的 coefficients 为 `{intercept_ns,rates:[{axis,value,unit}]}`，rates 与 used_axes 一对一、无重复、与 declared_axes 相对顺序一致并匹配单位。使用 `src/engine/CMakeLists.txt:52` 的 `-ffp-contract=off`，禁 fast-math，binary64 ties-to-even 固定顺序，先 i64 域查验再转换每个参与浮点求值的整数。affine 从 b 开始逐项 `t=RN(a_i*binary64(x_i)); y=RN(y+t)`。分段含端点，命中 knot 返回其值，否则 `f=RN(binary64(x−x0)/binary64(x1−x0)); y=RN(y0+RN(RN(y1−y0)*f))`，先精确检查整数差。constant/point 取已验证项，再一次 ties-to-even 输出非负 i64 ns，转换前检查溢出。两端对拍 `2.5 → 2ns`、`3.5 → 4ns`、`b=1,a=[0.5,0.25],x=[3,10] → 5ns`、knots (0,2),(2,5) 在 x=1 为 4ns，并测缺轴、非有限、顺序、非精确整数与 FMA 分叉。

**有效域门。** `WorkKey.declared_axes` 恰好等于 features 和 bounds 的命名轴集，used_axes 只是其子集。仅真正零轴常量可有 `bounds:{}`；动态轴必须全有明示闭区间。孤点或秩缺平底以精确联合点或有证的一维 [v,v] 持有。domain_predicates 为封闭标签联合：`causal_attention`（Q,K,P,B 的通用必要条件及单成员规则）、`off_rank_rows`（sum,max,peer_count 关系）、`integer_halfspace`（具名轴的整数系数与 rhs，不等式 `Σa_ix_i≤rhs`），必要新标签须同批升级双端，不执行任意表达式。原点和轴界检查在 i64，超界或不证不放行。只承认受检且声明范围内的半空间系数与运算；不能证明表示/累加范围时用 exact_points。

多轴在 Python 拟合期除满秩/独立折及物理合法约束外，必须有独立联合支撑资格。可用已认证子域（具名物理不等式与观测界）或低维凸包的经验证整数半空间，发布实际有效子域，运行期只求具名谓词，无通用凸包求解。拟合期验证保留的半空间等价于所宣称的低维区域、域中合理持出点及训练/物理相容性。联合证据不足发布 exact_points。合法而越界一律 outside_sample_ranges。相容新证据保留旧支持点，冲突发布新可追溯版本。

| 联合域与大整数向量 | 预期 |
|---|---|
| 已资格的二维点 (0,0),(10,0),(0,10)，物理及独立持出支持，半空间 x≥0,y≥0,x+y≤10 | (3,4) 接受；盒角 (10,10) 以及三角外 (8,7) 拒绝。缺此资格时仅三个精确观测点。 |
| (0,0),(10,10) 的二维候选 | 秩缺，禁止按盒及虚构轴独立回归；只保留可证点/域。 |
| 同一 WorkKey 的 exact_points 含 9007199254740992 与 9007199254740993 | i64 先匹配，二点能有不同 ns。仅首点包络拒绝后点；不得提前转 double。 |

## 第七章：四级清单声明式双库、零重放直驱采集、三柱验证与 `<5s` 自检体系（Stage 6 详细设计契约与 Stage 1–6 接口交接矩阵）

### 7.1 四级不可变清单、同卷 CAS 与三层工具链

构建计划单独声明目标、输入、归一化选项与预算。首次导入允许宿主显式解析路径，发布对象只引用不可变内容。采集、结构及性能清单使用 manifest v2 域和封闭 kind，ReleaseBundle 使用独立 release v2 域。对象引用为 `{role,sha256,bytes,media_type}`，集合按角色和摘要排序并查重，ABI 域及两个共享声明指纹明确。训练入口只接受已经资格化的 structure/timing 用途原始输入。

| 清单 | 不可变内容与准入 |
|---|---|
| CaptureManifest | `{schema_version,kind,plan_digest,attempt_id,mode,purpose,abi_revision,shared,producer,world,clock_domains,objects,qualification,usage,source_receipt?,seal_id?}`。pre-release verify source 从原始对象与采集计划产出收据，其预映像不含所在 CaptureManifest 的最终 ID，允许在资格化 capture 中附接。seal_id 在且仅在 latency-only 真值采集必需。 |
| StructureManifest | `{schema_version,kind,capture_ids,abi_revision,input_contract,sglang_contract_digest,engine_binary_digest,definitions,interfaces,frames,entries,bindings,imports}`；均引用不可变结构捕获，验证具名边界、闭合叶和适用域。 |
| PerformanceManifest | `{schema_version,kind,capture_ids,abi_revision,work_contract,sglang_contract_digest,cost_families_digest,engine_binary_digest,models,envelopes,sample_provenance,fold_report,qualification_receipts}`；保留独立的计时资格，不含 latency-only capture。 |
| ReleaseBundle | 外层 `{release_id,preimage}`。`release_id=lower_hex(SHA256(ASCII("prologue.release.v2:") || canonical_utf8(preimage)))`；preimage 封闭为 `{capture_ids,structure_id,performance_id,abi_revision,sglang_contract_digest,cost_families_digest,engine_binary_digest}`。capture_ids 是两个库所引用的实际前置 CaptureManifest.id 的完整有序去重集，两库及其可交能力域由所引用清单确定。任何事后产物不能进入预映像。 |

ReleaseBundle 双端黄金夹具的完整规范 UTF-8 摘要输入为 `prologue.release.v2:{"abi_revision":"r2-fixture","capture_ids":["1111111111111111111111111111111111111111111111111111111111111111","2222222222222222222222222222222222222222222222222222222222222222"],"cost_families_digest":"6666666666666666666666666666666666666666666666666666666666666666","engine_binary_digest":"7777777777777777777777777777777777777777777777777777777777777777","performance_id":"4444444444444444444444444444444444444444444444444444444444444444","sglang_contract_digest":"5555555555555555555555555555555555555555555555555555555555555555","structure_id":"3333333333333333333333333333333333333333333333333333333333333333"}`，SHA-256 为 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`。
负向向量：同一七字段对象以 `prologue.manifest.v2:` 散列所得 release_id 拒绝；额外字段（如 `kind`）拒绝；同包事后收据回指 release_id 形成回边时拒绝。

正向构造：raw → 独立 source receipt → Capture C1（结构）、C2（计时）→ S(capture_ids=[C1])、P(capture_ids=[C2]) → R(preimage.capture_ids=sort([C1,C2]),structure_id=S,performance_id=P,环境指纹) → 预测与 PredictionSeal(R) → 绑定 seal 的真值捕获 → VerificationReceipt(R,可选 seal)。源码与性能库可并行构建。其他基于 R 的 structure/autonomous/envelope 收据也在包外单向引用 R。反例：把需读取 R 的同包事后收据放回 release preimage 或上游闭包，封闭字段/拓扑校验拒绝，报 `invalid_reference` 或 `cycle`，无发布副作用。pre-release source 对 raw 的独立凭证没有此回边。基线 store 的发布与 seal 摘要分置见 `src/python/prologue/host/libraries/store.py:66–84`、`src/python/prologue/verification/autonomous/seal.py:17–25`。

`library build --manifest <plan> --output <release>` 是首次和增量共用的幂等控制器。结构 DAG interpret→project→compile，性能 DAG readback（只在需见证时 join）→qualify→fit。每步 build-step 域缓存键含 `{step,step_version,input_digests,abi_revision,shared,engine_binary_digest,options,implementation_digest}`，命中后核验资产摘要。host 解析并授权文件句柄，C++ 不解释 CAS 目录。

CAS 临时文件必须在目标 `<store_root>/.staging/`，与对象和待发布引用同一文件系统；检查设备 ID，禁止跨卷 copy-fallback 或跨设备 link。完整写、校验、fsync 文件 → 原子不覆盖硬链接/重命名 → fsync 父目录，最后发布顶层引用。相同摘要重试幂等；冲突与中断保留上一完整版本。活跃作业在入场锁内 pin 输入/新对象引用根，发布或取消结算后解除。并发 GC 以活动 pin 和已发布根联合决定可达，暂存清理不抢活跃根。

配额账本按唯一新留存对象、作业预留、应落盘输出/收据计数，重复内容只结算首次发布；只读固定制品与现有 CAS 引用不重复计费。 `AllowanceExhausted{limit,used,requested,owner}` 在写前拒绝，零配额读用 §5.1 内联响应。移除 `src/python/prologue/host/workflow/exploration.py:94`、`src/python/prologue/host/acquisition/production.py:92` 的二进制物理复制。

仍活跃的容器超时统一 `--kill-after=5s --signal=TERM`，验证 `src/python/prologue/host/workflow/prediction.py:139`、`src/python/prologue/host/acquisition/capture.py:111`、`src/python/prologue/host/runtime/docker.py:75`、`src/python/prologue/host/acquisition/production.py:144` 的四处旧 KILL 链，删除与建模一起废止的近端执行器。父进程单调 deadline 必须晚于容器软超时 + 5s + 预留的刷盘/等待缓冲，因此严格覆盖完整宽限；`limits.py` 侧不得更早硬杀。参见 `src/python/prologue/host/runtime/limits.py:88–111`、`src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:501–512`。signal handler 仅标取消，在提交边界收尾，按允许的配额写 partial/cancelled 收据。锁下记录 job UUID、role、nonce、制品摘要与预留，恢复仅回收同所有者孤儿。TERM 未正常退出方升级 KILL。

| 边界 | 目标合约 |
|---|---|
| 两个可部署运行服务 | `prologue-sglang:ubuntu22.04` 显式 `--runtime ascend`；`prologue-control:ubuntu22.04` 显式 `--runtime runc --network none`。共享同一固定摘要 `prologue-sglang-env:ubuntu22.04`（glibc 2.35、Python ≥3.10）、SGLang revision 和 PyTorch 语义。两个最终镜像均从同一环境层构建，control 安装所需 CPU 入口和固定框架 revision，不依赖采集最终镜像，不挂卡、不启采集插件。 |
| 离线构建与 CPU 验证工具链 | 保留并重写 `docker/images/modeling/Dockerfile`，在 Stage 1 就提供固定 GCC ≥13、CMake ≥3.20、Ninja、Python ≥3.10、scipy/sympy 的工具链镜像。运行门显式 `--runtime runc --network none`；依赖从已预置/校验离线镜像或制品取得。独立构建命令，剥离 `docker/compose/inference.yml` 的第三服务；禁止给推理作业派生该容器。 |
| 便携本机制品 | Stage 1 固定 openEuler 22.03 aarch64/glibc 2.34 host ELF 边界，按 §3.1/§7.4 静态优先、无 Crypto 动态库、符号审计并裸机执行。host 用 Python ≥3.10 环境直接执行已固定 SHA-256 的该 ELF，不使用 ModelingProcess。运行服务基座不定义宿主 ABI。 |

基线工具链镜像在 `docker/images/modeling/Dockerfile:1`，运行配置在 `docker/compose/inference.yml:65–71`。同一根 wheel 打包两个共享文件（Stage 2 加 SGLang，Stage 5 替换 cost），验证 extra 是 `[project.optional-dependencies]` 下 `verification=[scipy,sympy]`。Stage 6 去独立采集 setuptools 配置、改两镜像装同 wheel。实际 Runner 地点、已验证不可变二进制身份及挂载权限纳入收据。

### 7.2 当前缺口、三类直驱及 host/worker 边界

入口接收 §5.5 明确定义的 StructuralGap 或 CostGap。前者先按真实 ABI、动作、拓扑、member_lengths_vector、页、mask 和 state_summary 确认能否构造原生结构，无 WorkKey 也能立项；后者以已实例化签名、轴点、完整 operand 选计时原语。保留完整成员向量及实际 page_table_geometry。禁止从成员数、和、最大值、pairs 逆猜长度或拼接历史。基线 contexts 已读 batch.members 但只能复原部分情形（`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/attention.py:180–198`），会话 key 碎片见 `src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/services.py:24–25`。

| 采集器 | 归属与资格 |
|---|---|
| 已初始化无模型 allocator microprobe | 由 Worker 正式构造小型 pool/slot/RadixCache，穷举释放空/非空池、分组/flush、alloc extend/decode、prefix 冷/部分/全命中、插入/分裂、规约、引用、驱逐及回滚。用独立前缀／页表读回核对真实动作；已初始化 CPU 枚举 <1s，初启独计。 |
| 正交微流锚点 | host 用显式小状态和 prefill/decode、chunk、异长、prefix、TP/PP/PD/EP 必需轴选择录制。Worker 执行真实初始化/PD prebuilt，记录具名结构与可归属计时。需跨记录归属的样本走 §6.1 见证；直出原语不 join。 |
| 跨 rank 常驻批次 | Worker 按 (hardware_world,model_shard,attention_backend) 初始化真实世界，复用可证对称 rank 的同一批计划，逐 case 准备、barrier、执行、校准、读回。去 dense_worker 一刀切、AttentionReturned/EmbeddingReady 异常劫持与私有 __new__ 拼装。真实物理签名及完成证据按 §6.1 直出。 |

host 侧的 SGLang acquisition 只持有计划、能力、样本归档与注册。worker 侧执行与 Torch 构造放在 observation 入口懒加载的执行模块；禁止将前后端代码合并为顶层依赖 Torch 的采集器。 `prologue.host.*`、`prologue.verification.*`、`prologue.common.*` 直接或传递顶层不得 import torch/torch_npu/设备 SDK。Stage 4 修正 `src/python/prologue/integrations/frameworks/sglang/observation/model_samples.py:11–27`，硬件依赖留在实际 Worker 函数和 Worker 私有模块。实施门在无 Torch/设备 SDK 环境 import 三个包下全部可加载模块和 host 使用的采集注册，且以阻断探针覆盖误传递导入。

能力边界：single_device 只证明真实本地单分片算子、拷贝和可观察高层控制。旧多逻辑 rank + Gloo + 权重分层换出的 staged 工况仅允许作为可独立对账的局部采集夹具，报告物理/逻辑 rank 的差异、cpu_gloo 与真实 local 签名，不能给多卡 HCCL、跨机 RoCE、PP/PD 多端或 EP 融合服务定价；若失去独立资格或无调用方则关闭该能力，而非保留兼容通道。Stage 7 才测真实多端能力。

### 7.3 三柱、封条启动门及压力覆盖

| 条目 | 独立证据与结论 |
|---|---|
| verify source | SDK 任务、队列、状态、时钟与丢包独立对账。SymPy 有理数核验 §6.1 的两侧极值/对偶证明、外取整及越窗拒绝。独立重建保护切点、F04/F05 与边界可达，期望不调用生产 emitter。局部样本用真实 operand 和物理读回；保留非回放 WorkEvidence，移除同源 LocalTemplateEvidence。 |
| verify structure | 比较独立原生语义图与仿真图的具名动作、完整带类型因果、资源权限、状态版本、通信与实际终止。保留 Python LocalActionComparison，来源动作由 Python 独立提取，C++ 纯展开同 runner，端到端检查独立期望和不匹配诊断。 |
| verify autonomous | 在 ground truth 启动前确认已持久化并哈希锁定的 PredictionSeal；见下文。仅用 latency-only 端点报告首个可观测 E2E/TTFT/TPOT 统计偏离、吞吐和分布。内部调度分叉归因另需同一场景的独立 structure 轨迹证据，现有 `src/python/prologue/verification/autonomous/schedule.py:60` 为轨迹消费接缝。披露 poll_margins 与未证范围，不从端点反推内部。 |
| verify envelope | 维持 `static_declared`、`nominal_dry_run_visited`、`modeled` 三套各自分母，包括访问、实例化、查价、缺口、未完成前沿。真实 CPU 控制器以同一候选 workload 的 10 ms 稀疏与 20 µs 短间隔压力输入分别运行，单独编号，展示分支 ActionId/guard 见证、峰值批并发和 KV 占用，使只在短到达间隔触达/未触达的分支可见。名义 1ns 不代表真实可达全覆盖，两条访问轨迹保持依据。 |

`PredictionSeal{workload_digest,release_id,engine_binary_digest,environment_digest,prediction_digest,trace_digest,created_at}` 先从完整预测持久化 fsync 并登记不可变 seal_id。latency-only launcher 在建 Worker/打开记录窗口前查验已发布 seal、签名/摘要、配置、工作负载、环境和前置时序，记录绑定 seal_id 的新 capture 意图。监听端只接收该 intent 之后的事件，在真值 CaptureManifest 持久化 seal_id 和开始/结束证明；比较端重验。已有真值再补封、篡改 seal_id、输入/环境不匹配、试图让 cost extract/fit ingest 此 manifest，一律硬拒。基线先封后采与封条字段分别见 `example/coarse_graph/holdout.py:71–106`、`src/python/prologue/verification/autonomous/seal.py:17–25`。冷编译或特化计数无法独立认证清洁时标 `unverified_specialization` 或 `disqualified`，不进入通过报告。

`ProfileWindow.replay` 的独立 per-window 证据目录保留，原观察窗口按 worker 分开生成命令、校准和结果（`src/python/prologue/common/observation.py:429–435`）。此机制与被删的调度器历史步重放及固定图回放无关；核验同一窗口读写配对并拒绝串窗。验证报告 status 为 pass/gap/unverified/fail，记录版本、证据及支持域，所有针对 Release 的后置收据外置。

### 7.4 目标 Release 制品门与实际 CPU 确定性门

Stage 0 不实施这些门。Stage 1 在 §7.1 固定离线工具链建 C++23 Release，例如 `cmake -S . -B /build/prologue -G Ninja -DCMAKE_BUILD_TYPE=Release` 和 `cmake --build /build/prologue`，编译器支持 `<expected>`。优先静态 aarch64 Release。对最终制品执行 `readelf -h -l -d -V ./prologue`，核对架构、解释器、NEEDED 与版本需求。全静态无解释器/NEEDED；动态 fallback 仅 ≤glibc 2.34 合格系统库，禁 libcrypto.so.3、libstdc++.so.6、libgcc_s.so.1 及不受支持符号。宿主脱离容器先复核同一 ELF 摘要，再执行 `./prologue project cpu-native-fixture.json cpu-coarse-smoke.json`，用 Stage 1 CPU 夹具核对非空图、布局和退出 0；工具链容器内成功不等于裸机通过。发行制品变更重跑两项，结果登记收据。

固定工具链用 <2s 的 C++ 子套件与 <5s 的 C++/Python 全量门，按已构建 Release 计 wall time。单一入口 `prologue-cli self-check --build-dir /build/prologue`，等价运行 `ctest --test-dir /build/prologue --output-on-failure -L deterministic`，检查 required CTest 均注册成功（不能零例假过）。所有命名 CTest 目标在其所属阶段加入，无需提前承诺存在。核心跨语言 wire 验收用真实 Unix sockets、CLI、文件与读写端，期望独立，禁 mock 核心边界。校验 Release 零警告错误、Ruff、import 无环、无 Torch host、wheel 与两运行镜像的专项 smoke。构建/安装、首次大型引入与 SDK 专项资格不计 <5s 测量；无网络、无 NPU。Stage 7 须在六阶段封板和用户确认后开启。

### 7.5 Stage 1–6 生产者／消费者同批切换和验收

每行的 CTest 是该阶段新增或扩展的正向验收，执行 `ctest --test-dir /build/prologue --output-on-failure -R '^<case>$'`，先验证 case 已注册。目标 case 名见下表。链中所有模块同一阶段切换，包括仍未迁移的下游私有编译适配；对单一制品不保留两套公开格式。

| 同批 Stage / 合约与生产者 | 活跃消费者及接手路径 | 同批删除或换代 | 正向 case 与判据 |
|---|---|---|---|
| 1 · yyjson、Digest、Result 和 i64 时间：engine contracts、根 CMake、Python common/io | 图与投影、library/host/acquisition/verification 的摘要与文件读写、CLI 零散 codec；尚未清理的模板、工具、服务、性能调用经 §3.1 具型边界接入 | contracts/graph 的 nlohmann、旧公共 JSON 形状、OpenSSL；旧 schema 不外露 | `stage1_codec_digest`：NIST、原始数值、双端 canonical、嵌入 NUL、泄漏借用拒绝 |
| 1 · CoarseGraph、ActionLayout、trace 上下文：projection/graph、action-layouts、execution_trace 和共享 ContextValues | C++ 模板编译/实例化、执行输入与时间/价格适配、C++ local_graphs 和 CLI；Python host/libraries/templates、host/acquisition/production、SGLang acquisition/readback、verification/engine、structure 的 invocations/execution_inputs/structure/compare_actions/局部比较、固定图仍活跃路径、source 验证、示例与资产读者。直接锚 `src/python/prologue/verification/engine.py:81–89` | slot 位置多态、旧 context 行、编号隐式排序、无证约简；所有 producer–reader 同批 | `stage1_graph_trace`：C++ 生产图、布局与 trace 真实由 Python 读并送回引擎；同释/F04/F05/i64、零价 Order、缺失 state_slot |
| 1 · Portable ELF / 离线工具链：core contracts SHA、engine/root CMake、modeling Dockerfile、build_inference/Compose | host/runtime/docker.py、acquisition/production、costs、fitting、replenishment、options、framework acquisition/contracts，CLI arguments/library/cost/verify/predict，host/workflow/prediction/exploration/targets/options，verification fixed/structure/envelope/autonomous，example run/matrix/holdout/benchmarks、README/design。共用唯一 hash-locked 本机进程入口；预测暂保现有调用类的行为直到 Stage 3 | 每步 modeling 镜像执行、ModelingCommand/ModelingProcess、所有 --modeling-image字段与 per-job 二进制快照；第三 runtime compose 服务 | `stage1_native_runner`：原有 project/templates/执行入口由本机制品完成并记录同一摘要；同时执行 §7.4 readelf + openEuler 裸机 smoke |
| 2 · 五层模板、因果 InterfaceId、map_members：templates 与 adapters | `TemplatePublication`、increment、library/cost/verify 工具、SGLang ABI control/observation、临时局部 C++ 工具、后续会话实例化器；现行生产更新入口使用闭合导入 | ObservedBranch、嫁接旧三命令、templates nlohmann 和逐 K guard；保留公开 instantiate 薄包装 | `stage2_template_closure`：合法重叠、真歧义、权限/因果向量、K=0 与活增量 |
| 2 · SGLang 框架字节与 slot：SGLang 共享表、CMake 嵌入、根 wheel/两镜像、ABI profiles | C++ 适配、Python 平台服务、SGLang control/observation/host 及验证 fixture；Stage 3 Worker 握手读取同一文件 | 两头白名单、运行时源码/trace/frame 隐式观察；维持原成本目录 | `stage2_sglang_contract`：两镜像安装字节与 C++/Python digest、普通 PP/PD 两角色空槽和 async depth |
| 3 · 常驻作业、Worker、时间账本：engine tools/serving、common/control_peer、SGLang Broker、PyTorch control | host/workflow/prediction、exploration、targets；CLI commands/predict；`src/python/prologue/verification/autonomous/autonomous.py:7`、`src/python/prologue/verification/autonomous/autonomous.py:86`、`src/python/prologue/verification/structure/structure.py:12`、`src/python/prologue/verification/structure/structure.py:53`；示例单次/holdout 和运行器；保留 execute 的统一执行核心 | PredictionProcess/PredictionSession、serve-batch、stdio、历史基准、serving/tools nlohmann；不引入第二个常驻协议 | `stage3_resident_jobs`：四管理操作、实际 UDS、两个连续作业、reset、unit、取消和零配额 |
| 3 · 当前动作与缺口：flow/selection/calls、TemplateSelection 和 service_times | shared/batches、scheduler recipe/probe、host 获取及重试、verification envelope、native rank 与 CLI；Stage 5 以前缺价由旧成本模块发带诊断的终止，禁止发伪物理 CostGap；Stage 5 同批启用其完整 wire 形状 | 递归 preparation/replay 与历史阶段资格；结构/价格缺口绝不混为同一空记录 | `stage3_timeline_and_gaps`：带标签结构和当前输入、同纳秒固定点、终止与 deferred 排序；Stage 5 加完整物理向量 |
| 4 · 探针/校准/三模式：src/probes、Ascend 平台、PyTorch 与 SGLang Worker | SDK 证据读者、host capture/options/costs、采集 recipes/bindings/sampling、source/autonomous 和示例/镜像入口；WorkEvidence 继续供 source | 固定图闭包、thread_activity、私有 profiler、成对补偿入口、batch timing 的 latency-only 借用、顶层 Torch 穿越 | `stage4_capture_contract`：导入隔离、短写与失格、ProfileWindow 独立分目录、时钟外界、封条/用途门、实际结构/计时合格记录 |
| 5 · 纯物理成本、轴与目录：`src/shared/cost_families.json`、`src/engine/CMakeLists.txt:7` 的代码生成、service_model.cpp、work_costs.cpp、work_features.cpp、common/cost.py、host/performance/registry.py | host 拟合/requirements/双库/CLI、已实例化 service_times、采样与 readback、verification/envelope。全部三处旧 work-identities 调用原子换物理 work-points：`src/python/prologue/host/acquisition/costs.py:212`、`src/python/prologue/host/acquisition/production.py:224`、`src/python/prologue/integrations/frameworks/sglang/acquisition/readback.py:68`。安装资源同批更新 | 旧目录、位置键、旧 work-identities、BatchHostReuse、performance 及最终 nlohmann_json 链接与 find_package | `stage5_physical_costs`：CMake/双端同目录、三个真实消费者与查价；相邻大整数、P≥Q、秩缺和三角形、双端整数 ns |
| 6 · 声明式 CAS、直驱、公开构建入口：host/libraries/build、采集 host/Worker | acquisition options/bindings/target/contracts/recipes/readback、host/replenishment/costs/CLI、library publish、两运行镜像和示例；初始化绑定和 PD prebuilt 由 §2.2 明示承接 | 清除剩余 scheduler 专有模块与注册、采集镜像内重复打包、旧建库编排与重复成本提取 | `stage6_library_collectors`：同卷/崩溃重试、GC 活跃根、分组，无 Torch import，无模型枚举与真实 Worker 线协议 |
| 6 · 验证、只读展开和包外凭证：Python verification worker-independent 源、统一引擎查询、三柱与压力面 | CLI verify、独立 LocalActionComparison、host publish、example/matrix/holdout、docs/design/README；已有窗口证据路径与 verify source receipt | 专用 prologue_local_graphs、LocalTemplateEvidence 自编译、旧 mode 并行实现；事后收据从 ReleaseBundle 排除 | `stage6_verification_release`：图和源码读回独立，封条负例，拓扑/环拒绝，20 µs vs 10 ms 分支见证 |

Stage 4 在 SGLang capture 启用 latency-only 启动门、用途校验与带 seal_id 的真值清单，并同步 §7.3 已有 holdout/seal 消费者；Stage 6 再接入四级不可变 manifest 和完整报表。Stage 1 的本机调用用当时公开 CLI，Stage 3 成为常驻协议客户端，Stage 6 仍直接复用制品。保持 0 卡秒，在各阶段收据给出 Release、纯 CPU 检查、真实消费者清单及未证实能力。协调者按审查结论封板。

