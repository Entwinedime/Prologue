# Stage 2 Step 4R-3 独立终审报告 · reviewer-astra

## 一、总体裁决与封板建议

**评级 D。暂不准予 Stage 2 封板。** 12 项裁决中，8 项 `CLOSED`，4 项 `PARTIAL`，0 项 `OPEN`。其中两项按原裁决结转。两份发布 ELF、嵌入资产、离线构建和性能门控均与 v4 回执相符。封板阻塞集中在四处：成员因果证明使用了错误的可行序列集合，串行资源首尾判定遗漏内部断链，增量发布漏读一类待提交清单，打包张量的歧义证明缺少共同可实例化的输入。

| Must Fix | Should Improve | Nice to Have | Leave Alone |
|---:|---:|---:|---:|
| 4 | 0 | 0 | 2 |

四个阻塞按根因计数。②的两个反例合计一项。`Leave Alone` 对应⑩、⑫。评级依据是公开读端或查询端能给出错误的确定性结论，包括空输入得到错误的 `interface_id`。构建通过与这些反例可以同时成立。[审查契约 §4.1–4.2](/home/prologue/docs/review-contract.md:243)

## 二、Step 3R-3 十二项裁决核验矩阵

| 裁决 | 状态 | 核验结果 |
|---|---|---|
| ① Docker 根上下文冷建 | **CLOSED** | `**/.git` 与 `.personal` 已进入排除表。最终阶段直接继承 `sglang-patched`，随后执行安装。补丁器保留 checkout、修订及前后哈希检查。两种 builder 的四个精确 `COPY` 探针均按预期失败。我从锁定源码在内存中重算了六份补丁结果，全部匹配两份冷建日志。此次冷建实测终点是补丁阶段，最终安装层的承接由 Dockerfile 核验。[.dockerignore:1](/home/prologue/.dockerignore:1) · [Dockerfile:12](/home/prologue/docker/images/sglang/Dockerfile:12) · [补丁器:168](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:168) |
| ② 多成员因果闭包 | **PARTIAL** | 对指定槽序列，首末 `Order`、相邻边和实例化共用 `member_export`。摘要保留根与末成员的正长度可达关系，比较完整关系，未发现用交集抹去单分支路径。保留状态数至多 `2×` 活动槽数，转移枚举仍是二次量级。索引守卫与未设置空成员标志的 `K=0` 均有反例，见 MF-1。[interface.cpp:279](/home/prologue/src/engine/core/templates/interface.cpp:279) · [interface.cpp:319](/home/prologue/src/engine/core/templates/interface.cpp:319) · [instance.cpp:304](/home/prologue/src/engine/core/templates/instance.cpp:304) |
| ③ 多跳 KV 授权 | **CLOSED** | 换入新授权表前已按池、层、`token_bytes` 和区间包含关系收紧坐标。无局部坐标时继承上限，因此 A→B→C→D 的无坐标中继也不能放宽祖先授权。向量使用合法的 `64` 字节，`[16,32)` 通过，`[32,48)` 在读库与实例化均被拒。`participant/rank0` 已验证所有者映射通过，非委托实例仍按目标池映射。[bindings.cpp:135](/home/prologue/src/engine/core/templates/bindings.cpp:135) · [bindings.cpp:214](/home/prologue/src/engine/core/templates/bindings.cpp:214) · [instance.cpp:279](/home/prologue/src/engine/core/templates/instance.cpp:279) · [映射正例:675](/home/prologue/src/engine/tests/stage2_templates.cpp:675) · [中继测试:739](/home/prologue/src/engine/tests/stage2_templates.cpp:739) |
| ④ 单候选 copy 几何 | **CLOSED** | 固定候选在加入归并集合前检查，实际映射成员及其后代递归检查，比较多候选时也复用同一 `TensorCopy::bytes`。`fp16[4,width]` 的两个原生命令均覆盖 `0`、`2^60−1`、`2^60`、`−1`、`INT64_MIN`。前两者通过，临界溢出定位 `/copy/operand_bytes`，两个负值均被拒。[selection.cpp:213](/home/prologue/src/engine/core/templates/selection.cpp:213) · [selection.cpp:443](/home/prologue/src/engine/core/templates/selection.cpp:443) · [selection.cpp:530](/home/prologue/src/engine/core/templates/selection.cpp:530) · [types.cpp:126](/home/prologue/src/engine/core/graph/types.cpp:126) · [双命令测试:793](/home/prologue/src/engine/tests/stage2.py:793) |
| ⑤ 串行成员尾到头 | **PARTIAL** | 对内部已成链、首尾不同的成员，缺边、首→首、尾→尾、首→尾均不满足判词，尾→首通过。现有原生回归直接覆盖缺边、首→首和尾→首。多事件成员只检查唯一源、唯一汇，未证明二者之间所有事件形成连续串行链，见 MF-2。[interface.cpp:49](/home/prologue/src/engine/core/templates/interface.cpp:49) · [interface.cpp:128](/home/prologue/src/engine/core/templates/interface.cpp:128) · [selection.cpp:549](/home/prologue/src/engine/core/templates/selection.cpp:549) · [原生用例:426](/home/prologue/src/engine/tests/stage2_templates.cpp:426) |
| ⑥ v2 发布前原生核验 | **PARTIAL** | 归档 CLI、录制归档和 `LibraryRelease.publish` 均传递原生 runner。归档发布按路径去重，对实际暂存文件调用 `query-template`，先经 `sglang::read_library` 重建并比对整份文档，再执行原子 `rename`。双向改写均在 `/objects` 拒绝，旧指针、发布集、活动资产字节和硬链 inode 保全。Python 发布路径未重复实现 `prove_overlap`。会话增量中的支持分片仍有遗漏，见 MF-3。[CLI:87](/home/prologue/src/python/prologue/host/cli/commands/library.py:87) · [recording.py:148](/home/prologue/src/python/prologue/host/acquisition/recording.py:148) · [release.py:388](/home/prologue/src/python/prologue/host/libraries/release.py:388) · [原生比较:475](/home/prologue/src/engine/core/templates/library.cpp:475) · [双向改写:844](/home/prologue/src/engine/tests/stage2.py:844) |
| ⑦ 商余容量界 | **PARTIAL** | `shape[0] ≤ count × extent` 的必要条件实现正确。负值先被拒，零维不作除法，正维且零宽直接拒绝。其余以商、余数比较，全程无有符号乘法。含 `INT64_MAX` 的 729 组边界组合与任意精度乘法一致。33、17 行的比较得到 `unproven_template`，原 16 行正例能暴露真歧义。容量检查之后仍可能误报确定歧义，见 MF-4。[selection.cpp:188](/home/prologue/src/engine/core/templates/selection.cpp:188) · [types.cpp:98](/home/prologue/src/engine/core/graph/types.cpp:98) · [三组回归:305](/home/prologue/src/engine/tests/stage2_templates.cpp:305) |
| ⑧ ABI 原地属性漂移 | **CLOSED** | 独立重跑 `abi_reloads` 通过。快照对 `unwrap` 后的函数保存代码、模块、位置默认值、签名、展开后的关键字默认项及强引用。稳定连续两次调用只完整验证一次。替换位置默认值、原地修改关键字默认字典均在业务回调前触发 `unsupported_abi`，计数为零。正常受支持 ABI 的关键字默认字典为空，快路径随固定监视集合保持常量规模。[native_patch.py:86](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:86) · [快照:102](/home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:102) · [回归:1066](/home/prologue/src/engine/tests/stage2.py:1066) |
| ⑨ 双 PP rank 初始化回读 | **CLOSED** | 初始化从各自保存的分片构造请求域。保存版和对应链接版均进入原生查询。回归在实际调用前断言请求域等于当前清单域，最终精确断言 `{0: 2, 1: 2}`。[templates.py:51](/home/prologue/src/python/prologue/host/libraries/templates.py:51) · [回读循环:146](/home/prologue/src/python/prologue/host/libraries/templates.py:146) · [双 rank 测试:1884](/home/prologue/src/engine/tests/stage2.py:1884) |
| ⑩ 复杂度重构延后 | **CLOSED（按裁决延期）** | 保留既有候选递归与有界 overlap 求证。独立 C++ 测试组合在构建环境记录为 **0.022 s**。完整 CTest 外部墙钟 **1.896 s**，距 2 秒门槛 **0.104 s**。这两个耗时应分别解读。[selection.cpp:495](/home/prologue/src/engine/core/templates/selection.cpp:495) · [原始计时:88](/tmp/prologue-codex/stage2-r3-offline-final.log:88) |
| ⑪ 空根桶前检查 members | **CLOSED** | `admitted_members(work)` 位于根桶分支前。未知 action 加对象型 `members` 得到 `/work/members`，合法输入仍可走正常缺口诊断。[selection.cpp:576](/home/prologue/src/engine/core/templates/selection.cpp:576) · [state.cpp:142](/home/prologue/src/engine/core/graph/state.cpp:142) · [CLI 断言:810](/home/prologue/src/engine/tests/stage2.py:810) |
| ⑫ 冻结基线与结转 | **CLOSED（按裁决结转）** | gitlink、子模块 HEAD 均为 `4e155ecc31af486c2878af4943a41c8378f69525`，子模块状态及构建时清洁检查相符。成本目录与 HEAD 原始字节哈希相同，521 B。Stage 1 兄弟范围处理段不在本轮 diff 中，原生运行器版本握手与进程组边界文件无差异。[graph.cpp:346](/home/prologue/src/engine/core/graph/graph.cpp:346) · [native.py:207](/home/prologue/src/python/prologue/host/runtime/native.py:207) · [冻结检查日志:184](/tmp/prologue-codex/stage2-r3-host.log:184) |

