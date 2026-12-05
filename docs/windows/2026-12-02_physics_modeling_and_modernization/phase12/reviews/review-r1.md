# Phase 12 独立审查仲裁定稿（Round 1）

> **仲裁角色**：`p12-rev-merge-r1`（独立第三仲裁者，汇裁 `p12-rev-a-r1` 与 `p12-rev-b-r1` 并对照实时硬盘工件逐项复核）  
> **审查基线**：分支 `physics-modeling-and-modernization`，代码冻结 SHA `cd50eb7f007aedf00167f98f0a16dfe1bacd3434`，文档基线 `HEAD = cae433995b627245d7fa5711f5b7a0d45b87ef51`，冻结发布 `f11668fe0988446ea84d080a20c1e4dc`  
> **审查对象**：[plan.md](../plan.md)、[report.md](../report.md) 及 `data/phase12/` 全量实时落盘工件

---

## 一、总体结论

- **终裁结论**：**`REDO`**（`Must Fix = 3`，`Suggestions = 3`）
- **核心判断**：
  - **实验执行、冻结纪律与盲测科学链路 100% 通过（严禁重跑 Stage 1/2/3 或重采任何 NPU 样本）**：经双审独立验真及仲裁者直读实时工件复核，**G1（零代码/镜像/库回调）、G2（先封后解时间屏障 + `48/48` `PredictionSeal.read()` + `132/132` `verify autonomous`）、G3（跨镜像最大核心偏差 `0.484%`）、G6（`42` 容器 `12,017.74 / 28,800 card-s`、仅卡 `[0, 1]`、现场洁净）全部实证过关**；主线 A 核心精度（`17/20 < 6%`、四大拐点保真、Prompt `6k/8k/12k` 超限边界）与主线 B 统计结论（4 档/8 阈值帕累托 100% 吻合、Spearman/Kendall/Pearson、4 分桶、3 单轴阶梯、`Q4 = 0` 零虚报安全、3 项拒止探针与 `0` 例 `zero_anchor_violation`）全部成立。
  - **3 项阻塞均为 `0 card-s` 的报告事实勘误与 Stage 4 机读台账单源一致修复**：① `report.md` §4.3 对 `p12-var-concurrency-r4` `Median TPOT -7.23%` 混拼跨重复数据并给出与原始逐请求数据相悖的物理归因；② `report.md` 表 4.1 `p12-prefix-scale-r8` 查表加速比抄录错误（`17.6×` vs 实算 `17.31×`）；③ `extrapolation_audit.json["unfavorable_and_extrapolated_points"]` 漏列全矩阵唯一触发分段仿射过渡带（`transition_band = 576`）的 `p12-azure-256-kv16384`，导致机读账本与 `plan.md` G5 / `report.md` §6.2 割裂。
  - **R2 执行边界**：仅局部修订 `phase12/report.md` 与 `data/phase12/analysis/scripts/stage4_analyze.py` 并重跑一次只读 Stage 4 聚合（**`0 card-s`**），绝不触碰源码、冻结二进制/镜像/库、密码学封印、预测或真机参考。

---

## 二、四层质量审计摘要

### 第一层（逻辑设计 · 核心：真实盲测执行链路、冻结隔离与科学诚实度）
- **先封后解与零回调经操作系统级证据坐实**：`git diff cd50eb7 -- src/ tests/ docker/ docs/design/ AGENTS.md .agents/` 为 `0` 字节；Release 二进制、三镜像 ID 与冻结共享库 `release_sha256` pre/post 100% 匹配；受保护目录 `data/phase10`（17,531 文件）、`data/phase11`（35,608 文件）、`data/physics-probing/phase1`（1,963 文件）变更数均为 `0` 且与 Phase 11 训练集 46 个请求 ID 零交集。磁盘 `mtime` 独立证明时间屏障成立：`seal*.json` 最晚写于 `2026-12-05T00:52:10Z`（`seal-manifest.json` `00:52:11Z`），严格早于 Stage 2 最早参考文件 `00:52:29Z` 与 Stage 3 最早验真文件 `00:57:16Z`；`48/48` 封印验签与 `132/132` 端到端验真全数通过。
- **物理外推与风险局限剖析诚实，但 §4.3 存在 1 处归因失实**：主线 B 坦率披露了全集 Spearman $\rho = +0.2678$（步数占比负相关 `-0.1459 / -0.1437`）受无权低耗时 Host/H2D 步骤稀释的机制局限，以及 Prompt `6k/8k/12k` 二次注意力超限与 8 项单次重复 `>= 6%` 瞬态抖动。但在 §4.3 解释 `Median TPOT` 偏差时，将 `p12-var-concurrency-r4` `rep1` 的逐请求误差带（`[-3.12%, -1.75%]`）错拼到 `rep2` 的 `-7.23%` 指标上，并归因于实际未发生的“第 8/9 条边界请求跨越插队阶跃”（见 **MF-1**），违反 `AGENTS.md` §3 科学诚实原则。

