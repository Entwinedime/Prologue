# Prologue Stage 0 独立工程架构规划

**规划角色** `planner-codex`  
**源码基线** `refactor/clean-architecture`，`4bd4bca`  
**交付状态** 第一轮独立规划，供后续 `spec.md` 与 `global-blueprint.md` 裁定

## 0. 执行摘要与全局架构不变量

Prologue 应保留四项能力：运行原生调度器、从独立观测提取因果结构、按物理工作定价、以整数纳秒推进闭环。支持域由框架 ABI、设备与运行时、并行拓扑、模板输入谓词、性能有效域共同限定。配置绑定、模板选择或性能查价出现缺口时，输出具体拒绝原因、已覆盖范围与首个不可判定点。只有在该轨迹完整时才发布整条流的延迟与吞吐预测。

**三个必须首先锁定的决策**

1. **图表示只承载可组合的原子执行语义。** 跨线程、流、消息与持久状态的偏序由显式边建立。粗化须同时通过边界因果与服务语义检查。耗时、采样来源和计费模型全部通过旁表或查价接口进入执行器。
2. **控制器使用同一个常驻引擎协议。** 宿主拥有进程和作业生命周期，C++ 拥有时间线及资源账本，Python Broker 拥有控制进程和原生框架调用。诊断与预测复用同一条执行路径。
3. **结构库与性能库具有各自的内容标识。** 二者通过物理工作签名与共享契约版本相接。任一成本记录都能追溯原始计时尝试、环境、特征点和独立验证结果。验证层使用公开输入和输出以及原始证据建立独立判据。

本地基线缺少指定的窗口报告，使用允许的 `archive/pre-clean-refactor` 同路径档案补读。基线与历史有实质差异：当前投影直接调用 `graph.validate()`，当前模型选择持出坐标并比较绝对误差，当前 `bounds()` 保留已声明轴的单点区间。历史 `GraphCoarsening`、有符号零偏差门槛、`ModelPool` 和 `RecordingValidation` 的具体病灶因此只作为反例。当前代码仍存在归约能力缺口、独立验证不足和特征轴完备性漏洞。基线证据见 `src/engine/core/graph/projection.cpp:260`、`src/python/prologue/host/performance/models.py:38`、`src/python/prologue/host/performance/models.py:55`。

### 0.1 依赖方向与阶段门控

```text
原生 SDK / SGLang → 观测适配 → NativeObservation → CoarseGraph → Structure Library
原生计时尝试 → ActionId + WorkKey + WorkFeatures → 拟合 → Performance Library

宿主 → 常驻引擎 → 模板实例化 → 原子图
                    ├→ 性能查价
                    └→ 控制 / 资源 / Timeline ←→ Python Broker ←→ 原生控制器

原始证据 + 发布物 + 执行轨迹 → 独立验证
src/shared → 各跨语言边界
```

箭头表示数据或调用方向。源码依赖中 `contracts` 独立，`graph → contracts`，`templates → graph`，`performance → WorkKey/WorkFeatures 契约`，`serving → graph + performance 窄接口`，`adapters/tools` 在外层组合。控制 IPC 的双向消息由协议定义，C++ 核心没有 Python 或 SGLang 源码依赖。Python `common` 和架构中立的集成声明位于底层，`host` 与 `verification` 在外层组合，采集 worker 可独立启动。验证产物可以作为宿主的发布门控输入。

| 阶段 | 锁定的输出 | 下游与主要风险 |
|---|---|---|
| 1 | 类型化编解码、内容标识、稳定事件引用、粗化边界和拒绝规则 | 2、3、4、5 消费。防止用时间或数组位置造因果，防止吞掉流饥饿间隙 |
| 2 | 模板层、接口闭包、谓词、资源重绑定、共享声明初版 | 3、4、6 消费。防止跨库授权扩大、按批大小硬绑和框架内部状态泄漏 |
| 3 | 单一 IPC、事件微步、资源状态机、缺口及敏感度 | 4、5、6 复用。防止同纳秒早唤醒、悬空事件和 Broker 重置污染 |
| 4 | 原始帧、时钟区间、动作身份、观测能力声明 | 5、6 消费。防止跨运行误配、丢帧和时钟外推 |
| 5 | 物理签名、特征、模型族、有效域和训练溯源 | 6 发布。防止同源验证、跨阶段混池和缺轴放行 |
| 6 | 双库构建、三类零重放采集、三柱验证、构建与公开入口 | 7 才做授权真机举证。防止配额失真、半发布和盲测泄漏 |

Stage 0 先定 `WorkKey`、动作身份和版本字段的形状。Stage 1 的图只用结构必需字段，Stage 4 写出观测证据，Stage 5 实现唯一的生产查价表。切换阶段随同迁移生产者、消费者和基于新契约的自检。新构建入口仅接受本代契约，旧窗口和 `data/` 冻结保存。

D1 由预测问题及可解耦范围约束，D2 由拓扑能力、缺口和完整发布定义，D3 由独立偏序与有界服务模型支撑，D4 由上述依赖边界约束，D5 由图、资源、时钟及存储不变量约束，D6 由裁撤重复入口与状态层落实，D7 由有界队列、预算及执行复杂度门控，D8 由版本化 ABI 与单一真源落实，D9 由三柱验证和明确拒绝域落实。只读源码证据足以裁定工程债和反例，真机端到端可信度留待 Stage 7。

## 1. 全仓逐模块裁决矩阵

矩阵覆盖指定子树的 **357 个跟踪文件**。路径按表标题展开，`{a,b}` 展开为同组文件，`.*` 覆盖同名实现与头文件。**K** = `Keep & Purify`，**M** = `Merge & Rewrite`，**D** = `Delete`。行内编号为目标 Stage。空 `__init__.py:1` 统一按其父包裁决，保留包继续使用普通包标记，内含实现的 `__init__.py` 单独列出。

### 1.1 `src/engine/`

| 当前文件与锚点 | 当前调用面及问题 | 裁决与落点 |
|---|---|---|
| `core/contracts/json_io.{hpp,cpp}:18/38`，`cpp:147,177` | CLI、图、模板及成本读入共用 `JsonValue`，内部在 yyjson 和 nlohmann 间物化，发布通过临时文件和硬链接 | **M 1**。`contracts/{codec,publication}.*` 隐藏后端，只读视图、流式输出、错误归一化各有一个入口 |
| `core/contracts/expression.*`，`cpp:33,90,116,147,178` | 张量、状态与 guard 共用运算。现有 checked 算术有价值，位置式运算树和异常跨边界 | **K 1**。保留整数代数，类型化操作及失败路径 |
| `core/contracts/{context_values.hpp,serving.*}:11/24` | Trace 和观测输入共享上下文压缩，字段名隐式决定编码。Serving 请求与事实直接入 JSON | **M 1/3**。显式上下文引用与 `contracts/serving.*` 类型 |
| `core/graph/{types,state}.*`，`types.cpp:41,79`，`state.cpp:34,65,125` | 观测、模板、执行共用资源、张量、行打包及 KV 区间。状态映射与位置编码混杂 | **K 1**。保留值语义和 checked 布局，闭合 ID、端口与状态类型 |
| `core/graph/{observation,projection}.*`，`observation.cpp:27,48,66`，`projection.cpp:105,122,232` | Ascend 事实进资源切分、LCA 归属、再出粗图。存在隐式引用和相同切点代表选择 | **M 1**。两个入口分别读事实与产图，新增 `graph/coarsening.*` 做唯一二次约简 |
| `core/graph/graph.*`，`cpp:31,175,457`，`dependency_order.hpp:12` | 图读写、布局签名、拓扑和区间验证。布局仍借原序，验证已显式走 DAG | **K 1**。图保持原子，布局与证据分开编码，验证以显式序为准 |
| `core/templates/{entries,production}.*`，`entries.cpp:17,285`，`production.cpp:29,360` | 从作用域提取闭合入口，再编译结构与观测帧。JSON 比较和 interval 位置进入下游 | **M 2**。`entries.*` 负责切面，`production.*` 自底向上编译并以摘要归一 |
| `core/templates/{interface,bindings,validation}.cpp:11/65/134` | 计算子调用接口、guard、帧闭包；由编译、选择和实例化消费 | **K 2**。接口构造保留一次，帧检查归 `validation.cpp`，绑定只解释显式槽和表达式 |
| `core/templates/{library.*,instance.cpp}`，`library.hpp:121,203,307`，`instance.cpp:269` | 定义、绑定帧、入口与实例化，同时存嫁接声明和 JSON 索引 | **M 2**。内容 ID 引用、不可变库、选中实例唯一展开入口 |
| `core/templates/{families,selection,local,supplement}`，`families.cpp:13,115,170`，`selection.cpp:140,250`，`local.cpp:37,105,158`，`supplement.cpp:296` | 家族、候选、跨库 leaf/local 导入及旧嫁接命令，多个索引以树比较或局部编号寻址 | **M 2** `families.cpp` 并入 `selection.*`，`local.cpp` 保留唯一闭合导入路径。**D 2** `supplement.cpp` 和专属声明 |
| `core/serving/{action_graphs,control,observer}.hpp`，`controller/control_peer.hpp` | 适配器、会话与 observer 的虚接口，控制帧仍传 JSON | **K 3**。保留动作供给与观测接缝，`ControlPeer` 使用 `Frame` |
| `core/serving/{session,service_times,execution_inputs}.*`，`session.cpp:44,76,92`，`service_times.cpp:33`，`execution_inputs.cpp:226` | 插图、查价、原生返回和条件时序。当前逐事件回到计划，时序输入与位置布局相关 | **M 3/5**。可暂停会话、纳秒排空、基于 `ActionId` 的条件输入，`WorkKey` 查价 |
| `core/serving/controller/{native,cpu_messages,delivery}.*`，`native.cpp:194,338,481,632`，`cpu_messages.hpp:96` | 接入原生控制，消息、通知、收发及唤醒。JSON 键、尚未消费的通知和观测句柄生存期分散 | **K 3**。类型化消息键、显式通知生命周期、共识和轮询记录 |
| `core/serving/execution/{timeline,timing,dependencies,communication}.*`，`timeline.cpp:95,252,309,374`，`dependencies.cpp:39,98,198`，`communication.cpp:78`，`observer.hpp:1` | 分块事件、资源串行、状态与跨 rank 服务。完成边界回收依靠调用方枚举和 `tails_` | **M 3**。保留分块存储，重写推进、注册和保活。**D 6** 固定图 `Timeline::replay` 及专属入口 |
| `core/serving/resources/{kv_pool,prefix_index,slot_pool,service}.*`，`kv_pool.cpp:57`，`prefix_index.cpp:106,145`，`slot_pool.cpp:16,34`，`service.hpp:1`，`{changes,observer}.hpp:1` | 原生资源调用到账本与变更观测。页生命周期与空闲队列、缓存索引和物理访问分离 | **K 3**。页状态位、事务化资源变更、带代际的绑定，保留前缀树与平台释放顺序 |
| `core/performance/{families.hpp.in,service_model,work_costs,work_features}`，`work_costs.cpp:47,75,161`，`work_features.cpp:10,59,64` | 从图作用域推断特征，以整定义和位置查表，CMake 嵌成本目录 | **M 5**。`work_features.*` 按物理原语提取，`work_costs.*` 按 `WorkKey` 查询，`service_model.*` 只验证和求值 |
| `adapters/{registry,sglang/{actions,serving,templates,workers}}.*`，`sglang/actions.cpp:121`，`serving.cpp:48`，`templates.cpp:212,335,377`，`workers.cpp:15,66,101,125` | CLI 将 SGLang 来源域、端口、拓扑和 worker 绑定接入核心。当前按删减后的环境 JSON 和临时角色字段导入 | **K 2/3** registry、动作和装配接缝。**M 2** templates/workers 使用 ABI、显式接口与重绑定证书 |
| `tools/{main.cpp,commands.*,serving.*,execution_trace.*,local_graphs.cpp}`，`commands.cpp:248,329`，`serving.cpp:32,144,204,224`，`execution_trace.cpp:20,42,62`，`local_graphs.cpp:100` | 离线编译、双套服务入口、trace 及独立局部展开可执行。trace 自有深比较上下文表 | **K 1/2** 必要的离线投影与编译。**M 3** 服务与 trace 收拢至 daemon。**D 2/6** 嫁接命令、固定回放与 `prologue_local_graphs` 专用进程，局部展开由 `query` 提供 |
| `src/engine/CMakeLists.txt:1,7,12,50,55,64` | 静态 JSON、Crypto、核心、适配器、CLI、局部图工具 | **M 1–6**。按真实依赖拆 target，保留单一 CLI 与自检，删除局部图工具目标 |

