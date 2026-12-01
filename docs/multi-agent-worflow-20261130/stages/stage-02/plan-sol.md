# Stage 2 独立工程设计规划｜planner-codex

基线为 `f201084f3a7b192400c4d9ccda715006491735f3`。工作区 `third_party/sglang` 与该提交记录的 gitlink 均为 `4e155ecc31af486c2878af4943a41c8378f69525`。本文供 Step 2 签发 `spec.md`。路径缩写 `E` 为 `src/engine`，`P` 为 `src/python/prologue`，`SG` 为 `P/integrations/frameworks/sglang`，`AS` 为 `P/integrations/platforms/ascend`，`U` 为 `third_party/sglang/python/sglang/srt`，`BP` 为全局蓝图行号。 [Stage 2 命题](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/mandate.md) · [蓝图 §4](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:689) · [Stage 1 终裁](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/verdict.md:26)

## 0. 实施边界与依赖不变量

| 包 | 同批生产与消费 | 切换完成的判据 |
|---|---|---|
| A · 模板 | 观测动作提取 → 具型编译 → 五层对象 → 链接与增量闭合导入 → 查缺口、实例化、局部核验、预测及计价适配 | `supplement.cpp`、三条嫁接命令、`ObservedBranch`、帧 `alternatives` 和 `families.cpp` 整链退出。新旧公开模板格式只上线 v2。`instantiate`、`query-template`、`link-templates`、`execute` 和局部工具的现役职责保留。 |
| B · 框架声明 | 一个 `src/shared/sglang_contract.json` → CMake 嵌入、根 wheel、采集与控制镜像 → C++/Python 解码、通信与协议词表 | 四个接入面读出的原始字节和 `shared` 域摘要相同。`src/shared/cost_families.json`、该文件的嵌入与解析逻辑保持原状。 |
| C · ABI 与降维 | 固定提交和构建期插入点 → 显式 PP、分配器及成员回调 → 控制、观察、采样和 C++ 适配 | 拒绝缺失或错误 ABI。普通 PP、PD prefill、PD decode 的空槽照常推进。模板角色与权限来自显式声明，移除删字段环境匹配、`batch_array` 特判、运行期源码改写、trace 和栈窥探。 |

`f201084` 已有 `StructuredValue`、`JsonDocument`、自由函数 `root_view`、`wire_json`、`content_id` 和 `checked_duration.hpp`。它没有独立的 `JsonView`、`JsonWriter` 或 `canonical.hpp`。本阶段直接复用现有 API，以 `const StructuredValue&` 为解码边界，具型对象拥有其数据。`StructuredValue` 用于序列化和解码，不进入新模板索引、Guard 或绑定对象。Stage 1 图接口仍有 `StructuredValue` 字段，框架适配入口负责把所用字段逐一解码成具名类型。 [JSON 接口](/home/prologue/src/engine/core/contracts/json.hpp:149) · [受检算术](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10) · [现行 ScopeInfo](/home/prologue/src/engine/core/graph/types.hpp:134)

Stage 3 接手管理 IPC、Broker、Timeline 和长寿命会话。Stage 2 只改这些模块与新模板、框架词表、槽位上下文相接的地方，保留现行 `serve`、`serve-batch`、短 UDS 和 `EngineRunner`。Stage 4 接手观测探针与时钟，Stage 2 保留固定图和独立来源核验。Stage 5 接手物理查价键、`WorkSignature`、模型目录和 `work-identities` 退役，Stage 2 对现役性能调用提供私有适配。Stage 6 接手双库发布与验证精炼，Stage 2 保留 `LibraryStore` 提交点、`LocalTemplateEvidence` 和 `prologue_local_graphs actions/expand`。Stage 1 结转的两个 Stage 6 项不进入本阶段。 [阶段去留表](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:496) · [公开离线命令](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:578) · [结转条目](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/verdict.md:37)

## 1. 文件与消费者同批迁移矩阵

### 1.1 包 A · 五层模板和删除闭包

| 文件与动作 | `f201084` 锚点 | 实施与消费闭合 |
|---|---|---|
| `E/core/templates/library.hpp` **Modify** | `:29,38,72,122,171,204,237,250,266` | 替换旧位置引用、内嵌帧及 JSON domain。定义具型五层记录、调用、起源、存储与权限引用。删 `ObservedBranch`、graft API 和 `LocalImplementation` 的旧 JSON 键。 |
| `E/core/templates/library.cpp` **Modify** | `:28,173,329,353,402` | 封闭 v2 codec。读取对象表后逐个验证地址，再验证全引用、关联接口和索引。移除旧 `alternatives`、observations 正文及旧头体解码。 |
| `E/core/templates/interface.cpp` **Modify** | `:30–61` | 从原子 DAG 与子边界闭包生成全四向有向可达、状态效果及别名。复用 Stage 1 `visible_reachability`。 |
| `E/core/templates/entries.{hpp,cpp}` **Modify** | `hpp:18`，`cpp:19,227,305` | 具名动作根、端口、工作起源和嵌套调用。C++ `action-layouts` 复用相同抽取入口与原生映射。 |
| `E/core/templates/production.{hpp,cpp}` **Modify** | `hpp:11–31`，`cpp:150,285,366` | 从 `EntryExtraction` 生成 Definition、Interface、Frame 与 Entry。按已资格 scope、Guard 和成员 IR 编译。观测取样时长和位置保留在证据，`observed_work` 仍导出计价所需区间。 |
| `E/core/templates/bindings.cpp` **Modify** | `:22,35,57,67,77,99` | 具名实参、Guard 求值、资源与状态权限。裁撤 `ObservedArguments::matches` 作为嫁接判据。独立来源点成为资格数据。 |
| `E/core/templates/instance.cpp` **Modify** | `:120,195,203,230` | 只展开通过选择与证书核验的候选。保持原子工作、`repeat_count`、状态与拷贝，返回工作到源原语的起源映射。 |
| `E/core/templates/local.cpp` **Modify** | `:45–105,107–158,160–198` | 由 `import_closed` 统一读取闭合子库、核验资格和映射、生成收据。相同提交函数供跨 rank 链接与增量发布。删按 `local_contract` 旧 JSON 比较和递归替换帧的路径。 |
| `E/core/templates/selection.{hpp,cpp}` **Modify**，`families.cpp` **Merge → selection.cpp** | `hpp:17–68`，`selection.cpp:89,122,142,241,253,297`，`families.cpp:67–81` | 一个三元组索引服务 link、query、select。以 Guard、接口可组合性、证书、实例语义判定取代旧 `FrameSelection` alternatives。删除 `families.cpp` 的编译项，基线无独立 `families.hpp`。 |
| `E/core/templates/validation.cpp` **Modify**，`supplement.cpp` **Delete** | `validation.cpp:103–134,148–153,255–304`，`supplement.cpp:45,139,261,296,300` | 验证引用闭合、数据与权限、证书、Guard 与 IR，提交前验证候选库。删除 `body_key`、`MeasuredCalls`、`CandidateBindings`、同源嫁接与手工合并。 |
| `E/tools/commands.cpp` **Modify** | `:189–225,265–320,392–394` | 保留 `templates`、`work-identities`、`work-costs`、`cost-points`、`action-layouts`、`link-templates`、`query-template`、`instantiate`。扩展 `link-templates` 承接闭合导入。删除三旧 handler、帮助和注册项。 |
| `E/tools/{main,serving,local_graphs}.cpp` **Modify** | `main:18`，`serving:112–170,192,223,229`，`local_graphs:29,73–103` | 具型模板加载、地址解析、错误和候选结果。保留控制连接、批输入、`template-gap.json` 和局部 `actions/expand`。`execution_trace.cpp` 复核调用，不改 Stage 1 trace schema。 |
| `E/core/serving/{action_graphs,session,service_times,execution_inputs}.*` **Modify** | `action_graphs.hpp:8–9`，`session.cpp:58–75`，`service_times.hpp:3,15–18`，`execution_inputs.cpp:324` | 会话以具型调用和工作起源连接新实例，旧控制请求和给定/实测时长仍由现有边缘读取。执行条件仍按 Stage 1 layout 对账。按实际 include/签名影响修改。 |
| `E/core/performance/{work_costs,work_features}.*` **Modify** | `work_costs.cpp:65–90,93–160,235–258,272–299`，`work_features.hpp:13–16` | 将具型工作起源投影到现行 definition/interval 资产，集中在性能边缘。`service_model.*`、生成的 `families.hpp` 和旧目录解析保持现状。 |
| `P/host/libraries/{templates,increment,release,store}.py` **Modify** | `templates:21,53,65,70–138`，`increment:96,122,139,167`，`release:38,54–88,104,128,205`，`store:22,48` | 观察产物编译、地址核验、闭合导入、稽核和原子发布同代。`store.py` 仅调整新候选验证及提交点调用。保留既有发布锁、expected base、恢复和版本布局。 |
| `P/host/acquisition/{production,replenishment,rules,costs,fitting}.py` **Modify** | `production` 的 `templates`/`link-templates`/结果清单，`replenishment:189–205`，`rules:53,198`，`costs:206`，`fitting:32,76` | 生产、补缺与拟合继续消费新产物或显式成本投影。保留现有查询状态、证据用途及模型结构。新缺口不得落进旧“已覆盖”分支。 |
| `P/host/cli/commands/{library,verify,cost,predict}.py`、`P/host/workflow/prediction.py` **Modify where required** | `verify:25,68,125,133`，`prediction:66,100` | 校验 v2 模板头和接口缺口，保留库发布、验证会话、成本和预测入口。CLI 中只透传路径或构造现有任务的部分保持参数行为。 |
| `P/verification/core/{source,source_cache}.py`、`P/verification/structure/local_graphs.py` **Modify** | `source:441–448,460–497,527–544`，`source_cache:49–60,89`，`local_graphs:53,92` | 改由独立重编译对照五层对象、来源证据和能力，缓存用新布局的身份。局部对照仍读取 Stage 1 图，核验新模板来源索引和拒绝记录。 |
| `SG/acquisition/{readback,recipes/scheduler,recipes/models}.py` 与 `example/coarse_graph/matrix.py` **Modify** | `readback:58–68`，`scheduler:393–419`，`models:28–44`，`matrix:161,169` | 局部请求、工作身份及 source 验收接入 v2。保留采样点、原样本绑定及 `verify source --from-session`。 |