### 第二层（逻辑设计 · 减法：冻结克制与资产复用）
- 全程严守零代码回调、零多余支线、零历史兼容与零筛选剔除；复用 19 份合格 Phase 1 参考（+ 1 份 `azure-32-kv8192/capacity-trial` 交叉核对）并以 3× `p12-parity-long-prompt` 跨镜像锚点（最大核心偏差 `0.484%`）证伪镜像漂移，免去 `> 22,000 card-s` 重复长流采集；42 个新鲜容器全数一次通过（`0` 重试、`0` 失败），实耗 `12,017.74 card-s`（硬上限 `41.7%`）。

### 第三层（代码与账本实现 · 干净度：单源一致与无静默遗漏）
- 一次性聚合与编排脚本严格隔离于 `data/phase12/analysis/scripts/`，`src/` 下 `0` 污染；`stage4_analyze.py` 原语分层（`HARDWARE_GLOBAL_PRIMS` / `TOPOLOGY_LINK_PRIMS`）、`cv_pct`、分位数插值与 Spearman/Kendall/Pearson 置换检验公式经双审独立复算无误。
- 存在 2 处真实单源一致性缺口：① 表 4.1 人工抄录 `p12-prefix-scale-r8` 查表加速比将 `17.31×` 误写为 `17.6×`（**MF-2**）；② `stage4_analyze.py:787` 仅遍历 `all_native_ids`，将唯一命中 `transition_band = 576 > 0`（且 `max_ratio = 3.151 > 2.0`、`constant_extrapolated = 195,152`）的 `p12-azure-256-kv16384` 遗漏在 `extrapolation_audit.json["unfavorable_and_extrapolated_points"]` 之外（**MF-3**）。

### 第四层（代码与报告工艺 · 现代质量与可读性）
- `report.md` 结构清晰、表格紧凑、17 个相对路径链接 0 断链，明确区分 `1×` 与 `3×` 场景并直白披露纯 CPU CLI 双容器冷启动开销；`stage4_analyze.py` 纯标准库实现、结构平直。另有 3 项非阻塞严谨度打磨建议见 §四。

---

## 三、`Must Fix`（阻塞项，共 3 项，均 `0 card-s`）

