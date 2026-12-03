# Phase 5 最终审查报告（Round 1 — 仲裁定稿）

- **审查窗口**：`2026-12-02_physics_modeling_and_modernization`（分支 `physics-modeling-and-modernization`，基线 `a320e4f`）
- **负责闭包**：`src/python/prologue/verification/` + `src/python/prologue/host/cli/commands/verify.py` + `example/`
- **审查依据**：`AGENTS.md` · `swarm-workflow.md` §4 四层宪法 · `phases/phase-5-verification-examples-rebuild.md` · `phase5/plan.md` · `python-dev` / `codebase-design` / `ponytail`
- **仲裁说明**：由 `p5-rev-merge-r1` 综合核验两份独立审查草案（Draft A / Draft B）并直接对照工作树全部 13 个文件源码与独立复测结果定稿。

---

## 一、总体结论

**最终裁决：`PASS`**（`Must Fix`: **0 项**；`Suggestions`: **5 项**）

本轮实现完整、严格地兑现了 Phase 5 清场重建目标：在**零越界修改**前提下，将全仓包袱最重的验证层与示例目录从 **66 生产文件 / 15,678 行**收口为扁平深模块化的 **12 生产文件 / 1,949 行**（含 `tests.py` 共 **13 文件 / 2,117 行**，生产代码净减 **87.6%**），生产 `raise` 从 **434 → 22**（**-94.9%**）、`isinstance(` 从 **60 → 2**（**-96.7%**）、`type(...) is` 从 **49 → 0**（**-100%**）。废弃 `verification/fixed/`、全部兄弟猜忌自审与影子模拟器、`scipy`/`sympy` LP、`ascend.reference`、`acquisition.reference`、`integrations.bindings` 动态路由以及 6 个历史 `example/` 脚本均整块清除。离线与实时双主线门禁（含 TP2 / PD / PP3 Gloo CPU 协议与自主盲测）均已独立复核通过，满足合入与推进 Phase 6 的全部条件。

---

## 二、四层质量审计摘要

### 1. 第一层：顶层架构与物理/业务主线正确性 — **PASS**

- **双主线抽象清晰、依赖方向干净**：验证层收敛且仅收敛为 `prologue verify structure`（含单阶段 `--compare-only` 离线直比与实测时序驱动全流程）与 `prologue verify autonomous`（含在线外推/拓扑透传与 `--sealed-prediction` 离线密码学封印核验），外加 `example/coarse_graph/` 3 个常青示例。全仓检索确认 `src/` 与 `example/` 零悬空引用，且零越界触碰 `src/engine/`、`src/probes/`、`platforms/`、`sglang/`、`host/cli/cli.py`、`host/registry.py`、`README.md`。
- **纯核 / 薄壳分离到位**：
  - `causal.py`（`CausalIndex`、`GraphProjection`、`BoundarySignature`、34 行纯 stdlib O(V+E) 两遍拓扑钳位 `realize_clocks()`、`ContextValues`、`TraceReader`）与 `contents.py`（`ActionIdentity`、`GraphContents`、`ActionBoundaries`、`compare_boundary_order`）均为 100% 纯核零 I/O；`realize_clocks()` 逆拓扑反传上界 + 正拓扑传播下界（穿透 `time_ns is None` 逻辑省略节点）数学严密，在 TP2 / PD / PP3 上均零冲突通过；
  - `inputs.py` 将纯核 `build_execution_inputs()`（layout 模式直出 `services: []`，彻底移除 `*-facts.json` 与 `platforms/ascend/reference/`）与薄壳 `extract_execution_inputs()` 清晰拆分；
  - `case.py` 完整覆盖 TP / PD（`kv-pools` + `protocol_states` + `reservation_receipts`）/ PP（Gloo 线程序 + 2-peer `cpu_messages`），并正确适配 Phase 3 重构后的 `protocol/rank-{r}.json` `transport` 字段；`structure.py` 对 `rejected_layout` 与非流内 PP CPU 协议点的处理与 C++ `ExecutionTrace` 契约一致；
  - `common.py` + `autonomous.py` 严格执行模板 `recordings` 与 Phase 2 v2 `costs.json`（含 `sources`/`sample_recordings` 及 `shared_models`/`domains` 下全部 `primitive_training`）双向训练隔离、`--latency-only` 参考准入、外推/拓扑透传与紧凑 `extrapolation` 摘要输出。
