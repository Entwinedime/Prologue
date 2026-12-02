# Phase 2 独立审查报告 — Round 2（定稿）

- **审查对象**：分支 `physics-modeling-and-modernization` 工作树（相对基线 `HEAD = a120f95`），覆盖 Closure A 全部 16 个现代文件（`src/shared/`、`src/engine/core/performance/`、`src/python/prologue/host/performance/`，含 `tests.cpp`，合计 3,471 行）、最小外部构建与调用方适配，以及 `data/physics-probing/phase2/` 三层实证产物。
- **审查基准**：`AGENTS.md`、`.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`、`outline.md`、`swarm-workflow.md`（§4.1 & §4.2）、`phases/phase-2-performance-layer-closure.md`、`phase1/report.md`、`phase2/plan.md` 及定稿 `phase2/reviews/review-r1.md`。
- **定稿状态**：Step 7 定稿（`p2-rev-merge-gemini-r2` 已对照源码、基线 `a120f95`、Phase 1/2 数据与只读隔离容器复现逐条独立核验 `review-r2.gpt-suggestions.md`、择优合入并已删除临时建议稿），作为 Round 2 唯一权威审查报告。

---

## 1. 总体结论（Overall Verdict）

**`REDO`**

### Round 1 闭环与核心工程评估
Round 1 确认的 **9 项 Must Fix（`MF-1`–`MF-9`）已全部逐项闭环**，并顺带吸收了 Round 1 的 3 项非阻塞建议（`S-1`、`S-3`、`S-4`），核心架构与现代化质量完全立住：
- **单一事实源、纯核零 JSON 与现代工程样板达标**：Closure A 全部 5 个旧文件（`cost_families.json`、`families.hpp.in`、`backends.py`、`models.py`、`registry.py`）已清理；4 个核心 C++ 头文件（`catalog.hpp`、`service_model.hpp`、`work_features.hpp`、`work_costs.hpp`）直接与传递包含 `nlohmann/json` 均为 `0`；GCC 13.3 Release 与 Debug+ASan/UBSan 在 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 下 `0` 警告，`ctest` 100% 通过，`service_model.cpp` 开启 `-ffp-contract=off`；Python 3.11.15 与 3.12.3 导入期非 `.py/.pyc` 打开次数均为 `0`，独立 `pip install --target` 安装态 `load_catalog()` 正常，`ruff check` 零告警。
- **跨语言一致性与三层实证收敛**：5,529 条跨语言查询中，**2,418 条成功求值**（覆盖 `56/72` 个已发布物理模型及多步串行组合）Python↔C++ 逐纳秒 `0` 偏差，另 **3,111 条**双方均返回缺口（C++ 侧 `2,905` 条 `unseen_work`、`206` 条 `outside_sample_ranges`）；Round 1 6 条被误杀线性律全部恢复正斜率（留出中位 `2.96%–12.65%`），8/8 条 pinned `host_transfer` 隔离为 `unknown_pinned`，14/14 条 `embedding` 的 `output_bytes` 回归 `[8192, 33554432]`；4 套重拟合发布库 `bounded_curve` 数量由 `29/76/30/56` 降至 `2/6/4/6`，Round 1 的 6 场宿主抖动阻断点全部转正为 `constant`。
- **盲测封存、高倍外推披露与诚实缺口纪律**：13 份封存（2 份完整预测 `current/long-decode-c1` 与 `shared-topology-c1` 经 `PredictionSeal.read` 验证四类绑定与 `duration_basis == "independent_service_costs"`，其余 11 份 `cost_gap` 封存经 `PredictionSeal.create` 验证输入绑定与精确 `cost-gap.json`）全部通过。`long-decode-c1` 完整跑通（`512/512` token），相对 3 重复无插桩 910B3 真机参考：`median_tpot_ms` `-0.15%`、`tokens_per_second` `+0.38%`、`last_publication_s` `-0.38%`、`p95_ttft_ms` `+4.20%`；同时透明账本如实披露其 `3,831,934` 次求值中有 `713,200` 次外推（含 `641,412` 次常量假设），最大外推倍率 `9.0857×`（来自 `RadixAttention` `host_interval` 的 `batch.max_context_tokens`，`[15, 35] → [64, 318]`）；叠加 `--shared` + `--topology-context` 的 `shared-topology-c1` 实证在线命中 Tier 2 共享 `hccl_allreduce`（`model_ref=18`，`713,492` 次外推，含 `292` 次 `524 KiB` 过渡带记账）。其余 5 场多并发回放（`c4`/`r4`/`r8`）在设备 `VocabParallelEmbedding` `interval=67`（真实物理阶跃：`m=1` 约 `2.8 µs`、`m>=2` 约 `10–15.6 µs`，重复 MAD `2%–7%`，单轴基线 RMS `39%–41%`，折线降 MSE `76%–78%`，观测上界 `97` vs 查询 `272–288`）处诚实中止，符合 `plan.md:287` 反指标绑架底线。

