# Stage 0 三方交叉举证辩论（Round 2）—— `reviewer-gemini-a`

> **审查员**：`reviewer-gemini-a`（原理与最小性检察官）  
> **辩论依据**：完整核验 `review-r1-gemini-a.md`（`A-01..A-08`）、`review-r1-gemini-b.md`（`F-B01..F-B10`）、`review-r1-codex.md`（`RC-01..RC-18`）共 36 条初审发现，对关键分歧与交叉项逐一复查 `4bd4bca` 实仓源码与宿主机实测结果。

---

## 一、三方核心分歧的正面交锋与举证裁定

### 分歧 1：§3.4 Max-Plus 守卫是 `Must Fix` 原理缺陷还是 `Should Improve` 实现细节？
- **交锋双方**：`reviewer-codex`（`review-r1-codex.md:14,30,112`，称“Max-Plus 充分条件成立”，仅列 `RC-12` 溢出为 `Should Improve`） vs `reviewer-gemini-a` (`A-01`) & `reviewer-gemini-b` (`F-B03`)（双双独立证明为 `Must Fix`）。
- **举证反驳 `reviewer-codex`**：
  - `codex` 的数值脚本（35,840 组合）验证的是**已知固定数值** $(r_i, d_i)$ 下的算术恒等式，这当然为真。
  - 但 `global-blueprint.md:656` 明确禁令：**“证书只用声明保证及原始结构事实，不使用学习后价格或单次实测值作为普遍约束”**，同时要求 $r_{i+1} - r_i \le d_i$ **“对所有合法输入、入口状态与服务实现同时成立”**。在 `Control → Driver → Device Stream` 异步管线上，驱动发射耗时 $\delta_i = r_{i+1}-r_i \ge 0$ 与设备算子时长 $d_i \ge 0$ 处于**两条无拓扑阻隔的并发通道**，纯结构域上 $(\delta_i, d_i)$ 独立遍历 $\mathbb{R}_{\ge 0}^2$，全称不等式 $\forall (\delta_i, d_i),\; \delta_i \le d_i$ **数学恒假**（仅同释放事件 $r_{i+1} \equiv r_i$ 退化成立）！
  - 此外，`F-B03` 补充证明了该证书成立时提案末端下界 $r_b$ 恒被支配，而 `A-01` 揭示了“合并异构算子为复合原语”将直接反噬 §6.2 纯物理签名共享并与 §3.4 L648 的 `dequeue` 空隙保留规则正面打架。
- **辩论结论**：**坚持将 Max-Plus 粗化公理（合并 `A-01 + F-B03 + RC-12`）定为 `Must Fix`**。蓝图必须在 Stage 0 明确划清：① Stage 1 严格 0 ns 纯结构粗化仅覆及封闭纯 `Host` 段与同释放点 $r_{i+1} \equiv r_i$ 同原语多 kernel 折叠；② 跨算子异步突发若需折叠，必须明确是“受控 `L8` 下界近似（仅折叠宿主碎片、保持设备原语独立可加）”还是“后移至持有成本上下界证书的编译/绑定层”，绝不写死自相矛盾的“无成本普遍 0 ns 证明”。

### 分歧 2：§6.1 `timing` 模式无法生成 `LayoutId`——补丁“廉价布局证据”还是彻底解耦？
- **交锋双方**：`reviewer-codex`（`RC-09`，主张“指定廉价且独立的布局证据生产点，缺独立证明则失格”） vs `reviewer-gemini-a`（`A-05`，主张按物理签名彻底消除跨运行 `ActionId/layout_id` join）。
- **基于最小性/最优性的反驳**：
  - `RC-09` 的诊断准确，但**修复方向引入了纯粹的附带复杂度（Accidental Complexity）**：即使在 `timing` 模式中强行发明一套“廉价布局指纹”，① 它仍无法解决端到端闭环中 `structure`（慢 `6–8×`）与 `timing`（轻量）合批分叉导致的 `ActionId.member_progress_vector` 失配，也无法解决无成员动作退化为 `occurrence` 序配对；② 更本质地，Stage 5 (`§6.2`) 的核心革新就是**按纯物理 `(PrimitiveSignature, WorkKey, WorkFeatures)` 查价**！设备算子、集合通信、异步拷贝与无模型分配器微探针的 `timing` 样本根本不需要知道整张 `CoarseGraph` 的 `LayoutId`，直接带物理签名与输入几何落盘即可！
