# 全链路模拟提速、粗化降维与建模重构工程 — 执行计划（Plan）

> **动态维护与门控说明**：本计划严格服从同目录只读 [outline.md](outline.md) 的全部红线、分层验证铁律（Stage 0–2 逐纳秒 0 漂移；Stage 3 8 域 `< 6%` 精度守门）、预算上限与止损纪律。本计划按“**先纯工程无损提速搭出高速迭代平台 → 再动图粗化与性能建模大手术 → 最后真机验证批补采与低卡时构库**”的科学顺序拆为 5 个强停机阶段。Codex 每完成一个阶段须做全仓 Bigger-Picture Overview、动态修订后续细节并追加复盘记录，停机交回 AGY 与用户审查。

## 推进总览（5 个强停机阶段）

| 阶段 | 核心主题 | 验证守门口径 | NPU 预算 | 停机门控 |
| :--- | :--- | :--- | :---: | :---: |
| **Stage 0** | 性能基线套件 + 验证复用/并行缓存 + 包络预检与盘面归档 | M1/M2 复算精确一致 | `0 卡秒` | **Stage 0 完必停** |
| **Stage 1** | 离线构库多核并行 + `control` 预导入 `fork` + C++ 共享模板与扁平图容器 | **8 域逐纳秒 0 漂移** | `0 卡秒` | **Stage 1 完必停** |
| **Stage 2** | 常驻/批处理引擎 + 256-req 消 `O(N^2)` + IPC 去乒乓 + C++ `yyjson` | **8 域逐纳秒 0 漂移** | `0 卡秒` | **Stage 2 完必停** |
| **Stage 3** | **大幅重构**：因果图二次粗化 + 多元物理性能建模重构 + 两路验收精简（固定图转诊断工具） | **8 域全量 `< 6%` + 结构/排序全过** | `0 卡秒` | **Stage 3 完必停** |
| **Stage 4** | `--collect-gaps` 批缺口扫描 + 多档单启局部探针 + 一炉多档锚点构库真机验证 | 批补采降本 `>= 5×` + 精度 `< 6%` | `≤ 15,000 卡秒` | **Stage 4 终审停机** |

---

## Stage 0：性能基线固化、验证链路止血与盘面归档（`0 卡秒`）

