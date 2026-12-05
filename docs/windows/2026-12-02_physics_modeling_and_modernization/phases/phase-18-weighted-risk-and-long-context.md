# Phase 18：耗时加权风险校准、长上下文非线性与纯经验曲线物理化

**轨道**：大阶段 II 性能层建模补强轨（聚焦性能建模精度与风险诚实度；收官移交建议蓄水池至 Phase 19）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与核心目标

定向解决 Phase 12 盲测诚实暴露的三项性能层建模遗留，在绝不牺牲 `Q4 False-Safety = 0` 的前提下同时提升外推精度与风险信噪比：

1. **风险度量升级（消除“占比 <0.5% 小步骤虚惊一场”）**：
   - 将 `ExtrapolationLedger` 从单纯无权 `max_extrapolation_ratio` 升级为**按预测耗时占比加权的外推暴露度（Time-Weighted Extrapolation Exposure）**，并保留关键高耗时设备原语的单点硬红线。
2. **纯经验 `BoundedCurve` 物理化**：
   - 将当前一超支持域即硬拒止的关键 Host/缓存曲线（如 `RadixCache` 前缀匹配/插入、大 batch 调度操作）提炼为简洁可外推的物理复杂度模型（如 $O(L)$ / $O(B \log B)$），消除无谓 `cost_gap`。
3. **长上下文 Attention（`6k–32k`）外推补强**：
   - 针对 Phase 12 在 `6k / 8k / 12k` 暴露的 `-6.2% ~ -7.9%` 二次注意力轻度低估，改进 `paged_attention` 的算力/带宽双体制与分块特征分解，并在自动探索中引入平方维度的对数间距少量长锚点策略（严禁任何 fudging 乘子）。

---

## 二、验收门禁与施行前探索

- 复测 Phase 12 留出集及新增 `16k / 32k` 长上下文场景：`6k–32k` 端到端误差压回 `< 6%`；耗时加权风险指标对真实误差的排序相关性显著高于 Phase 12 基线（`ρ = +0.268`）且保持 **`Q4 False-Safety = 0`**；
- 须在 **Phase 17 PASS** 后独立起草 `phase18/plan.md`。
