# Phase 20：Ascend ACLGraph（图捕获模式）全栈建模与盲测

**轨道**：大阶段 III 生产核心范式轨（先 Pre-Freeze 体验/效率准入门禁 → 冻结 SHA → 盲测实证；长冻结期启用三权分立 `Watchdog → 双顾问 2:0 → Coordinator` 巡检；收官移交建议蓄水池至 Phase 23）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与核心目标

攻克 Ascend 910B3 真实生产头号必选项——**ACLGraph / NPU 静态图捕获与重放模式**（脱离 Eager 模式 90% Python Host 主导区，在 Device 主导区真刀真枪检验物理原语精度）：

1. **结构层**：
   - 将静态图重放（`graph_replay`）建模为一等执行边界：Host 侧收敛为极短发射点，Device 侧保留图内粗化子图或复合原语序列；
   - 显式建模 **batch size 分桶（Bucket）选图与超限回退 Eager 分支**，避免为每个具体 batch size 重复录制独立模板。
2. **性能层**：
   - 新增 ACLGraph 固定 Replay 发射开销原语；
   - 验证低 Host 占比条件下 Tier 1/2/3 Device 原语与端到端延迟精度（`< 6%`），不借助任何 fudging。

---

## 二、验收门禁与施行前探索

- `Qwen3-8B TP2/TP4` 与 `Mistral-7B TP2` 开启 ACLGraph 在分桶切换、长 Decode、并发缩放及混合 Prefill(Eager)+Decode(Graph) 盲测负载上通过先封后解 `< 6%` 验证；
- 须在 **Phase 19 PASS** 后实地核验镜像内 SGLang+CANN ACLGraph 运行路径并独立起草 `phase20/plan.md`。
