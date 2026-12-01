# Stage 2 Step 4R 二轮四方联合审查报告

## 一、二轮联合裁决摘要与 4/4 零分歧共识总览

**四方一致建议暂缓 Stage 2 封板，联合门控评级 D。** 15 项处置全部以 **4/4** 通过，计 **9 项 Must Fix、5 项 Should Improve、0 项 Nice to Have、1 项 Leave Alone**。建议协调者下达 **Step 3R-2**，按第四节的约束定点修复。独立复审评级为 Neon **C+**、Carbon **C+**、Sol **D**、Astra **D**。联合评级以交叉核验后确认的生产路径阻塞为准。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r2-neon.md:5`、`debate-r2-carbon.md:9`、`debate-r2-sol.md:3`、`debate-r2-astra.md:3`、`:7`。

唯一曾有定级分歧的是 **`R2-ASTRA-15`**。Astra 独审以 `Must Fix` 提出匿名多出口按 ordinal 误接的风险，Sol 将同一机制列为 `Should Improve`，Carbon 和 Neon 支持 Sol 定级。Astra 复核具名首尾端口和现役成员回归后，**正式撤回 Must Fix 异议**，四方一致并入 `U2-SI-01`。验证范围仍覆盖同资源类、多个匿名出口、语义反序的负例。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-astra.md:57`、`debate-r2-carbon.md:28`、`debate-r2-neon.md:24`、`debate-r2-sol.md:97`、`debate-r2-astra.md:5`、`:40`。

### 首轮 23 项追踪的收敛进展

| 独立核验 | 报告原口径 |
|---|---|
| Neon | **19/23** 完全闭环，4 项局部缺口。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:14` |
| Carbon | **22/23**，按原始裁决反例验收，计入延期项的保全。`J-SI-05` 扩展后发现新的复制几何见证问题。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-carbon.md:6`、`:57` |
| Sol | **12 Closed、10 Partially Closed、0 Open、1 Carried Forward**。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-sol.md:11`、`:34` |
| Astra | **9 Closed、14 Partial、0 Open**，其中 `J-LA-01` 按延期保全计为 Closed，并继续结转。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-astra.md:3`、`:35` |

按 Sol 和 Neon 的阶段进展口径，**已有 12–19 项闭环**。Sol 的逐项账目中，12 个验收通过项为 `J-MF-07/09/10/11/12`、`RC-23/24/26`、`J-SI-02/03/04`、`J-NH-01`，10 个部分闭环项为 `J-MF-01..06`、`J-MF-08/13`、`J-SI-01/05`，另有 1 项结转。原始反例已有明确进展，包括 v2 生产和链接、逐跳授权向量、根空映射、原生 PP 正槽、分页商余、安装资源归属、发布失败保全。二轮发现的边界条件按下表归并，共剩 9 个阻塞簇。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:20`、`:27`、`:33`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:78`、`:90`、`:100`。

### Wave 4 制品与性能门全绿

