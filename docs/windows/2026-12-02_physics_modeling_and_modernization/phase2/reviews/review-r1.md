# Phase 2 独立审查报告 — Round 1（定稿）

- **审查对象**：分支 `physics-modeling-and-modernization` 工作树（相对基线 `HEAD = a120f95`），覆盖 Closure A 全部文件（`src/shared/`、`src/engine/core/performance/`、`src/python/prologue/host/performance/`）、最小外部调用方与构建适配，以及 `data/physics-probing/phase2/` 三层实证产物。
- **审查基准**：`AGENTS.md`、`.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`、`outline.md`、`swarm-workflow.md`（§4.1 & §4.2）、`phases/phase-2-performance-layer-closure.md`、`phase1/report.md` 及定稿 `phase2/plan.md`。
- **定稿状态**：Step 7 定稿（`p2-rev-merge-gemini-r1` 已对照源码与实证逐条独立核验 `review-r1.gpt-suggestions.md`、择优合入并已删除临时建议稿），作为 Round 1 唯一权威审查报告。

---

## 1. 总体结论（Overall Verdict）

**`REDO`**

### 顶层架构与工程质量评估
Round 1 的顶层分层与代码现代化完成度很高，已经立住了全仓 C++23 / Python 3.11 工程样板：
- **单一事实源与纯核零 JSON**：`src/shared/performance_catalog.json` + `generate_catalog_header.py` 驱动编译期 `catalog.hpp` 与 Python 显式 `load_catalog()`；4 个核心 C++ 头文件（`catalog.hpp`、`service_model.hpp`、`work_features.hpp`、`work_costs.hpp`）经 `g++ -E -H` 复核对 `nlohmann/json` 直接与传递包含数均为 `0`；`service_model.cpp` 启用 `-ffp-contract=off`，以值语义 `std::variant` + `std::visit` + `std::expected` 取代了虚继承与红黑树热路径，JSON 解码收敛于单一边缘模块 `performance_io.{hpp,cpp}`；Python 端在 3.11 与 3.12 下均做到导入期 `0` 次非源码磁盘文件打开，且 `pip install --target` 独立安装态可正常 `load_catalog()`。
- **去兄弟防御与外部接缝干净**：彻底删除 5 个旧文件（`cost_families.json`、`families.hpp.in`、`backends.py`、`models.py`、`registry.py`）及 `validate_binding`/百行重复盘查；改动严格收束在 `phase2/plan.md` 规划边界内，无越界重构；Python↔C++ 在现有非负点集（`physical-{strict,controlled}` 3,680 组覆盖 51 个共享分区 `model_ref 0–50` 及未命中私有留出、`cann-valid-sparse` 4 组与 `decode-*` 1,837 组单步查询）上逐纳秒 `0` 偏差；真实观测图 `work-costs` 实证了 `qwen8-tp2` rank 0/1 共享同一 Tier 2 `hccl_allgather`（`model_ref=14`）与 `hccl_allreduce`（`model_ref=18`）。

### 触发 `REDO` 的根因摘要
尽管架构骨架扎实，但独立穿透审查与交叉复核在**物理拟合选择器（`solver.py`）**、**核心外推数学边界（`service_model.cpp` / `catalog.py`）**、**`cost-points` 外推明细（`performance_io.cpp` / `work_costs.{hpp,cpp}`）**、**外部样本入库与在线上下文接缝（`fitting.py` / `performance_io.cpp` / `serving.cpp`）**以及 **Phase 2 验证脚本（`convert_phase1.py` / `compare_predictions.py`）**中确认了 **9 项经源码与数据实证的阻塞缺陷**：
1. `solver.py` 在过滤零方差常量轴之前硬截断前 5 个候选轴，导致全部 4 套重拟合库中 `batch.attention_pairs` 命中次数为 `0`（仅 `qwen8-tp2` 即丢失 158 个变化中的 `batch.attention_pairs` 与 388 个有效变化轴）；
2. `solver.py` 仅用 `coordinates[1:-1:2]` 奇下标内部点对照 `1/y²` 加权常量做选模，将 6 条跨度 `6.3×–160×` 的真实物理线性律（`rmsnorm 1e-05`、`hccl_reducescatter tp8` 高段、全部 4 条 `host_transfer pinned nonblocking`）误坍缩为常量（训练/留出最大误差飙升至 `64.8%–99.4%`）；
3. `solver.py` 的 `bounded_curve` 准入条件在 `n=2` 验证点时代数退化为 `min(gains) > 0`（叠加无噪声地板下限的 10% 相对 MSE 降幅门槛），把平直抖动 `host_interval` 锁死为不可外推的 `bounded_curve`，直接导致 **6/6 场端到端自主仿真全部在首个 `bounded_curve` 缺口中止**（`model_ref`: `1915×3`、`328`、`1285`、`3`）；
4. `service_model.cpp` 与 `catalog.py` 在 `Controlled` 模式下未拦截负值输入，导致负坐标产生负外推倍率并绕过 `max_ratio` 护栏；
5. `cost-points --extrapolation controlled` 对传统区间点与外部服务点未透传 `record_axes=true`，导致所有外推点输出自相矛盾的 `"status": "extrapolated", "axes": []`；
6. `convert_phase1.py` 对 `sampled_page_nodes: [-14]` 的非空判断失误导致 100% pinned `host_transfer` 被误标为 `"cross_numa"`（`unknown_pinned` 为 0），且 `embedding` 的 `output_bytes` 误算为 `r["m"] * r["row_bytes"]`（高达 `135.6 GB` 的二次量纲错误，偏离 Phase 1 `m * 8192` 口径）；
7. `fitting.py` 的 `--primitive-samples` 外部入口允许缺失物理驱动坐标（`features: {}` 或组内单行缺轴），经 `fit_primitive_records` 静默发布为 `axis_free=true` 的无条件全域覆盖模型，重开空边界静默放行漏洞；
8. `--topology-context` 将仅以图内 `work_index` 为键的 `annotations` 放入跨 worker/跨 action 复用的全局 `DomainContext`（`ServingProgram` 加载一次并在 `describe_work` 中优先返回），可静默改写其他 worker 或 action 的服务时间；
9. `compare_predictions.py` 仅校验封存结果哈希（未核对四类输入绑定）且缺少 `current.status == "complete"` 的偏差、排序与 `r4→r8` 敏感性计算分支，硬编码写出 `prediction_deviation: null` 与固定缺口文案。

