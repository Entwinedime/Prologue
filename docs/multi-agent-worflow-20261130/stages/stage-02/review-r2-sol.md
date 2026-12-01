# Stage 2 Step 4R · 独立聚焦复审 `reviewer-sol`

## 一、审查摘要与二轮总体裁决

**评级 D。Must Fix 未归零，建议继续 Step 3R 修复，暂缓封板。**

| Must Fix | Should Improve | Nice to Have | Leave Alone |
| ---: | ---: | ---: | ---: |
| **7** | **2** | **0** | **1** |

23 项追踪结果为 **12 Closed、10 Partially Closed、0 Open、1 Carried Forward**。新版双静态 ELF、单向净室链接、三种安装资源归属、PP 原生正槽和分页商余守卫均有正向证据。阻塞项集中于读端类型一致性、候选等价判定、委托后的状态重定位、映射子调用资格、分支接口因果、迟加载 ABI 校验及共享声明的异常类型。

审查基线为 `refactor/clean-architecture` 的 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang 固定于 `4e155ecc31af486c2878af4943a41c8378f69525`。本轮独立只读，设备耗用 **0 NPU 卡秒**。下文的 `rulings-r1.md`、`build-receipt.md` 和 `review-debate.md` 均位于 `docs/multi-agent-worflow-20261130/stages/stage-02/`。

## 二、Wave 4 独立只读实证表

| 证据 | 核验方式 | 结果 |
| --- | --- | --- |
| **本机实测** | `git rev-parse HEAD`、SGLang gitlink 和子模块状态、限定范围的 `git status --porcelain`、`git diff --check HEAD` | 基线吻合，子模块干净。收据 v2 **100/100** 项路径及状态一致，另有 22 项流程文档变更。审查范围内未发现未申报源码或制品配置变更，空白检查通过。`build-receipt.md:104`。 |
| **本机实测** | `stat`、`sha256sum`、`LC_ALL=C readelf -h -l -d -V` | 两者均为 `0555`、AArch64 静态 ELF，无 `PT_INTERP`、`DT_NEEDED`、动态节和符号版本依赖。`prologue` 为 **6,158,632 B**，SHA-256 `334930a47f27fe48354f44536aee68656f9e2bc2685f30c0a4a9ce806d02dea1`。`prologue_local_graphs` 为 **4,872,128 B**，SHA-256 `a7de391da2f15e80c18452757add6977fa7d7f97ece46da4b3bda52c5887abeb`。 |
| **本机实测** | 双 ELF `--version-json`、独立重算 CMake 的 116 个输入、调用三旧命令 | ABI 1、contract 2，构建摘要均为 `ac240e20f6c818374e407320092c0d6eaef333835b867f8dc2efa05609278bcb`。`supplement-template`、`template-evidence`、`join-observation` 均退出 1 并报 `unknown command`。`src/engine/CMakeLists.txt:103`。 |
| **本机核对构建记录** | `compile_commands.json`、`build.ninja`、`stage1_headers.hpp.includes`、`ctest --show-only=json-v1` | **55/55** C++ TU 带五项警告旗标，`service_model.cpp` 带 `-ffp-contract=off`，零 OpenSSL 引用。`contracts ← graph ← templates ← sglang` 单向，两独立消费者无 `prologue_core` 边。**25 个头、27 个 TU** 与源码清单逐项相等，记录无禁用 include 或 warning。五套 CTest 各注册一次。 |
| **本机实测** | 按字节比对源码、HEX 嵌入头和双 ELF，运行 Python 声明解析器 | 同源 **14,428 B**，raw SHA-256 `4265bfb80407336a321655440fb8b46d577b2d791820fb3d7e8fb2898b5f0c52`，`shared` 摘要 `630ee71bddb9ad5e42da39408997f98050697ecce096bcf7222c10b9a6febe83`。`cost_families.json` 仍为 **521 B**，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。 |
| **本机实测** | 从仓库外启动 Python，导入三份现有 target 安装件 | `regular`、`site-packages`、`dist-packages` 均选中自己的 **14,428 B** 文件，外层 **14,151 B** 文件未被选用。复验使用实际安装副本。重新安装和镜像构建沿用收据。 |
| **本机实测** | Ruff、Python AST 扫描、急切导入图、隔离导入与缓存扫描 | Ruff 通过。232 个生产模块无禁用项，118 个可达模块的急切导入图无环。114 个 common、host、verification 等模块实际导入成功，Torch、SGLang 和设备 SDK 导入尝试为零。`.pyc` 与 `__pycache__` 为零。 |
| **本机实测** | 六文件补丁前后 SHA、只读加载补丁字节并执行 CPU 夹具、独立定价 | 三条原生 PP 循环共 15 个用例通过，覆盖正确槽、错槽、DP-sync 替换、旧批退休及清理。分配器和 prebuilt 夹具通过。`native_guards()` 通过。冻结成本样本独立算得 **20、17 ns**。`src/engine/tests/stage2.py:347`、`:635`、`:960`。 |
| **仅收据 v2** | 离线干净重编、全套执行和 UID 65534 发布保全 | 收据记录 68 步、147.482 s、零告警，三个 C++ 程序累计 **0.014 s**，并行 CTest **1.827 s**，完整 self-check **2.461 s**。UID 65534 注入失败后两份哈希和 inode 保全。本机 Docker socket 拒绝访问，动态测试辅助程序缺所需 `GLIBCXX_3.4.29/.31/.32`。`build-receipt.md:31`。 |
| **仅收据 v2** | 完整 openEuler smoke、离线 sdist/wheel、collector/control 镜像、真实写盘事务 | 收据记录裸机 smoke **1.417/2.677 s**，安装资源与镜像层字节一致，记录了真实链接、回读和回滚。只读复审核对实现、测试断言和现有制品。`build-receipt.md:44`、`:68`、`:84`。 |

