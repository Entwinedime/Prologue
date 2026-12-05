# Phase 13 Round 1 独立审查仲裁意见（`review-r1.md`）

> **仲裁角色**：`p13-rev-merge-r1`（基于独立盲审草稿 `p13-rev-a-r1` 与 `p13-rev-b-r1`，全部条款逐项对照实时代码树 `git diff 6c2b693 -- src/ tests/`、`data/phase13/` 磁盘原始 `execution.json` / `verify/` / 机审账本及冻结镜像独立复验定稿）  
> **审查准绳**：[AGENTS.md](../../../../AGENTS.md) §1/§3/§5、[swarm-workflow.md](../swarm-workflow.md) §4（四层双支柱质量宪法）、[plan.md](../plan.md) (`v1.0`)  
> **范围边界确认**：Coordinator 在窗口治理文档及 `phases/phase-14..28-*.md` 的路线图更新不属 `p13-impl-r1` 范围，非冻结违例；`.personal/` 与 `docs/note.md` 全程零触碰。

---

## 一、总体结论（Overall Verdict）

**`REDO` — 严格限定为纯 CPU `0 card-s` 机审账本与报告核算修正（严禁任何源码、测试、二进制、镜像、冻结快照改动，严禁派发任何新 NPU 容器）**

1. **Stage A 源码、单测、Release 二进制与冻结三镜像：全部 `PASS`（零阻塞缺陷）**。全部 3 项跨拓扑根因修复（`P13-C1-01/W-TP4-01`、`P13-C1-02`、`P13-C2-01`）与根目录 `tests/` 回归单测完全符合四层质量宪法，9/9 修改文件与 `data/phase13/build/prologue` SHA-256 及三镜像 Image ID 均与 [freeze-manifest.json](../../../../data/phase13/freeze-manifest.json) 100% 匹配。**R2 严禁触碰 `src/`、`tests/`、`data/phase13/build/prologue`、Docker 镜像或 `data/phase13/freeze-manifest.json`**。
2. **Stage B 盲测科学完整性与不可逆历史门禁：主干实验扎实可信，`0` 新容器重跑**。密码学先封后解（`18/18` `PredictionSeal.read()` 全过、`T_seal_max=2026-12-05T09:27:56Z < T_ref_min=2026-12-05T09:28:37Z`）、`accuracy.json`、`ranking_pareto.json`、4 个受保护历史目录（56,505 文件 0 变更）与 `0` 孤儿容器全部通过独立核验。两项不可逆历史硬门禁偏差——**`G2: 53/54`**（`PD W2 rep-1` 触发 `alloc_extend_kernel` Triton JIT 装载）与 **`G7: 29,608.96 > 28,800.00 card-s`**（按物理卡数精确核定后实超 **`+808.96 card-s` / `+2.81%`**，非当前误记的 `+4.06%`）——属既成物理事实，**严禁重跑 NPU 容器掩盖或继续透支卡时**，将在 R2 纯 CPU 账本闭环后作为显式治理豁免（waiver）交由 Coordinator/用户裁决。
3. **判定 `REDO` 的唯一且充分原因**：两位独立审查员与本仲裁员交叉穿透核验全部 138 份磁盘 `execution.json` 及机审账本，证实存在 **4 项可客观证伪的纯 CPU `0 card-s` 账本与报告核算错误**（含 `reconcile_ledgers.py:40` / `ledger.py:164` 设备键优先级写反导致 8 个单卡探针容器被误按 2×/4× 计费虚增 `+359.91 card-s`、`local_shards_audit.json:125-128` 遗漏 `4×` 对账令卡秒倍率方向反转 `2.353` vs `0.588`、`shared_library_savings.json` 隐式 `min(2.0, ...)` 硬截断与其自带 `basis` 公式矛盾及 `qwen3-8b-tp2` `254.96 card-s` 断层、以及 `report.md` 墙钟 / Mistral W2 `TPOT MAPE` / Stage A 子上限三处失准）。这些机审 JSON 将直接作为 Phase 14 v1 基准总账的权威输入，必须以纯 CPU `0 card-s` 精确修正并实现全账表 100% 闭环后再签发 `PASS`。