以上 9 项均为高局部性根因问题，无需推翻现有四层架构，修复后重跑正式发布、物理留出与冻结封存回放即可收敛至 `PASS`。

---

## 2. Must Fix（阻塞项，共 9 项）

### MF-1：`solver.py` 在筛选变化轴之前执行 `[:5]` 硬截断，系统性丢弃 `batch.attention_pairs` 及排在常量轴之后的真实驱动轴
- **具体文件与行号**：
  - `src/python/prologue/host/performance/solver.py:210-211`
  - 关联目录定义：`src/shared/performance_catalog.json:340-351, 364-375`
- **真实触发路径与实测反例**：
  - `performance_catalog.json` 中 `host_interval` 与 `config_residual` 的前 6 条轴依次为 `batch.members`(0)、`batch.query_tokens`(1)、`batch.context_tokens`(2)、`batch.max_context_tokens`(3)、`batch.max_query_tokens`(4)、`batch.attention_pairs`(5)。`work_features.cpp:105-119` 对所有读 KV 缓存的区间同时输出全部 6 条 `batch.*` 轴，因此 `solver.py:210` 的 `axes = tuple(axis for axis in candidates if all(axis in point.axes for point in points))[:5]` **100% 截掉了索引 5 的 `batch.attention_pairs`**。
  - **全量库核查实证**：在重拟合产出的全部 4 套发布库（`qwen8-tp2`、`qwen8-tp4`、`mistral7-tp2`、`qwen30-tp4-ep4`）中，`batch.attention_pairs` 活跃次数为 **`0`**、在 `zero_coeff_axes` 中出现次数也为 **`0`**。仅 `qwen8-tp2` 就有 **158 个区间**丢失了变化中的 `batch.attention_pairs`，**388 个区间**丢失了至少一条真实变化轴（如 `parameter.model_tokens`、`parameter.model_members`）。
  - **独立构造反例（已复现）**：当 5 条靠前的 `batch.*` 轴恒定不变（`lo == hi`）、第 6 条 `parameter.model_tokens` 从 `10→160` 线性驱动耗时 `1500→9000 ns` 时，`fit_service` 因在 `varying` 过滤前做 `[:5]`，直接丢弃唯一变化轴并退化为挂着 5 条常量轴的 `ConstantModel`。同样，当 MoE `collective.peer.*` 超过 2 个远端 peer（≥6 条轴）时，后序 peer 轴亦被静默截断。
- **影响范围**：所有读 KV 缓存的 `attention` 残余区间、多 peer MoE 通信残余区间，以及包含多条固定批量轴的 `host_interval`/`config_residual` 模型，直接违背 `plan.md` §二.4（先剔除常量/零方差轴，再按优先级与相关性选取 ≤6 条有效候选轴）。
- **归属生产者**：`src/python/prologue/host/performance/solver.py`（及 `fitting.py:278-283` 候选轴组装）。
- **最小修复边界**：
  1. 在 `solver.py:210-211` 先获取在全部观测点上均存在的 `present` 轴并筛出真正变化的 `varying` 轴（`lo < hi`），再对 `varying` 执行上限截断（`<= 6` 轴；物理原语保目录顺序，动态 `host_interval`/`config_residual` 在 `len(varying) > 6` 时按目录优先级或与耗时的相关性保留前 6 条，确保 `batch.attention_pairs` 不会被 5 条前置轴挤掉）；若 `varying` 为空再回退常量支撑。
  2. 补充针对 6 轴 `batch.attention_pairs` 及“5 常量轴 + 1 变化轴”场景的回归单测，并重新拟合 4 套发布库。

### MF-2：`solver.py` 的单折奇下标内部验证（`coordinates[1:-1:2]`）对照 `1/y²` 加权常量，把多条 6×–160× 真实线性物理律误坍缩为常量
- **具体文件与行号**：
  - `src/python/prologue/host/performance/solver.py:159-177`（`_hold_coordinates` 与 `_segment_fit`）
  - `src/python/prologue/host/performance/solver.py:214-224`（`fit_service` 常量 vs 仿射裁决）
- **真实触发路径与实测反例**：
  - `_hold_coordinates` 仅留出 `coordinates[1:-1:2]`，**永远不检验最大坐标（带宽主导端点）**；同时 `relative_nnls` 按 `1/y²` 加权，使 `_constant` 紧贴小载荷启动地板（小耗时点权重高出数万倍）。在按幂次分布的真实硬件扫点中，若留出的 1–2 个内部点恰好落在小/中载荷地板附近，`_constant` 在该窄验证集上反而击败 `_affine`，从而将整条高斜率物理定律摧毁为常量。
  - **在 `data/physics-probing/phase2/ascend910b3-shared-costs.json` 中已实证复现 6 条被误杀的物理模型**：
    1. `rmsnorm`（`eps_bucket="1e-05"`，4 训练点 `24 KB→64 MiB`，实测 `2.54→94.20 µs`，增长 **37×**）：留出集仅 1 个小点 `270 KB (4.06 µs)`，最终被拟合为 `ConstantModel(3.30 µs)` → **训练最大相对误差 `96.5%`、留出最大误差 `88.2%`**（对照直接 NNLS `_affine`：`19.4%` / `32.2%`）。
    2. `hccl_reducescatter`（`group_size=8, cross_numa`）高载荷段 `[128 KiB, 8 MiB]`（4 训练点 `92.25→584.41 µs`，增长 **6.3×**）：`_segment_fit` 仅留出 1 点 `512 KiB (125.09 µs)`，把高段误拟合为 `ConstantModel(122.4 µs)` → **训练最大误差 `79.1%`、留出最大误差 `64.8%`**（对照单段 `_affine`：`6.2%` / `6.8%`；`phase1_cut` 分段留出中位 `2.96%` / p95 `8.02%`）。
    3. 全部 4 条 `host_transfer`（`pinned`, `nonblocking`, `d2h/h2d`, `device_event/host_wall`，6 训练点 `256 B→256 MiB`，实测 `62→10,122 µs`，增长 **160×**）：留出集仅 `{4 KiB (57 µs), 1 MiB (62 µs)}` 均在启动地板区，全部被拟合为 `ConstantModel(62.6 / 154.5 µs)` → **训练最大误差 `99.4%`、留出最大误差 `97.9%`**（直接将 `host_transfer` 留出 p95 拖高到 `68.7%–71.4%`，而直接 NNLS `_affine` 留出最大误差仅 `21.4%`）。
