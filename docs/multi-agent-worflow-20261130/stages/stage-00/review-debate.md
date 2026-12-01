# Stage 0 三方联合合议报告 · `review-debate.md`

## 一、三方合议结论与整体门控评级

**三方一致建议暂缓封板，退回修订。联合建议评级为 `C`，适用范围为 Stage 0 蓝图。** 逐文件裁决、原生控制与 C++ 引擎隔离、规范摘要和先封预测后采真值的方向成立。当前短板在于：按交接表切换会切断活跃调用链，粗化的安全前提尚未转成可执行的能力边界，宿主 ABI、线上协议和验证证据归属也未闭合。依据审查契约 §4.1，目录覆盖和样例通过不能抬高这些关键维度的评级。[审查契约](/home/prologue/docs/review-contract.md:243) · [阶段终裁规则](/home/prologue/docs/multi-agent-worflow-20261130/charter.md:42)

本轮完整通读三份 Round 2 辩论稿，核对了 `refactor/clean-architecture @ 4bd4bca`、蓝图和执行契约。独立复算了批级 Attention、Max-Plus、时钟外包络和发布依赖图，并复核了旧 ELF 的符号需求。下表 Round 1 只计编号问题。Round 2 按各审查员自己的分组计数。联合项按可独立关闭的契约拆分，统计单位不同。[Gemini A，65 行](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/debate-gemini-a.md) · [Gemini B，113 行](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/debate-gemini-b.md) · [Codex，106 行](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/debate-codex.md)

| 轮次与审查员 | Must Fix | Should Improve | Nice to Have | Leave Alone |
|---|---:|---:|---:|---:|
| Round 1 · Gemini A | 5 | 2 | 1 | 0 |
| Round 1 · Gemini B | 6 | 3 | 1 | 0 |
| Round 1 · Codex | 10 | 5 | 1 | 2 |
| Round 2 · Gemini A | 8 | 6 | 3 | 2 |
| Round 2 · Gemini B | 7 | 5 | 2 | 3 |
| Round 2 · Codex | 11 | 5 | 1 | 1 |
| **联合合议** | **12** | **6** | **2** | **3** |

**分流建议。** `coordinator` 先裁定 `MF-03` 的 Stage 1 粗化范围与 `MF-05` 的宿主构建 ABI，并澄清 `MF-09` 中精确 join 的适用范围。`builder-codex` 可直接修订其余九项蓝图契约，并在上述三项定案后同步更新交接表和 `build-receipt.md`。这份报告保留多数意见与异议，最终裁决由 `coordinator` 签发。[执行契约](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/spec.md) · [全局蓝图](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md)

## 二、提请 `coordinator` 先行定案的契约边界议题

| 议题 | 三方底线、选项与推荐裁决 |
|---|---|
| **Ruling 1 · `MF-03`，Stage 1 粗化能力** | `spec.md:24–29` 要求原子 `GraphWork`、整段闭合和 Max-Plus 守卫，同时明确支持外层共享锚。外层同锚仍可能有两次不同时间的内层发射。**推荐** Stage 1 只做可由结构或声明保证证明的无损约简，纳入封闭可加的 Host 段，以及同物理原语、同**有效释放**的多 kernel。无证异步段保留原图。两位 Gemini 提出的定价后有界守卫可另行立项。带 `L8` 下界误差的结构近似会改变当前保时承诺，若采用须明确修订 `spec.md`。 |
| **Ruling 2 · `MF-05`，两个运行镜像与宿主执行 ABI** | `spec.md:16,62` 和 `global-blueprint.md:823,850` 把运行镜像基座、Release 构建环境和宿主直跑放在同一规则里。宿主实测为 openEuler 22.03 aarch64、glibc `2.34`、系统 Python `3.9.9`。**推荐** 分别定义两个运行镜像的共享基座、宿主 ELF 的符号与依赖上限，以及 Stage 1–6 的固定 C++23／Python ≥3.10 工具链。允许只产出制品的构建层。两位 Gemini 倾向移除 `OpenSSL::Crypto` 并使用便携链接；Codex 接受任何能按目标符号表和本机 smoke 复核的链接方案。 |
| **Ruling 3 · `MF-09`，`timing` 精确 join 的适用范围** | `spec.md:48` 对 `timing` 广泛要求精确 `ActionId` join，L52、61 又定义纯物理成本键和直驱探针。**推荐** 明确已有独立签名、几何和耗时证据的直驱样本可直接入库。只有确实依赖跨记录对应的样本才执行精确 join，复合宿主微流优先用确定性开环／固定批输入。若这属于对 L48 的适用域解释，记录在裁决即可；若 L48 被理解为约束全部样本，则作窄幅修订。 |