四方裸机记录均确认发布制品为 `0555` 的 ELF64 AArch64 静态可执行文件，零 `PT_INTERP`、零 `DT_NEEDED`，无动态节及符号版本依赖。ABI revision 为 1，contract revision 为 2，构建摘要均为 `ac240e20f6c818374e407320092c0d6eaef333835b867f8dc2efa05609278bcb`。主笔复核了留存制品的权限、头部、哈希、版本和嵌入字节。源码核验基线为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang gitlink 为 `4e155ecc31af486c2878af4943a41c8378f69525`。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:152`、`review-r2-carbon.md:14`、`review-r2-sol.md:20`、`review-r2-astra.md:75`、`build-receipt.md:3`、`:9`、`:12`。

| 制品 | 字节数 | SHA-256 |
|---|---:|---|
| `prologue` | 6,158,632 | `334930a47f27fe48354f44536aee68656f9e2bc2685f30c0a4a9ce806d02dea1` |
| `prologue_local_graphs` | 4,872,128 | `a7de391da2f15e80c18452757add6977fa7d7f97ece46da4b3bda52c5887abeb` |

| 记录归属 | 已构建 C++ 测试累计 | 五套 CTest | 完整 self-check 外部墙钟 |
|---|---:|---:|---:|
| Neon 离线容器 | **0.0105 s** | 5/5，1.82 s | **2.3655 s** |
| Carbon 离线容器 | **12.31 ms** | 5/5，1.83 s | **2.393 s** |
| 构建收据 v2 | 0.014 s | 5/5，1.827 s | 2.461 s |

Carbon 将 Stage 1 的两个 suite 分开计量，Neon 按程序计量。保留各自报告的累计值。显示精度下，分项之和分别为 12.16 ms 和 0.0106 s，均远低于 2.0 s。首轮正式口径分别计已构建 C++ 测试累计墙钟和完整 self-check 外部单调墙钟，限值为 `<2.0 s` 与 `<5.0 s`。`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:145`、`review-r2-carbon.md:26`、`debate-r2-sol.md:107`、`build-receipt.md:34`、`rulings-r1.md:10`。

收据记录无网 Release 构建 68 步零警告、25 个公开头和 27 个净室 TU 审计通过、55 个自有 C++ TU 启用五项警告、两个最小消费者独立链接且无 OpenSSL。UID 65534 故障保全与恢复、三种 RECORD 归属、sdist 重建 wheel、双镜像资源字节一致、三条退役 CLI 拒绝、Ruff 和 AST 卫生检查均有通过记录。openEuler 22.03 的 Stage 1/2 烟测分别为 1.417 s 与 2.677 s。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:30`、`:40`、`:46`、`:68`、`:70`，`docs/multi-agent-worflow-20261130/stages/stage-02/review-r2-neon.md:145`、`:155`。

## 二、统一根因总表与 100% 四方编号映射矩阵

矩阵含 **36 个独立原始编号**，Neon `SI-R2-02` 与 Carbon `C-R2-02` 各拆成两项，共 **38 个子项**，分属 Neon 7、Carbon 3、Sol 9、Astra 19。`J-LA-01` 是另计的一项共同延期裁决。各行 **4/4** 表示 Neon、Carbon、Sol、Astra 均赞成最终处置。空格表示该方独审无对应原始编号。