### 触发 `REDO` 的根因摘要（2 项聚焦 Closure A 阻塞项）
Step 6/7 独立交叉复核确认了 **2 项归属 Phase 2（Closure A）唯一所有权的真实阻塞缺陷**，均已在只读隔离容器内以原生二进制与真实产物复现，必须在本闭包收官前定点收口（修复体量极小、无架构返工）：
1. **`MF-10`（外部服务查找丢失 `WorkKind` 回归）**：`CostLibrary::Domain::external` 与 `WorkCosts::external_index` 较基线 `a120f95` 遗漏了 `WorkKind`，导致 `prologue cost-points`（默认 `Strict`）、`CostRequirements.check` 与 `MeasuredWork.uncovered` 将 `transfer` 外部服务在 `collective` / `host` 查询下误判为 `"covered"`（`service_ns=18009`, `missing={}`）；
2. **`MF-11`（Tier 1 `kv_cache_write` 合并 Decode 与 Extend 为单一虚假有效支撑域）**：原建议 `S-1` 经容器反例复核确认为 Tier 1 物理资产的严重错误覆盖承诺——`ascend910b3-shared-costs.json` 模型 `[3]` 对全部 36 条已测 Extend 记录（`128 KiB–2 MiB`，实测中位 `9,570–15,930 ns`）在默认 `Strict` 模式下全部返回 `"covered"` 与 `2,525 ns`（**系统性低估 `73.62%–84.15%`**），且因 `convert_phase1.py:71` 未对 Extend 设任何留出点（`0/36`）而被 `holdout-extrapolation.json` 完全遮蔽。

---

## 2. Round 1 Must Fix 逐项闭环核验（MF-1 – MF-9）