**删除验收。** 基线生产路径 `increment.apply → TemplatePublication.assemble → templates.py:94 → commands.cpp:299 → supplement.cpp:261` 改为 `assemble → link-templates → local.cpp:import_closed → query-template → Store.publish`。`commands.cpp:293,305,393–394` 的另外两个入口无活跃 Python 调用，连同手工證据负载删除。逐个清理 `library.hpp:204–235,273–275`、`library.cpp:329`、`local.cpp:31`、`families.cpp:81`、`selection.cpp:122,242`、`validation.cpp:126`。用生产目录和在用文档的 symbol/string 搜索、真实 CLI 的 unknown-command 负例及旧字段负例证明闭合。保留 `TemplatePublication` 的供应能力，不把其他模块同名的通用 `alternatives` 当成模板旁路。 [现役 Python 调用](/home/prologue/src/python/prologue/host/libraries/templates.py:70) · [CLI 注册](/home/prologue/src/engine/tools/commands.cpp:388) · [嫁接实现](/home/prologue/src/engine/core/templates/supplement.cpp:261)

### 1.2 包 B · 框架声明、嵌入与打包

| 文件与动作 | 锚点 | 实施与消费闭合 |
|---|---|---|
| `src/shared/sglang_contract.json` **Add** | BP:721–727 | 唯一登记 action、port、signal、resource、collective、ABI revision 和 IPC 词表。 |
| `E/adapters/sglang/contract.{hpp,cpp}`、`contract_embedded.hpp.in` **Add** | `E/CMakeLists.txt:6–9,89–106`，`E/adapters/sglang/templates.cpp:24–40` | 编译期嵌入原样字节，进程一次严格解码，提供具型词表、原始 SHA-256 与 canonical 摘要。登记到两份 ELF 的 build ID 输入。 |
| `SG/abi/contract.py` **Modify** | `:8,172–195` | 保留 `NativeSymbols` 等 ABI 类型，加入惰性、无 Torch 的资源读取和冻结模型，提供协议与词表校验。 |
| `pyproject.toml`、`docker/images/sglang/{Dockerfile,pyproject.toml}`、`docker/images/control/Dockerfile` **Modify** | 根 `:38–39`，采集 Dockerfile `:41–64`、pyproject `:14–20`，control Dockerfile `:7–22` | 根与采集 wheel 安装同一源字节。控制镜像移除采集 wheel 后明确安装该资源。保持当前两个镜像的构建关系和入口。 |
| `E/core/serving/{controller/native,controller/cpu_messages,resources/service}.cpp` **Modify** | `native:104–149,343–453`，`cpu_messages:254`，`service:22–168` | SGLang 来路在边缘通过共享表校验 opcode 和资源子操作。已有处理函数、timeline 和 framing 各保持原属。 |
| `SG/control/{broker,flow,pd,pipeline_signals,resources}.py`、`SG/shared/{calls,metadata_calls,resources,pipeline_calls}.py` **Modify** | `broker:54–119,137–142,199–248`，`flow:102,129,148,182`，`pd:321,423`，`pipeline_signals:80`，`resources:78–108,119,172–231,297–349,424` | Python 生产阶段校验同样的动作、信号、资源和框架消息，保留原协议消息语义。 |
| `AS/host/{services,collectives}.py`、`AS/analysis/call_ports.py`、`SG/observation/{communications,staging,kv_scopes,kv_evidence,tensor_transfers}.py` **Modify** | `services:108,198–201`，`collectives:266`，`call_ports:21–23`，`communications:61–83,148–160,419`，`staging:257–258`，`kv_scopes:93`，`kv_evidence:248`，`tensor_transfers:76` | 统一通信协议类别与端口验证，保留 API 调用映射和 SDK 原始观测。`transfer` 在发布边界唯一。 |

### 1.3 包 C · C++ 适配器与 Python 显式 ABI

| 文件与动作 | 锚点 | 实施与消费闭合 |
|---|---|---|
| `E/adapters/registry.{hpp,cpp}` **Modify** | `hpp:20–40`，`cpp:15–18,36` | 注册具型描述、编译、局部绑定与框架能力。会话编排由服务边缘调用，净室注册表不再导出 JSON `serve` 函数指针。 |
| `E/adapters/sglang/templates.{hpp,cpp}` **Modify** | `cpp:24–40,45–103,212–310,337–379,415–429` | 按词表解码、产生 typed Guard 与显式角色。移除按 action/implementation 猜测 lane、删字段 domain 和 `batch_array` 例外。统一 compiles、observed_work、link 授权。 |
| `E/adapters/sglang/workers.{hpp,cpp}` **Modify** | `hpp:14–24`，`cpp:17–46,68,93,103,127` | 用目标部署与实际声明验资源、KV 池、页、层与通信映射。产出证书和不可变调用绑定，取消递归原地改帧。 |
| `E/adapters/sglang/actions.{hpp,cpp}` **Modify** | `hpp:23–42`，`cpp:17,27,76,107,125–167` | 把动作条件、signal、tensor、buffer 与状态槽变成具型调用，返回选择结果及起源。旧 `ServingAction` 和 JSON 输入转换移至 `core/serving` 私有边缘。 |
| `E/adapters/sglang/serving.{hpp,cpp}` **Modify**，`E/core/serving/sglang_session.cpp` **Add** | `serving.cpp:18–29,34–54,163` | 适配器留具型参与者、资源角色和环境归一化。把给定/实测/定价、协议和资源服务编排移至现有会话侧，保持单次、批次业务路径。 |
| `SG/abi/{registry,hooks,profiles/rev_4e155ecc}.py` **Modify** | `registry:12–35,42–47`，`hooks:39–95,101–156`，`profiles/rev_4e155ecc.py` 的 revision、symbols、capabilities | 完整 revision、镜像来源和必需签名验证。透传显式回调，作用域退出时撤销 callback，保留已登记的原生 hook 机制。 |
| `docker/images/sglang/{install_sglang.sh,prologue-4e155ecc-callbacks.patch}` **Modify / Add**，`docker/build_inference.sh` **Modify** | install `:3,12–14`，build `:5–19` | 固定版本 patch 只应用到构建副本。记录前后内容身份与 ABI marker，采集及控制使用同一份已验证的上游副本。 |
| `SG/shared/selection.py` **Modify** | `:17–40,43–204,321,464–483` | 删除 runtime AST、`exec` 与 trace 监视器，用真实前缀和逐成员边界回调。现行批次挑选、合并、过滤、同步继续保留显式动作。 |
| `SG/shared/{batches,calls,disaggregated_calls}.py` **Modify** | `batches:20–49,210,389–499`，`calls:32,168–177,225–248`，`disaggregated_calls:142,205,241,266–310` | 成员向量、父槽、真实请求状态与三段 prebuilt 可见效果具型化。保留现阶段 scheduler continuation 行为。 |
| `SG/shared/{resources,configuration,expert_layout,kv_layout}.py` **Modify** | `resources:43,130–190,210–222,333–459`，`configuration:16,248,286,302`，`expert_layout:11`，`kv_layout:13,56` | 删除瞬态页容器分支和逐 K 的 prebuilt Guard，明确配置、页表和专家分割。设备、通信角色与坐标不靠缺省值推断。 |
| `SG/shared/{metadata_calls,pipeline_calls}.py` **Modify** | `metadata_calls:59–126,131–186`，`pipeline_calls:12–38,95–106,148–185` | 使用共享通信规则和显式槽位上下文。保存实际 wait、stream 和数据方向。 |
| `SG/control/{entry,workers,scheduler,requests,pd,pipeline_signals,flow,resources}.py` **Modify** | `entry:32–51`，`workers:323`，`scheduler:55,134,245,260,297,370–374`，`requests:83–137`，`pd:190,256,321,423`，`flow:189`，`resources:224–232,424` | worker 启动验证 profile，接收与观察共享当前轮槽。以同一 slot 标记处理三类 PP。改变 `release_pages` 的瞬态返回消费，保留资源效果和现行 Broker 生命周期。 |
| `SG/observation/{pipeline,call_ports,host_timing,native_session,window,staging,resource_history,worker_layout}.py` **Modify** | `pipeline:5–10,88`，`call_ports:133`，`host_timing:14–30,272`，`resource_history:185`，`worker_layout:176–220` | 安装或消费同一 profile 回调，传递成员、槽位、资源和环境见证。保留 raw 时间及记录责任。 |
| `SG/acquisition/{bindings,endpoints,target,contracts,sampling,reference}.py` 与 `recipes/{models,attention,scheduler}.py` **Modify where required** | `bindings:10–15,96,108–113`，`endpoints:5`，`target:8–9`，`contracts:13`，`sampling:17`，`reference:4–7`，`models:14–15`，`attention:9`，`scheduler:12–13` | 更新 ABI 解析、源镜像身份、部署和采集输入。继续传递实际成员向量，保持 probe 的原生产入参和采样目的。 |

