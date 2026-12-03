# Phase 8 Round 2 权威审查定稿（`review-r2.md`）

- **审查对象**：分支 `physics-modeling-and-modernization`，相对基线 `HEAD = af5c648` 的 Phase 8 完整未提交工作区变更（52 个代码/文档/`pyproject.toml` 追踪路径修改/删除 + `phase8/plan.md` + `src/python/prologue/host/cli.py` 与 `tests/python/test_host_orchestration.py` 2 个新增正式文件），重点复核 Round 2 针对 [`review-r1.md`](review-r1.md) 中 `MF-1` 与可选 Suggestion #1 的最小返工闭环
- **仲裁者**：Phase 8 Round 2 Review Arbiter（`p8-rev-merge-r2`）
- **仲裁输入**：独立审查草案 `review-r2.a.md`（`PASS` / 0 Must Fix）与 `review-r2.b.md`（`PASS` / 0 Must Fix），仲裁者已逐条对照实时源码、静态设计文档、时间戳/diff 指纹与只读容器复跑结果独立核验；本定稿落盘后两份临时草案即刻删除。
- **权威依据**：[`AGENTS.md`](../../../../AGENTS.md)（§1–§2）、[`swarm-workflow.md`](../swarm-workflow.md)（§4 四层审查宪法与 Step 5 仲裁纪律）、[`plan.md`](../plan.md)、[`review-r1.md`](review-r1.md)

---

## 一、总体结论

- **Verdict**：**`PASS`**
- **Must Fix**：**0 项**
- **Suggestions**：**0 项新增**（Round 1 原 Suggestion #1 已于本轮同步落地；其余 5 项非阻塞建议原样移交 Phase 9/10，详列于 §五）

Round 2 严格遵守 `review-r1.md` 的最小返工红线：全仓仅修订 [`docs/design/templates.md`](../../../../docs/design/templates.md) 与 [`docs/design/architecture.md`](../../../../docs/design/architecture.md) 两篇静态文档，**`MF-1` 全部 3 处缺陷与可选 Suggestion #1 均经实时源码独立核验 100% 闭合**；全部 32 个 Python 生产文件、6 处已登记跨闭包接缝（S1–S6）、根单元测试 [`tests/python/test_host_orchestration.py`](../../../../tests/python/test_host_orchestration.py)、C++23 引擎、探针、验证模块与 Dockerfile 均保持**零改动、零漂移**；Gate 1–5 全部收口，满足 Phase 8 `PASS` 与阶段提交推送条件。

---

## 二、`MF-1` 闭合与零非预期漂移独立核验

### 2.1 `MF-1`（3 项）与可选 Suggestion #1 实码闭环表

