# Phase 8 权威实施计划：宿主编排重构、批量三档补采闭环与静态文档全收口

- **窗口**：`2026-12-02_physics_modeling_and_modernization`
- **基线**：分支 `physics-modeling-and-modernization`，`HEAD = af5c648`（Phase 1–7B 全部 PASS 并已提交推送）
- **仲裁者**：Phase 8 Plan Arbiter（`p8-plan-merge`，基于独立草案 A/B 对照实时源码与四支柱宪法仲裁定稿）
- **主责代码闭包**：
  - `src/python/prologue/__init__.py`、`src/python/prologue/__main__.py`
  - `src/python/prologue/host/` 全量（含 `cli/`、`workflow/`、`acquisition/`、`libraries/`、`runtime/`、`performance/`、`registry.py`）
  - `docs/design/` 全部 7 篇静态设计文档
- **正式单元测试落点**：仓库根 `tests/python/test_host_orchestration.py`（严格遵守 `AGENTS.md` §2，`src/` 下零新增测试）
- **已登记最小跨闭包接缝（6 处）**：`pyproject.toml`、`sglang/acquisition/{bindings,sampling,local_recipes,primitive_recipes}.py`、`README.md`（详列于 §2.3，严禁越界扩散；零 Dockerfile 改动）

---

## 零、双案仲裁摘要（Plan A vs Plan B 实码核验裁决）

两份独立规划在核心主线高度一致：均主张整删 `host/registry.py`、`host/acquisition/{costs,adapters}.py`、`TransportSamples`、`SourceProductions`、`local_core`、`BinarySnapshot`、`.staging/draft->ready`、`.pending.json`、`query-template`/`cost-points` 写后容器复查、`required_services`/`unresolved_services` 与 `sampling_sources`；均主张将 `host/cli/` 9 文件压平为单模块 `host/cli.py`、将 `host/workflow/{targets,report}.py` 合入 `exploration.py`、新增 `library publish --from-production`、全链接通 `--collect-gaps`/`--gap-fallback-ns` 与外推/拓扑参数、在 `tests/python/test_host_orchestration.py` 建立正式测试并同步全部 7 篇 `docs/design/` 文档。

经逐行对照实时源码（`af5c648`）与四支柱宪法，对以下 **9 处关键分歧** 作出终审裁决：

| 议题 | 裁决结论 | 实时源码与四支柱依据 |
| :--- | :--- | :--- |
| **1. 原语缺口几何反演归属 & `ep_alltoall` 诚实性** | **采纳 B**：`host/performance/requirements.py` 仅做无框架/无模型知识的纯核解包与三档排程；15 类原语几何反演归 `sglang/acquisition/primitive_recipes.py::LocalPrimitive`；`ep_alltoall` 缺口诚实抛 `EvidenceGap("unbound_primitive_geometry")` | `host/performance/` 现网对 SGLang `domain["implementation"]["model"]` 与 `PrimitiveProbePlan` 零耦合，反演放进 `host/` 会泄漏框架 schema 且重复 `PrimitiveProbePlan` 契约；且 `work_features.cpp:36-46,311-331` 单 rank 缺口仅含本 rank 收发聚合特征、缺失其余 $(G-1)\times(G-1)$ 对端矩阵，编造 `peer_rows` 违反 `AGENTS.md` §3。另经查 `primitive_probes.py:192`，反演 `moe_grouped_gemm`/`embedding` 须显式传入 `geometry["dtype"]` 避免 FP16 误用默认 `bfloat16`。 |
| **2. `host/acquisition/fitting.py` 去留与 `cost fit` 参数** | **采纳 B（并修正 `--topology-context` 误配）**：保留瘦身后的 `host/acquisition/fitting.py`（~100L，整删 `TransportSamples`）与 `FitCostsOptions`；为 `cost fit` 与 `CostRequirements.query()`/`check()` 增补 `--extrapolation`/`--max-extrapolation-ratio`，**不加** `--topology-context` | 将 85 行拟合编排塞进 `host/cli.py` 破坏纯核/薄壳分离且削弱 `FitCosts` 单测入口；核查 `src/engine/tools/commands.cpp:270` 确认 C++ `cost-points` 仅接受 `--bindings`/`--extrapolation`/`--max-extrapolation-ratio`，**不接受** `--topology-context`。 |
| **3. `storage_bytes == 0` 语义** | **采纳 A**：`--deployment` 自动补库与 `AcquisitionBudget`/`Replenishment`/`library acquire` 统一接受 `storage_bytes >= 0`（`0` = 零写库额度，允许只读查询现库、任何写 `acquisition/` 或 `LibraryStore` 动作零落盘即报 `allowance_exhausted`）；只读 `predict explore`（无 `--deployment`）要求 `storage_bytes >= 1`（若指定） | 核查 `exploration.py:49-53` 与 `prediction.py:78`：无 `--deployment` 时 `OperationLimit(self.root, storage_bytes)` 约束任务输出目录本身，而 `prepare()` 先落盘 `inputs/task.json`（>0B），若允许 `0` 会导致 `PredictionProcess.deadline()` 必然崩溃。 |
| **4. `provenance.native_recording` 注入点** | **采纳 A**：在 `sglang/acquisition/primitive_recipes.py::LocalPrimitive.qualify()` 统一写入每条记录 `provenance["native_recording"] = recording.attempt_id`（2 行） | 单一所有者同时覆盖自动补采、`library publish --from-session` 以及独立 `library acquire` → `cost fit --primitive-samples` 全部 3 条路径，避免仅在 `increment.py` 注入漏掉独立拟合链。 |
| **5. `host/runtime/workspace.py` 形态** | **采纳 B 并补全 `claim_workspace`**：整删 `BinarySnapshot` 与 `.staging/draft->ready` 仪式，压平为 4 个顶层函数 `file_lock` / `file_digest` / `claim_workspace` / `reserve_budget`（~55L） | `TaskWorkspace.reserve` 本就是 `@staticmethod`，去 `.staging` 后空壳类无存在价值；同时修正 `production.py`（只读挂载 `/app/prologue`）、`exploration.py` 与 `replenishment.py`（直传 `self.binary`）彻底摆脱 `inputs/prologue` 拷贝。 |
| **6. `LibraryStore` 原子发布与 `before_commit` 计费** | **综合 A/B 并修正实码隐患**：删 `.pending.json` 改 `releases/.staging-<id>` 原子重命名 + `current.json` 切换；**修正 `before_commit(staged, identity)` 签名**传入最终 `release_id` | 核查 `budget.py:36,43`：`published_bytes()` 按 `releases/<name>` 目录存在性汇总 `self.state["published"][name]`；若对 `.staging-<id>` 直接取 `candidate.name`，重命名后计费会静默归零。 |
| **7. `library acquire` 批量缺口输入** | **精简收敛（拒绝冗余开关）**：不新增 `--gaps` / `--tier` 平行参数；让 `library acquire` 与 `library publish --from-session` 的 `--query` 经 `iter_gap_records()` 自动兼容单点缺口、显式 `PrimitiveProbePlan` 与批量 `cost-gaps.json` | 遵守支柱二与 `ponytail`：多档波次排程唯一由 `predict explore --deployment` + `Replenishment` 承担，单会话命令无需新增平行参数。 |
| **8. `PredictionProcess.basis()` 与 `LibraryRelease.publish_from_production()`** | **综合 A/B**：`LibraryRelease` 新增 `routed_cost_identity(config_id: str | None = None)`（涵 Tier 1/2 `shared_models` + 定向或全量 Tier 3 `config_id` 域），`PredictionProcess.basis()` 纳入该身份与外推/拓扑/扫缺策略；`publish_from_production(directory, production, domain_of, costs=None)` 以回调注入 `WorkerDomain.observed` | 保持 `host/libraries/` 零 `sglang` 反向依赖，同时根治 Tier 3 原语补采后缓存不失效与策略切换误复用问题。 |
| **9. 跨闭包收尾项（S4 与 S6）与基线数字** | **双向吸收**：同时纳入 A 发现的 `local_recipes.py:312-314` 僵尸 `required_work`（S4）与 B 发现的 `README.md` 命令表/Py3.11 同步（S6）；基线实测 `type()` 比较共 4 处（`is/is not` 2 处 + `in/not in` 2 处），改用 Python 3.11 `match`（严防 `bool` 混入 `int`） | 实测 `prediction.py:31`、`fitting.py:60-62`、`catalog.py:58` 均在 JSON 边界防 `bool` 冒充 `int`（`True.is_integer()` 为真故不可用 `is_integer()`），用 `match` 可安全清零 `type()` 比较。 |

---

## 一、实时源码基线与跨闭包调用方审计（`af5c648` 实测）

### 1.1 主责闭包 AST 实测基线（`prologue-modeling:ubuntu24.04` / Py3.12.3）