| 统一编号与主题 | Neon | Carbon | Sol | Astra | 票数 | 证据归属与源码定位 |
|---|---|---|---|---|---:|---|
| `U2-MF-01` 等价、代表与观测 |  | `C-R2-01` | `MF-R2-02` | `R2-ASTRA-01/02/03` | 4/4 | Carbon CLI 512/1024 B，Sol、Astra 源码复核。`src/engine/core/templates/selection.cpp:188`、`:405`、`:552` |
| `U2-MF-02` v2 摘要 | `MF-R2-01` |  |  | `R2-ASTRA-10` | 4/4 | Neon 裸机发布 Probe A，Astra 和 Sol 的读取探针。`src/python/prologue/host/libraries/release.py:230`、`:328` |
| `U2-MF-03` v2 与旧格式校验 |  | `C-R2-02a` | `MF-R2-01` | `R2-ASTRA-09/13` | 4/4 | Carbon 双端变体，Sol、Astra Python 探针及 C++ 读路复核。`src/python/prologue/host/libraries/release.py:24`、`:64`、`:76`，`src/engine/core/templates/library.cpp:450`，`src/engine/tools/serving.cpp:105` |
| `U2-MF-04` PP 根动作与闭表 | `MF-R2-02`、`SI-R2-02a` |  | `MF-R2-07` | `R2-ASTRA-12` | 4/4 | Neon 裸机 Probe B，Sol、Astra Python 探针，Astra 生产入口排查。`src/engine/adapters/sglang/templates.cpp:262`，`src/engine/adapters/sglang/contract.cpp:53`，`src/python/prologue/common/sglang_contract.py:123` |
| `U2-MF-05` 委托状态坐标 |  |  | `MF-R2-03` | `R2-ASTRA-04` | 4/4 | Sol、Astra 源码推导。`src/engine/core/templates/bindings.cpp:195`、`:305`，`src/engine/core/templates/instance.cpp:241` |
| `U2-MF-06` 映射资格与折叠 | `MF-R2-03`、`SI-R2-02b` |  | `MF-R2-04` | `R2-ASTRA-05/14` | 4/4 | Neon 裸机 Probe C/C2，Sol、Astra 源码复核。`src/engine/core/templates/selection.cpp:388`、`:494`，`src/engine/core/templates/production.cpp:321`、`:369` |
| `U2-MF-07` 空 map 声明不变量 |  |  |  | `R2-ASTRA-06` | 4/4 | Astra 独立发现，四方确认源码可达的 C++ 未定义行为。`src/engine/core/templates/validation.cpp:139`、`:296`，`src/engine/core/templates/identity.cpp:205` |
| `U2-MF-08` 因果与公开状态效果 |  |  | `MF-R2-05` | `R2-ASTRA-07/08` | 4/4 | Sol、Astra 源码构造，Neon 提出环检测防回归约束。`src/engine/core/templates/interface.cpp:66`、`:110`，`src/engine/core/templates/identity.cpp:156`、`:205` |
| `U2-MF-09` 迟加载 ABI 与失败锁存 | `MF-R2-04` |  | `MF-R2-06` | `R2-ASTRA-11` | 4/4 | Neon Probe D2，Sol 实际订阅者探针，Astra 双依赖组探针。`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:83`、`:105`、`:126`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:60` |
| `U2-SI-01` 匿名出口匹配 |  |  | `SI-R2-01` | `R2-ASTRA-15` | 4/4 | 源码与具名正例，Astra 正式撤回阻塞档。`src/engine/core/templates/interface.cpp:29`，`src/engine/tests/stage2.py:774` |
| `U2-SI-02` 原生回调边界 |  | `C-R2-02b` |  | `R2-ASTRA-16` | 4/4 | Sol、Astra Python 探针。`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:352`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:70` |
| `U2-SI-03` 成本与发布回读 |  |  | `SI-R2-02` | `R2-ASTRA-17` | 4/4 | 夹具与生产链源码核验。`src/engine/tests/stage2.py:987`、`:1243`、`:1301`，`src/python/prologue/host/libraries/templates.py:41`、`:129` |
| `U2-SI-04` 补丁路径与构建暂存 | `SI-R2-01` |  |  | `R2-ASTRA-18` | 4/4 | Neon 源码核验，Astra、Sol 内存路径探针。`docker/images/sglang/Dockerfile:12`，`src/engine/tests/stage1.py:1547`，`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165` |
| `U2-SI-05` ELF 契约归属 |  |  |  | `R2-ASTRA-19` | 4/4 | Astra、Sol 与主笔直接计数原始字节。`src/engine/CMakeLists.txt:6`、`:94` |
| `J-LA-01` Stage 6 结转 | 同意 | 同意 | 同意 | 同意 | 4/4 | `docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:10`，`build-receipt.md:100` |

以 Carbon 草案和 Sol 完整矩阵确定唯一主归属。Astra 确认书引出的交叉关联保留在修复实施中：Astra-03 的成员序列归因由 `U2-MF-01` 验收，与 `U2-MF-06` 共用成员输入语义。Astra-06 单列 `U2-MF-07`。Astra-13 的旧格式读口归 `U2-MF-03`，与 `U2-MF-04` 共用动作校验。Astra-08 的嵌套失真留在 `U2-MF-08` 证据链，修复由 `U2-MF-06` 的根限定消除。`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r2-carbon.md:19`、`:25`、`debate-r2-sol.md:13`、`debate-r2-astra.md:32`、`:39`。

## 三、9 项 4/4 共识 Must Fix 详解与反例摘要

**`U2-MF-01` · 完整实现等价和稳定观测归因。** `resolved_body` 解析 repeat、端口 shape 和固定子实参，仍保留 copy shape、copy packing 与端口 packing 的符号表达式。Carbon 的 `fp16[4,64]` 与 `fp16[4,128]` 实际复制 512 B、1024 B，发布却记为 `equivalent`，查询选择后还省略了实际观测。Sol 的 `row_extent=16/32`、行范围结束于 17 是独立反例。静态比较还会擦除未经见证验证的子守卫。同族 `try_emplace` 提前丢掉后到候选，直接观测匹配忽略有序 `member_inputs`，并用所选帧的 fixed 绑定代替其他来源自身的绑定。**回归**要求真实几何冲突报 `ambiguous_template`，子守卫先于几何比较，证据不足时为 `unproven_template`，反转输入候选后代表地址稳定，`[0,1]` 与 `[1,0]` 的直接观测归因可区分。`src/engine/core/templates/selection.cpp:188`、`:218`、`:325`、`:405`、`:552`、`:622`，`src/engine/core/templates/bindings.cpp:269`，`src/engine/core/graph/state.cpp:98`。

