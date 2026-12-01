# Prologue Stage 0 Round 2 工程质询报告

**审查对象** `plan-gemini.md`  
**对照方案** `plan-codex.md`  
**源码基线** `refactor/clean-architecture` @ `4bd4bca`  
**建议裁决** 吸收可复用条款，修正以下 `Must Fix` 后再冻结全局契约。

下文 `G:n` 指 [plan-gemini.md](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/plan-gemini.md) 的行号，`C:n` 指 [plan-codex.md](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/plan-codex.md) 的行号。`E/` 展开为 `src/engine/`，`P/` 展开为 `src/python/prologue/`，`SG/` 和 `AS/` 分别展开为 `P/integrations/frameworks/sglang/` 和 `P/integrations/platforms/ascend/`。上游源码锚定仓库所固定的 `third_party/sglang` revision `4e155ecc`。严重度按 `docs/review-contract.md:120,220` 的事实、脆弱性和证据规则判定。

## 1. 总体评价与核心分歧

Gemini 方案选择在现有分层上做减法，保留原子 `GraphWork`、原生控制与双库边界。其 C1/C2 局部规则、保护切点清单、零值特征支持、`BatchHostReuse` 清理和跨 rank 会话碎片化诊断值得采纳。五处问题会直接改变系统行为或证据含义：

1. **双边粗化保持了末次提交下界，却可能丢掉实际关键路径。** 原完成 `121 ns` 的合法设备链可被算成 `102 ns`；相邻兼容也不足以证明整段封闭。
2. **框架适配把观测边界误当成可获得完整事实的边界。** 上游 PP slot 藏在循环内部，分母是 `pp_loop_size`，allocator 的循环事实也无法由三个聚合量唯一确定。
3. **常驻 IPC 和调度闭环尚未闭合。** 管理连接与 Broker 缺少明确角色和时序，缺价后的继续语义未定义，同纳秒处理仍需要约束回调和回复何时对原生控制可见。
4. **性能契约允许联合外推，并把结构切口和模型路径重新引入成本身份。** 注意力特征、独立折、物理几何与查价校验应一并修正。
5. **计时采集、盲测真值和发布资格发生串线。** 用带 FlowScopes 和原生拦截的服务计时充当真值，会移除本项目最重要的一条独立验证边界。

### 双核方案关键分歧与工程裁决建议表

| 议题 | Gemini | Codex | 核心矛盾与代码证据 | 推荐 `spec.md` 路径 |
|---|---|---|---|---|
| 模块裁决 | 目录级裁决，迁移 `join_observation`，裁撤 `fixed/` | 文件组裁决，裁撤专用局部图执行器，归并候选选择 | `E/tools/commands.cpp:254,346` 只有命令暴露；`E/CMakeLists.txt:68` 另有真实构建目标；`P/host/cli/commands/verify.py:125` 与 `example/coarse_graph/matrix.py:161` 是实在的局部证据调用链 | 用逐文件分组矩阵锁定删除闭包，优先迁移有效调用者，删无证据需要保留的入口 |
| 基础契约与粗图 | 单一 yyjson、内容 SHA-256、C1–C4 不动点 | 显式错误与布局，固定候选，接口与服务等价 | `P/common/io.py:30` 的现有摘要与新规则不同；`E/core/serving/execution/timeline.cpp:180,309` 使提交型边影响执行；C3/C4 数值反例成立 | 采用 C1/C2 作为低成本充分条件，C3/C4 需整候选边界检查及 max-plus 支配证书 |
| 模板与单源 ABI | 一个 SGLang 清单，按 domain/action/condition 合并，用函数 hook 替换反射 | 通用契约与 profile 分层，候选显式 guard、具名槽和绑定证书 | `E/core/templates/selection.cpp:145,250` 需要同时区分参数、guard 与状态；上游 PP 内部局部 slot 没有现成传参边界 | 共享线协议声明与版本，框架 profile 承诺可获得的事实；按接口和适用域裁定冲突 |
| 常驻执行 | `run_job` JSON Lines，单次快捷调用，批量 exhaust 和 top-16 裕度 | `init/open/step/query/close`，分角色，有界读取，显式 event lease | `E/tools/serving.cpp:34,178,224` 有两个已运行方向；`E/core/serving/session.cpp:92,103,118` 当前可在一个完成后回复控制 | 一个引擎协议，快捷入口做客户端。先锁清晰的可见性、失败原子性和恢复，再取最小操作集 |
| 探针、时钟与签名 | TLS chunks，通用仿射，`action_seq` 对齐，`site_class/cut_tag` 定价、逐轴 bounds | 有界帧、动作键精确 join，物理 operand 定价、联合覆盖 | `AS/host/services.py:89` 的 payload 求和无法反映发射气泡；`E/core/performance/work_features.cpp:107` 已给 causal pairs；轴矩形会容纳未观测组合 | 分离原始语义、时间区间、物理签名与真值资格，发布精确点或已证实闭合域 |
| 采集、验证、双库 | 声明式构建、三类采集、名义耗时干跑、计时参考 | 内容寻址 manifest、三类采集、分执行基准、独立 `latency-only` | `SG/acquisition/recipes/attention.py:180` 的逆问题不唯一；`P/verification/autonomous/autonomous.py:24` 当前明确拒绝计时配方 | 从真实请求向量或直接构造的合法 operand 采集。独立盲测保持单独路径，`envelope` 报告实际触达范围 |

## 2. 逐项质询

### 2.1 基线事实与删除闭包

