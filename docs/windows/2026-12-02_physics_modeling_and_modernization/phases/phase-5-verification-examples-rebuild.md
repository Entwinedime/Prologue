# Phase 5：验证层与公开示例彻底清场重建

**代码闭包**：`src/python/prologue/verification/` + `example/` + `src/python/prologue/host/cli/commands/verify.py`

---

## 一、定位与问题背景

按四层宪法（[swarm-workflow.md](../swarm-workflow.md) §4）重新审视全仓后，本阶段作为全 `src/` 深度重建的第一步，优先清场全仓历史包袱最重的验证层与示例目录：

1. **验证体系严重失焦与膨胀**：当前 `verification/` 体量高达 56 个文件 / 1.35 万行，其中夹杂早已废弃的固定图重插桩轨道（`verification/fixed/`）、大量复写 C++ 引擎逻辑自审的兄弟猜忌代码（如 `source.py`、`consumed_inputs.py`、`execution_times.py`、`stream_queues.py`）、引入重型 `scipy`/`sympy` LP 求解的时钟验证以及层层重复的字段/类型防御；
2. **示例目录堆满一次性历史实验脚手架**：`example/coarse_graph/` 中绝大多数脚本写死了已归档的历史路径与废弃 `fixed` 轨道；
3. **释放底层无双轨清理条件**：先在最上层彻底摘除 `fixed`、自审自验与废弃示例，后续 Phase 6（C++ 引擎与探针）与 Phase 7A（平台底层）便不再背负任何过渡兼容包袱，可一步到位收割底层死代码。

---

## 二、核心方向（四层准则）

1. **第一层（主线收敛）**：正式验证聚焦且仅聚焦两条清晰主线——**精简版结构保真验证（`verify structure`）**（动作身份、展开内容、配对边界因果偏序与请求结果）与**独立无插桩自主盲测（`verify autonomous`）**（隔离检查、可选离线 `PredictionSeal` 核验、端到端 TTFT/TPOT/P95/吞吐打分）。
2. **第二层（高门槛删减，零历史兼容）**：
   - 整包删除 `verification/fixed/` 及所有废弃 `verify` 子命令（仅留 `verify structure` 与 `verify autonomous`）；
   - 删除纯兄弟猜忌自审、冗余影子状态/资源模拟、隐藏 `scipy`/`sympy` 依赖的复杂 LP 求解（改用轻量 `DeviceCalibration` 线性插值）及过时 `example/` 历史脚本；
   - 评估并清理一切不再被上述双主线真实需要的接口与模式。
3. **第三层（底线精简与去防御）**：彻底清光对自家引擎/探针/采集产物做逐字段类型校验与自查的防御噪音，仅在 CLI / 用户外部文件边保留极少必要检查。
4. **第四层（现代 Python 3.11 美感与空行可读性）**：重塑为少量深而平的 Python 3.11 强类型模块（`dataclass(frozen=True, slots=True)`、`StrEnum`、清晰函数签名），保持充分、恰当的逻辑段落空行，确保 `ruff`（`py311`）零告警。

---

## 三、阶段边界与施行前探索

- **不越界**：本阶段只清理 `verification/`、`example/` 与 `host/cli/commands/verify.py`（以及必要的极小调用衔接，如 `host/cli/cli.py` 路由）；不提前改动 C++ 引擎、探针、`platforms/ascend/reference/` 或 `sglang/`，这些无主底层代码由 Phase 6 与 Phase 7A 依次收割。
- **独立规划探索锚点**：起草 `phase5/plan.md` 前，独立盘点当前 `verification/` 全部 56 文件与 `example/` 全部 9 文件的真实引用关系，核实 `verify structure` 与 `verify autonomous` 的最小依赖集，以及 `host/` 中与 `verify` CLI 的接缝。
