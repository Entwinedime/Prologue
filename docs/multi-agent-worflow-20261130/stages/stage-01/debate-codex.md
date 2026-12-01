# Stage 1 Step 4 · Round 2 三方交叉举证

## 一、Round 2 辩论总览与定级校准摘要

**暂缓放行。建议归并为 8 项 Must Fix、7 项 Should Improve、3 项 Nice to Have、3 项 Leave Alone。** 两份同行报告共同补出了 Round 1 遗漏的控制字符摘要分叉和半 span 重复计价。Gemini A 另外指出结构验证漏比 `repeat_count`，本轮已用真实 Python 比较入口复现。时间溢出诊断与己方 RC-08 归并。保留两份 Release ELF 便携性通过的结论。[Gemini A](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r1-gemini-a.md:19) · [Gemini B](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r1-gemini-b.md:19) · [Codex Round 1](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r1-codex.md:48)

本轮下调三项己方判断。RC-05 收窄到制品不可变性的交付证据和收据定位，完整 SHA 已匹配时，逐字段比较收据版本属于额外一致性检查。RC-07 收窄到活跃的 trace 生产与消费边界。RC-09 保留具名 Manifest 必须有 `kind` 的要求，同时认可蓝图明确规定的 Release 错域负向量。两份同行报告关于 `GLOB_RECURSE` 依赖文件系统遍历顺序的判断撤销，本机 CMake 命令文档明确保证字典序。[Stage 1 spec](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:46) · [Runner 条款](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:60) · [Release 错域向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:902)

本轮亲测使用当前工作树、两份宿主机 Release ELF、现有 `libyyjson.a` 和内存输入。两份 ELF 仍为 AArch64 全静态，SHA、版本 JSON 和按 109 个源码输入重算的 build 后缀均相符。Ruff、`diff --check` 通过，三项 CTest 各注册一次。本轮的 `SourceEvidence` 实验使用手工构造的投影结果。完整 C++ 投影结果和工具链 CTest 墙钟使用同行实测及现存收据。[CMake](/home/prologue/src/engine/CMakeLists.txt:82) · [构建收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:296)

## 二、对 `review-r1-gemini-a.md` 逐条举证回应

