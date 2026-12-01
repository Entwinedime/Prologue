# Stage 2 Step 4 · Round 2 四方交叉质询报告

**审查人 `reviewer-sol` · 最终评级 D · 退回 Step 3R，暂缓封板**

| Must Fix | Should Improve | Nice to Have | Leave Alone |
| ---: | ---: | ---: | ---: |
| 13 | 4 | 1 | 1 |

四份 Round 1 报告的 **39 条正式发现**及 Neon `MF-06a/b/c` 三个子编号均已映射。封板阻塞集中于四条现役链路：模板发布与读取对同一地址的解释不一致，静态资格与真实选择不一致，空成员及状态委托在不同入口语义不一致，原生采集、控制与 serving 的初始化条件不一致。

审查基线为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang 为 `4e155ecc31af486c2878af4943a41c8378f69525`，子模块工作树干净。本文的 `spec.md` 指 `docs/multi-agent-worflow-20261130/stages/stage-02/spec.md`，`global-blueprint.md` 指 `docs/multi-agent-worflow-20261130/global-blueprint.md` v2.1。

## 一、证据与范围裁决

- **本轮直接核验。** 双 ELF 的构建 ID 与 SHA-256、冻结成本目录和样本摘要均与 Round 1 一致。五套 CTest 各注册一次，Ruff 通过，`src` 和 `example` 的 Python 缓存扫描为空。独立遍历现有 `prebuilt_prepare` 图得到 `K=0` 的入口出口共锚 `0/0`，`K=1` 的入口到出口正长路径 `0→2→3→1`，而发布接口的 `causality` 为空。普通只读 Python 核验还确认了旧投影分歧、分页守卫伪解、分配条件跨段残留、补丁构建根限制、缺失 ABI owner 的异常，以及逐成员行访问次数。`build/clean-stage2/prebuilt-diagnose-7mq8i5d6/prebuilt_prepare-library.json:1`，`src/engine/core/templates/identity.cpp:142`。
- **交叉实测。** Neon 的离线容器记录三个 C++ 测试累计 **0.0085 s**、self-check **2.422 s**，两次全量 CTest 约 **2.00 s** 和 **1.86 s**。Carbon 记录 **0.011 s** 和 **2.49 s**，并用实际应用 hook 后的调用确认 ABI 缺口。Astra 的独立反例进一步区分了地址重验、公开调用绑定、映射输入和原生 PP 切点。`<2.0 s` 约束适用于 C++ 子套件，`<5.0 s` 适用于完整 self-check。Neon 第一次全量 CTest 的外部墙钟 2.010 s 未构成预算失败。`review-r1-neon.md:19`，`review-r1-carbon.md:11`、`:93`，`review-r1-astra.md:176`，`spec.md:72`。
- **Stage 2 与延后范围。** Stage 2 要求所有活跃模板生产者输出同一公开 v2，并让 v2 的地址与实际语义一致。经校验的私有 serving 投影可支撑当前 `serve`、`serve-batch` 和局部展开。`templates` 如因调用兼容需要保留名称，可以成为同输出的薄别名。三条嫁接旧命令保持裁撤。现役 Broker 映射继续使用，Worker 握手和常驻协议在 Stage 3 接入。Stage 2 的成本任务是冻结 `cost_families.json`、精确保持旧坐标并处理新工作的正常缺口，物理目录和 `work-identities` 换代在 Stage 5。声明式建库及局部验证工具退场在 Stage 6。`spec.md:20`、`:25`、`:50`，`global-blueprint.md:958`、`:965`、`:967`、`:970`、`:972`。

## 二、根因与四方编号映射

`Confirm` 表示支持原主张。`Merge / Re-tier` 表示合并、收窄结论或调整定档。`Rebut` 表示源码或契约否定了特定推论。计数按根因行计算。

