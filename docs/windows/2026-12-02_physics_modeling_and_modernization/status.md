# 物理性能层重构、Host 粗化、全仓现代化与大范围实证 — 实时状态

**更新日期**　2026-12-02

**进度**　窗口已建立，五阶段详细指导文档已完成重构；准备基于 `4bd4bca` 切新开发分支提交治理底座，随后直接启动 **Phase 1**（Ascend 910B 物理规律摸底与真实标尺建立）。

**当前交接**　窗口纲领与 5 份独立 Phase 文档已按直球路线定稿；待用户确认后切新分支提交底座并开展 [Phase 1](phases/phase-1-ascend-physics-probing.md)。

| Phase | 主题 | 指导文档 | 当前状态 |
| :--- | :--- | :--- | :--- |
| **Phase 1** | Ascend 910B 物理规律摸底与真实标尺建立 | [phase-1](phases/phase-1-ascend-physics-probing.md) | 待做 |
| **Phase 2** | 解耦式物理性能层与原语语义直出 | [phase-2](phases/phase-2-decoupled-physics-performance-layer.md) | 待做 |
| **Phase 3** | Host 异步突发粗化、底层排雷与轻量探针模式 | [phase-3](phases/phase-3-host-coarsening-and-probe-overhaul.md) | 待做 |
| **Phase 4** | 全仓全面瘦身、去防御性清理、现代化与批量补采 | [phase-4](phases/phase-4-comprehensive-modernization-and-batch-acquisition.md) | 待做 |
| **Phase 5** | 大范围实验验证与跨配置实证 | [phase-5](phases/phase-5-large-scale-validation.md) | 待做 |

**当前基线摘要**
- 代码基线 `4bd4bca`（`performance-and-cost-optimization`）构建与静态检查干净；高层工程宪法 `AGENTS.md`、5 个本地内化 skill、Python 3.11 基线升级及历史 9 个窗口归档已就位。
- 本机具备 Ascend 910B 真机与历史多拓扑归档（`data/deprecated/`），支撑 Phase 1 直接开展物理规律实测与长流标尺建立。