| 同行 ID | 立场与定级 | 独立核验与裁决依据 |
|---|---|---|
| **MF-1** | **完全支持并强化** · Must Fix · U-01 | 在内存中链接现有 `libyyjson.a`，以生产 `quoted()` 相同参数枚举 `0x01..0x1f`。共 9 个分叉，分别为 `0x0b`、`0x0e`、`0x0f`、`0x1a..0x1f`。`{"\u000b":"\u001f"}` 的 C writer 组合字节和 Python 字节分别给出 `2e2cadb6…b10b` 与 `6370447d…b977`，与同行报告一致。对象键和值都走 `quoted()`，黄金向量的 `\u0001` 无法区分大小写。修复应保留 UTF-8/NUL 检查，并测试正文里的字面反斜杠，避免把普通字符串误当作转义处理。[C++ writer](/home/prologue/src/engine/core/contracts/json.cpp:88) · [键和值](/home/prologue/src/engine/core/contracts/json.cpp:164) · [yyjson 转义表](/home/prologue/third_party/yyjson/yyjson.c:7795) · [转义分支](/home/prologue/third_party/yyjson/yyjson.c:8186) · [Python writer](/home/prologue/src/python/prologue/common/io.py:160) · [蓝图](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:633) |
| **MF-2** | **归并同类根因** · Must Fix · U-02 | `merge()` 只看相邻坐标、span ID 和已有条数。它可先把 `[0,10]` 与 `[10,15]` 合为 `repeat_count=2`，随后因同 span 分支要求 `repeat_count==1` 留下 `[15,20]`。本轮将该结果和 `mid.mark` 端口用例送入实际 `SourceEvidence.validate_mapping()`，均通过。`WorkCatalog.service_ranges()` 实际返回 `(10,15)` 作为重复样本。等价的两个完整原语被按三个相同单位计价时，幅度为 **+50%**。完整覆盖检查还需要与 RC-01 的工作点、释放证明一起成立。[投影](/home/prologue/src/engine/core/graph/projection.cpp:272) · [merge](/home/prologue/src/engine/core/graph/projection.cpp:308) · [独立验证端](/home/prologue/src/python/prologue/verification/core/source.py:226) · [样本读取](/home/prologue/src/python/prologue/common/cost.py:69) |
| **MF-3** | **完全支持并强化** · Must Fix · U-03 | 对同一合法图，仅将默认计数 `1` 改为 `2`。本轮运行 `GraphContents.differences()` 与 `CausalIndex.signature(...).differences(...)`，两者均返回 `[]`。`LocalComparison` 正使用这两条路径。修复要贯通 `ActionBoundaries` 的生成、rank 映射和 `signature` 解包，同时保留一条工作记录的单一事件对。省略字段与显式 `1` 应等价。[snapshot](/home/prologue/src/python/prologue/verification/core/graph_contents.py:344) · [ActionBoundaries](/home/prologue/src/python/prologue/verification/core/action_order.py:50) · [签名消费](/home/prologue/src/python/prologue/verification/engine.py:392) · [比较入口](/home/prologue/src/python/prologue/verification/structure/local_graphs.py:54) |
| **MF-4** | **归并同类根因** · Must Fix · U-04 | 本轮裸机复跑 `U=INT64_MAX−1, d=(1,1)` 和 `work_ns=[INT64_MAX−1,2]`，两次均退出 `1` 并返回 `invalid_value`。`replay` 的固定延迟加服务亦返回同一错误码。确认 `checked_duration.hpp` 只有重复时长专用检查，trace 计数、工作特征、TensorCopy 等仍抛通用溢出异常。应优先在算术点保留 `overflow` 和字段位置，并收口遗留入口映射。[受检时长](/home/prologue/src/engine/core/contracts/checked_duration.hpp:10) · [Timeline](/home/prologue/src/engine/core/serving/execution/timeline.cpp:39) · [replay](/home/prologue/src/engine/tools/commands.cpp:115) · [顶层诊断](/home/prologue/src/engine/tools/main.cpp:22) · [规范向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:683) |
| **SI-1** | **部分采纳并校准定级** · U-09、U-15、U-16 | **收据定位**实测复现，`None` 选择主 ELF 路径，随后按 helper 的 SHA 校验失败，定 Should Improve。**跨卷成本**实测 `/tmp` 与构建目录设备号不同，默认跨卷分支会复制 `5,814,368` 字节的主 ELF，定 Nice to Have；优先同卷仅适用于受控可写目录。**回收顺序**存在理论 PID/PGID 复用窗口，定 Should Improve。本轮另测组长已退出并被 `wait()` 回收、同组子进程仍存活，实际回收函数在 `0.151 s` 清除后者。因此不能用 `poll() is None` 一刀切跳过组回收。[收据定位](/home/prologue/src/python/prologue/host/runtime/native.py:25) · [EXDEV 分支](/home/prologue/src/python/prologue/host/runtime/native.py:124) · [reap](/home/prologue/src/python/prologue/host/runtime/native.py:51) · [wait 调用](/home/prologue/src/python/prologue/host/runtime/native.py:163) |
| **SI-2** | **举证反驳或降级** · Leave Alone · U-19 | 本机 `cmake --help-command file` 明示自 3.6 起 `GLOB`／`GLOB_RECURSE` 返回字典序，项目最低版本为 3.20。附加文件顺序由 `list(APPEND ...)` 固定。按该顺序重算得到两份 ELF 的相同 build 后缀。增加一次全表排序可能改变既有指纹，现有顺序已有确定性。[最低版本](/home/prologue/CMakeLists.txt:1) · [指纹生成](/home/prologue/src/engine/CMakeLists.txt:89) |
| **SI-3** | **归并同类根因** · Should Improve · U-10、U-13 | 镜像未装 SciPy/SymPy，项目 extras 已声明，三套 Stage 1 标准库门无需这两个包。按蓝图核验预置或可复用的离线验证环境即可。`ContextValues.declare` 的旧 `index` 声明方法确无活跃调用；`TraceReader` 调的是 `TraceContexts.declare`。删除前者并保留输入构造仍使用的 `intern`、`encode`、`decode`。[镜像](/home/prologue/docker/images/modeling/Dockerfile:8) · [extras](/home/prologue/pyproject.toml:11) · [离线工具链](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:918) · [旧方法](/home/prologue/src/python/prologue/verification/engine.py:195) · [实际派发](/home/prologue/src/python/prologue/verification/engine.py:75) |
| **NH-1** | **部分采纳并校准定级** · Nice to Have／Must Fix · U-17、U-02 | `core/legacy/` 保住净室边界，按 Stage 2/3/5 交接即可。正式 `PrimitiveSignature` 的框架层收窄可以后移。Stage 1 的跨 span 合并已经需要与价格无关的完整等价证明，缺证时保留原子工作。只修半 span 仍会让两个完整异构 span 被折成一次估价乘二。[构建边界](/home/prologue/src/engine/CMakeLists.txt:11) · [分阶段范围](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:37) · [粗化证书条款](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:668) |