| 根因 | Neon | Carbon | Sol | Astra | 最终定档及立场 |
| --- | --- | --- | --- | --- | --- |
| R01 内容地址、投影与发布格式 | `SI-01` | `C-05` | `MF-SOL-01` | `ASTRA-02`、`04` | **MF**。Confirm 同址异行为及双读端分歧。Merge / Re-tier 链接降级，同批修生产链，保留经验证的私有投影。 |
| R02 候选绑定与重叠证明 | `MF-06c` | `C-02`、`C-06` | `MF-SOL-02` | `ASTRA-03` | **MF**。Confirm 假不交和来源遮蔽。Merge / Re-tier `C-06`，诚实未证实可接受。 |
| R03 逐跳委托和池绑定 | `MF-06b` | `C-01` | `MF-SOL-05` | `ASTRA-05` | **MF**。Confirm 委托范围可扩大、跨库缺证和合法映射被拒。 |
| R04 映射输入与空序列 | `MF-05` | — | — | `ASTRA-06`、`07` | **MF**。Confirm 两端取值分歧及空映射效果泄漏。 |
| R05 可见边界契约不完整 | `MF-06a` | — | — | `ASTRA-01` | **MF**。Confirm 内部状态模式遗漏及空、非空接口混用，分别核验。 |
| R06 符号工作与旧成本边界 | — | — | `MF-SOL-03` | — | **MF**。Confirm 现役查询 schema 硬失败，旧资产正例成立。 |
| R07 增量发布链接和回读 | `SI-04` | — | `MF-SOL-04` | — | **MF**。Confirm 事务缺链接。Merge 越权测试缺口。Rebut 全量 CTest 需要 `<2.0 s`。 |
| R08 运行期 ABI 初始化 | `MF-04` | `C-03` | `MF-SOL-06` | `ASTRA-09` | **MF**。Confirm 激活路径绕过，Merge / Re-tier 异常类型缺口。 |
| R09 离线补丁构建根 | `MF-01` | `C-04` | — | `ASTRA-10` | **MF**。Confirm 合法构建根被拒，Astra 由 SI 并入。 |
| R10 分配条件的观察与控制对称性 | `MF-02` | — | — | — | **MF**。Confirm，影响限定在发出额外条件键的分配路径。 |
| R11 PP 异步深度传递 | `MF-03` | — | — | — | **MF**。Confirm 现役控制配置丢字段。 |
| R12 分页守卫的整除约束 | `MF-07` | — | — | — | **MF**。Confirm 守卫接受伪解，原生生产器坐标正确。 |
| R13 共享声明的闭表和动作词表 | `SI-03` 动作部分 | — | `MF-SOL-07` | `ASTRA-08` | **MF**。Confirm 解析不对称。Merge 动作登记差异，严格区分结构动作与 Worker op。 |
| R14 成员分支折叠与边兼容性 | `SI-02` | — | — | — | **SI**。Confirm 比较边界，实际失败域待异构回归验证。 |
| R15 安装资源归属 | `SI-03` 路径部分 | — | `SI-SOL-01` | — | **SI**。Confirm 特殊 target 目录问题。Rebut 规定的 control 安装路径本身构成缺陷。 |
| R16 成员观测重复扫描 | — | — | — | `ASTRA-11` | **SI**。Confirm `K²` 次行访问。 |
| R17 PP launch 正例覆盖 | — | — | `SI-SOL-02` | — | **SI**。Confirm 当前夹具覆盖边界，与 R11 共用回归。 |
| R18 可选字段的诊断定位 | — | `C-07` | — | — | **NH**。Confirm 定位不足，保持既有字段可省略语义。 |
| R19 Stage 1 留存 | — | — | `LA-SOL-01` | — | **LA**。Confirm `SI-R4-01`、`SI-R4-02` 沿用原登记。 |

Neon 父编号 `MF-06` 完整落在 **R05、R03、R02**。Carbon 未编号的七项 `Sound` 声明也已核对。净室图、静态制品、普通子图共锚与四向可达、空归约、冻结旧价、已安装声明字节、原生 PP 切点和删旧卫生结果成立。把它们推广到映射子图、分页守卫、符号缺口、跨库事务或运行期初始化，分别受 R05、R12、R06、R07、R08 和 R11 的证据限制。`review-r1-carbon.md:160`。