**`U2-MF-02` · 正常发布库可被摘要读取。** `TemplateCatalog.select` 选中 v2 manifest 后，`LibraryRelease.summarize()` 仍读取旧版顶层 `definitions`，公开 `library inspect` 抛出 `KeyError('definitions')`。复用已校验的 manifest 或投影视图，维持旧拆分 body 的定义去重口径。**回归**经真实发布后调用 `library inspect`，覆盖旧库、单 worker v2、多 shard 重复定义，以及损坏 manifest 被拒。`src/python/prologue/host/libraries/release.py:150`、`:178`、`:230`、`:328`，`src/python/prologue/host/cli/commands/library.py:58`。

**`U2-MF-03` · 跨语言读端同一接受域。** 重算投影摘要后，Python 接受布尔替换整数定义、资源索引和守卫；它也接受缺失或伪造的 overlap 数据。C++ 的严格索引及重建比较可拒绝这些不一致。`import_receipts=[null]` 则是两端共同缺口。Python v1 快速入口和 C++ serving 旧 body/header 分支还会漏掉 SGLang 逐 action 验证。**回归**以同一组 JSON 变体检查类型敏感比较、索引范围、`bindings` 必需字段和本地引用、收据行的结构和可验证引用。旧格式未登记 action 在发布和 serving 入口均须拒绝，合法旧库、v2 库和既有对象寻址语义继续通过。`src/python/prologue/host/libraries/release.py:24`、`:64`、`:76`、`:105`，`src/engine/core/templates/library.cpp:349`、`:450`，`src/engine/core/templates/local.cpp:85`，`src/engine/tools/serving.cpp:105`。

**`U2-MF-04` · PP 等待根可消费且闭表拒绝一致。** 上游 PP 路径实际调用 `work.wait()`，观察端与控制端分别产生同名等待根，等待消费对应 `completion`。`transfer_send_wait` 和 `transfer_receive_wait` 未登记，编译以 `invalid_reference /action` 拒绝。`signals[0].port_id=[]` 在 Python 泄出 `TypeError`。C++ 的空标识接受域更宽，资源唯一性键还会折合 `operation=""` 和 `null`。**回归**将发送、接收两个方向从生产器贯通编译、发布、查询和展开，核对完成信号与原提交配对，并以共用变异向量比对错误类别和字段指针。`third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:899`，`src/python/prologue/integrations/frameworks/sglang/observation/tensor_transfers.py:121`，`src/python/prologue/integrations/frameworks/sglang/control/workers.py:39`，`src/engine/adapters/sglang/templates.cpp:262`，`src/engine/adapters/sglang/contract.cpp:73`、`:83`。

**`U2-MF-05` · 委托权限覆盖实际物化坐标。** 祖先授权只读池 A，无本跳证书的子帧仍以 A 通过名义检查，调用却可把同构 `state_input` 绑定到池 B 或不同绝对 KV 层。实例器按实际输入重建本地槽，继承授权未在该落点重验。**回归**通过导入和实例化覆盖同授权池成功，以及换池、换绝对层或字节偏移、错 owner、过期代际和扩大写权限的拒绝。保留合法非委托重定位和显式登记的适配器映射。`src/engine/core/templates/bindings.cpp:195`、`:202`、`:283`、`:305`，`src/engine/core/templates/instance.cpp:241`、`:429`。

**`U2-MF-06` · 查询覆盖与映射展开一致。** Neon 的 `prebuilt_prepare`、`prebuilt_commit` 均复现从 `K=1` 样本编译、查询 `K=2` 报 `covered`，随后实例化因同一串行资源缺相邻 `Order` 边失败。查询还会先直接读取错型 `members`，并跳过已选映射成员的实参、子守卫。编译折叠仅归一化 `row_call.member`，未比较其余调用字段。**回归**覆盖 `K=1` 样本对 0/1/2 个成员的查询与实例化、双成员异分支换序、空发射和独立并行资源、`/work/members` 类型诊断、子守卫不满足、以及同 tag 的三个端口和 `packing_depth` 逐一变化。非法嵌套应在验证阶段拒绝。`src/engine/core/templates/production.cpp:302`、`:321`、`:369`，`src/engine/core/templates/selection.cpp:388`、`:440`、`:494`，`src/engine/core/templates/instance.cpp:105`、`:317`，`src/engine/core/graph/graph.cpp:780`。