**F01 [Should Improve] 统一盘点分母与锚点，保留历史出处。**  
**靶点** `G:3,28,48,58,70,347,464,489`。  
**证据** 对 mandate 指定的七组跟踪子树计数，`src/engine` 94、`src/probes` 13、`src/shared` 1、`src/python` 224、`docker` 9、`example` 9、`docs/design` 7，合计 **357 文件、61,692 行**。`verification/fixed/` 为 8 文件，其中 7 个实现模块。`P/workers/control.py:6` 只有分派，stdio 和 batch 选项在 `SG/control/entry.py:25,29,34,51`。`SG/observation/entry.py:14,74` 区分默认路径、命名 serving 模式和 probe；`--batch-timing` 属 probe 注册面。  
**失效链路与修订** 错误分母会掩盖实际遗漏。`9,124` 步仅标作历史个案，当前源码只证明可发生全历史重放，见 `SG/observation/scheduler_samples.py:267,284`。`GraphCoarsening`、`pooling.py` 在归档树存在，基线投影直接验证，见 `E/core/graph/projection.cpp:260,269`。`BatchHostReuse` 则确在当前树，见 `SG/acquisition/sampling.py:213`。基线 `P/host/performance/models.py:38,65,88` 仍保留已声明轴的单点边界，选型用绝对误差。用这些差异改写基线事实表，分别记录设计漏洞、历史规模和观察假设。

**F02 [Should Improve] `join-observation` 的保留缺生产调用证据。**  
**靶点** `G:18,197–200`。  
**证据** `E/tools/commands.cpp:254,346` 调 `TemplateLibrary::join_observation`，`E/core/templates/supplement.cpp:261` 为实现，`E/core/templates/library.hpp:273` 为声明。对基线业务、Docker、示例和设计文档的引用审计，命中该生产外部名称的调用面是注册和说明表 `docs/design/development.md:66`。生产还存在 `E/core/templates/local.cpp:158` 与 `E/adapters/sglang/templates.cpp:377,427` 的链接路径。  
**失效链路与修订** 迁移仅由 CLI 可达的实现会留第二条库变更入口。Stage 2 以可追溯的生产用例为保留依据。按现有证据将 `join-observation` 与嫁接 CLI 同批删除，需要的增量行为走唯一的闭合导入与声明式发布。`template-evidence`、`supplement-template` 同步删除注册、声明、CMake 和设计说明。

**F03 [Must Fix] 删除矩阵须覆盖生产入口、独立验证入口和构建归属。**  
**靶点** `G:8,14–22,24–35,50–74,485–489,524`。  
**证据** 现有 `prologue_local_graphs` 在 `E/CMakeLists.txt:68–70` 注册，`E/tools/local_graphs.cpp:99` 有 `actions`/`expand` 两种用途，`P/host/cli/commands/verify.py:34,133` 比较其产物。`fixed_graph.py:163,253` 经 `E/tools/commands.cpp:93,351` 调 `Timeline::replay`，`example/coarse_graph/matrix.py:380` 调固定图验证。`LocalTemplateEvidence` 经 `P/host/cli/commands/verify.py:25,59,120` 暴露，示例 `matrix.py:161` 实际调用。原生探针分别由 `src/probes/ascend/CMakeLists.txt:11,20,22`、`src/probes/pytorch/CMakeLists.txt:9` 构建。`docker/images/sglang/pyproject.toml:11,17` 与根 `pyproject.toml:14,20,35` 是两个打包入口。  
**失效链路与修订** 只删 Python 目录会留下公开命令、C++ 回放目标和示例断链。Stage 0 矩阵补根配置、两个探针目标、`P/integrations/bindings.py:15`、观测/plugin/probe 注册、`verification/core/__init__.py:1`、`verification/engine.py:267` 及实质消费者。Stage 6 同批删除 `fixed-graph → replay → Timeline::replay` 专用路径。为 `prologue_local_graphs` 两个子命令分别指定落点：独立来源动作提取留在 Python 验证，纯展开迁统一引擎查询，比较仍独立。`verify source --from-session` 和 `library publish --from-session` 具有不同调用面，分别迁移。完成后用追踪文件清单及引用搜索复核。

### 2.2 粗图、类型和模板

**F04 [Must Fix] C3/C4 的首末约束会提前可见完成。**  
**靶点** `G:155,167–178,181–184`。  
**证据** 在同一个外层入队锚、同一驱动 lane、同一设备 stream 下，令驱动有效提交 \(r=(0,20,21)\)，三个核的服务 \(d=(1,1,100)\)。全部内部提交均可为同一候选内部边。原图
\[
F=\max_i\left(r_i+\sum_{j=i}^{k}d_j\right)=121
\]
而公理变换给出 \(\max(r_1+\sum_j d_j,r_k)=102\)。双线程交接取 \(r=(0,20)\)、\(d=(1,100)\)，原图为 120，变换为 101。拓扑中相邻工作共享切点也不保证后一个服务开始时其提交已就绪。现有 `E/core/serving/execution/timeline.cpp:180,309,327` 区分队列激活与完成。`AS/host/services.py:89,95` 求完整 payload 的服务和，不包含因迟发射产生的流空闲。  
**失效链路与修订** 估计完成提前会提前释放读、事件查询或 PD/PP 门控，进而改变下一批和在途访问。保留原子 `GraphWork`，尾边只按提交下界解释。融合需证明整个适用域内被删 max-plus 项由保留项支配，且提交与 queue snapshot 副作用仍可见。最小实现接受可证同释放及零延迟封闭交接。证书缺失时维持原子子段。将两个数值反例纳入 Stage 1。