## 三、23 项追踪编号逐项关闭核验矩阵

| 追踪项 | 状态 | 核验结论 |
| --- | --- | --- |
| **J-MF-01** 地址、v2 生产和消费 | **Partially Closed** | 子 `guard` 随 `local_document()` 入 frame 摘要，父绑定引用子地址。链接和现役生产输出 v2，局部展开校验可信契约摘要。Python 已拒绝旧 `site`、`repeat_count` 反例，仍接受布尔索引。见 MF-R2-01。`src/engine/core/templates/identity.cpp:55`、`:63`，`src/engine/core/templates/library.cpp:443`，`src/engine/tools/commands.cpp:289`，`src/engine/tools/local_graphs.cpp:110`，`src/python/prologue/host/libraries/release.py:72`。 |
| **J-MF-02** 公开绑定与重叠 | **Partially Closed** | 静态证明分别代换固定值，求共同必需键。运行时遍历全部来源，等价帧按摘要取代表，查询返回合格来源。两种原固定参数反例有回归。新的比较范围仍遗漏子守卫与 packing 实参。见 MF-R2-02。`src/engine/core/templates/selection.cpp:188`、`:314`、`:490`、`:549`、`:575`，`src/engine/tests/stage2_templates.cpp:179`。 |
| **J-MF-03** 逐跳授权 | **Partially Closed** | 授权表已覆盖 1A–1D、无证祖先上限和中跳省略，serving 跨库传来源资源并生成证书。`local` 有可信参与者映射，别名、旧代际与通信原反例有测试。受委托无证子帧的动态状态重定位仍脱离检查。见 MF-R2-03。`src/engine/core/templates/bindings.cpp:143`、`:183`、`:202`，`src/engine/adapters/sglang/templates.cpp:433`，`src/engine/adapters/sglang/actions.cpp:143`，`src/engine/tests/stage2.py:1052`。 |
| **J-MF-04** 映射输入与空语义 | **Partially Closed** | 根映射缺键和坏类型共用 `MapMembers::input` 诊断。实例化按声明数组判空，空例不求值工作哨点。递归查询仍跳过嵌套映射输入和映射子帧资格。见 MF-R2-04。`src/engine/core/templates/member_map.cpp:101`，`src/engine/core/templates/selection.cpp:388`、`:437`，`src/engine/core/templates/instance.cpp:105`、`:172`，`src/engine/tests/stage2_templates.cpp:315`。 |
| **J-MF-05** 可见因果与状态效果 | **Partially Closed** | 原空、非空接口已有共锚/正长路径两项，普通四向可达及父边成环测试保留，当前层内部读写纳入接口。非空接口仍汇合互斥成员分支，父层未汇入外部可见子帧效果。见 MF-R2-05。`src/engine/core/templates/interface.cpp:62`、`:82`，`src/engine/core/templates/identity.cpp:156`、`:205`，`src/engine/tests/stage2_templates.cpp:55`、`:80`、`:216`。 |
| **J-MF-06** 符号成本缺口 | **Partially Closed** | 代码传递 `legacy_origin`，Python 标记符号定义，`cost-points` 对其返回 `unseen_work`。冻结样本独立核算 20、17 ns。仓库回归从手工 `gap` 开始，尚未锁住实际实例化产生的 gap 到 Python 的第一跳。见 SI-R2-02。`src/engine/core/performance/work_costs.cpp:246`、`:277`、`:305`，`src/python/prologue/host/performance/requirements.py:81`，`src/engine/tests/stage2.py:987`。 |
| **J-MF-07** 增量发布 | **Closed** | 源码贯通候选内真实导入、链接、链后回读、成本和原子切换。拒绝测试在真实 `import-templates` 核查结构化 `unauthorized_rebinding`，已断言 stale base、字节、inode 和目录保全。完整执行沿用收据。多 worker 发布覆盖仍可强化。`src/python/prologue/host/libraries/templates.py:87`、`:102`、`:124`，`src/python/prologue/host/libraries/store.py:53`、`:72`，`src/engine/tests/stage2.py:1238`、`:1285`。 |
| **J-MF-08** ABI 激活 | **Partially Closed** | registry 前后检查、单设备 `scoped`、已加载 owner 异常规范化及参数 kind/default 校验已接入。本机复现已通过的 hook 和静态观察回调漏过迟加载模块，且 `scoped` 家族仍有非持久失配分支。见 MF-R2-06。`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:64`、`:83`、`:126`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:47`、`:60`。 |
| **J-MF-09** 离线补丁构建副本 | **Closed** | 目录名白名单移除，真实子模块与错 revision 的只读入口拒绝实测通过，六文件原始和变换哈希独立重算相符。源码保留软硬链接、脏字节检查，Dockerfile 清理脚本。任意命名目录的实际写入及幂等性沿用收据。`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:149`、`:165`，`docker/images/sglang/Dockerfile:14`，`build-receipt.md:86`。 |
| **J-MF-10** 分配条件对称 | **Closed** | 生产源码无 `allocation_branch`。本机 199/200 页探针验证观察端与控制分类统一写 `allocation`，恢复段后清空。`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:74`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:143`，`src/engine/tests/stage2.py:688`。 |
| **J-MF-11** PP 异步深度 | **Closed** | 源码贯通 task、session、`NativeInstance`、`configure` 和 `ServerArgs`，含零缺省、非负和加法上界。`pipeline_configure` 读取真实 socket 消息，收据确认执行。本机独立执行原生两槽和三槽夹具。`src/engine/core/serving/sglang_session.cpp:101`、`:124`，`src/engine/core/serving/controller/native.cpp:55`，`src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:154`，`src/engine/tests/stage2.py:564`。 |
| **J-MF-12** 精确分页 | **Closed** | 三处共用常量页宽、受检页数及余数范围。本机用真实守卫确认接受 `(1,16,4)`、拒绝 `(1,15,5)`，生产坐标范围有正页宽和 i64 检查。`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:27`、`:41`，`src/engine/tests/stage2.py:645`。 |
| **J-MF-13** 共享闭表 | **Partially Closed** | 四项原始变体有双端回归，Python 独立复验全部拒绝，发布字节为 8/3/2/1。另有信号引用坏类型泄出 `TypeError`，资源操作空串两端不对称。见 MF-R2-07。`src/engine/adapters/sglang/contract.cpp:61`、`:73`、`:83`、`:115`，`src/python/prologue/common/sglang_contract.py:112`、`:120`、`:129`，`src/engine/tests/stage2_sglang.cpp:31`。 |
| **RC-23** 四个结构动作 | **Closed** | 四项已登记。C++ 描述及读取入口、Python 发布和 cache 入口均检查结构动作。Python 独立确认未知动作报 `invalid_reference`。`src/shared/sglang_contract.json:5`，`src/engine/adapters/sglang/templates.cpp:264`，`src/engine/adapters/sglang/contract.cpp:162`，`src/python/prologue/host/libraries/release.py:104`。 |
| **RC-24** 同标签原型折叠 | **Closed** | 同标签比较含 `call.arguments`，并递归比较帧，张量和 writer 坐标相对成员路径归一化。测试明确令 `new_tokens` 和 `2×new_tokens` 不同，验证拒绝折叠。`src/engine/core/templates/production.cpp:257`、`:307`、`:321`，`src/engine/tests/stage2.py:946`。 |
| **RC-26** target 资源所有权 | **Closed** | 三个实际已安装副本在有外层陈旧文件时均返回新 raw SHA。代码校验 RECORD 长度与 SHA，保留 control 定案路径。`src/python/prologue/common/sglang_contract.py:19`、`:27`、`:35`，`docker/images/control/Dockerfile:10`。 |
| **J-SI-01** 跨变体 `Order` | **Partially Closed** | 具名控制锚点和资源类用于匹配，实例器使用目标 export 序号。匿名端点仍以同序号、同资源类推断语义身份。见 SI-R2-01。`src/engine/core/templates/interface.cpp:17`，`src/engine/core/templates/instance.cpp:307`。 |
| **J-SI-02** 安装兼容 | **Closed** | 与 RC-26 共用真实安装副本实测。control 路径以源码和收据确认。`src/python/prologue/common/sglang_contract.py:24`、`:38`，`build-receipt.md:46`。 |
| **J-SI-03** 成员索引 | **Closed** | 本机复跑证实 K 为 `1/2/4/64` 时分别访问 `1/2/4/64` 行，重复、缺失和乱序均拒绝。`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:108`，`src/engine/tests/stage2.py:655`。 |
| **J-SI-04** PP 正例 | **Closed** | 本机用六文件哈希验证后的源码执行三条原生循环，正确槽进入原生 launch，错槽拒绝，PD prefill 选择后实际 launch 看见替换后的空同步批次。`src/engine/tests/stage2.py:83`、`:347`、`:360`、`:381`。 |
| **J-SI-05** 复杂候选见证 | **Partially Closed** | 已覆盖固定子调用和张量 shape，动态映射、迟绑定状态及预算耗尽可标未证实。当前比较仍可把只比较了部分几何的帧标为等价。与 MF-R2-02 同根。`src/engine/core/templates/selection.cpp:188`、`:613`，`src/engine/tests/stage2_templates.cpp:239`。 |
| **J-NH-01** 可选字段诊断 | **Closed** | `communication`、`allocations`、`state_slots`、`pool_generations`、`rebinding` 共用带字段指针的类型校验。`state_input` 和 `tensor.writer` 保持可空。已落测试覆盖前四项。`src/engine/core/templates/library.cpp:357`、`:365`、`:375`、`:382`，`src/engine/tests/stage2.py:1187`。 |
| **J-LA-01** Stage 1 留存 | **Carried Forward** | 两个实现文件相对基线无差异。`SI-R4-01/02` 继续结转 Stage 6。`src/python/prologue/verification/core/graph_contents.py:169`，`src/python/prologue/host/runtime/native.py:110`。 |

