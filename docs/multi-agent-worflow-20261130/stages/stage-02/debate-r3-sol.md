# Stage 2 Step 4R-2 三轮交叉辩论书 · reviewer-sol

**建议暂缓封板，评级 D。** 交叉核验后归并为 **5 项 Must Fix、5 项 Should Improve、1 项 Nice to Have、1 项 Leave Alone**。Neon 的镜像构建阻塞成立。Astra 的四项阻塞均有对应源码证据，其中 overlap 判定与映射因果分别和 Sol 的两项发现合并。Sol 原报的 packing 见证、串行错端点和 ABI 原地签名变化均确认机制成立，独立处置降为 `Should Improve`。本书给出 Sol 的交叉裁定，四方最终定级待合议。`docs/review-contract.md:253`、`:264`、`:265`。

归档路径为 `docs/multi-agent-worflow-20261130/stages/stage-02/debate-r3-sol.md`。审查基线为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang 固定于 `4e155ecc31af486c2878af4943a41c8378f69525`，两份 Release ELF 的 SHA-256 均与 v3 收据一致。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:3`、`:9`、`:10`。

## 一、统一编号映射与最终定档

| 统一编号 | 四方原编号 | 立场与定档 | 决定性源码 |
|---|---|---|---|
| `U3-MF-01` | Neon `MF-R3-01` | **Confirm · Must Fix** | `.dockerignore:1`，`docker/images/sglang/Dockerfile:12`、`:14`，`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165` |
| `U3-MF-02` | Sol `R3-MF-02`、`R3-ASTRA-01` | **Confirm / Merge · Must Fix** | `src/python/prologue/host/libraries/release.py:254`、`:315`，`src/engine/core/templates/library.cpp:476` |
| `U3-MF-03` | Sol `R3-MF-04`、`R3-ASTRA-02` | **Confirm / Merge · Must Fix** | `src/engine/core/templates/interface.cpp:71`、`:210`，`src/engine/core/templates/instance.cpp:316`、`:323` |
| `U3-MF-04` | `R3-ASTRA-03` | **Confirm · Must Fix** | `src/engine/core/templates/bindings.cpp:191`、`:200`、`:210`、`:227` |
| `U3-MF-05` | `R3-ASTRA-04` | **Confirm · Must Fix** | `src/engine/core/templates/selection.cpp:354`、`:629`，`src/engine/core/graph/types.cpp:126`，`src/engine/core/graph/graph.cpp:749` |
| `U3-SI-01` | Sol `R3-MF-01` | **Confirm / Re-tier · Should Improve** | `src/engine/core/templates/selection.cpp:188`、`:227`，`src/engine/core/graph/state.cpp:98` |
| `U3-SI-02` | Sol `R3-MF-03` | **Confirm / Re-tier · Should Improve** | `src/engine/core/templates/selection.cpp:548`，`src/engine/core/templates/production.cpp:380`、`:588`，`src/engine/core/graph/graph.cpp:780` |
| `U3-SI-03` | Sol `R3-MF-05` | **Confirm / Re-tier · Should Improve** | `src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:77`、`:90`、`:105` |
| `U3-SI-04` | `R3-ASTRA-05` | **Confirm · Should Improve** | `src/python/prologue/host/libraries/templates.py:46`、`:147`，`src/engine/adapters/sglang/templates.cpp:385` |
| `U3-SI-05` | `R3-ASTRA-06` | **Confirm · Should Improve** | `src/engine/core/templates/selection.cpp:63`、`:435`、`:481` |
| `U3-NH-01` | Carbon `C-R3-NH-01` | **Confirm · Nice to Have** | `src/engine/core/templates/selection.cpp:579`、`:590`，`src/engine/core/graph/state.cpp:142` |
| `J-LA-01` | 四方 `J-LA-01`、`R3-ASTRA-07` | **Confirm / Merge · Leave Alone** | `docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r2.md:12`，`src/python/prologue/host/runtime/native.py:95` |

矩阵覆盖全部 **13 个独立发现编号**及延期项。两个重复根因各合并一次。Astra-04 的运行期 copy 溢出与 Sol-01 的静态 packing 见证采用不同判定路径，分别验收。

## 二、五项封板阻塞

### `U3-MF-01` · 仓库根构建上下文泄漏子模块 Git 元数据

Compose 指定仓库根为上下文。根 `.dockerignore` 首行的 `.git` 漏掉 `third_party/sglang/.git`，无 Dockerfile 专用忽略文件覆盖该规则。本机确认后者为 **46 B 普通 gitfile**。SGLang Dockerfile 整树复制子模块；暂存目录同时具有 `.git` 和 `python/sglang/srt` 时，补丁器的 checkout 判据成立，在读取和写入六个目标文件前拒绝。触发的是**暂存根含 checkout 标记**，与新增的“目标路径分量含 `.git`”检查是两个独立条件。Control 镜像依赖这个 SGLang 基础镜像。`.dockerignore:1`，`docker/compose/inference.yml:41`，`docker/images/sglang/Dockerfile:12`、`:14`，`docker/images/control/Dockerfile:1`，`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165`。

Neon 在 Docker 24.0.7 的默认、legacy builder、BuildKit 三种模式下复现。本轮用真实 gitfile 和实算六对补丁哈希驱动内存暂存树，确认有 gitfile 时 **0 次目标读取、0 次写入即拒绝**，去掉后六份已补丁文件全部通过哈希检查。v3 收据的 collector/control 探针从本地已有 SGLang 基础镜像重建包装层，其成功与冷建基础镜像失败可以同时成立。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r3-neon.md:41`、`:96`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:57`、`:94`。

**最小收口。** 将根规则改为 `**/.git`，保留补丁器的 checkout、路径、revision、软硬链接和哈希检查。若另有受支持的自建上下文明确绕过根忽略规则，可在其 Dockerfile 入口清除**镜像暂存副本**的 gitfile。上游已有无元数据安装的 `fallback_version`。验收用真实仓库根上下文及无缓存构建，确认暂存树不含 gitfile、补丁层通过、安装完成，并以新建基础镜像重建 Control。此配置修复单独不要求重编 C++。`third_party/sglang/python/pyproject_npu.toml:149`、`:154`。

### `U3-MF-02` · 真实 overlap pair 的资格值未被发布入口验证

本轮在真实 `template_projection()` 上复验了两个方向。两恒真守卫的真实 pair 可由 `equivalent` 改为 `disjoint`，`x==1` 与 `x==2` 的真实 pair 可由 `disjoint` 改为 `equivalent`。两者都保留原对象地址、pair、来源和投影摘要。只替换落盘函数后，调用真实 `TemplateCatalog.write_shard()`，两个变体均到达 manifest 写入点。C++ 读端从投影重建资格并比较完整文档，会拒绝这一字段差异。既有“伪造地址”负例和本轮“真实地址、伪造语义”负例覆盖不同边界。`src/python/prologue/host/libraries/release.py:254`、`:269`、`:315`、`:364`，`src/engine/core/templates/library.cpp:473`、`:476`，`src/engine/core/templates/identity.cpp:236`，`src/engine/tests/stage2.py:1589`。

**最小收口。** 在新 release 接纳模板的边界复用 C++ 权威验证，避免在 Python 复制证明器。两个单字段变体都应在提交前拒绝，未篡改 pair 继续通过，旧 release 指针及资产保全。

### `U3-MF-03` · 根接口只证明单成员，实际序列能改变因果

Astra 的同槽反例使用非串行 service，一级模板包含根入边、子工作和根出边。`K=1` 有 `in→out`。`K=2` 时，实际展开只接首成员入口与末成员出口，中间无相邻边，因此根两端不可达。选择器对这条非串行资源不要求相邻 `Order`，查询仍为两个成员数公布同一个非空接口。独立可达性重算为 **`True / False`**。合法并行图可展开却带着错误的接口保证，足以维持阻塞。`src/engine/core/templates/selection.cpp:518`、`:633`，`src/engine/core/templates/interface.cpp:71`、`:210`，`src/engine/core/templates/instance.cpp:323`。

Sol 的异槽反例给出同根的另一方向。A 独有根入边，B 独有根出边，相邻边从 A 完成接到 B 开始，加上根反边 `out→in` 后，两个单分支分别无环，`[A,B]` 则成环。本轮按实例发射规则独立重算，结果为 **无环、无环、成环**。这两项共同要求证明实际序列的根因果和无环性。`src/engine/core/templates/interface.cpp:71`、`:126`、`:220`，`src/engine/core/templates/instance.cpp:302`、`:316`、`:322`。

**最小收口。** 共用实际首尾和相邻接边语义，只有经证明兑现相同根因果的序列才共享 `InterfaceId`。证据不足时拒绝共享或使用可证明的不同资格。保留根限定和并行正例，禁止朴素因果交集。回归同时断言 `K=1/2` 同槽重复、A/B 换序、混合反边成环，并以展开图独立核对边界可达性。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r2.md:24`。

