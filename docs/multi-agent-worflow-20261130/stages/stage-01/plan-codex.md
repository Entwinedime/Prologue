# Prologue Stage 1 · Round 1 独立工程设计规划

**规划角色** `planner-codex`  
**基线** `refactor/clean-architecture` @ `f296662`  
**交付** Stage 1 `spec.md` 的工程输入，覆盖基础契约、原子粗图和本机 Release Runner  
**执行范围** 只读，`0 卡秒`

本规划依据 Stage 1 mandate、全局蓝图 v2.1 和 Stage 0 verdict。Stage 1 最重要的集成门是**同一提交中的生产者与消费者闭合**。新图必须能从捕获解释端进入投影、模板、实例化、成本、执行、轨迹、Python 验证和示例。所有原本由建模容器执行的 C++ 命令必须由同一套已核验的本机制品执行。蓝图 §3 和 L962–964 决定这三个切换包的完成条件。 [Stage 1 mandate](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/mandate.md) · [全局蓝图](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:615) · [Stage 0 verdict](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/verdict.md:18)

## 0. 实施边界和不变量

| 包 | Stage 1 必须交付 | 后续阶段继续承担 |
|---|---|---|
| **A · 基础契约** | `contracts/`、`graph/` 无 nlohmann 依赖。统一受检算术、严格 yyjson、自产 SHA-256、Canonical Digest v2、写一次发布、双端上下文引用 | Stage 2 移除模板与 SGLang 适配器中的 nlohmann，Stage 3 移除 serving/tools 私有桥，Stage 5 移除性能及剩余 nlohmann 构建依赖 |
| **B · 图和消费者** | 具名图、布局和轨迹，共用一种生产编码。显式局部序、Ruling 1 无损约简、`repeat_count` 穿透模板及计时。旧的领域行为通过具型边缘适配接入 | Stage 2 改模板候选和库链接。Stage 3 改控制协议和时间线微步。Stage 4 关闭固定图验证及相关探针。Stage 5 改成本键。Stage 6 移除专用局部图工具 |
| **C · 制品和 Runner** | 离线工具链独立于运行 Compose。所有 C++ 作业经哈希锁定的本地 Runner。保留本阶段实际使用的单次、批量、局部展开、条件和回放命令 | Stage 3 才替换 `serve`/`serve-batch` 双入口及控制 stdio。Stage 6 才改两运行镜像的共同打包和双库发布工作流 |

三项跨包规则：

1. **磁盘只发行一代格式。** 图、布局、execution inputs、轨迹和触及的内容地址均同批切换。边缘桥可作进程内具型转换。旧图与旧库从冻结目录原样归档，本阶段从新事实重建，旧格式输入在边界诊断拒绝。
2. **错误在变更前验证。** `Diagnostic` 是跨域错误。输入、图编辑、查价乘法和输出发布应先完成可失败检查，再提交变更。运行到后续时间边界才发现溢出时终止本次执行，作废未发布结果，保留按协议可识别的部分轨迹。
3. **源码事实与目标分开。** 现有投影已从显式边计算图拓扑，但事实读入和布局仍依赖位置。当前生产没有独立 `GraphCoarsening`。`join-observation` 有活跃生产调用，`TemplatePublication.assemble` 至少在 Stage 1 仍需保留。 [projection.cpp](/home/prologue/src/engine/core/graph/projection.cpp:260) · [graph.cpp](/home/prologue/src/engine/core/graph/graph.cpp:492) · [templates.py](/home/prologue/src/python/prologue/host/libraries/templates.py:94)

下文 `E` = `src/engine`，`P` = `src/python/prologue`，`SG` = `P/integrations/frameworks/sglang`，`AS` = `P/integrations/platforms/ascend`。表中 `{a,b}` 展开为各自文件，`.*` 只展开同名 `.hpp/.cpp`。同一文件出现在两包时，合并为一次修改。

## 1. 文件增删改与生产闭包

### 1.1 包 A

| 路径 / 操作 | 基线锚点 | 改动与闭合 |
|---|---|---|
| `E/core/contracts/{error.hpp,checked_math.hpp,sha256.hpp,sha256.cpp,json.hpp,json.cpp,canonical.hpp,canonical.cpp,publication.hpp,publication.cpp,context_values.cpp}` **Add** | `json_io.cpp:20,38,138,159,174`，`expression.cpp:33,47`，`context_values.hpp:11` | 提供结构化错误、算术、SHA、严格 codec、明确的摘要域、耐久发布和上下文对象。旧调用由净室 API 和私有边缘桥接手 |
| `E/core/contracts/json_io.{hpp,cpp}` **Delete** | `hpp:18,71,87`，`cpp:138,159,193` | 删除双 DOM `JsonValue`、旧 `JsonFile`、OpenSSL 及写入包装。所有文件和帧调用改用具型 codec 或私有桥 |
| `E/core/contracts/{expression,serving}.*`、`context_values.hpp` **Modify** | `expression.hpp:21`，`expression.cpp:82,90,116,147,178`，`serving.cpp:12,24`，`context_values.hpp:13,28,51` | 具型读写、checked 表达式和请求读取。上下文由显式定义及引用替换按位置压缩 |
| `E/legacy/json_bridge.hpp` **Add** | `E/core/templates/library.cpp:353,363`，`E/core/performance/work_costs.cpp:76` | nlohmann 剩余编译单元私有转换。提供查明的具名适配，覆盖模板头体、成本资产、控制现有字典和 CLI，详见 §2.6 |
| `E/tools/{main.cpp,commands.cpp,serving.cpp,local_graphs.cpp}` **Modify** | `main.cpp:1`，`commands.cpp:170,298,398`，`serving.cpp:55,101,122,188`，`local_graphs.cpp:75,115` | 统一文件读取、发布和外层错误。已发布 definition 地址校验与 Python 同步换域 |
| `E/core/templates/{library.hpp,library.cpp,supplement.cpp}`、`E/core/performance/{work_costs.hpp,work_costs.cpp,service_model.cpp}`、`E/core/serving/{service_times.hpp,service_times.cpp,execution_inputs.cpp}` **Modify** | `library.hpp:268,292`，`supplement.cpp:46`，`work_costs.cpp:76,139,252`，`service_model.cpp:51`，`service_times.hpp:27`，`execution_inputs.cpp:30,130` | 旧 `JsonValue` 参数换借用 `JsonView`，旧 `JsonFile` 换拥有型文档，整数和摘要走 A。现有领域层仍按原职责运行 |
| `E/core/serving/controller/{delivery,native}.cpp`、`E/core/serving/resources/service.cpp`、`E/adapters/sglang/serving.cpp` **Modify** | `delivery.cpp:20`，`native.cpp:318`，`service.cpp:37,50,120`，`serving.cpp:59,127` | 旧 JSON 参数在本 TU 先核对整数、范围和具名类型，再进纯接口 |
| `P/common/io.py` **Modify** | `:13,17,30,37,55` | 严格 JSON/JSONL、规范化摘要域、流式文件 SHA、写一次发布。读者和声明端共同切换 |
| `P/host/libraries/{release,templates,increment,store}.py` **Modify** | `release.py:60,83,132,200,215`，`templates.py:49,72`，`increment.py:62,87,101,170,190`，`store.py:66,82,88` | 定义地址读写、局部产物证据、库索引及已发布引用共同换摘要。Stage 1 保留当前增量库拓扑。§7.1 的 `ReleaseBundle` 七字段身份由独立黄金夹具锁定，实际四级清单在 Stage 6 接入 |
| `P/host/acquisition/{rules,replenishment,fitting}.py`、`P/host/workflow/prediction.py` **Modify** | `rules.py:78,93,105,198,233`，`replenishment.py:59,66,78,189,205,212,263,275,285`，`fitting.py:25,52`，`prediction.py:50,52,54` | 地址或资格比较用显式域，各 producer/reader 同时改。现有原始文件散列保持文件字节语义 |
| `P/verification/{autonomous/seal,core/source,core/source_cache,engine}.py` **Modify** | `seal.py:22,23,25,44`，`source.py:35,349,353`，`source_cache.py:21,56,64,70,94`，`engine.py:76,81,116` | 摘要比较及上下文解码换代；现行封条内容引用维持原用途 |
| `example/coarse_graph/{acceptance,benchmark_speedup,benchmark_stage2}.py` **Modify** | `acceptance.py:215`，`benchmark_speedup.py:96,284`，`benchmark_stage2.py:36–37` | 现存示例对象摘要显式选择域。`holdout.py:47,94,172`、`prepare_matrix.py:39`、`matrix.py:271` 和 `SG/observation/model_samples.py:475` 为原始字节、随机分配或实验键用途，保留其原语义 |

### 1.2 包 B

