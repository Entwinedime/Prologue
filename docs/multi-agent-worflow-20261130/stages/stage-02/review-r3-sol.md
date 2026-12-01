# Stage 2 Step 4R-2 三轮独立封板复审 · reviewer-sol

## 一、三轮封板复审摘要与总体裁决

**评级 D，暂缓 Stage 2 封板。** 本轮确认 **5 项 Must Fix、0 项 Should Improve、0 项 Nice to Have、1 项 Leave Alone**。两个阻塞项已用真实 Python 入口独立复现：发布读端仍接受语义篡改的 overlap 结论，ABI 缓存在原生函数默认参数变化后仍放行业务回调。另三个阻塞项有完整的 C++ 源码调用链反例，分别涉及 packing 见证、串行成员链连续性和混合分支成环。v3 制品与收据一致，五条架构护栏中 **1 条 Closed，4 条 Partially Closed**。裁决依据为 `docs/review-contract.md:253`、`:264`，对照 `docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r2.md:18`、`:24`、`:27`。

## 二、Batch D 独立只读实证表

| 核验项 | 结果 | 证据归属 |
|---|---|---|
| 基线与变更清单 | `HEAD=f201084f3a7b192400c4d9ccda715006491735f3`。SGLang 工作树干净，HEAD 和 gitlink 均为 `4e155ecc31af486c2878af4943a41c8378f69525`。限定路径下 **103 项**变更与 v3 清单逐项匹配，`git diff --check` 通过。 | 本机直接核验。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:3`、`:96` |
| `prologue` | `0555`，**6,226,280 B**，SHA-256 `031c9e97a7b75ef8d71713054e50720cf872e6f08d3a24b4532a4b1b5975fde4`。 | 本机 `stat`、`sha256sum`。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:9` |
| `prologue_local_graphs` | `0555`，**4,873,304 B**，SHA-256 `a4c7cde997b60d5e896b93c9895799f83d1532b95a8057660454d0a250863cf4`。 | 本机 `stat`、`sha256sum`。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:10` |
| ELF 与构建来源 | 两者均为 ELF64 AArch64 `EXEC`，零 `PT_INTERP`、零 `DT_NEEDED`，无动态节和符号版本依赖。`--version-json` 均为 ABI 1、contract 2。按 CMake 顺序对 **116 个输入**重算，摘要 `80e680506a2557dd3e394c45829da882c5b5863f7e70054a9b53444750099134` 与两份 ELF 一致。三条退役命令均退出 1，报告 `unknown command`。 | 本机直接实测。`src/engine/CMakeLists.txt:103`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:14`、`:61` |
| 嵌入资源 | SGLang 契约 **14,585 B**，原文 SHA-256 `9cf2cd05396f2e3fc82e6d9f9807cae4a46a4d5b71526ce5c8a861dfbe1462da`，`shared` 摘要 `c9e468f0c6ad31338fc33e0c7809d2184e308da0f1474bd3185cad1ce4e22c7e`。生成头解码及两份 ELF 各含一份原文。成本目录 **521 B**，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`，在两目标的次数依次为 **1、0**。 | 本机字节计数与 Python 解析器。`src/engine/CMakeLists.txt:6`、`:94`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:12` |
| 净室与构建卫生 | `55/55` C++ TU 启用五项警告，`service_model.cpp` 使用 `-ffp-contract=off`。Ninja 记录显示 `contracts → graph → templates → sglang` 的依赖方向，两独立消费者均无 `prologue_core`，编译和链接规则无 OpenSSL。留存审计记录有 **25 个公开头、27 个净室 TU**，无 `nlohmann/`、`core/legacy/` 或警告。 | 本机检查生成物和 include trace。`src/engine/CMakeLists.txt:25`、`:35`、`:51`、`:87`、`:168`、`:170`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:35`、`:42` |
| CTest 注册与运行边界 | 本机枚举得到 5 套唯一注册：`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`、`stage2_template_closure`、`stage2_sglang_contract`。尝试直接运行三个 C++ 消费者时，裸机动态加载器缺少所需 `GLIBCXX_3.4.29/31/32`，测试代码尚未执行。 | 注册及加载错误为本机实测。`src/engine/CMakeLists.txt:158`、`:176` |
| Python 卫生 | Ruff 通过。独立扫描 232 个生产 Python 模块和 8 个示例，禁用 AST 项为零，静态 eager import 图无环。实际导入 `common`、`host`、`verification` 全部模块时，Torch、SGLang 和设备 SDK 导入尝试为零。`src`、`example` 中 `.pyc` 和 `__pycache__` 均为零。 | 本机直接实测。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:65` |
| 离线重编、墙钟与 UID 65534 | 收据记录 68 步、149.776 s、零警告。已构建 C++ 测试累计 **0.021 s**，五套 CTest **5/5、外部 1.851 s**，完整 self-check **2.512 s**，符合三条墙钟门。UID 65534 注入失败时保全原哈希和 inode，恢复重链后双制品为 `0555`。 | **依赖 v3 收据**。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:33`、`:40` |
| 打包、镜像与裸机烟测 | 收据记录 sdist 重建 wheel、三种 RECORD 安装布局、collector/control 资源同源，Stage 1/2 裸机烟测为 **1.446 s / 4.086 s**，`container_grace` 完成 TERM flush。 | **依赖 v3 收据**。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:55`、`:63` |

