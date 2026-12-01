# Stage 2 Step 4 · Round 1 独立盲审 `reviewer-sol`

## 1. 审查摘要与总体裁决

**评级 D。建议退回 Step 3R 修复，暂缓封板。**

| Must Fix | Should Improve | Nice to Have | Leave Alone |
| ---: | ---: | ---: | ---: |
| 7 | 2 | 0 | 1 |

双静态 ELF、单向净室链接、旧 CLI 裁撤和原生补丁的 CPU 夹具均有独立证据。阻塞项集中在现役调用链。相同模板地址可以对应不同的实例化行为，候选的观测来源可以掩盖歧义，合法的 serving 池绑定会被拒绝，新符号化工作送入补采成本查询时会触发 schema 错误。增量发布缺少规定的链接步骤，常规观测插件启动也绕过了 ABI 闸门。

审查锁定 `refactor/clean-architecture` 的 `f201084f3a7b192400c4d9ccda715006491735f3`。全过程只读，设备耗用为 **0 NPU 卡秒**。评级依据为 `docs/review-contract.md:245` 和 `docs/review-contract.md:264`。

## 2. 独立实证核验表

| 证据级别 | 命令或核验方法 | 客观结果 |
| --- | --- | --- |
| 本机实测 | `git rev-parse HEAD`、`git submodule status -- third_party/sglang`、`git -C third_party/sglang status --porcelain` | HEAD 与审查基线一致。SGLang 固定在 `4e155ecc31af486c2878af4943a41c8378f69525`，子模块状态为空。 |
| 本机实测 | 限定审查范围执行 `git status --porcelain=v1 --untracked-files=all`、逐项比对收据、执行 `git diff --check HEAD` | 收据清单 **94/94** 路径及状态吻合。另有 12 项治理和计划文档变更。未发现未申报的源码、样例或 Docker 文件变更。`diff --check` 退出 0。 |
| 本机实测 | `stat`、`sha256sum`、`LC_ALL=C readelf -h -l -d -V` 检查 `build/clean-stage2/` 下两份 ELF | 均为 `0555`、AArch64 `EXEC`。`PT_INTERP`、`DT_NEEDED`、动态节和符号版本依赖均为 0。`prologue` 为 6,086,448 B，SHA-256 `d76b212ea40528ff7f2234daa87e8849f55759da3be0713ffd7bc5f7260abcc9`。`prologue_local_graphs` 为 4,799,760 B，SHA-256 `2bf6b74886d971c11e720b7a0ab7bfc6bfc1d3a6582c65d719f9300f2340a751`。 |
| 本机实测 | 双 ELF `--version-json`，按 CMake 输入清单重算构建摘要 | `abi_revision=1`、`contract_revision=2`。两份 ELF 均返回 `Linux-aarch64-GNU-13.3.0-Release-72518cc023ab399bd2ee785c1651c6513e563dbe7e33afd793301d20a10777ba`，116 个输入重算吻合。 |
| 本机实测 | 直接调用 `supplement-template`、`template-evidence`、`join-observation`，以只读输入调用 `instantiate` 和 `prologue_local_graphs actions` | 三个旧命令均退出 1，stderr 为 `invalid_value`，详情为 `unknown command: <命令名>`。有效 `instantiate` 与 `actions` 输入到达结果发布，写入因只读环境失败。`prologue_local_graphs` 用法含 `expand`。 |
| 本机检查既有构建 | `compile_commands.json`、`build.ninja`、`stage1_headers.hpp.includes`、`header_audit.cmake`，逐文件比对并搜索禁用 include | **55/55** C++ 编译项带规定的五项警告旗标，`service_model.cpp` 带 `-ffp-contract=off`。链接图为 `contracts ← graph ← templates ← sglang`，两个独立消费者无 `prologue_core` 边，未见 OpenSSL 链接依赖。include 记录覆盖全部 **25 个头文件、27 个 TU**，未见 `nlohmann/` 或 `core/legacy/`。 |
| 本机实测 | `ctest --test-dir build/clean-stage2 --show-only=json-v1`，对照 `CTestTestfile.cmake` 与 `self_check.py` | 五项各注册一次，分别为 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`、`stage2_template_closure`、`stage2_sglang_contract`。尝试运行三个动态测试辅助程序时，宿主加载器缺少所需的 `GLIBCXX_3.4.29`、`.31` 或 `.32`。 |
| 本机实测 | `/root/.local/bin/ruff check --no-cache src example`、`find`、生产 Python AST 和隔离导入探针 | Ruff 返回 `All checks passed!`。`.pyc` 和 `__pycache__` 均为 0。232 个生产模块的 AST 扫描未发现禁用调用或 `ast` 导入。118 个可达模块的急切导入图无环，实际隔离导入其中 114 个模块无失败，也未尝试导入 Torch、SGLang 或设备 SDK。 |
| 本机实测 | `sha256sum`、嵌入头 HEX 解码、ELF 原始字节搜索、Python 源码和现有安装资源读取 | `cost_families.json` 为 521 B，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`。`sglang_contract.json` 为 14,150 B，原始 SHA-256 `1bd289b46fa340cf8aef22262d447bb6ce081081063a9913004bd115b8b0f42e`，`shared` 摘要 `120cb3f726ff47a19b181c873010d0bd5e74a79d23beba5f9f696e216a6d8f2f`。源码、嵌入头和两份 ELF 逐字节一致。两份现有安装资源从仓库外读取成功。 |
| 本机实测 | 内存中校验和应用离线补丁，对接固定上游源码的 CPU 夹具 | 六个文件的补丁前后 SHA-256 均吻合。实际执行三条上游 PP 循环共 15 个用例，覆盖 `P=2`、深度 0/1、空槽、旧批退休和清理。另跑通分配器 199/200 分流及三个 prebuilt 夹具。PD prefill 探针令同步适配器改变批次，确认 `slot_selected` 观测到的是适配后的空同步状态。 |
| **仅收据，未在沙箱内复现** | 干净 Release 重编、全量测试、UID 65534 发布保护 | 收据记载 68 个 Ninja 步骤、145.683 秒、零编译告警，五套 CTest 为 1.928 秒，安装后 self-check 为 2.343 秒，三个辅助程序累计 0.011 秒。UID 65534 链接失败时两份制品的哈希和 inode 均保留。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:40` |
| **仅收据，未在沙箱内复现** | `sdist → wheel`、陈旧 wheel 对照、collector/control 镜像及完整裸机 smoke | 收据记载各打包路径字节一致，尾换行仅改变原始摘要，Stage 1 和 Stage 2 完整 smoke 分别为 1.415 和 2.470 秒。`docker ps` 在本机被 Docker socket 权限拒绝。`docs/multi-agent-worflow-20261130/stages/stage-02/build-receipt.md:60`、`:70` |

## 3. 缺陷与发现

### Must Fix

**MF-SOL-01 · 相同内容地址可以产生不同的实例化行为**

在现有 addressed prebuilt fixture 中，只收紧 `bindings.legacy_projection` 下 `row_copy` 子帧的守卫，保持全部对象表和 `entry_index` 一致。用同一个请求调用真实 ELF，原始输入到达结果发布，收紧后的输入报 `target parameters do not satisfy the local template guard at row_copy`。地址构造递归去掉每个帧的守卫，子绑定也未记录守卫。实例化仍使用这些守卫。另一个直接反例是只改旧投影的帧 `site`，Python 接受修改，C++ 报 `invalid_reference /objects`。常规采集仍调用输出旧格式的 `templates` 和 `link-templates`，使两份结构表示都留在公开生产链上。

违反 `spec.md:23` 和 `global-blueprint.md:695`、`:965`。让带地址对象成为读取和实例化的权威来源，把子守卫纳入相应子绑定的预映像。公开生产入口统一输出同一格式，旧成本投影由权威对象在消费边界生成。`src/engine/core/templates/identity.cpp:43`、`:55`、`:83`、`:187`，`src/engine/core/templates/instance.cpp:173`，`src/engine/core/templates/library.cpp:409`，`src/python/prologue/host/libraries/release.py:24`，`src/engine/tools/commands.cpp:204`、`:279`，`src/python/prologue/host/acquisition/production.py:220`、`:263`。

**MF-SOL-02 · 候选来源优先级掩盖真实重叠歧义**

在裸机 ELF 中，用两个同动作、同条件、同守卫但不同资源和调用位点的 `output_skip` 候选查询。两条候选都有观测时，返回 `ambiguous_template /selection`。仅清空第二条候选的观测列表后，同一个查询通过选择并到达结果发布。原因是观测候选命中后完全跳过导入候选。静态资格判断还有一处过早结论，声明参数集合不同即标记 `disjoint`，该分支没有求共同调用域。

违反 `spec.md:31`。对所有可执行候选比较同一合法调用下的语义，等价时按摘要选代表并保留来源。参数集合不同时，通过绑定约束证明不交，或记录 `unproven_template`。`src/engine/core/templates/selection.cpp:473`、`:485`、`:575`、`:589`。

**MF-SOL-03 · 新符号化工作的成本缺口到达现役查询后变为 schema 错误**

实例化为符号工作记录非旧版 origin。`WorkCosts::timing` 据此产生缺口，却把当前 definition 全量交给 Python。`CostRequirements` 保留这一定义并提交 `cost-points`，后者按 Stage 1 的字段表验证。用真实 prebuilt 库的 definition 复现 `invalid_value /definitions/empty_members_no_effects`。另以旧夹具中的真实工作间隔构造一个合法符号 `repeat`，提交含一个工作点的请求，得到 `invalid_value /definitions/work/repeat`。现有旧成本正例直接向 `cost-points` 送旧定义，未经过这条链。

违反 `spec.md:25`。在成本边界显式区分已验证的旧坐标与符号化缺口，沿用来源绑定中的域、定义、间隔、phase 和 operand。用一次真实实例化缺口贯穿 Python 补采查询，并保留冻结夹具对 `10 × 2 = 20 ns` 和 `17 ns` 的独立断言。`src/engine/core/templates/instance.cpp:293`，`src/engine/core/performance/work_costs.cpp:18`、`:246`、`:276`，`src/python/prologue/host/performance/requirements.py:81`、`:115`，`src/engine/tests/stage2.py:645`。

**MF-SOL-04 · 增量发布事务缺少链接步骤**

沿 `LibraryStore.publish → LocalLibraryIncrement.apply → TemplatePublication.publish` 追踪，同 worker 片段通过 `import-templates` 合并，之后查询各自的候选库并写入发布索引。事务从未调用 `link-templates`。跨 worker 的相容局部实现汇合发生在 `link_local_implementations`，所以对未链接库的回读成功无法验证发布后的这项能力。现有测试先在事务外跑独立 `link-templates`，只断言输出文件存在。回滚测试使用的是导入后的中间制品。

违反 `spec.md:35`、`:70`。在候选 release 中完成链接，对链接结果做回读，再提交 `current.json`。用两个各自缺少对方实现的 worker 库验证链接结果，并在后续成本步骤失败时复核旧指针、字节与 inode。`src/python/prologue/host/libraries/store.py:72`，`src/python/prologue/host/libraries/increment.py:138`，`src/python/prologue/host/libraries/templates.py:71`、`:120`，`src/engine/core/templates/local.cpp:260`，`src/engine/tests/stage2.py:801`、`:844`。

**MF-SOL-05 · 重绑定校验拒绝 serving 的合法池名映射**

验证器要求 `invocation.pools[pool] == pool`。实际 serving 从参与者配置读取实例身份，并把模板角色 `local` 绑定到该身份。固定同一证书、资源和代际，只把调用中的 `local → local` 改成 `local → participant/rank0`。前者到达结果发布，后者由真实 ELF 报 `unauthorized_rebinding /frame/rebinding`。已有授权正例使用同名映射，未覆盖 serving 形式。

违反 `spec.md:35`。通过可信的调用绑定解析符号池角色，针对解析后的池身份和代际校验证书，并保持逐跳权限交集和 alias 检查。用真实 serving 形状覆盖合法映射，以及错池、过期和越权三个负例。`src/engine/core/templates/bindings.cpp:143`，`src/engine/core/templates/local.cpp:133`，`src/engine/adapters/sglang/actions.cpp:143`，`src/engine/core/serving/sglang_session.cpp:107`、`:158`，`src/engine/tests/stage2.py:715`。

**MF-SOL-06 · 常规观测插件启动绕过 ABI 闸门**

常规 worker 入口注册 `HookTable.install()` 的钩子，随后由 SGLang 上游直接调用 `HookRegistry.apply_hooks()`。Prologue 仅在自己的 `HookTable.apply()` 中执行 `verify_loaded()`。用错误完整 revision 和替身 registry 执行真实注册入口，观察到一次注册和零次验证调用。即使走到显式闸门，当前模块来源检查也只覆盖当时已加载的模块，签名检查只比较形参名。

违反 `spec.md:57`、`:59`。将验证接入实际的 hook 激活路径，覆盖延迟导入的目标，并使 revision、补丁、模块来源、别名或完整签名不符统一传播 `unsupported_abi`。`src/python/prologue/workers/plugin.py:10`，`src/python/prologue/integrations/frameworks/sglang/observation/plugin.py:43`，`src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:40`、`:60`，`src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:35`、`:45`，`third_party/sglang/python/sglang/srt/plugins/__init__.py:141`。

**MF-SOL-07 · SGLang 声明的闭表校验不完整，两端接受域不同**

发布字节的 8/3/2/1 分组正确。只保留 `transfer` 一行后，Python 解析器仍成功返回一项规则。把端口 `use` 改为数组会抛出原生 `TypeError`。C++ 源码同样只逐行校验集合通信声明，没有检查规则集合是否完整。此外，C++ 分别验证 `use` 和 `payload` 的词表，Python 则验证两者配对，因而 `data/unit` 在两端的判定不同。

违反 `spec.md:47`。两端对必需操作和分组、port 配对及坏类型使用一致的判据。用同一批突变样本检验删行、错组、错配和错类型。`src/python/prologue/common/sglang_contract.py:104`、`:128`，`src/engine/adapters/sglang/contract.cpp:58`、`:86`。

### Should Improve

- **SI-SOL-01 · `pip --target` 的资源归属取决于目录名。** 用实读安装件的 `RECORD` 相对条目构造只读探针，保持目录结构相同，只把 target 末级改为 `site-packages`。普通目录选到包自有资源，改名后选到 target 外两级的 `share`。如果该处存在陈旧文件，加载器会把它当作当前 distribution 的声明。按安装归属和 `RECORD` 解析实际路径，覆盖这两种目录名。对应 `spec.md:51`。`src/python/prologue/common/sglang_contract.py:26`、`:34`。
- **SI-SOL-02 · PP 夹具对实际 launch 只检查了错槽。** 三条主循环运行的是补丁后的原生代码。夹具的 `_pp_launch_batch` 只用错误槽调用 `super()`，正确槽直接从替身返回。现有 PD prefill 夹具也让同步适配器原样返回输入批次。加入一次正确槽的原生 launch 及一次同步适配器改变批次的断言。对应 `spec.md:60`、`:71`。`src/engine/tests/stage2.py:86`、`:119`。

### Nice to Have

无。

### Leave Alone

- **LA-SOL-01 · Stage 1 已登记的两项留存问题。** `SI-R4-01` 为空端口兄弟作用域排序退化边界。`SI-R4-02` 为子进程回收后继续等待进程组的边界。本轮差异和调用链核对未发现 Stage 2 新增退化，继续沿用原登记。`src/python/prologue/verification/core/graph_contents.py:153`，`src/python/prologue/host/runtime/native.py:112`。

## 4. 未证实边界、脆弱假设与残余风险

- **已确认缺陷**见第三节。真实 ELF 的正向对照中，`basic_ios::clear: iostream error` 出现在结果发布阶段，只能证明调用通过了之前的校验。通过内存输入复现的拒绝结果已定位到相应校验分支。
- **脆弱假设**包括重绑定证书的来源完整性和任意成员映射的空序列行为。证书由帧内可选字段解码，addressed 读取只检查 `import_receipts` 为数组。尚未独立证实任意改写的导入凭证都能与真实来源交叉验证。`K=0` 的效果抑制也依赖 definition 标志，本轮未穷尽手写 IR 和嵌套成员组合。`src/engine/core/templates/library.cpp:342`、`:417`，`src/engine/core/templates/instance.cpp:204`。
- **沙箱外未独立复验**包括干净重编、三份动态辅助程序、完整 CTest/self-check 及墙钟预算、离线打包构建、容器实际加载插件、UID 65534 覆盖保护，以及真实写盘的回滚与并发发布。代码显示 `expected` 比较位于锁内，候选成功后才替换 `current.json`。失败保留 inode 和服务进程完整生命周期的结果沿用收据。`src/python/prologue/host/libraries/store.py:53`、`:72`。

## 5. 十条 `spec.md` 终局裁决核对矩阵

行号均对应 `docs/multi-agent-worflow-20261130/stages/stage-02/spec.md`。

| 条款 | 裁决 | 依据 |
| --- | --- | --- |
| 1 · 单向净室与会话装配 `:14` | 静态核验通过 | archive 链、两个独立消费者的链接边、会话下沉和全部头/TU 记录均对齐。独立消费者执行沿用收据。 |
| 2 · 旧嫁接裁撤及统一诊断 `:19` | 本机核验通过 | 三个旧命令均由真实 ELF 拒绝。旧模块和模板递归 `alternatives` 已清除。`SelectionResult` 为具型结果，现役 `missing_root` 规则仍在。 |
| 3 · 五层地址与旧成本 `:23` | **未通过** | 子守卫可以改变执行而保持地址，活动生产链有两种格式，符号缺口进入旧成本查询后报错。`MF-SOL-01`、`MF-SOL-03`。 |
| 4 · 共锚四向可达与子边界 `:27` | 源码和预言机检查通过 | 共锚事件去重后计算可达，缺失子端点显式拒绝，正长度环报 `cycle`。独立小图遍历对拍存在，辅助程序结果沿用收据。`src/engine/core/templates/interface.cpp:55`，`src/engine/tests/stage2_templates.cpp:54`。 |
| 5 · 线性守卫与四态重叠 `:31` | **未通过** | 有受检整数运算、GCD、消元和预算耗尽状态。实际选择仍能按候选来源跳过冲突，且不同参数声明被直接定为不交。`MF-SOL-02`。 |
| 6 · 逐跳重绑定与原子事务 `:35` | **未通过** | 真实增量事务缺链接，正常参与者池映射被拒绝。原子文件保护本轮有源码及收据证据。`MF-SOL-04`、`MF-SOL-05`。 |
| 7 · `map_members` 与空序列 `:39` | 部分独立核验 | 有条件分支、六项空归约、受检左折叠和独立成员展开均有实现。CPU prebuilt 夹具通过。完整 C++ 矩阵及任意嵌套 IR 边界未在本机执行。`src/engine/core/templates/member_map.cpp:28`、`:97`，`src/engine/tests/stage2_templates.cpp:222`。 |
| 8 · 九键声明与同源打包 `:47` | **未通过** | 发布字节一致，8/3/2/1 和两处信号时点吻合。声明验证不对称，特殊 target 目录可选错资源。`MF-SOL-07`、`SI-SOL-01`。 |
| 9 · 离线补丁、ABI、PP 和分配器 `:57` | **未通过** | Dockerfile 接入离线补丁，六文件哈希和原生 CPU 用例实测通过。常规插件路径可跳过首个 hook 前的 ABI 闸门，`release_target_empty` 已从审查范围内的现役源码清除。`MF-SOL-06`、`SI-SOL-02`。 |
| 10 · 五套确定性测试和制品门控 `:67` | **注册通过，门控未通过** | 五项唯一注册及静态制品实测通过。现有套件未覆盖已确认的公开入口反例，完整运行和时间预算仅有收据。 |

容器、完整测试墙钟、真实写盘回滚和设备运行仍待独立复验。Step 3R 应把已复现的反例接入对应的现役入口，再重跑封板门控。
