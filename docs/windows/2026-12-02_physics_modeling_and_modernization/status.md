# 物理性能层重构、Host 粗化、全仓闭包现代化与大范围实证 — 实时控制面板（Status）

> 本文件是本窗口**唯一活体控制面板（Single Live Control Plane）**。运行模式、实时模型编制、提交策略、现场工作区/镜像/受保护数据快照与待裁决项一律以此处为准；切换规则与交接清单见 [swarm-workflow.md](swarm-workflow.md)。

**更新日期**　2026-12-05

---

## 一、实时运行配置（Dynamic Control Plane）

- **当前运行模式**：**`STOP_BARRIER`（Phase 10–13 无人值守批次圆满收官，已按约定停机汇报）** —— Phase 10 / 11 / 12 / 13 全部双审 `PASS` 并按 `AUTO_ON_PASS` 完成分层显式提交并推送至 `origin/physics-modeling-and-modernization`；Phase 14–28 单机 8× 910B3 生产级演进与四座分水岭重构路线已落盘待命，待用户确认后启动 Phase 14
- **当前活动阶段**：**Phase 13 已完成（PASS · 触及停止屏障）** → 下一待启阶段：**Phase 14**（v1.0 对照 `4bd4bca` 基线总账与建议蓄水池归拢，0 卡时）
- **提交与推送策略**：**`AUTO_ON_PASS`**（2026-12-05 用户明确放宽授权：默认每个 Phase 经双独立审查仲裁 `PASS` 后，由 Coordinator 自动按职责显式本地 `git commit` 并 **`git push` 至当前开发分支 `physics-modeling-and-modernization`**；**严禁 `git add -A`/`.`、严禁强推或直推 `main`、严禁触碰 `.personal/` 与 `docs/note.md`、严禁提交 `build/` 或 `data/`**；Worker 仍严禁自行 `commit`/`push`）
- **无人值守入口步**：本批无人值守目标（Phase 10 → 11 → 12 → 13）已全部达成并干净停机；待用户确认后从 Phase 14 `from Plan` 接续推进
- **自主护栏与停机条件**：
  - 物理卡与预算：Phase 11–12 仅使用同 NUMA 6 物理卡 **`[0, 1]`**，Phase 13 多拓扑按实际并行度选用本机空闲 910B3 物理卡；**单 Phase 卡时上限 `28,800 card-s`**；触顶立即干净停机汇报；
  - 精度与工程双标尺：**全程保持 `< 6%` 精度目标**（TTFT / TPOT / TPS，零 fudging；盲测轨如实披露外推区误差），严格贯彻 **[AGENTS.md](../../../AGENTS.md) §1 与 [swarm-workflow.md](swarm-workflow.md) §4 两大交织工程约束（逻辑设计维度 × 现代代码实现维度）**；
  - Coordinator 严格中立不进入生产技术区：`coordinator` 绝不向 `Plan`、`Impl`、`Advisor`、`Watchdog`、`Review` 夹带个人技术倾向或做技术复核，仅负责客观派单、生命周期与文档/提交治理；
  - 冻结前准入门禁 + 三权分立巡检熔断：自 Phase 14+ 起，大范围冻结验证前须通过代表性小流体验/效率准入门禁；长冻结验证期伴随只读 `Watchdog` 低频巡检，命中客观硬红线仅把原始证据发给双只读顾问 `@adv-a @adv-b`，仅 **2:0 全票 `ABORT`** 才发令给 `@coordinator` 执行停机汇报；
  - 迭代效率中庸之道：`Impl` 验证期如遇采集/预测耗时拖慢快速迭代，应先务实降低开销或复用已有资产缩短反馈回路（把握中庸之道，不过度跑偏成无止境支线）；
  - 主干模型锁定：**`coordinator` / `Plan` / `Impl` / `Review` 全程仅使用 `gemini-4-neon-xhigh`**（Gemini 池剩余 10%；主干配额耗尽立即干净停机汇报）；
  - **`Impl` 伴随双只读顾问（`Advisor`）**：每轮 `Impl` 同步挂载 `pX-adv-a-rN` & `pX-adv-b-rN`（与 `Impl` 同生命周期、全仓只读、仅在 `Impl` 遇高不确定性深挖问题时同时发问），模型**优先 `claude-opus-5-5-high`**（当前 Opus 5.5 最高档，100% 配额），额度耗尽时无损热切至 **`gemini-4-neon-xhigh`**；
  - Class 2 放宽策略：中小型机制/抽象缺陷可自主走完整 `Plan → Impl → Review` 闭环修复；遇**重大架构推翻、物理前提不成立、同一合同连续 `REDO > 2` 轮、或完成 Phase 13** 时立即停机汇报。