## 三、产物、静态 ELF、嵌入字节与日志

下表为本轮直接读取文件、运行 `readelf -h -l -d -V` 和执行 `--version-json` 的结果。出现次数按完整原始文件字节串计算。

| 发布 ELF | 权限 | 字节数 | SHA-256 | SGLang 次数 | cost 次数 |
|---|---:|---:|---|---:|---:|
| `build/clean-stage2/prologue` | `0555` | 6,228,704 | `220d90ca559889f335363b051c61cedf9103c02d8eb8f823bcae875a3caf25da` | 1 | 1 |
| `build/clean-stage2/prologue_local_graphs` | `0555` | 4,875,912 | `f9cf976dc533eab71a09e5dbeb1e818d679357dac6f21f1da3625dd9bd85db7a` | 1 | 0 |

两份均为 AArch64 `EXEC`，`PT_INTERP`、`DT_NEEDED`、动态段、符号版本依赖各为 0。两份 UID 65534 副本与对应发布文件逐字节相同。两个版本响应均为 `abi_revision=1`、`contract_revision=2`，构建标识均为 `Linux-aarch64-GNU-13.3.0-Release-44bf9dcc84bc9f7300f088a6c7af6e7e801250c8cb47b3bd877b83b6766643bc`。[回执产物表](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:9)