Gemini A 对净室隔离、去 OpenSSL 和双静态 ELF 的肯定保留。旧名字零命中只说明源码已删去旧分支，混合工件是否被拒仍由 U-07 的运行证据决定。[净室目标](/home/prologue/src/engine/CMakeLists.txt:11) · [工作读取](/home/prologue/src/engine/core/graph/graph.cpp:111)

## 三、对 `review-r1-gemini-b.md` 逐条举证回应

| 同行 ID | 立场与定级 | 独立核验与裁决依据 |
|---|---|---|
| **GB-01** | **归并同类根因** · Must Fix · U-01 | 本轮独立枚举同样得到 9 个分叉。对 `"\u000e"`，现有 yyjson writer 得 `"\u000E"`，按模板域计算得到 `d63f0fdb…109eaf`。Python 得 `"\u000e"` 和 `181bc2f4…159278`。两个结果均与同行报告相符。目标 ELF 的符号表也包含 `quoted()` 和该 yyjson writer。[生产调用](/home/prologue/src/engine/core/contracts/json.cpp:88) · [yyjson](/home/prologue/third_party/yyjson/yyjson.c:8186) · [黄金向量现状](/home/prologue/src/engine/tests/stage1.py:125) |
| **GB-02** | **完全支持并强化** · Must Fix · U-02 | 本轮分别把同行 2A 左／右切、2B `State` 切和 2C `Stream` 切的结果形状送入生产 Python 证据检查，全部接受。2A 左切为 `[1,1]`，右切为 `[2,1]`，2B 为 `[1,2]`，2C 为 `[2,1]`。C++ 顺序分支逐例吻合。支持先闭合同 span，再让完整且有证的 span 参与重复计数。对受保护碎片应核验独立计价单位和服务和，单纯把任意 `GraphWork` 的 `repeat_count` 相加不能证明守恒。[切片生成](/home/prologue/src/engine/core/graph/projection.cpp:127) · [合并](/home/prologue/src/engine/core/graph/projection.cpp:308) · [覆盖验证](/home/prologue/src/python/prologue/verification/core/source.py:165) · [重复证明读取](/home/prologue/src/python/prologue/verification/core/source.py:231) |
| **GB-03** | **归并同类根因** · Must Fix · U-04 | 裸机复跑同行两组 `execute` 和一组 `replay`，均确认诊断码误归类。另核对了主 CLI、local helper 与 `serve-batch` 的通用异常兜底。RC-08 的形状除法、形状取余和乘法诊断应共用同一修复，保留除零单独归类。[主 CLI](/home/prologue/src/engine/tools/main.cpp:22) · [local helper](/home/prologue/src/engine/tools/local_graphs.cpp:140) · [batch](/home/prologue/src/engine/tools/serving.cpp:195) · [表达式](/home/prologue/src/engine/core/contracts/expression.cpp:57) |
| **GB-04** | **完全支持并强化** · Should Improve · U-09 | 使用真实 `engine-manifest.json` 调 `NativeEngineRunner(None, 5, tool="prologue_local_graphs")`，实测错误为 `native engine SHA-256 does not match the build receipt`。显式指定 helper 路径时，构造与裸机版本探针均通过。现有生产可达路径有显式配置，收据默认解析应按 `tool` 对齐。[路径配置](/home/prologue/src/python/prologue/host/runtime/native.py:25) · [指纹选择](/home/prologue/src/python/prologue/host/runtime/native.py:103) · [现有 helper 测试](/home/prologue/src/engine/tests/stage1.py:469) |
| **GB-05** | **归并同类根因** · Must Fix · U-08 | `create` 前保存容器相对时长，attach 前再从同一绝对 deadline 扣除已用时间。仅 `create` 耗时 `0.3 s` 就可吃掉 `0.1 s` 余量，父端比完整宽限早约 `0.2 s`。`OperationLimit.run()` 在退出时硬杀本地 attach，外层还会清理实际容器。换成固定 `+6.0` 仍存在同类窗口。应以可验证的软超时或 TERM 时点为准，给容器完整宽限及刷盘窗口。[production](/home/prologue/src/python/prologue/host/acquisition/production.py:134) · [attach](/home/prologue/src/python/prologue/host/acquisition/production.py:169) · [limits](/home/prologue/src/python/prologue/host/runtime/limits.py:102) · [父截止规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:913) |
| **GB-06** | **部分采纳并校准定级** · Leave Alone／Nice to Have · U-19、U-18 | glob 排序有工具保证。`POST_BUILD chmod a-w` 确实落地，收据使用 `--clean-first`，无法据此证明非 root 的普通增量链接失败。链接器如何替换目标与实际工具链有关，当前只读环境也无法做有效增量重链试验。保留为有复现才处理的开发体验项。若触发，应验证重链失败后旧制品的可用性，再决定如何发布新制品。[指纹与 chmod](/home/prologue/src/engine/CMakeLists.txt:89) · [收据构建命令](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:58) |
| **GB-07** | **部分采纳并校准定级** · Leave Alone／Must Fix · U-20、U-02 | 直接运行测试 helper 实测缺 `GLIBCXX_3.4.29/31/32`。规范把完整 CTest 放在离线工具链中，当前注册还依赖 `/workspace/prologue` 和容器内编译器。只改 helper 静态链接无法使裸机 `self-check` 一键可用。工作点签名建议归入 U-02，正式框架类型后移，Stage 1 合并前置证明即时生效。[CTest 注册](/home/prologue/src/engine/CMakeLists.txt:122) · [环境要求](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:74) · [Stage 1 粗化条款](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:670) |
| **Leave Alone 汇总** | **部分采纳并校准定级** · U-21 | 本轮确认两份 ELF SHA 与版本、51 条 C++23 编译命令及警告参数、`-ffp-contract=off`、净室 include 制品、Ruff 和 CTest 唯一注册。同行 `1,516` 组浮点对拍及 CTest `1.298 s`、`self-check 1.802 s` 作为同行实测保留。接收端对缺槽或只读表写入的拒绝成立，但布局生产器从访问反推权限，须按 U-05 修复。Runner 的只读位检查也仍依赖 U-09 的制品信任边界。[CMake](/home/prologue/src/engine/CMakeLists.txt:62) · [布局接收](/home/prologue/src/engine/core/serving/execution_inputs.cpp:36) · [布局生产](/home/prologue/src/engine/core/graph/graph.cpp:359) · [同行实测](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r1-gemini-b.md:119) |