| 路径 / 操作 | 基线锚点 | 改动与调用闭合 |
|---|---|---|
| `E/core/graph/{coarsening,layout}.*`、`E/core/graph/profile.hpp` **Add** | `projection.cpp:232,269`，`graph.cpp:175`，`types.hpp:126` | 唯一 Ruling 1 内核，具名布局/全边界可达，以及封闭 capture profile、动作/工作/状态值类型 |
| `E/core/graph/{types,state,observation,graph,projection}.*`、`dependency_order.hpp` **Modify** | `types.hpp:18,126`，`state.hpp:20,64`，`observation.cpp:27,48,66,120`，`graph.cpp:31,115,317,457`，`projection.cpp:50,105,122,232`，`dependency_order.hpp:12` | 具型读写、显式-ID 和 lane、状态槽、稳定建图、独立 evidence；保留 owner、版本、通信与状态语义。邻接改为使用已建索引及显式拓扑 |
| `E/core/templates/{library.hpp,library.cpp,entries.cpp,production.cpp,instance.cpp,interface.cpp,validation.cpp}` **Modify** | `library.hpp:38,268`，`library.cpp:353`，`entries.cpp:21,285`，`production.cpp:252,259,271,331,360`，`instance.cpp:50,124,180,195,269`，`interface.cpp:30–61`，`validation.cpp:103,134` | 抽取、定义序列化、实例化和 origin 都保存单工作 `repeat_count`、完整物理声明及具名槽。接口全边界遍历共用同一图算法。候选策略、导入规则与暂存模板字段保留 |
| `E/adapters/{registry,sglang/{actions,serving,templates,workers}}.cpp` **Modify** | `registry.cpp:20`，`actions.cpp:121`，`serving.cpp:48,111,135`，`templates.cpp:150,211,222,298,307`，`workers.cpp:15,66,101,125` | 正式从具型 `CaptureEnvironment`、工作/绑定和 StateSlot 读写。私有 Legacy 进程内桥只对已登记 profile 生效 |
| `E/core/serving/{session,execution_inputs,service_times}.cpp`、`execution/{timeline,timing,dependencies,communication}.cpp`、`controller/cpu_messages.cpp` **Modify** | `session.cpp:58–63`，`execution_inputs.cpp:37,188,251`，`service_times.cpp:33`，`timeline.cpp:39,113,242`，`timing.cpp:1`，`dependencies.cpp:98,169`，`communication.cpp:78`，`cpu_messages.cpp:74–78` | layout ID、stable slot 和计时单位迁移。页面与通信现行状态机继续运行。派生 CPU service 图同样生成具名原子工作。拓扑/索引和 checked 时间使用新契约 |
| `E/core/performance/{work_costs,work_features}.cpp` **Modify** | `work_costs.cpp:161,212,237,243,252`，`work_features.cpp:38,59,64,131` | 旧计价选择返回已舍入原语 ns，在图级汇总路径受检乘一次。copy/collective 的槽与物理字段向内适配，Stage 5 才替换实际查价键 |
| `E/tools/{commands.cpp,execution_trace.hpp,execution_trace.cpp,local_graphs.cpp,serving.cpp}` **Modify** | `commands.cpp:47,170,209,214,298,338–354`，`execution_trace.cpp:42,62,77,122,203,219,235`，`local_graphs.cpp:75,95,115,123`，`serving.cpp:144,204,224` | 所有图命令、布局、轨迹和局部图 JSONL 同代。具名输出与条件解码形成往返 |
| `P/common/graph_wire.py` **Add**，`P/common/{cost,observation}.py` **Modify** | `cost.py:50,56,70,85,112`，`observation.py:206,223` | 单一严格 `read_graph/read_layout` 与类型索引，`WorkCatalog`、测量和读取端共享。创建 facts 的必需语义身份在生产边缘写明 |
| `SG/observation/{layout,worker_layout}.py`、`SG/shared/{configuration,resources,calls}.py`、`AS/analysis/{observation,boundaries,commands}.py` **Modify** | `layout.py:15,21,34`，`worker_layout.py:176,184,212`，`configuration.py:287,343`，`resources.py:375,385`，`calls.py:78,168,197`，`observation.py:151`，`boundaries.py:98`，`commands.py:383,485` | 导出 `project` 的事实加显式 ID 和 profile。消除按数组索引转移图引用的逻辑。工作上下文保持现行 Stage 2–4 所需事实 |
| `P/host/libraries/templates.py`、`P/host/acquisition/{production,costs}.py`、`SG/acquisition/{readback,evidence,host_samples,sampling}.py`、`SG/acquisition/recipes/{attention,models,scheduler}.py` **Modify** | `templates.py:53–62`，`production.py:202–231`，`costs.py:212`，`readback.py:58,64,68,165`，`evidence.py:225`，`host_samples.py:183,216`，`sampling.py:123`，`attention.py:57,115,227`，`models.py:264`，`scheduler.py:402–415` | 源图和采样以显式证据映射到 `WorkId`。重复段按有证原子样本采入，统一读回。采样切口元数据用 `native_intervals`，与原子工作字段分开 |
| `AS/host/{services,collectives}.py`、`AS/reference/{checks,recording,stream_effects,work_evidence}.py` **Modify** | `services.py:19,44,54,89,135`，`collectives.py:260`，`checks.py:81,98,208`，`recording.py:117,265,303`，`stream_effects.py:24`，`work_evidence.py:37,112,177,260` | 以具名 lane、事件、原始锚点和证据映射比对，不按 graph 工作索引推断原始 span。SDK 原始输入及既有同源校准算法仍在原处 |
| `P/verification/{engine.py,core/{source,source_clock,native_case,action_identity,action_order,actions,connections,cpu_protocol,device_communication,graph_contents,pd_payload,pd_polling,pd_prediction,protocol,resource_effects,state,state_lifetime}.py,core/__init__.py}` **Modify** | `engine.py:59,81,116,274`；依文件对应 `source:43,71,187,211`、`source_clock:82`、`native_case:99`、`action_identity:109`、`action_order:20`、`actions:15`、`connections:27`、`cpu_protocol:80`、`device_communication:31`、`graph_contents:42`、`pd_payload:21`、`pd_polling:161`、`pd_prediction:190`、`protocol:124`、`resource_effects:304`、`state:38`、`state_lifetime:48`、`__init__:230` | 统一读取 typed Graph/Trace，更新显式 ID、布局、作用域/状态与上下文引用；来源分区维持独立算法，兼验粗化输入输出证据 |
| `P/verification/structure/{execution_inputs,invocations,structure,compare_actions,local_graphs,consumed_inputs,state_values,trace_events,execution_times,stream_queues}.py`、`verification/autonomous/schedule.py` **Modify** | 依文件对应 `execution_inputs:39,83,331`、`invocations:64`、`structure:48,146`、`compare_actions:64`、`local_graphs:42,92,109`、`consumed_inputs:51`、`state_values:111`、`trace_events:138`、`execution_times:23`、`stream_queues:28,92`、`schedule:36` | `ActionLayout` 读写和条件生成、`WorkId` 服务索引、`event_bindings` 与 `state_slot`。`prologue_local_graphs` 两种产物在同一 readback 接缝换代 |
| `P/verification/fixed/{fixed_boundaries,fixed_context,fixed_graph,fixed_reference,fixed_services,host_queues}.py` **Modify** | 分别 `:105/:222/:40,163,253/:184/:27/:186` | 固定图仍在线，迁移投影证据、工作计费和 Runner。`fixed_timeline.py` 的内部加权 DAG 协议保持原布局，经已验证的稳定索引输入。Stage 4 同批删除固定图链 |

对于只传递路径或消费外层摘要而不解码图的调用者，复核在包 C 和测试门完成。`analysis/boundaries.py` 保持其原始采集重定位责任。只有输出到 C++ 与验证共同消费的 facts 才需要新公开边界。原始 SDK 数据、Probe 内部记录和历史证据无迁移。

### 1.3 包 C

下表逐路径覆盖容器派生、`--modeling-image`、`modeling_image`、前缀拼装及传递调用。替换端统一注入 `EngineRunner` 或参数 `binary` 供上层一次解析，Runner 不由 worker 模块导入执行。

| 路径 / 操作 | 基线锚点 | 替换与调用闭合 |
|---|---|---|
| `P/host/runtime/engine_runner.py` **Add** | `runtime/docker.py:42,80` | 所有本机 C++ 命令、超时和已验证制品归一 |
| `P/host/runtime/{docker,workspace,limits}.py` **Modify** | `docker.py:10,21,42,75,80`，`workspace.py:23,31,51,88`，`limits.py:53,66,88,102,113` | 删除 `ModelingCommand/ModelingProcess`、`BinarySnapshot` 拷贝。保留真实运行容器的 inspect/owner。Runner 与现有额度检查共享 deadline，正确完成软硬停序 |
| `P/host/acquisition/{production,costs,fitting,replenishment,options,capture}.py` **Modify** | `production.py:53,87,92,108,144,206,212,221,256`，`costs.py:23,25,82,127,178,203,256`，`fitting.py:14,112`，`replenishment.py:15,34,42,103`，`options.py:21,29,41,51,64`，`capture.py:111` | `project/templates/work-identities/link-templates` 等路径改为本机路径。保留 source exporter、worker 和 Docker 身份。成本任务另有 `output/prologue` 快照，同批删除。记录 `engine_binary_digest`；容器超时设置 TERM 加 5 秒宽限 |
| `P/host/cli/arguments.py`、`P/host/cli/commands/{capture,cost,library,verify,predict}.py` **Modify** | `arguments.py:29–31`，`capture.py:9,28`，`cost.py:14,15,31,35,59,78`，`library.py:9,13,22,44,72`，`verify.py:7,8,29,43,63,84,103,122,123`，`predict.py:7,19` | `modeling(parser)` 改为统一 `engine_binary(parser)`。删除 `--modeling-image`；命令确需执行器时才解析。已有 `--source-image/--control-image` 延续 |
| `P/host/workflow/{options,prediction,exploration,targets}.py` **Modify** | `options.py:12,25`，`prediction.py:120–203,220,231,245,260,293,317`，`exploration.py:14,56,60,78,94`，`targets.py:10,36,38,49` | 删除建模镜像角色和 `local_core` 双路径。使用现有本机路径拼装接缝，控制容器只保留 UDS、必要配置及 CPU 运行时。单次/批量工厂复用 Runner |
| `SG/acquisition/contracts.py`、`SG/acquisition/recipes/scheduler.py`、`P/host/libraries/templates.py` **Modify** | `contracts.py:10,239`，`scheduler.py:393,403,413,415,419`，`templates.py:53,94,132` | 采集兼容对象仅保留 `run_model` 调用签名，实为唯一 Runner。命令本机执行，采集进程入口边界不变 |
| `P/verification/{fixed/fixed_graph,structure/structure,core/envelope,autonomous/autonomous}.py` **Modify** | `fixed_graph.py:10,332–333`，`structure.py:10,48,146–149`，`envelope.py:6,46`，`autonomous.py:84–86` | 去 image 参数和报告字段，固定回放、图布局检查、条件预测与 envelope 查价共用 Runner |
| `docker/images/modeling/Dockerfile`、`docker/compose/inference.yml`、`docker/build_inference.sh` **Modify** | `Dockerfile:1,8,26,30,31,33`，`inference.yml:29,41,60–73`，`build_inference.sh:21–23` | 工具链独立离线构建，删除 Compose 中 modeling 服务。脚本明确只建两个运行服务。Stage 1 保持当前 control/source 分工，镜像共同重打包安排在后续阶段 |
| `example/coarse_graph/{run,matrix,holdout,benchmark_stage2,benchmark_speedup}.py` **Modify** | `run.py:56,59,79`，`matrix.py:162,281,349–350,426`，`holdout.py:190`，`benchmark_stage2.py:32,36,45,48`，`benchmark_speedup.py:50,350,465,473,476` | 改存 engine digest，删除建模参数和直接 `docker … /app/prologue`。旧基准中的容器／本机模式比较失去变量，Stage 1 收为单一原生模式的同结果／重用检查，整个历史基准按蓝图在 Stage 3 裁撤 |
| `README.md`、`docs/design/{development,architecture,engineering_constraints,templates,verification,user_contract}.md`、`docs/workflow.md` **Modify** | `README.md:7,13,17`，`development.md:11,16,27,33,37,66,179,241`，`architecture.md:153`，`engineering_constraints.md:91`，`templates.md:19,23`，`verification.md:94,101`，`user_contract.md:5,18`，`workflow.md:97` | 公开命令、制品门、唯一图格式及仍在线验证范围同批同步。封板蓝图和历史材料不改 |

