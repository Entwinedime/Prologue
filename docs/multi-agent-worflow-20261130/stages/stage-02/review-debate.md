# Stage 2 Step 4 · 四方联合审查综合报告

## 一、四方联合审查结论与门控裁决摘要

**四方 4/4 评定 D。Must Fix 未归零，建议退回 Step 3R 修复后复审，暂缓封板。**

| Round 2 评审方 | Must Fix | Should Improve | Nice to Have | Leave Alone |
| --- | ---: | ---: | ---: | ---: |
| Neon | 10 簇，含 13 个修复点 | 4 | 1 | 1 |
| Carbon | 12 | 5 | 1 | 1 |
| Sol | 13 | 4 | 1 | 1 |
| Astra | 24 | 4 | 1 | 2 |
| **联合建议** | **13** | **5** | **1** | **1** |

计数差异主要来自聚类粒度。Neon 将四项原生集成修复归为一簇，Carbon 将逐跳委托与发布事务归为一簇，Astra 将这些问题拆为可独立验收的修复点。联合表保留这些映射，并把复杂候选的静态覆盖增强单列为建议改进。两项具有明确少数派升档意见的事项暂列 SI，由协调者终裁。

**四方确认可保留现有架构和正向资产。** 双 `0555` AArch64 静态 ELF 的摘要一致，无解释器、动态依赖和符号版本依赖。CMake 单向净室链、25 个头和 27 个 TU 的独立审计，以及两个消费者不链接 `prologue_core` 的构建证据成立。三条旧嫁接 CLI 已由真实 ELF 拒绝。六个上游文件的补丁前后 SHA 已核对，标准 PP、PD prefill、PD decode 和分配器 199/200、早退、释放切点均有 CPU 实证。冻结的 `cost_families.json` 仍为 521 B，旧成本样本保持 `20 ns`、`17 ns`。Ruff、AST 禁用项扫描、五套唯一注册和零 Python 缓存均有证据。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:15`、`:37`、`:64`，`src/engine/CMakeLists.txt:167`，`src/python/prologue/host/cli/self_check.py:8`。

审查基线为 `f201084f3a7b192400c4d9ccda715006491735f3`，SGLang 为 `4e155ecc31af486c2878af4943a41c8378f69525`。本次汇总复核了提交、制品摘要、注册和源码锚点。以下将四份辩论书中的实测按原执行方和环境归属。文中 `spec.md`、`build-receipt.md` 和各 `debate-*.md` 均位于 `docs/multi-agent-worflow-20261130/stages/stage-02/`，`global-blueprint.md` 位于 `docs/multi-agent-worflow-20261130/`。

## 二、关键边界裁决

| 边界 | 联合裁决 |
| --- | --- |
| **公开 v2 与 serving 兼容** | 常规编译、补采、链接及发布统一输出 v2。私有 serving shard 可由已验证对象派生，或通过等价的完整一致性校验后使用。`templates` 如需保留名称，可作为同输出薄别名。`instantiate`、`serve`、`serve-batch` 和局部展开在当前阶段继续使用。常驻协议和局部验证工具分别按 Stage 3、Stage 6 计划换代。`spec.md:20`、`:23`，`global-blueprint.md:958`、`:965`、`:967`、`:972`。 |
| **测试墙钟** | `<2.0 s` 计已建成的三个 C++ 测试程序累计墙钟，`<5.0 s` 计完整 `prologue-cli self-check`。Neon、Carbon 离线容器复验分别为 `0.0085 / 2.422 s` 和 `0.011 / 2.49 s`。Neon 首次完整并行 CTest 外部墙钟 `2.010 s` 属另一测量项。`<1.5 s` 可作为优化目标。`spec.md:72`，`debate-carbon.md:22`，`debate-sol.md:16`，`build-receipt.md:42`。 |
| **control 安装与补丁构建根** | `/opt/prologue/control/share/prologue/sglang_contract.json` 是定案指定的卸包后安装位置。Stage 2 补丁测试从调用者选定的构建根建立副本。`stage1.py:1547` 属独立 `container_grace` 夹具，与补丁目标校验分开，路径清理可独立处理。`spec.md:51`、`:59`，`docker/images/control/Dockerfile:7`、`:10`，`src/engine/tests/stage1.py:1546`，`src/engine/tests/stage2.py:310`。 |
| **成本和 IPC** | Stage 2 冻结成本目录，验证旧五元坐标、不同 interval 和单次重复数乘法，并使新符号工作产生正常缺口。物理成本目录与 `work-identities` 换代归 Stage 5。Stage 2 提供共享声明，保留现役 Broker 映射和引擎四管理码。Worker 握手与常驻协议归 Stage 3。`spec.md:25`、`:50`，`global-blueprint.md:721`、`:967`、`:970`。 |
| **Stage 1 留存** | `SI-R4-01` 的同构兄弟作用域排序、`SI-R4-02` 的外部 reap 后排空截止时间均保持 Leave Alone，按原决定结转 Stage 6。`docs/multi-agent-worflow-20261130/stages/stage-01/verdict.md:39`、`:40`、`:41`。 |

## 三、联合根因总表与编号映射矩阵

四方列为 **Round 1 原编号 / Round 2 编号**，单列编号表示该方在 Round 2 交叉确认。矩阵覆盖 39 条 Round 1 正式发现、Neon 的三个子编号，以及 Neon、Carbon、Sol、Astra 分别 **16、19、19、31** 个 Round 2 编号。Neon 父项 `MF-06` 分别由其 `a/b/c` 映射至 `J-MF-05/03/02`。票数取 Round 2 最终立场，复合项的不同子项单列票数。

| 联合编号与根因 | Neon | Carbon | Sol | Astra | 定档票与依据 |
| --- | --- | --- | --- | --- | --- |
| **J-MF-01 内容寻址、双读端与 v2 发布** | `SI-01 / R-01` | `C-05 / U-MF-03` | `MF-SOL-01 / R01` | `ASTRA-02、04 / RC-03、04、05` | **4/4 MF**。`spec.md:23`，`global-blueprint.md:958`，`src/engine/core/templates/identity.cpp:55`，`src/python/prologue/host/libraries/release.py:64`，`src/engine/tools/commands.cpp:290`。 |
| **J-MF-02 公开调用绑定与重叠裁决** | `MF-06c / R-03` | `C-02 / U-MF-02` | `MF-SOL-02 / R02` | `ASTRA-03 / RC-06、07` | **4/4 MF**。`spec.md:33`，`src/engine/core/templates/bindings.cpp:221`，`src/engine/core/templates/selection.cpp:485`、`:575`。 |
| **J-MF-03 逐跳委托、跨库证书、实际池绑定** | `MF-06b / R-04` | `C-01 / U-MF-01` | `MF-SOL-05 / R03` | `ASTRA-05 / RC-09、10、11` | **4/4 MF**。`spec.md:36`，`src/engine/core/templates/bindings.cpp:128`、`:143`、`:168`，`src/engine/adapters/sglang/templates.cpp:433`。 |
| **J-MF-04 映射输入与空序列效果** | `MF-05 / R-05` | `U-MF-05` | `R04` | `ASTRA-06、07 / RC-12、13` | **4/4 MF**。`spec.md:21`、`:41`，`src/engine/core/templates/selection.cpp:372`，`src/engine/core/templates/instance.cpp:204`。 |
| **J-MF-05 可见因果和状态效果** | `MF-06a / R-02` | `U-MF-04` | `R05` | `ASTRA-01 / RC-01、02` | **4/4 MF**。`spec.md:28`、`:41`，`global-blueprint.md:701`，`src/engine/core/templates/interface.cpp:37`，`src/engine/core/templates/identity.cpp:157`。 |
| **J-MF-06 符号化工作的成本缺口** | `R-07` | `U-MF-06` | `MF-SOL-03 / R06` | `RC-14` | **4/4 MF**。`spec.md:25`，`src/engine/core/performance/work_costs.cpp:18`、`:246`，`src/python/prologue/host/performance/requirements.py:81`。 |
| **J-MF-07 增量发布链接与回读** | `SI-04 / R-08` | `U-MF-01` | `MF-SOL-04 / R07` | `RC-15` | **4/4 MF**。`spec.md:37`、`:70`，`src/python/prologue/host/libraries/templates.py:86`、`:120`，`src/engine/tests/stage2.py:844`、`:878`。 |
| **J-MF-08 ABI 激活和失败传递** | `MF-04 / R-10②` | `C-03 / U-MF-09` | `MF-SOL-06 / R08` | `ASTRA-09 / RC-19` | **4/4 MF**。`spec.md:59`，`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:40`、`:60`、`:80`，`third_party/sglang/python/sglang/srt/plugins/__init__.py:129`。 |
| **J-MF-09 合法离线构建副本被拒** | `MF-01 / R-10①` | `C-04 / U-MF-10` | `R09` | `ASTRA-10 / RC-20` | **4/4 MF**。`spec.md:59`，`global-blueprint.md:952`，`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:159`。 |
| **J-MF-10 分配条件的双端语义与生命周期** | `MF-02 / R-10③` | `U-MF-11` | `R10` | `RC-17` | **4/4 MF**。`spec.md:61`，`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:74`，`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:250`。 |
| **J-MF-11 PP 深度配置传递** | `MF-03 / R-10④` | `U-MF-12` | `R11` | `RC-18` | **4/4 MF**。`spec.md:60`，`src/engine/core/serving/sglang_session.cpp:80`，`src/engine/core/serving/controller/native.cpp:49`。 |
| **J-MF-12 分页守卫精确性** | `MF-07 / R-06` | `U-MF-07` | `R12` | `RC-16` | **4/4 MF**。`spec.md:32`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:41`、`:275`。 |
| **J-MF-13 共享声明闭表与结构动作登记** | `SI-03` 动作部分 / `R-09、SI-1` | `U-MF-08、U-SI-04` | `MF-SOL-07 / R13` | `ASTRA-08 / RC-21、22、23` | **闭表 4/4 MF**。动作登记 **1 MF、2 SI、1 并入本簇**。`spec.md:47`、`:50`，`src/engine/adapters/sglang/contract.cpp:58`、`:86`，`src/engine/adapters/sglang/templates.cpp:262`。 |
| **J-SI-01 成员原型折叠与跨变体连边** | `SI-02 / SI-2` | `U-SI-02` | `R14` | `RC-24、25` | 折叠 **1 MF、3 SI**，连边 **4/4 SI**。`spec.md:40`，`src/engine/core/templates/production.cpp:257`，`src/engine/core/templates/instance.cpp:306`。 |
| **J-SI-02 distribution 资源归属** | `SI-03` 路径部分 / `SI-1` | `U-SI-04` | `SI-SOL-01 / R15` | `RC-26` | **1 MF、3 SI**。`spec.md:51`，`src/python/prologue/common/sglang_contract.py:34`。 |
| **J-SI-03 成员观测重复扫描** | `SI-3` | `U-SI-03` | `R16` | `ASTRA-11 / RC-28` | **4/4 SI**。`global-blueprint.md:735`，`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:108`。 |
| **J-SI-04 PP 正例与测试余量** | `SI-04 / SI-4` | `U-SI-05` | `SI-SOL-02 / R17` | `RC-27` | 原生正槽覆盖 **4/4 SI**。`spec.md:60`、`:71`、`:72`，`src/engine/tests/stage2.py:86`、`:119`。 |
| **J-SI-05 复杂候选静态证明覆盖** | `R-03` 附项 | `C-06 / U-SI-01` | `R02` 附项 | `RC-08` | **3 SI，Sol 并入 J-MF-02 并保留诚实未证实**。`spec.md:33`，`src/engine/core/templates/selection.cpp:585`。 |
| **J-NH-01 可选字段诊断** | `NH-1` | `C-07 / U-NH-01` | `R18` | `RC-29` | **4/4 NH**。`spec.md:21`、`:23`，`src/engine/core/templates/library.cpp:334`。 |
| **J-LA-01 Stage 1 结转** | `LA-1` | `U-LA-01` | `LA-SOL-01 / R19` | `RC-30、31` | **4/4 LA**。保留 `SI-R4-01/02` 两条原登记。`src/python/prologue/verification/core/graph_contents.py:169`，`src/python/prologue/host/runtime/native.py:110`。 |