| 角色 | 当前生效模型 / 入口 | 备注与热切换状态 |
| :--- | :--- | :--- |
| **`coordinator`** | `gemini-4-neon-xhigh`（原生常驻） | 用户锁定主干全程仅用 `gemini-4-neon-xhigh`（剩余 10%，耗尽即停机；严禁进入生产技术区） |
| **`Plan` / `Review`** | `gemini-4-neon-xhigh`（并行双案 + 独立仲裁） | 按升级后的双维度 `AGENTS.md` + `swarm-workflow.md §4` 穿透执行 |
| **`Impl`** | **`gemini-4-neon-xhigh`**（原生 Swarm Worker） | 短命用完即毁；仅执行合同范围与验证门禁，必要时可向双顾问同时发问 |
| **`Advisor`（双只读顾问）** | **`claude-opus-5-5-high`** → 耗尽切 `gemini-4-neon-xhigh` | 随每轮 `Impl` 同生共死（`pX-adv-{a,b}-rN`），负责独立深挖答疑与 `Watchdog` 熔断 2:0 技术投票，全仓严格只读 |
| **`Watchdog`（长冻结巡检员）** | 轻量只读模型（长冻结验证期按需启用） | 随长冻结 `Impl` 存活（`pX-watchdog-rN`），低频巡检硬红线并**仅发双顾问裁决**，严禁直发 `coordinator` 做技术判断 |
| **外部 CLI 薄壳（`Wrapper`）** | `未启用` | 全程原生 Swarm Worker |
| **`monitor`** | `gemini-4-hydrogen-low`（后台静默） | Swarm 巡检守护 |

---

## 二、当前现场资产快照（交接必读基线）

- **开发分支与 Git 基线**：`physics-modeling-and-modernization`（Phase 1–13 全部 `PASS`，Phase 10–13 代码/文档及 Phase 14–28 路线均已完成分层显式提交并通过 SSH 推送至 `origin/physics-modeling-and-modernization`）
- **当前工作区状态**：洁净（仅未跟踪 `.personal/`，严禁触碰）；全部短命 Worker 已清理完毕，停机待命等待用户确认启动 Phase 14
- **本地已验证冻结构建工件与镜像 Digest（Phase 13 Stage A 冻结基线，见 `data/phase13/freeze-manifest.json`）**：
  - Release 二进制 `data/phase13/build/prologue`：`sha256:6506df8786bcc996991e113e94a621d7de92d5a9430bfe3840a61e61d971ab4d`（Phase 11 冻结版 `data/phase11/build/prologue` 仍原样保留）
  - `prologue-sglang:ubuntu22.04`：`bf4d717c7f8f`（65/65 `.py` 与 3 `.so` 100% SHA-256 一致；含 Phase 13 Stage A 3 项多拓扑修复）
  - `prologue-control:ubuntu22.04`：`8166e16f3533`（36/36 `.py` 一致）
  - `prologue-modeling:ubuntu24.04`：`714f7f2cf777`
  - `prologue-sglang-env:ubuntu22.04`：`717468ba134a`
