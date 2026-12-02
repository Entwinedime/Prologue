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

## 2026-12-03 — Phase 1 收官（PASS）：Ascend 910B 物理规律摸底与真实标尺建立

**范围：** 执行 [phase1/plan.md](phase1/plan.md) 全量真机摸底与无插桩参考基线建立（主仓源码闭包零改动，原始实验产物与一次性脚本全部落于 `.gitignore` 忽略的 `data/physics-probing/phase1/`），并同步升级 [swarm-workflow.md](swarm-workflow.md) 为“Gemini 主导 Plan/Review 定稿 + GPT 独立建议稿（吸收后即删）+ GPT 实施 + 阶段 `commit + push` + Top-Down First 与极简防线”协议。

**核心实证与交接结论（详见 [phase1/report.md](phase1/report.md)）：**
- **L2 驱逐与队列防失真**：实测 Ascend 910B3 有效 L2 驱逐下界并确立统一 `k=1` + `compute_lead` + `verify_queue` + `512 MiB` 驱逐协议；`r2-d2d` 在 64 MiB 热/冷对照实证 `28–30 µs`（L2 命中）vs `109–112 µs`（真实 HBM `1201–1255 GB/s`，拟合 `1232–1271 GB/s`，留出 `<1.9%`），消除 3× 虚高带宽幻觉；满机 8 卡 30 s 混合重负载活动窗采样均稳定在 `1800 MHz`，同卡 GEMM 偏移 `-1.52%..+0.98%`（FA3 含同步宿主偏移 `+0.11%..+11.84%`）。
- **九类原语物理画像与三档共享域边界**：
  - **Tier 1（全硬件共享候选）**：Dense GEMM / LM Head（同 `(N, K)` 88 对实测比 `1.0000`，原生 `torch.matmul / F.linear` 21 对中位比 `1.0020`，Mistral TP2 留出中位 `3.03%`，但小权重 MoE-TP4 越界误差 `42.47%` 须显式标外推）、Norm/SwiGLU/RoPE（受 `epsilon`/布局与 `M` 融合交叉约束）、冷组 D2D（`1232–1271 GB/s`）；
  - **Tier 2（同拓扑/NUMA 共享）**：HCCL `AllReduce`/`AllGather`/`ReduceScatter` 与 P2P（同/跨 NUMA 与载荷分段分列）、EP `all_to_all_single`（对端峰值主导）、H2D/D2H（`pageable` 远端跨 NUMA D2H 慢 `31–33%`）；
  - **Tier 3（本配置独享 / 条件包络）**：MoE Grouped GEMM（42 对真实偏斜尾部慢至 `+28.70%`）、Paged Attention（实证 FA3 API 含同步宿主包络：Extend `~16.2 ms` CPU 地板、Decode `~430 µs` 同步地板，Decode 对账拆列非 FA3 设备 `11.09–12.22 ms` / FA3 API `14.02–16.39 ms` / 残差 `52.10–74.61 ms`；CANN Extend 2D 在 `page_size=128` 等价通过、`page_size=16` 全零失败显式留缺口）、Embedding（`tp_local` 尾 shard 受 `masked_fill_` 影响，与词表规模独立系数不可辨识）、Host（完成受控 Prefill/Decode `run_batch`、纯 Host 子 scope 与 `host-long` 发射/队列碎片 `median/IQR/p95` 分布与驱动轴辨识）。
- **无插桩真机参考标尺与模板预检**：完成 8 场景 × 3 重复 = **24/24** 次正式 `--latency-only` 无重型探针参考（73,413 output tokens，`specialization_loads == []`）及 **35/35** 次隔离 CPU `given_work_ns=100000` 模板可达性预检（6 覆盖 / 9 模板缺口 / 20 Stage 4 失败）。

**审查闭环与验证：**
- Round 1（[review-r1.md](phase1/reviews/review-r1.md) → [review-audit-r1.md](phase1/reviews/review-audit-r1.md)）确认 8 项阻塞项（6 Confirmed Must Fix + 2 Missed Blockers）裁决 `REDO`，确认 24/24 参考与 35/35 预检完好无需重跑；
- Round 2 经定向 NPU 补采与全链路离线重算后，由 `p1-review-gemini-r2` → `p1-review-suggest-gpt-r2` → `p1-rev-merge-gemini-r2`（合入 4 项全量 + 1 项部分建议并删除临时建议稿）在隔离 `prologue-modeling:ubuntu24.04`（`runc --network none`）内重放 10/10 派生 JSON 与 `report.py` 逐字节一致，8/8 阻塞项全部 CLOSED，定稿 [review-r2.md](phase1/reviews/review-r2.md) 裁决 **PASS**（0 Must Fix，5 非阻塞建议供 Phase 2/3 参考）。