### 1.2 `src/probes/`、`src/shared/`

| 当前文件与锚点 | 当前调用面及问题 | 裁决与落点 |
|---|---|---|
| `ascend/native_calls.cpp:37,84,350,391,417,538` | 动态符号转发、运行时及驱动队列拦截、时钟及事件记录。短写使目标进程终止，符号和覆盖能力未闭合 | **M 4**。拆原生 ABI 表与共享帧写入器 |
| `ascend/runtime_timing.*`，`cpp:38,57,73,88` | 运行时与队列 mark 同步采样，共用全局锁 | **M 4**。合入线程本地缓冲及明确动作归属 |
| `ascend/thread_activity.cpp:126,364,409` | 每线程活动与每 CPU 唤醒 ring，供宿主时间补偿和固定图验证消费 | **M 4/6**。保留按线程的有界服务测量，删除全核唤醒归因链 |
| `ascend/weight_storage.cpp:11,35` | PyTorch 自定义 op 将权重重绑定到底层存储，用于分段采集执行 | **K 4**。隔离为可选采集能力，验证设备、视图形状和生命周期 |
| `ascend/{CMakeLists.txt,profiler/{CMakeLists.txt,install.sh,dumper.patch},scripts/{capture,export}.sh}` | CANN/Torch 动态库、Profiler 私有源码重编与导出脚本 | **K 4/6** CMake 及 SDK 导出入口，**M** 采集脚本与 worker 合一，**D** `profiler/` 替换安装链，留独立 SDK 导出资格门 |
| `pytorch/{CMakeLists.txt,gloo_timing.cpp}`，`cpp:48,60,86,146` | TCP 私有符号取得 Gloo 提交/完成，指针缓冲关联跨线程 | **K 4**。pin ABI 并声明覆盖条件，按 ticket 与代际关联，同步及异步后端严格区分 |
| `cost_families.json:1` | CMake 生成头与 Python `from_catalog()` 共读 | **M 2/5**。保持共享目录为唯一声明源，扩大到协议和物理签名，去掉模板 role 定价 |

### 1.3 `src/python/prologue/{common,host,workers}`

| 当前文件与锚点 | 当前调用面及问题 | 裁决与落点 |
|---|---|---|
| `__main__.py:1`，`common/{components,interfaces,io,workload}.py:7/9/13/12` | CLI 路由、组件绑定、读写、负载/内容与专家路由 | **K 1/6**。保留需求输入，IO 调统一 codec，组件声明仅在组合层消费 |
| `common/{control_peer,cost,observation}.py:16/7/18`，`observation.py:231` | JSON 行，成本身份/特征与 `WorkCatalog`，观测参数和设备时钟 | **M 3/4/5**。帧 codec、`WorkKey`、显式事实和双域时钟；保留可验证的代数 |
| `host/registry.py:15`，`host/cli/{arguments,cli}.py:8/10`，`commands/{capture,cost,library,predict,verify}.py:12/18/16/13/24` | 命令注册到各工作流，内部 CLI 分支反向渗入 worker 与诊断 | **K 6**。公开 capture、library build、predict、verify，统一退出状态 |
| `host/acquisition/{adapters,options,recording,capture}.py:8/9/12/17` | 宿主接口、原生尝试及录制发布 | **K 6**。`recording.py` 成为采集 manifest 接口，数据范围与使用量明确 |
| `host/acquisition/{budget,costs,fitting,production,replenishment,rules}.py:14/28/17/18/19/19` | 配额、投影、分片拟合、补采与例外路由；`production.py:92` 拷贝引擎 | **M 6**。配额合入 `runtime/limits.py`，生产与增量合入 `libraries/build.py`，补采为 `CapturePlan` 执行，保留类型化 `EvidenceGap` |
| `host/libraries/{increment,release,store,templates}.py:16/15/14/8` | 模板、发布记录、增量输入和资产寻址。`release.py:90` 组合多级绑定 | **M 6**。唯一 CAS 和声明式 DAG，`release.py` 只处理库对与读取 |
| `host/performance/{backends,fitting,models,registry,requirements}.py:11/12/10/12/16` | Python 拟合、目录绑定和缺口查询，`fitting.py:19,45` 按定义及 interval 汇总 | **M 5**。保留数学后端，`fitting.py` 按 `WorkKey`，`models.py` 管组验证，`registry.py` 只加载共享目录，`requirements.py` 交给引擎查价 |
| `host/runtime/{docker,limits,workspace}.py:21/66/31` | Docker/文件锁、额度轮询、二进制快照及孤儿恢复 | **M 6**。标签所有权、预留账本、文件句柄或镜像引用，删除二进制物理快照 |
| `host/workflow/{prediction,exploration,targets}.py:21/21/13`，`prediction.py:217,290,328` | 单次、resident、每作业对象嵌套及目标扫描；verification 直接使用 PredictionProcess | **M 3/6**。一个 `EngineClient` 和一个有所有权的 task runner，目标以会话复用 |
| `host/workflow/{latency,options,report}.py:8/8/6` | 指标、公开选项、探索报告 | **K 6**。统一分母、分位数定义和结果状态 |
| `workers/{capture,control,plugin,registry}.py:6/6/10/6` | 镜像入口及 SGLang 插件钩子，分别跳转框架实现 | **K 3/4/6**。worker 薄入口，插件只在结构采集装载，注册从 ABI 查能力 |

### 1.4 `src/python/prologue/integrations`

下表 `SG` 展开为 `frameworks/sglang`，`AS` 展开为 `platforms/ascend`。

| 当前文件与锚点 | 当前调用面及问题 | 裁决与落点 |
|---|---|---|
| `bindings.py:15`，`SG/abi/{contract,hooks,registry}.py:9/15/22`，`profiles/rev_4e155ecc.py:1`，两级 `abi/__init__.py:1` | 组件路由、符号和 hook 表，ABI 允许缺 revision 走默认或能力匹配 | **K 2** 路由、作用域 hook 生命周期。**M 2** 握手按确切 revision、平台和能力证明选择 profile |
| `SG/shared/{batches,calls,configuration}.py:20/13/16`，`batches.py:83,212,320` | 批次语义、动态调用、配置与历史查询装配 | **K 2** 参数和请求状态。**M 2/3** `batches/calls` 限定显式参数及状态，移除历史树 |
| `SG/shared/{selection,resources,disaggregated_calls}.py:17/13/14`，`selection.py:52,124,314`，`resources.py:166,437` | 原生分支、资源和 PD 动作供控制/观测共用，依赖源码改写、逐行探测、样本基数 | **M 2/3**。ABI 显式切点、资源状态差、类型化 `map_members` 与谓词 |
| `SG/shared/{expert_layout,kv_layout,metadata_calls,pipeline_calls}.py:11/13/15/12` | 动作、几何、状态端口及通信映射 | **K 2**。布局和实际读写留在 adapter，线协议和原语枚举来自 shared |
| `SG/control/{broker,entry,flow,native_declarations}.py:31/13/19/8` | 多 rank 合流、路由、工作上下文、CPU 声明替代 | **M 3** `broker/entry/flow` 使用统一帧、可复用 Broker、短工作描述。**K 3** native 声明的最小 capability |
| `SG/control/{pd,pipeline_signals,requests,resources,scheduler,workers}.py:16/12/21/17/55/164` | 多阶段控制、PP 消息、轮询、资源代理、原生调度与 fork | **K 3** 原生循环、资源与传输边界。**M 3** 显式 slot、消息 key、时钟、进程重置与可等待状态 |
| `SG/observation/{__init__,entry,plugin,native_session,observers,window,layout}.py:1/23/10/34/33/20/15` | 插件、运行模式、观测角色和原始事实，`native_session.py:245` 为同一会话编排多趟补偿 | **M 4**。结构录制、单一计时路径、独立真值入口。保留原生 rank 启动与确定性导出 |
| `SG/observation/{call_ports,communications,experts,kv_evidence,kv_scopes,model,pipeline,resource_history,serving,staging,tensor_transfers,worker_layout}.py:24/25/19/13/12/22/14/15/19/23/16/14` | 从模型、PP、MoE、KV、传输追踪端口、读写、设备与布局 | **K 4**。保留实际证据，统一事件 ID、时钟、端口类型与字节采样，批内任意额外状态需显式声明 |
| `SG/observation/{host_timing,model_samples,receiver_samples,scheduler_samples}.py:34/36/29/45` | 二次计时、异常截断和构造器旁路、历史原生重放 | **M 4/6**。迁至 `observation/timing.py` 与三个直驱采集器，只保留原生调用和可核对 readback |
| `SG/observation/probes/{__init__,batch_timing,model,paired_host,scheduler}.py:1/13/8/7/15` | 派发批计时、模型、配对宿主与 scheduler 探针 | **M 4/6** 批和模型映射进入原语记录器，**D** `paired_host.py` 与历史 scheduler 专用 probe |
| `SG/acquisition/{__init__,bindings,contracts,endpoints,evidence,readback,reference,sampling,target}.py:1/25/19/8/18/14/17/27/17` | 任务 launch、样本口径/读回、原始参照、证明及 host 适配 | **K 6** launch、角色布局、读回。**M 5/6** 其余归 `acquisition/{plan,collectors,evidence}.py`，以 manifest 和精确 ID 对接 |
| `SG/acquisition/{host_calls,host_samples}.py:101/216`，`recipes/{__init__,attention,models,paired_host,scheduler,services}.py:1/15/24/15/21/20` | 跨运行树配对，局部注意力、embedding、paired timing、scheduler 与服务配方 | **D 4/6** 两个启发式配对模块、paired 配方及历史 scheduler 配方。**M 6** 原生 attention、模型与服务调用归 `collectors.py` |
| `AS/{__init__,backend,placement,trace_store}.py:1/13/11/23`，`AS/abi/__init__.py:1` | SDK 数据读取、平台能力和 placement，设备与宿主使用不同校准实现 | **K 4** 能力、placement 和 SDK 整数输入。**M 4** trace_store 与 ABI 加上完整布局版本及钟域校验 |
| `AS/analysis/{boundaries,call_ports,commands,observation,queue_dependencies,spans,trace}.py:9/6/27/21/18/21/28` | 解释 SDK span、队列提交、流边及端口，输出 C++ 投影事实 | **K 4**。生产解释器继续以原始 ID 和明确证据建偏序。缺 SDK/驱动关联时记缺口 |
| `AS/host/{alignment,collectives,deployment,services}.py:13/14/10/11` | SDK/宿主切点缝合、通信履约、部署和服务识别 | **D 4** 旧跨运行 `alignment.py`。**K 4** 部署与通信识别，**M 4** 单次计时解释并入 `runtime/sampling.py` |
| `AS/reference/{checks,recording,stream_effects,work_evidence}.py:12/22/12/16` | 原生效果、参照记录、流和固定图 host replay 证据 | **K 4/6** SDK 原始对账及流证据。**D 6** 固定图专用 `HostReplay`，其余原始计时证据并入范围验证 |
| `AS/runtime/{profiling,sampling}.py:26/19`，`runtimes/pytorch/{__init__,capture,control,shared}.py:1/26/15/11` | 设备 SDK、TorchDispatch、Gloo、元数据 transport 及无卡数据代理 | **M 4** 周期时钟、probe 帧和证据粒度。**K 3/4** capture/控制边界与数据描述，禁跨进程搬运原生指针 |