| 子目录 / 模块 | 文件数 | 总 LOC | 非空 SLOC | `raise` | `isinstance` | `type()` 比较 (`is`/`in`) | `from __future__` | 未标注/总函数 | MaxNB | 核心现状问题 |
| :--- | --: | --: | --: | --: | --: | :---: | --: | :---: | --: | :--- |
| `__init__.py` + `__main__.py` | 2 | 6 | 4 | 1 | 0 | 0 / 0 | 0 | 0 / 0 | 2 | 导入旧 `host.cli.cli` |
| `host/__init__.py` + `host/registry.py` | 2 | 123 | 102 | 5 | 2 | 0 / 0 | 0 | 5 / 5 | 15 | 单实现动态发现与路由 |
| `host/cli/`（含 `commands/`） | 9 | 458 | 353 | 0 | 0 | 0 / 0 | 0 | 33 / 37 | 18 | 2 层碎包、`configure=` 二段黑魔法、死子命令 |
| `host/acquisition/` | 11 | 1,902 | 1,572 | 63 | 1 | 0 / 0 | 0 | 84 / 100 | 26 | `costs.py` 平行轨、`TransportSamples`/`SourceProductions`、单缺口串行 `replenishment.py` |
| `host/libraries/` | 5 | 726 | 592 | 23 | 0 | 0 / 0 | 0 | 30 / 36 | 16 | `.pending.json`、写后拉 Docker 自查、**不支持 `"records"` 原语增量三档拟合** |
| `host/performance/` | 5 | 1,308 | 1,119 | 19 | 12 | 1 / 2 | 0 | 0 / 62 | **56** | 缺批量三档规划与合并、`fit_domain_costs` 56 行代码墙、11 处封闭联合 `isinstance` |
| `host/runtime/` | 4 | 339 | 276 | 13 | 0 | 0 / 0 | 0 | 24 / 29 | 20 | `BinarySnapshot`、`.staging/draft->ready`、`run_worker` |
| `host/workflow/` | 7 | 777 | 657 | 29 | 3 | 1 / 0 | 0 | 41 / 42 | 19 | 26 处 `local_core` 死双轨、未接 `--collect-gaps`/外推/拓扑、`targets`/`report` 碎文件 |
| **Python 闭包总计** | **45** | **5,639** | **4,675** | **153** | **18** | **2 / 2** | **0** | **217 / 311** | **56** | **70% 函数缺标注，三处真实主线断环** |
| `docs/design/`（7 篇文档） | 7 | 1,044 | — | — | — | — | — | — | — | 大面积残留已删机制、旧 CLI 与旧测试禁令 |

### 1.2 全仓外部调用方边界（零破坏承诺）

1. **`src/python/prologue/verification/`（6 文件，Phase 5，零改动）**：依赖 `host.acquisition.recording.PublishedCapture`、`host.libraries.release.{BoundTemplates,LibraryRelease,TemplateCatalog}`、`host.runtime.docker.ModelingProcess`、`host.runtime.workspace.file_digest`、`host.workflow.latency.{RequestLatency,percentile95}`、`host.workflow.options.PredictionOptions`、`host.workflow.prediction.PredictionProcess`。**全部模块路径与被调用公开签名 100% 保持稳定。**
2. **`src/python/prologue/integrations/frameworks/sglang/acquisition/`**：保留 `host.acquisition.{capture,options,recording,rules}`、`host.libraries.release`、`host.performance.requirements`、`host.runtime.{docker,limits}`；仅修改 §2.3 登记的 4 处接缝（`bindings.py`、`sampling.py`、`local_recipes.py`、`primitive_recipes.py`）。
3. **`tests/python/test_sglang_primitives.py`（Phase 7B，零改动）**：依赖 `QualificationOptions`、`PublishedCapture`、`AcquisitionContext`、`EvidenceGap`、`load_catalog`、`load_primitive_records`、`ModelingProcess`，100% 保持稳定。
4. **`example/coarse_graph/run.py`（零改动）**：经子进程调用 `python3 -m prologue predict explore ...`，CLI 契约完全兼容。
5. **`docker/images/{control,sglang,modeling}/Dockerfile`（零改动）**：`control`/`sglang` 镜像均不复制 `prologue/host/`，三镜像隔离维持不变。

### 1.3 上游 C++23 引擎实时合同锚点（`src/engine/tools/{commands,serving}.cpp`）

- **`prologue serve`**：`--collect-gaps <gaps.json>`（必填且须与 `<result.json>` 和 `template-gap.json` 路径不同）+ 可选 `--gap-fallback-ns <ns>`（非负 int64，默认 `100_000`）；**必须配合 `--costs`，且互斥 `--execution-inputs` 与 `--trace`**（`commands.cpp:211`）。
  - 遇 `template_gap`：写 `template-gap.json` 与 `cost-gaps.json`（`status: "truncated", truncated_by: "template_gap"`），退出码 **`1`**；
  - 遇 1+ 成本缺口：写 `cost-gaps.json`（`status: "gaps_found"`），**不写 `.result.json`**，退出码 **`0`**；
  - 0 缺口：写 `cost-gaps.json`（`status: "complete"`）并写 `.result.json`，退出码 **`0`**。
- **`prologue serve-batch`**：`--collect-gaps` 为无值开关（自动写 `<job_dir>/cost-gaps.json`）+ 可选 `--gap-fallback-ns <ns>`；有缺口时 stdout 回执为 `{"status": "gaps_collected", "unique_gaps": N, "total_gap_hits": M, "run": i}`，**不写 `result.json`**。
- **`prologue cost-points`**：接受 `[--bindings] [--extrapolation strict|controlled] [--max-extrapolation-ratio <R>]`（无 `--topology-context`）。

---

## 二、四支柱详细架构与实施蓝图

### 2.1 支柱一：批量 `--collect-gaps` + 三档共享库补采、拟合与增量发布闭环

#### A. 单轨端到端数据流（纯核 / 薄壳分离）

```text
[CPU 预测 / 探索（--runtime runc --network none）]
  predict run / explore [--collect-gaps] [--gap-fallback-ns N]
                        [--extrapolation strict|controlled] [--max-extrapolation-ratio R]
                        [--topology-context topo.json]
        │
        ▼
  PredictionProcess / PredictionSession  ──▶  C++23 prologue serve / serve-batch
        │
        ├─ complete      ──▶ result.json + RequestLatency metrics
        ├─ template_gap  ──▶ template-gap.json（bind_gap 补全 native_inputs）
        └─ cost_gap(s)   ──▶ cost-gaps.json (status="gaps_found") / cost-gap.json
                             （PredictionProcess.gap() 逐条为 invocation 补全 native_inputs）
                                      │
                                      ▼
  [纯核规划层 · host/performance/requirements.py（零 I/O、零 Docker、零框架知识）]
    unpack_gap_report() / iter_gap_records() / plan_tiered_gaps(reports, catalog) -> TieredGapPlan
      - 剥离易变字段 count（保留为 dataclass.hits），保持每条规范 query 的 content_id 确定性
      - 对 failure.reason in {"duration_overflow", "missing_axis"} 诚实归入 unplanned
      - 按三档去重排序：
          Wave 1: Tier 1 hardware_global（7 原语，跨配置全局去重）
          Wave 2: Tier 2 topology_link（6 原语，同链路/对端 rank 跨配置去重）
          Wave 3: Tier 3 config_private 物理原语（paged_attention / moe_grouped_gemm / embedding）
          Wave 4: Tier 3 config_private 残差（host_interval / config_residual，按 WorkPoint 去重）
                                      │
                                      ▼
  [NPU 补采薄壳 · host/acquisition/replenishment.py + sglang/acquisition/primitive_recipes.py]
    Replenishment.advance()
      - Wave 0（template_gap）：优先采集、发布并立即返回新 release 触发重预测
      - Waves 1 → 2 → 3 → 4：单次 advance() 内按波次顺序合批执行（同卡多原语合并进一次 --primitive-probe 会话）
      - LocalPrimitive 负责 15 类原语缺口精确反演为 PrimitiveProbePlan（正算特征 100% 校验一致；
        ep_alltoall 缺口或无法精确反演时诚实抛 EvidenceGap("unbound_primitive_geometry")）
      - LocalPrimitive.qualify() 为每条记录注入 provenance["native_recording"] = recording.attempt_id
      - 严格守卫 cumulative budget、storage_bytes == 0 零写库语义与 evidence.json/self.failed 防死循环
                                      │
                                      ▼
  [三档增量拟合与原子发布 · host/libraries/{increment,store,release}.py + host/performance/fitting.py]
    LocalLibraryIncrement：产品三分（"records" 原语 / "samples" 残差 / structure 模板）
      - 原语表内容寻址落盘 primitive-samples/<digest>.json
      - load_primitive_records(..., base=perf_dir) 规范为便携相对路径
      - 纯核 merge_fitted_costs() 全量池化重拟合受更新原语并覆写同名 (primitive, partition)，
        完整保留未触及的预导入共享/config_id 模型及未变残差域
    LibraryStore：阻塞 .library.lock → 清扫残留 .staging-* → 硬链接建 releases/.staging-<id>
                  → before_commit(staged, identity) → 原子 rename releases/<id> → 原子切 current.json
                                      │
                                      ▼
  [下一轮 CPU 精准增量重算]
    PredictionProcess.basis() 含 program_identity + worker 残差成本 + routed_cost_identity(Tier 1/2/3) + 预测策略
    仅受更新影响的目标重跑，收敛至 0-gap 完整预测
```

#### B. 核心模块精确契约