### 1.4 测试、构建、文档

| 文件与动作 | 基线锚点 | 实施与验收 |
|---|---|---|
| `CMakeLists.txt`、`E/CMakeLists.txt` **Modify**，`tests/CMakeLists.txt` **Add** | 根 `:11–13`，引擎 `:30–87,119–144` | 新目标 DAG 与新测试。当前没有根 `tests/CMakeLists.txt`，新增文件只接 Stage 2 测试，既有 Stage 1 仍由引擎目录注册并打标签。 |
| `E/tests/{header_audit.cmake,stage1.py}` **Modify** | audit `:1–23`，stage1 `:117,200–206,276` | 保留 Stage 1 语义和 borrowed-owner 负例。扩展独立头清单，替换读新模板的 fixture producer，原 runner、图与摘要门继续运行。 |
| `tests/stage2/{template_closure.cpp,template_closure.py,sglang_contract.py}`、`tests/stage2/fixtures/` **Add** | BP:965–966 | 不依赖 NPU、历史产物或自生成黄金预期。 |
| `P/host/cli/{self_check,cli}.py` **Modify** | `self_check:8–20`，`cli:23–25` | 更新真实文件位置的五名称注册门和计时。 |
| `docs/design/{development,architecture,templates,verification,user_contract}.md`、`docs/workflow.md`、`README.md` **Modify as referenced** | `development:64–72,152,179`，`architecture:152–153` | 删除旧命令及嫁接说明，登记 v2 调用、独立来源核验、ABI 和制品门。蓝图、阶段历史材料保持原貌。 |

## 2. 包 A · 五层模板引擎

### 2.1 CMake 与剩余 JSON 边界

```text
prologue_contracts       PRIVATE yyjson
prologue_graph           PUBLIC  prologue_contracts
prologue_templates       PUBLIC  prologue_graph
prologue_sglang          PUBLIC  prologue_templates
                         PRIVATE 生成的 sglang_contract 嵌入资源
prologue_legacy          PRIVATE nlohmann_json
                         PRIVATE prologue_contracts / prologue_graph
prologue_performance     PRIVATE prologue_legacy / nlohmann_json
                         PRIVATE prologue_templates
prologue_serving         PRIVATE prologue_sglang / prologue_templates
                         PRIVATE prologue_performance / prologue_legacy / nlohmann_json
prologue                 PRIVATE 上述实际消费者目标
prologue_local_graphs    PRIVATE prologue_sglang / prologue_templates
                         PRIVATE 工具自身仍用的 legacy / nlohmann_json
```

`E/CMakeLists.txt:30–65` 的聚合 `prologue_core` 实体拆到以上目标，可移除该已无源码的目标。互用的纯时长类型留在 Stage 1 现有纯头或把 `timing.cpp` 的纯操作归入图依赖的共同实现，性能目标不得因此回链 `prologue_serving`。原 `adapters/sglang/serving.cpp` 对 `ControlPeer`、`ServiceCosts` 和 `Timeline` 的调用迁入 `core/serving/sglang_session.cpp`。`prologue_sglang` 不包含 `core/serving/action.hpp` 或 `action_graphs.hpp`。会话在自身 TU 内包装 `ActionGraphs` 并转换遗留请求，实例化算法仅留在 `prologue_templates`。保留 `-ffp-contract=off`、双 ELF 静态链接及 Stage 1 二进制发布规则。 [当前目标与编译开关](/home/prologue/src/engine/CMakeLists.txt:47) · [现有服务依赖](/home/prologue/src/engine/adapters/sglang/serving.cpp:18)

逐头以实际工具链执行 `-fsyntax-only -H`，包括新头。基线清单如下。

- `core/contracts/{checked_duration,diagnostic,expression,json,serving,sha256}.hpp`。
- `core/graph/{dependency_order,graph,observation,projection,reachability,state,types,wire_ids}.hpp`。
- `core/templates/{entries,library,production,selection}.hpp`。
- `adapters/registry.hpp` 与 `adapters/sglang/{actions,serving,templates,workers,contract}.hpp`。

默认系统 include 路径也可能找到 nlohmann。审计同时检查每个翻译单元的直接、传递 `nlohmann/` 与 `core/legacy/`，检查目标 link/interface 属性，并配套依赖文件和源文件 include 检查。保留 `core/legacy/{json_io,serving_io,context_values}` 仅供 `serving`、`performance`、`tools` 实际消费者。现行 `action.hpp`、`execution_inputs.hpp`、`service_times.hpp`，性能 `service_model.hpp`、`work_costs.hpp`、`work_features.hpp` 仍属于受控遗留边缘。 [基线审计脚本](/home/prologue/src/engine/tests/header_audit.cmake:1)

### 2.2 数据类型、地址和 v2 wire

#### C++ 接口

```cpp
struct InterfaceId;
struct DefinitionId;
struct FrameId;
struct EntryId;
struct TemplateGap;
struct RebindingCertificate;
struct ImportReceipt;
struct MapMembersExpr;
struct GuardExpr;

struct TemplateInterface;
struct TemplateDefinition;
struct TemplateFrame;
struct TemplateEntry;
class TemplateLibrary;

struct SelectedEntry {
    EntryId entry;
    DefinitionId definition;
    FrameId frame;
    ValidatedBindings bindings;
};

struct Instantiated {
    CoarseGraph graph;
    std::vector<TemplateOrigin> origins;
};

struct SelectionResult {
    std::variant<SelectedEntry, TemplateGap> outcome;
};

class TemplateCompiler {
public:
    static Result<TemplateLibrary> compile(
        const CoarseGraph&, std::span<const EntrySpecification>,
        const CompileBindings&);
};

class TemplateSelection {
public:
    Result<SelectionResult> select(const TemplateLibrary&, const CallSpec&) const;
};

class TemplateLibrary {
public:
    static Result<TemplateLibrary> read(const StructuredValue&);
    Result<StructuredValue> document() const;
    Result<Instantiated> instantiate(const SelectedEntry&, const CallSpec&) const;
    Result<ImportedLibrary> import_closed(
        const TemplateLibrary& source, const ImportRequest&) const;
};
```

`EntryExtraction::build(const CoarseGraph&, span<ActionRoot>) → Result<EntryExtraction>`，`extract(ScopeId) → Result<ExtractedEntry>`，提取结果拥有 `{graph,event_origins,work_origins,child_slots}`。`CallSpec` 包含 `{abi_id,action_kind,branch_tag,parameters,config_facts,state_facts,members,bindings,parent_requirements,expected_interface_id?}`。`TemplateOrigin` 含 `{definition_id,work_slot,member_index?}`，可唯一映射到实例 `WorkId`。`ImportedLibrary` 成功值包含新不可变库及收据。`TemplateGap` 有 `{status,query,required,cut?,candidates,evidence?}`，保留当前缺口查询所需的 `condition`、`domain` 和来源资格，经工具边缘生成旧消费者所需的现行状态。缺候选是可补证结果，坏 schema、禁用 ABI、非法映射和实际歧义是诊断。