| 编号 | Round 1 阻塞问题 | 实际改动定位 | 独立核验结果与证据 | 闭环状态 |
| :--- | :--- | :--- | :--- | :--- |
| **MF-1** | `solver.py` 在过滤零方差常量轴前硬截断 `[:5]`，系统性丢弃 `batch.attention_pairs` 与后置变化轴 | `src/python/prologue/host/performance/solver.py:284-286` | 先求 `present`，再过滤 `varying`（`lo < hi`）后截断 `[:6]`，无变化轴时以 `axes or present` 保留常量支撑。`check_contracts.py:85-99` 覆盖 6 轴全变化与 5 常量 + 1 变化回归；4 套重拟合库 `batch.attention_pairs` 支撑模型数由 `0` 恢复为 `139 / 267 / 143 / 292`，正斜率模型数为 `7 / 10 / 1 / 7`（`model-selection.json`）。 | **CLOSED** |
| **MF-2** | `solver.py` 仅抽奇下标内部点做单折验证，误杀 6 条 6×–160× 物理线性律 | `src/python/prologue/host/performance/solver.py:168-211`（`_coordinate_folds`、`_cross_loss`、`_prefer_affine`、`_segment_fit`） | 改用至多 6 折按序分层坐标交叉验证，覆盖包含最大载荷端点在内的全跨度坐标。原 6 条被误杀物理模型全部恢复 `affine`，留出中位误差 `2.96%–12.65%`、p95 `8.02%–32.75%`（`holdout-extrapolation.json:1321`）。剩余唯一常量化的 `kv_cache_write` 属目录缺少 `phase` 分区与 Extend 留出缺失，单列为 `MF-11`。 | **CLOSED** |
| **MF-3** | `_curve_improves` 在 `n=2` 时代数退化且缺噪声地板，把平直抖动 `host_interval` 锁成 `bounded_curve` | `src/python/prologue/host/performance/solver.py:43-45, 213-225, 294-305` | 在 `measurements()` 记录训练重复散布 `relative_mad`；`_curve_improves` 要求 `len(gains) >= 3`、`baseline_mse > max(0.15, noise)**2` 且 `mean(gains) > max(0.5 * baseline_mse, stdev(gains)/sqrt(len(gains)))`。4 套库 `bounded_curve` 数量由 `29/76/30/56` 降至 `2/6/4/6`，Round 1 全部 6 场首缺口宿主模型（`1915`/`328`/`1285`/`3`）均恢复 `constant`，`long-decode-c1` 完整跑通，其余 5 场剩余首缺口经核查为真实阶跃的设备 `VocabParallelEmbedding` `interval=67`。 | **CLOSED** |
| **MF-4** | `service_model.cpp` 与 `catalog.py` 在 `Controlled` 模式下未拦负特征输入，产生负倍率绕过 `max_ratio` | `src/engine/core/performance/service_model.cpp:70`；`src/python/prologue/host/performance/catalog.py:249-250`；`tests.cpp:64-66`；`check_contracts.py:118-119` | 两端在锚点与倍率计算前统一拒绝 `!isfinite || value < 0`（C++ 返回 `ModelGapReason::OutOfSupport` 且无 `ratio`，Python 返回 `False`/`None`）。Python 全部 4 种 `ModelForm` 在 `-5.0`、`-0.001`、`NaN`、`±Inf` 下均返回 `None`；C++ 统一经 `coordinate()` 拦截并通过 CTest。 | **CLOSED** |
| **MF-5** | `cost-points --extrapolation controlled` 对传统区间点与外部服务点遗漏 `record_axes=true`，输出 `"axes": []` | `src/engine/core/performance/work_costs.hpp:115-118, 127-128`；`work_costs.cpp:141-172`；`performance_io.cpp:488-489` | `WorkCosts::interval` 与 `WorkCosts::external` 新增 `bool record_axes = false` 并透传至 `evaluate(...)`，`performance_io.cpp` 两处调用均显式传 `true`。实测传统区间点与外部服务点均准确返回带 `model_ref`/`axis`/`observed_range`/`coordinate`/`ratio` 的 `axes` 明细。 | **CLOSED** |
| **MF-6** | `convert_phase1.py` 误标 pinned `host_transfer` 为 `cross_numa`、平方放大 `embedding` `output_bytes`；`reconcile_decode.py` 未披露单唯一行假设 | `data/physics-probing/phase2/convert_phase1.py:123, 177-180`；`reconcile_decode.py:50-52, 136` | `host_transfer` 改为 `residency and all(node >= 0 for node in residency)` 才判 NUMA，全部 8/8 条 pinned 模型均为 `unknown_pinned`；`embedding` 改为 `r["m"] * r["layout"]["shape"][1] * 2`（`m * 8192`），全部 14/14 条模型 `output_bytes` 支撑为 `[8192, 33554432]`；`reconcile_decode.py` 及 `decode-reconciliation.json` 显式声明单唯一行假设。 | **CLOSED** |
| **MF-7** | `fitting.py` 外部 `--primitive-samples` 允许空特征或组内缺轴物理原语静默发布为 `axis_free=true` | `src/python/prologue/host/performance/fitting.py:53-59, 88-90` | 严格收口在 Python 单一外部入口与拟合生产者端：`load_primitive_records` 对非动态物理原语要求至少含 1 条目录驱动轴且不缺 `regime_axis`，`fit_primitive_records` 要求组内共同驱动轴非空（否则抛 `ValueError`），C++ 下游保持零兄弟猜忌防御。4 类残缺原语反例全部拒绝。 | **CLOSED** |
| **MF-8** | `--topology-context` 携带图内 `work_index` `annotations` 跨 worker/action 复用，会静默改写其他工作耗时 | `src/engine/core/performance/work_features.hpp:34-37`；`work_features.cpp:154-156`；`performance_io.cpp:358` | 从 `DomainContext` 与 `describe_work` 移除 `annotations`（仅留 `attributes` 与 `topology_links`），`read_domain_context` 边界明确拒绝含 `"annotations"` 的上下文文件。实测 `work-identities` 与 `work-costs` 传入含 `annotations` 的上下文均退出 `1` 并报错。 | **CLOSED** |
| **MF-9** | `compare_predictions.py` 封存校验仅核对结果哈希且缺失 `complete` 分支与动态排名/敏感性计算 | `data/physics-probing/phase2/compare_predictions.py:15-121` | 读取 `reference-analysis.json` 前，对全部 12 份封存分别按完成/缺口调用 `PredictionSeal.read`（含 `duration_basis == "independent_service_costs"`）与 `PredictionSeal.create` 核验全部绑定；补齐 `complete` 指标偏差、跨并发/跨配置排名及动态 `sensitivity` 分支。 | **CLOSED** |

---

## 3. Must Fix（阻塞项，共 2 项）

### MF-10：外部服务索引与查找丢失 `WorkKind`，导致严格查询与回采资格检查跨类型误报覆盖
- **具体文件与行号**：
  - `src/engine/core/performance/work_costs.hpp:37, 126`（`CostLibrary::Domain::external` 与 `WorkCosts::external_index`）
  - `src/engine/core/performance/performance_io.cpp:311-314, 479, 487-488`（外部定义解码与 `cost-points` 路由）
  - `src/engine/core/performance/work_costs.cpp:81-86, 150-172`（`external_index`、`interval` 与 `external`）
  - 基线参照：`a120f95:src/engine/core/performance/work_costs.cpp:96, 132, 146-152, 186, 191, 244`
  - 关联消费方：`src/python/prologue/host/performance/requirements.py:172-203, 288-297`（`CostRequirements.check` 与 `MeasuredWork.uncovered`）