## 三、逐项关闭核验矩阵

### 五条架构护栏

| 护栏 | 状态 | 独立核验 |
|---|---|---|
| **1 · copy 几何与见证域** | **Partially Closed** | 编译为可线性表示的 copy-only 维度生成 `0 <= dim`，保留零尺寸。比较器求值 copy 字节、shape 及 packing 数值，并先验子守卫；负维和溢出可回落到 `unproven_template`。实际 packing 行范围仍未纳入见证合法性，见 `R3-MF-01`。`src/engine/core/templates/production.cpp:429`、`:493`，`src/engine/core/templates/selection.cpp:188`、`:227`、`:712`，`src/engine/core/templates/guard.cpp:216` |
| **2 · 根限定与方案 A** | **Partially Closed** | 帧验证以 `/map_members` 拒绝非根 map。查询和展开共享 `expand_members`，缺边的 `K=1→2` 原反例按源码会拒绝。存在边但端点错误时，同资源检查仍会放行，见 `R3-MF-03`。`src/engine/core/templates/validation.cpp:41`，`src/engine/core/templates/selection.cpp:418`、`:506`、`:554`，`src/engine/core/templates/instance.cpp:105` |
| **3 · 分支因果与父层环检测** | **Partially Closed** | 逐分支比较接口，保留单分支上的环检查。公开槽读写已递归投影，无对应端口时记为 `null` 锚点。多个实际成员的相邻边仍可组合出单分支检查未见的环，见 `R3-MF-04`。`src/engine/core/templates/interface.cpp:71`、`:126`、`:210`，`src/engine/core/templates/identity.cpp:156`、`:180` |
| **4 · 框架无关入口与 ABI 快照** | **Partially Closed** | `workers/plugin.py` 和 `workers/registry.py` 保持框架无关。独立运行 `abi_reloads`，两组依赖正反加载、迟加载、对象替换、同快照只重验一次、通用派发失败锁存均通过。同一函数对象的签名原地变化仍命中缓存，见 `R3-MF-05`。`src/python/prologue/workers/plugin.py:18`，`src/python/prologue/workers/registry.py:8`，`src/python/prologue/integrations/frameworks/sglang/observation/plugin.py:11`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:90`，`src/engine/tests/stage2.py:942` |
| **5 · PP 根动作与闭表预检** | **Closed** | 对照留存 v2 原文字节版本，动作 **43→45**，仅新增两条 PP wait，其余表项未变，集合分区仍为 **8/3/2/1**。Python 实测两条 wait 均接受，`cpu_send_wait` 与 `initialize_workers` 未进入结构闭表。list-valued `port_id`、空 `operation`、空 action ID 均得到准确字段指针的 `invalid_value`；合法 `null` 通过。C++ 对应字段预检和 `std::optional` 唯一键经源码核对。`src/shared/sglang_contract.json:171`，`src/python/prologue/common/sglang_contract.py:109`、`:123`、`:129`，`src/engine/adapters/sglang/contract.cpp:61`、`:81`、`:92` |

### 九项 Must Fix

| 原编号 | 状态 | 独立核验 |
|---|---|---|
| `U2-MF-01` | **Partially Closed** | 512/1024 B、16/32 行宽和非法 copy 见证已有 C++ 回归向量。候选进入统一最小地址比较，有序 `member_inputs` 用各来源自己的 fixed 绑定匹配。packing 见证仍缺实际可物化性检验，见 `R3-MF-01`。`src/engine/tests/stage2_templates.cpp:261`，`src/engine/core/templates/selection.cpp:355`、`:435`、`:640`，`src/engine/core/templates/bindings.cpp:288` |
| `U2-MF-02` | **Closed** | 只替换磁盘读函数，调用真实 `TemplateCatalog.select` 和 `LibraryRelease.summarize`。单 v2 shard、双 shard、拆分 v1、v1/v2 混合均返回 1 个去重定义，内容与地址不符的 manifest 被拒。公开 `library inspect` 的实际发布回归由 v3 收据证明。`src/python/prologue/host/libraries/release.py:344`、`:381`、`:482`，`src/python/prologue/host/cli/commands/library.py:58` |
| `U2-MF-03` | **Partially Closed** | Python 独立拒绝布尔定义或资源索引、布尔守卫、越界资源、缺 overlap 表、虚假 pair、`[null]`、悬空收据和旧库未登记 action。C++ v2 重建及 serving 旧分片 action 校验均已接入。真实 pair 的资格值仍能被篡改，见 `R3-MF-02`。`src/python/prologue/host/libraries/release.py:32`、`:87`、`:104`、`:254`，`src/engine/core/templates/library.cpp:466`，`src/engine/tools/serving.cpp:105` |
| `U2-MF-04` | **Closed** | 观察包装器、控制端等待和 `completion` 配对调用链一致。Python 入口实测通过，C++ 谓词经源码核对。`pp_wait_publication` 的双方向捕获、编译、发布、查询和实例化运行沿用收据。`src/python/prologue/integrations/frameworks/sglang/observation/tensor_transfers.py:121`，`src/python/prologue/integrations/frameworks/sglang/control/workers.py:39`，`src/engine/tests/stage2.py:696`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:81` |
| `U2-MF-05` | **Closed** | 委托后代在物化前检查实际 `state_input`，携带绝对 KV 坐标和代际，池落点以已验证 owner 为准。导入候选在提交前验证，实例化再次验证。已核对换池、换层、换字节区间、代际、权限和 `participant/rank0` 夹具；非委托重定位路径仍在。`src/engine/core/templates/bindings.cpp:127`、`:137`、`:150`、`:212`，`src/engine/core/templates/local.cpp:90`，`src/engine/core/templates/instance.cpp:424`，`src/engine/tests/stage2_templates.cpp:570` |
| `U2-MF-06` | **Partially Closed** | `work.members` 错型返回 `/work/members`。共享展开检查成员实参和递归子守卫；同 tag 折叠比较归一化后的完整 `row_call`。串行相邻端点仍可能只匹配资源而未证实连续性，见 `R3-MF-03`。`src/engine/core/graph/state.cpp:142`，`src/engine/core/templates/selection.cpp:513`、`:554`，`src/engine/core/templates/production.cpp:303`、`:322` |
| `U2-MF-07` | **Closed** | definition 冻结前检查空效果必须有 map 且无固定子帧，覆盖无观测入口。寻址使用 `.value()`，合法空例保留六种规约单位值及效果抑制。旧库和 v2 负例的 C++ 执行沿用收据。`src/engine/core/templates/validation.cpp:150`、`:155`，`src/engine/core/templates/identity.cpp:219`，`src/engine/core/templates/member_map.cpp:28`，`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:84` |
| `U2-MF-08` | **Partially Closed** | 异构单分支因果不一致可拒绝，父层单分支反边仍报 `cycle`。子帧 read/write 已进入父摘要，包括非端口事件。混合序列仍可形成接口未见的因果和环，见 `R3-MF-04`。`src/engine/core/templates/interface.cpp:126`、`:210`，`src/engine/core/templates/identity.cpp:156`、`:178`，`src/engine/tests/stage2_templates.cpp:217`、`:347` |
| `U2-MF-09` | **Partially Closed** | 插件激活、`scoped`、显式 `apply` 和原生入口已接到锁存路径。现有真实 Python 重载用例通过，包括模拟上游捕获通用入口失败后的检查。原地签名变化仍绕过快速校验，见 `R3-MF-05`。`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:63`、`:77`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:16`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:77`、`:105`，`src/engine/tests/stage2.py:1009` |