### 1.4 测试与构建入口

| 路径 / 操作 | 基线锚点 | 改动 |
|---|---|---|
| 根 `CMakeLists.txt`、`E/CMakeLists.txt` **Modify** | 根 `:1,4,9,11`，`E:1–12,50–72` | 私有静态依赖、C++23 能力检查、三套 CTest 和便携 ELF 模式 |
| `pyproject.toml`、`P/host/cli/cli.py` **Modify** | `pyproject.toml:11,25,35`，`cli.py:10` | `verification` extra 为 scipy/sympy，`self-check` 注册。两个共享文件的发布仍按蓝图 Stage 2/5 的时间切换 |
| `P/host/cli/commands/self_check.py` **Add** | `cli.py:10` | 校验 CTest 注册和 Release 构建，实际运行确定性标签 |
| `tests/CMakeLists.txt`、`tests/stage1/{codec_digest,graph_trace}.cpp`、`tests/stage1/{codec_digest,graph_trace,native_runner}.py` **Add** | 根 `CMakeLists.txt:11` | 小型真实 C++ 检查和标准库 Python 集成驱动，三套可独立运行 |
| `tests/stage1/fixtures/{canonical-v2,release-v2,cpu-native-fixture,cpu-layout-expected,cpu-projection-cases}.json` **Add** | 蓝图 L644–652、L676–686、L902 | 固定黄金字节、独立手算边界及便携 smoke 输入。同一 fixtures 随工程树构建，运行环境不访问历史数据 |
| `tests/stage1/check_elf.py` **Add** | 蓝图 L950–954 | 读 ELF 格式、架构、动态依赖与版本的四组输出，生成机器可复核收据 |

## 2. 包 A · 基础契约

### 2.1 构建目标与错误域

根配置保留 CMake ≥3.20、`CMAKE_CXX_STANDARD 23` 且禁止语言扩展。配置时以 `check_cxx_source_compiles` 编译 `<expected>` 和 binary64 `to_chars/from_chars` 能力探针。编译成功只是可用性条件，数值符合性由 Stage 1 自检判定。

```text
prologue_yyjson [STATIC, C]
    ← PRIVATE prologue_contracts [STATIC]
                    ↑ PUBLIC prologue_graph [STATIC]
                                ↑ PUBLIC prologue_core [STATIC, existing templates/serving/performance]
                                              ↑ prologue_sglang [STATIC]
                                              ↑ prologue, prologue_local_graphs [EXECUTABLE]
```

`prologue_contracts` 内含 `serving.cpp` 的纯请求、参数契约，`prologue_graph` 只需它。yyjson include 路径只供 codec 编译，无 vendored 头出现在净室公开头。去掉 `E/CMakeLists.txt:2,53` 的 OpenSSL，`E/core/contracts/json_io.cpp:13,159` 随文件删除。工具链镜像去 `libssl-dev`。`docker/images/base/sglang/Dockerfile:30` 为采集运行环境的包依赖，需由该镜像的维护阶段裁定。`find_package(nlohmann_json 3.11 REQUIRED)` 本阶段保留，所有实际编译到旧头的 `core/sglang/tools/tests` target 各自 `PRIVATE` 链接，禁止经新目标公开接口传播。`service_model.cpp:52` 现有 `-ffp-contract=off` 继续生效。

项目 C++ target 与测试一律使用 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`。vendored C 按其自身构建规则，仍登记总构建警告。固定工具链的 CPU 门可加 `-Werror` 给项目 TU，正式收据同时保留 clean build stderr 的零警告检查。这样能分别捕获项目门和依赖告警。

```cpp
// error.hpp
enum class Errc {
  invalid_schema, invalid_reference, unsupported_version, unsupported_abi,
  overflow, cycle, io, conflict, template_gap, cost_gap,
  outside_sample_ranges, incomplete_evidence, cancelled, stalled
};
struct Diagnostic {
  Errc code;
  std::string pointer;
  std::string detail;
};
template<class T> using Result = std::expected<T, Diagnostic>;
std::string_view error_code(Errc) noexcept;

Result<std::int64_t> checked_add(std::int64_t, std::int64_t, std::string_view pointer);
Result<std::int64_t> checked_sub(std::int64_t, std::int64_t, std::string_view pointer);
Result<std::int64_t> checked_mul(std::int64_t, std::int64_t, std::string_view pointer);
Result<std::int64_t> floor_div(std::int64_t, std::int64_t, std::string_view pointer);
Result<std::int64_t> floor_mod(std::int64_t, std::int64_t, std::string_view pointer);
Result<std::size_t> checked_size(std::int64_t, std::string_view pointer);
```

默认用局部 `if (!r) return std::unexpected(r.error())` 或 `and_then`，无需传播宏。`pointer` 是 RFC 6901 JSON Pointer，键中的 `~` 和 `/` 转义。`MIN/-1` 在除和模都返回 `overflow`，除零为 `invalid_schema`。通过检查后计算商与余数，余数非零且与除数异号时商减一、余数加除数。尺寸乘积在 i64 正域逐步检查，再核对 `size_t`。表达式根据其有序操作数执行，不能用乘零、重排或提前折叠隐去此前应发生的错误。现有 `Expression` 的 checked 意图与时间线 `after()` 接缝见 `E/core/contracts/expression.cpp:33–60,116–126,178`、`E/core/serving/execution/timeline.cpp:39–41`。

运行时料件、结构和溢出错误统一由 `main` 与 `prologue_local_graphs` 顶层结构化处理。退出非零，stderr 发一条 `{"code","pointer","detail"}`，批任务在现有 receipt 失败分支承载同对象。已迁移 API 不泄漏第三方异常。仍在线的 `TemplateGap`、`CostGap` 及其可定位缺口资产由现行逻辑生成，在边缘附统一诊断。资源不足等系统异常由顶层捕获，构建不依赖成功分配诊断来认定失败。

### 2.2 严格 yyjson 与 SI-01

```cpp
// json.hpp
struct DecodeLimits {
  std::size_t max_bytes;
  std::size_t max_depth;
  std::size_t max_nodes;
  std::size_t max_string_bytes;
  std::size_t max_number_bytes;
};
class JsonDocument {
public:
  static Result<JsonDocument> parse(std::span<const std::byte>, DecodeLimits);
  static Result<JsonDocument> read(const std::filesystem::path&, DecodeLimits);

  JsonDocument(JsonDocument&&) noexcept;
  JsonDocument& operator=(JsonDocument&&) noexcept;
  ~JsonDocument();
  JsonView root() const & noexcept;
  JsonView root() const && = delete;
};
class JsonView {
public:
  JsonKind kind() const noexcept;
  Result<JsonView> require(std::string_view key) const;
  Result<std::optional<JsonView>> find(std::string_view key) const;
  Result<std::int64_t> integer() const;
  Result<double> binary64() const;
  Result<bool> boolean() const;
  Result<std::string_view> text() const;
  Result<JsonArrayView> array() const;
  Result<JsonObjectView> object() const;
};
class JsonWriter {
public:
  explicit JsonWriter(ByteSink&, EncodeLimits);
  Result<void> begin_object();
  Result<void> end_object();
  Result<void> begin_array();
  Result<void> end_array();
  Result<void> key(std::string_view);
  Result<void> value(std::string_view);
  Result<void> value(std::int64_t);
  Result<void> value(double);
  Result<void> value(bool);
  Result<void> null();
  Result<void> finish();
};
```

`JsonDocument` 拥有输入和 yyjson 树，由私有 RAII deleter 释放。`JsonView` 和迭代器可借用，不可默认构造内部节点或接受裸指针。`root() && = delete` 同时消灭基线 `JsonFile(path).root()` 的借用写法，调用端先保存 document。C++ 无法静态证明全部 `string_view` 存活。禁止将 `JsonView` 或其片段写入领域对象、缓存、异步任务及跨记录返回值，防止以删除一个重载代替寿命审计。视图只从命名文档或者其当前流记录取得，领域对象注册前拥有必要字符串或符号。

**解析顺序。**

1. 先验证原始字节长度、原始 `0x00`、严格 UTF-8 和结构深度/记录上界。轻量字节扫描只区分字符串、转义和结构分隔符，用于在 DOM 分配前限制深度。完整语法判定仍由 yyjson。文件读取 `max_bytes+1` 探测超限，JSONL 按记录计数，不先无界 `readline`。初始限制由调用合同选 profile，控制帧、trace 单行、离线大资产分别使用显式有界值，数值及字符串也各设上界。配置值作为制品能力登记，使用同一夹具验证上界与上界加一。
2. 只启用 `YYJSON_READ_NUMBER_AS_RAW`，不启用 `INSITU`、宽松 Unicode、NaN、注释或尾随值。vendored `third_party/yyjson/yyjson.h:769,779,785` 将数字保留 raw，不能据此假定已经禁止重复键。
3. **原始对象逐项查重。** `yyjson_obj_iter_*` 枚举每一对，用 `yyjson_get_str` 和 `yyjson_get_len` 读解码键，禁止 `strlen`、`obj_get` 或建 map 后才判断。按无符号 UTF-8 字节顺序排序该对象的键视图并检查相邻重复。`"é"`、`"\u00e9"` 是同键。同一遍检查键和值的 decoded NUL、Unicode scalar、界限与对象/数组形状。值中 `"\u0000"` 在解码长度内被拒，原始 NUL 在步骤 1 被拒。随后才允许类型解码器按键查询。畸形节点不会因未知字段没被访问而逃过预检。当前线性访问器与物化分支见 `E/core/contracts/json_io.cpp:63–132`。
4. raw 数字按 JSON token 完整解析。无点和指数走 i64 `from_chars`，禁止越界整数落到 double。有小数或指数走 locale-independent binary64 parser、round-to-nearest ties-to-even，要求读到 token 末尾。非零 mantissa 舍入至 0 拒绝，`0e-999` 正常为 0，`5e-324` 非零次正规数合法。把错误区分为语法和 `overflow`。工具链若不能正确解析次正规数，应采用 vendored、经过位型验证的转换路径。`as_i64` 与 `as_f64` 的交叉只接受精确可表示值。比较 `double` 的 i64 边界用精确半开区间 `[-0x1p63,0x1p63)`，避免把 `INT64_MAX` 转成 double 后误判。

Python `parse_json_bytes(data,limits)` 先做同样的字节/深度检查，`bytes.decode("utf-8", "strict")` 后显式传 `parse_int`、`parse_float`、`parse_constant`、`object_pairs_hook`。拒绝 bool 充当 i64、decoded NUL、surrogate 和未知字段，捕获错误归一为 `ContractError` 持同字段。Python `read_jsonl`、`verification/core/source.py:35`、`common/cost.py:52–53`、`verification/structure/local_graphs.py:92` 和 `verification/engine.py:76` 改从共享入口读取对应一代。SDK 自身原始协议仍由它自己的已限定解析器处理。

### 2.3 SHA-256 与 Canonical Digest v2

```cpp
// sha256.hpp
struct Digest {
  std::array<std::uint8_t, 32> bytes;
  std::string hex() const;
  static Result<Digest> from_hex(std::string_view);
  auto operator<=>(const Digest&) const = default;
};
class Sha256 {
public:
  Result<void> update(std::span<const std::byte>);
  Result<Digest> finalize();
private:
  // 8 uint32 words, one 64-byte tail, byte count, finalized state
};
Result<std::string> sha256_hex(std::span<const std::byte>);
Result<Digest> sha256_file(const std::filesystem::path&);

