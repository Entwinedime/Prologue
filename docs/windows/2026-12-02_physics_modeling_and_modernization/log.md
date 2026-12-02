# 物理性能层重构、Host 粗化、全仓现代化与大范围实证 — 实施日志

## 2026-12-02 — 开窗：基线复核、工程治理底座落地、旧窗口归档与直球五阶段定稿

**范围：** 从封存分支 `refactor/clean-architecture`（`38a8606`）回滚至干净基线 `4bd4bca`，完成能力边界摸底、工程治理底座建设、历史窗口归档，并基于真实物理探索与解耦架构思维敲定新窗口五阶段规划。

**改动：**
- **工程底座与语言基线**：建立 39 行高层工程宪法 [AGENTS.md](../../../AGENTS.md)；将 5 个核心 skill（`modern-cpp`、`python-dev`、`codebase-design`、`systematic-debugging`、`ponytail`）内化重构至 [`.agents/skills/`](../../../.agents/skills)；统一全仓 Python 基线至 `3.11`（更新 [pyproject.toml](../../../pyproject.toml)、[docker/images/sglang/pyproject.toml](../../../docker/images/sglang/pyproject.toml) 并修复 2 处 `datetime.UTC`）。
- **窗口归档与新窗建档**：关闭此前未显式关窗的 `2026-11-27_multi_config_prediction_validation` 与 `2026-11-29_performance_and_cost_optimization`，将全部 9 个历史窗口迁入 `docs/windows/archive/`；按“先真机物理摸底 → 一步建成解耦性能层 → 合并 Host 粗化与探针改造 → 全仓全面现代化瘦身与批量补采 → 大范围实证”的直球路线重构新窗口纲领与 5 份独立 Phase 详细文档。

**验证：**
- `prologue-modeling:ubuntu24.04` Release 编译 `4bd4bca`：`52/52` 步 0 错误 0 警告；`ruff check --no-cache src example`（`py311`）通过。
- 基线摸底确认：`4bd4bca` 在域内短流热跑稳定，但因宿主异步发射碎片、性能层绑死模板与高维边界盒，降并发/长序列/Azure 32-req 全部止步于 `cost_gap`（模板本身均命中）。

**结论与限制：** 底座与五阶段详细指导文档就绪，尚未切新分支提交。下一步切新开发分支提交底座，正式启动 Phase 1 的 Ascend 910B 物理规律摸底。
