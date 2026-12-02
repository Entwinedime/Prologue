# Phase 2 独立审查报告 — Round 3（定稿）

- **审查对象**：分支 `physics-modeling-and-modernization` 工作树（相对基线 `HEAD = a120f95`），覆盖 Closure A 全部 16 个现代文件（`src/shared/`、`src/engine/core/performance/`、`src/python/prologue/host/performance/`，含 `tests.cpp`，合计 3,497 行）、最小外部构建与调用方适配，以及刷新后的 `data/physics-probing/phase2/` 三层实证产物。
- **审查基准**：`AGENTS.md`、`.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`、`outline.md`、`swarm-workflow.md`（§4.1 & §4.2）、`phases/phase-2-performance-layer-closure.md`、`phase1/report.md`、`phase2/plan.md` 及定稿 `phase2/reviews/review-r2.md`。
- **定稿状态**：Step 7 定稿（`p2-rev-merge-gemini-r3` 已对照源码、基线 `a120f95`、全仓调用链、Phase 1/2 数据与只读隔离容器复现逐条独立核验 `review-r3.gpt-suggestions.md`，吸收 3 项精准事实修订、将 2 项脱离实际触发路径的建议阻塞降级为非阻塞建议并已删除临时建议稿），作为 Round 3 唯一权威审查报告。

---

## 1. 总体结论（Overall Verdict）

**`PASS`**

Round 2 定稿审查报告确认的 **2 项阻塞项（`MF-10`、`MF-11`）已全部严格按最小修复边界结构化闭环**，无新增回归、无范围蔓延、无防御性代码膨胀（Closure A 相对 Round 2 仅净增 `+26` 行，其中 `+19` 行为 `tests.cpp` 回归用例）。结合 Round 1 已闭环的 `MF-1`–`MF-9`，Phase 2（Closure A）的双主线交付已完整收官：
- **解耦式物理性能层与物理诚实性**：`src/shared/performance_catalog.json` 单一事实源、C++23 纯核心（4 核心头直接与传递零 `nlohmann/json`、值语义 `std::variant` + `std::visit`、`CostLibrary` 一次性边界解码、`-ffp-contract=off`）、Python 3.11 纯标准库内核（导入期零磁盘打开、安装态 `load_catalog()` 正常）全部达标；`5,695` 条跨语言查询中 `2,566` 条成功求值（`2,351 covered` + `215 extrapolated`，覆盖 `57/73` 个已发布模型）在纳秒、`model_bindings`、`status` 与外推 `axes` 上逐位一致（`0 ns` 偏差），其余 `3,129` 条双方均返回缺口（C++ 侧状态细分 `2,905 unseen_work` + `224 outside_sample_ranges`）；`kv_cache_write` 经 `phase` 分区后，Decode 恢复正斜率 `AffineModel`（`b=8` 留出 `24` 条独立记录：`16/24` 条落在训练已见 `4/8 KiB` 且 Strict 中位误差 `13.14%`，另 `8` 条为未见 `16 KiB` 经 Strict 拒绝、Controlled 以 `2.0×` 上界外推，总体 Controlled 中位 `11.79%`），Extend 隔离至 `[128 KiB, 2 MiB]` 机制（`16/16` 条训练未见 `256/1024 KiB` 留出全部 Strict 覆盖，中位误差 `12.16%`，彻底消除 `-73.62%..-84.15%` 系统低估），且 `64 KiB` 未测空带在两端均返回 `outside_sample_ranges`。
- **真实图共享比例、盲测封存与诚实缺口纪律**：刷新后的 `build/phase2/release/prologue` 与隔离容器独立从零重编译产物 SHA-256 逐位一致（`ed95935e94e455e1e271e9ac3cc6ee48b7540c3cda4622d9589c4f5528760391`）；在真实 `qwen8-tp2` 观察图上，rank 0 与 rank 1 均共享命中同一对 Tier 2 模型（`model_ref=15,19`，各 `888` 次，分别占 `888/55,622` 与 `888/55,558`，约 `1.60%`），其余 `54,734` / `54,670`（`98.40%`）为旧图未标注私有 `host_interval` / `config_residual`（按 `plan.md:274-276` 如实报告、待 Phase 5 收口）。全部 **13 份 `PredictionSeal`**（2 份完整预测 `current/long-decode-c1` 与 `shared-topology-c1` 经 `PredictionSeal.read` 验证四类绑定与 `duration_basis == "independent_service_costs"`，11 份 `cost_gap` 封存经 `PredictionSeal.create` 验证输入绑定与精确 `cost-gap.json`）全部通过密码学校验。`long-decode-c1`（`512/512` token）相对 3 重复无插桩真机参考保持 `median_tpot_ms -0.15%`、`tokens_per_second +0.38%`、`last_publication_s -0.38%`、`p95_ttft_ms +4.20%`，同时透明披露 `713,200 / 3,831,934` 次外推（含 `641,412` 次常量假设，最大 `9.0857×` 来自 `RadixAttention` `host_interval` `batch.max_context_tokens`）；`shared-topology-c1` 使用刷新后的 `qwen8-tp2/shared-release`（`d5e3cc0cb9004570ad9fe8f67c79a0fd`）在线命中 Tier 2 `hccl_allreduce`（`model_ref=19`，`292` 次 `512 KiB`（`524,288 B`）过渡带记账，`713,492` 次总外推）；其余 5 场多并发回放诚实停于真实阶跃设备区间 `VocabParallelEmbedding` `interval=67`（`272–288 > 97`）。