## 四、共识阻塞项与已证实反例

1. **J-MF-01 · 地址必须约束实际执行语义。** Sol、Astra 在 openEuler 静态 ELF 上只改子 `row_copy` 守卫，四张对象表及入口地址不变，实例化结果改变。另只改旧正文 `site` 或 `repeat_count`，Python 发布端接受，C++ 报 `invalid_reference /objects`。Neon 在裸机确认链接输出降级丢失 `import_receipts`，Carbon 沿生产链确认缺 manifest 和 overlap。普通 CLI 会校验本机契约摘要，`local_graphs expand` 直接进核心 reader，后者用输入摘要重建。**不变量**是子守卫入址，公开 producer、补采和 linker 统一输出 v2，所有现役读端从经验证的对象取得同一行为、资格及来源。`src/engine/core/templates/identity.cpp:55`、`:63`，`src/engine/core/templates/library.cpp:416`，`src/engine/tools/commands.cpp:176`、`:290`，`src/engine/tools/local_graphs.cpp:110`，`src/python/prologue/host/acquisition/production.py:221`，`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:415`。

2. **J-MF-02 · 静态与运行时须比较同一公开调用。** Neon、Carbon、Astra 的裸机反例覆盖两类假 `disjoint`：候选多一个可省略的固定键，以及同名键分别固定为 `16`、`32`。公开调用省略该键时，两边分别补全，实际查询报 `ambiguous_template`。Sol 单改候选的观测记录，争议候选即被跳过，说明来源也能改变冲突判定。影响限于无观测组，部分同 worker 导入会复制观测。**不变量**是按候选分别绑定，再对所有合格者比较。真实差异报歧义，等价稳定取代表并保留来源，证明预算不足时记录 `unproven_template`。`src/engine/core/templates/bindings.cpp:221`，`src/engine/core/templates/selection.cpp:28`、`:485`、`:575`，`src/engine/core/templates/local.cpp:73`、`:202`。

