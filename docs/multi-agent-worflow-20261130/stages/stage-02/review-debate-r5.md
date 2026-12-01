# Stage 2 Step 4R-4 五轮四方联合审查报告

## 一、五轮联合裁决摘要与 2 vs 2 格局总览

**四方确认 v5 制品与原定回归通过，`U4-MF-03` 以 4/4 销号。两项新增边界发现各有 2 票要求封板前修复、2 票主张随 Stage 2.5(b) 修复。封板时点由协调者终裁。**

独审票面为 3 比 1。交叉质询后，Sol 从 `A / 0 MF` 改投 `D / 2 MF`，最终形成 Neon、Carbon 支持立即封板，Sol、Astra 支持热修后封板的 2 比 2。四方接受反例现象，分歧在于原生 SGLang 路径的触发条件与公开读库接口的正确性义务应如何影响封板门槛。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-neon.md:8`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-carbon.md:13`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-sol.md:3`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:3`

## 二、4/4 全票确认已闭环资产与 v5 门控实测表

| 项目 | 4/4 确认的结果 |
|---|---|
| `U4-MF-01` 原定向量 | A+B 读库通过，`width=4` 选 A、`width=2^60` 选 B。同族、跨族及映射成员回退通过，适用且唯一的 copy 溢出保留 `/copy/operand_bytes`。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:41` |
| `U4-MF-02` 原定向量 | `i=0→A, i>=1→B` 在 `K=1/2/3` 通过。可达环报 `cycle`，未证索引相关抽象环报 `unproven_template`，跳过索引 0 时保留原始索引。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:42` |
| `U4-MF-03` | **CLOSED。** 普通 map 的 `K=0` 裸根图参与共享因果比较，分歧拒绝、一致通过。显式 `empty_members_no_effects=true` 保留专用空接口。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:43` |
| v4→v5 变更边界 | `selection.cpp` `+22/-15`，`interface.cpp` `+45/-23`，`stage2_templates.cpp` `+144`。两份生产文件净增 29 行，另更新构建收据。Python、Docker、CMake、pyproject 和共享资产均与 v4 一致。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:54` |
| v5 制品与嵌入 | 双 `0555` 静态 AArch64 ELF，`prologue` 6,230,008 B，`prologue_local_graphs` 4,943,120 B。`PT_INTERP`、`DT_NEEDED`、动态节和版本依赖均为 0。ABI 1、contract 2。按 SGLang 契约、成本目录顺序，两目标原始字节计数分别为 `(1,1)` 和 `(1,0)`，合计 **`(1,1,1,0)`**。Sol 重算 116 输入 build ID，Astra 核对发布 ELF 摘要及握手。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:9`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-sol.md:18`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-astra.md:56` |
| 离线构建及发布门控 | v5 无网 Release 重编 68 步、149.822 s，零告警。净室检查覆盖 25 头和 27 TU，两套 Stage 2 consumer 独立链接，OpenSSL 引用为 0。UID 65534 链接故障保全双 ELF 的哈希和 inode，恢复后仍为 `0555`。openEuler Stage 1/2 smoke 为 1.471 s / 4.559 s。v4 仓库根无网冷建与打包证据由收据承接。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:23`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:29`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:35` |

| 实测来源 | 三套 C++ 累计 `<2 s` | CTest 5/5 `<2 s` | `self-check` `<5 s` |
|---|---:|---:|---:|
| Neon 独立离线容器 | 0.0195 s | 1.8519 s | 2.3777 s |
| Carbon 独立离线容器 | 19.68 ms | 1.915 s | 2.429 s |
| v5 构建收据 | 0.021 s | 1.929 s | 2.464 s |

