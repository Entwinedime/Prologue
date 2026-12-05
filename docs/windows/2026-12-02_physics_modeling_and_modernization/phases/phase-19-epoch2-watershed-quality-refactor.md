# Phase 19：【大阶段 II 分水岭】双准则全仓审查重构（≥ 3 轮串行）与体验回归

**轨道**：大阶段 II → III 分水岭全仓审查重构轨（全仓库 `src/` + `tests/` + `docker/` + `docs/design/`；**至少执行 3 轮串行独立迭代 `iter-1 → iter-2 → iter-3+`**，直至收敛）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与重构目标

在迈入大阶段 III（ACLGraph、量化、MLA、8 卡大模型）之前，把大阶段 II（Phase 16–18）引入的统一探索规则、常驻控制面、增量投影拟合与加权风险代码彻底审透打磨：

1. **吸收 Phase 16–18 建议蓄水池（Inbox）+ 独立全仓双准则审视**：严查常驻进程生命周期/并发锁、增量缓存一致性、多拓扑 `EvidenceRule` 是否存在重复样板或隐蔽状态耦合，按 [AGENTS.md](../../../AGENTS.md) §1 与 [swarm-workflow.md](../swarm-workflow.md) §4 彻底提纯。
2. **三轮串行收敛 + 端到端体验与效率回归**：完成 ≥ 3 轮全仓重构后，执行轻量多拓扑端到端回归，验证“统一命令入口 + 快速建库/预测 + `< 6%` 精度”作为大阶段 III 的稳固出发点。

---

## 二、施行前探索

须在 **Phase 18 PASS** 后，汇总 Phase 16–18 建议蓄水池并独立通读最新全仓起草 `phase19/iter-1/plan.md`。