### 1.5 `src/python/prologue/verification`

| 当前文件与锚点 | 当前调用面及问题 | 裁决与落点 |
|---|---|---|
| `engine.py:9,51,116,164,267`，`runner.py:9` | 公用证据读写、上下文解码、因果索引、报告与结果资格 | **K 6** 因果与报告。**M 3/6** 共用帧/上下文 codec，验证仍独立计算因果 |
| `core/{__init__,source,source_cache,source_clock,native_case,adapters}.py:1/30/13/13/24/7`，`source.py:211,330,395` | 来源审查与缓存、时钟、独立分区、同源局部模板审计 | **M 6** `core/__init__` 的实现迁至 `source.py`，保留 SDK 证据、独立分区及 SymPy。**D** `LocalTemplateEvidence` 自编译凭证路径 |
| `core/{action_identity,action_order,actions,batch_sync,connections,cpu_payloads,cpu_protocol,device_communication,graph_contents,ingress,metadata}.py:7/11/9/8/10/6/14/11/11/10/8` | 行为、rank 协议、图及数据对照 | **M 6**。归并为 `source.py` 的原始端口对账与 `structure/protocol.py` 的独立全图比较，保留必要的独立证据规则 |
| `core/{pd_payload,pd_polling,pd_prediction,protocol,resource_effects,state,state_lifetime}.py:9/6/10/6/9/12/13` | PD 负载、轮询、状态值及生命周期 | **M 6**。按控制协议与状态因果归入 `structure/{protocol,state}.py`，观测和预测各自建账 |
| `core/envelope.py:9,16,33` | 从图需求或缺口文件静态检查候选库 | **M 6**。运行真实控制器干跑并记录访问分支和查价点 |
| `fixed/{__init__,fixed_boundaries,fixed_context,fixed_graph,fixed_reference,fixed_services,fixed_timeline,host_queues}.py:1/7/17/20/20/8/11/11` | 测量约束回放、线程阻塞反推、内核唤醒归因和固定图评分 | **D 6**。把可独立证明的时序与活跃区间移入小型原生自检和 `source`，删除固定图分支与 CLI |
| `structure/{action_report,compare_actions,consumed_inputs,execution_inputs,execution_times,invocations,local_graphs,state_values,stream_queues,structure,trace_events}.py:37/16/11/13/6/12/13/9/8/20/18`，`checks/{__init__,pd_readiness,termination}.py:1/6/6` | 图读取与动作、状态、队列、就绪、终止各侧对照；现有局部展图使用单独程序 | **K 6** 独立比较与首个差异输出。**M 6** 因果归入 `structure/structure.py`，时间线/协议归 `protocol.py`，状态归 `state.py`，局部检查走引擎 `query`，三个小检查保留在共同驱动 |
| `autonomous/{autonomous,latency_metrics,schedule,seal}.py:14/14/14/11` | 注册预测、真值资格、调度比较与封存 | **K 6**。预测进程统一替换，封条独立保存，指标与轨迹分开解释 |

### 1.6 镜像、示例、文档与根配置

| 当前文件与锚点 | 当前调用面及问题 | 裁决与落点 |
|---|---|---|
| `docker/{build_inference.sh,compose/inference.yml}:1/1` | 固定官方 revision，运行有卡、控制与建模容器 | **M 6**。保留两种运行镜像的构建入口，按作业挂载明确通道与设备 |
| `docker/images/base/sglang/{Dockerfile,install_batch_invariant_ops.sh}:6/1` | 固定 CANN、Torch 与批不变算子构建 | **K 6**。变成采集构建阶段，确有上游依赖的算子按摘要固定 |
| `docker/images/{sglang/{Dockerfile,install_sglang.sh,pyproject.toml},control/Dockerfile,modeling/Dockerfile}`，`sglang/Dockerfile:20,37,43`，`control/Dockerfile:2,7`，`modeling/Dockerfile:1` | 探针和 patch 替换、全局预载、手列包文件、control 从有卡服务镜像卸载，独立 modeling 包装 | **M 4/6**。采集与 CPU 控制各自 final stage，建模工具链留构建阶段和宿主 Release 构建，容器安装同一个 wheel，**D** 重复 `sglang/pyproject.toml` 与独立 modeling 运行镜像 |
| `example/coarse_graph/{input.json,run.py,azure_workload.py,holdout.py}:1/10/27/15` | 可运行输入、CLI wrapper、真实流转换和盲测编排 | **K 6** 输入与转换。**M 6** `run.py` 精简为公开命令示范，盲测编排并入公开验证 |
| `example/coarse_graph/{matrix,prepare_matrix,acceptance,benchmark_speedup,benchmark_stage2}.py:26/14/58/56/28` | 自建案例矩阵、验收、两代吞吐测试 | **M 6** 验收与负载矩阵收敛为声明式案例及证据门。**D** 两个历史速度基准，resident 行为归自检及正式运行统计 |
| `docs/design/{architecture,templates,performance,verification,user_contract,development,engineering_constraints}.md`，分别 `:7/19/16/24/5/5/33` | 当前双库、模板、语义、验证、公开输入、构建与依赖规则 | **K 1–6**。由对应阶段更新规范，§6.5 列同步范围。`development.md:66` 去除已裁撤命令 |
| 根 `CMakeLists.txt:1`、`pyproject.toml:1,11,35`、`.gitmodules:1`、`.dockerignore:1`、`.gitignore:1`、`.clang-format:1`、`README.md:1`、`LICENSE:1` | 核心构建、Python 包和插件、固定 submodule、范围约束、公开说明及许可 | **M 1/6** 目标和资源打包、镜像构建上下文与 README；新增单一自检调用。**K 6** revision 固定、格式和许可。vendored yyjson 作为私有 codec 后端 |

## 2. Stage 1 基础契约与原子粗图

### 2.1 编解码、身份与发布

`JsonValue` 当前可包 nlohmann 或 yyjson，`materialize()` 在深层构造另一棵树，`parse_json` 与 `JsonFile` 路径使用相异表示。模板与性能继续采用 `std::map<json,…>`。`ActionLayout` 的资源、作用域、端口采用隐式位置记录，位置映射会跨进 measured inputs。典型路径见 `contracts/json_io.hpp:18`、`contracts/json_io.cpp:38,128,147`、`graph/graph.cpp:175,229,239,250`、`templates/production.cpp:366`、`performance/work_costs.cpp:88`。以下 C++ 路径相对 `src/engine/core/`。

```cpp
// contracts/error.hpp, contracts/codec.hpp, contracts/publication.hpp
enum class Errc {
  invalid_schema, unsupported_version, invalid_reference, cycle,
  overflow, invalid_operand, budget_exhausted, io, conflict,
  unsupported_abi, template_gap, cost_gap, out_of_envelope,
  incomplete_evidence, cancelled, stalled
};
struct Error {
  Errc code;
  std::string path;     // RFC 6901 pointer or typed operation path
  std::string detail;
};
template<class T> using Result = std::expected<T, Error>;
struct ContentId { std::array<std::byte, 32> sha256; };

Result<JsonDocument> parse_json(std::span<const std::byte>, DecodeLimits);
Result<JsonDocument> read_json(const std::filesystem::path&, DecodeLimits);
template<class T> Result<T> decode(JsonView, DecodeContext&);
template<class T> Result<void> encode(const T&, JsonWriter&);
template<class T> Result<ContentId> content_id(SchemaId, const T&);

enum class Published { created, already_present };
Result<Published> publish_once(
    const std::filesystem::path&, const ContentId&, ByteSource&);
```

`JsonDocument` 唯一持有底层缓冲及解析文档，`JsonView` 借用且禁止越过文档生命期。保留一个 yyjson 私有后端，领域结构持有类型化字段。兼容迁移期间的单一异常捕获位于 CLI/IPC 边界，输出结构化错误，容器分配失败关闭会话并使未提交变更失效。新解码拒绝未知字段、重复 key、非 UTF-8、非有限数、有符号整数越界、超出 `DecodeLimits` 的输入和悬空引用。

规范对象按 UTF-8 字节序排序字段，数字 `i64` 使用无前导零十进制，字符串使用固定最小转义，带语义的数组保留顺序，集合先按类型键排序去重。需要精确浮点的系数编码为 16 位小写 IEEE-754 binary64 位串，用 schema 限定，读取时拒绝非有限和负零。摘要为 `SHA256(schema_id || NUL || canonical_bytes)`。运行时哈希索引只比固定宽度摘要，已存在的同摘要对象经规范字节或重算摘要核查，冲突拒绝。发布使用同目录唯一临时文件，循环写入、同步文件、验证摘要、`link` 或 `RENAME_NOREPLACE`、同步父目录。相同内容可确定性重试，已有不同内容报冲突。现有硬链接发布提供可复用的起点。`contracts/json_io.cpp:161,193,207`。

`Expression::evaluate(const Parameters&) -> Result<int64_t>` 保留 checked add/mul，`floor_div` 向下取整，`mod` 与除数同号，零分母及 `INT64_MIN / -1` 拒绝。形状再验证非负、边界乘积和总字节。多元运算固定左折叠顺序，常量化简须保持所有本应触发的错误。现有实现已有大部分算术防护。`contracts/expression.cpp:33,47,57,116,147,178`。

`ActionLayout` 为 `{layout_id,resources,scopes,events,ports,work}`。条目均为对象，`port` 含 `event_id,direction,use,relation` 和与 `use` 对应的 typed operand。`work` 中 `start_event` 与 `finish_event` 是 ID，读取者无需猜测槽位。上下文压缩只在 trace 使用 `context_def{id,value}` 与 `{context_ref:id}`，声明先于引用，字典按会话隔离，内容归一后比较。现有 C++ 按字段名递归和 Python 二次实现需要一起替换。`contracts/context_values.hpp:13,28,51`、`src/engine/tools/execution_trace.cpp:20,42`、`src/python/prologue/verification/engine.py:116`。

### 2.2 当前顺序假设与目标类型

| 基线位置 | 实际假设及目标 |
|---|---|
| `graph/observation.cpp:14,27,53,66,76` | 资源、scope、span 均以数组下标寻址。父 scope 必须先出现，payload 要按局部序无重叠。改为先收 ID 索引再验证引用和树，再按显式 lane 坐标整序 |
| `graph/observation.cpp:36,43` | `lower_bound`/`upper_bound` 前提是各资源坐标有序。导入时排序并拒绝冲突重复、重叠和不完整的校准映射 |
| `graph/projection.cpp:50,82,93,122,186` | 分资源按存储位置遍历，串行事件用块偏移，非串行用 span 偏移。位置只可作为内部 dense index。显式 `LaneId` 和 `SpanId` 解耦输入排列 |
| `graph/projection.cpp:145,151,178` | 活跃栈依赖合法嵌套，同起终点按 scope 数字和 kind 排，代表证据取 `touching.front()`。改用 scope 祖先、显式语义角色以及稳定事实集合，无法区分的重复主体拒绝 |
| `graph/projection.cpp:105,260` | 复制元数据只在整体切片保留，内部切点可能令字节语义消失，同点依赖统一略过。复制要求有可验证的完整物理工作，不能证明切分归属时保持原边界或拒绝。只省略等价的 `Order` 自边 |
| `graph/projection.cpp:266` | 基线没有 `GraphCoarsening`，当前排序仅实施去重和图验证。新增约简发生在稳定切分之后 |
| `graph/graph.cpp:175,185,199,205,239,250` | `ActionLayout` 用 scope 子数组顺序和同资源同 scope 的原事件枚举顺序形成签名。改用命名调用槽与显式 lane 局部序 |
| `graph/graph.cpp:457,492,500,513` | 验证已经执行拓扑排序并检查串行直接链，事件整数当前没有被当作全局拓扑序。串行区间验证依赖该链，非串行区间显式找可达路径。目标继续保持此区别 |
| `graph/dependency_order.hpp:12`，`templates/production.cpp:17`，`serving/execution/timeline.cpp:164` | dense 索引可用于邻接、trace 映射和连续分配，后续调用者不能用索引大小推出有因果关系 |