**`U2-MF-07` · 空效果声明在结构验证时成立。** `empty_members_no_effects=true`、无 `map_members`、无观测的 entry 可以绕过 `observed_frame` 内的配对检查。寻址及实例化路径随后可解引用空 `optional`。**回归**令无观测坏定义在寻址或展开前返回带字段指针的诊断，覆盖从旧库和 v2 导入。合法空映射仍保持六项空归约、端点共锚、零内部工作、零状态效果和零伪因果边。适用空资格的固定子帧限制也在冻结时校验。`src/engine/core/templates/validation.cpp:134`、`:150`、`:296`，`src/engine/core/templates/identity.cpp:205`，`src/engine/core/templates/instance.cpp:78`、`:192`。

**`U2-MF-08` · 接口准确兑现可见因果和状态效果。** 非空接口先向兼容子槽接边，再合入所有分支闭包。若只有 A 具有 `in→out` 路径，仅选 B 的实例仍可能领到这项保证。普通父接口也会丢失子 map 的空/非空区分。公开槽由子帧从 read 改为 write 时，父摘要只扫描自身访问，可能保持相同。**回归**以实际图独立计算边界可达性和状态效果，覆盖仅 A、仅 B、混合反序、父反边成环、仅子层读写变化和未与端口事件重合的公开效果。嵌套 map 由根限定提前拒绝。`src/engine/core/templates/interface.cpp:66`、`:82`、`:110`、`:121`，`src/engine/core/templates/identity.cpp:156`、`:205`，`src/engine/core/templates/instance.cpp:315`。

**`U2-MF-09` · 业务回调前完成 ABI 验证。** 第一次调用后永久置位 `checked`，原生回调只查既有失败状态。迟加载带坏 marker 的 `allocator_npu` 后，Sol 实测已通过的 hook 和 allocator 订阅者再次执行，直接 `verify_loaded()` 才拒绝并锁存。Astra 的 `schedule_batch/common` 和 `allocator_npu/paged` 探针确认两组依赖次序均应纳入验证。`scoped` 缺方法、`apply` registry 查找以及插件初始化提前失败还有漏锁存分支。**回归**覆盖两组模块的两种加载顺序、模块替换及同模块 owner/函数/别名替换、插件注册前失败、显式和 scoped 激活。模拟上游捕获异常后仍须可见 `unsupported_abi`，坏状态出现后的业务调用计数为零。`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:83`、`:105`、`:126`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:34`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:60`、`:78`，`third_party/sglang/python/sglang/srt/plugins/__init__.py:129`。

## 四、四方联合防误修与最小架构约束