### `U3-MF-04` · 中间证书替换祖先 KV 坐标上限

本项修正 Sol 盲审对 `U2-MF-05` 的关闭判断。祖先和中间帧都有证书，若同池、同 owner、同 `kv:1`、同代际且均只读，中间帧依然可用自己的 `[32,48)` 覆盖祖先的 `[16,32)`。持证分支构造 `granted` 时取本帧坐标，对上级只核对权限和代际，随后整体替换 `effective`。末端无证帧虽校验实际 `state_input`，比较基准已被替换。每 token **64 B** 时这两个切片均满足实际反序列化要求。现有回归的 `token_bytes=2` 向量直接进入内存 verifier，适合检验比较分支，不能证明合法切片往返。`src/engine/core/templates/bindings.cpp:191`、`:200`、`:210`、`:227`，`src/engine/core/graph/state.cpp:153`、`:167`，`src/engine/tests/stage2_templates.cpp:658`。

**最小收口。** 有继承上限的持证跳也要验证本跳绝对 KV 坐标，并继续传递收窄后的上限。用合法切片从库读入验证到实例化覆盖 A→B→C 换区间，断言 `unauthorized_rebinding`。保留原坐标、已登记 `participant/rank0` 和非委托重定位正例。模板导入的闭合叶路径可继续保持现有范围，递归源库先经过共同验证。`src/engine/core/templates/validation.cpp:294`，`src/engine/core/templates/local.cpp:61`、`:90`，`src/engine/core/templates/instance.cpp:424`。

