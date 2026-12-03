# Phase 8 Round 1 权威审查定稿（`review-r1.md`）

- **审查对象**：分支 `physics-modeling-and-modernization`，相对基线 `HEAD = af5c648` 的完整未提交工作区变更（52 个已追踪文件变更/删除 + `src/python/prologue/host/cli.py` 与 `tests/python/test_host_orchestration.py` 2 个新增文件）
- **仲裁者**：Phase 8 Round 1 Review Arbiter（`p8-rev-merge-r1`）
- **仲裁输入**：独立审查草案 `review-r1.a.md`（`PASS` / 0 Must Fix）与 `review-r1.b.md`（`REDO` / 1 Must Fix），已逐项对照实时工作区源码、静态文档与运行验证独立复核；本定稿落盘后两份临时草案即刻删除。
- **权威依据**：`AGENTS.md`（§1–§2）、`.agents/skills/{python-dev,codebase-design,ponytail}`、`swarm-workflow.md`（§4 四层审查宪法与 Step 5 仲裁纪律）、`phase8/plan.md`

---

## 一、总体结论

- **Verdict**：**`REDO`**
- **Must Fix**：**1 项**（`MF-1`，仅涉及 `docs/design/templates.md` 与 `docs/design/architecture.md` 共 3 处已证实的静态文档事实偏差/计划必删项遗漏）
- **Suggestions**：**6 项**（均非阻塞；其中 1 项属 `architecture.md:30` 同文件措辞对齐可在 R2 顺手微调，其余 5 项归 Phase 9/10）

> **Round 2 最小返工红线**：本轮全部 Python 生产代码（32 文件）、6 处已登记跨闭包接缝（S1–S6）、统一根单元测试 `tests/python/test_host_orchestration.py` 以及 Gate 1–4 离线实证均已 **100% 达标且零代码阻塞项**。Round 2 仅须对 `docs/design/templates.md` 与 `docs/design/architecture.md` 执行外科手术式文字修订（3 处 MF-1 + 可选 `architecture.md:30`），**严禁无故改动已通过的 Python 生产代码、测试或 Dockerfile**。

---

## 二、四支柱质量审计摘要与量化台账

### 2.1 四支柱量化台账（`__init__.py` + `__main__.py` + `host/**`，仲裁者独立 AST 复测）

| 指标 | 基线（`af5c648`） | Round 1 实测 | `plan.md` 目标 | 判定 |
| :--- | --: | --: | --: | :---: |
| 生产文件数 | 45 | **32**（净减 13：删 14，增 `host/cli.py`） | 32 | PASS |
| 总 LOC / 非空 SLOC | 5,639 / 4,675 | **5,523 / 4,677**（补全批量三档闭环与全量标注仍净降 116 LOC） | — | PASS |
| 生产 `raise` 数量 | 153 | **85**（净降 68，**-44.4%**；全为真实外部边界/预算/容器/schema 校验） | ≤ 85 | PASS |
| 生产 `isinstance` 数量 | 18 | **4**（`catalog.py=0`、`solver.py=0`；余下 4 处为异常分类或 JSON 入口） | ≤ 5 | PASS |
| `type()` 比较 / `from __future__` | 4 / 0 | **0 / 0**（JSON 整数防 `bool` 统一改用 Py3.11 `match`） | 0 / 0 | PASS |
| 未标注函数 / 总函数 | 217 / 311 | **0 / 278**（100% 纯 Python 3.11 类型标注） | 0 / 全部 | PASS |
| MaxNB（最大连续非空行） | 56 | **25**（`catalog.py:269-293`、`solver.py:277-301`） | ≤ 25 | PASS |
| 缩进块内双空行 / 缺 UTF-8 读写 | >0 / >0 | **0 / 0** | 0 / 0 | PASS |
| `src/` 下新增测试文件 | 0 | **0**（正式测试统一落点 `tests/python/test_host_orchestration.py`） | 0 | PASS |
| 活动源码死符号引用（`src/example/tests`） | — | **0**（仅未改动 `kv_scopes.py:8,38` 标准库 `contextvars.copy_context` 字面撞名） | 0 | PASS |
| `docs/design/*.md` + `README.md` 审计 | — | **29 链接 0 断链 / 0 跨层 / 0 禁用词**，但通读核验检出 **3 处事实错误/漏删** | 事实 100% 一致 | **REDO (MF-1)** |