1. **纯核批量缺口解包与三档规划（`host/performance/requirements.py`）**：
   - 新增不可变 `@dataclass(frozen=True, slots=True)` 领域类型：
     - `PrimitiveGap(tier: ShareTier, primitive: str, partition: Wire, features: Wire, query: Wire, hits: int, targets: tuple[str, ...])`
     - `ResidualGap(primitive: str, query: Wire, hits: int, targets: tuple[str, ...])`
     - `UnplannedGap(primitive: str, reason: str, query: Wire, hits: int, targets: tuple[str, ...])`
     - `TieredGapPlan(primitives: tuple[PrimitiveGap, ...], residuals: tuple[ResidualGap, ...], unplanned: tuple[UnplannedGap, ...])`（`primitives` 恒按 `(tier_rank, primitive, canonical_partition, canonical_features)` 排序，其中 `tier_rank` 为 `HARDWARE_GLOBAL=0, TOPOLOGY_LINK=1, CONFIG_PRIVATE=2`）。
   - 纯函数 `unpack_gap_report(document: Wire) -> list[tuple[Wire, int]]`：
     - 识别 C++ schema v1 `cost-gaps.json`（含 `"gaps"` + `"domains"` + `"definitions"`），将每条 `gaps[i]` 还原为含完整 `"domain"` 与 `"definition"`、**不含 `"domain_index"` / `"definition_index"` / `"count"`** 的规范缺口查询 dict，并单独返回 `(query, count)`；
     - 对单点 `cost-gap.json`（或任意单查询文档）返回 `[(document, 1)]`；
     - 提供薄遍历器 `iter_gap_records(document: Wire) -> list[Wire]`，供 `CostRequirements.gap_report()`、`cost fit --gap`、`library acquire --query` 与 `library publish --from-session --query` 共用。
   - 纯函数 `plan_tiered_gaps(reports: Mapping[str, Wire], catalog: PerformanceCatalog) -> TieredGapPlan`：
     - 聚合多目标的 `cost-gaps.json` / `cost-gap.json`（忽略 `status == "complete"`）；
     - 若 `failure.get("reason") in {"duration_overflow", "missing_axis"}`，归入 `unplanned`；
     - 否则按 `failure["primitive"]` 查 `catalog.primitives[primitive]`：
       - 若为残差原语（`host_interval`、`config_residual`）：按 `WorkPoint.at(...)` 去重，累加 `hits` 与 `targets`，保留首个规范 `query` 归入 `residuals`；
       - 若为 16 类物理原语：取 `step_features = query["features"]["steps"][0]["features"]` 与 `partition = failure["partition"]`，按：
         - `HARDWARE_GLOBAL`：`(primitive, cost_identity(partition), cost_identity(step_features))`
         - `TOPOLOGY_LINK`：`(primitive, cost_identity(partition), cost_identity(step_features), tuple(transport.get("members", ())))`
         - `CONFIG_PRIVATE`：`(primitive, cost_identity(partition), cost_identity(step_features))`
         去重并累加 `hits` 与 `targets`，按确定键排序归入 `primitives`。
   - `CostRequirements` 升级：
     - 新增 `gap_report(target: str, document: Wire) -> list[WorkPoint]`（兼容单点与批量 `cost-gaps.json`）；
     - `query()` 与 `check()` 支持可选参数 `extrapolation: str | None = None`、`max_extrapolation_ratio: float | None = None`，透传给 `prologue cost-points`（`ModelRunner` 协议同步支持 `options: Sequence[str] = ()`）。

2. **纯核三档增量拟合与合并（`host/performance/fitting.py`）**：
   - `load_primitive_records(paths: Iterable[Path], catalog: PerformanceCatalog, *, base: Path | None = None) -> list[PrimitiveRecord]`：传入 `base` 时将 `PrimitiveRecord.source` 规范为 `str(path.relative_to(base))`（如 `"primitive-samples/<digest>.json"`），保证发布目录整体搬迁后 100% 可移植。
   - 新增纯函数 `merge_fitted_costs(previous: Wire, *, sources: Mapping[str, Wire] | None = None, sample_recordings: list[list[str]] | None = None, primitive_records: Iterable[PrimitiveRecord] = (), catalog: PerformanceCatalog | None = None) -> Wire`：
     - 将池化后的全部 `primitive_records` 经 `fit_primitive_records()` 拟合为 `fresh`（同一 `(primitive, partition)` 的新旧样本联合参与 NNLS 拟合，自然扩界、无冲突报错）；
     - 对 `SHARED_TIERS`（`hardware_global` / `topology_link`）：以 `(primitive, cost_identity(partition))` 为键，`fresh` 覆写 `previous` 同名键，**完整保留** `previous` 中未重拟合的预导入共享模型，按键排序输出；
     - 对 `domains`：
       - Tier 3 `config_id` 原语域（`"config_id" in domain["domain"]`）：按 `(config_id, primitive, cost_identity(partition))` 执行与共享档相同的覆写保留合并；
       - 残差域（`"config_id" not in domain["domain"]`）：仅当 `sources is not None` 时调用 `fit_domain_costs(sources, previous["reused"], catalog)` 重拟合，否则原样保留 `previous` 残差域；
     - 同步更新 `sources`、`sample_recordings` 与去重排序后的 `primitive_sources`（取 `_primitive_origins(merged)` 并集与新增路径）。

3. **SGLang 侧原语缺口几何反演与单点溯源（已登记接缝 S5：`sglang/acquisition/primitive_recipes.py`）**：
   - `LocalPrimitive.matches(query)`：同时匹配直传 `PrimitiveProbePlan`（`"primitive" in query`）与 C++ 缺口记录（`query.get("failure", {}).get("primitive")` 属于 16 类非残差物理原语）。
   - `LocalPrimitive.point(query)`：若含 `"geometry"` 则走现有直通路径（100% 兼容 `tests/python/test_sglang_primitives.py`）；否则从 `failure.{primitive,partition}`、`features.steps[0].features`、`domain`、`invocation`、`features.transport` 精确构造 `PrimitiveProbePlan`，构造后**前向重算特征并与 `step_features` 逐项核对**，任一校验失败或上下文缺失均诚实抛出 `EvidenceGap("unbound_primitive_geometry")`：
     - `local_d2d` / `host_transfer`：正整数 `payload_bytes` 直取；
     - `hccl_allreduce` (`rank_input_bytes`) / `hccl_allgather` (`input_shard_bytes`) / `hccl_reducescatter` (`output_shard_bytes`) / `p2p_transfer` (`payload_bytes`)：取对应正整数字节轴作 `payload_bytes`；`session_key()` 中 `ranks` 优先取 `query.get("ranks") or transport.get("members") or range(plan.peers)`；
     - `dense_gemm`：由 `m`、`width = dtype_bytes[dtype]`、`P = weight_bytes // width`、`S = act_bytes // (width * m)` 精确整数求根 `disc = S*S - 4*P`、`root = math.isqrt(disc)` 得 `(n, k)`（优先参考 `model["hidden_size"]` 选定 `k` 方向），并逐项校验 `width*n*k == weight_bytes`、`width*(n+k)*m == act_bytes`、`2*n*k*m == flops`；
     - `rmsnorm` / `add_rmsnorm`：候选宽度取去重正整数 `[model["hidden_size"], model.get("head_dim")]`（覆盖普通层与 QK-norm），反解正整数 `m`（有多个候选整除时按 `features["axes"].get("batch.query_tokens")` 消歧或取 `hidden_size`），并校验 `((4 if residual else 2) * width * h + 4) * m + width * h == logical_bytes`；
     - `swiglu`：候选 `intermediate` 取 `[model["intermediate_size"] // tp]`（MoE 模型补充 `model.get("moe_intermediate_size")`），整除反解 `m` 并校验 `3 * width * inter * m == logical_bytes`；
     - `rope`：取 `hq = model["num_attention_heads"] // tp`、`hkv = domain["kv_layout"]["head_num"]`、`head_dim = model.get("head_dim") or model["hidden_size"] // model["num_attention_heads"]`，整除反解 `m`（`fused_mode == "fused_qk_norm"` 另附 `"epsilon": float(model["rms_norm_eps"])`）并校验 `primitives.rope(...)` 特征；
     - `kv_cache_write`：取 `hkv = domain["kv_layout"]["head_num"]`、`head_dim`，整除反解 `m = write_bytes // (2 * width * hkv * head_dim)` 并校验；
     - `paged_attention`：从 `invocation["members"]` 映射为 `[{"context_tokens": r["context_tokens"], "query_tokens": r["new_tokens"]}, ...]`，`dtype = domain["implementation"]["dtype"].removeprefix("torch.")`，校验 `attention_point(plan).features(dtype) == step_features`（精确覆盖 `uniform` 与 `skew`）；
     - `moe_grouped_gemm`：解析 `partition["expert_shape"]`（`"[hidden, 2*inter]/[inter, hidden]"`）得 `(hidden, intermediate)`，`num_local = domain["expert_layers"][0]["experts"] // domain["parallel"]["logical_ep"]`，校验 `1 <= active <= num_local`、`peak + active - 1 <= routes <= active * peak` 与 `distribution_regime` 一致后确定性构造长度 `num_local` 的 `counts` 向量，并**显式写入 `geometry["dtype"]`**；
     - `embedding`：取 `dtype`、`hidden = model["hidden_size"]`、`vocab = (model["vocab_size"] + tp - 1) // tp`、`shard_start = parallel["tp_rank"] * vocab`，整除反解 `(m, unique)` 并构造有效 `tokens` 列表与**显式 `geometry["dtype"]`**，校验 `primitives.embedding(...)` 特征；
     - `ep_alltoall`：单 rank 缺口无法唯一反演完整 $G\times G$ 通信矩阵，诚实抛出 `EvidenceGap("unbound_primitive_geometry")`（直传完整 `geometry.peer_rows` 查询仍完全支持）。
   - `LocalPrimitive.qualify()`：读出 `primitive-samples.json` 后为每条记录设置 `record["provenance"]["native_recording"] = recording.attempt_id`（2 行）。