### `U3-MF-05` · 单候选的实际 copy 溢出仍可报 `covered`

沿用现有 `copy_guard` 编译出的单条模板，`shape=[4,width]`、`element_bytes=2`。`width=2^60` 是合法 `int64`，也通过非负守卫。首次合并直接保存候选，因此没有第二候选触发的几何比较。它不匹配原始 `width=4` 的观测，查询仍返回 `covered`。独立算得字节数是 **`2^63`**，实例化图校验必在 `/copy/operand_bytes` 的受检乘法处拒绝。这来自正常编译入口和公开调用域，和 Sol 的人工 packing 见证应分档。`src/engine/tests/stage2.py:774`、`:792`，`src/engine/core/templates/selection.cpp:354`、`:629`、`:642`，`src/engine/core/graph/types.cpp:126`，`src/engine/core/graph/graph.cpp:749`。

**最小收口。** 公布覆盖前，复用 `TensorCopy::bytes` 检查所选实例实际绑定后的 copy 几何，包括已选成员，给不可物化输入结构化诊断。用同一个编译产物核对 query 和 instantiate：零尺寸及最后一个不溢出的 `width=2^60−1` 保持可用，`2^60` 不得为 `covered`，负值与 `INT64_MIN` 的原拒绝路径继续通过。

## 三、Sol 自审降档与同行非阻塞项