1. **`U2-MF-01` 同步修复 copy 求值和见证域。** 扩展 `resolved_body` 比较 work copy 与端口的 shape、packing 时，在 `production.cpp:478` 为仅由 copy 使用的可线性表达维度生成 `0 <= dim` 守卫，保留零尺寸。在 overlap 比较处处理有符号非负边界及受检溢出。无其他下界的公开维度可从 `INT64_MIN` 起见证，补求值后 `TensorRule::evaluate` 的负维异常会越过局部 `DiagnosticError` 捕获。CLI 顶层虽会转换诊断，编译仍会失败。域或成员几何无法证明时返回 `unproven_template`。新增回归同时覆盖无下界、零、负值和溢出。`src/engine/core/templates/production.cpp:478`，`src/engine/core/templates/selection.cpp:604`、`:625`，`src/engine/core/templates/guard.cpp:210`，`src/engine/core/graph/types.cpp:102`，`src/engine/tools/main.cpp:26`。
2. **`U2-MF-06` 根帧限定，串行泛化采用方案 A。** 在 `validation.cpp` 的现有帧校验中直接拒绝非根帧 `map_members`，在选择、寻址及实例化前确立共同输入域。现役 prebuilt map 在根 segment，普通子调用和 packed-row 继续受支持。对 `K=1` 样本缺少实际串行相邻 `Order` 证据的情况，`selection.cpp` 拒接 `K>=2` 的实际发射成员并报告 `unmatched_conditions`。以实际相邻成员及其资源为准，保留独立并行及分支不发射的合法用例。本轮禁止推测补边或引入嵌套接口组合器。`src/engine/core/templates/validation.cpp:41`，`src/engine/core/templates/selection.cpp:388`，`src/engine/core/templates/instance.cpp:317`，`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r2-neon.md:32`，`debate-r2-astra.md:49`。
3. **`U2-MF-08` 保全父层环检测。** 禁止将互斥分支因果改为朴素交集。A 有 `in→out`、B 无该路径时，交集会抹去 A 的路径；父层加 `out→in` 可能因此漏掉真实环。要求所有共享非空 `InterfaceId` 的分支投影到根的可见因果一致，或按可证守卫分立接口。递归将子帧对父公开 `state_slots` 的实际读写和权限投影入父接口摘要。`src/engine/core/templates/interface.cpp:66`、`:110`，`src/engine/core/templates/identity.cpp:156`，`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r2-neon.md:36`。
4. **`U2-MF-09` 保持框架边界，缓存完整验证对象。** `workers/plugin.py` 保持框架无关，框架专属初始化失败在 SGLang observation `install` 最外层锁存，`scoped`、`apply` 统一处理。通用入口在派发前失败时须经通用失败传播使该次激活显式失活，覆盖上游捕获异常后的业务入口。`verify_loaded()` 的 `O(1)` 快照同时包含受监视 `sys.modules` 模块、关键 owner、函数和别名的对象身份。同模块内的替换也使缓存失效。所有相关 hook 及原生入口共用快速校验，目标依赖未齐时保留待验证状态。保留来源、补丁哈希、marker、owner、alias、参数 kind/default 的完整检查。`src/python/prologue/workers/plugin.py:10`，`src/python/prologue/integrations/frameworks/sglang/observation/plugin.py:10`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:60`，`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r2-neon.md:40`，`debate-r2-astra.md:53`。
5. **`U2-MF-04` 按现役生产器补齐契约。** 登记 `transfer_send_wait` 和 `transfer_receive_wait` 并重建嵌入式、打包资源。Astra 排查直接提交点、动态 `boundary.operation` 和两个 PP 方向，未发现第三个有源码证据的漏登结构根。独立协议服务 `cpu_*_wait` 和绑定需求 `initialize_workers` 维持各自路径。双端在查表前校验标识非空和引用类型，`operation` 仅允许 `null` 或非空字符串，保留 `completion` 及既有 8/3/2/1 集合分区。`src/shared/sglang_contract.json:171`，`src/engine/adapters/sglang/contract.cpp:53`、`:83`，`src/python/prologue/common/sglang_contract.py:109`、`:123`、`:129`，`docs/multi-agent-worflow-20261130/stages/stage-02/debate-r2-astra.md:20`。

## 五、5 项 Should Improve 与 J-LA-01 汇总

| 编号 | 处置与验收 |
|---|---|
| `U2-SI-01` | 匿名出口改用唯一语义锚点或可证明的单出口对应。补同资源类双匿名出口语义反序的负例，保留 `call.enter/call.return` 具名异构正例。若取得合法现役输入错接或错报覆盖的证据，重新提请定级。`src/engine/core/templates/interface.cpp:16`、`:29`，`src/engine/tests/stage2.py:774` |
| `U2-SI-02` | 整个 prebuilt 调用正常返回前校验累计游标，允许中间 segment 为空，保持异常退出语义。`pp_slot` 在业务回调前检查 `pp_size>0` 与 `depth>=0`。覆盖遗漏末成员、空批、跨段完整批、零 PP 宽度及负深度。`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:116`、`:268`、`:352`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:70` |
| `U2-SI-03` | 用实际实例给出 symbolic repeat、map 本体和成员区间的 origin，经 `WorkCosts::timing`、`CostRequirements` 到 `unseen_work`，保留旧固定区间 20/17 ns。初始化 worker 加入链接后回读，授权负测使用有读取授权的同一发布目标。第二个 worker 在首个完成 staging 后失败时，核对 `current.json`、release 集合、资产字节与 inode。`src/engine/core/templates/instance.cpp:300`，`src/engine/core/performance/work_costs.cpp:246`，`src/python/prologue/host/libraries/templates.py:41`、`:129`，`src/engine/tests/stage2.py:987`、`:1243`、`:1301` |
| `U2-SI-04` | 拒绝解析后路径中含 `.git` 组件的补丁目标。保留正常构建副本、软硬链接校验、六文件哈希和幂等性。清理镜像暂存命名与 `container_grace` 对预建父目录的依赖，在干净环境验证。`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165`，`docker/images/sglang/Dockerfile:12`，`src/engine/tests/stage1.py:1547` |
| `U2-SI-05` | 在 v3 收据明确逐目标原文字节口径。**14,428 B SGLang 契约在两份 ELF 各嵌入一份，521 B 冻结成本目录仅嵌入定价目标 `prologue`。** `prologue_local_graphs` 执行图展开。现有归属符合裁决，验收补充逐目标字节证明。14,428 B 是 v2 基线，Step 3R-2 补登动作后的 SGLang 字节数及摘要应重新实测。`src/engine/CMakeLists.txt:6`、`:94`，`src/engine/tools/local_graphs.cpp:51`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:44`、`:64` |
| `J-LA-01` | Stage 1 `SI-R4-01/02` 的同构 sibling 排序与提前 reap 后排空继续结转 Stage 6。SGLang gitlink 保持固定，521 B 成本目录按原裁决冻结至 Stage 5，常驻握手归 Stage 3。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:10`，`build-receipt.md:100` |