- **真实触发路径与实测反例**：
  - 基线 `a120f95` 在 `external_` 中将外部服务存储为 `identity -> {index, WorkKind}`，并在 `external_index(identity, kind)` 中严格区分 `WorkKind`。Phase 2 重写后，`performance_io.cpp:312` 仅把 `transport_identity(*external)` 存入 `std::map<std::string, std::size_t>`，彻底丢弃了 `definition["work"][0]["kind"]`；`WorkCosts::external(identity, kind, ...)` 与 `WorkCosts::interval(...)` 虽然接收 `WorkKind kind`，但 `external_index(identity)` 完全忽略 `kind`（`kind` 仅用于缺口时选择 `residual_primitive(kind)`）。
  - **隔离容器实测复现（原生 `build/phase2/release/prologue` + `CostRequirements`）**：取 `data/physics-probing/phase2/libraries/qwen8-tp2/release/performance/costs.json` 的 `domains[0]` 及 `definitions[0]`（`external`: `local_copy` / `torch.Tensor.to` / `aclrtMemcpy` / `host_to_device`，原 `work: [{"kind": "transfer"}]`），构造 `[0, 0, {"phase": "", "axes": {"transfer.bytes": 64}}]` 查询，仅将 `work[0].kind` 改为 `"collective"` 或 `"host"`：
    - `prologue cost-points --bindings`（默认 `Strict`）对 `transfer`、`collective`、`host` 三种类型全部退出 `0`，并均返回 `[{"status": "covered", "service_ns": 18009, "model_bindings": 0}]`；
    - `CostRequirements.gap` + `CostRequirements.check` 对三种类型均返回 `counts={'covered': 1}, missing={}`。
- **影响范围**：Closure A 拥有并定型交付给后续全部阶段的 `CostLibrary` / `WorkCosts` 外部服务契约，直接影响 `prologue cost-points`、`CostRequirements.check`、`MeasuredWork.uncovered` 的严格覆盖与回采资格判定（`plan.md:75, 150, 229-232`），以及 `WorkCosts::interval` 对搬运/集合外部 peer 模型的类型隔离。
- **归属生产者**：`src/engine/core/performance/{work_costs.hpp,work_costs.cpp,performance_io.cpp}`（核心数据结构与解码边）。
- **最小修复边界（结构化修复，零防御膨胀）**：
  1. 在 `CostLibrary::Domain::external` 中将键直接结构化为 `(identity, WorkKind)`（如 `std::map<std::pair<std::string, WorkKind>, std::size_t, std::less<>>`），在 `performance_io.cpp:311-314` 解码 `work[0]["kind"]` 一并入表，并将 `WorkCosts::external_index(std::string_view identity, WorkKind kind)` 统一用于 `WorkCosts::external` 与 `WorkCosts::interval` 的 `Transfer`/`Collective` 外部查表（错配自然返回 `unseen_work` 缺口，不堆砌冗余运行时防御分支）。
  2. 在 `src/engine/core/performance/tests.cpp` 与 `data/physics-probing/phase2/check_contracts.py` 补一条外部定义同身份匹配/错配 `WorkKind` 回归用例（确认 `transfer` 模型在 `transfer` 下命中、在 `collective`/`host` 下返回缺口）。

### MF-11：Tier 1 `kv_cache_write` 将 Decode 与 Extend 合并为单一有效支撑域，在默认 `Strict` 下对全部 Extend 观测静默低估 `73.6%–84.2%`
- **具体文件与行号**：
  - `src/shared/performance_catalog.json:134-145`（`kv_cache_write` 的 `partition_keys` 缺少 `phase`）
  - `data/physics-probing/phase2/convert_phase1.py:68-71`（仅把 `phase` 写入 `provenance`，且 `train = r["b"] != 8` 导致 Extend 留出样本数为 `0`）
  - `data/physics-probing/phase2/reconcile_decode.py:49`（Decode 对账查询分区同步携带 `phase`）
  - 关联实证：`data/physics-probing/phase2/ascend910b3-shared-costs.json`（`hardware_global[3]`）、`data/physics-probing/phase2/holdout-extrapolation.json:10, 28, 1003-1029`、`data/physics-probing/phase1/raw/r2-attention/rank-0.jsonl:203, 241`、`data/physics-probing/phase1/scripts/compute.py:466-496`
