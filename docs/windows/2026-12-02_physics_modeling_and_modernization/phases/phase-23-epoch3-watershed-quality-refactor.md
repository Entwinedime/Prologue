# Phase 23：【大阶段 III 分水岭】双准则全仓审查与架构提纯重构（≥ 3 轮串行）

**轨道**：大阶段 III → IV 分水岭全仓审查重构轨（全仓库 `src/` + `tests/` + `docker/` + `docs/design/`；**至少执行 3 轮串行独立迭代 `iter-1 → iter-2 → iter-3+`**，直至双独立审查确认收敛）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与重构目标

大阶段 III 连续接入了 ACLGraph、W8A8/W4A16 量化、MLA 与 8 卡大模型四项重量级生产特性；在迈入大阶段 IV 之前，必须做一轮彻底的架构减法与代码提纯：

1. **吸收 Phase 20–22 建议蓄水池（Inbox）+ 独立全仓双准则审视**：
   - 严查观测层、原语目录、C++23 引擎特征提取与 `local-shards` 是否出现按架构/量化/图模式硬编码的 `if/else` 膨胀、特例耦合或单源漂移；
   - 按 [AGENTS.md](../../../AGENTS.md) §1 与 [swarm-workflow.md](../swarm-workflow.md) §4 将公共抽象做深做平，清除全部冗余防御与临时补丁。
2. **三轮串行收敛 + 全套门禁**：`iter-1` 吸收建议池 + 架构提纯 → `iter-2` 全仓二次独立审视 → `iter-3+` 精修收口并验证全量 CPU/三镜像门禁与核心回归。

---

## 二、施行前探索

须在 **Phase 22 PASS** 后，汇总 Phase 20–22 建议蓄水池并独立通读最新全仓起草 `phase23/iter-1/plan.md`。
