# Phase 11 独立审查仲裁定稿 — Round 2 (`p11-rev-merge-r2`)

> **审查基线**：`physics-modeling-and-modernization` 分支未提交改动（相对 `HEAD = 0d9432c`：5 个 `src/` 文件、3 个 `tests/python/` 文件、`phase11/{plan,report}.md`、`status.md`、`log.md` 及 `data/phase11/` 实证与封版产物）  
> **裁决标尺**：[AGENTS.md](file:///home/prologue/AGENTS.md) §1（逻辑设计 + 现代工艺双支柱）、[swarm-workflow.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/swarm-workflow.md) §4（四层质量宪法）、冻结合同 [phase11/plan.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/plan.md)（`v1`）与 Round 1 定稿 [review-r1.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/reviews/review-r1.md)（`MF-1`..`MF-4` 及 Suggestions `#1–#3`）  
> **仲裁说明**：由 `p11-rev-merge-r2` 对独立双审草稿（`review-r2.a.md`、`review-r2.b.md`）逐项对照实时源码、三镜像 Python 单测、原始 JSON 账本与报告定稿独立抽核仲裁，定稿后随即删除临时草稿。

---

## 1. 总体结论

**`PASS`** — **`0 Must Fix`**。

Round 1 仲裁定稿的全部 **4 项 `Must Fix`（`MF-1`..`MF-4`）** 与全部 **3 项非阻塞建议（`#1–#3`）** 均已在最小单归属宿主侧边界内精准闭环，且未引入任何新的四层逻辑、中底层运行时或代码工艺缺陷。全量 CPU 隔离门禁（Engine+Probes Release/ASan+UBSan `6/6`、Ascend Probes Release/ASan+UBSan `3/3`、`clang-format` `0` 违规、`ruff check` `0` 错、`src/` `0` 测试文件、三镜像 Py3.12+`PROLOGUE_BINARY` / Py3.11 单测 `66/66 OK` 且全部 6/6 项 Phase 11 回归单测零跳过、双容器 `.py`/`.so` 100% SHA-256 一致）与原始实证账本均已核验通过。Phase 11 代码、二进制、三镜像与封版性能库 `f11668fe0988446ea84d080a20c1e4dc` 已满足冻结封版准入，可按 `MANUAL_ONLY` 策略交由用户/Coordinator 决定后续显式提交并转入 Phase 12 零代码回调盲测。

---

## 2. 四层质量审计摘要与 R1 阻塞闭环核验

### 2.1 R1 阻塞项与建议闭环核验表

| R1 编号 | 核验状态 | 实时源码 / 产物落地与单归属核验 |
| :--- | :---: | :--- |
| **`MF-1`**（无状态 `model` `priming` 未拆分跨多步 prefill cohort） | **CLOSED** | [local_recipes.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py#L392-L442)：`LocalSchedulerBatch.priming()` 显式接收 `max_prefill_tokens` 与 `page_size`，按 `-(-prompts[member_id] // page_size) * page_size` 逐请求扣减、在 `remaining <= 0` 时切分单步 prefill 子批（前缀子批 `decode_steps = 0`，末尾子批 `decode_steps = current[0] - following[0]`），与容器内 SGLang `PrefillAdder.add_one_req_ignore_eos` 及 `SchedulerBatch.prepare_cohort()` 1:1 严格对齐；[test_acquisition_workflow.py](file:///home/prologue/tests/python/test_acquisition_workflow.py#L662-L735) 新增 3 组代表用例覆盖 Wave 1、`500→512` 对齐边界与多波混发。 |
| **`MF-2`**（`advance()` 极值不晋升 + `wave()` 漏记 `"incomplete"` 失败） | **CLOSED** | [replenishment.py](file:///home/prologue/src/python/prologue/host/acquisition/replenishment.py#L293-L294) 改为按单查询 `detail["status"] not in {"allowance_exhausted", "qualified"}` 写入 `self.failed[query_id]`（不污染达标兄弟）；[replenishment.py](file:///home/prologue/src/python/prologue/host/acquisition/replenishment.py#L365-L386) 改为 `while residuals:` 循环调用 `select_residual_frontier(residuals, answers)`，发版（`current.identity != before`）、并发更新或前沿耗尽即跳出，遇 `allowance_exhausted` 安全回填 `deferred` 消除 line `394` `KeyError`；[test_host_orchestration.py](file:///home/prologue/tests/python/test_host_orchestration.py#L710-L876) 补齐晋升、预算耗尽与 `"incomplete"` 跨轮排重端到端单测。 |
| **`MF-3`**（2 项纯 Python 单测落入 `@skipUnless(PROLOGUE_BINARY)` 类且门禁漏传变量） | **CLOSED** | `test_load_profiler_config_resets_sdk_singleton_between_cuts` 迁至 `PrimitiveObservationTests`（[test_sglang_primitives.py](file:///home/prologue/tests/python/test_sglang_primitives.py#L962-L1003)）；`test_select_residual_frontier_picks_multi_axis_extrema_and_unseen_work` 迁至 `GapPlanningTests`（[test_host_orchestration.py](file:///home/prologue/tests/python/test_host_orchestration.py#L142-L173)）；[run_cpu_gates.sh](file:///home/prologue/data/phase11/analysis/run_cpu_gates.sh#L56) 传入 `PROLOGUE_BINARY=/workspace/data/phase11/build/prologue`；6/6 项 Phase 11 回归单测在三镜像全部实跑 `ok`（0 跳过），[freeze-manifest.json](file:///home/prologue/data/phase11/freeze-manifest.json#L22-L118) 与 [report.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/report.md#L152) 同步刷新。 |
| **`MF-4`**（`report.md`、`freeze-manifest.json`、`accuracy.json` 事实偏差） | **CLOSED** | 逐项核实全部更正准确：`p11-var-queue` `10` 请求 / `p11-online-kv8192` `12` 请求（`report.md:33, 37, 81`）；Wave 1-R3 `15` 切面（`4 model + 11 host`）/`1,128` 总准备步（`1,079 host replay + 49 model priming`，`8.3×` 降幅，`report.md:101`）；`p11-chunk256` Median TPOT (`-7.40%`) 准确归因于 `ck-r3`（`-4.53%/-10.98%/-8.61%`）并完整列出 `ck-r4` 三次重复（`-3.53%/-4.87%/-7.57%`）（`report.md:40`、`freeze-manifest.json:139-141`）；`p11-long-prompt` P95 TTFT `2,865.3 ms` 与真机墙钟 `76.7 s` (`3.12×`)、`p11-chunk256` P95 TTFT `11,956.8 ms` 及分指标中位落点（`rep3` vs `rep2`）、Stage 1 `card_s < 2 × wall_s` 计费口径均与原始 JSON 一致。 |
| **Sug #1–#3**（`FrontierSlot` 别名与注释、`cut_spec()` 拉直、`ruff format` 口径） | **ADOPTED** | [requirements.py](file:///home/prologue/src/python/prologue/host/performance/requirements.py#L156-L186)、[local_recipes.py](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py#L458-L466) 与 [report.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/report.md#L150) 均干净采纳。 |

### 2.2 四层宪法穿透审查结论

1. **第一层（逻辑设计 · 核心 — 真实工作流与宏/中/底层贯通）**：
   - **`P11-C1-01`（Ascend `ProfilerConfig` Singleton 重置）**：唯一归属函数 `load_profiler_config(profile)`（[export.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/export.py#L21-L29)）统一承接 `AscendExport.write_trace()` 与 [profiling.py](file:///home/prologue/src/python/prologue/integrations/platforms/ascend/runtime/profiling.py#L233) `decode_queue_marks()`，根治同进程多切面时钟偏移串扰。
   - **`P11-C2-01`（残差极值前沿与无状态 `priming` 运行时闭环）**：
     - `select_residual_frontier()` 按 `(model_ref, cost_identity(bounds))` 兼容 `PiecewiseAffineModel` 分段支持盒并以 `invocation` 贪心合并切面；
     - 追踪 `advance()` → `residual_wave()` → `wave()` / `groups()` 全部退出路径：非并发、非发版、非耗尽迭代必将当轮 `frontier` 全数写入 `answers`（通过 `groups()` 的 `EvidenceGap` 或 `wave()` 的结果/剪枝），活跃集严格单调递减且必然终止；发版后立即退出交由外层 `explore()` 重算；预算耗尽时向 `deferred` 回填确保 line `394` 零 `KeyError`；
     - `priming()` 切分规则确保每个子批在非混合无状态 SGLang 调度下精确占用 1 步 prefill，前缀子批 `decode_steps = 0` 合入 `running_batch`、末尾子批推进目标 decode 步数，保障 Phase 12–13 多并发 decode 切面通过 `verify_readback()`。
   - **物理诚实度与留出隔离**：7/7 复杂压力场景与 Phase 12–13 100% 物理互斥，严格先封后解（`extrapolated == 0`、`training.status == "separate"`、`specialization_loads == []`），核心误差全数 `< 6%`（最大 `|P95 TTFT| 4.49%`、`|Mean TPOT| 5.93%`、`|Tokens/s| 4.97%`），B1 粗化/残差（`config_residual` `0.18%–0.24%`）与 B3 轻量探针三向对照（落盘 `-90.9% 至 -91.6%`、卡时 `-40.8% 至 -61.6%`）完整扎实，零 fudging，受保护目录 `data/phase10/` 与 `data/physics-probing/phase1/` 零改动。
2. **第二层（逻辑设计 · 减法 — 高门槛必要性与零历史兼容）**：
   - `src/` 相对 `HEAD = 0d9432c` 仅触及 5 个文件（`+156 / -13` 净增约 143 行），全部直击 Phase 11 实机暴露的两个根因，无向后兼容壳、无手写调度特例补丁、无冗余开关；R2 修复严格限定于宿主侧 Python，无需重编 C++ 或重建容器镜像。
3. **第三层（代码实现 · 干净度 — 零冗余防御）**：
   - 无同仓兄弟猜忌校验或假想畸形输入防御；`select_residual_frontier()` 与 `priming()` 各自严守单一不变量归属；新增 6 项回归测试全部覆盖真实运行时契约。
4. **第四层（代码实现 · 现代工艺 — 工艺美感与测试治理）**：
   - 纯核心与编排外壳边界清晰，严格兼容 Python 3.11（`TypeAlias`、内建泛型、`X | Y`），空行呼吸感自然，`cut_spec()` 控制流平直；全部测试收拢于根 `tests/python/` 对应领域类，`src/` 下 `0` 测试文件，`clang-format` 0 违规、`ruff check` 0 错，改动范围 `0` 格式差异。

---

## 3. Must Fix

无（`0` 项阻塞）。

---

## 4. Suggestions（非阻塞）

1. **[phase11/report.md](file:///home/prologue/docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/report.md#L41) 脚注小数微调**：括号内描述 `p11-chunk256` `rep3` 采集窗口写为 `15.96 s`，对照 [probe_efficiency.json](file:///home/prologue/data/phase11/analysis/probe_efficiency.json#L355) 实测为 `15.868 s`（`15.87 s`）。属非表格说明文字 0.09 s 笔误，不影响任何结论，后续可顺手改为 `15.87 s`。
2. **[test_host_orchestration.py](file:///home/prologue/tests/python/test_host_orchestration.py#L744) 移除一行未读临时文件写入**：`test_advance_promotes_fallback_residual_extrema_and_handles_exhaustion` 在 line `744` 写入 `root / "gaps.json"`，但两个子场景分别读取 `task.root / "gaps.json"`（line `751`）与 `task_ex.root / "gaps.json"`（line `782`），line `744` 可随手删去。
3. **[test_acquisition_workflow.py](file:///home/prologue/tests/python/test_acquisition_workflow.py#L604) 移除局部重复导入**：`LocalSchedulerBatch` 已在文件顶部导入（[lines 27-31](file:///home/prologue/tests/python/test_acquisition_workflow.py#L27-L31)），line `604` 方法内重复导入可随手删去。

---

## 5. 验证复核与双审仲裁摘要

### 5.1 仲裁独立核验与双审交叉印证

- **双审全量 CPU 隔离门禁交叉印证**：`p11-rev-a-r2` 与 `p11-rev-b-r2` 均在 `--runtime runc --network none` 只读挂载下独立实跑并一致通过全量门禁：C++23 Engine+Probes Release & ASan+UBSan CTest `6/6`、Ascend Probes Release & ASan+UBSan CTest `3/3`、`clang-format --dry-run --Werror` `0` 违规、`ruff check src/ tests/` `0` 错、改动范围 `ruff format` `0` 差异、`src/` `0` 测试文件、双容器 `.py`/`.so` SHA-256 `extra=0, mismatched=0`、Release 二进制 `dcd548e6...` 与封版库 `f11668fe0988446ea84d080a20c1e4dc` 一致、受保护资产零改动。
- **仲裁现场复测（只读）**：
  - 逐行复核全部 5 个 `src/` 文件 diff、`tests/python/` 新增与迁移用例、`run_cpu_gates.sh`、`phase11/report.md`、`freeze-manifest.json`、`accuracy.json` 与 `probe_efficiency.json`，100% 证实 `MF-1`..`MF-4` 全部闭合、Suggestions `#1–#3` 全部采纳。
  - 在 `--runtime runc --network none` 只读挂载下独立实跑三镜像 Python 单测与 `ruff check src/ tests/`：`prologue-modeling:ubuntu24.04`（带 `PROLOGUE_BINARY=/workspace/data/phase11/build/prologue`）`66/66 OK (skipped=8)`、`prologue-sglang:ubuntu22.04` `66/66 OK (skipped=6)`、`prologue-control:ubuntu22.04` `66/66 OK (skipped=6)`，全部 **6/6 项 Phase 11 回归单测在三镜像均实跑 `ok`**，`ruff check` `All checks passed!`。

### 5.2 双审仲裁对照表

| 议题 | 审查 A (`p11-rev-a-r2`) | 审查 B (`p11-rev-b-r2`) | 仲裁裁决与核实依据 |
| :--- | :--- | :--- | :--- |
| 总体结论与 R1 `MF-1`..`MF-4` / Sug `#1–#3` | `PASS`（`0 Must Fix`），全部 CLOSED/ADOPTED | `PASS`（`0 Must Fix`），全部 CLOSED/ADOPTED | **一致采纳 `PASS`（`0 Must Fix`）**：经仲裁逐行复核源码、报告与三镜像单测完全成立（同步修正 B 表中 `test_acquisition_workflow.py` 行号误记为实时行 `662-735`） |
| `phase11/report.md:41` `rep3` 窗口 `15.96 s` vs `15.868 s` | 未提及 | Suggestion #1 | **保留为 Suggestion #1（非阻塞）**：经 `probe_efficiency.json:355` 实证为 `15.868 s`，纯脚注笔误 |
| `test_host_orchestration.py:744` 未使用 `root / "gaps.json"` 写入 | Suggestion #2（line `744`） | Suggestion #2（误记 line `741`） | **合并保留为 Suggestion #2（非阻塞）**：核实确为 line `744` |
| `test_acquisition_workflow.py:604` 局部重复导入 `LocalSchedulerBatch` | Suggestion #1 | 未提及 | **保留为 Suggestion #3（非阻塞）**：核实顶部 lines `27-31` 已导入 |
