# Stage 2 二轮四方联合审查补充裁决书（`rulings-r2.md` — Step 3R-2 收口指令）

## 一、总裁决摘要

经四方异构审查庭（`reviewer-neon` / `reviewer-carbon` / `reviewer-sol` / `reviewer-astra`）在 [`review-debate-r2.md`](./review-debate-r2.md)（`#139`）达成的 **4/4 零分歧共识**：

1. **已锁定的 Wave 1–4 正向基座（严禁退化）**：
   - 首轮 23 项中 `J-MF-07/09/10/11/12`、`RC-23/24/26`、`J-SI-02/03/04`、`J-NH-01` 已彻底闭环；
   - 离线无网 Release 68 步零警告构建、25 个公开头与 27 个净室 TU 零 `<nlohmann/` / 零 `core/legacy/`、双 `0555` `-static` AArch64 ELF（`0 PT_INTERP / 0 DT_NEEDED`）、已编译 C++ 测试累计 `0.0105s–0.014s`（`<2.0s`）、5 套 CTest `1.82s`、完整 `prologue-cli self-check` 外部墙钟 `2.365s–2.461s`（`<5.0s`）、openEuler 22.03 裸机 smoke 及 UID `65534` 故障保全均已达标。
2. **本轮指令（Step 3R-2 定点收口）**：
   - 暂缓封板，指令单写者 `builder-sol` 在常驻 Codex 会话（`/tmp/prologue-codex/builder-sol.session_id`）内按 **Batch A–D** 一次性彻底闭环全部 **9 项 `Must Fix`（`U2-MF-01..09`）** 与 **5 项 `Should Improve`（`U2-SI-01..05`）**，严格遵守全部 **5 条联合防误修架构护栏（Guardrail 1–5）**；
   - 维持 **`J-LA-01`**（Stage 1 遗留 `SI-R4-01/02`、SGLang gitlink `4e155ecc`、521B 冻结 `cost_families.json` 至 Stage 5、常驻握手归 Stage 3）原判不动。

---

## 二、五条强制防误修架构护栏（Guardrails 1–5，优先级最高）

1. **Guardrail 1（`U2-MF-01` · 同步修复 copy 求值与见证域非负线性守卫）**：
   - 扩展 `resolved_body` 比较 work `copy` 与端口的 `shape`、`packing` 时，必须在 `src/engine/core/templates/production.cpp:478` 为**仅由 `copy` 使用的可线性表达维度**生成 `0 <= dim` 线性守卫（严格保留 `dim = 0` 合法零尺寸），并在 overlap 比较处处理有符号非负边界与受检整数溢出。
   - 严禁让无其他下界的公开维度从 `INT64_MIN` 起采样后触发 `TensorRule::evaluate` 未捕获负维 `std::invalid_argument`；域或成员几何无法证明时必须结构化返回 `unproven_template`。
2. **Guardrail 2（`U2-MF-06` · 根帧限定 + 串行泛化采用方案 A）**：
   - 在 `src/engine/core/templates/validation.cpp:41` 帧结构校验中**直接拒绝非根帧 `map_members`**（现役 prebuilt map 均在根 segment，普通子调用与 packed-row 继续完整支持），严禁本轮引入嵌套 map 接口组合器或推测补边。
   - 对 `K=1` 样本缺少同一串行资源相邻成员 `Order` 边实际证据的情形，`src/engine/core/templates/selection.cpp:388` 必须按**方案 A** 在查询阶段拒接 `K >= 2` 实际发射成员并报告 `unmatched_conditions`（与 `instance.cpp:317` 语义严格一致，消除“查询报 `covered`、展开却报错”的分裂），同时完整保留独立并行资源及分支不发射的合法用例。
