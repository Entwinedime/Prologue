# Phase 11 独立审查仲裁定稿 — Round 1 (`p11-rev-merge-r1`)

> **审查基线**：`physics-modeling-and-modernization` 分支未提交改动（相对 `HEAD = 0d9432c`：5 个 `src/` 文件、3 个 `tests/` 文件、`phase11/{plan,report}.md`、`status.md`、`log.md` 及 `data/phase11/` 实证与封版产物）  
> **裁决标尺**：`AGENTS.md §1`（逻辑设计 + 现代工艺双支柱）、`swarm-workflow.md §4`（四层质量宪法）与冻结执行合同 `phase11/plan.md`（`v1`）  
> **仲裁说明**：由 `p11-rev-merge-r1` 对独立双审草稿（`review-r1.a.md`、`review-r1.b.md`）逐条对照实时源码、SGLang / `torch_npu` 容器内源码与 `data/phase11/` 原始账本独立核验定稿，草稿随后即删。

---

## 1. 总体结论

**`REDO`** — **`4 Must Fix`**（`2` 项威胁 Phase 12–13 零代码回调封版线的宿主侧真实运行时逻辑缺陷、`1` 项导致 2/3 新增纯 Python 回归单测在全三镜像门禁与 Py3.11 静默跳过的测试治理阻塞、`1` 组经原始 JSON 逐项证伪的 `phase11/report.md` / `freeze-manifest.json` 事实错误）。

> **R2 返工边界（极低开销）**：全部 4 项 `Must Fix` 均限定于**宿主侧 Python（`local_recipes.py`、`replenishment.py`）、根 `tests/python/` 单测与报告/账本文档**；`prologue-sglang` 与 `prologue-control` 均不承载宿主补采编排，按最小宿主侧改法实施时**无需重建 C++ 二进制、无需重建 Docker 镜像、亦无需消耗任何 910B3 物理卡时**。Phase 11 核心物理实证与资产（`P11-C1-01` `ProfilerConfig` Singleton 修复、7/7 留出互斥场景严格零外推与 `< 6%` 核心封印精度、B1 Host 粗化与残差占比、B3 `--performance-timing` 11–12× 落盘与 1.7–2.6× 墙钟降本、封版库 `f11668fe0988446ea84d080a20c1e4dc`）经独立核验均成立，可直接继承复用。

---

## 2. 四层质量审计摘要

### 第一层（逻辑设计 · 核心）：目的感、真实工作流与宏/中/底层逻辑贯通

1. **物理诚实度、留出隔离与核心实验闭环 — 扎实成立（报告表述须纠偏，见 `MF-4`）**：
   - 7 个压力场景与 Phase 12–13 留出集 100% 物理互斥（线上轨迹来自 2023-11-16 `AzureLLMInferenceTrace_conv.csv` 行 `1009..1020`，独立于 2024 `conv_1week` 行 `1..256`）；全部 7 份 `sealed/r1/*/seal.json` 严格早于全部 21 次 `lat-*` 独立参考采集，且全部通过 `verify autonomous --sealed-prediction`（`compared` / `qualified` / `separate` / `specialization_loads == []`），零外推（`extrapolated == 0`），核心误差全数 `< 6%`（`|P95 TTFT| <= 4.49%`、`|Mean TPOT| <= 5.93%`、`|Tokens/s| <= 4.97%`），零 fudging。
   - B1 粗化与结构检验（3 场景 `100% actions_matched`、`counts == {}`、`config_residual` 时长占比 `0.18%–0.24%`、`clock_realization.nudged` 落于标定误差带并诚实披露）及 B3 `--performance-timing` 三向对照（落盘 `-90.9% 至 -91.6%`、卡时 `-40.8% 至 -61.6%`、畸变降至 `-1.1% 至 +5.7%`、双 rank `record.json` 完整）均经原始产物核实。
   - 但封版报告 `phase11/report.md` 与 `freeze-manifest.json` 存在多项与原始 JSON 明确不符的事实偏差（请求数、Wave 1-R3 步数降幅与 `p11-chunk256` 单请求 TPOT 归因，见 **`MF-4`**）。