```cpp
// graph/observation.hpp, graph/graph.hpp, graph/coarsening.hpp
struct NativeAnchor { SpanId span; LocalOrder at; };
struct GraphEvent {
  EventId id;
  ScopeId scope;
  LaneId lane;
  std::optional<LocalOrder> serial_order;
};
struct GraphWork {
  WorkId id;
  ScopeId scope;
  LaneId lane;
  EventId start, finish;
  PrimitiveId primitive;
  std::optional<CopyOperand> copy;
};
struct GraphEdge { EventId from, to; Relation relation; };
struct Projection {
  CoarseGraph graph;
  std::optional<ProjectionEvidence> evidence;
};
Result<Projection> project(const NativeObservation&, EvidenceRequest);
Result<Projection> coarsen(Projection, const BoundaryRequirements&);
Result<void> validate(const CoarseGraph&);
```

`PrimitiveId` 引用经 ABI 解释的物理工作声明。`GraphWork` 一个起点、一个终点、一个原子服务，不携带 `parts`、权重、耗时或计费模式。证据旁表包含 `EventId → native anchors`、`WorkId → raw evidence locator` 和约简证明，它由测量/验证读取。串行 lane 的 `serial_order` 空间按 lane 检查，非串行服务以独立实例锚点区分。ID 可以重新编号，语义由引用、lane、scope 和显式顺序决定。

### 2.3 双边因果三明治公理

设原始 DAG \(G=(V,E)\)，事件关系 \(u\prec v\) 当且仅当 \(G\) 中有非空有向路径。形成 DAG 的输入包括逐 lane 的显式先后关系，以及具名 `Submission`、`Signal`、消息、状态访问和数据依赖。时间戳与事件 ID 不用于推导这些边。在无权 `Order` 子关系中可以作传递归约，但保留具有提交、事件、载荷或资源副作用的带类型边，即使其两端在无标签投影上存在替代路径。

1. **固定候选。** 为同一语义动作、同一物理工作声明和同一设备流建立提交批次。核函数关联到具名 `issue_token`，每个 token 的路径显式记为 `control_enqueue → driver_acquire → driver_submit → stream_entry`。多级队列递归增加相同类型的交接。先按 lane 顺序形成候选区间，再按稳定语义键构成互不交错的候选森林。同算子的一整组为第一候选，若需子候选，按局部序中点固定二分。不同动作、跨流相遇或所有权不明的位置是硬边界。
2. **双边边界。** 一个候选连内部事件诱导子图 \(H\)，登记所有跨界入点和出点、各保留 lane 的进入/退出，以及所有端口、信号、状态区间端点和原生可查询切点 \(B\)。对每层提交链保留首个必要入队约束和最后一个影响可见完成的下界。队列共享锚点允许首尾相等，严格进度只要求驱动实际发出的命令序和串行设备消费顺序。共享 control 锚点的多个 kernel 因此可以作为同一候选。
3. **结构等价。** 替换子图仅当 \(B\) 上的带语义边及其归属保持，且对任意 \(b_i,b_j\in B\)，原图中穿过 \(H\) 的可达性等于替换图中可达性。候选所有 lane 切段均为凸区间。可比较的锚点序不得退行。等待、跨动作消息、外部状态读写、可见中间完成及其他工作对 lane 的进入，均必须当作边界。
4. **服务等价。** 在当前候选的适用域内，替换前后对所有合法入口时间和服务值给出同一可见边界时间函数。若一个设备 burst 内各工作时长为 \(d_i\)，有效发射时刻为 \(r_i\)，原完成为 \(\max_i(r_i+\sum_{j=i}^k d_j)\)，另加初始 stream 占用下界。只保留首发射与末次完成下界时，所有被省略的 max-plus 项必须由保留项在整个适用域中支配。共享 control 锚点本身无法证明该条件。例 \(r=(0,20,21)\)、\(d=(1,1,100)\)，原完成为 121，只保留首发射与末次释放得 102。此时保持内部约束或跳过合并。Stage 1 可据显式串行、同一提交释放证书或有效域内的符号不等式接受合并。单次采样的无气泡只能作为证据，不能当作适用域保证。
5. **封闭双线程交接的充要条件。** 对声明为单原子替换的交接候选，须同时满足：外部只通过 \(B\) 访问它，交接 token 一次产生一次消费，双方占用切段凸且所有独立有价工作仍能通过规定的单资源服务表达，替换保持 \(B\) 上的语义和可达矩阵，并且可见时间映射相等。由全体外部上下文可组合性可得必要性，取任一被改变的边界关系、效果或时间函数即可构造可区分的外部消费者。充分性来自将任意上下文通过相同的 \(B\) 和相同传递函数组合。常见可折叠情形是封闭、无价、无中间外部消费者的交接。会改变两条有价 lane 并发或占用的交接保留各自原子工作。

**顺序对称性与单调性。** 用稳定语义键构建候选森林和原图边界索引。单个候选的证明仅从原图、固定服务域及保护切点计算。取最外层可接受候选，失败则检查其预先固定的子候选，互不交叉的替换可交换且可复合。节点或边的输入置换只改变 dense index，因此输出同构。对固定事实、候选森林和服务域，增加保护切点只能禁用包含它的上级替换，旧分区可保持或细化。扩大适用服务域也只能使原有普遍支配条件保持或失败。修正了提交因果、算子身份或原始事实时生成新证据版本，并重新证明。这个限定避免将「增加新边可能首次建立可达性」误当作在同一证据空间内的单调性。候选证明可先用每个边界 DFS 做可复核实现，时间上界 \(O((V+E)\log V+\sum_H |B_H|(|V_H|+|E_H|))\)，外加每个候选的时间函数支配检查。首版时间检查仅实现显式同释放、零延迟交接和可由非负项逐项支配的证书，每对项比较 \(O(k^2)\)，超出证明能力保留细粒度运算。遍历内存 \(O(V+E+\max_H |B_H|^2)\)，按候选处理以避免全图闭包。

`validate()` 必拒绝重复/未定义 ID、父环或多根、lane 资源/所有者不一致、同 lane 坐标冲突、串行链缺边、工作跨未分割串行边界、非有价类别被计费、无自身载荷的物理签名、非法 `Submission` 端点、等待/状态/消息区间缺因果路径、循环图、冲突的张量行或版本、跨拟折叠边界的未保留访问。约简前后各验证一次，证明检查使用类型边和全边界接口。

### 2.4 纯 CPU 自检

`tests/cpp/contracts_graph.cpp`，CMake 目标 `prologue_core_selfcheck`，`ctest -L core` 的 Release 执行预算 `< 2s`。使用原生检查函数并在 Release 保留失败条件。固定生成种子同时打乱资源、scope、span、节点、边和 ID 编号，比较独立规范化后的图与边界可达。必测反例为共享 control 锚、多级异步交接、正反输入枚举、增加保护切点、第二 lane 外部进出、流饥饿、被重复切分的 copy、含环与错类型依赖、状态区间不可达。Codec 检查重复键、坏 UTF-8、超长/越界帧、截断、摘要向量和并发发布。表达式检查 `MIN/-1`、负除、乘加溢出与 `0 * invalid()`。

## 3. Stage 2 模板、跨语言协议声明与 SGLang 降维

### 3.1 模板引擎的五层

生产层级固定为 `Definition → Interface → Frame → Entry → Library`。定义编码参数化内部 DAG、局部名和引用。接口提取唯一的自由变量、可组合端口与状态槽。帧绑定具名调用槽、资源角色和子调用参数。入口以动作及可证 guard 建候选。库持有内容寻址对象及目标域。调用方向从库选择到绑定再实例化，结构身份证明自底向上。

**裁撤审计。** `template-evidence` 和 `supplement-template` 经 `tools/commands.cpp:248,260,347` 调 `TemplateLibrary::{evidence,supplement}`，实现位于 `core/templates/supplement.cpp:296,300`。在业务源码、Docker、示例和设计文档中，外部调用面只见 CLI 注册和 `docs/design/development.md:66` 的公开命令表。`ObservedBranch` 仍是现有帧的数据类型，应同时删除 `library.hpp:203,220,230` 和 `alternatives` 的读取、验证、选择、实例化分支，迁移合法分支到普通入口和子调用候选表。`query-template` 属真实缺口能力，由统一 `query` 接替。固定回放与局部图命令确有消费者，在 Stage 6 随调用方切换。

```cpp
struct Interface {
  ContentId id;
  std::vector<ParameterDecl> parameters;
  std::vector<PortDecl> ports;
  std::vector<ResourceSlot> resources;
  std::vector<StateSlot> state;
};
struct Definition {
  ContentId id, interface_id;
  SymbolicGraph graph;
  std::vector<ChildSlot> children;
};
struct Frame {
  ContentId definition_id;
  SlotBindings bindings;
  std::vector<NamedChildBinding> children;
};
struct Entry {
  ActionKind action;
  AbiId abi;
  BranchTag branch;
  Guard guard;
  ContentId frame_id;
};
Result<ClosedEntryGraph> EntryExtraction::extract(
    const CoarseGraph&, ScopeId, const EntrySpec&);
Result<Interface> InterfaceConstruction::build(const ClosedEntryGraph&);
Result<TemplateLibrary> TemplateCompiler::compile(
    std::span<const ClosedEntryGraph>, const AbiContract&);
Result<FamilyIndex> FamilyIndex::build(const TemplateLibrary&);
Result<SelectedEntry> TemplateSelection::select(const ActionInvocation&) const;
Result<CoarseGraph> TemplateLibrary::instantiate(
    const SelectedEntry&, const InvocationBindings&) const;
Result<ImportReceipt> import_closed(
    LibraryBuilder&, const TemplateLibrary&, ContentId entry, const SlotRemap&);
```

`EntryExtraction` 以真实直接依赖导入、导出，抽取时显式封闭跨 scope 状态。接口从已闭合图合成一次。`FamilyIndex` 以 `(AbiId,ActionKind,BranchTag,InterfaceId)` 建索引，在组内按固定 guard 顺序验证，采用约简的判定约束消除可证冲突。选择只允许一个合格的 realization。适用域重叠且实例语义不等价则报告歧义。定义和接口以完整结构摘要见等，guard 证据、物理放置和录制 ID 不进入定义摘要。`TemplateSelection::select` 缺失时返回 `TemplateGap{action,branch,interface,demand,reason}`，需求为当前调用声明，复杂 trace 按需另取。基线索引锚点为 `core/templates/{production.cpp:360,families.cpp:115,selection.cpp:140,local.cpp:158,library.hpp:307}`。

`local.cpp` 导入只允许接口闭合、引用递归存在且无环、资源槽双射、端口方向/类型/状态权限/时钟语义匹配的来源。rank、peer、接收方池、stage 局部层号通过显式角色转换；参与集合和通信方向须重验。源库不可变；接收库只引用其摘要与可复现映射，保留原始见证。导入不能扩大接收方的 ABI 动作白名单。现行按删字段的环境键和 `batch_array` 特例导入在 `src/engine/adapters/sglang/templates.cpp:377,389,413`，将随规则替换。

