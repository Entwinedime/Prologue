# Phase 22：DeepSeek MLA 与单机 8 卡满载大模型

**轨道**：大阶段 III 生产核心范式轨（Pre-Freeze 准入门禁 → 冻结盲测；长冻结期启用三权分立 `Watchdog → 双顾问 2:0 → Coordinator` 巡检；收官移交建议蓄水池至 Phase 23）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与核心目标

将单机验证尺度推满至 **8× Ascend 910B3 全卡满载大模型**，同时打通 DeepSeek 标志性的 **MLA（Multi-Head Latent Attention）** 架构与 8 卡单卡结构捕获：

1. **结构层**：
   - 解除 `observation/model.py` 与 `layouts.py` 对 MLA 的拒止，接入吸收注意力（Absorbed MLA）与压缩 KV Cache 读写路径；
   - 将 `--local-shards` 单卡结构捕获（含 `ShardWeights` 权重泊车闭环，解决 Phase 13 32B 泊车边界）推广至 **8 卡 TP8 与 MoE-EP4/EP8**，验证用 1 张卡捕获 8 卡大模型骨架的可行性与降本收益。
2. **性能层**：
   - Tier 1 新增 `mla_attention` 物理原语（刻画低秩投影与压缩 KV 访存特征），单源 `src/shared/` 同步 C++/Python 契约；
   - Tier 2 补齐 8 卡跨 4 NUMA 域全互联 HCCS 集合通信与 `ep_alltoall` 扩展。

---

## 二、验收门禁与施行前探索

- 在单机 8× Ascend 910B3 上完成 8 卡大模型（如 `Qwen3-32B TP8`、`Qwen3-30B-A3B EP8` 及本机 `DeepSeek-R1-w8a8-q4km` 等 MLA/量化大模型）先封后解 `< 6%` 盲测与 `--local-shards` 1 卡 vs 8 卡保真/省卡实证；
- 须在 **Phase 21 PASS** 后实地核验本机 8 卡 HBM 预算与 MLA 镜像支持，独立起草 `phase22/plan.md`。
