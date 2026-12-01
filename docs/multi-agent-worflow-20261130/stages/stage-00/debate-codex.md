# Stage 0 Round 2 对抗复核 · `debate-codex.md`

## 一、辩论总览与定级校准

**建议 Stage 0 暂缓封板。** 三方的 **36 个问题编号**归并为 **18 个根因**，其中 **11 项 Must Fix、5 项 Should Improve、1 项 Nice to Have、1 项 Leave Alone**。封板前需要修订公开契约、阶段交接和删除闭包。后续阶段的具体实现和运行证据按各自门禁验收。

完整通读了三份 Round 1 报告，对照了 `4bd4bca` 的源码、蓝图、执行契约和命题。受审源码与指定提交一致。独立复核了两份同行报告中可抽取的 95 处直接或简写锚点，其中一处 `resources.py:174` 根据上下文定位到 SGLang `shared/resources.py`。逐项复算了粗化、物理域、时钟区间和轮询反例，重新编译仓内 `yyjson` 做了内存解码实验，并用 `readelf` 核对了现有 ELF 的实际依赖。定级按审查契约第 264–267 行执行。[Gemini A 报告](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r1-gemini-a.md) · [Gemini B 报告](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r1-gemini-b.md) · [Codex 报告](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r1-codex.md) · [全局蓝图](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md) · [执行契约](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/spec.md) · [命题](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/mandate.md) · [定级规则](/home/prologue/docs/review-contract.md:264)

Round 1 漏判了三个实际阻塞点。**粗化守卫成立时保时，但旧式异步拓扑缺少证明该守卫的输入。** **实际宿主机与旧 Release 的 ABI 冲突已经实证，目标工具链仍缺一条明确可执行的交接。** **Stage 2 提前换成本目录会打断旧读者，裁撤 scheduler 路径也漏了工作者初始化与 PD prebuilt 的活跃入口。** 同时采纳同行补出的时钟外包络证据、Broker 静止边界和 `DeferredSorted` 状态转换。

三条扩大判断经反例收窄。普通异步拓扑无法给出无条件时序证明，共享**有效释放事件**的正例仍成立。部分外接盒角物理不可达，仍存在可行的二维盒和非矩形子域。宿主探测证实旧 ELF 不兼容，尚未构建的目标 ELF 需要按实际符号表裁定。三处均保留对应的最小封板修正。

## 二、`review-r1-gemini-a.md` 逐条回应

