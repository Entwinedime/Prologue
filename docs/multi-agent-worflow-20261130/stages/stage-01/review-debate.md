# Stage 1 三方合议与保留异议报告

## 一、三方合议结论与整体门控评级

**3/3 一致暂缓封板。联合建议评级为 D（脆弱），归并为 9 项 Must Fix、8 项 Should Improve、2 项 Nice to Have、3 项 Leave Alone。** 其中 7 项 Must Fix 获三方一致支持，2 项获多数支持并保留异议。控制字符会使双端摘要分叉，半截原语会被计作完整重复，结构验证又会漏报 `repeat_count` 变化。这些已证实的正确性和验证缺口决定评级上限。Gemini A 的 C 级判断保留，D 是本报告按审查契约给出的综合建议。[审查评级](/home/prologue/docs/review-contract.md:243) · [Gemini A Round 2](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-gemini-a.md:4) · [Gemini B Round 2](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-gemini-b.md:30) · [Codex Round 2](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-codex.md:3)

| 来源 | Round 1 MF / SI / NH / LA | Round 2 MF / SI / NH / LA |
|---|---:|---:|
| Gemini A | 4 / 3 / 1 / 0 | 7 / 5 / 2 / 2 |
| Gemini B | 3 / 3 / 1 / 1 | 8 / 7 / 2 / 2 |
| Codex | 9 / 3 / 1 / 2 | 8 / 7 / 3 / 3 |
| **联合归并** | 31 条原始记录逐条追溯 | **9 / 8 / 2 / 3** |

本轮核验 `HEAD=f296662384c4bc4ca3b12bb28bf26311c29310a2`、两份 AArch64 Release ELF 的 SHA、静态属性、裸机版本输出和三项 CTest 的唯一注册。Ruff、`diff --check` 通过，`src/` 和 `example/` 未发现字节码缓存。本轮还复现了 `repeat_count` 比较漏报、未知 trace `kind` 被接受、收据默认选错 helper，以及 Release 错域摘要被正确拒绝。[构建配置](/home/prologue/src/engine/CMakeLists.txt:76) · [构建收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:296)

建议 `coordinator` 先签发第二节的边界裁决，再将 `MF-01` 至 `MF-09` 和裁定纳入的同批事项交给 `builder-codex`。封板以新制品的回归证据及复审后 `Must Fix = 0` 为准。[Stage 1 mandate](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/mandate.md:51)

## 二、提请 `coordinator` 先行明确定界的议题（Boundary Rulings）