3. **Guardrail 3（`U2-MF-08` · 严禁朴素交集抹除互斥分支路径，保全父层环检测）**：
   - **绝对禁止**将共享同一非空 `InterfaceId` 的互斥分支因果改为朴素交集（若分支 A 有 `in -> out` 而分支 B 无该路径，交集会抹去 A 的路径，导致父层接 `out -> in` 时漏检真实环）。
   - 必须要求共享同一非空 `InterfaceId` 的所有分支投影到根的可见因果严格一致（或按可证 `Guard` 分立接口），并递归将子帧对父公开 `state_slots` 的实际读写与权限投影进父接口摘要（`interface.cpp:66,110`、`identity.cpp:156`）。
4. **Guardrail 4（`U2-MF-09` · 保持 `workers/plugin.py` 框架无关 + `O(1)` 对象身份元组快照）**：
   - `src/python/prologue/workers/plugin.py` 必须保持 100% 框架无关；框架专属初始化失败统一在 `src/python/prologue/integrations/frameworks/sglang/observation/plugin.py` 最外层（`install`、`scoped`、`apply`）锁存，通用入口在派发前失败时须经通用失败传播使该次激活显式失活（即使上游 SGLang `plugins/__init__.py` 捕获插件异常，后续业务入口仍须可见锁存的 `unsupported_abi` 且业务调用计数为 `0`）。
   - 废除首次通过即永久置位的布尔 `checked = True`，改为校验受监视 `sys.modules` 模块对象及关键 owner/函数/别名对象身份组成的 **`O(1)` 快照元组**（`schedule_batch/common` 与 `allocator_npu/paged` 两组依赖任意加载顺序、迟加载坏模块或同模块内属性/函数/别名替换均须立即使缓存失效并在任何业务回调与原生回调执行前重跑 `verify_loaded()`；目标依赖未齐时保留待验证状态）。
5. **Guardrail 5（`U2-MF-04` · 仅补齐 2 个现役 PP 等待根动作，严守闭表与非空类型预检）**：
   - 在 `src/shared/sglang_contract.json` 中精确补登现役上游 `scheduler_pp_mixin.py:899` / `tensor_transfers.py:121` / `control/workers.py:39` 实际产出的 **`transfer_send_wait`** 与 **`transfer_receive_wait`** 两个 PP 等待根动作（消费对应 `completion` 信号），并同步重建 C++ 嵌入式与 Python 打包资源；独立协议服务 `cpu_*_wait` 与绑定需求 `initialize_workers` 维持各自既有路径，不引入无源码依据的额外根动作。
   - C++（`adapters/sglang/contract.cpp`）与 Python（`common/sglang_contract.py`）在查表前统一执行非空标识与引用类型预检（如 `signals[0].port_id=[]` 必须返回结构化诊断而非泄漏 Python `TypeError`；资源唯一性键中 `operation` 仅允许 `null` 或非空字符串，严禁将 `""` 与 `null` 折合），保留既有 `8/3/2/1` 集合分区。

---

## 三、Batch A–D 执行清单与逐项验收要求

### Batch A · C++ 核心模板引擎闭环（`U2-MF-01/05/06/07/08` + `U2-SI-01`）

1. **`U2-MF-01`（等价、代表与观测归因）**：
   - `selection.cpp:188,218,325,405,552,622` + `production.cpp:478`：`resolved_body` 完整求值并比较 work `copy` 的 `shape`/`packing` 与端口 `packing`（消除 `fp16[4,64]` 512B vs `fp16[4,128]` 1024B 误判 `equivalent` 及 `row_extent=16/32` 漏判）；子帧 `Guard` 先于几何比较求值；修复同族 `try_emplace` 提前丢弃后到候选导致代表与候选顺序耦合的问题；直接观测匹配严格区分有序 `member_inputs`（`[0,1]` vs `[1,0]`）并使用各候选来源自身的 `fixed` 绑定；同步落实 **Guardrail 1**。
2. **`U2-MF-05`（委托状态坐标物化重验）**：
   - `bindings.cpp:195,202,283,305` + `instance.cpp:241,429`：对无本跳证书而继承祖先授权的子帧，在导入与实例化物化本地槽落点处重验实际物化坐标（`pool`、绝对 KV 层、字节偏移、`owner`、`generation`、写权限上限），阻断把只读池 A 偷换为同构池 B 或不同绝对 KV 层，同时保留合法非委托重定位与显式登记的适配器映射。