### 2.2 分支柱实质结论

1. **支柱一：顶层架构与物理/业务主线正确性（PASS）**
   - **批量 `--collect-gaps` / `--gap-fallback-ns` 与外推/拓扑全链贯通**：`host/workflow/{options,prediction,exploration}.py` 与 `host/cli.py` 严格对齐上游 C++23 `serve`（`--collect-gaps /output/cost-gaps.json`）与 `serve-batch`（无值 `--collect-gaps` + `gaps_collected` 回执）合同；单点入口阻止与 `--execution-trace` / `--execution-inputs` / `--details` / `given_work_ns` 混用并拒绝 `bool` 冒充整数；`PredictionProcess.gap()` 按 `template-gap.json → cost-gap.json → cost-gaps.json`（仅 `status == "gaps_found"`）顺序处理并逐条为 `invocation` 补全 `native_inputs`，有缺口绝不产虚假 `result.json`。`PredictionProcess.basis()` 纳入 `program_identity`、残差成本、`LibraryRelease.routed_cost_identity(config_id)` 与完整预测策略摘要。
   - **纯核三档规划、15 类原语精确反演与池化增量发布**：`host/performance/requirements.py` 保持零 I/O、零 Docker、零 SGLang 耦合，`unpack_gap_report()` 剥离 `domain_index`/`definition_index`/`count` 保持 `content_id` 确定性，`plan_tiered_gaps()` 按 `HARDWARE_GLOBAL → TOPOLOGY_LINK → CONFIG_PRIVATE` 原语 + 残差排序并诚实隔离 `duration_overflow`/`missing_axis` 至 `unplanned`；`CostRequirements.query()`/`check()` 仅透传 `--extrapolation`/`--max-extrapolation-ratio`（未误传 `--topology-context`）。`sglang/acquisition/primitive_recipes.py` 实现 15 类原语反演与前向特征 100% 校验（含 FP16 `moe_grouped_gemm`/`embedding` 显式写入 `geometry["dtype"]`），`ep_alltoall` 单 rank 缺口诚实抛 `EvidenceGap("unbound_primitive_geometry")`，`qualify()` 统一注入 `provenance["native_recording"] = recording.attempt_id`。
   - **原子存储与 `storage_bytes == 0` 语义**：`host/performance/fitting.py::merge_fitted_costs()` 与 `host/libraries/increment.py` 清晰三分 `"records"`/`"samples"`/structure，以相对便携路径落盘 `primitive-samples/<digest>.json` 并池化重拟合受更新分区且保留预导入模型；`host/libraries/store.py` 删去 `.pending.json`，在阻塞 `.library.lock` 内清扫残留 `.staging-*`、硬链接构造 `.staging-<id>`、以最终 `identity` 回调 `before_commit(staged, identity)`（根治 `AcquisitionBudget.published_bytes()` 归零隐患）、原子改名并切换 `current.json`；`LibraryRelease.publish_from_production()` 通过 `domain_of` 回调避免 `host/libraries -> sglang` 反向依赖。`Replenishment.advance()` 完成 Wave 0–4 合批推进与防死循环，`--deployment --storage-bytes 0` 允许只读查库并在零落盘下诚实回报 `allowance_exhausted`（无 `--deployment` 时 `storage_bytes=0` 明确拒收）。
2. **支柱二：功能删减彻底度与范围纪律（PASS）**
   - `plan.md` §2.2 D1–D7 100% 物理落盘：`host/registry.py`、`host/cli/` 9 文件及 `configure=` 二段篡改、`host/acquisition/{costs,adapters}.py`、`host/workflow/{targets,report}.py` 全部删除；`TransportSamples`、`CostAcquisitionOptions`、`run_worker`/`_sample_in_worker`、`retire_projection`/`usage`、`HostWindow`/`SGLangSampling`、`local_core`（26 处分支）、`BinarySnapshot`、`.staging/draft->ready`、`.pending.json`、`SourceProductions`、`sampling_sources`、`available_queries`、`required_services`/`unresolved_services`、`copy_context` 与 `local_recipes.py:312-314` 僵尸 `required_work` 全部清零。
   - 单模块 `host/cli.py`（367 行）收口 5 域 12 命令，改动严格限定于主责闭包 + 6 处已登记接缝（S1–S6）+ 根 `tests/python/test_host_orchestration.py`，零 Dockerfile 修改、零越界漂移。
