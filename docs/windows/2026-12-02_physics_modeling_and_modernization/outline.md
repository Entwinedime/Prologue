# 物理性能层重构、Host 粗化、全仓闭包现代化与大范围实证 — 窗口纲领（Outline）

**开始日期**　2026-12-02（起点基线：`4bd4bca`；2026-12-03 完成 Phase 1–4 后于 `54b2658` 按四层审查宪法重划后续全 `src/` 闭包；多 Agent 协作规程见 [swarm-workflow.md](swarm-workflow.md)）

---

## 一、双主线战略与四层评判宪法

与现有主流 LLM 推理模拟器（人工重写简化调度器 + 静态迭代公式）相比，Prologue 的核心护城河在于**无卡运行原生推理框架控制面（SGLang）+ 自动投影因果执行图 + 时间线动态闭环驱动**。本窗口围绕两大并重主线推进：

1. **第一重点（能力与泛化突破）**：构建彻底解耦的 18 原语三档物理性能层、因果保真 Host 异步突发粗化、低畸变轻量探针、框架观察层原生原语直出与宿主批量三档补采，最终在大范围真实长流与跨配置实证中检验系统价值。
2. **第二重点（全仓 `src/` 深度精简与现代重塑）**：严格遵循 [swarm-workflow.md](swarm-workflow.md) §4 **四层宪法**（逻辑设计要求与代码实现要求双维度交织）——① 目的感、真实工作流与宏/中/底层运行逻辑贯通（杜绝顺手凑合与特例烂账，拒绝机械查表式审查）；② 高门槛功能/支线/接口删减（坚决不要任何历史兼容性）；③ 底层代码精简度与清除防御噪音（彻底告别“网络安全审计式”找畸形反例与兄弟猜忌校验）；④ 现代 C++23 / Python 3.11 设计美感、深模块与充足段落空行可读性。

---

## 二、二十八阶段宏观路线与全仓演进矩阵

- **大阶段 I · v1.0 底座与 Eager 全面实证（Phase 1–15）**：
  - **Phase 1–4（已完成 PASS，基线 `54b2658`）**：完成 910B 物理摸底、性能层与 Host 粗化核心能力落地、探针硬化与 C++ 核心零 JSON 框架搭建；
  - **Phase 5–8（已完成 PASS，基线 `131efd5`）**：按四层宪法完成全仓 `src/` + `example/` + `docker/` + `docs/design/` 逐闭包重塑；
  - **Phase 9（已完成 PASS 收敛，基线 `b6527a2`）**：完成 3 轮串行独立全仓库四层提纯与统一根 `tests/` 改造；
  - **Phase 10–13（诊断与多维实证）**：冷启动闭环（Phase 10）→ 复杂调度/长流压力与封版冻结（Phase 11）→ 冻结单配置外推与诚实度盲测（Phase 12）→ 跨模型/跨拓扑选型排序与三档共享降本盲测（Phase 13）；
  - **Phase 14–15（v1.0 结账与分水岭重构）**：对照 `4bd4bca` 结清 v1.0 基线总账并归拢体验/架构建议蓄水池（Phase 14）→ **≥ 3 轮串行双准则全仓审查与重构（Phase 15）**，清净 Phase 10–13 修复期残留，封稳 v1.0 代码底座。
- **大阶段 II · 统一入口、提速与风险建模补强（Phase 16–19）**：打通全拓扑统一 `predict explore` 自动补采与 `--local-shards` 一等开关（Phase 16）→ 建库/预测全链路提速（Phase 17）→ 耗时加权风险校准、长上下文非线性与纯经验曲线物理化（Phase 18）→ **≥ 3 轮串行分水岭全仓审查重构与体验/效率回归（Phase 19）**。
- **大阶段 III · 单机 8× Ascend 910B3 生产核心计算范式（Phase 20–23）**：Ascend ACLGraph 图捕获模式（Phase 20）→ 量化原语与 W8A8/W4A16 模型（Phase 21）→ DeepSeek MLA 与单机 8 卡满载大模型含 8 卡 `--local-shards`（Phase 22）→ **≥ 3 轮串行分水岭全仓审查重构（Phase 23）**。
- **大阶段 IV · 单机高阶调度特性与 v2.0 纯冻结大考（Phase 24–28）**：可组合调度开关骨架（Phase 24）→ 异步多流计算-通信重叠与资源争用建模（Phase 25）→ 投机解码（MTP/EAGLE）与动态流量/动态路由建模（Phase 26）→ **≥ 3 轮串行分水岭终审重构与 v2.0 发布冻结（Phase 27）** → v2.0 全生产栈纯冻结盲测大考与窗口总账收官（Phase 28）。
- 运行模式（`AUTONOMOUS` / `AGILE`）、实时模型编制、提交推送策略（默认 `AUTO_ON_PASS`）与长冻结验证巡检机制统一由 [status.md](status.md) 与 [swarm-workflow.md](swarm-workflow.md) 动态维护。

