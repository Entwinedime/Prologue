# Stage 2 Step 4R-3 独立终审销号报告 · reviewer-sol

## 一、终审销号结论与门控裁决

**评级 D，暂缓 Stage 2 封板。`Must Fix = 2`。** 本机 v4 Release ELF 复现了两项收口回归。②的有限闭包把位置守卫排除的成员序列判为真实环。④的 copy 几何检查在子守卫淘汰候选之前抛出溢出，使合法备选失效，且可在库读取阶段拒绝本来有效的请求。两项均涉及公开读取和选择契约，按审查契约计入 `Must Fix`。`docs/review-contract.md:243–265`、`src/engine/core/templates/interface.cpp:261–269`、`src/engine/core/templates/interface.cpp:320–356`、`src/engine/core/templates/selection.cpp:421–447`、`src/engine/core/templates/selection.cpp:479–506`

十二项终裁中，**8 Closed、2 Open、1 Deferred、1 Carried Forward**。四档残余计数为 **2 Must Fix、1 Should Improve、0 Nice to Have、1 Leave Alone**。Batch D 制品身份与 v4 收据一致，收据中的现有回归通过记录有效。本机新增反例复核了测试未覆盖的候选组合与序列可达性。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:70–85`

## 二、v4 制品与 Batch D 独立只读实证表

| 门项 | 证据归属 | 核验结果 |
|---|---|---|
| 工作树与冻结基线 | 本机直接 | HEAD 为 `f201084f3a7b192400c4d9ccda715006491735f3`。SGLang 停在干净的 `4e155ecc31af486c2878af4943a41c8378f69525`。审查范围内 `git diff --check` 通过。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:3` |
| `prologue` | 本机直接 | `0555`，`6,228,704 B`，SHA-256 `220d90ca559889f335363b051c61cedf9103c02d8eb8f823bcae875a3caf25da`。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:9` |
| `prologue_local_graphs` | 本机直接 | `0555`，`4,875,912 B`，SHA-256 `f9cf976dc533eab71a09e5dbeb1e818d679357dac6f21f1da3625dd9bd85db7a`。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:10` |
| ELF 结构与构建身份 | 本机直接 | 均为 AArch64，`PT_INTERP`、`DT_NEEDED`、动态段和符号版本依赖均为零。两者 `--version-json` 报 ABI 1、契约 2，按 CMake 顺序重算 116 个输入得到相同摘要 `44bf9dcc84bc9f7300f088a6c7af6e7e801250c8cb47b3bd877b83b6766643bc`。三条退役 CLI 均以退出码 1 返回 `unknown command`。`src/engine/CMakeLists.txt:103–120`、`src/engine/tools/commands.cpp:423–431` |
| 逐目标嵌入字节 | 本机直接 | 重读 ELF 得 **`(1,1,1,0)`**。契约 `14,585 B`，SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`，Python `shared_digest` 与既有原生身份记录同为 `c9e468f0c6ad31338fc33e0c7809d2184e308da0f1474bd3185cad1ce4e22c7e`。成本目录 `521 B`，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7–14` |
| 编译配置、依赖边界与注册 | 本机直接读取构建产物 | 55/55 个 C++ 编译命令启用五项告警，`service_model.cpp` 使用 `-ffp-contract=off`。链接规则零 OpenSSL，净室依赖按 contracts、graph、templates、SGLang 单向展开，两份最小消费者均无 `prologue_core` 链接。include trace 有 25 个独立头检查和 27 个净室 TU，零 `nlohmann/`、`core/legacy/`、编译警告。CTest 精确注册五套且无重名。`src/engine/CMakeLists.txt:18–51`、`src/engine/CMakeLists.txt:75–100`、`src/engine/CMakeLists.txt:135–181` |
| Python 卫生 | 本机直接 | Ruff 通过。240 个生产及示例 Python 文件的 AST 扫描零禁项，232 个模块的顶层导入图无环。安装导入拦截器后，common、host、verification 及所查宿主入口未尝试加载 Torch、SGLang 或受监视的 SDK 模块。`src`、`example` 下零 `.pyc` 和 `__pycache__`。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:66` |
| 重编、测试、UID 保全及裸机 smoke | v4 收据 | 68 步 Release 重编 `151.092 s`，零警告。C++ 累计 `0.022 s`，CTest `5/5`、外部墙钟 `1.896 s`，完整 self-check `2.445 s`，通过 `<2.0 s`、`<2.0 s`、`<5.0 s` 门限。UID 65534 链接故障前后保留原哈希和 inode，恢复后双 `0555`。openEuler 两套 smoke `1.465 s`、`4.518 s`。本机尝试执行模板最小消费者，宿主缺少 `GLIBCXX_3.4.29` 和 `GLIBCXX_3.4.31`，未进入测试主体。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:20–31`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:62–66` |
| 正式根上下文冷建与离线包装 | v4 收据 | Docker 24.0.7 无网、无层缓存构建 `sglang-patched` 通过。BuildKit 复验 `4.330 s`，首次传输 `83.64 MB` 的运行 `5.523 s`，legacy `12.746 s`。根及子模块 `.git` 的 `COPY` 探针均拒绝。已有基座上的 collector/control 包装层及离线 wheel、三种 `pip --target` 布局均命中正确契约字节。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:33–60` |

