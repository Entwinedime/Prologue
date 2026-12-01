# Stage 0 权威执行契约（Approved Step Spec）：全局目标架构蓝图编纂准则

> **签发者**：`coordinator`（基于 `#13` `plan-gemini.md`/`critique-by-gemini.md` 与 `#14` `plan-codex.md`/`critique-by-codex.md` 对抗质询终局裁定）  
> **目标交付物**：`/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md` 与 `stages/stage-00/build-receipt.md`  
> **Stage 0 源码约束**：本阶段**严禁修改任何已跟踪源码文件**（`git diff` 与 `git diff --cached` 必须保持全空），但所有路径、符号、行号与调用链必须 100% 锚定 `refactor/clean-architecture` @ `4bd4bca` 真实仓库。

---

## 一、双核分歧终局裁决（`global-blueprint.md` 必须严格采纳的 12 条权威定案）

1. **全仓盘点分母与删除闭包（采纳 F01–F03 + C-01 + C-03 + C-14）**
   - 统一以 `4bd4bca` 受控七大子树 **357 个跟踪文件**（`src/engine` 94、`src/probes` 13、`src/shared` 1、`src/python` 224、`docker` 9、`example` 9、`docs/design` 7）外加根 `CMakeLists.txt` / `pyproject.toml` 为完整分母，建立**无悬空调用者的删除/迁移闭包矩阵**：
     - **整链裁撤 `fixed-graph` 与内核线程采样**：同批裁撤 `verification/fixed/`（8 文件）、C++ `Timeline::replay` 及 CLI `replay`（`commands.cpp:93,351`）、`example/coarse_graph/matrix.py:380` 调用点，并**彻底删除已失去唯一消费者的 `src/probes/ascend/thread_activity.cpp`（`perf_event_open`/`sched_waking`/`futex` 特权环缓冲）**；
     - **整链裁撤冗余模板命令与历史基准**：同批删除 `supplement-template`、`template-evidence`、`join-observation`（`supplement.cpp` 嫁接/合并旁路统一收归声明式库构建与闭合叶导入）、`BatchHostReuse`（`sampling.py:213`, `bindings.py:21,105`）、`stdio` 控制传输分支，以及绑定旧窗口中间态的 `benchmark_speedup.py` / `benchmark_stage2.py`；
     - **`prologue_local_graphs` 职责拆解裁撤**：独立来源动作提取收归 Python `verification/`，纯模板展开统一走 C++ 常驻引擎查询，移除独立二进制构建目标（`src/engine/CMakeLists.txt:68`）；
     - **双运行镜像与工具链 ABI 闭合（解决 C-03 / F22）**：保留 `sglang`（NPU 采集）与 `control`（无卡控制）两个运行镜像并对齐相同 Ubuntu/glibc 基座；Release C++ 引擎在同 glibc 基座构建（消除 Ubuntu 24.04 vs 22.04 `GLIBC_2.38+` 崩溃风险），宿主直接调用经哈希锁定的本机 Release 二进制，全链剥离每步拉起容器的 `ModelingProcess` / `--modeling-image`（同步列出 `docker.py`、`production.py`、`prediction.py`、`run.py` 改造点）；根 `pyproject.toml` 正确打包 `src/shared/` 并在 `[verification]` 显式声明 `scipy`/`sympy` 依赖。

2. **规范化 JSON、可读十进制浮点与显式错误契约（采纳 F06 + 驳回 C-09 十六进制浮点）**
   - C++ 统一基于 `yyjson` 构建流式编解码层，跨模块边界使用结构化 `Result<T>`（`std::expected<T, Diagnostic>`，含稳定 `{code, pointer, detail}`，禁止向顶层泄漏第三方 JSON 异常，同时禁止以无类型 `OpaqueJson` 污染领域模型）；
   - **冻结跨语言规范化摘要（Canonical Digest）规则**：UTF-8 原生字节（禁止 `\uXXXX` ASCII 转义差异）、对象键字典序排列且拒绝重复键、整数值归一化（`1.0 -> 1`、`-0.0 -> 0`）、非整数有限 `double` 采用 Ryu / `std::to_chars` / Python `repr(float)` **最短无损往返十进制表示**（**严禁编码为 16 位 hex 字符串**，确保人类可审计性与比特级确定性兼得），所有内容摘要带显式域前缀（如 `"prologue.template.v2:"`）；
   - `ActionLayout` 废除第 5 槽位隐式多态重载，改为具名结构字段，严格区分跨运行可比 `ActionId`、结构 `LayoutId` 与单次进程内 `EventId`。