**结论与交接：** Phase 1 正式收官，显式提交并推送 `physics-modeling-and-modernization`，立即转入第一重心 **Phase 2（解耦式物理性能层闭包）**。

## 2026-12-03 — Phase 2 收官（PASS）：Closure A 解耦式物理性能层与全仓现代工程样板落地

**范围：** 完成第一重心 **Phase 2（Closure A：`src/shared/` + `src/engine/core/performance/` + `src/python/prologue/host/performance/`）** 及最小外部构建/调用方接缝适配（详见 [phase2/plan.md](phase2/plan.md)）。

**核心改动与工程质量：**
- **单一事实源与三档共享域**：以 [src/shared/performance_catalog.json](../../../src/shared/performance_catalog.json)（18 类基于 Phase 1 实证的抽象原语，含 `kv_cache_write` 按 `phase` 分区、Tier 1 `hardware_global` / Tier 2 `topology_link` / Tier 3 `config_private`、4 种闭式模型 `constant`/`affine`/`piecewise_affine`/`bounded_curve`）与 [src/shared/generate_catalog_header.py](../../../src/shared/generate_catalog_header.py) 编译期生成 `constexpr` C++23 `catalog.hpp`，彻底删除 `cost_families.json` 与 `families.hpp.in`。
- **C++23 纯核零 JSON 与极简防线**：重塑 `src/engine/core/performance/{service_model,work_features,work_costs}.{hpp,cpp}` 为值语义 `std::variant`+`std::visit`+`std::expected` 纯核（`-ffp-contract=off`，4 核心头直接与传递零 `nlohmann/json`，`ExternalSite = (identity, WorkKind)` 强类型查表，支持 `WorkDescriptor` 单步/同流串行组合、严格/受控透明外推与 `ExtrapolationLedger`），JSON 解码收敛至薄外壳 `performance_io.{hpp,cpp}`，补齐根 `CMakeLists.txt` `enable_testing()` 与 `tests.cpp` 单元测试。
- **Python 3.11 纯标准库内核与结构瘦身**：删除 `backends.py`/`models.py`/`registry.py` 及 `validate_binding` 等百余行冗余防御，收敛为 `catalog.py`（导入期零磁盘 I/O，安装态 `load_catalog()` 可用）+ `solver.py`（相对加权精确 NNLS、全跨度分层坐标交叉验证、噪声地板约束 `bounded_curve`）+ `fitting.py`（外部入库边界防空轴 `axis_free`）+ `requirements.py`，同步对接 `prologue cost fit --shared / --primitive-samples`、`library publish --from-release` 与 `serve`/`serve-batch` 外推策略。

**验证与审查闭环：**
- 经过 3 轮跨模型严格审查（[review-r1.md](phase2/reviews/review-r1.md) 9 项 Must Fix 闭环 → [review-r2.md](phase2/reviews/review-r2.md) 2 项定点闭环 → [review-r3.md](phase2/reviews/review-r3.md) 裁决 **PASS**，0 Must Fix，所有临时 `*.gpt-suggestions.md` 已核验后清除）；
- 隔离容器（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）全量实测通过：GCC 13.3 Release 与 Debug+ASan/UBSan 0 错误 0 警告、`ctest` 通过、4 核心头 0 `nlohmann` 包含、`ruff check` 零告警、Python 3.11.15 / 3.12.3 导入期 0 非 `.py/.pyc` 打开、独立 `pip install --target` 正常；
- 跨语言逐纳秒一致性：`5,695` 条查询中 `2,566` 条成功求值（`2,351 covered` + `215 extrapolated`，覆盖 `57/73` 模型）`0 ns` 偏差，`3,129` 条缺口一致；`kv_cache_write` 按 `phase` 拆分后 Decode 留出中位 `13.14%`（Controlled `11.79%`）、Extend `12.16%`（彻底消除 `-73.6%..-84.2%` 低估），`64 KiB` 空带诚实拒覆盖；真实 `qwen8-tp2` 观察图实证两 rank 共享命中 Tier 2 `model_ref=15,19`（各 `888` 次）；13/13 `PredictionSeal` 密码学校验通过，`long-decode-c1` 完整自主回放相对无插桩 910B3 参考 `median_tpot_ms -0.15%`、`tps +0.38%`、`p95_ttft_ms +4.20%`（并透明披露 `9.0857×` 最大外推倍率），5 场多并发回放诚实停于设备 `VocabParallelEmbedding` `interval=67` 交接给 Phase 5。

**结论与交接：** Phase 2（Closure A）正式收官，显式提交并推送 `physics-modeling-and-modernization`，立即转入第一重心下半程 **Phase 3（Closure B：图粗化、探针与硬件平台底层闭包）**。