- **影响范围**：严重破坏 Phase 2 共享硬件原语库（Tier 1 `rmsnorm`、Tier 2 `hccl_reducescatter` TP8、`host_transfer` pinned，以及 Tier 3 `embedding` 尾 shard）的物理可信度与高载荷预测精度。
- **归属生产者**：`src/python/prologue/host/performance/solver.py`。
- **最小修复边界**：
  1. 在 `solver.py` 中摒弃仅抽奇下标小端内部点的单折裁决，对 `constant` vs `affine`（以及分段内部体选择）改用覆盖全坐标跨度的留一坐标交叉验证（leave-one-coordinate-out CV，或同时覆盖含最大坐标在内的跨度评估），并确保在仅有 `<= 4` 个坐标时不会因单小端验证点而推翻在全训练集上大幅降低误差的单调物理斜率。
  2. 补回归测试覆盖 4 点指数扫点（`rmsnorm 1e-05`、`hccl_reducescatter` 高段）与带小载荷平台的 DMA 扫点（`host_transfer pinned nonblocking`），重新生成 `ascend910b3-shared-costs.json` 与 `holdout-extrapolation.json`。

### MF-3：`solver.py` 的 `bounded_curve` 准入准则在 `n=2` 时代数退化且缺乏噪声地板判据，把平直抖动 `host_interval` 锁成死盒子，阻塞 6/6 场自主仿真
- **具体文件与行号**：
  - `src/python/prologue/host/performance/solver.py:180-187`（`_curve_improves`）
  - `src/python/prologue/host/performance/solver.py:246-249`（`allow_curve` 选型）
- **真实触发路径与实测反例**：
  - 当样本仅有 `5–6` 个唯一坐标（如 `ChunkCache.match_prefix`、`Scheduler.run_batch` 均为 6 个坐标）时，`_hold_coordinates` 仅留出 **2** 个验证点（`len(gains) == 2`）。此时 `_curve_improves` 中的判据 `mean(gains) > stdev(gains) / sqrt(len(gains))`（`statistics.stdev` 使用 `ddof=1`）代数恒等于 `(a+b)/2 > |a-b|/2 ⇔ min(a, b) > 0`——即只要两组坐标的增益偶然均为正即通过显著性检验。
  - 虽然完整准入（`solver.py:248`）还同时要求总体相对验证 MSE 下降超过 `10%`（`_loss(curve, validation) < best * 0.9`），但因**没有任何基线误差/噪声地板下限**，当基线本身已贴合到 `1%–8%` 噪声区时，微小的绝对随机改善即可轻易跨过 10% 相对 MSE 门槛：对 `qwen8-tp2` 全部 29 条被选为 `bounded_curve` 的模型核查发现，大量条目用普通 `affine`/`constant` 拟合时中位误差仅 **`1.38%–8%`**（如 `host_interval communication` 中位 `1.38%` / 最大 `2.27%`；`host_interval run_batch` 中位 `1.67%` / 最大 `5.89%`；`host_interval embedding` 中位 `2.09%`）。
  - **端到端后果**：`data/physics-probing/phase2/predictions/current/*/cost-gap.json` 证实 **6/6 场冻结 `base.json` 自主仿真全部在首个 `bounded_curve` 缺口停机**（首缺口 `model_ref` 分布为 `1915 × 3`、`328`、`1285`、`3`）：
    - `long-decode-c1` / `var-concurrency-r4` / `var-concurrency-r8` 停在 `Scheduler.run_batch`（`model_ref=1915`，6 个点 `3.03–3.97 µs` 近常量抖动，卡死 `[15, 33]`，查询 `64` 即断）；
    - `long-decode-c4` 停在 `model.embed_tokens`（`model_ref=328`，15 个点 `29.2–39.0 µs` 近常量抖动，卡死 `[1, 97]`，查询 `272` 即断）；
    - `qwen8-tp4-long-decode-c4`（`model_ref=1285`）与 `mistral7-tp2-long-decode-c4`（`model_ref=3`）停在 `ChunkCache.match_prefix`（6 个点 `41.6–49.5 µs` / `37.6–45.6 µs` 近常量抖动，卡死 `[14, 32]`，查询 `63` 即断）。
  - 违背 `plan.md` §二.4（"`bounded_curve` 仅作为 `config_residual`/`host_interval` 在非单调/强非线性场景下经训练折留坐标验证显著优于 `affine`/`constant` 时的受控退路"），并导致 §六.3 端到端 5 场可比真机参考对比与 `r4→r8` 敏感性全部空白（0/6 完成）。
