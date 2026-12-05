# Phase 16：全拓扑统一自动补采链与 `--local-shards` 一等化

**轨道**：大阶段 II 体验统一轨（源码重构 + 910B3 真机实证；收官时须在 `phase16/report.md` 末尾移交建议蓄水池至 Phase 19）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与核心目标

彻底消除 Phase 13 暴露的“稠密单阶段走 `predict explore`、PD/MoE 被迫退回手工 7 步底层生产链”的路线分裂，让全拓扑共享同一条自动按需建库入口：

1. **结构层 / 采集编排层**：
   - 打破 `WorkerDomain.dense_worker()` 作用域硬门栓，在可插拔 `EvidenceRule` 协议下补齐高阶拓扑自动规则：
     - **PD-1P1D**：成对编排 P+D 双实例切面并自动托管临时 `memfabric` config store 生命周期；
     - **MoE-EP**：自动构造均衡与偏斜 `peer_rows` 矩阵探针切面及专家局部批次补采；
   - 根治 Phase 13 暴露的 **`TP4` 在 `predict explore` 中途退出失败** 边界；
   - 将 **`--local-shards` 单卡结构捕获** 升级为 `predict explore` 内的标准可选开关（自动隔离并合入单卡结构模板与物理成本库，不再手工拼接独立 store）。
2. **性能层**：统一稠密与高阶拓扑的增量发布路径，共享同一套多轴极值前沿裁剪与 Tier 1/2 复用逻辑。

---

## 二、验收门禁与施行前探索

- `Qwen3-8B`（`TP1 / TP2 / TP4 / PD-1P1D`）、`Mistral-7B TP2` 与 `MoE-EP2` 全部通过**同一条 `predict explore` 命令**自动从温库收敛（零手工外围补采脚本），端到端验证保持 `< 6%`；
- `TP4 --local-shards` 通过同一开关跑通结构捕获与端到端预测闭环；
- 须在 **Phase 15 PASS** 后基于重构后最新 `acquisition/` 源码独立起草 `phase16/plan.md`。