`MF-06` 可在现有四个管理操作和两份共享声明下完成。`spec.md:32` 的 opcode 登记可保留，核心协议语义仍由引擎拥有。若选择移出已要求登记的 opcode，再由协调者明确条款范围。`MF-12` 的 `verification_ids` 是蓝图定义，`spec.md:60` 只规定四级清单和不可变发布，现有授权已允许 builder 消除摘要回边。

## 三、联合根因归并清单

### Must Fix

| 编号、共识与证据 | 锚点与反例 | Stage 0 最小关闭条件 |
|---|---|---|
| **MF-01 · 阶段生产者／消费者断链** · **3/3 共识** · 已证实缺陷。`A-04②③`、`A-07` 活链、`RC-01` | `global-blueprint.md:197,210,611,689,696,856–860`，`spec.md:5,16,19–21,32,38`。Stage 2 先换目录，`src/python/prologue/host/performance/registry.py:125–140` 查 `bounded_curve` 即失败，`src/engine/core/performance/service_model.cpp:127–133` 也仍读旧表。Stage 1 trace 读者见 `src/python/prologue/verification/engine.py:81–89`。Stage 3 两个 `PredictionProcess` 消费者见 `verification/autonomous/autonomous.py:7,86` 和 `verification/structure/structure.py:12,53`。Stage 5 `work-identities` 还有 `host/acquisition/costs.py:212`、`production.py:224`、SGLang `acquisition/readback.py:68`。 | 交接表逐行列出目录、摘要、trace、共享资源安装、预测入口和成本入口的生产者与消费者，标明同批切换及正向验收。Stage 2 同批切换目录读者或将目录替换延至 Stage 5。明确 `nlohmann::json` 编译边界与最终退场阶段。 |
| **MF-02 · 删除闭包与宿主／worker 导入边界** · **3/3 共识** · 已证实缺陷。`A-04①④`、`A-07`、`F-B02`、`RC-02` | `global-blueprint.md:273–280,305,312–317,353–356,497,500–501,859,861`，`spec.md:12–16,61–62`。Ascend `reference/checks.py:5,12` 继承仍被 `verification/core/source.py:432–435` 使用的 `WorkEvidence`。SGLang `observation/probes/scheduler.py:46` 仍调 `--local-host-pair`，L70–90 还承载 PD prebuilt。`acquisition/recipes/scheduler.py:17,21–26,432` 分别暴露旧导入和 `LocalWorkerBinding`。`observation/model_samples.py:11–27` 顶层依赖 Torch，`docker/images/sglang/Dockerfile:43–61` 显示当前部署边界。 | 修正逐文件裁决，保留 `WorkEvidence` 的非回放职责。为 `--local-host-pair`、`initialize_workers` 和 PD prebuilt 明确承接者或端到端裁撤。宿主编排和设备执行各自可导入。记录 Python `LocalActionComparison` 的保留和联测。 |
| **MF-03 · 粗化证书、溢出与原子价格边界** · **3/3 共识，路线有异议** · 已证实能力边界缺口。`A-01`、`F-B03`、`RC-12` | `global-blueprint.md:640,644,648,650–662,784`，`spec.md:24–29,52`。`r=(0,5), d=(2,10)` 精确完成 `15 ns`，首末约简为 `12 ns`；共享有效释放 `r=(0,0)` 时均为 `12 ns`。`U=INT64_MAX−1, d=(1,1)` 即使通过相邻守卫也超界。`src/engine/core/graph/projection.cpp:105–119` 区分工作与 `Order`，`src/engine/core/serving/execution/timeline.cpp:39–41` 已有受检时间加法。 | 依 Ruling 1 写明声明域、有效释放、无证保留、溢出拒绝和物理原语边界。列出同释放正例、异步反例、F04/F05 与保留 `dequeue` 空隙的判据。算术正例不得被当作跨输入生产证书。 |
| **MF-04 · 布局和模板引用** · **3/3 共识** · 已证实缺陷。`F-B03` 动作归属、`RC-03` | `global-blueprint.md:638,644,669–681`，`spec.md:21,24,27,33`。布局引用 `state_slot` 却未定义所属命名空间，Stage 1 多动作候选键缺可用的动作归属。两个模板可具有相同端口描述却不同的 `in → out` 可达性。`src/engine/core/templates/interface.cpp:32–59` 的组合器消费该关系，`selection.cpp:250–275` 的基线路径也没有选择前的 `InterfaceId` 输入。 | 规定动作归属、状态槽、边界别名与可达性如何编码及进入摘要。明确 `InterfaceId` 的生产者，或先按动作分桶再验接口。用不同因果关系、缺失状态槽和闭合重绑定构造判例。`map_members` 的详细 IR 纳入 SI-06。 |
| **MF-05 · 宿主运行 ABI 和 CPU 门环境** · **3/3 共识，链接路线有异议** · 已证实当前环境断层，目标制品未验证。`A-03`、`F-B01` | `global-blueprint.md:437,504,607,823,850`，`spec.md:16,62`。旧 `build/large-scale-scheduler-preparation/prologue` 的 `readelf` 显示 `GLIBC_2.38`、`GLIBCXX_3.4.29/31/32` 和 `libcrypto.so.3`。宿主缺这些依赖，`src/engine/CMakeLists.txt:2,53` 当前链接 `OpenSSL::Crypto`，`pyproject.toml:8` 要求 Python ≥3.10。 | 依 Ruling 2 固定目标宿主 ABI、C++23 `<expected>` 构建路径、依赖来源和 Python 验证环境。收据记录工具链、制品验收命令和目标机符号检查条件。目标 ELF 实际 smoke 归实施门。 |
| **MF-06 · 常驻作业、Worker 和页状态契约** · **3/3 共识，线协议实现有异议** · 已证实缺陷。`A-06` 所有权、`F-B06`、`F-B10` 语义、`RC-04/05/13` | `global-blueprint.md:685–694,713–726,741–757,819`，`spec.md:32,38–41,60`。SGLang `control/broker.py:231,248` 的静止信号由 `src/engine/core/serving/controller/native.cpp:142–149` 消费，L585 存在 null 成功回复。`src/engine/tools/serving.cpp:73–76` 有 reset 确认。`src/engine/core/serving/resources/kv_pool.cpp:62–66,148–152` 证明分配期自动排序和按策略返还。另有必填 `result_path` 与零配额成功冲突，`poll_margins` 缺载体。 | 在蓝图与向量中冻结 `waiting/quiescent`、reset/teardown、unit 成功体、错误外层、资源 RPC、`transport.post`、集合通信许可词表及 `DeferredSorted` 转换。规定零配额成功／超限、取消和报告载体。冻结瞬时及终止计数口径，保留管理与 Worker 两条责任边界。 |
| **MF-07 · 时钟域和外包络证据** · **3/3 共识，短时长证据条件有异议** · 已证实键缺失，界证据欠规格。`F-B05`、`RC-06` | `global-blueprint.md:766,768–770,841`，`spec.md:44–45,62`。两个域同 epoch、同计数窗口 `[0,2]`，中点可分别为 `1 ns` 和 `2 ns`。`50` 在真实区间 `[0,100]` 和声称区间 `[40,60]` 内，可行点无法认证外界。`src/python/prologue/verification/core/source_clock.py:189–194,203,418–448` 分别展示单段外界与共享可行实现两类工作。 | `segments` 采用完整时钟域键。明确采用精确极值、经核验证书或等价独立证据验界。规定越窗和无法认证时拒绝，持续时间非负，同线程 CPU 差及何时可用差分速率。保留驱动计时未覆盖的能力边界。 |
| **MF-08 · 物理成本身份和联合有效域** · **3/3 共识，认证算法有异议** · 已证实字段冲突。`A-02`、`A-08②`、`F-B04`、`RC-07` | `global-blueprint.md:689,784,788–789,795–801`，`spec.md:52–57`。L801 查不存在的 `signature.axes`，`domain_predicates` 和系数对应关系未闭合。`src/engine/core/performance/work_features.cpp:96–116` 逐成员累加；现有 double 入口会合并 `2^53` 与 `2^53+1`。Gemini B 的纠偏复算通过：16 个 `q_i=1,c_i=0` 得 `Q=P=16`，`2P=32<Q(Q+1)=272`。上一轮 Codex 把单成员公式用于整批的表述据此更正。 | 冻结 `WorkKey.declared_axes` 的唯一推导、系数映射、封闭谓词、受检求值及影响成本的通信参与规模／互连键。用可实现二维域、非法盒角、三角外点和相邻大整数作向量。批级规则使用 `P=Σ_i[q_i c_i+q_i(q_i+1)/2]`；`P≥Q` 只是必要下界。保留无联合证据时的 `exact_points`。 |
| **MF-09 · 计时样本的独立生产与 join** · **3/3 共识，宿主对应证据有异议** · 高危契约缺口。`A-05`、`A-07` 计时入口、`RC-09` | `global-blueprint.md:638,776–780,784,832–833`，`spec.md:47–48,52,61`。SGLang `observation/host_timing.py:79–107` 的位置、输入和区间无法单独证明完整 `LayoutId`。空成员动作同父槽发生一次缺漏即可使 `occurrence` 错位。`observation/probes/batch_timing.py:75–81` 当前借用 `latency-only` 入口。 | 依 Ruling 3 区分物理签名直出与确实依赖结构对应的计时。对后者写明可独立取得的见证、失配拒绝和固定批正例。明确每类样本的真实时长来源及资格。 |
| **MF-10 · 结构／价格缺口向直驱采集的交接** · **3/3 共识** · 已证实缺陷。`RC-08`，A、B Round 2 均确认 | `global-blueprint.md:718,726,827–835`，`spec.md:38–39,61`。模板未命中时可能没有 `work_point`，Stage 6 仍需要 `abi_id`、成员、页、mask 与拓扑。基线模板缺口和成本缺口已分别保存不同证据。见 `src/engine/core/templates/selection.cpp:264–287`、`src/engine/core/serving/service_times.cpp:42–50`。 | 定义带标签的两类缺口、字段生产者及可空条件。能表达“未生成模板”和同聚合量但页几何不同的输入，保持当前 operand 有界。 |
| **MF-11 · 真值封条、隔离和报告范围** · **3/3 共识，观测手段有异议** · 已证实证据边界缺口。`F-B09` 冷编译、`RC-10` | `global-blueprint.md:772,778,812,843–846`，`spec.md:49,62`。端点时间相同的两次运行可有不同调度，`src/python/prologue/verification/autonomous/schedule.py:60` 依赖独立轨迹。`example/coarse_graph/holdout.py:71–106` 已有先封后采门。现有编译特化观测经 SGLang `observation/plugin.py:34–36` 和 Ascend `runtime/profiling.py:132–150` 启动。 | 真值启动门验证并绑定既有 seal，清单保留该身份。先有真值、seal 错配及训练读入均有负向判据。区分首个可观测差异和需要独立结构证据的调度分叉。冷编译不可认证时标失格或未证实。 |
| **MF-12 · 不可变发布摘要的反向依赖** · **2/3 多数，保留 Codex 异议** · 已证实条件性设计缺陷。`RC-14` 的摘要部分，A、B Round 2 提请升格 | `global-blueprint.md:620,808,815,817,843`，`spec.md:60,62`。若 `verification_ids` 纳入同一最终 `release_id` 的验证证明，发布须等证明、证明须等发布，依赖图无拓扑顺序。此条件可复算。基线 `src/python/prologue/host/libraries/store.py:66,82–84` 用 UUID，`src/python/prologue/verification/autonomous/seal.py:17–25` 另固定资产摘要。因此这是目标契约风险。外置证明也应处于被绑定的资产摘要集合之外。 | 给出执行 ID 的预映像、允许的前置证据和发布后证明的归属。提供一份可拓扑构造的正例，以及拒绝把同包证明放回预映像的反例。保留四级清单。跨卷和回收根转 SI-04。 |

