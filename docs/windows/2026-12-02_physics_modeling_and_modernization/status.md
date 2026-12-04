# 物理性能层重构、Host 粗化、全仓闭包现代化与大范围实证 — 实时状态

**更新日期**　2026-12-04

**进度**　**Phase 1–9 均已通过独立审查并裁决 PASS**（[phase9/summary.md](phase9/summary.md)），并已基于最新 `HEAD` 重建干净三镜像（`prologue-sglang:ubuntu22.04`、`prologue-control:ubuntu22.04`、`prologue-modeling:ubuntu24.04`）。现已按用户确认将后续实证拆分为 **Phase 10–14 动态五阶段验证脉络（Impl 全部使用 `gemini-4-carbon-high`）**，正在启动 **Phase 10（冷启动最小全链路闭环与物理对齐诊断）**。

**当前交接**　由权威 Agent（`gemini-4-neon-xhigh`）长期维护本窗口；按 [swarm-workflow.md](swarm-workflow.md) 逐 Phase 独立规划、实施、审查并显式 `commit + push`。

| Phase | 主题 | 负责的代码闭包 | 宏观指导 | 阶段执行目录 | 状态 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Phase 1** | Ascend 910B 物理规律摸底与标尺建立 | 探索阶段（不改主仓闭包） | [phase-1](phases/phase-1-ascend-physics-probing.md) | [phase1/plan.md](phase1/plan.md) · [report.md](phase1/report.md) · [review-r2.md](phase1/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 2** | 解耦式物理性能层闭包 | `src/shared` + `core/performance` + `host/performance` | [phase-2](phases/phase-2-performance-layer-closure.md) | [phase2/plan.md](phase2/plan.md) · [review-r3.md](phase2/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 3** | 图粗化、探针与硬件平台底层闭包 | `core/graph` + `src/probes` + `platforms/ascend` + `runtimes/pytorch` | [phase-3](phases/phase-3-graph-probes-platform-closure.md) | [phase3/plan.md](phase3/plan.md) · [review-r3.md](phase3/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 4** | C++23 仿真引擎全核心收口闭包 | `src/engine/{core/{contracts,templates,serving},adapters,tools}` + CMake | [phase-4](phases/phase-4-cpp-engine-core-closure.md) | [phase4/plan.md](phase4/plan.md) · [review-r3.md](phase4/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 5** | 验证层与公开示例彻底清场重建 | `verification/` + `example/` + `host/cli/commands/verify.py` | [phase-5](phases/phase-5-verification-examples-rebuild.md) | [phase5/plan.md](phase5/plan.md) · [review-r1.md](phase5/reviews/review-r1.md) | **已完成（PASS）** |
| **Phase 6** | C++ 引擎、探针与共享层全量瘦身提纯 | `src/engine/` + `src/probes/` + `src/shared/` + 根 `CMakeLists.txt` | [phase-6](phases/phase-6-cpp-engine-probes-diet.md) | [phase6/plan.md](phase6/plan.md) · [review-r2.md](phase6/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 7A** | Python 底座、平台底层与 SGLang 控制面重建 | `common` + `workers` + `integrations/{bindings,platforms,runtimes}` + `sglang/{abi,shared,control}` + `control` Dockerfile | [phase-7a](phases/phase-7a-python-core-platform-control-rebuild.md) | [phase7a/plan.md](phase7a/plan.md) · [review-r2.md](phase7a/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 7B** | SGLang 观察层 18 原语贯通与采集配方重建 | `sglang/{observation,acquisition}` + `sglang` Dockerfile | [phase-7b](phases/phase-7b-sglang-observation-acquisition-rebuild.md) | [phase7b/plan.md](phase7b/plan.md) · [review-r3.md](phase7b/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 8** | 宿主编排、批量三档补采闭环与静态文档收口 | `host/`（全量含 `host/performance`）+ `prologue/__main__` + `docs/design/` | [phase-8](phases/phase-8-host-orchestration-docs-closure.md) | [phase8/plan.md](phase8/plan.md) · [review-r2.md](phase8/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 9** | 全仓库串行代码质量优化（≥3 轮，Phase 5–8 收尾） | 全仓库（`src/` + `tests/` + `example/` + `docker/` + `docs/design/`；Impl=`carbon-high`） | [phase-9](phases/phase-9-repo-quality-polish.md) | [iter-1](phase9/iter-1/reviews/review-r1.md) · [iter-2](phase9/iter-2/reviews/review-r1.md) · [iter-3](phase9/iter-3/reviews/review-r1.md) · [summary.md](phase9/summary.md) | **已完成（PASS · 收敛）** |
| **Phase 10** | 冷启动最小全链路闭环与物理对齐诊断 | 诊断轨（单配置空库闭环 + FA3 核验；Impl=`carbon-high`） | [phase-10](phases/phase-10-cold-start-closure-diagnosis.md) | [phase10/plan.md](phase10/plan.md) · `phase10/reviews/` | **进行中（规划）** |
| **Phase 11** | 复杂调度、长流压力与轻量探针诊断 | 诊断轨（长流/驱逐/分块/Host 粗化；收官冻结 SHA；Impl=`carbon-high`） | [phase-11](phases/phase-11-complex-scheduling-stress-diagnosis.md) | `phase11/plan.md` · `phase11/reviews/` | 待做（随 Phase 10 结果动态规划） |
| **Phase 12** | 同配置“以小搏大”外推与风险诚实度盲测 | 冻结盲测轨（并发/KV/分块/长度扫描；Impl=`carbon-high`） | [phase-12](phases/phase-12-single-config-extrapolation-blind-test.md) | `phase12/plan.md` · `phase12/reviews/` | 待做（随 Phase 11 冻结后动态规划） |
| **Phase 13** | 跨模型、跨拓扑选型排序与三档共享降本 | 短流排雷 → 冻结盲测（TP4/Mistral/PP/PD/MoE-EP；Impl=`carbon-high`） | [phase-13](phases/phase-13-multi-topology-shared-library-blind-test.md) | `phase13/plan.md` · `phase13/reviews/` | 待做（随 Phase 12 结果动态规划） |
| **Phase 14** | 对照 `4bd4bca` 基线总账与窗口收官 | 冻结轨（全维度汇总与关窗；Impl=`carbon-high`） | [phase-14](phases/phase-14-baseline-ledger-and-closure.md) | `phase14/plan.md` · `phase14/reviews/` | 待做（随 Phase 13 结果动态规划） |