4. **双库增量发布与原子存储（`host/libraries/{store,release,templates,increment}.py`）**：
   - `LibraryStore`（`store.py`）：删 `.pending.json` 与 `recover()`；`open()` 直接返回 `LibraryRelease(self.root)`；`publish()` 在阻塞 `.library.lock` 内：① 清理 `releases/.staging-*` 残留目录；② 在 `staged = self.root / "releases" / f".staging-{identity}"` 硬链接构建候选并调用 `increment.apply(staged, receipts)`；③ 写 `evidence.json` 与 `release.json`；④ 若提供 `before_commit`，调用 **`before_commit(staged, identity)`**（以 `identity` 登记 `published[identity]` 增量字节并做存储额度检查）；⑤ 原子 `staged.rename(final)`（`releases/<identity>`），最后原子写 `current.json`；任何异常在 `except` 内清除 `staged`。
   - `LibraryRelease`（`release.py`）：
     - 删 `sampling=`、`sampling_sources()`、`.pending.json` 特判、`read_shard()` 读盘自哈希、`TemplateCatalog.publish()` 末尾自查；
     - 新增 `routed_cost_identity(config_id: str | None = None) -> str | None`：合并哈希 `shared_models` 与匹配 `config_id`（`None` 时取全部含 `"config_id"` 键的域）的 Tier 3 原语模型；
     - 新增框架无关类方法 `publish_from_production(directory: Path, production: Path, domain_of: Callable[[Sequence[dict]], dict], costs: Path | None = None) -> LibraryRelease`：从 `capture project --product templates` 的 `production.json` + `result.json` + `assets/*.json` 直接原子发布固定 release；
     - `summarize()` 增补 `primitive_sources` 计数，并在 `cost_recordings` 中合并纳入 `primitive_training[*].provenance.native_recording`。
   - `TemplatePublication`（`templates.py`）：删 `self.checks`、`publish()` 内 `query-template` Docker 自查、`sampling` 参数、`export()` 连续下标自审及末尾冗余 `TemplateCatalog` 构造。
   - `LocalLibraryIncrement`（`increment.py`）：
     - 删资产内容重哈希、`native_recordings`/`acquisition_rule` 自审、`measured_tables` 读盘自哈希、以及拟合后拉 Docker `cost-points` 复查；
     - 产品明确三分：`"records" in product`（v2 原语表） / `"samples" in product`（残差表） / 其余（模板结构）；
     - 原语表内容寻址落盘 `primitive-samples/<digest>.json`，残差表落盘 `samples/<digest>.json`，有新增时以 `load_primitive_records(..., base=directory)` + `merge_fitted_costs()` 生成更新 `costs.json` 并落盘。

5. **工作流 `--collect-gaps` 贯通与 `Replenishment` 批量波次流水线（`host/workflow/` + `host/acquisition/replenishment.py`）**：
   - `PredictionOptions` 新增 `collect_gaps: bool = False`、`gap_fallback_ns: int | None = None`；`ExplorationOptions` 新增 `extrapolation: str | None = None`、`max_extrapolation_ratio: float | None = None`、`topology_context: Path | None = None`、`collect_gaps: bool = False`、`gap_fallback_ns: int | None = None`。
   - `PredictionProcess` 入口校验一次：`collect_gaps=True` 互斥 `execution_trace=True`、`execution_inputs is not None` 与 `given_work_ns is not None`，且要求 `release.costs is not None`；`gap_fallback_ns is not None` 要求 `collect_gaps=True` 且为非负 64 位整数（非 `bool`）。
   - `PredictionProcess.core_arguments()`：对 `serve` 追加 `--collect-gaps /output/cost-gaps.json`，对 `serve-batch` 追加 `--collect-gaps`；`gap_fallback_ns is not None` 时追加 `--gap-fallback-ns <ns>`。
   - `PredictionProcess.run()`：容器零退出码后，若 `(output / ".result.json").is_file()` 则硬链接发布 `result.json` 返回 `True`；否则若 `self.gap()` 命中（即 `--collect-gaps` 产出 `cost-gaps.json` 且 `status == "gaps_found"`）则打印 `Created <output>/cost-gaps.json` 并返回 `False`。
   - `PredictionProcess.gap()`：依序查 `template-gap.json`（优先，覆盖被 `template_gap` 截断的 `--collect-gaps`）、`cost-gap.json`、`cost-gaps.json`（仅 `status == "gaps_found"` 视作缺口；遍历 `detail["gaps"]`，为每条含 `"invocation"` 且缺 `"native_inputs"` 的行调用 `self.task.bind_gap(row["invocation"], detail["domains"][row["domain_index"]])`，有修改时原子回写一次）。
   - `PredictionSession.run()`：处理 `receipt["status"] == "gaps_collected"` 分支（走 `job.gap()` 返回 `None`）。
   - `PredictionProcess.basis(source, release, adapter, options=None)`：纳入 `program_identity`、每 worker 残差成本、`release.routed_cost_identity(config_id)`（若 `options.topology_context` 声明 `attributes.config_id` 则精准定向，否则全量 `config_id` 域）以及预测策略摘要 `(extrapolation, max_extrapolation_ratio, topology_digest, collect_gaps, gap_fallback_ns)`。
   - `ExplorationTask`（合并 `targets.py` 与 `report.py`）：
     - 无 `--details` 且有 `--deployment` 时默认启用 `collect_gaps=True`；冻结外推/拓扑/`collect_gaps`/`gap_fallback_ns` 与 `file_digest(self.binary)` 进 `inputs/task.json`；
     - `ExplorationTarget.evidence()` 命中 `cost-gaps.json` 时向目标行附加 `unique_gaps` 与 `by_tier`，在 `result.json` 与 `summary.md` 中透明呈现；
     - `storage_bytes` 语义清晰统一：无 `--deployment` 时若指定须 `>= 1`（约束任务输出目录）；有 `--deployment` 时允许 `>= 0`（约束 `acquisition/` 与新增写库字节，`0` = 只读查询现库、零写库）。
   - `Replenishment.advance(targets, release)`：
     - 收集所有 `template_gap`（Wave 0）与 `cost_gap`（含 `cost-gaps.json` / `cost-gap.json` 经 `plan_tiered_gaps()` 生成 Waves 1–4）；
     - 若 `storage_bytes == 0`，不建 `acquisition/sessions/` 也不写 `account.json` / `LibraryStore`，直接为各缺口目标标注 `allowance_exhausted` 并返回 `None`；
     - 若存在 Wave 0 结构缺口，完成结构会话发布后立即返回新 release 触发重预测；
     - 否则在一次 `advance()` 内按 `Wave 1 (hardware_global) → Wave 2 (topology_link) → Wave 3 (config_private 原语) → Wave 4 (config_private 残差，含 reuse_measurements)` 顺序递进 `current = published`（并发冲突时立即返回外部更新 release），最终返回更新 release；若无任何进展，写回各目标 `acquisition` 摘要（含 `unplanned` / `self.failed` / `evidence.json` 已尝试记录）确保永不死循环。

---

### 2.2 支柱二：高门槛删除清单、唯一公开 CLI 契约与全闭包文件处置表

#### A. 整块删除清单（零历史兼容、不留兼容壳或死开关）

| 编号 | 删除目标 | 原位置 | 删除依据 |
| :---: | :--- | :--- | :--- |
| **D1** | 单实现动态注册表与假路由参数 | `host/registry.py`（123L）；CLI `--framework`/`--platform`/`--framework-version`/`routing()`/`portable_library`/`route_cost_fit`；`exploration.py::copy_context` | 全仓唯一实现 `sglang` + `ascend`，改为 `host/cli.py` 静态直连与显式镜像默认常量 |
| **D2** | CLI `configure=` 二段动态篡改 parser | `host/cli/arguments.py`、`host/cli/cli.py`、`commands/{cost,library}.py` | 改用标准扁平 `argparse` 子命令 + `require()`，恢复完整 `--help` |
| **D3** | 平行旧成本采集轨与废弃子命令 | `host/acquisition/costs.py`（364L）、`adapters.py`（24L）、`fitting.py::TransportSamples`、`CostAcquisitionOptions`、`cost acquire`、`cost extract --kind batch`、`--transport-samples`、`limits.py::{run_worker,_sample_in_worker}`、`production.py::{retire_projection,usage}`、`sglang/acquisition/sampling.py::{HostWindow,SGLangSampling}` | 与 `Replenishment` 重复编排且不感知 18 原语/三档库 |
| **D4** | 死双轨 `local_core` | `host/workflow/prediction.py` 全部 26 处分支 | 全仓零调用且违背 `AGENTS.md` §3 容器隔离 |
| **D5** | 二进制拷贝自哈希与 `.staging/draft->ready` 仪式 | `host/runtime/workspace.py::{BinarySnapshot,TaskWorkspace.initialize,_publish}`、`exploration.py`/`production.py`/`replenishment.py` 拷贝与 `inputs/prologue` 引用 | 直接只读挂载原 `--binary`（`production.py` 挂 `/app/prologue`）并记录 `file_digest`；锁内最后原子写 marker 即可保证崩溃安全 |
| **D6** | `.pending.json` 自查账本与写后容器/磁盘自审 | `store.py::{.pending.json,recover}`、`templates.py::{self.checks,query-template 复查}`、`increment.py::{cost-points 复查,资产重哈希,measured_tables 重哈希}`、`release.py::{read_shard 重哈希,publish 自查}`、`recording.py`/`rules.py` 同仓交叉自审 | 严守支柱三：仅在真实外部/OS/Docker/硬件边界防守 |
| **D7** | 废弃旧收集格式与 Phase 7B 遗留僵尸链 | `recording.py::SourceProductions`（`--from-collection`）、`release.py::{sampling_sources,sampling=}`、`rules.py::{AcquisitionContext.sampling_sources,available_queries,required_work 弹出}`、`replenishment.py::{required_services,unresolved_services}`、`report.py::unresolved_services`、`production.py` 旧 `if "container" in running` 分支、`local_recipes.py:312-314` `required_work` | 上游 `matrix.py`/`sampling-cuts`/`LocalCopies` 已删，残留即死代码或误报 `partial` |

