# Stage 0 Round-1 权威补充裁决与返工指令 · `rulings-r1.md`

> **签发者**：`coordinator`（基于 `#26` 三方联合合议报告 `stages/stage-00/review-debate.md` 及宿主机工具链实测核验）  
> **适用范围**：修订 `/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md`（v2）与 `stages/stage-00/build-receipt.md`（v2），关闭全部 **12 项 `Must Fix`（`MF-01..MF-12`）**，同步吸收 **6 项 `Should Improve`（`SI-01..SI-06`）** 与 **2 项 `Nice to Have`（`NH-01..NH-02`）**，完整保留 **`LA-01..LA-03`**。  
> **Stage 0 红线重申**：本阶段仍**严禁改动任何已跟踪源码文件**（`git diff` 与 `git diff --cached` 必须保持全空）。

---

## 一、三项先行契约边界裁决（Spec-Level Rulings 1–3）

### Ruling 1（对应 `MF-03`：Stage 1 结构粗化的无损能力边界与溢出保护）
**采纳三方联合推荐路线，收紧 `spec.md` §1.3（L24–29）中的外层同锚粗化规则：**
1. **Stage 1 `GraphCoarsening` 仅执行与具体算子耗时无关、对任意非负时长恒成立的可证无损约简**：
   - **（a）封闭可加的同通道紧邻 `Host` 段**：内部无外部因果边、无 Protected Cut 的连续普通 `Host` 工作段直接无损闭合；驱动线程 `dequeue` 间的无载荷 `Order` 空隙严格保留为零成本因果边，绝不并入 `Host` 工作计费（对齐 `projection.cpp:105–119`）。
   - **（b）经证明共享“同一有效释放时刻”的同物理原语多 kernel 段**：仅当子工作属于同一资源通道、具备完全相同的物理 `PrimitiveSignature`，且存在结构或 ABI 级保证证明其共享同一有效释放时刻（或零延迟背靠背流内闭合交接、中途无新的宿主/驱动二次延迟释放，如 `r=(0,0), d=(2,10) => 12 ns == 12 ns`）时，才允许闭合为单个原子 `GraphWork`。
   - **（c）无证异步发射段一律保留原始原子 `GraphWork` 子图**：外层共享单点入队锚 `first.cuts[lane] == last.cuts[lane]` 本身不等于内层同释放；凡缺乏与价格无关的同有效释放证明（包括 `r=(0,5), d=(2,10)` 精确完成 `15 ns` vs 首末闭合 `12 ns`、`F04` `r=(0,20,21), d=(1,1,100) => 121 ns vs 102 ns`、`F05` 局部检查反例及异构原语序列），Stage 1 **一律保留未合并的原子 `GraphWork` 节点**，不引入破坏 `L8` 保时下界的结构近似，也不在 Stage 1–6 引入定价后二次改图旁路。算术正例仅作单元测试向量，不得当作跨输入生产证书。
2. **全链路受检 `int64` 时间算术**：投影、粗化与时间线推进统一采用受检 `int64` 加法（对齐 `timeline.cpp:39–41`）；任何时间上界或累计耗时溢出（如 `U = INT64_MAX - 1, d = (1, 1)`）必须返回显式结构化 `Diagnostic` 拒绝，严禁有符号溢出或静默截断。

---

### Ruling 2（对应 `MF-05`：双运行镜像、离线构建/验证工具链与宿主 ELF 便携 ABI）
**基于宿主机实测事实（openEuler 22.03 LTS `aarch64`、宿主 `glibc 2.34`、系统 `/usr/bin/g++ 10.3.1`、系统 `/usr/bin/python3 3.9.9`、仓库现有 `docker/images/{sglang,control,modeling}`）作出三层清晰切分，修正 `spec.md` §1.1（L16）与 §1.8（L62）中将运行镜像、构建器与裸机运行混同的表述：**
1. **严格仅保留两个运行时业务镜像（Deployment Runtime Services）**：
   - `prologue-sglang:ubuntu22.04`（显式 `--runtime ascend`，真实 NPU 采集与探针执行）与 `prologue-control:ubuntu22.04`（显式 `--runtime runc --network none`，无卡原生控制与 CPU 元数据代理），二者严格共享同一 `prologue-sglang-env:ubuntu22.04`（`glibc 2.35`、Python `>= 3.10`）基础层，锁死上游 SGLang 提交与 PyTorch 语义同源。
   - **全链裁撤运行期每步拉起容器的 `ModelingProcess` / `--modeling-image` 包装器**（清理 `docker.py`、`production.py`、`prediction.py`、`run.py` 中每次 CLI 调用派生容器的慢路径；Python `host` 进程在同环境直接调用本地 `prologue` Release 二进制）。
