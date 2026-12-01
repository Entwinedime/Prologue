# Stage 2 Step 4 — Round 2 Four-Way Cross-Examination & Root-Cause Debate (`reviewer-carbon`)

- **Reviewer**: `reviewer-carbon` (Semantic Soundness & Verification Prosecutor — `D5` / `D6` / `D7` / `D9`)
- **Cross-Examined Reports**:
  - [review-r1-neon.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r1-neon.md) (`Must Fix = 7`, `Should Improve = 4`)
  - [review-r1-carbon.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r1-carbon.md) (`Must Fix = 4`, `Should Improve = 2`, `Nice to Have = 1`)
  - [review-r1-sol.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r1-sol.md) (`Must Fix = 7`, `Should Improve = 2`, `Leave Alone = 1`)
  - [review-r1-astra.md](file:///home/prologue/docs/multi-agent-worflow-20261130/stages/stage-02/review-r1-astra.md) (`Must Fix = 8`, `Should Improve = 3`)
- **Round 2 Gate Verdict**: **Unanimous Grade `D` — Return to `builder-sol` (Step 3R) to fix `12` unified `Must Fix` clusters (`U-MF-01`..`U-MF-12`) before Stage 2 seal.**

---

## 一、四方盲审独立交汇与互补审计（零实质冲突）

本轮四方盲审展现了极高的独立复现率与盲区互补性：
- **四方同时独立击穿的同源阻塞项**：
  1. `overlap_qualifications` 在含 `fixed`/`constants` 参数时伪证 `"disjoint"`，而运行期 `query-template` 实报 `ambiguous_template`（`Carbon C-02` = `Neon MF-06c` = `Sol MF-SOL-02` = `Astra ASTRA-03`）；
  2. 运行期 `verify_loaded()` 在真实 SGLang 插件入口完全断路，且延迟导入下 `if module is not None:` 静默空转（`Carbon C-03` = `Neon MF-04` = `Sol MF-SOL-06` + `Astra ASTRA-09`）；
  3. `patch_4e155ecc.py` / `Dockerfile` / `stage1.py` 硬编码 `/tmp/prologue-codex` 与 `build/clean-stage2`（`Carbon C-04` = `Neon MF-01` = `Astra ASTRA-10`）；
  4. 五层内容寻址对象与 `legacy_projection` 双重真源分裂及 `link-templates` 降级丢弃 v2 契约（`Carbon C-05` + `Neon SI-01` + `Sol MF-SOL-01` + `Astra ASTRA-02, ASTRA-04`）；
  5. `RebindingCertificate` 逐跳权限、跨库导入签发与运行期池角色绑定断裂（`Carbon C-01` + `Neon MF-06b` + `Sol MF-SOL-04, MF-SOL-05` + `Astra ASTRA-05`）。
- **容器沙箱差异澄清**：`Sol` 与 `Astra` 在宿主机直接执行动态链接 C++ 测试辅助程序时因宿主机 openEuler `glibc 2.34` 缺少 Ubuntu 24.04 `GLIBCXX_3.4.29–32` 标为“仅收据未复现”；`Carbon` 与 `Neon` 已在离线无网构建容器 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）内独立实测通过全部 3 个 C++ 测试程序（`0.0085–0.011s < 2.0s`）与完整 5 套 `prologue-cli self-check`（`2.42–2.49s < 5.0s`）。因此构建与墙钟基线真实有效，阻塞完全来自下述现役语义与契约缺陷。

---

## 二、对其他三位审查员 Round 1 结论的逐条核查证词

### 2.1 对 `reviewer-neon`（`MF-01`..`MF-07`, `SI-01`..`SI-04`）的逐条核实

| Neon 编号 | 核实结论 | 源码与实证复核依据（精确 `file:line`） | 归并定级 |
| :--- | :---: | :--- | :---: |
| **`MF-01`** | **完全属实** | 核实 [patch_4e155ecc.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py#L161-L164)、[Dockerfile](file:///home/prologue/docker/images/sglang/Dockerfile#L12-L15) 与 [stage1.py](file:///home/prologue/src/engine/tests/stage1.py#L1547)（`TemporaryDirectory(..., dir="/tmp/prologue-codex")`）。与 `Carbon C-04`、`Astra ASTRA-10` 完全一致；进入 Stage 3（`build/clean-stage3`）即刻炸毁 CTest，必须定为 `Must Fix`。 | **`Must Fix` (`U-MF-10`)** |
| **`MF-02`** | **完全属实（关键捕获）** | 核实 [selection.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/selection.py#L74-L75) vs [resources.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py#L149-L151) vs [control/resources.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/control/resources.py#L204-L219)：`ResourceCalls.allocate` 已双端对称写入每段清空的 `segment_facts["allocation"]`，而 `AllocationCapture.choice` 仅在 NPU 观察态额外写入不随段清空的 `frame.condition["allocation_branch"]`，造成观察/控制条件键永久失配（100% `no_declared_candidates`）与跨段污染。 | **`Must Fix` (`U-MF-11`)** |
| **`MF-03`** | **完全属实（关键捕获）** | 核实 [sglang_session.cpp](file:///home/prologue/src/engine/core/serving/sglang_session.cpp#L80-L100) 与 [native.cpp](file:///home/prologue/src/engine/core/serving/controller/native.cpp#L49-L58)：Python `NativeConfiguration.settings()` 写出的 `pp_async_batch_depth` 在 C++ 会话解析与 `NativeController` `configure` 下发时被完全漏读漏传，`NativeScheduler` 恒回落为 `0`，直接违背 `spec.md` Clause 9。 | **`Must Fix` (`U-MF-12`)** |
| **`MF-04`** | **完全属实 + 关键补充** | 与 `Carbon C-03`、`Sol MF-SOL-06` 同源。**重要修补约束补充**：上游 [plugins/__init__.py](file:///home/prologue/third_party/sglang/python/sglang/srt/plugins/__init__.py#L135-L136) 用 `except Exception: logger.exception(...)` 吞掉插件 `func()` 异常！因此仅在 `HookTable.install()` 内抛错不足以阻断错误进程，**必须同时在已包装业务 hook / `native_callbacks` 首次触发时强制执行非空加载态校验**。 | **`Must Fix` (`U-MF-09`)** |
| **`MF-05`** | **完全属实** | 核实 [instance.cpp](file:///home/prologue/src/engine/core/templates/instance.cpp#L204)：`admitted_members(*work)` 写死读 `work["members"]`，当 `prebuilt_commit`/`prebuilt_result` 出现外层批 `members != []` 但本段 `prebuilt_members == []` 时，事件未折叠且无成员边导致 `CoarseGraph::validate()` 崩溃。与 `Astra ASTRA-06` 完全一致。 | **`Must Fix` (`U-MF-05`)** |
| **`MF-06a`** | **完全属实** | 核实 [identity.cpp](file:///home/prologue/src/engine/core/templates/identity.cpp#L157-L176)：`effect()` 仅比对 `port.event.document() == endpoint`，内部事件或子帧上的状态读写使 `boundary_effects` 恒为 `[]`，导致纯读与写实现生成相同 `InterfaceId`。 | **`Must Fix` (`U-MF-04`)** |
| **`MF-06b`** | **完全属实 + 互补闭环** | 核实 [bindings.cpp](file:///home/prologue/src/engine/core/templates/bindings.cpp#L166-L204) 与 [templates.cpp](file:///home/prologue/src/engine/adapters/sglang/templates.cpp#L433)。与 `Carbon C-01`（另实证了已认证子树内 `state_permissions=[]` 开世界漏检 `1A/1B` 与声明槽位越权发布 `1D`）、`Astra ASTRA-05`、`Sol MF-SOL-05` 拼合为完整闭环。 | **`Must Fix` (`U-MF-01`)** |
| **`MF-06c`** | **完全属实** | 与 `Carbon C-02`、`Sol MF-SOL-02`、`Astra ASTRA-03` 四方完全一致。 | **`Must Fix` (`U-MF-02`)** |
| **`MF-07`** | **完全属实** | 核实 [resources.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/resources.py#L41-L52) 与 `:275-284`：仅写 `aligned + tail == tokens` 未约束 `page_size | aligned`，违反 `spec.md` Clause 5 明令禁止的“不保证整除的松弛和式”。引入整数页数参数 `P * pages == aligned` 即可在纯常量系数线性片段内充要表达。 | **`Must Fix` (`U-MF-07`)** |
| **`SI-01`** | **属实，升级并入 `Must Fix`** | `link-templates` 退回 v1 丢弃 `import_receipts` 及 `legacy_projection` 与五层 `objects` 双真源分裂已由 `Sol MF-SOL-01` 与 `Astra ASTRA-02/04` 构造出同摘要异行为反例，应合并入 `U-MF-03` 必修；彻底移除 `legacy_projection` 字段本身可留待后续阶段演进，但 Stage 2 必须保证五层 `objects` 与导出视图 100% 同构重验且全链输出 v2。 | **`Must Fix` (`U-MF-03`)** |
| **`SI-02`..`04`** | **属实** | `lower_member_calls` 递归比对与 `compatible_boundary` 放宽（`SI-02`）、`action_kinds` 词表与路径泛化（`SI-03`）、跨库 `import-templates` 越权回滚测试与 CTest `<1.5s` 余量优化（`SI-04`，其中回滚测试并入 `U-MF-01` 验收）均准确合理。 | **`Should Improve`** |

---

### 2.2 对 `reviewer-sol`（`MF-SOL-01`..`07`, `SI-SOL-01`..`02`, `LA-SOL-01`）的逐条核实

| Sol 编号 | 核实结论 | 源码与实证复核依据（精确 `file:line`） | 归并定级 |
| :--- | :---: | :--- | :---: |
| **`MF-SOL-01`** | **完全属实（高危）** | 核实 [identity.cpp](file:///home/prologue/src/engine/core/templates/identity.cpp#L55-L71) 与 `:83-88`：`ObjectTable::frame` 删除了每层帧的 `guard`，`child_bindings` 仅存 `{name, frame_id, rebinding}`，使所有非根子帧守卫完全脱离五层内容寻址摘要，而 [instance.cpp](file:///home/prologue/src/engine/core/templates/instance.cpp#L173) 仍执行子帧守卫；同时 [release.py](file:///home/prologue/src/python/prologue/host/libraries/release.py#L24-L65) 不重验 `legacy_projection` 与 `objects` 一致性。与 `Astra ASTRA-02/04`、`Carbon C-05`、`Neon SI-01` 合流。 | **`Must Fix` (`U-MF-03`)** |
| **`MF-SOL-02`** | **完全属实（高危）** | 核实 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L482-L489)：`if (!chosen.frame && !chosen.ambiguity)` 在 `observed` 命中后直接跳过 `imported` 候选，掩盖同调用语义不等价的真实重叠歧义，违反 `spec.md` Clause 5；第二部分与 `Carbon C-02` 一致。 | **`Must Fix` (`U-MF-02`)** |
| **`MF-SOL-03`** | **完全属实（关键捕获）** | 核实 [work_costs.cpp](file:///home/prologue/src/engine/core/performance/work_costs.cpp#L18-L32) 与 `:249-259`、`requirements.py:81-125`：`WorkCosts::timing` 将含 `empty_members_no_effects` / `map_members` / `repeat` 的 v2 `Definition::document()` 塞入成本缺口，`CostRequirements.query()` 送入 `cost-points` 时被 Stage 1 闭表 `validate_cost_definition` 直接报 `invalid_value` 崩溃，违反 `spec.md` Clause 3。 | **`Must Fix` (`U-MF-06`)** |
| **`MF-SOL-04`** | **完全属实** | 核实 [templates.py](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L71-L143)：`TemplatePublication.publish` 仅对单 worker 跑 `import-templates`，未在候选 release 上执行跨 worker `link-templates` 再做 `query-template` 回读，违反 `spec.md` Clause 6 完整事务链定义。 | **`Must Fix` (`U-MF-01`)** |
| **`MF-SOL-05`** | **完全属实（关键捕获）** | 核实 [bindings.cpp](file:///home/prologue/src/engine/core/templates/bindings.cpp#L147-L150) vs [actions.cpp](file:///home/prologue/src/engine/adapters/sglang/actions.cpp#L143)：真实 serving 将模板池角色 `"local"` 绑定到参与者实例名 `call.pools.emplace("local", group_)`，而 `bindings.cpp:148` 硬判 `bound->second != pool`，导致任何 `group_ != "local"` 的真实 serving 合法重绑定 100% 误报 `unauthorized_rebinding`！ | **`Must Fix` (`U-MF-01`)** |
| **`MF-SOL-06`** | **完全属实** | 与 `Carbon C-03`、`Neon MF-04` 一致；补充 `signature(value).parameters` 不仅要比参数名元组，还应核对参数 kind/default 以防签名漂移漏检。 | **`Must Fix` (`U-MF-09`)** |
| **`MF-SOL-07`** | **完全属实** | 核实 [contract.cpp](file:///home/prologue/src/engine/adapters/sglang/contract.cpp#L58-L105) 与 [sglang_contract.py](file:///home/prologue/src/python/prologue/common/sglang_contract.py#L104-L138)：两端均未检查 14 项集合通信闭表完整性；Python 对非可哈希 `use` 抛原生 `TypeError`；`(use, payload)` 二元组在 C++（笛卡尔积）与 Python（`payloads.get(use) == payload` 放过 `undefined/null`）接受域不一致（同 `Astra ASTRA-08`）。 | **`Must Fix` (`U-MF-08`)** |
| **`SI-SOL-01`..`02`** | **属实** | `pip --target` 末级目录名为 `site-packages` 时的资源归属（`SI-SOL-01`）与 PP 夹具覆盖正槽 `_pp_launch_batch` 及非恒等 `maybe_prepare_mlp_sync_batch`（`SI-SOL-02`）均成立。 | **`Should Improve`** |
| **`LA-SOL-01`** | **同意维持** | Stage 1 既有登记项（`SI-R4-01`, `SI-R4-02`）未在 Stage 2 扩大，维持 `Leave Alone`。 | **`Leave Alone`** |

---

### 2.3 对 `reviewer-astra`（`ASTRA-01`..`11`）的逐条核实

| Astra 编号 | 核实结论 | 源码与实证复核依据（精确 `file:line`） | 归并定级 |
| :--- | :---: | :--- | :---: |
| **`ASTRA-01`** | **完全属实（高危）** | 核实 [interface.cpp](file:///home/prologue/src/engine/core/templates/interface.cpp#L37-L41) 与 [production.cpp](file:///home/prologue/src/engine/core/templates/production.cpp#L309)：`InterfaceConstruction` 跳过映射子槽且忽略 `member_edges`，使同一无守卫入口同时代表 `K=0`（入出共锚、无正长边）与 `K>=1`（`call.enter -> call.return` 正长因果链），父图组合时会漏检 `K>=1` 环路或错失 `K=0` 共锚。正应按 `spec.md` Clause 7 以线性 `Guard` 分立 `K=0` 与 `K>=1` 可见接口。 | **`Must Fix` (`U-MF-04`)** |
| **`ASTRA-02`** | **完全属实** | 同 `Sol MF-SOL-01`（子帧 `guard` 脱离五层内容寻址摘要）。 | **`Must Fix` (`U-MF-03`)** |
| **`ASTRA-03`** | **完全属实** | 同 `Carbon C-02`（同时实证了同名固定常量异值 `16 vs 32` 区间交空伪证 `disjoint` 与异参数集伪证 `disjoint` 两类分支）。 | **`Must Fix` (`U-MF-02`)** |
| **`ASTRA-04`** | **完全属实** | 同 `Sol MF-SOL-01`（Python `template_projection` 盲信 `legacy_projection` 与 C++ `read` 分裂）。 | **`Must Fix` (`U-MF-03`)** |
| **`ASTRA-05`** | **完全属实** | 同 `Neon MF-06b`（`adapters/sglang/templates.cpp:433` 漏传 `source.resources` 致跨库导入 `certified=false`），并入 `U-MF-01`。 | **`Must Fix` (`U-MF-01`)** |
| **`ASTRA-06`** | **完全属实** | 同 `Neon MF-05`（`instance.cpp:204` 错读 `work["members"]` 而非声明的 `map_members.input`）。 | **`Must Fix` (`U-MF-05`)** |
| **`ASTRA-07`** | **完全属实** | 核实 [selection.cpp](file:///home/prologue/src/engine/core/templates/selection.cpp#L372-L384)：`if (work_.contains(map_input))` 缺键时静默放行返回 `covered`（且仅检 `path_.empty()` 根帧），随后 `instantiate` 在 `MapMembers::expand` 报缺字段崩溃。查询与实例化必须共享同一映射输入校验。 | **`Must Fix` (`U-MF-05`)** |
| **`ASTRA-08`** | **完全属实** | 同 `Sol MF-SOL-07`（C++ 与 Python `control_ports` `(use, payload)` 闭表不一致）。 | **`Must Fix` (`U-MF-08`)** |
| **`ASTRA-09`** | **属实，升级并入 `Must Fix`** | 核实 [native_patch.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py#L72-L83)：直接 `getattr` 解引用缺失 owner 时抛原生 `AttributeError` 而非 `ContractError(UNSUPPORTED_ABI)`，违反 `spec.md` Clause 9，直接并入 `U-MF-09` 一并修复。 | **`Must Fix` (`U-MF-09`)** |
| **`ASTRA-10`** | **属实，升级为 `Must Fix`** | 同 `Carbon C-04`、`Neon MF-01`（`patch_4e155ecc.py` 硬编码三路径），升级并入 `U-MF-10`。 | **`Must Fix` (`U-MF-10`)** |
| **`ASTRA-11`** | **完全属实** | 核实 [calls.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/shared/calls.py#L114)：逐成员回调每次全表扫描 `frame.work["members"]` 呈精确 $O(K^2)$，预建 `id -> row` 字典即可降为 $O(K)$。 | **`Should Improve` (`U-SI-03`)** |

---

## 三、归并后四级终局处置总表（供 `reviewer-sol` 合议汇总）

### A. `Must Fix`（共 12 项正交根因簇 — 阻断封板，Step 3R 必须全部闭环并补齐确定性回归门）

1. **`U-MF-01` [Clause 6 · 逐跳 `RebindingCertificate` 闭世界收窄、跨库强制签发、Serving 池角色映射与完整链接事务]**（归并 `Carbon C-01 [1A–1D]`, `Neon MF-06b`, `Sol MF-SOL-04, MF-SOL-05`, `Astra ASTRA-05`, `Neon SI-04`）
   - `bindings.cpp:147–204`：① 将祖先无证帧的 `state_slots` 权限与代际注入下传天花板；一旦进入含 `rebinding` 子树即切换为**闭世界**（父 `inherited` 未授权的槽位在子证书或子 `state_slots` 中出现一律报 `unauthorized_rebinding`，并强制 `includes(limit.permissions, slot.permissions)`）；② 池校验通过 `invocation->pools` 解析符号池角色（允许 `local -> participant/rank0` 合法映射，按解析后的运行期池核验代际，拒绝缺池/代际失配）；
   - `adapters/sglang/templates.cpp:433` & `local.cpp:106–185`：跨库闭合叶导入强制传入 `source.resources` 生成并校验本跳 `RebindingCertificate`；
   - `host/libraries/templates.py:71–143`：在候选 release 发布链中补齐跨 worker `link-templates` 步骤后再做 `query-template` 回读与 `current.json` 原子提交，并在 `stage2.py` 覆盖经 `import-templates`/`link-templates` 的越权回滚与真实 serving 池映射正负例。

2. **`U-MF-02` [Clause 5 · `Guard` 公开自由参数域重叠证明与跨来源歧义裁决]**（归并 `Carbon C-02`, `Neon MF-06c`, `Sol MF-SOL-02`, `Astra ASTRA-03`）
   - `selection.cpp:575–606`：按公开自由参数域 `parameters \ fixed` 判定重叠，将左右帧各自的 `constants` 独立代入各自守卫与 `bind`（严禁把左右同名 `constants` 交进同一区间，严禁对不同声明参数集默认标 `"disjoint"`，未证统一标 `"unproven_template"`）；
   - `selection.cpp:482–489`：移除 `observed` 命中后跳过 `imported` 的短路，对同一合法调用命中的全部可执行候选统一执行语义等价比对或报 `ErrorCode::ambiguous_template`。

3. **`U-MF-03` [Clause 3 · 五层内容寻址子守卫完备性与唯一真源一致性]**（归并 `Sol MF-SOL-01`, `Astra ASTRA-02, ASTRA-04`, `Carbon C-05`, `Neon SI-01`）
   - `identity.cpp:55–71`：将子帧 `guard` 纳入已寻址的 `child_bindings`（或 `TemplateFrame` 预映像），消除同摘要异行为；
   - `commands.cpp:289–290`、`library.cpp:409–424`、`release.py:24–65`、`production.py:221`、`scheduler.py:415`：`link-templates` 与生产/采样入口统一输出五层 `addressed_document`（保留 `import_receipts` 并在 C++ `read()` 内自检 `sglang_contract_digest`），Python 与 C++ 读端从已验证五层 `objects` 唯一导出或执行等价全量一致性重验，杜绝篡改 `legacy_projection` 产生双端分裂。

4. **`U-MF-04` [Clauses 4, 7 · `map_members` 空/非空可见接口分立与内部状态 `boundary_effects` 投影]**（归并 `Astra ASTRA-01`, `Neon MF-06a`）
   - `interface.cpp:37–41` & `production.cpp:309`：按 `spec.md` Clause 7 以线性 `Guard` 分立 `K = 0`（`call.enter == call.return` 共锚别名，`causality = []`，严禁补伪边）与 `K >= 1`（纳入 `member_edges` 与映射子接口导出真实正长 `causality`）；
   - `identity.cpp:157–176`：将作用域及递归子帧的真实 `kv_accesses` / `slot_accesses` 投影入 `InterfaceId` 的 `boundary_effects`，防止内部纯读与写实现共享同一 `InterfaceId`。

5. **`U-MF-05` [Clauses 2, 7 · `map_members.input` 在选择与实例化两端的统一判空与必选校验]**（归并 `Neon MF-05`, `Astra ASTRA-06, ASTRA-07`）
   - `instance.cpp:204`：按声明的 `definition.map_members->input`（如 `"prebuilt_members"`）而非硬编码 `work["members"]` 判定空序列副作用抑制；
   - `selection.cpp:372–384`：在 `query-template` 与 `instantiate` 共用 `map_input` 存在性、数组类型及成员分支守卫校验（覆盖全部层级帧）。

6. **`U-MF-06` [Clause 3 · 新符号化工作成本缺口在 `WorkCosts -> CostRequirements -> cost-points` 链路的 Schema 隔离]**（归并 `Sol MF-SOL-03`）
   - `core/performance/work_costs.cpp:18–32, 249–259` & `host/performance/requirements.py:81–125`：隔离新符号化工作缺口与 Stage 1 旧成本定义格式，确保真实 `prebuilt` / 符号 `repeat` 实例化缺口贯穿 `CostRequirements.query()` 产生合法成本缺口而不触发 `/definitions/empty_members_no_effects` 或 `/definitions/work/repeat` schema 报错，同时保持 `f201084` 旧成本资产 `[20, 17]` 精确命中。

7. **`U-MF-07` [Clause 5 · 分页对齐守卫的常量系数欧几里得整除约束]**（归并 `Neon MF-07`）
   - `sglang/shared/resources.py:41–52, 275–284`：以固定页长常量 $P$ 与整数页数参数 `cache_pages` / `query_pages` 导出 `P * pages == aligned`、`aligned + tail == tokens`、`0 <= tail < P` 的精确线性整除守卫，替换可被非整除值满足的松弛和式。

8. **`U-MF-08` [Clause 8 · `sglang_contract` C++ 与 Python 闭表校验完全对称]**（归并 `Sol MF-SOL-07`, `Astra ASTRA-08`）
   - `adapters/sglang/contract.cpp:58–105` & `common/sglang_contract.py:104–138`：两端统一强制 14 项集合通信 8/3/2/1 完整键集、精确 `(use, payload)` 合法二元组闭表及异常类型守卫（消除 C++ 放过 `control/tensor`、Python 放过 `undefined/null` 及非字符串 `use` 抛原生 `TypeError`）。

9. **`U-MF-09` [Clause 9 · 运行期 `verify_loaded()` 接入真实插件/业务 Hook 激活路径与 `unsupported_abi` 闭环]**（归并 `Carbon C-03`, `Neon MF-04`, `Sol MF-SOL-06`, `Astra ASTRA-09`）
   - `abi/hooks.py`、`abi/native_callbacks.py`、`abi/native_patch.py`、`observation/plugin.py`、`observation/model_samples.py`：在首个业务 hook / 静态回调实际执行前强制完成当前运行模式所需模块的加载态校验（完整 revision、补丁后 SHA、`__prologue_patch__`、模块 `__file__`、owner 存在性、`schedule_batch`/`allocator_npu` 别名共享及完整参数签名），任何缺失或失配统一抛 `ContractError(ErrorCode.UNSUPPORTED_ABI)`（绝不被 SGLang `load_plugins()` 吞异常绕过），并在 `stage2.py` 补齐正负例。

10. **`U-MF-10` [Clause 9 · 清除 `/tmp/prologue-codex` 与 `build/clean-stage2` 路径硬编码]**（归并 `Carbon C-04`, `Neon MF-01`, `Astra ASTRA-10`）
    - `abi/patch_4e155ecc.py:159–165`、`docker/images/sglang/Dockerfile:12–15`、`src/engine/tests/stage1.py:1547`：移除硬编码目录白名单，改为拒绝含 `.git` 工作树或落在 `<repo>/third_party/sglang` 内的目标（保留无软链与 `st_nlink == 1` 保护），Dockerfile 与测试改用中性临时目录并及时清理。

11. **`U-MF-11` [Clause 9 · 消除 `AllocationCapture.choice` 观察/控制 `allocation_branch` 条件失配与跨段泄漏]**（归并 `Neon MF-02`）
    - `sglang/shared/selection.py:74–75`、`sglang/shared/resources.py:149–151`、`sglang/control/resources.py:204–219`：移除仅观察态写入 `frame.condition["allocation_branch"]` 的冗余分裂键，统一复用每段重置且观察/控制双端对称的 `segment_facts["allocation"]` 与 `AllocationABI.extend_branch(pages)`。

12. **`U-MF-12` [Clause 9 · 贯通 C++ 会话与原生控制器的 `pp_async_batch_depth` 配置]**（归并 `Neon MF-03`）
    - `core/serving/sglang_session.cpp:80–100`、`core/serving/controller/native.{hpp,cpp}:40–58`：读取、受检校验（非负且 `pp + depth` 不溢出 `int64`）并向 Python `NativeScheduler` 下发 `pp_async_batch_depth`，补齐非零深度端到端测试。

---

### B. `Should Improve`（共 5 项）

1. **`U-SI-01` (`Carbon C-06`)**：放宽 `overlap_qualifications`（`selection.cpp:585–602`）的 `comparable` 判据，对不含运行期 `map_members`/`row_call`/`state_input` 的带张量端口、状态槽、通信或固定子调用的模板同样执行 `same_realization` 静态歧义检测。
2. **`U-SI-02` (`Neon SI-02`)**：加深 `lower_member_calls`（`production.cpp:263–266`）同分支成员帧递归一致性校验，并放宽 `compatible_boundary`（`instance.cpp:306–312`）使不同非控制数据端口的异构成员分支仍保序连边。
3. **`U-SI-03` (`Astra ASTRA-11`)**：在 `CallSegments.prebuilt_member`（`sglang/shared/calls.py:114`）预建请求 `id -> row` 索引，将逐成员观测从 $O(K^2)$ 降为 $O(K)$。
4. **`U-SI-04` (`Neon SI-03` + `Sol SI-SOL-01`)**：对齐 `sglang_contract.json` `action_kinds` 与现役根动作名，并泛化 `sglang_contract.py:23–41` 的 `RECORD`/目标目录归属解析（消除 `/opt/prologue/control` 与末级目录名 `site-packages` 特殊分支）。
5. **`U-SI-05` (`Sol SI-SOL-02` + `Neon SI-04`)**：在 `stage2.py` PP 夹具中增加合法槽原生 `_pp_launch_batch` 与改变批次的 `maybe_prepare_mlp_sync_batch` 断言，并复用编译中间夹具将 `stage2_template_closure` 墙钟从 `~1.92s` 压至 `<1.5s`。

---

### C. `Nice to Have`（共 1 项）

1. **`U-NH-01` (`Carbon C-07`)**：`read_frame`（`core/templates/library.cpp:334–345`）对可选字段（`communication`, `allocations`, `pool_generations`, `rebinding`）显式过滤 `!is_null()`，避免显式 JSON `null` 触发底层 `std::get: wrong index for variant`。

---

### D. `Leave Alone`（共 1 项 + 已实证稳固底座）

1. **`U-LA-01` (`Sol LA-SOL-01`)**：Stage 1 已登记封存的两项边界（`SI-R4-01`, `SI-R4-02`）在 Stage 2 无新增退化，保持不动；净室四库单向 CMake 链、双静态 `0555` AArch64 ELF、`gather_copy_predicate` 线性化、三旧命令物理裁撤及 `cost_families.json` 冻结均已四方核验稳固，保持现状。
