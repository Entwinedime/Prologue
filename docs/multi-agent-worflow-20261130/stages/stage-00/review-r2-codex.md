# Stage 0 Step 4R 二轮聚焦复审 · Codex

## 一、二轮聚焦复审结论与门控裁定

**暂缓 Stage 0 封板。蓝图评级 C。** 12 项联合 Must Fix 中，8 项 `CLOSED`，4 项 `PARTIAL`。阻塞项分别涉及粗化后定价、闭合叶接口因果、取消终态的诊断载荷，以及 `release_id` 的摘要预映像。这四处会让实现者在遵守各自章节的情况下得到不同结果，因此文件覆盖和数值样例通过仍不足以放行。[门控评级准则](/home/prologue/docs/review-contract.md:243)

| 处置级别 | 数量 |
|---|---:|
| Must Fix | **4** |
| Should Improve | 0 项新增或独立残留 |
| Nice to Have | 0 项新增或独立残留 |
| Leave Alone | 3 项已核验保留 |

本轮只读完成。评级适用于 Stage 0 蓝图和收据。目标 Release ELF 的裸机 smoke、阶段 CTest、wheel 与镜像联测仍属于 Stage 1–6 实施门。旧 ELF 仅做了静态审计。

## 二、独立确定性复核记录

- **Git 与文件表。** `HEAD` 为 `refactor/clean-architecture @ 4bd4bca1aad8aa0ddfb5b59e276e63b1d349eb06`。相对该提交的工作树差异、暂存区差异及已跟踪状态均为空。第二章逐行与基线树对账，七个受控子树 `94+13+1+224+9+9+7=357`，加根目录 8 项、其他索引 5 项，共 **370/370**。其中保留 289 项、合并重写 56 项、删除 25 项，遗漏、虚列、重复及冲突均为 0。[逐文件裁决](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:75)
- **跨章去留。** `WorkEvidence` 保留非回放职责。`modeling/Dockerfile` 保留为 Stage 1 离线工具链。scheduler probe 和 recipe 先拆历史及成对采集，Stage 6 完成初始化与 PD prebuilt 交接后删除。`model_samples.py` 先隔离顶层设备导入，再归 Worker 直驱模块。Python `LocalActionComparison` 和公开 `execute`、`instantiate` 保留。`work-identities` 三个消费者、`cost_families.json` 双端读者及最后一批 `nlohmann::json` 引用均锁定在 Stage 5 同批处理。[迁移闭包](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:496) · [阶段交接矩阵](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:942)
- **源码锚点。** 脚本全检 **271/271** 处引用，覆盖 131 个文件，核对路径、范围和基线字节。SGLang 子模块锚点按 gitlink `4e155ecc31af486c2878af4943a41c8378f69525` 核对。更新锚点进一步对照正文，包括 trace reader、两个验证预测消费者、三个 `work-identities` 调用及计时入口。`NH-01` 的三处位置分别落到 yyjson 与 DOM 转换、SDK 记录取模切片，以及 `-ffp-contract=off`。Crypto 链接在下一行 53。[JSON 读取](/home/prologue/src/engine/core/contracts/json_io.cpp:138) · [SDK 切片](/home/prologue/src/python/prologue/integrations/platforms/ascend/trace_store.py:227) · [CMake 选项](/home/prologue/src/engine/CMakeLists.txt:52)
- **收据覆盖。** 脚本复算 **674/674** 处引用的标题和精确行区间，覆盖 33 个章节位置。与合议报告逐项比对，Round 1 **36/36**，Round 2 **54/54**（19/17/18），§六检查单 **10/10** 均有映射。收据第 315、317、320 行的完成判断须随本轮发现修订。[合议编号矩阵](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-debate.md:95) · [收据核销](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/build-receipt.md:309)
- **数值与拓扑。** 复算 5 组规范字节及 SHA-256，重跑 **116,312** 个有限 binary64 的双端格式对拍。独立复算同释的 **3,087** 组时序、异步 `15/12 ns`、F04 的 `121/102 ns`、F05 外逃边及 i64 溢出。两域同 epoch 的中点分别为 `1/2 ns`，真实 `[0,100]` 拒绝伪报 `[40,60]`。16 个成员得到 `Q=P=16`，三角域接受 `(3,4)`、拒绝 `(10,10)` 和 `(8,7)`，i64 区分 `2^53` 与 `2^53+1`。发布 DAG 可拓扑排序，加入同包事后收据即成环。时序等式与 DAG 通过后，另以第五节反例检验了它们的定价与摘要接缝。[数值向量与日志](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/build-receipt.md:88)
- **裸机与旧 ELF。** 实查为 openEuler 22.03 LTS、aarch64、glibc 2.34、系统 GCC 10.3.1、Python 3.9.9。旧 ELF 的 `readelf` 仍显示 `GLIBC_2.38`、`GLIBCXX_3.4.32` 和 `libcrypto.so.3`。蓝图将同一目标 ELF 的符号审计及 `prologue project` 裸机 smoke 明确列入 Stage 1。[旧制品证据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/build-receipt.md:104) · [Stage 1 验收](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:938)

