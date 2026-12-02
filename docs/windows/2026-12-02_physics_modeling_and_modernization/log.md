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

## 2026-12-02 — 确立 Swarm 多 Agent 协作规程与全仓 100% 七阶段代码闭包划分

**范围：** 升级 `docs/windows/2026-12-02_physics_modeling_and_modernization/` 为 7 阶段全仓代码闭包矩阵，并构建 Swarm 协作规程与执行子目录。

**改动：**
- 新增 [swarm-workflow.md](swarm-workflow.md)，锁定 `gemini-4-neon-xhigh`（长期权威 `coordinator` + 规划起草 + 防乱完善把关）与 `gpt-6.2-sol xhigh`（计划完善 + 实现 + 独立审查 + 审查文档复核）的七步闭环与短命零残留纪律；
- 将中间重构切分为 **Phase 2–6 五个互不重叠的逻辑代码闭包**（合集覆盖全仓 `src/` + `example/` 共 **341/341 文件、0 遗漏**），每个闭包同时承载业务能力演进与全闭包现代化、瘦身及彻底去防御清理，并配齐 `phase1/` ~ `phase7/`（`plan.md` + `reviews/`）。

**验证：** 通过脚本核验 5 个代码闭包对全仓 341 份源码 100% 无重叠全覆盖；校验窗口内全部相对链接有效。

**结论与限制：** 多 Agent 工作流与全仓闭包计划就绪，待提交后由 `/swarm` 启动 Phase 1。
