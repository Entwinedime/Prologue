# Stage 0 独立盲审 · Round 1 · `reviewer-codex`

## 一、审查摘要与门控初判

**暂缓封板，退回蓝图修订。** 逐文件裁决覆盖率通过，五组规范摘要和粗化的单通道数学反例均可复算。阻塞项集中在跨阶段切换和跨层契约。按当前交接表执行，部分生产者会先于活跃消费者切换，部分必填字段也缺少可用的生产者或合法表示。

| Must Fix | Should Improve | Nice to Have | Leave Alone |
|---:|---:|---:|---:|
| **10** | **5** | **1** | **2** |

| 维度 | 初判 |
|---|---|
| D1 目标、D2 能力 | 原生控制、独立结构与物理定价的边界清楚。零配额执行、缺口直驱和独立验证的交接尚未闭合。 |
| D3 原理、D4 架构 | Max-Plus 充分条件成立，结构与价格分离方向合理。模板、时钟、IPC 和证据契约仍需明确字段的所有者与生命周期。 |
| D5 正确性、D6 实现 | 基线支持定位现存路径。目标协议、引用和拒绝规则存在下列反例，需在实施前定案。 |
| D7 运行属性、D8 演进 | 有界帧、流式输出和显式租约值得保留。阶段间消费者迁移、取消和回收尚需可执行门控。 |
| D9 证据 | 文件清单、摘要向量和有限穷举有独立证据。目标 Release、容器和端到端行为尚待实测。 |

完整通读了 [mandate.md，51 行](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/mandate.md)、[spec.md，76 行](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/spec.md)、[global-blueprint.md，864 行](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md) 和 [build-receipt.md，134 行](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/build-receipt.md)。

## 二、独立确定性核验记录

| 项目 | 结果 |
|---|---|
| Git 基线 | `HEAD` 为 `refactor/clean-architecture` 上的 `4bd4bca1aad8aa0ddfb5b59e276e63b1d349eb06`。受审范围内 `git diff`、`git diff --cached` 和仅跟踪文件的 `git status --short` 均空。`git ls-files` 与指定提交的清单一致。冻结档案的跟踪差异为空。按明确允许的路径查询未跟踪状态，得到收据所列的 13 份文档。现时状态可以复核，文件何时新增、收据时间和会话归属缺少独立历史证据。 |
| Chapter 2 文件裁决 | 七子树为 `94 + 13 + 1 + 224 + 9 + 9 + 7 = 357`。另有 8 个根文件及 5 个其他受控索引项，全部各有一项合法裁决。缺失、幽灵路径、重复和冲突均为 0。蓝图 `146,339` 字节，收据 `11,026` 字节。七章齐全。六份规划输入的字节数与物理行数复核一致，其中两个文件末行无换行符。 |
| 删除闭包 | 对 **27 个 `Delete` 文件项**做了文件名、全路径、相对导入和构建引用搜索，并对 **232 个 Python 文件**做 AST 检查。另交叉检索旧命令、类、镜像、探针、`replay` 字段、挂载和文档。存在活跃消费者及切换阶段缺口，见 RC-01、RC-02。`join-observation` 的活跃调用及 `prologue_local_graphs` 的 CMake 目标均属实。 |
| 锚点 | 蓝图 **237 处引用、119 个文件**全部可定位且行号有效。具体语义定位有偏移，见 RC-16。复跑收据中的规划锚点分类得到 `479 resolved`、`1 package-group`。该统计说明引用可消歧，不能替代语义核验。 |
| `yyjson` 与规范摘要 | 从仓内 `yyjson` **0.10.0** 源码重新编译到内存。独立重算 **5/5** 规范字节及 SHA-256，另比较 **122,486** 个有限 binary64 值，规范化后 **0** 差异。收据的 **116,312** 个样本对拍也复跑通过。默认解析接受解码后重复键，将 `1e-999` 读成 `0.0`，并可能把越界整数读成 unsigned 或 real。默认拒绝坏 UTF-8、孤立 surrogate、NaN/Inf 和 `1e309`。因此格式化对拍成立，严格输入还需要词法及对象校验。 |
| 粗化数学 | 复跑收据的 **8,960** 个固定释放时刻及细化用例。另以四种初始流占用枚举 **35,840** 个组合，受守卫的分段结果与逐项递推一致。F04 精确完成 `121 ns`，无守卫为 `102 ns`。F05 的 `c2 → X.start` 是整段外逃边。现有实测覆盖数学模型和边闭合样例，生产图改写尚无对应实现。 |
| 构建与卫生 | 基线 Ruff 通过。224 个 `prologue` 模块的顶层静态导入图无环，动态加载单独核验。SGLang gitlink 与子模块 `HEAD` 均为 `4e155ecc31af486c2878af4943a41c8378f69525`。默认 GCC 10.3.1 的浮点 `std::to_chars` 和本地 `std::expected` 编译探针均失败，Docker daemon 不可访问。CMake、wheel 和两个运行镜像的目标契约只做了静态核对。 |