// canonical.hpp
enum class DigestDomain {
  template_definition, template_frame, interface, layout, action,
  primitive, work, manifest, release, build_step, shared
};
Result<void> write_canonical(JsonView, ByteSink&);
Result<Digest> canonical_digest(DigestDomain, JsonView);
```

SHA-256 采用 32 位无符号运算、64-byte block、显式 big-endian 装拆、`std::rotr`。累计 byte 长度上限 `floor(UINT64_MAX/8)`，追加前校验，尾部由一或两块填充。`finalize` 一次转态，二次 finalize 或之后 update 返回诊断。十六进制只接受 64 个小写数字或 `a..f`。使用标准压缩及填充和独立向量，避免任何外部 Crypto ABI。 [RFC 6234] (https://www.rfc-editor.org/rfc/rfc6234.html) · [FIPS 180-4](https://csrc.nist.gov/pubs/fips/180-4/upd1/final)

**Canonical Digest v2 字节规则。** 对象键以解码后的无符号 UTF-8 字节排序，数组顺序保留，集合由调用者按类型先查重排序。字符串输出原 Unicode scalar 的 UTF-8，无归一化。转义 `"`、`\` 与控制字符，五个短转义固定，其余低控制字符用小写 `\u00xx`。SI-01 已禁止 NUL 输入。整数最短精确十进制，binary64 正负零均为 `0`，确切可表示的 i64 浮点整数按 i64 输出。`to_chars`、`repr` 和 `json.dumps` 的指数表示直接进入 hash 会漂移。默认风格的最少字符也不能自行定义蓝图要求的最少有效数字。 [C++ `to_chars` 规范](https://eel.is/c++draft/charconv.to.chars) · [Canonical Digest v2](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:631)

**实现用同一精确选择规则。**

1. 对有限非整数或超 i64 的 `double` 拆位型。用整数运算表达精确值 \(v\)、与两侧相邻 binary64 的舍入中点 \(l,h\)。半开端点遵守 ties-to-even，最大有限数使用虚拟上邻 \(2^{1024}\)，最小次正规使用 0 作为前邻。
2. 以 `to_chars(...,chars_format::general)` 或 yyjson Schubfach、Python `repr` 提供指数/系数候选或上界，统一剪掉前导零和有效数字尾零。对 \(n=1,\ldots,17\) 以及与 \([l,h]\) 相交的十进制量级，求 \(10^{n-1}\le C<10^n\) 且 \(C10^e\in[l,h]\) 的受限整数区间。通过整数向内取整处理开闭端点。首个非空 \(n\) 内选与 \(v\) 最近的 \(C\)，等距选末位偶数。量级候选从边界的精确十进制数量级确定，跨十次幂同时检查两个量级。小系数至多 17 位，缩放和比较宽整数采用 C++ 私有固定容量无符号 limbs，容量根据 binary64 极限证明并写成 `static_assert`，Python 用原生整数。只有经同一规则验证的候选进入输出，候选不符使用精确结果。这样两端的**规范数值决策**由同一数学定义保证，标准库快速路径仍接受实际对拍。
3. 令 \(s=e+\mathrm{digits}(C)-1\)。当 `-4 <= s < 16` 且展开不会变成一个越界整数 token，展开定点。其余写 `[-]d[.digits]e[-]exponent`，指数无 `+`、无前导零。输入 `1e20,1e-5,0.1,1.7976931348623157e+308,5e-324` 分别发 `1e20,1e-5,0.1,1.7976931348623157e308,5e-324`。`1e16` 写 `10000000000000000`，`-2^63` 写 `-9223372036854775808`，binary64 `2^63` 保持指数表示。规范化关闭前先按相同比特判定可往返，整数与域明确后才更新哈希。

**域注册。** 固定前缀 `prologue.<name>.v2:`，`<name>` 的全集为 `template, template-frame, interface, layout, action, primitive, work, manifest, release, build-step, shared`。`ASCII(prefix) || canonical_utf8(value)` 中无 NUL。原始文件、Runner ELF 和实际收据文件用原始字节散列。Python `content_id(value, *, domain: DigestDomain)` 无默认域。模板 body 校验由 `P/host/libraries/release.py:60,83` 与 `E/tools/serving.cpp:121–125` 改为 `template`。`E/core/templates/supplement.cpp:46` 的 body key 同域。现有作业/采集计划、域选择和本地缓存键在 `build-step` 域中带明确步骤 tag，采集/资格清单用带 `kind` 的 manifest 域。预测 seal 中实际文件按 raw digest，release 快照的临时绑定摘要作为带 tag 的 build-step 证据。该桥不产生名为 `release_id` 的未来七字段对象。当前 `LibraryStore` UUID 只是现有发布目录位置，Stage 6 才迁移生产 `ReleaseBundle`。

**权威向量。** 下列正文和模板域 SHA 已在本机独立复算。

| 规范 UTF-8 正文 | SHA-256 |
|---|---|
| `{"A":1,"z":0,"é":"中","𐀀":1e-5}` | `f0b526af1c00c39772157f6238a094331865fadebb85177d27c9194aa7a3d544` |
| `[1e-5,1e-5,0.0001,1e20,10000000000000000]` | `753ecac44cb2c06ea7b92e14a3e4394fab8053ba2bd9605022b39cb2637c3854` |
| `[5e-324,2.2250738585072014e-308,1.7976931348623157e308]` | `268f54d02162d5563942c4c62ded247eb313b63b6f79483c6671491f3256bf65` |
| `[9007199254740993,9223372036854775807,-9223372036854775808,9.223372036854776e18]` | `58bef816d79ed717fac1265ab32f5703427612ac3fe7f3975926961689902f93` |
| `{"a":"A","é":"\u0001\n\t"}` | `c2d58958acd3c6242e42eb6d79f7302f09bff069c020a3cfb90bd1f1e80cf362` |

`release-v2` 夹具外层仅 `{release_id,preimage}`。预映像的七字段为 `{capture_ids,structure_id,performance_id,abi_revision,sglang_contract_digest,cost_families_digest,engine_binary_digest}`， 637 字节含 `prologue.release.v2:`，SHA `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`。相同对象误用 manifest 域得到 `bf4a0f93f33f710a84e827a4807f976960706b45fb814d8aedf7a2961be96fec`，必须拒绝。包含 `kind` 或发布后的验证收据也拒绝。 [黄金向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:640) · [MF-12 七字段](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:900)

### 2.4 表达式、发布和上下文

```cpp
Result<Expression> decode_expression(JsonView);
Result<std::int64_t> Expression::evaluate(const Parameters&) const;
Result<void> encode(const Expression&, JsonWriter&);

enum class PublishStatus { created, already_present };
Result<PublishStatus> publish_once(
    const std::filesystem::path&, Digest expected_file_bytes, ByteSource&);
```

表达式公开编码用明确 `literal`、`parameter`、`operation` tag 及 `args`，按 operator arity 校验。尚在线模板表达式语法从具型 `Expression` 在模板私有 TU 编解码。算术拒绝涉及类型、值域与路径。

发布通常从已经确定的输出 chunk 取得预期 SHA，可在一次编码流中写暂存并累计 hash，写完后通过同一 FD 重新读取验真。目标父目录用目录 FD，临时对象唯一，循环处理 `EINTR`、短写与关闭错误。完整写、审核 digest、文件 `fsync`、同卷 `linkat` 或 `renameat2(RENAME_NOREPLACE)`、父目录 `fsync`。`EEXIST` 重读已有普通对象，验证相同内容后返回幂等，否则 `conflict`。已有 symlink 拒绝。发布后目录 fsync 失败返回可重试 I/O，重试按内容判定并补同步。C++ 与 Python 保留有意可替换的任务日志/状态入口，库体、图成品和最终 trace 走写一次。基线 `E/core/contracts/json_io.cpp:177–212` 和 `P/common/io.py:37–55` 的硬链接策略可复用。

上下文定义在 trace 用 `{"kind":"context_def","id":i64,"value":ContextAtom}`，引用为 `{"context_ref":i64}`。只在 schema 指定的上下文值位置允许 tag。上下文定义值不能自引用或嵌引用。字典属于单文件/单作业，显式有界，声明在首次用前写出，重定义、未定义、跨档案引用、终止后的记录均拒绝。为避免修改所有当前逻辑环境相等比较，字典编码只在低层 frame 写出，消费者解码后仍拿有类型的原工作上下文。`ExecutionInputs` 文件同构使用 `context_definitions`，用固定窗口中的 id 及同一引用结构。当前旧字段 `context_values:[...]` 和 `kind:"context_value"` 同批移除。 [当前 trace 解码](/home/prologue/src/python/prologue/verification/engine.py:81) · [当前 execution inputs](/home/prologue/src/python/prologue/verification/structure/execution_inputs.py:331)

### 2.5 输入型值与净室边界

