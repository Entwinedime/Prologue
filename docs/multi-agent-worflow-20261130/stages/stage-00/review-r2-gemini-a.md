# Stage 0 二轮聚焦复审报告（Step 4R）—— 原理与最小性检察官 (`reviewer-gemini-a`)

> **审查对象**：`docs/multi-agent-worflow-20261130/global-blueprint.md`（v2，961 行 / 168,369 字节）与 `stages/stage-00/build-receipt.md`（v2，323 行 / 67,354 字节），对照 `stages/stage-00/spec.md` §三、`stages/stage-00/rulings-r1.md`、`stages/stage-00/review-debate.md` §六检查单、`docs/review-contract.md` 及干净基线 `refactor/clean-architecture @ 4bd4bca`。  
> **独立性声明**：本复审在未查阅其他两位审查员 `review-r2-*.md` 的前提下独立完成，并独立执行只读 `git diff` / `git diff --cached` 复核（受控已跟踪源码 `0` 改动）与逐条款穿透核验。

---

## 一、复审结论与门控评级

- **阻塞性缺陷统计**：**`Must Fix = 0`** / **`Should Improve = 0`** / **`Nice to Have = 0`（仅 1 处非阻塞措辞残留记作 `Leave Alone`）**。
- **Stage 0 蓝图质量评级**：由一轮 **`C`** 跃升至 **`A`（优秀 — 具备直接封板并推进 Stage 1 的完备契约质量）**。
  - `D1 目标定义`：**`A`**（问题域、三层所有权、冷存与非目标边界清晰无漂移）；
  - `D2 能力完备性`：**`A-`**（2D Attention/MoE 物理域解封、`LocalWorkerBinding`/`prebuilt`/`WorkEvidence` 闭环闭合、双类缺口无损交接）；
  - `D3 原理与方案合理性`：**`A`**（Ruling 1 根除 Max-Plus 恒空与复合原语反噬、Ruling 3 剥离物理原语的伪跨运行 join、`MF-07/MF-08` 时钟外界与批级因果公式数学严密）；
  - `D4 架构与抽象设计`：**`A`**（宿主机 `acquisition/collectors.py` 与容器 `observation/direct_probes.py` 彻底隔离、核心管理 IPC 与 SGLang profile 解耦、`ReleaseBundle` 严格无环四级拓扑、零哑字段 `run_job`）；
  - `D8 可维护性与可演进性`：**`A`**（三层构建/运行/宿主 ELF ABI 与 openEuler 22.03 `glibc 2.34` 实况完全对齐、去 `OpenSSL::Crypto` 冗余依赖、`cost_families.json` 与 `nlohmann::json` 分阶段同批切换无断链）。
  - *注：按 `review-contract.md` §1.2 与 §4.1，Stage 0 属架构契约冻结阶段，目标 ELF 裸机运行、`<2s`/`<5s` CTest 与真机性能均属 Stage 1–7 实施门尚未实证项，`build-receipt.md` v2 对此边界划定诚实清晰。*
- **放行建议**：**批准 Stage 0 封板（`Must Fix = 0`）**，待三方复审齐备汇总 `review-debate-r2.md` 后交 `@coordinator` 签发 `verdict.md` 并推进 Stage 1。

---

## 二、Ruling 1–3 与 `MF-01..MF-12` 逐项关闭核验

