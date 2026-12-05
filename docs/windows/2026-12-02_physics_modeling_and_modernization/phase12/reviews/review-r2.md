# Phase 12 独立审查仲裁定稿（Round 2）

> **仲裁角色**：`p12-rev-merge-r2`（独立第三仲裁者，汇裁 `p12-rev-a-r2` 与 `p12-rev-b-r2` 并对照实时硬盘工件逐项抽查复核）  
> **审查基线**：分支 `physics-modeling-and-modernization`，代码冻结 SHA `cd50eb7f007aedf00167f98f0a16dfe1bacd3434`，文档基线 `HEAD = cae433995b627245d7fa5711f5b7a0d45b87ef51`，冻结共享库 Release `f11668fe0988446ea84d080a20c1e4dc`  
> **审查对象**：[review-r1.md](review-r1.md)、[report.md](../report.md)、[stage4_analyze.py](../../../../../data/phase12/analysis/scripts/stage4_analyze.py) 及 `data/phase12/` 实时落盘工件

---

## 一、总体结论

- **终裁结论**：**`PASS`**（`Must Fix = 0`，`Suggestions = 0`）
- **核心判断**：
  - **Round 1 全部 3 项阻塞（`MF-1`、`MF-2`、`MF-3`）与 3 项建议（`Sug #1–#3`）均已 100% 精准闭环**：双审（`p12-rev-a-r2` 与 `p12-rev-b-r2`）各自独立核验并一致裁定 `PASS (Must Fix = 0, Suggestions = 0)`；仲裁者对照原始逐请求验真 JSON、`accuracy.json`、`extrapolation_audit.json`、`freeze_audit.json`、`budget.json` 及磁盘 `mtime` 独立抽查，确认全部修订内容与机器真源 100% 吻合且未引入统计口径污染。
  - **严守 `0 card-s` 冻结收口纪律与全部 G1–G6 出口门禁**：`git diff cd50eb7 -- src/ tests/ docker/ docs/design/ AGENTS.md .agents/` 为 `0` 字节；Release 二进制、三套 Docker 镜像、冻结共享库、受保护历史数据（`phase10` / `phase11` / `physics-probing/phase1`）以及 Stage 1–3 全部预测/封印/真机参考/验真产物均 `0` 改动；现场 `0` 孤儿容器、`src/` 下 `0` 测试或阶段脚本、零触碰 `.personal/` 与 `docs/note.md`、未执行 `git commit`/`push`。Phase 12 满足全部收口条件，可正式通过。

---

## 二、四层质量审计摘要