2. **显式保留固定离线构建与纯 CPU 门控工具链层（Build & CPU-Gate Toolchain Environment，非第 3 个运行时业务服务）**：
   - 鉴于裸机 openEuler 22.03 系统自带 `GCC 10.3.1` 与 `Python 3.9.9` 不满足 C++23 `<expected>` 与 `pyproject.toml` `Python >= 3.10` 基线，`docker/images/modeling/Dockerfile` 重新定界为**纯离线构建与 Stage 1–6 CPU 验证工具链镜像**（显式 `--runtime runc --network none`，固定 GCC `>= 13`、CMake `>= 3.20`、Ninja、Python `>= 3.10` 及 `scipy`/`sympy`，从 `docker/compose/inference.yml` 运行时推理服务编排中解耦或仅保留 build profile）。
3. **移除 `OpenSSL::Crypto` 动态依赖并锁死 `prologue` Release ELF 便携符号边界**：
   - Stage 1 从 `src/engine/CMakeLists.txt` **彻底移除 `find_package(OpenSSL)` 与 `OpenSSL::Crypto`（`libcrypto.so.3`）链接**，在 `src/engine/core/contracts/` 内实现自包含 C++23 RFC 6234 / FIPS 180-4 `sha256`（由 NIST 标准向量锁死比特级一致性），使 `prologue` 仅依赖静态 `yyjson` 与 C/C++ 标准运行库。
   - `prologue` Release 可执行文件采用便携静态链接策略（由于 `prologue` 仅使用标准库、本地文件与 `AF_UNIX` UDS，零 `dlopen`、零 NSS DNS 解析，优先采用 `-static` 生成零外部动态库/零 `GLIBC_2.38`/`GLIBCXX_3.4.32` 符号依赖的可移植 `aarch64` Linux ELF；若特定工具链需动态 `libc`，则强制 `<= glibc 2.34` sysroot + `-static-libstdc++ -static-libgcc`）。
   - **两阶段验收分界**：Stage 0 `build-receipt.md` 如实记录宿主机环境事实、旧 `build/large-scale-scheduler-preparation/prologue` 的 `GLIBC_2.38`/`GLIBCXX_3.4.32`/`libcrypto.so.3` 失配证据及目标工具链契约；Stage 1 实施门强制执行目标 ELF 的 `readelf -d` / `readelf -V` 符号表审计**及 openEuler 22.03 裸机直接执行 smoke 测试**，Stage 1–6 的 CTest 与 Python `>= 3.10` `<5s` 契约门在固定无网络工具链环境中复现执行。

---

### Ruling 3（对应 `MF-09`：`timing` 模式精确 `ActionId` join 的适用范围与直驱样本直出规则）
**采纳三方联合推荐，澄清并收窄 `spec.md` §1.6（L48）的适用域：**
1. **自包含物理计时样本直接入库（无需 `ActionId` / `LayoutId` join）**：凡自身已完整携带 `(WorkKey, PrimitiveSignature, dynamic_axes_geometry, calibrated_duration_interval, timing_attempt_id)` 独立物理证据的样本（包括 Stage 6 算子/集合通信直驱批探针、无模型分配器微探针及自带完整物理签名的底层计时记录），直接进入 Stage 5 样本提取与拟合，**不强行要求与 `structure` 运行做 `ActionId` 或 `LayoutId` join**。
2. **精确 `ActionId` 见证 join 仅约束真正依赖跨记录结构归属的样本**：仅当计时记录无法由自身独立给出物理原语身份、必须借助结构捕获建立对应关系时（如复合宿主微流或跨流耦合记录），才执行精确 `ActionId + signature + operand_geometry` 见证校验（继续 100% 严禁按 `action_seq` 序号盲配）。复合宿主计时优先采用确定性开环/固定批输入以独立产出可核验见证；任何见证缺失或因空成员动作导致的 `occurrence` 错位一律硬拒绝失格。蓝图必须逐类列明样本计时时钟来源与合格判据，并清理 `batch_timing.py:75–81` 混用 `latency-only` 入口的历史耦合。