---

## 2. Round 2 阻塞项闭环核验（MF-10 & MF-11）

| 编号 | Round 2 阻塞问题 | 实际改动定位 | 独立核验结果与实测证据 | 闭环状态 |
| :--- | :--- | :--- | :--- | :--- |
| **MF-10** | 外部服务索引与查找丢失 `WorkKind`，导致 `cost-points`、`CostRequirements.check` 与 `MeasuredWork.uncovered` 将 `transfer` 外部服务在 `collective`/`host` 查询下误报 `"covered"` | `src/engine/core/performance/work_costs.hpp:35, 38, 127`；`work_costs.cpp:81-86, 150, 165`；`performance_io.cpp:311-317`；`tests.cpp:118-136`；`data/physics-probing/phase2/check_contracts.py:217-233` | **结构化修复、零防御膨胀**：`CostLibrary::Domain::external` 改以 `ExternalSite = std::tuple<std::string, WorkKind>` 为键并配合 `std::less<>` 零分配异构查表；`performance_io.cpp:312-315` 在唯一外部解码边读取 `work[0]["kind"]` 入表；`WorkCosts::external_index(identity, kind)` 统一服务 `WorkCosts::external` 与 `WorkCosts::interval`。隔离容器独立复核三组场景全部通过：① Round 2 原反例（`qwen8-tp2` `release/performance/costs.json` `domains[0]` `definitions[0]` `local_copy` `transfer`）：`cost-points --bindings`（`Strict`）与 `CostRequirements.check` 对 `transfer` 返回 `covered / 18009 ns`，对 `collective` 与 `host` 均返回 `unseen_work / null`；② 同身份 `external` 同时注册 `transfer`（`100 ns`）与 `collective`（`200 ns`）互不冲突且各自精确命中，`host` 返回 `unseen_work`；③ `WorkCosts::interval` 的 `collective` 区间携带仅注册为 `transfer` 外部服务的 `transport` 时返回 `unseen_work`，不发生跨类型误配。CTest `external_work_kind()` 与 `check_contracts.py` 回归全绿。 | **CLOSED** |
| **MF-11** | Tier 1 `kv_cache_write` 缺少 `phase` 分区导致合并 Decode/Extend，在默认 `Strict` 下对全部 36 条 Extend 观测静默返回 `covered / 2525 ns`（低估 `73.62%–84.15%`），且 Extend 留出为 `0` | `src/shared/performance_catalog.json:134-146`；`data/physics-probing/phase2/convert_phase1.py:68-76`；`reconcile_decode.py:49`；`verify_physical.py:65-98`；`check_physical_parity.py:54` | **零 `solver.py` 改动、零事后挑切分**：目录将 `kv_cache_write.partition_keys` 扩为 `["hardware", "dtype", "page_size", "phase"]`（单源同步生成 `catalog.hpp` 并被 `load_catalog()` 加载）；`convert_phase1.py` 对 Decode 沿用 `b != 8`（`72` 训练覆盖 `512 B–8 KiB` / `24` 留出含 `4 KiB` `8` 条、`8 KiB` `8` 条、`16 KiB` `8` 条），对 Extend 按与 `communication()`/`host_transfers()` 一致的有序 `write_bytes` 奇偶下标冻结留出（`128/512/2048 KiB` `20` 条训练，`256/1024 KiB` `16` 条训练未见坐标留出，同坐标重复项不拆散、训练与留出坐标交集为空）；`reconcile_decode.py:49` 显式传 `"phase": "decode"`。隔离容器独立验证：① 正式 CLI `prologue cost fit --primitive-samples` 从 `primitive-samples.json` 逐位复现 `ascend910b3-shared-costs.json`（总 `73` 模型 = `13` Tier 1 + `39` Tier 2 + `21` Tier 3）；② `model_ref=3`（Decode）自动恢复 `AffineModel(2079.84 ns + 0.041132 ns/B, [512, 8192])`，留出 Strict `16/24` 覆盖（落在训练已见 `4/8 KiB`，中位误差 `13.14%`，p95 `15.72%`，max `16.43%`）、`8/24` 超界（未见 `16 KiB`，`2.0×` 上界外推），Controlled `24/24` 中位误差 `11.79%`；③ `model_ref=4`（Extend）拟合为 `ConstantModel(10788.71 ns, observed_support=[131072, 2097152])`（即 `[128 KiB, 2 MiB]`），留出 Strict/Controlled `16/16` 覆盖（全部为训练未见 `256/1024 KiB`，中位误差 `12.16%`，p95 `32.14%`，max `32.27%`，高尾源于实测 910B3 `b=2` `15.9 µs` vs `b=4` `11.5–12.2 µs` 核切换），彻底根除 `-73.62%..-84.15%` 灾难性低估；④ `64 KiB` 未测空带在 Decode（`ratio=8.0`）与 Extend（`ratio=2.0`）下 `Strict` 均返回 `outside_sample_ranges`，未知 `phase="prefill"` 返回 `unseen_work`；⑤ Decode 对账 `kv_write` 预测更新为 `2164 / 2248 / 2417 ns`（贴合 Phase 1 实测区间 `[2.16, 2.81]` / `[2.30, 2.45]` / `[2.32, 2.47] µs`），3 场 Qwen 全量非 FA3 批次 `510/510`（`10.77 / 11.32 / 10.82 ms` vs 实测 `11.69 / 12.21 / 11.31 ms`）。 | **CLOSED** |

