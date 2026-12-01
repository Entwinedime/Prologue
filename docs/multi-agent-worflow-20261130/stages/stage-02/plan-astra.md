# Stage 2 独立盲规方案（planner-astra / gpt-6.2-astra xhigh）

## 一、架构总纲与第一性原理裁决

本轮核对的主仓提交为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang 提交为 `4e155ecc31af486c2878af4943a41c8378f69525`。Stage 1 终裁书列出的 `f296662` 是该阶段起始基线。以下现役锚点均以 `f201084` 工作树为准。Stage 1 结转的同构 scope 入向引用排序和 `ECHILD` 排空截止仍归 Stage 6。[Stage 1 终裁](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/verdict.md:37) · [Stage 2 命题](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/mandate.md:5) · [同批切换矩阵](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:965)

**施工裁决。** 模板编译、发布、查询、局部展开、增量导入和 serving 共用一个经过资格验证的库对象。每次选择都必须能回答四个问题：哪些实际参数使候选适用，父图能否接入它，目标 worker 是否授予它需要的权限，以及选中实现来自哪个独立来源。仅凭相同角色、相同成员数或相同端口列表，均不能推出可替换性。

| 维度 | Stage 2 交付与验收 |
|---|---|
| D1 目标 | 从有来源的原生结构构造可复用的具名参数化 DAG。价格、运行时间、部署路径在结构身份之外。 |
| D2 能力 | 保留生产建库、增量发布、条件发布、独立来源验证、单次 `instantiate`、局部展开及正向预测。缺乏证据时可返回带原因的结构缺口。 |
| D3 原理 | 内容寻址区分正文，边界可达性决定因果可组合性，具名证书决定可用权限，实际成员向量决定展开。四项分别验证。 |
| D4 分层 | 下层依次为 `contracts`、`graph`、`templates`、`adapters`。每层只依赖其下层。旧 serving 和 performance 在消费侧转换，禁止从净室目标回链 `prologue_core`。 |
| D5 正确性 | 先验证对象和引用，再构造索引。Guard 使用有界整数语义，候选冲突须有共同适用输入和语义差异见证。导入失败保留原库。 |
| D6 实现 | 复用 `JsonDocument`、`StructuredValue`、`Result<T>`、受检算术、`CoarseGraph`、`visible_reachability`。禁运行期源码改写、逐行追踪、栈窥探。 |
| D7 性能 | 桶内检索，缓存已验证对象与配对证明。最坏情形有显式预算和未证实结果。Release 热门按墙钟验收。 |
| D8 演进 | 一个 v2 模板格式，一个 SGLang 声明文件。Stage 3 接手管理/Worker 生命周期，Stage 4 接手采集资格，Stage 5 接手成本契约，Stage 6 接手最终双库编排。 |
| D9 证据 | 用独立小图、整数穷举、原生槽位标本、跨语言字节比较、真实增量入口与静态 ELF 验收。源码推断、CPU 验证和设备实测分列。 |

`MF-01` 的冻结基准为 `src/shared/cost_families.json` 原始 SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。本阶段仅新增 SGLang 声明。现役成本嵌入、解码、安装位置及三个 `work-identities` 生产调用继续工作。Stage 3–6 模块本轮的修改范围限于读取 v2、提供显式事实、调用新选择/导入接口，以及维持已有外部行为。[CMake 成本嵌入](/home/prologue/src/engine/CMakeLists.txt:6) · [Python 成本加载器](/home/prologue/src/python/prologue/host/performance/registry.py:113)

## 二、Producer–Consumer Lockstep Closure

表中 `T/` 指 `src/engine/core/templates/`，`A/` 指 `src/engine/adapters/`，`P/` 指 `src/python/prologue/`，`S/` 指 `P/integrations/frameworks/sglang/`。每个数字均为现役行号。`NEW` 行给出接入锚点。

### 2.1 模板内核和 C++ 消费者

| 路径与锚点 | 操作 | 同批切换 |
|---|---|---|
| `T/supplement.cpp:139,261,296,300`；`T/library.hpp:204,222,232,275` | DELETE / REWRITE | 删除 `CandidateBindings`、`join_observation`、`evidence`、`supplement`、`ObservedBranch` 及 `frame.alternatives`。没有独立 `supplement.hpp`。真实分支变为普通 Entry。 |
| `T/library.cpp:287,327,368,373,380,416` | REWRITE | 删除递归 alternatives 编解码、本地位置 ID、内联旧定义回退。唯一入口读取封闭 v2、核对内容地址、解析引用、冻结对象。 |
| `T/families.cpp:15,81,178`；`T/selection.hpp:27,51`；`T/selection.cpp:122,142,241,253,297` | MERGE / REWRITE | 索引构造、入库配对检查、单点 `select/query` 同属 `selection`。删除地址遍历、按样本变体推家族和 `families.cpp` 构建项。仓内没有 `T/families.hpp`。`core/performance/families.hpp.in` 是活跃成本资源。 |
| `T/entries.hpp:18`、`T/entries.cpp:19,305` | REWRITE | 保留动作切割、原始事件映射、嵌套动作、跨切口的 signal/rendezvous。输出具名闭合叶，维持 action-layout 与独立局部对照。 |
| `T/production.hpp:11,17,22,28`、`T/production.cpp:31,246,275,309,327,366` | REWRITE | `TemplateDeclarations → Library` 只编译一次，校验观测参数、KV 范围、张量 shape 与生成正文。保留独立的观测 interval 来源给现役成本消费端。 |
| `T/interface.cpp:16,36,57,105` | REWRITE | 从完整子图生成四向闭包，显式处理共端点与子调用映射；映射缺失给诊断。 |
| `T/bindings.cpp:22,51,57,67,77,99` | REWRITE | 具型调用绑定、成员序列、Guard 以及具名状态授权，消除把某次观测参数当作选择权限的路径。 |
| `T/local.cpp:31,39,56,107,154,160` | REWRITE | 用同一个 `import_closed` 替换收集/链接中的可变改库路径。现役 `closed_leaf` 直接排除了 KV/slot access，需要改为“所有外部需要均由声明与证书覆盖”。 |
| `T/validation.cpp:38,126,148,153,255,283,288`、`T/instance.cpp:29,139,295` | REWRITE | 构造后验证、重算接口、受检展开、输出合法 `CoarseGraph` 和工作来源。删除递归变体校验。 |
| `src/engine/tools/commands.cpp:265,288,293,299,305,310,333,390` | MIGRATE / DELETE | 删除三旧命令实现及 392–394 三个注册；`templates/link-templates/query-template/instantiate` 调同一内核。`instantiate` 保留原命令名、输入文件数、输出粗图和非零错误退出，`SI-06` 有真实 CLI 测试。 |
| `src/engine/tools/local_graphs.cpp:29,34,41,85,126`、`tools/serving.cpp:103,114` | MIGRATE | `actions/expand` 和常驻/批量加载读取同一种库；删除 `PublishedTemplates` 对“无 object 就内联解码”的分支。单次、缓存、局部展开共用验证器。 |
| `core/serving/action.hpp:10`、`action_graphs.hpp:22`、`session.cpp:41`、`service_times.hpp:26,41`、`service_times.cpp:21,37`；`core/performance/work_costs.hpp:40,75`、`work_costs.cpp:158,231`，均相对 `src/engine/` | MIGRATE | serving 消费端把现役 `ServingAction` 转成 typed invocation。定义摘要到成本用稠密下标的映射只在单次成本投影中生成，并一致地映射 `origins`。保留来源、工作次序、计数与错误码。模板头不引用 serving 或 performance。 |
| `src/engine/tests/stage1.py:1022,1040,1052,1078`、`docs/design/development.md:66` | MIGRATE | 原生 runner 的建库、坏模板、成本、两份 ELF 夹具全部迁移。文档移除旧命令，保留有效查询和 `instantiate`。 |

### 2.2 实际发布、验证、工作负载入口