| 裁决项 | 三方共识底线与分歧 | 推荐裁决 |
|---|---|---|
| **BR-01 · 粗化资格与 Stage 5 边界** | 3/3 同意半截 span 不得参与跨 span 重复，完整工作等价和有效释放必须可复核。Gemini A 接受部分同源提交或流内延续作为 DAG 内证明，Gemini B 强调保留合法零延迟延续，Codex 要求区分共享祖先与实际接受、wait 快照。 | Stage 1 用现有具型事实或最小可复核工作声明证明完整 `WorkPoint` 等价，并证明同有效释放或零延迟连续交接。信息不足时逐项保留。验证端独立重建资格。正式 `PrimitiveSignature` 和价格目录演进留在既定阶段，保留已证实的 Timeline 延续语义。[Stage 边界](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:37) · [粗化公理](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:668) |
| **BR-02 · 状态槽与动作归属** | 3/3 确认生产端从访问反推权限，也认可运行 `ActionId` 排除在 `LayoutId` 预映像之外。A 与 Codex 要求生产端权限校验成为门控，B 倾向可选声明和兼容迁移。A 认可经单根提取的单动作槽，Codex 要求真实嵌套或跨动作布局保留归属。 | 有状态访问的生产布局必须有独立声明，无状态布局可用空表。经提取证明只有一个动作时用槽 `0`。若活跃布局确实跨动作，在线绑定保留实际归属。`LayoutId` 只散列稳定结构。验收通过正常生产入口注入缺声明与只读写入。[布局契约](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:656) · [执行规范](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:45) |
| **BR-03 · Manifest `kind` 与错域向量** | A、B 要求双端 `content_id(MANIFEST, …)` 本轮校验 `kind`。Codex 赞成具名 Manifest 须有 `kind`，将通用 API 的校验位置视为阶段边界。三方认可蓝图 L903 必须拒绝以同一 Release 七字段正文生成的错域摘要。 | 按多数建议，本轮将 Manifest 域入口收窄到对象且含合法的非空字符串 `kind`。测试用固定规范字节和独立 `hashlib` 生成错域 `release_id`，由真实 `validate_release` 拒绝。具名清单的完整 schema 和发布仍按原阶段实施。[域规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:638) · [L903 向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:903) |
| **BR-04 · Trace 的双端职责与未知 `kind`** | 3/3 确认 Python 接受未知种类，现有退休负例用了从未定义的 ID。A 将白名单列为 Must Fix，B、Codex 列为 Should Improve。三方认可当前 C++ 写 trace、Python 读 trace，C++ `ExecutionInputs` 属另一输入契约。 | 建议把封闭 Python 记录类型和真实退休负测带入同批修订，按多数保留 SI。C++ 写端证明声明、代际和唯一 `end` 不变量，Python 消费端证明拒绝行为，现有 C++ 执行输入校验继续独立覆盖。保留 `binding.ranges`。[Trace 规范](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:46) · [实际消费端](/home/prologue/src/python/prologue/verification/engine.py:63) |
| **BR-05 · Runner、宽限与制品范围** | 3/3 保留硬链接／校验 inode、可读执行路径与零继承 FD。A、B 倾向收据逐字段比较，Codex 将该项视为显式 SHA 匹配后的附加检查，并要求写明不可变制品信任边界。三方一致要求实际容器宽限为 5 秒，B 提议 `soft + 6.0s`，Codex 指出固定余量仍取决于启动上界。 | 收据写明可信制品来源、受控位点与权限，修正按 `tool` 查询；有 `version` 时可同批对齐。若支持可被外部并发写入的路径，先落实不可变性再放行。父截止锚定实际软超时或 TERM，或以经验证的启动上界覆盖启动、完整宽限和刷盘。宿主便携门只强制两份生产 ELF。[Runner 规范](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:60) · [父截止规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:913) |
| **BR-06 · 构建门口径** | 逐头审计、离线入口和独立预言机有共同支持。A 主张 vendor C 告警维持现状。A、B 建议显式排序和提前移除只读目标，Codex 提交了 glob 已排序的工具证据，并保留增量重链尚待复现的结论。 | 逐头验收，明确 vendor C 是否纳入五项选项。保持已有 glob 顺序。先用固定工具链、非 root 做增量重链试验；若复现失败，再修发布流程并保护旧制品。SciPy/SymPy 可从预置镜像或核验过的离线环境取得，自检入口可直接运行。[构建规范](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:14) · [离线环境条款](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:918) |

## 三、联合根因归并清单

### Must Fix · 9 项

**MF-01 · Canonical Digest v2 控制字符分叉 · 3/3 共识。** 映射 `A MF-1 / B GB-01 / A S1-MF-01 / B MF-S1-01 / C U-01`。两位同行用 C++ helper 实测，Codex 用现有 `libyyjson.a` 按生产参数独立确认 31 个非 NUL 控制字符中有 9 个分叉，分别为 `0x0b`、`0x0e`、`0x0f`、`0x1a..0x1f`。`"\u000e"` 的模板域摘要分别为 `d63f0fdb…109eaf` 和 `181bc2f4…159278`。**验收**由实际双端 codec 对键和值逐一比较规范字节及 SHA，覆盖五种短转义、字面反斜杠、NUL 和坏 UTF-8，保留原浮点及 wire 测试。[生产 writer](/home/prologue/src/engine/core/contracts/json.cpp:88) · [yyjson 表](/home/prologue/third_party/yyjson/yyjson.c:7795) · [Python writer](/home/prologue/src/python/prologue/common/io.py:160)