#### B. 收口后的唯一公开 CLI 契约（5 域 / 12 命令，单模块 `host/cli.py`）

| 命令域 | 子命令 | 参数契约与变更要点 |
| :--- | :--- | :--- |
| **`predict`** | `run` | `--input --libraries --output --binary --timeout [--modeling-image] [--control-image] [--execution-trace \| --collect-gaps [--gap-fallback-ns]] [--execution-inputs] [--extrapolation strict\|controlled] [--max-extrapolation-ratio] [--topology-context]` |
| **`predict`** | `explore` | `--input --libraries --binary --timeout [--output] [--modeling-image] [--control-image] [--details] [--prediction-workers] [--storage-bytes] [--extrapolation] [--max-extrapolation-ratio] [--topology-context] [--collect-gaps] [--gap-fallback-ns] [--deployment --card-budget-seconds --postprocessing-budget-seconds --attempt-limit --source-image]` |
| **`library`** | `inspect` | `--libraries`（输出模板、三档 `shared_models`、`cost_domains` 与 `primitive_sources` 摘要） |
| **`library`** | `acquire` | `--query ...`（自动兼容单点缺口、`PrimitiveProbePlan` 与 `cost-gaps.json`）`--deployment --output --timeout --budget-seconds --attempt-limit [--source-image] [--binary] [--modeling-image] [--libraries] [--structure-session ...] [--storage-bytes]` |
| **`library`** | `publish` | `--libraries` + 互斥三源：`--from-session`（需 `--query --binary --timeout`，`--query` 兼容 `cost-gaps.json`）\| `--from-release`（需 `--costs`）\| `--from-production`（可选 `--costs`）；零 `configure=` |
| **`capture`** | `run` | `--input --deployment --output --timeout --budget-seconds --attempt-limit [--source-image] [--resource-trace \| --latency-only \| --host-timing \| --performance-timing]`（保留 `single_device` 单卡分片全链路） |
| **`capture`** | `project` | `--capture --output --binary --budget-seconds [--modeling-image] [--source-image] [--product graphs\|templates] [--keep-intermediates]` |
| **`cost`** | `extract-device` | `--production [--projection] --rank ... --work-identities ... --output ... [--transport-only]` |
| **`cost`** | `extract-host` | `--detailed --host --facts --trace --graph --work-identities --output` |
| **`cost`** | `fit` | `--output [--samples ...] [--primitive-samples ...] [--shared ...] [--gap ...] [--demand GRAPH WORK ...] [--check ...] [--binary] [--modeling-image] [--timeout] [--extrapolation strict\|controlled] [--max-extrapolation-ratio]`（`--gap` 兼容单点与批量 `cost-gaps.json`） |
| **`verify`** | `structure` | 同 Phase 5 契约（在线单阶段 + `--compare-only`） |
| **`verify`** | `autonomous` | 同 Phase 5 契约（在线 + `--sealed-prediction` + 外推/拓扑参数） |

#### C. 主责 Python 闭包逐文件处置总表（45 → **32** 文件，净减 13 文件 / 消除 2 层碎目录）

| 现路径（45 文件 / 5,639 LOC） | 目标路径 | 处置 | 具体改动摘要 |
| :--- | :--- | :---: | :--- |
| `__init__.py` (0L) | `__init__.py` | 保留 | 包标记 |
| `__main__.py` (6L) | `__main__.py` | 修改 | 改为 `from prologue.host.cli import main` |
| `host/__init__.py` (0L) | `host/__init__.py` | 保留 | 包标记 |
| `host/registry.py` (123L) | — | **删除** | D1 整删 |
| `host/cli/{__init__,cli,arguments}.py` + `host/cli/commands/{__init__,capture,cost,library,predict,verify}.py` (9 文件 / 458L) | `host/cli.py` (~320L) | **合并重写** | 消除 2 层目录与 `configure=`；静态直连 `HostAdapter` / `WorkerDomain.observed`；实现 5 域 12 命令；全量 Py3.11 类型标注 |
| `host/runtime/__init__.py` (0L) | 保留 | 保留 | 包标记 |
| `host/runtime/docker.py` (96L) | `host/runtime/docker.py` | 润色 | 全量类型标注、显式 UTF-8 与段落空行 |
| `host/runtime/limits.py` (135L) | `host/runtime/limits.py` | 瘦身 | 删 `_sample_in_worker`、`OperationLimit.run_worker`、`multiprocessing`；全量类型标注 |
| `host/runtime/workspace.py` (108L) | `host/runtime/workspace.py` (~55L) | 重写瘦身 | 删 `BinarySnapshot` 与 `TaskWorkspace`/`.staging`；收口为 `file_lock`、`file_digest`、`claim_workspace`、`reserve_budget`；全量类型标注 |
| `host/libraries/__init__.py` (0L) | 保留 | 保留 | 包标记 |
| `host/libraries/store.py` (92L) | `host/libraries/store.py` (~65L) | 重写瘦身 | 删 `.pending.json` / `recover()`；`.library.lock` 下清扫 `.staging-*` → 硬链接构建 `releases/.staging-<id>` → `before_commit(staged, identity)` → 原子改名 + 切 `current.json`；全量类型标注 |
| `host/libraries/release.py` (282L) | `host/libraries/release.py` | 瘦身增强 | 删 `sampling=`/`sampling_sources`/读盘自哈希/`publish` 自查；新增 `routed_cost_identity()` 与 `publish_from_production()`；更新 `summarize()`；全量类型标注 |
| `host/libraries/templates.py` (139L) | `host/libraries/templates.py` | 瘦身 | 删 `self.checks`、`query-template` Docker 自查、`sampling`、连续下标自查与尾随 `TemplateCatalog`；全量类型标注 |
| `host/libraries/increment.py` (213L) | `host/libraries/increment.py` | **重写增强** | 删自哈希与 `cost-points` Docker 自查；三分产品（`"records"`/`"samples"`/structure）；写入便携相对路径 `primitive-samples/<digest>.json` 并经 `merge_fitted_costs()` 完成三档增量发布；全量类型标注 |
| `host/performance/__init__.py` (19L) | `host/performance/__init__.py` | 更新导出 | 导出 `PrimitiveGap`、`ResidualGap`、`UnplannedGap`、`TieredGapPlan`、`iter_gap_records`、`unpack_gap_report`、`plan_tiered_gaps`、`merge_fitted_costs` |
| `host/performance/catalog.py` (301L) | `host/performance/catalog.py` | 润色排版 | `match` 替换 3 处 `isinstance` 与 1 处 `type() not in`；补段落空行（MaxNB `32 → ≤22`） |
| `host/performance/solver.py` (308L) | `host/performance/solver.py` | 润色排版 | `match`/`case` + `assert_never` 清零全部 8 处 `isinstance`；补段落空行（MaxNB `26 → ≤22`） |
| `host/performance/fitting.py` (383L) | `host/performance/fitting.py` | 增强排版 | 拆 `fit_domain_costs`（MaxNB `56 → ≤22`）；`match` 清零 2 处 `type()` 比较；清 `publish()` 重复 `json.loads`；`load_primitive_records` 支持 `base: Path \| None`；新增纯核 `merge_fitted_costs()` |
| `host/performance/requirements.py` (297L) | `host/performance/requirements.py` | **增强排版** | 新增 `unpack_gap_report`/`iter_gap_records`/`gap_report`/`plan_tiered_gaps` 与三档类型；`query`/`check` 支持 `extrapolation`/`max_extrapolation_ratio`；补段落空行（MaxNB `35 → ≤22`） |
| `host/acquisition/__init__.py` (0L) | 保留 | 保留 | 包标记 |
| `host/acquisition/adapters.py` (24L) | — | **删除** | D3 整删 |
| `host/acquisition/costs.py` (364L) | — | **删除** | D3 整删 |
| `host/acquisition/options.py` (108L) | `host/acquisition/options.py` | 精简扩展 | 删 `CostAcquisitionOptions`；为 `FitCostsOptions` 增补 `extrapolation` / `max_extrapolation_ratio` |
| `host/acquisition/budget.py` (88L) | `host/acquisition/budget.py` | 润色适配 | 改用 `reserve_budget`；`before_commit(candidate, release_id)` 按最终 `release_id` 记账；全量类型标注 |
| `host/acquisition/capture.py` (163L) | `host/acquisition/capture.py` | 瘦身 | 改用 `claim_workspace` 与 `reserve_budget`；全量类型标注 |
| `host/acquisition/fitting.py` (158L) | `host/acquisition/fitting.py` (~100L) | 瘦身升级 | 删 `TransportSamples`；`FitCosts.run()` 经 `gap_report()` 兼容批量 `cost-gaps.json` 并透传外推选项；全量类型标注 |
| `host/acquisition/production.py` (274L) | `host/acquisition/production.py` | 瘦身 | 删 `BinarySnapshot`、`ProductionAdapter`、`retire_projection`、`usage`、旧 `running` 兼容分支与内部丢文件自查；`create()` 对 `modeling` 步骤只读挂 `/app/prologue` 并以 `file_digest(self.binary)` 记入 `inputs`；改用 `claim_workspace`/`reserve_budget`；全量类型标注 |
| `host/acquisition/recording.py` (148L) | `host/acquisition/recording.py` (~80L) | 瘦身 | 整删 `SourceProductions`（53L）与同仓交叉自审；保留终态尝试与可选 `conditions`/`job` 边界校验；全量类型标注 |
| `host/acquisition/rules.py` (275L) | `host/acquisition/rules.py` | 瘦身 | 删 `sampling_sources`、`available_queries`、`required_work` 弹出、规则名路径自查与 `products()` 内部自审；改用 `claim_workspace`；统一 `storage_bytes >= 0`（`0` 立即 `AllowanceExhausted`）；全量类型标注 |
| `host/acquisition/replenishment.py` (300L) | `host/acquisition/replenishment.py` | **重写升级** | 接入 `plan_tiered_gaps()` 实现 Wave 0–4 批量三档合批推进；直传 `task.binary`；删 `required_services`/`unresolved_services`/自哈希；零写库 `storage_bytes == 0` 语义；保留 `evidence.json`/`self.failed` 防死循环；拆清函数 + 全量类型标注 |
| `host/workflow/__init__.py` (0L) | 保留 | 保留 | 包标记 |
| `host/workflow/options.py` (33L) | `host/workflow/options.py` | 增强 | 增补 `collect_gaps`、`gap_fallback_ns` 与 `ExplorationOptions` 外推/拓扑字段 |
| `host/workflow/latency.py` (56L) | `host/workflow/latency.py` | 润色 | 全量 Py3.11 类型标注与段落空行 |
| `host/workflow/prediction.py` (367L) | `host/workflow/prediction.py` | **瘦身增强** | 整删 26 处 `local_core` 分支；全链接通 `serve`/`serve-batch` `--collect-gaps`/`--gap-fallback-ns` 与 `cost-gaps.json` 批量 `bind_gap`；升级 `basis()` 含 `routed_cost_identity` 与策略；`match` 替换 `type() is`；显式 UTF-8；全量类型标注 |
| `host/workflow/targets.py` (78L) | — | **合并删除** | 合入 `host/workflow/exploration.py` |
| `host/workflow/report.py` (85L) | — | **合并删除** | 删 `unresolved_services` 后合入 `host/workflow/exploration.py` |
| `host/workflow/exploration.py` (158L) | `host/workflow/exploration.py` (~280L) | **合并增强** | 吸收 `ExplorationTarget` 与 `ExplorationReport`；删 `BinarySnapshot`、`copy_context`、`unresolved_services`；改用 `claim_workspace` 与直传 `self.binary`；透传外推/拓扑/批量扫缺（`--deployment` 非 `--details` 默认开 `--collect-gaps`）；`targets` 汇报 `unique_gaps`/`by_tier`；显式 UTF-8；全量类型标注 |