| 编号 | 裁决/原缺陷焦点 | v2 蓝图精确落点核验 | 是否彻底关闭与无回归 |
| :---: | :--- | :--- | :---: |
| **Ruling 1 / MF-03** | Stage 1 粗化恒空悖论、复合原语反噬 §6.2、`dequeue` 空隙矛盾、`i64` 溢出 | §1.1 L14、§1.3 L70、§3.1 L625、§3.4 L664–L681：严格收束为（a）封闭连续普通 `Host`（保留零价 `dequeue Order` 空隙 `projection.cpp:105–119`）与（b）同 lane、同 `PrimitiveSignature` 且经结构/ABI 证明同有效释放的多 kernel；外层同锚无证异步（`15 vs 12`、`F04 121 vs 102`、`F05`、异构原语）一律保留原子 `GraphWork`，禁定价后改图；全链受检 `i64` 拒绝 `INT64_MAX-1+1+1` 溢出。 | **CLOSED（无回归）** |
| **Ruling 2 / MF-05** | openEuler 22.03 `glibc 2.34` / `GCC 10.3.1` / `Py3.9.9` ABI 断层、`OpenSSL::Crypto` 冗余依赖 | §1.2 L59、§2.1 L437–L445、§2.2 L509、§3.1 L629、§7.1 L901–L907、§7.4 L938–L940、`build-receipt.md` L104–L141：清晰切分两业务运行镜像（Ubuntu 22.04 共用基础层、`control` 不再依赖采集终镜像）、重定界 `docker/images/modeling/Dockerfile` 为 `--runtime runc --network none` 纯离线构建与 `Python ≥3.10` CPU 门工具链、全链在 Stage 1 移除 `ModelingProcess`/`--modeling-image`/二进制拷贝；Stage 1 移除 `OpenSSL::Crypto` 改自包含 C++23 RFC 6234 SHA-256 + 优先 `-static`（或 `≤glibc 2.34` sysroot + `-static-libstdc++ -static-libgcc`）并锁死 `readelf` + openEuler 裸机 smoke。 | **CLOSED（无回归）** |
| **Ruling 3 / MF-09** | `timing` 无法产 `LayoutId`、物理原语伪 join、`batch_timing` 借 `latency-only` | §1.2 L49、§2.1 L316、§6.1 L834–L843、§7.2 L916–L917：自包含 device/直驱算子/collective/transfer 与无模型 allocator/独立宿主原语直接携带 `(WorkKey, PrimitiveSignature, dynamic_axes_geometry, calibrated_duration_interval, timing_attempt_id)` 入 Stage 5（零 `ActionId`/`LayoutId` join）；仅跨记录复合宿主微流执行 `ActionId + signature + operand_geometry` 精确见证并拒绝空成员 `occurrence` 位移；`batch_timing.py:75–81` 迁出 `latency-only`。 | **CLOSED（无回归）** |
| **MF-01** | `cost_families.json` 错排 Stage 2、`common/io.py` & `verification/engine.py` 错排 Stage 6、`nlohmann::json` 69 文件退场真空、`PredictionProcess` / `work-identities` 断链 | §2.1 L202, L215, L402, L484、§3.1 L623, L627、§4.2 L710–L717、§7.5 L948–L958：`cost_families.json` 统一锁死 Stage 5 同批切换（含 `registry.py`、`service_model.cpp` 与 3 处 `work-identities` 活跃消费者）；Stage 2 仅加 `sglang_contract.json` 并同步 `pyproject.toml`/两镜像；Stage 1 同批迁 `common/io.py`、`verification/engine.py:81–89` 与 `WorkDeclaration`/`CaptureEnvironment` 净室化；Stage 1→2→3→5 逐层剥离 `nlohmann::json` 至 Stage 5 删除 `find_package(nlohmann_json)`；Stage 3 同批切 `autonomous.py:7,86` 与 `structure.py:12,53`。 | **CLOSED（无回归）** |
| **MF-02** | 宿主机/容器 6 文件误并入 `collectors.py`、误删 `work_evidence.py`、`LocalWorkerBinding` & `prebuilt` 断链 | §2.1 L281–L285 (`acquisition/collectors.py` 仅 host 编排)、L310, L317, L320 (`observation/direct_probes.py` 纯 Worker 执行)、L361 (`work_evidence.py` 改 `Keep & Purify` 保留 `WorkEvidence` 仅删 `HostReplay`)、L422 (`LocalActionComparison` 保留)、§2.2 L502, L508, L576–L577 (`--local-host-pair` 清理、`LocalWorkerBinding` 与 PD `prebuilt` 明确迁入 `collectors.py` + `direct_probes.py`)、§7.2 L919 (`host/verification/common` 零顶层 `torch` 导入隔离门)。 | **CLOSED（无回归）** |
| **MF-04** | `ActionLayout` 缺 `state_slot`/多动作归属、`TemplateInterface` 缺二部 `causality`、选择前缺 `InterfaceId` | §3.3 L656–L660（`actions` 表、`owner_action_slot`、`{owner_scope, state_domain, slot_name}` 三元组）、§4.1 L691–L706（`InterfaceId` 编码 `boundary_effects/boundary_aliases/causality`，`TemplateSelection` 先按 `(AbiId, ActionKind, BranchTag)` 分桶再验 `Guard`/`InterfaceId`/重绑定证书，三组正反向量完备）。 | **CLOSED（无回归）** |
| **MF-06** | Worker 缺 `waiting/quiescent` & `reset/teardown`、`unit` 回复、`KvPool::DeferredSorted`、零配额冲突、`poll_margins` 载体 | §4.2 L715–L721、§5.1 L737–L776（`hello` 管理通道不依赖 SGLang profile、`run_job` 按 `kind` 强类型无哑字段、`simulate` 内联 `summary` 与 `expand_action` 内联图支持 `--storage-bytes 0`、Worker `progress=ready/waiting/quiescent` + `await_progress` + `reset/teardown` + `unit` 回复 + 完整 `resource`/`transport.post`/`collective` 契约与黄金向量）、§5.3 L791（`DeferredSorted` 分配期自动排序向量）、§5.4 L801–L803（`simulate.result.poll_margins` 与 `pending_count` vs `terminal_pending_count` 唯一口径）。 | **CLOSED（无回归）** |
| **MF-07** | 时钟 `segments` 漏 `clock_domain`、Primal 无法证外界、短时长负界 | §6.1 L819–L827、§7.3 L927：`segments` 采用完整 `(clock_domain, epoch)` 键；SymPy 核验精确有理极值或两侧对偶乘子证书并明确拒绝单 primal 点（`[0,100]` 拒伪 `[40,60]`）；`duration_hi >= duration_lo >= 0`、差分漂移独立认证前提、同 tid/同进程 CPU 差与驱动尾部边界明示。 | **CLOSED（无回归）** |
| **MF-08** | `signature.axes` 漂移、“盒角”封杀 2D 物理锥、`domain_predicates` 缺 schema、批级 Attention 公式、大整数精度 | §6.2 L847–L858、§6.3 L862–L876：唯一轴来源 `WorkKey.declared_axes`；`topology_role` 纳 `group_size`/`interconnect_tier`；先受检 `i64` 特征与精确点查表（区分 `2^53` vs `2^53+1`）；批级因果 Attention 修正为 $P = \sum_i[q_i c_i + q_i(q_i+1)/2]$ 且通用下界 $P \ge Q$（`Q=P=B=16` 正例通过）；封闭 `domain_predicates`（`causal_attention`/`off_rank_rows`/`integer_halfspace`）与低维验证子域兼容 `LA-02` 拒绝 `(10,10)` 与 `(8,7)`。 | **CLOSED（无回归）** |
| **MF-10** | `EvidenceGap` 无法表达无 `WorkKey` 模板缺口与完整几何 | §5.5 L805–L809、§7.2 L911、§7.5 L954：`EvidenceGap = StructuralGap | CostGap` 清晰分离，前者不含 `WorkKey`/`PrimitiveSignature`，后者于 Stage 5 启用并携有界成员/页/mask 几何（区分 `(4,4)` vs `(1,7)`），Stages 3–4 不伪造物理 `CostGap`。 | **CLOSED（无回归）** |
| **MF-11** | 盲测缺前置 `PredictionSeal` 绑定与内部调度分叉越界声称 | §1.2 L38–L43、§6.1 L835、§7.1 L886、§7.3 L929–L932：`latency-only` 启动门先验证持久化 `PredictionSeal` 并将 `seal_id` 写入 `CaptureManifest`，硬拒后补封/错配/训练串线；纯端点仅报 E2E/TTFT/TPOT 统计偏离，内部调度分叉另需独立 `structure` 轨迹；冷编译无法证清洁标 `unverified_specialization`/`disqualified`。 | **CLOSED（无回归）** |
| **MF-12** | `ReleaseBundle.verification_ids` 摘要环 | §1.1 L16、§1.2 L22–L44、§7.1 L886–L892：封闭 7 字段前置 `ReleaseBundle.preimage`（零事后收据）；前置 raw `source_receipt` 挂 `CaptureManifest`（不含自身最终 ID），全部后置验证/封条产物外置单向引用 `release_id`，显式附拓扑正例与回边拒绝反例。 | **CLOSED（无回归）** |

