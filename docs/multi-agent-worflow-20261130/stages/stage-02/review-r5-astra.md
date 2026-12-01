# Stage 2 Step 4R-4 独立终审报告 · reviewer-astra

## 一、总体销号裁决

**评级 D，暂缓封板。** `U4-MF-03` 销号。`U4-MF-01`、`U4-MF-02` 的原始回归用例均已通过，但两项修补各有一个可由 v5 静态 Release ELF 复现的正确性缺口：一个已被 map 守卫淘汰的候选仍能阻断整库读取；一个对所有输入都为假的分支仍能令合法库报确定 `cycle`。按原裁决编号计数，同一项内的对照反例合并计算。[评审契约 §4.1–4.2](/home/prologue/docs/review-contract.md:243)

| Must Fix | Should Improve | Nice to Have | Leave Alone |
|---:|---:|---:|---:|
| **2** | **0** | **0** | **5** |

## 二、逐项销号矩阵

| 裁决 | 状态 | 核验结论 |
|---|---|---|
| **U4-MF-01 · 候选 copy 溢出隔离** | **PARTIAL · Must Fix** | 当前节点的根 copy 检查已移至固定子调用和 map 展开之后、正式归并之前。映射递归也已改为后序检查。原例中大宽度选 B、小宽度选 A，同族及跨族备选通过。独立 ELF 探针确认，单个或全部 copy 候选溢出均保留 `/copy/operand_bytes`；一合法一溢出的两种排列均能选出合法候选；两个不同合法实现加一个溢出候选仍报 `ambiguous_template /selection`。剩余缺口发生在完整候选的适用性尚未确定时。[固定子调用与根检查](/home/prologue/src/engine/core/templates/selection.cpp:483) · [映射递归](/home/prologue/src/engine/core/templates/selection.cpp:531) · [最终优先级](/home/prologue/src/engine/core/templates/selection.cpp:590) · [既有回归](/home/prologue/src/engine/tests/stage2_templates.cpp:550) |
| **U4-MF-02 · 位置守卫与可达环** | **PARTIAL · Must Fix** | `i=0→A, i≥1→B` 的 `K=1/2/3` 通过选择与实例化，反向可达链报 `cycle`，含未识别索引条件的现有反例报 `unproven_template`。真实跳过索引 0 时，后续位置可以首发；实际首发后，仅有 `first` 掩码的槽不能再次发射。问题在于把“可能跳过”当成了确定环所需的见证。[首发规则](/home/prologue/src/engine/core/templates/interface.cpp:339) · [后续规则](/home/prologue/src/engine/core/templates/interface.cpp:353) · [正反回归](/home/prologue/src/engine/tests/stage2_templates.cpp:480) |
| **U4-MF-03 · 普通 map 的空输入根图** | **CLOSED** | `!body.empty_members_no_effects` 已使普通 map 总是纳入无成员发射的根图。v5 读库对照中，只有非空成员能连通 `in→out` 时返回 `unproven_template /map_members/body`，删去该连接、使空与非空关系一致后通过。显式 `empty_members_no_effects=true` 的对照库也通过；C++ 回归分别断言空接口有 0 条、普通接口有 1 条因果关系。[根图比较](/home/prologue/src/engine/core/templates/interface.cpp:339) · [查询选取接口](/home/prologue/src/engine/core/templates/selection.cpp:637) · [双接口断言](/home/prologue/src/engine/tests/stage2_templates.cpp:513) |
| U4-SI-01 · 串行菱形内链 | **Leave Alone** | 维持 Stage 2.5(b) 排期。[回执](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:44) |
| U4-SI-02 · 会话与归档发布统一 | **Leave Alone** | 维持 Stage 6 排期，Python 发布代码与 v4 一致。[回执](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:45) |
| U4-SI-03 · packing 共同见证 | **Leave Alone** | 维持 Stage 2.5(b) 排期。[回执](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:46) |
| ⑩ R3-ASTRA-06 · 子族记忆化 | **Leave Alone** | 维持 Stage 2.5(b) 排期。[回执](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:47) |
| ⑫ J-LA-01 · 既有结转 | **Leave Alone** | Stage 1 两项移交 Stage 6，常驻握手移交 Stage 3；SGLang 修订和成本目录已复核。[回执](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:48) |

## 三、两个阻塞的 Release ELF 对照

### U4-MF-01 · 固定子调用先于排除该候选的 map 守卫求值

构造同一动作的两个候选。A 有一个映射子调用，仅接受 `row.new_tokens == 1`，另有一个固定子调用，实参为 `width + 1`。A 的直接观测为 `(width=4, new_tokens=1)`。B 无 copy，直接观测为 `(width=INT64_MAX, new_tokens=2)`。在 B 的观测点，A 没有可发射的 map 分支。v4 先展开 map，收到 `invalid_reference` 后跳过 A；v5 先绑定固定子调用，在执行 map 筛选之前计算了 `INT64_MAX + 1`。[v4 筛选顺序](/tmp/prologue-codex/stage2-r4-v4/src/engine/core/templates/selection.cpp:428) · [v5 固定调用绑定](/home/prologue/src/engine/core/templates/selection.cpp:483) · [v5 map 筛选](/home/prologue/src/engine/core/templates/selection.cpp:497)

