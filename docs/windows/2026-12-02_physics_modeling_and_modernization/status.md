# 物理性能层重构、Host 粗化、全仓闭包现代化与大范围实证 — 实时控制面板（Status）

> 本文件是本窗口**唯一活体控制面板（Single Live Control Plane）**。运行模式、实时模型编制、提交策略、现场工作区/镜像/受保护数据快照与待裁决项一律以此处为准；切换规则与交接清单见 [swarm-workflow.md](swarm-workflow.md)。

**更新日期**　2026-12-04

---

## 一、实时运行配置（Dynamic Control Plane）

- **当前运行模式**：**`AGILE`**（用户主导强动态敏捷开发；支持随时按 [swarm-workflow.md](swarm-workflow.md) §3.3 切入 `AUTONOMOUS` 无人值守）
- **当前活动阶段**：**Phase 10**（冷启动最小全链路闭环与物理对齐诊断 · 诊断轨）
- **提交与推送策略**：**`MANUAL_ONLY`**（Phase 10–14 硬红线：严禁任何 Worker 或 Coordinator 自动 `git commit` / `git push`，仅在用户明示后执行）
- **无人值守入口步（仅切入 `AUTONOMOUS` 时生效）**：`待切换前锁定`（可选 `from Plan` / `from Impl (Skip-Plan)` / `from Review`）

| 角色 | 当前生效模型 / 入口 | 备注与热切换状态 |
| :--- | :--- | :--- |
| **`coordinator`** | `gemini-4-neon-xhigh`（原生常驻） | Gemini 池余 18% 配额；需要时可由 `swarm model` 无损热切换 |
| **`Plan` / `Review`** | `gemini-4-neon-xhigh`（按需启用） | `AGILE` 下跳过重型双规划/双审查；阶段收口或 `AUTONOMOUS` 时按实时编制启用 |
| **`Impl` / 敏捷冲刺** | **`gemini-4-neon-xhigh`**（原生 Swarm Worker） | 按用户指令热切换自 `gpt-6.1-sol xhigh`；Gemini 池余 19% 配额，按需可随时再切 |
| **外部 CLI 薄壳（`Wrapper`）** | `暂未启用`（切换外部 CLI 时改用 `claude-sonnet-5-5-low`） | 原生 `gemini-4-neon-xhigh` 无需薄壳 |
| **`monitor`** | `gemini-4-hydrogen-low`（后台静默） | Swarm 巡检守护 |

---

## 二、当前现场资产快照（交接必读基线）

- **开发分支与 Git 基线**：`physics-modeling-and-modernization` @ `HEAD = 699d9d3`（与远端同步；Phase 1–9 全部 `PASS`）
- **未提交工作区改动（继承保留，严禁擅自回滚）**：
  - **S01（4 处 Class 1 修复）**：`common/timing.py`、`host/acquisition/replenishment.py`、`sglang/{observation/{local_runners,model,timing},shared/resources}.py` 及对应单测；
  - **S02（四步正交采集工作流重构 + 稳定性加固，WP-1~WP-5）**：整删 `calibration_cuts` 与 `LocalHostWork`/`PairedHostService`/`structure_session`；统一 `Batched SchedulerRunner` 与确定性同步 `episode` 切面 + `native_calls.cpp` 跨 cut SQ 生命周期重放；Step 1 自动冷启建档 + `library bootstrap` CLI + Step 3B 同配置成批补采 + `evidence.py` 纯残差过滤；`NativeRendezvous` 统一 + 90 s 初始化看门狗抓栈；`native.cpp`/`session.cpp` 异步尾 `serving stalled` 5 行根因修复；新增 `tests/python/test_acquisition_workflow.py` 与 `tests/engine/serving_test.cpp` 回归；
  - **S03 + R1/R2 审查收口**：彻底删除 `fa3_api_envelope` 及 `performance_catalog.json` 冗余 `timing_basis`（重生成 `catalog.hpp`），实现冷 L2 纯 `_ZN9SplitFuse7FAInfer*` 硬件核计时；修复 R1 审查全部 4 项阻塞（`native_calls.cpp` 物理 inode 去重、`cli.py` `bootstrap` 固定发布前置拦截与原子合并、清理 ~65 行旧残余代码、同步 `development.md`/`user_contract.md`）及 4 项建议；
  - **窗口治理文档与 Phase 10 产物**：`docs/windows/rules.md`、`swarm-workflow.md`、`status.md`、`outline.md`、`log.md`、`phases/phase-10..14-*.md`、`phase10/{plan.md,agile-audit.md,sprints/S02-*,sprints/S03-*,reviews/review-r{1,2}.md}`。
- **本地已验证构建工件与镜像 Digest（匹配当前工作区，R2 审查一致 PASS）**：
  - Release 二进制 `data/phase10/build/prologue`：`sha256:dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734`
  - `prologue-sglang:ubuntu22.04`：`1d174a649345`（SGLang `4e155ecc31af486c2878af4943a41c8378f69525`；含重建 `libprologue_ascend_observer.so`）
  - `prologue-control:ubuntu22.04`：`542a75fc6533`
  - `prologue-modeling:ubuntu24.04`：`714f7f2cf777`
  - `prologue-sglang-env:ubuntu22.04`：`717468ba134a`