- **真实触发路径与实测反例**：
  - `r2-attention/rank-0.jsonl` 明确按 `phase` 采集了两组物理耗时完全分离的冷测 `kv_write`：Decode（`96` 行，`q=1`，`b ∈ {1,2,4,8}`，`write_bytes ∈ [512 B, 16 KiB]`，中位 **`2,050–2,785 ns`**）与 Extend（`36` 行，`q=256`，`b ∈ {1,2,4}`，`write_bytes ∈ [128 KiB, 2 MiB]`，中位 **`9,570–15,930 ns`**，其中第 241 行 `131,072 B` 实测 `9,570 ns`，第 203 行 `1,048,576 B` 实测 `15,930 ns`）。
  - 由于 `performance_catalog.json:140-144` 未把 `phase` 列入 `partition_keys`，`fitting.py:79-99` 将两组跨度 5× 的不同机制混拟为一条 `ConstantModel(2525.4 ns, observed_support=[512, 2097152])`；同时 `convert_phase1.py:71` 的 `train = r["b"] != 8` 使全部 36 条 Extend（无 `b=8`）全部落入训练集、`0` 条进入留出集，`holdout-extrapolation.json` 仅报告 Decode 留出误差 `7.85%`，完全遮蔽了 Extend 的灾难性失配。
  - **隔离容器实测复现**：用 `build/phase2/release/prologue cost-points --bindings`（默认 `Strict`）对 `primitive-samples.json` 全部 `36` 条 Extend `kv_cache_write` 记录查询 `ascend910b3-shared-costs.json`，**36/36 条全部返回 `status="covered"`, `model_bindings=3`, `service_ns=2525`**，相对实测各行中位 `9,570–15,930 ns` **系统性低估 `73.62%–84.15%`**；且 Decode 上界 `8 KiB` 与 Extend 下界 `128 KiB` 之间整段未测空带也被静默宣告为 `Strict` 域内覆盖。
- **影响范围**：Phase 2（Closure A）是全仓唯一拥有 `src/shared/performance_catalog.json` 与冻结 Tier 1 共享硬件原语库 `ascend910b3-shared-costs.json` 的阶段；发布一条在已测工作机制上静默承诺 `Strict` 覆盖却低估 `74%–84%` 的 Tier 1 模型，直接违背 `AGENTS.md` §1 & §3 与 `plan.md:143-147, 262-267`。
- **归属生产者**：`src/shared/performance_catalog.json`、`data/physics-probing/phase2/convert_phase1.py` 与 `data/physics-probing/phase2/reconcile_decode.py`（注：无需改动 `solver.py`，只读验证确认拆分 `phase` 后现有 `solver.py` 即可在 Decode 恢复正斜率 `AffineModel(2080 ns + 0.0411 ns/B, [512, 8192])`，在 Extend 正确隔离 `[131 KiB, 2 MiB]` 机制）。
- **最小修复边界**：
  1. 在 `src/shared/performance_catalog.json:140-144` 为 `kv_cache_write` 的 `partition_keys` 加入 `"phase"`（`["hardware", "dtype", "page_size", "phase"]`），重编译重新生成 `catalog.hpp`；
  2. 更新 `data/physics-probing/phase2/convert_phase1.py:68-71` 将 `"phase": r["phase"]` 写入分区，并在拟合前为 Extend 冻结诚实的留出切分（例如与 `communication()`/`host_transfers()` 同口径按有序 `write_bytes` 奇偶下标留出，或如实说明 Extend 随 `b=2` vs `b=4` 核切换的散布/留缺口边界，**严禁**看留出残差调参或挑切分）；同步更新 `reconcile_decode.py:49` 传入 `"phase": "decode"`；
  3. 重建 `build/phase2/release/prologue`（含 Release/Debug+ASan/UBSan/CTest/零 JSON 头检查），重新产出 `primitive-samples.json`、`ascend910b3-shared-costs.json`、`holdout-extrapolation.json`、`decode-reconciliation.json`、`physical-parity.json`（含验证 `kv_cache_write` Decode/Extend 各自严格覆盖与未测空带不再误覆盖）、`qwen8-tp2/shared-release` 及 `shared-topology-c1`；由于 C++ 二进制变更会更新 `seal_predictions.py:27` 的 `engine_sha256`，同步刷新 `current` 6 场回放与全部封存校验（`seal_predictions.py` + `compare_predictions.py`），确保 13 份封存与最终二进制哈希严格一致。

---

## 4. Suggestions（非阻塞改进建议，共 3 项）