- **辩论结论**：**合议保持 `Must Fix`，采纳 `A-05` 极简路线**：① 物理原语（算子/通信/拷贝/分配器微探针）直出 `(PrimitiveSignature, WorkKey, WorkFeatures, duration_ns)`，**零跨运行 `ActionId/layout_id` join**；② 仅正交微流中的复合宿主原语采用**确定性开环/固定批输入**以 `(ActionId, primitive_signature, input_geometry)` 对齐并删除不可获得的 `layout_id` 键；③ §6.1 须明示 `timing` 模式下单个设备算子耗时的真实硬件计时机制。

### 分歧 3：§6.3 多维有效域——如何同时满足“不封杀 2D Attention/MoE”与 `RC-18`（拒绝 3 点三角形对角外推）？
- **三方会师**：`A-02` + `F-B04` + `RC-07` 共同锁定了 `signature.axes` 缺失与 `domain_predicates` 无 schema；`A-02` 与 `F-B04` 双双用反例证明 **Causal Attention (`p ≥ q(q+1)/2`) 与 MoE (`m ≤ s ≤ B·m`) 的物理可行域为非矩形楔形锥，“盒角齐全”物理不可达**；`RC-07` 补抓了 `work_features.cpp:111–116` `double` 精度吞并相邻大整数 `9007199254740992/9007199254740993` 的缺陷；`F-B04` 补抓了集合通信缺 `group_size`/`interconnect`；同时 `RC-18` 强调 3 点三角形 `(0,0),(1,0),(0,1)` 不得放行 `(1,1)`。
- **辩论结论**：**三方方案完美统一为 `Must Fix`（兼守 `C-06` 与 `RC-18`）**：
  - 废除 §6.3 L801 的“矩形盒角齐全”要求；在 §4.2 `cost_families.json` 与 §6.3 冻结闭合 `domain_predicates` 文法——支持有界条数（如 `≤ 16`）的受检整数线性半空间 `linear_le{coeffs, rhs}`（拟合期对 2D 样本用 Andrew 单调链精确整数凸多边形认证，C++ 运行期仅做 10 行 `i128` 受检乘加，**零高维通用求解器**）+ 具名物理约束（`causal_pairs_lb`、`peer_sum_bounds`）。这样既能合法覆盖 2D Attention/MoE 物理锥，又在数学上 100% 拒绝 `(0,0),(1,0),(0,1)` 对 `(1,1)` 的外推！同步修正 `WorkKey.declared_axes`、补 `group_size`/`interconnect` 与精确点全程 `i64`。

### 分歧 4：`RC-14` 的 `ReleaseBundle.verification_ids` 哈希环应升格为 `Must Fix`
- **核验与升格理由**：`reviewer-codex` 将 `RC-14` 整体列为 `Should Improve`，但其揭示的第一点（`global-blueprint.md:815,843`）是**不可实现的密码学哈希环**：`ReleaseBundle` 的摘要 `release_id` 覆盖 `verification_ids`，而 `verify autonomous / structure / envelope` 的收据又必须锚定 `release_id`！Stage 6 无法在不破坏不可变摘要的前提下序列化该字段。
- **辩论结论**：将 `RC-14` 拆分——**哈希环拆分为 `ReleaseBundle`（仅含前置构建资格）与外置 `VerificationAttestation(release_id)` 升格为 `Must Fix`**；跨卷 `EXDEV` 与 GC 根保留为 `Should Improve`。

