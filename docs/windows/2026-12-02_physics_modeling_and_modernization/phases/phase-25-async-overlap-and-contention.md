# Phase 25：异步多流计算-通信重叠与资源争用建模

**轨道**：大阶段 IV 高阶调度特性轨（Pre-Freeze 准入门禁 → 冻结盲测；收官移交建议蓄水池至 Phase 27）  
**执行模式与模型编制**：动态服从 [status.md](../status.md)（规程见 [swarm-workflow.md](../swarm-workflow.md)）

---

## 一、定位与核心目标

升级 Prologue 对线上极致吞吐关键优化——**双微批/异步多流计算-通信重叠（Dual-Batch Overlap / 异步 DeepEP AllToAll / TP-Comm Overlap）**——的真实物理表达能力：

1. **结构层**：
   - 将异步 collective 从 Phase 13 阶段的“就地同步化权宜边界”升级为与 P2P `TransferWork` 对齐的**一等异步提交流 + 事件等待边界**，让 C++23 时间线引擎准确模拟计算流与通信流的真实并行与等待依赖；
   - 若届时上游 SGLang/CANN 已修复 Ascend PP2 HCCL P2P 死锁，顺手完成 PP2 流水线并行复验。
2. **性能层**：
   - 引入**多流并发计算-通信资源争用折扣模型**：当计算流与通信流在芯片上同时执行时，刻画共享 HBM 带宽与 AI Core 争抢造成的实际降速，避免简单取 `max(compute, comm)` 导致系统性偏乐观。

---

## 二、验收门禁与施行前探索

- 在单机 910B3 开启双微批/异步通信重叠的稠密与 MoE 配置上，通过先封后解 `< 6%` 盲测，并定量验证争用折扣相对朴素 `max` 模型的精度改善；
- 须在 **Phase 24 PASS** 后核查当前 SGLang/CANN 异步重叠路径与引擎多流语义，独立起草 `phase25/plan.md`。