3. **支柱三：代码精简度与防御噪音清理（PASS）**
   - `raise` 净降 44.4%（153 → 85），`isinstance` 降至 4，`type()` 比较清零；零同仓兄弟猜忌、零读盘自哈希、零写后拉 Docker 自查；全部 Never-Cut 安全底线（单写者锁、原子发布、崩溃保守扣费、容器回收、`--runtime runc --network none`、`--runtime ascend`、`--local-shards`、`asset_path()` 防逃逸、训练隔离与封印）完好保留。
4. **支柱四：现代 Python 3.11 工程质量、根测试与静态文档收口（代码/测试 PASS，静态文档 MF-1 阻塞）**
   - 生产代码与 `tests/python/test_host_orchestration.py`（603 行，覆盖 6 大契约组、无防御性废桩）在 Python 3.11.15 与 Python 3.12.3 双运行时全绿，`ruff check --target-version py311` 与 `ruff format --check tests/python` 零告警，段落留白清晰（MaxNB 56 → 25）。
   - `docs/design/{performance,user_contract,development,engineering_constraints,verification}.md` 与 `README.md` 经逐篇对照源码、命令表与 CMake/Docker 实测确认准确无误；仅 `docs/design/templates.md`（2 处）与 `docs/design/architecture.md`（1 处）存在明确事实偏差，构成唯一阻塞项 `MF-1`。

---

## 三、双独立审查分歧仲裁表（Draft A vs Draft B）