`CaptureEnvironment{abi_id,platform,clock_domains,topology,profile}` 和 `WorkDeclaration{category,operation,operand_bindings,physical_geometry}` 持有值。在 `profile.hpp` 以现行 ABI 的封闭结构表示 SGLang：平台保存设备、runtime、torch、设备索引，拓扑保存 rank、TP/PP/EP、层范围和角色图，profile 保存已登记模型几何、dtype/backend/load_format、cache/allocator、scheduler、KV 布局、peer/group、专家布局与所需 init/closure 事实。`NativeWorkerLayout.environment` 的 `hf_config.to_dict()` 不能直接移入净室。输入端以规范摘要保留完整配置身份，另提取已用字段 `model_type`、`architectures`、`_name_or_path`、`hidden_size`、`max_position_embeddings`、头/层/专家几何和量化声明。框架本身仍从原始配置加载模型。目标预测和库域也使用同一个 normalization 函数比较完整配置身份，避免投影时漏字段改变 `WorkerBindings` 的原有匹配。现有任一 adapter 所用字段必须有封闭具名落点，未知 profile 或无法赋予语义的必需字段返回 `unsupported_abi`。 [模型和运行环境生产](/home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py:176) · [环境消费](/home/prologue/src/engine/adapters/sglang/templates.cpp:307) · [局部 attention 几何消费](/home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/attention.py:163)

动作工作上下文分为批次成员/进度、守卫和分支、显式父槽、读/完成信号、已登记状态字段、以及当前原生调度准备事实。历史 `preparation` 此阶段只在具名 profile 值中按现行消费者传递。调用者、队列、continuation 使用已声明成员类型递归，容量/深度受解析限制。Stage 3 删除历史链，Stage 1 不改原调度判据。数据/状态/信号 operands 使用 `variant` 与具名记录，不把任意 JSON、对象指针或原始文档切片作为领域字段。

### 2.6 边缘转换与拆除计划

`E/legacy/json_bridge.hpp` 只被剩余 nlohmann 的 `.cpp` 私有包含。提供有限的 `decode_parameters`、`decode_request_list`、`decode_profile`、`encode_template_operand` 和 `write_legacy_document`。转换使用 codec writer 或明示字段赋值，禁止通用 `serialize → parse → nlohmann` 出现在图/时间热点。导入目前仍以旧领域类承载的完整模板或成本对象时，可在该 TU 一次具型转换，后续只传播 typed boundary。`JsonView` 的签名可出现于仍在迁移的下游 `.hpp`，不从其将 nlohmann 导出到净室。按 `library/instance/production + adapters` Stage 2、`serving/controller/resources + tools` Stage 3、`work_costs/work_features/service_model` Stage 5 列删除标记。`CMake` 把 nlohmann 从各私有目标撤除的最终门在 Stage 5。

## 3. 包 B · 原子图、布局和粗化

### 3.1 领域类型及入口

```cpp
struct GraphEvent {
  EventId id;
  ScopeId scope;
  ResourceId resource;
  ActionSlot owner_action;
  std::optional<LaneOrder> lane_order;
};
struct GraphWork {
  WorkId id;
  ScopeId scope;
  ResourceId resource;
  ActionSlot owner_action;
  WorkKind kind;
  EventId start, finish;
  PhysicalWork physical_work;
  std::int64_t repeat_count = 1;
};
struct GraphEdge {
  EventId source, target;
  Relation kind;
};
struct StateSlot {
  ScopeSlot owner_scope;
  StateDomain state_domain;
  std::string slot_name;
};
struct ActionLayout {
  Digest layout_id;
  std::vector<LayoutAction> actions;
  std::vector<StateSlotDeclaration> state_slots;
  std::vector<LayoutResource> resources;
  std::vector<LayoutScope> scopes;
  std::vector<LayoutEvent> events;
  std::vector<LayoutPort> ports;
  std::vector<LayoutWork> work;
  std::vector<LayoutRelation> relations;
  std::vector<LayoutStateAccess> state_accesses;
};
struct CoarseGraph {
  CaptureEnvironment environment;
  std::vector<ActionInstance> actions;
  std::vector<Resource> resources;
  std::vector<GraphScope> scopes;
  std::vector<GraphEvent> events;
  std::vector<GraphWork> work;
  std::vector<GraphEdge> edges;
  std::vector<StateSlotDeclaration> state_slots;

  Result<void> validate() const;
  Result<ActionLayout> action_layout() const;
};
struct Projection {
  CoarseGraph graph;
  std::optional<ProjectionEvidence> evidence;
};
Result<NativeObservation> decode_native_observation(JsonView);
Result<CoarseGraph> decode_coarse_graph(JsonView);
Result<Projection> project(const NativeObservation&, EvidenceRequest);
Result<Projection> coarsen(Projection, const ProtectedCuts&);
Result<void> encode(const CoarseGraph&, JsonWriter&);
```

`EventId`, `WorkId`, `SpanId`, `ResourceId`、`ScopeId` 是互异的新类型，线值非负 i64，工程实现内部可映射为 `size_t`。`ActionId` 和 `LayoutId` 是不同域的 32-byte 摘要。图内 `ActionSlot`、`ScopeSlot`、`event_slot` 是确定性的具名结构身份。事件、scope、port/work 各自持有 owner，跨动作边保留两端归属。每个端到端单一测量原语用 `repeat_count=1`。只有独立同完整点服务才能提高计数。服务记录、价格、原始测量分区和约简证书由旁表拥有。

### 3.2 一代 JSON 字段表

下表 `?` 表示可省略，`null` 只在单独列明的场景使用。数组除声明有序的成员、轴和子动作顺序外，可按任意输入顺序读取，写出按显式稳定语义键。公共输入代际统一 `schema_version:2`，字段闭合。必要条件的错误区别 `invalid_schema`、`invalid_reference`、`cycle` 或 `overflow`。

| 对象 | 完整字段和语义 |
|---|---|
| `NativeObservation` | `schema_version, environment, resources, scopes, spans, dependencies, measurements?`。所有实体先声明 `id`。`measurements` 由同一次观测提供，缺失时可以投影，要求 `--evidence` 时才必须。`NativeAnchor={span,order}` 引用实际 span 的闭区间；span 为 `{id,scope,resource,begin,end,kind,physical_work?,protocol_operand?}`。资源附 `observed,payload`。scope/依赖持与图相同语义，但事件引用使用 `NativeAnchor` |
| `CoarseGraph` | `schema_version,environment,actions,state_slots,resources,scopes,events,work,edges,evidence?`。一个根 scope。所有 ID 只在本图有效。`environment` 为 §2.5 封闭 profile。trace 嵌入图体由其 `resources`/header 声明绑定同一 environment，嵌入体不重复环境，使用固定的 typed `TraceGraphBody` schema |
| `Resource` | `id,kind,role,serial,rank,identity,binding?`。`kind=thread/stream/service`；`role`、`identity` 非空，`rank` 非负，`binding` 解析具名角色 |
| `GraphScope` | `id,slot,parent,owner_action_slot,role,site,implementation,branch_tag,parameters,constants,arguments,guards,work,bindings,ports,kv_accesses,slot_accesses,communication?,row_call?`。`parent` 只在根为 `null`，其余显式引用。参数及常量为按名 i64，具名 `arguments/guards` 使用 checked AST；`work` 为结构化动作声明/上下文，`bindings` 为具名角色、状态和 operand |
| `GraphEvent` | `id,scope,owner_action_slot,resource,lane_order?`。串行必须有唯一非负 `lane_order`，非串行禁止，存在于 scope 及资源。全局拓扑由边计算 |
| `GraphWork` | `id,scope,owner_action_slot,resource,kind,start,finish,physical_work,repeat_count?`。缺省 `1`，输出显式写正 i64。端点同资源、可达、互异、owner 相容。`kind` 为可计价 `host/device/transfer/communication/collective`，纯等待及空洞由边承载。`physical_work` 含 `{category,operation,implementation,operand_bindings,physical_geometry}`；copy 的几何具名 `{direction,dtype,element_bytes,shape,elements,bytes,operand,caller}`，与实际 shape 及乘积一致 |
| `GraphEdge` | `source,target,kind`。引用已定义事件，`kind` 为现有显式关系枚举。足够区分 dispatch、完成、状态和语义观察。集合重复、非法角色端点或自环拒绝 |
| `GraphPort` | `name,event,direction,use,relation,operand,wait?,rendezvous?`，嵌在 scope 内并由其 owner 声明。`operand` 为 tagged `none/tensor/state/signal/metadata`。`wait={resource,begin}` 只用于匹配的 host→stream wait 语义，`rendezvous` 只用于匹配通信输出。Tensor 值保留 `value,storage,version,dtype,shape,shape_rule?,writer?,allocation?,buffer?,packing?`，引用解析到类型正确的 owner |
| `StateSlot` 及访问 | 引用严格 `{owner_scope,state_domain,slot_name}`。声明为 `{state_slot,type,permissions,alias?}`，类型含 `kv/request-slot/tensor` 及已登记域。访问为 `{state_slot,kind,permission,start,finish,operand}`，operand 的 KV 记录保留 `pool,layer,slice,regions,rule?`，请求槽保留 `pool,field,members,requests,publication?`；`pool/field` 须与三元组实际绑定相符。别名显式声明、无环、不得扩大权限 |
| `ProjectionEvidence` | `{clock,window_ns,events,work_origins}`。事件项 `{event,anchors:[{span,order}],time_ns}`，未知 `time_ns:null`。工作项 `{work,native_intervals:[{span,begin,end}],certificate?}`。范围为证据，不在计价图中。保留切点消失的原始映射和证书，来源审计可独立复算。`work_spans` 的一对一假定退役 |
| `ActionLayout` | `schema_version,layout_id,actions,state_slots,resources,scopes,events,ports,work,relations,state_accesses`。actions `{action_slot,action_id,action_kind}`；resources `{slot,kind,role,serial}`；scopes `{slot,parent_scope_slot,owner_action_slot,branch_tag}`；events `{slot,scope_slot,owner_action_slot,resource_slot,lane_order?}`；ports `{name,scope_slot,owner_action_slot,event_slot,direction,use,operand,wait?,rendezvous?}`；work `{scope_slot,owner_action_slot,resource_slot,kind,start_event_slot,finish_event_slot,physical_work,repeat_count}`；relations `{from_slot,to_slot,relation}`；state accesses `{state_slot,kind,start_event_slot,finish_event_slot,permission}`。签名预映像保留 owner slot、kind、父子和语义声明，剔除 actual `action_id` 和本地 numeric `EventId` |
| `action-layouts` 输出 | `{schema_version,entries:[{source_scope,layout,event_bindings,host_tails}]}`。`event_bindings:[{event_slot,event_id}]` 为布局到本图的双射，`host_tails:[{event_slot,identity}]`；工作定界引用具名 start/finish slots。替换 `commands.cpp:209–215` 的位置版 `identity,events` |
| `ExecutionInputs` | `{schema_version,context_definitions,actors,ingress,notifications,transfers,layouts?}`。`layouts` 按 `layout_id` 唯一，动作记录引用 `layout_id`、按 slot 给窗口和服务条件，保留已声明出场顺序。通知和传输继续使用当前动作与原生 post 语义。`ExecutionInputs` 不从索引位置补全缺失的工作、状态或资源 |
| `execute` 的给定时长 | 现行 `given-timing.json` 的外层命令继续存在。v2 采用 `{schema_version,work:[{work_id,service_ns}]}`，服务为该**整项**的非负整数 ns 或未知 `null`；全部 `WorkId` 一对一。输入中出现的原子 `repeat_count` 不对它再乘一次 |