- **受保护实验资产（严禁擅自清空）**：
  - `data/phase10/store/`、`store-s02-clean/`、`store-s03-clean/`、`store-s04-clean/`（Phase 10 历史对照库）；
  - `data/phase11/store/`（Phase 11 封版共享库，release `f11668fe0988446ea84d080a20c1e4dc`，含 `base`/`prefix`/`chunked` 3 结构域与全部 Tier 1–3 原语模型）与 `data/phase11/freeze-manifest.json`；
  - `data/physics-probing/phase1/`（Phase 1 已封存的 24/24 无插桩长流真机参考）；
  - `data/phase12/`（Phase 12 冻结单配置盲测 48 份密码学封印、132 份真机参考与验收账本）；
  - `data/phase13/`（Phase 13 跨模型/跨拓扑多配置共享库、`freeze-manifest.json`、18 份密码学封印、54 次真机验真与全量核对账本）；
  - `data/phase10/analysis/`、`data/phase10/runs/`、`data/phase11/analysis/`。

---

## 三、Phase 10 活跃敏捷冲刺与待裁决队列

- **Sprint `S01`（已完成）**：[phase10/agile-audit.md](phase10/agile-audit.md) —— 复用旧库完成 strict 0 外推 `2/2 complete`，`verify structure`（`p10-short-c1` 补 `--resource-trace`）达成 **724/724 动作 100% 对齐**；首组 910B3 真机精度 TPOT `+9.6% / +8.7%`、TTFT `+71.9% / +78.2%`；坐实 **FA3 `fa3_api_envelope` 为全系统唯一未与 CPU 拆分的特例**（36 层纯 `SplitFuse::FAInfer` 仅 `1.3 ms`，却叠计 `610.6 ms` 包络 + `618.6 ms` Host/copy）；完整盘清 49 容器 / 130 次 8B 模型重载 / 79 分钟运行账本，并定位 600.6 s 卡死发生在 SGLang 分布式初始化阶段。
- **Sprint `S02`（已完成 · 全指标达标）**：[S02-plan](phase10/sprints/S02-acquisition-workflow-plan.md) · [S02-report](phase10/sprints/S02-acquisition-workflow-report.md) —— 910B3 全新空库 `data/phase10/store-s02-clean/` 单命令全自动闭环 **`2/2 complete`**：原生容器 **49→6（-87.8%）**、8B 模型加载 **130→8（-93.8%）**、原生耗时 **79.0 min → 6.49 min（-91.8%，全程墙钟 9m15.6s）**、卡时 **>9000 → 717.4 card-s**、0 裸轨迹入库、纯残差 `176/176`、缓存复跑 47.2 s（0 采集）、`verify structure` **724/724 匹配**；全部 CPU 门禁（Release/ASan+UBSan CTest 5/5、`clang-format`、`ruff`、Py3.12 & Py3.11 53/53）全绿。
- **Sprint `S03`（已完成 · 全指标达标）**：[S03-plan](phase10/sprints/S03-fa3-pure-kernel-plan.md) · [S03-report](phase10/sprints/S03-fa3-pure-kernel-report.md) —— 彻底删除 `fa3_api_envelope` 特例并统一纯设备核计时（`device_kernel_profiler`）；全新空库 `data/phase10/store-s03-clean/` 6 容器 / 8 次加载 / `391.05 s` 原生收敛 `2/2 complete`；**TTFT 误差从 `+71.9% / +78.2%` 暴跌至 `0.45%–3.34%`**（`c1` `722.15 ms` vs `726.61/741.59 ms`，`c4` `726.10 ms` vs `751.16/722.83 ms`），TPS 误差收敛至 `-5.3%–-7.2%`，TPOT 剩余 `+8.9%–12.6%`（`+8–11 ms`）已定性为 `host-timing` 间接插桩残留；全套 CPU 门禁（Release/ASan+UBSan 5/5、`ruff`、Py3.12 & Py3.11 55/55）全绿。
- **阶段代码审查（R1 → 修复 → R2 一致 `PASS`）**：[review-r1.md](phase10/reviews/review-r1.md)（4 Must Fix + 4 Suggestions）→ `p10-fix-r2` 全部闭环并重建双镜像 → [review-r2.md](phase10/reviews/review-r2.md)（双独立审查与仲裁一致 **`PASS` · 0 Must Fix**）；已于 `cb76daf` / `5b56696` / `0554b0c` 完成分层本地提交（未 push）。
- **Phase 10（已完成 · PASS）**：[phase10/report.md](phase10/report.md) · [review-r4.md](phase10/reviews/review-r4.md) —— R3 捕获的 2 项真实阻塞（`MF-1` `dumper.patch` ARM64 内存序/Dekker/`fork` 缺陷、`MF-2` `timing.py` 9× 样板/`_sync_parent` 读写矛盾/单源漂移）与建议 `#1–#3` 由 `p10-impl-r4` 彻底闭环，R4 双独立审查与仲裁一致裁决 **`PASS`（`0 Must Fix`）**；全链路零 fudging 达成 `0.03%–3.67%` 封印精度、`724/724` 结构对齐（`0` nudge）、空库 `6` 容器 / `9m14s` 闭环，已按授权完成本地分层提交。
- **Phase 11（已完成 · PASS · 🔒 已冻结）**：[phase11/report.md](phase11/report.md) · [review-r2.md](phase11/reviews/review-r2.md) —— 7/7 留出互斥复杂压力场景（长 Prompt 跨 200 页 `extend_naive`、长 Decode、变并发排队、前缀缓存命中、`kv8192` 驱逐、`chunk256`、线上分布切片）全部 `strict` 零外推收敛，21/21 封印 `verify autonomous` 对 3× 无插桩真机中位数核心误差全数 **`< 6%`**（`|P95 TTFT| <= 4.49%`、`|Mean TPOT| <= 5.93%`、`|TPS| <= 4.97%`），3/3 `verify structure` 100% 动作匹配，`--performance-timing` 落盘降 `91%` / 墙钟降 `41–62%` / 畸变降至 `-1.1%..+5.7%`，卡时 `15,265.3 / 28,800 card-s`（53%）；根治 `P11-C1-01`（`ProfilerConfig` 单例）与 `P11-C2-01`（多轴极值前沿 + 无状态 `priming` 含 R1→R2 多步 prefill cohort 拆分与失败晋升闭环），R2 双审全票 `PASS`（`0 Must Fix`、三镜像 `66/66` 全绿），已完成本地提交并冻结 SHA 与三镜像。
- **Phase 12（已完成 · PASS · 🔒 冻结盲测）**：[phase12/report.md](phase12/report.md) · [review-r2.md](phase12/reviews/review-r2.md) —— 严守零代码/零镜像/零库回调与先封后解（48 份封印全早于采集/验真、`132/132` `verify autonomous --sealed-prediction`、跨镜像锚点差 `0.484%`、卡时 `12,017.7 / 28,800 card-s`）：主线 A `17/20`（`85%`，含锚点 `18/21`）全核心指标 `< 6%`（`E_max` 中位 `4.15%`；仅极端 6k–12k 二次 Prompt 阶梯 `6.17%–7.90%`）；主线 B `strict`/`r2` **100% `< 6%`**、`Q4 False-Safety = 0/20`、3 项拒止探针 100% 诚实 fail-fast；R2 双审全票 `PASS`（`0 Must Fix, 0 Suggestions`）。
- **Phase 13（已完成 · PASS · 🛑 触及停止屏障）**：[phase13/report.md](phase13/report.md) · [review-r2.md](phase13/reviews/review-r2.md) —— Stage A 单点修复 3 项多拓扑缺陷（TP4 词表分片 `P13-C1-01`、PD 无状态 `query` `P13-C1-02`、MoE-EP2 DeepEP 全链路 `P13-C2-01`），全量 CPU/三镜像 `70/70 OK` 锁盘冻结，上游裸跑实证排除 `PP2`（HCCL P2P 死锁）；Stage B 18 份先封后解跨配置盲测实现 **Top-1 排序 `12/12 (100%)`、平均 Spearman `ρ=0.9583` / Kendall `τ_b=0.9222`、`Qwen3-8B` 12/12 帕累托前沿 `P=R=J=1.00 / Regret=0.00%`**，15 个物理盲测单元中位误差 **P95 TTFT `3.44%` / Mean TPOT `1.72%` / TPS `1.33%`**；主线 B.1 实证 5 新配置 Tier 1+2 避开 **`-78.69%`** 微探针点数（T1 `-82.52%` / T2 `-68.64%` / 总点 `-53.57%`）；主线 B.2 实证 `TP4 --local-shards` 峰值卡降 **`-75%`**、同负载卡时降 **`-35.7%`**（参考捕获降 **`-41.2%`**）、3/3 盲测全 **`< 4.7%`**（`3.69% / 3.26% / 4.66%`）；R2 双审全票 `PASS`（`0 Must Fix, 0 Suggestions`），历史客观事实 `G2 (53/54, PD W2 rep-1 JIT 特化)` 与 `G7 (29,608.96 card-s / +2.81%)` 已完整核实并透明归档。
- **当前状态**：**已触及 Phase 13 收官停止屏障**，全部 11 笔提交已通过 SSH 推送至 `origin/physics-modeling-and-modernization`，等待用户确认启动 **Phase 14**。