表中 `host/`、`verification/` 等 Python 短路径相对于 `src/python/prologue/`。SGLang 与 Ascend 的短路径分别位于对应的 `integrations/frameworks/sglang/` 和 `integrations/platforms/ascend/` 下。

### Should Improve

| 编号与映射 | 锚点与落点 |
|---|---|
| **SI-01 · 严格 codec** · `F-B07`、`RC-11` | `global-blueprint.md:609,615–618,634`，`spec.md:19–20`。Stage 1 验证重键、下溢、越界整数、嵌入 NUL 和借用生命周期。`YYJSON_READ_NUMBER_AS_RAW` 可保留 token，仍需独立查重；Schubfach 是可复用后端。 |
| **SI-02 · 管理作业参数简化** · `A-06` | `global-blueprint.md:18,690–692,717–718`，`spec.md:32,38`。核心管理语义和框架 profile 分离，优先按 `kind` 写明入参。第五码点或离线入口须有独立收益。 |
| **SI-03 · 有界推进、轮询与退出** · `F-B02` 硬杀、`F-B06` 优化、`RC-12/13/15` | `global-blueprint.md:656–662,745–757,821`，`spec.md:29,40–41,60`。实施门补同纳秒新 ID 连续派生、租约取消、单候选最近未命中、整数边界和父进程先超时。核对 `src/python/prologue/host/runtime/limits.py:88–111` 及 SGLang `observation/native_session.py:501–512`。 |
| **SI-04 · CAS 跨卷与回收根** · `RC-14` 其余部分、B Round 2 `MF-07` 附带项 | `global-blueprint.md:611,808–819`，`spec.md:60`。在目标目录暂存后发布，验证跨卷 `EXDEV`、目录同步和正在运行的作业固定引用。 |
| **SI-05 · 名义干跑覆盖** · `F-B09` | `global-blueprint.md:718,844`，`spec.md:62`。保留三种覆盖分母，增加显式压力输入和实际分支见证。稀疏示例中 `20 µs` 比 `10 ms` 到达间隔短 500 倍，报告须显露未触及的压力分支。 |
| **SI-06 · 模板 IR 与模块职责清理** · `A-07`、`A-08①`、`F-B08` | `global-blueprint.md:68,189,243,318–319,333,671–704,835`，`spec.md:33–34,61`。Stage 2 定义 `map_members`、`K=0`、归约和可证明的 Guard 片段。固定 revision 下验证普通 PP、PD prefill、PD decode 的空槽／async-depth。以物理证据决定 `pages.free` 空／非空是否真是不同原语。修正 `staging.py` 等职责描述，明确 `execute/instantiate` 的去向以及 `host/acquisition/costs.py` 的去重，不凭静态调用次数裁撤公开入口。 |