## 四、对己方 `RC-01..RC-15` 的复核、根因归并与级别校准

| 己方 ID | 复核后处置 | 证据与范围 |
|---|---|---|
| **RC-01** | **保留 Must Fix** · U-02 | 合并错误有三项独立前提缺失。完整原语覆盖、完整 `WorkPoint` 等价、有效释放证书都要成立。`NativeSpan` 现有字段及 `Timeline` 对连续命令的推定不足以替代证明。[NativeSpan](/home/prologue/src/engine/core/graph/observation.cpp:73) · [Timeline](/home/prologue/src/engine/core/serving/execution/timeline.cpp:159) |
| **RC-02** | **保留 Must Fix** · U-05 | `owner_action_slot=0` 和从访问构建权限均已重查。规范允许实际 `ActionId` 排除在 `LayoutId` 预映像外，在线动作表仍须让归属解析到真实 `(ActionId, ActionKind)`。验收从正常生产入口触发缺声明、只读越权和嵌套动作。[布局生成](/home/prologue/src/engine/core/graph/graph.cpp:318) · [声明规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:656) |
| **RC-03** | **保留 Must Fix** · U-06 | 用 `10/11` 新鲜重编号后，裸机 `execute` 到达发布，实际 Python `boundary_event` 抛 `IndexError`。并列语义事件受 ID 支配是源码推导。验收同时检查 C++、Python 与对外绑定映射。[拓扑队列](/home/prologue/src/engine/core/graph/dependency_order.hpp:39) · [事件绑定](/home/prologue/src/engine/tools/commands.cpp:220) · [Python 查找](/home/prologue/src/python/prologue/verification/core/graph_contents.py:235) |
| **RC-04** | **保留 Must Fix** · U-07 | 夹带 `parts`／`parts_ns` 的合法主体和 `points=[]` 时的 `repeat_count=0` 再次到达发布。按封闭对象条款在读入时拒绝，保留默认 `1`、`initial_inputs` 和可选 `boundaries`。[图解码](/home/prologue/src/engine/core/graph/graph.cpp:111) · [给定时间](/home/prologue/src/engine/tools/commands.cpp:126) · [cost-points](/home/prologue/src/engine/core/performance/work_costs.cpp:255) |
| **RC-05** | **下调为 Should Improve，保留有条件的门控边界** · U-09 | 硬链接、同 inode 校验和无 FD 继承符合选定路径。`0555` 与共享锁本身无法认证任意来源的不可变性，交付需明确可信发布方、运行位点和权限。本轮两个真实 `version` 与收据逐字段相符。规约未要求在 SHA 已匹配时强制再比整份 `version` 对象。若支持外部并发写入的制品来源，须先落实规约的不可变前提，不能以本轮已匹配的制品外推。[Runner](/home/prologue/src/python/prologue/host/runtime/native.py:110) · [探针](/home/prologue/src/python/prologue/host/runtime/native.py:167) · [规约](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:62) |
| **RC-06** | **保留 Must Fix** · U-08 | 三条剩余容器链无法用固定余量保证完整宽限，且预测 core 的先失败路径有强制清理。应验收生命周期的实际时序及有界清理。[capture](/home/prologue/src/python/prologue/host/acquisition/capture.py:120) · [prediction](/home/prologue/src/python/prologue/host/workflow/prediction.py:210) · [Docker 清理](/home/prologue/src/python/prologue/host/runtime/docker.py:18) |
| **RC-07** | **下调为 Should Improve** · U-10 | 本轮仍复现未知 `kind` 可进入合法结束的流，旧 `context_value`、已退休或裸引用及错误终止均拒绝。C++ `ExecutionTrace` 是该线的生产端，`ExecutionInputs` 读取另一种制品。按活跃边界增加 Writer 不变量与 Reader 负例；由协调者消解 §1.6 的“双端严格拒绝”措辞。没有证据要求添加闲置的 C++ trace 读取入口。[Writer](/home/prologue/src/engine/tools/execution_trace.cpp:50) · [Reader](/home/prologue/src/python/prologue/verification/engine.py:63) · [规约](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:48) |
| **RC-08** | **保留 Must Fix** · U-04 | 两个 `execute` 和两个 `replay` 溢出入口已裸机复跑，确认与同行同根。修正应同时覆盖表达式和物理量溢出。[replay](/home/prologue/src/engine/tools/commands.cpp:98) · [表达式](/home/prologue/src/engine/core/contracts/expression.cpp:43) · [物理字节量](/home/prologue/src/engine/core/graph/types.cpp:124) |
| **RC-09** | **下调为 Should Improve** · U-14 | 通用 Manifest 域对 `{}` 可求摘要的观察仍成立。对同一 Release 七字段正文，本轮重算错域摘要为 `bf4a0f93…e96fec`，真实 `validate_release` 拒绝它，恰好满足 §7.1 负向量。`kind` 必须由具名 Capture／Structure／Performance Manifest 契约保证。目前这些发布入口尚未进入该域。协调者可指定未来校验边界，避免为了限制通用摘要 API 而破坏错域向量。[域规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:638) · [明确负向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:903) · [实际校验](/home/prologue/src/python/prologue/common/io.py:195) |
| **RC-10** | **保留 Should Improve** · U-11 | 当前 include 制品干净且 51 条 C++ 命令选项齐全。PCH 有相邻头补齐依赖的可能；`yyjson.c` 实际不带五项选项。补足逐头证据，裁定 vendor C 的门控口径。[聚合头审计](/home/prologue/src/engine/tests/header_audit.cmake:1) · [目标选项](/home/prologue/src/engine/CMakeLists.txt:82) |
| **RC-11** | **保留 Should Improve** · U-12 | 保留实际 UDS 往返。F05 存在性断言、从被测布局导出 clock 的夹具、伪退休负例均有独立加强空间。各 Must Fix 的最小反例随对应根因交付。[退休负例](/home/prologue/src/engine/tests/stage1.py:268) · [F05](/home/prologue/src/engine/tests/stage1.py:375) · [UDS 输入](/home/prologue/src/engine/tests/stage1.py:515) |
| **RC-12** | **保留 Should Improve** · U-13 | 镜像未安装项目 CLI，收据使用临时 wrapper。集合检查无法识别重复注册，现有生成结果实测每项恰好一次。[README](/home/prologue/README.md:23) · [wrapper](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:62) · [自检](/home/prologue/src/python/prologue/host/cli/self_check.py:10) |
| **RC-13** | **保留 Nice to Have** · U-17 | Legacy `JsonValue` 的借用构造仍接收临时值。已查活跃调用没有逃逸，局部禁右值即可配合阶段退场。[legacy API](/home/prologue/src/engine/core/legacy/json_io.hpp:24) |
| **RC-14** | **保留 Leave Alone** · U-21 | `JsonDocument` 所有权、删右值接口、SHA 核心和数值规范化基础保留。修正字符串编码及 domain 边界使用各自回归。[所有权](/home/prologue/src/engine/core/contracts/json.hpp:140) · [SHA](/home/prologue/src/engine/core/contracts/sha256.cpp:54) |
| **RC-15** | **保留 Leave Alone** · U-21 | 四向可达、必保非提交切点、已有时长单乘的构造可复用。U-02 修的是进入该机制的合并资格，U-03 修的是结构验证漏读计数。[可达性](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [切点](/home/prologue/src/engine/core/graph/projection.cpp:238) · [重复时长](/home/prologue/src/engine/core/serving/service_times.cpp:37) |

## 五、拟议三方统一根因聚类与处置分级表

### Must Fix · 8 项

| 统一 ID | 三方映射 | Stage 1 最小闭环验收 |
|---|---|---|
| **U-01 规范字符串编码** | A MF-1、GB-01 | 两端对 31 个非 NUL 控制字符的键和值逐例比较规范字节与域摘要。覆盖短转义、字面反斜杠、非法 UTF-8 和 NUL。 |
| **U-02 粗化资格与证据** | A MF-2、GB-02、RC-01、A NH-1／GB-07 的即时约束 | 半截 span 不得进入 `*_repeat`。独立验证端拒绝半截重复证明。同 scope 异点、同锚异释、Host 与 Stream 切分、`15/12`、`121/102`、F05 均保留必要节点和边。合格同点正例仍满足单乘及时长守恒。 |
| **U-03 结构比较缺失重复语义** | A MF-3 | 仅把 `repeat_count` 从 `1` 改为 `2` 或 `3` 即报告工作结构差异。字段省略与显式 `1` 一致，工作端点和 DAG 结构维持原语义。 |
| **U-04 受检算术诊断** | A MF-4、GB-03、RC-08 | `execute` 累加、`replay` 延迟、复制／工作特征乘法和表达式越界均报告 `overflow`，失败无发布；除零保留自己的错误类别。 |
| **U-05 布局声明与动作归属** | RC-02 | 实际生产入口拒绝缺声明写和只读槽写。不同 scope 同名槽仍可区分，嵌套及跨动作引用可解析到真实动作，`LayoutId` 排除运行身份。 |
| **U-06 不透明 ID 与拓扑稳定性** | RC-03 | 同一分支 DAG 同时置换数组、重编号，C++ 与 Python 均接受同一合法图，对外绑定保留原 ID，布局摘要和执行边界时刻稳定。 |
| **U-07 封闭原子工作与给定时间 schema** | RC-04 | 混用 `parts`／`parts_ns` 及未被 `points` 引用的非法 `repeat_count` 都在解码时拒绝。默认 `1`、`initial_inputs`、`boundaries` 正例继续通过。 |
| **U-08 容器截止与清理** | GB-05、RC-06 | CPU 测试覆盖慢启动、core 先失败、取消及 Docker 无响应。软超时后留足 5 秒和刷盘窗口，随后有界清理。 |

### Should Improve · 7 项

| 统一 ID | 三方映射 | 验收与裁决边界 |
|---|---|---|
| **U-09 Runner 收据选择与制品信任** | A SI-1 定位、GB-04、RC-05 | 仅凭同一收据可定位并校验两份 ELF。交付证据明确制品不可变性的来源、受控运行位点以及不继承 FD。若协调者要求覆盖并发可写制品来源，强制不可变性成为门控，整份版本比较仍需单独裁定。 |
| **U-10 Trace 读写责任与删旧** | A SI-3 死方法、RC-07 | 生产端覆盖真实代际退休及唯一结束，消费端覆盖先用后退休、错误引用与截断。协调者确定未知记录策略及“双端”验收口径；移除无调用的旧声明方法。 |
| **U-11 净室构建证据** | RC-10 | 独立编译所有净室公开头并检查传递 include。协调者确认五项警告门是否覆盖 vendored C；第一方参数实测已齐。 |
| **U-12 独立往返预言机** | RC-11 | UDS、F05、分支重编号和退休试例各自有独立预期，补齐生产 `NativeInputs` 全路径。功能反例随 U-01 至 U-08 相应项交付。 |
| **U-13 离线工具链与统一入口** | A SI-3 依赖、RC-12 | 用文档入口在预置无网镜像执行，三个必需套件恰登记一次并满足预算。说明 SciPy/SymPy 的预置或复用来源，避免自检依赖临时手工 wrapper。 |
| **U-14 具名 Manifest 预映像入口** | RC-09 | 保留 637 字节 Release 正例及对同一正文错域摘要的拒绝。协调者确定 `kind` 在具名 Manifest 校验入口还是专用摘要 API 落地，完整清单生产按既定阶段执行。 |
| **U-15 本机组长回收时序** | A SI-1 PID/PGID | 保持存活后代的 TERM → 宽限 → KILL → reap，审查先 `wait()` 后对旧编号发信号的窗口。验收包括组长先退出且子进程仍存活。 |

### Nice to Have · 3 项

| 统一 ID | 三方映射 | 判据 |
|---|---|---|
| **U-16 跨卷 Runner 成本** | A SI-1 复制／探针 | 有实际开销数据时优先用受控同卷位点，保留 `EXDEV` 的校验和清理；版本缓存须服从固定制品的身份及寿命。 |
| **U-17 Legacy 过渡退场** | A NH-1 过渡桥、RC-13 | 保持净室隔离，按 Stage 2/3/5 接力退场；局部删除 legacy 借用构造的右值重载。 |
| **U-18 只读目标的增量重链** | GB-06 的 `chmod` | 先以非 root 和固定链接器复现。若确有失败，验收普通增量重链、失败后的旧制品可用性及最终只读位。 |

### Leave Alone · 3 项

| 统一 ID | 三方映射 | 保留边界 |
|---|---|---|
| **U-19 CMake glob 顺序** | A SI-2、GB-06 的排序主张 | 保留文件列表的字典序及固定 append 顺序。现有 build 指纹可重算。 |
| **U-20 容器内 CTest helper** | GB-07 的静态化建议 | 保持现有工具链容器职责。宿主机强制静态门适用于两份生产 ELF。 |
| **U-21 已成立的基础机制** | A 正面核验、B Leave Alone、RC-14、RC-15 | 保留净室目标分层、动态依赖清零、SHA、借用保护、四向可达、已证明的切点和单乘消费机制。 |

本轮只读，NPU 用量为 `0`。完整 C++ 投影发布、C++ codec helper 的端到端对拍、非 root 增量重链、全 CTest 和 CPU UDS 成功路径仍需在可写暂存和固定离线工具链下复验。