- **Gate 4 实时 `verify autonomous` 跨阶段资产漂移核验（非 Phase 5 缺陷）**：
  - 使用新鲜 `a320e4f` Release 引擎运行 Phase 2 归档库 `data/physics-probing/phase2/libraries/qwen8-tp2/release` 时，引擎返回 `cost_gap`（`model_ref=1568`、`work=host`、`missing_axis=batch.attention_pairs`）。经独立核查 `git show 0b441f0 -- src/engine/core/performance/work_features.cpp`，根因系 Phase 3 在 `work_features.cpp:95` 将 `reads_kv` 限定为 `kind != WorkKind::Host`，使现行引擎与 Phase 2 旧成本库存在跨阶段特征契约差；Phase 5 按边界不得改动 `src/engine/`，且 `verify autonomous` 诚实捕获 `cost-gap.json` 并返回 `VerificationStatus.COST_GAP`。
  - 使用同期 Phase 2 引擎（`build/phase2/release/prologue`）运行完全同一条在线 `verify autonomous --extrapolation controlled` 命令返回 `compared`，其 `accuracy`、`extrapolation`、`delta_from_baseline` 与 Gate 3 离线封印结果逐字段完全一致。

### 2. 第二层：功能冗余性与零历史兼容删除彻底度 — **PASS**

- **66 / 66 闭包文件全部闭环处置**：整包删除 `verification/fixed/`（8 文件 / 2,418 行）、全部旧子目录（`autonomous/`、`core/`、`structure/`、`structure/checks/`）、`engine.py`、`runner.py`（共 55 个旧验证文件）以及 `example/coarse_graph/` 6 个历史脚手架脚本（1,786 行），合计清场 **61 个冗余文件**，零兼容壳、零死支线。
- **CLI 与禁用依赖清零**：`host/cli/commands/verify.py` 彻底消除 `configure=` 双阶段钩子，仅保留 `structure` 与 `autonomous`，5 个废弃子命令（`source` / `fixed-graph` / `envelope` / `inputs` / `local-graphs`）均在 Python 3.11 / 3.12 下被 CLI 明确拒收；生产代码对 `scipy`、`sympy`、`ascend.reference`、`acquisition.reference`、`integrations.bindings`、`contributions(`、`peer_handoffs`、`schedule_diff`、`metrics_only` 的引用全部为 **0**。

### 3. 第三层：代码精简度与防御噪音清理 — **PASS**

| 量化指标（Phase 5 全闭包） | 基线（`a320e4f`） | Phase 5 硬红线 | Round 1 实测 | 净变化 | 结论 |
| :--- | --: | --: | --: | :--- | :---: |
| 生产文件数（不含 `tests.py`） | 66 | `== 12` | **12** | -81.8% | PASS |
| 总文件数（含 `tests.py`） | 66 | `== 13` | **13** | -80.3% | PASS |
| 生产代码总行数 | 15,678 | `<= 1,950` | **1,949** | -87.6% | PASS |
| 总行数（含 `tests.py`） | 15,678 | `<= 2,150` | **2,117** | -86.5% | PASS |
| 生产代码 `raise` 数量 | 434 | `<= 25` | **22** | -94.9% | PASS |
| 生产代码 `isinstance(` 数量 | 60 | `<= 6` | **2** | -96.7% | PASS |
| 生产代码 `type(...) is` 数量 | 49 | `== 0` | **0** | -100.0% | PASS |

- **22 处 `raise` 与 2 处 `isinstance(` 逐行复核**：`azure_workload.py` 4 处（外部 CSV 边界）、`run.py` 1 处（`SystemExit`）、`autonomous.py` 6 处（4 处外部 `PredictionSeal` 校验 + 2 处输出完整度与请求集一致不变量）、`case.py` 1 处（`joint_execution` 前置条件）、`causal.py` 2 处（判环 + `TimingUnavailable`）、`inputs.py` 4 处（`TimingUnavailable` 时序可行性）、`common.py` 4 处（`RecordedSubmissions` 时钟/覆盖/接收序）；2 处 `isinstance(` 仅位于 `contents.py:208` 递归 JSON 字典比对。**零兄弟猜忌与逐字段类型盘查**。
- **单测克制无膨胀**：`verification/tests.py` 共 168 行、8 个核心算法与领域不变量快测（Python 3.11 耗时 0.015s，Python 3.12 耗时 0.012s），零人工畸形负例测试。

### 4. 第四层：现代 Python 3.11 设计美感与空行可读性 — **PASS（附局部润色建议）**