### Nice to Have

| 编号与映射 | 落点 |
|---|---|
| **NH-01 · 源码锚点精度** · `RC-16` | 双表示指向 `src/engine/core/contracts/json_io.cpp:138–156`，取模指向 `trace_store.py:227`，浮点收缩选项指向 `src/engine/CMakeLists.txt:52`。 |
| **NH-02 · 集合通信展示拼写** · `F-B10` | 统一 §4.2、§6.1 的名称显示。支持和拒绝条件由 MF-06 锁定。 |

### Leave Alone

| 编号与映射 | 保留范围 |
|---|---|
| **LA-01 · 进程隔离** · `RC-17` | 保留原生控制与 C++ 引擎分进程。统一协议在既有隔离内实现。 |
| **LA-02 · 无证据的价格拒绝边界** · `RC-18` | 保留 0D 特例、动态单点锁定及联合域证据不足时的 `exact_points`。 |
| **LA-03 · 已核验基础与证据路径** · `F-B02` 附带项、B Round 2 `LA-03`、三方共同基线 | 保留 370 项清单、Canonical Digest v2 可读十进制向量、先封后采架构，以及 `ProfileWindow.replay` 的独立分窗证据目录语义。 |

## 四、保留分歧与少数派异议备忘录

| 议题 | 各方证据、保留意见及裁决影响 |
|---|---|
| **发布摘要环定级** | **Gemini A、B** 认为 RC-14 的环是 Stage 0 必须清除的构造依赖，要求发布后收据外置。**Codex Round 2** 将 RC-14 列为 Should Improve，因为 L815/L843 没规定 `verification_ids` 必收同包的事后证明。本报告按多数将 **字段归属未冻结** 升为 MF-12。可确认的结论是同包证明回指自身时无发布拓扑顺序，前置独立证据可以保留。现有 `ReleaseBundle` 的实现缺陷、SHA-256 固定点不存在、全部验证子命令都必绑最终 ID，均未由这些证据推出。 |
| **Max-Plus 适用域、溢出和测试** | **Gemini A、B** 倾向把 Stage 1 零误差约简严格限于封闭 Host 和同释出原语，其他区间选择受控 `L8` 近似或定价后证书，并把溢出语义同列 Must Fix。**Codex** 保留任何有独立可证声明保证的无损区间，主张默认保留无证原图，溢出、全图和多 lane 实测放实施门。本报告采用无证保留，并把拒绝语义写入 MF-03，具体测试归 SI-03。 |
| **宿主 ABI 与加密依赖** | **Gemini A、B** 主张去除唯一 SHA-256 调用带来的 OpenSSL 动态依赖，并选静态链接或 ≤2.34 sysroot。**Codex** 反对把手写 SHA-256 或全静态设为必改，要求实际 ELF 依赖满足目标宿主。旧 ELF 的确不兼容，新 ELF 尚无符号表。Ruling 2 选择目标和构建约束，具体链接与加密后端保留两种路径。 |
| **二维有效域** | **Gemini A、B** 多数推荐拟合期精确低维凸包、有限半空间和具名物理谓词。**Codex** 认为已有可行盒与可认证子域足够确定阶段验收，保留对强制凸包、固定面数和未经检查的 `i128` 的异议。**Gemini B** 另证伪批级三角下界，这是联合必采纠偏。盒角是 L801 示例，部分盒失败不能推出全部二维域被封杀。 |
| **`timing` 布局与宿主对应证据** | **Gemini A、B** 主张物理样本直接记录键和几何，宿主复合量用开环轻量见证，删除全图 `layout_id` 硬要求。**Codex** 同意直出，保留在确实需要且可独立取得时使用布局见证的选项，缺证失格。共同门禁是路径必须能独立生产自己的证据。 |
| **四操作、`expand_action` 与共享文件** | **Gemini A** 曾提出独立极简 RPC 或离线 CLI，A、B Round 2 一致要求清除哑字段、分离核心管理语义与 SGLang 词表。**Codex** 选择四操作与带标签的 `run_job`，并反对强制第五操作。A 明确反对把完整逐字段 Schema 塞进 `sglang_contract.json`。本报告用蓝图和向量冻结必要形状，维持双真源，参数包装方式留 SI-02。 |
| **作业复用、终止与 `EvidenceGap` 定级** | **B** 把同纳秒活锁防护并入协议 Must Fix，**A、Codex** 把具体进展检查列为实施门。A、B 倾向 `poll/epoll` 和明确 reset 码，Codex 接受有界独立管理读取和等价诊断。`control_reset_error` 未出现在当前 `src/` 基线，无需复刻拼写。`EvidenceGap` 三方都列 Must Fix，A、B 与 serving 合并，Codex 独立列项。联合将其单列 MF-10，以便分别核对协议与采集交接。 |
| **时钟外包络与短时长** | 三方同意单独的 primal 可行解不足。**A、B** 强调对偶／链式极值和短时长紧界，**Codex** 要求只有认证了真实差分速率时才采用相应紧界。`[-9000,11000] ns` 是端点误差示例，`[999,1001] ns` 依赖 50 ppm 实际差分速率假设。联合保留证据条件，具体证明算法可替换。 |
| **`latency-only` 与名义压力** | **A、B** 建议缓存快照与可配置名义步长／到达压缩。**Codex** 主张磁盘快照只有经资格证明才可用，默认 `1ns` 可保留并以明确压力输入补覆盖。封存顺序、用途隔离和差异报告边界入 MF-11；外部观测手段和压力开关无需在 Stage 0 写死。 |
| **模板、Guard 和旧 CLI 最小性** | **A、B** 将 `map_members` 细化与 Guard 可证明片段列为 Should Improve，**Codex** 曾纳入模板阻塞。多数把详细 IR 留 SI-06，MF-04 仍关闭当前必需引用的缺口。A、B 倾向清退 `execute/instantiate`，Codex 指出 `docs/design/development.md:67–70` 仍描述公开用途。`work-identities` 的三处活跃调用须迁移，其余命令是否退场需逐一裁定。 |