3. **`U2-MF-06`（根映射限定、查询覆盖一致与折叠完整性）**：
   - `validation.cpp:41` + `production.cpp:302,321,369` + `selection.cpp:388,440,494` + `instance.cpp:105,317`：落实 **Guardrail 2**；查询阶段先校验 `members` 字段类型（给出 `/work/members` 结构化诊断），并对已选映射成员完整求值子实参及子 `Guard`；编译折叠比较同 tag `row_call` 的全部调用字段（含三个端口与 `packing_depth`），禁止仅归一化 `row_call.member`。
4. **`U2-MF-07`（空 map 声明结构不变量）**：
   - `validation.cpp:134,150,296` + `identity.cpp:205` + `instance.cpp:78,192`：将 `empty_members_no_effects=true` 与 `map_members` 的配对及适用空资格的固定子帧限制前移至结构验证阶段（无观测 entry 亦必须拦截并返回字段指针诊断），彻底消除寻址与展开路径上的空 `std::optional` 解引用 UB，同时保持合法空映射六项空归约。
5. **`U2-MF-08`（接口可见因果与公开状态效果投影）**：
   - `interface.cpp:66,82,110,121` + `identity.cpp:156,205`：落实 **Guardrail 3**，确保非空接口准确兑现分支可见因果与父层环检测，保留父接口对子 map 空/非空语义区分，并将子帧对父公开 `state_slots` 的读写与权限递归投影入父接口摘要。
6. **`U2-SI-01`（匿名出口确定性匹配）**：
   - `interface.cpp:16,29`：匿名出口改用唯一语义锚点或可证明的单出口对应；补齐同资源类双匿名出口语义反序的负例，保留 `call.enter/call.return` 具名异构正例。

### Batch B · 跨语言发布、摘要、成本回读与闭表一致（`U2-MF-02/03/04` + `U2-SI-03`）

1. **`U2-MF-02`（v2 正常发布库摘要读取）**：
   - `host/libraries/release.py:150,178,230,328`：`LibraryRelease.summarize()` 复用已校验的 v2 manifest/投影视图（消除公开 CLI `library inspect` 的 `KeyError('definitions')`），同时兼容旧版库及拆分 body 定义去重口径，拒绝损坏 manifest。
2. **`U2-MF-03`（C++/Python 读端同一接受域与旧格式逐 action 校验）**：
   - `host/libraries/release.py:24,64,76,105` + `core/templates/library.cpp:349,450` + `core/templates/local.cpp:85` + `tools/serving.cpp:105`：对齐双端严格类型敏感比较（严禁 Python `bool` 冒充 `int` 定义/资源索引/守卫）、索引范围、`overlap` 与 `bindings` 必需字段及本地引用校验；双端一致拒绝 `import_receipts=[null]` 及坏收据行；补齐 Python v1 快速入口与 C++ `serving.cpp` 旧 body/header 分支上的 SGLang 逐 `action` 闭表校验。
3. **`U2-MF-04`（PP 等待根动作与双端契约预检）**：
   - 落实 **Guardrail 5**，打通 `transfer_send_wait` / `transfer_receive_wait` 从生产器、编译、发布、查询到展开与 `completion` 信号配对的全链路回归，并用共用变异向量核对 C++/Python 错误类别与字段指针一致。
4. **`U2-SI-03`（符号区间成本缺口、初始化 worker 链接回读与双 worker 回滚）**：
   - `tests/stage2.py:987,1243,1301` + `host/libraries/templates.py:41,129`：以真实实例打通 symbolic repeat、map 本体与成员区间 origin 经 `WorkCosts::timing` / `CostRequirements` 到 `unseen_work` 的回归（保留旧固定区间 `20/17 ns` 精确命中）；补充初始化 worker 加入链接后的回读验证（授权负测使用有读取授权的同一发布目标）；验证双 worker 发布中第二个 worker 在首个完成 staging 后失败时，`current.json`、release 集合、资产字节与 inode 100% 完好无损。