| 编号 | 修订锚点 | Round 2 现文核验 | 仲裁者实时源码独立实证 | 闭环判定 |
| :---: | :--- | :--- | :--- | :---: |
| **MF-1.1** | [`docs/design/templates.md:124`](file:///home/prologue/docs/design/templates.md#L124) | 末尾已完整删除“单独执行给定图须显式声明 `initial_inputs=ready` 并提供非负耗时，仅用于核对图推进。”一句，段末收束于历史事件回收合同 | `grep -rn "initial_inputs" src/ tests/ docs/design/ README.md` 实测 **0 命中**；`plan.md` §2.5（L351）必删项彻底清零 | **CLOSED** |
| **MF-1.2** | [`docs/design/templates.md:143`](file:///home/prologue/docs/design/templates.md#L143) | 清晰界定双语言职责：SGLang 观察适配层（`observation/model.py` 与 `observation/primitives.py`）直出结构化原语声明，经原语单源词表归一化进入 `NativeSpan::primitives`（步骤以 `PrimitiveStepSpec` 表达），粗图与模板保持几何与段内次序；C++23 引擎三级 `describe_work()` 按“声明原语 → 拷贝 → 通信”优先顺序生成 `WorkDescriptor` 统一求值特征与分区，框架类名留在采集适配层 | 逐行核实 [`sglang/observation/model.py:145-210`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/model.py#L145-L210) 与 [`sglang/observation/primitives.py:33-90`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/observation/primitives.py#L33-L90) 构造 `PrimitiveStep` 并写入 `primitives=[step]`；[`observation.hpp:42`](file:///home/prologue/src/engine/core/graph/observation.hpp#L42) 定义 `NativeSpan::primitives`、[`types.hpp:26`](file:///home/prologue/src/engine/core/graph/types.hpp#L26) 定义 `PrimitiveStepSpec`、[`graph.hpp:66`](file:///home/prologue/src/engine/core/graph/graph.hpp#L66) 与 [`library.hpp:42`](file:///home/prologue/src/engine/core/templates/library.hpp#L42) 保持粗图与模板原语次序；`grep -rn "describe_work" src/ tests/` 证实 [`work_features.cpp:351-359`](file:///home/prologue/src/engine/core/performance/work_features.cpp#L351-L359) 唯一定义 `describe_work()` 且严格依序派发 `describe_declared_primitives` → `describe_copy` → `describe_communication` | **CLOSED** |
| **MF-1.3** | [`docs/design/architecture.md:166`](file:///home/prologue/docs/design/architecture.md#L166) | 已由“Ascend 持有物理部署、原始记录、解释和独立参考。”修订为“Ascend 持有物理部署、原始记录与解释。” | 实查 [`src/python/prologue/integrations/platforms/ascend/`](file:///home/prologue/src/python/prologue/integrations/platforms/ascend) 全部 19 个文件（`analysis/`、`host/`、`runtime/`、`clock.py`、`placement.py`、`spec.py`、`trace_store.py`）确认无参考核验模块；独立参考唯一归属紧邻 L167 的 [`src/python/prologue/verification/`](file:///home/prologue/src/python/prologue/verification)；全文检索“独立参考”仅合法出现于 [`docs/design/user_contract.md:90,94`](file:///home/prologue/docs/design/user_contract.md#L90-L94)（独立完整拓扑验证原则）；`plan.md` §2.5（L349）必删项彻底清零 | **CLOSED** |
| **Sug #1（可选）** | [`docs/design/architecture.md:30`](file:///home/prologue/docs/design/architecture.md#L30) | Mermaid 节点更新为 `请求指标：TTFT / TPOT / 吞吐 / 首处或批量缺口` | 与同文件 L48 `--collect-gaps` 批量缺口闭环及 `user_contract.md`、`performance.md` 保持一致 | **DONE** |

### 2.2 Round 1 → Round 2 零非预期变更取证

1. **文件修改时间（mtime）锁定**：`review-r1.md` 定稿于 `2026-12-04 04:15:20 +0800`（`1796328920.128`）。仲裁者脚本遍历 `src/`、`tests/`、`docker/`、`example/`、`pyproject.toml`、`README.md` 与 `docs/design/` 全部文件，mtime 晚于 `review-r1.md` 的文件**仅有两篇**：`docs/design/architecture.md`（`04:17:23`）与 `docs/design/templates.md`（`04:18:15`）。
2. **变更集合与范围外零 diff**：
   - `git diff --name-status HEAD -- src tests docker example pyproject.toml README.md docs/design` 精确保持 **52** 个预期已追踪路径（14 删 + 38 改），加 `phase8/plan.md` 共 53 个追踪路径；新增正式文件仅 `src/python/prologue/host/cli.py` 与 `tests/python/test_host_orchestration.py`，零临时脚本或散落测试。
   - `git diff HEAD -- docker/ src/engine/ src/probes/ src/shared/ src/python/prologue/verification/ src/python/prologue/common/ src/python/prologue/workers/ src/python/prologue/integrations/platforms/ example/` 输出为 **0 行**。
3. **AST 指纹逐项恒等**：建模容器独立复跑 AST 与死符号扫描结果与 `review-r1.md` 台账逐项一致，确认 Round 1 已通过的 Gate 2（Release 构建 + CTest + Py3.11/Py3.12 真二进制单测）、Gate 3（离线 Wheel + 12 CLI 命令 + Dockerfile 核验）与 Gate 4（真引擎 + Control 容器 5 场景离线 E2E）实证继续 100% 有效。

---

## 三、四支柱质量宪法终审确认

### 3.1 量化台账（`__init__.py` + `__main__.py` + `host/**`，仲裁者 Round 2 独立复测）

| 指标 | 基线（`af5c648`） | Round 2 独立复测 | `plan.md` 目标 | 判定 |
| :--- | --: | --: | --: | :---: |
| 生产文件数 | 45 | **32**（净减 13；6 处待删路径均不存在） | 32 | **PASS** |
| 总 LOC / 非空 SLOC | 5,639 / 4,675 | **5,523 / 4,677**（净降 116 LOC） | — | **PASS** |
| 生产 `raise` / `isinstance` | 153 / 18 | **85**（-44.4%） / **4**（`catalog.py=0`、`solver.py=0`） | ≤ 85 / ≤ 5 | **PASS** |
| `type()` 比较 / `from __future__` | 4 / 0 | **0 / 0** | 0 / 0 | **PASS** |
| 未标注函数 / 总函数 | 217 / 311 | **0 / 278**（100% 纯 Python 3.11 类型标注） | 0 / 全部 | **PASS** |
| MaxNB / 缩进双空行 / 缺 UTF-8 读写 | 56 / >0 / >0 | **25**（`catalog.py:269-293`） / **0 / 0** | ≤ 25 / 0 / 0 | **PASS** |
| 活动源码死符号引用（19 项） | — | **0 有效命中**（仅未改动 `kv_scopes.py:8,38` 标准库 `contextvars.copy_context`） | 0 | **PASS** |
| `src/` 下新增测试文件 | 0 | **0**（正式测试统一收拢于 `tests/python/test_host_orchestration.py`） | 0 | **PASS** |
| `docs/design/*.md` + `README.md` 审计 | — | **29 相对链接 0 断链 / 0 跨层 / 27 组禁用词 0 命中 / 8 篇事实 100% 一致** | 100% 一致 | **PASS** |

### 3.2 分支柱终审结论

1. **第一层（顶层架构与物理/业务主线正确性）：PASS**
   - 批量 `--collect-gaps` / `--gap-fallback-ns` 与外推/拓扑全链贯通，严格对齐 C++23 `serve`/`serve-batch` 合同；纯核 `host/performance/requirements.py` 零 I/O、零框架耦合完成三档规划与 `duration_overflow`/`missing_axis` 诚实隔离；SGLang 侧 15 类原语精确反演且 `ep_alltoall` 缺口诚实抛 `EvidenceGap("unbound_primitive_geometry")`；`"records"`/`"samples"`/structure 三分增量池化重拟合与 `.library.lock` + `.staging-<id>` + `before_commit(staged, identity)` + `current.json` 原子发布闭环完整；`--deployment --storage-bytes 0` 只读查库零写库语义严格生效。`templates.md:143` 补正后，跨语言观察直出与 C++23 `describe_work()` 三级求值边界在代码与静态文档间 100% 统一。
2. **第二层（功能冗余性与高门槛删减彻底度）：PASS**
   - `plan.md` §2.2 D1–D7 全部废弃模块、平行轨、死分支（26 处 `local_core`）与单实现动态路由彻底清零；`host/cli.py` 单模块收口 5 域 12 命令；静态文档中全部过时机制（含 R1 检出的 `initial_inputs=ready` 与“Ascend 独立参考”）彻底清除，无兼容壳、无越界漂移。
3. **第三层（代码精简度与防御噪音清理）：PASS**
   - `raise` 净降 44.4%（153 → 85），`isinstance` 降至 4，`type()` 比较清零，零自产文件自哈希、零写后拉 Docker 自查、零同仓兄弟猜忌；全部 Never-Cut 安全与隔离底线完好无损。
4. **第四层（现代代码质量、空行可读性、统一根测试与静态文档收口）：PASS**
   - 全闭包 278/278 函数纯 Python 3.11 类型标注，段落留白清晰（MaxNB 56 → 25），`ruff check --target-version py311` 与 `ruff format --check tests/python` 零告警，Py3.11.15 / Py3.12.3 双运行时字节码与单测全通；`src/` 源码树洁净；7 篇 `docs/design/*.md` 与 `README.md` 与当前源码树互为唯一事实源。

### 3.3 双独立审查仲裁摘要（Draft A vs Draft B）

两份独立审查草案（`review-r2.a.md` 与 `review-r2.b.md`）在核心裁决上完全一致：均独立复核 `MF-1`（3 项）与可选 Suggestion #1 闭合、确认 Round 2 零代码/测试/Dockerfile 漂移、复测完全一致的 AST 与 Gate 5 量化指标，并一致给出 **`PASS` / 0 Must Fix / 0 新增 Suggestions**。两份草案仅在 Phase 9/10 移交建议的排版详略上略有差异（Draft A 合并概述，Draft B 保留逐项源码锚点）；本终稿采纳 Draft B 的逐项源码锚点清单，便于后续 Phase 9/10 直接承接，且已立即删除两份临时草案。

---

## 四、Must Fix（阻塞项）

无（**0 项**）。

---

## 五、Phase 9 / 10 非阻塞移交建议（Handoff Suggestions，共 5 项）

本轮无新增建议。以下 5 项均沿用 [`review-r1.md`](review-r1.md) 既定非阻塞建议（原 Suggestion #1 已于本轮合入 `architecture.md:30`），不阻塞 Phase 8 收口：

1. **对齐 `_norm()` 的 `head_dim` 隐式回退**（Phase 9）：[`primitive_recipes.py:131`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L131) 参考同文件 `_heads()`（L257）补充 `model["hidden_size"] // model["num_attention_heads"]` 回退，兼容省略显式 `head_dim` 模型的 QK-norm。
2. **清理 5 处微排版空行**（Phase 9）：移除 [`release.py:159`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L159)、[`budget.py:50`](file:///home/prologue/src/python/prologue/host/acquisition/budget.py#L50)、[`prediction.py:221`](file:///home/prologue/src/python/prologue/host/workflow/prediction.py#L221) 在 `def` 后的多余空行；在 [`solver.py:284`](file:///home/prologue/src/python/prologue/host/performance/solver.py#L284) 与 [`fitting.py:331`](file:///home/prologue/src/python/prologue/host/performance/fitting.py#L331) 独立注释上方补一行空行。
3. **收紧两处静态类型标注**（Phase 9）：[`release.py:227`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L227) `routed_costs` 返回标注改为 `tuple[dict, dict[str, list[dict]]]`；[`requirements.py:422`](file:///home/prologue/src/python/prologue/host/performance/requirements.py#L422) `MeasuredWork.uncovered` 放宽为 `model: ModelRunner | None = None, directory: Path | None = None`。
4. **稳健化来源表并集与 CLI 缺参前置校验**（Phase 9）：[`increment.py:195`](file:///home/prologue/src/python/prologue/host/libraries/increment.py#L195) 改为 `sorted(set(fitted["primitive_sources"]) | primitive_sources)`；[`host/cli.py:117-133`](file:///home/prologue/src/python/prologue/host/cli.py#L117-L133) 将 `require(...)` 与无 `--deployment` 预算参数拒收前置到构造 `ExplorationTask` 之前。
5. **跨阶段架构备忘（Phase 9/10，不在 Phase 8 范围内）**：未改动的 [`sglang/acquisition/contracts.py:146-151`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py#L146-L151) 中 `check_local_placement` 对非 `single_device` 部署按 `max(worker_roles) >= len(physical_devices)` 前置拦截；未来跨配置探索若在少卡 `full` 部署上补采来自更多卡配置的单卡 Tier 1 原语（如 `dense_gemm`），会被误拦为 `missing_physical_workers`，建议在 Phase 9/10 按原语 `peers` 细化检查边界。

---

## 六、完整验证复核台账（Verification Ledger）

全部容器执行均在 `--rm --runtime runc --network none` 及 `/home/prologue:/repo:ro` 只读挂载下完成，工作区零污染、零容器残留。

| 门禁 | 复核来源与执行范围 | 实测观察结果 | 判定 |
| :--- | :--- | :--- | :---: |
| **Gate 1 · 静态、双运行时编译与 AST** | **仲裁者 Round 2 独立复跑**：`ruff check --target-version py311 --no-cache src example tests`；`ruff format --check --no-cache tests/python`；`git diff --check -- src tests pyproject.toml docs/design README.md`；Py3.12.3（`prologue-modeling:ubuntu24.04`）与 Py3.11.15（`prologue-phase3-sglang:local`）`compileall`；建模容器 AST 与死符号审计 | `All checks passed!`；`2 files already formatted`；`git diff --check` 退出 `0`；Py3.12 / Py3.11 `compileall` 均退出 `0`；AST 实测 `FILES=32, LOC=5523, SLOC=4677, RAISE=85, ISINSTANCE=4, TYPE_CMP=0, FUTURE=0, UNANN=0/278, MAX_NB=25 (catalog.py:269-293), INDENT_DB=0, NO_UTF8=0, STILL_EXIST=[]`；19 项死符号 0 有效命中 | **PASS** |
| **Gate 2 · 构建、CTest 与双运行时单测** | **仲裁者 Round 2 独立复跑**：Py3.12（`-w /repo` 只读挂载）`tests/python` + `prologue.verification.tests`<br/>**Round 1 延续有效（零代码/构建漂移证实）**：新鲜 Release CMake 构建（60/60）+ CTest（5/5）+ 带真二进制 Py3.12 `tests/python` + Py3.11.15 `tests/python` | 仲裁者 Round 2 复跑：Py3.12 `tests/python` **25 tests OK (skipped=8)**（1.556s）、`prologue.verification.tests` **8/8 OK**（0.012s）；结合零代码漂移取证，Round 1 验证的 Release 60/60、CTest **5/5**（0.06s）、带真二进制 Py3.12 **25 tests OK (skipped=3)**（`EngineCostParityTests` 3 档 0 ns 一致）及 Py3.11 **25 tests OK (skipped=5)** 全部持续有效 | **PASS** |
| **Gate 3 · 离线 Wheel、CLI 与 Dockerfile** | **Round 1 延续有效（零代码/`pyproject.toml`/Dockerfile 漂移证实）**：建模容器临时 venv 离线 wheel 安装 + `cd /` 测 12 命令 `--help`、5 项废弃入口与 `library inspect`，及两份 Dockerfile 核验 | 全部 12 命令 `--help` 退出 `0`、5 项已删命令/参数全部被拒收（退出码 `2`）、`library inspect` 正常输出三档摘要；`docker/` 目录相对 `HEAD` diff 为 **0 行**，零 `prologue.host` 依赖 | **PASS** |
| **Gate 4 · 真引擎 + Control 离线 E2E** | **Round 1 延续有效（零代码/引擎/镜像漂移证实）**：新鲜 Release `prologue` + 离线临时控制镜像依次实跑 `plan.md` §4 Gate 4 全部 5 项子场景及 Phase 4 真实 `gaps.json` 反演 | ① `predict run --collect-gaps` 退出 `1`、无虚假 `result.json`、产出有效 `cost-gaps.json` 且 `native_inputs` 全量绑定、`plan_tiered_gaps()` 准确分流与 Phase 4 `hccl_allreduce` 去重反演；② `given_work_ns`、零缺口 `--collect-gaps` 与 `PredictionSession` 全通；③ `predict explore` 无 `inputs/prologue`/`.staging`、二次命中缓存且 `--deployment --storage-bytes 0` 零写库报 `allowance_exhausted`；④ `cost fit` + `library publish --from-release` + `library inspect` 全通；⑤ `verify structure --compare-only` 与 `verify autonomous --sealed-prediction` 全通 | **PASS** |
| **Gate 5 · 静态文档全量审计与实码核验** | **仲裁者 Round 2 独立复跑 + 逐条源码核对**：扫描全部 7 篇 `docs/design/*.md` + `README.md` 相对链接、跨层引用与 27 组禁用模式（含 `plan.md` 25 项 + `initial_inputs` + `prologue execute`）；直读 `docs/design/{templates,architecture,user_contract}.md` 与对应 C++/Python 源码核验 `MF-1` 与 Sug #1 | `DOC_FILES=8, DOC_LINKS=29, BROKEN=[], CROSS=[], OBS_HITS=[]`；`MF-1.1` / `MF-1.2` / `MF-1.3` 与可选 Sug #1 全部经源码独立核实闭合；全部 8 篇静态文档与当前代码树 100% 互为唯一事实源 | **PASS** |