## 三、Ruling 1–3 与 `MF-01..MF-12` 逐项关闭核验表

v1 的有价气泡粗化、第三建模运行服务、全量 timing join、`signature.axes` 和发布内 `verification_ids` 均已清退。下表的 `PARTIAL` 来自 v2 的跨章契约接缝。

| 项目 | 状态 | 核验结果 |
|---|---|---|
| `MF-01` | `CLOSED` | Stage 1 同切换 `common/io.py` 和 trace reader。Stage 2 先安装 SGLang 共用字节供 Stage 3 握手。Stage 3 覆盖 CLI、探索、两条验证预测链及示例。Stage 5 原子换目录、三处 `work-identities` 和最终 JSON 链接，早期消费者经私有类型适配编译。[编译切换](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:623) · [交接](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:948) |
| `MF-02` | `CLOSED` | SDK `WorkEvidence` 的继承与消费持续。Stage 4 拆 pair，Stage 6 明确承接 `LocalWorkerBinding`、`initialize_workers` 和 PD prebuilt。无 Torch／SDK 的三包及采集注册导入列为实施门，Python `LocalActionComparison` 保留独立期望和联测。[采集交接](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:576) · [导入隔离](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:919) · [局部比较](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:928) |
| **Ruling 1 · `MF-03`** | `PARTIAL` | 封闭 Host、零价 dequeue `Order`、同有效释放证书、无证异步原子保留、禁止定价后改图及受检 i64 已写入。遗留问题是单一 `GraphWork` 如何向定价层保留证明所需的逐原语服务和。[粗化规则与证明](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:664) |
| `MF-04` | `PARTIAL` | 状态槽三元组、多动作归属、边界别名及读写权限、先分桶后验接口均落实，三组要求的向量齐全。`InterfaceId` 的二部闭包会漏掉基线父组合器使用的同向边界因果。[动作布局](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:656) · [接口与向量](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:696) |
| **Ruling 2 · `MF-05`** | `CLOSED` | 两个运行服务共享 Ubuntu 22.04 固定基座。Stage 1 同步切除 `ModelingProcess`、标志及第三 Compose 服务，保留无网络 `runc` 离线工具链。自包含 C++23 SHA-256、NIST 向量、静态优先或 glibc ≤2.34、`readelf` 与裸机 smoke 均有明确实施门。[本机切换](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:509) · [SHA 与 ABI](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:629) · [工具链](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:901) |
| `MF-06` | `PARTIAL` | 四管理操作、两共享文件、空 turn、reset/teardown、unit/error、资源及通信词表、DeferredSorted、零配额与租约清理均落地于契约。取消终态的封闭形状无法承载已承诺的 `poll_margins` 终止快照。[管理与 Worker](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:737) · [页池与轮询](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:789) |
| `MF-07` | `CLOSED` | `(clock_domain,epoch)` 隔离时间证据，整可行域的精确极值或可验双侧证书作外界。越窗、未认证和非法持续时间有拒绝规则。同线程 CPU 差、独立差分漂移资格及驱动尾部的证据范围明确。[时钟契约](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:819) |
| `MF-08` | `CLOSED` | `WorkKey.declared_axes` 唯一推导，系数与具名轴一一对应。通信键含组规模及互连。i64 先匹配及验域，再按禁止浮点收缩的顺序求值。批级 Attention、命名谓词、低维联合域及 `exact_points` 回退都有向量。[特征与物理键](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:845) · [有效域](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:866) |
| **Ruling 3 · `MF-09`** | `CLOSED` | 完整物理样本直接入库。确需跨记录归属时，核验独立 `ActionId + signature + operand_geometry` 见证，拒绝缺失和空成员 occurrence 偏移。逐类指定时钟，`batch_timing.py:75–81` 切换到专用 timing 启动器。[模式与样本资格](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:831) |
| `MF-10` | `CLOSED` | `StructuralGap` 与 `CostGap` 各有生产者及封闭形状，结构未命中时可直接表达采集需求。成员、页几何、mask 与拓扑按当前 operand 交接，`(4,4)` 与 `(1,7)` 保持可区分。Stage 5 才启用物理 `CostGap`。[缺口协议](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:805) · [采集消费端](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:911) |
| `MF-11` | `CLOSED` | Stage 4 在启动前验持久 seal，真值清单携带 `seal_id`，拒绝先采后封、错配和拟合读入。端点报告与结构证据支持的内部归因分开，专化证据不足时失格或标未证实。[封条与负例](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:929) · [Stage 4 启用顺序](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:960) |
| `MF-12` | `PARTIAL` | 四级清单、前置 raw source 收据、包外 seal 和验证收据、回边拒绝均已建立。通用 manifest 摘要强制 `kind`，同一域下的封闭发布预映像只允许七个字段。[摘要规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:638) · [四级清单与拓扑](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:884) |

## 四、`SI-01..SI-06`、`NH-01..NH-02`、`LA-01..LA-03` 吸纳与防回归核验