**MF-02 · 粗化计价资格和证据覆盖 · 3/3 共识。** 映射 `A MF-2 / B GB-02 / RC-01 / A S1-MF-02 / B MF-S1-02 / C U-02`，吸收 `A NH-1`、`GB-07` 的 Stage 1 部分。同行裸机输出中，`[0,10]` 加 `[10,15]` 变成 `repeat_count=2`，余下 `[15,20]` 仍独立。Codex 手工构造同形结果并送入真实 `SourceEvidence`，Host 左右切、`State`、端口及 Stream 用例均被接受，`WorkCatalog` 把 `(10,15)` 当成独立样本。**验收**先闭合可合的同 span 碎片，再对完整、等价且释放有证的原语合计重复数。Python 独立拒绝半截／重叠重复证据。保留受保护边界和未认证的异点、异释工作，以独立服务和断言覆盖 BR-01。[投影切片](/home/prologue/src/engine/core/graph/projection.cpp:127) · [跨 span 合并](/home/prologue/src/engine/core/graph/projection.cpp:308) · [证据](/home/prologue/src/python/prologue/verification/core/source.py:205) · [样本](/home/prologue/src/python/prologue/common/cost.py:69)

**MF-03 · 活跃结构验证遗漏 `repeat_count` · 3/3 共识。** 映射 `A MF-3 / A S1-MF-04 / B MF-S1-03 / C U-03`。仅把 `1` 改成 `2`，本轮 `GraphContents.differences` 与 `CausalIndex.signature(...).differences(...)` 均返回 `[]`。**验收**计数进入内容与工作位置签名，`1→2` 和 `1→3` 均报差异，省略字段与显式 `1` 等价，每项工作保留单一端点对。[内容比较](/home/prologue/src/python/prologue/verification/core/graph_contents.py:344) · [工作位置](/home/prologue/src/python/prologue/verification/core/action_order.py:50) · [签名](/home/prologue/src/python/prologue/verification/engine.py:392)

**MF-04 · 受检 i64 溢出诊断 · 3/3 共识。** 映射 `A MF-4 / B GB-03 / RC-08 / A S1-MF-03 / B MF-S1-04 / C U-04`。三方裸机结果确认时间溢出错报 `invalid_value`，例如 `U=INT64_MAX−1` 加两段 `1 ns`，以及 `replay` 中 `INT64_MAX−1 + 2`。`TensorCopy`、工作特征、trace 计数和表达式还存在同类出口。**验收**统一受检加乘和表达式边界诊断，主 CLI、local helper、batch 保留 `overflow` 和可定位字段。`INT64_MIN / -1` 及相应 `%` 按已锁定语义报 `overflow`，除零保持 `invalid_value`，失败不发布工件。[Timeline](/home/prologue/src/engine/core/serving/execution/timeline.cpp:39) · [replay](/home/prologue/src/engine/tools/commands.cpp:115) · [表达式](/home/prologue/src/engine/core/contracts/expression.cpp:57) · [入口](/home/prologue/src/engine/tools/main.cpp:22)

**MF-05 · 不透明 ID、绑定和拓扑平局 · 3/3 共识。** 映射 `RC-03 / A S1-MF-04 / B MF-S1-05 / C U-06`。把 ID 改为 `10/11` 后 Python 真正的边界读取抛出 `IndexError`。Gemini B 裸机还测得 `action-layouts` 导出 `0/1`，以及两个不可比具名端口互换 ID 后 `LayoutId` 改变。**验收**两端按显式 ID 解引用，对外绑定保留源 ID，语义锚点决定并列拓扑槽。对同一 DAG 同时做数组置换、稀疏重编号、不可比端口换号，比较 `LayoutId`、绑定与执行时刻。[ID 映射](/home/prologue/src/engine/core/graph/wire_ids.hpp:15) · [拓扑](/home/prologue/src/engine/core/graph/dependency_order.hpp:39) · [CLI 绑定](/home/prologue/src/engine/tools/commands.cpp:220) · [Python 边界](/home/prologue/src/python/prologue/verification/core/graph_contents.py:235)