## 四、二轮新发现与残余缺陷

### Must Fix

**MF-R2-01 · Python 认可布尔索引，C++ 按整数拒绝。**  
**Python 实测、C++ 源码核验。** 在以旧真实 `output_skip` 夹具构造的单叶 v2 对照中，只把投影的 `frame.resources[0]` 或 `frame.definition` 由整数 `0` 改为 `false`，保持寻址对象不动并重算投影摘要。真实 `template_projection` 两例均接受。资源列表比较把 `False` 当作 `0`，定义索引又直接进入 Python 列表下标。C++ `read_frame` 两处均要求真实 i64。结果是 Python 可以发布 C++ 无法消费的同一份 v2。修复应对索引做严格类型、范围校验，并让对象与投影使用类型敏感的比较。对同一变体测试 Python 发布、查询和 serving 读取。`rulings-r1.md:28`，`src/python/prologue/host/libraries/release.py:76`、`:83`，`src/engine/core/templates/library.cpp:16`、`:349`、`:369`，`src/engine/core/contracts/json.hpp:161`。

**MF-R2-02 · 静态见证可把不同行为判作等价。**  
**源码反例。** `same_realization` 删除 `constants`，只求值 work repeat、端口 `shape` 和子调用实参。保持同一张量 shape 与 packing 表达式，令两个候选分别补全 `row_extent=16/32`，且公开调用省略该键。比较器保留同一 `row_extent` 表达式，实际 `RowPacking::bind` 却会对结束位置为 17 的同一输入产生拒绝与接受的差异。固定子调用比较也递归删除 `guard`，在发布见证上未核验两侧子守卫是否都成立。修复应使用绑定后的合法性与可观察语义比较，纳入 packing 等实际求值项，无法比较的候选保留 `unproven_template`。补充同 shape 异 packing、同子定义异 guard 的发布与查询对照。`rulings-r1.md:22`，`src/engine/core/templates/selection.cpp:188`、`:218`、`:244`、`:622`，`src/engine/core/templates/instance.cpp:172`、`:363`、`:370`，`src/engine/core/graph/state.cpp:98`。