1. **高 EP 规模下 `>6` 变化轴残余集合通信的候选轴排序与 Phase 5 `ep_alltoall` 坐标/观测域对齐（`src/python/prologue/host/performance/fitting.py:285-287`、`solver.py:285`、`work_features.cpp:193-216`、`convert_phase1.py:147-154`）**：
   - **实测事实**：`qwen8-tp2`、`qwen8-tp4`、`mistral7-tp2` 全库最大变化轴数均为 `6`（`0` 超限），但 `qwen30-tp4-ep4` 有 `78` 个多 peer 残余模型含 `8–12` 条变化轴（按字典序截断 `[:6]` 会固定丢弃排后的 `collective.peer.3.*`）。同时核实：当前物理库唯一的 `ep_alltoall` 模型（`ascend910b3-shared-costs.json` `topology_link[0]`）为 `backend="hccl_a2a"` + `observation_scope="group_slowest"`（`peak_remote_send/recv_rows` 取全组各 rank 远端总行数的最大值），而 `describe_work`（`work_features.cpp:193-216`）产出 `hccl_a2a/rank_local`（`peak` 取本 rank 对单 peer 的最大行数），且 `qwen30-tp4-ep4` 运行的是 DeepEP 融合路径而非 `hccl_a2a`。
   - **建议**：Phase 5 对接高 EP 通信前须先对齐目标 `backend`（DeepEP vs `hccl_a2a`）与 `observation_scope` 的峰值行坐标定义并匹配相应观测；若仍保留高 EP 残余通信拟合，可在 `len(varying) > 6` 时按与耗时的相关性保留前 6 轴。
2. **代码生成表改用 `std::array`（延续 Round 1 S-2，`src/shared/generate_catalog_header.py:37, 76, 80`）**：
   - 当前生成的 `k...Keys[]`、`kPrimitives[]`、`kDtypeBytes[]` 仍为 C 数组，后续清理时可改为 `std::array<T, N>` 以完全贴合 `modern-cpp/SKILL.md`（对当前构建与零警告无影响）。
3. **向 Phase 5 明确交接 5 场多并发回放首缺口（`VocabParallelEmbedding` `interval=67`）的前置条件**：
   - 当前 5 场未完成回放均停在旧未标注残余区间 `VocabParallelEmbedding` `interval=67`（观测上界 `97` vs 查询 `272–288`）。将 `VocabParallelEmbedding` 列为 Phase 5 原生原语标注的高优先级目标，但需明确其落地与后续全量打通取决于四项待验前提：① 为 `GraphWork`（`src/engine/core/graph/graph.hpp:64-71`）与 `describe_work`（`work_features.cpp:154-238`）接入原生原语标注通道；② `embedding` 为 Tier 3 `config_private`（`performance_catalog.json:323-335`），`--shared` 仅导入 Tier 1/2（`fitting.py:142-152`、`shared-release` 当前无独立 `embedding` 模型），须随各配置 release 同步发布对应私有分区；③ 补齐 Mistral 等未入库配置的 `embedding` 观测（当前 `convert_phase1.py:124` 留出 Mistral，`decode-reconciliation.json:113-140` 记 `510` 次缺口）；④ 验真实际 `row_bytes` 统计与融合边界，并检验 `interval=67` 之后是否暴露其他新缺口。

---

## 5. 验证复核摘要（Verification Summary）

本轮审查（Step 5）与定稿合并复核（Step 7）全部在只读仓库挂载（`-v /home/prologue:/repo:ro`）与 `--runtime runc --network none` 隔离容器内独立执行，未修改任何受控源码、计划或数据文件：