3. **J-MF-03 · 同一委托槽逐跳单调收窄。** Carbon 的 ELF 证据包含四个向量：`1A` 中跳省略槽、无证后代写入；`1B` 同一省略条件下有证后代自报写；`1C` 无证祖先只读声明未形成上限；`1D` 后代只读却输出读写声明。源码另显示，祖先已授的键可因本跳省略而原样继承。本跳自身声明了漏证槽时已有拒绝，须继续保留。Astra、Neon 的源码链确认 serving 跨库闭合叶调用省略来源资源，局部检查仍在，完整本跳证书未生成。Sol 的裸机对照则确认经认证帧的合法 `local → participant/rank0` 被误拒。**不变量**是声明、使用和再委托均受本跳与祖先授权交集约束，跨库显式签发，实际池的归属、几何、代际、资源别名和通信映射都须重验。`src/engine/core/templates/bindings.cpp:128`、`:143`、`:168`、`:194`，`src/engine/core/templates/local.cpp:106`、`:154`、`:180`，`src/engine/adapters/sglang/templates.cpp:433`，`src/engine/adapters/sglang/actions.cpp:143`。

4. **J-MF-04 · 缺键与合法空数组必须可区分。** Neon 在裸机用外层 `members` 非空而 `prebuilt_members=[]` 的 commit 分段复现串行边界失败。Astra 用受检乘法哨点证明了同形状空映射仍执行工作。另删除声明输入键，Astra 的静态 ELF 查询到达发布，`covered` 来自返回分支推导，实例化报缺字段。**不变量**是查询、展开、事件折叠、工作及状态抑制共用声明输入，缺键和坏类型返回字段级诊断，显式 `[]` 保持六项空归约及零内部副作用。`src/engine/core/templates/member_map.cpp:103`，`src/engine/core/templates/selection.cpp:372`、`:532`，`src/engine/core/templates/instance.cpp:105`、`:204`、`:293`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:370`。

5. **J-MF-05 · 接口须反映实际可达与外部状态效果。** Astra 的现有 `prebuilt_prepare` 制品、Sol 的独立 BFS 同时得到：空实例两端共锚，单成员实例有 `0→2→3→1`，发布接口既无共锚也无该可达对。接口构造跳过映射子槽，实例器恢复 `member_edges`。Neon 的裸机验证另确认，可见槽的内部读与写因端点未和端口事件重合而共享接口摘要。**不变量**是以可证资格分立语义不同的映射接口，空例无伪顺序边，并按具名端点及槽三元组投影可观察读写。私有状态差异可以保持同接口。`src/engine/core/templates/interface.cpp:37`、`:69`，`src/engine/core/templates/identity.cpp:157`，`src/engine/core/templates/production.cpp:309`，`src/engine/core/templates/instance.cpp:315`。

6. **J-MF-06 · 正常成本缺口必须贯穿现役消费边界。** Sol 的 openEuler ELF 分别拒绝 `/definitions/empty_members_no_effects` 和 `/definitions/work/repeat`。Astra 使用真实 `CostRequirements.gap` 证实两种字段原样保留。C++ 首先正确识别非旧版 origin，故障发生于新定义经 Python 进入旧 `cost-points` schema。**不变量**是有证旧工作保留来源五元坐标和单次乘法，符号工作走具型缺口或适配后的现役查询，无 schema 硬失败和假旧价。`src/engine/core/templates/instance.cpp:299`，`src/engine/core/performance/work_costs.cpp:18`、`:246`、`:276`，`src/python/prologue/host/performance/requirements.py:81`、`:122`。

7. **J-MF-07 · 发布事务须回读真正链接后的候选。** 四方源码核验确认同 worker 导入后直接查询和写索引，多 worker `link-templates` 缺席。Astra 与 Neon 指出当前 `denied` 样本在源库编译即可失败，捕获任意子进程错误无法证明跨库授权检查。已有成本失败用例确实校验候选的 import receipt 和旧 inode，应保留其判别力。**不变量**是同一候选内完成导入、链接、回读和成本核验后原子切换。两个各自合法的库须能测到真实导入拒绝步骤，成本失败和 stale base 均保护旧指针、字节、inode 和 release 集合。`src/python/prologue/host/libraries/store.py:53`、`:72`，`src/python/prologue/host/libraries/templates.py:86`、`:120`，`src/engine/core/templates/local.cpp:260`，`src/engine/tests/stage2.py:844`、`:878`。

8. **J-MF-08 · ABI 失配在实际首个业务 hook 前可传达。** Carbon 离线容器实测错误 revision 仍能激活并调用注册 hook。主插件走上游 registry，`load_plugins()` 捕获安装异常，registry 还捕获逐目标安装异常。单设备 attention 进入 `HookTable.scoped`，绕过显式 `apply`。显式 `apply` 又在目标导入前检查，缺模块时跳过 owner 和 alias。Astra、Sol 的 CPU Python 夹具复现缺 owner 抛出原生 `AttributeError`，Astra 另确认签名检查接受同名但 kind/default 不符的参数。**不变量**是所有活跃入口在首次实际回调前核验模式相关模块、完整 revision、补丁哈希及 marker、来源、owner、alias 和调用签名。失败以 `unsupported_abi` 到达调用方，上游仅记录日志不足以验收。`third_party/sglang/python/sglang/srt/plugins/__init__.py:129`，`third_party/sglang/python/sglang/srt/plugins/hook_registry.py:158`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:35`、`:45`、`:72`，`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:80`，`src/python/prologue/integrations/frameworks/sglang/observation/model_samples.py:310`、`:339`。