**F05 [Must Fix] 相邻兼容既不能证明整段封闭，也不能证明四规则合流。**  
**靶点** `G:147–164,170–179`。  
**证据** 令三个 kernel 的驱动锚为 \(c_1<c_2<c_3\)，并加 `c2 --Submission--> X.start`，其中 \(X\) 属另一动作。`Submission` 缺席 `G:152` 的保护集合。对相邻块 `[c1,c2]`、`[c2,c3]`，\(c_2\) 都是端点，`G:172` 的严格内点检查不会发现它。对整段 \(c_2\) 成为内点，整段明确不封闭。另一处冲突是 `G:157–164` 先运行 C1/C2 可能移除用于得出原始候选身份的切点，C3 又会改变 C1 的适用性。基线验证 `E/core/graph/graph.cpp:487,492,500,513` 确认图与串行链合法，无法替代变换前后的边界等价证明。  
**失效链路与修订** 固定原始事实、lane 链、有语义的边和保护切点，先形成每个候选完整接口并验证，再执行无冲突选择。对共享提交 lane 的候选需明定冲突及稳定取舍。Stage 0 只冻结输入置换同构、保护切点增加只保持或细化、外 Time/作用域接口守恒。`C:241,247` 固定候选方案可提供构造性证明，但二分树和通用闭包算法留 Stage 1，根据真实形态决定。拒绝变换后的 `Submission` 自环，不将动作外提交当成无语义的逐 lane `Order`。

**F06 [Must Fix] 摘要规范与 `ActionLayout` 样例缺真实双端闭合。**  
**靶点** `G:84–109,110–128`。  
**证据** `P/common/io.py:30–34` 用 Python `json.dumps` 默认 Unicode 转义，保留 `1.0`。实测 `{"é":1.0}` 的既有预映像为 `{"\u00e9":1.0}`，与提案的 UTF-8 原字符且整数规范化字节不同。`E/tools/execution_trace.cpp:20–23` 还明确区分 `1`、`1.0` 和 `-0.0`。`E/core/graph/graph.cpp:229,250,259,264` 现有 identity 含资源、作用域、方向、wait/rendezvous 及工作尺寸。`E/core/serving/execution_inputs.cpp:37,56–64` 使用布局并约束输入来源。`G:114–125` 的样例没有完整声明这些引用，`action_id:0` 与跨运行 ID 也未定类型。  
**失效链路与修订** 不同摘要会令模板、控制握手与 CAS 指向不同对象。布局漏字段会让同名、不同方向或不同等待关系的动作误配。为各 schema 冻结规范字节、摘要域、整数/浮点、键排序、重复键、非法字节、稳定排序与未知字段规则。布局含具名作用域、事件、资源、端口和工作引用，显式区分 `ActionId`、`LayoutId`、进程内 `EventId`。同一版迁移 Python measured inputs、trace 和 C++ 消费者。错误边界至少稳定输出 `code,path,detail`，`std::expected` 或边界内受控异常由 Stage 1 实作选择。不要让 `OpaqueJson` 成为领域层脱类型的通用接口。

**F07 [Must Fix] 以 `(domain, action, condition)` 判异体冲突会拒绝合法参数分支，也会误准许重绑定。**  
**靶点** `G:201–205,207–240,520,523`。  
**证据** `E/core/templates/selection.cpp:29,145,250` 分别校验参数、guard 与状态候选；`E/core/templates/families.cpp:115,170` 维护调用站点和绑定契约；`E/adapters/sglang/workers.cpp:15,66,101,125` 校验角色、池、层范围和通信参与者。两份 definition 都可以对应同一动作和静态条件，分别适用 `n=1` 与 `n>1`，直接比较 digest 判异构会拒绝合法库。反过来，body digest 相等也不能证明 recipient 的 pool、方向及 rank 都可以重绑定。`G:202` 要 Stage 2 构造最终 `WorkSignature`，`G:523` 才冻结该类型。  
**失效链路与修订** 用 `(AbiId,ActionKind,BranchTag,InterfaceId)` 定候选集，结合可验证 guard 及具名绑定裁定候选唯一性。只有适用域重叠、且实例化语义不相容时才报歧义。闭合导入重验资源、状态访问与消息权限。Stage 2 只携带已声明的符号化原语和 operand 关系，目标硬件、Phase 和最终查价键在有具体绑定时生成。共享声明分通用 schema 和框架 profile。`G:211–237` 可作起始清单，需覆盖实际消息方向、错误域、版本和所有操作，便于与 `E/core/serving/controller/native.cpp:338` 和 `SG/control/broker.py:135,193` 机器对账。

**F08 [Must Fix] Hook 需要能力证明，页空状态和行循环要用真实语义分叉。**  
**靶点** `G:246–250,352–353,469–473`。  
**证据** 上游 `mem_cache/allocator/paged.py:67,75,80,86,95,99` 有前缀尾、整页与末尾的按成员分支。以页长 4，`(prefix,seq)=(0,4)` 与 `(1,5)` 的成员数、扩展 4 token 和新页数均相同，实际选择分支不同。上游 `scheduler_pp_mixin.py:95,101,223,368,381,541` 将 `mb_id` 留在循环内，`pp_loop_size=pp_size+pp_async_batch_depth`。`SG/control/requests.py:102,107,126` 用 slot 0 控制 parked 状态，按 `pp_size` 数 receive 会在 async depth 下错周期。上游 `paged.py:261–272` 的非分组释放均调用 `torch.cat`，两种目标池由 `need_sort` 选择。`release_target_empty` 是 Prologue 的观测条件，见 `SG/shared/resources.py:174,180,189`，空输入是否走 Torch/NPU 不同工作需录制证明。上游 `disaggregation/decode_schedule_batch_mixin.py:45–75,110–138` 还有 retraction、cache 与 grammar 条件。  
**失效链路与修订** 仅移除探测可能令 CPU 模式丢失各分支操作或错误停摆。由 pin 住的 ABI 注册可用 slot 切点，传 `(round,slot,loop_size)`；源码中找不到足够切点时，用经审查的版本化源码期回调或明确拒绝该模式。allocator 在函数边界取足够的按成员 operand 和读回，以独立微探针验证，覆盖目标页池空与非空。模板分支依据可见效果，稳定静态配置和瞬态容器内部只作为事实来源。`prebuilt_*` 用具名 `map_members` 与可证 guard 展开，缺少该域证据的 grammar/retraction 变种报告未支持。`members={1,2,4}` 是回归点，泛化依赖规则及状态等价证明。