2. **`P11-C1-01`（Ascend `ProfilerConfig` Singleton 重置：`export.py` & `profiling.py`）— 根因精准**：
   - 直接读取 `prologue-sglang:ubuntu22.04` 容器内 `torch_npu/profiler/analysis/prof_common_func/_singleton.py` 与 `_profiler_config.py` 确认：`ProfilerConfig` 使用进程级 `@Singleton`（`_instance = {}`）并在 `load_info()` 设 `_is_load` 短路。单点收拢至 `load_profiler_config(profile)`（`export.py:21-29`）并由 `AscendExport.write_trace()` 与 `decode_queue_marks()` 统一调用，从根源消除多切面同进程时钟偏移串扰。
3. **`P11-C2-01` 中底层运行时缺陷 — 封版前必须闭合（`MF-1`、`MF-2`）**：
   - **纯算法核心设计优良**：`select_residual_frontier()`（`requirements.py:156-209`）按 `(failure["model_ref"], cost_identity(bounds))` 分组，准确匹配 C++ `performance_io.cpp` 的单轴支持盒与 `PiecewiseAffineModel` 分段契约，并通过 `invocation` 贪心覆盖最小化多站点切面。
   - **中底层运行时断层 1（`MF-1`）**：`LocalSchedulerBatch.cut_spec()`（`local_recipes.py:433-444`）在无状态 `model` 切面上优先舍弃 `replay` 改用 `priming()`，但 `priming()` 将同 `produced` 的解码成员全部并入单个 cohort，而运行时消费者 `SchedulerBatch.prepare_cohort()`（`local_runners.py:441-446`）硬编码 `range(1 + cohort["decode_steps"])`（假定每个 cohort 仅需 1 次 prefill 步）。对照容器内 SGLang `PrefillAdder.add_one_req_ignore_eos` + `_update_prefill_budget` + `budget_state`（`schedule_policy.py:597-623, 762-846`），任何跨 `k >= 2` 步 prefill 后并入同一步 decode 的多请求 cohort（如 Phase 11 自身 `p11-var-queue` Wave 1 `[96, 160, 256, 384]` @ `mpt=512`，或 Phase 12 `long-decode-c4` / `var-concurrency-r4/r8` / `azure-*`）都会导致 decode 少跑 `k - 1` 步（或残留在 `waiting_queue`），确定性触发 `verify_readback()` 的 `EvidenceGap("unobserved_batch_geometry")`。
   - **中底层运行时断层 2（`MF-2`）**：`Replenishment.advance()`（`replenishment.py:365-378`）仅单次调用 `select_residual_frontier()`，当极值切面失败未发版时直接将所有未尝试的备选极值错标为 `"deferred_for_support_extension"` 并返回 `None` 终止探索（使单测验证的备选极值晋升契约在真实控制流中沦为死路径）；且 `wave()`（`replenishment.py:293`）对 `"incomplete"` 收据跳过记录单个未达标查询至 `self.failed`，导致下一轮迭代重复钉死在同一失败极值并白烧物理容器。

### 第二层（逻辑设计 · 减法）：高门槛必要性与零历史兼容

- 生产源码改动精炼（5 个文件净增约百行），全部服务于 Phase 11 实机暴露的两个根因问题（`P11-C1-01`、`P11-C2-01`），无向后兼容壳、无手写 SGLang 调度特例补丁、无硬编码倍率或残差补偿表。

### 第三层（代码实现 · 干净度）：零防御噪音与单归属

- 改动中无同仓兄弟猜忌校验（无多余 `isinstance` 链或重复字段盘查），`select_residual_frontier()` 中对 `unseen_work` / 空 `sample_bounds` 的直选分支对应 C++ 真实缺口语义，非多余防御。