## 三、代码级质询与 Step 3R 修复清单

### Must Fix

**R01 · 让地址约束解析后实际执行的内容。** `identity.cpp` 对每层 frame 删除 `guard`，子绑定只记录 `frame_id` 等绑定字段。实例器随后执行子守卫。Sol 与 Astra 从不同输入边界确认同址异行为。本轮另用现有 v2 夹具确认 Python 会返回只改了 `site` 的旧正文。C++ 对 v2 重建对象再校验，而 `link-templates` 输出的是不带对象、overlap 和收据的旧正文。另一个边界差异是常规模型 CLI 先校验 `sglang_contract_digest`，`prologue_local_graphs expand` 直接调用净室 reader，reader 以输入摘要重建文件。  
**修复与回归。** 将子守卫纳入寻址绑定。让 Python 和 C++ 从同一已验证表示导出内部视图。在共同适配入口核对契约摘要，避免净室库反向依赖。切换常规采集、scheduler recipe 和链接的输出为 v2。测试同一输入经编译、导入、双库链接、Python 写 shard、局部展开和实例化，保留地址和有效收据。单改旧正文、子守卫或契约摘要时，两端一致拒绝或得到新地址。`spec.md:23`，`global-blueprint.md:695`、`:958`，`src/engine/core/templates/identity.cpp:55`、`:63`，`src/engine/core/templates/instance.cpp:173`，`src/engine/core/templates/library.cpp:416`，`src/engine/tools/commands.cpp:179`、`:204`、`:290`，`src/engine/tools/local_graphs.cpp:110`，`src/python/prologue/host/libraries/release.py:49`、`:64`、`:98`，`src/python/prologue/host/acquisition/production.py:221`，`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:415`。

**R02 · 在公开调用空间内判定重叠。** `bind` 用候选各自的常量补齐省略键。静态证明先要求完整参数集合相同，又把两边的固定值压入一个区间，所以“一个有额外固定字段”和“同名可省略字段固定值不同”都会假判不交。运行时观测命中又会跳过导入候选。Carbon `C-06` 的复杂候选较少获得静态判别属实，`unproven_template` 是合法结果。将其全部改成静态强判有引入新误判的风险，当前 `same_realization` 还只接收一份参数映射。  
**修复与回归。** 用必需键、允许键及候选各自的绑定规则求共同调用见证。见证分别绑定后比较实例语义，对无法证明的形状记录未证实。运行时合并所有实际合格候选，等价时按摘要选代表并保留来源。测试两个固定参数反例、观测与导入互换、等价双来源、整数空交和预算耗尽。每例同时断言发布资格与真实查询。`spec.md:33`，`global-blueprint.md:703`、`:705`，`src/engine/core/templates/bindings.cpp:221`，`src/engine/core/templates/selection.cpp:204`、`:485`、`:575`、`:585`。

**R03 · 逐跳委托单调收窄，并对可信的实际池重验。** Carbon 的四个向量分别命中空证书下有证和无证子帧、无证祖先未注入权限上限，以及检查实际 `need` 却输出更宽 `slot.permissions`。源码还显示 `effective` 先复制继承表，证书省略的条目不会主动收窄已有授权。Astra 与 Neon 确认 serving 的跨库路径调用 `add` 时省略来源资源，因而跳过本跳证书生成。Sol 的池反例应限定为**经认证的帧进入 serving 形状调用**，该时点模板角色 `local` 合法映射到参与者 ID，当前同名判据仍会拒绝。  
**修复与回归。** 将祖先声明纳入上限，对同一委托作用域内缺失的授权按空集处理，区分显式本地拥有与委托访问。每次跨库导入传来源、目标绑定及授权上下文，针对解析后的实际池检查身份和代际。用两个源库跑 serving 导入，回读本跳证书。覆盖读叶通过、空委托、未认证祖先、声明权限扩大、错误池、旧代际、资源 alias 和通信绑定错误。`spec.md:36`，`global-blueprint.md:703`，`src/engine/core/templates/bindings.cpp:128`、`:143`、`:168`、`:194`，`src/engine/core/templates/instance.cpp:259`，`src/engine/core/templates/local.cpp:106`、`:180`，`src/engine/adapters/sglang/templates.cpp:433`，`src/engine/adapters/sglang/actions.cpp:143`。