- **影响范围**：全部 4 套重拟合发布库及所有基于 `config_residual`/`host_interval` 的自主长流预测。
- **归属生产者**：`src/python/prologue/host/performance/solver.py`。
- **最小修复边界**：
  1. 在 `solver.py` 基于**训练折内非线性证据**收紧 `bounded_curve` 准入：仅在非物理原语（`allow_curve=True`）、验证坐标数足以消除 `n=2` 退化（如 `len(gains) >= 3`）、基线 `affine`/`constant` 误差显著高于训练内重复观测散布/噪声地板，且 `bounded_curve` 在多坐标上带来大幅且稳定的误差下降时才选用（如可将验证 RMS 相对误差 `> 15%–20%` 与验证 MSE 下降 `>= 50%` 作为候选参考，须先对照训练集重复观测散布与跨坐标一致性核验，不以硬凑端到端数字为目标）。
  2. 重新拟合 4 套 v2 发布库并核验上述选模退化消除情况；重新封存运行 6 场冻结 `base.json` 自主仿真，对实际完成的可比场次报告真机参考偏差/排序及 `r4→r8` 敏感性；如修复后仍遇到真实零锚点或证据不足缺口，按 `plan.md:284-287` 诚实定位并保留精确首缺口，严禁放宽物理底线。

### MF-4：`service_model.cpp` 与 `catalog.py` 在 `Controlled` 模式下未拦截负特征输入，产生负外推倍率并绕过 `max_ratio`
- **具体文件与行号**：
  - `src/engine/core/performance/service_model.cpp:67-87`（`Evaluation::coordinate`）
  - `src/python/prologue/host/performance/catalog.py:247-262`（`evaluate_model` 内部 `supported`）
- **真实触发路径与实测反例**：
  - 当传入负坐标（例如 `value = -5.0`，`support = [1.0, 10.0]`，`AffineModel(100.0, [rate=1.0])`，`Controlled` 且 `max_ratio = 2.0`）：
    - `*value < lo` 成立，取 `anchor = -5.0 != 0`；
    - `ratio = lo / anchor = -0.2 <= 0`，满足 `isfinite(ratio)` 且 `-0.2 > 2.0` 为 `False`；
    - 已在隔离容器实测复现：`evaluate_model` 直接返回成功 `ns = 95`、`ratio = -0.2`（若 `lo == 0` 则 `ratio = -0.0`），既违反物理非负坐标前提，又绕过 `max_ratio` 护栏并污染外推账本。
  - 虽然 `performance_io.cpp:read_axes` 拦截了 JSON 中的负数，但 `WorkFeatures` 直接透传图参数 `info.parameters`（`int64_t`），且 C++/Python `evaluate_model` 公开接口自身是数学/物理底线的唯一归属者（`plan.md:152, 205`）。
- **影响范围**：C++ 与 Python 核心求值器的数学/物理边界一致性及 `max_ratio` 护栏。
- **归属生产者**：`src/engine/core/performance/service_model.cpp` 与 `src/python/prologue/host/performance/catalog.py`。
- **最小修复边界**：
  1. 在 `service_model.cpp:71` 前及 `catalog.py:251` 前补 1 行非负有限校验：若 `!std::isfinite(*value) || *value < 0`（Python：`not isfinite(value) or value < 0`），直接拒绝（C++ 返回 `ModelGapReason::OutOfSupport`，Python 返回 `False`）。
  2. 在 `tests.cpp` 与 Python 契约测试中补 1 条负值坐标回归用例。

### MF-5：`cost-points --extrapolation controlled` 对传统区间点与外部服务点遗漏 `record_axes=true`，输出自相矛盾的 `"axes": []`
- **具体文件与行号**：
  - `src/engine/core/performance/performance_io.cpp:492-494, 510-523`
  - `src/engine/core/performance/work_costs.hpp:114-127`
  - `src/engine/core/performance/work_costs.cpp:141-171`
- **真实触发路径与实测反例**：
  - 在 `performance_io.cpp:479, 487`，`evaluate_descriptor` 显式传入 `record_axes = true`；但第 493–494 行调用 `costs.external(...)` 与 `costs.interval(...)` 时，这两个方法未透传 `record_axes`，内部 `evaluate(...)` 默认 `record_axes = false`，导致 `result->axes` 恒为空。
  - **隔离容器实测复现**：用 `build/phase2/release/prologue cost-points --extrapolation controlled` 查询超出 `[1.0, 4.0]` 的传统区间点 `batch.members = 8.0`，点级输出为：
    `{"status": "extrapolated", "service_ns": 180, "max_extrapolation_ratio": 2.0, "constant_assumption": false, "transition_band": false, "axes": []}`，
    而底部 `"extrapolation"` 账本中却记录了 `batch.members (max_ratio=2.0)`，单点明细丢失，违背透明外推契约（`plan.md` §二.3）。
- **影响范围**：所有通过 `prologue cost-points --extrapolation controlled` 对传统 `[definition, interval, features]` 区间点或外部服务点进行外推诊断的调用方。
- **归属生产者**：`src/engine/core/performance/work_costs.{hpp,cpp}` 与 `src/engine/core/performance/performance_io.cpp`。
- **最小修复边界**：为 `WorkCosts::interval` 与 `WorkCosts::external` 增加默认参数 `bool record_axes = false` 并透传至 `evaluate(...)`，在 `performance_io.cpp:493-494` 传入 `true`，并补 1 条 `cost-points` 传统区间点外推测试。

### MF-6：`convert_phase1.py` 存在两处物理字段转换错误，污染 Phase 1 共享库 `host_transfer`（pinned NUMA 误标）与 `embedding`（`output_bytes` 平方量纲错误）
- **具体文件与行号**：
  - `data/physics-probing/phase2/convert_phase1.py:176-179`（`host_transfer` `numa_locality`）
  - `data/physics-probing/phase2/convert_phase1.py:116-124`（`embedding` `output_bytes`）
  - 关联：`data/physics-probing/phase2/reconcile_decode.py:25-29, 50-51`、`data/physics-probing/phase1/scripts/auxiliary.py:194-206`、`data/physics-probing/phase1/scripts/analyze.py:478-479`、`data/physics-probing/phase1/raw/r2-embedding/rank-0.jsonl:25`