| 编号 | 争议 / 提报议题 | Draft A 立场 | Draft B 立场 | 仲裁者实时源码核验与终审裁决 |
| :---: | :--- | :--- | :--- | :--- |
| **1** | **总体 Verdict 与 `docs/design/{templates,architecture}.md` 3 处事实偏差** | 判 `PASS`；未检出 `templates.md:124,143`，仅将 `architecture.md:166` 记入 Sug-4 | 判 `REDO`；将 3 处合并记为唯一阻塞项 `MF-1` | **采纳 B，确认为 `Must Fix`（`MF-1`）**。实码核验全部坐实：① `grep -rn "initial_inputs" src/ tests/` 命中 **0**，`templates.md:124` 残留已删 `initial_inputs=ready` 合同（违背 `plan.md` §2.5 L351 必删项）；② `grep -rn "describe_work" src/ tests/` 证明 `describe_work()` 唯一定义于 C++23 [`work_features.cpp:351`](file:///home/prologue/src/engine/core/performance/work_features.cpp#L351)，`templates.md:143` 本轮新写“SGLang 的多级 `describe_work()`”将跨语言边界写反；③ `integrations/platforms/ascend/` 无参考验证模块，`architecture.md:166` 残留“和独立参考”（违背 `plan.md` §2.5 L349 必删项）。Phase 8 显式承担全仓静态文档收口，新引入的跨语言架构事实错误与漏删计划必删项均属真实交付缺陷，且修复仅动 2 篇文档 3 句话、零代码风险。 |
| **2** | `docs/design/architecture.md:30` Mermaid 节点“首处缺口”措辞 | 非阻塞 Sug-4 | 非阻塞 Sug-3 | **共识采纳为非阻塞 `Suggestion`（S1）**。L30 写“首处缺口”，可顺手在 R2 修改 `architecture.md` 时同步为“首处或批量缺口”以呼应 L48。 |
| **3** | `primitive_recipes.py:131` `_norm()` 候选 `head_dim` 缺隐式回退 | 非阻塞 Sug-3 | 非阻塞 Sug-2 | **共识采纳为非阻塞 `Suggestion`（S2）**。核查 L131 与 L257 `_heads()` 属实；当前 Qwen3 显式声明 `head_dim`，留 Phase 9 顺手对齐即可，不触发 R2 代码返工。 |
| **4** | 轻微空行排版（`release.py:159`、`budget.py:50`、`prediction.py:221`、`solver.py:284`、`fitting.py:331`） | 非阻塞 Sug-2（前 3 处） | 非阻塞 Sug-4（全部 5 处） | **核实有效，归入非阻塞 `Suggestion`（S3）**。均不影响 `MaxNB ≤ 25` 与缩进双空行清零指标，留 Phase 9 统一打磨。 |
| **5** | 两处类型标注精度（`release.py:227` `routed_costs` 返回值；`requirements.py:422` `MeasuredWork.uncovered` 参数） | 非阻塞 Sug-1 | 未提及 | **核实有效，归入非阻塞 `Suggestion`（S4）**。`release.py:230` 实际返回 `dict[str, list[dict]]`；`local_recipes.py:181,555` 确实传 `None, None` 给 `uncovered()`；零运行时影响，留 Phase 9 收紧。 |
| **6** | `increment.py:195` `primitive_sources` 直接覆写 vs 并集 | 非阻塞 Sug-5 | 未提及 | **核实有效，归入非阻塞 `Suggestion`（S5）**。`sorted(set(fitted["primitive_sources"]) | primitive_sources)` 可同时兼顾 holdout-only 原语表与预导入来源，留 Phase 9 微调。 |
| **7** | `host/cli.py:117-133` `predict_explore()` 参数组合校验后置于 `ExplorationTask` 构造 | 未提及 | 非阻塞 Sug-1 | **核实有效，归入非阻塞 `Suggestion`（S6）**。前置校验可在缺参时零 Docker inspect 快速报错，留 Phase 9 顺手优化。 |
| **8** | `sglang/acquisition/contracts.py:146-151` 跨配置少卡 `full` 部署误拦单卡 Tier 1 原语风险 | 未提及 | 非阻塞 Sug-5（明确标注 Phase 9/10） | **核实有效，作为跨阶段架构备忘留归 Phase 9/10（S6 附注）**。`contracts.py` 属 Phase 8 范围外文件，严格遵守不越界扩散原则。 |

---

## 四、Must Fix（阻塞项，共 1 项）

### MF-1：`docs/design/{templates,architecture}.md` 存在 3 处已证实的静态文档事实错误/必删项遗漏

- **锚点与实证**：
  1. [`docs/design/templates.md:124`](file:///home/prologue/docs/design/templates.md#L124)
     - 现文：`……单独执行给定图须显式声明 initial_inputs=ready 并提供非负耗时，仅用于核对图推进。`
     - 依据：全仓 `grep -rn "initial_inputs" src/ tests/` 为 **0 命中**（`prologue execute` 已彻底删除），且 `phase8/plan.md` §2.5（L351）已将其列为 `templates.md` 必删项。
  2. [`docs/design/templates.md:143`](file:///home/prologue/docs/design/templates.md#L143)
     - 现文：`结构化原语由 SGLang 的多级 describe_work() 提取物理操作、参数关系和运行时形状。通过原语单源词表归一化到 NativeSpan::primitives 与 PrimitiveStepSpec 的声明，粗图和模板保持几何与段内次序。`
     - 依据：本轮新增语句将跨语言职责写反。`describe_work()` 唯一定义于 **C++23 引擎** [`src/engine/core/performance/work_features.cpp:351`](file:///home/prologue/src/engine/core/performance/work_features.cpp#L351)（依次按声明原语 → 拷贝 → 通信生成 `WorkDescriptor`），SGLang Python 侧不存在 `describe_work()`，而是在原生观察钩子（`sglang/observation/{model,primitives}.py`）直接写出结构化原语声明并落入 `NativeSpan::primitives` / `PrimitiveStepSpec`。
  3. [`docs/design/architecture.md:166`](file:///home/prologue/docs/design/architecture.md#L166)
     - 现文：`Ascend 持有物理部署、原始记录、解释和独立参考。`
     - 依据：`src/python/prologue/integrations/platforms/ascend/` 不包含任何参考核验模块（独立参考 `ReferenceRecording` 唯一归属紧邻 L167 的 `src/python/prologue/verification/`），且 `phase8/plan.md` §2.5（L349）已将“Ascend 独立参考”列为 `architecture.md` 必删项。
- **最小改法（仅改这 2 篇文档，零代码/测试改动）**：
  1. 删除 `docs/design/templates.md:124` 末尾的“单独执行给定图须显式声明 `initial_inputs=ready` 并提供非负耗时，仅用于核对图推进。”一句；
  2. 将 `docs/design/templates.md:143` 改写为准确分工：SGLang 观察适配层（`observation/model.py` 与 `primitives.py`）直接提取结构化原语声明并经单源词表落入 `NativeSpan::primitives` 与 `PrimitiveStepSpec`，C++23 引擎由三级 `describe_work()`（声明原语 → 拷贝 → 通信）统一求值特征与分区，粗图和模板保持几何与段内次序，框架类名留在采集适配层；
  3. 将 `docs/design/architecture.md:166` 中的“Ascend 持有物理部署、原始记录、解释和独立参考。”改为“Ascend 持有物理部署、原始记录与解释。”。

---

## 五、Suggestions（非阻塞建议，共 6 项）

1. **顺手同步 `architecture.md:30` Mermaid 节点文案**（R2 修改 `architecture.md` 时可一并改）：将 [`docs/design/architecture.md:30`](file:///home/prologue/docs/design/architecture.md#L30) 的“首处缺口”更新为“首处或批量缺口”，与 L48 呼应。
2. **对齐 `_norm()` 的 `head_dim` 回退推导**（留 Phase 9）：[`primitive_recipes.py:131`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L131) 参考同文件 `_heads()`（L257）补充 `model["hidden_size"] // model["num_attention_heads"]` 回退，以兼容省略显式 `head_dim` 模型的 QK-norm。
3. **清理 5 处微排版空行**（留 Phase 9）：移除 [`release.py:159`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L159)、[`budget.py:50`](file:///home/prologue/src/python/prologue/host/acquisition/budget.py#L50)、[`prediction.py:221`](file:///home/prologue/src/python/prologue/host/workflow/prediction.py#L221) 在 `def` 后的多余空行；在 [`solver.py:284`](file:///home/prologue/src/python/prologue/host/performance/solver.py#L284) 与 [`fitting.py:331`](file:///home/prologue/src/python/prologue/host/performance/fitting.py#L331) 独立注释上方补一行空行。
4. **收紧两处静态类型标注**（留 Phase 9）：[`release.py:227`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L227) `routed_costs` 返回标注改为 `tuple[dict, dict[str, list[dict]]]`；[`requirements.py:422`](file:///home/prologue/src/python/prologue/host/performance/requirements.py#L422) `MeasuredWork.uncovered` 放宽为 `model: ModelRunner | None = None, directory: Path | None = None`。
5. **稳健化 `increment.py:195` 来源表合并与 `cli.py:117` 缺参前置校验**（留 Phase 9）：[`increment.py:195`](file:///home/prologue/src/python/prologue/host/libraries/increment.py#L195) 改为 `sorted(set(fitted["primitive_sources"]) | primitive_sources)`；[`host/cli.py:117-133`](file:///home/prologue/src/python/prologue/host/cli.py#L117-L133) 将 `require(...)` 与无 `--deployment` 预算参数拒收前置到构造 `ExplorationTask` 之前。
6. **跨阶段架构备忘（留 Phase 9/10，不在 Phase 8 范围内）**：未改动的 [`sglang/acquisition/contracts.py:146-151`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py#L146-L151) 中 `check_local_placement` 对非 `single_device` 部署按 `max(worker_roles) >= len(physical_devices)` 前置拦截；未来跨配置探索若在少卡 `full` 部署上补采来自更多卡配置的单卡 Tier 1 原语（如 `dense_gemm`），会被误拦为 `missing_physical_workers`，建议在 Phase 9/10 按原语 `peers` 细化检查边界。

---

## 六、完整验证复核台账（Verification Ledger）

全部容器执行均在 `--rm --runtime runc --network none` 及 `/home/prologue:ro` 只读挂载下完成，工作区零污染、零自有容器残留。

| 门禁 | 复核来源与执行范围 | 实测观察结果 | 判定 |
| :--- | :--- | :--- | :---: |
| **Gate 1 · 静态、AST 与死符号** | **仲裁者独立复跑**：`ruff check --target-version py311 --no-cache src example tests`；`ruff format --check --no-cache tests/python`；`git diff --check`；Py3.12 AST/死符号/已删路径脚本；Py3.11 `compileall` | `All checks passed!`；`2 files already formatted`；`git diff --check` 退出 `0`；Py3.11 `compileall` 退出 `0`；实测 `FILES=32, LOC=5523, SLOC=4677, RAISE=85, ISINSTANCE=4, TYPE_CMP=0, FUTURE=0, UNANN=0/278, MAX_NB=25, TRUE_INDENT_DB=0, NO_UTF8=0`；6 处待删路径全部不存在；活动源码 19 项死符号 0 有效命中（仅无关 stdlib `contextvars.copy_context`） | **PASS** |
| **Gate 2 · 构建、CTest 与双运行时测试** | **仲裁者独立复跑**：Py3.12（`prologue-modeling:ubuntu24.04`）`tests/python` + `prologue.verification.tests`；Py3.11.15（`prologue-phase3-sglang:local`）`tests/python`<br/>**A & B 双独立交叉印证**：新鲜 Release CMake 构建（60/60）+ `ctest` + 带 `PROLOGUE_BINARY` 的 Py3.12 `tests/python` | 仲裁者复跑：Py3.12 `tests/python` 25 tests OK（无二进制时 skipped=8, 1.95s）、`prologue.verification.tests` **8/8 OK**（0.012s）；Py3.11 `tests/python` **25 tests OK (skipped=5)**（9.463s）。A/B 双独立实跑：CMake Release 60/60 成功，CTest **5/5**（0.06s），Py3.12 带真二进制 `tests/python` **25 tests OK (skipped=3)**（`EngineCostParityTests` 实跑 Release `prologue cost-points` 3 档 0 ns 一致，2.06–2.19s） | **PASS** |
| **Gate 3 · 离线 Wheel、CLI 与 Dockerfile** | **仲裁者直读核验**：`pyproject.toml`、`__main__.py`、`host/cli.py`、`docker/images/{control,sglang}/Dockerfile`、`docker/compose/inference.yml`<br/>**A & B 双独立交叉印证**：建模容器临时 venv 离线 wheel 安装 + `cd /` 测 12 命令 `--help`、5 项废弃入口与 `library inspect` | `prologue-cli = "prologue.host.cli:main"` 及 `share/prologue/performance_catalog.json` 完整；两份 Dockerfile 零 `prologue.host` 依赖且 `COPY` 源均有效；A/B 双独立实测全部 12 命令 `--help` 退出 `0`、5 项已删命令/参数全部被拒收（退出码 `2`）、`library inspect` 正常输出 `qwen8-tp2/shared-release` 摘要（`template_count=58, hardware_global=13, topology_link=39, primitive_sources=1`） | **PASS** |
| **Gate 4 · 真引擎 + Control 离线 E2E** | **A & B 双独立交叉印证**：使用新鲜 Release `prologue` + 基于未改动 `docker/images/control/Dockerfile` 离线构建的临时控制镜像（结束后即时清理），依次实跑 `plan.md` §4 Gate 4 全部 5 项子场景及 Phase 4 真实 `scan-primitive-final/gaps.json` 反演 | ① `predict run --collect-gaps --gap-fallback-ns 100000 --extrapolation controlled` 退出 `1`，无虚假 `result.json`，产出有效 `cost-gaps.json`（`long-decode-c1` 111 唯一缺口 / 556,632 命中，111/111 `native_inputs` 自动绑定；`var-concurrency-r4` 522/522 绑定），`plan_tiered_gaps()` 准确分流；Phase 4 `hccl_allreduce` 4 条跨 rank 缺口准确去重为 2 条并 100% 精确反演；② `given_work_ns`、已覆盖库零缺口 `--collect-gaps`（`status="complete"` + `result.json`）及 `PredictionSession`（`complete` 与 `gaps_collected` 回执）全通；③ `predict explore` 无 `inputs/prologue` 与 `.staging`，二次复跑 100% 命中缓存；`--deployment --storage-bytes 0` 回报 `cost_gap` + `allowance_exhausted` 且零创建 `acquisition/`、零库写入；④ `cost fit --primitive-samples --gap --binary` + `library publish --from-release` + `library inspect` 输出 `hardware_global=13, topology_link=39, cost_domains=11, primitive_sources=1`；⑤ `verify structure --compare-only` 返回 `actions_matched`（1,102 actions），`verify autonomous --sealed-prediction` 返回 `status=compared, training=separate` | **PASS** |
| **Gate 5 · 静态文档审计** | **仲裁者独立复跑 + 全文逐篇核验**：自动化扫描 7 篇 `docs/design/*.md` + `README.md` 链接/跨层/25 组禁用词 + 全文人工对照源码核对（`grep initial_inputs`、`grep describe_work`、`find platforms/ascend`、`verification/` 符号、`commands.cpp`、`workers/capture.py`） | 自动扫描 `DOC_LINKS=29, BROKEN=0, CROSS=0, OBS_HITS=[]`；其余 5 篇设计文档与 `README.md` 事实准确；**独立人工核验确认 `docs/design/templates.md:124,143` 与 `docs/design/architecture.md:166` 存在 3 处事实错误/漏删（记入 MF-1）** | **FAIL (MF-1)** |