### 五项 Should Improve 与延期项

| 编号 | 状态 | 独立核验 |
|---|---|---|
| `U2-SI-01` | **Closed** | 同资源类的双匿名出口回退已拒绝，目标若多重匹配也拒绝。唯一匿名出口和具名异构出口的正例仍在。C++ 执行沿用收据。`src/engine/core/templates/interface.cpp:17`、`:29`，`src/engine/tests/stage2_templates.cpp:330` |
| `U2-SI-02` | **Closed** | 本机直接运行 `native_guards`，正常返回漏末成员被拒，空批和跨空段完整批通过，零 PP 宽度及负 depth 被拒。源码异常分支仍保留原异常和 `call.error`。`src/engine/tests/stage2.py:801`，`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:346`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:72` |
| `U2-SI-03` | **Closed** | 源码核对真实 `serve` 实例化的 symbolic repeat、map 本体和成员区间均进 `cost-gap.json`，再由 `CostRequirements` 和 `cost-points` 检查 `unseen_work`。留存旧夹具结果直接读得 **20/17 ns**。初始化包含保存和链接后回读；授权负例对同一已读授权库执行；双 worker 在首个 staging 完成后注入失败，断言指针、release 集合、资产字节和 inode。写盘执行沿用收据。`src/engine/tests/stage2.py:1324`、`:1379`、`:1760`、`:1773`，`src/python/prologue/host/libraries/templates.py:46`、`:147` |
| `U2-SI-04` | **Closed** | 纯内存路径探针确认 `.git` 后代在读写资产前被拒。本机从固定上游独立重算六对补丁前后哈希，全数相符。Dockerfile 同层清理暂存，`container_grace` 自建目录。容器内幂等和 TERM flush 沿用收据。`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:165`，`docker/images/sglang/Dockerfile:12`，`src/engine/tests/stage1.py:1448` |
| `U2-SI-05` | **Closed** | 已独立复算更新后的逐目标原文字节计数，SGLang 双目标各 1，冻结成本目录主目标 1、局部展开目标 0。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:7`、`:12` |
| `J-LA-01` | **Carried Forward** | Stage 1 sibling 排序与 reap-drain 两处实现相对基线无差异。SGLang gitlink 固定，冻结成本目录哈希一致。按原裁决结转 Stage 6。`src/python/prologue/verification/core/graph_contents.py:169`，`src/python/prologue/host/runtime/native.py:110`，`docs/multi-agent-worflow-20261130/stages/stage-02/rulings-r2.md:12` |