Gemini A 提出的净增 `<150` 行保留为压缩建议。封板按契约闭合、可核验和无重复机制判断。

## 五、全量 36 项 Round 1 发现追溯矩阵

`MF`、`SI`、`NH`、`LA` 分别对应四级处置。表内每个原始编号只列一次，复合发现保留所有有效子项。

| Gemini A · 8 项 | 联合编号 | Gemini B · 10 项 | 联合编号 | Codex · 18 项 | 联合编号 |
|---|---|---|---|---|---|
| `A-01` | MF-03 | `F-B01` | MF-05 | `RC-01` | MF-01 |
| `A-02` | MF-08 | `F-B02` | MF-02、SI-03、LA-03 | `RC-02` | MF-02 |
| `A-03` | MF-05 | `F-B03` | MF-03、MF-04、SI-03 | `RC-03` | MF-04 |
| `A-04` | MF-01、MF-02 | `F-B04` | MF-08 | `RC-04` | MF-06 |
| `A-05` | MF-09 | `F-B05` | MF-07 | `RC-05` | MF-06 |
| `A-06` | MF-06、SI-02 | `F-B06` | MF-06、SI-03 | `RC-06` | MF-07 |
| `A-07` | MF-01、MF-02、MF-09、SI-06 | `F-B07` | SI-01 | `RC-07` | MF-08 |
| `A-08` | MF-08、SI-06 | `F-B08` | MF-04、SI-06 | `RC-08` | MF-10 |
| | | `F-B09` | MF-11、SI-05 | `RC-09` | MF-09 |
| | | `F-B10` | MF-06、NH-02 | `RC-10` | MF-11 |
| | | | | `RC-11` | SI-01 |
| | | | | `RC-12` | MF-03、SI-03 |
| | | | | `RC-13` | MF-06、SI-03 |
| | | | | `RC-14` | MF-12、SI-04 |
| | | | | `RC-15` | SI-03 |
| | | | | `RC-16` | NH-01 |
| | | | | `RC-17` | LA-01 |
| | | | | `RC-18` | LA-02 |