| v5 实测输入 | 结果 |
|---|---|
| A 单独、B 单独 | 两库均通过读取和观测重放 |
| A+B，保留两份直接观测 | 读库报 `overflow /expression/add` |
| A+B，只移除 B 的观测 | 读库通过 |
| A+B，保留两份观测，只将 A 的固定实参改为 `width` | 读库通过 |
| 原 A+B，调用 `instantiate` 请求小宽度 `(4,1)` | 仍报 `overflow /expression/add`，失败发生在重放 B 的观测时 |

另一个对照只使用 `/copy/operand_bytes`。给同一父调用两个独立子调用，一个在 `width=2⁶⁰` 做 `fp16[4,width]` copy，另一个守卫要求 `width≤16`。copy 在前，`instantiate` 报 `overflow /copy/operand_bytes`；守卫在前，返回 `unmatched_conditions`。把这对子调用放入映射成员，结果相同。父候选在两种排列下均不适用。当前固定子调用在首个无 frame 的结果处退出，映射递归也可能在访问后一个兄弟守卫前抛错。[固定子调用提前退出](/home/prologue/src/engine/core/templates/selection.cpp:487) · [映射子树求值](/home/prologue/src/engine/core/templates/selection.cpp:535) · [观测重放](/home/prologue/src/engine/core/templates/validation.cpp:319)

**销号条件**是让候选自身的 map／子守卫拒绝先于该候选的暂存算术错误生效。A+B 必须能读入并选择 B；两种兄弟排列必须得到相同缺口；真正适用且唯一的溢出 copy 仍须保留原指针。单纯吞掉所有 `overflow` 会破坏最后一项。

### U4-MF-02 · 恒假分支可制造确定 `cycle`

沿用本轮 C++ 回归的根边 `out→in`、成员连接和相邻反边 `B.finish→A.enter`。原分支为 `i=0→A, i≥1→B`，故任意非空实际发射序列均为 `AB*`。追加一个指向 A、守卫为 `["eq",0,1]` 的分支，任何输入的发射结果都相同。**v5 原库读入通过，追加分支后报 `cycle /causality`。** 将追加守卫写成字面量 `0` 又通过；写成 `["lt","row.new_tokens","row.new_tokens"]` 仍误报确定环。[回归图构造](/home/prologue/src/engine/tests/stage2_templates.cpp:463) · [真实逐行求值](/home/prologue/src/engine/core/templates/member_map.cpp:133)

原因可定位到三个操作。摘要只跳过字面量 `0`；其余未识别且不含 `index_slot` 的守卫取得 `either`，同时保留 `exact_positions=true`；按槽取并后，A 获得 `later`，摘要便可构造 `ABA` 并把其中的 `BA` 环报为确定结果。针对跳过首位也做了独立对照：令环只在 B 首发时闭合，追加恒假的 `child_slot=null` 分支，同样会报 `cycle`。实际索引 0 始终发射 A。[守卫分类与槽合并](/home/prologue/src/engine/core/templates/interface.cpp:268) · [确定环判定](/home/prologue/src/engine/core/templates/interface.cpp:334) · [首发转移](/home/prologue/src/engine/core/templates/interface.cpp:343)

线性守卫的原生操作为 `eq/lt/le/and/or`。`>`、`≥` 可交换操作数表达，否定可用布尔式与 `0` 比较；`ne/gt/ge/not` 不是独立 wire 操作。未识别的含索引复合式进入保守路径。前沿数量仍至多为每槽一个首状态和一个中间状态，即 `O(|B|)`；代码仍枚举后继槽，没有按任意 `K` 展开或对可达关系取交集。**销号只需保证确定环依赖可行转移**：已证恒假的分支不贡献位置或跳过掩码，其余缺乏可行性证据的抽象环返回 `unproven_template`。保留真实反向链的 `cycle` 正例。[守卫语法](/home/prologue/src/engine/core/templates/guard.cpp:170) · [前沿保留与比较](/home/prologue/src/engine/core/templates/interface.cpp:350)

## 四、变更面、产物与日志核验