**MF-06 · 已废字段和未引用坏计数被接受 · 3/3 共识。** 映射 `RC-04 / A S1-MF-05 / B MF-S1-06 / C U-07`。A、B 裸机确认混入 `parts` 和 `parts_ns` 后仍退出 `0` 并发布。Codex 另确认 `cost-points` 的 `points=[]` 可绕过定义中的 `repeat_count=0`。模板反序列化已检显式正值，模板通用验证仍缺这条不变量。**验收**在 graph、template、cost 定义与 `execute` timing 边界封闭已迁移形状，检查全部定义。夹带旧字段、未引用坏计数、布尔和浮点计数均拒绝，默认 `1`、`initial_inputs: "ready"` 和可选 `boundaries` 继续通过。[图](/home/prologue/src/engine/core/graph/graph.cpp:111) · [模板读取](/home/prologue/src/engine/core/templates/library.cpp:174) · [模板验证](/home/prologue/src/engine/core/templates/validation.cpp:170) · [cost-points](/home/prologue/src/engine/core/performance/work_costs.cpp:255) · [timing](/home/prologue/src/engine/tools/commands.cpp:126)

**MF-07 · 容器父截止及清理 · 3/3 共识。** 映射 `GB-05 / RC-06 / A S1-MF-07 / B MF-S1-08 / C U-08`。源码因果明确。若 `create` 耗时 `0.3 s`，`+0.1 s` 余量会使父端提前约 `0.2 s`。预测 core 失败也可跳过 control 等待，`docker ps`／`rm` 自身无截止。**验收**以 CPU 夹具覆盖慢启动、core 先退出、取消、守候及 Docker 清理无响应，记录实际 TERM、至少 5 秒宽限和刷盘、最后的有界回收，按 BR-05 确定起算点。[production](/home/prologue/src/python/prologue/host/acquisition/production.py:134) · [capture](/home/prologue/src/python/prologue/host/acquisition/capture.py:102) · [prediction](/home/prologue/src/python/prologue/host/workflow/prediction.py:210) · [清理](/home/prologue/src/python/prologue/host/runtime/docker.py:18)

**MF-08 · `ActionLayout` 的独立状态权限声明 · 2/3 多数，保留 B 异议。** 映射 `RC-02 / A S1-MF-06 / B SI-S1-01 / C U-05`。源码确认 `slots[...].insert(access)` 让访问生成自身权限。接收端对手工缺槽、只读槽写入的拒绝成立，生产端仍会合成权限。**验收**依 BR-02 从正常生产入口输入独立声明，有状态访问时拒绝缺声明与只读写。不同 scope 的同名槽可独立授权。单槽是否足够以真实动作切面证明，运行 ID 保持在结构摘要之外。[生产端](/home/prologue/src/engine/core/graph/graph.cpp:359) · [接收端](/home/prologue/src/engine/core/serving/execution_inputs.cpp:36) · [外层身份](/home/prologue/src/engine/tools/commands.cpp:230)

**MF-09 · Manifest 预映像缺 `kind` · 2/3 多数，保留 Codex 异议。** 映射 `RC-09 / A S1-MF-01 / B MF-S1-07 / C U-14`。Python 实测 `{}` 可产生 Manifest 摘要，C++ 也只特判 Release。本轮另重算 637 字节正向量 `67b7ff7a…4152ae`，同一七字段正文的 Manifest 错域摘要 `bf4a0f93…e96fec` 已被 `validate_release` 拒绝。**验收**按 BR-03 在双端拒绝缺失或无效 `kind`，接受合法具名 Manifest 预映像，并用独立错域向量确认 Release 拒绝错域、额外字段和错误捕获集合。[C++ 域](/home/prologue/src/engine/core/contracts/json.cpp:287) · [Python 域](/home/prologue/src/python/prologue/common/io.py:195) · [现有测试](/home/prologue/src/engine/tests/stage1.py:99)

### Should Improve · 8 项