### 2.3 常驻进程、资源和离散事件

**F09 [Must Fix] `run_job` 帧缺角色、取消和缺口执行语义。**  
**靶点** `G:258–286,486,521,524`。  
**证据** `E/tools/serving.cpp:34–50` 的 core 是控制连接客户端，`SG/control/entry.py:13–22` 的 Broker 监听且只接受一个连接，宿主管理作业在 `E/tools/serving.cpp:224–239` 和 `P/host/workflow/prediction.py:260–262` 走另一通道。当前 `E/core/serving/session.cpp:58–63` 查齐耗时后才提交图，`E/core/serving/service_times.cpp:33–50` 遇缺价抛出，未构建的模板也无法推进。  
**失效链路与修订** 同一控制 socket 无法凭 `run_job` 样例承担管理和 Broker 流量。`collect_gaps=true` 无法区分首缺口、已知候选诊断和加载合格资产后重试。冻结管理、Broker 角色和所有权、握手、版本、最大帧、错误域、请求关联、取消及 teardown ACK。采用私有 UDS，路径输入约束在经授权的作业根，或换为内容 ID。宿主 `run_one` 可调用同一个协议。预测在首不可解析缺口停于未提交的动作，结构预检用标记清楚的名义耗时及独立查价，仅推进仍有可实例化图的分支。阶段表另列 `replay` 的现有生产者和采集消费者切换，避免 Stage 3 删除信息、Stage 6 才补能力时静默返回空结果。

**F10 [Must Fix] 同纳秒排空必须连同回复、门控和事件所有权定义。**  
**靶点** `G:277,290–301,521`。  
**证据** `E/core/serving/session.cpp:76,91,103,118` 持有返回和唤醒责任。`E/core/serving/controller/native.cpp:543,554–586` 的 `notify` 可能立即 `reply`。在同一 \(t\)，事件 A 完成解锁已有 `pending_read`，B 完成令 PP/PD producer 就绪。若 drain 在 A 时发送回复，原生 rank 可依据 B 尚未提交的状态继续。`E/core/serving/execution/timeline.cpp:374` 回收依赖 `tails_` 等保留集合。`E/core/serving/execution/communication.cpp:78,109,124` 仍有未匹配端点及持有者。`E/core/serving/resources/kv_pool.cpp:124,144` 的逻辑更改与 `E/core/serving/execution/dependencies.cpp:39,198,242` 的物理在途区间须共同保留。  
**失效链路与修订** 规定每个虚拟时间切点的固定点：排空全部到期事件及它们触发的零延迟事件，提交同纳秒内部通知和到达，最后对原生控制公开回复。控制产生的新零延迟工作开启同时间的下一微步。`PendingReturn`、读观测、消息端点、外部 holds 和 stream 前沿分别持有事件直至发布或消费完成。页位图准确记录逻辑归属，批量释放和绑定先全查再提交，旧物理读写仍通过 RAW/WAR/WAW 约束。PP 共识和 PD gate 使用代际、参与集合、payload 校验及缺失端点检测。新增乱序插入等价测试，覆盖尾事件先回收、缓存已借用页、重复释放和消息中途取消。

**F11 [Should Improve] 裕度统计需要真决策身份、双侧极值和未决状态。**  
**靶点** `G:302–326`。  
**证据** `G:307` miss 用正距离，`G:308,322` 输出有符号负值。`G:318` 的 `min_abs_margin_ns=912000` 在窗口 `5000000` 内，但 `near_cliff=0`。`SG/control/pd.py:266–277` 只有可见的 producer 才登记 `observed_completion`，未就绪路径经 `E/core/serving/controller/native.cpp:367,396` 的读结果和观察路径，`"completed"` 一处覆盖不了全部 PD miss。  
**失效链路与修订** `margin_ns=poll_ns-ready_ns` 单一符号。按 gate 和 branch 分开最邻近正/负侧、零点、未解析数，附 `poll_action_id`、readiness ID、组和 epoch。对未知就绪时刻在既有通知生命周期补记，队列有预算，不推进模型去找未来。`top-16` 和显示窗口留为报告选项。计数采样的开销须实测，统计关闭时可保留空 observer fast path。

**F12 [Should Improve] 只读挂载需要固定制品身份，超时需要事务恢复。**  
**靶点** `G:43,46,280–283,460–462`。  
**证据** `P/host/runtime/workspace.py:31–43` 的现有快照同时冻结二进制摘要；`P/host/workflow/exploration.py:94`、`P/host/acquisition/production.py:92` 都复制。`E/tools/execution_trace.cpp:14–17,235` 当前直接建 trace 路径，宿主发 `SIGTERM` 本身无法保证它刷盘。`P/host/runtime/workspace.py:88–108` 已用原始预留处理被强停时的对账。  
**失效链路与修订** 单纯挂载可变构建路径会令记录的 hash 和启动实体错位。启动 pin 镜像或已验证的不可变制品，去掉所有作业级复制点。`--storage-bytes 0` 仍需要解释日志和 receipt 的配额口径。持久化作业 UUID/nonce、容器角色与预算预留，SIGTERM 触发有界关闭和 receipt，超时保持明确 `partial/cancelled`，恢复时按锁及所有权回收。对同一渠道断开、部分 trace、重启和孤儿清理做自检，宽限期数值留 Stage 6。