### 3.2 `src/shared/` 单一真源

| 文件 | 冻结的声明 |
|---|---|
| `contract.json` | `schema_version:1`，整数域、统一 `Errc` 字符串、动作/原语/资源/端口/关系/信号枚举及门限 |
| `control.schema.json` | 外层帧及各消息 `oneOf`，控制操作与所需角色、方向、阶段和回复形状 |
| `structure.schema.json` | 原生事实、粗图、条目、表达式、作用域、端口和模板对象 |
| `work.schema.json`、`cost_families.json` | 原语/工作签名、轴与单位、测量与有效域、模型族约束 |
| `evidence.schema.json`、`library.schema.json` | 动作 ID、证据/缺口、采样和两种库 manifest、发布索引 |

Schema 采用带 `const` tag 的 `oneOf` 与闭合 `required`/`additionalProperties:false`。数组 ID 引用、唯一性、DAG、状态等跨对象约束由类型验证器完成。序列化源目录按固定文件名顺序打包，包摘要进入 IPC `init`、采集 manifest 和双库。CMake 仅生成枚举、声明字段表和嵌入资源；Python wheel 打包同一组字节，由单一资源定位器加载。C++ 用编译期生成的表解析，Python 启动时根据同一表注册协议，CTest 对双方运行同一正负向量和 SHA-256 黄金向量。禁止运行时按动作字符串猜 dispatch 权限。在基线，CMake 嵌成本目录而 Python 独立寻找安装文件，控制帧由 C++ `native.cpp:338` 与 Python `control/broker.py:135,193` 分头枚举。`src/engine/CMakeLists.txt:7`、`src/python/prologue/host/performance/registry.py:112`。

### 3.3 SGLang 的显式 ABI 与 guard 合成

| 基线证据 | 目标切点 |
|---|---|
| `SG/shared/selection.py:52,90,124,151` 通过 AST 改前缀表达式、运行时 `exec`、逐行 `settrace` 取分支 | ABI 对公认可定位的 allocator/cache 输入、输出及状态差发出事实。必要的内部切点必须来自明确注册的上游回调或编译期、版本固定的薄 hook |
| `SG/control/requests.py:102` 从调用栈取 `mb_id` | 由 PP 调用入口显式传 `MicrobatchSlot`，`IngressPoll` 以协议字段传递 |
| `SG/shared/resources.py:155,166,184,437` 读 allocator 释放状态并给 PD loop 增加 `eq(members,K)` | 释放契约按实质 `noop / staged / released` 和 `released_pages` 表达，容器实现状态留在 ABI 内部。`prebuilt_*` 以显式成员规约表达循环与真实语义分支 |
| `SG/abi/registry.py:16,22`，`abi/contract.py:9`，`abi/hooks.py:15` | 保留集中解析和作用域生命周期。生产启动校验完整 revision、装载符号、签名及能力。每个 profile 的可用性经同一 CPU 契约自检后登记 |
| `src/engine/adapters/sglang/templates.cpp:155,212,335,377`，`workers.cpp:15,66,101,125` | 适配端保留实际端口/状态绑定，去掉基于未声明作用域字段的导入与角色推断。依赖 `AbiId`、接口和显式 `SlotRemap` |

```python
@dataclass(frozen=True)
class ActionFacts:
    kind: ActionKind
    site: SiteId
    branch: BranchTag
    parameters: Parameters
    state: StateEffects
    ports: tuple[PortFact, ...]
    attempt: ActionId

def select_abi(revision: str, platform: PlatformDomain,
               needs: frozenset[Capability]) -> SGLangABI: ...
def observe_call(spec: HookSpec, call: NativeCall,
                 sink: FactSink) -> NativeResult: ...
def classify(spec: ActionSpec, inputs: CallOperands,
             effects: StateEffects) -> ActionFacts: ...
def member_calls(spec: MemberRule,
                 operands: MemberOperands) -> Iterable[NamedCall]: ...
```

Guard 由 ABI 声明允许的布尔枚举、checked 整数关系、显式形状／状态函数组成。例 `released_pages == 0`、`requested_pages > free_count`、`prefix_tokens % page_size == 0`。每个分支以声明约束验证观测，生成互斥判定表。单录制结果只能登记其证实分支，未覆盖的合法分支产生缺口。PD `prebuilt_prepare/commit/result` 采用 `map_members` 或显式归约，对具名成员槽按框架顺序绑定，`members` 决定展开长度。只有真实、已证明的拓扑分叉才使用诸如 `members == 0` 的谓词。CPU 自检覆盖异长成员、不同 `members`、行重复写、候选歧义、父子参数闭包和跨 rank 重绑定。ABI 缺少可靠切点时，返回有定位的 `unsupported_abi`，由独立能力测试决定是否发布该 profile。

## 4. Stage 3 常驻仿真、资源内核与轮询敏感度

### 4.1 现状与唯一协议

当前 `serve_one` 可接 `timing` 与 `trace`，`serve_batch` 固定模板和成本资产、接收 stdin 作业序号并用磁盘目录传参，`StreamPeer` 有空 socket 时走控制 stdio 的分支。Python `PredictionPeers` 仍靠 stdin 投递批作业，`PredictionSession` 持有用于配置的 `PredictionProcess` 并为每个作业再创建对象。Broker 的 rank 合流已有工程价值。历史增长来源在 `BatchSelection.steps/admissions`，`work.preparation.replay` 再由采集配方和缺口回传放大。固定图 `replay` 是另一条确有消费者的命令。证据见 `src/engine/tools/serving.cpp:34,55,144,178,204,224`、`src/python/prologue/common/control_peer.py:16`、`host/workflow/prediction.py:156,217,260,290,328`、`SG/control/broker.py:193`、`SG/shared/selection.py:314,335`、`src/engine/core/serving/service_times.cpp:42`。

守护进程 `prologue daemon --socket <path> --store <root>` 通过私有 `AF_UNIX/SOCK_STREAM` 服务。宿主 socket 和每个 Broker 的控制连接各有独立角色，使用同一帧 codec，worker rank 内部 pipe 继续是 Broker 的私有多路输入。socket 目录 `0700`，按本地进程所有权验证，容器仅 bind mount 必要目录。帧为 **4 字节大端无符号长度 + 精确字节数的 UTF-8 JSON**。最大 payload 8 MiB，读写处理 `EINTR`、短写、EOF、非法长度。超限大资产以 CAS 内容 ID 引用，trace 分页。单连接请求序号正整数递增，每次请求恰一回复。跨消息引用只在所属会话有效。

```text
request  = {v:1, id:i64, op:tag, session?:SessionId, body:OpBody}
response = {v:1, id:i64, ok:true,  body:OpResult}
         | {v:1, id:i64, ok:false, error:{code:Errc,path:string,detail:string}}
```

| `op` | `body` → 成功回复 |
|---|---|
| `init` | `{role:"host"|"broker", contract:Digest, abi?:AbiId, nonce?:string}` → `{contract,engine_build,max_frame,capabilities}`。失败关闭连接 |
| `session_open` | `{structure:Digest,performance?:Digest,task:Digest,timing:TimingBasis,trace:"none"|"events",budget:SessionLimits}` → `{session,state:"ready",now_ns:0}`。读并钉住资产、验证 task、完成 Broker rank 配置确认 |
| `step` | `{until_ns?:i64,max_ticks:i64}` → `{state:"paused"|"done"|"gap"|"stalled",now_ns,ticks,outputs:[Output],gap?:GapId}`。限额作用在完整纳秒切点 |
| `query` | `{kind:"status"|"expand_action"|"lookup_cost", invocation?:ActionInvocation,work?:WorkPoint}` → `{kind,result}`。`expand_action` 和查价不写会话状态 |
| `trace` | `{after:i64,limit:i64}` → `{records:[TraceRecord],next:i64,eof:bool}`。cursor 是 trace 序号 |
| `execution_inputs` | `{after:i64,limit:i64}` → `{records:[ActionInput],next:i64,eof:bool}`。按稳定动作 ID 返回，供来源结构对照消费 |
| `gap_scan` | `{until_ns?:i64,max_ticks:i64,after:i64,limit:i64}` → `{same_step_status,gaps:[Gap],next:i64}`。执行与 `step` 共用内核，在首个不可继续缺口处停住 |
| `session_close` | `{reason:"done"|"cancelled"|"gap"}` → `{status,receipt:Digest}`。释放 rank 世界、句柄和会话资源 |
| `shutdown` | `{}` → `{closed_sessions:i64}`。仅所有者操作，先软停、落盘和回收，再断开 |

`TimingBasis` 为 `{"tag":"modeled"}`、`{"tag":"measured","inputs":Digest}` 或 `{"tag":"structural","service_ns":0}`。第三种有明确来源标记，输出访问分支和查价记录，`latency` 为空。测量条件以动作 ID 和命名边界匹配，真实值只限制其自己的可见时间输入。`Output` 为 `{request_id,token_index,finished,time_ns}`。`Gap` 为 `{id,kind,action_id,interface_id?,work_key?,features?,reason,evidence_ref?}`。前沿按 `(kind,scope-key,features)` 去重，只有首个不同缺口才在 `gap_scan` 或诊断 trace 中物化当前调用及有限个成员输入。一次执行中的总新增负载为当前变更、活跃输入和 trace 增量；全历史存于外部证据账本，动作帧不嵌入。

Broker 同一连接用 `control_batch{turn,frames:[{call_id,rank,kind,args}]}`，由引擎回 `control_result{turn,results:[{call_id,body|error}]}`。`kind` 的全集来自 shared，至少包括初始化/就绪、输入、时钟、资源、更改、提交、CPU post/wait、PP 消息、PD 通知、完成和停机。batch 以稳定 `(turn, rank, per_rank_seq)` 消歧，数组次序不制造新的依赖。注册 `PendingCall` 后只允许一次回复，停机等到 world teardown 确认，失败时退出该 session。

```cpp
Result<SessionId> Engine::open(const SessionSpec&);
Result<StepResult> ServingSession::step(const StepBudget&);
Result<QueryResult> Engine::query(const Query&);
Result<void> Engine::close(SessionId, CloseReason);
```

前置加载器在任一运行时线程、设备世界、Broker 服务线程启动前初始化纯 CPU 声明。fork 前用 Python 活跃线程和 `/proc/self/task` 双检查，子进程关闭无关 FD，仅在子进程安装 hook、初始化 rank。检查失败采用在同一协议下的显式干净进程启动路径，启动收据记录方式与原因。虚拟时钟只注入声明的框架决策读取，守护超时使用宿主单调时钟。PP 唤醒由 tuple `(world,pipeline_epoch,microbatch_slot,round)` 匹配所需 rank 集合，所需成员全部完成才在最新完成时刻公布批结果。PD 每个请求的预约、传输、元数据可见性、成功/失败通知按各自事件 gate 驱动，仍由原生框架调用非阻塞轮询；时钟推进依据就绪、已有截止时间和可排空事件。

### 4.2 资源与纳秒推进