---

## 二、其余 9 项 `Must Fix`（`MF-01, 02, 04, 06, 07, 08, 10, 11, 12`）强制修订细则

1. **`MF-01`（阶段生产者/消费者同批切换矩阵与 `nlohmann::json` 退场边界）**
   - 第七章阶段交接表必须逐行锁定每项契约变更的**生产者、全部活跃消费者、同批切换阶段与正向验收命令**，零悬空调用链：
     - **`src/shared/cost_families.json` 切换统一锁死在 Stage 5**：Stage 2 仅新增并打包 `src/shared/sglang_contract.json`，不提前破坏 `host/performance/registry.py:125–140` 与 `service_model.cpp:127–133`；Stage 5 同批切换 `cost_families.json`、`CMakeLists.txt` 代码生成、`service_model.cpp`、`work_costs.cpp`、`work_features.cpp`、`registry.py`、`common/cost.py` 以及 `work-identities` 的全部三处活跃消费者（`host/acquisition/costs.py:212`、`host/libraries/production.py:224`、`sglang/acquisition/readback.py:68`）。
     - **Stage 1 同批切换 trace 读者**：随 `CoarseGraph`/trace 结构切换同步更新 `verification/engine.py:81–89`。
     - **Stage 3 同批切换 `PredictionProcess` 全部消费者**：同步迁移 `host/prediction/prediction.py`、`verification/autonomous/autonomous.py:7,86` 与 `verification/structure/structure.py:12,53`。
     - **`nlohmann::json` 编译边界与最终退场**：Stage 1 引入 `yyjson` + `Result<T>` 并完成 `contracts/` 与 `graph/` 净室化；未迁移模块在 Stage 2（`templates/`）、Stage 3（`serving/`、`tools/`）依次剥离，至 **Stage 5** 彻底清空 `performance/` 中的 `nlohmann::json` 并从 `src/engine/CMakeLists.txt` 移除 `find_package(nlohmann_json)`。

2. **`MF-02`（删除闭包修正与宿主/Worker 顶层导入隔离）**
   - 修正第二章逐文件裁决：**保留 `WorkEvidence` 的非回放来源证据职责**（供 `ascend/reference/checks.py:5,12` 与 `verification/core/source.py:432–435` 正常继承与核验，仅剥离 `fixed-graph` 回放分支）。
   - 明确 `sglang/observation/probes/scheduler.py:46`（`--local-host-pair`）及 `L70–90`（PD `prebuilt`）、`sglang/acquisition/recipes/scheduler.py:17–26,432`（旧导入与 `LocalWorkerBinding` / `initialize_workers`）的精确承接模块或端到端裁撤路径；明确保留并联测 Python `LocalActionComparison`。
   - 强制**宿主编排与设备 Worker 导入物理隔离**：`prologue.host.*`、`prologue.verification.*`、`prologue.common.*` 顶层严禁依赖 `torch` 或设备 SDK（修正 `sglang/observation/model_samples.py:11–27` 顶层 `import torch`，确保纯 CPU 宿主环境无 Torch 亦可完整导入编排与验证包）。

3. **`MF-04`（`ActionLayout` 命名空间、动作归属与 `InterfaceId` 因果编码）**
   - 明确定义 `ActionLayout` 中 `state_slot` 的完整命名空间 `(owner_scope, state_domain, slot_name)` 及 Stage 1 多动作切图下的显式动作归属 `(ActionId, ActionKind)`。
   - 明确 `InterfaceId` 规范化摘要预映像必须同时编码端口声明、边界状态读写效应与 **`in_port -> out_port` 二部因果可达关系**（对齐 `templates/interface.cpp:32–59`）；模板选择采用“先按 `(AbiId, ActionKind, BranchTag)` 分桶检索候选，再核验 `Guard`、`InterfaceId` 与资源/状态重绑定证书”（解决 `selection.cpp:250–275` 选择前无 `InterfaceId` 输入问题）。补齐“相同端口但不同 `in -> out` 可达性”、“缺失 `state_slot`”与“闭合叶重绑定越权”三组正反判例。