### 2.4 探针、时钟与物理模型

**F13 [Must Fix] 原生探针修复要有明确 ABI、记录边界和丢失资格。**  
**靶点** `G:28–34,334–341,349–350`。  
**证据** `src/probes/ascend/native_calls.cpp:391–405` 在构造 `string_view` 之前已经调用真实解析器。将空 `name` 透传给同一解析器依然缺有效输入保证。`native_calls.cpp:84,102` 的写入为每 pid 文件，若多个线程直接在同文件对部分帧续写，续片可能相互穿插。`src/probes/ascend/runtime_timing.cpp:38,63,77,91` 有热路径全局锁。`src/probes/pytorch/gloo_timing.cpp:60,86,134,146` 当前围绕缓冲地址和 completion 做内存归并，`EINTR` 应由新写入层处理。`AS/trace_store.py:219,227` 实际存在输入端裸取模，方案缺相应替换。  
**失效链路与修订** 空名字进入真实解析器可在 wrapper 防护前失败；线程退出与窗口排空交叉时，只有 TLS chunk 链表承诺容易形成丢帧、重复导出或越界内存。Stage 4 固定可用的符号入口和空值失败语义，保留合法默认 handle；每窗口有界 producer 池及单 writer 或独立文件流，以序号、长度、窗口和 lost 证明提交。重试 I/O 只发生于 writer，写失败使证据不合格而不终止目标。切片仅用可验证 SDK 边界或具版本、序号的严格解析。覆盖退出排空、容量耗尽、短写与硬错误。去私有 `dumper.patch` 后补迁 `AS/runtime/profiling.py:216,239` 的队列解释消费，缺证据时记录能力缺口。

**F14 [Must Fix] 分段仿射须输出有误差界的同域区间，专化事件须区分观测与推断。**  
**靶点** `G:338,342–345,350,488`。  
**证据** `P/common/observation.py:234,251,274,284` 已有样本括区、端段选择及共用锚点的持续时间区间；`AS/trace_store.py:107,122` 使用固定频率 host 转换，`AS/runtime/profiling.py:226–235` 固定尺度拟合 offset。`AS/runtime/profiling.py:126,139` 的现有专化检测针对 Triton，`src/probes/ascend/native_calls.cpp:400,417,538` 为 runtime/driver 调用。`GetWorkspaceSize` 或 `dlopen` 可在热运行出现，原生缓存内的专化也未必伴随加载。  
**失效链路与修订** 共用拟合代码仍可能外推、错误合并计数器 epoch 或把采样点之间的漂移当精确。冻结 `{clock_domain,epoch,counter,raw_lo_ns,raw_hi_ns}`，按域检查正斜率、样本最大间隔、误差宽度和包裹证明，禁超窗推断。持续时间对共享端点先合并权重再计算外界，跨主机不用裸 RAW。对 ACLNN/ATB/HCCL 分别登记 `observed`、`inferred`、`unavailable` 及监控清单，冷态和热态按有证据的结果分别资格化。明确集合操作覆盖、完成及传输字节来源，空事件清单只有覆盖可证时才有资格意义。CPU 测重放帧和时钟代数，具体可用 SDK 钩子和频率阈值留平台验收。

**F15 [Must Fix] 序号加路径不足以对齐两个闭环，真值需要独立采集。**  
**靶点** `G:57,69,346–352,488,522`。  
**证据** `P/common/observation.py:206–215` 的调用记录序号随实际观察顺序分配。结构录制扰动会改变准入时刻和动作的成员，同一个 `site` 的第 \(k\) 次调用可能对应不同请求。`P/verification/autonomous/autonomous.py:24–46` 要求 `latency_only`，明确拒绝 host/batch timing 和局部 attention。`AS/host/deployment.py:115–116` 清预载，`SG/observation/plugin.py:33–36` 校验 observer bridge 未装载，`example/coarse_graph/holdout.py:165–172` 先封预测。  
**失效链路与修订** 若批次插入或合并，序号键可错误 join 或从第一个偏移持续错过。`ActionId` 至少包含计划命名空间、profile/site、逻辑 rank 角色、原生请求成员及进度、显式父槽和局部 occurrence。join 同时核对签名、输入几何和布局。流水线同一 action 的重复记录需要样本 ID 区分。采集归并为 `structure` 与 `timing`，`autonomous` 用其自身的 `latency-only`，只留必要请求发布记录并继续验证预载和插件配置。真值不可进入拟合。以有插桩和无插桩两个入口的实测确认资格，禁止用“未开启 profiler”推出“无扰真值”。