### 为什么做
1. 缺少统一跨拓扑及 256 请求 CPU 基准套件，无法量化每个阶段的真实收益与次级瓶颈转移；
2. [matrix.py](../../../example/coarse_graph/matrix.py#L370-L406) 与 [autonomous.py](../../../src/python/prologue/verification/autonomous/autonomous.py#L87-L108) 对 `K=2/3` 份轻量参考重复重跑完整预测；[source.py](../../../src/python/prologue/verification/core/source.py#L448-L459) 单线程纯 Python 读 `192 MB` JSON 并做 `set.intersection` LCA（单轮 `23 分钟` 且无缓存）；[matrix.py](../../../example/coarse_graph/matrix.py#L455-L472) CPU 阶段串行；
3. `dev/m1` 与 `dev/m2` 未压缩留存中间文件占 `166.5 GiB`（99.7%），且缺少冻结前静态包络预检导致多轮留出作废。

### 改动与局部验证
1. **统一性能与回归基准入口（`example/coarse_graph/benchmark_speedup.py`）**：
   - 基于 M1/M2 全部 8 域已封存冻结库，加本机官方 Azure 2024 CSV 构造的 `32 / 128 / 256` 请求 TP1/TP2 压测流，采集优化前基线写入 `data/performance-optimization/benchmarks/baseline.json`（含墙钟、分阶段拆解、事件数、模型数、输出 SHA-256）。
2. **`verify autonomous` 复用已封印盲测预测**：
   - `verify autonomous --sealed-prediction <seal.json>` 读取盲测封存凭证。凭证绑定输入、物理部署、库发布内容及预测结果。矩阵对每份独立轻量参考核对相同凭证并保留训练来源隔离检查。独立预测入口仍接受原有参数。
   - **局部验证**：复跑 M1 四例与 M2-PD 留出，确认误差与原值差 `< 1e-12`，`verify autonomous` 墙钟降至 `< 2s`。
3. **`source-evidence` 多进程并行 + 父指针 LCA + `orjson` + 摘要缓存**：
   - 改造 [source.py](../../../src/python/prologue/verification/core/source.py)：`ProductionEvidence.inspect()` 改 `ProcessPoolExecutor` 按 rank 并行；`partition_lane()` 改父指针数组直接求 LCA（消灭数十万次 `set.intersection`）；大 JSON 优先用 `orjson` 读取（无安装自动回退标准 `json`）；支持按 `(production_sha256, capture_sha256, release_template_sha256)` 命中只读核验缓存。
   - **局部验证**：复跑 M2 四例 `driver-sources`，结果报告逐项一致，冷跑 `< 3.5 min`、缓存 `< 1s`。
4. **`matrix.py` CPU 阶段跨 Domain 并行与预约排序**：
   - 对纯 CPU 阶段（`sources`, `targets`, `compare`, `fixed`, `autonomous` 复用模式）支持 `--workers N` 并发执行（NPU 阶段严格由 `.native.lock` 独占保护）；原生阶段支持 `larger_reservations_first` 调度排序避免假性余额阻塞。
5. **冻结前静态包络预检与盘面安全归档**：
   - `verify envelope` 批量读取申报流。每条流提供正式预测输入和已知工作坐标，工作坐标可来自粗图及工作身份文件，或来自既有预测缺口。核对 worker 模板绑定并用共同成本求值器枚举申报坐标的缺口。
   - 对 `dev/m1`、`dev/m2` 可重建的中间产物和无训练引用的录制做 `zstd` 归档。逐文件核对解压后的 SHA-256，再释放原位置的副本。保护官方留出、冻结库、账本和 Stage 3 的训练录制。
   - Stage 0 按用户裁决以实测压降交接。八域必需的开发原始训练录制约占 60 GiB，原路径保留并逐一复验。分别报告开发目录、压缩档和受保护数据的占用。

### 交接
- **输入**：基线 `7d6539d` 与 M1/M2 已封存资产；
- **交付物**：`baseline.json`、`stage0.json`、复算一致证明、盘面统计、静态自查日志；
- **使用者**：Stage 1（复用 `baseline.json` 与回归校验框架）与 AGY/用户审查。

---

## Stage 1：离线构库多核并行、在线冷启动减负与 C++ 扁平构图（`0 卡秒`｜逐纳秒 0 漂移）

### 为什么做
1. [production.py](../../../src/python/prologue/host/acquisition/production.py#L241-L242) 在 192 核服务器上逐 rank 串行执行投影与导出（MoE 构库 `24.2 min`）；
2. [workers.py](../../../src/python/prologue/integrations/frameworks/sglang/control/workers.py#L212-L218) 用 `spawn` 启动 `N` 个独立子进程各自冷导入 `torch/sglang/transformers`（TP8 `115.9s` 中 `>70s` 为重复导包）；
3. [commands.cpp](../../../src/engine/tools/commands.cpp#L71-L93) 跨 rank 深拷贝 `nlohmann::json` 模板 DOM 并重复解析校验；[projection.cpp](../../../src/engine/core/graph/projection.cpp#L176-L178) 与 [graph.cpp](../../../src/engine/core/graph/graph.cpp#L435) 构造百万级 `std::set`/`std::map` 红黑树拖垮 ARM 单核构图。

### 改动与局部验证
1. **`CaptureProduction` 多 Rank 并发**：
   - 将 [production.py](../../../src/python/prologue/host/acquisition/production.py) 中 rank 级投影与编译改为 `ThreadPoolExecutor(max_workers=min(len(pending), 8))`，加锁维护共享预算与异常快退，全部 rank 完成后再统一链接模板与发布。
   - 分别记录离线 SDK 导出、原始解释、C++ 投影、模板发布及各 rank 峰值内存。Stage 0 的 MoE 整体基线为 1,470 秒，独立测得 rank 0 的 C++ 投影约 21 秒。只做四路并行的理想时间仍约 6 分钟，构库目标还需要缩短 rank 内最慢的工作。
2. **`control` 预导入 + `fork`（带线程安全守卫）**：
   - 在 [workers.py](../../../src/python/prologue/integrations/frameworks/sglang/control/workers.py) 与 [entry.py](../../../src/python/prologue/integrations/frameworks/sglang/control/entry.py) 中限定 `OMP/MKL/OPENBLAS` 与 `torch` 线程数为 1，父进程一次性预导入只读模块（`NativeScheduler` 等，严禁触发 `HookTable.apply()` 或分布式通信初始化），强断言 `threading.active_count() == 1` 后采用 `start_method="fork"`（异常检测到多线程时安全降级 `spawn` 并打日志）。
3. **C++ 跨 Rank 共享只读 `TemplateDefinition`**：
   - 改造 [commands.cpp](../../../src/engine/tools/commands.cpp) 与 [library.cpp](../../../src/engine/core/templates/library.cpp)，按内容 SHA-256 缓存已解析并校验完毕的不可变 `std::shared_ptr<const TemplateDefinition>`，消除 TP8 8 倍 / MoE 4 倍 DOM 深拷贝与重复校验。
4. **C++ `project` 核心数据结构扁平化**：
   - 将 [projection.cpp](../../../src/engine/core/graph/projection.cpp) 中的 `cuts_`、`serial_events_`、[observation.cpp](../../../src/engine/core/graph/observation.cpp) 中的 `coordinates` 与 [graph.cpp](../../../src/engine/core/graph/graph.cpp) `validate_edges()` 中的 `successors` 全面替换为排序 `std::vector` / 哈希表 / 扁平 CSR 邻接表。
5. **重建与验证**：
   - 重建 C++ Release（0 warning/0 error）与双镜像并核对实装哈希；
   - 全 8 域冻结用例跑逐纳秒回归比对（要求 **0 ns 漂移**），产出 `stage1.json`（目标：MoE 构库提速 `>= 4×`，TP8 冷启 `115.9s → ~40s`）。

### 交接
- **输入**：Stage 0 基准与已审代码；
- **交付物**：`stage1.json`、8 域 0 ns 漂移证明、C++ Release 与双镜像哈希核验、静态自查日志；
- **使用者**：Stage 2 与 AGY/用户审查。

---

## Stage 2：常驻预测引擎、256-req 内核扩展性、IPC 去乒乓与高速 JSON（`0 卡秒`｜逐纳秒 0 漂移）

### 为什么做
1. 每次预测冷启双容器 + 导入 1 次 `torch/sglang` + 加载模板与代价表仍有 `~20–35s` 固定开销，使 8-req 短流慢于真机、多负载 Sweep 低效；
2. [session.cpp](../../../src/engine/core/serving/session.cpp#L73-L82) 每步全表扫描 `Timeline::events_`（`std::map`），[dependencies.cpp](../../../src/engine/core/serving/execution/dependencies.cpp#L176) 用两层嵌套 `std::map<page, std::map<layer, Contents>>` 管理 KV 状态，在 128–256 并发请求下存在严重 `O(N^2)` 悬崖；
3. [native.cpp](../../../src/engine/core/serving/controller/native.cpp#L142-L154) 3-hop `poll/call/reply` 管道乒乓消耗边际单请求时间；[json_io.cpp](../../../src/engine/core/contracts/json_io.cpp#L14-L19) `nlohmann::json` 解析 `192 MB` 大文件仍占构库与启动大头。

### 改动与局部验证
1. **常驻 / 批处理预测会话（`prologue serve-batch` + 常驻 `control` 容器）**：
   - `core` 新增 `serve-batch` 模式：启动一次加载只读共享模板与代价表，循环接收多个 `run` 任务，每轮新建独立干净的 `Timeline`、`GraphDependencies`、`NativeController` 与 `ServingSession`；
   - `control` 父进程容器常驻（已预导入模块），每个新 workload 直接 `fork` 出全新子进程跑完即销毁（**跨 workload 100% 零状态残留**）；
   - [prediction.py](../../../src/python/prologue/host/workflow/prediction.py) 暴露可复用会话上下文（保持原单次 CLI 兼容），并支持受控本机 `core` 子进程快路径省去 `core` 容器启动延迟。
2. **消除 `ServingSession` 256-req `O(N^2)` 隐患**：
   - 将 [timeline.cpp](../../../src/engine/core/serving/execution/timeline.cpp) 的 `events_` 改为 `O(1)` 扁平分块数组/哈希表，并将 `session.cpp` 的每步 `retain()` 改为按事件增量阈值（如每 `4,096` 事件或 `64` action）分批回收；
   - 将 [dependencies.cpp](../../../src/engine/core/serving/execution/dependencies.cpp) 的嵌套 `pages_[page][layer]` 改为按页索引的扁平数组（每页固定层长连续 `std::vector<Contents>`），并复用每动作临时容器消除高频 `malloc`。
3. **IPC 协议去乒乓与快速编码**：
   - 在 [native.cpp](../../../src/engine/core/serving/controller/native.cpp)、[workers.py](../../../src/python/prologue/integrations/frameworks/sglang/control/workers.py) 与 [control_peer.py](../../../src/python/prologue/common/control_peer.py) 中将 `poll` 语义合并入 `reply` 帧，立减 1/3 管道往返；Python 侧优先使用 `orjson` 直接读写 `bytes`。
4. **C++ 大文件 JSON I/O 引入 `yyjson`（100% 保持外部 JSON Schema 兼容）**：
   - 引入 MIT 单文件 C 库 `yyjson`（零外部依赖）重构 [json_io.cpp](../../../src/engine/core/contracts/json_io.cpp) 及 `observation.cpp`/`graph.cpp`/`library.cpp`/`work_costs.cpp` 的大文件读写，绕开 `nlohmann::json` 百万级红黑树 DOM 构造。
5. **重建与验证**：
   - 重建 C++ Release 与双镜像，验证 8 域在单次与 `serve-batch` 连续多负载模式下输出 **逐纳秒 0 漂移**；
   - 以 Stage 0 的 Azure 真到达子流分别检查请求数和空闲跨度的开销。32 请求可运行子流的到达跨度为 13.53 小时。冻结库对 32、128、256 请求原流均会报告缺口，缺口前用时单列。完整 256 请求墙钟采用成本覆盖完整的输入计量。
   - 产出 `stage2.json`，记录八域冷跑与常驻速度、Azure 真实到达子流、覆盖内 32／128／256 请求扩展曲线和 MoE 构库。正式验收保留逐纳秒零漂移、TP2／PD 热跑 `< 4s`、TP8／MoE 热跑 `< 8s` 与覆盖内 256 请求 `< 90s`。用户与 AGY 接受 PP3 热跑约 4.3–4.6 秒和 MoE 构库约 244 秒，在 Stage 3 粗化后复测。256 请求同口径真机倍数移交 M3 真机验证。

### 交接
- **输入**：Stage 1 已审代码与基准；
- **交付物**：`stage2.json`、8 域单次+常驻 0 漂移证明、C++ Release 与双镜像核验、静态自查日志；
- **使用者**　AGY 审查封存结果，Stage 3 用同负载和同启动口径评估粗化收益。

---

## Stage 3：大幅重构 — 因果图二次粗化、物理多元性能建模与两路验收精简（`0 卡秒`｜8 域 `< 6%` 精度守门）

### 为什么做（四大已实证结构性顽疾）
1. **图切太碎**：当前每发 1 次异步 kernel 提交（`Relation::Submission`）就在 CPU 与 NPU 两头各落切点，导致单个 `DeepEPDispatcher` 被剁成 **78 个** `host` 模型、`alloc_for_decode` 被剁成 **52–57 个**、`model_body` 被剁成 **58 个**；冻结库 `costs.json` 中 **`76.6%–84.8%`（`4,078–7,882` 个）全是十几微秒的 `host` 碎片**，造成配对极易炸缺口、微秒测时信噪比低、图与库膨胀 5×；
2. **建模太笨**：[cost_families.json](../../../src/shared/cost_families.json) 仅注册 3 个单轴线性模型，全部通信（AllReduce/AllGather/ReduceScatter/P2P/DeepEP）、KV 搬运与 `host` 全部被迫退化为 `BoundedCurve`；已手写的 Gram-Schmidt 多元求解器（[backends.py](../../../src/python/prologue/host/performance/backends.py#L134-L161)）完全闲置；
3. **泛化自残**：[backends.py](../../../src/python/prologue/host/performance/backends.py#L64) 与 [models.py](../../../src/python/prologue/host/performance/models.py#L67) 导致 **2 个端点锚点直接退化为 0D 常数**；[models.py](../../../src/python/prologue/host/performance/models.py#L38-L43) 把所有 3–14 维上下文特征一股脑写进 `bounds`，导致 64%–86% 原本是 0D 常数的模型也因无关维度越界而集体拒答；硬件通用的 `local_copy` 曲线未按物理域共享；
4. **第二路固定图验证定位错位**：原第二路固定图强行拿无插桩干净宿主成本去对比带重度 Ascend profiler 插桩的 `detailed` 真值（8 域 `host` 99.9% 偏快 `-7.1s` 至 `-66.8s`，PD 自主 `5.62%` 却在固定图冒出 `28.02%` 假误差），既无助于判断模型真伪、又在每次正式留出里白烧大量 CPU 时间，且 `detailed` 4× 插桩拖慢在 128–256 请求长流下会引发假性队列雪崩。固定图本质上应是**按需排障归因工具**，而不应作为日常正式留出必跑关卡。

### 改动与局部验证

#### 3A. 核心图因果二次粗化（`src/engine/core/graph/coarsening.cpp`）
- 在 `CoarseProjection::project()` 之后新增通用、框架无关的因果粗化 pass（受控可审计，保留原始 `0-facts.json` 不变，清理下游冗余碎片逻辑）：
  1. **无损纯串联 `host` 合并**：同一 `GraphScope` 内，相邻 `host` 工作区间之间若仅存在 `Relation::Order` 且中点无任何端口、跨资源边、等待、状态读写或提交边，直接无损融合成单个 `host` 区间；
  2. **无阻塞异步提交突发粗化（双边因果三明治约束）**：同一 `GraphScope` 内，若串行 CPU 线程连续发起 $M \ge 2$ 次到**同一条串行设备 Stream** 的异步提交，且突发内部**严禁出现**任何 `port.wait`、`port.rendezvous`、跨流依赖、外部端口、`copy` 操作数或 KV/Slot 状态读写边界：
     - 将 $M$ 段碎片 `host` 合并为 **1 个粗化 `host` 区间** $[H_{\text{start}} \to H_{\text{end}}]$；
     - 将对应的连续设备算子合并为 **1 个粗化 `device` 区间** $[D_{\text{start}} \to D_{\text{end}}]$；
     - 保留严格保序的 **2 条因果边**：① $H_{\text{start}} \to D_{\text{start}}$（`Relation::Submission`，防设备早于提交启动并向 `Timeline` 注册流命令队列）；② $H_{\text{end}} \to D_{\text{end}}$（`Relation::Order`，保证设备突发不早于 CPU 末次提交完成，保住 CPU-bound 短 Decode 下界）。
  3. **同步简化宿主提样配对（[host_calls.py](../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py) / [host_samples.py](../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_samples.py)）**：`HostCuts` 直接消费粗化后的函数/同步块起止边界 $[H_{\text{start}}, H_{\text{end}}]$，大幅减少微秒级配对失败与插桩噪声；删除被替代的废弃碎片特判代码。

#### 3B. 物理多元性能建模层全面重构（[cost_families.json](../../../src/shared/cost_families.json) + `host/performance/` + `engine/core/performance/`）
1. **激活多元线性回归与全物理模型族**：
   - **通信族**：AllReduce / AllGather / ReduceScatter / P2P 走 $\alpha + \beta \cdot \text{elements}$；MoE DeepEP 专家变长通信走多元线性（如 $\alpha + \beta_{\text{send}} \cdot \sum \text{send\_rows} + \beta_{\text{recv}} \cdot \sum \text{recv\_rows}$ 或按参与 peer 特征回归）；
   - **计算族**：Attention 升级为二元线性（`batch.query_tokens` + `batch.attention_pairs`）；Layer / MLP / MoE-Core / Embedding / LMHead / Sample 统一支持 token 线性；
   - **搬运族**：`local_copy` 与 PD `KV/Metadata` 搬运统一走字节线性 $\alpha + \beta \cdot \text{bytes}$；
   - **粗化 Host 族**：常数或 `batch.members` / `batch.query_tokens` 线性（剔除被替代的脆弱碎片规则）。
2. **修复 2 锚点退化 Bug**：
   - 重写 [backends.py](../../../src/python/prologue/host/performance/backends.py) 与 [models.py](../../../src/python/prologue/host/performance/models.py) 的选型逻辑：当仅有 2 个不同坐标锚点（如 `[min, max]`）且单调非负斜率合理时，直接启用两点线性模型 / 1D 线性插值，不再因 `knots[1:-1]` 为空退化回 0D 中位数常数；有 $\ge 3$ 个不同坐标时用留一/交叉验证择优。
3. **废除无关维度死盒子 → 仅校验“有效特征轴（Effective Bounds）”**：
   - 在拟合与序列化 `costs.json` 及 [service_model.cpp](../../../src/engine/core/performance/service_model.cpp#L144-L150) 中：`bounds` 只绑定该模型真正依赖的有效轴（如 `layer_tokens` 只绑 `parameter.model_tokens`；`local_copy` 只绑 `transfer.bytes`；经方差/单调性检验确认为 0D 常数的模型 `bounds = {}`，不再背负 7–14 维无关上下文死盒子！）；
   - 保持默认严格零外推（在有效轴上执行 `[lower, upper]` 边界校验），并新增显式可选开关 `--extrapolation bounded-linear`（仅对拟合优度达标的单调物理线性族允许有界外推，并在 `result.json` 透明披露 `extrapolated_queries` 计数、占比与最大外推倍率，默认关闭，绝不静默外推）。
4. **硬件通用微模型跨配置共享域**：
   - 将纯硬件字节模型（如 `local_copy`）从含完整 `model+parallel` 的大 `domain` 中解耦出按 `(device, direction, implementation, resource)` 索引的共享硬件子域，换模型或换并行度直接复用拷贝带宽曲线。

#### 3C. 正式验收精简为“两路” + 固定图降级为按需诊断工具（[acceptance.py](../../../example/coarse_graph/acceptance.py)、[matrix.py](../../../example/coarse_graph/matrix.py)、[fixed_graph.py](../../../src/python/prologue/verification/fixed/fixed_graph.py)、[fitting.py](../../../src/python/prologue/host/performance/fitting.py)）
1. **正式留出验收精简为两路硬门禁**：
   - **第一路：结构保真度（`structure`）**——在基础异构拓扑及 M3 32 请求代表高并发档位验证模板与粗化图与真机执行结构 100% 匹配（`full_structure_matched`）；
   - **第二路：端到端盲测自主预测（`autonomous`）**——唯一核心精度黄金标准，盲测封存并复用 `--sealed-prediction` 对照预登记 `K` 份无插桩 `latency-only` 真机参考，严格验收 TTFT / TPOT `< 6% MAPE`、吞吐相对误差、跨配置排序 100% 一致与来源 100% `separate`。
2. **原固定图（`fixed`）降级为按需排障诊断工具**：
   - 在 [acceptance.py](../../../example/coarse_graph/acceptance.py) 与 [matrix.py](../../../example/coarse_graph/matrix.py) 中，默认正式留出不再强制执行 `fixed` 阶段（通过配置按需启用诊断，彻底省掉留出期冗余 CPU 耗时与 `28.02%` 假误差）；
   - 保留 `verify fixed` 作为端到端误差超标时的根因归因诊断入口，并将其诊断摘要拆清为 `baseline`（图因果重放）、`restore_host`（非宿主硬件纯误差）与 `host_instrumentation_delta`（标注为 profiler 插桩差），同时复用 Stage 0 的并行/缓存 `ProductionEvidence`。
3. **性能模型单点拟合精度改在建库时用干净样本交叉验证**：
   - 在 [fitting.py](../../../src/python/prologue/host/performance/fitting.py) / [models.py](../../../src/python/prologue/host/performance/models.py) 建库拟合阶段，直接基于无插桩干净样本的留一/跨录制交叉验证输出各物理模型族（Compute / Collective / Transfer / Coarsened Host）的拟合相对误差摘要，不再依赖带插桩的 `detailed` 整图重放。
4. **高并发长流事前声明“两档验证级别”**：
   - 在 `matrix.py` / `acceptance.py` 支持冻结前显式声明：`two_path_standard`（基础拓扑及 M3 32 请求代表高并发：执行 `structure` + `autonomous`）与 `autonomous_scale`（M3 128–256 请求长流压测：免去重度 `detailed` 4× 插桩雪崩与多 GB trace 灾难，专注盲测封存 + `K` 轻量无插桩中位精度、吞吐误差、P95 延迟与实测仿真相对真机加速比）。

#### Stage 3 全量离线验证（`0 卡秒`）
- 使用已封存的 M1（4 域）与 M2（4 域）原始训练录制，在独立目录 `data/performance-optimization/stage3-revalidation/` 下 **0 卡秒重新投影、重新建库、重新复跑全部 8 域验证**（对比原封存无插桩 `latency-only` 参考）：
  1. 核验 `costs.json` 模型数较基线下降 **`>= 5×`**、MoE `work` 区间数下降 **`>= 3×`**，并输出建库干净样本交叉验证拟合误差表；
  2. 核验 **8/8 域** 新口径 `full_structure_matched`、**自主 TTFT / TPOT 全部 `< 6% MAPE`** 且 8 域均值不劣化；
  3. 核验 **Qwen TP2/4/8 与 Mistral PP3/TP2×PP3 跨配置排序 100% 一致**、训练来源隔离 100% `separate`；
  4. 离线验证 M1 Mistral / M2 MoE 在新建模下的冷启动缺口数骤降幅度，并跑 `benchmark_speedup.py` 产出 `stage3.json`。
- 从 Stage 0 保留清单按录制身份定位八域原始详细、宿主和局部训练录制。冷档派生文件按清单需用时恢复。

### 交接
- **输入**：Stage 2 已审代码与 M1/M2 原始训练/参考资产；
- **交付物**：`stage3.json`、8 域重投影建库与精度总表（`stage3-revalidation/accuracy-summary.json`）、模型数量/缺口数对比表、C++ Release 与双镜像核验、静态自查日志；
- **使用者**：Stage 4 与 AGY/用户审查。

---

## Stage 4：智能批补采、锚点一炉多档构库与真机闭环验证（预算 `≤ 15,000 卡秒`）

### 为什么做
1. 当前 [service_times.cpp](../../../src/engine/core/serving/service_times.cpp#L32-L40) 遇第 1 个缺口即中止预测，导致 [replenishment.py](../../../src/python/prologue/host/acquisition/replenishment.py#L52-L81) 退化为逐个 1-gap 串行冷启 NPU（如 M1 Mistral 18 次补采烧 `2,737` 卡秒）；
2. 每次 NPU 容器启动固定支付 `~75–100s × 卡数` 的初始化/预热/退出税（占 M2 总卡时 77%），缺乏标准化的“一炉多档”锚点建库流程。

### 改动与局部验证
1. **多缺口一次扫描（`prologue serve --collect-gaps`）**：
   - 在 [service_times.cpp](../../../src/engine/core/serving/service_times.cpp) 与 [commands.cpp](../../../src/engine/tools/commands.cpp) 新增 `--collect-gaps <path>` 探测模式：遇缺口按内容去重记录 query，并以保守代理值继续推演完整条 workload，单次扫描吐出全部潜在缺口清单（正式预测模式严禁使用代理值）；
   - 在 [prediction.py](../../../src/python/prologue/host/workflow/prediction.py) 与 [replenishment.py](../../../src/python/prologue/host/acquisition/replenishment.py) 接入批缺口扫描循环，将全量缺口打包提交给 `Replenishment.groups()`。
2. **单次启动多档位批处理局部探针**：
   - 核查并完善 Attention / Copies / PrebuiltHost / 独立短通信局部探针规则：单次 NPU 容器启动与模型预热内循环测完全部批量 `queries`，只交 1 次启动税。
3. **锚点“一炉多档”低卡时建库 + 单卡装配标准化**：
   - 结合 Stage 3 的 2 锚点线性 + 有效轴建模与 [window.py](../../../src/python/prologue/integrations/frameworks/sglang/observation/window.py#L26-L85) 的 `request_groups` 排空隔离机制，将新配置训练采集收敛为“1 次多档详细 + 1 次多档宿主”的极简两端锚点建库流；固化 M1 已验的单卡分片 + 短通信探针装配路径（省 `46.5%` 卡时）。
4. **有界真机对照验证（`≤ 15,000 卡秒`）**：
   - 构造多缺口冷启动真机对照（复现 15+ 缺口场景），实测新批补采与历史串行 1-gap 补采的轮次、卡时与精度（目标：`<= 2 轮` 收敛、补采卡时降幅 `>= 5×`）；
   - 在 1 个代表多卡配置上真机验证“一炉多档锚点建库”的总卡时与盲测精度（`< 6%`），汇总全窗最终证据 `data/performance-optimization/benchmarks/final-summary.json`。

### 交接
- **输入**：Stage 3 已审代码与有界 NPU 预算；
- **交付物**：`final-summary.json`（Stage 0–4 全指标前后对比总表）、批补采与锚点建库真机证据、资源账本、最终 `src/` SHA-256 清单与全仓静态品质报告；
- **使用者**：AGY 终审、用户确认分层提交推送与窗口关闭，随后无缝进入 M3 Azure 2024 `32→128→256` 终验。

---

## 阶段演进与 Bigger-Picture Overview 记录

### 2026-11-29 — Stage 0 全局复盘

- 封存凭证由例程的盲测产出，宿主自主核验接收同一份凭证和每次独立录制。输入、部署、库和结果四项摘要分别做拒绝检查。十份误差和来源隔离与归档逐项一致，矩阵端用两份真实轻量录制确认同一封存结果被复用。
- 来源核验保留 rank 取证和联合依赖两类检查。首轮并行仍用 404.41 秒，主要开销来自大型证据索引以及跨进程交还图对象。最终由协调进程同时重建联合依赖，rank 核验只交还所需结论和时间信息。四域冷跑从 1,598.73 秒降到 172.24 秒，五份报告与归档相同，单份缓存复算 0.76–0.95 秒。
- 八域事件、动作和 token 纳秒时间一致。MoE 四 rank 离线构库实测 1,470.03 秒和 1,475.25 秒，四份模板逐字节一致。C++ 投影的 21.17 秒和 22.96 秒也产出同一图。Stage 1 优先对构库各步骤分别计时。Stage 2 用真实到达子流拆查空闲跨度和请求规模。Stage 3 使用清单中的 198 份原始录制。
- 源码、文档、数据、Release 构建和双镜像安装文件已复核。开发数据按用户裁决以实际压降交接，同时保留原始录制和正式留出。Stage 0 交付后停在阶段边界，等待 AGY 和用户审查。

### 2026-11-29 — Stage 1 全局复盘

- 主机工作流管理 rank 生命周期、并发和共用预算。框架与平台适配层负责解读原始录制和运行原生控制。核心按相同的模板定义、调用绑定及图依赖合同消费输出。跨 rank 共享的定义体保持只读，资源和验证仍按各自的调用绑定处理。
- MoE 的串行剖析将主要时间定位在 SDK 导出和原始解释。TP8 的冷启动采样将主要 C++ 开销定位在跨 rank 叶子链接。索引和预导入后，最终构建在 27.69 秒时全部 worker 就绪，TP8 全程为 51.65 秒。
- Stage 2 先测真实到达子流的事件推进、空闲跨度与控制往返。Azure TP1 32 请求子流共查询成本 731,783 次，Stage 0 模型求值合计约 0.75 秒，总墙钟约 804 秒。Stage 1 同一子流耗时 817.37 秒，逐纳秒等价。后续优先分辨事件推进与管道开销。若更换 JSON 读入器，需保留模板内容摘要、数值和字节级投影合同。
- Stage 1 的 MoE 单独构库为 363.90 秒，较 Stage 0 的 1,475.25 秒提速 4.05 倍。并跑全量回归时为 369.63 秒。速度比较保留两种运行条件，等价证明及最终构建身份随基准封存。
- 源码、文档、数据、Release 构建和双镜像 136 份安装文件已复核，消耗 0 卡秒。Stage 1 交付后停在阶段边界，等待 AGY 和用户审查。

### 2026-11-29 — Stage 2 全局复盘

- 宿主持有预测会话。核心共享已发布模板、只读选择索引和代价表，每轮建立独立的事件、依赖、控制和资源状态。适配层父进程预导入，每轮派生新 worker。单次与常驻共用控制协议，回复可携带下一轮请求。
- 原 Azure TP1 八请求剖析中，148.84／152.15 秒花在无活跃请求的区间。最终保留原生轮询次序与仿真时序，32 请求真实到达子流从 Stage 1 的 817.37 秒降至 246.02 秒。分批到达的 32、128、256 请求扩展分别为 4.77、19.46、42.84 秒，完整覆盖成本。
- PP3 就绪耗时从约 1.55 秒降至 0.60 秒，之后的活跃执行仍约 3.95 秒。两轮完整回归热跑分别为 4.34 与 4.43 秒，按裁决验收。Stage 3 用同一输入和常驻口径量化粗化的收益。
- MoE 全构库从 1,470.03 秒降到 244.04 秒，独立投影从 21.17 秒降到 10.06 秒。每 rank 的 SDK 导出约 51–55 秒，解释约 118–122 秒，四 rank 模板连接约 29 秒。Stage 3 复测这些环节，保留队列归属、作用域和原生整数端点证据。
- 八域单次、常驻 24 轮、Azure TP1 三条子流逐纳秒一致，MoE 20 项产物和独立投影逐字节一致。Stage 2 按用户与 AGY 裁决交接。M3 使用同模型、部署、请求与计时边界核查 256 请求相对真机倍数。