| Phase | 独立宏观指导 | 执行子目录 | 负责的逻辑代码闭包 | 核心产出 |
| :--- | :--- | :--- | :--- | :--- |
| **Phase 1** | [Ascend 910B 物理规律摸底](phases/phase-1-ascend-physics-probing.md) | `phase1/` | *探索阶段（不改主仓闭包）* | 实测 910B 物理曲线、冷/热 L2 差异、共享边界与 24/24 无插桩长流标尺（已完成） |
| **Phase 2** | [解耦式物理性能层闭包](phases/phase-2-performance-layer-closure.md) | `phase2/` | **Closure A**：`src/shared/` + `core/performance/` + `host/performance/` | 18 原语事实源、三档共享域、纯标准库 NNLS/CV 拟合与 0 ns 跨语言对齐（已完成） |
| **Phase 3** | [图粗化、探针与硬件平台底层闭包](phases/phase-3-graph-probes-platform-closure.md) | `phase3/` | **Closure B**：`core/graph/` + `src/probes/` + `platforms/` + `runtimes/` | 因果保真两级 Host 粗化、探针并发硬化与 `--performance-timing` 轻采集（已完成） |
| **Phase 4** | [C++23 仿真引擎全核心收口闭包](phases/phase-4-cpp-engine-core-closure.md) | `phase4/` | **Closure C**：`core/{contracts,templates,serving}/` + `adapters/` + `tools/` + CMake | 74/74 零 JSON 核心、`yyjson` 热路径直解、`std::expected` 与 `--collect-gaps`（已完成） |
| **Phase 5** | [验证层与示例清场重建](phases/phase-5-verification-examples-rebuild.md) | `phase5/` | `verification/` + `example/` + `host/cli/commands/verify.py` | 整删 `fixed/`、自审模块、`scipy`/`sympy` LP 与过时示例；收敛为极简 `structure` + `autonomous` 双主线 |
| **Phase 6** | [C++ 引擎与探针全量瘦身提纯](phases/phase-6-cpp-engine-probes-diet.md) | `phase6/` | `src/engine/` + `src/probes/` + `src/shared/` + 根 `CMakeLists.txt` | 删零调用/旧轨 CLI 与探针钩子、移除 `OpenSSL`、大砍冗余 `throw` 与 `*_io` 样板、补空行并开放 18 原语接缝 |
| **Phase 7A** | [Python 底座、平台与 SGLang 控制面重建](phases/phase-7a-python-core-platform-control-rebuild.md) | `phase7a/` | `common/` + `workers/` + `integrations/{bindings,platforms,runtimes}` + `sglang/{abi,shared,control}` + `control` Dockerfile | 拆全部单实现动态路由；删 `ascend/reference/` 与 `--service-reference`；压平控制面与清除兄弟防御 |
| **Phase 7B** | [SGLang 观察层 18 原语与采集配方重建](phases/phase-7b-sglang-observation-acquisition-rebuild.md) | `phase7b/` | `sglang/{observation,acquisition}` + `sglang` Dockerfile | **打通 18 原语原生直出**；删旧 attention/embedding/copy 配方与碎目录；**保留并精简 `--local-shards` 单卡模拟能力** |
| **Phase 8** | [宿主编排、批量补采与静态文档收口](phases/phase-8-host-orchestration-docs-closure.md) | `phase8/` | `host/`（全量含 `host/performance/` 润色）+ `prologue/__main__` + `docs/design/` | 贯通 `--collect-gaps` 三档批量补采；删 `host/registry.py`、`local_core` 与双库自查；同步静态设计文档 |
| **Phase 9** | [全仓库串行代码质量优化（≥3 轮）](phases/phase-9-repo-quality-polish.md) | `phase9/` | *全仓库全局收尾总结（`src/` + `example/` + `docker/` + `docs/design/`）* | 至少 3 轮串行独立全仓四层提纯（Impl 改用 `gemini-4-carbon-high`），清跨闭包毛刺并产出 Phase 5–9 质量总账 |
| **Phase 10** | [冷启动最小全链路闭环与物理对齐诊断](phases/phase-10-cold-start-closure-diagnosis.md) | `phase10/` | *诊断轨（单配置空库闭环，可修 Bug/机制）* | 空库自动补采全闭环、15 原语反演/微探针首验、FA3 双计核验与 Class 1/2 问题根治 |
| **Phase 11** | [复杂调度、长流压力与轻量探针诊断](phases/phase-11-complex-scheduling-stress-diagnosis.md) | `phase11/` | *诊断轨（封版前终审，可修抽象/代码）* | 长流/并发/驱逐/分块压力、因果 Host 粗化与轻量探针验证；收官冻结 SHA 与三镜像 |
| **Phase 12** | [同配置“以小搏大”外推与风险诚实度盲测](phases/phase-12-single-config-extrapolation-blind-test.md) | `phase12/` | *冻结盲测轨（零改代码）* | 极少锚点横扫并发/KV/分块/长度放大，离线封存盲测对比 3× 无插桩参考与外推倍率诚实度 |
| **Phase 13** | [跨模型、跨拓扑选型排序与三档共享降本](phases/phase-13-multi-topology-shared-library-blind-test.md) | `phase13/` | *短流排雷 → 冻结盲测轨* | 覆盖 TP4/Mistral/PP/PD/MoE-EP 帕累托排序一致性、Tier 1/2 共享降本量化与 `--local-shards` 实证 |
| **Phase 14** | [v1.0 对照 `4bd4bca` 基线总账](phases/phase-14-baseline-ledger-and-closure.md) | `phase14/` | *冻结轨（0 卡时纯汇总 + 归拢建议蓄水池）* | 对比 `4bd4bca` 全维度 v1.0 能力/机制/效率/工程总账与边界清单，移交 Phase 15 建议蓄水池 |
| **Phase 15** | [【v1.0 分水岭】双准则全仓审查重构（≥3 轮）](phases/phase-15-v1-watershed-quality-refactor.md) | `phase15/` | *分水岭重构轨（全仓库 `src/` + `tests/` + `docker/` + `docs/design/`）* | 吸收 Phase 10–14 建议蓄水池 + 独立全仓四层双准则深审重构（≥3 轮串行），封稳 v1.0 代码底座 |
| **Phase 16** | [全拓扑统一自动补采与 `--local-shards` 一等化](phases/phase-16-unified-auto-replenishment.md) | `phase16/` | `sglang/acquisition/` + `host/acquisition/` + `tests/` | 打破 `dense_worker()` 限制，补齐 PD/MoE `EvidenceRule`、`TP4` 自动探索闭环与 `--local-shards` 统一入口 |
| **Phase 17** | [建库与预测全链路提速](phases/phase-17-acquisition-simulation-speedup.md) | `phase17/` | `host/{workflow,runtime,libraries,performance}/` + `sglang/{control,acquisition}/` | 常驻控制面消灭 `22 s` 冷启动、增量 `project`/`fit` 消除 CPU 空转、合并同构补采容器 |
| **Phase 18** | [耗时加权风险校准、长上下文与曲线物理化](phases/phase-18-weighted-risk-and-long-context.md) | `phase18/` | `core/performance/` + `host/performance/` + `src/shared/` | 按预测耗时加权外推风险、`RadixCache` 等 `BoundedCurve` 物理化、长上下文（`6k–32k`）Attention 双体制特征与锚点 |
| **Phase 19** | [【大阶段 II 分水岭】双准则全仓审查重构（≥3 轮）](phases/phase-19-epoch2-watershed-quality-refactor.md) | `phase19/` | *分水岭重构轨（全仓库 + 体验/效率回归）* | 吸收 Phase 16–18 建议蓄水池 + ≥3 轮全仓双准则审视重构，验证统一入口与提速达标后放行大阶段 III |
| **Phase 20** | [Ascend ACLGraph 图捕获模式全栈建模与盲测](phases/phase-20-ascend-aclgraph-modeling.md) | `phase20/` | `sglang/{observation,acquisition}/` + `platforms/ascend/` + `src/engine/` | `graph_replay` 一等骨架、batch 分桶选图/回退 Eager 分支、固定 Replay 开销与低 Host 占比纯 Device 盲测 |
| **Phase 21** | [量化原语与量化模型支持（W8A8 / W4A16）](phases/phase-21-quantization-primitives-and-models.md) | `phase21/` | `src/shared/` + `core/performance/` + `sglang/{observation,acquisition}/` | 解除量化拒止，新增 `quant_gemm`（含量化/反量化开销）原语与单机量化模型先封后解盲测 |
| **Phase 22** | [DeepSeek MLA 与单机 8 卡满载大模型](phases/phase-22-deepseek-mla-and-8card-models.md) | `phase22/` | `sglang/{observation,acquisition}/` + `src/engine/` + `src/shared/` | MLA 吸收注意力/压缩 KV、`mla_attention` 原语、8 卡 HCCS Tier 2 与 8 卡 `--local-shards`（含权重泊车）实证 |
| **Phase 23** | [【大阶段 III 分水岭】双准则全仓审查重构（≥3 轮）](phases/phase-23-epoch3-watershed-quality-refactor.md) | `phase23/` | *分水岭重构轨（全仓库）* | 吸收 Phase 20–22 建议蓄水池 + ≥3 轮全仓双准则审视重构，清除 ACLGraph/量化/MLA/8 卡带来的分支膨胀与耦合 |
| **Phase 24** | [可组合调度开关骨架](phases/phase-24-composable-scheduling-templates.md) | `phase24/` | `src/engine/core/templates/` + `sglang/{observation,acquisition}/` | 将 `prefix_cache / chunked_prefill / mixed_batches` 重构为可组合子模板，消除组合爆炸式重采并实证 `< 6%` |
| **Phase 25** | [异步多流计算-通信重叠与资源争用建模](phases/phase-25-async-overlap-and-contention.md) | `phase25/` | `sglang/observation/` + `platforms/ascend/` + `src/engine/` | 异步 collective 提交流+等待事件边界（Dual-Batch/DeepEP Async）、HBM/AI Core 并发争用折扣与 PP2 上游复验 |
| **Phase 26** | [投机解码（MTP/EAGLE）与动态流量/路由建模](phases/phase-26-speculative-decoding-and-dynamic-traffic.md) | `phase26/` | `sglang/{observation,control,acquisition}/` + `src/engine/` | Draft+Verify 动态接受长度骨架、统计分布驱动 MoE 路由、多轮会话依赖与请求取消建模 |
| **Phase 27** | [【大阶段 IV / v2.0 分水岭】双准则全仓终审重构（≥3 轮）与冻结](phases/phase-27-v2-watershed-refactor-and-freeze.md) | `phase27/` | *分水岭重构轨（全仓库 + 不可变发布冻结）* | 吸收 Phase 24–26 建议蓄水池 + ≥3 轮全仓双准则终审重构，落盘 v2.0 不可变冻结 SHA 与镜像清单 |
| **Phase 28** | [v2.0 单机 8 卡全生产栈纯冻结大考与窗口收官](phases/phase-28-v2-production-blind-test-and-closure.md) | `phase28/` | *纯冻结盲测轨（0 代码改动 + 窗口关窗）* | 在 Phase 27 冻结基线上完成单机 8 卡全生产栈选型/外推大考，产出 v2.0 最终总账并关窗 |