**F16 [Must Fix] `site_class/cut_tag` 携带结构耦合，注意力和 MoE 特征尚未闭合。**  
**靶点** `G:360–387`。  
**证据** `E/core/performance/work_costs.cpp:88,103,126,161` 的位置耦合确实存在。`comm:<op>#k` 改成语义字符串仍随同角色通信节点增删而改名。`scope_role`、整模型摘要和部署路径会拆散实际同一物理工作的样本。相反，两个 scope 均为 `layer` 且相同 `kind/site_class`，也可能包含不同融合、倾斜路由或内存布局。`E/core/performance/work_features.cpp:40–50` 保存了逐 peer 行数。相同总行数、相同 active peers 的 `(9,1)` 与 `(5,5)` 可在瓶颈链路产生不同负载。`E/core/performance/work_features.cpp:107` 对 causal pairs 使用 \(q(c+(q+1)/2)\)，`G:387` 用 \(q(c+q)\)，取 \(q=2,c=0\) 分别为 3 和 4。  
**失效链路与修订** `PrimitiveSignature` 使用运算、已知实现/算法、dtype、布局、执行引擎和必要静态几何。`WorkKey` 加明确物理环境、phase、角色拓扑及完整动态轴声明。计算、同步、通信、搬运、宿主操作分物理 operand。模型名、作用域和 cut ordinal 只作 provenance，无法拆清物理工作的复合片段可登记经资格化的聚合原语。MoE 去自环，必要时保留逐对端签名，片上服务另记；搬运取实际 bytes，零值和未知值区分。Attention 按 mask/算法声明逻辑 pair，有证据时另建实际 tile 或 padding 轴。

**F17 [Must Fix] 逐轴包络会联合外推，LOCO 无法替代独立计时。**  
**靶点** `G:391–431`。  
**证据** 两个观测点 \((0,0),(10,10)\) 形成逐轴 `[0,10]`，\((0,10)\) 被 `G:406–409` 接受，却在观测线段之外。即使通过秩检查，三点 \((0,0),(10,0),(0,10)\) 的矩形仍放行 \((10,10)\)。`E/core/performance/service_model.cpp:144–149` 现有实现遍历模型 bounds。改成仅遍历输入轴会反向漏掉模型必需轴，之后 `service_model.cpp:115–118` 直接解引用缺值。`P/host/performance/models.py:65,73,88` 已做坐标持出，但独立尝试分组尚缺。`G:401` 的 \(n\ge d+1\) 在 \(n=d+1\) 时每折只剩 \(d\) 个点，无法辨识含截距及 \(d\) 个活跃系数的模型。  
**失效链路与修订** 明定 `signature.axes == input.axes == envelope.axes`，模型使用的轴是其已声明子集。允许显式恒定零维、精确点、一维闭区间、可证明的联合闭域。首版可用精确点和经资格化的一维域支持退化样本，再决定可低成本验证的多维凸包或显式联合区域。平底常值非恒等工作不得扩大到未证实坐标。外折按原始计时尝试和共享计时时间源分组，组内坐标检查只报内部稳定性。每折独立判断秩、有效域和验证点相容性，发布完整 `SampleId`、原始对象、单位和折分。模型可非负且允许合法的零特征和零系数。泛化证据不足时保持精确点覆盖。

**F18 [Nice to Have] NNLS、模型族与二进制求值的实现细节分阶段决定。**  
**靶点** `G:391–403,424,507`。  
**证据** `E/core/performance/service_model.cpp:20–27,93–118` 配合 `E/CMakeLists.txt:51–52` 已有显式舍入和禁 FMA，`P/host/performance/backends.py:99,124` 仍约束正值与斜率。禁 FMA 只解决一部分浮点差异，`G:423–424` 的系数列表仍要统一轴顺序、常数项、截断、舍入和范围。`quadratic_tokens` 与按物理 pairs 的模型在固定 causal 占用下可能共线。  
**失效链路与修订** 先锁数学形状和具名系数/特征顺序，使用同一跨语言黄金向量。采用现有可用的可靠求解器，首次拟合满足门槛后再决定是否需要其他族。无需在 Stage 0 承诺自行维护“40 行 NNLS”、多余模型族或所有 CPU 后端比特级一致。实际承诺应为固定包络内相同整数纳秒和测试过的非法值拒绝。

### 2.5 采集、存储、可构建性与验证

**F19 [Must Fix] 注意力逆合成会把不同分页工作写成同一原始需求。**  
**靶点** `G:58–59,352–353,476–479`。  
**证据** `SG/acquisition/recipes/attention.py:39,180–197` 已读取 `axes["batch.members"]`，只反演可唯一确定的 unit decode 长度。两组 context `(4,4,8)` 和 `(1,7,8)` 在成员数、总数、最大值及 unit decode 因果 pairs 上同为 `(3,16,8,19)`，按 `attention.py:200–204` 的页长 4 容量口径却分别占 7 和 6 页。`SG/acquisition/recipes/services.py:64–79` 已有角色合组及缺物理 peer 拒绝。上游 `layers/radix_attention.py:109,145` 还要求实际 attention backend，`disaggregation/decode.py:1275` 有原生接收预分配路径。  
**失效链路与修订** 从实际 demand 携带完整成员向量和页/掩码几何；新拟合点直接正向构造合法 operand。任何替代向量要有完整物理等价证明，并保留其真实样本身份。单卡可以运行有资格的本地 shard，包括使用真实 weights/布局的本地工作，collective、跨端 PD 和依赖多 rank 中间状态的调度需要真实 world。删除异常劫持与 `__new__`，先验证正式构造器和初始化路径是否都已获得必要对象。能力受限时保留原生完整运行或明确拒绝局部资格。`<1s` 要定义为已初始化的小池分支枚举，另外记录进程与模块启动时间。