## 三、根因归并问题清单

### Must Fix

**RC-01 · 交接表允许生产者先于活跃消费者切换**  
**已证实缺陷。** `global-blueprint.md:210,397,499,696,823,856–858`，`spec.md:5,16,19–21,32,38`。

Stage 1 在 `global-blueprint.md:611` 冻结 `context_def/context_ref`，Python 读者却列在 Stage 6。当前 `src/engine/tools/execution_trace.cpp:45` 发 `context_value`，`src/python/prologue/verification/engine.py:81–89` 识别该记录并解引用。Stage 3 删除 `PredictionProcess` 时，Stage 6 才主迁的 `src/python/prologue/verification/autonomous/autonomous.py:7,86` 和 `src/python/prologue/verification/structure/structure.py:12,53` 仍直接导入和构造它。Stage 3 的握手同样依赖双共享摘要，而两个镜像的 wheel 改造列在 Stage 6，当前镜像分别使用独立包描述和目录 `COPY`。见 `docker/images/sglang/Dockerfile:42`、`docker/images/control/Dockerfile:10`、`pyproject.toml:35`。

**修正。** 为 Stage 1–3 分别列出当阶段必须同步改的 Python 读写器、宿主与验证调用者，以及共享资源安装路径。每次切换用新生产者和实际消费者做一次安装后联通检查。

**RC-02 · Stage 4 的删除清单会切断独立来源检查和保留采样路径**  
**已证实缺陷。** `global-blueprint.md:273,314–317,353–356,497,500–501,859`，`spec.md:13,44,62`。

`work_evidence.py` 同时拥有 `HostReplay` 和仍由独立来源检查使用的 `WorkEvidence`。删除整文件会使 `checks.py:5,12` 的基类导入失败，进而切断 `verification/core/source.py:435` 的宿主 fence 核查。另一条活跃链是 `observation/probes/scheduler.py:46` 调用 `--local-host-pair`，其注册在 Stage 4 要删除的 `observation/probes/paired_host.py:11`，而 scheduler probe 保留到 Stage 6。`acquisition/recipes/scheduler.py:17` 也仍导入 Stage 4 删除的 `host_samples`。以上 Python 路径均位于 `src/python/prologue/` 下。

**修正。** 保留并提纯独立 `WorkEvidence`，只裁撤回放职责。Stage 4 明确切换或关闭仍调用配对探针的 recipe、注册和运行分支，同时移除相应 Docker、CLI 与文档入口。以 `verify source` 和保留采样路径分别做正向检查。

**RC-03 · `ActionLayout` 和模板 `Interface` 缺少有语义的引用目标**  
**已证实缺陷。** `global-blueprint.md:638,669–681`，`spec.md:21,24,33`。