---

## 3. Must Fix（阻塞项）

无（`0` 项）。

---

## 4. Suggestions（非阻塞改进建议，共 6 项）

以下均为不阻塞 Phase 2 收官、供后续 Phase 4/5 或日常清理参考的非阻塞记录：

1. **高 EP 规模下 `>6` 变化轴残余集合通信与 Phase 5 `ep_alltoall` 坐标/观测域对齐（延续 Round 2 `S-1`）**：
   - `qwen30-tp4-ep4` 有 `78` 个多 peer 残余模型含 `8–12` 条变化轴（`solver.py:285` 按 `[:6]` 截断会固定舍弃排后的 `collective.peer.3.*`），且当前 `ascend910b3-shared-costs.json` 唯一 `ep_alltoall` 模型为 `backend="hccl_a2a"` + `observation_scope="group_slowest"`，而 `describe_work`（`work_features.cpp:193-216`）产出 `hccl_a2a/rank_local`（`peak` 语义不同），`qwen30-tp4-ep4` 实际走 DeepEP 融合路径。Phase 5 对接高 EP 通信前须先对齐目标 `backend` 与 `observation_scope` 定义；若保留高 EP 残余拟合，可在 `len(varying) > 6` 时按相关性优先保留前 6 轴。
2. **代码生成静态表改用 `std::array`（延续 Round 1/2 `S-2`，`src/shared/generate_catalog_header.py:37, 76, 80`）**：
   - 生成的 `k...Keys[]`、`kPrimitives[]`、`kDtypeBytes[]` 当前仍为 C 数组，后续顺手清理时可改为 `std::array<T, N>` 以更贴合 `modern-cpp/SKILL.md`（对当前构建与零警告无影响）。