`PhysicalWork` 包括完整点的全部已知决定因子：原语类别、算法/实现、dtype/layout、执行资源类别和角色、phase、拓扑角色、实际特征轴、绑定与 geometry。可验证的算子还带稳定 `PrimitiveSignature` 描述，不完整的工作以 `unqualified` 分支具型保留，禁止参与约简。`ActionId` 按蓝图 §6.1 的 namespace、profile site、逻辑角色、成员进度向量、父槽与 occurrence 取 `action` 域。空成员也计 occurrence。构建 action 的投影与执行两端使用真实当前事实；`LayoutId` 的等同性可独立于跨运行身份验证。若本阶段只能认证结构槽而缺真实跨记录身份见证，跨记录评分应返回缺证据，不能据两个相等的局部序号称同一 `ActionId`。 [身份预映像](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:852)

### 3.3 执行轨迹记录

保留有界 JSONL。第一行为 `{kind:"header",schema_version:2,environment,...}`，`end` 只可出现一次且终结文件。下表列 `kind` 之外的字段。未列字段拒绝，轨迹 `time_ns` 非负 i64。同一记录内图本地 `EventId` 与跨图 timeline `EventId` 由具型 `event_bindings` 区别。图首次插入前写出必要的定义，未关联图的通知、资源或控制边界通过 `event_def` 注册。时间相同仍保留实际记录顺序。

| `kind` | 字段 |
|---|---|
| `header`、`end` | `header` 含 `schema_version,environment`，`end` 无附加字段。若可验证的运行上下文来自多个参与者，header 声明对应域集合，嵌入图按 `environment_id` 引用 |
| `context_def`、`event_def` | 分别为 `id,value` 与 `event,group?,role` |
| `graph` | `time_ns,graph,event_bindings,services`。`event_bindings=[{graph_event,timeline_event}]`；`services=[{work_id,service_ns,model_binding?}]`。service 是总 ns，`null` 表示仅有边界条件 |
| `rejected_layout` | `group,step,graph`，无 timeline 绑定 |
| `edge` | `source,target,relation,delay_ns,activation?`，全部为 timeline 引用 |
| `activation`、`completion` | `event,time_ns` |
| `boundary_time`、`logical_boundary` | `event,source_event?`。`boundary_time` 另有 `begin_ns,end_ns` |
| `resources` | `instances,requests,clock_epoch_ns` |
| `resource` | `group,time_ns,operation,result,returned_pages,returned_slots,returned_fields,capacity_increased` |
| `condition_used` | `group,step,operation,source` |
| `action_values`、`native_protocol` | 分别为 `group,boundary,values,time_ns` 与 `group,record,time_ns` |
| `state_query`、`completion_read` | 分别为 `group,boundary,result,time_ns,completion_reads,clocks` 与 `group,boundary,signal,event,result,time_ns` |
| `notification_declared`、`notification_ready` | `identity,event`，后者加 `prerequisites,time_ns` |
| `input_read` | `identity,time_ns,in_flow,poll_deadline_ns,request_indices`，无 deadline 时为 `null` |
| `state_binding` | `invocation,pool,field,request,slot,state_slot` |
| `binding` | `invocation,pool,request,slot,begin,ranges,state_slot`；`slot` 可 `null`，ranges 每项 `{page,begin,end}` |

复用现有 trace 的语义数据，并在 Stage 1 去掉相关位置语义。`resource.operation/result` 与 `native_protocol.record` 只在 tools 现行框架协议边缘使用已知 tag，分别继续受当前资源命令与原生协议校验，Stage 3 接管其协议声明。`ExecutionTrace::finish` 发布完整文件；中断或损坏文件只能作为标识明确的诊断前缀。读取部分尾行不产生正常结束，任何夹在合法记录中的坏行报错。 [现行记录生成](/home/prologue/src/engine/tools/execution_trace.cpp:62) · [现行控制证据](/home/prologue/src/engine/tools/execution_trace.cpp:122) · [现行结束标记](/home/prologue/src/engine/tools/execution_trace.cpp:235)

### 3.4 显式投影、MF-04 及验证

| 当前位置 | 修复 |
|---|---|
| `observation.cpp:14,27,53,66,76,93` | 先读完各类 ID 建索引，按 ID 而非数组位置绑定 scope/span/resource。scope 父树单独环检测，根从父引用找出。给 dense index 的内部树表按稳定 parent-first 展开，兼容现有 `scopes.front()` 语义 |
| `observation.cpp:36,43,56,131–139` | 每 lane 的 payload、clock point 按局部位置排序并拒绝重复冲突。validator 不把时间先后当作因果证据 |
| `projection.cpp:50,82,93,122,151,178,186` | 从资源的显式局部坐标构造事件链，active span 的优先级来自包含树及具名 span role。完全重合且所有者无法唯一判定时报错；证据保存所有合法 anchors。非串行表示保留 span 身份，不用 scope/事件号平票 |
| `projection.cpp:105,113,260` | 保留无载荷 `Order`。copy 的 payload 字节需要完整归属，切点使 operand 不能唯一归属则拒绝，不能剪断后忘记 `copy`。同点原始依赖只可去除无效果且证明等价的 `Order`，其它退化边诊断 |
| `graph.cpp:175,185,199,239,250,264` | 稳定布局来自动作/作用域 slot、资源结构角色、显式 `lane_order` 和命名边界，而非 `stable_sort` 偶然保存的插入顺序 |
| `graph.cpp:457–531`、`dependency_order.hpp:12` | 先建立资源与 work/Order 链，再用 Kahn 全图拓扑确认；稳定 tie key 仅决定可重现序列，不构造边。串行链显式唯一并完整，非串行每个声明必须可达的边界用实际边验证 |

**MF-04。** 提供一个只依赖 DAG 和具名边界的函数 `visible_reachability(graph, span<NamedBoundary>) -> Result<vector<BoundaryPair>>`。从每个可见端点作有向可达遍历，输出非空路径的 `{from_boundary,to_boundary}`，覆盖 in→in、in→out、out→in、out→out。不同命名边界共用事件时另保留明确 alias 关系。Stage 1 的布局和约简验证使用它。`E/core/templates/interface.cpp:32–61` 已连接 child visible edges 并遍历全部可见候选，Stage 1 保持此语义并转同一遍历内核。当前模板 definition 的 mate 仍在私有边缘映射，Stage 2 才用带具名权限和上述闭包的 `InterfaceId` 写库。

**拒绝全集。** 严格 schema、版本、ID 与引用域校验之后，仍须拒绝：父 scope 环或多根；重复有异义的角色、lane 或事件；越界标识与端点；未观测场地声明工作；串行分叉、缺链、倒序、穿过未分割串行边界；同一开始边界重复收费；跨资源单工作、无有效物理类别、错误的复制类型/元素/字节；保护切点外泄；scope/动作 owner 不匹配；状态槽未声明、别名环、类型/权限扩大、状态区域及张量切片越界；逻辑存储版本不一致或重复 writer；wait、rendezvous、通信 group/required 及读写区间无合法因果；环；`repeat_count<1`、缺失重复准入证书、任何计数与时间溢出；不合法测量窗和重叠 payload。纯 `validate` 对跨候选证明的检查由已登记 proof shape 与保护接口保障。生产变换本身重验输入 DAG 和输出 DAG。

### 3.5 Ruling 1 · 可证无损且可复现

**固定保护切点。** 从原始 DAG 一次建立：所有端口、wait begin、rendezvous、KV/slot/其他状态访问端点、可查询 signal/通知、设备释放或 queue snapshot 可显式见证的端点、不可约简物理原语边界、跨作用域/动作 `Submission/Signal/Data/State` 端点，以及用户声明的外部边界。候选区域有跨界 `Order` 或其它关系时也登记接口。先以原始 scope/lane、工作声明、有效释放类和冲突切点建极大候选，独立于遍历顺序、价格和拟合数据。

**类 1** 同一个串行 lane、同 scope、同声明、普通 `Host`，两段共享前终后起事件，中点未保护，全部中点入/出边都由同段无副作用的串行因果解释，后段释放仅由前段完成引入。独立计价时核对完整点相等并受检相加 repeat count。若已知是端到端单一物理原语，交接只清除它的内部空切点，继续以其完整物理声明单次计价。两个 driver dequeue 之间任何单独 `Order` 空隙都维持边和两侧工作。`E/core/graph/projection.cpp:105–119` 是当前零价间隙语义。

**类 2** 同 lane、同一可辨物理原语、整段内部封闭，且同一有效释放，或者有明确的零延迟内部链，证明后序启动不引入宿主/驱动新的异步释放。有效释放只有在证明实际命令同源且所有须见证的 release constraints 相同，或后续约束由前序完成支配时成立。共享外层 enqueue 只是共同祖先。对每个候选检查整个内部的入射/出射，完整保留接口与提交效果。独立计费的每点含 phase、operand、特征和几何，内容相等后才 `checked_add` 计数。整个端到端原语的 `PhysicalWork` 来自显式完成与计时范围，只有一个估价，禁止从异构 kernel 坐标反推聚合工作身份。

**算法与复杂度。**

1. ID 建索引，查引用、父树和 DAG。按显式 lane 排序，保留正反邻接与原始切点。
2. 在原图标记外部边及冲突，展开同 lane 连续块。对每个既定粗化候选核对内部连接、release 证书、整段端点和同点证据。共享其他 lane 的候选先按原始事实求冲突切点。若证书依赖候选删除顺序，保持原始工作。证书与保护切点的相容性在固定原始事实下具有子段封闭性。
3. 仅对彼此内部不交叠且不删除他段边界的候选一次替换。保持具名 lane/端点和证据。局部效果与全可见边界可达按 MF-04 比对。原图排序、索引和扫描 \(O((V+E)\log(V+E))\)；每候选的纯局部检查线性，边界可达校验总上界 \(O(\sum_H |B_H|(|V_H|+|E_H|))\)，按 region 加工作内存 \(O(V+E+\max_H|B_H|^2)\)。已判定的有效原子段用邻接证明时可直接短路通用检查，禁止运行量级无界的全库闭包。
4. 输入置换或事件重编号不改变原图具名关系。稳定候选以及互不改写的外部接口保证替换可交换。增加保护切点只切分固定候选的已证内部，不使先前不合格的整体借删边获得新资格。