| 组件 | 目标结构与接口 |
|---|---|
| `KvPool` | `std::vector<PageState>` 或两位位图，`FreeOrdered/FreeDeferred/Owned/Cached`，外加缓存借用计数。`allocate(span<KvDemand>) -> Result<KvAllocation>`、`free(span<PageId>,Owner) -> Result<Changes>`、`cache(span<PageId>,PrefixId) -> Result<Changes>`、`evict(span<PageId>,PrefixId) -> Result<Changes>`。校验页范围、重复页、归属、合法转换后一次提交，保留平台出页/排序策略 |
| `PrefixIndex` | 压缩 radix，page-aligned 键，节点 `{parent,token_segment,pages,children,refs,eviction_stamp}`。`match`、`insert`、`pin/unpin`、`evict` 共用代际 ID；split 保持共享前缀映射和 refs，活跃引用阻止淘汰 |
| `SlotPool` | `Free/Reserved/Bound`、owner 和 generation。`reserve() -> Result<SlotLease>`、`bind(SlotLease,RequestId)`、`release(SlotLease)`；旧 lease 失效，失败无部分操作 |
| `GraphDependencies` | 区间键为 `(address_space,pool,physical_page_or_slot,offset_range)`，值为 `initialized_version,last_writers,active_readers`。`plan_accesses(graph,bindings) -> Result<DependencyPlan>`，`commit(plan, Timeline&)`。RAW 读连最近写，WAR 新写等尚未完成的旧读，WAW 新写等相交旧写。逻辑释放撤销初始化语义，物理在途引用保留到完成 |
| `CommunicationLinks` | `(world,channel,sequence,operation)` 加消息来源和目的角色，维护要求集合、各 rank operand、post/ready/done。`arrive(key,Endpoint) -> Result<ReadyExchange>`，`finish(key,rank)`。拒绝重复、错序、签名/字节不兼容以及终止时未匹配。只对声明有序的通道建立跨交换顺序 |
| `Timeline` | 事件槽 `{generation,remaining,earliest,actual?,owners,successors}`，固定大小块，优先队列 `(ready_ns,stable_event_key)`。`EventLease hold(EventHandle,Owner)`、`Result<void> connect(...)`、`Result<void> resolve(...)`、`Result<TickResult> drain_next(optional<Ns> limit)`。待处理返回、CPU read、消息、外部 hold、观测 producer、stream 前沿都显式拥有 lease |

当前 `KvPool` 维护空闲队列，`PrefixIndex` 校验引用，`GraphDependencies` 已区分逻辑内容与在途完成，`Timeline::retain` 明列 `tails_` 与已完成命令来保活。应保留这些语义并消除对隐式保活集合的依赖。`src/engine/core/serving/resources/{kv_pool.cpp:16,prefix_index.cpp:131,slot_pool.cpp:25}`、`execution/dependencies.cpp:39,198,242`、`execution/timeline.cpp:252,309,374`、`session.cpp:34,76,91`。

推进选择最早的事件或控制期限 \(t\)。固定点排空所有 `ready_ns <= t` 的已启用事件，包括本轮释放的新零延迟节点。将本轮中的内部通知、请求完成及跨 rank 交付按稳定语义键提交，接着才唤醒该时刻的外部控制查询。由控制查询提交的同纳秒工作开启下一微步，先排空，再进行下一次读。当一个微步没有新输入、无事件进度但仍重复相同状态，报告 `stalled`。完成节点仅在全部 owners、待发送的 trace 引用、后继消费和 `pending` 生命周期均结束后回收。`observation` 记录已完成 producer 在消费时被观测，注册 producer 和 consumer 句柄，保持合法方向与代际，写出记录后解除 lease。它本身没有服务费。

### 4.3 轮询悬崖裕度

对每个非阻塞决策 \(j\)，轮询时刻 \(p_j\)，候选 readiness 事件稳定 ID \(e\)，就绪时刻 \(r_e\)，定义 \(m_{j,e}=p_j-r_e\)。`m>=0` 表示本轮可见，`m<0` 表示若就绪推迟过当前边界会转入后续轮询。报告 ready 侧最小非负值、未 ready 侧最大负值及零距离次数。对全员 gate，\(r_e=\max r_{\text{required}}\)，对任一 gate 取最小值，同时记录用于确定极值的成员。决策尚不知道的未来时刻不推动仿真，将观测登记到既有 readiness 生命周期，完成时补记差值。未完成保留 `unresolved`。

```json
{
  "gate": "pd.transfer_ready",
  "branch": "would_block",
  "poll_action_id": "action-digest",
  "readiness_id": "event-id",
  "poll_ns": 110,
  "ready_ns": 114,
  "margin_ns": -4
}
```

每个 `(gate,branch)` 更新 `PollMargins{nearest_ready,nearest_not_ready,exact_ties,unresolved}`，事件归属随极值保留，详细逐项记录需主动打开 trace。采集关闭时为一次可消除的空 observer 分支，开启只复用已有整数时钟、已有 gate 与完成回调，无新系统调用或队列扫描。基线适合插入 `controller/native.cpp:211,225,481,576,632` 与 `SG/control/pd.py:266` 的决策和通知边界。该统计揭示离散分叉距离，对整体延迟误差需要独立实测。

## 5. Stage 4–5 无锁观测与物理签名

### 5.1 当前观测缺陷

| 基线证据 | 裁决依据 |
|---|---|
| `src/probes/ascend/native_calls.cpp:37,47,84,101,391,403` | 明确区分 `handle==nullptr` 的合法默认查找与空 `name`/空解析器。当前 `std::string_view(name)` 无空 name 防护，运行时日志把中断或短写当致命异常 |
| `src/probes/ascend/runtime_timing.cpp:38,63,77,91` | 记录热路径竞争同一全局锁。已存在 TLS 可用作适配归属 |
| `src/probes/ascend/thread_activity.cpp:126,364,409`，`AS/runtime/profiling.py:49,105` | 每 CPU 唤醒 ring 叠加每线程采样，CPU 数增长直接增加映射，固定验证是主要消费方 |
| `AS/trace_store.py:219,227`，`src/probes/ascend/profiler/dumper.patch:1,14,22,38`，`docker/images/sglang/Dockerfile:20` | 裸数据按模数丢前缀以模仿 SDK 旧解析，至少缺失严格丢包证据。patch 侵入私有 DataDumper ABI 并由镜像重编 |
| `AS/trace_store.py:102,122`，`AS/runtime/profiling.py:191,216,226,377`，`common/observation.py:231,251` | 宿主固定频率和相交 offset 约束与设备分段不一致。设备 raw 映射可选端段线性外插，部分逆映射存在内部检查 |
| `AS/runtime/profiling.py:126`，`src/probes/ascend/native_calls.cpp:391,417,538`，`SG/observation/communications.py:25` | 专化监控主要是 Triton hook，原生符号范围集中在 `aclrt`/驱动/拷贝。结构侧通信语义与原生 HCCL 调用覆盖尚未闭合 |
| `SG/observation/{entry.py:14,native_session.py:245,model_samples.py:177,model_samples.py:405,receiver_samples.py:74}` | 多个补偿模式产生跨运行匹配负担。自定义异常中断模型执行，私有属性填充绕过构造器 |
| `SG/acquisition/{host_calls.py:101,host_calls.py:111,host_calls.py:126,host_samples.py:216,host_samples.py:253}`，`AS/host/alignment.py:185` | 精确树、局部子树、孤立叶子再配对，几何重合可能掩盖真正不同的调用与工作 |

### 5.2 原生记录、覆盖与观测模式

在 `src/probes/common/{frame.hpp,buffer.hpp}` 定义本地布局与线程缓冲，`AS/runtime/sampling.py` 读取同一序列声明。启动时预分配有界池；每个注册 producer 使用单生产者、单 drain 消费者的固定大小块，热路径写 TLS 活跃块，仅换块时作 release/acquire。队满记 dropped 计数及首尾缺失序号，目标服务保有原生返回值和 `errno`，该证明窗口判为 `incomplete_evidence`。退出时登记线程结束、冻结写入、排空与 footer。fork 不继承活跃记录器状态，Gloo 跨线程入口以 ticket 和世代携带来源，必要共享同步位于该 transport 私有生命周期，公共写热路径无全局锁。

原始记录固定 little-endian，文件头为 `magic[8],version:u16,endianness:u8,reserved:u8,manifest_id[32],process_id:u32`。记录头字段为 `kind:u16,flags:u16,payload_len:u32,tid:u32,clock_domain:u32,seq:u64`，随后为每 tag 声明的 payload。`call_end` 保存 `{call_id,status,end_tick,bytes}`，提交保存 `{action_cookie,issue_token,queue,stream,sqe_count}`，时钟样本保存 `{counter,raw_lo,raw_hi}`。块尾校验长度和摘要，段索引记录 `first_seq,last_seq,lost_records`。写入器循环处理 `EINTR`/短写，磁盘报错结束证据流并发出失败状态。SDK 数据仅接受有明确版本和记录边界的 SQLite 或 SDK export，原始切片只能在版本化布局、有连续序号及可核对完整性的条件下读取。

用 SDK 正式导出获得原始设备事实，queue tag 通过原生提交 token 和驱动同源证据关联。Gloo 使用有证据的符号和作用域，HCCL 的每个目标后端 build 从头文件及可解析导出生成操作者覆盖清单，验证 all-reduce、all-gather、reduce-scatter、broadcast、reduce、all-to-all/v、点对点和该 profile 实际支持的变体。记录 group/rank、实际输入输出字节、返回状态和完成标识。ACLNN/ATB 区分查询 workspace、执行、可观测的编译或初始化和冷/热签名。Triton hook 仅覆盖它实际观察到的专化。ABI 支持公开 profile 回调时优先使用，确需原生 wrapper 时做版本、符号和签名验证。没有公开记录的编译状态标记为 `unknown`，不能将第一次调用直接等同于编译。基线 `dumper.patch` 部分只服务 CPU 补偿；删除 coverage 依赖后，若该 SDK 仍无法证明跨队列归属，保留相应结构拒绝域，不复用旧的私有库覆盖安装。

从 `perf_event_open` 保留显式授权的活动线程采样，仅观测注册线程和必要的 scheduler switch，单窗口固定 ring 字节上限及 lost 检查。宿主 API 服务优先使用线程 CPU 时钟和独立明确的将服务与等待分开的进入/退出点。生产采集两种模式：

- `structure` 采集完整端口、状态、提交顺序和必要 SDK 原证据。
- `timing` 在同一显式动作入口以低扰动计时记录服务及关键限定特征，原语批探针也走此模式。真值 `latency-only` 是验证入口，进程不加载采集插件和 `LD_PRELOAD`，不输出库训练行。

### 5.3 统一计数器校准

对每个域 \(D=(host,device,clock,epoch)\)，周期记录 `(x_i,l_i,u_i)`，其中 \(x_i\) 为计数，真实 RAW 时刻 \(y_i\in[l_i,u_i]\)。不同节点的 RAW 时钟有各自 epoch；跨节点仅用可追溯消息因果和具备独立界限的时钟变换，不能比较裸 `raw_ns`。统一接口：

```python
@dataclass(frozen=True)
class ClockSample:
    domain: ClockDomain
    counter: int
    raw_lo_ns: int
    raw_hi_ns: int

def calibrate(samples: Sequence[ClockSample], limits: ClockLimits) -> ClockMap: ...
def raw_interval(mapping: ClockMap, counter: int) -> NsInterval: ...
def elapsed_interval(mapping: ClockMap, start: int, finish: int) -> NsInterval: ...
```

采集至少含窗口起止样本，周期默认一秒，超过声明 `max_counter_gap` 或精度不足时提高采样频率或缩窗口。先按 epoch 解包，只有能唯一认定的 wrap 才转换，counter 回退、重启或时钟频率域变化开启新 epoch。相邻样本 \(x_i<x_{i+1}\)，令 \(a=(x-x_i)/(x_{i+1}-x_i)\)，线性模型为 \(y=(1-a)y_i+a y_{i+1}\)。读取上下界向外取整，点估计采用有理数中点的固定舍入。持续时间共享端点变量后组合系数，公共偏移自动消去。频率的 profile 必须给出合法斜率区间 \([s_{\min},s_{\max}]\)，检查有理数约束存在整段相容解。若校准声明还包含段内二阶误差界 \(\kappa\)，增加插值误差 \(\kappa(x_{i+1}-x_i)^2/8\)；若只声明速率界，按从左右样本推出的 Lipschitz 区间交集作业务证据。拟合的中点可用于显示，证据使用保守区间。阈值为 manifest 的 `max_bracket_ns,max_counter_gap,max_clock_width_ns,slope_min,slope_max`，由设备 profile 与测量精度要求定值，并写进签名。超窗、无可行斜率、样本倒退、括区超宽、整数反演多解且无法用区间表达、区间不足以证实必需因果或服务精度时拒绝资格。偏序来自原始证据，时间区间收窄不能凭空建立依赖。