| 路径与锚点 | 操作 | 迁移后接口与验收 |
|---|---|---|
| `P/host/cli/commands/library.py:70,74,85`、`P/host/acquisition/replenishment.py:125,171`、`P/host/libraries/increment.py:122,139` | MIGRATE | session 发布、归档发布、缺口补充、条件发布进入同一个资格/导入路径。原 query、原录制、worker 身份、expected base 和已应用收据继续检查。 |
| `P/host/libraries/templates.py:8,54,94,116,138` | REWRITE | `observe` 保存独立的合格来源；`assemble` 以 recipient、donor 叶、具名证书调用 `link-templates` 的闭合导入；`publish` 在 candidate 上对原 query 回读。删除 `joined.replace(current)` 及导出前排序、剥掉本地 `id` 的过程。 |
| `P/host/libraries/release.py:15,24,35,54,75,88,104,128,146,166,205` | REWRITE | `TemplateCatalog` 存取 v2 根、对象、绑定和独立来源；`BoundTemplates` 投影 worker、部署和来源，`summarize` 按内容身份计数。保留路径越界校验。初始发布与增量产出同一格式。 |
| `P/host/libraries/store.py:48,53,69,80,86` | MIGRATE | 使用原 store 锁、journal、candidate 和 `before_commit`。只有所有结构、成本和原 query 验完才移动 current。已硬链接的旧对象不得原位改写。 |
| `P/host/acquisition/recording.py:118,148`、`production.py:231,256,263`、`P/host/registry.py:54` | MIGRATE | 初始发布保留每个观察者的职责与 deployment；registry 从具名 worker binding 取 domain，取消 `shard["header"]` 假设。 |
| `P/host/workflow/prediction.py:151,289,307`、`S/acquisition/target.py:45,115` | MIGRATE | 同步改 worker 源、链接路径、单次 task 与批程序。导入叶可以早于 worker 入库，不能增加参与者数。仅初始化证据可创建 worker。 |
| `P/host/cli/commands/verify.py:111,120,133,143`、`P/verification/core/source.py:441,452,527`、`P/verification/structure/local_graphs.py:55,127` | MIGRATE | 修正真实比较点 `template_matches`，去除 `enumerate(observed["definitions"])`。从独立源重编并比较规范正文、来源、绑定、展开图。保留 `--from-session` 和局部 `actions/expand` 路由。 |
| `P/host/cli/commands/cost.py:48,73,84`、`P/host/acquisition/costs.py:206`、`production.py:231`、`S/acquisition/readback.py:68` | MIGRATE | 三个 `work-identities` 调用继续使用原工作身份协议。验证 `host/acquisition/fitting.py:32`、`replenishment.py:192`、`S/acquisition/sampling.py:125,251` 等仍能按本次投影定位 definition/interval。不得把模板对象改版传染为成本格式改版。 |
| `S/acquisition/recipes/models.py:25,28`、`S/observation/receiver_samples.py:126,197`、`S/observation/probes/scheduler.py:70,76` | MIGRATE | 保留真实 prebuilt 微探针、配方及其目前的冷 KV 资格范围；按成员向量与实际页布局验证产物。某配方只覆盖冷输入，不能据此认证热前缀输入。 |

三旧命令在现役 Python 生产代码中的直接调用是 `templates.py:94` 的 `join-observation`。另外两条为 C++ 暴露的命令。`verify.py` 和 cost CLI 是间接消费者。仓库没有顶层 `tests/`；实际门控在 `src/engine/tests/`。删除检查须区分原生命令字符串、模板专属 `alternatives`、性能模型合法使用的同名字段，以及测试中故意构造的拒绝标本。[生产调用](/home/prologue/src/python/prologue/host/libraries/templates.py:94) · [命令注册](/home/prologue/src/engine/tools/commands.cpp:392) · [独立来源比较](/home/prologue/src/python/prologue/verification/core/source.py:441)

## 三、包 A：五层内容寻址模板与算法契约

### 3.1 五层模型、序列化和身份

以下是**拟实施**的 C++23 值模型。`Table<T>` 是按声明键规范排列、拒绝重复的 `std::vector<T>`，`Seq<T>` 是保序 `std::vector<T>`。两者的 wire 都为数组。`Id<Tag>` 存 32 字节并按 tag 分型；wire 为严格 64 位小写十六进制。发布接口只交付 `shared_ptr<const Library>` 或拥有生命周期的只读视图。临时 builder 独占未发布值。

```cpp
struct Interface {
    Version2 schema_version;
    Table<ParameterDecl> parameters;
    Table<PortDecl> ports;
    Table<ResourceSlot> resource_slots;
    Table<StateDecl> state_slots;
    Table<GroupDecl> comm_groups;
    Table<Effect> boundary_effects;
    Table<Alias> boundary_aliases;
    Table<ReachPair> causality;
};

struct Definition {
    Version2 schema_version;
    InterfaceId interface_id;
    Table<ParameterDecl> parameters;
    GraphIR graph;
    Table<ChildSlot> child_slots;
};

struct Frame {
    Version2 schema_version;
    DefinitionId definition_id;
    InterfaceId interface_id;
    Table<ResourceBinding> resource_slots;
    Table<PoolBinding> pool_slots;
    Table<GroupBinding> group_slots;
    Table<ChildBinding> child_bindings;
};

struct Entry {
    AbiId abi_id;
    ActionKind action_kind;
    BranchTag branch_tag;
    InterfaceId interface_id;
    Guard guard;
    FrameId frame_id;
};

struct Library {
    Version2 schema_version;
    SharedId sglang_contract_digest;
    ObjectTable objects;
    Table<EntryIndexRow> entry_index;
    Table<WorkerBinding> bindings;
    Table<ImportReceipt> import_receipts;
};
```

**封闭 wire 定义。** 采用下表作为解码器和 schema 测试的共同规范。`{…}` 中列出的键均必填，`?` 标记唯一可省略项。每层对象 `additionalProperties=false`；带标签联合每个标签只允许自己的字段。名称是非空 Unicode scalar 字符串，内部生成的 slot 引用使用具名路径段数组，避免字符串拼接产生歧义。数值字段按声明读取，整数拒绝 `true` 和浮点 token。所有集合先做唯一性验证，再按具名键的 UTF-8 字节序排序；有序成员、组 rank 次序、程序操作数、归约求值次序保持输入顺序。

| 类型 | 精确字段与语义 |
|---|---|
| `Interface / Definition / Frame / Entry / Library` | wire 键与上面五个 struct 一一对应。`Version2` 唯一取值为整数 `2`。`Entry` 随 v2 库解码，自身无需重复版本号。 |
| 参数 | `ParameterDecl{name,type,domain}`。type 为 `i64/bool/enum/members`。domain 分别为 `{min,max}`、`{}`、`{values}`、`{max_length,member_type}`，`member_type="request_pages"`。引用区分 parameter、config、state、reduction 的命名空间。 |
| 端口 | `PortDecl{name,direction,use,operand_type,relation,timing}`。名称含必要的作用域限定；方向、用途、关系用 Stage 1 图枚举。`operand_type` 为 `unit`、具型 tensor/metadata 或完整状态槽引用的 tagged union。`timing` 明示可见事件的具名等价类及语义时点，含必要的 wait/rendezvous 端点。共享同一事件的多个端口须可重建其等价关系。 |
| 资源、状态、通信 | `ResourceSlot{name,kind,role,serial,direction,alias_class}`；`StateKey{owner_scope,state_domain,slot_name}`；`StateDecl{key,value_type,permissions,pool_slot?}`；`GroupDecl{name,operation,member_roles,topology,direction,payload_rule}`。实际 group 成员绑定在 Frame。`Effect{port,state_slot,mode,permission}`；`Alias{port,state_slot,target_port,target_state_slot}`；`ReachPair{from_boundary,to_boundary}`。权限位为 `read/write` 的集合。 |
| 图 | `GraphIR{scopes,events,ports,work,relations,state_accesses,member_maps}`。各行沿用 Stage 1 具名 layout 行、受检 `Expression`、拷贝/张量/页规则；每个 event 有 scope/resource，每个 work 有 scope/resource/kind/start/finish/physical_work/repeat_count，每条关系有具名两端和 relation。结构字段中的参数位置允许受检形状表达式，身份字段禁止计算。状态引用始终是完整三元组。图中使用的资源、状态、通信声明取自 Interface。原始 `ActionId`、本地 EventId、实测时间及证据位置均外置。 |
| 调用与绑定 | `ChildSlot{name,required_interface_id,arguments,endpoints}`，arguments 为 `{parameter,expression}` 集合，endpoints 为 `{child_boundary,parent_event}` 集合。`ChildBinding{slot,frame_id,certificate}`。`ResourceBinding{slot,target}`；`PoolBinding{slot,target,page_size,geometry,generation,state_permissions}`；`GroupBinding{slot,target,members,topology,role,direction,operations}`。target 是库绑定域内具名角色，外部 runtime handle 在 invocation 解析。 |
| 对象与索引 | `ObjectTable{definitions,interfaces,frames,entries}`，每表为 `{id,body}` 的集合。`EntryIndexRow{abi_id,action_kind,branch_tag,entry_id,qualifications}`；每个资格为 `{capture_id,source_scope,receipt_id}`。同 entry 的来源取并集。`WorkerBinding{domain,worker_id,rank,role,initialization,entry_ids}`，domain 为适配器已验证的部署描述，initialization 引用独立的初始状态、容量和配置证据。`ImportReceipt{source_library_id,source_entry_id,target_worker_id,certificate,qualification}`。不在收据中写入本次待求的库 ID。 |
| 成员 | `Member{request_id,prefix_len,extend_len,page_layout}`，`page_layout{pool,generation,page_size,pages,tail_used,allocated,released}`，页表为原生顺序，新增/释放是具名页组。需要 grammar、retraction 或成员状态的 body 显式捕获已声明、已证明的对应事实。页编号绑定可按 invocation 解析；不能进入可复用结构身份。 |

现役 `StructuredValue` 是承载规范 wire 的拥有型值，不应传作未经验证的 IR。`require_fields` 只检查未知键，必填、类型、范围、唯一性、条件必需和跨对象引用还需分别验证。在输入边界完成大小、深度、节点数及递归引用预算验证。[Stage 1 codec](/home/prologue/src/engine/core/contracts/json.hpp:27) · [图状态槽](/home/prologue/src/engine/core/graph/state.hpp:23) · [具名布局生产](/home/prologue/src/engine/core/graph/graph.cpp:246)