**R04 · 查询、展开与副作用抑制使用同一映射输入。** `MapMembers::expand` 读 IR 指定的数组，`empty_effects` 却读外层 `members`。Neon 看到 `prebuilt_commit` 空分段产生不可比较的串行边界，Astra 通过溢出哨点证明零成员时仍执行了工作表达式。查询又只在键存在时尝试展开，缺键可能落到 `covered`，实例化才报缺字段。  
**修复与回归。** 共用映射输入的存在性、类型与基数解析。保留显式空数组的合法归约和零隐式效果。对缺字段与错类型返回一致的具型诊断。用 `members != []` 且 `prebuilt_members == []` 运行实际 commit/result，再用同一发布库验证缺键、空数组、错类型三组 `query-template` 和 `instantiate`。`spec.md:21`、`:40`，`src/engine/core/templates/member_map.cpp:103`，`src/engine/core/templates/instance.cpp:105`、`:204`、`:293`，`src/engine/core/templates/selection.cpp:372`、`:532`，`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:250`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:370`。

**R05 · 从真实可见语义生成接口。** 普通子图已有共锚去重和缺边界拒绝。映射子槽在闭包构造中被跳过，实例器却重新发出成员边。Astra 的真实制品对照经本轮独立遍历复核。Neon 的另一反例是内部读写只有在端点恰好等于端口事件时才写入 `boundary_effects`。这个谓词漏掉可经调用边界观察的内部状态效果，结论适用于闭合接口相关的槽位与权限。  
**修复与回归。** 空、非空具有不同可见语义时，以可证资格选择各自真实接口。按实际边界和状态槽位导出可观察的读写效果。用独立遍历比较 `K=0/1` 的具名别名、可达对与实例图，空图无合成顺序边。再测试内部读与写摘要分离，以及加入父边后真环拒绝。`spec.md:28`、`:41`，`global-blueprint.md:701`，`src/engine/core/templates/interface.cpp:37`、`:69`，`src/engine/core/templates/identity.cpp:157`，`src/engine/core/templates/production.cpp:309`，`src/engine/core/templates/instance.cpp:315`。

**R06 · 旧成本身份和新符号缺口在消费边界闭合。** Neon、Carbon、Astra 对旧冻结样本的成功结论成立。新符号工作在 `timing` 内确实先产生缺口。问题发生在下一跳，Python 把当前 definition 直接送给只收旧字段的 `cost-points`。Sol 的两个拒绝点分别定位到 `/definitions/empty_members_no_effects` 和 `/definitions/work/repeat`。  
**修复与回归。** 显式传递从来源绑定验证的旧五元坐标，无法对应的符号工作走正常具型缺口路径。保留旧样本的 `20 ns` 和 `17 ns` 双 interval 断言，再从真实实例化缺口经过 `CostRequirements` 和现役补采/查询，验证既无 schema 崩溃也无假命中。`spec.md:25`，`global-blueprint.md:968`、`:970`，`src/engine/core/templates/instance.cpp:299`，`src/engine/core/performance/work_costs.cpp:18`、`:246`、`:276`，`src/python/prologue/host/performance/requirements.py:81`、`:123`，`src/engine/tests/stage2.py:645`。

**R07 · 原子发布校验实际链接后的候选。** `TemplatePublication.assemble` 调 `import-templates`，`publish` 逐库回读后更新索引。事务中没有 `link-templates`。`stage2.py` 的成本失败用例确实检查了已导入的收据及旧 inode，应保留。另一个 `denied` 用例传入单库即非法的委托，`compile-templates` 可以在跨库导入前拒绝它。  
**修复与回归。** 在同一个候选 release 内完成导入、链接、回读、成本核验及指针替换。采用两个各自合法且只能经链接获得相容实现的库。让授权叶成功发布，让授读目标拒绝合法源库的写叶。结构成功后注入成本失败，断言旧指针、字节、inode 和 release 集合。另保留过期 `expected` 用例。复用夹具控制 `<5.0 s` 总门控。`spec.md:37`、`:70`、`:72`，`src/python/prologue/host/libraries/store.py:53`、`:72`，`src/python/prologue/host/libraries/increment.py:138`，`src/python/prologue/host/libraries/templates.py:71`、`:120`，`src/engine/core/templates/local.cpp:260`，`src/engine/tests/stage2.py:844`、`:878`。

**R08 · 在实际首个业务 hook 前完成 ABI 验证。** 上游插件调用 `HookRegistry.apply_hooks`，跳过 Prologue 包装器，还会捕获插件安装异常。显式包装器在导入目标前查 `sys.modules`，缺模块时省略 owner 和 alias 验证。单设备 attention 跳过 staged `apply`，后续使用 `HookTable.scoped`，该入口也没有闸门。本轮在源路径和 marker 通过的夹具中复现缺失 `SchedulerPPMixin` 抛 `AttributeError`。  
**修复与回归。** 将模式所需模块、owner、alias 与签名验证放到真实激活入口和首个业务回调之前，统一产生 `unsupported_abi`，保留业务回调自身异常。通过上游实际插件激活、单设备 scoped 路径和延迟导入路径测试完整 revision、marker、来源、alias、owner 和签名失败。`spec.md:59`，`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:40`、`:60`、`:80`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:35`、`:45`、`:72`，`src/python/prologue/integrations/frameworks/sglang/observation/model_samples.py:310`、`:339`，`third_party/sglang/python/sglang/srt/plugins/__init__.py:129`。