| 编号 | 联合落点与锚点 |
|---|---|
| **SI-01 · 收据选择与制品信任** | 实测 `NativeEngineRunner(None, …, tool="prologue_local_graphs")` 选主 ELF 后 SHA 失配。按 `tool` 找路径及身份，按 BR-05 裁定整份版本比较。保持受控只读位点、双重校验和 `close_fds=True`。[Runner](/home/prologue/src/python/prologue/host/runtime/native.py:25) |
| **SI-02 · 本机进程组回收时序** | 审查先 `wait()` 后对旧 PGID 发信号的窗口。组长退出后同组子进程仍可存活，Codex 已用生产函数实测回收。验收保留这条路径，单独确认 PID 重用风险的处理。[回收与探针](/home/prologue/src/python/prologue/host/runtime/native.py:51) |
| **SI-03 · Trace 白名单、真实退休和删旧** | **2/3 多数定 SI，保留 A 的 MF。** 本轮复现未知 `kind` 被接受、真正退休 ID 被拒。按 BR-04 增加类型边界与真实退休负例，删除无调用的旧 `ContextValues.declare`。[Reader](/home/prologue/src/python/prologue/verification/engine.py:63) · [旧方法](/home/prologue/src/python/prologue/verification/engine.py:195) · [现有负例](/home/prologue/src/engine/tests/stage1.py:268) |
| **SI-04 · 逐头净室审计** | 每个公开头独立语法检查和 `-H`，消除聚合 PCH 的遮蔽。第一方编译参数已齐，vendor C 是否纳入按 BR-06。[头文件门](/home/prologue/src/engine/tests/header_audit.cmake:1) · [目标选项](/home/prologue/src/engine/CMakeLists.txt:82) |
| **SI-05 · 独立往返断言** | F05 核对具体跨边和被保护切点，`NativeInputs` 的实测坐标和布局预期由原始事实固定，保留实际 CPU UDS 往返。[F05](/home/prologue/src/engine/tests/stage1.py:375) · [UDS 夹具](/home/prologue/src/engine/tests/stage1.py:515) |
| **SI-06 · 离线入口和验证环境** | 文档入口在已预置无网镜像运行，自检机器校验三项各注册一次。明确 SciPy/SymPy 的预置或复用来源，避免手工 wrapper 成为隐含前提。[README](/home/prologue/README.md:23) · [自检](/home/prologue/src/python/prologue/host/cli/self_check.py:10) · [镜像](/home/prologue/docker/images/modeling/Dockerfile:8) |
| **SI-07 · 跨卷暂存成本** | **2/3 多数定 SI，保留 Codex 的 NH。** 主 ELF 约 5.8 MB，构建目录与默认暂存卷在已测宿主机上不同。仅在可信、可写同卷目录优先建槽，保留 `EXDEV` 校验和清理；缓存版本需绑定固定制品身份。[暂存](/home/prologue/src/python/prologue/host/runtime/native.py:124) |
| **SI-08 · `chmod a-w` 增量重链核验** | **2/3 建议改善，Codex 建议有复现才处理。** 已确认 ELF 为 `0555`，收据用了 `--clean-first`。先测固定链接器下非 root 普通增量重链；若失败，再修并验收失败时保留旧制品及正常构建后的只读位。[构建规则](/home/prologue/src/engine/CMakeLists.txt:104) · [收据命令](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:58) |

### Nice to Have · 2 项

| 编号 | 联合落点与锚点 |
|---|---|
| **NH-01 · Legacy 借用及退场** | 局部删除 `JsonValue` 的临时对象借用重载，按 Stage 2/3/5 迁移活跃消费者后退出过渡桥。[借用入口](/home/prologue/src/engine/core/legacy/json_io.hpp:24) · [分阶段范围](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:623) |
| **NH-02 · 测试 helper 可选静态化** | **2/3 认为可选，Codex 认为应保留工具链边界。** 已确认 helper 动态要求 `GLIBCXX_3.4.32`。静态化可服务裸机单程序调试，完整 `self-check` 仍涉及容器路径和编译负测。[CTest 注册](/home/prologue/src/engine/CMakeLists.txt:122) · [验收场地](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:74) |

### Leave Alone · 3 项