Round 2 交叉编号也全部保留。以下左侧为各报告自己的编号。

| 来源 | Round 2 编号 → 联合编号 |
|---|---|
| **Gemini A** | `MF-1` → MF-01/02；`MF-2` → MF-05；`MF-3` → MF-03/04、SI-03；`MF-4` → MF-08；`MF-5` → MF-09；`MF-6` → MF-07；`MF-7` → MF-04/06/10；`MF-8` → MF-11/12。`SI-1` → MF-06、SI-02；`SI-2` → MF-01/02/09、SI-06；`SI-3` → SI-01；`SI-4` → SI-06；`SI-5` → MF-06/11、SI-03/05；`SI-6` → SI-03/04。`NH-1..3` 依次 → NH-01、NH-02、MF-08。`LA-1..2` → LA-01/02。 |
| **Gemini B** | `MF-01` → MF-05；`MF-02` → MF-03/04、SI-03；`MF-03` → MF-08；`MF-04` → MF-01/02；`MF-05` → MF-07/09；`MF-06` → MF-04/06/10、SI-03；`MF-07` → MF-11/12、SI-04。`SI-01` → SI-01；`SI-02` → MF-06、SI-02；`SI-03` → SI-06；`SI-04` → MF-11、SI-05；`SI-05` → MF-01、SI-03/06。`NH-01..02` → NH-01/02。`LA-01..03` → LA-01/02/03。批级 Attention 新反例归 MF-08；`RC-14` 升格归 MF-12。 |
| **Codex** | `U-01..11` 依次 → MF-01、MF-02、MF-03、MF-04、MF-05、MF-06、MF-07、MF-08、MF-09、MF-10、MF-11。`U-12` → SI-01；`U-13` → SI-03；`U-14` → MF-12、SI-04；`U-15` → SI-05；`U-16` → SI-06；`U-17` → NH-01/02；`U-18` → LA-01/02/03。 |