| 验证维度 | 复核方式与环境 | 实测结果 |
| :--- | :--- | :--- |
| **C++23 Release 严格构建与 `-ffp-contract=off`** | `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`，GCC 13.3.0）独立目录全量构建 5 目标 + `ctest` + 核查 `compile_commands.json` | **PASS** — `0` 错误，`0` 警告，`1/1 prologue_performance_tests Passed (0.00s)`；`service_model.cpp` 启用 `-ffp-contract=off` |
| **Debug + ASan/UBSan + 根 CTest** | 同隔离容器 `-DCMAKE_BUILD_TYPE=Debug -fsanitize=address,undefined -fno-omit-frame-pointer` 构建并运行 `ctest --output-on-failure` | **PASS** — `0` 错误，`0` 警告，`1/1 prologue_performance_tests Passed (0.09s)` |
| **核心头直接与传递零 JSON 门禁** | 同隔离容器对 `core/performance/{catalog,service_model,work_features,work_costs}.hpp` 执行 `g++ -std=c++23 -x c++ -E -H` 检索 `nlohmann` | **PASS** — 4 个核心头文件对 `nlohmann/json` 的直接与传递包含数均为 **`0`** |
| **Ruff 静态检查** | `/root/.local/bin/ruff check --no-cache /home/prologue/src /home/prologue/example` | **PASS** — `All checks passed!` |
| **Python 3.11 / 3.12 兼容、导入零磁盘 I/O 与安装态 `load_catalog()`** | 在 `prologue-control:stage2-qualified-hooks`（Python 3.11.15）与 `prologue-modeling:ubuntu24.04`（Python 3.12.3）拦截 `builtins.open`/`io.open` 导入性能层与 CLI，3.11 下 `py_compile` 全部改动文件并独立 `pip install --target` 验 `load_catalog()` | **PASS** — 3.11.15 与 3.12.3 导入期非 `.py/.pyc` 打开次数均为 **`0`**；安装态 `load_catalog()` 正常定位 `share/prologue/performance_catalog.json`（`v2`, `18` 原语） |
| **Python↔C++ 一致性与边界反例（含 MF-10 复现）** | 隔离容器重核 `physical-parity.json` 覆盖的 7 组查询及 MF-4/5/7/8/10 边界反例 | **部分 FAIL（确认 `MF-10`）** — `5,529` 条跨语言查询中 **`2,418` 条成功求值**（覆盖 `56/72` 个已发布模型）逐纳秒 **`0` 偏差**，`3,111` 条双方均返回缺口（C++ 侧 `2,905` 条 `unseen_work`、`206` 条 `outside_sample_ranges`；`check_physical_parity.py:83-85` 缺口分支仅断言 `service_ns is None`）；MF-4/5/7/8 全部通过；但实测 `qwen8-tp2` `local_copy`（`transfer`）在 `cost-points --bindings`（`Strict`）与 `CostRequirements.check` 中被 `collective`/`host` 误判 `covered`（`18009 ns`），确认 **`MF-10`** |
| **Phase 1 物理库、留出/外推与 Decode 对账（含 MF-11 复现）** | 隔离容器独立核查 `ascend910b3-shared-costs.json`、`holdout-extrapolation.json`、`decode-reconciliation.json`、`real-graphs/*/summary.json` 并原生重跑 36 条 Extend `kv_cache_write` 查询 | **部分 FAIL（确认 `MF-11`）** — Round 1 6 条物理斜率全部恢复（留出中位 `2.96%–12.65%`）；8/8 pinned `host_transfer` 为 `unknown_pinned`；14/14 `embedding` 为 `[8192, 33554432]`；冷 D2D `1271.98 GB/s`；MoE TP4 `66/66` 下界外推；CANN `page16` Extend 与 `deepep` 返回 `unseen_work`；4 配置真实观测图 rank 0/1 共享同一 Tier 2 模型；3 场 Qwen Decode 非 FA3 覆盖 `510/510`（`10.78–11.32 ms` vs 实测 `11.31–12.21 ms`），Mistral `embedding` 缺口 `510`；但 `kv_cache_write` 对全部 `36/36` 条 Extend 观测在 `Strict` 下返回 `covered`、`2525 ns`（低估 **`73.62%–84.15%`**）且 Extend 留出为 `0`，确认 **`MF-11`** |
| **多入口策略、`serve-batch` 清零、13 份封存与端到端自主仿真** | 隔离容器核查 `serving-policy/`、`model-selection.json`、`end-to-end-verification.json`、`shared-online-verification.json` 及全部 **13 份封存** | **PASS（待 Round 3 重编译后刷新 `engine_sha256` 封存）** — 2 份完整封存（`current/long-decode-c1`、`shared-topology-c1`）通过 `PredictionSeal.read` 且 `duration_basis == "independent_service_costs"`，11 份 `cost_gap` 封存通过 `PredictionSeal.create` 绑定核验；`serve-batch` 连续作业清零一致（`work_queries=11480, extrapolated=2`）；`long-decode-c1` 完整跑通（`median_tpot -0.15%`、`tps +0.38%`、`last_pub -0.38%`、`p95_ttft +4.20%`；同时披露 `3,831,934` 求值中 `713,200` 外推、`641,412` 常量假设、最大 `9.0857×` 来自 `RadixAttention` `host_interval` `batch.max_context_tokens`）；`shared-topology-c1` 实证在线命中 `hccl_allreduce` `model_ref=18`（`713,492` 外推、含 `292` 次过渡带）；其余 5 场在真实阶跃 `VocabParallelEmbedding` `interval=67`（`272–288 > 97`）诚实停机 |
| **变更边界与仓内卫生** | 核查 `git status --short`、`git diff --name-status a120f95` | **PASS** — `git diff --name-status a120f95` 共 40 条跟踪路径，含 **39 个工程文件**（34 M + 5 D）与 **1 个 Step 3 已定稿的 `phase2/plan.md`**（Round 2 实现未改）；untracked 含 **7 个新增工程文件**及 Round 1/2 审查文档；未触碰 `.personal/`、`docs/note.md` 或 `data/deprecated/` |