| 编号 | 立场与定级 | 独立核查、反例与裁决 |
|---|---|---|
| **A-01** | **部分采纳并校准 · Must Fix · U-03** | `global-blueprint.md:644,648,650–658,784` 和 `spec.md:25–29` 要求守卫对声明域成立，同时保持物理工作边界。独立递推 `r=(0,5), d=(2,10), U=0` 得到 `15 ns`，首末约简为 `12 ns`。`r=(0,0)` 时两者均为 `12 ns`。跨线程因果下界本身不提供所需上界，外层同锚也不等于内层有效释放相同。独立秩序边与载荷工作已在 `src/engine/core/graph/projection.cpp:105–119` 区分。保留已证书的零误差约简和未证区间的原形。禁止把碰巧相邻的异构操作注册为复合价目。`dequeue` 空隙规则可通过保留原边满足。历史 `76.6%–84.8%` 是原报告的模型数构成，不能作为本阶段压缩率门槛。见 `overview-2026-11-30-2110.md:129`。 |
| **A-02** | **归并同类根因 · Must Fix · U-08** | `global-blueprint.md:689,784,788–789,795,799,801` 与 `spec.md:52–57` 确认轴归属、系数映射和谓词求值缺口。`(4096,1)` 违反注意力配对下界，MoE 的 `(100,10)` 与 `(10,300)` 在 `B=3` 时也确实不可能。但注意力 `q∈{1,3}, p∈{9,15}` 四角都可由合法整数上下文产生，内部也有 `(2,11)`。MoE 的 `m∈{2,4}, s∈{4,6}` 四角均可构造。L801 的盒角只是例子。采纳可认证子域和具名谓词，拒绝强制通用凸包或无条件声称 `i128` 不溢出。 |
| **A-03** | **部分采纳并校准 · Must Fix · U-05** | `global-blueprint.md:437,504,823,850`、`spec.md:16,62`、`build-receipt.md:85`。复测宿主为 openEuler 22.03 aarch64，glibc `2.34`、`GLIBCXX_3.4.28`、`libcrypto.so.1.1`、GCC `10.3.1`。旧 `build/large-scale-scheduler-preparation/prologue` 确需 `GLIBC_2.38`、`GLIBCXX_3.4.29/31/32` 和 `libcrypto.so.3`。`src/engine/CMakeLists.txt:2,53` 与 `src/engine/core/contracts/json_io.cpp:159–161` 确认当前加密依赖。L823 已要求真正核对宿主，缺的是可用目标 ABI 和固定构建路径。修订为按实际目标 ABI 构建和验收。无需以手写 SHA-256、全静态链接或新运行镜像作为封板条件。 |
| **A-04** | **完全支持并强化 · Must Fix · U-01、U-02** | **①** `global-blueprint.md:276–280,305,312,315` 把宿主 recipe 与设备执行指向同一目标。`observation/model_samples.py:11–27` 顶层导入 Torch，宿主解释器无 Torch 或 SGLang，`docker/images/sglang/Dockerfile:43–61` 当前只装运行侧子集。保留两侧的导入边界，具体文件名由实施决定。**②** L197、689、857 的 v2 表若先落地，`host/performance/registry.py:125–140` 查 `bounded_curve` 会得到 `KeyError`。C++ `src/engine/core/performance/service_model.cpp:127–133` 对依赖目录的旧模型也会拒绝。**③** L210、619、856 的摘要排期确有缺口。`git grep -lF 'nlohmann::json' -- src/engine` 得 **71/94**，原报 69 的口径未复现。关键依赖确在 `json_io.hpp:22,38–39`、`graph/types.hpp:142–143`、`graph/graph.hpp:104` 和 CMake L1、53。**④** `acquisition/recipes/scheduler.py:21–106,432` 的 `LocalWorkerBinding`、`acquisition/target.py:66`、`acquisition/contracts.py:140`、`host/libraries/templates.py:42` 以及 `observation/probes/scheduler.py:70–90` 均为真实链路。须明确 `initialize_workers` 和 PD prebuilt 的承接或端到端裁撤。各 Python 短路径位于 `src/python/prologue/` 下相应子包。 |
| **A-05** | **归并同类根因 · Must Fix · U-09** | `global-blueprint.md:638,776–780,784` 与 `spec.md:47–48,61` 确认单一精确 join 的证据缺口。`src/python/prologue/integrations/frameworks/sglang/observation/host_timing.py:79–107` 记录调用位置、输入与时段，无法由这些字段重建完整布局。`occurrence` 有父槽和位点上下文，和全局序号不同，但对成员向量为空、同槽中少一次调用的两轮记录仍会错位。将可独立证明的物理样本直接绑定签名与几何。仅在计价确实依赖结构对应时要求独立身份见证。轻量硬件定时的可用性按 ABI 资格验证。 |
| **A-06** | **部分采纳并校准 · U-06** | `global-blueprint.md:18,690–692,717–724` 与 `spec.md:32,38`。基线 `src/engine/core/serving/controller/control_peer.hpp:8–12` 的控制端口不引用 SGLang 类型。作业管理的生命期应由核心所有，框架词表作为所选 profile 经握手传递。保留 `run_job(kind=expand_action)`，用按 `kind` 约束的入参表达，独立 RPC 和第三份共享文件没有封板必要。管理与 Worker 的所有权、必填字段及失败规则归 U-06，消除哑字段是同一修订的简化选项。 |
| **A-07** | **部分采纳并校准 · Should Improve · U-16，活链归 U-01、U-09** | `global-blueprint.md:189,243,318–319,333,835` 的职责描述确有偏差。`observation/staging.py:36` 经 Ascend `backend.py:65–68` 调用权重搬移，`observation/probes/batch_timing.py:75–81` 确实借 `latency-only` 启动。保留单卡本地能力的同时厘清模拟部分的去向。`src/engine/tools/commands.cpp:341,349–350` 的三个命令都已注册，`docs/design/development.md:67–70` 明示 `instantiate/execute` 用途。未找到仓内自动调用不足以判定公开命令可删。`work-identities` 则有 `host/acquisition/costs.py:212`、`production.py:224`、`acquisition/readback.py:68` 三处活跃调用，须与 Stage 5 价格接口同步迁移。 |
| **A-08** | **归并同类根因 · U-08、U-16** | `global-blueprint.md:68,702,784,799,801` 与 `spec.md:34,52–57`。`third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:261–272` 确实显式拼接目标张量，适配器 `shared/resources.py:174–189` 确实据目标空状态选支。源码可证调用形状，Ascend 实际 kernel 差异待实测。保留 L702 的物理证据例外，统一 L68 表述即可。轴由物理键和目录唯一确定属于 U-08，任意调用者填子集会分裂成本身份。 |