**R09 · 离线补丁接受按契约创建的构建副本。** Neon 和 Carbon 的路径反例经本轮直接调用再次先于任何文件读取失败。构建目录由调用方选择，蓝图也给出独立构建根。限制固定目录名会让同一组哈希正确的文件无法通过当前阶段制品门。  
**修复与回归。** 构建调用传入其创建的 staging 根，校验目标是真实构建副本，继续拒绝子模块、链接别名和不匹配的 revision/SHA。镜像在同一构建步骤清理临时复制内容。用任意命名构建根跑同一离线打补丁测试，另验证子模块、硬链接、错 revision 和错源哈希均拒绝。`spec.md:59`，`global-blueprint.md:952`、`:954`，`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:159`，`docker/images/sglang/Dockerfile:12`，`src/engine/tests/stage2.py:310`。

**R10 · 分配条件在观察端和控制端同义。** 两端共享 wrapper 写 `segment_facts["allocation"]`，只有原生观测回调额外写 `frame.condition["allocation_branch"]`。两类条件会合并进入采集记录和控制 action。恢复仅清空 `segment_facts`。直接调用 `choice(199)` 再清空段事实，额外键仍在，C++ 对该键没有归一化。  
**修复与回归。** 用唯一的段级 `AllocationABI` 分支事实表达 199/200 页边界，观察回调用于验证原生选择。用两组 CPU 样本贯穿观测编译和控制查询，比较条件及可选候选，再恢复一段验证旧分支未残留。`spec.md:61`，`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:74`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:143`，`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:69`、`:250`，`src/python/prologue/integrations/frameworks/sglang/observation/serving.py:353`，`src/python/prologue/integrations/frameworks/sglang/control/flow.py:163`，`src/engine/adapters/sglang/templates.cpp:346`。

**R11 · 将 PP 异步深度贯穿真实 serving 配置。** Python 生产该字段，C++ `NativeInstance` 未保存，`configure` 未序列化，控制 scheduler 因而使用默认 0。原生循环夹具直接将深度赋给 `server_args`，所以能验证槽位状态机，却不会暴露字段丢失。  
**修复与回归。** 在会话解析非负深度并校验 `P+D` 可表示，经 `NativeInstance` 和真实控制消息传递。测试 `serve` 配置经过现有控制边界，在 `P=2,D=1` 的标准 PP、PD prefill、PD decode 中得到三槽，并保留 `D=0`、空槽、退休和清理对照。该字段传递不依赖 Stage 3 协议。`spec.md:60`，`src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:105`，`src/engine/core/serving/sglang_session.cpp:80`，`src/engine/core/serving/controller/native.hpp:39`，`src/engine/core/serving/controller/native.cpp:49`，`src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:160`。

**R12 · 分页 Guard 含精确商余约束。** Carbon 与 Astra 的正向试验验证了生产器算对坐标。Neon 质疑的是公开守卫能否拒绝坏坐标。本轮调用真实 `CacheInputs`，证实 `P=16,tokens=20` 产生 `16,4`，但守卫也接受 `15,5`。prefix insertion 的同类和式有相同约束缺口。  
**修复与回归。** 在受检参数生产边缘计算页数和余数，按固定页宽表达 `P × pages + tail = tokens`、`0 ≤ tail < P`，保留保护前缀、零页分支和范围校验。把真实 cache/prefix 模板送入引擎，覆盖合法商余、非整除、负数及 `int64` 边界。`spec.md:32`，`global-blueprint.md:737`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:27`、`:41`、`:275`。