### 2.3 已登记最小跨闭包接缝（6 处，严禁越界扩散）

| 编号 | 文件路径 | 改动范围与必要性 |
| :---: | :--- | :--- |
| **S1** | `pyproject.toml:12` | `prologue-cli = "prologue.host.cli.cli:main"` → `"prologue.host.cli:main"`（随 `host/cli/` 压平同步） |
| **S2** | `src/python/prologue/integrations/frameworks/sglang/acquisition/bindings.py` | 删 `CostSource`、`SGLangSampling`、`Selection` 导入、`SGLangLaunch.sampling()` 与 `HostAdapter.revision()`；`HostAdapter.images()` 无参返回静态 `{"source_image": ..., "control_image": ...}` |
| **S3** | `src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py` | 整删仅服务 `costs.py` 的 `HostWindow`、`SGLangSampling`（~117L）及 `TYPE_CHECKING` 死引用，保留 `BatchHostReuse` |
| **S4** | `src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py:312-314` | 删 3 行僵尸 `device["required_work"] = copies`（原 `LocalCopies` 已于 Phase 7B 删除） |
| **S5** | `src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py` | ① 扩展 `LocalPrimitive` 支持消费 C++ `cost-gap(s).json` 精确反演 15 类原语几何（含 `moe_grouped_gemm`/`embedding` `dtype` 透传与正算校验；`ep_alltoall` 缺口诚实抛 `EvidenceGap("unbound_primitive_geometry")`）；② `qualify()` 写入每条记录 `provenance["native_recording"] = recording.attempt_id` |
| **S6** | `README.md` | 同步 Python 3.11+ 基线、替换已删 `--from-collection` 示例、对齐 5 域 12 命令速查表（~15 行） |

> **显式跨阶段边界（留归 Phase 9/10，不在 Phase 8 越界改动）**：`example/coarse_graph/run.py` 微调、全仓既有 `src/` 遗留单测（如 `verification/tests.py`、`src/engine/**/tests.cpp`）向根 `tests/` 统一迁移与微排版 → 留归 **Phase 9**；FA3 `fa3_api_envelope` 与前置 Host 准备段双计收口及大规模真机验证 → 留归 **Phase 9/10**（本阶段在 `docs/design/performance.md` 如实记录当前口径）。

---

### 2.4 支柱三 & 支柱四：守门底线、量化质量目标与统一根 `tests/` 方案

#### A. 绝对不可削减的核心底线（Never Cut）

1. **单写者锁与原子持久**：`LibraryStore` 阻塞 `.library.lock` + 硬链接 `.staging-<id>` + `before_commit(staged, identity)` + 原子重命名 + `current.json` 切换；任务/采集/生产/会话非阻塞 `.lock`；`write_json` 原子替换。
2. **容器与预算底线**：`reserve_budget` 崩溃保守扣费；`OwnedContainers` 与 `NativeAttempt.recover` / `PredictionProcess.recover` 崩溃回收；`ModelingProcess`/`PredictionProcess` 显式 `--runtime runc --network none`；`AscendDeployment` 显式 `--runtime ascend` 与 `--local-shards` 单卡分片及 4 种 `capture run` 模式。
3. **真实外部边界**：CLI 参数互斥/范围校验、`asset_path()` 防路径穿越、`load_primitive_records()` 外部样本 schema/有限非负值校验、`RequestLatency` 对 C++ 结果校验、`PredictionSeal` 依赖的 `file_digest()`、训练隔离依赖的 `native_recordings` 与 `provenance.native_recording`。

#### B. 量化质量参考目标（防膨胀守门，拒绝为凑数字压行或砍真边界）

| 指标（`__init__` + `__main__` + `host/**`） | 基线 (`af5c648`) | Phase 8 收口目标 |
| :--- | --: | --: |
| 生产文件数 | 45 | **32**（净减 13 文件，删 `host/cli/` 2 层目录） |
| 生产 `raise` | 153 | **≤ 85**（降幅 ≥ 44%，零自产文件互查） |
| 生产 `isinstance` | 18 | **≤ 5**（`solver.py == 0`、`catalog.py == 0`） |
| `type()` 比较 (`is`/`in`) / `from __future__` | 4 / 0 | **0 / 0**（JSON 整数防 `bool` 改用 `match`） |
| 未标注函数 | 217 / 311 | **0 / 全部**（纯 Py3.11 语法，严禁 Py3.12+ 语法） |
| MaxNB（最大连续非空行） | 56 | **≤ 25**（逻辑段落留白充分，零缩进双空行） |
| 缺 `encoding="utf-8"` 的 `read_text`/`write_text` | >0 | **0** |
| `src/` 下新增测试文件 | 0 | **0**（硬红线） |

#### C. 正式单元测试方案：`tests/python/test_host_orchestration.py`

在仓库根 `tests/python/` 新增单一高信噪比、快速（`< 5s`）、零 NPU 依赖、Py 3.11 & Py 3.12 双运行时全通的正式测试模块（全量类型标注、`ruff` + `ruff format` 零告警，**不写防御性畸形 JSON 负例废桩**），覆盖 6 组核心契约：

1. **`GapPlanningTests`（纯核解包与三档规划）**：构造含 Tier 1（`dense_gemm`、`rmsnorm`、`local_d2d`）、Tier 2（`hccl_allreduce`、`host_transfer`）、Tier 3 原语（不等长 `paged_attention`、`moe_grouped_gemm`、`embedding`）、Tier 3 残差（`host_interval`、`config_residual`）及 `duration_overflow` 的多目标 `cost-gaps.json`，验证 `unpack_gap_report()`（确认剥离 `count`）、`CostRequirements.gap_report()` 与 `plan_tiered_gaps()` 的跨目标去重、命中累加、严格三档顺序与 `unplanned` 归类。
2. **`PrimitiveInversionTests`（SGLang 15 类原语反演与诚实边界）**：验证 15 类物理原语（含 QK-norm `head_dim`、不等长 `paged_attention`、FP16 `moe_grouped_gemm` / `embedding`）由 C++ 缺口反演得到的 `PrimitiveProbePlan` 前向特征与原缺口 100% 恒等；验证 `ep_alltoall` 缺口诚实抛 `EvidenceGap("unbound_primitive_geometry")`；验证 `LocalPrimitive.qualify()` 写入 `provenance["native_recording"]`。
3. **`LibraryStoreAndIncrementTests`（三档增量重拟合、便携路径与原子发布）**：
   - 连续发布两批 `"records"` 产品（首批建 Tier 1/2/3 模型，次批同分区追加坐标池化重拟合扩界）+ 残差 `"samples"` 产品，验证无冲突覆盖、预导入无源文件共享模型得以保留、`primitive_sources` 与 `primitive_training[*].source` 为相对便携路径、`ReferenceRecording.training()` 可检出 `provenance.native_recording`；
   - 验证 `LibraryStore.publish()` 异常中断自动清理 `.staging-*` 不损原 `current.json`、正常发布未改文件共享 inode（`st_nlink > 1`）且 `AcquisitionBudget.published_bytes()` 准确计费（验证 `before_commit(staged, identity)`）；
   - 验证 `LibraryRelease.publish_from_production()` 原子发布固定 release，及 `PredictionProcess.basis()` 在 Tier 3 `config_id` 原语更新或策略变化后哈希必变。