---

## 6. Step 7 独立核验与定稿合并摘要（`p2-rev-merge-gemini-r2`）

经逐条对照源码、基线 `a120f95`、Phase 1/2 原始与派生数据、隔离容器原生二进制复现及 `AGENTS.md` / `swarm-workflow.md` §4.1 & §4.2，对 `review-r2.gpt-suggestions.md` 全部 **7 项建议**（2 项建议新增阻塞 + 5 项非阻塞精修）的独立核验与处置如下（**吸收 7 项，舍弃 0 项**，同时对 2 项阻塞施加极简结构化与反调参护栏）：

1. **建议新增阻塞 `MF-10` → 核验确认并吸收为 `MF-10`（施加结构化去膨胀护栏）**：
   - 独立复查 `a120f95:work_costs.cpp:96,132,146-152` 与当前 `performance_io.cpp:311-314` / `work_costs.{hpp,cpp}`，并在隔离容器内同时复现 `prologue cost-points --bindings` 与 `CostRequirements.gap/check`（`transfer` 外部模型在 `collective`/`host` 查询下均返回 `covered / 18009 ns`）。确认为 Closure A 真实行为回归；明确限定用类型化 `(identity, WorkKind)` 查表键结构化收口，不添加冗余防御代码。
2. **建议新增阻塞 `MF-11` → 核验确认并吸收为 `MF-11`（由原 `S-1` 升级，施加反挑切分护栏）**：
   - 独立在隔离容器以原生 `cost-points`（`Strict`）查询全部 36 条 Extend `kv_cache_write`，确认 36/36 条均被宣告 `covered`（`2525 ns`）且相对实测 `9,570–15,930 ns` 低估 `73.62%–84.15%`，且 `convert_phase1.py:71` 导致 Extend 留出为 `0`。同时只读验证了仅改 `piecewise_affine(regime="write_bytes")` 仍会将 `131 KiB` 并入 Decode 段，而按 `phase` 分区可直接让现有 `solver.py` 在 Decode 恢复正斜率并彻底隔离 Extend 机制。因 Phase 2 是 `src/shared/performance_catalog.json` 与 `ascend910b3-shared-costs.json` 的唯一责任闭包，升级为 Must Fix 并明确禁止看留出残差挑切分或调参，同时注明因二进制变更须同步刷新 `current` 封存中的 `engine_sha256`。
3. **非阻塞建议 #1 → 吸收进 §1 与 §5**：独立复核确认 `5,529 = 2,418` 成功逐纳秒一致 + `3,111` 双方缺口（`2,905 unseen_work` + `206 outside_sample_ranges`），以及 13 份封存由 2 份完整预测（含 `independent_service_costs`）与 11 份 `cost_gap` 封存组成。
4. **非阻塞建议 #2 → 吸收并精修 `S-3`（原 `S-4`）**：核实 `embedding` 为 Tier 3 私有、`--shared` 仅导 Tier 1/2、`shared-release` 无 `embedding` 原语、Mistral 留出缺口 `510` 与 `GraphWork` 尚无原语字段，收窄 Phase 5 交接表述为四项待验前提而非“即可打通全量”。
5. **非阻塞建议 #3 → 吸收并精修 `S-1`（原 `S-2`）**：核实 `ascend910b3-shared-costs.json` 唯一 `ep_alltoall` 为 `hccl_a2a/group_slowest` 而 `describe_work` 产出 `hccl_a2a/rank_local` 且峰值行语义不同，同时 `qwen30-tp4-ep4` 走 DeepEP，收窄高 EP 交接预期。
6. **非阻塞建议 #4 → 吸收进 §1 与 §5**：按 `plan.md:285-287` 在 `long-decode-c1` 误差旁补充完整高倍外推账本（`713,200 / 3,831,934`、`641,412` 常量假设、`9.0857×` 来自 `RadixAttention` `host_interval` `batch.max_context_tokens`）及 `shared-topology-c1` 的 `713,492` 外推 / `292` 过渡带数据。
7. **非阻塞建议 #5 → 吸收进 §5**：核实 `git diff --name-status a120f95` 为 `39` 个工程文件 + `1` 个 Step 3 定稿 `phase2/plan.md`，精准区分基线差异与评审文档。
- **临时文件清理**：本报告定稿后已通过 `python3` `pathlib.Path.unlink()` 清除 `phase2/reviews/review-r2.gpt-suggestions.md`。