**F20 [Must Fix] 构建输入清单不能充当发布规范，缓存键目前不足。**  
**靶点** `G:43–46,443–462,524`。  
**证据** `G:447–457` 只声明采集相对路径与绑定。`G:461` 以 `(binary_sha256, raw_digest)` 命中投影缓存。基线同一 raw 数据还可由 `SG/observation/entry.py:53–59` 根据证据选项生成不同产物，Python 平台转换和 ABI 变化也可保持 C++ 二进制不变。`P/host/libraries/store.py:53–90` 已有发布锁、事务 pointer 与恢复，`P/common/io.py:37–55` 有原子链接/替换，但未给多对象已落盘的耐久证明。  
**失效链路与修订** 区分 `BuildPlan`、immutable `CaptureManifest`、Structure Manifest、Performance Manifest 与发布库对。物理路径可用作首次导入入口，输入对象和所有派生步骤以后均用摘要。缓存键至少覆盖步骤版本、输入 ID、ABI、共享契约、相关引擎或解释器构建 ID、规范选项。发布先校验对象和来源，安排文件及目录同步，最后写一次发布最外层引用。相同内容重试幂等、不同内容冲突、预算不够和强停均保留上一完整库。`build/rebuild` 可共用同一幂等操作。

**F21 [Must Fix] 动态预检与三柱验证存在范围过度承诺。**  
**靶点** `G:67,272–273,485–489`。  
**证据** 当前 `P/verification/core/envelope.py:16,47,62` 只认证提供的需求。名义耗时下，若 gate 在 `t=5` 查询，名义完成 \(r=2\) 走命中，真实模型 \(r=8\) 则走 miss，两个分支可需要不同模板。首个模板缺失时 `E/core/serving/session.cpp:58–63` 之前即无法获得待提交图。`P/verification/core/source.py:330–374` 的局部检查同源重建验证不了独立结构因果。  
**失效链路与修订** `verify envelope` 分三种覆盖依据：静态声明、实际名义干跑触达分支、合格 modeled 路径。输出逐项 `visited/covered/missing/unverified`，含未完成前沿，禁止把一条轨迹外推为全部分支。`verify source` 保留 SDK 对账及 `P/verification/core/source_clock.py:382,425` 的独立有理数认证，独立比较来源投影分区及边界时序。`verify structure` 对比全图带语义的可达、状态、通信和实际输出，对 measured inputs 的构造隔离沿用现有原则。`verify autonomous` 先 seal 后真值，并输出误差分布、覆盖及敏感度。局部产品摘要只能证明资产一致性，独立读回和因果比较才赋予来源资格。

**F22 [Should Improve] 两镜像与 `<5s` 需定义可检验的构建门。**  
**靶点** `G:46,71,239–240,493,497–510,522`。  
**证据** `docker/compose/inference.yml:29–73` 注册 control、sglang-profile 和 modeling，采集与 modeling 构建网络默认可用。`docker/images/control/Dockerfile:2,7,18–22` 从已装采集镜像卸载包后分目录手工复制，并非独立 CPU 打包。`CMakeLists.txt:1–11` 当前只加入引擎。Ascend 原生构建确需 SDK、Torch、`ascendcl`，见 `src/probes/ascend/CMakeLists.txt:12,20–24`。  
**失效链路与修订** 在干净机器上把 `cmake --build`、首次 Python import、pytest 与原生探针编译混算，时限失去稳定的验证对象。锁定两个运行镜像和构建阶段用途，决定宿主 C++ 如何替代 modeling 运行镜像的调用面。共享 schema 由根 wheel 以相同字节打包，镜像启动校验 revision/契约和无卡路径，SDK 探针在其专项环境编译。`<2s`/`<5s` 针对已构建 Release 的确定性 CPU 用例计时，`CMake / CTest / Makefile` 提供单入口。完整构建、依赖导入、镜像 smoke 及真机能力另登记。用真实 socketpair、资源状态机、文件系统和已声明 CPU 原语检查关键不变量，避免将关键词计数当作 ABI 资格。

## 3. 建议直接吸收的 Gemini 条款

| 条款 | Gemini 锚点与事实 | 相对 Codex 的改进与采纳方式 |
|---|---|---|
| **[Leave Alone] C1/C2 和受保护集合的直接表达** | `G:147–164`。`E/core/graph/graph.cpp:405,417,435` 提供实际 wait、rendezvous、KV/slot 状态端点 | `C:241–247` 先给通用候选证明，工程入口偏重。将 Gemini 两条局部规则先变成直接实现与自检，要求 C1 的两段服务连续且没有被删除的额外控制效果。多级候选才进入完整证明 |
| **[Leave Alone] 严格保留主机段之间的无价空隙** | `G:178,184`。`E/core/graph/projection.cpp:105–119` 已明确区分有 payload 的工作和零价 `Order` | Gemini 给了明确施工形态，值得补入 `C:244–245`。交接存在真实独立宿主服务时保留两条资源 lane；主机空隙只按因果表示，不塞进合并后的服务 |
| **[Leave Alone] `BatchHostReuse` 删除链应单列** | `G:42,380`。`SG/acquisition/sampling.py:213,217,225,259–267` 现有按删字段后的环境匹配并改写 sample；`SG/acquisition/bindings.py:21,105` 注册 | `C:110–117,524` 有签名共享原则，未单列这条明确调用链。Stage 5 清注册、匹配和派生 sample，使用经独立资格的同签名对象，保留 phase 与原 provenance |
| **[Leave Alone] 把会话碎片化定位到真实热路径** | `G:59,478`。`SG/acquisition/recipes/services.py:24–25` 把 `domain` 和整个 `invocation` 做 key，`services.py:64` 已有组级例外 | `C:601` 规定跨 rank 常驻，但缺这一处精准根因。用“可复用已初始化 world/模型/后端”作为 session 身份，保留 per-case operand，不按步号或对称 rank 冷启 |
| **[Leave Alone] 公开单次调用可保持很薄** | `G:260–262,278–280`。现有公开 `P/host/cli/commands/predict.py:13,37` 分派单次作业 | Codex 把 daemon 细节展得太早。采纳一次调用的体验，单次 CLI 只组合同一会话协议的打开、全程推进和关闭。基础设施在首期按真实用户路径保留最少操作 |
| **[Leave Alone] 线性模型合法零值应是双端回归项** | `G:396–397,502–507`，锚定 Python `backends.py:104` 和 C++ `service_model.cpp:104` | `C:521,541` 给了原则，Gemini 给出具体需同步改变的验证分支。加入 `x=0`、零系数、单点与空轴四组正负向量 |
| **[Leave Alone] 把示例清理落实到具体历史消费者** | `G:72–74`，`example/coarse_graph/benchmark_speedup.py:17,62,162,423` | `C:147–148` 得出同向裁决，但 Gemini 给了更直接的删除证据。`benchmark_speedup.py` 与其导入的 `benchmark_stage2.py` 同批删除，公开示例保留真正消费训练、结构和真值的路径 |