真实诊断枚举名是 `ErrorCode`。增加 `unsupported_abi`、`unsupported_version`、`ambiguous_template`、`unauthorized_rebinding` 及其稳定 wire 拼写，`overflow` 复用。边界捕获现有 `DiagnosticError` 并原样传递，类型/引用失败携指针转成诊断。C++ 解码和 canonical 输出只在边缘使用 `StructuredValue`。所有对象引用经库固定其生命周期，公开结果不借用已释放的解码树。 [当前错误与结果类型](/home/prologue/src/engine/core/contracts/diagnostic.hpp:11) · [现有工作起源和实例化接缝](/home/prologue/src/engine/core/templates/library.hpp:38)

#### 五层对象

下列字段表为封闭对象。`?` 表示可省字段。枚举、引用目标、i64 边界和集合唯一性由两端检查。集合型数组按具名键规范排序，成员向量、依赖于执行顺序的操作与结果序列保留语义顺序。地址为 64 小写 hex，外层 `id` 不进自己的预映像。

| 对象 | 正文字段及行形状 | 地址 |
|---|---|---|
| `TemplateInterface` | `{schema_version,parameters,ports,resource_slots,state_slots,comm_groups,boundary_effects,boundary_aliases,causality}`。端口 `{name,direction,use,operand_type,relation,timing}`。效果 `{port,state_slot,mode,permission}`。别名 `{port,state_slot,target_port,target_state_slot}`。可达 `{from_boundary,to_boundary}`。 | `DigestDomain::interface` |
| `TemplateDefinition` | `{schema_version,interface_id,parameters,graph,child_slots}`。子槽 `{slot,interface_id,arguments,member_input?,boundary_bindings}`，边界映射 `{child_boundary,parent_event}`。图行见下表。 | `DigestDomain::template_definition` |
| `TemplateFrame` | `{schema_version,definition_id,interface_id,resource_slots,pool_slots,group_slots,child_bindings}`。资源行 `{slot,role,kind,serial,alias_group?}`，池行 `{slot,role,state_slots,geometry,permissions}`，组行 `{slot,role,operation,direction,participants,payload_rule}`。子绑定 `{slot,frame_id,parameter_bindings,boundary_bindings,resource_bindings,pool_bindings,group_bindings}`。 | `DigestDomain::template_frame` |
| `TemplateEntry` | `{abi_id,action_kind,branch_tag,interface_id,guard,frame_id}`。资格和来源在 `entry_index` 行中，重新录制同结构不会改变 EntryId。 | `shared` 域，预映像 `{kind:"template-entry",entry}` |
| `TemplateLibrary` | `{schema_version,sglang_contract_digest,objects,entry_index,bindings,import_receipts}`。`objects` 是 `{interfaces,definitions,frames,entries}`，每项为 `{id,body}`。索引行 `{abi_id,action_kind,branch_tag,entry_id,qualifications,sources}`。绑定行 `{binding_id,abi_id,worker_role,domain,resources,pools,comm_groups,entry_ids}`。 | 库指纹可用现有 `shared`，预映像 `{kind:"template-library",library}`。收据不引用包含它自己的库指纹。 |

使用数值 `schema_version:2`。`parameters` 为 `{name,type,minimum?,maximum?,values?,derived?}` 行，类型 `i64|enum|bool`，i64 必须有有限已验边界。`resource_slots`、`state_slots`、`comm_groups` 的声明、可见权限和别名分别以具名槽绑定。状态槽键沿用 `{owner_scope,state_domain,slot_name}`，带 `value_type,permissions,aliases`。端口 operand 为有 tag 的 `unit|tensor|state_slot|signal|metadata`，tensor 复用 Stage 1 dtype 与 `TensorRule` 的封闭类型。`timing` 为 `{anchor,wait?,rendezvous?}`，`anchor` 由可见端口身份规范归一，`wait` 为 `{begin_boundary,resource_slot}`，`rendezvous` 为具名边界。`port` 在其所属 interface 内按 `(direction,name)` 唯一，引用必须带方向，或使用由两者构造的唯一边界键。

| Definition 的 `graph` 成员 | 封闭行结构 |
|---|---|
| `scopes`, `resources`, `events` | scope `{slot,parent_slot,kind,owner_action_slot}`。resource `{slot,kind,role,serial}`。event `{slot,scope_slot,resource_slot,semantic_role}`。 |
| `ports`, `edges` | 图端口 `{boundary,event_slot}` 将 Interface 端口连接到图。边 `{from,to,relation}`。端点是具名本地图事件或 `{child_slot,boundary}`，由 tag 区分。 |
| `work` | `{slot,scope_slot,resource_slot,kind,start,finish,physical_work,repeat_count,copy?}`。原语、几何表达式和具名 copy 走现有 Stage 1 物理约束，求值后为单个原子项。 |
| `state_accesses`, `maps` | 状态 `{state_slot,kind,start,finish,permission,regions?}`，`regions` 使用已有 checked 状态范围表示。`maps` 为 §2.6 的带具名 IR。 |

资格行 `{source_id,profile_id,witness_digest,covered_guard,independent}`，来源行 `{source_id,action_id,scope_anchor}`。部署和路径留在库绑定或产物路径描述，时长和训练样本留在 Stage 5 现役资产。地址统一使用 `E/core/contracts/json.hpp:167–173` 与 `P/common/io.py:21,195` 的现有域。`template-frame` 已登记，Entry 等复用带 kind 的 `shared`，无需新增前缀、改动 Stage 1 向量或借用 `action` 表示模板条目。 [五层规定](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:691) · [现有双端摘要](/home/prologue/src/python/prologue/common/io.py:195)

#### CLI、发布与现役性能

- `templates <coarse> <out>` 写上述 v2。`instantiate <templates> <invocation> <coarse>` 是 SI-06 薄包装，只执行严格读库、读调用、选择与展开，输出既有 Stage 1 图。调用文件必填 `{schema_version,abi_id,action_kind,branch_tag,parameters,environment,resources,work,identity,bindings}`，可选 `{state_inputs,expected_interface_id,parent_requirements}`。`work` 在 ABI 边缘解成具名成员。一次调用无第二个展开器。
- `link-templates <sources> <out-dir>` 保留已有路径列表入口。闭合增量使用同命令的具型计划选项，计划闭表为 `{schema_version,targets,imports}`。targets 行 `{rank,library}`，imports 行 `{target_rank,source_library,source_entry_id,target_call,certificate,qualification}`。目标绑定、目标签名与资格由各自独立来源，命令先组装及验证全批再发布。候选目录写入已有 Runner 工作区，`LibraryStore` 发布前再次确认 expected base。失败时现用库、索引和 digest 一致。`query-template` 回传覆盖、候选和缺证据结果供既有补缺逻辑。 [现行链接与查询入口](/home/prologue/src/engine/tools/commands.cpp:265)
- 库读取统一解码一代对象正文。发布目录可通过对象地址去重落盘。`TemplateCatalog` 与 `tools/serving.cpp` 的存储清单层解析 `{id,body}`，解析后都走同一 `TemplateLibrary::read` 校验。单文件库同样走该校验。Python `template_matches` 重编译来源并逐层核对正文、地址和来源见证，不能只对比新库自己写出的 hash。
- 性能边缘集中一个旧资产投影。基线 `WorkCosts` 用完整旧 definition 正文作键，并按旧 interval ordinal 消费。对现行可表达模板由具型定义、规则与起源重建 `f201084` 使用的相同成本正文和 ordinal，保持原 `(domain,definition,interval,phase,operand)` 与既有字段，包括 `kind/role/operation/copy/repeat_count`。`work-identities`、`work-costs`、`cost-points`、固定图、acquisition/fitting、modeled `serve` 共用这一投影。对新 map 原语只在物理声明、几何、作用域及受证区间精确相同的情况下复用旧定价。无对应正文或证据时走现役成本缺口，补缺与样本仍写现有成本格式。测试用封板基线资产确认可对应模板的已证模型保持命中，确认 Stage 1 整项时长只乘一次。 [现役模型匹配](/home/prologue/src/engine/core/performance/work_costs.cpp:93) · [现役成本批查询](/home/prologue/src/engine/core/performance/work_costs.cpp:272)

### 2.3 InterfaceId、全四向闭包与可组合性