Carbon 另通过原裁决闭环探针 3/3。Sol 的独审以本机只读制品核验和源码断言为据，容器计时沿用收据。Astra 的本机动态 consumer 因缺少所需 `GLIBCXX` 符号版本，未进入测试主体，其 C++ 和 CTest 成绩取自离线记录。Astra 的争议反例另有静态 Release ELF 对照。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-neon.md:36`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-carbon.md:30`、`docs/multi-agent-worflow-20261130/stages/stage-02/review-r5-carbon.md:40`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:25`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-sol.md:30`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:40`

## 三、五轮精确计票矩阵与两项 2 vs 2 分歧正反论据对照

| 议题 | Neon | Carbon | Sol | Astra | 是否阻塞 |
|---|---|---|---|---|---|
| `R5-SPLIT-01` · `U4-MF-01` 衍生 `01a/01b` | Should Improve | Should Improve | Must Fix | Must Fix | 2 票阻塞，2 票递延 |
| `R5-SPLIT-02` · `U4-MF-02` 衍生 `02a/02b` | Leave Alone，转 Stage 2.5(b) | Should Improve | Must Fix | Must Fix | 2 票阻塞，2 票递延 |
| 整体封板票 | A / 0 MF，立即 | A / 0 MF，立即 | D / 2 MF，热修后 | D / 2 MF，热修后 | 2 比 2 |

Neon 的总述将两项概称为 Should Improve，矩阵采用其最终票表中对第二项的 `Leave Alone`。每组子项沿用一个原裁决编号，Sol 与 Astra 各计 2 个 Must Fix。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-neon.md:41`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-carbon.md:22`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-sol.md:11`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:5`

### `R5-SPLIT-01` · 候选适用性与溢出

**共同事实。** `01a` 中 v5 的固定 `call.bind` 先算 `width+1`，在 map 守卫淘汰 A 之前抛出 `/expression/add`，使 B 的合法观测也无法通过整库重放。v4 的根 map 先行可排除原例中的 A。镜像用映射实参 `new_tokens+1` 和拒绝 A 的固定守卫，简单恢复 v4 顺序会使镜像先溢出。原例有 v5 ELF 对照，镜像基于源码推导。`01b` 交换两个必选兄弟会改变无赢家时的诊断。已有合法 B 时，v5 在两种排列下都能隔离该 copy 溢出并选 B。`src/engine/core/templates/selection.cpp:483`、`src/engine/core/templates/selection.cpp:497`、`src/engine/core/templates/selection.cpp:549`、`src/engine/core/templates/selection.cpp:592`、`src/engine/core/templates/validation.cpp:194`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:15`

| 立即封板 · Neon / Carbon | 热修后封板 · Sol / Astra |
|---|---|
| 原生 `prebuilt_map` 设置 `empty_members_no_effects=true`，验证器在此布局中禁止固定子调用，实机观测也远离该整数极值。`01b` 保持 fail-closed 并保全 B，原 R4 copy 向量已经通过。正反顺序互换只能覆盖一侧，额外的异常捕获和预扫会增加随后即需拆除的控制流。Stage 2.5(b) 可按 Law 4 将候选结果做成非抛异常半格，使同一候选的确定拒绝支配其溢出，再按既有语义归并备选。`src/engine/core/templates/production.cpp:239`、`src/engine/core/templates/validation.cpp:157`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-neon.md:20`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-carbon.md:39` | 公开读口接受普通 map，整库观测重放会令 `01a` 连小点请求也失败，属于 v4→v5 回归。`01b` 是同一候选内必选条件顺序改变正常缺口与硬错误，直接涉及 R4 的 copy 隔离语义。热修可局限于候选内求值，暂存错误并让独立的确定拒绝生效，保留真正适用候选的错误。Astra 对仅修兄弟 copy 的静态估算为 20–40 行，覆盖实参算术还需处理绑定边界。`src/engine/core/templates/library.cpp:466`、`src/engine/core/templates/validation.cpp:319`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:20`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-sol.md:7`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:19` |

### `R5-SPLIT-02` · 恒假分支与确定环

**共同事实。** `02a` 中恒假分支指向 A，位置摘要仍给 A 增加 `later`，虚构 `AB*` 中不存在的 `BA`。`02b` 中恒假分支指向 `null`，跳过掩码仍允许 B 首发。两例的逐行发射均无此路径，摘要却保留 `exact_positions=true` 并可报告确定 `cycle /causality`。原生编译器只为该路径生成 `1`、观测字段与标签的相等式及空占位 `0`。`src/engine/core/templates/interface.cpp:268`、`src/engine/core/templates/interface.cpp:334`、`src/engine/core/templates/interface.cpp:343`、`src/engine/core/templates/member_map.cpp:133`、`src/engine/core/templates/production.cpp:396`

| 立即封板 · Neon / Carbon | 热修后封板 · Sol / Astra |
|---|---|
| 原生路径没有这两种死分支，反例以拒绝结束。若在核心闭包内从常量特例逐步扩展到跨守卫可满足性和蕴含，就会越过 R4 的反求解器边界。Stage 2.5(b) 可按 Law 1/2 在 Zone 1 的 `MapMembers::read` 统一规范化守卫，以具型位置分区供闭包消费。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-neon.md:30`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-carbon.md:45`、`.agents/skills/modern-code-paradigm/SKILL.md:50` | 公开语法接受这些守卫，向已通过的库加入可证恒假的分支会令库读入失败。确定 `cycle` 是对可行图的判断，在语法支持范围内误报属于正确性错误。热修可只处理常量比较与已定义标量自比较，复用 `guard.cpp` 的局部化简，保持有限前沿。`src/engine/core/templates/member_map.cpp:69`、`src/engine/core/templates/guard.cpp:100`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-sol.md:15`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:29` |

**历史递延与结转 4/4 维持。** `U4-SI-01` 串行内链、`U4-SI-03` packing 共同见证及 `⑩` 等价子族记忆化归 Stage 2.5(b)。`U4-SI-02` 会话与归档发布统一归 Stage 6。`⑫` 携带的 Stage 1 `SI-R4-01/02` 归 Stage 6，常驻握手归 Stage 3，SGLang gitlink 和 521 B 成本目录维持冻结。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:9`、`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:44`