| 项目 | 核验结果 |
|---|---|
| **v4→v5 隔离** | 对照快照的 85 个 tracked diff 段和 20 个未跟踪文件摘要。仅 `selection.cpp` `+22/−15`、`interface.cpp` `+45/−23`、`stage2_templates.cpp` `+144/−0` 有代码变化；回执 `+42/−68`。Python、Docker、CMake、pyproject、共享资产均与基准一致。限定范围 `git diff --check` 通过，`src/`、`example/` 字节码路径为 0。[原始 numstat](/tmp/prologue-codex/stage2-r4-numstat.log:1) |
| **版本锁定** | 实读 HEAD 为 `f201084f3a7b192400c4d9ccda715006491735f3`；SGLang 的 gitlink 和子模块 HEAD 同为 `4e155ecc31af486c2878af4943a41c8378f69525`，子模块工作树洁净。[主机核验](/tmp/prologue-codex/stage2-r4-host.log:22) |
| **`prologue`** | 实测 `0555`，`6,230,008 B`，SHA-256 `bbd42d0191aa2a410bb3d8790857f318acab72473c0df84bbeb2be4facf7ac58`。与 UID 65534 副本逐字节相同。[构建记录](/tmp/prologue-codex/stage2-r4-offline-final.log:144) |
| **`prologue_local_graphs`** | 实测 `0555`，`4,943,120 B`，SHA-256 `e71384c8bff9446514a40f526009c38a1c26687e929b76a32d2234955edf297e`。与 UID 65534 副本逐字节相同。较 v4 增 `67,208 B = 65,536 + 1,672`。v5 的 RW LOAD 文件偏移为 `0x3c2ca8`、对齐为 `0x10000`，与回执的一次 64 KiB 对齐跨越解释一致；允许的 v4 快照未附旧 ELF 段表。[v5 段表](/tmp/prologue-codex/stage2-r4-host-readelf.log:79) · [v4 尺寸](/tmp/prologue-codex/stage2-r4-v4/docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:10) |
| **静态链接、握手与嵌入** | 对两份 ELF 实跑 `LC_ALL=C readelf -h -l -d -V`。均为 AArch64，`PT_INTERP`、`DT_NEEDED`、动态段和版本依赖均为 0。两次 `--version-json` 均返回 ABI 1、契约 2、构建 ID `Linux-aarch64-GNU-13.3.0-Release-44130f10d32a8ffff39e270f835d10da8ec128309d54ccb8ccc05d60c82d29ad`。用 `14,585 B` 合同和 `521 B` 成本目录的完整原始字节重数，结果为 `(1,1,1,0)`。三条退役命令各自退出 1，并准确返回 `unknown command` 及原命令名。[握手与嵌入日志](/tmp/prologue-codex/stage2-r4-offline-final.log:148) |
| **离线 Release 与净室检查** | GCC 13.3.0、Python 3.12.3；配置 `0.288 s`，clean build `68/68` 步、`149.822 s`、编译警告 0。独立检查编译数据库，55/55 条 C++ 命令含五项警告开关及 `-Werror`，`service_model.cpp` 含 `-ffp-contract=off`，链接规则中 OpenSSL 引用为 0。include trace 实数为 25 头、27 TU，禁止 include 与警告命中均为 0。[构建日志](/tmp/prologue-codex/stage2-r4-offline-final.log:7) · [编译选项与注册](/tmp/prologue-codex/stage2-r4-offline-final.log:88) |
| **测试与时限** | 三个独立 C++ 程序合计 `0.021 s < 2.0 s`。五套 CTest 各注册一次，5/5 通过，外部墙钟 `1.929 s < 2.0 s`。安装版 `self-check` 为 `2.464 s < 5.0 s`，内层 CTest 5/5、`1.90 s`。这些是最终构建日志的计时。[独立程序](/tmp/prologue-codex/stage2-r4-offline-final.log:88) · [CTest](/tmp/prologue-codex/stage2-r4-offline-final.log:108) · [self-check](/tmp/prologue-codex/stage2-r4-offline-final.log:140) · [逐套记录](/tmp/prologue-codex/stage2-r4-last-test.log:245) |
| **非 root 与裸机** | UID 65534 增量构建 `16.328 s`；注入链接失败后 `0.064 s`、退出 1，旧哈希及 inode 保全；恢复 `0.482 s`，两份重发为 `0555`。openEuler 22.03 LTS、glibc 2.34、Python 3.10.2 的 Stage 1/2 smoke 分别为 `1.471 s`、`4.559 s`。Ruff 通过，117 个可达模块的导入图无环，运行时 AST 扫描命中 0。[失败保全与恢复](/tmp/prologue-codex/stage2-r4-nonroot.log:42) · [Stage 1](/tmp/prologue-codex/stage2-r4-host.log:59) · [Stage 2 与卫生检查](/tmp/prologue-codex/stage2-r4-host.log:164) |

本轮由只读沙箱会话（`gpt-6.2-astra xhigh`, session `01a231eb-5b57-7a81-a6d8-8400faccc3cb`）以只读方式直接调用 v5 发布 ELF 独立核验，并由 `reviewer-astra` 落盘至 `stages/stage-02/review-r5-astra.md`。读库成功的对照使用故意不同的查询域作标记，确认已越过整库校验；该标记只证明读库成功。完整离线构建、CTest 和故障注入的耗时取自原始日志，未在本轮重跑。封板剩余条件为上述两项语义回归销号，五项终裁递延维持原排期。