| 项目 | 复核结果 |
|---|---|
| `SI-01` | 数字 raw token、解码后重键、嵌入 NUL、下溢、越界整数、借用寿命均有明确处理及黄金向量。[严格 codec](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:619) |
| `SI-02` | `simulate` 与 `expand_action` 有独立封闭入参，管理语义归引擎。取消结果的载荷缺口计入 `MF-06`。[作业形状](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:741) |
| `SI-03` | 同纳秒预算、取消租约回收、最近一次 miss 和受检算术均已定义。父进程 deadline 严格晚于容器 TERM 宽限与刷盘余量。取消快照的传递缺陷计入 `MF-06`。[时间线](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:795) · [超时层级](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:899) |
| `SI-04` | 同卷 `.staging`、文件和父目录 `fsync`、原子发布及活跃作业 GC 根已规定。[CAS](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:895) |
| `SI-05` | 三套分母独立，`20 µs` 与 `10 ms` 的实际控制器运行分别报告分支见证、峰值批并发及 KV 占用。[覆盖压力](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:930) |
| `SI-06` | `map_members` 的 `K=0` 与归约、可判定 `Guard`、三条 PP/PD loop 的空槽及异步深度、`pages.free` 的实证规则均已覆盖。staging 保持局部夹具资格，成本提取收口，公开离线命令保留。[IR 与 ABI](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:723) · [公开入口](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:578) · [staging 边界](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:921) |
| `NH-01`、`NH-02` | 三处源码锚点语义核对通过。共享词表、Worker 许可和采集覆盖采用统一通信拼写，包括 `reduce`。[共享拼写](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:721) · [采集词表](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:829) |
| `LA-01..LA-03` | C++ 与原生控制继续分进程。域外拒绝和精确点回退保留。370 行裁决、可读十进制摘要、先封后采与 `ProfileWindow.replay` 独立分窗目录均保留。[进程边界](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:11) · [域拒绝](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:868) · [分窗目录](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:934) |

## 五、残余或新发现问题清单

1. **Must Fix · `MF-03` · 保住粗化后的逐原语服务和。** 两个 kernel 在 `t=0` 同释、同一签名、同一完整 `WorkPoint`，闭合段无保护切点。取 §6.3 允许的零轴常量模型，每次服务 `10 ns`。原图完成于 `20 ns`。按当前单一工作和 `estimate(WorkPoint)` 契约，合并节点只得到一次 `10 ns`。第 672 行的时序等式要求输入为 `d₁+d₂`，目前没有从结构声明到价格求值的规则生成这个和。对完整 `WorkPoint` 相同的工作，可定义带受检计数的求值。其余候选须在有可验证的服务守恒规则时才闭合，否则保留原子节点。验收应从 WorkPoint 查价一直对到完成时间。[单原子工作](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:662) · [归并证明](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:670) · [合法模型](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:864)

2. **Must Fix · `MF-04` · 保留父模板需要的公开边界因果。** 叶 A 有 `i→a→b`，叶 B 有 `i→a` 和 `i→b`，其中 `a,b` 都是输出。其他字段相同时，两者在 v2 都只编码 `{i→a,i→b}`，得到相同 `InterfaceId`。父模板增加 `b→a` 后，A 成环，B 合法。基线组合器确实消费可见边界之间的可达关系，闭合叶校验也依赖接口相等。保留 `in→out` 要求，同时把父模板能绑定且影响合法性的公开边界关系纳入接口与摘要，并补上述组合反例。[v2 接口闭包](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:696) · [基线父组合器](/home/prologue/src/engine/core/templates/interface.cpp:32) · [基线接口校验](/home/prologue/src/engine/core/templates/validation.cpp:103)

3. **Must Fix · `MF-06` · 取消终态应能返回承诺的轮询计数。** 合法的 `simulate` 请求可使用 `poll_margins=true`、`outputs={}`、`storage_bytes=0`。若取消时恰有一个 retained 候选尚未解析，§5.4 要求清租约前快照得到 `terminal_pending_count=1`。§5.1 的 `cancelled.result` 只有 `{diagnostic,cleanup_confirmed,partial_outputs}`，该请求又没有文件输出。应为启用诊断的 `simulate` 明定取消与停滞终态的内联载荷，并用实际 UDS 黄金向量检查计数、唯一终态与租约清理。[终态形状](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:744) · [零配额](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:753) · [终止计数](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:803)

4. **Must Fix · `MF-12` · 为发布 ID 确定唯一有效的摘要输入。** 任取合法的双库发布，按 §7.1 构造的七字段对象缺少 `kind`，违反 §3.2 的 manifest 摘要规则。添加 `kind` 又违反 §7.1 的封闭对象，且会改变哈希。应保留裁决规定的七字段，为 `ReleaseBundle` 明定适用的域和例外，并发布一条可由 C++ 与 Python 对拍的 `release_id` 黄金向量。包外收据及回边拒绝规则已有明确落点。[通用摘要域](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:638) · [发布预映像](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:889) · [协调者裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/rulings-r1.md:83)