**摘要裁决。** `Definition → template`，`Interface → interface`，`Frame → template-frame`，共享声明 `→ shared`。精确公式为 `lower_hex(SHA256("prologue."+domain+".v2:"+canonical_utf8(body)))`，无额外 NUL。建议 Entry 和 Library 使用既有 `manifest` 域，预映像分别为 `{"kind":"template_entry","body":Entry}` 与 `{"kind":"template_library","body":Library}`。这两个内部对象身份与 Stage 6 的 StructureManifest、ReleaseBundle 分开，不提前占用 `release`。`LayoutId` 继续使用 `layout`。无需增加 DigestDomain 枚举或修改黄金向量。Entry 的证明和来源在索引中，增加来源只改变库身份。[C++ 域和前缀](/home/prologue/src/engine/core/contracts/json.cpp:317) · [Python 域](/home/prologue/src/python/prologue/common/io.py:21) · [LayoutId 调用](/home/prologue/src/engine/tools/commands.cpp:237)

不同域的固定前缀、同 manifest 域的不同 `kind` 给出**预映像不相等**的证明。SHA-256 输出有限，无法证明绝对无碰撞。同一 `(类型,id)` 遇到不同规范正文返回 `conflict`；即使索引命中也要验正文。以注入恒定摘要的测试覆盖此分支，生产固定使用 Stage 1 SHA-256。

**错误与结果。** 保留 `invalid_json / limit / invalid_value / invalid_reference / overflow / conflict / io / internal`；在 C++ `ErrorCode`、`error_name` 和 Python 诊断转换同时增加 `unsupported_schema / digest_mismatch / unsupported_abi / ambiguous_template / unauthorized_rebinding / unproven_template`。现有图环从 Stage 1 原样传播 `invalid_value` 和 pointer；错误类型正确时不重新包装为 `internal`。`Result<T> = std::expected<T,Diagnostic>`。`select` 有三种业务结果：选中、带拒绝原因的 `StructuralGap`、诊断错误。资格/证明未知单独报告，算术溢出、坏摘要、权限违规不得转成普通未覆盖。[现有诊断定义](/home/prologue/src/engine/core/contracts/diagnostic.hpp)

### 3.2 `InterfaceId`、四向闭包和组合证明

设验证过的模板展开图为 \(G=(V,E)\)。\(E\) 含工作开始到结束、显式依赖、Stage 1 已证明的资源顺序，以及映射到父端点的子接口闭包。每个可见端点 \(b\) 有稳定名称，绑定实际事件 \(e(b)\)。先合并同一事件的别名，记录端口到具名等价类的映射；不同事件即使有相同角色也分别保留。取

\[
R_G=\{(p,q)\mid e(p)\overset{+}{\longrightarrow} e(q),\quad p,q\in B\}.
\]