## 三、`review-r1-gemini-b.md` 逐条回应

| 编号 | 立场与定级 | 独立核查、反例与裁决 |
|---|---|---|
| **F-B01** | **归并同类根因 · Must Fix · U-05** | A-03 的 ELF、库和宿主证据全部复现。系统 Python 为 `3.9.9`，缺 `scipy`、`sympy`，直接导入 `prologue.common.io` 复现联合注解 `TypeError`。`pyproject.toml:8` 明确要求 ≥3.10，独立时钟求解在 `src/python/prologue/verification/core/source_clock.py:384–386` 导入两库。GCC 的 `-std=c++23` 探针失败，Clang `-std=c++2b` 下缺 `<expected>`。`global-blueprint.md:504,607,823,850,856,861` 需要锁定可用的 CPU 门运行环境。`std::expected` 本身不能推导特定 `GLIBCXX` 版本需求。 |
| **F-B02** | **完全支持并强化 · Must Fix · U-02，附带项分流** | `global-blueprint.md:353,356,497,510–520` 与 `spec.md:13,62` 确认整文件裁决错误。`reference/work_evidence.py:25,37` 的 `WorkEvidence` 被 `reference/checks.py:5,12` 继承，经 `ascend/backend.py:81` 和 `verification/core/adapters.py:35` 进入 `verification/core/source.py:432–435`。只裁撤 `HostReplay` 与回放职责。`verification/structure/compare_actions.py:12,76` 消费仍被保留的 Python 比较类，迁移时要联测，该导入自身不会因删除 C++ 二进制立即失效。`native_session.py:507` 是进程组硬杀，归 U-13。`common/observation.py:431–435` 的 `ProfileWindow.replay` 选择证据目录，归 U-18 保留。 |
| **F-B03** | **归并同类根因 · Must Fix · U-03、U-04** | `global-blueprint.md:14,638,640,644,650–660` 与 `spec.md:24–29`。独立复算 `15/12 ns` 和短 Decode `21/20 ns`。证书成立时，累加 `r_{i+1}−r_i≤d_i` 即得 `r_b≤r_a+Σd_i`，所以末项数值下界在该前提下冗余。外部因果边是否可删仍需独立审计。F04 数值可作测试，不能作跨输入的证书。L644 的多动作候选键确实缺 Stage 1 可用的动作归属，L638 只有外层 `action_id`。冻结投影期动作归属即可，跨运行身份仍可由 Stage 4 负责。 |
| **F-B04** | **部分采纳并校准 · Must Fix · U-08** | `global-blueprint.md:689,784,788–789,795–801` 与 `spec.md:52–57`。报告所举两组不可达盒角成立，“封杀全部二维域”被 A-02 的可行盒反例推翻。注意力应使用更强的 `$p\ge q(q+1)/2$` 及实际整数几何。两端需约定具名谓词、系数与 `WorkKey.declared_axes`。原生组已经带成员列表，见 `src/engine/core/graph/types.hpp:59–62`、`types.cpp:263,282`。成本身份须保留影响价格的参与规模、拓扑或互连域，同时允许已证明等价的对称 rank 共享。独立复算 `3(2^63−1)^2>2^127−1`，通用三轴算术不能仅靠类型名承诺安全。 |
| **F-B05** | **完全支持核心项并校准范围 · Must Fix · U-07** | `global-blueprint.md:766,768–770,841`、`spec.md:44–45,62`。两个域同 epoch 和 `[0,2]` 计数窗口、斜率为 1 和 2，中点分别是 `1 ns` 和 `2 ns`，扁平 `segments` 无法归属。可行域 `[0,100]` 中的 `50` 不能证明声称的 `[40,60]`。L770 已写独立重算，需明确独立验证外包络的标准，支持精确极值或对偶证书。基线 `source_clock.py:189–194` 求单段外界，L203、418–448 构造共享可行实现，职责不同。短时长端点误差复算 `[-9000,11000] ns`，但 `[999,1001] ns` 需要 **50 ppm 是实际差分速率界**；仅约束端点斜率时不能套用。线程 CPU 差值同样只在同线程身份内成立。驱动覆盖按证据划定，保留 `native_calls.cpp:538–540` 已可定位的观察边。 |
| **F-B06** | **完全支持核心项并强化 · Must Fix · U-06，增强归 U-13** | `global-blueprint.md:690–692,718,722–726,741,745–757` 与 `spec.md:38–41`。`control/broker.py:209–248` 的 `waiting` 与 `src/engine/core/serving/controller/native.cpp:142–149` 的消费直接相连，`src/engine/tools/serving.cpp:73–76,197,242` 有 reset/close 边界。空 turn 需明确表示“已静止”或“仍可能到达调用”。资源 RPC 逐项对照 `src/engine/core/serving/resources/service.cpp:21–168`。当有序页 1、延迟页 2、请求 2 页时，`kv_pool.cpp:62–66` 会在分配中晋升并排序，L741 的“flush 才”会改变可见行为。L148–152 也确认返还目标按策略而异。复核 `poll=(2,7), ready=10` 得 `−8,−3`，同一候选与世代只留最近未命中即可维护极值，整体仍随活候选数增长。固定两个计数口径。双通道需要可取消与有界收尾，可由多路复用或独立管理读取实现。基线 `src/` 未找到 `control_reset_error`，无需复刻历史拼写。 |
| **F-B07** | **归并同类根因 · Should Improve · U-12** | `global-blueprint.md:609,615–618,634` 与 `spec.md:19–20`。仓内 `yyjson` 默认将 `1e-999` 和 `0e-999` 都读成 `0.0`，接受解码重键，也接受 `9223372036854775808` 为 uint。`YYJSON_READ_NUMBER_AS_RAW` 保留 token，但仍接受重复键。Python 默认同样会抹掉这一区别。严格拒绝语义已冻结，补生产 codec 的逐 token／逐对象验证即可。L617 已用数学规则和精确参照约束候选，因此可优先复用 vendored Schubfach，无需在 Stage 0 排除所有等价后端。见 `third_party/yyjson/yyjson.h:769` 与 `src/engine/core/contracts/json_io.cpp:28–45`。 |
| **F-B08** | **部分采纳并校准 · Must Fix 部分归 U-04，其余 U-16** | `global-blueprint.md:68,671–679,700–704` 与 `spec.md:33–34`。`map_members` 没有规定与模板图、子槽、归约和每成员引用的编码关系。基线 `src/engine/core/templates/instance.cpp:65–85` 只遍历已列出的子调用。应冻结这一小段 IR 接口。对有限 i64 域和有界、可求值谓词，穷举原则上可判定，实际可能不可行。发布契约需注明可证明片段和证明失败时的拒绝规则，优先级不能掩盖语义冲突。`pages.free` 的设备差异仍依实证。固定子模块的三个 PP 循环均在每槽调用 `recv_requests`，`scheduler_pp_mixin.py:101,235,381` 可作为无栈窥探候选锚；实际 launch 在条件分支，需覆盖空槽及 async depth，不能靠 launch 次数计槽。`docker/build_inference.sh:11–15` 确认子模块洁净约束。 |
| **F-B09** | **部分采纳并校准 · Should Improve · U-15，真值审计归 U-11** | `global-blueprint.md:718,772,778,844` 与 `spec.md:49,62`。假设 `200×100` 个 `1 ns` 工作，`20 µs` 确实比 `10 ms` 到达间隔短 500 倍，稀疏流可能完全错过压力分支。L844 已区分 `static_declared`、`nominal_dry_run_visited` 和 `modeled`，所以 `100%` 名义走通不能直接判为虚假覆盖。显式同时到达或满池小夹具和实际分支见证足以补验收，无需增设生产时间缩放开关。当前冷编译证据来自 `observation/plugin.py:34–36` 和 `ascend/runtime/profiling.py:132–150`，目标零插件模式必须声明可用的独立证据并对不可用情况失格。磁盘快照只有经资格证明后才足以承担该职责。 |
| **F-B10** | **部分采纳并校准 · U-06，纯拼写归 U-17** | `global-blueprint.md:690–694,772` 与 `spec.md:32,44–45`。C++ `src/engine/adapters/sglang/templates.cpp:25–30` 和 Python `ascend/host/services.py:104–105` 已有不同分类，`observation/communications.py:148–160` 也有自己的已观测集合。封闭词表须能把 Stage 4 的描述映射到已支持、待资格或明确拒绝的操作。`reduce` 与 `P2P` 仅出现在叙述中，并不能证明对应运行路径现已支持。统一显示拼写是非阻塞工作。 |