- **真实触发路径与实测反例**：
  1. **Pinned `host_transfer` 100% 误标为 `"cross_numa"`**：Phase 1 原始数据 `copy-*/rank-0.jsonl` 中所有 pinned 缓冲区的 `sampled_page_nodes` 为非空负数错误码列表 `[-14]` / `[-14, -14, -14]`（`-EFAULT`）。`convert_phase1.py:177` 写成 `if residency`（非空即为真），随后比较 `CARD_NUMA[r["physical"]] == -14` 得 `False`，将全部 pinned 搬运归为 `"cross_numa"`。核查 `ascend910b3-shared-costs.json` 确认 `"unknown_pinned"` 条目数为 **`0`**，直接违背 `phase1/report.md:353` 与 `phase2/plan.md:132`（pinned 页驻留未知必须显式隔离为 `numa_locality="unknown_pinned"`）。
  2. **`embedding` 的 `output_bytes` 被平方放大至 `135.6 GB`**：核查 Phase 1 源码（`auxiliary.py:204-206`、`analyze.py:478-479`）与原始数据 `r2-embedding/rank-0.jsonl:25`（`m=4096, unique_rows=4043, row_bytes=33,120,256`）确认，Phase 1 全量按 **`output_bytes = m * 8192`**（BF16、hidden size `4096`，对应 `output_bytes = 33,554,432`）与 **`row_bytes = unique_rows * 8192`**（唯一触达行总字节）口径拟合。`convert_phase1.py:123` 误写为 `"output_bytes": r["m"] * r["row_bytes"]`，算出 `4096 × 33,120,256 = 135.6 GB`（$O(m^2)$ 量纲错误），在 `ascend910b3-shared-costs.json` 模型 `[60, 61, 63, 67, 68, 70]` 中产生高达 `67.1 GB` 的虚假支撑域与失真系数，并与 `reconcile_decode.py:51` 量纲冲突。
- **影响范围**：`data/physics-probing/phase2/primitive-samples.json`、`ascend910b3-shared-costs.json`、`holdout-extrapolation.json` 及 `decode-reconciliation.json` 的物理诚实性。
- **归属生产者**：`data/physics-probing/phase2/convert_phase1.py`（及同步核对 `reconcile_decode.py:50-51`）。
- **最小修复边界**：
  1. `convert_phase1.py:176-179` 改为仅当 `residency` 非空且所有采样节点 `>= 0` 时才判定 `same_numa`/`cross_numa`，否则按 `r["pinned"]` 标为 `"unknown_pinned"` / `"unknown_pageable"`。
  2. `convert_phase1.py:123` 直接复用 Phase 1 字节口径：将 `output_bytes` 设为 `r["m"] * 8192`（即 `r["m"] * (r["layout"]["shape"][1] * 2)`，BF16 hidden size `4096`），`row_bytes` 原样保留为唯一触达行总字节 `r["row_bytes"]`。同时核对 `reconcile_decode.py:50-51` 中对 `m=4` 批次传 `row_bytes=8192` 的单唯一行假设，在未获得每批实际触达唯一行数时显式注明该前提条件。
  3. 重新转换生成 `primitive-samples.json`，经正式 `prologue cost fit` 重建 `ascend910b3-shared-costs.json`，重跑物理留出与 Decode 分量对账验证。

### MF-7：`fitting.py` 的 `--primitive-samples` 外部入口允许缺少物理驱动坐标的原语样本静默发布为 `axis_free=true` 无条件覆盖模型
- **具体文件与行号**：
  - `src/python/prologue/host/performance/fitting.py:43-74`（`load_primitive_records`）
  - `src/python/prologue/host/performance/fitting.py:83-105`（`fit_primitive_records`）
  - 关联：`src/python/prologue/host/performance/solver.py:100-109, 205-213`、`src/python/prologue/host/performance/catalog.py:178-186`、`src/shared/performance_catalog.json:68-336`
- **真实触发路径与实测反例**：
  - `load_primitive_records`（`fitting.py:53-59`）是 `--primitive-samples` 外部文件的唯一校验边界，当前只检查 `values.keys() - allowed`（剔除未知键），未要求非动态物理原语（`not spec.dynamic_axes`，涵盖全部 16 种物理原语）提供目录声明的驱动坐标。
  - **隔离容器实测复现**：给 `swiglu` 传入合法分区、`observations_ns=[1234]` 与空特征 `features={}`（甚至只要同一物理分区组内**任意 1 条**记录缺失 `logical_bytes`，其余记录正常），`load_primitive_records` 均正常导入；随后 `solver.py:210` 求交得到 `axes = ()`，`_constant(points, ())` 经 `model_document` 生成 `"form": "constant", "axis_free": true` 并直接发布进 `shared_models.hardware_global`。求值端对空坐标及 `logical_bytes = 1e9` 均返回 `InSupport`（`1234 ns`、`axes = ()`），重开了 Phase 2 明确禁止的空边界静默放行漏洞（`plan.md:107, 168, 205`）。
- **影响范围**：所有通过正式 `prologue cost fit --primitive-samples` 构建的物理原语共享库与私有原语库。
- **归属生产者**：`src/python/prologue/host/performance/fitting.py`（单一外部入库与拟合发布边界；**严禁**在 C++ `service_model.cpp`/`performance_io.cpp` 下游堆砌针对具体原语的兄弟猜忌防御，`axis_free=true` 在求值契约上仍保留给真无参动态区间与 `tests.cpp` 单测）。
- **最小修复边界**：
  1. 在 `load_primitive_records`（`fitting.py:53-59`）对非动态物理原语（`not spec.dynamic_axes`）要求 `features` 至少包含目录声明的可用驱动坐标（不得为空，且若提供分段原语须含可用驱动轴；保留有观测坐标的稀疏低维拟合），缺失时在外部边界明确抛 `ValueError` 拒绝。
  2. 在 `fit_primitive_records`（`fitting.py:83-105`）确保非动态物理原语组内若缺乏共同有效驱动坐标（导致 `axes` 为空）时绝不静默产出 `axis_free=true`，而是拒绝输入或诚实记为 `unmodeled`。
  3. 补充 1 条空特征 / 单行缺轴物理原语样本的回归测试。