## 六、Step 3R-2 收口波次与 Step 4R-2 三轮复审封板标准

| 批次 | 范围 | 批次验收 |
|---|---|---|
| **A · C++ 核心引擎** | `U2-MF-01/05/06/07/08`，`U2-SI-01` | 先固化根映射及空声明不变量，再收口等价、授权、成员连边与接口摘要。覆盖源码反例和原有 `K=0/1/2/4`、逐跳证书、具名异构和父层环检测正例。 |
| **B · 跨语言发布与闭表** | `U2-MF-02/03/04`，`U2-SI-03` | 逐一检查真实 v2 发布、摘要、查询、实例化、局部展开及 serving 的读端，兼容旧格式。验证双端契约负例、实际 PP 等待动作、真实成本缺口、初始化回读与双 worker 发布回滚。 |
| **C · 原生 ABI 与回调边界** | `U2-MF-09`，`U2-SI-02/04` | 证明迟加载和身份替换后的验证在回调前执行，初始化失败可被业务入口读取。补成员终止、PP 分量及补丁路径检查，保留原生 PP 与 allocator 正例。 |
| **D · 构建、制品及收据** | 全量离线重编与验证，`U2-SI-05`，`build-receipt.md` v3 | 零警告生成双 `0555` 静态 AArch64 ELF。复做净室及链接隔离、UID 65534 保全与恢复、五套 CTest、完整 self-check、打包/镜像资源字节归属及 openEuler 裸机烟测。 |

**Step 4R-2 三轮快速复审**

1. **正确性复审。** 四方独立按九个阻塞簇核对 Batch A–C 的源码及实际入口。每个反例给出结构化拒绝或正确结果，并附原有正例通过记录。着重复核第四节五条约束。
2. **制品与门槛复审。** 对同一对 Release ELF 独立验权限、SHA-256、静态链接、版本、契约字节及真实安装路径。五套 CTest 唯一注册并全部通过，记录本轮要求的 CTest 墙钟 `<2.0 s`。按首轮正式口径另记已构建 C++ 测试累计 `<2.0 s`、完整 self-check 外部单调墙钟 `<5.0 s`。v3 收据保留零警告构建、公开头和 TU 审计、独立消费者链接、故障保全、双镜像与裸机烟测证据。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:40`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:33`、`:35`。
3. **处置与封板复审。** 将九个阻塞簇逐项对齐最终提交、回归与同版制品。五项 SI 记录落地证据及最终处置，`J-LA-01` 继续结转。四方确认 **`Must Fix = 0`**、全部构建与确定性门通过、**`0` NPU 卡秒** 后，由主笔汇总提交协调者终裁。`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r1.md:47`。

本轮汇总过程严格只读，未修改仓库源码，未重跑离线容器或写盘发布事务；各项执行证据按表保留原实测归属，设备耗用为 **0 NPU 卡秒**。
