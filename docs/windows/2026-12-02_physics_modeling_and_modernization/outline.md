# 物理性能层重构、Host 粗化、全仓闭包现代化与大范围实证 — 窗口纲领（Outline）

**开始日期**　2026-12-02（起点基线：`4bd4bca`；2026-12-03 完成 Phase 1–4 后于 `54b2658` 按四层审查宪法重划后续全 `src/` 闭包；多 Agent 协作规程见 [swarm-workflow.md](swarm-workflow.md)）

---

## 一、双主线战略与四层评判宪法

与现有主流 LLM 推理模拟器（人工重写简化调度器 + 静态迭代公式）相比，Prologue 的核心护城河在于**无卡运行原生推理框架控制面（SGLang）+ 自动投影因果执行图 + 时间线动态闭环驱动**。本窗口围绕两大并重主线推进：

1. **第一重点（能力与泛化突破）**：构建彻底解耦的 18 原语三档物理性能层、因果保真 Host 异步突发粗化、低畸变轻量探针、框架观察层原生原语直出与宿主批量三档补采，最终在大范围真实长流与跨配置实证中检验系统价值。
2. **第二重点（全仓 `src/` 深度精简与现代重塑）**：严格遵循 [swarm-workflow.md](swarm-workflow.md) §4 **四层宪法**（逻辑设计要求与代码实现要求双维度交织）——① 目的感、真实工作流与宏/中/底层运行逻辑贯通（杜绝顺手凑合与特例烂账，拒绝机械查表式审查）；② 高门槛功能/支线/接口删减（坚决不要任何历史兼容性）；③ 底层代码精简度与清除防御噪音（彻底告别“网络安全审计式”找畸形反例与兄弟猜忌校验）；④ 现代 C++23 / Python 3.11 设计美感、深模块与充足段落空行可读性。

---

## 二、十四阶段宏观路线与全仓 100% 闭包矩阵

- **Phase 1–4（已完成 PASS，基线 `54b2658`）**：完成 910B 物理摸底、性能层与 Host 粗化核心能力落地、探针硬化与 C++ 核心零 JSON 框架搭建；
- **Phase 5–8（已完成 PASS，基线 `131efd5`）**：按四层宪法完成全仓 `src/` + `example/` + `docker/` + `docs/design/` 逐闭包重塑（Phase 5 验证与示例清场 → Phase 6 C++/探针瘦身 → Phase 7A/7B Python 底座/控制面/18 原语直出 → Phase 8 Host 批量 `--collect-gaps` 补采与文档收口）；
- **Phase 9（已完成 PASS 收敛，基线 `b6527a2`）**：完成 3 轮串行独立全仓库四层提纯与统一根 `tests/` 改造（Impl 改用 `gemini-4-carbon-high`，三轮全部首轮 `PASS`）；
- **Phase 10–14（动态递进实证与窗口收官）**：拆分为“先诊断轨可修（Phase 10 冷启动闭环 → Phase 11 复杂调度与长流压力 → 冻结 SHA）→ 后冻结盲测与收官（Phase 12 同配置外推 → Phase 13 跨模型/跨拓扑与三档共享降本 → Phase 14 对照 `4bd4bca` 基线总账）”五阶段；运行模式（`AUTONOMOUS` 无人值守 / `AGILE` 用户主导敏捷）、实时模型编制与提交策略统一由 [status.md](status.md) 动态维护，双向切换遵循 [swarm-workflow.md](swarm-workflow.md)。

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
| **Phase 14** | [对照 `4bd4bca` 基线总账与窗口收官](phases/phase-14-baseline-ledger-and-closure.md) | `phase14/` | *冻结轨（纯汇总与关窗）* | 对比 `4bd4bca` 全维度能力/机制/效率/工程瘦身总账与边界清单，完成本窗口关窗 |

---

## 三、明确取舍与科学纪律

1. **明确搁置“模板泛化性”**：跨未见控制流分支的模板抽象属长期研究课题，本窗口不手写逆向调度特例。
2. **彻底零历史兼容**：不做对外版本升级，不为迁就旧格式、旧匿名样本、旧固定图轨道或人工畸形负例保留双轨胶水与冗余防御。
3. **拒绝局部补丁与盲测污染**：严禁手调倍率、残差补偿表或看留出残差回调模型；端到端盲测先离线封存无卡纯预测、再对照独立无插桩真机参考。
4. **独立按现状规划**：每个 Phase 启动前由规划 Agent 独立审视最新源码制定 `plan.md`，确保每步决策基于实时代码事实而非过时假设。