### 第一层（逻辑设计 · 核心：物理归因诚实度、单源真实性与冻结时间屏障）
- **物理归因纠偏彻底坐实（`MF-1` 闭环）**：[report.md](../report.md#L155-L162) 已严格依据原始逐请求验真 JSON 将 `Median TPOT` 显著负偏拆分为两类独立物理成因——① `p12-azure-32-kv16384`（中位重复 `rep3`：预测 `17/32 < 100 ms` [`17/32 <= 95 ms`] 中位 `91.51 ms` vs 真机 `15/32 < 100 ms` [`14/32 <= 95 ms`] 中位 `100.70 ms`；逐请求中位 `-3.20%`，尾部 `-10.92%` / `rep1 -13.55%`）与 `p12-azure-128-kv16384`（中位重复 `rep1`：预测 `66/128 < 100 ms` [`65/128 <= 95 ms`] 中位 `90.51 ms` vs 真机 `56/128 < 100 ms` [`46/128 <= 95 ms`] 中位 `102.51 ms`；三重复逐请求中位 `-4.89% / -3.34% / -3.48%`，尾部 `-12.73% ~ -15.95%`）确系 `100 ms` 双峰阶跃附近跨分位所致；② `p12-var-concurrency-r4` 全部三重复均为 `9/16 < 100 ms + 7/16 >= 100 ms`（零跨阶跃），中位重复 `rep2` 的 `-7.23%` 实由第 3 波 `r-9..r-12` 实测 `96.70 ms` vs 预测 `89.69 ms`（`-7.25%`）占据排序第 6–9 位直接驱动，且如实分列 `rep1`（`[-3.12%, -1.75%]`，`Median TPOT -3.00%`）与 `rep3`（`r-1..r-12` 12/16 请求 `-6.99% ~ -8.25%`）。彻底消除跨重复混拼与失实推论，契合 `AGENTS.md` §3 实验诚实原则。
- **零过滤外推台账闭环且零口径污染（`MF-3` 闭环）**：[extrapolation_audit.json](../../../../../data/phase12/analysis/extrapolation_audit.json) 的 `unfavorable_and_extrapolated_points` 现完整收录 `p12-azure-256-kv16384`（`repeats = 0`、`flags = ["high_extrap_ratio_gt_2", "constant_extrapolated_gt_0", "transition_band_gt_0"]`、`max_extrapolation_ratio = 3.150959`、`constant_extrapolated_steps = 195152`、`transition_band_steps = 576`，核心误差/CV 置 `null`，`top3_axes` 完整），使机读真源与 `plan.md` G5 及 [report.md](../report.md#L263) 完全统一；同时复核 `risk_honesty_correlations`、`r_gated_pareto`（`inf` 准入 `20/20`、4 档实跑 `4/4` `true`）与 `four_quadrant_audit`（`1 / 16 / 3 / 0`，`Q4 = 0`）完全未受离线无参考样本污染。
- **先封后解时间屏障双端闭环（`Sug #2` 闭环）**：[freeze_audit.json](../../../../../data/phase12/analysis/freeze_audit.json#L118-L125) 新增 `min_verify_output_mtime_utc = "2026-12-05T00:57:16Z"`，以 `00:52:11Z < 00:57:16Z <= 02:34:38Z`（严格晚于封存 `+305 s`）把 132 份验真产物的左边界也纳入机器强校验，并同步更新于 [report.md](../report.md#L33) 与 [L63](../report.md#L63)。

### 第二层（逻辑设计 · 减法：严守 `0 card-s` 最小范围修订）
- Round 2 精准落实 R1 划定的极简边界：仅局部修订 `report.md` 与 `stage4_analyze.py` 并执行一次只读 Stage 4 聚合（**`0 card-s`**），未重跑任何 Stage 1/2/3 任务、未触碰任何源码/测试/镜像/二进制/共享库或历史资产，无多余支线或平行摘要。

### 第三层（代码与账本实现 · 干净度：单源一致、零工程噪音）
- [stage4_analyze.py](../../../../../data/phase12/analysis/scripts/stage4_analyze.py) 的三处局部改动（[L322-L348](../../../../../data/phase12/analysis/scripts/stage4_analyze.py#L322-L348)、[L788-L826](../../../../../data/phase12/analysis/scripts/stage4_analyze.py#L788-L826)、[L894-L908](../../../../../data/phase12/analysis/scripts/stage4_analyze.py#L894-L908)）保持纯标准库、扁平直白写法，无冗余防御校验；[report.md](../report.md#L130) 表 4.1 `p12-prefix-scale-r8` 查表加速比已更正为 **`17.3×`**（`accuracy.json`: `17.31`），全表 22 行与机器真源单源一致。

### 第四层（代码与报告工艺 · 现代质量与可读性）
- [report.md](../report.md) 口径清晰、信息密度均衡：表注 [L135](../report.md#L135) 已将 14 项新采场景的纯 CPU CLI 全墙钟加速比拆分为单容器 **`2.86×–6.08×`** 与 3× 完整采集 **`8.56×–18.21×`**；[L272](../report.md#L272) 已补全两份截断 `cost-gaps.json` 实测计数（`896 / 10,824` 与 `1 / 1`）；全部 `17 / 17` 相对路径链接 `0` 断链。

---

## 三、`Must Fix`

无（**`0` 项**）。

---

## 四、`Suggestions`

无（**`0` 项**）。

---

## 五、验证复核与双审仲裁摘要

### 5.1 R1 阻塞项与建议闭环核验总表

| R1 编号 | 级别 | R1 问题描述 | R2 修复位置 | 仲裁者实时磁盘独立抽查结果 | 状态 |
| :---: | :---: | :--- | :--- | :--- | :---: |
| **MF-1** | Must Fix | `report.md` §4.3 混拼 `r4` `rep1/rep2` 且物理归因与逐请求数据相悖 | [report.md:155-162](../report.md#L155-L162) | 直读 9 份 `verify/auto-controlled-p12-{var-concurrency-r4,azure-32-kv16384,azure-128-kv16384}-rep{1,2,3}/result.json` 逐请求复算：`azure-32` `rep3`（`17/32` vs `15/32 <100 ms`，`91.51` vs `100.70 ms`）、`azure-128` `rep1`（`66/128` vs `56/128 <100 ms`，`90.51` vs `102.51 ms`）及 `r4` 三重复恒为 `9/16 + 7/16`、`rep2` 第 3 波 `r-9..r-12`（`89.69` vs `96.70 ms`，`-7.25%` 占排序第 6–9 位）与全部尾部/中位数字 100% 吻合 | **CLOSED** |
| **MF-2** | Must Fix | 表 4.1 `p12-prefix-scale-r8` 查表加速比抄错为 `17.6×` | [report.md:130](../report.md#L130) | 已改为 **`17.3×`**；核对 `accuracy.json` `speedup_vs_native_makespan_cost_query = 17.31`（`cpu_cost_query_s = 0.4688`），一致 | **CLOSED** |
| **MF-3** | Must Fix | `extrapolation_audit.json` 遗漏唯一 `transition_band > 0` 场景 `p12-azure-256-kv16384` | [stage4_analyze.py:788-826](../../../../../data/phase12/analysis/scripts/stage4_analyze.py#L788-L826)、[extrapolation_audit.json](../../../../../data/phase12/analysis/extrapolation_audit.json) | 实时账本现含 `22` 条，其中 `transition_band_steps > 0` 精确为 `1` 条（`p12-azure-256-kv16384`: `repeats=0`, `max_extrapolation_ratio=3.150959`, `constant_extrapolated_steps=195152`, `transition_band_steps=576`, 误差/CV 全 `null`），且 `n=20` 统计与四象限零污染 | **CLOSED** |
| **Sug #1** | Suggestion | 表注 `2.5×–11×` 混合单容器与 3× 墙钟加速比 | [report.md:135](../report.md#L135) | 按 `budget.json` 14 项新采场景独立重算：单次中位 `73.4–569.8 s`（单容器 `73.3–577.8 s`）加速 **`2.86×–6.08×`**，3× 总计 `220.2–1,708.4 s` 加速 **`8.56×–18.21×`**，精确一致 | **CLOSED** |
| **Sug #2** | Suggestion | `freeze_audit.json["temporal_barrier"]` 补齐验真输出左边界 | [stage4_analyze.py:322-348](../../../../../data/phase12/analysis/scripts/stage4_analyze.py#L322-L348)、[freeze_audit.json:118-125](../../../../../data/phase12/analysis/freeze_audit.json#L118-L125)、[report.md:33,63](../report.md#L63) | 独立扫描 132 份 `verify/auto-*/result.json` 磁盘 `mtime`，确认最早落盘 `2026-12-05T00:57:16Z`（`00:52:11Z < 00:57:16Z <= 02:34:38Z`），与 JSON 和报告一致 | **CLOSED** |
| **Sug #3** | Suggestion | 保留 `p12-boundary-prefix-bounded-curve` 截断 `cost-gaps.json` 计数 | [stage4_analyze.py:894-908](../../../../../data/phase12/analysis/scripts/stage4_analyze.py#L894-L908)、[extrapolation_audit.json](../../../../../data/phase12/analysis/extrapolation_audit.json)、[report.md:272](../report.md#L272) | 直读两份原始 `cost-gaps.json` 与 `collect_gaps_summaries` 确认 `gaps-strict`（`status="truncated"`, `896` 唯一 / `10,824` 命中）与 `gaps-controlled`（`status="truncated"`, `1` 唯一 / `1` 命中）完全吻合 | **CLOSED** |

### 5.2 仲裁者实时复核与双审一致性说明
- **不可变冻结与现场洁净抽查**：
  - `git diff cd50eb7 -- src/ tests/ docker/ docs/design/ AGENTS.md .agents/` 输出 **`0` 字节**；`git status --short` 仅含 `status.md` 修改与 `phase12/` 阶段文档（未触碰 `.personal/` 与 `docs/note.md`，未执行 `git commit`/`push`）；
  - Release 二进制 `data/phase11/build/prologue` 实时 SHA-256 = `dcd548e6675fe705dd16358be9c0665d6b7283fd52b4ee1667408d913d5af734`（匹配）；`freeze_audit.json` `g1_and_g2_gate_passed = true`（`data/phase10`、`data/phase11`、`data/physics-probing/phase1` 变更均 `0`）；`docker ps -a --filter name=prologue` 为空；`src/` 下 `*test*`/`*phase12*` 文件数为 `0`；
  - 磁盘 `mtime` 独立复核 `sealed/`（最晚 `00:52:11Z`）、`predictions/`（最晚 `00:52:11Z`）、`references/`（`00:52:29Z..02:33:53Z`）、`verify/auto-*/result.json`（132 份，`00:57:16Z..02:34:38Z`）与 `budget.json`（`42` 容器 / `12,017.74 card-s`）原封未动；`report.md` 全部 `17 / 17` 相对链接 `0` 断链。
- **双审仲裁结论**：`p12-rev-a-r2` 与 `p12-rev-b-r2` 在严格隔离条件下均独立核实 R1 全部 6 项（`MF-1..MF-3` + `Sug #1–#3`）及冻结不变量，无任何分歧，一致裁定 **`PASS`（`Must Fix = 0`，`Suggestions = 0`）**；经仲裁者复核无误，正式定稿并清除临时草稿 `review-r2.a.md` 与 `review-r2.b.md`。