**完成守恒。** 原链 \(F_i=\mathrm{checked\_add}(\max(F_{i-1},r_i),d_i)\)。同释时 \(F_k=\mathrm{checked\_add}(\max(U,r),\sum_i d_i)\)。零延迟合法交接有相同递推。当前需要保留：

| 输入 | 期望 |
|---|---|
| 同释 `r=(0,0),d=(2,10),U=0` | 算术 12 ns。未证明同点或单一原语前只认证算术 |
| `r=(0,5),d=(2,10)` 共享外层锚 | 原图 15 ns，错误合并 12 ns，保留两工作 |
| F04 `r=(0,20,21),d=(1,1,100)` | 原图 121 ns，错误合并 102 ns，保留三工作 |
| F05 中间 `c2 --Submission--> X.start` | 在原始整个候选发现出界，保留关系及被保护的原子段。禁止由两个局部相邻判据拼出漏检的整体 |
| 同释、异原语或异完整 WorkPoint | 传递边可以规范化，各原子仍独立，现行价格相等不能改变结果 |
| 两项同点各 10 ns，完整证书 | 单一 GraphWork、`repeat_count=2`，服务 20 ns |
| `U=INT64_MAX−1,d=(1,1)`，或 `2*INT64_MAX` | `overflow`。未发布成功结果 |

### 3.6 MF-03 · 下游计价闭合

| 计时来源 | 单位和责任 |
|---|---|
| 模型查价 | `WorkCosts::work_estimate` 现按 definition/interval 选成本并由 `ServiceModel::estimate` 返回已舍入的整数 ns。`WorkCosts::timing` 在 `work_costs.cpp:212–238` 用 `checked_mul(work.repeat_count,*cost.service_ns)` 生成总服务，`ServiceTimes::action` 只消费总服务。禁止在模型实数求值前乘，避免 `round(n*x) != n*round(x)` |
| `given_work_ns` 均一原子价 | `service_times.cpp:36` 的生成路径逐 work 受检乘，作为指定每个原语相同耗时的试验 basis。`execute` 外部显式整项 ns 列表按 §3.2 接入 |
| 实测条件时序 | `execution_inputs.cpp:188,251` 读具名边界与**整项**测量窗口。若来源只提供原子旁表，则先按同一观测证明 checked 求和；符合覆盖时作为总服务提交。禁止第二次乘 |
| 第一代采样、拟合与查询 | 图旁表包含可独立对账的每次原始 primitive 证据。`AS/host/services.py:44,95` 与 `SG/acquisition/evidence.py:225` 读取相应原子样本；整段总值不得用除法伪造单体样本。只有总服务证据时须记录该单位并拒绝不匹配的原子训练。`work-identities`、`work-costs`、`cost-points`、结构和固定图验证都显式区分原子价、总服务及算子出现次数 |
| 模板及实例化 | `TemplateWork` 序列化 `repeat_count`。`production`、`instance`、`entries`、定位和验证都按一项原子图 work 处理。模型继续按旧 definition/interval 定位，Stage 1 不引入按服务价格改图或 Stage 5 物理成本路由 |

`Timeline::after`、累积延迟、流量时间、release 条件和 `execute/replay` 入口改同一 checked i64 原语。`insert` 先解析全部 work 时长及已有可知时间边，检查通过才装入可推进图。未能事先得知的远期边溢出在消费点返回诊断并终止无效执行。所有 Python 活跃读者以表 §1.2 的对象切口迁移。基线关键断点分别是 `verification/engine.py:81–89` 的 context 位置、`structure/execution_inputs.py:85–96` 的第 5 槽和索引、`core/source.py:71,187` 的 `work_spans` 等长假定、`fixed_services.py:27` 的工作计价、`local_graphs.py:92` 的 JSONL 读取。切换门应实际运行它们所经真实入口，不能只用关键词负检查证明闭环。

## 4. 包 C · 离线构建、便携 ELF 和本机 Runner

### 4.1 只读探测结果

| 项 | 本机事实 | Step 3 要实证 |
|---|---|---|
| 系统 | `/etc/os-release` 为 openEuler 22.03 LTS；`uname -m` 为 `aarch64`；内核 `5.10.0-60.18.0.50.oe2203.aarch64`；`ldd` glibc 2.34 | 相同平台裸机执行最终 Release SHA 核对和 smoke |
| 工具链 | GCC `10.3.1`，GNU Binutils `2.37`，Clang `12.0.1`，CMake `3.22.0`，有 make/readelf，PATH 中没有 Ninja；GCC 10 语法探测拒绝 `-std=c++23` | 固定 aarch64 工具链镜像的 GCC ≥13、`<expected>`、Ninja 与编解码规范门 |
| 静态库 | 默认 GCC search 有 `libc.a`、`libgcc.a`、`libgcc_eh.a`，`libpthread.a` 为空归档形态，未找到 `libstdc++.a`。本机动态缓存有 `libstdc++.so.6`、`libgcc_s.so.1`、`libcrypto.so.1.1` | 工具链镜像实际定位静态库和按架构链接 smoke。宿主现状不能证明镜像缺库或静态不可用 |
| Python、Docker | 默认 Python `3.9.9`，缺 scipy/sympy；另见 Python 3.10 文件，裸启动缺其共享库。Docker 客户端 `24.0.7`，只读镜像 inspect 被 sandbox 拒绝连接 daemon | 镜像内容、Python 版本、已装 wheels/哈希与离线 runc。构建收据不得沿用本机探测当测试通过 |

### 4.2 工具链层和构建合同

`docker/images/modeling/Dockerfile` 最终只产 `prologue-modeling:ubuntu24.04` 工具链。使用按 digest 固定的 ubuntu aarch64 base 或已核验的预置工具链层。其依赖从校验的 ARM64 离线 `.deb` 与 wheelhouse 获取。首层安装 GCC/G++ 13 或以上、binutils、含静态 archive 的 `libc6-dev`、`libstdc++-<gcc>-dev`、`libgcc-<gcc>-dev`、CMake、Ninja、make、`nlohmann-json3-dev`。第二层固定 Python ≥3.10、venv/pip、Ruff、SciPy、SymPy，使用 `--no-index --require-hashes` 和离线制品。第三层暴露命令和只读源目录／可写 build 目录，无应用运行服务。开发机和 CI 分别记录锁定源镜像 digest、aarch64 包集合、编译器和 Python 解释器路径。维持 vendored yyjson 的 pin，移除 `libssl-dev` 与非构建必要的动态 locale 安装。CMake configure 无 `FetchContent` 下载。

`docker/compose/inference.yml:60–73` 整段删除 `modeling`，`control` 和 `sglang-profile` 继续是两个可部署运行项。`docker/build_inference.sh:21–23` 不隐式构建工具链。CPU 构建/验收示例：

```sh
docker run --rm --runtime runc --network none \
  --mount type=bind,src="$PWD",dst=/src,readonly \
  --mount type=bind,src="$PROLOGUE_BUILD_OUTPUT",dst=/build/prologue \
  prologue-modeling:ubuntu24.04 \
  bash -ec '
    cmake -S /src -B /build/prologue -G Ninja \
      -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
      -DPROLOGUE_LINK_MODE=static
    cmake --build /build/prologue
    PYTHONPATH=/src/src/python python3 -m prologue self-check --build-dir /build/prologue
  '
```

工具链镜像的离线构建与使用均要实际无网跑通，一次性准备依赖包与批准的镜像制品有独立收据。Release 命令无需启动采集或控制容器来完成纯内核 CPU 自检。

### 4.3 静态优先和合格动态 fallback

`PROLOGUE_LINK_MODE={static,glibc234}` 是构建制品的二选一。`static` 给全部交付可执行文件及两个 C++ 测试工具 `target_link_options(... PRIVATE -static)`，必要时设置对应 GCC driver 的 PIE 选项，实际 ELF 验证决定通过。target 清单至少 `prologue`、`prologue_local_graphs` 和静态测试工具，静态库在其依赖图中直接参与。GCC ≥13 标准库 archive、libgcc_eh、libc 和目标线程支持都须存在。主机进程只用 `AF_UNIX`、本地文件和 pipes。静态 glibc 的 NSS/DNS、动态 locale 和 `dlopen` 问题应由链接警告、符号审计及运行路径检查剔除，避免引入 native SDK、插件、`getaddrinfo` 及目标机外的动态模块。`pthread`、C++ 异常和 Unix socket 的存在性通过实际静态测试链接验证。

只有固定镜像内的合规静态方案经实证失败时才能选择 `glibc234`。以**经校验的 aarch64 glibc ≤2.34 sysroot** 和面向该 sysroot 构建的 GCC 13+ libstdc++/libgcc 做编译与链接，配置 `CMAKE_SYSROOT`、目标 root 查找以及 `-static-libstdc++ -static-libgcc`。不要用 Ubuntu 24.04 默认 glibc 编译后仅改 loader 名称。动态 libc 的 ABI 上限需要从符号版本和实机验证。两模式皆需满足：

```text
readelf -h ELF  → ELF64、little-endian、AArch64、可执行类型
readelf -l ELF  → static 无 INTERP；glibc234 为目标证实的 aarch64 loader
readelf -d ELF  → static 无 NEEDED；
                 fallback NEEDED 仅批准的目标 glibc 系统库，
                 无 libcrypto、libssl、libstdc++.so.6、libgcc_s.so.1、外部 RPATH/RUNPATH
readelf -V ELF  → fallback 所有外部 GLIBC <= 2.34，
                 无 GLIBC_PRIVATE、GLIBCXX、CXXABI 或 GCC 动态版本需求
```

动态 allowlist 初始 `libc.so.6`，若连接器证明必要才追加目标机已验证的 `libm.so.6` 等 glibc 组件，审计直接和递归依赖。版本按数值元组比较。`check_elf.py` 在 `LC_ALL=C` 下执行，拒绝缺失命令、未解析的输出或无法解释的外部库。保存原始输出和判定 JSON。