`state_accesses` 引用 `state_slot`，但封闭布局里没有声明 state slot 的对象或外部命名空间。实际 KV 与 slot 访问需要验证池、切片和成员字段，见 `src/engine/core/graph/graph.cpp:435–452`。模板 `Interface` 也未明确编码边界别名和跨端口可达关系。给两个模板完全相同的 `in/out` 端口，一个有 `in → out`，另一个没有，按已列字段可以得到同一接口摘要，但当前组合器会消费 `call.contract.causality`。见 `src/engine/core/templates/interface.cpp:32–59`。此外，候选索引要求调用前已有 `InterfaceId`，当前选择路径从动作、条件和输入状态开始，蓝图未指定新 ID 的生产者。见 `src/engine/core/templates/selection.cpp:250–275`。

**修正。** 声明布局状态槽的所有者、访问几何和引用校验。将公开边界、别名和因果保证纳入接口预映像。明确 `ActionInvocation` 如何在模板选择前获得所需接口，或先按动作分桶再校验接口。

**RC-04 · Worker 协议缺少可独立实现的载荷与回复契约**  
**已证实缺陷。** `global-blueprint.md:685–694,711–724`，`spec.md:19,32,38–41`。

Worker `body_tag` 只登记词表，`args/body` 的逐操作字段仍未冻结。已有 `state_slots.available` 和 `allocate` 调用需要确定的资源操作和标量回复。已有读完成路径显式 `reply(..., nullptr)`，而目标要求成功体和错误体互斥且非空，未规定如何改编码。`transport.post` 也是当前 C++ 生成且 Python 独立验证消费的具名控制端口，需进入同一迁移表。见 `src/python/prologue/integrations/frameworks/sglang/control/resources.py:118–131`、`src/engine/core/serving/controller/native.cpp:576–586`、`src/engine/core/serving/controller/cpu_messages.cpp:88`、`src/python/prologue/verification/core/cpu_protocol.py:269`。

**修正。** 在现有两份真源范围内固定每种调用、成功体和失败体的方向、类型、空值、顺序及错误映射。明确无返回值的成功表示，固定 `Diagnostic` 外层，并对握手、资源调用、乱序回复、帧截断和 reset/teardown 加双端向量。

**RC-05 · `run_job` 的输出协议无法表达零配额成功**  
**已证实缺陷。** `global-blueprint.md:713,718,722,819`，`spec.md:38,60`。

同一蓝图要求 `result_path` 必填并写入结果，又允许零配额时返回无需持久化的新结果。设 `--storage-bytes 0`、预测成功、无可复用结果，`run_job` 的成功体只有状态、时间、输出文件表和缺口计数，宿主既无法获得预测正文，也无法合法生成输出文件。基线缺口具有实际调用背景，见 `src/python/prologue/host/workflow/exploration.py:151–158`。启用 `poll_margins` 的输出承载位置也未指定。

**修正。** 明确零配额可返回的有界内联结果或等价只读返回通道，规定其大小和失败行为。区分必需结果与用户启用的文件输出，固定轮询裕度的输出位置，并用零配额完整 `simulate` 做双端验收。

**RC-06 · 分段时钟证书丢失时钟域身份**  
**已证实缺陷。** `global-blueprint.md:768,770,841`，`spec.md:45,62`。

样本与查询按 `(clock_domain,epoch)` 区分，`segments` 却只有 `epoch,left_counter,right_counter`。主机和设备均为 `epoch=0`、计数窗口 `[0,2]`，斜率分别为 `1` 与 `2 ns/tick` 时，`counter=1` 的两种答案是 `1 ns` 和 `2 ns`。扁平段列表无法唯一表达段和域的归属。基线求解器已按 rank 选取时钟再解析段，见 `src/python/prologue/verification/core/source_clock.py:388–395`。

**修正。** 所有段、端点见证和查询统一携带完整域键。独立验证器分别核验可行性和所报上下界，将同 epoch 多域、边界点和越窗拒绝纳入向量。