### MF-8：`--topology-context` 将仅以图内 `work_index` 为键的 `annotations` 跨 worker 与跨 action 复用，会静默改写其他工作服务时间
- **具体文件与行号**：
  - `src/engine/core/performance/performance_io.cpp:342-365`（`read_domain_context`）
  - `src/engine/core/performance/work_features.hpp:34-38`（`DomainContext`）、`src/engine/core/performance/work_features.cpp:154-159`（`describe_work`）
  - `src/engine/core/performance/work_costs.cpp:173-188`（`WorkCosts::timing`）
  - `src/engine/tools/serving.cpp:144-155`（`ServingProgram`）、`src/engine/core/serving/service_times.cpp:34-42`（`ServiceTimes::action`）
- **真实触发路径与实测反例**：
  - `read_domain_context` 从 `--topology-context` 读入仅以原始整数 `work_index` 为键的 `annotations`；`ServingProgram` 每次构造只读取一份全局 `DomainContext`，随后 `ServiceTimes::action` 将同一份上下文交给**所有 worker（rank）与所有实例化 action 图**（每张实例化 action 图下标均从 `0` 起算）；`describe_work:155` 在检查图来源与 `work.kind` 之前直接命中并返回 `context.annotations.find(work_index)`。
  - **真实图核查实证**：对照 `data/physics-probing/phase2/real-graphs/qwen8-tp2/summary.json:5-6, 31-32` 指向的两张真实观察图（`0-graph.json` 与 `1-graph.json`，且 `verify_graphs.py:49-58` 亦将同一份 `context.json` 传给两张图），`work[46883]` 在 rank 0 为 `host / model.layers.35.self_attn.attn`（`RadixAttention`），在 rank 1 为 `device / alloc_for_extend`。按当前接缝，给 rank 1 该下标配置的标注会直接覆盖 rank 0 的宿主工作；在 `serve`/`serve-batch` 中更会跨所有 worker 与全部 action 改写同一槽位的工作耗时。
- **影响范围**：Phase 2 交付给 Phase 3/5 的 `--topology-context` / `DomainContext` 公共 C++ 与 CLI 接缝（`plan.md:69-75, 295`）。当前仓内尚无调用方或测试依赖 `annotations`，趁早收干净成本极低。
- **归属生产者**：`src/engine/core/performance/{performance_io.cpp,work_features.hpp,work_features.cpp}` 及 `src/engine/tools/serving.cpp`。
- **最小修复边界**：
  1. 将在线多图入口（`serve`、`serve-batch`）的 `--topology-context` 严格限定为部署/拓扑放置元数据（`attributes` + `topology_links`），拒绝包含图局部 `annotations`（或更简明地直接从 `--topology-context` / `DomainContext` 移除未使用的平直 `work_index` `annotations`，如保留则仅允许在绑定到明确单图的离线入口中使用）。
  2. **禁止**在 `--topology-context` 中另造复杂的按 worker/action 寻址标注 DSL；Phase 5 沿 `plan.md:67,73` 继续走图/模板自身携带 `WorkDescriptor` 的原生接缝。

### MF-9：冻结参考对照脚本 `compare_predictions.py` 封存校验不完整且缺少成功预测时的偏差、排序与敏感性计算分支
- **具体文件与行号**：
  - `data/physics-probing/phase2/compare_predictions.py:12-36`
  - 参照：`data/physics-probing/phase2/seal_predictions.py:30-58`、`src/python/prologue/verification/autonomous/seal.py:11-50`、`src/python/prologue/verification/autonomous/autonomous.py:105-124`
- **真实触发路径与实测反例**：
  - `compare_predictions.py:17` 在读取 `phase1/raw/reference-analysis.json` 前仅校验了 `seal["result_sha256"] == file_digest(Path(seal["result"]))`，未核验封存所绑定的四类输入哈希（`input_sha256`、`deployment_sha256`、`release_id`、`release_sha256`）。
  - 更直接的是，`compare_predictions.py:22-35` 完全缺失 `row["current"]["status"] == "complete"` 的计算分支：即便下一轮修复 `solver.py` 后自主仿真完成，脚本仍会硬编码写出 `"prediction_deviation": None`、`"observed_ranking": "No complete predictions were available to rank."` 以及 `"sensitivity": "r4 and r8 stopped at their first bounded-curve gap"`，无法满足 `plan.md:284-287` 的盲测封存与可比对照验收要求。
- **影响范围**：Round 2 重跑冻结 `base.json` 端到端自主仿真后的盲测证据与 Phase 3 交接基线（`end-to-end-verification.json`）。
- **归属生产者**：`data/physics-probing/phase2/compare_predictions.py`。
- **最小修复边界**：
  1. 在读取 `reference-analysis.json` 之前，复用 `PredictionSeal.inputs(...)`（或 `PredictionSeal.read(...)`）完整校验全部封存的四类输入绑定与结果摘要（以及完成场次的 `duration_basis == "independent_service_costs"`）。
  2. 补齐 `current.status == "complete"` 分支：从封存的 `result.json` 计算 5 场具真机参考用例的 `p95_ttft_ms` / `median_tpot_ms` / `tokens_per_second` / `last_publication_s` 相对偏差（对照 3 重复参考中位数）与已完成可比场次的跨配置/跨并发排序，并依据 `var-concurrency-r4` 与 `var-concurrency-r8` 的实际状态生成敏感性指标或精确首缺口说明（禁止硬编码缺口文案）。

---

## 3. Suggestions（非阻塞改进建议，共 4 项）

1. **明确 `ExtrapolationLedger` 在多步 `WorkDescriptor` 失败时的逐步统计定义（`src/engine/core/performance/work_costs.cpp:88-97, 108-127`、`tests.cpp:95-112`）**：
   当前 `work_queries` 计请求次数、`step_evaluations` 计已完成模型求值的步数；在两步整数累加溢出场景下，两步均已完成模型求值，且 `tests.cpp:112` 已显式断言保留这两步计数（`work_queries == 2 && in_support == 4`）。建议保留现有逐步统计语义，在注释/输出说明中明确写清该定义（无需强改事务缓冲重写测试），仅在后续消费方确需区分失败组合时再评估是否单列成功组合计数。