3. **100% 原子 `GraphWork` 与“固定保护切点极大段 + Max-Plus 气泡守卫”粗化公理（综合 C-05 + F04 + F05）**
   - `GraphWork` 严格定义为**单一资源通道、单一起止事件对 `[start, finish]`、单一物理工作声明**（零 `parts`、零 `parts_ns`、零 `secondary_coarsening` 双模态开关）；
   - `CoarseProjection` 与 `GraphCoarsening` 先计算显式拓扑序并按资源拓扑位置归组（消除对输入数组顺序或 `EventId` 单调性的隐式假设）；
   - **否决机械中点二分（C-05），同时修补相邻局部检查漏洞（F05）与早完成误差（F04）**：
     1. 先在原始图上锁定不可跨越的 **Protected Cuts**（端口、等待、`rendezvous`、KV/Slot 访问、跨作用域或跨动作的 `Submission`/`Signal`/`Data`/`State` 端点），切分出唯一确定的**极大无保护连续候选段**（保证输入置换同构与单调细化合流）；
     2. 单通道紧邻普通 `Host` 段无内部外部边时直接融合（驱动线程 `dequeue` 间的无载荷 `Order` 空隙严格保持零成本因果边，绝不并入宿主计费）；
     3. 多通道异步提交突发（`Control -> Driver -> Stream`，原生支持同算子多 kernel 共享外层单点入队锚 `first.cuts[lane] == last.cuts[lane]`）须通过**整段内部封闭性检查**与 **Max-Plus 发射气泡支配守卫**（当突发内某次提交间隔明显大于前序已入队算子载荷、不满足首末双边支配时，在该气泡点自然分段，彻底封堵 `r=(0,20,21), d=(1,1,100) => 102 < 121` 的提前完成漏洞，并将 F04/F05 两个反例列为 Stage 1 必过单测）。

4. **`src/shared/` 极简双文件真源与无黑魔法语义分支契约（采纳 C-04 + C-08 + F07 + F08）**
   - **否决 7 份 JSON Schema 三头维护方案（C-08）**：`src/shared/` 仅维护 **2 份声明式真源文件**——`cost_families.json` 与 `sglang_contract.json`（统一声明协议版本、动作种类、控制端口/信号白名单、集合通信载荷一致性集合——消除 `adapters/sglang/templates.cpp` 与 `ascend/host/services.py` 双写——以及 IPC 操作码），由 C++/Python 强类型解码器与 `<5s` 跨语言黄金向量对拍锁死；
   - **模板候选唯一性（F07）**：按 `(AbiId, ActionKind, BranchTag, InterfaceId)` 组织候选集，结合显式 `Guard` 谓词与具名资源/池/通信组重绑定证书裁定唯一性（仅在适用域重叠且语义不相容时判歧义；闭合叶导入强制重验资源与状态权限）；`TemplateDefinition` 与 `TemplateFrame` 全部以规范化摘要寻址，消除 `nlohmann::json` 红黑树键；
   - **零黑魔法 ABI Hook 与真实语义分支（C-04, F08）**：彻底清除运行期 AST `exec`、`sys.settrace` 与 `sys._getframe`；在版本化 `sglang/abi/` 中显式注册携带 `(round, slot, pp_loop_size)` 的 PP 槽边界及携带完整成员 `(prefix_len, extend_len)` 向量的分配器边界；移除 `pages.free` 中人为绑定的瞬态容器空非空 `release_target_empty` 条件（除非实证底层产生不同设备/拷贝原语，且禁止冗余 `noop/staged` 伪分支），将 `prebuilt_*` 逐 `K` 硬编码改为符号化 `map_members`。