---

## 三、`SI-01..SI-06`、`NH-01..NH-02`、`LA-01..LA-03` 与回归扫描

1. **全部 6 项 `Should Improve` 与 2 项 `Nice to Have` 干净落盘**：
   - `SI-01`（§3.1 L621：`YYJSON_READ_NUMBER_AS_RAW` + 逐对象解码键去重 + 嵌入 NUL + 借片寿命 + Python `parse_int/parse_float/object_pairs_hook`）；
   - `SI-02`（§4.2 L717、§5.1 L743–L751：核心管理与框架解耦、`run_job` 消除全部哑字段）；
   - `SI-03`（§5.3 L795–L797 `max_same_ns_events` 与取消即时清租约、§5.4 L801 单候选最近 miss、§7.1 L899 父进程单调 deadline 严格覆盖 `TERM + 5s + flush` 宽限涵盖 `limits.py:88–111` 与 `native_session.py:501–512`）；
   - `SI-04`（§7.1 L895 同卷 `<store_root>/.staging/` 设备号校验禁跨卷 copy-fallback + 活跃作业 GC pin roots）；
   - `SI-05`（§7.3 L930 `verify envelope` 三分母 + `10 ms` 稀疏 vs `20 µs` 压力对照，披露分支见证、峰值并发与 KV 占用）；
   - `SI-06`（§4.3 L727–L733 `map_members` IR + `K=0` + 可判定 `Guard` + `scheduler_pp_mixin.py:95,223,368,541` 三循环空槽核验 + `pages.free` 实证分立；§2.1 L194, L223, L248, L323–L324, L338 修正 `staging.py`/`weight_storage.cpp`/`serving.py`/`registry.py`/`selection.py`/`costs.py` 真实职责；§2.2 L578 明确保留 `prologue instantiate`/`execute` 薄公开入口并 Stage 5 删 `work-identities`）；
   - `NH-01`（`json_io.cpp:138–156`、`trace_store.py:227`、`CMakeLists.txt:52` 均已精确修正）与 `NH-02`（§4.2 L721 与 §6.1 L829 集合通信拼写 100% 统一）；
   - `LA-01..LA-03`（双进程隔离、无证据价格拒绝与 `exact_points`、370 文件分母、可读十进制摘要、先封后采、`ProfileWindow.replay` 分窗证据目录 `common/observation.py:429–435`）完整保留。