## 四、己方 `RC-01..RC-18` 复核

| 编号 | 复核与定级去向 |
|---|---|
| **RC-01** | **坚持并强化 → U-01。** 加入 A-04 实证的第 2 阶段成本目录断链和 C++ JSON 退场边界。保留 Stage 1 的 `context_value` 读者及 Stage 3 的两个 `PredictionProcess` 使用者。 |
| **RC-02** | **合并 → U-02。** F-B02 复核了独立验证断链，A-04 补出 `LocalWorkerBinding`、PD prebuilt 与宿主／worker 边界。 |
| **RC-03** | **坚持并强化 → U-04。** 保留 `state_slot`、接口可达性与选择前 `InterfaceId` 来源。吸收 F-B03 的图级动作归属和 F-B08 的 `map_members` 编码。 |
| **RC-04** | **合并 → U-06。** 保留实际 null 成功体和 `transport.post`，补齐静止、重置、资源 RPC 和状态转换。 |
| **RC-05** | **合并 → U-06。** 保留零配额成功且无已有结果的反例。将内联或只读结果的上限、诊断和轮询输出统一纳入作业协议。 |
| **RC-06** | **坚持并强化 → U-07。** 同域归属只是第一道门，新增外包络有效性与时长的证据条件。 |
| **RC-07** | **合并 → U-08。** 加入谓词、系数、通信身份及可实现非矩形子域。精确点仍以 `2^53` 与 `2^53+1` 检验整数身份。 |
| **RC-08** | **坚持 → U-10。** 三方其余发现未覆盖完整的缺口交接。模板未命中时 `work_point` 可能不存在，Stage 6 仍需保留可重现的当前 operand。 |
| **RC-09** | **合并并收窄 → U-09。** 阻塞点是强制 join 缺证据出口。无需先证明所有轻量计时都无法观察布局。 |
| **RC-10** | **拆分定级 → U-11。** 前置封条绑定、真值隔离和可报告范围是封板契约。具体如何从端点之外定位调度分叉属于附带能力，可在有独立证据时实现。 |
| **RC-11** | **维持 Should Improve → U-12。** 输入拒绝行为已定义，需防止实现默认接受重键与下溢。 |
| **RC-12** | **拆分 → U-03、U-13。** Round 1 验证了条件式公式，漏查了生产证书能否提供条件。证书范围进入 Must Fix，机器整数与多 lane 验收细节保留为改进。 |
| **RC-13** | **拆分 → U-06、U-13。** 作业可见性和同字段双义在协议阶段解决。零时进展检测、生命周期与有界状态的具体测试留实施门。 |
| **RC-14** | **维持 Should Improve → U-14。** 摘要循环取决于把引用最终包的证明放回包内，先明确身份归属。跨卷和回收根落实过程验收。 |
| **RC-15** | **维持 Should Improve → U-13。** L821 已约束外层宽限期，补测宿主监督与进程组的真实退出路径。 |
| **RC-16** | **维持 Nice to Have → U-17。** 保留三处锚点偏移的修正，文件存在性复核依然成立。 |
| **RC-17** | **坚持 Leave Alone → U-18。** 原生控制与 C++ 引擎的隔离仍有实际作用，单一协议可以在现有进程边界内完成。 |
| **RC-18** | **坚持 Leave Alone → U-18。** 真实 0D、动态单点和联合证据不足时退回精确点是必要语义。U-08 只补齐可靠扩大有效域所需的契约。 |