**RC-07 · 物理计价的轴集与联合有效域尚未形成线协议**  
**已证实缺陷。** `global-blueprint.md:689,784,788–801`，`spec.md:52–57`。

唯一具名轴集在 `WorkKey.declared_axes`，但有效域门引用未声明的 `signature.axes`。`domain_predicates` 的允许项、字段和失败语义也未定义，两端无法据此独立决定同一个多轴点是否可接受。精确点必须比较 i64 原值。若沿用基线 `WorkFeatures::value()` 的 double 转换，`9007199254740992` 和 `9007199254740993` 会得到同一值。见 `src/engine/core/performance/work_features.cpp:111–116`、`src/engine/core/performance/service_model.cpp:139–148`。

**修正。** 固定 `WorkKey.declared_axes` 为唯一轴集来源。规定量纲、坐标、闭界和命名谓词的双端解码与求值，精确点匹配全程保留 i64。加入相邻大整数、缺轴、零与未知字节以及联合域拒绝向量。

**RC-08 · `EvidenceGap` 无法无损转换为直驱采集需求**  
**已证实缺陷。** `global-blueprint.md:718,726,827–835`，`spec.md:38–39,61`。

Stage 3 缺口只有 `{kind,action_id,interface_id,work_point,member_geometry,reason}`。Stage 6 还需要 `abi_id`、有序成员、页与 mask 几何及拓扑。对于模板未命中，实例都未生成，`work_point` 也可能尚不存在。基线为这两个分支保留不同证据，模板缺口保留 `condition/parameters/state_inputs`，价格缺口另携带调用输入，见 `src/engine/core/templates/selection.cpp:264–287`、`src/engine/core/serving/service_times.cpp:42–50`。

**修正。** 冻结带标签的结构缺口和价格缺口，共用一个有界的当前输入记录，明确各字段的生产者与可空条件。用未命中的模板及 `(4,4,8)` 与 `(1,7,8)` 两组同聚合量、不同页几何输入做往返测试。

**RC-09 · `timing` 的精确 join 缺少可独立产生的布局证据**  
**脆弱假设。** `global-blueprint.md:638,774–780,832`，`spec.md:47–48,61`。

`LayoutId` 是包含事件、端口、边与状态访问的布局正文摘要。`timing` 被要求提交同一 `LayoutId`，但其最小记录仅能确认调用、原语与输入几何。两个相同 `ActionId` 和输入的运行若因 SDK 专化或 stream 布局不同而生成不同原生边，轻量记录不能据当前契约证明布局相同。基线的轻量宿主记录只包含 site、work、bindings 与区间，见 `src/python/prologue/integrations/frameworks/sglang/observation/host_timing.py:79–107`。

**修正。** 指定廉价且独立的布局证据生产点，并定义每个采集器能证明的粒度。已有结构摘要可用于候选定位。缺少独立证明的样本应明确失格，再用相同输入、不同 stream 边的夹具验证拒绝路径。

**RC-10 · 盲测数据约束与首处分叉报告不相容**  
**已证实缺陷。** `global-blueprint.md:778,808–815,843–846`，`spec.md:49,62`。

入口、首 token 与尾 token 三类轻量事件无法区分端到端时间相同而内部组批或轮询顺序不同的两次执行。用这些数据无法裁定首个调度分叉。现有判断依赖独立的 `TraceReader`，而盲测样例另以明确的前置流程禁止先有真值再封预测。见 `src/python/prologue/verification/autonomous/schedule.py:60`、`example/coarse_graph/holdout.py:71–106`。目标清单也未规定捕获任务如何绑定前置 seal，单有 `created_at` 无法证明实际先后。

**修正。** 把纯真值可报告的首个可观测差异与需要独立结构证据的调度分叉分开。由真值采集启动门验证并绑定已发布的 seal 摘要，保留基线先封后采的负向验收。

### Should Improve