SGLang 合同为 **14,585 B**，原始 SHA-256 为 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`，独立读取的共享摘要为 `c9e468f0c6ad31338fc33e0c7809d2184e308da0f1474bd3185cad1ce4e22c7e`。成本目录为 **521 B**，原始 SHA-256 为 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。四个嵌入计数与原始日志逐项一致。[原始计数:160](/tmp/prologue-codex/stage2-r3-offline-final.log:160)

| 门控 | 原始记录与交叉核验 |
|---|---|
| 离线 Release | GCC 13.3.0、Python 3.12.3，配置 0.273 s，清理后重建 68 步、151.092 s、退出 0。独立统计 include trace 得 25 个头、27 个翻译单元，禁止 include 与编译警告命中均为 0。55 条编译命令启用五项警告，浮点收缩开关存在，链接规则无 OpenSSL 引用。两个 Stage 2 consumer 的 Ninja 链接输入均无 `prologue_core`。[构建日志:7](/tmp/prologue-codex/stage2-r3-offline-final.log:7) · [编译选项:93](/tmp/prologue-codex/stage2-r3-offline-final.log:93) · [链接规则:1120](/home/prologue/build/clean-stage2/build.ninja:1120) |
| CTest 与安装自检 | 五个测试各注册一次。CTest 5/5，内部 1.88 s，外部 1.896 s。安装版 `self-check` 内层 5/5、1.89 s，整个命令 2.445 s，低于 5 s。[注册与 CTest:92](/tmp/prologue-codex/stage2-r3-offline-final.log:92) · [自检:140](/tmp/prologue-codex/stage2-r3-offline-final.log:140) |
| UID 65534 | 增量构建 34.305 s。注入链接错误后 0.065 s、退出 1，两个旧 ELF 的哈希和 inode 均保全。恢复 0.537 s，两份均以 `0555` 重新发布。[非 root 日志:40](/tmp/prologue-codex/stage2-r3-nonroot.log:40) · [失败与恢复:62](/tmp/prologue-codex/stage2-r3-nonroot.log:62) |
| Docker | `/home/prologue` 真实上下文、离线、`--no-cache`。BuildKit 首轮传输 83.64 MB、5.523 s，复核 4.330 s。Legacy 12.746 s。两者均退出 0，六个哈希及第二次施补通过。根与子模块 `.git` 在两个 builder 的精确复制探针中均不可见。[BuildKit 首轮](/tmp/prologue-codex/stage2-r3-cold-buildkit.log:28) · [BuildKit 复核](/tmp/prologue-codex/stage2-r3-cold-buildkit-verified.log:49) · [Legacy](/tmp/prologue-codex/stage2-r3-cold-final.log:59) |
| 打包 | 工作区、sdist 转 wheel、collector 安装副本均命中 14,585 B。三种 `pip --target` 布局均在外层存在 14,151 B 旧文件时读到正确资产。collector 与 control 从各自安装路径读到相同摘要。镜像探针使用预载 SGLang 基座。sdist 有一条缺少标准 README 的打包警告，Release C++ 编译零警告的结论成立。[安装探针:315](/tmp/prologue-codex/stage2-r3-packaging.log:315) · [三种布局](/tmp/prologue-codex/stage2-r3-targets.log:4) · [双镜像](/tmp/prologue-codex/stage2-r3-image-parity.log:2) · [打包警告](/tmp/prologue-codex/stage2-r3-packaging.log:12) |
| 裸机与卫生 | openEuler 22.03 LTS、glibc 2.34、Python 3.10.2。Stage 1 smoke 1.465 s，Stage 2 smoke 4.518 s。Ruff 通过，导入图无环，运行时代码扫描命中 0。当前 HEAD 为 `f201084f3a7b192400c4d9ccda715006491735f3`，工作树有未提交修改；允许范围内 `git diff --check` 通过，`src/`、`example/` 的 `.pyc` 和 `__pycache__` 均为 0。Stage 2.5(a) 的 Git 索引条目为 0；依盲审禁区约束，其未跟踪内容未经目录遍历核实。[裸机环境](/tmp/prologue-codex/stage2-r3-host.log:1) · [Stage 2 与卫生](/tmp/prologue-codex/stage2-r3-host.log:164) |

完整冷建、CTest 和安装自检的计时取自原始日志。本轮在裸机直接重跑三个构建环境测试辅助程序时，宿主 `libstdc++` 缺少所需的 `GLIBCXX_3.4.31/32`，程序在装载时退出；两份静态发布 ELF 的版本握手均已在本轮成功执行。下文 C++ 新反例的证据为源码推导及独立内存验算，Python 增量分片反例另有实际方法调用验证。本报告由只读沙箱会话（`gpt-6.2-astra xhigh`, session `01a231b9-92fc-7a50-ae53-1bedb2c53cd4`）独立审定并由 `reviewer-astra` 落盘至 `stages/stage-02/review-r4-astra.md`。

## 四、新发现问题与销号条件

### Must Fix · 4 项

**MF-1｜②　因果摘要使用的槽序列集合与实例化不同。** 有两个方向的错误。

- **纳入不可行序列。** 令索引守卫在 `i=0` 只选 B，在 `i>0` 只选 A。子成员均有 `enter→finish`，另设 `out→in`、`in→A.enter`、相邻 `A.finish→B.enter`、`B.finish→out`，这些连接用 `Control`，槽位可区分。实际非空序列只有 `B A*`，任何长度都不含相邻 `AB`。摘要只跳过字面量零守卫，却会枚举 `AB` 并报告确定的 `cycle`。独立验算确认 `AB` 成环、`BA` 无环。另以 A→B→C 为唯一中跳链枚举三槽，长度 1、2 全部无环，长度 3 仅 `ABC` 成环，说明是否能实际到达该序列会改变结论。[实际守卫求值](/home/prologue/src/engine/core/templates/member_map.cpp:127) · [摘要收集分支](/home/prologue/src/engine/core/templates/interface.cpp:263) · [硬性成环诊断](/home/prologue/src/engine/core/templates/interface.cpp:344)
- **遗漏可行空序列。** 取合法默认值 `empty_members_no_effects=false`、单一并行槽、无根内边，以 `Control` 连接 `in→A.enter` 和 `A.finish→out`。`K≥1` 均有 `in→out`，`K=0` 没有子实例、没有该路径。摘要只在存在空槽分支或活动槽为空时纳入根图，查询却在本例返回非空摘要的 ID。独立验算中 `K=0,1,2,3` 分别为假、真、真、真。改用仅作用于首末的 `Order` 且不加邻接时，结果为假、真、假、假，与既有回归相符；完全无连接的并行正例始终为假。[默认值](/home/prologue/src/engine/core/templates/library.cpp:216) · [根图纳入条件](/home/prologue/src/engine/core/templates/interface.cpp:319) · [查询选择 ID](/home/prologue/src/engine/core/templates/selection.cpp:631) · [实际发边](/home/prologue/src/engine/core/templates/instance.cpp:304)

销号条件是给确定的 `cycle` 提供可行序列见证，并在普通映射允许空输入时覆盖实际根图。无法证明序列可行时可返回 `unproven_template`。空输入及非空输入的接口因果都须与实例图相符。

**MF-2｜⑤　串行资源的唯一首尾不足以证明内部连续。** 同一串行资源有四个事件 `H、P、Q、T`，`Order` 边为 `H→P、H→Q、P→T、Q→T`，导出 `H、T`。现有扫描得到唯一首 `H`、唯一尾 `T`，因此两个成员之间的 `T₀→H₁` 可以通过展开。两个可能的内部拓扑序分别要求 `P→Q` 或 `Q→P`，图中均不存在，实例化最终调用的 `CoarseGraph::validate` 必然拒绝。原生编译源图有事前验证；可读入的模板定义与查询选择仍存在这项不一致。销号应让这个菱形在查询前被拒，同时保留合法多事件链和尾→首正例。[首尾识别](/home/prologue/src/engine/core/templates/interface.cpp:141) · [展开判定](/home/prologue/src/engine/core/templates/selection.cpp:548) · [实例最终校验](/home/prologue/src/engine/core/templates/instance.cpp:135) · [串行连续性规则](/home/prologue/src/engine/core/graph/graph.cpp:780)

**MF-3｜⑥　会话增量可以把仅作支持材料的 v2 分片加入索引，而未回读待提交清单。** 调度采集会把另一 rank 的结构产物列入 `support`。增量器为它生成身份，传给 `observe` 的直接查询集合可以为空。`observe` 先保存分片，再按直接查询登记回读。尚无对应 worker binding 时，`assemble` 和回读循环都不会读取它。原生 `compile-templates` 生成过上游文档，归档入口也通过了双向篡改测试，但两者都不能证明该增量路径回读了待提交文件。我以实际 `observe`、`publish` 方法运行此分支，用替身承接编译和文件 I/O，得到 **登记 1 份分片、发布索引、提交前原生回读 0 次**。尚无证据表明已有发布资产损坏。销号只需对新增但未回读的 v2 暂存清单补用既有 C++ 读端，并用无直接查询的支持分片验证失败保全。[支持分片来源](/home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:377) · [增量分派](/home/prologue/src/python/prologue/host/libraries/increment.py:140) · [保存与检查登记](/home/prologue/src/python/prologue/host/libraries/templates.py:32) · [索引提交](/home/prologue/src/python/prologue/host/libraries/templates.py:141) · [活动指针提交](/home/prologue/src/python/prologue/host/libraries/store.py:80)

**MF-4｜⑦　两个候选各自有容量，不能证明存在共同的打包输入。** 取两个无 map、无 row 子调用的候选，均为 `shape[0]=16`、`member_count=1`、`row_extent=32`，守卫相同。左侧范围为 `[0,new_tokens)`，右侧为 `[1,new_tokens)`。左侧恰好填满要求 `new_tokens=16`，右侧要求 `17`。两侧分别可实例化，共同输入集合为空。当前见证检查向两侧传空成员，只核验参数和容量，随后因两个范围文档不同返回 `false`，最终抛出 `ambiguous_template`。独立枚举全部允许的结束坐标 `0…32`，两侧可行集合分别为 `{16}` 和 `{17}`。销号应要求确定歧义具有同一份可实例化的 work；拿不到共同见证时返回 `unproven_template` 即可，原有 16 行真冲突仍应保留。[见证检查](/home/prologue/src/engine/core/templates/selection.cpp:709) · [文档差异判定](/home/prologue/src/engine/core/templates/selection.cpp:268) · [歧义判定](/home/prologue/src/engine/core/templates/guard.cpp:216) · [真实行绑定](/home/prologue/src/engine/core/graph/state.cpp:98)

### Should Improve · 0 项

### Nice to Have · 0 项

### Leave Alone · 2 项

1. ⑩ 维持 Stage 2.5(b) 的重构安排。本轮四个阻塞均可用局部不变量和定向回归销号。
2. ⑫ 维持 Stage 1 延期项、常驻握手、SGLang gitlink 和成本目录的既有阶段边界。