## 三、①–⑫ 逐项销号核验矩阵

| 终裁项 | 状态 | 核验依据 |
|---|---|---|
| ① `MF-R3-01` · Docker 冷建 | **Closed** | 根规则包含 `**/.git` 和 `.personal`。Dockerfile 从 `sglang-patched` 承接后续安装，保留补丁器的 Git 路径、链接和幂等检查。六份上游和补丁后哈希由本机内存复算，冷建与二次应用由 v4 收据证实。`.dockerignore:1–2`、`docker/images/sglang/Dockerfile:1–19`、`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165–191`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:43–52` |
| ② `R3-ASTRA-02` + `R3-MF-04` · 多成员根因果 | **Open** | `member_export()` 与实例化共用，闭包保存至多 `2|B|` 个 frontier，保留首尾语义及完整可达关系。v4 原两组反例通过。新增位置守卫反例在公开读端误报 `/causality` 的 `cycle`，见第四节。根限定及递归公开状态投影仍生效。`src/engine/core/templates/interface.cpp:279–356`、`src/engine/core/templates/instance.cpp:302–325`、`src/engine/core/templates/validation.cpp:41–46`、`src/engine/core/templates/identity.cpp:180–195`、`src/engine/tests/stage2_templates.cpp:391–408` |
| ③ `R3-ASTRA-03` · KV 持证中继 | **Closed** | `constrain()` 核对 pool、绝对 layer、token 字节数及区间包含，无局部坐标时传递祖先上限。持证跳在替换 `effective` 前执行。三个原向量已改为 `token_bytes=64`，新增持证直接变更和无坐标中继的读取与实例化负例，同坐标中继通过。源码及 v4 回归一致。`src/engine/core/templates/bindings.cpp:127–144`、`src/engine/core/templates/bindings.cpp:201–242`、`src/engine/tests/stage2_templates.cpp:716–767` |
| ④ `R3-ASTRA-04` · 单候选 copy | **Open** | 根及已发射成员使用同一受检字节计算。本机公开 CLI 复跑，`0` 与 `2^60−1` 到达输出阶段，`2^60` 在 query 和 instantiate 均报 `/copy/operand_bytes` 的 `overflow`，`-1` 与 `INT64_MIN` 被实例化入口以 `unmatched_conditions` 拒绝。新增多候选回归见第四节。`src/engine/core/templates/selection.cpp:205–213`、`src/engine/core/templates/selection.cpp:428–447`、`src/engine/core/templates/selection.cpp:525–546`、`src/engine/tests/stage2.py:775–816` |
| ⑤ `R3-MF-03` · 串行尾到头 | **Closed** | 按实际串行 lane 求唯一首尾导出，`orders_members()` 要求相邻 `Order` 边命中两端。无边与 `enter0 → enter1` 均拒绝，`finish0 → enter1` 放行。共享展开报 `invalid_reference`，在选择入口转为候选守卫拒绝，公开 `unmatched_conditions` 回归与此一致。独立并行保持通过。`src/engine/core/templates/interface.cpp:49–57`、`src/engine/core/templates/interface.cpp:128–164`、`src/engine/core/templates/selection.cpp:428–435`、`src/engine/core/templates/selection.cpp:538–556`、`src/engine/tests/stage2_templates.cpp:410–438`、`src/engine/tests/stage2.py:1244–1249` |
| ⑥ `R3-MF-02` + `R3-ASTRA-01` · 发布委托 | **Closed** | 归档 CLI 经 `SourceProductions` 到 `LibraryRelease`，按内容路径对每份 staged v2 manifest 执行一次原生读入，之后才写索引并原子公开。Python 无重复证明器。C++ 在选择动作前重建并比较完整 manifest，现有回归覆盖双向状态变异在 `/objects` 拒绝、原指针、release 集合、字节及 inode 保全。增量路径保留原生链接和提交前回读。`src/python/prologue/host/cli/commands/library.py:86–89`、`src/python/prologue/host/acquisition/recording.py:117–148`、`src/python/prologue/host/libraries/release.py:365–395`、`src/python/prologue/host/libraries/release.py:439–455`、`src/engine/tools/commands.cpp:176–179`、`src/engine/tools/commands.cpp:300–303`、`src/engine/core/templates/library.cpp:473–479`、`src/engine/tests/stage2.py:843–875` |
| ⑦ `R3-MF-01` · packing 容量 | **Closed** | 前置非负检查和商余比较避免乘法与向上取整加法溢出。零行或零行宽仅允许零目标首维。33 行得到 `unproven_template`，17 行保留单侧越界断言，16 行保留共同容量及歧义对照。`src/engine/core/templates/selection.cpp:188–202`、`src/engine/tests/stage2_templates.cpp:305–318` |
| ⑧ `R3-MF-05` · ABI 快照 | **Closed** | 快照跟踪 `unwrap` 后的代码、模块、位置默认值、关键字默认项和签名。本机直接执行 `abi_reloads`，位置默认值替换和关键字默认字典原地编辑均在业务回调前报 `unsupported_abi`，业务计数为零，稳定快照只全检一次。`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:77–118`、`src/engine/tests/stage2.py:1050–1090` |
| ⑨ `R3-ASTRA-05` · 双 PP rank 回读 | **Closed** | 已移除域全等过滤。本机在内存中调用真实 `observe()` 和 `publish()` 调度逻辑，两个 rank 分别以自己的域排入保存版、链接版，共四次调用。端到端原生查询和事务断言见 v4 回归。`src/python/prologue/host/libraries/templates.py:21–67`、`src/python/prologue/host/libraries/templates.py:141–161`、`src/engine/tests/stage2.py:1874–1895` |
| ⑩ `R3-ASTRA-06` · 子族记忆化 | **Deferred** | 子族递归维持既有行为，递延到 Stage 2.5(b)。现有 C++ 计时门通过。`src/engine/core/templates/selection.cpp:493–506`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:15` |
| ⑪ `C-R3-NH-01` · 空候选桶诊断 | **Closed** | `admitted_members()` 已提前。本机未知动作加 `members={}` 得到 `/work/members` 的 `invalid_value`，合法空成员请求进入正常结果路径。`no_declared_candidates` 分支保留。`src/engine/core/templates/selection.cpp:575–590`、`src/engine/core/graph/state.cpp:142–146`、`src/engine/tests/stage2.py:807–814` |
| ⑫ `J-LA-01` | **Carried Forward** | Stage 1 sibling 排序与 reap/drain 结转 Stage 6，常驻握手归 Stage 3。SGLang gitlink 与 521 B 成本目录经本机复验。`src/engine/core/graph/graph.cpp:346`、`src/python/prologue/host/runtime/native.py:95`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:15` |

## 四、四档残余事项与封板声明

1. **Must Fix · ② 将不可达成员序列报告为真实环。** 本机用公开模板读端验证了一个根映射。位置守卫规定 `i=0` 只发射 A、`i>=1` 只发射 B。根边为 `out → in`，A 有 `A.finish → out`，B 有 `in → B.enter`。声明的相邻边 `B.finish → A.enter` 只会在 `[B,A]` 发射，而守卫允许的非空序列均为 `[A,B,…]`。v4 在 `K=1/2/3` 的查询及实例化读入阶段均报 `cycle`。仅移除这条永不可发射的边，其余输入相同，三个实例化均到达输出发布阶段。闭包当前仅跳过字面量零守卫，再以全分支组合扩展每个 frontier。应在闭包转移中保留可证的位置约束，只对可达序列报告 `cycle`，证明不足时使用 `unproven_template`。保留原可达 `[A,B]` 的反向根边回归，并补位置限制对照。`src/engine/core/templates/member_map.cpp:124–141`、`src/engine/core/templates/interface.cpp:261–269`、`src/engine/core/templates/interface.cpp:320–356`
2. **Must Fix · ④ 已被子守卫淘汰的 copy 候选阻断合法备选。** 本机用同一动作和条件下两个合法模板做对照。A 的根含 `fp16[4,width]`，根守卫接受非负宽度，固定子调用只接受 `width<=16`。B 无 copy，对 `width=2^60` 有合法直接观测。只保留 B 时，v4 完成该宽度的实例化并到达输出发布阶段。两者共存时，v4 在读取库验证 B 的观测期间提前检查 A 的根 copy，报 `/copy/operand_bytes` 的 `overflow`，请求即使是 `width=4` 也被拒绝。基线 ELF 对同一模板和输入可到达输出发布阶段。应先完成候选自身的可用性判定，将几何失败归属于该候选，并在无可用候选时保留单候选的结构化 `overflow`。回归须覆盖单候选溢出、有合法备选和读取时验证观测三个入口条件。`src/engine/core/templates/selection.cpp:421–447`、`src/engine/core/templates/selection.cpp:479–506`、`src/engine/core/templates/validation.cpp:311–323`、`src/engine/core/templates/library.cpp:482–484`
3. **Should Improve · 1 项。** `R3-ASTRA-06` 依终裁延期。**Nice to Have · 0 项。** `C-R3-NH-01` 已关闭。**Leave Alone · 1 项。** `J-LA-01` 按既定阶段结转。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r3.md:13–15`

**当前不满足 `Must Fix == 0`，暂缓签发 `stages/stage-02/verdict.md`。** 关闭②和④后，以同版 ELF 复验新增反例和原门控，再裁定 Stage 3 准入。本轮使用 **0 NPU 卡秒**。

本轮审查严格遵循只读要求，未修改仓库源码；容器冷建、重编、完整墙钟和 UID 65534 保全采用 v4 收据证据。