| 编号 | 联合落点与锚点 |
|---|---|
| **LA-01 · `GLOB_RECURSE` 确定性** | A、B 的排序建议保留于追溯。本机 `cmake --help-command file` 确认 3.6 起结果按字典序，项目最低 3.20，其余路径按固定顺序 append。现有问题假设被工具证据推翻。[最低版本](/home/prologue/CMakeLists.txt:1) · [指纹生成](/home/prologue/src/engine/CMakeLists.txt:89) |
| **LA-02 · 已验证的基础设施** | 保留净室目标、OpenSSL 移除、`JsonDocument` 所有权、自包含 SHA、浮点规范化、写一次发布机制和两份生产 ELF。保留 Runner 固定制品、受控路径及零继承 FD 的架构，权限边界按 SI-01。[目标](/home/prologue/src/engine/CMakeLists.txt:11) · [所有权](/home/prologue/src/engine/core/contracts/json.hpp:140) · [Runner](/home/prologue/src/python/prologue/host/runtime/native.py:124) |
| **LA-03 · 已验证的图与计时骨架** | 保留四向可达、已证明的保护切点、零成本 `Order` 和计价单乘。粗化资格与下游结构验证分别由 MF-02、MF-03 收口。[可达性](/home/prologue/src/engine/core/graph/reachability.cpp:10) · [切点](/home/prologue/src/engine/core/graph/projection.cpp:238) · [单乘](/home/prologue/src/engine/core/serving/service_times.cpp:37) |

## 四、保留分歧与少数派异议备忘录

| 争点 | 保留意见 |
|---|---|
| **MF-08 · `RC-02`** | **B 的 1/3 异议。** 接收端已正确拒绝，从可选 `state_slots` 开始即可兼容已有观测，生产声明应列 SI。A 与 Codex 坚持自授权限是门控。关于身份，三方均排除把运行 `ActionId` 纳入预映像。Codex 的独立附加诉求是给真实多动作布局保留在线归属；A 认为当前单动作提取可使用槽 `0`。 |
| **MF-09 · `RC-09`** | **Codex 的 1/3 异议。** L638 约束具名清单，L903 则明确要求散列相同七字段正文产生负例。现有 `validate_release` 正确拒绝该值，活跃具名 Manifest 入口尚未接入。A、B 仍将双端公开摘要入口的形状检查列为 MF，并通过独立散列保全 L903。 |
| **SI-03 · `RC-07`** | **A 的 1/3 升级提案。** 未知 `kind` 应作为封闭 schema 门控，A 将其并入工作读入修复。B、Codex 同意修，但列 SI。三方将“双端”落实到实际生产者与消费者，保留真实退休负测。 |
| **MF-02 · `RC-01`** | 分歧在资格证据和改动范围。A 接受一部分同源 `Submission` 或当前 DAG 中的延续语义，B 强调合法零延迟延续应保留，Codex 要求核验实际接受或等待事实。三方均保留 Stage 5 正式签名边界。 |
| **SI-01／SI-02／SI-07 · Runner** | A、B 倾向同批核对收据版本和优先同卷。Codex 保留强制不可变性的条件性要求，将跨卷性能列为 NH，并以组长先退出的反例限制任何跳过回收的方案。 |
| **LA-01／SI-08／NH-02 · 构建** | A、B 的显式排序主张保留，但工具证据已推翻非确定性假设。A、B 提出 `PRE_LINK rm -f`，Codex 要求先复现增量重链失败。A、B 提议静态 helper，Codex 保留容器内完整 CTest 的场地要求。A 对 vendor C 五项告警持 Leave Alone，交 BR-06 裁决。 |

[Gemini A 异议原文](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-gemini-a.md:21) · [Gemini B 异议原文](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-gemini-b.md:19) · [Codex 异议原文](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-codex.md:39)

## 五、全量 Round 1 与 Round 2 发现零遗漏追溯矩阵

### Round 1

`A-MF-*`、`GA-MF-*` 等引用是 A 原编号的别名。B 的 Round 1 Leave Alone 在正文未编号，B 在 Round 2 将其称为 `GB-08`。