`+` 表示至少一条有向边。端口方向是标签，遍历起点和终点都取整个 \(B\)。用验证后的稠密邻接表和**唯一的可见事件**调用已有 `visible_reachability(successors, visible)`，再投回全部具名端点，排序去重。该函数会拒绝重复 visible event、悬空目标和环，故不可把两个同事件名直接作为两个索引传入。现役 `interface.cpp` 对找不到的子边界有条件跳过；对于 v2 声明为可接入的边界必须完整映射。独立重算的九字段 Interface 正文和 ID 必须与声明一致。[遍历与环检查](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [现役子接口组合](/home/prologue/src/engine/core/templates/interface.cpp:36)

组合以具名等价类做端点粘合，保留父边，对每个子调用加入映射后的 \(R_G\)。假设子图内部已无环、子图私有顶点互不相交、所有跨图连接均经过已声明边界：

1. 展开图中跨边界的环可将每段子图内部路径收缩为一条 \(R_G\) 边；端点等价按粘合处理，得到非空有向闭行走。
2. 摘要图中每条子边均拥有真实子路径。把有向环上的子边展开，得到展开图的有向闭行走，因而存在环。
3. 故组合后的 Kahn 检查是充要判据。粘合后真实路径形成的自环也必须拒绝。若叶有未声明侧出口，上述前提失效，须先拒绝该叶。

A 的闭包为 `{i→a,i→b,a→b}`，B 为 `{i→a,i→b}`。两者的端口声明相同，规范正文不同。父增加 `b→a`，在这个父图中成环当且仅当叶中有 `a→b`，所以拒 A、纳 B。本轮用独立关系传递闭包实际复核了这两个结果。另测 `in→in`、`out→in`、纯内部环、共事件双名、拓扑重编号、两个子调用串联后才成环。单次闭包上界约为 \(O(|B|(|V|+|E|)+|B|^2)\)，输出本身可能为平方大小。

参数化图需要额外条件：对同一 `InterfaceId` 声称覆盖的全部 Guard 输入，可见因果与允许效果必须恒定。若 `K=0` 会消去唯一一条边界路径，依据真实语义拆 `empty/nonempty` 接口，或由 map 外真实控制边维持相同接口；不得把 \(K>0\) 样本的路径作为全域保证。

### 3.3 `map_members`

```text
MapMembers = {input, member_slot, index_slot, body, results, reductions}
body       = {captures, graph, yields, adjacent}
capture    = {local, source, permission}
yield      = {name, type, value}
adjacent   = {previous_exit, next_enter}
result     = {name, yield}
reduction  = {name, op, yield}
op         = count | sum | min | max | all | any
```

`input` 解析为有长度界的有序 `Member` 向量。验证唯一 request、同池代际、正 page_size、引用合法、尾页与前缀/新增几何一致；不同请求合法共享前缀须有只读别名证据。`member_slot/index_slot` 是局部绑定，与外层捕获、输出名称不能冲突。`body` 的类型环境只含两局部名及显式 captures。子调用引用 DAG 无环。采用预检的乘加计算嵌套展开的事件数、边数、结果长度与字节，超额报 `limit`，算术越界报 `overflow`，之后才分配。

第 \(j\) 个实例使用私有 `(map_slot,j,local_slot)`，状态键保留真实请求归属；各结果按 \(j\) gather。`adjacent` 只加入原生顺序证明的相邻边。多个成员写同一状态必须有合法归约或原生顺序证据。每个成员的 prefix slice、输入/输出页、拷贝范围都保留；总 token 数相同不代表页布局相同。

| K | 输出、归约和效果 |
|---|---|
| 0 | 所有结果序列 `[]`；`count=0,sum=0,all=true,any=false`；`min/max` 返回具型 `optional` 的空值，wire `null`。消费空值必须显式判断。map 本身不发出设备、拷贝或状态动作。 |
| 1 | 原成员一次，结果位置 0。`min/max` 为该值；不生成相邻边。 |
| N | 按原生下标逐次归约。`count`、`sum` 为 checked i64。指定左折叠，任何中间溢出拒绝；`[INT64_MAX,1,-1]` 报错。不得用并行重排改变可接受域。 |

真实过拟合写点在 `S/shared/resources.py:359,436–438`。删除向三种 prebuilt owner 注入 `["eq","members",observed_K]` 的逻辑。`prepare` 的每成员页表读取及片段写入位于上游 `decode_schedule_batch_mixin.py:45–56`，批级输出分配在第 41 行；`process_prebuilt:110` 中每成员有 cache、grammar 和 retraction 分支，批后另有 tensor 和 relay 工作；`process_batch_result_prebuilt:82` 有可选 free group、逐请求完成处理和批级发布。由版本化回调分别发出批前、成员、批后事实。仅对有证据的循环构造 `map_members`。即便 map 为空，原生代码若有真实批级操作也应归在 map 外。[逐 K 守卫](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:436) · [原生 prepare](/home/prologue/third_party/sglang/python/sglang/srt/disaggregation/decode_schedule_batch_mixin.py:25) · [原生 result](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_components/batch_result_processor.py:82)

### 3.4 Guard、精确相交与语义判决

第一层索引固定为 `(AbiId,ActionKind,BranchTag)`。`BranchTag` 是 profile 可证明的有限分支值。已知 `InterfaceId` 是后续过滤条件；不知道接口摘要的原生调用仍可入桶。Guard 只读具型参数、固定配置、已证明状态和预计算归约。

```text
G ::= true | false | enum_in(x,S) | between(x,l,u)
    | eq(L,L) | le(L,L) | lt(L,L) | not(G) | and([G]) | or([G])
L ::= affine(c,[(a1,x1),...,(an,xn)])
```

系数、常量、变量均为有界 i64；enum 是有限集合；同一线性式的变量唯一并按名排列。单点明确规定 checked `ai*xi`，再从 `c` 按声明规范顺序 checked-add。先验证操作数与原子算术，再计算布尔树，避免短路隐藏坏算术。把 `min/max=None` 用于数值比较前须有已定义事实或在具型分支中解包。`members*page_size`、变量相乘、运行期回调和递归不属于 Guard。现役 `resources.py:241` 起的对齐页长等运算须先由具型原生几何求得，例如 `aligned_tokens`，再进入 Guard。证明器同步校验该值和成员的关系。

**不引入外部求解器也有完整算法。**

1. 将声明界、枚举类别、来源能力、绑定可行性和可证输入关系并入公共域 \(D\)。同名变量只允许单一类型。每个受检乘积、部分和在数学整数中引入范围条件。先验证 Guard 在其声明适用输入上定义良好；发布时若发现可达溢出，返回输入见证和 `overflow`。运行期重复检查。不能静默把溢出当作“不匹配”。
2. `Overlap = SAT(D ∧ G₁ ∧ G₂)`。参考判定器对有限枚举和每个整数闭区间做确定性分支搜索。盒上用精确上下界和布尔三值逻辑，仅在**证明不可能**时剪枝；任选未定维对半划分，直到单点，单点使用与运行期相同的判定器。可用整系数 gcd、单位约束加速，所有剪枝需要可单测的必要条件。线性松弛或各轴投影相交只可用于剪枝。中间界可用保守饱和“未知”，不能让原生整数绕回后错误剪枝。
3. 整数单点 SAT 给出共同见证。完整搜索为空才给 UNSAT。最坏检查次数为 \(O(|G|\prod_j|D_j|)\)，随维数和二进制编码界可指数增长。有限 0/1 变量和布尔组合已经可以编码 SAT。例 `2x+2y=1` 即使实数松弛有解也没有整数见证；两个候选各自可满足，也可能没有共同的可实现成员归约。对无法从标量精确反推成员的情况，必须构造合法成员/绑定见证，或保留未证实。
4. **相交不等于歧义。** 对共同可调用的具体输入 \(x\)，分别用已验证 frame 和 certificate 展开。比较 `Sem(e,x)`：保留端口/别名、资源角色、实际操作及几何、工作和依赖、状态读写、通信成员、结果顺序及父子绑定；剥离来源、本地编号及不可观察的私有名。用带标签图同构作精确后备判据：在相同标签/度/边界映射的类中枚举候选双射，逐边逐属性核验。固定具名槽不参与置换。最坏私有对称类有阶乘复杂度。只比较 InterfaceId 或 definition/frame 摘要都不能判定不同正文语义不相容。
5. 入库查找反例 \(\exists x\in D_{\rm joint}:\mathrm{Sem}(e_1,x)\ne\mathrm{Sem}(e_2,x)\)。相同规范程序和相同有效绑定可直接给全域等价证明；其余按有界输入、成员和授权上下文判断。请求 ID 等不参与算术的符号按相等/别名模式取有限代表。遇到合法差异见证返回 `ambiguous_template`；证明无反例才记录全重叠域等价。预算耗尽返回 `unproven_template`，记录未决配对、变量和待见证域。未证实候选可以保存为独立证据，不能发布为无条件覆盖。禁止用抽样结果宣告等价或拒绝为歧义。
6. 运行期按相同 Guard→实际父接口组合→权限过滤。多个合格候选在该点用已有证明或具体展开复验。等价时取 `(definition_id,frame_id,entry_id)` 字节字典序最小者，所有来源仍保留；具体差异报歧义，预算不足显式返回未证实。静态与单点结果须满足“静态全域等价 ⇒ 任一共同输入单点等价”。候选只在互斥的父调用中可用时，不构成共同见证。

### 3.5 `RebindingCertificate` 与原子性

证书为封闭对象 `{source_interface_id,target_interface_id,resource_map,pool_map,comm_group_map,state_permissions}`。前三个 map 各为 `{source,target}` 的具型行集；状态行为 `{source:StateKey,target:StateKey,grants:[read|write]}`。源和目标声明正文按 ID 从可信根解析、重算，不能由证书自行填写目标权限。资源核对 kind、role、serial、方向与别名许可；池核对页单位、几何、作用域和有效代际；组核对实际成员、有序角色、拓扑、方向和许可操作。跨组映射需要由目标 binding 证明相应的角色双射。

对每个使用点 \(s\)，设 \(N_s\) 为从正文包括所有子调用重算的所需权限，\(S_s\) 为来源可委托权限，\(T_{f(s)}\) 为目标所有者权限，\(C_s\) 为证书授权。逐位要求

\[
N_s\subseteq C_s\subseteq S_s\cap T_{f(s)}.
\]

映射覆盖所有外部需要，同一 source 不得出现矛盾 target；两个 source 合并至一个 target 要有显式、同型、可写冲突安全的 alias 许可。`A→B→C` 组合的授权是沿路径逐段授权的交集，再对 C 重验，不能恢复 B 已削掉的写权。父层的替换还须保留所需因果，并在合成后验环。

`Result<Library> import_closed(const Library& base, …)` 在临时对象中验证 digest、完整引用、无环、接口、资格、证书及桶冲突，再冻结新根。缺失声明用 `invalid_reference`，已存在而越权用 `unauthorized_rebinding`。明确指定的导入失败不能被跳过成为“导入了零个”。同一来源、证书、recipient 的重试幂等。Python 只调这一条生产入口；落盘在同卷 candidate 中，失败断言 current、原库正文、原收据和现有读者均保持原值。现役 `TemplateLeafImports::add` 的 `nullopt` 和按资源相似性挑 lane 的逻辑都需替换。[闭合导入](/home/prologue/src/engine/core/templates/local.cpp:56) · [现役 lane 匹配](/home/prologue/src/engine/adapters/sglang/templates.cpp:76) · [发布锁及事务](/home/prologue/src/python/prologue/host/libraries/store.py:48)

## 四、包 B：唯一的 SGLang v2 声明

### 4.1 文件格式与词表

`NEW src/shared/sglang_contract.json`。下表为封闭 schema。所有数组必填，按主键规范排序；加载时拒绝未知键、重复键、缺字段、错误整数类型、重复 token、错误方向、悬空引用和不适用的 rule/port 组合。`framework_protocol_version` 在本方案定为整数 `2`，表示蓝图 §5.1 词表版本。基线 `ControlPeer` 仍按换行读写 `{kind,...}`，不能因装入此文件便宣称 Stage 3 的 v2 framing 已启用。[共享声明契约](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:721) · [当前控制传输](/home/prologue/src/python/prologue/common/control_peer.py:11)

| 字段 | 类型、键及约束 |
|---|---|
| `schema_version,framework,framework_protocol_version` | 常量 `2,"sglang",2`。框架 revision 是另一项 ABI 身份。 |
| `action_kinds` | `{id,role}[]`，id 唯一；role 标示 scheduler/model/resource/transport/worker 的实现责任。必含 `run_batch,launch,output_prepare,output_skip,segment,query,host_read,metadata_collective,signal_record,signal_wait,stream_wait,kv_reservation,gather,embedding,prebuilt_prepare,prebuilt_commit,prebuilt_result`。 |
| `control_ports` | `{id,direction,use,payload}[]`。以 `(id,direction)` 为键，`direction=input/output`，`use` 使用 Stage 1 的 `control/data/metadata/signal`，payload 标明 unit、tensor、metadata、state 或 signal。`call.enter` 入，`call.return`、`caller.return` 出，`device.enter` 入、`device.complete` 出。具名数据、元数据和状态端口按接口声明方向解析，状态通过 payload 及完整状态键表示。 |
| `signals` | `{id,port_id,gate}[]`；gate 取 `input/completed/pd_ready`。按 `(id,port_id,gate)` 唯一并验证相应发布/消费方向。`completion` 支持输入依赖及完成查询，`transfer.complete` 关联传输完成，`reservation.ready` 关联 PD 就绪。signal identity 在调用时绑定，不能把静态 token 当一次运行中的 event。 |
| `resource_calls` | `{op,operation,resource_kind}[]`，键 `(op,operation,resource_kind)`。单一操作填 `"unit"`。登记 `declare_resources/free_slots/capacity/state_slots/prefix/slots/allocate/bind_prefix/release_request/release_pages`。`capacity` 的资源为 `slots/pages/evictable_tokens/protected_tokens`；`state_slots` 的操作为 `declare/available/allocate/bind/release`；`prefix` 为 `match/insert/lock/evict`。声明资源时另验 `page_reuse=prepend/deferred_sorted`。 |
| `collective_payload_consistency` | `{operation,rule,ports}[]`，operation 唯一。rule 唯一枚举 `uniform/split/expert/p2p`。ports 是 `{id,direction}` 的有序规范集合，引用声明的 operand 端口。按实际操作声明必要输入、输出及 metadata；缺少必要 operand 必须拒绝。 |
| `ipc` | `{management_opcodes,worker_opcodes}`。management 是四个唯一字符串 `hello,run_job,cancel_job,shutdown`。worker 是 `{op,role,body_tag}[]`，键 `(role,op)`；role 区分 `engine_to_broker/broker_to_engine/rank_call`。body_tag 对应同角色的闭合 payload 解码类型。拒绝 token 已知但角色错用。 |

**Worker 清单。** 命令为 `hello,advance,await_progress,reset,teardown`；反向 ack 在 hello/reset/teardown 绑定独立 body_tag。rank 调用为 `ready,idle,input,clock,wake,describe,action,action_values,read_result,completed,observed_completion,completion_notice,protocol,stopped,resource,transport.post,transport.wait,collective`。`ready/waiting/quiescent` 作为 reply.progress 时属于 envelope 枚举；`unit` 对应有类型的 null 结果。Stage 2 做词表和 shape 资格对拍，Stage 3 才切 job、turn、reset、cancel、配额。现役 `native.cpp:131` 和 `cpu_messages.cpp:254` 的 `cpu_post/cpu_wait` 在原协议消费边界映射，不能注册为新声明中 `transfer` 的别名。[Worker 协议](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:743) · [现役控制分派](/home/prologue/src/engine/core/serving/controller/native.cpp:346)

**动作盘点按入口做。** 除必备动作，从 `NativeTemplates::describe` 实际生成 Entry 的 scope 和 Python 实际提交的动作取并集，逐项关联 profile 的具名 producer。至少包括 selection、preparation、allocation、`allocation_prefix/member`、`batch_transform/sync/sync_exchange`、publication/result、PD 的 `decode_receive/kv_commit/kv_prepare/kv_enqueue/preallocate/reservation_indices/prebuilt_admit`、已启用的 transfer send/receive 及 wait、cache match/insert、以及 `eviction/cache.finished/cache.unfinished/pages.free/pages.flush/pages.sort/slots.free`。后七个是**框架结构动作**，与 `resource` RPC 的 op/operation 分开登记；两者通过声明关系校验。动态产生的 `"cpu_"+operation`、PD `partial(self.queue,…)` 和 model 子动作也要以实际注册表展开测试，不能仅扫描 `call("字面量")`。内部 scope 只有确实能作为独立入口时才进 action 表。`role` 或词表中出现的字符串不能自动开通相应 capability。[框架入口提取](/home/prologue/src/engine/adapters/sglang/templates.cpp:255) · [原资源动作表](/home/prologue/src/engine/adapters/sglang/templates.cpp:337) · [动态 metadata 动作](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/metadata_calls.py:149)

| rule | operation 唯一拼写 | 独立判据 |
|---|---|---|
| `uniform` | `all_reduce,quant_all_reduce,broadcast,all_gather,all_gather_into_tensor,reduce_scatter,reduce_scatter_tensor,reduce` | 同一组、序号、所需 ranks、相应方向的 dtype/元素数一致。gather/scatter 按 group size 校验跨方向关系；broadcast/reduce 尊重 root。不能要求每一 rank 自身的输入和输出形状总相等。 |
| `split` | `all_to_all,all_to_all_single,all_to_all_v` | 检查每个 rank 的 splits、总量、dtype、方向，逐对有 `send[i,j]=recv[j,i]`。 |
| `expert` | `dispatch,combine` | 核对真实路由、expert/peer rows、hidden-state 端口与反向对应。拒绝用单一 scalar count 替代分布。 |
| `p2p` | `transfer` | 恰有匹配的对向端点、group、peer、序号、tag、dtype、shape 和 bytes。`p2p` 是规则名，不能充当 operation。 |

基线 C++ `templates.cpp:27–32` 的 uniform 有七项，还特判 expert 与 `all_to_all_single`。Python `ascend/host/services.py:108–109` 把 `transfer` 放进 uniform，`194–201` 又按方向选取 HCCL operand。实施时保留后者真实 SDK 方向和 dtype 解释，将一致性分类统一改成查表。其余消费点包括 `ascend/host/collectives.py:71`、`S/observation/communications.py:83,149`、`staging.py:259`、`tensor_transfers.py:76`、`A/sglang/workers.cpp:105,135`、`core/serving/execution/communication.cpp:55`、`verification/core/device_communication.py:303`。物理 hook 注册与平台能力是表的**子集**。新增 `reduce` 拼写不能凭空产生 HCCL 或 SGLang 的支持证明。[C++ 基线](/home/prologue/src/engine/adapters/sglang/templates.cpp:24) · [Python 基线](/home/prologue/src/python/prologue/integrations/platforms/ascend/host/services.py:108)

### 4.2 字节、打包与校验

| 路径与锚点 | 操作 | 唯一的资源路径 |
|---|---|---|
| `src/shared/sglang_contract.json`；`src/engine/CMakeLists.txt:6,89,93` | NEW / MIGRATE | `file(READ … HEX)`，在 binary dir 生成私有 `constexpr unsigned char[]`。从准确长度创建 view，不以 NUL 结尾判断长度。声明文件及生成模板都入 `CMAKE_CONFIGURE_DEPENDS` 和 build-id 输入。CMake 原生生成无需 Python、网络或目标架构可执行程序。 |
| `A/sglang/templates.cpp:24`、`A/registry.cpp`；拟增 `A/sglang/contract.{hpp,cpp}` | REWRITE / NEW | 一个有外部调用者的 `.cpp` 拥有字节、raw SHA、`JsonDocument::parse` 和一次性不可变 typed table。显式调用 accessor 确保静态归档会抽取该 TU。生成头不进入 public include。 |
| 根 `pyproject.toml:20,23,38`；拟增 `P/_resources/`、`P/common/sglang_contract.py` | MIGRATE / NEW | 建普通私有资源包，含 `__init__.py` 和指向 `../../../shared/sglang_contract.json` 的仓内相对符号链接。setuptools `package-data` 只列该 JSON。源码与 editable 读同一 inode，wheel 中为真实字节。加载统一用 `importlib.resources.files("prologue._resources").joinpath("sglang_contract.json").read_bytes()`，复用 `decode_json`、`content_id(SHARED,…)`。禁止按 cwd 或机器上的其他安装回退。 |
| `docker/images/sglang/Dockerfile:41,42,64`、`docker/images/sglang/pyproject.toml:14,17` | MIGRATE | 将资源包 marker 和 **`src/shared/sglang_contract.json` 实体** COPY 入 `python/prologue/_resources/`，在 collector 的 setuptools 配置中同样列 `package-data`。删除 collector 源目录后从镜像安装包读回。 |
| `docker/images/control/Dockerfile:7,9,18,22` | MIGRATE | 该镜像先卸载 collector，运行时使用 `/opt/prologue/control` 的 `PYTHONPATH`。直接把 marker 和同一真源 COPY 到该目录的 `prologue/_resources/`，验证实际 control 解释器读回。不能依赖父镜像已卸载的 distribution。 |

对 C++ blob、源码、editable、wheel、由 sdist 重建的 wheel、两个运行镜像分别取 `(字节长度,raw_sha256,shared_content_id)`。专项验收逐字节比较内容，再各自独立解析并比 shared 摘要。仅改末尾换行应使 raw SHA 改变、shared id 不变；修改合法词表内容应使二者都改变。把 wheel 安装到干净 venv，并在仓库之外运行，以捕获 editable 遮蔽、sdist 悬空链接和镜像路径漂移。拒绝缺失资源或库内声明摘要不符。`--version-json` 可加两项只读指纹，等价字节读取放入测试驱动，生产 ELF 在空工作目录中也要成功。

## 五、包 C：固定 ABI、原生槽位和分配器事实

### 5.1 回调如何落到原生代码

`S/abi/profiles/rev_4e155ecc.py:6` 已有完整 SHA。`S/abi/registry.py:22` 目前可按能力、别名和短 SHA 选 profile，`S/abi/hooks.py:39,60` 最终交原生 HookRegistry。**profile 查找和安装资格分开**：查找可解析既有配置，启用受管 capability 前必须验证完整 revision、平台符号覆盖、PyTorch ABI、目标模块、owner、参数名/顺序/默认值、回调协议版本及制品指纹。缺一项返回 `unsupported_abi`，在首个业务回调前终止。CPU 验证只读 profile 数据和包的资源，真正的 worker 才解析 torch、SGLang 与平台类。

函数级进入/返回使用已有版本化 `HookRegistry.register/apply_hooks`。不能从函数参数取得的循环内部事实用**构建期、固定 SHA 的最小上下文补丁**：在镜像的 `/opt/prologue/sglang` 副本上验证原始文件 SHA、应用无模糊匹配的补丁、校验产物 SHA 后安装；仓库子模块保持固定提交。无 callback 时直走原生代码。运行时只校验已装制品和正式接口，禁止 `getsourcelines`、运行期 AST、替换 code object、`exec`、trace、frame locals。对预加载别名按 profile 显式注册原始定义及真实 import alias，清退 `hooks.py:98` 的全进程 `sys.modules` 扫描，保留 scoped hook 的异常恢复及 descriptor 语义。[现役 profile](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/profiles/rev_4e155ecc.py:6) · [原生 HookRegistry](/home/prologue/third_party/sglang/python/sglang/srt/plugins/hook_registry.py:84) · [安装到副本的位置](/home/prologue/docker/images/sglang/Dockerfile:12)

下列为本包涉及的原生边界，路径相对 `third_party/sglang/python/sglang/srt/`。方法括号省略 `self`，指向**定义者**，含继承方法。每个新内部切点都要有版本表项。

| 模块、类/函数与行号 | 回调及必须保存的语义 |
|---|---|
| `managers/scheduler_pp_mixin.py`，`SchedulerPPMixin.event_loop_pp():68`、`event_loop_pp_disagg_prefill():171`、`event_loop_pp_disagg_decode():349`、`init_pp_loop_state():540` | 在 95/223/368 的每个真实槽开始回调，在 113/255/405 当前 batch 赋值后提交槽事实，在槽内收尾之后结束。已有 `_pp_launch_batch(mb_id,pp_proxy_tensors,mb_metadata,last_rank_comm_queue):1236` 只覆盖有 batch 的槽。 |
| `managers/scheduler_components/request_receiver.py`，`SchedulerRequestReceiver.recv_requests():73`、`_pull_raw_reqs():98` | 保留接收、广播和 poll 职责。`NativeRequestReceiver.recv_requests()` 从 scheduler 当前显式 slot 读 `slot==0`，不查调用栈。 |
| `mem_cache/common.py`，`alloc_for_extend(batch):454`、`alloc_for_decode(batch,token_per_req):586`、`evict_from_tree_cache(tree_cache,num_tokens):298` | 把 488 的 `last_loc` 每项提取为受版本控制的原生 expression 边界，显式交 `(batch,index,prefix)`，在原操作周围 enter/exit。空 prefix 构造与非空 slice 必须由原生分支执行一次。 |
| `mem_cache/allocator/paged.py`，`alloc_extend_naive(prefix_lens,seq_lens,last_loc,free_pages,out_indices,page_size,device):45` | 在 67 每成员迭代、75/86/99 的 `num1/num2/num3` **实际进入**处分发 member start、existing/full/last part、member end。原始 tensor 操作只执行一次，异常通过 `finally` 结束活动 scope。 |
| 同文件 `PagedTokenToKVPoolAllocator.alloc(need_size):149`、`alloc_extend(prefix_lens,prefix_lens_cpu,seq_lens,seq_lens_cpu,last_loc,extend_num_tokens,num_new_pages=None):172`、`alloc_decode(seq_lens,seq_lens_cpu,last_loc):222`、`free(free_index):261` | 暴露真实输入、返回、容量失败及页动作。`mem_cache/allocator/base.py:57,69,73` 的 `available_size/free_group_begin/free_group_end` 与随后 `merge_and_sort_free()` 保持原顺序。 |
| `hardware_backend/npu/allocator_npu.py`，`NPUPagedTokenToKVPoolAllocator.alloc_extend:28`、`alloc_decode:100`、`free(free_index):139` | extend、decode 参数对应上述页分配接口；真实 extend `<200` 分支在 57，naive 调用在 84；decode 的零新增页路径在 126；free 的 `.cpu()/to(device)` 在 145–146。平台具体符号由 `P/integrations/platforms/ascend/abi/__init__.py:7` 提供。 |
| `mem_cache/radix_cache.py`，`RadixCache.match_prefix(params):360`、`insert(params):420`、`cache_finished_req(req,is_insert=True):442`、`cache_unfinished_req(req,chunked=False):493`、`evict(params):568` | 记录 hit/miss、真实插入/释放、`_split_node(key,child,split_len):679` 的两段长度、`inc_lock_ref(node):597`、`dec_lock_ref(node,params=None):612`、`evictable_size/protected_size:633,636`。disabled/chunk-only 按实际实例限定能力。 |
| `mem_cache/memory_pool.py`，`ReqToTokenPool.available_size/alloc(reqs)/free(req):261,264,291`；`disaggregation/decode.py` 的 `DecodeReqToTokenPool` 对应 147,150,174 | 验槽容量、已交付请求、实际绑定与释放。不得从聚合成员数猜 request slot。 |
| `managers/schedule_batch.py`，`ScheduleBatch.prepare_for_extend/idle/decode():2006,2544,2613`、`mix_with_running(running_batch):2388`、`filter_batch(chunked_req_to_exclude=None,keep_indices=None):2690`、`merge_batch(other):2767` | 保留原生选择及有序成员变化。`managers/scheduler.py:2599,2733,3034` 对应 `get_next_batch_to_run()`、`get_new_batch_prefill()`、`update_running_batch(batch)`；`scheduler_components/dp_attn.py:83,272` 的 `all_gather(device,group)`、`prepare_mlp_sync_batch(local_batch)` 继续给出真实参与事实。 |
| `disaggregation/decode_schedule_batch_mixin.py`，`ScheduleBatchDisaggregationDecodeMixin.prepare_for_prebuilt():25`、`process_prebuilt(server_args,future_map):110`；`managers/scheduler_components/batch_result_processor.py:82` | 逐成员复制、grammar/retraction、`process_batch_result_prebuilt(batch)` 的真实 release、批后输出与 relay 分别可观察。注册对外可访问的 `ScheduleBatch` 符号时，同时验证继承方法的定义者。 |
| `disaggregation/decode.py`，`DecodePreallocQueue._create_receiver_and_enqueue(req):530`、`pop_preallocated(rids_to_check=None):769`、`_pre_alloc(req,prefix_indices=None,prefix_len=None,total_prefix_len=None):1275`，`DecodeTransferQueue._commit_transfer_to_req(decode_req):1478`、`pop_transferred(rids_to_check=None):1623` | 现有 PD 分配、传输和提交保留具名边界。该文件 1839/1873/1940 的 `get_next_disagg_decode_batch_to_run/get_new_prebuilt_batch/process_decode_queue` 是 scheduler mixin 方法。 |
| `disaggregation/prefill.py`，`PrefillBootstrapQueue.create_sender(req,num_kv_heads):228`；`SchedulerDisaggregationPrefillMixin.get_next_disagg_prefill_batch_to_run:448`、`process_disagg_prefill_inflight_queue(rids_to_check=None):722`、`process_prefill_chunk():926`、`send_kv_chunk(req,last_chunk=False,end_idx=None):959` | 保留 prefill 资格和队列进展。PP prefill 的槽事实取自 loop 内 MLP sync **之后**的最终 batch，单独包住通用的 get-next 方法会漏报。 |

已核对的三个关键原始文件 SHA-256 分别为 `scheduler_pp_mixin.py` 的 `2e590966da93d01baa1e04d3338a48e5d2ae8c53c2223ae26b0ed24366a4a7fd`、`mem_cache/common.py` 的 `d615327ecfb27b6166a8cdbbe19ef5070d8652cd246767b0b2c7042aff446431`、`allocator/paged.py` 的 `84256c4a2a0e5f22ac79e4a3f534a72588fe74f52dcc49bf72471794d8f16ba0`。构建收据另记实际修改的每个文件及产物摘要，不能拿未打补丁时的 SHA 验证打过补丁的文件。

### 5.2 PP/PD 槽位状态机

每个 `(scheduler,epoch,rank)` 在初始化时锁定 \(L=P+D\)，其中 \(P=\text{pp_size}>0\)，\(D=\text{pp_async_batch_depth}\ge0\)。初始化 \(r=s=0\)。`begin(r,s,L)` 发生在每次 native `for mb_id in range(self.pp_loop_size)` 的首部，以原生 `mb_id` 校验 `s`。接收时可读这三个字段。此时 `has_batch` **尚未产生**，不能填 `false`。`selected` 在本槽最终 `cur_batch` 赋值后提交唯一 `{round:r,slot:s,pp_loop_size:L,has_batch}`；`None` 与一个确实存在而 `reqs=[]` 的 idle/sync batch 可区分。原生所选对象、forward mode 与实际发出的模型动作分别保留。

\[
s_{\rm next}=(s+1)\bmod L,\quad
r_{\rm next}=r+[s=L-1],\quad
s_{\rm nextFirstRank}=(s+P)\bmod L .
\]

| 路径 | 接收、选定、收尾锚点 | 必须保持的行为 |
|---|---|---|
| 标准 PP | `95,101,111,113,120,135,142,167` | 有深度时先处理在途输出，零深度在 launch 后处理；按 `next_mb_id` 退休以前的 batch。空槽仍可承担旧工作收尾。 |
| PD prefill | `223,235,249–256,260,275,296,308,316,338–346` | bootstrap、transfer、consensus、release 与各自的环形槽对齐；只有原生 idle 且 inflight queue 空才走该 idle 收尾。 |
| PD decode | `368,381,388–405,409,413,430,467,489,511,528–538` | retract/prealloc/transfer 有独立的槽数据；prebuilt 可能有 batch 而跳过普通 proxy 或结果处理。尾部多队列的 idle 判据保留。 |

`end` 在原生本槽所有提交完成后推进；异常标记当前槽 aborted，清理上下文，不能制造成功的 `selected/end`，也不能把已发出的通信当成已完成。`on_idle`、跨轮待发 handle 和 drain 仍由框架负责。新 epoch 清除 cursor，普通空轮只推进 round。非 PP 原生循环可显式提供其单次接收边界；不能让 `pp_size==1` 的快捷判断掩盖真正进入 PP loop 时的 \(L\)。

`control/requests.py:102` 在 **begin** 时使用当前 `slot==0`，保留 `idle_reported/is_fully_idle/pending_model_sends` 的组合。`shared/pipeline_calls.py:148` 的 current/slots/running_slots 是有用快照，不能反推轮次。`control/scheduler.py:259`、`observation/pipeline.py:59,128` 的 launch 接收已提交的 slot，`observation/probes/batch_timing.py:23,46` 的空 workload 仍能记录槽事实。按 `(epoch,rank,round,slot,action occurrence)` 对齐结构和计时；各 rank 的坐标必须遵守同一环形协议，是否有 batch 由本 rank 的真实阶段和 pipeline 延迟决定，不强行逐格等值。[三个原生循环](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:95) · [异步深度](/home/prologue/third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:541) · [原窥栈位置](/home/prologue/src/python/prologue/integrations/frameworks/sglang/control/requests.py:102)

### 5.3 Python 共享层与 C++ adapters 逐文件裁决

| 路径与锚点 | 操作 | 唯一职责 |
|---|---|---|
| `S/abi/contract.py:9,175`、`registry.py:22,38`、`hooks.py:29,60,98`、`profiles/rev_4e155ecc.py:6` | REWRITE | 符号、签名、平台覆盖、制品指纹和回调能力绑定到完整 revision；保留 `abi()/symbols()/resolve()` 的有效调用入口。 |
| `S/shared/batches.py:20,210,327,389` | REWRITE | 抽取本次有序成员、批几何和请求状态。逐处迁移依赖 `id/context_tokens/new_tokens/slot` 的模板输入；观测与成本外部既有 DTO 在其消费端显式投影。 |
| `S/shared/calls.py:18,32,90` | REWRITE | 一次调用携带当前 operand、显式 parent slot、异常退出；历史 replay 只由尚在线的 Stage 3 原有职责消费，不进入模板正文。 |
| `S/shared/configuration.py:16,148,248,286` | MIGRATE | 唯一解析版本、rank/role、PP 配置；将实际 async depth 穿透至 control 的 `ServerArgs` 和观察事实，核对初始化出的 `L`。 |
| `S/shared/disaggregated_calls.py:142,246,266,290,293,348` | REWRITE | 真实 PD/prebuilt 角色及当前成员传给 IR；保留 wrapper 的返回、嵌套原生调用和异常。 |
| `S/shared/expert_layout.py:11`、`kv_layout.py:13,56` | MIGRATE | 保留实际 expert 行映射和缓存几何；具名描述可持久化，设备地址仅限采集时绑定。 |
| `S/shared/metadata_calls.py:15,59,141`、`pipeline_calls.py:12,106,148` | REWRITE | 操作和端口按共享表解析；发送方向、group、ticket 和原生 slot 都显式绑定。 |
| `S/shared/selection.py:43,90,114,151,155,159,313` | REWRITE / DELETE | 整体删除 `AllocationPrefixes` 的 AST 编译、`AllocationIndices` 的源码定位和 trace、`AllocationIteration.observe` 的 frame/line 解释。使用上述两个 allocator 内部 callback；`BatchSelection` 的 prepare/filter/merge 等函数级 wrapper 继续工作。 |
| `S/shared/resources.py:92,180,189,286,355,438`、`S/control/resources.py:231,424` | REWRITE / MIGRATE | 删除 release 观测与控制两端的 `release_target_empty`；删除 prebuilt 的逐 K guard。保留实际释放量、源拷贝、页重用策略和原生 grouping。 |
| `S/control/flow.py:15`、`control/resources.py:12`、`control/requests.py:98`、`observation/serving.py:14`、`observation/layout.py:12`、`acquisition/bindings.py:15`、`acquisition/reference.py:7` | MIGRATE | 保持现役 `BatchSelection/AllocationABI/ResourceCalls/SourceLayout` 消费语义，传入新事实。`control/requests.py` 只替换 slot 来源，不改 broker 和虚拟时钟。 |
| `A/registry.hpp:20,27`、`registry.cpp:13` | REWRITE | 去除 nlohmann overload、旧 `serve` 函数指针。按具型框架声明选择结构编译/绑定能力。 |
| `A/sglang/templates.hpp:17`、`templates.cpp:24,108,212,297,307,337,379` | REWRITE | 依共享表描述 action/port，生成具型调用和可验证证书。`observed_work` 保持来源，link 调同一个闭合导入。 |
| `A/sglang/workers.hpp:14`、`workers.cpp:93,103,127` | REWRITE | 解析实际 worker/pool/group 绑定，返回经证书验证的调用值。禁止原位修改库中 Frame。 |
| `A/sglang/actions.hpp:21`、`actions.cpp:27,49,105,125` | REWRITE | 具型调用到原子图与 interval 来源。移走对旧 `ActionGraphs` 及 `ServingAction` 的继承/包含。 |
| `A/sglang/serving.hpp:23`、`serving.cpp:50` | REWRITE | 提供纯结构的 participant/资源/绑定计划。旧 session/controller/timeline 的具体装配放在使用它们的 `tools/serving.cpp` 或同目标私有 TU。适配层不能链接旧执行内核。 |

**`pages.free` 的判据。** 基类 `paged.py:261` 和 Ascend override 均按输入是否为空、是否分组、`need_sort` 分流。Ascend 在非空且非分组时做 `free_index.cpu()`、CPU unique、传回原设备、cat。目标列表为空仍走同一段原生代码。删除“目标容器空”这个选择维度；不新增 `"noop"/"staged"` action 或 branch。输入为空时原生确实提前返回，grouped 时确实暂存索引，group end 后才可能 flush，这些事实保留在实际操作、参数和所有权时序中。`page_reuse=prepend/deferred_sorted` 在 `service.cpp:28` 已有真实协议解释。`control/resources.py:231` 目前把返回的布尔值组装成 `(destination_empty,len(pages))`；切换为消费原资源调用、只交付所需的页数。核查 `service.cpp:159`、`kv_pool.cpp:144`、资源 trace 与 verification 的返回值消费者，移除仅为伪分支存在的读取，保留 `returned_pages`、容量和页归还次序。CPU 对照能证实分支和指令边界；新的物理设备差异要有独立物理证据才能登记。[Ascend 的真实 free](/home/prologue/third_party/sglang/python/sglang/srt/hardware_backend/npu/allocator_npu.py:139) · [现役双写](/home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py:180) · [资源服务](/home/prologue/src/engine/core/serving/resources/service.cpp:159)

## 六、构建目标、头审计与静态 ELF

现役 CMake 把模板编入 `prologue_core`，该目标 PUBLIC 链接 nlohmann；`prologue_sglang` 又 PUBLIC 链接整个 core。仅给模板新建目标、保留 `adapters/sglang/serving.cpp` 对旧执行头的引用，会让污染从另一端返回。目标应改成下图，箭头指向使用者。[现役目标](/home/prologue/src/engine/CMakeLists.txt:30) · [适配器现役装配](/home/prologue/src/engine/adapters/sglang/serving.cpp:18)

```text
yyjson → prologue_contracts → prologue_graph → prologue_templates → prologue_sglang
                                                     │                   │
                                                     ↓                   │
nlohmann_json → prologue_core（Stage 3–5 serving/performance/legacy）      │
                        │                                                │
                        └──────────────→ prologue ←───────────────────────┤
                                             prologue_local_graphs ←─────┘
```

- `prologue_templates` 为 STATIC，包含表 2.1 留下的模板 TU，PUBLIC `prologue_graph`。`prologue_sglang` 为 STATIC，PUBLIC `prologue_templates`，私有 generated include。若局部工具仍有私有旧 I/O，显式只在该工具的最终链接处接入。两个净室 archive 都要能由独立小程序只链接本层及下层完成调用。
- 旧 `core/legacy/` 实有 `json_io.{hpp,cpp}`、`serving_io.cpp`、`context_values.hpp`。后续阶段仍用的 `tools/main.cpp:1`、`tools/commands.cpp:24,26`、`tools/serving.{hpp,cpp}`、`tools/execution_trace.{hpp,cpp}` 的旧 I/O 隔离在消费侧；`tools/local_graphs.cpp:14,16` 的模板读写换新。不得把转换声明挪进净室头或借一个 `Json` 别名隐藏依赖。源文件、编译命令、CMake link interface 和传递 include 四项均验。
- 保留 `src/engine/CMakeLists.txt:82–86` 双 `-static -pthread`，原五项 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 全部保留，加 `-Werror` 到自研 TU、测试及头审计。保持原有 `.new → chmod 0555 → rename` 的可执行文件发布过程。
- 扩展 `tests/header_audit.cmake` 的现有逐头 `-fsyntax-only -H`。实际名单由 `contracts/*.hpp`、`graph/*.hpp`、`templates/*.hpp`、`adapters/**/*.hpp` 递归发现，含顶层 `adapters/registry.hpp`。基线模板四头 `entries/library/production/selection`，适配五头 `registry/sglang/{actions,serving,templates,workers}` 及新增 contract 头全部独立编译。每次从仅一个 `#include` 的新 TU 开始，拒绝 `<nlohmann/`、`core/legacy/`、警告和失败；聚合 PCH 只能另作补充。[逐头审计实现](/home/prologue/src/engine/tests/header_audit.cmake:11)
- 在既定无网 `prologue-modeling:ubuntu24.04` 工具链完成 Release 构建。对两个最终 AArch64 ELF 做 `readelf -h -l -d -V`，要求正确 Machine、无 `PT_INTERP`、无 `DT_NEEDED`、无动态版本要求。把同一摘要制品移到 openEuler 22.03，无源码树运行 `--version-json`、project、layouts、templates、link、instantiate 和 local actions/expand；现役纯 CPU serve/serve-batch smoke 继续通过。SGLang 资源嵌入和回调补丁本身仅用本地输入。现役 `install_sglang.sh` 包含外部 fetch，完整运行镜像资格需使用固定依赖已备妥的构建环境，不可把该脚本描述为现成的离线配方。

## 七、确定性测试和门控

### 7.1 `stage2_template_closure`

| 标本 | 独立预言机 | 必查结果 |
|---|---|---|
| 四向端口与组合 | 测试侧布尔矩阵传递闭包；另直接展开父子图验环 | `i→a→b`、`i→a,i→b` 正文和 ID 不同；父 `b→a` 拒 A 纳 B。覆盖 `in→in/out→in`、端点别名、重编号、丢子边界、孤立内部环。 |
| 同名状态槽 | 两个 scope 各声明同名 p，以完整三元组独立查表 | 拿 prefill 声明读 decode.p 得 `invalid_reference`；正确声明且有读取权限通过。 |
| `map_members` | 普通 Python for 循环和独立页表切片 | K=0/1/2/4、异长、有尾页、同总量不同成员、成员乱序、不同 generation。计数/顺序/拷贝/状态逐项相等；空 min/max 为 null，空 map 零副作用，批外真实效果仍在。 |
| 算术与循环 | Python 任意精度计算每一乘积、部分和及分配尺寸 | `INT64_MAX+1`、抵消前的溢出、负长度、超额展开、隐式重复写均拒绝。已证顺序的共享写通过。 |
| Guard | 在 `[-3,3]` × 小枚举上穷举所有合法环境 | 分离区间、交于单点、共享变量矛盾、奇偶不可满足、布尔否定、枚举交、不可实现归约、坏类型与溢出。测试侧与生产求解结果一致。 |
| 语义判决 | 手构候选的具名 incidence/operand 对照；交换候选插入顺序 | 重叠等价按最小摘要且保留双来源；同接口但不同拷贝/写权限/内部工作有共同差异见证；不同接口仅在不同父约束下可用时无误判。预算不足只得未证实。 |
| 闭合导入 | 从目标声明独立生成所需权限位集，拍下原库字节 | 可读→可读通过，写→只读、跨代池、别名合并越权、错 group、悬空子引用、`A→B→C` 洗权均拒绝。原库字节、指针、收据相等。 |
| 真正的生产入口 | 用最小合格的录制夹具驱动 `LocalLibraryIncrement.apply`、真实本机 CLI 和 `LibraryStore.publish` | 原 query 被新库覆盖；叶先于 worker、重复发布、竞争 expected base、第二个叶越权、结构成功而成本失败、发布前异常均验。失败后旧 release 仍可实例化。 |
| 公开面和格式 | 实际启动两个 ELF；独立解析输出图 | `instantiate`、`query-template`、`link-templates`、local actions/expand 同源；旧三命令非零退出。即使旧 `alternatives` 藏在未引用对象里也拒绝。 |

### 7.2 `stage2_sglang_contract` 和纯 CPU Python 门

| 标本 | 独立预言机 | 必查结果 |
|---|---|---|
| 同源资源 | 对源文件直接 `read_bytes` 和原始 SHA，以独立的前缀+canonical 黄金值核对 | runner、C++ blob、Python 包结果一致。镜像和 wheel 的实际安装读回作为制品专项门，快测读取对应制品收据并验证 build id。 |
| 词表和 wire | 手写固定的 14 个 collective operation 及 4 条管理码；构造合法和单字段变异 payload | 8 uniform、3 split、2 expert、1 transfer。拒绝 `p2p` 当 operation、`transfer` 当 uniform、错 direction、缺 rank、拆分矩阵不闭合、dtype 冲突、重复 ID、未知字段。 |
| ABI 指纹 | 未导入 torch 的独立子进程；本地 SHA 与带默认值的签名清单 | 完整固定 profile 通过；同短 SHA、不同文件、不同参数顺序、缺回调、错误 platform override、只改 patch 后字节均报 `unsupported_abi`，零半安装。 |
| 运行期黑魔法 | 在**测试工具**中对生产 Python 做 AST 名称解析，另扫 import alias、`getattr` 字面量与正则 | 禁生产路径中的 runtime AST/source rewrite、`exec/compile` 动态代码、`settrace/gettrace/_getframe/currentframe/f_locals`。合法独立静态审计不借此进入 worker。检查 host/profile/纯 schema import 后 `sys.modules` 不含 torch 或设备 SDK；依赖图无新增环。 |
| 原生槽位 | 从固定源码实际打过补丁的三种 loop 在 CPU 驱动有限轮；以独立 trace sink 记录真实 loop 序号、mb_id、最终 batch、在途提交次序 | 取 `P=2,D=1,L=3`，连续标本 `∅,B,∅ / ∅,∅,∅ / ∅,∅,∅ / C,∅,D`，再用 `D=0`。逐路径逐 rank 检查 12 个坐标、首槽接收、match 到旧 batch 的退休、prebuilt、sync idle batch、尾部 pending send、异常结束。不得只测试自写 cursor 与自写 cursor 相等。 |
| 成员及页 | 无设备的具型 tensor/操作记录器驱动实际已插入回调的原生控制分支；独立预期次序与片段 | 空/非空 prefix、naive 三个 part、Ascend 阈值 199/200、decode tail/new page、grammar 正常/已接受/异常、retraction。K=0/1/N 的 request、prefix、extend、页表逐项比。 |
| `pages.free` | 固定相同非空源，对照空/非空目标；再独立改变源、grouping 和 reuse | 两种目标没有伪分支；非分组 Ascend 源码定义的 CPU/回设备边界仍有记录；分组至 flush 才释放；两种 `page_reuse` 次序正确。禁止从 CPU 标本推断设备耗时。 |
| 成本隔离 | 冻结 raw SHA、现役读路径和 `work-identities` 黄金输入 | 两种解码器和三个生产调用通过；成本文件差异为零，旧的 positional work 输出仍可由现役 fitting/readback 解析。 |

CPU 原生 loop 测试可在构建目录安装**固定源码方法及静态回调**，用小型队列、空通信句柄和测试期 profiler context 提供设备无关的依赖。使用原生循环体，测试数据决定选批和终止；禁止为测试在生产端引入“走 N 步”分支，也不能用 AST 提取再 `exec` 原生方法。若当前 CI 无法装载真实循环，应把“回调协议单测”和“固定源码集成”分成两项收据，后者缺失时不得开通 PP 能力。

### 7.3 注册和时间

`src/engine/CMakeLists.txt:135` 现有三套 Stage 1 用例。`P/host/cli/self_check.py:8,13,19` 会检查每个名称恰好注册一次，再以正则和 `--parallel 3` 执行。新增 **`stage2_template_closure`、`stage2_sglang_contract`**，五套同标 `deterministic`。保留“恰好一次”、失败退出和实际执行检查；若使用 `-L deterministic`，另核对标签对应集合，防止名称已注册却漏跑。C++ 小标本合并在单测试进程，Python 纯 CPU 标本一次 import，多组 case 复用；临时目录按 suite 隔离。[现有 CTest](/home/prologue/src/engine/CMakeLists.txt:135) · [self-check](/home/prologue/src/python/prologue/host/cli/self_check.py:8)

| 墙钟预算 | 验收方法 |
|---|---|
| 已构建 Release 的 C++ 与原生契约用例 `<2.0 s` | Stage 1 封板记录为 `1.728–1.796 s`，现有余量很小。两套新增 C++ 小核各以约 `0.05–0.10 s` 为设计预算，优先与长的 native runner 重叠。测整个并行 critical path，不能相加各 suite 最优值。 |
| `prologue-cli self-check` 全量 `<5.0 s` | Stage 1 记录 `2.273–2.334 s`。新增 CPU profile/槽位/源码审计预算 `0.8 s`，真实增量和双端资源 `0.8 s`，启动、I/O 与抖动留余量。记录连续多轮的每套及总墙钟；压缩重复启动，不能删反例换时间。 |
| 制品资格 | 离线构建、逐头编译、wheel/sdist/镜像构建安装、openEuler smoke 属单列的制品门。每份都绑定实际源摘要和 ELF build id。Ruff 用 `/root/.local/bin/ruff check --no-cache src example`，另跑无环、顶层 torch/SDK 和 `git diff --check`。 |

## 八、高风险边界与封板反事实

1. **同事件双名和丢失的子边界。** 把端口逐行直接交给 `visible_reachability` 会因重复事件失败；跳过未映射端点会令父环消失。先处理事件等价，再做完备映射和环检查。
2. **空 map 与父图。** 空归约 `min/max` 伪造为 0 会改变选择；删掉 map 外批级工作会改变实际图。分别测试 null 消费和 `K=0` 的父边界保证。
3. **整数可行性与等价。** 实数松弛可行、投影区间相交、同 InterfaceId 都不足以认定歧义。必须有同一合法调用点及可观察的实现差异。预算耗尽要可区分。
4. **旧“闭合叶”拒绝一切状态。** 原实现会挡住授权良好的只读叶；只放宽 `closed_leaf` 又会越权。两项同时改，用显式状态及证书校验，再以活增量入口验证失败回滚。
5. **模板稳定编号与成本稠密下标串线。** 为摘要排序后直接沿用旧 interval position 会静默错价。成本投影和 origins 由同一次遍历生成，保留 `work-identities` 的独立黄金样本。
6. **安装态漂移。** control 镜像卸载了 parent distribution，collector 构建后删除源码目录；两者必须从最终运行解释器读取资源。检查 raw 字节和 shared 摘要，才能同时发现打包遗漏和纯格式漂移。
7. **PP 的未来事实。** `recv_requests()` 发生在当前槽选批之前；launch 又覆盖不了空槽。拆 begin/selected/end、保留 pending work 和连续空轮，禁止用 launch 次数、`pp_size` 或请求数填轮次。
8. **基类行为遮住真实 Ascend 拷贝。** `paged.py:261` 不能代表 override `allocator_npu.py:139` 的全部物理行为。删除目标为空这一维，同时保留 CPU 往返、真实 page_reuse、group flush 以及成员级页布局。
9. **静态库链接成功掩盖反向依赖。** CLI 同时链接多个 archive 时，即使净室库偷用了 legacy 符号也可能成功。独立链接两个最小 reader，执行逐头 `-H`，在无资源文件目录运行最终双 ELF。
10. **把历史通过记录当作本轮实测。** Stage 1 可用于估算时间，不能替 Stage 2 背书。封板证据必须包含实际两套新 CTest、一次活增量成功和一次权限失败、两种安装包、两个最终镜像、双 ELF 裸机收据，以及旧生产调用清零的定向检索。

本轮交付为只读规划与源码核查。独立小图已验证 A/B 组合反例；Stage 2 的构建、安装、计时和裸机结果留待 builder 按上述门控实测。硬件消耗 `0 卡秒`。