**动作身份。** `ActionId = digest(plan namespace, ABI action site, logical participant role, logical request/member IDs and progress, phase, explicitly named parent slot, per-site occurrence within that parent)`。`SampleId` 另外含 `attempt_id, work_id, replicate`。生产对齐只作 `(ActionId,WorkKey,features,layout_digest)` 精确 join，要求同一动作输入、可证布局和同一物理启动模式。相同标签但不同流计划生成不同 identity，缺失、重复或分叉分别报告。原始 CANN task 仍以同一次运行的命令和原始序号关联。结构遍历和模型构造通过正式子模块对象、正常返回和显式 `prepare/execute/readback` 完成；原生 API 若只有整模型入口，可记录完整调用或声明局部能力缺失。避免异常提前退出和 `__new__` 造对象同时消除返回、初始化和状态的不完整样本。

### 5.4 窄物理签名与如实建模

| 基线锚点 | 已见问题或历史限定 |
|---|---|
| `src/engine/core/performance/work_costs.cpp:47,88,103,126,161`，`src/python/prologue/host/performance/fitting.py:19,45,106` | 整份模板定义及 `interval` 绑定定价，结构重排影响成本可复用性 |
| `src/engine/core/performance/work_features.cpp:34,40,55,59,64,86,111` | MoE 按所有组员填 peer rows，包含本 rank。copy 路径已有 `transfer.bytes`，但仅持有 `TensorCopy` 时进入该路径，其他异步/PD 搬运须显式确认。通用参数展开会纳入容量噪声 |
| `src/python/prologue/host/performance/{models.py:38,55,65,88,backends.py:39,62,99,124,registry.py:58,82}` | 基线用坐标绝对误差，历史对称零偏差门槛与两点 `anchors()` 已不在树内。现存单轴选择、`gain` 要求内部折点、零值特征被拒和训练/计时尝试未独立分组 |
| `src/engine/core/performance/{work_costs.cpp:47,72,167,service_model.cpp:1}`，`src/python/prologue/host/performance/models.py:38` | 基线按已声明轴保存上下界。空轴或缺轴进入模型时仍缺统一签名校验；轴矩形不能证明多维联合覆盖。历史 `ModelPool` 与共享来源折数塌缩作为不可重引入的反例 |

```cpp
enum class WorkClass { compute, communicate, synchronize, copy, host };
struct PrimitiveSignature {
  WorkClass kind;
  OperationId operation;
  AbiImplementation implementation;
  DTypeSignature dtype;
  LayoutClass layout;
  AlgorithmId algorithm;
  EngineKind engine;
};
struct WorkSignature {
  PrimitiveSignature primitive;
  HardwareDomain hardware;
  Phase phase;
  std::optional<TopologyClass> topology;
  std::vector<AxisId> axes;
};
struct WorkFeatures {
  std::vector<std::pair<AxisId, std::int64_t>> coordinates;
};
struct WorkPoint { ContentId work_key; WorkFeatures features; };
Result<ServiceEstimate> CostTable::estimate(const WorkPoint&) const;
```

Python 按共享 `work.schema.json` 使用对应的不可变 dataclass `PrimitiveSignature`、`WorkSignature`、`WorkFeatures` 与 `WorkPoint`。线格式为 `{"primitive":{"kind","operation","implementation","dtype","layout","algorithm","engine"},"hardware":{...},"phase":...,"topology":...,"axes":[...]}`，特征为 `{"work_key":digest,"coordinates":{axis_id:i64}}`。`WorkKey` 等于规范签名摘要。部署中的实际 rank ID、模板路径、数组位置不参与签名；物理角色、链路类别、group size、传输协议、lane 类型、核实现及设备代际在影响物理服务时进签名或明确进入轴。

| 类别 | 物理坐标 |
|---|---|
| 计算 | 有效 query tokens、矩阵/专家工作量、精确 attention pairs。因果注意力每成员为 \(q c+q(q+1)/2\)。组内、片内专家算量以实际本地路由计 |
| 通信 | 实际收发字节、必需对端 / message 数、非本人 peer 的收发向量，按拓扑角色排序。自环若产生本地物理服务，记为相应 copy/compute |
| 同步 | 固定同步类别、参与数、必要的事件或工作提交个数。等待的虚拟时长来自图与 timeline |
| 搬运 | 实际 bytes、blocks，必要时采用方向、引擎类别与交接形态限定签名，明确区分 host/device 和 TP/PD |
| 宿主 | 原语操作次数、实际处理页、行或消息数；平台容量只在 ABI 证明扫描或分配工作确由其决定时作为对应工作轴 |

`work_features` 只从原子的物理 operand 提取。模板实例化先验证张量、路由和状态槽并绑定显式 `PrimitiveId`，然后由 `make_work_point(GraphWork, BoundOperands, HardwareDomain) -> Result<WorkPoint>` 生成查价输入。未声明/未知物理量以缺口出现。

`cost_families.json` 每族声明 `{id,work_class,required_axes,form,units,coefficient_constraints,monotone_axes}`。首批采用以下形式：

- 轴为空且 ABI 声明物理恒定的 `constant`。
- 一维 monotone piecewise linear，端点闭合且斜率非负。
- 非负启动项和 rates 的 `affine_nnls`，支持多元和超定。Attention 使用 query、pairs；通信使用字节、消息和按声明聚合的 peer 项；专家使用有效算量、活跃 expert 数及实际边界字节。
- 局部证据足够而拟合不足时，用 `exact_points` 保留测量坐标及重复分布，覆盖只限原点。

训练以独立计时尝试为原子分组，同一次尝试、配对派生或共享原始时间样本只占一组。共享只读结构来源允许出现在不同折。坐标持出时，验证点必须落在该折训练有效域内，报告无相容折而不晋级泛化模型；对高维点应专门设计独立内部见证。检验设计矩阵秩、条件数、非负约束、物理合法性与重复测量不确定度。所有候选用同一折和准入域比较，主分数采用绝对误差和明示归一化误差，有符号偏差单列并有测量噪声尺度的容忍。选择先通过物理/证据门，再比较与实际精度要求的差异，最后以更少自由度打平。不同 phase、算法、设备链路及角色的样本分开；允许结构库不同、`WorkKey` 相同的样本合并，发布并集的全部 `SampleId`、成员、尝试和各折来源。不同签名的模型共用需要声明同一物理域的复核证据或共享同一模型对象内容摘要，各自有效域和溯源仍保留；不得以共享覆盖一个已入选模型。

### 5.5 封闭有效域

```cpp
struct ConstantDomain {};
struct ExactPoints { std::vector<FeaturePoint> samples; };
struct ClosedInterval { AxisId axis; std::int64_t low, high; };
struct ConvexHull {
  std::vector<AxisId> axes;
  std::vector<FeaturePoint> vertices;
};
using ValidEnvelope =
    std::variant<ConstantDomain, ExactPoints, ClosedInterval, ConvexHull>;
Result<bool> contains(const ValidEnvelope&, const WorkSignature&, const WorkFeatures&);
```

JSON tag 为 `constant`、`exact_points`、`closed_interval`、`convex_hull`。入口首先核对完整轴集合、类型、单位与物理限制，其中零特征值为合法输入，缺字段另行拒绝。`constant` 只接受强制无轴的恒等工作以及独立资格记录。单点或退化平底的规模相关工作使用精确点，或在多次独立证据证明固定闭域且所选函数族具备合法形状时使用该闭域。单轴闭区间需要两个不同坐标以及相容模型；高维采用整数顶点及在其仿射子空间内的凸包，成员测试可用预计算的精确面约束或有理数重心证书，重复轴、缺轴和退化维度必须显式校验。凸包顶点外的角点，即使落在逐轴 min/max 内，仍为 `out_of_envelope`。`{}` 或省略 envelope 为 schema 错误。

同一有效域内服务函数在声明轴上分量单调且非负。有同签名的相容新证据时，点集合/凸包扩张包含原支持集合；模型晋级要验证旧域仍有资格。出现冲突时发布新的资格报告或缩域版本，历史发布的引用仍可复现。C++ 与 Python 采用固定运算顺序、禁 FMA、同一 round-half-to-even 黄金向量，避免数值差异推动控制分叉。当前编译选项见 `src/engine/CMakeLists.txt:51`。自检覆盖所有 tag、单点外推、平底多轴、缺轴、共线斜段、独立折归属、多元满秩/秩缺、零输入、自循环量、两种语言的数值一致性。

## 6. Stage 6 宿主、双库、直驱采集及验证

### 6.1 双库与发布

```text
store/
  objects/sha256/<first-two-hex>/<remaining-hex>
  refs/structure/<manifest-id>
  refs/performance/<manifest-id>
  refs/releases/<release-id>
  refs/captures/<capture-id>
  jobs/<job-id>/{ledger.jsonl,receipt.json}
  staging/<job-id>/
```

对象正文固定字节格式。引用文件由 `publish_once` 写入 manifest 内容 ID，引用也做摘要校验。`LibraryManifest` 为 `{schema:1,kind:"structure"|"performance",contract,abi:[AbiId],inputs:[ContentId],objects:[{role,id,bytes,media_type}],producer:{build,image?,toolchain},report:ContentId}`。结构库对象包括 `definitions,interfaces,frames,entries,bindings`，性能库对象包括 `models,envelopes,provenance,validation`。`ReleaseManifest` 为 `{schema:1,structure,performance,contract,domains,verification:[Digest]}`，发布时检查两库契约、能力有交集、模型引用完整与抽样记录来源一致。`CaptureManifest` 为 `{schema:1,plan,attempt,contract,abi,worker_roles,clock_domains,raw_objects,usage,outcome}`，只有 raw 资产和完整性证据齐备时登记为 qualified。

```python
def build_libraries(plan: BuildPlan, captures: Sequence[CaptureId],
                    store: LibraryStore, budget: Budget) -> ReleaseReceipt: ...
def put(source: BinaryIO, *, media_type: str,
        reservation: Reservation) -> ContentId: ...
def publish_ref(namespace: str, identity: ContentId,
                manifest: ContentId) -> PublishReceipt: ...
```

构建步骤为 `interpret → project → compile` 和 `collect_features → qualify → fit`，最后发布 manifest。每个纯步骤的缓存键由输入摘要、契约、工具 build ID 与规范配置组成，输出是内容对象摘要。缓存命中重验对象摘要，失配只重算相应子图。对象、证据资格和 manifest 都同步落盘，再原子发布最外层引用。崩溃留下完整但未引用对象或私有 staging，按锁保护的可达根集合清理，已有库仍可读取。当前 `LibraryStore` 已有不可变发布的基础，重写点在组合和物理快照。`src/python/prologue/host/libraries/{store.py:14,store.py:48,release.py:90}`、`host/runtime/workspace.py:31,40,51`、`host/acquisition/production.py:92`。