**R13 · 共享声明的两端接受域一致。** 两个制品的真源表正确。本轮 Python 实测拒绝 `control/tensor`、接受 `undefined/null`、对数组 `use` 抛裸 `TypeError`，还接受删掉 13 条的 collective 表。C++ 源码分别校验 `use`、`payload` 枚举，也只逐行校验 collective。Neon 点出的 `transfer_send`、`transfer_receive`、`cache_match`、`cache_insert` 确有活跃生产路径，且不在当前 `action_kinds`。应对齐有能力证据的结构动作词表，Worker op 和 Broker 映射仍各有其语义。  
**修复与回归。** 对齐合法端口二元组、操作与分组完备性、引用及字段类型。对已确认的结构动作补齐登记或明确规范化映射。C++ 和 Python 对同一组变异字节检查删行、错组、错配、空值与错类型。真实动作路径继续验证 `reservation.ready` 在 begin、`transfer.complete` 在 end，四管理码仍归引擎。`spec.md:47`、`:50`，`global-blueprint.md:721`、`:725`、`:727`，`src/engine/adapters/sglang/contract.cpp:58`、`:86`，`src/python/prologue/common/sglang_contract.py:104`、`:128`，`src/engine/adapters/sglang/templates.cpp:262`、`:282`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:298`。

### Should Improve、Nice to Have、Leave Alone

| 根因 | Step 3R 处理与判据 |
| --- | --- |
| **R14 · SI** | `lower_member_calls` 同标签复用只比对部分绑定，跨变体恢复 `Order` 边则要求整套端口相同。先加同标签子绑定不等和异构分支逆序的真实图对照。只复用经规范化后语义一致的绑定，对边按实际引用的具名、具型端点验证。直接放宽到任意控制端口相容可能误接边。`spec.md:40`，`src/engine/core/templates/production.cpp:258`，`src/engine/core/templates/instance.cpp:306`。 |
| **R15 · SI** | 保留 `spec.md:51` 指定的 control 安装布局。修正 `--target` 的 distribution 归属解析，避免 basename 决定资源归属。用已有 `RECORD` 形状测试普通目录和名为 `site-packages` 的 target，并在仓库外放置一份陈旧同名资源作为对照。`src/python/prologue/common/sglang_contract.py:23`、`:34`，`docker/images/control/Dockerfile:10`。 |
| **R16 · SI** | 本轮计数探针确认 `K=1/2/4/64` 分别访问 `1/4/16/4096` 行。在成员快照生命周期内复用按 ID 建的索引，建索引时保留重复拒绝，输出仍按原生回调顺序。回归断言行访问数量级及匹配顺序。`global-blueprint.md:735`，`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:108`。 |
| **R17 · SI** | 合入 R11 的测试工作。真实 `_pp_launch_batch` 同时经过正确槽与错槽，PD prefill 的同步适配器改变最终批次。Astra 的独立 117 槽与同步变更实验支持现有补丁切点，仓库夹具仍应覆盖这些分支。`spec.md:60`、`:71`，`src/engine/tests/stage2.py:86`、`:119`，`review-r1-astra.md:182`。 |
| **R18 · NH** | `communication`、`allocations`、`pool_generations`、`rebinding` 显式 `null` 会进入类型错误路径。规范正文使用省略表达可选字段。可在 R01 的 schema 校验中增加字段定位，测试省略成功和错误类型诊断。`src/engine/core/templates/library.cpp:334`、`:339`、`:351`。 |
| **R19 · LA** | 保持原有 Stage 1 登记，Stage 2 限定差异未发现这两处新增退化。`src/python/prologue/verification/core/graph_contents.py:153`，`src/python/prologue/host/runtime/native.py:112`。 |

## 四、Sol Round 1 自审

| 原编号 | Round 2 裁决 |
| --- | --- |
| `MF-SOL-01` | **保留 MF**。Astra 分别验证同址异行为和跨读端分歧，Neon、Carbon 确认链接降级。收窄修复范围至公开 v2 和派生视图一致性，私有 serving 投影可以继续使用。 |
| `MF-SOL-02` | **保留 MF**。Carbon 和 Astra 补全固定参数的两种假不交反例。来源遮蔽和绑定空间错误都需修复，复杂候选的诚实未证实保留。 |
| `MF-SOL-03` | **保留 MF**。三方旧价证据成立。维持问题边界在新缺口的下游运输和消费，保持冻结目录及准确旧键。 |
| `MF-SOL-04` | **保留 MF**。Neon 进一步限定越权测试失败阶段，Astra 和 Carbon 的 inode 证据支持现有回滚机制。补齐链接和跨库端到端验证即可沿用现有事务。 |
| `MF-SOL-05` | **并入 R03，保留 MF**。池同名误拒与跨库缺证可能同链出现。先补真实跨库认证入口，再用可信池映射测试合法与非法绑定。 |
| `MF-SOL-06` | **保留 MF**。Carbon 的实际 hook 调用补强了 Round 1 仅验证到注册的边界。Astra 证明 ABI owner 缺失还会造成无类型诊断。 |
| `MF-SOL-07` | **保留 MF**。Astra 的 `undefined/null` 和本轮删行试验分别确认类型配对与完备性问题。现有字节同源结果成立。 |
| `SI-SOL-01` | **保留 SI**。两端已安装资源的正例成立，特定 target basename 的归属错误仍需修，control 专用位置由定案明确指定。 |
| `SI-SOL-02` | **保留 SI**。三条真实 PP 主循环以及同步切点已有独立正例。仓库夹具的正确槽 launch 仍缺原生正例，与异步深度端到端测试合用。 |
| `LA-SOL-01` | **保留 LA**。无证据支持在本阶段扩大变更范围。 |

**复验顺序。** 先修 R01–R05，使内容地址、候选资格、授权和可见接口取得一致结果，再以同一 v2 制品跑 R06–R07 的真实消费与事务验证。R08–R13 的 ABI、补丁、配置、分配和共享声明可独立修复。最后在现有五套确定性测试中复用上述反例，重新测量 C++ 累计和完整 self-check，并复核双静态 ELF 及安装资源摘要。

本轮未重建容器或重跑写入型事务和完整墙钟门，相关结果沿用具名的 Round 1 证据。设备耗用为 **0 NPU 卡秒**。