5. **单作业级常驻引擎协议、同纳秒不动点排空与统一符号轮询裕度（采纳 C-07 + C-10 + C-11 + F09–F11）**
   - **否决 9-RPC 微步与分页拉取 `trace`（C-07），确立马达清晰的角色分离常驻协议（F09）**：
     - 区分**宿主管理通道**（4 字节大端长度前缀帧 UDS，仅含 `hello` / `run_job` / `cancel_job` / `shutdown` 最小作业级操作；`trace` 与 `execution_inputs` 直接以 $O(1)$ 内存流式写盘，C++ 只接收宿主解析后的文件路径，绝不耦合 Python CAS 目录结构）与 **Worker Broker 控制通道**（合并 `turn + reply` 帧）；单次 CLI 仅为同一常驻协议的薄包装；
   - **全链清除 $O(T)$ `replay` 载荷膨胀（C-10）**：同步清理 `control/flow.py:36-40,73-74`、`shared/selection.py:314,335` 与 `shared/calls.py:81-83`；
   - **同纳秒不动点排空与显式事件租约（C-11, F10）**：在虚拟时刻 $t$，必须先完整排空所有到期事件、零延迟级联事件并提交全部同纳秒内部通知与到达，**最后**才向原生控制公开回复；`PendingReturn`（`session.cpp:82-89`）、未消费 `observation`（`native.cpp:543-552`）、通信未配对端点、流前沿与在途状态均持有显式保活租约，彻底消除对 `tails_` 的巧合依赖；`KvPool` 以 `O(pages)` 位图先全查后原子提交/释放；
   - **轮询悬崖裕度（F11）**：统一单一有符号定义 `margin_ns = poll_ns - ready_ns`，覆盖 `input`、`completed` 与 PD 就绪通知全部非阻塞门控，记录正/负侧最紧裕度、所属 `poll_action_id` 与未决计数（关闭时走零开销空路径）。

6. **无锁探针、有界仿射时钟区间与三模式真值物理隔离（采纳 C-01 + C-02 + F13–F15）**
   - **C++ 探针安全与无锁化（F13）**：`dlsym` 在调用解析器与构造 `string_view` 前先判空 `name`；以每线程有界块缓冲 + 单一后台/收尾写线程（带 `EINTR` 重试与显式 `lost_records` 失格标记）替代全局 `samples_mutex` 与裸同步 `write()`；移除侵入式 `dumper.patch` 重编 `libnpu_profiler.so` 与 `perf_event_open`，宿主 CPU 服务耗时采用 `CLOCK_THREAD_CPUTIME_ID` 扣除显式同步等待/拷贝；CANN 二进制切片改用严格头部/版本/范围校验，禁止 `len % size` 盲切；
   - **分段仿射时钟误差区间与专化分级（F14）**：主机与设备时钟统一采用周期括号采样 `{clock_domain, epoch, counter, raw_lo_ns, raw_hi_ns}` 分段仿射校准，输出严格上下界区间并禁止超窗外推；编译特化监控覆盖 Triton 与昇腾 ACLNN/ATB/HCCL 并诚实标注 `observed / inferred / unavailable`；
   - **三模式严格职责隔离，捍卫盲测真值纯净度（调和 C-02 与 F15）**：
     1. `structure`：采集因果结构图，生成确定性语义 `ActionId = (namespace, profile_site, role, member_progress_vector, parent_slot, occurrence)`；
     2. `timing`：无重度 Profiler 采集算子/通信/宿主耗时，按精确 `ActionId` + 签名与输入几何校验 join（**严禁按调用计数序号 `action_seq` 盲配**）；
     3. `latency-only`（**专供 `verify autonomous` 盲测真值**）：**必须保持 `LD_PRELOAD=""` 且零 Flow/Tensor 拦截**以防污染真值，仅在请求入口/首尾 token 出口做极轻打点，并在被测窗口前后核验编译缓存/特化计数增量以拦截冷编译污染，且真值数据严禁流入拟合训练集！

7. **纯物理 `PrimitiveSignature` 与“满秩检验 + 物理域约束 + 单点精确锁定”诚实包络（综合 C-06 + F16–F18）**
   - **彻底剥离结构位置与切口名耦合（F16）**：`PrimitiveSignature` 仅由纯物理决定因子 `(category, operation, implementation, dtype, layout, engine, static_geometry)` 构成，配合 `WorkKey(hardware_domain, phase, topology_role, declared_axes)` 寻址成本；模板名、作用域路径与切口序号仅作为诊断 provenance 保存（无法拆分的复合宿主段显式注册为带物理作用域签名的受控复合宿主原语）；
   - **精确物理特征几何（F16, F19）**：因果注意力配对数严格统一为 $q(c + (q+1)/2)$ 并保留页/掩码几何特征；MoE 通信剔除 `peer == rank` 自环行数并同时提取总行数与瓶颈 `max_peer_rows`；异步搬运提取显式字节数（严格区分 `0` 字节与未知）；
   - **解开选型四重死锁且不引入高危 C++ 高维精确凸包（调和 C-06 与 F17）**：
     1. 移除折线对称零偏差一票否决，采用合理相对误差容差与非负单调回归（允许合法 `x = 0` 与零截距/零次要斜率，跨语言求值用黄金向量锁死相同整数纳秒输出）；
     2. 独立验证外折严格按**独立计时尝试（timing attempt）**分组（绝不因共享 `template_origin` 塌缩），多轴线性模型要求有效自由度样本数充足（每折至少 $d + 1$ 个支撑点、总样本 $n \ge d + 2$）并通过 **拟合期 QR/SVD 设计矩阵满秩与条件数检验 + 显式物理域不等式约束（如 $q \le k$、$\text{sum} \le B \cdot \max$）**，从源头拦截共线对角线 `(0,0),(10,10)` 伪装成二维矩形的联合外推，同时避免在 C++ 运行时手写易溢出的任意维精确有理数 `ConvexHull`；
     3. **绝对封死空包络后门**：仅真正零动态轴的恒定 `0D` 原语允许 `bounds = {}`；凡携带动态规模轴但样本退化（单点或秩缺平底）的工作，一律锁定为精确观测点集或已证实的一维闭区间 `[v, v]`，越界必须诚实报告 `outside_sample_ranges`！