9. **J-MF-09 · 构建副本校验用构建边界和文件身份。** Neon、Carbon、Sol、Astra 的只读或离线 CPU 调用均确认，更换合法构建根即可在文件检查前失败。当前 CTest 接收调用方的构建目录，镜像的固定暂存路径掩盖该问题。**不变量**是任意命名的合法副本可离线处理，同时保持 gitlink、revision、六文件前后 SHA、子模块和软硬链接保护，镜像清理临时补丁材料。`src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:159`，`docker/images/sglang/Dockerfile:12`，`src/engine/tests/stage2.py:310`。

10. **J-MF-10 · 观测与控制使用同一段级分配事实。** Neon 源码发现，Astra 的 199/200 页 Python 对照和 Sol 的只读探针证实，原生观察回调额外写长生命周期 `allocation_branch`，控制端仅消费共享 `allocation` 段事实，恢复时额外键仍存在。在发出该键的路径上，两端字典可落入不同选择桶。**不变量**是同一原生决策产生同一选择条件，段恢复清除过期分支，保留 199/200 和成员早退行为。`src/python/prologue/integrations/frameworks/sglang/shared/selection.py:74`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:143`，`src/python/prologue/integrations/frameworks/sglang/shared/calls.py:69`、`:250`，`src/python/prologue/integrations/frameworks/sglang/control/resources.py:204`。

11. **J-MF-11 · PP 深度须从 task 贯通原生循环。** 四方源码确认 Python 导出非零深度，C++ `NativeInstance` 和 `configure` 遗漏字段，控制端回落为 0。`P=2,D=1` 的真实配置因此被传成两槽。原生 CPU 循环夹具直接设置 `server_args`，其三槽正例能够验证切点，但无法覆盖配置传递。**不变量**是实际 `serve` 配置经 `configure` 到达 `ServerArgs`，受检 `P+D`，旧任务保留零缺省。`src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:105`，`src/engine/core/serving/sglang_session.cpp:80`，`src/engine/core/serving/controller/native.hpp:39`，`src/engine/core/serving/controller/native.cpp:49`，`src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:160`。

12. **J-MF-12 · 分页守卫须拒绝假商余。** Neon 给出 `P=16,tokens=20,aligned=15,tail=5`。Sol 直接调用 `CacheInputs` 核对其被接受。Astra 在 Round 2 对 `cache.finished`、`cache.unfinished` 和 prefix insertion 三条路径均复验成功。正确生产坐标为 `(16,4)`，正向生产试验与守卫伪解可以同时成立。**不变量**是受检页数、固定正页宽及 `aligned=P×pages`、`tokens=aligned+tail`、`0≤tail<P`，并保留保护长度和整数范围校验。`spec.md:32`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:27`、`:41`、`:275`。

