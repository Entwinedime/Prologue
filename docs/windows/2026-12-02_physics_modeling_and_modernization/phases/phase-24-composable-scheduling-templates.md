# Phase 24：可组合调度开关骨架（消除组合爆炸）

**轨道**：大阶段 IV 高阶调度特性轨（Pre-Freeze 准入门禁 → 冻结盲测；收官移交建议蓄水池至 Phase 27）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与核心目标

解决 Phase 12 诚实拒止探针所揭示的真实生产痛点——线上往往同时开启 `prefix_cache + chunked_prefill + mixed_batches`，而旧版 `worker_binding` 将开关组合视为离散整块结构域，导致开关组合爆炸式重录：

1. **结构层**：
   - 将单步执行与控制流模板从“整块离散结构域绑定”重构为**按调度特性正交拆解的可组合子模板**（Prefill / Decode / Chunk / Prefix 匹配与驱逐 / Mixed Batch 交错），支持按运行时开关按需拼接，避免每增一个开关组合即触发整套重采；
   - 严守诚实边界：对真正未观测的子控制流分支仍快速失败并交由 `predict explore` 仅局部补采缺失子块。
2. **性能层**：验证组合开关全开下的 Host 粗化稳定性、共享原语复用与端到端零 fudging 精度。

---

## 二、验收门禁与施行前探索

- Phase 12 原拒止组合（`mixed_batches=true`、`prefix_cache + chunked_prefill` 及三者全开）在 910B3 上以极低增量采集自动收敛并通过先封后解 `< 6%` 盲测；
- 须在 **Phase 23 PASS** 后审视模板编译与绑定层源码，独立起草 `phase24/plan.md`。