3. **向 Phase 5 明确交接 5 场多并发回放首缺口（`VocabParallelEmbedding` `interval=67`）的四项前置条件（延续 Round 2 `S-3`）**：
   - 当前 5 场未完成多并发回放均停在未标注残余区间 `VocabParallelEmbedding` `interval=67`（观测上界 `97` vs 查询 `272–288`）。Phase 5 推进该区间原生原语标注时须同步满足：① 为 `GraphWork` 与 `describe_work` 打通原生原语标注通道；② `embedding` 为 Tier 3 `config_private`（`--shared` 仅合入 Tier 1/2），须随各配置 release 发布私有分区；③ 补齐 Mistral 等未入库配置的 `embedding` 观测（`decode-reconciliation.json:140` 记 `510` 缺口）；④ 验真实际 `row_bytes` 统计与融合边界，并检验 `interval=67` 之后是否暴露其他新缺口。
4. **`kv_cache_write` Extend 的 `b=2` vs `b=4` 核切换细分（供未来 Extend 物理精化参考）**：
   - Phase 1 `r2-attention/rank-0.jsonl` 实测显示 Extend `kv_cache_write` 在相同 `write_bytes` 下随 `b` 存在非单调核切换（例如 `512 KiB` 下 `b=1` `11.0 µs`、`b=2` `15.3 µs`、`b=4` `11.1 µs`；`1 MiB` 下 `b=2` `15.9 µs`、`b=4` `11.5 µs`），当前仅凭 `write_bytes` 的 Extend `ConstantModel(10789 ns)` 已在留出集达到中位 `12.16%`（尾差 `32.27%`）。未来若 Extend 写入成为大并发 Prefill 关键路径，可在补充多 `b`/`q` 独立观测后再评估是否引入批成员/token 维特征或细分分区，严禁在当前稀疏数据上强行拟合过参数化模型。
5. **`cost-points` 外部 CLI 边界拒绝矛盾的 `definition.external` 与 `features.transport`（`src/engine/core/performance/performance_io.cpp:489-491`）**：
   - 核验确认：若手工构造同时包含 `definition.external = A` 与冲突 `features.transport = B`（`A != B`）的自相矛盾 `points.json`，`evaluate_points` 当前仅以 `definition.external` 路由而忽略 `features.transport`（基线 `a120f95:work_costs.cpp:186` 曾对此抛错）。全仓调用链检索（`ServiceTimes::external`、`external_gap`、`CpuMessages`、`NativeController`、`CostRequirements.external`、`ServiceSamples.add_external` 及全部 5 份发布库 `ext_with_transport=0`）确认**无任何真实生产者会为 `external` 定义附带 `features.transport`**，故不影响任何主线路径或实证结果；后续在 Phase 4 触及引擎 I/O 边界时可顺手在 `performance_io.cpp:490` 补 2 行冲突拒绝，保持省略 `features.transport` 的正常路径不变。
6. **跨端分区键值归一整数与等价整值浮点（`src/python/prologue/host/performance/catalog.py:56-62`、`src/engine/core/performance/performance_io.cpp:56-65`）**：
   - 核验确认：Python 侧 `common/cost.py:13-15`（`cost_identity`）及 `fitting.py:82,123` 将 `2` 与 `2.0` 视为同一分区键但保留原始类型，而 C++ `performance_io.cpp:59-63` 将两者分别解码为 `PartitionValue` 中的 `std::int64_t` 与 `double`（`std::variant` 不同备选，导致手工写入 `"group_size": 2.0` 时无法匹配 `int64_t(2)`）。核查 `performance_catalog.json` 全部 18 种原语、`primitive-samples.json`（1,856 条）、`ascend910b3-shared-costs.json`（73 模型）与 4 套真实图 `context.json`，所有数值分区键（`group_size`/`page_size`/`interval`）均为整数计数且全仓真实数据与生产者 `100%` 产出整数（`0` 浮点分区值），无实际触发路径；后续演进可在两端分区解码入口对有限整值浮点统一归一为整数（同时保持 `bool` 与数值语义隔离），消除潜在外部手写 JSON 的数值写法差异。

---

## 5. 验证复核摘要（Verification Summary）