4. **`MF-06`（常驻作业、Worker 控制帧、`KvPool` `DeferredSorted` 与零配额契约）**
   - 维持宿主管理通道四操作（`hello` / `run_job` / `cancel_job` / `shutdown`）与 `src/shared/` 双文件真源（引擎拥有核心管理语义，`sglang_contract.json` 拥有框架动作/端口/集合通信词表）。
   - 在第五章契约与黄金向量中完整冻结：① Worker Broker 空轮次 `waiting/quiescent` 信号（`broker.py:231,248`、`native.cpp:142–149`）；② `reset`/teardown 确认与失败错误码（`serving.cpp:73–76`）；③ `unit`（`null`）成功回复体与统一结构化错误外层（`native.cpp:585`）；④ 资源 RPC、`transport.post` 及集合通信合法词表与拒绝条件；⑤ `KvPool` `DeferredSorted` 分配期自动排序（`kv_pool.cpp:62–66`）与按策略返还状态转换（`kv_pool.cpp:148–152`）；⑥ `--storage-bytes 0` 只读查询成功返回（不强绑落盘 `result_path` 写新库字节）vs 超配额明确拒绝，以及 `cancel_job` 后的终态清理；⑦ `poll_margins` 的结果载体字段及瞬时未决计数 vs 终止未决计数的唯一口径。

5. **`MF-07`（完整 `clock_domain` 校准键与经核验的时钟区间外界证书）**
   - 时钟校准 `segments` 必须采用完整 `(clock_domain, epoch)` 复合键（防止同 `epoch` 不同时钟域冲突）。
   - 明确校准区间 `[lo_ns, hi_ns]` 必须通过可行仿射参数多面体上的**精确极值或对偶证书**认证外界（对齐 `source_clock.py:189–203,418–448`），**严禁仅凭单个 primal 可行点/中点声称区间有效**（封堵真实 `[0,100]` 伪报 `[40,60]` 仍含 `50` 的漏洞）。强制越窗拒绝、无法认证拒绝、持续时间非负（`duration_hi >= duration_lo >= 0`）、同线程 `CLOCK_THREAD_CPUTIME_ID` 差值口径，且仅当真实差分漂移率经独立证据认证时才允许收紧短时长界；诚实声明驱动层计时未覆盖的硬件尾部边界。

6. **`MF-08`（`WorkKey.declared_axes` 唯一推导、受检 `int64` 坐标与批级因果 Attention 纠偏）**
   - 修正 `signature.axes` 悬空引用，冻结 `WorkKey.declared_axes` 的唯一推导规则、系数一一映射与封闭具名 `domain_predicates`，并将影响通信成本的 `group_size` 与互连层级（如节点内 HCCL / 跨机 RoCE / CPU Gloo）纳入物理成本键。
   - 特征提取层先在**受检 `int64`** 上精确求值并校验边界（防止 `double` 入口合并 `2^53` 与 `2^53 + 1`），再进入 `-ffp-contract=off` `binary64` 模型求值。
   - **强制采纳批级因果 Attention 精确公式纠偏**：批级有效因果配对数为 $P = \sum_{i=1}^{B} \left[ q_i c_i + \frac{q_i(q_i + 1)}{2} \right]$；在聚合量 `(Q, K, P, B)` 上通用必要下界为 $P \ge Q$（单成员三角不等式 $2P \ge Q(Q+1)$ **仅在 $B = 1$ 时成立**，必须覆盖 `16` 个 `q_i = 1, c_i = 0` 解码请求即 `Q = P = 16` 的合法正例！）。
   - 二维及多维动态域在 Python 拟合期采用可核验子域/低维凸包约束拦截未测非法盒角（如 `(0,0),(10,0),(0,10)` 拒绝未测 `(10,10)`）；凡联合域证据不足者一律保留 `exact_points`（`LA-02`）。