**MF-R2-03 · 无证后代的动态状态坐标可越过继承授权。**  
**源码调用链。** 委托遍历用 nominal `frame.state_slots` 检查继承授权。实际状态必须等于原坐标的约束位于当前帧含 `rebinding` 的分支。受委托但当前帧无证时，`accepts_state` 只比较相对层、字节和池别名形状。它允许同形状的实际状态移到另一个池或绝对层。实例器随后按动态输入重建槽声明并发出作用，局部图校验使用这些新声明。将 nominal 只读槽改绑到另一同形状槽，即足以给出违反委托范围的不变量反例。修复应在整个受委托子树依据实际池及槽三元组重验权限、代际和映射，保留普通非委托重定位能力。补无证后代的动态状态对照，覆盖异池、绝对层偏移及授权同池正例。`rulings-r1.md:23`，`src/engine/core/templates/bindings.cpp:195`、`:223`、`:283`、`:305`，`src/engine/core/templates/instance.cpp:241`、`:248`、`:262`，`src/engine/core/graph/graph.cpp:702`。

**MF-R2-04 · 查询与实例化只在根映射的输入检查上对齐。**  
**源码调用链。** `FrameSelection::resolve` 仅在 `path_.empty()` 时执行 `expand`。普通父帧下的映射子帧因而可在缺必需数组时被查询选中，实例化才报 `/work/<input>`。即使是根映射，查询的 `expand` 也只选择分支，随后直接复制映射绑定，实际实例化会对每个成员求值子实参和子守卫。收紧已寻址的 `row_copy` 子守卫可改变实例化结果，查询覆盖仍可能保持。修复应共享递归的映射输入、子实参和资格校验，覆盖嵌套缺键、错类型、合法空数组和子守卫拒绝。`rulings-r1.md:24`，`src/engine/core/templates/selection.cpp:388`、`:437`、`:539`，`src/engine/core/templates/instance.cpp:105`、`:117`、`:172`。