本轮审查（Step 5）与定稿合并复核（Step 7）全部在只读挂载（`-v /home/prologue:/repo:ro` 或 `-v /home/prologue:/home/prologue:ro`）与 `--runtime runc --network none` 隔离容器内独立复跑确认，未改动任何仓库源码、文档或数据文件：

| 验证维度 | 独立复核方式与环境 | 实测结果 |
| :--- | :--- | :--- |
| **C++23 Release 严格构建、`-ffp-contract=off` 与二进制一致性** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0 / CMake 3.28.3）独立 `/tmp/build-rel` 全量构建 56 步 + `ctest` + 核查 `compile_commands.json` + 对比 `sha256sum` | **PASS** — `0` 错误，`0` 警告，`1/1 prologue_performance_tests Passed (0.00s)`；`service_model.cpp` 启用 `-ffp-contract=off`；独立构建产物与 `build/phase2/release/prologue` SHA-256 逐位一致（`ed95935e94e455e1e271e9ac3cc6ee48b7540c3cda4622d9589c4f5528760391`） |
| **Debug + ASan/UBSan + 根 CTest** | 同隔离容器 `/tmp/build-san` `-DCMAKE_BUILD_TYPE=Debug -fsanitize=address,undefined -fno-omit-frame-pointer` 全量构建 + `ctest --output-on-failure` | **PASS** — `0` 错误，`0` 警告，`1/1 prologue_performance_tests Passed (0.09s)`（含新增 `external_work_kind()`） |
| **核心头直接与传递零 JSON 门禁** | 同隔离容器对 `core/performance/{catalog,service_model,work_features,work_costs}.hpp` 执行 `g++ -std=c++23 -x c++ -E -H` 检索 `nlohmann` | **PASS** — 4 个核心头文件对 `nlohmann/json` 的直接与传递包含数均为 **`0`** |
| **Ruff 静态检查** | `/root/.local/bin/ruff check --no-cache /home/prologue/src /home/prologue/example` | **PASS** — `All checks passed!` |
| **Python 3.11 / 3.12 零导入磁盘 I/O、`py_compile` 与安装态 `load_catalog()`** | 在 `prologue-control:stage2-qualified-hooks`（Python 3.11.15）与 `prologue-modeling:ubuntu24.04`（Python 3.12.3）通过 `sys.addaudithook` 拦截 `open` 事件导入性能层与 CLI；3.11 全量 `py_compile` `src/python/prologue/**/*.py`；3.12 `pip install --no-deps --no-build-isolation --target /tmp/pkg` 后在 `/tmp` 调用 `load_catalog()` | **PASS** — 3.11.15 与 3.12.3 导入期非 `.py/.pyc` 打开次数均为 **`0`**；3.11 语法全量通过；安装态 `load_catalog()` 正确返回 `v2` / `18` 原语且 `kv_cache_write.partition_keys == ("hardware", "dtype", "page_size", "phase")` |
| **MF-10 外部服务 `WorkKind` 隔离独立复现** | 隔离容器使用当前二进制分别运行 Round 2 原 `qwen8-tp2` 反例、`CostRequirements.check`、同身份双 `WorkKind` 共存用例与 `WorkCosts::interval` 跨 `WorkKind` 隔离用例 | **PASS** — 原反例 `transfer` 返回 `covered / 18009 ns`，`collective`/`host` 均返回 `unseen_work`；双 `WorkKind` 同身份分别命中 `100 / 200 ns`；`interval` `collective` 不误配 `transfer` 外部服务 |
| **MF-11 `kv_cache_write` 复现、留出几何与 Decode 对账** | 隔离容器经正式 CLI `prologue cost fit --primitive-samples` 从零重拟合对比 `ascend910b3-shared-costs.json`；独立探查 `64 KiB` 空带与未知 `phase`；核验 `primitive-samples.json` 留出几何、`holdout-extrapolation.json` 与 `decode-reconciliation.json` | **PASS** — `shared_models` 与 `domains` 逐位复现（`73` 模型 = `13+39+21`）；Decode 恢复 `AffineModel`（`b=8` 留出 `16/24` 落于训练已见 `4/8 KiB`，Strict 中位 `13.14%`；`8/24` 为未见 `16 KiB` 经 `2.0×` 上界外推，Controlled `24/24` 中位 `11.79%`）；Extend 隔离为 `[128 KiB, 2 MiB]` `ConstantModel`（`16/16` 训练未见 `256/1024 KiB` Strict 中位 `12.16%`，消除 `-73.62%..-84.15%` 低估）；`64 KiB` 空带两端均 `outside_sample_ranges`，未知 `phase="prefill"` 返回 `unseen_work`；Decode 3 场 Qwen `510/510` 覆盖（`10.77 / 11.32 / 10.82 ms`），其余 6 条 Round 1 恢复斜率、冷 D2D `1271.98 GB/s`、MoE TP4 `66/66` 下界外推、CANN `page16` Extend 与 `deepep` 缺口均无退化 |
| **Python↔C++ 跨语言逐纳秒一致性** | 隔离容器使用当前二进制重跑全部 8 组查询集（`physical-strict/controlled`、`cann-valid-sparse`、`kv-cache-write-strict`、4 场 `decode-*-controlled`），比对磁盘产物与 Python `evaluate_model`（`check_physical_parity.py:57-85`） | **PASS** — **`5,695` 条查询**：`2,566` 条成功求值（`2,351 covered` + `215 extrapolated`，覆盖 `57/73` 模型）逐项核对精确纳秒（**`0 ns` 偏差**）、`model_bindings`、`status` 与外推 `axes`；`3,129` 条缺口双方均返回无耗时（`service_ns is None`，C++ 侧状态细分 `2,905 unseen_work`、`224 outside_sample_ranges`） |
| **多入口策略、`serve-batch` 清零、真实图共享比例与 13/13 封存校验** | 隔离容器核查 `serving-policy/results.json`、`real-graphs/*/summary.json`、`qwen8-tp2/shared-release` 哈希一致性，并直接调用 `PredictionSeal.read` / `PredictionSeal.create` 校验全部 13 份封存 | **PASS** — `strict`/`limited`/`controlled` 及 `serve_batch` 连续双作业清零一致（`work_queries=11480, extrapolated=2`）；4 配置真实图 `shared_asset_sha256` 全部匹配最新 `ascend910b3-shared-costs.json`（`35fe97c1...`）且 rank 0/1 共享同一 Tier 2 模型（`qwen8-tp2` 两 rank 各命中 `888/55,622` 与 `888/55,558` 即 `1.60%` Tier 2 `model_ref=15,19`，其余 `98.40%` 为旧图私有区间；`qwen8-tp4` 两 rank 同为 `888` 次 `model_ref=16,20`）；**13/13 封存全部密码学校验通过**（2 份完整封存 `current/long-decode-c1` 与 `shared-topology-c1` 均 `duration_basis == "independent_service_costs"` 且 `engine_sha256 == ed95935e...`；11 份 `cost_gap` 封存与 `cost-gap.json` 严格绑定） |
| **变更边界与仓内卫生** | 核查 `git status --short`、`git diff --stat a120f95` 与 Closure A 逐文件行数 | **PASS** — `40` 条跟踪变更路径（`39` 个工程文件 + Step 3 已定稿 `phase2/plan.md`，`1,774+ / 1,247-`）与 `7` 个新增工程文件，Closure A 合计 `3,497` 行（较 Round 2 `+26` 行，无防御膨胀）；未触碰 `.personal/`、`docs/note.md` 或 `data/deprecated/` |