- **受保护实验资产（敏捷期严禁擅自清空）**：
  - `data/phase10/store/`（S01 历史对照库，release `31105fbe860842f08b2126292742778d`）；
  - `data/phase10/store-s02-clean/`（S02 采集提速对照库，release `1acb5ad7e6e543b091313d658ddc874c`）；
  - `data/phase10/store-s03-clean/`（S03 纯核 FA3 终版空库实证库，release `5ca6eebc7be5410795a73e99569b856e`，6 容器 / 8 次加载 / 6.52 min 收敛，TTFT 误差 `0.45%–3.34%`）；
  - `data/phase10/analysis/agile-*.json`、`data/phase10/runs/s02-cold-clean*/`、`data/phase10/runs/s03-cold-clean*/`。

---

## 三、Phase 10 活跃敏捷冲刺与待裁决队列

- **Sprint `S01`（已完成）**：[phase10/agile-audit.md](phase10/agile-audit.md) —— 复用旧库完成 strict 0 外推 `2/2 complete`，`verify structure`（`p10-short-c1` 补 `--resource-trace`）达成 **724/724 动作 100% 对齐**；首组 910B3 真机精度 TPOT `+9.6% / +8.7%`、TTFT `+71.9% / +78.2%`；坐实 **FA3 `fa3_api_envelope` 为全系统唯一未与 CPU 拆分的特例**（36 层纯 `SplitFuse::FAInfer` 仅 `1.3 ms`，却叠计 `610.6 ms` 包络 + `618.6 ms` Host/copy）；完整盘清 49 容器 / 130 次 8B 模型重载 / 79 分钟运行账本，并定位 600.6 s 卡死发生在 SGLang 分布式初始化阶段。
- **Sprint `S02`（已完成 · 全指标达标）**：[S02-plan](phase10/sprints/S02-acquisition-workflow-plan.md) · [S02-report](phase10/sprints/S02-acquisition-workflow-report.md) —— 910B3 全新空库 `data/phase10/store-s02-clean/` 单命令全自动闭环 **`2/2 complete`**：原生容器 **49→6（-87.8%）**、8B 模型加载 **130→8（-93.8%）**、原生耗时 **79.0 min → 6.49 min（-91.8%，全程墙钟 9m15.6s）**、卡时 **>9000 → 717.4 card-s**、0 裸轨迹入库、纯残差 `176/176`、缓存复跑 47.2 s（0 采集）、`verify structure` **724/724 匹配**；全部 CPU 门禁（Release/ASan+UBSan CTest 5/5、`clang-format`、`ruff`、Py3.12 & Py3.11 53/53）全绿。
- **Sprint `S03`（已完成 · 全指标达标）**：[S03-plan](phase10/sprints/S03-fa3-pure-kernel-plan.md) · [S03-report](phase10/sprints/S03-fa3-pure-kernel-report.md) —— 彻底删除 `fa3_api_envelope` 特例并统一纯设备核计时（`device_kernel_profiler`）；全新空库 `data/phase10/store-s03-clean/` 6 容器 / 8 次加载 / `391.05 s` 原生收敛 `2/2 complete`；**TTFT 误差从 `+71.9% / +78.2%` 暴跌至 `0.45%–3.34%`**（`c1` `722.15 ms` vs `726.61/741.59 ms`，`c4` `726.10 ms` vs `751.16/722.83 ms`），TPS 误差收敛至 `-5.3%–-7.2%`，TPOT 剩余 `+8.9%–12.6%`（`+8–11 ms`）已定性为 `host-timing` 间接插桩残留；全套 CPU 门禁（Release/ASan+UBSan 5/5、`ruff`、Py3.12 & Py3.11 55/55）全绿。
- **阶段代码审查（R1 → 修复 → R2 一致 `PASS`）**：[review-r1.md](phase10/reviews/review-r1.md)（4 Must Fix + 4 Suggestions）→ `p10-fix-r2` 全部闭环并重建双镜像 → [review-r2.md](phase10/reviews/review-r2.md)（双独立审查与仲裁一致 **`PASS` · 0 Must Fix**）；已备好分层提交方案，待用户确认后显式 `git commit`（仍严守 `MANUAL_ONLY`）。
- **Phase 10 后续选项（待提交后拍板）**：① 补跑 3× `--latency-only` 产出 `phase10/report.md` 正式收官并进 Phase 11；② 开 `S04` 压低 `host-timing` 的 ~8–11 ms/步间接插桩残留。

---

## 四、十四阶段宏观总表