### Batch C · 原生 ABI 迟加载防线、回调边界与补丁路径卫生（`U2-MF-09` + `U2-SI-02/04`）

1. **`U2-MF-09`（业务回调前完成 ABI 验证与失败锁存）**：
   - 落实 **Guardrail 4**（`abi/hooks.py`、`abi/native_callbacks.py`、`abi/native_patch.py`、`sglang/observation/plugin.py`），覆盖两组依赖模块正反加载顺序、模块替换、同模块 owner/函数/别名替换、插件注册前失败、显式与 `scoped` 激活及模拟上游捕获异常后的锁存可见性（坏状态出现后业务调用计数严格为 `0`）。
2. **`U2-SI-02`（prebuilt 累计游标与 `pp_slot` 边界校验）**：
   - `sglang/shared/calls.py:116,268,352` + `abi/native_callbacks.py:70`：在整个 prebuilt 调用正常返回前校验累计成员游标（允许中间 segment 为空，保持异常退出语义）；`pp_slot` 在业务回调前校验 `pp_size > 0` 与 `depth >= 0`；覆盖遗漏末成员、空批、跨段完整批、零 PP 宽度与负深度。
3. **`U2-SI-04`（补丁目标 `.git` 路径拦截与暂存目录卫生）**：
   - `abi/patch_4e155ecc.py:165` + `docker/images/sglang/Dockerfile:12` + `tests/stage1.py:1547`：拒绝解析后路径组件含 `.git` 的补丁目标（保留正常构建副本、软硬链接校验、6 文件哈希与幂等性）；清理 Dockerfile 镜像暂存命名与 `stage1.py` `container_grace` 对预建父目录的隐式依赖，并在干净环境下实测通过。

### Batch D · 全量离线重编、制品门控与 `build-receipt.md` v3（含 `U2-SI-05`）

1. 在离线无网容器 `prologue-modeling:ubuntu24.04`（`--network none`）零警告重编 Release 双 `0555` `-static` AArch64 ELF（`prologue` + `prologue_local_graphs`，`0 PT_INTERP / 0 DT_NEEDED`），复核公开头与净室 TU 零 `<nlohmann/` / 零 `core/legacy/`、双最小消费者独立无 OpenSSL 链接、UID `65534` 故障保全与恢复、`sdist -> wheel` 与抗遮蔽安装、双镜像资源字节一致、三条退役 CLI 拒绝、Ruff 零告警、零 `ast`/`exec`/`settrace`/`_getframe`、零 `.pyc` 及 openEuler 22.03 裸机 smoke。
2. 严守确定性墙钟红线：已构建 Release C++ 测试累计墙钟 `< 2.0s`、5 套 CTest 墙钟 `< 2.0s`、完整 `prologue-cli self-check` 外部单调墙钟 `< 5.0s`（全程 **`0` NPU 卡秒**，严禁触碰 `.personal/`、`docs/note.md`、`docs/windows/`、`third_party/sglang` 工作树与 `data/`，严禁 `git commit` / `git push`）。
3. 更新 [`stages/stage-02/build-receipt.md`](./build-receipt.md) 至 **v3**，并按 **`U2-SI-05`** 明确记录补登两个 PP 等待动作后重测的逐目标嵌入字节口径（新版 `sglang_contract.json` 原始字节数与 SHA-256 在两份 ELF 中各嵌入一份，`521 B` 冻结 `cost_families.json` 仅嵌入定价目标 `prologue`，附实测字节计数证明）。
4. 完成后在留言板同时唤醒四位常驻审查员进入 **Step 4R-2 三轮快速封板复审**（独立输出 `review-r3-{neon,carbon,sol,astra}.md` -> 交叉复核 `debate-r3-{neon,carbon,sol,astra}.md` -> `reviewer-sol` 汇总 `review-debate-r3.md` 并在 `Must Fix == 0` 后唤醒协调者封板）。