| 编号 | 校准理由与收口断言 |
|---|---|
| **`U3-SI-01` · packing 静态见证** | **确认 `R3-MF-01`，由 MF 降为 SI。** 单行首维 33、行宽 16/32 的手造候选，两侧均无有效输入能填满目标。比较器仍可把数值差异升级为歧义，但正常采集的 `TensorObservation::read` 会执行 `bind_rows`，当前证据未显示合法采集产物出现这类虚假歧义。对不可能填满或缺少成员几何的静态见证保留 `unproven_template`，补 33 的负例及原 17 的有效行范围对照。`src/engine/core/templates/selection.cpp:227`、`:712`，`src/engine/core/graph/state.cpp:98`，`src/engine/core/graph/types.cpp:163` |
| **`U3-SI-02` · 串行边的首尾资格** | **确认 `R3-MF-03`，由 MF 降为 SI。** `enter₀→enter₁` 可通过结构读端的引用检查和选择器的同资源检查，实际连续性仍要求 `finish₀→enter₁`。本轮反例依赖手造错误相邻边。正常编译先校验源图，现有缺边的 `K=1→2` 回归仍成立，尚未举证生成的相容合法产物只保留这条错边。补实际首尾端点断言，把“有边但端点错”纳入 `U3-MF-03` 的映射回归，并保留正确链和独立并行对照。`src/engine/core/templates/validation.cpp:220`，`src/engine/core/templates/selection.cpp:548`，`src/engine/core/templates/production.cpp:380`、`:588`，`src/engine/core/graph/graph.cpp:780` |
| **`U3-SI-03` · ABI 原地改默认值** | **确认 `R3-MF-05`，由 MF 降为 SI。** 本轮重新实测，保持模块、owner、函数身份，主动设置 `__defaults__=(None,)` 后，hook 和原生回调各执行一次。清缓存后完整校验立即报 `unsupported_abi`。这是有效的加固反例，现役激活和重载路径尚无原地改写默认值的生产者证据，模块、owner、函数、别名对象替换的既定用例仍通过。将实际校验依赖的默认参数状态纳入失效判断，断言变化后业务计数为 0，稳定快照仍只做一次完整核验。`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:77`、`:90`、`:105`，`src/engine/tests/stage2.py:973` |
| **`U3-SI-04` · 初始化回读漏 rank 1** | **确认 `R3-ASTRA-05`，维持 SI。** 本轮调用真实 `TemplatePublication.observe()`，两 PP shard 均完成初始化登记，进入回读队列的只有 rank 0。域规范化删除 `rank`，保留 `pp_rank`，而 `publish()` 只消费已登记检查。确认的是回读覆盖不足，现有原子提交与失败保全证据仍有效。为每个已初始化 shard 从自身直接观测构造查询，分别断言 rank 0/1 的保存版和链接版都被回读。`src/python/prologue/host/libraries/templates.py:21`、`:46`、`:147`，`src/engine/adapters/sglang/templates.cpp:385`，`src/engine/tests/stage2.py:1784` |
| **`U3-SI-05` · 同一子族重复解析** | **确认 `R3-ASTRA-06`，维持 SI。** 可用两个根守卫不同、但同族且共享等价单子链的 entry 保留两个候选。每层为每个候选重新解析同一个子族，深度 `d` 的该构造有 `Θ(2^d)` 次末层求解。增长界源自循环和递归结构，现有生产时延门仍通过。仅复用绑定、调用位置及候选语义均一致的子问题。用调用计数和反序输入检验消除重复，同时保住最小 `frame_address` 与不同守卫的行为。`src/engine/core/templates/selection.cpp:44`、`:63`、`:355`、`:435`、`:481` |
| **`U3-NH-01` · 无候选优先返回缺口** | **确认 Carbon `C-R3-NH-01`，维持 NH。** 已知根的坏 `members` 命中 `/work/members`，无根时先得到 `no_declared_candidates`，两种结果均无法实例化。可选统一类型诊断优先级，先补已知根和无根两种情形的断言，保持有效未知请求的缺口语义。`src/engine/core/templates/selection.cpp:579`、`:590`、`:611`，`src/engine/core/graph/state.cpp:142` |
| **`J-LA-01` · 延期项** | SGLang 工作树干净，521 B 冻结成本目录哈希一致。Stage 1 sibling 排序及 reap/drain 继续结转 Stage 6。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r2.md:12`，`src/engine/core/graph/graph.cpp:346`，`src/python/prologue/host/runtime/native.py:95` |

## 四、对 Carbon 全绿结论的质询

**确认性能门通过，驳回 `Must Fix = 0` 的封板推论。** Carbon 记录 C++ 累计 **21.33 ms**、CTest **5/5，1.84 s**、完整 self-check 外部墙钟 **2.398 s**，均在门槛内。报告显示的四个 C++ 分项合计 **21.19 ms**，保留原报告累计值，两个口径均通过。同版 ELF 的本机哈希核对一致。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r3-carbon.md:13`、`:25`，`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r2.md:76`。

Carbon 对 Batch A–C 的原反例复跑具有明确覆盖。512/1024 B、copy 非负守卫、缺相邻边的 `K=1→2`、直接继承坐标、闭表及原生对象替换均有通过证据。剩余阻塞分别落在**单候选**、**跨持证跳**、**实际多成员因果**和**真实 pair 的语义判定**，需要各自的负例。镜像冷建失败也超出了已有基础镜像上的包装验证。应保留现有通过项，将本书五项加入同版复审门。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r3-carbon.md:34`、`:40`、`:41`、`:46`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:94`。

本轮仓库零修改，NPU 用量为 0。Docker daemon 访问受限，实际构建失败采用 Neon 的实测；容器墙钟采用 Carbon 的实测。新增 C++ 反例依据源码和独立算术或拓扑核算，封板验收须补同版公开入口回归。