| Phase | 主题 | 轨道 / 闭包 | 宏观指导 | 阶段执行目录 | 状态 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Phase 1** | Ascend 910B 物理规律摸底与标尺建立 | 探索阶段 | [phase-1](phases/phase-1-ascend-physics-probing.md) | [phase1/plan.md](phase1/plan.md) · [report.md](phase1/report.md) · [review-r2.md](phase1/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 2** | 解耦式物理性能层闭包 | `src/shared` + `core/performance` + `host/performance` | [phase-2](phases/phase-2-performance-layer-closure.md) | [phase2/plan.md](phase2/plan.md) · [review-r3.md](phase2/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 3** | 图粗化、探针与硬件平台底层闭包 | `core/graph` + `src/probes` + `platforms/ascend` + `runtimes/pytorch` | [phase-3](phases/phase-3-graph-probes-platform-closure.md) | [phase3/plan.md](phase3/plan.md) · [review-r3.md](phase3/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 4** | C++23 仿真引擎全核心收口闭包 | `src/engine/{core/{contracts,templates,serving},adapters,tools}` + CMake | [phase-4](phases/phase-4-cpp-engine-core-closure.md) | [phase4/plan.md](phase4/plan.md) · [review-r3.md](phase4/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 5** | 验证层与公开示例彻底清场重建 | `verification/` + `example/` + `host/cli/commands/verify.py` | [phase-5](phases/phase-5-verification-examples-rebuild.md) | [phase5/plan.md](phase5/plan.md) · [review-r1.md](phase5/reviews/review-r1.md) | **已完成（PASS）** |
| **Phase 6** | C++ 引擎、探针与共享层全量瘦身提纯 | `src/engine/` + `src/probes/` + `src/shared/` + 根 `CMakeLists.txt` | [phase-6](phases/phase-6-cpp-engine-probes-diet.md) | [phase6/plan.md](phase6/plan.md) · [review-r2.md](phase6/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 7A** | Python 底座、平台底层与 SGLang 控制面重建 | `common` + `workers` + `integrations/{bindings,platforms,runtimes}` + `sglang/{abi,shared,control}` + `control` Dockerfile | [phase-7a](phases/phase-7a-python-core-platform-control-rebuild.md) | [phase7a/plan.md](phase7a/plan.md) · [review-r2.md](phase7a/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 7B** | SGLang 观察层 18 原语贯通与采集配方重建 | `sglang/{observation,acquisition}` + `sglang` Dockerfile | [phase-7b](phases/phase-7b-sglang-observation-acquisition-rebuild.md) | [phase7b/plan.md](phase7b/plan.md) · [review-r3.md](phase7b/reviews/review-r3.md) | **已完成（PASS）** |
| **Phase 8** | 宿主编排、批量三档补采闭环与静态文档收口 | `host/`（全量含 `host/performance`）+ `prologue/__main__` + `docs/design/` | [phase-8](phases/phase-8-host-orchestration-docs-closure.md) | [phase8/plan.md](phase8/plan.md) · [review-r2.md](phase8/reviews/review-r2.md) | **已完成（PASS）** |
| **Phase 9** | 全仓库串行代码质量优化（≥3 轮，Phase 5–8 收尾） | 全仓库（`src/` + `tests/` + `example/` + `docker/` + `docs/design/`） | [phase-9](phases/phase-9-repo-quality-polish.md) | [iter-1](phase9/iter-1/reviews/review-r1.md) · [iter-2](phase9/iter-2/reviews/review-r1.md) · [iter-3](phase9/iter-3/reviews/review-r1.md) · [summary.md](phase9/summary.md) | **已完成（PASS · 收敛）** |
| **Phase 10** | 冷启动最小全链路闭环与物理对齐诊断 | 诊断轨（空库闭环 + 采集提速 + FA3 纯核） | [phase-10](phases/phase-10-cold-start-closure-diagnosis.md) | [phase10/plan.md](phase10/plan.md)（v1 活体）· [S01](phase10/agile-audit.md) · [S02](phase10/sprints/S02-acquisition-workflow-report.md) · [S03](phase10/sprints/S03-fa3-pure-kernel-report.md) · [review-r2](phase10/reviews/review-r2.md) | **R2 审查 PASS（待用户确认提交）** |
| **Phase 11** | 复杂调度、长流压力与轻量探针诊断 | 诊断轨（长流/驱逐/分块/Host 粗化；收官冻结 SHA） | [phase-11](phases/phase-11-complex-scheduling-stress-diagnosis.md) | `phase11/plan.md` · `phase11/reviews/` | 待做（随 Phase 10 结果动态规划） |
| **Phase 12** | 同配置“以小搏大”外推与风险诚实度盲测 | 冻结盲测轨（并发/KV/分块/长度扫描） | [phase-12](phases/phase-12-single-config-extrapolation-blind-test.md) | `phase12/plan.md` · `phase12/reviews/` | 待做（随 Phase 11 冻结后动态规划） |
| **Phase 13** | 跨模型、跨拓扑选型排序与三档共享降本 | 短流排雷 → 冻结盲测（TP4/Mistral/PP/PD/MoE-EP） | [phase-13](phases/phase-13-multi-topology-shared-library-blind-test.md) | `phase13/plan.md` · `phase13/reviews/` | 待做（随 Phase 12 结果动态规划） |
| **Phase 14** | 对照 `4bd4bca` 基线总账与窗口收官 | 冻结轨（全维度汇总与关窗） | [phase-14](phases/phase-14-baseline-ledger-and-closure.md) | `phase14/plan.md` · `phase14/reviews/` | 待做（随 Phase 13 结果动态规划） |