**MF-R2-05 · 非空接口汇合互斥分支，可发布未发生的因果。**  
**源码反例。** `InterfaceConstruction` 将非空映射的成员连接接入所有相容子槽，再把所有子槽的闭包合入非空接口。若两个分支具备相容入口和出口，只有 A 存在内部输入到输出路径，非空接口仍会声明 A 的路径。仅选择 B 的实例只从 `node.members` 发边。另一个残余是 `boundary_effects` 仅遍历当前 definition 的访问，父接口没有汇入子帧对可见槽的读写差异。修复应按可证明分支产生接口，或只发布实际保证的关系。用异构单分支、反序组合和父层可见槽的子层读写做独立 BFS 与接口摘要对照。`rulings-r1.md:25`，`src/engine/core/templates/interface.cpp:66`、`:82`、`:110`，`src/engine/core/templates/identity.cpp:156`、`:171`、`:205`，`src/engine/core/templates/instance.cpp:315`。

**MF-R2-06 · 首次通过的 ABI 门漏检迟加载目标。**  
**Python 实测。** 只隔离磁盘根验证，在第一次通过 `HookTable.gated` 后向 `sys.modules` 加载路径正确、patch marker 错误的 PP 模块。第二次同一 hook 仍执行，静态前缀回调也确实调用了订阅者。对同一状态直接执行 `verify_loaded()` 会得到 `unsupported_abi` 并锁存。另实测 `scoped` 缺方法虽返回 `unsupported_abi`，该分支未锁存。依赖模块缺失时别名比较仍可跳过。修复应按实际目标及依赖完成首次使用前验证，使缓存随加载状态失效，并统一锁存包括 scoped 安装失败在内的 ABI 失配。保留上游吞异常、单设备和显式 apply 的负例，增加“首次成功后才加载坏模块”的实际订阅者断言。`rulings-r1.md:34`，`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:83`、`:126`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:15`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:60`、`:78`。