| 编号与定性 | 反例、影响和修正 |
|---|---|
| **RC-11 · 脆弱假设** | **严格 codec 需要落实为词法检查。** `global-blueprint.md:609,615–617,634`，`spec.md:19–20`。实测 `{"a":1,"\u0061":2}`、`1e-999` 及越界负整数可通过默认 `yyjson` 解码。基线保留重复键末值，并持有文档借用视图。固定先验长、逐对象按解码后的完整字节去重、保留数字 token 原文、以 RAII 管理文档且禁止视图逃逸。两端同测嵌入 NUL 的键、正常次正规数和舍入到零的输入。见 `src/engine/core/contracts/json_io.cpp:23–45,136–156`、`third_party/yyjson/yyjson.h:769`。 |
| **RC-12 · 未验证缺口** | **Max-Plus 的数学证书需接上有界机器整数和独立图验收。** `global-blueprint.md:644–662,856`，`spec.md:25–29`。`U=INT64_MAX−1`，两个同释放且各 `1 ns` 的工作通过相邻守卫，但实际结束是 `INT64_MAX+1`。明确比较、累加和转换在目标图上的 `overflow` 行为，复用基线受检时间加法约束。发布前以独立投影核对多 lane 的洗牌、共享锚、保护细化及全部可见出口，补足 F05 当前只有外逃边判断的证据。见 `src/engine/core/serving/execution/timeline.cpp:39–41`。 |
| **RC-13 · 脆弱假设** | **同纳秒终止条件和计数口径仍有歧义。** `global-blueprint.md:743–757`，`spec.md:40–41`。若内部事件在同一时刻不断以新 ID 产生下一事件，检查重复完整状态无法保证退出。`pending_count` 又同时表达轮询瞬时待决与结束时未决。规定可检查的内部进展量或有界失败规则，区分瞬时、终止及登记溢出计数。用同纳秒通知、取消和活租约回收夹具验收。见 `src/engine/core/serving/execution/timeline.cpp:309–359`、`src/engine/core/serving/controller/native.cpp:543–573`。 |
| **RC-14 · 脆弱假设** | **CAS 的发布身份、跨卷入口和回收根需要锁定。** `global-blueprint.md:611,808–819,843`，`spec.md:60,62`。若 `ReleaseBundle.verification_ids` 纳入引用同一最终 `release_id` 的证明，会形成摘要循环。另有源文件来自不同挂载点，直接硬链接会遇到 `EXDEV`。区分执行身份与外置证明，用目标目录暂存后链接及 `fsync`，并把运行作业的已固定清单列为回收根。基线发布和读者固定行为可复用。见 `src/python/prologue/host/libraries/store.py:53–88`、`src/python/prologue/host/libraries/release.py:156–187`。 |
| **RC-15 · 未验证缺口** | **宽限期应覆盖宿主监督与原生子进程。** `global-blueprint.md:821,861`，`spec.md:60`。四个容器强杀参数均已对上。仅改参数时，宿主 `OperationLimit` 仍可能在同一时限先 `kill()`，原生会话另有直接 `SIGKILL` 路径。将 deadline、TERM、5 秒宽限、最终硬杀和收据发布放在同一取消契约，增加父进程在刷盘期间超时的检查。见 `src/python/prologue/host/runtime/limits.py:88–111,131–135`、`src/python/prologue/integrations/frameworks/sglang/observation/native_session.py:501–512`。 |

### Nice to Have

**RC-16 · 已证实缺陷 · 三处源码锚点可以直接定位到操作。** `global-blueprint.md:609,766,799`，`spec.md:5,19,44,55`。`json_io.cpp:63` 是闭括号，双表示及转换可指向 `src/engine/core/contracts/json_io.cpp:138–156`。取模实际在 `src/python/prologue/integrations/platforms/ascend/trace_store.py:227`，编译选项实际在 `src/engine/CMakeLists.txt:52`。修正锚点即可。

### Leave Alone