8. **四级不可变清单双库构建、全向量零重放直驱探针与三柱验证契约（采纳 C-12 + C-13 + F19–F22）**
   - **声明式 CAS 构建与优雅中断恢复（C-12, F12, F20）**：在 `host/libraries/` 明确分离 `CaptureManifest`、`StructureManifest`、`PerformanceManifest` 与 `ReleaseBundle`（全因子缓存键覆盖步骤版本、输入摘要、ABI、共享契约、引擎二进制摘要与规范选项，`fsync` 后原子硬链接发布）；将全仓三处容器超时入口（`prediction.py:138`、`capture.py:107`、`docker.py:61`）统一从 `--signal=KILL` 改为 `--kill-after=5s --signal=TERM` 配合事务锁与孤儿容器回收；
   - **携带完整成员向量的零重放直驱采集（C-13, F19）**：缺口需求完整保留成员长度与页几何向量（严禁从 4 个标量矩逆向猜解序列长度！）；构建三类正交采集器：① 已初始化无模型分配器微探针（穷举 `pages.free` 空/非空池与 `RadixCache` 分支）；② 正交微流锚点全图采集；③ 按 `(hardware_world, model_shard, attention_backend)` 跨步、跨对称 rank 常驻复用的算子/通信直驱批探针（清除 `dense_worker` 封锁、异常中断 `AttentionReturned` 与 `__new__` 拼装）；诚实限定 `single_device` 仅用于单分片本地算子与高层控制采集；
   - **三柱验证与已构建 Release `<5s` 确定性自检门（F21, F22）**：保留并加固 ① `verify source`（SDK 对账 + SymPy 精确有理数时钟认证 + 独立粗化分区校验 + 局部探针独立物理读回核验）、② `verify structure`（全图语义/状态/通信等价）、③ `verify autonomous`（前置 `PredictionSeal` + 纯净 `latency-only` 真值 + 轮询悬崖裕度披露），外加诚实区分 `static_declared / nominal_dry_run_visited / modeled` 三种覆盖口径的 `verify envelope`；统一通过 CTest 与单一 CLI 自检入口对已编译 Release 执行 `<2s` C++ / `<5s` 全仓纯 CPU 契约自检。

---

## 二、`global-blueprint.md` 强制章节结构要求

`builder-codex` 编纂的 `/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md` 必须自包含、结构严密、无省略号，按以下七章展开：

1. **第一章：顶层架构公理与全仓数据流全景**（控制/结构/性能三层正交解耦模型与核心不变量）
2. **第二章：全仓 357+ 跟踪文件逐模块去留与职责重划总表**（精确到文件组/目标、`Keep & Purify` / `Merge & Rewrite` / `Delete` 及消费者迁移闭环，零漏项）
3. **第三章：跨语言基础契约、规范化摘要与原子粗图/粗化公理（Stage 1 详细设计契约）**
4. **第四章：五层参数化模板、`src/shared/` 双真源与无黑魔法框架结构降维（Stage 2 详细设计契约）**
5. **第五章：单常驻仿真协议、资源状态位图、同纳秒不动点时间线与轮询裕度（Stage 3 详细设计契约）**
6. **第六章：无锁探针、分段仿射时钟区间、三模式隔离与纯物理签名性能建模（Stage 4 & Stage 5 详细设计契约）**
7. **第七章：四级清单声明式双库、零重放直驱采集、三柱验证与 `<5s` 自检体系（Stage 6 详细设计契约与 Stage 1–6 接口交接矩阵）**