`Budget` 做资源预留、实际写入、提交及释放，单账本记录 `{operation,owner,resource,reserved,committed,outcome}`。`--storage-bytes` 计入任务新留存唯一对象的计费字节、未决写入预留及任务 receipt/log，已存在 CAS 内容引用和只读引擎映像不重复计入。多任务同内容 CAS 写入在短持有锁下只结算首次对象提交，作业仍单独审计自身写入。配额不足抛 `AllowanceExhausted{limit,used,requested,owner}`，已提交的对象与引用有效，未完成库不给有效发布标记。`--storage-bytes 0` 可解释地运行仅复用现有对象且没有预算内落盘的查询，并通过进程结果返回状态。二进制以已核对摘要的只读构建输出或镜像引用启动，不复制进作业目录。

`SIGTERM`/`SIGINT` handler 只设取消标志，runner 停发新工作、请求 `session_close/cancelled`、终止外部容器并等待已声明宽限期，结算账本，原子写中断 receipt。每个容器标签携带 `{project,job_uuid,role,run_nonce}`，runner 启动前记录意图，恢复先取得任务锁，按任务 ID 和 nonce 精确认领孤儿，再软停、必要时强停。随机同名容器和其他任务不属于该作业。一个进程所有者维护一个 `EngineClient` 并使用多个会话；单目标与多目标同样复用模板解析与模型索引，Broker 可按不同 topology 重建 rank 世界。现有代码中的 `kill()`、超时 wrapper 和二进制 copy 可见 `host/runtime/{limits.py:88,docker.py:21,docker.py:75}`、`host/workflow/{exploration.py:94,prediction.py:276}`。

### 6.2 三类零重放采集器

基线限制由 `SG/acquisition/recipes/scheduler.py:214,220,280,287` 和 `SG/observation/scheduler_samples.py:267,284` 串接。`WorkerDomain.dense_worker` 见 `SG/acquisition/contracts.py:54`，并用于 `recipes/attention.py:32`、`recipes/models.py:209`。历史重放和具体模型门禁由原语能力声明及世界拓扑约束取代。

```python
@dataclass(frozen=True)
class CapturePlan:
    contract: ContentId
    abi: AbiId
    kind: Literal["resource", "microflow", "operator_batch"]
    cases: tuple[ProbeCase, ...]
    world: WorldSpec
    budget: ProbeBudget

class CaptureCollector(Protocol):
    def qualify(self, plan: CapturePlan) -> CapabilityReceipt: ...
    def collect(self, plan: CapturePlan, sink: EvidenceSink,
                cancel: CancelToken) -> CaptureReceipt: ...
```

计划和结果使用统一 JSON 帧。`ProbeCase` 为 `{case_id,primitive_or_action,features,branch?,replicates,expected_roles,seed}`。结果为 `{case_id,attempt_id,action_ids,samples,raw_objects,observed_branch,coverage,outcome}`，`samples` 引用物理签名和原始时间区间。输入由 runner 通过 capability qualifier 判定，拒绝项包含 `required,available,reason`。

1. **资源和分配器原语。** `run_resource_case(spec, allocator_factory, cache_factory) -> ResourceEvidence` 通过正式构造器建立固定小页池、slot 池及真实 `RadixCache`，以 `alloc`, `free`, 插入、匹配、借用、释放和淘汰等公开动作构造局部状态，不从第零步重放请求。实例覆盖空/非空释放目标、分组释放/flush、页边界重用、命中/未命中、节点分裂、引用阻止淘汰、受保护前缀与失败回滚。独立模型以集合和前缀字节建立预期状态差，枚举已声明有限分支，不能以遍历少量输入声称覆盖未声明的内部路径。Python CPU 或原生轻量测试的已初始化运行预算 `<1s`，安装、首次 import 和真实设备适用性分别记录。
2. **正交微流锚点。** `run_anchor(plan: AnchorDesign) -> tuple[CaptureId,...]` 从独立能力轴生成少量原生流：单请求基线、预填/解码边界、异长成员和 chunk、prefix 命中与淘汰、各支持的必要 PP/PD handoff 和 TP/EP 通信。每条流从显式空状态或可复现的最短资源准备开始，分别录制结构和服务，用稳定动作身份对齐。服务点选择以设计矩阵秩、边界顶点和独立持出点为覆盖判据。每个 case 的目标是证实已声明分支或界定缺口，禁止以真实长流复刻作为补采输入。
3. **跨 rank 常驻算子批。** `run_batch(group: RankGroup, points: Sequence[WorkPoint]) -> Iterator[SampleRecord]` 按拓扑与实现构建一次真实 world 与模块，核对 rank 周期的一致 batch plan。每点独立准备参数，必要 warmup、组 barrier、执行、计时/读回，跨 rank 使用同一 case ID。注意力直接提供各成员不同的 \(q,c\) 与真实 KV 布局；可分片单算子若声明只依赖本地数据，可采真实单卡 shard 的本地 compute/copy。模拟缺 rank 的 collective、实际 PP/PD 多端传输以及 MoE 路由相互作用只能报告能力缺口。定价使用该点真实执行的 world、算法和字节，禁止把单卡数据标成目标多 rank 服务。

### 6.3 三柱验证与动态预检

| 接口 | 独立输入与通过条件 |
|---|---|
| `verify source` | 读取原始 SDK 表及原生帧、校准括区、独立观测到的端口和状态事实，采用 Python 独立分区验证 C++ 图。SymPy 有理数核验 clock 可行解、插值外界和取整。允许数值方法只提议候选解，证书必须精确复算。检查原始任务与提交计数平衡和所有拒绝项目。归并 `SourceEvidence`、`ProductionEvidence`，删除 `LocalTemplateEvidence.inspect` 的同源 C++ 重新编译自证。锚点 `core/source.py:55,211,330,336,395`、`core/source_clock.py:382,425` |
| `verify structure` | 输入源资格、原始逻辑运行和预测 trace。以动作 ID 对应边界，独立比较全图带类型因果可达、入/出边、状态版本 RAW/WAR/WAW、消息端点/载荷、KV slot、告警、请求终止以及精确缺失项。比较可达性使传递边与编号无关，匹配同时校验作用域和可见工作语义。`query expand_action` 只作局部定位及输出，一方的图由原始观测独立生成。锚点 `structure/structure.py:20,53`、`structure/local_graphs.py:53`、`engine.py:267` |
| `verify autonomous` | 封存目标负载、环境、两库与契约摘要、引擎、预测 trace/摘要和时间，之后采独立 `latency-only` 真值。保存重复次数、分布、运行选择规则和覆盖。按请求对账 TTFT、TPOT、吞吐、尾延迟及早期分叉，说明拒绝域和漂移。覆盖目标 TP/PP/PD/MoE-EP 与给定 Azure 长流；真实设备仅由 Stage 7 授权后运行。锚点 `autonomous/{seal.py:11,autonomous.py:24,latency_metrics.py:14}` |
| `verify envelope` | 用真实原生无卡控制器运行声明负载，先用 `structural` timing、`gap_scan` 和覆盖日志，按访问的作用域、分支 guard、`WorkKey`、特征点和原因输出。已完成 modeled 路径另给覆盖结果及轮询裕度。零服务干跑的可达分支与真实延迟驱动分支可能不同；每种结果标运行 basis，未访问分支只能按 ABI 声明或额外证据注明。锚点 `core/envelope.py:16,47,62` |

验证报告采用 `pass | gap | unverified | fail`，输出独立证据和最早可定位反例。`fixed/` 删除后，单事件加权 DAG 和零延迟链保留为原生时间线测试，SDK 对可见服务时长的独立比较保留在 `source`。旧内核唤醒归因及固定图条件回放不产生新的验证柱。

### 6.4 构建链与 `<5s` 确定性自检

- 根 CMake 保持 C++23，声明所需编译器特性并通过 `try_compile` 验证 `std::expected`。`prologue_contracts` 链接私有 yyjson/OpenSSL Crypto，`prologue_graph`、`prologue_templates`、`prologue_costs`、`prologue_serving`、`prologue_sglang` 单向链接。`prologue` 唯一生产执行文件。仅模型求值单元保持 `-ffp-contract=off`，警告选项沿用基线。
- `tests/cpp/contracts_graph.cpp`，`tests/cpp/{templates,serving,costs}.cpp` 由 `prologue_core_selfcheck` 和 `prologue_serving_selfcheck` 进入 CTest。serving 自检用真实页池、prefix index、slot、状态区间、零延时链和 socketpair 字节往返。增加同纳秒多完成、迟到观察句柄、反复关闭会话、重复释放、generation、错 rank、PP 部分就绪和 PD 同纳秒条件反例。
- `tests/python/test_{codec,clock,library,fit,collectors}.py` 用标准库 `unittest`，读真实 schema fixtures、真实临时目录/CAS、真实帧对端。独立期望来自纸面有理数、语义明确的小图、真实原语状态差和精确数据，不调用生产符号生成黄金值。快速套件使用小规模有理数；完整 source 验证另跑 SymPy 与 SDK 证据。完整发行画像的 SGLang CPU smoke 在控制镜像运行，性能较重的导入以及真机 probe build 不计入 `<5s` 核心运行门。
- `make selfcheck` 在预先构建 Release 树上运行 `ctest --test-dir <build> --output-on-failure -L deterministic`，包含 Python `python -m unittest discover -s tests/python` 的 CTest 注册，避免入口跑两次。锁定 CPU、解释器和冷/热口径，计总耗时；Stage 1 子集 `<2s`，Stage 6 全套 `<5s`。Release clean build、Ruff、基于 imports 的方向/环检查和 wheel 安装一致性另作构建门。

**两种运行镜像。** `capture` 固定 Ascend runtime、Torch、SGLang revision、官方 SDK 导出工具和探针库，只在结构/计时 worker 设置 prologue 预载。`control` 由独立 CPU build stage 安装相同 revision、支持的 CPU/PyTorch 依赖和同一 Prologue wheel，无设备访问及默认外网。宿主运行 Release C++，构建镜像层可提供先前 `modeling` 工具链；采集与控制镜像不以复制全仓源码拼装 Python 子包。`docker/build_inference.sh` 在构建前验证 submodule 和依赖锁，`docker/compose/inference.yml` 缩小设备/文件挂载，有确证的 SDK 权限作为采集配置。`dumper.patch`、替换安装脚本与重复的镜像内 setuptools 项目删除后，独立执行镜像启动、自检、wheel 资源摘要以及 `latency-only` 环境断言。现行镜像责任分布见 `docker/build_inference.sh:5,19`、`docker/images/{control/Dockerfile:2,sglang/Dockerfile:20,sglang/Dockerfile:37,modeling/Dockerfile:1}`。

### 6.5 公开入口与静态契约同步

示例最终展示同一小型规范流的 `capture → library build → predict → verify source/structure/autonomous`，Azure 工具仅转换用户指定输入。`verify envelope` 作为双库发布前的动态覆盖报告。公开命令必须区分使用真实服务成本、条件时序和无价结构预检的结果。

`docs/design/architecture.md` 同步 DAG、所有权与阶段门，`templates.md` 同步偏序和粗化条件、五层引用及 ABI，`performance.md` 同步签名、独立折与有效域，`verification.md` 同步三柱、盲测资格和拒绝域，`user_contract.md` 同步 CLI、manifest、配额和中断，`development.md` 同步构建、两镜像及自检，`engineering_constraints.md` 固化依赖方向、schema 变更与不变量检查。README 只链接支持的最短可运行入口。

**封板条件。** 每阶段在本地给出本阶段 `spec.md`、代码收据、Release 编译、纯 CPU 自检、受影响的生产者与消费者清单，以及独立审查的 `Must Fix = 0` 结论。Stage 7 在用户确认后，再用全新采集资产运行闭环盲测，按覆盖、误差分布、拒绝域和轮询裕度报告，没有证据支持的能力留在未证实状态。

本轮完成只读静态盘点和 Python 语法解析，未运行 Release 构建、容器或真机。粗化证明的可实现范围、CPU 自检时限、公开 SDK 的提交覆盖及两个镜像的构建闭合仍需各阶段收据验证。