| Gemini A | Gemini B | Codex |
|---|---|---|
| `MF-1 → MF-01` | `GB-01 → MF-01` | `RC-01 → MF-02` |
| `MF-2 → MF-02` | `GB-02 → MF-02` | `RC-02 → MF-08` |
| `MF-3 → MF-03` | `GB-03 → MF-04` | `RC-03 → MF-05` |
| `MF-4 → MF-04` | `GB-04 → SI-01` | `RC-04 → MF-06` |
| `SI-1 → SI-01, SI-02, SI-07` | `GB-05 → MF-07` | `RC-05 → SI-01` |
| `SI-2 → LA-01` | `GB-06 → LA-01, SI-08` | `RC-06 → MF-07` |
| `SI-3 → SI-03, SI-06` | `GB-07 → MF-02, NH-02` | `RC-07 → SI-03` |
| `NH-1 → MF-02, NH-01` | `GB-08 → LA-02, LA-03` | `RC-08 → MF-04` |
| 正面核验 → `LA-02, LA-03` | | `RC-09 → MF-09` |
| | | `RC-10 → SI-04` |
| | | `RC-11 → SI-05` |
| | | `RC-12 → SI-06` |
| | | `RC-13 → NH-01` |
| | | `RC-14 → LA-02` |
| | | `RC-15 → LA-03` |

[Round 1 A](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r1-gemini-a.md) · [Round 1 B](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r1-gemini-b.md) · [Round 1 Codex](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r1-codex.md)

### Round 2

| Gemini A | Gemini B | Codex |
|---|---|---|
| `S1-MF-01 → MF-01, MF-09` | `MF-S1-01 → MF-01` | `U-01 → MF-01` |
| `S1-MF-02 → MF-02` | `MF-S1-02 → MF-02` | `U-02 → MF-02` |
| `S1-MF-03 → MF-04` | `MF-S1-03 → MF-03` | `U-03 → MF-03` |
| `S1-MF-04 → MF-03, MF-05` | `MF-S1-04 → MF-04` | `U-04 → MF-04` |
| `S1-MF-05 → MF-06, SI-03` | `MF-S1-05 → MF-05` | `U-05 → MF-08` |
| `S1-MF-06 → MF-08` | `MF-S1-06 → MF-06` | `U-06 → MF-05` |
| `S1-MF-07 → MF-07` | `MF-S1-07 → MF-09` | `U-07 → MF-06` |
| `S1-SI-01 → SI-01, SI-02, SI-07` | `MF-S1-08 → MF-07` | `U-08 → MF-07` |
| `S1-SI-02 → LA-01, SI-08` | `SI-S1-01 → MF-08` | `U-09 → SI-01` |
| `S1-SI-03 → SI-03, SI-06` | `SI-S1-02 → SI-01, SI-02, SI-07` | `U-10 → SI-03` |
| `S1-SI-04 → SI-04` | `SI-S1-03 → SI-03` | `U-11 → SI-04` |
| `S1-SI-05 → SI-05` | `SI-S1-04 → LA-01, SI-08` | `U-12 → SI-05` |
| `S1-NH-01 → NH-02` | `SI-S1-05 → SI-04` | `U-13 → SI-06` |
| `S1-NH-02 → NH-01` | `SI-S1-06 → SI-05, SI-06` | `U-14 → MF-09` |
| 未编号 `LA ① → LA-02, SI-04` | `SI-S1-07 → SI-03, SI-06` | `U-15 → SI-02` |
| 未编号 `LA ② → LA-03` | `NH-S1-01 → NH-01` | `U-16 → SI-07` |
| | `NH-S1-02 → MF-02, NH-01, NH-02` | `U-17 → NH-01` |
| | `LA-S1-01 → LA-02` | `U-18 → SI-08` |
| | `LA-S1-02 → LA-02, LA-03` | `U-19 → LA-01` |
| | | `U-20 → NH-02` |
| | | `U-21 → LA-02, LA-03` |

[Round 2 A](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-gemini-a.md:37) · [Round 2 B](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-gemini-b.md:30) · [Round 2 Codex](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/debate-codex.md:59)