## 五、拟议统一根因与处置表

### Must Fix

| 根因 | 三方映射 | Stage 0 最小闭环与待裁决点 |
|---|---|---|
| **U-01 · 阶段交接断链** | A-04②③、A-07 `work-identities`、RC-01 | 逐阶段明确摘要、trace、共享目录、wheel 资源、`PredictionProcess` 和旧价格入口的生产者／消费者何时同批变更。Stage 2 同步迁成本目录读者，或推迟目录替换。两者择一。 |
| **U-02 · 删除闭包与宿主／worker 边界** | A-04①④、F-B02、RC-02 | 保留独立 `WorkEvidence`，明确 host pairing、`initialize_workers` 和 PD prebuilt 的可达后继。宿主启动与设备执行各有可独立导入的入口。保留职责无需先定文件名。 |
| **U-03 · 粗化证书与原子价格边界** | A-01、F-B03、RC-12 | 固定纯结构可证明的合并范围、无证保留原图和禁止按拓扑偶合拼价格。给出有效释放相同的正例和普通异步负例。更激进的约简只有在明确证书来源后才进入范围。 |
| **U-04 · 布局、模板与动作身份** | F-B03、F-B08、RC-03 | 冻结动作归属、`state_slot`、边界别名与可达性，以及 `InterfaceId` 和 `map_members` 的输入、引用、空成员和失败规则。未证互斥的非等价候选需要明确定义发布结果。 |
| **U-05 · 宿主 ABI 与 CPU 门环境** | A-03、F-B01 | 定案实际宿主的目标符号上限、固定 C++23 构建路径、Python ≥3.10 与验证依赖。在两个运行镜像之外可以有只产出制品的构建层。静态或动态链接由可复核的依赖方案决定。 |
| **U-06 · 常驻作业和 Worker 状态契约** | A-06、F-B06、F-B10、RC-04、RC-05、RC-13 | 定义管理和 Worker 的所有者、握手、静止、重置、取消和错误边界，锁住资源 RPC、`DeferredSorted`、零配额返回和轮询指标。保留四个管理操作即可。可取消行为和有界收尾是要求，`poll/epoll` 是实现选择。 |
| **U-07 · 时钟身份与外包络证据** | F-B05、RC-06 | 每段有完整时钟域键。可行点、保守界与紧界分别给出资格条件。持续时间单调性、差分速率适用条件及同线程 CPU 时间必须可验证。可选择独立精确极值或受检证书。 |
| **U-08 · 物理价格身份与联合有效域** | A-02、A-08②、F-B04、RC-07 | 固定 `WorkKey.declared_axes`、系数映射、谓词和受检求值。用一个可构造的 Attention 或 MoE 二维子域及一个越界点定义验收，明确影响价格的拓扑键与对称 rank。保留无证退回精确点的行为。 |
| **U-09 · 计时证据生产与 join** | A-05、A-07 计时入口、RC-09 | 规定独立直出的物理样本与确实需要结构对齐的样本各自的合格证据。必须能拒绝不可区分的空成员错位。完整 `LayoutId` 与实测硬件时长仅用于实际能产生证据的路径。 |
| **U-10 · 缺口到直驱采集的交接** | RC-08 | 区分结构与价格缺口，定义可空字段并保留完整当前成员、页、mask 和拓扑 operand。用未实例化模板和同矩异几何示例验收，避免重新引入历史调度树。 |
| **U-11 · 真值封条、资格与报告边界** | F-B09 冷编译、RC-10 | 规定真值采集绑定先前发布的 `PredictionSeal`，资格不可证时返回失格或未证实。端点数据只支持可观测差异。首个内部调度分叉需独立结构证据。 |