- **现代 Python 3.11 风格与双运行时兼容**：规范采用 `StrEnum`、`@dataclass(frozen=True, slots=True)`、`TypedDict`、`TypeAlias`、`Self`、`match`/`case`、`datetime.UTC` 与显式 UTF-8 `Path`，无多余 `from __future__ import annotations`，零 Python 3.12+ 语法；`ruff check --no-cache src example`（`py311`）零告警，Python 3.11.15 与 3.12.3 行为完全一致。
- **空行节奏实测**：11 个生产 Python 文件合计 1,898 行、空行 260 行（总空行率 **13.7%**），模块/类/顶层函数间距清晰；局部因紧贴 `1,950` 物理行上限（当前 1,949 行）存在轻微挤压（`structure.py` 10.2%、`contents.py` 11.7%、`case.py` 12.4%），未构成难以阅读的严重代码墙，列为下方非阻塞建议。

---

## 三、Must Fix（阻塞项）

无（**0 项**）。

---

## 四、Suggestions（非阻塞改进建议）

以下 5 项均经源码核实、不阻塞本阶段合入，可在后续 Phase 8 收口或顺手润色时一并处理：

1. **移除 `example/coarse_graph/run.py:19,37-40` 未请求的半成品 `--deployment` 分支**：`run.py` 定位为纯 CPU 隔离离线探索示例（`--runtime runc --network none` 且第 35 行将 `libraries` 以 `readonly` 挂载），而 `predict explore --deployment` 会触发 `Replenishment` 写库与 NPU 采集，传入必然失败。建议删除该选项及对应 6 行转发代码，既消除误导又释放行数预算。
2. **移除 `src/python/prologue/verification/contents.py:276` 未使用的 `contexts` 形参**：`compare_boundary_order(..., contexts: ContextValues, ledger: FindingLedger)` 沿用了 `plan.md` 签名但函数体内从未读取 `contexts`，可同步精简 `structure.py:206` 与 `tests.py:76` 调用点。
3. **补足局部紧凑段落的空行呼吸感**：结合建议 1 与建议 4 释放的约 10 行预算，可在 `case.py:238,242`（`cpu_links()` 内嵌 `def point` 与 `def call` 前）、`case.py:186`（`pd_links()` 初始化与主循环间）、`contents.py:157-184`（`snapshot()` 端口段间）与 `structure.py:109-151`（`read()` 较长 `match` 分支前后）补加空行，同时仍稳居 `1,950` 行红线以内。
4. **删除 `src/python/prologue/verification/contents.py:55-58` 冗余往返包装 `ActionIdentity.group()`**：`structure.py:68-69` 已由 `graph` 提取出 `rank`，再将 `self.case.groups[rank]` 用 `.rsplit("/", 1)[0]` 拆开交由 `ActionIdentity.group()` 重新搜索 `call.enter` 拼回同一字符串，且全仓无其他调用者；可直接简化为 `group = self.case.groups[rank]` 并删除 `ActionIdentity.group()`（净省 4 行）。
5. **细化截断轨迹上未完成动作的返回结果判定（`src/python/prologue/verification/structure.py:195-199`）**：经核查 `src/engine/core/serving/controller/native.cpp:310,535`，`action_values` 与 `state_query` 分别在动作返回完成及控制面回传 `ReadResult` 后才写入轨迹；当 `--compare-only` 输入中途截断轨迹（`not trace.complete`）时，未达 `call.return` 的已配对动作在 `trace_values` 中为 `None`，会被额外记入 `action_results`/`query_outcome` 而将状态从 `INCOMPLETE` 误升为 `DIFFERENCES`。可在第 198 行补充 `and (trace.complete or returned in trace_values)`（或对 `outputs` 判 `returned in self.completed`）以保持截断态诊断精确。

---

## 五、验证复核与双审仲裁台账

### 5.1 独立验证复核汇总

