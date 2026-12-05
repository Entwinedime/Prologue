# Phase 21：量化原语与量化模型支持（W8A8 / W4A16）

**轨道**：大阶段 III 生产核心范式轨（Pre-Freeze 准入门禁 → 冻结盲测；收官移交建议蓄水池至 Phase 23）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与核心目标

将 Prologue 从 BF16 浮点扩展至 Ascend 910B3 线上主流降本形态——**W8A8 / W4A16 量化推理**：

1. **结构层**：
   - 解除 `observation/model.py` 与 `layouts.py` 对量化线性层的拒止，精准观测并区分 W8A8 动态/静态量化、W4A16 仅权重量化及其配套量化/反量化算子边界；
   - 通过 Phase 16 统一的 `predict explore` 自动建库链完成量化模型接入。
2. **性能层**：
   - Tier 1 `hardware_global` 新增 `quant_gemm`（按量化格式/激活量化模式分区，显式刻画量化与反量化开销），并在单源 `src/shared/` 契约中同步 C++23 特征提取与微探针。

---

## 二、验收门禁与施行前探索

- 量化稠密（及量化 MoE，视本地可用配置）模型在 910B3 上完成 Eager/ACLGraph 先封后解 `< 6%` 盲测，同时验证 BF16 与量化配置间可复用原语（Norm / Attention / HCCL）的 Tier 1/2 共享收益；
- 须在 **Phase 20 PASS** 后盘点本机可用量化权重/配置与 CANN 量化算子路径，独立起草 `phase21/plan.md`。