## 四、可直接移交的四项回归验收清单与防误修红线

| 编号 | 验收输入与必须断言的结果 |
|---|---|
| **`01a` 观测重放** | A 的观测为 `(width=4,new_tokens=1)`，B 为 `(INT64_MAX,2)`。单库与保留两份观测的合库均可读，合库小点选 A、大点选 B，小点可实例化。保留只移除 B 观测、只把 A 固定实参改为 `width` 两个对照。镜像令映射实参为 `new_tokens+1`、固定子守卫为 `width<=16`，并使用两个 `INT64_MAX`，要求 A 被拒后仍选 B。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:35` |
| **`01b` 必选兄弟** | 在 `width=2^60` 交换 `fp16[4,width]` copy 与 `width<=16` 守卫，分别覆盖固定孩子和同一映射成员的两个后代。四组均返回 `unmatched_conditions` 或对应实例化缺口。守卫为真且唯有该 copy 时保留 `overflow /copy/operand_bytes`。加入合法 B 后，候选两种次序均选 B。两个不同合法实现加溢出候选仍报 `ambiguous_template /selection`。唯一必算的 `INT64_MAX+1` 保留 `/expression/add`。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:36` |
| **`02a` 恒假发射分支** | 在 `AB*` 基线上分别追加指向 A 的 `0`、`eq(0,1)`、`lt(row.new_tokens,row.new_tokens)`。均须读库通过，`K=1/2/3` 的选择、发射顺序、实例化与根接口因果均与基线一致。`cycle` 和 `unproven_template` 均为失败。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:37` |
| **`02b` 恒假跳过与诊断边界** | 在仅 B 首发才成环的图上追加恒假 `child_slot=null`，库仍通过，索引 0 仍发射 A。真实 `row.branch=[0,1]` 混合环与反向位置链均保留 `cycle /causality`，可行性未证的索引例保留 `unproven_template /map_members/body`。真实跳过索引 0、普通 map 的 `K=0` 根图和显式专用空接口对照均须通过。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:37`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:38` |

- **候选错误的作用域。** 确定拒绝只消解同一候选内的暂存错误。跨候选继续保留合法赢家、真实歧义和适用候选的原始错误指针，避免全局翻转拒绝与溢出的优先级。`src/engine/core/templates/selection.cpp:355`、`src/engine/core/templates/selection.cpp:590`、`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r5-astra.md:19`
- **可达性证明。** 四方共同保留真实混合环的 `cycle` 门槛。禁止把非索引守卫一律标为 `exact_positions=false`，因为 `row.branch==0/1` 已有真实 `[A,B]` 见证。前沿状态数继续按分支槽数线性有界，遵守禁止通用索引 SMT、任意 `K` 枚举和朴素可达关系交集三条护栏。`src/engine/tests/stage2_templates.cpp:373`、`src/engine/tests/stage2_templates.cpp:402`、`src/engine/core/templates/interface.cpp:340`、`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r4.md:24`

## 五、供协调者终裁的二选一放行方案

| 方案 | 放行条件与代价 |
|---|---|
| **Option A · `A-` 有条件封板，立即进入 Stage 2.5(b)** | 在 Stage 2 verdict 明确接受 v5 已知的两类公开读口边界行为，将 `01a/01b/02a/02b` 原样锁定为紧随其后的 Stage 2.5(b) 强制验收。按 Law 4 收敛候选结果，按 Law 1/2 收敛 Zone 1 守卫规范化。保留 v5 发布基线，代价是封板版本暂时承担已记录的拒绝和误报。`A-` 为该方案的条件放行评级，四位审查员的原票仍按上表记录。 |
| **Option B · 极小 Step 3R-5，复验 v6 后封板** | 暂缓签发 verdict，把生产变更限制在候选求值与恒假守卫进入位置摘要的 C++ 边界，并补四项回归。通过全部原 R4 向量与本报告验收后，复验 v6 双静态 ELF、逐目标字节及离线门控。由四方复核达到 **4/4 `Must Fix = 0`** 后签发。该方案在当前阶段解除已证缺口，代价是一轮定点构建与复审，完整代数重构仍归 Stage 2.5(b)。 |

本轮联合汇总严格只读，未修改仓库源码，设备耗用为 **0 NPU 卡秒**；离线容器与 ELF 实测结果沿用各引注审查报告与 v5 构建收据。