### Should Improve

| 根因 | 映射 | 实施门补充 |
|---|---|---|
| **U-12 · 严格 codec 的生产接入** | F-B07、RC-11 | 用仓内 `yyjson` 及 Python 对拍验证解码后重键、原始数值 token、NUL、下溢和借用视图生命周期。 |
| **U-13 · 有界推进、取消与收尾** | F-B02 硬杀、F-B06 轮询压缩、RC-12、RC-13、RC-15 | 用时间溢出、同刻无限派生、租约取消、父进程先超时等夹具验证行为。几个终止路径共用一个明确宽限期。 |
| **U-14 · 发布身份与 CAS 回收** | RC-14 | 独立于包摘要承载引用最终包的证明，验收目标卷暂存、`EXDEV`、崩溃后的目录同步和活作业回收根。 |
| **U-15 · 名义覆盖的解释** | F-B09 干跑 | 保留确定性 `1ns` 烟测，另用显式压力输入报告命中分支及实际并发。静态、名义和建模覆盖各报分母。 |
| **U-16 · 目录职责与 ABI 边界清理** | A-07、A-08①、F-B08 的 PP／allocator 部分 | 修正文档角色，保留可证的单卡边界。显式记录公开离线命令的去向。PP hook 和 allocator 物理差异由固定 revision 正反例验证。 |

### Nice to Have

| 根因 | 映射 | 修正 |
|---|---|---|
| **U-17 · 锚点与词表显示** | F-B10 拼写、RC-16 | 指向实际操作行，并统一说明中的连字符与下划线。实际协议词表仍由 U-06 负责。 |

### Leave Alone

| 根因 | 映射 | 保留范围 |
|---|---|---|
| **U-18 · 已成立的语义边界** | A-07 经核对的公开离线能力、F-B02 `ProfileWindow.replay`、RC-17、RC-18 | 保留原生控制进程隔离、单点锁定、证据不足回退精确点，以及与历史调度树无关的分窗证据目录。 |

**建议终审按 U-01 至 U-11 逐项闭环。** U-03 的可证明约简范围和 U-05 的目标宿主 ABI 涉及执行契约本身，应先由协调者定案。其余阻塞项至少需给出能够独立实现或拒绝的接口、一个对应反例和同批迁移责任。当前 `Must Fix = 11`，暂缓进入 Stage 1。[阶段终裁规则](/home/prologue/docs/multi-agent-worflow-20261130/charter.md:42)

本轮只读交付，未读取同行 Round 2 材料。目标 Release、wheel、运行镜像和真机资格尚未构建或实测，历史性能比例也未重新测量。