4. **`ReplenishmentAndBudgetTests`（Wave 0–4 合批推进与 `storage_bytes == 0`）**：
   - 验证 `--deployment` 下 `storage_bytes=0` 允许只读查询现库并在零落盘（不建 `acquisition/` 写库）前提下回报 `allowance_exhausted`；验证无 `--deployment` 时 `storage_bytes=0` 明确报 `ValueError`；
   - 用桩规则驱动 `Replenishment.advance()` 消费多目标 `cost-gaps.json`，验证 Wave 1 → Wave 2 → Wave 3 单轮推进与 `evidence.json`/`self.failed` 防死循环。
5. **`HostCliAndWorkflowTests`（扁平 CLI 与参数透传）**：
   - 验证 5 域 12 命令正常解析与 `--help` 完整输出，拒收已删参数/子命令（`--framework`、`--platform`、`--framework-version`、`cost acquire`、`cost extract`、`--transport-samples`、`library publish --from-collection`、`verify fixed-graph`）；
   - 验证 `PredictionProcess.core_arguments()` 对 `serve`/`serve-batch` 生成精确 `--collect-gaps`/`--gap-fallback-ns`/`--extrapolation`/`--topology-context`，且拒绝 `--collect-gaps` 与 `--execution-trace`/`--execution-inputs`/`--details` 混用。
6. **`EngineCostParityTests`（`@skipUnless(os.environ.get("PROLOGUE_BINARY"), ...)` 真引擎跨语言联调）**：
   - 拟合初始 v2 `costs.json` → 调真实 Release `prologue cost-points` 验证域外 `outside_sample_ranges` → 经 `LocalLibraryIncrement` + `LibraryStore` 增量发布扩界原语样本 → 复跑 `prologue cost-points` 验证 Tier 1/2/3 全部 `covered` 且 C++ 与 Python `evaluate_model()` 逐纳秒 0 ns 偏差。

---

### 2.5 `docs/design/` 7 篇静态设计文档逐篇同步清单

严格遵守 `docs/design/engineering_constraints.md` 三层文档纪律（仅定义当前静态架构/合同/约束，**零跨层指向 `docs/windows/` 链接**，不记实施进度，全部相对链接可解析）：

| 文档路径（现行行数） | 必须清除的过时表述 | 必须同步的最新唯一事实源 |
| :--- | :--- | :--- |
| **`docs/design/architecture.md`** (191L) | 三条验证路径中的“固定图性能验证”；`core/adapters.py`；`host/registry.py` 动态路由；`prologue_local_graphs`；`Ascend 独立参考`；`cost_families.json` | 收口为**两条独立验证路径**（`structure` + `autonomous`）；补入 `--collect-gaps` 批量三档补采闭环；更新静态无环分层图与目录表（`host/cli.py`、统一根 `tests/`、`src/shared/performance_catalog.json` 18 原语三档单源、C++23 零 JSON 核心 `yyjson` + `std::expected`） |
| **`docs/design/performance.md`** (80L) | 旧 6 类通用模型、单点 `cost-gap.json` 旧框图、旧 `--attention-sites` / `local_copy` 就绪采样器、经验曲线主线与固定图归因 | **全面升级**：`src/shared/performance_catalog.json` (v2) + 生成 `catalog.hpp` 单源；18 原语三档共享域（Tier 1 `hardware_global` 7 / Tier 2 `topology_link` 6 / Tier 3 `config_private` 5）；4 种闭式模型与纯标准库相对加权 NNLS/分层坐标 CV；`strict`/`controlled` 透明外推与 `ExtrapolationLedger`、`--topology-context`；512 MiB 冷 L2 驱逐 + `queued_single_v2` / `fa3_api_envelope`（诚实注明 FA3 封装边界）/ `host_wall` / `MPOL_BIND` 微探针、`--performance-timing` 轻采与 `--collect-gaps`/`--gap-fallback-ns` 批量三档补采增量发布闭环 |
| **`docs/design/templates.md`** (148L) | `prologue execute`（`initial_inputs=ready`）；隐含旧 `--service-reference`；缺 Phase 3/6/7B 机制说明 | 补齐两级因果保真 Host 异步突发粗化（`coarsen`、`ThreadVisibility`、`ProjectionEvidence::work_bursts` 活性守恒）、`NativeSpan::primitives` / `PrimitiveStepSpec` 与三级 `describe_work()` 结构化原语直出合同（零框架类名泄漏）；同步 `--performance-timing` NPU-only `Level0` 轻采与 `--local-shards` 权重桥 |
| **`docs/design/user_contract.md`** (113L) | 旧 6 条 `verify` 命令、`cost acquire`、`--from-collection`、`--transport-samples`；“三条独立验证路径”；`inputs/` 编译程序快照（`BinarySnapshot`） | 对齐 5 域 12 命令公开表；补齐 `--extrapolation`、`--max-extrapolation-ratio`、`--topology-context`、`--collect-gaps`、`--gap-fallback-ns`、`--performance-timing`、`--from-release`、`--from-production`、`cost extract-device/extract-host` 合同；明确 `storage_bytes` 语义（`--deployment` 下 `0` = 只读查库零写库）；收口为两条验证路径与 `cost-gaps.json` / `extrapolation` 输出布局 |
| **`docs/design/development.md`** (242L) | `OpenSSL`；`Python≥3.10`；`prologue_local_graphs`；`host/cli/cli.py` 与 `host/registry.py` 链接；6 条已删 C++ 命令；`cost acquire`/`--kind batch`/`--from-collection`/`verify source\|inputs\|local-graphs\|fixed-graph`；`sampling-cuts`/`prepare_matrix.py`/`matrix.py`；“不新增独立测试脚手架/CTest” | 更新为 Python ≥ 3.11（`ruff --target-version py311`）、三镜像物理隔离、C++23 `nlohmann-json≥3.11` + `yyjson` 构建与 CTest 目标表、**10 条现行 C++23 命令**（含 `serve`/`serve-batch` `--collect-gaps`）、**5 域 12 条 Python 宿主命令**（链接 `src/python/prologue/host/cli.py`）、`workers/capture.py` 现行 `capture`/`interpret`/`export` 入口、常青 `example/coarse_graph/`（`run.py`/`azure_workload.py`/`input.json`）、批量三档补采与 `--from-production` 手册、以及 `AGENTS.md` §2 统一根 `tests/`（`ctest`/`unittest`/`ruff`/`clang-format`）日常开发规范 |
| **`docs/design/engineering_constraints.md`** (131L) | L38 `prologue/<职责>/<文件>.hpp` 旧 include 路径；L58 `Python 3.10`；L77 “固定图验证”；L93 “不新增或恢复独立 test 工程、CTest...” | 外科手术式同步 4 处：① C++ include 根对齐 `src/engine/`（`core/`、`adapters/`、`tools/`）；② Python 基线 `3.10 → 3.11`；③ 删固定图验证；④ 将禁止测试条款更新为 `AGENTS.md` §2 统一根 `tests/` 与 `ctest` 正式测试治理（严禁 `src/` 散落测试与防御性负例废桩），强化单所有者不变量与禁止自查防御纪律 |
| **`docs/design/verification.md`** (139L) | 整块废弃资产：`fixed-graph`、`verify source/inputs/local-graphs`、`prologue_local_graphs`、`SciPy` + `SymPy` LP、`verification/core/`、`verification/structure/checks/`、`--metrics-only`、`--schedule-diff`、`prepare_matrix.py`、`matrix.py`、`--service-reference`、`eventfd` 唤醒 | **全面重写**：精确对齐 Phase 5 扁平双主线——① 执行结构验证（`verify structure` 在线单阶段 + `--compare-only`、`NativeCase`、纯标准库 $O(V+E)$ 两遍拓扑钳位 `realize_clocks()`、`extract_execution_inputs()`、`action-layouts`、`compare_boundary_order()` 最小传递投影）；② 自主闭环评分（`verify autonomous` 在线 + `--sealed-prediction` `PredictionSeal` 密码学封印、模板 + v2 `costs.json` 含 `primitive_training` 双向训练隔离、`--latency-only` 参考核对、TTFT/TPOT MAPE 与外推摘要） |

---

## 三、分步实施顺序（自底向上，单职责链推进）

1. **Step 1 — 纯核性能层升级与排版润色**：改造 `host/performance/{catalog,solver,fitting,requirements,__init__}.py`（清 `isinstance`/`type()` 比较、打破全部 >25 行代码墙、落地 `unpack_gap_report`/`iter_gap_records`/`plan_tiered_gaps`/`merge_fitted_costs` 与 `CostRequirements` 批量缺口/外推透传）。
2. **Step 2 — 运行时与双库去自查瘦身 + 三档增量发布**：重写 `host/runtime/workspace.py`（4 个扁平函数）、瘦身 `host/runtime/{docker,limits}.py` 与 `host/libraries/{store,release,templates,increment}.py`（删 `.pending.json` 与写后 Docker 自查、修正 `before_commit(staged, identity)`、打通 `"records"` 三档池化重拟合与 `publish_from_production`/`routed_cost_identity`）。
3. **Step 3 — 采集编排统一与最小 SGLang 接缝**：整删 `host/acquisition/{costs,adapters}.py`，瘦身 `options/budget/capture/fitting/production/recording/rules.py`，重写 `replenishment.py` 为 Wave 0–4 批量流水线；同步 4 处 `sglang/acquisition/{bindings,sampling,local_recipes,primitive_recipes}.py` 接缝（S2–S5）。
4. **Step 4 — 工作流 `--collect-gaps` 贯通与 CLI 单模块收口**：升级 `host/workflow/{options,latency,prediction,exploration}.py`（删 `local_core`、`targets.py`、`report.py`、`copy_context`、`unresolved_services`），整删 `host/registry.py` 与 `host/cli/` 子树并落盘单模块 `host/cli.py`，同步 `__main__.py` 与 `pyproject.toml`（S1）。
5. **Step 5 — 正式单元测试与静态文档同步**：编写 `tests/python/test_host_orchestration.py`，同步更新 7 篇 `docs/design/*.md` 与 `README.md`（S6）。
6. **Step 6 — 全量离线门禁自检**：逐一通过 §4 全部 Gate 1–5，确认零临时文件残留、零越界修改。