2. **新回归与最小性复检**：
   - 核对全篇 `global-blueprint.md`（v2）961 行与 `build-receipt.md`（v2）323 行：净增仅 `97` 行（从 864 → 961 行），未引入冗余抽象层、未制造双轨兼容补丁、未膨胀至第 3 份共享文件或高维运行时凸包求解器；收据抽样行号区间（§1.1、§3.4、§5.5、§6.2、§7.5）全部精确命中；`git diff` / `git diff --cached` 独立复测为空。
   - **唯一非阻塞措辞残留（`Leave Alone`）**：`global-blueprint.md:445`（`docker/images/sglang/pyproject.toml` 行）仍残留 v1 措辞“移除第三运行镜像或重复包描述”，鉴于 L442、§2.3 L608 与 §7.1 L904 已明确 `modeling/Dockerfile` 保留为离线工具链且仅删除第三运行服务，此处绝不构成歧义或阻塞，无需返工。

---

## 四、`review-debate.md` §六放行检查单独立核验

- [x] **契约基线**：`spec.md` §三、`rulings-r1.md`、`global-blueprint.md` v2 与 `build-receipt.md` v2 锚点与口径 100% 统一。
- [x] **MF-01／02**：全阶段生产者/消费者同批切换表完备，`WorkEvidence`/`LocalActionComparison` 保留，宿主机 `collectors.py` 与容器 `direct_probes.py` 物理分离，`LocalWorkerBinding`/PD `prebuilt`/`work-identities`/`engine.py`/`PredictionProcess` 去向零悬空。
- [x] **MF-03／04**：价无关无损约简边界与受检 `i64` 溢出正反例闭合；多动作 `owner_action_slot`、`state_slot` 三元组、`InterfaceId` 二部 `causality` 与分桶选择流程闭合。
- [x] **MF-05**：宿主机 openEuler 22.03 (`glibc 2.34`) 与旧 ELF 静态审计事实记录准确，三层工具链/运行镜像/去 OpenSSL 便携 ELF 契约与 Stage 1 裸机 smoke 边界清晰。
- [x] **MF-06**：管理四操作、Worker `waiting/quiescent`/`reset/teardown`/`unit`、完整资源/传输/集合 RPC、`KvPool::DeferredSorted`、零配额内联与唯一轮询计数口径全部闭合。
- [x] **MF-07／08**：`(clock_domain, epoch)`、精确极值/对偶外界认证、批级 Attention `Q=P=B=16`、封闭 `domain_predicates` 与先 `i64` 精确点匹配全部闭合。
- [x] **MF-09／10**：直出物理计时与跨记录见证二分清晰，`StructuralGap | CostGap` 覆盖无 `WorkKey` 与同矩异几何需求。
- [x] **MF-11／12**：`CaptureManifest → {StructureManifest, PerformanceManifest} → ReleaseBundle → PredictionSeal → latency-only → VerificationReceipt` 严格有向无环且具备回边/错配/串线硬拒绝判据。
- [x] **收据复查**：370/370 覆盖、271 处源码锚点 0 断链、36/36 Round 1 与 54/54 Round 2 全量追溯，诚实区分 Stage 0 已执行检查与 Stage 1–6 实施门。
- [x] **放行表态**：**`reviewer-gemini-a` 确认 `Must Fix = 0`，同意 Stage 0 封板推进 Stage 1。**