## 六、`builder-codex` Stage 1 Step 3R 返工修订与二轮复审放行检查单

- [ ] **裁决与范围。** 将 `BR-01..06` 和纳入本轮的 SI 逐条落到返工清单。保留 `f296662` 基线、冻结数据与文档、`0` NPU 卡秒。提交和封板由 `coordinator` 执行。
- [ ] **`stage1_codec_digest`。** 生产 C++／Python 对拍全部非 NUL 控制字符键值及摘要，保留五组模板黄金向量、`Fraction` 浮点预言机、NIST SHA 边界、删除右值借用编译负测和写一次发布。运行具名 Manifest 缺 `kind` 负例、637 字节 Release 正例、独立构造的 L903 错域负例，以及额外字段、错误 `capture_ids`、事后回边拒绝。[测试入口](/home/prologue/src/engine/tests/stage1.py:95) · [Release 向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:900)
- [ ] **`stage1_graph_trace`。** 覆盖 Host 左／右内部切点、受保护端口／`State`、Stream 提交切点和 Python 拒绝半 span 重复证明。验证同释时序 `12 ns`、合格同点 `10+10=20 ns`、异步 `15/12`、F04 `121/102`、F05 具体出边、dequeue 间零成本 `Order`。验证仅修改 `repeat_count` 必报差异，`2×INT64_MAX` 与时间推进越界报 `overflow`。并验收稀疏 ID、分支数组置换、旧字段、未引用坏计数、正常生产端缺声明／越权、四向可达、真实代际退休以及 C++ → Python → C++ CPU Unix socket 往返。[锁定向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:676) · [图与 trace 验收](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:72)
- [ ] **`stage1_native_runner` 与剩余容器。** 校验双 ELF、收据信息、哈希／版本错配、零继承 FD、`link-templates` 的真实宿主路径、`serve-batch` 上限及 `local_graphs actions|expand`。分别记录短宽限和生产 `5.0 s` 的顽固进程组回收。以 CPU 测试验证慢启动、core 先退、取消和 Docker 响应超时，确保 control 获得完整终止宽限。[Runner 验收](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:73)
- [ ] **离线 Release 及计时门。** 在 `prologue-modeling:ubuntu24.04` 用 `--runtime runc --network none` 零警告重建，保留 `-ffp-contract=off`，核验净室 include 和已裁定的告警范围。用 `ctest --show-only=json-v1` 证明三项各注册一次。分别记录 C++ 子门和三项并行 `ctest --parallel 3`，按本轮检查单核验 `<2.0 s`，再独立记录 `prologue-cli self-check --build-dir <dir>` `<5.0 s`。构建、安装和生产 5 秒宽限测试分账。[计时规约](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:67)
- [ ] **openEuler 22.03 裸机。** 在 AArch64/glibc 2.34 对新 `prologue` 与 `prologue_local_graphs` 各运行 `LC_ALL=C readelf -h -l -d -V`，核对 AArch64、无 `PT_INTERP`、无 `DT_NEEDED` 和动态版本依赖，比对相同 SHA 与 `--version-json`。实际运行 `project`、`action-layouts`、`local_graphs actions|expand`、CPU `AF_UNIX serve`，检查退出码与产物内容。[制品规约](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:55)
- [ ] **卫生与复审。** 跑 `/root/.local/bin/ruff check --no-cache src example`，记录导入图无环和阻断 Torch／设备 SDK 后的 `common`、`host`、`verification` 动态导入结果。确认 `.pyc`／`__pycache__` 为零、`git diff --check` 通过。更新 `build-receipt.md`，登记最终 SHA、测试命令、退出码、墙钟、裸机证据、`0` NPU 卡秒和各 `MF` 的反例结果。三方复审确认无剩余 Must Fix 后交 `coordinator` 终裁。[交付规约](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/spec.md:74)

本轮只读合议报告由审查庭整合落盘，仓库业务文件未改动，NPU 用量为 `0`。离线全量重建、完整 CTest、非 root 增量重链和新制品裸机 UDS 烟测仍属于 Step 3R 实证门。