### 分歧 5：`RC-04` Worker 协议冻结的最小性边界护栏
- **核验**：复查 `broker.py:203–250`、`service.cpp:20–95`、`kv_pool.cpp:62–66,144–154`、`interface.cpp:40–61`，全面确认 `F-B06` 与 `RC-03 / RC-04 / RC-05 / RC-08` 均为实锤 `Must Fix`。
- **最小性护栏**：同意在蓝图与双端黄金向量中冻结 `quiescent/waiting`、`reset/teardown`、`control_reset_error`、空值成功体、控制 `resource_rpcs` 与 `KvPool::DeferredSorted` 状态机，但**反对将完整逐字段 JSON Schema 塞爆 `src/shared/sglang_contract.json`**（严守 `spec.md §1.4` 极简双真源，避免变相复活被驳回的 `C-08`）；同时坚持 `A-06`（核心引擎管理 IPC `hello/run_job/cancel_job/shutdown` 应脱离 `framework: "sglang"` 契约）。

---

## 二、对其他审查员发现的逐条核实与归并意见

| 原始编号 | 核实结论（锚定实仓） | 归并后处置 | 简明举证理由 |
| :--- | :--- | :---: | :--- |
| `A-03` + `F-B01` | **三方最高危共识（已实测）** | **Must Fix (MF-2)** | 宿主机实测 `openEuler 22.03 / glibc 2.34 / GCC 10.3.1 / OpenSSL 1.1.1m / Python 3.9.9`；`json_io.cpp:159–161` 仅 3 行 `SHA256()` 却强绑 `libcrypto.so.3`；必须去 OpenSSL、锁静态或 `<=glibc 2.34` 构建层与 `Python >= 3.10` CPU 门环境。 |
| `A-04` + `F-B02` + `RC-01` + `RC-02` | **完全证实（互补无重叠）** | **Must Fix (MF-1)** | 全部实仓复核通过：① 宿主机+容器 6 文件误并入 `acquisition/collectors.py`（`A-04` 独家）；② `cost_families.json` Stage 2 改写炸毁 `registry.py:140` 导入期与 `service_model.cpp:129`（`A-04` 独家）；③ 删 `work_evidence.py` 炸毁 `checks.py:5,12`（`F-B02/RC-02`）；④ `common/io.py` 错排 Stage 6、`nlohmann::json` 69 文件退场真空、`context_def` vs `verification/engine.py:81`、删 `PredictionProcess` 断 `autonomous.py:7`/`structure.py:12`、删 `recipes/scheduler.py` 漏 `LocalWorkerBinding` 与 `probes/scheduler.py` `prebuilt`、Stage 3 握手摘要依赖 Stage 6 wheel。 |
| `A-01` + `F-B03` + `RC-12` | **证实（反驳 `codex` 初判）** | **Must Fix (MF-3)** | 见分歧 1；并吸纳 `F-B03`（`CoarseGraph::scopes` 缺 `action_id`）与 `RC-12`（`INT64_MAX` 溢出校验）。 |
| `A-02` + `F-B04` + `RC-07` | **三方共识（融合方案）** | **Must Fix (MF-4)** | 见分歧 3；2D 精确整数半空间 + 具名物理不等式 + `WorkKey.declared_axes` + `group_size`/`interconnect` + 精确点保 `i64`。 |
| `A-05` + `RC-09` | **证实（采纳 `A-05` 减法解）** | **Must Fix (MF-5)** | 见分歧 2；物理原语免跨运行 `ActionId/layout_id` join，复合宿主仅开环对齐。 |
| `F-B05` + `RC-06` | **完全证实** | **Must Fix (MF-6)** | `segments` 补 `clock_domain`；SymPy 由 primal 改为对偶/1D 精确极值认证外包络；`duration` 补同段 `rate_bounded` 紧致公式保 `t_lo >= 0`；加 `start_tid == end_tid` 与驱动线程宿主计时界定。 |
| `F-B06(#1–3)` + `RC-03` + `RC-04` + `RC-05` + `RC-08` | **全部实仓复核通过** | **Must Fix (MF-7)** | 涵盖 `ActionLayout` state_slot、`TemplateInterface` 跨端口 `causality` 与 `InterfaceId` 生产者、`Broker` `quiescent/waiting`+`reset/teardown`+`control_reset_error`+`poll/epoll`+空值回复+`transport.post`、`resource_rpcs` 补齐、`KvPool::DeferredSorted`、`run_job` 零配额内联结果与 `poll_margins` 载体、带标签无损 `EvidenceGap`。 |
| `RC-10` + `RC-14(哈希环)` | **实仓复核通过（`schedule.py:14–75`）** | **Must Fix (MF-8)** | 拆分 `ReleaseBundle` 与外置 `VerificationAttestation(release_id)` 破除摘要循环；区分 `latency-only` 请求延迟差异与独立结构调度分叉，并由采集启动门前置校验绑定 `seal_digest`。 |
| `A-06` | **坚持保留** | **Should Improve (SI-1)** | 核心引擎管理 IPC 脱离 `sglang_contract.json`（守住 §1.1 L18）；消除 `run_job(expand_action)` 7 个哑字段过载。 |
| `A-07` + `F-B02(附带)` | **坚持保留（实仓铁证）** | **Should Improve (SI-2)** | 修正 `staging.py`（实为单卡多 rank Gloo + `weight_storage.cpp`）及 `serving.py`/`registry.py`/`selection.py` 误描并重审单卡多 rank 模拟包袱；补 `execute`/`instantiate`/`work-identities` 死 CLI 与 `compare_actions.py:12` 闭包；清理 `batch_timing.py:78` 寄生 `latency-only` 及 `host/acquisition/costs.py` 去重。 |
| `F-B07` + `RC-11` | **双端实证通过** | **Should Improve (SI-3)** | 锁死 `YYJSON_READ_NUMBER_AS_RAW`、对象解码重键拒绝、Python `parse_float`/`object_pairs_hook` 与 vendored `yyjson` Schubfach（替换无 ties-to-even 保证的 `std::to_chars(general)`）。 |
| `F-B08` + `A-08(1)` + `codex L132` | **实仓复核通过** | **Should Improve (SI-4)** | `map_members` 写入五层 `TemplateDefinition` IR；`Guard` 静态互斥限定于可判定线性/有限枚举片段；`pages.free` 统一为实证原语 + 微探针穷举；PP `mb_id` 采用无子模块补丁 Hook 且覆盖 `scheduler_pp_mixin.py:95,223,368,541` 全三条循环。 |
| `F-B06(#4)` + `RC-13` + `F-B09` | **实证推理严密** | **Should Improve (SI-5)** | 同纳秒固定点定义可检进展量/有界失败规则；区分 `pending_count` 与 `unresolved_count` 并用每候选 $O(1)$ 最新轮询登记；`verify envelope` 支持名义步长/到达压缩并披露峰值并发与 KV 占用防 `batch_size=1` 假覆盖；明示 `latency-only` 外部磁盘缓存冷编译审计。 |
| `RC-14(EXDEV/GC)` + `RC-15` + `F-B02(native_session:507)` | **实仓复核通过** | **Should Improve (SI-6)** | 跨卷 `EXDEV` 先落目标目录暂存再硬链接 + 运行作业清单纳入 GC 根；统一 `OperationLimit` 与 `native_session.py:507` `SIGKILL` 入 `TERM → 5s → KILL` 优雅退出契约。 |
| `RC-16` / `F-B10` / `A-08(2)` | **确认** | **Nice to Have (NH-1..3)** | 修正 3 处基线锚点行号；统一 §4.2/§6.1 集合通信下划线词表；锁死 `WorkKey.declared_axes` 唯一推导防分片。 |
| `RC-17` / `RC-18` | **坚定支持** | **Leave Alone (LA-1..2)** | 保持原生控制与 C++ 引擎双进程隔离；保持单点锁定及联合域不足时退回 `exact_points`（拒绝 3 点三角形外推对角点）。 |

---

## 三、合议收敛建议（供 `reviewer-codex` 汇总与 `@coordinator` 终裁）

1. **门控结论完全一致**：三方独立盲审一致判定 Stage 0 `global-blueprint.md` **暂缓封板，必须先按 `MF-1`–`MF-8` 修订蓝图并通过定向复审后再进入 Stage 1**。
2. **防膨胀总原则**：`MF-1`–`MF-8` 的修订总计仅需对 `global-blueprint.md` 做定向结构修正与表格补全（预计净增 `< 150` 行），**切忌把 `global-blueprint.md` 扩写成臃肿的逐行代码规范或引入新抽象层**；所有修订须同步经 `verify_stage0_blueprint.py` 与受影响条款的定向复核。