13. **J-MF-13 · 两端接受域须对称，声明须覆盖有证结构动作。** Sol、Astra 的 Python 探针确认 `control/tensor` 被拒、`undefined/null` 被接受、`use=[]` 抛原生 `TypeError`，且 collective 删至仅 `transfer` 仍通过。C++ 接受两个端口枚举的笛卡尔积，也缺集合操作全集校验。C++ 变异行为来自源码谓词。Neon、Astra、Sol 另核对 `transfer_send`、`transfer_receive`、`cache_match`、`cache_insert` 存在现役生产或提交路径，当前结构动作表缺少这四项。**不变量**是两端对相同契约变体给出一致结构化判定，保持精确 8/3/2/1、两类信号时点和管理码所有权。四个结构动作应有明确登记或规范化映射，单独封板定级见下节。`src/engine/adapters/sglang/contract.cpp:58`、`:86`，`src/python/prologue/common/sglang_contract.py:104`、`:128`，`src/shared/sglang_contract.json:5`，`src/engine/adapters/sglang/templates.cpp:262`、`:282`，`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:297`。

## 五、少数派意见与待协调者终裁事项

| 争点 | 各方理由与票数 | 建议协调者裁决 |
| --- | --- | --- |
| **同标签成员折叠 `RC-24`** | **Astra MF，Neon、Carbon、Sol SI。** `call.arguments` 与递归子绑定未纳入同标签比较，保留首个原型可改变第二项求值。Astra 给出同一子定义的维度分别依赖 `new_tokens` 和其两倍的源码反例。其余三方认可比较缺口，维持 SI，现役制品尚无独立失败对照。跨变体 `Order` 全端口相同限制另为 **4/4 SI**。`debate-astra.md:107`、`:124`，`src/engine/core/templates/production.cpp:257`、`:471`，`src/engine/core/templates/instance.cpp:119`、`:306`。 | 暂按 SI 计，Wave 1 加同标签不同实参与递归绑定测试。若现役路径接受不等价原型并改变输出，升 MF。若协调者按允许的 IR 语义判定源码见证已经成立，可直接采纳 Astra 的 MF。 |
| **特殊 target 资源 `RC-26`** | **Astra MF，Neon、Carbon、Sol SI。** 使用同一 RECORD 形状，Astra 的虚拟 distribution 探针在目标末级为 `site-packages`、`dist-packages` 时选到外层 14,151 B 文件，普通目录返回 14,150 B。Astra 援引“精确绑定所属 distribution”。其余三方保留 SI，已有普通安装和规定镜像的正向证据，特殊命名反例目前主要来自只读替身。`debate-astra.md:56`、`:109`，`spec.md:51`，`src/python/prologue/common/sglang_contract.py:34`。 | 用真实离线 `pip --target` 及外层陈旧有效文件对拍 raw SHA。若协调者将该安装布局直接纳入 Clause 8 硬门，或复验确认错误归属，升 MF。control 指定位置继续保留。 |
| **四个结构根动作 `RC-23`** | **Astra 单列 MF，Neon、Carbon SI，Sol 并入闭表 MF，没有单独投票。** 四项缺失和实际生产路径已有源码证据。Astra 要求 Stage 2 适配边缘校验，Neon、Carbon将词表扩展列为改进。`debate-astra.md:106`、`:126`，`debate-neon.md:95`，`debate-carbon.md:133`，`debate-sol.md:87`。 | 在修闭表时核齐四项登记或映射。若将未知结构根的拒绝定为独立硬门，按 `RC-23` 单列验收。Worker 握手继续按 Stage 3 范围处理。 |
| **复杂候选的静态可比较性 `C-06`** | **Carbon、Neon、Astra SI，Sol 合入资格修复并保留未证实。** 三方希望扩展固定子调用或参数已足够的状态、张量和通信帧的静态比较。状态有效性、成员和迟绑定不足时，`unproven_template` 符合规范。现有 `validate_selection()` 还能重放一部分观测见证。`src/engine/core/templates/selection.cpp:585`，`src/engine/core/templates/validation.cpp:305`，`spec.md:33`。 | 先修静态假不交及运行时来源遮蔽。仅对已有完整见证、可受检展开且预算内的帧增强静态判别。 |
| **可选字段 `null` 的诊断 `C-07`** | **4/4 NH，兼容处理有两种意见。** Carbon 倾向将显式 `null` 视作缺省，Neon 接受容错或定位。Sol、Astra 强调按字段 schema 判定。`communication:null` 在读取 `order` 时产生 `out_of_range`，其余几个字段会进入类型读取错误。CLI 仍产生 `invalid_value`，主要损失是字段指针。`src/engine/core/graph/types.cpp:267`，`src/engine/core/templates/library.cpp:334`、`:395`，`src/engine/tools/main.cpp:26`。 | 维持 writer 的省略式表示，在有效 schema 允许 `null` 的字段上明确兼容，其余给字段级拒绝。可附带在 v2 reader 修复中完成。 |
| **已收敛的历史定级与范围** | Astra 在 Round 2 将 `ASTRA-09/10` 上调并入 MF。Neon 把 `SI-01` 上调，Carbon 把 `C-05` 并入 MF。四方最终支持分页守卫修复，Carbon、Astra 的 Round 1 正向结果仍证明生产器算对了坐标。Neon、Carbon 建议泛化 control loader，Sol、Astra 明确保留定案位置。Neon、Carbon 对全量 CTest `<1.5 s` 的提议保留为余量目标。`debate-neon.md:32`、`:94`，`debate-carbon.md:41`、`:133`，`debate-astra.md:72`、`:76`、`:128`。 | 以现役入口和不变量验收。`pool_slots` 命名、私有投影的内部形状、独立 Stage 1 夹具路径可局部收敛。补丁或 ABI 闸门修复不依赖这些清理。 |