**MF-R2-07 · 共享闭表仍存在坏类型逃逸和接受域差异。**  
**Python 实测、C++ 源码核验。** `signals[0].port_id=[]` 直接进入字典键，真实 Python 解析器抛出裸 `TypeError`。再增加一条唯一的 `resource_calls` 声明，`operation=""` 被 Python 拒绝，C++ 将其作为普通字符串接受，唯一性检查又以空串表示 `null`。原四项变异修复成立。闭表仍需在引用查找前验证类型，对 nullable 与非空字符串统一判据。用同一字节变体比较两端的接受域和结构化错误类别。`rulings-r1.md:31`，`src/python/prologue/common/sglang_contract.py:120`、`:129`，`src/engine/adapters/sglang/contract.cpp:73`、`:83`。

### Should Improve

- **SI-R2-01 · 匿名 export 的跨变体匹配证据不足。** 无具名控制标签时，以同序号和资源类选择目标，可将语义不同的匿名 export 视为同一边界。现有证据定位到判据，尚无现役制品的实际误接对照。补同资源类、同序号、语义不同端点的负例，要求稳定锚点或显式兼容依据。`src/engine/core/templates/interface.cpp:17`、`:26`，`src/engine/core/templates/instance.cpp:307`。
- **SI-R2-02 · 两个回归仍应贯穿现役边界。** 成本测试手工填写 `legacy_origin=False`，漏过真实实例化与 `WorkCosts::timing` 产生缺口的第一跳。发布测试确认真实链接发生，但回滚夹具只检查一份 compiled worker。补一例从真实符号实例进入 Python 后查得 `unseen_work`，再补两个 worker 的实际发布链接、链后回读和回滚。`src/engine/tests/stage2.py:987`、`:1243`，`rulings-r1.md:29`、`:30`。

### Nice to Have

本轮无新增。

### Leave Alone

- **J-LA-01** 保持 `SI-R4-01/02` 的 Stage 6 原登记。`docs/multi-agent-worflow-20261130/stages/stage-01/verdict.md:39`。

本轮未独立重编容器、重装离线包或复跑完整写盘及墙钟门，相应结果沿用收据 v2。7 项阻塞根因均有本机反例或可定位的源码证据。