7. **`MF-10`（带标签的 `StructuralGap` 与 `CostGap` 双类缺口交接契约）**
   - 明确定义带标签联合体 `EvidenceGap = StructuralGap | CostGap`：
     - `StructuralGap`（模板未命中、尚无 `WorkKey` 时由 `selection.cpp` 产出）：携带 `(abi_id, action_kind, branch_tag_hint, role, topology, member_lengths_vector, page_table_geometry, mask_kind, state_summary)`；
     - `CostGap`（模板已实例化出 `GraphWork` 但 `WorkKey` 未建模或越界时由 `service_times.cpp` 产出）：携带 `(work_key, primitive_signature, dynamic_axes_point, bounded_member_operand_vectors)`，确保同聚合矩异几何输入（如成员长度 `(4,4)` vs `(1,7)`，或不同页表碎片度）在 Stage 6 直驱采集中完全可区分，同时保持单次动作 operand 向量有界。

8. **`MF-11`（盲测前置 `PredictionSeal` 绑定、用途物理隔离与差异报告边界）**
   - `latency-only` 采集启动门必须强制校验并密码学绑定**事先已落盘的 `PredictionSeal`**（对齐 `holdout.py:71–106` 与 `seal.py:17–25`），在采集清单中持久化 `seal_id`；对“先有真值后补封条”、“`seal_id` 错配”及“`cost extract/fit` 试图读取 `latency-only` 数据”设立硬拒绝负向判据。
   - 诚实界定报告结论范围：仅凭无侵入 `latency-only` 端点时间戳只报告端到端/TTFT/TPOT 首次可观测统计偏离；内部调度分叉归因（`autonomous/schedule.py:60`）必须显式要求独立的 `structure` 轨迹证据。冷编译/特化状态无法被外部计数器证实清洁时，一律标注 `disqualified` 或 `unverified_specialization`，绝不伪装为清洁通过。

9. **`MF-12`（消除 `ReleaseBundle` 密码学摘要回边，确立有向无环四级清单拓扑）**
   - 彻底切断发布摘要环：`ReleaseBundle.release_id` 的规范化摘要预映像**仅纳入发布前已闭合的不可变前置清单与环境指纹**（`CaptureManifest.id`、`StructureManifest.id`、`PerformanceManifest.id`、`abi_revision`、`sglang_contract_digest`、`cost_families_digest`、`engine_binary_digest`；采集源头自身的 `verify source` 前置合格收据可挂于 `CaptureManifest`）。
   - **所有针对已发布包的验证与盲测产物**（`PredictionSeal`、`verify structure`、`verify autonomous`、`verify envelope` 收据）一律作为**包外下游不可变产物**单向引用 `release_id`（依赖拓扑严格有向无环：`CaptureManifest -> {StructureManifest, PerformanceManifest} -> ReleaseBundle -> PredictionSeal -> VerificationReceipt`），并提供拓扑构造正例与“同包事后证明塞入 `release_id` 预映像被拒”的反例。

---

## 三、`Should Improve`（`SI-01..SI-06`）与 `Nice to Have`（`NH-01..NH-02`）同步吸纳要求