### MF-1：`report.md` §4.3 对 `p12-var-concurrency-r4` `Median TPOT -7.23%` 的物理归因混拼不同重复且与原始逐请求数据矛盾
- **位置**：[report.md](../report.md#L154)
- **实测证据（直读 `data/phase12/verify/auto-controlled-p12-{var-concurrency-r4,azure-32-kv16384,azure-128-kv16384}-rep{1,2,3}/result.json`）**：
  1. **`p12-var-concurrency-r4` 不存在双峰 50% 分位跨阶跃，且原句混拼了 `rep1` 与 `rep2`**：
     - **`rep1`**：16 条请求逐请求 TPOT 误差为 `[-3.12%, -1.75%]`（中位 `-2.49%`），但其 `Median TPOT` 误差仅 **`-3.00%`**（`89.70` vs `92.48 ms`）、`Mean TPOT -2.46%`、`TPOT MAPE 2.46%`；预测与真机同为 `9/16` 位于低峰（`<= 95 ms`）、`7/16` 位于高峰（`101–104 ms`），零跨阶跃；
     - **`rep2`（给出主表 `Median TPOT -7.23%`、`Mean TPOT -3.85%`、`TPOT MAPE 3.86%` 的中位重复）**：预测与真机仍同为 `9/16` `< 100 ms` + `7/16` `>= 100 ms`（第 8/9 条排序请求均在 `< 100 ms` 低峰内，未跨过 `~101–105 ms` 插队阶跃）；真实成因是第 3 波 `r-9..r-12` 四条请求在真机实测 `96.70 ms` vs 预测 `89.69 ms`（**真实逐请求误差 `-7.25%`**，全 16 条误差范围 `[-7.25%, -2.16%]`），直接拉动中位数产生 `-7.23%`；
     - **`rep3`**：真机 `r-1..r-12` 共 12 条请求出现 `-6.99% ~ -8.25%` 慢跑（逐请求中位 `-7.74%`，`Median TPOT -8.14%`）。
  2. **真正发生双峰 50% 分位跨阶跃的是 `azure-32-kv16384` 与 `azure-128-kv16384`**：
     - **`p12-azure-32-kv16384`**（中位重复 `rep3`，`Median TPOT -9.13%`）：预测 `17/32` `< 100 ms`（`17/32 <= 95 ms`，中位 `91.51 ms`），真机 `15/32` `< 100 ms`（`14/32 <= 95 ms`，中位 `100.70 ms`）；逐请求中位误差 `-3.20%`、`TPOT MAPE 3.68%`（单请求尾部达 `-10.92%`，`rep1` 达 `-13.55%`）；
     - **`p12-azure-128-kv16384`**（中位重复 `rep1`，`Median TPOT -11.71%`）：预测 `66/128` `< 100 ms`（`65/128 <= 95 ms`，中位 `90.51 ms`），真机 `56/128` `< 100 ms`（`46/128 <= 95 ms`，中位 `102.51 ms`）；三重复逐请求中位误差分别为 `-4.89% / -3.34% / -3.48%`（3× 中位 `Mean TPOT -4.30%`、`TPOT MAPE 4.37%`，并诚实注出个别请求尾部偏差 `-12.73% ~ -15.95%`）。
- **影响**：在冻结科学审计报告中传递与原始逐请求数据直接相悖的物理归因，违反 `AGENTS.md` §3 实验诚实度底线。
- **最小改法**：改写 `report.md:154`，将“双峰 50% 分位跨阶跃”主例锚定至 `azure-32-kv16384` 与 `azure-128-kv16384`（明确区分单次重复逐请求分布与 3× 中位汇总，并如实注明尾部单请求偏差）；单独如实陈述 `var-concurrency-r4`（`rep1` `[-3.12%, -1.75%]` / `Median TPOT -3.00%`；`rep2` 无 `100 ms` 跨峰，系 `r-9..r-12` 实测 `96.70` vs 预测 `89.69 ms` [`-7.25%`] 驱动 `Median TPOT -7.23%`；`rep3` 12/16 请求 `-6.99% ~ -8.25%`）。

### MF-2：`report.md` 表 4.1 `p12-prefix-scale-r8` 查表加速比数值抄录错误
- **位置**：[report.md](../report.md#L129)
- **实测证据**：表 4.1 末列写为 `` `17.6×` 查表 ``，而权威账本 `data/phase12/analysis/accuracy.json` 中 `scenarios["p12-prefix-scale-r8"]["speedup_vs_native_makespan_cost_query"] = 17.31`（原始重算 `8,114.3549 ms / 468.822220 ms = 17.308×`）。其余 21 行经逐格复核均与 `accuracy.json` 一致。
- **影响**：主精度总表与机器真源直接矛盾（偏大 `0.3×`）。
- **最小改法**：将 `report.md:129` 的 `17.6×` 改为 **`17.3×`**。

### MF-3：`extrapolation_audit.json["unfavorable_and_extrapolated_points"]` 遗漏 `p12-azure-256-kv16384`（全矩阵唯一 `transition_band > 0` 场景）
- **位置**：[stage4_analyze.py](../../../../data/phase12/analysis/scripts/stage4_analyze.py#L786-L821) 与 [extrapolation_audit.json](../../../../data/phase12/analysis/extrapolation_audit.json)
- **实测证据**：`plan.md` §2.2 第 3 条与门禁 `G5` 要求在 `extrapolation_audit.json` 零过滤台账中保留全部 `max_extrapolation_ratio > 2.0` 或 `constant_extrapolated > 0` / `transition_band > 0` 的场景。因 `stage4_analyze.py:787` 仅遍历 `all_native_ids`，`extrapolation_audit.json["unfavorable_and_extrapolated_points"]` 缺失了 `p12-azure-256-kv16384`（实测 `max_extrapolation_ratio = 3.151`、`constant_extrapolated = 195,152`、`transition_band = 576`），导致机读台账中 `transition_band_steps > 0` 条目数为 `0`，与 `report.md` §6.2（第 253–255 行）相左。
- **影响**：机读真源与合同 `G5` / 报告正文口径割裂，下游自动审计将漏检全阶段唯一分段仿射过渡带实证样本。
- **最小改法**：在 `stage4_analyze.py:786-821` 中追加纳入 `p12-azure-256-kv16384`（`repeats = 0`，核心误差/CV 字段置 `None`，`flags = ["high_extrap_ratio_gt_2", "constant_extrapolated_gt_0", "transition_band_gt_0"]`，完整写入 `max_extrapolation_ratio`、`constant_extrapolated_steps`、`transition_band_steps` 与 `top3_axes`），并**仅重跑一次只读 `stage4_analyze.py`（`0 card-s`）**刷新 `data/phase12/analysis/` JSON 账本。

---

## 四、`Suggestions`（非阻塞改进建议，共 3 项）

1. **拆分全容器墙钟加速比单次与 3× 口径（`report.md:134`）**：当前表注 `2.5×–11×` 混合了 1× 与 3× 对比口径；实算相对**单次**新鲜真机容器（中位墙钟 `73.4–569.8 s`，单容器 `73.3–577.8 s`）纯 CPU CLI 加速比为 **`2.86×–6.08×`**，相对 **3× 完整采集**（`220.2–1,708.4 s`）加速比为 **`8.56×–18.21×`**，建议拆开写明。
2. **收紧 `freeze_audit.json["temporal_barrier"]` 验真左边界（`stage4_analyze.py:323`）**：当前仅比对 `max_seal_ts < stage3["completed_at_utc"]`（`02:34:38Z`）；建议借重跑 `stage4_analyze.py` 之便，同步写入 132 份 `verify/auto-*/result.json` 最早文件系统 `mtime`（实测 `2026-12-05T00:57:16Z`，严格晚于封存 `305 s`），以 `min_verify_output_mtime_utc` 闭环左端点校验。
3. **保留 `p12-boundary-prefix-bounded-curve` 截断 `cost-gaps.json` 计数（`stage4_analyze.py:888-895`）**：`data/phase12/predictions/gaps/p12-boundary-prefix-bounded-curve{,-controlled}/` 在命中 `template_gap` 前亦落盘了 `status="truncated"` 的 `cost-gaps.json`（分别含 `896` 与 `1` 条唯一缺口、`10,824` 与 `1` 次命中）；重跑 `stage4_analyze.py` 时可顺手在 `collect_gaps_summaries` 对应条目附加 `truncated_cost_gaps_unique` / `truncated_cost_gaps_hits` 字段。

---

## 五、验证复核与双审仲裁摘要

### 5.1 仲裁者实时复核摘要
- **独立复核范围**：实时执行 `git diff cd50eb7`、`git status --short`，直读并交叉核对 `data/phase12/analysis/{freeze_audit,parity_check,accuracy,extrapolation_audit,budget}.json`、`data/phase12/sealed/seal-manifest.json`、`data/phase12/verify/stage3_summary.json`、`data/phase12/predictions/{controlled,gaps}/`、`verify/auto-controlled-p12-{var-concurrency-r4,azure-32-kv16384,azure-128-kv16384}-rep{1,2,3}/result.json` 与 `stage4_analyze.py`，并核验 `sealed/`、`references/`、`verify/` 磁盘 `mtime`。
- **实测关键数据确认**：`git diff` `0` 字节；`48` 份封印与 `132/132` 验真全过；磁盘 `mtime` `max_seal 00:52:11Z < min_ref 00:52:29Z < min_verify 00:57:16Z`；`accuracy.json` 全 22 行除 `p12-prefix-scale-r8`（`17.31` vs 报告 `17.6×`）外 100% 吻合表 4.1；`budget.json` `42` 容器 `6,008.87 s / 12,017.74 card-s`（`41.7%`）；20 份非探针 `cost-gaps.json` 共 `99,956` 条唯一缺口（加 2 份探针截断 `896 + 1` 共 `100,853` 条）。

### 5.2 双审分歧仲裁说明
| 议题 | Reviewer A | Reviewer B | 仲裁裁定与理由 |
| :--- | :---: | :---: | :--- |
| **`report.md:154` `r4` `Median TPOT` 归因失实** | Must Fix (#1) | Must Fix (#1) | **采纳为 MF-1**：双审独立发现且经逐请求实测坐实，并统一校正了 `azure-32` / `azure-128` 在 `<= 95 ms` 与 `< 100 ms` 口径下的精确计数 |
| **`report.md:129` `prefix-scale-r8` `17.6×` 抄错** | Must Fix (#2) | Must Fix (#2) | **采纳为 MF-2**：双审一致且经 `accuracy.json` 与原始 `cost_query_ns` 证实应为 `17.3×` |
| **`extrapolation_audit.json` 漏记 `azure-256`（`transition_band=576`）** | Must Fix (#3) | Suggestion (#2) | **采纳为 MF-3**：`plan.md` §2.2 / G5 明确要求 `extrapolation_audit.json` 零过滤保留所有 `transition_band > 0` 样本；当前机读台账该项为 `0` 且与 `report.md` §6.2 矛盾，且已因 MF-1/MF-2 进入 `0 card-s` R2，理应一并根治 |
| **表注容器加速比 / 时间屏障左端点 / 截断 `cost-gaps` 摘要** | Sug #1–3 | Sug #1, #3 | **全部保留为 Suggestions #1–3**：不阻塞门禁，但均有真实磁盘数据支撑，顺手即可在 R2 同步打磨 |
| **G1–G3, G6 与其余全部核心数据** | PASS | PASS | **一致确认 PASS**：零安全审计式假想反例、零多余防御要求；R2 严禁触碰任何冻结资产或重跑 Stage 1/2/3 |