## 四、三轮新发现或残余事项与未独立复验边界

### Must Fix · 5

1. **`R3-MF-01` · packing 的数值解析仍被当作可物化见证。** `require_witness` 走 `resolved_body`，只求 `shape`、`member_count`、`row_extent`，未检查实际行范围、总长度或行数与目标 shape 是否相容。以现有 `geometry_overlap` 构造为基础，将输出首维改成 **33**，保留一行、区间从 0 开始、两候选行宽 **16/32**。证明器依然会用该数值差异报告 `ambiguous_template`，而两侧的有效单行都不可能填满 33。这个退化与原有首维 17 的反例不同。应在缺少可物化证据时保留 `unproven_template`，补“不可能填满”负例和具有实际有效行范围的原正例。**证据为源码推导**。`src/engine/core/templates/selection.cpp:188`、`:227`、`:712`，`src/engine/core/graph/state.cpp:98`，`src/engine/tests/stage2_templates.cpp:302`。

2. **`R3-MF-02` · Python 读端接受真实 pair 上的伪造 overlap 资格。** 本轮构造由两个恒真守卫 `1` 与 `["eq",1,1]` 引用同一叶实现的内存 v2 文档。保持已寻址对象、来源、pair 和投影摘要不变，将 `equivalent` 改成 `disjoint`，真实 `template_projection()` 接受。Python 校验了枚举、数量和本地引用，C++ 读器会重新推导资格并比较完整文档。`write_shard` 使用 Python 读端校验后保存 manifest，两个入口仍有接受域差异。应在接受发布资产的边界验证资格语义，并用同一个计算过合法地址的 pair 测试伪造资格。**Python 独立实测，C++ 结果按源码推导**。`src/python/prologue/host/libraries/release.py:254`、`:319`，`src/engine/core/templates/library.cpp:473`、`:478`，`src/engine/core/templates/selection.cpp:712`。