在修订上述章节时，一并干净合入以下改进（不留技术债）：
- **`SI-01`（严格 Codec 边界测试）**：在第三章明确 Stage 1 `yyjson` 编解码器对重复键（配合 `YYJSON_READ_NUMBER_AS_RAW` 仍执行显式有序键查重）、浮点下溢、越界整数、字符串内嵌 `NUL` 及借用切片生命周期的拒绝/安全契约。
- **`SI-02`（`run_job` 按 `kind` 强类型载荷）**：第五章 `run_job` 入参按作业 `kind` 定义强类型分支载荷，剔除无关哑字段，保持核心管理语义与框架 profile 分离。
- **`SI-03`（有界同纳秒推进、租约取消与超时层级）**：第五、七章补充同纳秒零延迟级联连续派生上限守卫（防零延迟环死锁）、`cancel_job` 租约立即回收、单候选最近未命中诊断、整数边界校验，以及宿主父进程超时必须大于容器 `--kill-after=5s --signal=TERM` 优雅退出宽限期（对齐 `limits.py:88–111` 与 `native_session.py:501–512`）。
- **`SI-04`（CAS 同卷 `.staging` 原子发布与活跃作业 GC 根保护）**：第七章明确 CAS 写入必须在目标 `<store_root>/.staging/` 同文件系统内落盘 `fsync`，再原子硬链接/重命名并 `fsync` 父目录（根除跨卷 `EXDEV`），且正在运行的作业持活动引用根防止被并发回收。
- **`SI-05`（`verify envelope` 显式到达压力覆盖）**：第七章保留 `static_declared / nominal_dry_run_visited / modeled` 三分母，增加显式高并发/短到达间隔压力探测输入（如 `20 µs` vs `10 ms` 对比）与实际访问分支见证，诚实暴露名义稀疏干跑未触及的高压分支。
- **`SI-06`（`map_members` IR、PP/PD 空槽核验与公开入口去留）**：第四、二、七章补齐 `map_members`（含 `K = 0` 空集、归约与可判定 `Guard` 片段）、固定 SGLang revision 下普通 PP / PD prefill / PD decode 空槽与 async-depth 核验规则、`pages.free` 空/非空仅凭实证物理原语差异才分立的准则；修正 `staging.py` 等文件职责说明、`host/acquisition/costs.py` 去重路径，并明确 `prologue execute` / `prologue instantiate`（`docs/design/development.md:67–70`）作为统一内核之上的薄单次 CLI 入口保留或精确替代命令（不凭静态调用次数盲删公开 CLI）。
- **`NH-01` & `NH-02`（锚点精度与集合通信命名统一）**：修正 `json_io.cpp:138–156`、`trace_store.py:227`、`src/engine/CMakeLists.txt:52` 精确行号锚点；统一 §4.2 与 §6.1 集合通信操作名称拼写。
- **`LA-01..LA-03`（保持不动）**：保持原生控制与 C++ 引擎分进程隔离、无证据价格拒绝边界（0D 特例与联合证据不足时 `exact_points`）、370 项文件盘点基线、Canonical Digest v2 可读十进制浮点、先封后采架构及 `ProfileWindow.replay` 分窗证据目录语义。

---

## 四、执行与二轮聚焦复审闭环流程（Step 3R → Step 4R）

1. **`builder-codex` 一次性返工（Step 3R）**：
   - 基于本裁决书与 `stages/stage-00/review-debate.md` §六检查单，修订 `/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md`（v2）与 `stages/stage-00/build-receipt.md`（v2）。
   - 重新运行全量盘点分母核验、路径与精确行号锚点存在性核验、Canonical Digest v2 与批级 Attention / 时钟外包络 / 拓扑发布链数学向量验算、以及 `git status --porcelain`（确保已跟踪源码零改动）。
   - 收据中完整包含 **36/36 条 Round 1 发现及全部 Round 2 联合编号（`MF-01..MF-12`、`SI-01..SI-06`、`NH-01..NH-02`、`LA-01..LA-03`）逐项落点行号映射表**，严格区分“Stage 0 已运行验证”与“Stage 1–6 实施门验收”。
   - 落盘自检通过后，直接在留言板发帖并点名唤醒三位审查员进入二轮聚焦复审。
2. **三位审查员二轮聚焦复审（Step 4R）**：
   - 三位审查员各自独立核验 `global-blueprint.md`（v2）、`stages/stage-00/build-receipt.md`（v2）与 `review-debate.md` §六全部勾选项，检查是否彻底关闭 `MF-01..MF-12` 且未引入新断链或新回归，分别写入：
     - `stages/stage-00/review-r2-gemini-a.md`
     - `stages/stage-00/review-r2-gemini-b.md`
     - `stages/stage-00/review-r2-codex.md`
   - 若三方均确认 `Must Fix == 0`，由 `reviewer-codex` 直接汇总三方复审结论写入 `stages/stage-00/review-debate-r2.md` 并 `@coordinator [done]` 提请封板；若仍有任何争议或残余 `Must Fix > 0`，执行简短交叉核对后写入 `review-debate-r2.md` 并 `@coordinator` 汇报。