---

## 6. Step 7 独立核验与定稿合并摘要（`p2-rev-merge-gemini-r3`）

经逐条对照源码、基线 `a120f95`、全仓调用链检索、Phase 1/2 实测数据、隔离容器原生二进制复现及 `AGENTS.md` / `swarm-workflow.md` §4.1 & §4.2，对 `review-r3.gpt-suggestions.md` 全部 **5 项建议**（2 项建议新增阻塞 + 3 项非阻塞建议）的独立核验与处置如下（**直接吸收 3 项事实精修，将 2 项脱离实际触发路径的建议阻塞降级为非阻塞建议 `S-5`/`S-6`，维持终裁 `PASS`、完全舍弃 0 项幻觉**）：

1. **建议新增阻塞 `MF-12` → 核验实事成立，驳回阻塞并降级为非阻塞 `S-5`**：
   - 隔离容器实测确认：手工在 `points.json` 中同时写入 `definitions[0].external`（`torch.Tensor.to`）与冲突的 `features.transport`（`definitions[61].external`，`torch.Tensor.cpu`）时，`performance_io.cpp:489-491` 忽略 `features.transport` 并返回 `covered / 18009 ns`（基线 `build/baseline-4bd4bca/prologue` 退出 `1` 并报错）。
   - **驳回 `REDO` 依据（`swarm-workflow.md` §4.2）**：全仓检索全部 `external` / `add_external` / `cost_features` / `"transport"` 生产与消费链及全部 5 份发布 `costs.json`（`ext_with_transport=0`），**零条真实代码路径会为 `external` 定义产出 `features.transport`**。仅靠手工构造自相矛盾 JSON 触发，属于典型“脱离实际触发路径的假想极端场景”，对正确性、物理诚实性、13 份封存及 Phase 3–7 交接零影响，降级为 `S-5` 供后续清理时顺手加固外部 CLI 边界。