2. **代码生成表改用 `std::array`（`src/shared/generate_catalog_header.py:37, 76, 80`）**：
   生成的 `k...Keys[]`、`kPrimitives[]`、`kDtypeBytes[]` 当前使用 C 数组，可改为 `std::array<T, N>` 以更贴合 `modern-cpp/SKILL.md`（对功能与零警告无阻塞影响）。
3. **CLI 帮助文案补齐新增选项（`src/engine/tools/commands.cpp:371-372, 382-384`）**：
   `work-identities`、`work-costs`、`serve` 与 `serve-batch` 已支持 `--topology-context`（后两者亦支持 `--extrapolation` / `--max-extrapolation-ratio`），建议同步更新 usage 字符串。
4. **端到端自主预测可选叠加 `--shared` 与 `--topology-context` 复核（`data/physics-probing/phase2/refit.sh` & `predict.sh`）**：
   当前 4 套发布库由 `refit.sh` 未挂 `--shared` 发布，Tier 2 共享命中主要通过 `verify_graphs.py`（`work-costs`）验证；Round 2 修复 `solver.py` 后，可在保留纯重拟合对照的同时，补充至少一场带 `--shared` 发布 + `--topology-context`（纯放置元数据）的 `predict run` 验证，进一步闭环 Tier 2 共享在自主仿真中的实际生效。

---

## 4. 验证复核摘要（Verification Summary）

本轮审查与定稿复核全部在只读仓库与独立 `--runtime runc --network none` 隔离容器中完成，未修改任何受控源码、计划或数据文件，实测复核结果如下：

| 验证维度 | 复核方式与环境 | 实测结果 |
| :--- | :--- | :--- |
| **C++23 Release 严格构建** | `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`，`-v /home/prologue:/repo:ro`，GCC 13.3.0）构建 `prologue_core`、`prologue_sglang`、`prologue`、`prologue_local_graphs`、`prologue_performance_tests` | **PASS** — 0 错误，0 警告；`compile_commands.json` 确认 `service_model.cpp` 启用 `-ffp-contract=off` |
| **Debug + ASan/UBSan + 根 CTest** | 同隔离容器 `-DCMAKE_BUILD_TYPE=Debug -fsanitize=address,undefined`，`ctest --test-dir <build> --output-on-failure` | **PASS** — 0 警告，`1/1 prologue_performance_tests Passed (0.09s)` |
| **核心头直接与传递零 JSON 门禁** | 同隔离容器对 `core/performance/{catalog,service_model,work_features,work_costs}.hpp` 执行 `g++ -std=c++23 -E -H` 检索 `nlohmann` | **PASS** — 4 个头文件均 **0 次**直接或传递包含 `nlohmann/json` |
| **Ruff 静态检查** | `/root/.local/bin/ruff check --no-cache src example` | **PASS** — `All checks passed!` |
| **Python 3.11 / 3.12 导入期零磁盘 I/O** | 分别在 `prologue-control:stage2-qualified-hooks`（Python 3.11.15）与 `prologue-modeling:ubuntu24.04`（Python 3.12.3）拦截 `builtins.open` 导入 `prologue.host.performance.*` 与 `cli.commands.cost` | **PASS** — 两环境非 `.py/.pyc` 打开次数均为 `0`；显式 `load_catalog()` 正确载入 `schema_version=2`、18 原语 |
| **独立安装态 `load_catalog()`** | Python 3.11 隔离容器 `pip install --no-deps --no-build-isolation --target /tmp/inst`，删除源码副本后 `cd /tmp` 调用 `load_catalog()` | **PASS** — 正常定位 `share/prologue/performance_catalog.json`（`v2`, `18` 原语） |
| **Python↔C++ 逐纳秒一致性** | 对比 `catalog.py:evaluate_model` 与 C++ `cost-points` 在 `physical-{strict,controlled}.json`、`cann-valid-sparse.json` 与 `decode-*-controlled.json` 上的输出 | **PASS（已覆盖非负点集）** — `physical-{strict,controlled}` 合计 `3,680 / 3,680`（`1,840 × 2`）0 偏差，实际命中库内 **51 个共享分区（`model_ref 0–50`）** 及未命中私有留出；单列复核 `cann-valid-sparse` `4/4`（私有 `model_ref 53, 54`）与 4 份 `decode-*` 单步查询 `1,837 / 1,837`（含私有 `model_ref 51, 59, 61`）均 0 偏差（库内其余 16 条私有模型未在现有物理点集中直接求值）。负输入（`MF-4`）及传统区间点 `cost-points` 缺失 `axes`（`MF-5`）已实测复现缺陷 |
| **多入口外推策略与 `serve-batch` 清零** | 复核 `data/physics-probing/phase2/serving-policy/results.json` 与 `service_times.cpp` | **PASS** — `strict` 报 `out_of_support`，`max_ratio=1.5` 报 `ratio_exceeded`，`controlled` 成功并记账，`serve-batch` 两连续作业账本完全一致（`work_queries=11480, extrapolated=2`） |
| **真实观测图 Tier 2 共享与 Decode 对账** | 复核 `real-graphs/*/summary.json`、`decode-reconciliation.json` 与 `qwen8-tp2` 两张观察图 | **部分 PASS** — 4 配置真实图 rank 0/1 均共享同一 Tier 2 模型引用（如 `qwen8-tp2` 两 rank 均命中 `model_ref=14/18` 对应 `hccl_allgather`/`hccl_allreduce`）；Decode 对账中 3 场 Qwen 非 FA3 部件完整覆盖均为 `510/510`（预测中位 `10.91–11.52 ms` vs 实测 `11.31–12.21 ms`），Mistral 完整覆盖 `0/510`（`embedding` 诚实报 `unseen_work` `510` 次，已覆盖子集预测 `10.523 ms` vs 同子集参考 `11.054 ms`、全组件参考 `11.089 ms`）；但存在 `MF-2`、`MF-6` 与 `MF-8` |
| **Phase 1 物理库、封存与 6 场端到端自主仿真** | 复核 `holdout-extrapolation.json`、`libraries/*/inspect.json`、`sealed-predictions.json`、`end-to-end-verification.json`、12 份封存四类输入与结果哈希及脚本源码 | **FAIL（触发 REDO）** — 现存 12 份封存文件的四类输入绑定与结果哈希经独立复核全部一致，但存在 `MF-1`（`batch.attention_pairs` 全零）、`MF-2`（6 条线性律误坍缩常量，误差高达 `99.4%`）、`MF-3`（平直抖动 `host_interval` 过拟合为 `bounded_curve` 致 **6/6** 自主仿真在首个缺口 `1915×3 / 328 / 1285 / 3` 中止）、`MF-6`（`unknown_pinned=0` 与 `embedding` `output_bytes` 平方误差）、`MF-7`（空坐标物理原语可发 `axis_free=true`）、`MF-8`（`--topology-context` 跨图下标标注接缝缺陷）及 `MF-9`（`compare_predictions.py` 缺完整封存校验与成功分支） |