| 门禁 | 复核内容与执行方 | 实测结果 | 结论 |
| :--- | :--- | :--- | :---: |
| **Gate 1（静态/双版本/瘦身）** | 仲裁者亲测：宿主机 `ruff check --no-cache src example`；隔离容器 Python 3.11.15（`prologue-control:stage2-qualified-hooks`）与 Python 3.12.3（`prologue-modeling:ubuntu24.04`）单测 + CLI 路由 + 5 个废弃子命令拒收；闭包量化红线与空行审计 | `All checks passed!`；8/8 单测通过（0.015s / 0.012s）；CLI 路由与旧命令拒收通过；`prod_files=12`、`total_files=13`、`prod_lines=1949`、`total_lines=2117`、`raise=22`、`isinstance=2`、`type_is=0`、禁用引用全为 0 | **PASS** |
| **Gate 2（离线结构直比）** | 仲裁者亲测：`prologue-modeling:ubuntu24.04`（无 `scipy`/`sympy`）离线运行 `verify structure --compare-only` 覆盖 TP2 / PD / PP3 | TP2 `actions_matched`（1,102 动作 / 45,664 边界 / 0 findings）；PD `actions_matched`（8,545 动作 / 48,748 边界 / 0 findings）；PP3 `actions_matched`（3,737 动作 / 44,697 边界 / 0 findings） | **PASS** |
| **Gate 3（离线封印自主盲测）** | 仲裁者亲测：`PredictionSeal.create()` + `verify autonomous --sealed-prediction` 对齐 Phase 1 `long-decode-c1/rep-1` 与 Phase 2 v2 `costs.json` | `status=compared`、`training=separate`、`reference_status=qualified`、TTFT MAPE `5.066%`、TPOT MAPE `1.534%`、`max_extrapolation_ratio=9.0857`、`extrapolated_axes=410` | **PASS** |
| **Gate 4（实时引擎端到端）** | Draft A & Draft B 独立重跑（新鲜 Release 引擎 + Phase 2 引擎对照），仲裁者复核 `0b441f0` 源码根因 | 新鲜引擎实时 `verify structure` 在 TP2（1,102 动作，微调 1,496 点 / 最大 6,396 ns）、PD（8,545 动作）与 PP3（Draft A 全链路 `structure_matched` 3,737 动作；Draft B `extract_execution_inputs` 128,535 节点 / 296 `None` / 0 偏移）全部通过；新鲜引擎 `verify autonomous` 按契约回报 `cost_gap`（确证为 `0b441f0` `work_features.cpp:95` 跨期资产漂移）；Phase 2 引擎实时 `verify autonomous` 返回 `compared` 且与 Gate 3 逐字段一致 | **PASS** |
| **Gate 5（示例与 Diff 卫生）** | 仲裁者亲测：无 `PYTHONPATH` 运行 `azure_workload.py`、`run.py --help`、`py_compile`、`git diff --check`、`git status --short` | 全部通过（`arrival_ns=1100000000`），零空白错误，零越界修改，隔离临时目录已彻底清理 | **PASS** |

### 5.2 双审草案（Draft A vs Draft B）仲裁记录

| 条目 | 来源 | 源码核验与宪法评估 | 仲裁决定 |
| :--- | :---: | :--- | :--- |
| 总体结论 `PASS`、`Must Fix: 0` | A + B 共识 | 全闭包 13 文件逐行复核 + 门禁全过，符合四层宪法 | **采纳（PASS）** |
| `example/coarse_graph/run.py` 未请求的 `--deployment` 只读冲突 | A #3 + B #1 | 核实 `run.py:19,35-40` 与 `predict.py:52-54` 属实 | **采纳 → Suggestion #1** |
| `contents.py:276` `compare_boundary_order` 未使用 `contexts` 参数 | A #2 + B #3 | 核实函数体确未引用 `contexts`（系沿用 `plan.md` 签名） | **采纳 → Suggestion #2** |
| `case.py`/`contents.py`/`structure.py` 局部空行偏紧 | A #5 + B #2 | 核实总空行率 13.7% 健康，局部 4 处受 1,950 物理行上限挤压 | **采纳 → Suggestion #3** |
| `contents.py:55-58` & `structure.py:68-69` 冗余 `ActionIdentity.group()` 往返 | A #1 独有 | 核实全仓仅 `structure.py:69` 一处调用，直接等价 `self.case.groups[rank]` | **采纳 → Suggestion #4** |
| `structure.py:195-199` 截断轨迹未完成动作误升 `DIFFERENCES` | A #4 独有 | 核实 `native.cpp:310,535`，仅影响截断轨迹诊断归类，不阻塞主线 | **采纳 → Suggestion #5** |
| `causal.py:88-89` `add_events` 改用 `setdefault` 防重复覆盖 | B #4 独有 | 核实全部 4 处调用方均天然保证事件 ID 唯一，属假设性兄弟防御；且若真出现重复 ID 静默保留旧边反倒掩盖 bug | **驳回（不采纳）** |
| Draft B 表格误写 `ruff` 在 `prologue-modeling` 容器内运行 | 仲裁核校 | 实测 `prologue-modeling` 无 `ruff`，由宿主机直接运行并零告警通过 | **已修正台账表述** |