1. 由参数化原子工作边、typed 关系、状态效果和已验证子接口的可见边构造 DAG。子项贡献其声明的边界及全部可达关系。对每个可见端口建立稳定边界键。多个合法端口绑定同一事件时先建立唯一 `anchor`，再用 anchor 顶点调用 `visible_reachability`，扩展结果到端口键。该函数在基线明确拒绝重复 visible event。相同 anchor 的等价关系由 port timing 记录，避免为共享事件造出循环。
2. 将可达结果映射成 `{from_boundary,to_boundary}`，覆盖 `in→out`、`out→out`、`in→in` 和 `out→in`，包括中间私有路径。按两端具名键去重排序。状态别名由独立具名声明创建，先检查类型、owner、跨 scope 许可及权限子集。所有可见时序、状态与 alias 数据进接口预映像。
3. 用 typed 映射把候选可见边并入父层实际的约束 DAG。检查模式要求的边界、关系、权限与可达，再检查联合图无环。调用者给出 InterfaceId 时必须核验其身份与正文。未给时仍可按三元组找候选并逐个检查。新增边界条件不会跳过匹配，即使接口摘要相同。

叶 A `i→a→b` 有 `{i→a,i→b,a→b}`，叶 B `i→a,i→b` 只有前两项，因此正确实现计算不同 InterfaceId。父层附加 `b→a` 后，A 有 `a→b→a`，拒绝。B 可取拓扑序 `i,b,a`，在其他条件满足时接受。测试还须分别给两个输入间、输出到输入以及复合子调用的实际边，通过独立可达算法核对。 [Stage 1 可达实现](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [MF-04](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:701)

### 2.4 Guard 与候选等价判定

`GuardExpr` 用有限析取的合取式，wire 为 `{any_of:[{all_of:[Atom,...]},...]}`。空析取为假，空合取为真。Atom 为一个封闭 tagged union。

| `op` | 字段与含义 |
|---|---|
| `enum_in` | `{op,var,values}`，值来自已登记 enum 或 bool 域。集合非重复。 |
| `range` | `{op,var,lower,upper,lower_closed,upper_closed}`，边界 i64，处理 MIN/MAX 时直接比较。 |
| `linear_le` / `linear_eq` | `{op,terms,constant,rhs}`，每 term `{var,coefficient}`。只允许常量系数。变量来自参数、固定配置、可证状态、预计算成员归约四类声明。 |

变量按标准名排序，生成确定的系数求值顺序，系数合并与求值均受检。不存在未知变量默认零、变量相乘、回调、递归或动态代码。运行时缺可证变量得到缺证据，溢出产生 `overflow`。发布前验证整个 Guard 域的表达式中间界，不能证明安全时分域缩小或保留未证资格。

选择索引为 `(AbiId,ActionKind,BranchTag) → EntryId[]`。每个候选依次求 Guard、检查 Interface/父图可组合性、校验证书及所需实际绑定。对可同时适用的候选，比较在同一映射下的实例语义。规范语义包含边界闭包、完整工作点和次数、拷贝、状态效果、相关排序和已知子编排。相同接口只证明调用契约，不能替代内部工作和效果等价。

静态重叠判定用有限域上的精确整数搜索。先做 enum 和 interval 相交，用线性约束的上下界剪枝，消去常量与小域，剩余按确定顺序二分有限区间直到得到相交见证或穷尽。上下界计算使用可证明不溢出的中间域，无法计算时跳过该剪枝，叶点按同一受检求值器判断。先用规范符号图相等证明等价。符号形式不等时，在交域寻找实例差异见证，有限穷尽也可证明等价。限制发布证明的节点预算，超预算保留 `unverified` 及待补见证，禁止进入多候选静态覆盖声明。运行时已知具体调用可直接比较当次具型实例，语义不相容时报 `ambiguous_template`，等价按 `(DefinitionId,FrameId,EntryId)` 排序选首个且保留来源。未能证明的关系不当作静态歧义或等价。 [蓝图选择与资格判据](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:703) · [Guard 片段](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:737)

### 2.5 RebindingCertificate 与活增量

证书正文固定 `{source_interface_id,target_interface_id,resource_map,pool_map,comm_group_map,state_permissions}`。资源行 `{source_slot,target_slot}`，池行 `{source_slot,target_slot,page_size,generation,layout}`，组行 `{source_slot,target_slot,rank_map,operation,direction,payload_rule}`，`rank_map` 行 `{source_role,target_role}`。状态行 `{from_slot,to_slot,permissions}`，`from_slot/to_slot` 均为完整三元组。`ImportReceipt` 为 `{schema_version,source_library_digest,source_entry_id,target_binding_id,interface_id,certificate_digest,qualification_digest,imported_entry_id}`。候选发布摘要在收据外另由 Store 记录。

验证以下条件后才创建新库。

- 所需 resource slot 映射完备，物理资源 kind、serial、方向、角色和已声明别名相容。不同源槽映射同一实际槽只允许源接口已声明的同一别名组，将组折叠后映射仍为双射。
- pool 缓存几何、页尺寸、代际和作用域相容。目标状态许可须覆盖源效果所需的权限，映射声明的权限须是接收者实际权限的子集。证书也不得把源只读义务升成写。
- 通信实际参与集合大小、rank 角色、方向、操作和载荷规则相容。物理 rank、pool 实例和层号允许按具名证书变化，可迁移性来自相同的几何及明确授权。
- 来源引用递归完整、无环，无未绑定外部状态、资源、拷贝或子接口。比较具型正文和重建的接口，校验全部内容地址及证据。恶意或错误证书返回 `unauthorized_rebinding`，缺失引用返回 `invalid_reference`。
- 原库值不变。`local.cpp` 在候选库累积对象、资格和收据，互相验证无冲突后交还新对象。`TemplatePublication` 确认增量匹配已资格的目标 worker 及查询。仅有叶证据时可先存来源，不能据此建立未观察过的服务角色或为祖先声明整段覆盖。重复同内容导入幂等。

`templates.py:65` 的 `same_worker`、`E/adapters/sglang/templates.cpp:379–429` 的环境裁剪及“前景 lane”旁路，统一替换为具名 worker 匹配、Interface 与证书。`verify source --from-session` 仍从原独立证据重编译并对照。 [增量入口](/home/prologue/src/python/prologue/host/libraries/increment.py:122) · [当前闭合导入接缝](/home/prologue/src/engine/core/templates/local.cpp:45)

### 2.6 `map_members` IR 与 prebuilt

```cpp
struct MapMembersExpr {
    MemberInputRef input;
    MemberSlot member_slot;
    std::optional<IndexSlot> index_slot;
    MemberBody body;
    std::vector<MapResult> results;
    std::vector<MemberReduction> reductions;
};

Result<MapExpansion> expand_members(
    const MapMembersExpr&, std::span<const MemberRecord>, const InvocationBindings&);
```

`map_members` wire 为 `{input,member_slot,index_slot,body,results,reductions}`，`index_slot` 为具名槽或 `null`。`input` 明指调用中已声明的有序成员向量。`MemberRecord` 至少有 `{request_id,prefix_len,extend_len,page_layout}`，其中页布局为 `{pool_slot,page_size,page_table,tail_page,allocated_pages,released_pages}`，无尾页时显式 `null`。角色所需 grammar、撤回、释放与队列状态为额外具名具型字段。

`body` 为 `{captures,events,edges,work,state_accesses,yields,adjacent_edges}`，共用 §2.2 的具名引用和原子 work。captures 行 `{slot,source,type}`，yields 行 `{slot,type,value}`，相邻边 `{from_member_event,to_next_member_event,relation}` 明示跨连续成员关系。其结果为 `{name,yield_slot,type}`，归约行 `{name,op,input_yield,type}`，`count` 的 `input_yield` 为 `null`，其他均引用合法 yield。验证禁止递归、任意回调、越界 capture、重名、错误类型，以及无顺序或显式归约的共享状态写。`body` 的资源通过父 Map 捕获，明确列出跨成员的串行链及可见端点。

展开先验证完整成员、唯一身份、非负几何、表达式及资源上限。按原生 i64 下标复制具名事件和工作，用 `(map_slot,index,local_slot)` 生成稳定局部身份。把声明的相邻边写入唯一 DAG，使用实际页及 state binding，按原生下标 gather，最后校验。算术与分配增长上限在提交前检查，失败不产生部分 `CoarseGraph`。

| 归约 | 顺序与空序列 |
|---|---|
| `count` | 成员计数，i64 受检，空得 `0`。 |
| `sum` | 按下标 `checked_add`，空得 `0`，中间越界即拒。 |
| `min` / `max` | 同型 i64，结果类型 `optional<i64>`，空得 `null`。 |
| `all` / `any` | 严格 bool，空分别为 `true`、`false`。 |

上游 prebuilt prepare 在 `decode_schedule_batch_mixin.py:25–108` 有成员拷贝循环和真实批级分配、采样信息。commit 从同文件 `:110` 开始，`decode.py:1827–1847,1873–1938` 决定 prebuilt 路径及结果。`managers/scheduler_components/batch_result_processor.py:82` 是独立结果入口。`SG/shared/disaggregated_calls.py:266–293` 生产三种动作。为三种动作各编译一个基于成员向量的模板和归约，按真实成员级边界展开，批级分配或发布仍用显式外层原语。去掉 `SG/shared/resources.py:438` 相关 `eq(members,K)` 守卫生成。不同实际 grammar、retraction 或返回许可可有有限语义 Guard，不按 K 复制。`K=0` 的 map 本体产生零设备、宿主工作和状态效果，已证空输入的外层宿主语义按原样建图。 [原生 prebuilt 实现](/home/prologue/third_party/sglang/python/sglang/srt/disaggregation/decode_schedule_batch_mixin.py:25) · [BP:735](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:735)

## 3. 包 B · `sglang_contract.json` 单一真源

### 3.1 封闭 Schema 与首批词表

顶层为 `{schema_version,framework,framework_protocol_version,abi_revisions,action_kinds,control_ports,signals,resource_calls,collective_payload_consistency,ipc}`。`schema_version=2`，`framework="sglang"`，`framework_protocol_version=2` 表示框架声明协议代际。Stage 2 命题要求的 `abi_revisions` 在 BP:721 的闭表上明确补入，当前仅登记上述完整 40 位 SHA。该版本号不改变 Stage 2 现行 Broker frame。两个 decoder 对未知字段、重复 ID、错 enum、引用悬空以及不合法方向返回结构化失败。

| 子块 | 行形状与内容 |
|---|---|
| `action_kinds` | `{id,role}`，role 为 `scheduler|worker|resource|communication`。首批涵盖 `run_batch,launch,output_prepare,output_skip,segment,query,host_read,metadata_collective,signal_record,signal_wait,stream_wait,kv_reservation,gather,embedding,prebuilt_prepare,prebuilt_commit,prebuilt_result`。编译现役 producer 清单还要覆盖 `batch_transform,batch_sync,batch_sync_exchange,allocation,allocation_prefix,allocation_member,eviction,publication` 和具有原生见证的子动作。动态拼写在 producer 显式归一到词表，未知动作拒绝。 |
| `control_ports` | `{id,direction,use,payload}`。`direction=input|output`，`use=control|data|metadata|signal|state`，payload 为 `unit|tensor|metadata|state_ref|signal_ref`。登记 `call.enter` 入、`call.return`/`caller.return` 出及现役 `device.enter` 等施工影响涉及的端口。动态 operand 名由对应具名 schema 验证，方向和类型受同一声明约束。 |
| `signals` | `{id,port_id,gate}`。`completion`、`transfer.complete`、`reservation.ready` 绑定其显式端口，gate 使用 `input|completed|pd_ready`。真实标识、actor/rank 和事件归属由当前输入验证，词表不创造 signal 事件。 |
| `resource_calls` | `{op,operation,resource_kind}`。录入 `declare_resources,free_slots,capacity,slots,allocate,bind_prefix,release_request,release_pages` 的现役形态，以及 `state_slots` 的 `declare,available,allocate,bind,release`、`prefix` 的 `match,insert,lock,evict`。allocator/radix 动作用 `pages.free/flush/sort` 和 cache 现有语义。无子操作处用 `null`。 |
| `collective_payload_consistency` | `{operation,rule,ports}`，rule 为 `uniform|split|expert|p2p`，port 行 `{id,direction,use,payload}` 或引用一个具名端口声明。uniform 为 `all_reduce,quant_all_reduce,broadcast,all_gather,all_gather_into_tensor,reduce_scatter,reduce_scatter_tensor,reduce`。split 为 `all_to_all,all_to_all_single,all_to_all_v`。expert 为 `dispatch,combine`。p2p 只有 `transfer`。 |
| `ipc` | `{management_opcodes,worker_opcodes}`。管理清单严格为 `hello,run_job,cancel_job,shutdown`，引擎 Stage 3 实现归属不变。worker 行 `{op,role,body_tag}`。列入 `advance,await_progress,hello,reset,teardown` 的已封板框架词表，并登记 Stage 2 现役请求 `input,idle,clock,action,describe,action_values,read_result,completed,observed_completion,completion_notice,protocol,ready,stopped,wake,cpu_post,cpu_wait,kv_enqueue,kv_reserve` 及资源操作。管理、worker 方向、Stage 2 broker envelope 与进程内 `metadata_*` 等查表分别校验，仅对既有协议使用者启用。 |

`uniform` 按**同一端口角色**核对参与者的 dtype 和已声明形状关系，gather/scatter 的输入输出可以有不同元素数。split 验源/目的方向及逐对端行数一致、各侧总和及实际 rank，expert 验 route、专家角色和已证 rows，p2p 验仅有 source/target、相应方向和实际 bytes。原生 HCCL、Gloo、专家后端 API 名保留在观察边缘，结构记录产出 `transfer`。零元素是可声明事实，能力取决于 profile 和原生资格。`E/adapters/sglang/templates.cpp:24–40` 与 `AS/host/services.py:108,198–201` 的列表分类由同源读取替换，计价以往提取的实际 buffer 不变。`E/core/serving/controller/native.cpp:343–453`、`resources/service.cpp:22–168`、`SG/control/broker.py:59–119,137–142,199–248` 集中验证；旧 dispatch 函数继续承担行为。 [蓝图共享契约](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:714) · [C++ 双写原点](/home/prologue/src/engine/adapters/sglang/templates.cpp:24) · [Python 双写原点](/home/prologue/src/python/prologue/integrations/platforms/ascend/host/services.py:105)

### 3.2 嵌入、安装和校验

1. **CMake。** 仿照 `E/CMakeLists.txt:6–9` 的输入依赖登记，但独立处理 SGLang 文件。`file(READ ... HEX)` 生成 `constexpr` 字节数组，长度显式，无符号 UTF-8 精确保留换行和末尾字节。把 JSON 与生成模板加入 `CMAKE_CONFIGURE_DEPENDS` 和 `engine_inputs`，使输入一变两个 ELF build ID 同时变化。`contract.cpp` 一次 `JsonDocument::parse → root_view → decode`，以原始字节 SHA 和 `content_id(DigestDomain::shared, root)` 登记。提供 CLI/版本收据可查的契约身份，现有 Runner 的版本字段继续可读。
2. **根 wheel 与 editable。** 在根 `[tool.setuptools.data-files]` 的同一 `share/prologue` 列表加该文件。安装态根据 distribution metadata 解析自己所属的资源记录，校验唯一来源。editable 明确从当前 `src/python` checkout 的配对 `src/shared` 取文件。两条路都与当前工作目录无关。配置出错、文件缺失或来源冲突立即失败。
3. **采集与控制。** `docker/images/sglang/Dockerfile` 将同一个 `src/shared/sglang_contract.json` COPY 到采集 wheel 构建上下文，采集 pyproject 以同样 data-files 规则安装。控制 Dockerfile 基线卸载 `prologue-collection`，所以在卸载之后，从同一构建上下文显式安装同一文件到控制 Python 的 `share/prologue` 数据位置。控制加载器解析该固定位置，无需依赖采集 wheel 留下的文件。映像内分别在无设备、无网络条件下执行资源读取 smoke。Stage 6 再统一 wheel 构建。 [根包配置](/home/prologue/pyproject.toml:38) · [采集镜像安装](/home/prologue/docker/images/sglang/Dockerfile:41) · [控制镜像卸载与入口](/home/prologue/docker/images/control/Dockerfile:7)

**MF-01。** 本轮只读核对 `src/shared/cost_families.json` 原始 SHA-256 为 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。该文件以及 `P/host/performance/registry.py:114–140`、`E/core/performance/service_model.cpp:127–133`、CMake `service_catalog` 生成原头的规则均保持。验收同时比文件哈希、成本目录加载与原模型选择结果，覆盖资产读端。 [现有 Python 成本目录](/home/prologue/src/python/prologue/host/performance/registry.py:114) · [现有 C++ 嵌入](/home/prologue/src/engine/CMakeLists.txt:6)

## 4. 包 C · 显式 ABI、PP 槽位和结构提纯

### 4.1 运行期黑魔法清理与握手

全仓 `src/python` AST 实际扫描命中 `SG/shared/selection.py:51,90,123,145,151,155` 的源码读取、执行与 trace 管理，以及 `SG/control/requests.py:102` 的 `sys._getframe`。`selection.py:52,62,80,124` 是同一 AST 变换链。删除 `AllocationPrefixes` 的运行期编译、`AllocationIndices` 的源码行号映射和 `AllocationIteration.observe` 的 locals 读取。普通 `HookTable.around` 继续用于真实方法边界，runner 内部不克隆函数、不改 code object。 [原 AST 执行](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/selection.py:43) · [原 trace 边界](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/selection.py:114) · [栈窥探](/home/prologue/src/python/prologue/integrations/frameworks/sglang/control/requests.py:102)

`SG/abi/registry.py` 以显式 profile 注册取代缺省、alias 和提交前缀选择。调用 `select(revision: str, capabilities)` 时须交完整、严格匹配的 revision。原 `default_revision` 若仍供受控默认镜像命名使用，改为明确的镜像配置常量，`abi()` 不从它补缺。`SG/acquisition/bindings.py:108–113` 的宿主入口从显式选项或受信部署和镜像身份记录取得完整 SHA。worker 启动在加载行为 hook 前核对 `framework_protocol_version`、profile 表、上游完整 SHA、构建期 patch ID、加载模块来源、所需方法与签名、运行方式和所需 PyTorch 能力。不匹配报 `unsupported_abi`。C++ 行为注册读取同一 `sglang_contract_digest` 并验证库和调用携带的身份。Stage 3 新 Worker 握手使用这些字段，Stage 2 不提前引入新的 IPC envelope。 [当前容错选择](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/registry.py:21) · [镜像 revision 来源](/home/prologue/docker/build_inference.sh:5)

**固定 revision 的插入方式。** `docker/build_inference.sh` 验证干净的官方 checkout 与确切 gitlink；`install_sglang.sh` 在 `/opt/prologue/sglang` 的构建副本核对 patch 涉及文件原始摘要，再应用经过 review 的静态 patch 并登记结果摘要。patch 写明真实执行点及回调签名，回调模块支持无订阅时的直通。`inspect.signature` 只用于已登记符号和回调的存在与签名验证。安装产物记录完整提交及 patch 身份，运行时核对模块来自该安装位点，单独设置 revision 环境变量不足以通过。两镜像使用相同已打补丁上游，gitlink 与仓内副本保持原样。

回调所有权绑定 scheduler 或观测 session，使用作用域 context 与 `finally` 清理。需要跨若干 native 调用共享的槽位和分配器事实由该 session 的 `ContextVar` 持有。无全局 observer，session teardown 和连续作业后必须恢复空上下文。注册原生 hook 的进程级机制与每个 session 的回调数据各自明确生命周期。 [当前构建副本安装点](/home/prologue/docker/images/sglang/install_sglang.sh:3) · [现有 scoped hook](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:78)

### 4.2 普通 PP、PD prefill、PD decode 的槽位

上游没有能在所有空槽和正常槽都交付 `mb_id` 的现成公开回调。`recv_requests` 在实际批选择前调用，`run_batch` 在空槽不会调用。使用 §4.1 的构建期 patch 在三个现有 loop 各加入槽入口、批选择结果和槽退出。原有通信循环和判断继续由上游执行。

| 路径 | 可核实的上游边界 | 框架接入 |
|---|---|---|
| 普通 PP | `U/managers/scheduler_pp_mixin.py:68,93–101,110–116`。当前 `mb_id` 来自 `range(self.pp_loop_size)`，`recv_requests` 后才调用 `get_next_batch_to_run`。 | 进入 slot 后 `NativeRequestReceiver` 从显式上下文判断 `slot==0`。`self.cur_batch` 赋值后报告该 slot 的批选择，再由原循环运行 proxy、streams 和结果。 |
| PD prefill PP | 同文件 `:171,222–235,241–258`。先接收和处理传输队列，`get_new_batch_prefill` 后还有 DP 同步。 | 以同步后、实际设给 `self.cur_batch` 的值报告 `has_batch`。保留 prefill transfer、wait、bootstrap 的原生边界。 |
| PD decode PP | 同文件 `:349,367–381,387–405`。真实 retract、prealloc 和 transfer consensus 先于选择。 | 以 `get_next_disagg_decode_batch_to_run` 之后的 `self.cur_batch` 报告批选择。prebuilt 槽照常计数，proxy 仍按原 lane 条件进入。 |
| 生命周期与非 PP | 同文件 `:540–552`，`U/managers/scheduler.py:4154–4178`。非 PP 路径另见 `scheduler.py:1522,1561`、`disaggregation/prefill.py:476,509`、`decode.py:1757,1789`。 | PP 使用 `pp_size + pp_async_batch_depth` 的原生结果。当地非 PP 接收按其原生循环调用，以单槽模式处理旧 idle/poll 行为，不从普通 PP 槽状态推断。 |

回调接口为 `slot_scope(scheduler, mode, round, slot, loop_size)`、`slot_batch(scope, has_batch)`、`slot_end(scope)`，每个实际 slot 在进入和退出时各一次。`round` 在同一路径正常完成全部 `loop_size` 个 slot 后增加，既不按 `pp_size`，也不按动作数或非空批数。`slot_scope` 进入时只有 `{round,slot,pp_loop_size}`，此时 `has_batch` 尚未知。最终发布的完整四元组把真实选择时的 bool 带入，早期 inbox 只消费已经确定的 slot 位置。PP 原程序按 `cur_batch` 判定的布尔语义继续由原分支传给观察者。报表的 empty occurrence 从完整 slot 记录得出，一个空槽不会生成伪模型工作。

`control/requests.py:100–137` 的 safe-wait、poll deadline、`round_started/model_ran/idle_reported` 逻辑仍在接收和 `slot==0` 的前一轮结算边界运行。`control/scheduler.py:134,245,260,370–374`、`pd.py:256–281`、`pipeline_signals.py:48–80`、`control/flow.py:189` 和 `observation/pipeline.py:88` 消费相同 slot 身份。`PipelineABI.control_context` 用它产生父槽和可核验 occurrence，同时保留实际 stream 等待和 completion signals。末槽完成与下一轮开始各有确定位置，连续空轮无需等待模型事件才推进。 [普通 PP loop](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:93) · [PD prefill loop](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:223) · [PD decode loop](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:368) · [原生深度](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:540)

### 4.3 分配器与 prebuilt 的实证切点

| 路径 | 原生事实 | 设计 |
|---|---|---|
| Extend prefix | `U/mem_cache/common.py:454–503` 中先建 `prefix_tensors` 与请求槽，`484–491` 按页分支，在 comprehension 里执行原 `t[-1:]` 或空 prefix 的原张量构造。 | 构建期 patch 仅把现有表达式提为具名 helper，在每个受证 member 的 `prefix_begin/finish(index,member,mode,result)` 作用域执行。cached 由实际 prefix 产生。token 分支不创建 paged prefix 见证。 |
| 朴素 extend | `U/mem_cache/allocator/paged.py:45–105` 现有逐成员 loop 和 `num1/num2/num3` 三组实写。通用 `alloc_extend:172–220` 走实际 kernel。`U/hardware_backend/npu/allocator_npu.py:50–98` 的平台路径存在 `<200` kernel 与 `else` naive 的真实分支。 | 在真实成员体及实际执行分支处发 `member_scope` / `member_effect` 回调，只有执行过的写入才有事实。平台区分从实际 dispatch 回调取得。一般控制可计算同一 profile 的可判定条件，缺平台见证时不推断其已经运行。测试用 CPU 形状及边界数据核对条件，保留设备资格为未证。 |
| Decode 分配 | `U/mem_cache/common.py:586–617` 的 token/paged 及 `last_loc`，`paged.py:222–259` 的页读取和分配。 | 记录实际 prefix、extend、页表、尾页和新增页。把“落已有尾页”与“新增页”建成可证几何，完整成员向量保留。通用 host 宣告保持与实际 allocator 身份一致。 |
| `pages.free` / Radix | `paged.py:261–272` 先处置空输入和 free-group，再对实际 page IDs 做 `unique` 与 `torch.cat`，目标是 `release_pages` 或 `free_pages`。`allocator/base.py:69–78` 有分组与合并，`radix_cache.py` 的 finished/unfinished 和 `evict` 可能调用实际 free。`SG/shared/resources.py:174–190` 读取瞬态目的容器是否为空，`control/resources.py:231–232` 还转发该布尔值。 | 删除 `release_target_empty` 的条件、控制返回解包和下游分支。`E/core/serving/resources/{service.cpp:159–168,kv_pool.cpp:149–153}` 同批把返回值保留为实际释放信息所需的单位结果，`released_pages` 数量按已知页面计算，保留重用策略、分组、非空输入与真实 merge/sort。CPU 空/非空对照逐条检查维护的页集合和具名拷贝。只有实证不同物理路径才增真实分支。 |
| Prebuilt 成员 | `U/disaggregation/decode_schedule_batch_mixin.py:25–108,110` 与 `U/disaggregation/decode.py:1839–1847,1873–1938`。prepare、commit、result 具有独立状态和输出边界。 | 同一 profile 捕获真实成员拷贝及 grammar/retraction、释放与发布条件。为能分解的成员区间生成 §2.6 IR。批级保留的空输入宿主工作须有真实原语证据。 |

基线搜到实际字段是 `release_target_empty` 和 `destination_empty`，以及现役的分组和延迟重用实现。验收检查模板及控制结果中无据此产生的 `noop/staged` 分裂，真实 `page_reuse` 一直保留。`SG/shared/batches.py` 与 `calls.py` 在请求进入时保存有序向量，`resources.py` 及 `kv_layout.py` 验页面和池的真实坐标，`configuration.py`/`expert_layout.py` 分别提供已声明角色与分割。观察、采样和验证继续带各自的独立 witness，不能拿聚合 token 数回填成员。 [原生释放](/home/prologue/third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:261) · [现有空目标分支](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:174) · [平台真实 dispatch](/home/prologue/third_party/sglang/python/sglang/srt/hardware_backend/npu/allocator_npu.py:50)

## 5. 确定性 CTest 与 CPU 制品门

### 5.1 注册和时间预算

`tests/CMakeLists.txt` 新注册 `stage2_template_closure`、`stage2_sglang_contract`，标签 `deterministic;stage2`。基线三个 Stage 1 case 在 `E/CMakeLists.txt:135–143`，同批加 `deterministic;stage1`。`P/host/cli/self_check.py:8–20` 扩为五名称和必需标签的唯一性校验，以 CTest JSON 机器输出验证。沿用 `--parallel 3`，运行全部五项。已有编译、测试驱动、CLI 输出失误均返回非零。

| 门 | 发布预算 | 度量方案 |
|---|---|---|
| 原生 C++ 子套件 | 累计 `<2.0s` | Stage 1 原生测试和新模板原生测试各在驱动内单调计时，输出单项和累计。Stage 2 新 C++ 向量目标 `≤0.45s`。 |
| 五套完整确定性门 | wall `<5.0s` | 已构建 Release、固定工具链、固定并发 `3`。Stage 1 终裁完整入口上界约 `2.334s`，Stage 2 两套各以 `≤0.90s` 设计，留启动、调度与抖动余量。预算由实际收据验证。 |
| 完整环境与专项检查 | 独立记录 | 构建、首次 Torch 引入、wheel 和镜像资源检查、真正加载固定上游的 CPU 回调 smoke、Ruff、无环、裸机制品、阶段交接。快速测试保留真实引擎文件与 Unix peer。 |

不靠放宽失败退出或删除 Stage 1 负例达标。测试的临时文件、控制 socket、stdout/stderr 进入构建目录。宿主自动导入模块无 Torch/设备 SDK，运行框架 CPU worker 的测试可在专属进程中有控制地加载 CPU 依赖。 [现有入口](/home/prologue/src/python/prologue/host/cli/self_check.py:8) · [Stage 1 时间证据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/verdict.md:33) · [权威门控](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:950)

### 5.2 正负反例和独立预期

| 套件 | 必过正例 | 必拒负例与验证方法 |
|---|---|---|
| `stage2_template_closure` · 接口 | 手写四向预期可达、叶 B 加父 `b→a` 可组合。同 anchor 多端口正确归一。拓扑重编号不改地址。 | 叶 A 与 B 摘要不同，父图拒 A。缺方向、坏别名、未知槽、伪造 causal 正文拒绝。预言机用独立小图闭包和固定 canonical 字节。 |
| 同套 · Guard/重绑定 | enum、区间、线性关系、重叠等价确定选代表。合法跨 rank/pool/layer 绑定，导入幂等、来源仍可验。 | 实例冲突报 `ambiguous_template`。非线性/递归/缺证据、i64 溢出、权限放大、通信组越界、槽位映射缺项或非双射各拒绝。对候选失败前后库字节和摘要作独立对照。 |
| 同套 · map | `K=0,1,2,4`、异长成员、真实 grammar/retraction 情形、合法相邻边与结果顺序。`K=0` 的 count/sum、all/any、min/max 标记及零效果逐项检查。 | `MAX+1` 归约、重复请求、缺页、状态共享写缺顺序、缺 capture 拒绝。预期图及状态效果手写，独立于 builder。 |
| 同套 · 真实生产 | 用 CPU fixture 走 `project → templates → link-templates → query-template → instantiate`，执行 `TemplatePublication` 与 `verify source --from-session` 的独立重编译。补测现有成本 fixture 的旧 definition 匹配、`cost-points`、`given_work_ns`、`serve` 与局部工具。 | 三旧 CLI unknown command，旧 v1/alternatives 字段、被改地址、越权闭合导入和失败批次均拒。发布指针、原库字节及原成本匹配保持一致。 |
| `stage2_sglang_contract` · 声明 | 真实 C++ ELF 对拍本地 Python 载入的共享字节 raw SHA 和 canonical SHA。uniform/split/expert/transfer 的独立向量覆盖不同输入输出方向。 | 单侧形状、dtype、split 分区、参与集合错误和非标准 P2P 拼写拒绝。词表与能力判据分别执行。 |
| 同套 · ABI 与 PP | 版本化边界的 CPU driver 对普通 PP、PD prefill、PD decode 分别跑前、中、尾空槽和连续空轮。至少两个 PP rank、`pp_size=2,pp_async_batch_depth=2`，期望槽 `[0,1,2,3]` 和下一轮 `0`，验证早期 ingress 和后期 `has_batch`。 | 错 SHA、缺 marker、错签名或 origin、未知 profile、遗漏空槽、轮次漂移、跨 session 残留均失败。独立 CPU smoke 加载实际固定版 patched loop 与 CPU peer，断言观察到真实回调位置。 |
| 同套 · allocator 与卫生 | 空/非空目的页容器、grouped/deferred、真实 `page_reuse`、不同 prefix/extend 与页表；复用原生分支行记录实际执行点。 | 禁隐藏 `release_target_empty` 分支和运行期 `exec` / `sys.settrace` / `sys._getframe`。用 AST 解析调用及导入别名，辅以源码符号搜索。逐头检查无 nlohmann/legacy，成本文件固定 SHA。 |

普通 PP、PD prefill、PD decode 的轻量 driver 直接消费正式 profile callback 实现和手写槽脚本。重量 smoke 在同一提交构建的上游副本执行带插入点的实际循环，边界阶段替换张量/通信执行为 CPU 输入和受控退出，验证原循环调用顺序。该证据只资格化 CPU 回调和结构协议。 [阶段 2 验收矩阵](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:965)

### 5.3 `stages/stage-02/build-receipt.md`

交付以下可复核证据。

1. `f201084` 差异、submodule gitlink、构建副本 patch 的前后摘要、ABI marker、资源声明的原始 SHA 与 canonical SHA、成本文件固定 SHA。注明每条现役调用的迁移入口与删除扫描范围。
2. 无网 Release 重建命令、固定 ARM64 工具链摘要和完整警告输出，双 `-static` ELF 的 `readelf -h -l -d -V`、SHA、build ID 和运行期共享声明摘要。
3. 同 SHA 的两个 ELF 在 openEuler 22.03 裸机通过 `--version-json`、`project`、`action-layouts`、`templates`/`link-templates`、`instantiate`、`local_graphs actions/expand`、CPU `serve`、`serve-batch`。记录保留命令和已删除旧命令的退出证据。
4. 根 wheel、editable、采集镜像、控制镜像读取资源的定位与摘要，两镜像用无设备 CPU 启动校验。记录实际 patched 普通 PP、PD prefill、PD decode 的槽位结果及初始化、退出与异常后的回调清理。
5. CTest 五名称注册 JSON、逐条退出、实际 C++ 累计与完整入口 wall time、真实五层对象与旧计价兼容证据。附逐头 `-fsyntax-only -H`、Ruff、无环导入和宿主无 Torch/SDK 顶层导入结果。

本轮为只读规划，核对了固定提交、现役调用、源码边界、AST 命中与成本目录哈希，使用 **0 卡秒**。构建期 patch 的实际兼容性、镜像安装、双 ELF、五套 CTest 耗时及裸机 smoke 待 Step 3 制品收据验证。