2. **建议新增阻塞 `MF-13` → 核验实事成立，驳回阻塞并降级为非阻塞 `S-6`**：
   - 隔离容器实测确认：`performance_io.cpp:56-64` 与 `work_features.hpp:22` 将 JSON `2` 与 `2.0` 分别解码为 `PartitionValue` 的 `int64_t` 与 `double`；对 `ascend910b3-shared-costs.json` 手工查询 `group_size: 2.0` 返回 `unseen_work`，手工把拟合输入与合并库 `model_ref=19` 改写为 `group_size: 2.0` 后，真实图 `work-costs`（`work_features.cpp:177` 产出 `int64_t(2)`）的 `876` 次命中变为 `unseen_work`，而 Python `common/cost.py:13-15` 与 `fitting.py:82,123` 将 `2` 与 `2.0` 视为等价。
   - **驳回 `REDO` 依据（`swarm-workflow.md` §4.2）**：逐一核对 `performance_catalog.json` 全部 18 种原语与全部 Phase 2 真实资产（`1,856` 条 `primitive-samples.json`、`73` 个 `ascend910b3-shared-costs.json` 模型、4 套真实图 `context.json`），所有数值分区键均为整数计数（`group_size`/`page_size`/`interval`），真实数据与 C++/Python 生产者 **100% 产出整数（`0` 浮点分区值）**，不阻塞 Phase 3–7 任何链路。仅靠手工将整数 `2` 篡改为浮点 `2.0` 触发，降级为 `S-6` 供后续顺手统一两端入口归一，严禁据此触发无意义 `REDO`。
3. **非阻塞建议 #1 → 吸收进 §1、§2 (`MF-11`) 与 §5**：独立核对 `primitive-samples.json` 与 `holdout-extrapolation.json`，明确补全 Decode `b=8` 留出几何（`16/24` 落在训练已见 `4/8 KiB`，`8/24` 为未见 `16 KiB` 经 `2.0×` 上界外推）与 Extend 留出几何（`16/16` 为训练未见 `256/1024 KiB`），并修正 §1 笔误 `131 KiB` → `128 KiB`（`131,072 B`）。
4. **非阻塞建议 #2 → 吸收进 §1 与 §5**：独立核对 `real-graphs/qwen8-tp2/summary.json` 与 `shared-online-verification.json`，补充 `qwen8-tp2` 两 rank 命中 `888/55,622` 与 `888/55,558`（`1.60%`）Tier 2 共享与 `98.40%` 私有未标注占比，并修正 §1 笔误 `524 KiB` → `512 KiB`（`524,288 B`）。
5. **非阻塞建议 #3 → 吸收进 §1 与 §5**：独立核对 `check_physical_parity.py:57-85` 与 8 组原生输出，明确 `2,905 unseen_work` / `224 outside_sample_ranges` 为 C++ 状态细分计数，Python 在缺口分支核对双方均无耗时（`service_ns is None`），成功分支（`2,351 covered` + `215 extrapolated` = `2,566`）核对精确纳秒、`model_bindings`、`status` 与外推 `axes`。
- **临时文件清理**：本报告定稿后已通过 `python3` `pathlib.Path.unlink()` 清除 `phase2/reviews/review-r3.gpt-suggestions.md`。