---

## 四、二十八阶段宏观总表（v1.0 基线 + 单机 8×910B3 生产级演进）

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
| **Phase 10** | 冷启动最小全链路闭环与物理对齐诊断 | 诊断轨（空库闭环 + 采集提速 + FA3 纯核 + 全栈观测减负） | [phase-10](phases/phase-10-cold-start-closure-diagnosis.md) | [phase10/plan.md](phase10/plan.md) · [report.md](phase10/report.md) · [review-r4.md](phase10/reviews/review-r4.md) | **已完成（PASS）** |
| **Phase 11** | 复杂调度、长流压力与轻量探针诊断 | 诊断轨（长流/驱逐/分块/Host 粗化；收官冻结 SHA） | [phase-11](phases/phase-11-complex-scheduling-stress-diagnosis.md) | [phase11/plan.md](phase11/plan.md) · [report.md](phase11/report.md) · [review-r2.md](phase11/reviews/review-r2.md) | **已完成（PASS · 🔒已冻结）** |
| **Phase 12** | 同配置“以小搏大”外推与风险诚实度盲测 | 冻结盲测轨（并发/KV/分块/长度扫描） | [phase-12](phases/phase-12-single-config-extrapolation-blind-test.md) | [phase12/plan.md](phase12/plan.md) · [report.md](phase12/report.md) · [review-r2.md](phase12/reviews/review-r2.md) | **已完成（PASS · 🔒冻结）** |
| **Phase 13** | 跨模型、跨拓扑选型排序与三档共享降本 | 短流排雷 → 冻结盲测（TP4/Mistral/PP/PD/MoE-EP） | [phase-13](phases/phase-13-multi-topology-shared-library-blind-test.md) | [phase13/plan.md](phase13/plan.md) · [report.md](phase13/report.md) · [review-r2.md](phase13/reviews/review-r2.md) | **已完成（PASS · 🛑停止屏障）** |
| **Phase 14** | v1.0 对照 `4bd4bca` 基线总账与建议池归拢 | 冻结轨（0 卡时纯汇总 + Inbox 归拢） | [phase-14](phases/phase-14-baseline-ledger-and-closure.md) | `phase14/plan.md` · `phase14/reviews/` | 待做（Phase 13 收官后） |
| **Phase 15** | **【v1.0 分水岭】双准则全仓审查重构（≥3 轮）** | 分水岭重构轨（吸收 P10–14 Inbox + 全仓审视） | [phase-15](phases/phase-15-v1-watershed-quality-refactor.md) | `phase15/` | 待做 |
| **Phase 16** | 全拓扑统一自动补采链与 `--local-shards` 一等化 | 大阶段 II（PD/MoE `EvidenceRule` + TP4 闭环） | [phase-16](phases/phase-16-unified-auto-replenishment.md) | `phase16/` | 待做 |
| **Phase 17** | 建库与预测全链路提速 | 大阶段 II（常驻控制面 + 增量投影拟合 + 合并容器） | [phase-17](phases/phase-17-acquisition-simulation-speedup.md) | `phase17/` | 待做 |
| **Phase 18** | 耗时加权风险校准 + 长上下文与曲线物理化 | 大阶段 II（加权风险 + `RadixCache` + `6k–32k`） | [phase-18](phases/phase-18-weighted-risk-and-long-context.md) | `phase18/` | 待做 |
| **Phase 19** | **【大阶段 II 分水岭】双准则全仓审查重构（≥3 轮）** | 分水岭重构轨（吸收 P16–18 Inbox + 体验/效率回归） | [phase-19](phases/phase-19-epoch2-watershed-quality-refactor.md) | `phase19/` | 待做 |
| **Phase 20** | Ascend ACLGraph 图捕获模式全栈建模与盲测 | 大阶段 III（`graph_replay` + 分桶选图 + Device 盲测） | [phase-20](phases/phase-20-ascend-aclgraph-modeling.md) | `phase20/` | 待做 |
| **Phase 21** | 量化原语与量化模型支持（W8A8 / W4A16） | 大阶段 III（`quant_gemm` + 量化观测与盲测） | [phase-21](phases/phase-21-quantization-primitives-and-models.md) | `phase21/` | 待做 |
| **Phase 22** | DeepSeek MLA 与单机 8 卡满载大模型 | 大阶段 III（`mla_attention` + 8 卡 HCCS + 8 卡 `--local-shards`） | [phase-22](phases/phase-22-deepseek-mla-and-8card-models.md) | `phase22/` | 待做 |
| **Phase 23** | **【大阶段 III 分水岭】双准则全仓审查重构（≥3 轮）** | 分水岭重构轨（吸收 P20–22 Inbox + 架构提纯） | [phase-23](phases/phase-23-epoch3-watershed-quality-refactor.md) | `phase23/` | 待做 |
| **Phase 24** | 可组合调度开关骨架（`prefix + chunk + mixed`） | 大阶段 IV（消除开关组合爆炸式重采） | [phase-24](phases/phase-24-composable-scheduling-templates.md) | `phase24/` | 待做 |
| **Phase 25** | 异步多流计算-通信重叠与资源争用建模 | 大阶段 IV（Dual-Batch/DeepEP 异步 + 争用折扣 + PP2 复验） | [phase-25](phases/phase-25-async-overlap-and-contention.md) | `phase25/` | 待做 |
| **Phase 26** | 投机解码（MTP/EAGLE）与动态流量/路由建模 | 大阶段 IV（Draft+Verify + 统计路由 + 多轮/取消） | [phase-26](phases/phase-26-speculative-decoding-and-dynamic-traffic.md) | `phase26/` | 待做 |
| **Phase 27** | **【大阶段 IV / v2.0 分水岭】全仓终审重构（≥3 轮）与冻结** | 分水岭重构轨（吸收 P24–26 Inbox + v2.0 冻结） | [phase-27](phases/phase-27-v2-watershed-refactor-and-freeze.md) | `phase27/` | 待做 |
| **Phase 28** | v2.0 单机 8 卡全生产栈纯冻结大考与窗口收官 | 纯冻结盲测轨（0 代码改动 + v2.0 最终总账关窗） | [phase-28](phases/phase-28-v2-production-blind-test-and-closure.md) | `phase28/` | 待做 |