## 六、非阻塞项联合汇总

- **J-SI-01** 增加同标签成员差异和异构顺序对照。原型按等价条件复用，边按实际引用的端点兼容性重建。
- **J-SI-02** 用 distribution 归属解析安装资源。回归覆盖普通 target 和两个特殊末级名，比较 raw SHA，保留 control 规定路径。
- **J-SI-03** 逐成员观测以快照内唯一 ID 索引替代重复扫描。Astra、Sol 的计数为 `K=1/2/4/64` 时访问 `1/4/16/4096` 行。回归同时检查重复、缺失 ID 和回调顺序。
- **J-SI-04** 为原生 PP launch 补正确槽路径和改变最终批次的 PD prefill 适配器。现有错槽、退休、空轮、异常清理和 Astra 的独立正向 117 槽证据继续沿用。
- **J-SI-05** 扩大有完整合法见证的复杂帧静态比较覆盖，保留预算及可信输入边界。
- **J-NH-01** 附带补四个可选字段的诊断定位。**J-LA-01** 保持 Stage 6 两条原登记。

## 七、Step 3R 分波次执行与复审门控

| 波次 | 必改范围 | 验收断言 |
| --- | --- | --- |
| **Wave 1 · 核心模板语义与地址** | `identity.cpp`、`library.cpp`、`selection.cpp`、`bindings.cpp`、`local.cpp`、`interface.cpp`、`instance.cpp`、`member_map.cpp`、`production.cpp`，以及 SGLang `templates.cpp`、`actions.cpp` 的认证接缝。对应 J-MF-01 至 05。 | 子守卫改变地址。固定参数两种形状、观测与导入互换、等价双来源、整数空交和预算耗尽共同验证发布资格与实际查询。双库真实 serving 生成本跳证书，四个授权向量、祖先授过而中跳省略、实际池正反例均覆盖。缺键、坏类型、显式空和非空同走 query/instantiate。BFS 对照空、单成员及异构图的别名、可达关系、外部读写和父图环路。 |
| **Wave 2 · 跨语言消费、事务与共享声明** | `work_costs.cpp`、`requirements.py`、`commands.cpp`、`local_graphs.cpp`、`release.py`、`host/libraries/templates.py`、`increment.py`、采集 `production.py`、scheduler recipe、`contract.cpp`、`sglang_contract.py`、`sglang_contract.json`。对应 J-MF-01 的生产迁移及 J-MF-06、07、13。 | 真实 `produce → link → publish → query/instantiate` 保留对象、收据、资格和可信契约摘要。同一变异 v2 交给所有读端。符号成本缺口经现役 Python 闭环，冻结价仍为 `20/17 ns`。两个合法库触达真实授权拒绝步骤，另测链接成功后成本失败和 stale base。双语言共用声明负例，核对 8/3/2/1、信号时点和结构动作入口。 |
| **Wave 3 · 原生集成闭环** | `patch_4e155ecc.py`、SGLang `Dockerfile`、`hooks.py`、`native_patch.py`、`native_callbacks.py`、主插件与单设备采样入口、`sglang_session.cpp`、`controller/native.hpp`、`controller/native.cpp`、SGLang `shared/selection.py`、`shared/resources.py`。对应 J-MF-08 至 12。 | 任意合法构建根可离线验证六文件，实际子模块和别名保护通过。主插件、单设备 `scoped`、显式 apply 和迟加载模式的错误都在首个业务 hook 前以 `unsupported_abi` 对外可见。真实 `configure` 传递 `P=2,D=1/0`，三种 PP 循环为 `3/2` 槽。199/200 观察和控制条件相等，恢复后无残态，三个分页守卫均拒绝 `15,5`。 |
| **Wave 4 · 全制品复审** | `src/engine/tests/stage2.py`、`stage2_templates.cpp`、`stage2_sglang.cpp` 复用现有夹具。核验 CTest、self-check、净室链接和构建收据。 | 五套唯一注册并全绿。已建 Release 的 C++ 子测试累计 **`<2.0 s`**，完整 **`prologue-cli self-check <5.0 s`**。离线重编和打包复测，核对双 `0555` 静态 ELF、独立消费者链接、三旧 CLI 拒绝、UID 65534 失败后制品字节和 inode、源码与两镜像资源字节、Ruff 与 AST 卫生。保留 **0 NPU 卡秒**。 |

复审以协调者确认的阻塞项全部关闭为放行条件。报告须能从同一输入追踪到实际执行结果，标明事务失败步骤和诊断，区分独立实测、源码推导与收据。

本次汇总未重建容器、复跑完整墙钟门或执行写入型回滚。相应正向结果引用具名评审与构建收据，本次设备耗用为 **0 NPU 卡秒**。