### 第四层（代码实现 · 现代工艺）：工艺可读性与测试治理

- 代码遵循 Python 3.11 现代类型与纯核心/薄编排分层，空行呼吸感良好，`clang-format` 0 违规、`ruff check` 0 错、`src/` 下 0 测试文件。
- **测试治理硬伤（`MF-3`）**：3 项新增回归单测中有 2 项纯 Python 测试被误放入带 `@skipUnless(PROLOGUE_BINARY)` 装饰器的 C++ 引擎测试类，叠加 `run_cpu_gates.sh` 未传 `PROLOGUE_BINARY`，导致这两项新增回归单测在 `p11-impl-r1` 全部三镜像门禁执行中均被跳过，且在 Python 3.11（`prologue-sglang` / `prologue-control`）上永久不可运行。

---

## 3. Must Fix

### MF-1：无状态 `model` 切面 `priming` 未处理跨多步 prefill 的同进度解码 cohort，确定性破坏 `verify_readback`

- **定位**：
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/local_recipes.py:392-444`（`priming` / `cut_spec`）
  - 运行时消费端：`src/python/prologue/integrations/frameworks/sglang/observation/local_runners.py:441-446`（`SchedulerBatch.prepare_cohort`）
- **真实运行时影响**：
  - 在无状态非混合调度（`prefix_cache=False, prefill_chunk_tokens=0, mixed_batches=False`）下，SGLang `PrefillAdder.add_one_req_ignore_eos` 每接纳一个请求扣除 `ceil_paged_tokens(prompt_len)` 并在 `rem_input_tokens <= 0` 时截断当步 prefill 批次。凡 `k >= 2` 步连续 prefill 才全部进入运行批的请求（如 `p11-var-queue` Wave 1 `[96, 160, 256, 384]` @ `max_prefill_tokens=512`，以及 Phase 12 盲测 `long-decode-c4`、`var-concurrency-r4/r8`、`azure-*`），因非混合模式下后序 prefill 不推进前序请求 decode，所有成员在进入 decode 时具有完全相同的 `produced` 计数。
  - `priming()` 将同 `produced` 成员聚为单一 cohort `{"admit": [...], "decode_steps": produced - 1}`，而 `prepare_cohort()` 固定执行 `range(1 + cohort["decode_steps"])` 次 `self.step()`。实际 prefill 消耗 `k >= 2` 步，导致 decode 少推进 `k - 1` 步（当 `produced == 1` 时甚至残留请求在 `waiting_queue` 使 `observe_model()` 误选 prefill 批），随后 `verify_readback()`（`local_recipes.py:500-504`）必然抛出 `EvidenceGap("unobserved_batch_geometry")` 中断会话。Phase 11 Stage 1 仅因唯一 decode `model` 切面（`cut-4`）恰巧两请求 `produced` 不同（`48` vs `8`）而侥幸绕过；作为 Phase 12–13 封版代码必须根治。
- **最小单归属改法（纯宿主侧，零镜像重建）**：
  - **推荐根治**：在 `LocalSchedulerBatch.priming()`（接收 `max_prefill_tokens` 与 `page_size`）内将每个 `(produced, is_right)` 分组按 SGLang `PrefillAdder` 的实际单批容量规则（按序累计 `ceil_paged(prompt_len, page_size)`，扣至 `<= 0` 即切分）拆分为单步 prefill 子 cohort——前缀子 cohort 设 `decode_steps = 0`，末尾子 cohort 设 `decode_steps = current[0] - following[0]`。这既从唯一归属点保证了 `prepare_cohort()` 的单步 prefill 不变量（连 `replay is None` 场景一并修复），又在 Phase 12–13 多并发 decode 切面上保留快速 priming 收益。
  - *（可接受的保守替代）*：在 `cut_spec()` 中仅当 `prefix` 内所有 cohort 均满足单 prefill 批约束（`len(admit) <= 1` 或 `sum(ceil_paged(prompt_len, page_size) for rid in admit[:-1]) < max_prefill_tokens`）时采用 `priming`，否则回退 `replay`（`use_replay = True, prefix = []`）。
  - 在 `tests/python/test_acquisition_workflow.py` 补充回归单测，覆盖 `max_prefill_tokens` 下多请求同 `produced` 的无状态 decode `run_batch` 切面。

### MF-2：`Replenishment.advance()` 极值失败后不晋升备选极值并误报 `deferred_for_support_extension`，且 `incomplete` 收据遗漏单查询失败导致前沿钉死

- **定位**：
  - `src/python/prologue/host/acquisition/replenishment.py:284-295`（`wave`）
  - `src/python/prologue/host/acquisition/replenishment.py:365-383`（`advance`）
- **真实运行时影响**：
  1. `advance()`（`365-375`）仅调用一次 `select_residual_frontier(residuals, answers)`。当首轮极值切面（如同时覆盖两轴的 `both-ext`）失败且未发版（`current.identity == release.identity`）时，lines `372-374` 将未尝试的备选极值（`high-tok`、`low-mem`）一律标为 `{"status": "deferred_for_support_extension"}`，随后返回 `None` 导致 `ExplorationTask.explore()`（`exploration.py:129-131`）永久退出，备选极值晋升机制成为死代码；且因 lines `380-392` 仅在 `latest.identity == release.identity`（未发版）时才被执行，`"deferred_for_support_extension"` 反而只在“从未发生支持域扩展”时才会写入结果。
  2. 当多切面会话中部分查询达标发版、另一极值查询返回 `untriggered`（`rules.py:200` 记收据为 `"incomplete"`）时，`measure()`（`146-148`）只将达标查询写入 `evidence.json`，而 `wave()` line `293`（`if receipt["status"] not in {"allowance_exhausted", "qualified", "incomplete"}:`）跳过将该失败极值记入 `self.failed`。下一轮 `advance()` 重建 `answers` 时该极值缺失，导致 `select_residual_frontier()` 再次选中同一失败极值并白耗物理容器。
- **最小单归属改法**：
  1. `replenishment.py:293` 改为按单查询结果记录失败：
     ```python
     if detail["status"] not in {"allowance_exhausted", "qualified"}:
         self.failed[query_id] = detail
     ```
     *（注：`groups()` line 97 捕获的 `EvidenceGap` 无需跨 release 写入 `self.failed`；配合下述 `advance()` 循环，`answers[key]` 已在当轮以 0 容器开销排除之，同时避免跨版本误缓存瞬态缺口。）*
  2. `replenishment.py:365-375` 改为循环调用 `select_residual_frontier(residuals, answers)`：
     - 若 `frontier` 为空则退出循环（此时全部 `residuals` 均已有真实终态写入 `answers`）；
     - 记录 `before = current.identity`，执行 `current, concurrent = self.residual_wave(frontier, current, answers)`；若 `concurrent` 立即返回 `current`；
     - 若 `current.identity != before`（已发布新版本扩展支持域）则跳出循环交由 `explore()` 重算预测；
     - 若 `frontier` 中任意查询返回 `allowance_exhausted`，跳出循环并将该预算耗尽详情回填至剩余未在 `answers` 中的 `deferred` 键（确保 line `383` 无 `KeyError` 且状态诚实）；
     - 否则继续下一轮循环，由 `select_residual_frontier(residuals, answers)` 自动排除本轮失败键并晋升备选极值。
  3. 在 `tests/python/test_host_orchestration.py::ReplenishmentAndBudgetTests` 增加针对 `Replenishment.advance()` 的单测，覆盖极值失败时自动晋升备选极值，以及 `"incomplete"` 多切面收据后不重复钉死失败极值。

### MF-3：两项新增纯 Python 回归单测被误放进 `@skipUnless(PROLOGUE_BINARY)` 测试类，导致全三镜像门禁与 Py3.11 静默跳过

- **定位**：
  - `tests/python/test_sglang_primitives.py:1065, 1448`（`EngineRoundtripTests.test_load_profiler_config_resets_sdk_singleton_between_cuts`）
  - `tests/python/test_host_orchestration.py:851, 890`（`EngineCostParityTests.test_select_residual_frontier_picks_multi_axis_extrema_and_unseen_work`）
  - `data/phase11/analysis/run_cpu_gates.sh:54` 与 `data/phase11/freeze-manifest.json:22, 99, 113`
- **真实影响**：
  - 两项测试均为纯 Python 单元测试，不依赖任何 C++ 二进制，却因所在测试类带有 `@skipUnless(os.environ.get("PROLOGUE_BINARY"), ...)` 而在 Python 3.11 镜像（`prologue-sglang:ubuntu22.04`、`prologue-control:ubuntu22.04`）上永久跳过——尤其 `load_profiler_config` 本身正是运行在 `prologue-sglang` Py3.11 中的关键修复。
  - 同时 `run_cpu_gates.sh:54` 运行 `prologue-modeling` 时未传入 `PROLOGUE_BINARY`，致使 `freeze-manifest.json:22` 记录为 `63/63 OK (skipped=16)`，意味着 `p11-impl-r1` 门禁流程中 **2/3 新增回归测试在全部三个镜像里一次未跑**。
- **最小单归属改法**：
  - 将 `test_load_profiler_config_resets_sdk_singleton_between_cuts` 移至 `PrimitiveObservationTests`（`tests/python/test_sglang_primitives.py:144`）。
  - 将 `test_select_residual_frontier_picks_multi_axis_extrema_and_unseen_work` 移至 `GapPlanningTests`（`tests/python/test_host_orchestration.py:101`）。
  - 在 `data/phase11/analysis/run_cpu_gates.sh` 对 `prologue-modeling:ubuntu24.04` 传入 `PROLOGUE_BINARY=/workspace/data/phase11/build/prologue`（同时跑通全部引擎往返单测），重跑三镜像 Python 单测并刷新 `freeze-manifest.json`（单测结果、回归测试类路径、`status`）与 `phase11/report.md` §6.1。

### MF-4：`phase11/report.md` 与 `freeze-manifest.json` 多处关键事实与原始账本明确不符

- **定位**：
  - `docs/windows/2026-12-02_physics_modeling_and_modernization/phase11/report.md:31, 33, 36-37, 40-41, 47, 81, 101, 125, 130`
  - `data/phase11/freeze-manifest.json:138`（`P11-C3-04` 摘要）及 `data/phase11/analysis/accuracy.json`（`p11-chunk256.transient_anomaly_note`）
- **经原始产物逐项核实的偏差**：
  1. **场景请求数错误（`report.md:33, 37, 81`）**：`p11-var-queue` 误写为 `"6 请求"`（实际 `inputs/target-p11-var-queue.json` 与 `plan.md:82` 为 **`10` 请求**）；`p11-online-kv8192` 误写为 `"20 请求"`（实际 `inputs/target-p11-online-kv8192.json` 与 `plan.md:86` 为 **`12` 请求**）。
  2. **`P11-C2-01` Wave 1-R3 步数降幅失真（`report.md:101`）**：报告称 `"由 82 切面/9,304 步骤降至 15 切面 / 49 步"`，实查 `runs/stage1-base-kv8192-r3/acquisition/sessions/a6dd82c6.../session/native/input.json` 为 **`15` 切面（`4` model + `11` host）、总准备步数 `1,128` 步（`1,079` host replay 步 + `49` model priming 步，实际降幅 `8.3×`）**，`49` 仅统计了 4 个 model 切面的 priming 步。
  3. **`p11-chunk256` Median TPOT (`-7.40%`) 物理归因失实且选择性引用重复次（`report.md:40`、`freeze-manifest.json:138`）**：报告归因于 `ck-r1`/`ck-r2` 跨 8 块等待误差并称 `ck-r4` 为 `88.5 ms vs 91.8–93.1 ms (-3.5% 至 -4.9%)`。实查 `verify/auto-p11-chunk256-rep{1,2,3}/result.json`：
     - `ck-r1`（`rep2 -4.61%`、`rep3 -4.84%`）与 `ck-r2`（`rep2 -5.84%`、`rep3 -5.34%`）均 `< 6%`；
     - 4 请求中位数 `mean(ck-r2, ck-r3)` 达 `-7.40%`（`rep2`）/ `-6.33%`（`rep3`）的主因是 **`ck-r3` 纯解码 TPOT**（预测 `88.68 ms` vs `rep1 92.88 ms [-4.53%]`、**`rep2 99.61 ms [-10.98%]`**、**`rep3 97.03 ms [-8.61%]`**）；
     - **`ck-r4`** 三次重复完整值为 `rep1 91.77 ms (-3.53%)`、`rep2 93.07 ms (-4.87%)`、**`rep3 95.78 ms (-7.57%)`**，不应省略 `rep3` 而引用异常运行 `rep1`。
  4. **精度/口径细节同步对齐（`report.md:31, 36, 41, 47, 125, 130`）**：
     - `p11-long-prompt` 真机中位 P95 TTFT 应为 `2,865.3 ms`（`2865.312`），非 `2,865.5`；真机 3× 容器墙钟中位数（`75.659, 76.686, 78.090`）应为 **`76.7 s`（`3.12×`）**，非 `77.4 s`（`3.15×`）。
     - `p11-chunk256` 真机中位 P95 TTFT 应为 `11,956.8 ms`（`11956.848`），非 `11,956.9`；按指标中位数落点应精确表述为 P95 TTFT / Tokens/s / Makespan 落于 `rep3`，Mean TPOT（`177.430 ms`）/ Median TPOT（`163.376 ms`）落于 `rep2`（同步修正 `accuracy.json` 备注）。
     - §5 预算表注明 Stage 1 `card_s`（`7,773.870`）略低于 `2 × wall_s`（`8,028.820`）系单卡 `primitive_probe` 按 `1× wall_s`、TP2 会话按 `2× wall_s` 计费所致。
- **最小单归属改法**：按上述原始 JSON 事实逐项更正 `phase11/report.md`、`data/phase11/freeze-manifest.json`（`P11-C3-04`）及 `data/phase11/analysis/accuracy.json` 备注。

---

## 4. Suggestions（非阻塞）

1. **`requirements.py:162, 182, 196` 可读性微调**：为重复出现的嵌套三元组定义 `FrontierSlot: TypeAlias = tuple[tuple[int, str], str, str]`，并在 `group = (failure["model_ref"], cost_identity(bounds))` 旁加一行注释说明 `cost_identity(bounds)` 用于区分 `PiecewiseAffineModel` 的不同分段支持域（防后续重构误删）。
2. **`local_recipes.py:433-444` 控制流拉直**：实施 `MF-1` 时顺手压平 `if model and not stateful` / `else` 分支，使 `use_replay` 计算更直白。
3. **`phase11/report.md` §6.1 补注 `ruff format --check` 口径**：对照 `plan.md` §6.1 第 3 条，明确注明 Phase 11 全部新增/修改代码块符合 `ruff format`，未改动历史文件的存量格式差异不在本阶段顺手全仓改写。

---

## 5. 验证复核与双审仲裁摘要

### 5.1 仲裁独立核验结果（只读隔离复核）

- **双审全量 CPU 门禁交叉印证**：A/B 均在 `--runtime runc --network none` 只读挂载下独立实跑并一致通过：Engine+Probes Release/ASan+UBSan CTest `6/6`、Ascend Probes Release/ASan+UBSan CTest `3/3`、`clang-format --dry-run --Werror` `0` 违规、`ruff check src/ tests/` `0` 错（仲裁复测通过）、`src/` 下 `0` 测试文件、双容器 `.py` / `.so` SHA-256 100% 一致、Release 二进制 SHA-256 `dcd548e6...` 一致（仲裁复测通过）、`data/phase11/store/.library.lock` 完整、无孤儿容器、受保护资产 `data/phase10/` 与 `data/physics-probing/phase1/` 零改动。
- **仲裁核心现场核验**：
  - 直接读取 `prologue-sglang:ubuntu22.04` 内 `schedule_policy.py`（`PrefillAdder._update_prefill_budget` / `budget_state` / `add_one_req_ignore_eos`）与 `scheduler.py`（`get_new_batch_prefill`），对照 `local_recipes.py:392-444` 与 `local_runners.py:281-297, 441-446`（确认 `ignore_eos=True`、`range(1 + decode_steps)`），100% 证实 `MF-1` 为确定性运行时缺陷。
  - 逐行追踪 `replenishment.py:75-105, 284-298, 328-395`、`rules.py:198-200` 与 `exploration.py:114-134`，100% 证实 `MF-2`，并确认 `groups()` line 97 不应盲目跨版本写入 `self.failed`。
  - 直接核查 `test_sglang_primitives.py:1065, 1448`、`test_host_orchestration.py:851, 890`、`run_cpu_gates.sh:54` 与 `freeze-manifest.json:22`，100% 证实 `MF-3`。
  - 直接用 Python 脚本校验全部 7 份 `inputs/target-*.json`、`stage1-base-kv8192-r3` `a6dd82c6.../session/native/input.json`、`verify/auto-p11-chunk256-rep{1,2,3}/result.json`、`analysis/accuracy.json` 与 `analysis/budget.json`，100% 证实 `MF-4` 全部数据偏差。
  - 直接读取容器内 `torch_npu/profiler/analysis/prof_common_func/_singleton.py` 与 `_profiler_config.py`，复核 `P11-C1-01` 修复完全准确。

### 5.2 双审裁决对照表

| 候选议题 | 审查 A 立场 | 审查 B 立场 | 仲裁裁决与依据 |
| :--- | :--- | :--- | :--- |
| 无状态 `model` `priming` 跨多步 prefill cohort 缺陷 | 判定 Sound（漏检） | `MF-1`（阻塞） | **采纳为 `MF-1`**：经容器内 SGLang `PrefillAdder` 与 `local_runners.py:445` 实证，Phase 12–13 多并发 decode 切面必现 `unobserved_batch_geometry` |
| `Replenishment.advance()` 极值不晋升 + `wave()` 漏记 `incomplete` 失败 | `MF-1`（另建议持久化 `groups()` `EvidenceGap`） | `MF-2`（阻塞） | **合并采纳为 `MF-2`**：双审共识实证成立；驳回对 `groups()` line 97 跨版本写 `self.failed` 的附带要求（循环内 `answers[key]` 已零开销排除且无跨版本误缓存风险） |
| 2 项新增纯 Python 单测陷入 `@skipUnless(PROLOGUE_BINARY)` 类 | 仅将 `run_cpu_gates.sh` 漏传变量列为建议 #3（漏检类装饰器） | `MF-3`（阻塞） | **采纳为 `MF-3`**：实证 2/3 新增回归测试在三镜像门禁与 Py3.11 全部跳过，属明确测试治理与验证缺口 |
| `phase11/report.md` & `freeze-manifest.json` 事实错误 | `MF-2`（请求数、Wave 1-R3 `49` 步、小数/中位数/预算口径） | `MF-4`（请求数、`p11-chunk256` 单请求 TPOT 失实归因、小数/墙钟） | **合并采纳为 `MF-4`**：A/B 发现互补且全部经原始 JSON 逐项证伪，统一一次性修正 |
| `requirements.py` 类型别名/注释、`local_recipes.py` 分支化简、`ruff format` 口径注明 | Sug #1、#2 | Sug #1、#3 | **合并保留为 Suggestions #1–#3**（非阻塞） |