## 六、`builder-codex` 返工修订与复审放行检查单

- [ ] **契约基线** — `coordinator` 的 Ruling 1–3 已可引用，蓝图、`spec.md` 与收据引用同一最终版本和锚点。
- [ ] **MF-01／02** — 交接表可按阶段追踪每个变更的生产者、消费者、删除项和验收点。逐文件复核保留 `WorkEvidence`，并追到 `LocalWorkerBinding`、PD prebuilt、`work-identities`、Python trace reader 和两个 `PredictionProcess` 消费者的明确去向。
- [ ] **MF-03／04** — 设计样例同时覆盖同有效释放、`15/12 ns` 异步反例、F04/F05、越界时间和零价 `Order`。读者可追踪候选动作、状态槽、接口别名及可达性，非法引用有确定结果。
- [ ] **MF-05** — 记录目标架构和 ABI 上限、固定 C++23 工具链、Python 环境、验证依赖与制品 smoke 命令。旧 ELF 的失配证据与目标制品后续验收分别登记。
- [ ] **MF-06** — 黄金向量可区分空 turn 的两种状态、正常 reset 和 reset 失败、unit 成功与错误、零配额成功与超限、`DeferredSorted` 分配及取消后的终态。轮询结果载体和计数口径唯一。
- [ ] **MF-07／08** — 不同 `clock_domain` 使用同 epoch 的样例可独立解码；虚假窄界被拒。物理向量覆盖合法 `Q=P=16` 多成员批、合法二维子域、非法盒角、三角外点和相邻大整数。
- [ ] **MF-09／10** — 直驱样本有可审计的计时来源和独立物理身份；需要 join 的样本有正例及空成员错位反例。模板不存在时仍可表示采集需求，两个同矩异几何的成员向量仍可区分。
- [ ] **MF-11／12** — 有一条可拓扑排序的发布、封条、真值和证明链。已有真值、seal 错配、用途串线和同包摘要回边均有拒绝判据。报告标明端点证据能支持的结论。
- [ ] **收据复查** — 重跑路径、清单、行号和跟踪差异核验，覆盖 **36/36** 条 Round 1 映射及全部 Round 2 升格项。收据区分已运行的检查和阶段实施才可运行的验收。
- [ ] **放行** — 三方针对修订复审，`Must Fix = 0`、无悬空消费者、无双轨补丁残留，且本阶段证据齐全后，交 `coordinator` 签发 `verdict.md`。[封板规则](/home/prologue/docs/multi-agent-worflow-20261130/charter.md:44)

本报告按只读要求在此交付。目标 Release、镜像、wheel 和真机性能尚未实测，历史性能比例未作为封板指标。