**裸机 smoke** 使用同一份 ELF 与构建收据，在 openEuler `aarch64` 以 `sha256sum` 核对后运行 `./prologue --version-json`、`./prologue project cpu-native-fixture.json cpu-coarse-smoke.json --evidence`、`./prologue action-layouts cpu-coarse-smoke.json cpu-layout-smoke.json`。校验退出码、非空图、布局与独立预期、已登记的 repeat 和零价边。现有 command 已在 `E/tools/commands.cpp:338–340`，新增 `--version-json` 只是制品握手，不改变调度协议。

### 4.4 单一 Runner 的接口和生命周期

```python
@dataclass(frozen=True)
class EngineIdentity:
    path: Path
    binary_sha256: str
    engine_build: str
    wire_version: int
    contract_digest: str

class EngineRunner:
    @classmethod
    def resolve(
        cls, binary: Path | None = None, *,
        expected_digest: str | None = None,
        build_dir: Path | None = None,
    ) -> EngineRunner: ...

    def run_model(
        self, operation: str, output: Path, *inputs: Path,
        options: Sequence[str] = (), deadline: float | None = None,
        cancelled: Callable[[], bool] | None = None,
    ) -> EngineReceipt: ...

    def start(
        self, executable: EngineExecutable, words: Sequence[str], *,
        cwd: Path, deadline: float,
        stdin: int | IO[bytes], stdout: int | IO[bytes], stderr: IO[bytes],
    ) -> EngineChild: ...
```

- 解析优先序 `--binary` 显式参数 → `PROLOGUE_BINARY` → 已约定 Release build 输出 `build/coarse-graph/prologue`，显式 `build_dir` 可指定其 build tree。逻辑 executable 只有 `prologue` 和同一发行索引声明的 `prologue_local_graphs`，后者各持独立 digest。目录指针经过 `resolve(strict=True)`，目标是可信制品根下可执行的普通文件。预期 digest 来自显式可信输入或固定制品收据，缺期望摘要不能以刚算出的 hash 自证。
- 打开只读 FD，先以同一 FD 验证 file size、原始 SHA 和预期元数据，再启动 `--version-json` 核对 `{engine_build,wire_version,contract_digest,executable_kind}`。Linux 用 `pass_fds` 与受控 `/proc/self/fd/<fd>` 路径执行同一已验证 inode，避免路径替换。还须保证发布目录或被 pin 的 inode 禁止原地修改，单靠 FD 无法防止已具写权限的同 inode 更新。部署以可信只读发布路径或不可变制品为准。握手和每次 spawn 验证的是同一个制品身份，重开作业不会重新走可变路径。
- 参数视为 argv，保留现行各命令参数顺序，无 shell，不拼接 Docker 命令，不在作业目录复制 ELF。`workspace` 保存 `EngineIdentity`、制品引用、操作和预算，不把已固定制品计入作业字节。进程组独立 `start_new_session=True`，父用 `monotonic` 约束等待。超时、取消或配额不足，先停作业接收，TERM 整个进程组，等完整宽限后 KILL 并 reap。剩余真正容器用 `timeout --kill-after=5s --signal=TERM`，其外部 deadline 覆盖软超时、宽限与收尾。关闭按实际所有者的容器标识处理。stderr 日志读取有界，失败以退出码/诊断区分额度、取消、时间超限和执行器失败。
- 普通 `project/templates/instantiate/link-templates/query-template/join-observation/work-identities/work-costs/cost-points/execute/replay` 走 `run_model`。`compile` 是工作流动作，分派到现有 `templates` 命令。覆盖活跃的模板证据 CLI。局部工具走同一个 Runner 的 `EngineExecutable.local_graphs`，两个子命令使用它已核验的独立制品。
- `PredictionProcess` 和 `PredictionSession` 保留行为和命令形状。将 `prediction.py:158–203` 的既有本机路径拼装变成唯一调用，直接以真实主机输入/输出路径运行 core。模板目录可放只读 symlink 到已 pin 对象，禁把二进制拷进作业。control 仍以独立 CPU 容器接同一 UDS，容器挂载 host 短作业目录，C++ 以确定 `cwd` 使用相对 socket 路径以满足长度限制。`serve-batch` 在 Stage 1 继续由同一 Runner 启动带 stdin/stdout 的单子进程，序号投递有 deadline、解析限长和 EOF 诊断。Stage 3 接管常驻管理，不在此阶段形成第二条协议。
- 只读容器派生审计见 §1.3。额外须查 `production.py:206–259` 的绝对容器路径、`benchmark_speedup.py:350` 的直接 Docker、`workflow/prediction.py:124–153` 的条件建模角色、`costs.py:127,178` 的另一份快照。保留的命中只有工具链制品构建说明与冻结材料引用。Stage 1 不在生产路径回退建模容器。

## 5. 三套确定性测试与 CPU 制品门

根使用 `include(CTest)`，`BUILD_TESTING` 下进入 `tests/`，`find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)`。`tests/CMakeLists.txt` 构建 `stage1_codec_digest_cpp`（链接 contracts）和 `stage1_graph_trace_cpp`（链接 graph 与真实所需核心）。CTest 按精确三名注册，每项 Python driver 调用相应实际 executable 与小夹具，全部标 `deterministic;stage1`。Python driver 使用标准库，`PYTHONDONTWRITEBYTECODE=1`，文件和套接字进入测试临时目录。C++ 检查在 `NDEBUG` 下仍生效。源码树导入方向门使用固定的 `ast` 静态依赖图，并做 host/public CLI 无 Torch/设备 SDK 导入的真实 smoke。Ruff 和完整 import graph 在同一收据中有独立机器退出结果，明确所属计时口径。

| 套件 | 必过正向 | 必过负向 |
|---|---|---|
| `stage1_codec_digest` | 空、`abc`、标准多块、百万 `a`；分块 `55/56/63/64/65` 及随机构成相同 SHA。五组 canonical 全字节、同文换 work 域、637 字节 ReleaseBundle、跨语言 binary64 固定种子与半 ULP 边界；整数 `2^53+1`、`±2^63` 附近、次正规、指数规范。checked floor_div/mod 符号规则。写一次同内容幂等 | 经转义的重复键、重复空键、非法 UTF-8/孤 surrogate、`\u0000`、原始 NUL、前置零和尾随垃圾、越界整数、`1e309`、`1e-999`、NaN/Inf、超过节点/字符串/数值/深度限；临时 document `.root()` 编译拒绝；`MIN/-1`、加减乘溢出和应保留的表达式错误；不同内容及 symlink 冲突、写入失败不出现完整标记；MF-12 错域/额外字段/回边 |
| `stage1_graph_trace` | 真实 `project → action-layouts → templates → instantiate → execute --trace`，Python `read_graph/read_layout/TraceReader` 读取并生成新一代 execution inputs，再让引擎验证具名布局或在 `serve` 条件桥的 CPU 输入入口往返；局部 `actions/expand` 实际可执行。乱序节点、边、资源、子 scope、span 及 ID 重编号同构；共享 enqueue 合法同释；C1 连续主机工作、同点重复 20 ns；四种可见边界闭包与不同 scope 同名 KV 槽 | 蓝图 12/15 ns、F04 121/102 ns、F05 中间外部提交、dequeue 空洞、异 primitive、异 WorkPoint、图环/父环、缺串行链、错状态域/缺 state_slot、几何或拥有者错误、重复 event/context ID、context 前向或失效引用、双终止与截断、重复数 0/负数、服务乘溢出与时间累加溢出 |
| `stage1_native_runner` | 使用实际 ELF 与已固定摘要，真实本机跑 `--version-json`、`project`、`templates`、`replay` 和局部工具入口。测试 UDS framing/文件输入边界和批 job 序号，以独立小 CPU peer 驱动协议，至少走真实 C++ 子进程。一次 core identity 与日志/receipt 相等；零存储复制时仍可读查询 | 摘要或 ABI 版本不同、路径换 inode、缺工具、子进程启动错误、非零退出、帧超限/EOF、取消和 timeout 后进程组回收、作业根无复制、无 Docker 启动记录、所有公开 `--modeling-image` 拒绝、运行服务外无 modeling role。自检缺注册病例直接失败 |

预言机来自 NIST 固定哈希、蓝图精确字节、独立 Python 有理数和局部语义图、手算及独立可达。测试不调用生产 formatter 生成其自身的黄金值，不依赖 mock 通过核心图、协议、文件和本机执行边界。`serve` 的离线 fixture 使用真实协议和被测进程，纯语义 CPU 检查之外的正式 SGLang 控制镜像 smoke 另有环境前提，不能把 fixture 的通过登记为框架能力资格。

**单入口与计时。**

```sh
prologue-cli self-check --build-dir /build/prologue
ctest --test-dir /build/prologue --output-on-failure -L deterministic
ctest --test-dir /build/prologue --output-on-failure -R '^stage1_graph_trace$'
```

入口先 `ctest --show-only=json-v1` 检查三项恰好注册，然后运行同一次聚合门。C++ 子程序的累计 wall time `<2s`，三项已构建 Release CPU 自检完整 warm/cold 条件固定后总 wall time `<5s`，用 monotonic 外层计时。构建、安装、完整 lint、容器始启和 SDK 专项验证独立记录。既有 C++ macro 负例或手工命令不替代注册检查。 [蓝图制品与时限](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:950)

**`build-receipt.md` 必须附的可复核证据。**

1. 提交与受控文件清单，各新增/修改/删除文件和 producer–consumer 命中分类，`contracts/graph` 的 include 与 link 界面审计，运行命令中的建模容器旧引用检查。现有 Stage 2、3、4、5、6 活跃接缝逐项登记。
2. 离线镜像与 sysroot 的摘要、C++23/Python 工具链及所需 archive 位置、构建命令、完整警告记录、两种端点路径基础依赖。
3. 两个 Release ELF、其原始 SHA 和 version/schema 指纹、`readelf -h -l -d -V` 原始输出、机器判定，以及若选择动态 fallback 的失败凭证与目标 glibc 资格。
4. 三套 CTest 注册与退出摘要，C++/总 wall time，独立黄金向量和关键反例摘要，Ruff 与导入门，以及 fixture 来自本阶段源码的证明。保留真实失败组的诊断和应拒绝的路径。
5. openEuler 裸机对同一个 SHA 执行的 `project` 和布局 smoke，确认无旧格式输出与无 core 容器派生。单次、批量及局部工具各保留实际 Runner 命令及摘要证明。

本轮未修改仓库或运行硬件任务。已独立复算五组摘要、MF-12 的 ReleaseBundle 摘要和粗化时序反例；目标 C++23 编译、静态 ELF、容器离线门、CPU 耗时和裸机 smoke 仍须在 Step 3 实证。