---

## 三、Round-1 三方评审后的权威修正与补充裁决（Ruling 1–3 及 `MF-01..MF-12`）

经 `#26` `stages/stage-00/review-debate.md` 三方联合合议审计，`coordinator` 已签发具有同等强制契约效力的补充裁决书 [`stages/stage-00/rulings-r1.md`](./rulings-r1.md)，对上文 §一作出如下精确边界修正（凡与上文简述存在张力处，一律以 `rulings-r1.md` 为准）：
1. **Ruling 1（修正 §1.3 L24–29 粗化边界，`MF-03`）**：Stage 1 `GraphCoarsening` 仅执行与算子价格无关的可证无损约简——即（a）封闭可加的同通道紧邻 `Host` 段（保留零成本 `Order` 空隙），以及（b）经结构或 ABI 声明保证共享**同一有效释放时刻**的同物理原语多 kernel 段；外层同锚但内层释放时刻未经证明的异步段一律保留原始原子 `GraphWork` 节点，全链采用受检 `int64` 时间加法拒绝溢出。
2. **Ruling 2（修正 §1.1 L16 与 §1.8 L62 工具链与宿主 ABI，`MF-05`）**：严格区分两个运行时业务镜像（`prologue-sglang:ubuntu22.04` 与 `prologue-control:ubuntu22.04` 共享同基座）、固定离线构建/CPU 验证工具链环境（重定界 `docker/images/modeling/Dockerfile` 为 `--runtime runc --network none` 纯构建/验证工具链而非第 3 个运行时服务，继续全链裁撤每步派生容器的 `ModelingProcess`），以及目标 `prologue` Release ELF 的便携边界（移除 `OpenSSL::Crypto` 改用自包含 C++23 RFC 6234 `sha256` + 便携静态链接，满足 openEuler 22.03 `aarch64` `glibc 2.34` 符号与本机直跑 smoke）。
3. **Ruling 3（澄清 §1.6 L48 `timing` join 适用域，`MF-09`）**：已携带独立 `(WorkKey, PrimitiveSignature, dynamic_axes_geometry, duration)` 的直驱/原子计时样本直接入库，无需 `ActionId`/`LayoutId` join；精确 `ActionId` 见证 join 仅适用于确实依赖结构对应的跨记录/复合宿主样本，缺证或空成员错位一律硬拒绝。
4. **其余 `MF-01, 02, 04, 06, 07, 08, 10, 11, 12` 与 `SI-01..SI-06`、`NH-01..NH-02`**：包括 Stage 5 统一同批切换 `cost_families.json` 与 `nlohmann::json` 退场（`MF-01`）、保留非回放 `WorkEvidence` 与顶层 Torch 导入隔离（`MF-02`）、`ActionLayout` 命名空间与 `InterfaceId` 因果可达编码（`MF-04`）、常驻协议/`KvPool` `DeferredSorted`/零配额载体冻结（`MF-06`）、`(clock_domain, epoch)` 键与对偶/极值外界证书（`MF-07`）、受检 `int64` 特征与批级因果 Attention $P = \sum_i [q_i c_i + q_i(q_i+1)/2]$ 纠偏（`MF-08`）、`StructuralGap | CostGap` 双类缺口（`MF-10`）、前置 `PredictionSeal` 绑定与端点差异范围界定（`MF-11`）、以及无环四级 `ReleaseBundle` 摘要拓扑（`MF-12`），均按 [`rulings-r1.md`](./rulings-r1.md) 全量执行。

---

## 四、Round-2 聚焦复审后的 v2.1 定向微修补充（`rulings-r2.md`）

经 `#39` `stages/stage-00/review-debate-r2.md` 二轮复审，`coordinator` 签发 [`stages/stage-00/rulings-r2.md`](./rulings-r2.md) 锁定最后 4 处跨章微修：① `MF-03` 独立计价同 `WorkPoint` 闭合携带受检 `repeat_count >= 1` 守恒服务和；② `MF-04` `InterfaceId.causality` 覆盖全部可见边界有向可达对（含 `out->out` 等，对齐 `interface.cpp:48–61`）；③ `MF-06` 补齐 `cancelled/stalled` 可选 `poll_margins?` 与零配额 `status="gap"` 有界内联 `gaps?`；④ `MF-12` 采纳方案 A 为 `ReleaseBundle.release_id` 赋予独立域前缀 `"prologue.release.v2:"`（保留封闭 7 字段与黄金 SHA-256 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`）。