Codex 方案本身也需修订。`C:451–466` 的固定采样默认和 `C:365–387` 的完整 IPC 形状适合作候选，实现前应先冻结必要语义与验证向量。`C:528–541` 的高维凸包无需成为所有模型的启动依赖，可先发布精确支持点，或在已经取得联合证据的低维情形使用闭域。`C:241–247` 的候选森林是证明途径之一，Gemini 的局部规则足以覆盖最小实现。`C:630` 所列 CPU、SDK 与镜像待验证项继续有效。

## 4. 给 coordinator 的 Stage 0 收敛清单

### 4.1 立即冻结的全局条款

1. **图真源与约简可证明性。** `GraphWork` 固定为一个 lane、一个起止对、一个物理工作声明。编号只用于引用，因果由显式边和局部序证明。约简保持接口、语义效果、可达与可见服务时间映射。共同入队锚合法，跨原子气泡须有支配证据。固定原始候选下承诺输入置换同构和保护切点单调细化。将 F04、F05 的两个反例登记为必过测试。
2. **跨语言兼容域。** 冻结 schema 版本、规范摘要、错误域、ID 类型、资源权限与消息角色。C++ 生成/嵌入与 Python wheel 消费同一声明源。布局明确 scope、资源、端口、工作和引用，运行时 ID 与跨记录可比 ID 分开。各阶段切换一并替换生产者与消费者。
3. **模板、ABI 和工作签名分界。** 定义与帧分别寻址，候选在显式 guard 与绑定下唯一，跨库导入必须闭合且授权不扩大。框架 profile 精确选择并通过能力自检。模板声明符号化原语，成本查询取真实物理 operand、环境与适用域，结构切口只留诊断 provenance。
4. **常驻控制与时间语义。** 每作业一个明确所有者，管理与 Broker 分角色协商，同一引擎提供单次、多作业、条件输入、trace 与缺口。缺结构/成本的预测停于动作提交边界，预检注明名义 basis。时间线先排空完整同纳秒微步再回复，内部事件显式保活，关闭以 teardown ACK 或失败收据结束。
5. **独立证据与有效域。** 观测以有界帧、明确时钟区间和可复算 ActionId 对齐。平台资格关心实际符号和能力证据。有效域按完整轴集、物理约束与联合支持闭合，特殊情况下只开放精确点。有标签的恒定零维模型才能全域查询。拟合、交叉验证、盲测真值的证据分离，历史及低质量样本不可凭模板来源自动提升资格。
6. **双库发布与删除闭包。** 采集 manifest、两个库 manifest、库对与缓存步骤分别定身份，写一次发布并能在中断后恢复。零重放采集用当前真实 operand、资源构造和真实 world。逐文件矩阵锁定每个活跃入口、旧路径及替代位置，附上构建、Docker、示例和文档消费者。控制热路径移除历史树，固定图验证删除同时切断 C++ CLI 和示例调用。
7. **验收含义。** `source` 证明原始证据与投影相容，`structure` 独立比较整个观察域，`autonomous` 先封再跑无重度插桩真值，`envelope` 按执行 basis 报实际触达和缺口。把 `<2s` 和 `<5s` 绑定到已构建 Release 的 CPU 自检。真实硬件能力及误差只在相应证据通过后签发。

### 4.2 留给各阶段 `spec.md` 的决策

| 阶段 | 交付前收敛 |
|---|---|
| 1 | yyjson 具体封装、C1/C2 实现、C3/C4 候选冲突与支配证书、摘要字节向量、容器构建中 `std::expected` 可用性 |
| 2 | schema 文件拆分粒度、PP slot 回调获得方式、allocator/prebuilt 的有限分支契约、跨库导入的实际组合测试 |
| 3 | 最小 opcode 集和帧长度上限、fork 守卫与降级启动、微步/回收机制、裕度事件归属和取消故障矩阵 |
| 4 | 各 SDK 可观测入口、原始帧机制、TLS 池尺寸/flush 策略、校准周期和拒绝阈值、Gloo 与 HCCL 的真实完成证据 |
| 5 | NNLS 实现、定价签名的最少字段、联合域成员验证成本、独立折设计和未获资格情形的精确退化 |
| 6 | 最小声明式构建 CLI、CAS fsync 和配额事务、两镜像打包/工具链、真值环境资格、各旧调用者替换计划 |

**核验范围。** 本轮完成两份规划全文对读、跟踪文件与引用检查，并用只读计算复现了粗化、摘要和 attention 反例。Release 编译、镜像烟测、SDK 钩子覆盖、CPU 耗时门及真机资格尚待实施阶段验证。