---

## 5. Step 7 独立核验与定稿合并摘要（`p2-rev-merge-gemini-r1`）

经逐条对照源码、Phase 1/2 实证产物、隔离容器复现及 `AGENTS.md` / `swarm-workflow.md` §4.1 & §4.2，对 `review-r1.gpt-suggestions.md` 全部 9 项建议（3 项新增阻塞 + 2 项现有阻塞边界精修 + 4 项非阻塞修正）的独立核验与处置如下：

- **核验确认并吸收（全部 9 项，其中 2 项新增阻塞同步施加防膨胀护栏）**：
  1. **新增阻塞 #1 → 吸收为 `MF-7`（收窄至单生产者边界）**：隔离容器复现确认空特征或组内单行缺轴即可让 `swiglu` 产出 `axis_free=true`；按 `AGENTS.md` §1 将修复严格限定在 Python 外部入库与拟合发布端（`fitting.py`），**明确拦截**在 C++ 下游堆砌原语特例防御的潜在膨胀。
  2. **新增阻塞 #2 → 吸收为 `MF-8`（拦截标注 DSL 膨胀）**：源码与真实 `qwen8-tp2` 两图（`work[46883]` 分别为 `host / RadixAttention` 与 `device / alloc_for_extend`）核实 `ServingProgram` 全局复用带图内下标 `annotations` 的 `DomainContext` 属真实接缝缺陷；明确仅保留纯放置元数据、禁止在 `--topology-context` 内另造标注 DSL。
  3. **新增阻塞 #3 → 吸收为 `MF-9`**：源码核实 `compare_predictions.py:12-36` 仅校验 `result_sha256` 且完全缺少 `current.status == "complete"` 的偏差/排序/敏感性分支（同时独立复核现存 12 份封存四类输入与结果哈希均一致）。
  4. **现有阻塞修正 #1 → 吸收并精修 `MF-3`**：补全与 `_loss(curve, validation) < best * 0.9` 的联立描述，将 `15%–20% RMS` / `50% MSE` 明确为须对照训练内重复散布与跨坐标稳定改进核验的候选参考而非硬指标，补齐 6 场首缺口 `model_ref` 分布（`1915×3 / 328 / 1285 / 3`）及按实际完成场次报告并保留真实缺口的要求。
  5. **现有阻塞修正 #2 → 吸收并精修 `MF-6`**：核对 `phase1/scripts/{auxiliary,analyze}.py` 与 `r2-embedding/rank-0.jsonl:25`，明确 `output_bytes = m * 8192`、保留 `row_bytes` 为唯一触达行总字节，并补充核对 `reconcile_decode.py:50-51` 对 `m=4` 的单唯一行假设条件。
  6. **非阻塞修正 #1 → 吸收修正 §1 与 §4 逐纳秒覆盖表述**：实测确认 `physical-{strict,controlled}` 的 `3,680/3,680` 覆盖 51 个共享分区（`0–50`）及未命中私有留出，单列 `cann-valid-sparse`（`4/4`，`model_ref 53, 54`）与 `decode-*` 单步查询（`1,837/1,837`，含 `51, 59, 61`），消除“72 条全覆盖”的过度表述。
  7. **非阻塞修正 #2 → 吸收修正 §4 Decode 对账表述**：区分 3 场 Qwen 完整非 FA3 覆盖（`510/510`，`10.91–11.52 ms` vs `11.31–12.21 ms`）与 Mistral 部分组件覆盖（`0/510`，`embedding` 缺失 `510` 次，覆盖子集 `10.523 ms` vs 同子集参考 `11.054 ms` / 全组件参考 `11.089 ms`）。
  8. **非阻塞修正 #3 → 吸收并撤销原建议 #2**：实测 CLI 解析 `cost fit --primitive-samples ... --check ... --binary ...` 确认 `modeling_image` 已默认为 `prologue-modeling:ubuntu24.04`（由 `arguments.py:31` 设定），原建议中“跳过路由致 `modeling_image=None`”属误判，已从第 3 节删除。
  9. **非阻塞修正 #4 → 吸收并修正原建议 #1（现 S-1）**：核对 `work_costs.cpp:88-127` 与 `tests.cpp:95-112`，维持 `step_evaluations` 按已完成求值步统计的既定语义，改为建议写清定义而非强推事务缓冲改写。
- **附加行号核验修正**：同步修正原建议 #4（现 S-3）中 `commands.cpp` 的 usage 行号为 `371-372, 382-384`。
- **临时文件清理**：本报告定稿后已通过 `python3` `pathlib.Path.unlink()` 清除 `phase2/reviews/review-r1.gpt-suggestions.md`。