---

## 三、明确取舍与科学纪律

1. **聚焦单机 8× Ascend 910B3 单引擎全生产栈（本窗口不做多机/多实例集群路由）**：集中精力打穿单机 1–8 卡的统一自动补采、提速、ACLGraph、量化、MLA、组合开关、异步重叠与投机解码；多机 RDMA 与多实例 Router 留作后续独立窗口。
2. **大阶段分水岭重构与建议蓄水池机制**：每完成一个大阶段必设一座独立分水岭重构 Phase（Phase 15 / 19 / 23 / 27），**每座分水岭至少执行 3 轮串行全仓双准则审视重构**；前序普通 Phase 在 `report.md` 末尾沉淀事实性体验与架构建议，由分水岭 Phase 吸收并叠加独立全仓审视，防止架构腐化与体验债累积。
3. **彻底零历史兼容**：不做对外版本升级，不为迁就旧格式、旧匿名样本、旧固定图轨道或人工畸形负例保留双轨胶水与冗余防御。
4. **拒绝局部补丁、盲测污染与长冻结空转**：严禁手调倍率、残差补偿表或看留出残差回调模型；大范围冻结验证前须通过“体验与效率准入门禁（Pre-Freeze Readiness Gate）”，长冻结验证期辅以三权分立只读巡检熔断（`Watchdog` → 双只读顾问 `2:0` 全票裁决 → `coordinator` 执行停机），确保不随意打断、也不闷头返工。
5. **独立按现状规划**：每个 Phase 启动前由规划 Agent 独立审视最新源码制定 `plan.md`，确保每步决策基于实时代码事实而非过时假设。