---

## 二、四层质量审计摘要（先审真实运行逻辑，再审代码工艺与实证严谨性）

### 第一层（逻辑设计 · 核心）：目的感、真实工作流与宏/中/底层逻辑贯通 — **PASS**

沿真实端到端采集 → 投影 → 绑定 → 仿真执行路径逐项审查 `git diff 6c2b693 -- src/ tests/`（7 生产文件 + 2 测试文件）：

1. **`P13-C1-01` (`W-TP4-01`) — [worker_layout.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py#L20-L26)、[worker_layout.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/worker_layout.py#L185-L190)、[model.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/model.py#L451)**：
   - 抽出唯一真相函数 `vocab_shard_position(module)` 供 `ModuleStructure._module_fields` 与 `ModelScopes.embedding` 共用，并将 `(vocab_shard_position, num_org_elements, num_added_elements)` 纳入 `shard_indices` 结构指纹。TP4 实跑中既保留中间 rank 1/2 的同构折叠（`representatives=[0, 1, 3]`, `worker_reps={0:0, 1:1, 2:1, 3:3}`），又消除 rank 3 (`"last"`) 误归 `"middle"` 的结构缺陷。
2. **`P13-C1-02` — [host_calls.py](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py#L185-L193)、[host_calls.py](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py#L255-L258)**：
   - 溯源全仓 `self.read(...)` 生产方证实：仅无状态 `"clock"` / `"resource"` 查询在 `work["context"]` 同时携带 `"query"` 与 `"read"`，有状态 `"metadata"` / `"transport"` 轮询不携带 `"read"`。`leaf_operands` 按 `(context["query"], cost_identity(context["read"]), cost_identity(scope.get("parameters") or {}))` 局部配对，绕开 PD 易变队列快照漂移且绝不误配状态轮询；`local_features` 在确认单源配对与 `slot_operands` 一致后对 `not axes and not stateful` 短路返回，所有权清晰。
3. **`P13-C2-01` — [communications.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L91-L103)、[communications.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L221-L280)、[communications.py](../../../../src/python/prologue/integrations/frameworks/sglang/observation/communications.py#L483-L494)、[workers.hpp](../../../../src/engine/adapters/sglang/workers.hpp#L32)、[workers.cpp](../../../../src/engine/adapters/sglang/workers.cpp#L76-L113)、[spans.py](../../../../src/python/prologue/integrations/platforms/ascend/analysis/spans.py#L449-L455)**：
   - 核验镜像内上游 `deep_ep/alltoall.py`：`alltoall_dispatch` 与 `alltoall_combine` 均在默认流提交 `all_to_all_single(async_op=True)` 并紧接 `handle.wait()`（零重叠工作）。四处跨层接缝严密闭环：① `_guard_expert_exchange` 仅在 DeepEP expert exchange 上下文内放行 `all_to_all_single` 异步并在 `run()` 内立即完成 `work.wait()`（同时覆盖详细捕获与 `--host-timing`，对任意未守卫异步集合仍诚实拒止）；② `buffer_shapes` 将 `dispatch`/`combine` 首维符号化为 `["mul", top_k, "expert_input_tokens"]` 与 `"expert_received_tokens"`；③ `WorkerBindings::bind_worker` 将父级已完成方向翻转的 `peer_rows` 通过只读栈指针 `inherited_rows` 透传至子 `HcclAllToAll`（直接赋值而不调用 `bind_rows` 裁剪 `required`，忠实保持 HCCL 全组同步语义，随后正常执行 `communication.validate()`）；④ `ObservedSpans.collective_spans` 将委托子集合的复合通信父 scope 自身本地流 span 降级为 `"device"`，精准区分本地 permute/unpermute 核与子 `ep_alltoall`。

### 第二层（逻辑设计 · 减法与零历史兼容）— **PASS**

- 零向后兼容壳、零双轨路径、零配置标签/乘子/残差补丁；对上游 `sglang/srt/managers/scheduler_pp_mixin.py:1197` 漏判 Ascend NPU 引起的 `qwen3-8b-pp2` 环形 P2P 死锁坚持不改上游源码，以零挂钩原版对照实证后诚实排除；分析与对账脚本全部隔离于 `data/phase13/analysis/`，未污染 `src/`。

### 第三层（代码实现 · 干净度与清除工程噪音）— **PASS**

- 生产代码改动克制精准，无同仓兄弟猜忌校验，无虚构畸形输入负例测试膨胀（唯一轻量噪音 `host_calls.py:187` `isinstance(context, dict)` 移交 Phase 15，见 §4）；`src/` 下 `0` 测试文件，回归测试规范收口于 [serving_test.cpp](../../../../tests/engine/serving_test.cpp#L153-L208) 与 [test_sglang_primitives.py](../../../../tests/python/test_sglang_primitives.py#L1108-L1302)。

### 第四层（代码实现 · 现代工艺）与实证账本严谨性 — **代码 PASS / 机审账本 REDO**

- **代码工艺与构建门禁**：GCC 13.3 C++23 与 Python 3.11/3.12 风格现代、命名克制、空行清晰；双审独立只读重跑全部门禁均 100% 通过（引擎 Release & ASan/UBSan CTest `6/6`、Ascend 探针 Release & ASan/UBSan `3/3`、`clang-format` 0 违规、`ruff check`/`format` 0 错、三镜像 Py 单测 `70/70 OK` 与 `.py`/`.so` SHA-256 100% 一致）。
- **实证机审账本缺陷（阻塞 `REDO`）**：`reconcile_ledgers.py` 与 `ledger.py` 存在设备键优先级写反、漏对账 `local_shards_audit.json` 与隐藏截断常数，且 `report.md` 存在与机审 JSON 不符的三处数值/口径问题（详见 §3 `Must Fix`）。

---

## 三、`Must Fix`（全部严格为 `0 card-s` 纯 CPU 账本与报告修正）

> **R2 执行禁令**：以下 4 项均只需编辑 `data/phase13/analysis/{ledger.py,reconcile_ledgers.py}`、重跑纯 CPU `reconcile_ledgers.py` 刷新 4 份机审 JSON（`budget.json`、`isolation_audit.json`、`shared_library_savings.json`、`local_shards_audit.json`）并同步更新 `phase13/report.md`。**严禁改动 `src/`、`tests/`、`data/phase13/build/prologue`、Docker 镜像、`freeze-manifest.json`、任何 `sealed/`/`verify/`/`store/`/`releases/` 资产或受保护历史目录；严禁启动任何 NPU 容器。**

### MF-1：`reconcile_ledgers.py:40` 与 `ledger.py:164` 设备键优先级写反，误将 8 个单卡微探针容器按 2×/4× 计费（虚增 `+359.91 card-s`）并级联污染 4 份交付物

- **精确位置**：
  - [data/phase13/analysis/reconcile_ledgers.py](../../../../data/phase13/analysis/reconcile_ledgers.py#L40)
  - [data/phase13/analysis/ledger.py](../../../../data/phase13/analysis/ledger.py#L164)
  - 受污染下游：[budget.json](../../../../data/phase13/analysis/budget.json#L9-L16)、[isolation_audit.json](../../../../data/phase13/analysis/isolation_audit.json#L44-L50)、[shared_library_savings.json](../../../../data/phase13/analysis/shared_library_savings.json#L975-L1062)、[report.md](../../../../docs/windows/2026-12-02_physics_modeling_and_modernization/phase13/report.md#L16-L32) / [表 5.2](../report.md#L171-L175) / [表 7.1](../report.md#L203-L212) / [§8.2](../report.md#L230)
- **仲裁独立核验证据**：
  - 对磁盘全部 **138 份** `execution.json`（138 次容器 `attempts`）逐一解析实际 Docker 命令环境变量 `ASCEND_(RT_)?VISIBLE_DEVICES=` 证实：
    - `inputs.get("physical_devices") or (inputs.get("deployment") or {}).get("physical_devices")` 与全部 138 份容器真实挂载卡数 **`0/138` 失配**；
    - 当前代码写反为 `(inputs.get("deployment") or {}).get("physical_devices") or inputs.get("physical_devices")` 产生 **`8/138` 失配**——均为 `predict explore` 派生的 8 个单卡微探针子会话（`inputs.physical_devices = [0]` 且实挂 `ASCEND_RT_VISIBLE_DEVICES=0`，仅父部署元数据 `inputs.deployment.physical_devices` 为 `[0,1]` / `[0,1,2,3]`）。这 4 个复合运行在原始 `budget.json` 中本就准确（记录在 `prior_buggy_card_s`），反被首轮对账脚本“反向改错”：
      - `stage_a` `a1-explore-qwen3-8b-tp4`：`1,129.743` → 真实 **`1,003.505 card-s`**（`-126.238`）
      - `stage_a` `a1-explore-mistral-7b-tp2`：`664.812` → 真实 **`622.737 card-s`**（`-42.075`）
      - `stage_b0` `b0-explore-qwen3-8b-tp4`：`2,349.416` → 真实 **`2,203.929 card-s`**（`-145.487`）
      - `stage_b0` `b0-explore-mistral-7b-tp2`：`1,109.993` → 真实 **`1,063.884 card-s`**（`-46.109`）
  - **经核实的精确总账真值**：
    - `stage_a`: **`6,360.934 card-s`**（原误计 `6,529.247`）；`stage_b0`: **`13,138.248 card-s`**（原误计 `13,329.844`）；`stage_b05`: **`1,933.450 card-s`**；`stage_b2`: **`8,176.324 card-s`**；
    - **全阶段总计**：**`29,608.956 card-s`**（相对 `28,800` 硬顶实超 **`+808.956 card-s` / `+2.81%`**，`utilization_pct = 102.81%`，而非当前账本与报告的 `29,968.865` / `+1,168.865` / `+4.06%`）。
  - **级联下游直测真值（`shared_library_savings.json`）**：
    - `qwen3-8b-tp4` 温启 **`6,710.529 card-s`**（探针/探索 `2,350.866`）；
    - `mistral-7b-tp2` 温启 **`1,795.350 card-s`**（探针/探索 `1,063.884`；隐含冷启探针 `1,131.479`、总入库 `1,862.945`；直测探针节余率 **`5.97%`**、总入库节余率 **`3.63%`**）；
    - 5 新接入配置累计温启 **`12,815.698 card-s`**（与 Stage B0 总计逐元闭合：`12,815.698 + 67.595 + 254.955 = 13,138.248`）。
- **明确最小改法（`0 card-s`）**：
  1. 将 `ledger.py:164` 与 `reconcile_ledgers.py:40` 改为 `inp.get("physical_devices") or (inp.get("deployment") or {}).get("physical_devices") or r["devices"]`，并在 `reconcile_ledgers.py` 中对全部 138 份 `execution.json` 交叉断言与 `attempts[*].command` 中 `ASCEND_(RT_)?VISIBLE_DEVICES` 卡数 100% 一致；
  2. **保留原始审计溯源不被二次重跑覆写**：在 `reconcile_ledgers.py` 中从已有 `doc["reconciliation_audit"]` 继承原始在线漏计基线（`prior_buggy_total_card_s: 18962.251` 及 `prior_buggy_stage_totals_card_s`），清除上述 4 个 `explore` 运行上误写的 `prior_buggy_card_s`（实际修正条数应为 `68`），并如实更新 `root_cause`；
  3. 重跑纯 CPU `reconcile_ledgers.py` 刷新 `budget.json`、`isolation_audit.json`、`shared_library_savings.json`，并同步更新 `report.md` 全文对应数值（含 §8.2 第 1 条的 `~6,711 card-s`）。

### MF-2：`local_shards_audit.json:125-128` 遗漏 `4×` 对账，导致 `card_s_ratio_ls_over_full` 方向严重反转

- **精确位置**：[data/phase13/analysis/local_shards_audit.json](../../../../data/phase13/analysis/local_shards_audit.json#L125-L128)（遗漏于 [reconcile_ledgers.py](../../../../data/phase13/analysis/reconcile_ledgers.py)）。
- **仲裁独立核验证据**：
  - 当前记录 `"full_4card_rt_capture_wall_s": 80.374`、`"full_4card_rt_capture_card_s": 80.374`、`"card_s_ratio_ls_over_full": 2.353`。
  - 实地读取 [capture-full-4card-rt/execution.json](../../../../data/phase13/local-shards-store/capture-full-4card-rt/execution.json) 证实该容器实际挂载 4 卡 `[0, 1, 2, 3]`，真实物理卡秒为 **`321.497 card-s`**（`80.374 × 4`，与相邻第 135–136 行 `full_4card_rt_all_capture_card_s: 321.471` 吻合），真实 **`card_s_ratio_ls_over_full = 189.097 / 321.497 = 0.588`**（净省 `-41.2%`，而非倒挂 `+135.3%`）。
- **明确最小改法（`0 card-s`）**：在 `reconcile_ledgers.py` 中新增 `reconcile_local_shards()` 纯 CPU 核对函数，直接从对应 `execution.json` 按 `N_cards × wall_s` 核验并修正 `cost_comparison.full_4card_rt_capture_card_s = 321.497`、`cost_comparison.card_s_ratio_ls_over_full = 0.588`（保留 `matched_workload_*` 与 `full_4card_rt_all_*` 等已准确项）。

### MF-3：`shared_library_savings.json` 存在隐藏 `min(2.0, ...)` 硬截断公式自相矛盾及 `qwen3-8b-tp2` `254.96 card-s` 跨账本断层

- **精确位置**：
  - [data/phase13/analysis/reconcile_ledgers.py](../../../../data/phase13/analysis/reconcile_ledgers.py#L139-L141) → [shared_library_savings.json](../../../../data/phase13/analysis/shared_library_savings.json#L1038-L1061)
  - [shared_library_savings.json](../../../../data/phase13/analysis/shared_library_savings.json#L8-L13) vs [budget.json](../../../../data/phase13/analysis/budget.json) / [report.md](../report.md#L70)
- **仲裁独立核验证据**：
  1. **隐藏 `min(2.0, ...)` 硬截断**：`reconcile_ledgers.py:139` 对 `qwen3-8b-pd-1p1d` 用 `t1_u * min(2.0, avoided_t1_host / 40)` 输出 `estimated_avoided_card_s: 36.07`，而第 141 行自带的 `basis` 字符串写为 `"T1+host scaled from Mistral anchor (114/40 * 18.04 card-s)"`——按该公式实际应为 **`51.40 card-s`**（其余 4 个配置均未触及 `2.0` 上限，仅 PD 被静默截断，导致机审账本自相矛盾）。
  2. **`qwen3-8b-tp2` 温启增量断层**：`shared_library_savings.json:11-12` 将 `qwen3-8b-tp2` 记为 `onboarding_card_s_direct_measured: 0.0`（`"100% reused directly from Phase 11 frozen store"`），与 `budget.json` Stage B0 及 `report.md` §3.1/§7.1 中实际发生的 `b0-en-qwen3-8b-tp2 = 254.955 card-s`（因 `W1` 触发 `alloc_extend_naive` 在克隆库补充的模板增量）未做账表衔接。
- **明确最小改法（`0 card-s`）**：
  1. 在 `reconcile_ledgers.py:139` **移除无物理依据的隐式 `min(2.0, ...)` 硬截断**，令 5 个配置全部严格遵守各自 `basis` 线性比例公式：`qwen3-8b-pd-1p1d` 避免卡秒为 **`51.40 card-s`**；叠加 MF-1 后，5 新配置累计温启 **`12,815.70 card-s`**、累计参数反事实避免 **`244.31 card-s`**、累计隐含冷启 **`13,060.01 card-s`**（节余率 **`1.87%`**），同步更新 `report.md` 表 5.2；
  2. 在 `shared_library_savings.json` `qwen3-8b-tp2` 条目中如实分列 `performance_cost_reuse_card_s: 0.0` 与 `extend_naive_template_delta_card_s: 254.955`（注明原 `data/phase11/store` 100% 只读零变更），并在汇总处闭合 Stage B0 总耗（`12,815.698 + 67.595 + 254.955 = 13,138.248 card-s`）。

### MF-4：`report.md` 存在 3 处与磁盘权威账本不符的数值/口径误差与子上限披露缺口

- **精确位置与仲裁独立核验证据**：
  1. **表 7.1 墙钟偏差 `-139.3 s`**（[report.md:205,210](../report.md#L205-L210) vs [budget.json:8](../../../../data/phase13/analysis/budget.json#L8)）：表 7.1 写 Stage A 墙钟 `2,980.0 s`、总墙钟 `13,438.7 s`，而 `budget.json` 精确汇总为 Stage A **`3,119.3 s`**（`3,119.284`）、总墙钟 **`13,578.0 s`**（`13,577.971`）。
  2. **§3.3 Mistral W2 `TPOT MAPE` 混用单次最优重复 `rep-1` 与 3× 中位数口径**（[report.md:102](../report.md#L102) vs [accuracy.json](../../../../data/phase13/analysis/accuracy.json)）：实地核对 3 份 `verify/mistral-7b-tp2/p13-w2-mixed-staggered/rep-{1,2,3}/result.json` 证实：`rep-1` 逐请求 TTFT 为 `685.0 → 741.7 → 807.4 → 822.6 → 859.1 → 867.2 → 889.3 → 945.4 ms`、`TPOT MAPE = 1.89%`，而 `rep-2 = 6.22%`、`rep-3 = 3.535%`，`accuracy.json` 登记的 3× 中位数为 **`3.54%`**（`tpot_mape_median_pct = 3.535`）。正文未标注 `rep-1` 即直接写“单步 `TPOT MAPE` 仅 `1.89%`”，易与全篇 3× 中位数口径混淆。
  3. **§7.1 缺失 Stage A 子上限超支与 `freeze-manifest.json` 历史快照差额说明**（[report.md:205,212](../report.md#L205-L212) vs [freeze-manifest.json:211-214](../../../../data/phase13/freeze-manifest.json#L211-L214)）：不可变冻结快照 `freeze-manifest.json` 落盘时按旧 `ledger.py` 记录 `stage_a_card_s: 5200.725 <= 5600.0`；经 MF-1 精确重算后的真实 Stage A 实耗为 **`6,360.93 card-s`**（仍超出 [plan.md](../plan.md#L87) Stage A `5,600` 子上限 **`+760.93 card-s`**）。报告需诚实交代该子上限超支及与不可变 `freeze-manifest.json` 快照的差额根源。
- **明确最小改法（`0 card-s`）**：在 `report.md` 中：① 按 MF-1/MF-3 校准真值更新表 7.1 墙钟（Stage A `3,119.3 s` / 总墙钟 `13,578.0 s`）及全表卡秒明细（Stage A `6,360.93`：`tp4 1,772.8`, `pp2 1,470.8`, `moe 1,153.4`, `mistral 990.2`, `pd 370.0`, `tp1 330.8`, `tp4-ls 273.0`；Stage B0 `13,138.25`：`tp4 6,710.5`, `pd 2,628.3`, `mistral 1,862.9 含 67.6 冷启锚点`, `moe 1,102.9`, `tp1 578.6`, `tp2 255.0`；总计 `29,608.96` / `102.81%` / `+808.96 (+2.81%)`）；② 将 §3.3 行 102 明确标注逐请求爬坡序列来自 `rep-1`，并将 `TPOT MAPE` 更正为 3× 中位数 **`3.54%`**（可括注 `rep-1: 1.89%`）；③ 在 §7.1 补充交代真实 Stage A `6,360.93 card-s` 超出 `5,600` 子上限 `+760.93 card-s` 及与不可变 `freeze-manifest.json` 原始快照 `5,200.73 card-s` 的差异来源（严禁修改 `freeze-manifest.json`）。

---

## 四、`Suggestions`（非阻塞建议）

### 可在 R2 修订 `report.md` 时顺手落实（纯文档，`0 card-s`）
1. **表 1.2 G6 评级措辞与 G3 对齐**：[plan.md](../plan.md#L221) G6 标准包含 `verify structure` `actions_matched`（`counts == {}`），而 1 卡 `--local-shards` 对照 4 卡轨迹在首个 `ModelRunner.forward` 暴露 `service/peer_collective` vs `stream/execution` 资源契约差异（`measured_layout_difference`，仅 4 卡 full 达成 `actions_matched`）。鉴于 §1.2 与 §6.2 已如实披露且端到端盲测 3/3 全 `< 4.7%`，建议表 1.2 将 G6 标为 **`PASS (带结构契约差异披露)`**。
2. **上游死锁行号精确度**：镜像内实地核查证实 `send_first = (not is_xpu()) or ((self.ps.pp_rank % 2) == 0)` 位于 `scheduler_pp_mixin.py` 第 **`1197`** 行（第 `1196` 行为 `# XPU:` 注释）。建议顺手将 [report.md:53](../report.md#L53) 修正为 `:1197`（严禁触碰已冻结的 `freeze-manifest.json:201`）。

### 移交 Phase 15 分水岭重构蓄水池（**R2 严禁触碰 `src/`**）
3. **`spans.py:451` 在 `--local-shards` 下的复合通信降级覆盖**：`delegated` 当前仅扫描 `(*self.collectives, *self.peer_services)`，而 `single_device` 模式的同步集合走 `local_peer_services`（[spans.py:493-500](../../../../src/python/prologue/integrations/platforms/ascend/analysis/spans.py#L493-L500)）不写入 `self.peer_services`。若未来对 MoE-EP2 运行 `--local-shards` 需同步追踪该集合（可顺手补记进 `report.md` §8.2）。
4. **`host_calls.py:187` 轻量防御收敛**：同仓 `CallSegments.read()` 恒产出 `dict` 且必含 `"query"` 键，Phase 15 可将 `isinstance(context, dict)` 简化为 `if not context or "read" not in context:`。

---

## 五、独立验证复核与双审仲裁摘要

### 5.1 双审交叉仲裁对照表

| 条目 | Reviewer A (`p13-rev-a-r1`) | Reviewer B (`p13-rev-b-r1`) | 仲裁核实与裁决 |
| :--- | :---: | :---: | :--- |
| **Stage A 源码 / 单测 / 冻结镜像** | `PASS` | `PASS` | **一致采纳 `PASS`**；R2 严禁改动源码、测试、镜像与二进制 |
| **设备键优先级反转（8 单卡探针 `+359.91 card-s`）** | `MF-1`（命中） | 漏检 | **采纳为 `MF-1`**；仲裁对 138/138 `execution.json` 逐条比对 `ASCEND_(RT_)?VISIBLE_DEVICES` 100% 证实（0/138 vs 8/138 失配），并补出保留 `prior_buggy_total_card_s=18962.251` 的防覆写细则 |
| **`local_shards_audit.json` 漏 `4×` 对账（`2.353` vs `0.588`）** | `MF-2`（命中） | `MF-1`（命中） | **双审一致，采纳为 `MF-2`**；实查 `capture-full-4card-rt/execution.json` 4 卡实耗 `321.497 card-s` |
| **`shared_library_savings.json` 隐藏 `min(2.0, ...)` 截断** | 漏检 | `MF-2`（命中） | **采纳为 `MF-3 (1)`**；实查 `reconcile_ledgers.py:139-141` 证实 PD `36.07` 与自身公式 `114/40×18.04=51.40` 矛盾，统一取消隐式截断 |
| **`qwen3-8b-tp2` `0.0` vs `254.96 card-s` 断层** | `MF-3 (2)`（命中） | `MF-2`（命中） | **双审一致，采纳为 `MF-3 (2)`**；分列成本复用 `0.0` 与模板增量 `254.955` 闭合 Stage B0 |
| **`report.md` 表 7.1 墙钟 `-139.3 s` 误差** | `MF-3 (1)`（命中） | `MF-3 (1)`（命中） | **双审一致，采纳为 `MF-4 (1)`**；核实精确值 `3,119.3 s` / `13,578.0 s` |
| **`report.md:102` Mistral W2 `TPOT MAPE` `rep-1` 混用** | 漏检 | `MF-3 (2)`（命中） | **采纳为 `MF-4 (2)`**；实查 3 份 `verify/result.json` 证实 `rep-1=1.89%`, `rep-2=6.22%`, `rep-3=3.54%`（中位 `3.54%`） |
| **Stage A 子上限超支与 `freeze-manifest` 快照差额** | 漏检 | `MF-3 (3)`（命中但引用误计值 `6,529.25`） | **采纳为 `MF-4 (3)` 并校正真值**：按 MF-1 精确重算为 `6,360.93 card-s`（超 `5,600` 子上限 `+760.93`），与不可变冻结快照 `5,200.73` 对照说明 |
| **G6 门禁表措辞 / `scheduler_pp_mixin.py:1197` / Phase 15 代码微建议** | `Sug-1/2/3` | `Sug-1/2/3` | **全部保留为非阻塞 `Suggestions`**（前两项顺手改报告，后两项移交 Phase 15，R2 绝不改 `src/`） |

### 5.2 仲裁独立实证复核清单（全只读、`0 card-s`）

| 复核项 | 独立实证结果 | 状态 |
| :--- | :--- | :---: |
| **冻结文件、二进制与三镜像哈希** | `freeze-manifest.json` 9/9 源码/测试文件与 `data/phase13/build/prologue` SHA-256 `0` 失配；三镜像 ID (`714f7f2cf777`, `bf4d717c7f8f`, `8166e16f3533`) 100% 一致；`0` 孤儿容器 | ✅ |
| **全量 138 份 `execution.json` 逐容器真值重算** | 138/138 纳入 `budget.json`（+5 条 Stage A PP2 非 `execution.json` 对照 = 143 容器）；按 `ASCEND_(RT_)?VISIBLE_DEVICES` 校验 `top-first` `0/138` 失配、`dep-first` `8/138` 失配；精确总墙钟 **`13,577.971 s`**、精确总卡秒 **`29,608.956 card-s`**（`+808.96` / `+2.81%`） | ❌ MF-1, MF-4 |
| **`local_shards_audit.json` 与 `capture-full-4card-rt`** | 实查 4 卡 `[0,1,2,3]` × `80.374 s` = **`321.497 card-s`**，`card_s_ratio_ls_over_full = 0.588`（账本残留 `80.374` / `2.353`） | ❌ MF-2 |
| **`shared_library_savings.json` 公式与闭合重算** | `reconcile_ledgers.py:139` 隐式 `min(2.0, ...)` 导致 PD `36.07` vs `basis` `51.40`；叠加 MF-1 后 5 新配置累计温启 **`12,815.70`**、无截断避免 **`244.31`**（`1.87%`）；Mistral 直测探针 **`5.97%`** / 总入库 **`3.63%`** | ❌ MF-1, MF-3 |
| **`accuracy.json` 与 Mistral W2 3× `verify/`** | 实查 `rep-1` `1.89%` / `rep-2` `6.22%` / `rep-3` `3.535%`，3× 中位 `3.54%`；`report.md:102` 误未标 `rep-1` | ❌ MF-4 |
| **上游 PP2 死锁行号与四层源码核验** | 镜像实查 `scheduler_pp_mixin.py:1197` 确认为 `send_first = ...`；实读全部 7 个改动生产文件确认零设计缺陷、零红线违例 | ✅ |
| **双审一致性复跑参考（只读隔离）** | Reviewer A & B 均已独立重跑 Release & ASan/UBSan CTest（引擎 `6/6` + 探针 `3/3`）、`clang-format`/`ruff`、三镜像 Py `70/70 OK` & `.py`/`.so` 哈希、`18/18` `PredictionSeal.read()` 及 `56,505` 受保护文件指纹，100% 吻合 | ✅ |