---

## 四、可复现验证门禁（Verification Gates）

### NPU 实测评估
- **Phase 8 无需强制 NPU 实测**：本阶段不修改 `src/probes/`、`src/engine/`、`platforms/ascend/`、`sglang/observation/` 或任何 Dockerfile，全部物理探针执行路径已在 Phase 7B Round 2 于 Ascend 910B3 真机验证通过。以下 **Gate 1–5 全部在 `--runtime runc --network none` 离线隔离环境下 100% 可复现**，为本阶段充分必过门禁；大规模多卡真机全闭环验证按窗口规划统一在 Phase 10 执行。

### Gate 1：静态质量、Python 3.11 兼容、AST 量化与死引用清零

```bash
# 1A. Ruff Py3.11 lint、根 tests/python 格式化与 git diff 空白卫生
ruff check --target-version py311 --no-cache src example tests
ruff format --check --no-cache tests/python
git diff --check -- src tests pyproject.toml docs/design README.md

# 1B. Python 3.11.15 (sglang) 与 Python 3.12.3 (modeling) 双运行时字节码编译
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" \
  -e PYTHONPYCACHEPREFIX=/tmp/pyc prologue-phase3-sglang:local \
  python3 -m compileall -q /repo/src/python /repo/tests/python
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" \
  -e PYTHONPYCACHEPREFIX=/tmp/pyc prologue-modeling:ubuntu24.04 \
  python3 -m compileall -q /repo/src/python /repo/tests/python
```

并在 `prologue-modeling:ubuntu24.04`（只读挂载）执行 AST 与引用审计，确认：
- 主责闭包文件数 `== 32`（`host/cli/`、`host/registry.py`、`host/acquisition/{costs,adapters}.py`、`host/workflow/{targets,report}.py` 均已物理删除）；
- `raise <= 85`、`isinstance <= 5`（`solver.py == 0`、`catalog.py == 0`）、`type()` 比较 `== 0`、`from __future__ == 0`、未标注函数 `== 0`、`MaxNB <= 25`、缩进块内双空行 `== 0`、缺 UTF-8 读写 `== 0`、`src/` 新增测试文件 `== 0`；
- 全仓活动源码（`src/`、`example/`、`tests/`）对已删符号（`host.registry`、`AdapterRegistry`、`host.acquisition.costs`、`CostAcquisition`、`CostSource`、`SGLangSampling`、`HostWindow`、`TransportSamples`、`BinarySnapshot`、`local_core`、`.pending.json`、`SourceProductions`、`sampling_sources`、`available_queries`、`retire_projection`、`run_worker`、`required_services`、`unresolved_services`、`copy_context`）引用数为 **0**。

### Gate 2：C++23 Release 构建 + CTest + 双运行时统一单元测试 + Phase 5 回归

```bash
# 2A. Modeling 容器 (Py3.12.3)：新鲜 Release 构建 + CTest (5/5) + tests/python (带真实二进制) + verification.tests (8/8)
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" \
  prologue-modeling:ubuntu24.04 bash -lc '
    cmake -S /repo -B /tmp/build-p8 -DCMAKE_BUILD_TYPE=Release &&
    cmake --build /tmp/build-p8 --parallel 8 &&
    ctest --test-dir /tmp/build-p8 --output-on-failure &&
    PROLOGUE_BINARY=/tmp/build-p8/prologue PYTHONPATH=/repo/src/python \
      python3 -m unittest discover -s /repo/tests/python -v &&
    PYTHONPATH=/repo/src/python python3 -m unittest prologue.verification.tests -v
  '

# 2B. SGLang 推理容器 (Py3.11.15，保留默认 LD_PRELOAD)：验证双运行时全通
docker run --rm --runtime runc --network none -v "$PWD:/repo:ro" \
  -e PYTHONPATH=/repo/src/python prologue-phase3-sglang:local \
  python3 -m unittest discover -s /repo/tests/python -v
```

通过判据：CTest **5/5** 全绿；`tests/python/`（含 `test_sglang_primitives.py` 与 `test_host_orchestration.py`）在 Py3.12（带真二进制）与 Py3.11 均 **0 errors / 0 failures**；`prologue.verification.tests` **8/8** 全绿。

### Gate 3：独立 Wheel 离线安装与 `prologue-cli` 公开入口验证

在 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）临时 venv 内离线安装根包并脱离源码树（`cd /`）验证：
1. `prologue-cli --help` 及全部 5 域 12 命令 `--help` 均返回退出码 `0`（无 `configure=` 报错）；
2. 已删参数/子命令（`--framework sglang`、`cost acquire`、`cost extract`、`library publish --from-collection`、`verify fixed-graph`）均被 `argparse` 明确拒收（非零退出）；
3. `prologue-cli library inspect --libraries /repo/data/physics-probing/phase2/libraries/qwen8-tp2/shared-release` 正常输出三档摘要 JSON（验证 `prologue.host.cli:main` 与 `share/prologue/performance_catalog.json` 打包完整）；
4. 复核 `docker/images/{control,sglang}/Dockerfile` 所有 `COPY` 源路径有效且保持零 `prologue.host` 依赖。

### Gate 4：真实 C++23 引擎 + Control 容器离线端到端闭环验收（宿主机临时 `/tmp` 目录，完即清理）

使用新鲜构建的 Release `prologue`、`prologue-modeling:ubuntu24.04`、`prologue-control:stage2-qualified-hooks` 及 `data/physics-probing/phase2/` 归档资产依次实跑：
1. **单目标 `--collect-gaps` 真实缺口扫描**：对 `qwen8-tp2` 存在缺口的目标运行 `predict run --collect-gaps --gap-fallback-ns 100000 --extrapolation controlled` → 返回退出码 `1`（不崩溃），生成有效 `cost-gaps.json`（`status == "gaps_found"`、`by_tier` 齐全、各行 `invocation.native_inputs` 已自动绑定），**不生成虚假 `result.json`**；将该真实 `cost-gaps.json` 送入 `plan_tiered_gaps()` 验证无错分类；
2. **零缺口回归 & 常驻 `PredictionSession`**：使用 `given_work_ns` 与已覆盖库分别跑 `predict run` 与 `PredictionSession`（`serve-batch`，含 `--collect-gaps` 路径）→ 正常产出 `result.json` / `gaps_collected` 回执，零残留容器；
3. **矩阵探索幂等恢复 & `--deployment --storage-bytes 0` 语义**：
   - 只读 `predict explore --collect-gaps --extrapolation controlled` 跑 2 目标矩阵：验证 `inputs/` 无 `prologue` 二进制副本与 `.staging`，产出 `result.json` + `summary.md`，相同 `--output` 二次复跑命中 `outcome.json` 缓存零重复容器启动；
   - `predict explore --deployment <tmp>/dep.json --storage-bytes 0 --card-budget-seconds 0 --postprocessing-budget-seconds 0 --attempt-limit 0`（指向可写临时库目录）：验证正常跑完 `--collect-gaps` 预测并诚实回报 `cost_gap` + `allowance_exhausted`，`acquisition/` 与临时库目录零新增写库字节；
4. **批量三档 `cost fit` + `library publish --from-release` + `library inspect`**：将步骤 1 的真实 `cost-gaps.json` 与 `data/physics-probing/phase2/primitive-samples.json` 传入 `cost fit --primitive-samples ... --gap <cost-gaps.json> --binary ...` 输出 v2 `costs.json`，经 `library publish --from-release` 发布并以 `library inspect` 核验三档摘要一致；
5. **Phase 5 双验证主线回归**：通过新单模块 `host/cli.py` 执行 `verify structure --compare-only` 与 `verify autonomous --sealed-prediction`，确认 Phase 5 入口 100% 正常。

### Gate 5：`docs/design/` 7 篇文档与 `README.md` 完整性及防陈旧审计

1. 自动化脚本扫描 `docs/design/*.md` 与 `README.md` 全部相对 Markdown 链接：**0 断链**，且 `docs/design/` 内 **0 条**跨层指向 `docs/windows/` 的链接；
2. 关键词扫描 `docs/design/*.md` 与 `README.md`：确认已废资产关键词（`prologue_local_graphs`、`fixed-graph`、`verify source`、`verify inputs`、`verify local-graphs`、`Python≥3.10`、`Python 3.10`、`3.10`、`SciPy`、`SymPy`、`OpenSSL`、`host/registry.py`、`host/cli/cli.py`、`prepare_matrix.py`、`matrix.py`、`--service-reference`、`--attention-sites`、`sampling-cuts`、`cost acquire`、`--from-collection`、`--transport-samples`、`BinarySnapshot`、`.pending.json`、`不新增.*测试脚手架`、`不新增或恢复独立 test`）命中 **`0`**；
3. 通读核验 7 篇设计文档的 Mermaid 图、命令表、目录映射与当前代码树 100% 互为唯一事实源。