- **RC-17 · 已证实应保留 · 原生控制与 C++ 事件引擎分进程。** `global-blueprint.md:13,711,737`，`spec.md:38,40`。现有独立 fork 守卫、spawn 路径和作业重置有明确职责。保留进程边界，按 RC-04 完成单一协议即可。见 `src/python/prologue/integrations/frameworks/sglang/control/workers.py:170–226`。
- **RC-18 · 已证实应保留 · 单点锁定及证据不足时退回精确点。** `global-blueprint.md:795–801`，`spec.md:56–57`。满秩三角形样本 `(0,0),(1,0),(0,1)` 无法为 `(1,1)` 提供联合域证据。保留精确点拒绝行为和拟合期资格证明。基线求值入口可承接拒绝测试。见 `src/engine/core/performance/service_model.cpp:139–148`。

## 四、跨章与跨语言契约一致性

| 章节与收据义务 | 核验结论 |
|---|---|
| Ch.2 · R01–R02 | 文件集合齐全。`supplement.cpp`、`thread_activity.cpp`、`prologue_local_graphs` 均有真实构建边。`join-observation` 有活跃增量发布调用。删除时点与活跃消费者需要 RC-01、RC-02 的补充。 |
| Ch.3 · R03–R04 | 规范摘要样本和 Max-Plus 充分条件通过。`JsonFile` 借用生命周期、严格数字解码、布局 state slot 及跨语言 trace 改版按 RC-01、RC-03、RC-11、RC-12 验收。 |
| Ch.4 · R05–R06 | 基线 `cost_families.json` 为旧模型族映射，`sglang_contract.json` 是目标文件。C++ 嵌入和 Python 安装资源入口均可定位。固定 SGLang revision 的普通 PP、PD prefill、PD decode 分别有槽循环，且 `pp_loop_size` 包含 async depth。两端共享词表、候选接口身份和三条槽路径须同时验收。见 `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:95,223,368,541`。 |
| Ch.5 · R07–R08 | 基线为换行分帧和合并 `turn/reply`，目标 4 字节大端 UDS 是协议替换。位图先验后提交及租约方向成立。实际帧、无值回复、取消、零配额、缺口和轮询口径仍有阻塞或验收缺口。 |
| Ch.6 · R09–R10 | 已定位原生 `dlsym`、短写路径、全局锁及二进制取模。注意力公式按 `q*c + q*(q+1)/2` 复核，MoE 自环剔除与 `0`/未知字节区分合理。时钟域键、布局 join 和价格谓词仍需定案。探针 `fork`、线程退出、`atexit/dlclose` 交接需靠目标实现的生命周期测试验证。 |
| Ch.7 · R11–R12 | 四处容器强杀和现有发布路径可定位。完整成员向量的必要性可由同聚合量、不同页数直接证明。两镜像基座、C++23/GLIBCXX/OpenSSL 以及 root wheel 的两文件与 `[verification]` extra 属于目标门。三柱验证和发布事务按 RC-08、RC-10、RC-14、RC-15 收口。 |

收据将 `spec.md` 的八个编号条款拆成 **R01–R12**，映射解释与原文一致。上述阻塞项落在条款的具体执行契约，不能由章节或映射行数消除。

## 五、处置总表与 Round 2 焦点

| 处置 | 编号 |
|---|---|
| Must Fix | RC-01 至 RC-10 |
| Should Improve | RC-11 至 RC-15 |
| Nice to Have | RC-16 |
| Leave Alone | RC-17、RC-18 |

Round 2 优先裁决三件事。先锁定每个阶段必须同批迁移的生产者和消费者，再以双端黄金向量冻结 `ActionInvocation`、Worker 回复、时钟域证书和缺口交接，最后明确纯真值能支持的报告范围与前置封条证据。当前门控结论为 **Stage 0 暂缓封板**。

本次只读执行，未访问其他审查者的盲审或辩论材料。未运行仓库 Release、wheel 安装、镜像 smoke 或真机验证，目标 `<2s` 和 `<5s` 门仍待验证。