3. **`R3-MF-03` · 同资源的相邻边不足以证明串行链连续。** 取两个实际发射的成员，各有同一串行资源上的 `enter→finish` 工作，模板含一条 `enter₀→enter₁` 的 adjacent `Order`。结构验证只检查两端属于映射槽且序号合法。选择器只要求一条相容边的两端落在该资源，因此放行。实例器重放原边，图校验仍缺少 `finish₀→enter₁`，查询覆盖与真实展开的结果再次分裂。应校验前一成员的实际串行尾界与后一成员的实际首界，无法证明时沿用方案 A 拒接，补“边存在但端点错误”的负例。**证据为源码调用链与独立拓扑核算**。`src/engine/core/templates/validation.cpp:220`，`src/engine/core/templates/selection.cpp:529`、`:548`，`src/engine/core/templates/instance.cpp:316`，`src/engine/core/graph/graph.cpp:780`。

4. **`R3-MF-04` · 相等的单分支投影可在混合序列中漏报环。** 根含 `out→in`。定义仅 A 使用的非 `Order` 入边 `in→A.enter`、仅 B 使用的非 `Order` 出边 `B.finish→out`，以及实际相邻边 `A.finish→B.enter`。A、B 各自只有 `out→in` 的根可见保证，单分支投影相等且各自无环。实际 `[A,B]` 展开会同时发射三条边，形成 `out→in→A→B→out`。接口构造逐个选槽并跳过 adjacent 边，查询不会看到该环。应在支持的根成员组合上证明相邻拼接保全可见因果和无环性，或在证据不足处拒绝共享接口。保留单分支反边回归，再加混合序列反例。**证据为源码调用链与独立拓扑核算**。`src/engine/core/templates/interface.cpp:71`、`:126`、`:210`，`src/engine/core/templates/instance.cpp:316`、`:322`、`:136`，`src/engine/core/templates/selection.cpp:631`。

5. **`R3-MF-05` · ABI 快照命中掩盖同一函数的签名变化。** 在 CPU module 夹具中让 `common.alloc_for_extend(batch)` 首次通过真实 hook，保持模块、owner 和函数对象身份，仅把 `__defaults__` 改为 `(None,)`。原快照仍命中，随后 hook 和 `prefix_value` 各执行一次业务回调。仅清除缓存后，原样函数立即被完整检查以 `unsupported_abi` 拒绝。现有重载用例覆盖属性绑定到新对象，漏过原对象的验证属性变化。快路径应覆盖完整验证实际依赖的签名和来源状态，保持正常快照命中无额外哈希。新增同对象签名变化回归，断言两类业务回调均为零。**真实 Python 入口独立实测**。`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:77`、`:90`、`:105`，`src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:16`，`src/engine/tests/stage2.py:973`。

**Should Improve：0。Nice to Have：0。Leave Alone：1，`J-LA-01` 继续结转。**

本轮复审严格遵循只读要求，未修改仓库源码，NPU 用量为 0 卡秒。未重跑容器构建、写盘式 CTest、UID 65534 注入、镜像构建或发布事务；三个 C++ 新反例按源码判定，封板前须在同版制品上补实际入口回归。
