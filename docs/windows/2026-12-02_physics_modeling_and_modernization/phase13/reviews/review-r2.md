# Phase 13 Round 2 独立审查仲裁意见（`review-r2.md`）

> **仲裁角色**：`p13-rev-merge-r2`（基于独立盲审草稿 `p13-rev-a-r2` 与 `p13-rev-b-r2`，逐项对照实时代码树、磁盘全量 `138` 份 `execution.json`、`data/phase13/analysis/` 机审脚本与 4 份对账 JSON、[freeze-manifest.json](../../../../data/phase13/freeze-manifest.json)、[report.md](../report.md)、冻结镜像与 4 个受保护历史目录独立复验定稿；全程只读、`0 card-s`）  
> **审查准绳**：[AGENTS.md](../../../../AGENTS.md) §1/§3/§5、[swarm-workflow.md](../swarm-workflow.md) §4（四层双支柱质量宪法）、[review-r1.md](review-r1.md)（R1 仲裁指令与冻结禁令）  
> **范围边界确认**：Coordinator 的 Phase 14–28 路线图与窗口治理文档变更（`outline.md` / `swarm-workflow.md` / `status.md` / `log.md` / `phases/phase-14..28-*.md`）不属 `p13-impl-r2` 范围，非冻结违例；`.personal/` 与 `docs/note.md` 全程零触碰。

---

## 一、总体结论（Overall Verdict）

**`PASS`（双审 2:0 全票通过，零 `Must Fix`，零新增 `Suggestions`；R1 全部 4 项 `MF-1`..`MF-4` 与 3 项报告侧 `Sug-1`..`Sug-3` 100% 闭环；全量冻结资产与历史受保护目录 `0` 变更；`0 card-s` 新容器消耗）**

1. **R1 全部 4 项 `Must Fix`（`MF-1`..`MF-4`）与 3 项报告侧 `Suggestions`（`Sug-1`..`Sug-3`）经仲裁独立磁盘复验 100% 关闭**：
   - [ledger.py:164](../../../../data/phase13/analysis/ledger.py#L164) 与 [reconcile_ledgers.py:38](../../../../data/phase13/analysis/reconcile_ledgers.py#L38) 已修正为 `inputs.physical_devices` 优先、回退 `inputs.deployment.physical_devices`，对磁盘全量 **`138/138`** 份 `execution.json` 与 `ASCEND_(RT_)?VISIBLE_DEVICES` 交叉断言 **`0/138` 失配**；
   - 经纯内存拦截（零落盘写入）重跑 `reconcile_ledgers.main()` 实证，全部 4 份机审 JSON（`budget.json`、`shared_library_savings.json`、`local_shards_audit.json`、`isolation_audit.json`）**4/4 严格幂等**（忽略时间戳字段逐键全等），完整保留历史在线漏计基线 `prior_buggy_total_card_s = 18962.251`、`runs_corrected = 68` 并清除了首轮误标在 4 个 `explore` 运行上的 `prior_buggy_card_s`；
   - 全部 4 份机审 JSON 与 [report.md](../report.md) 在总账（`143` 容器 / `13,577.971 s` / `29,608.956 card-s` / `+2.81%`）、分阶段与分配置明细、Stage B0 逐毫闭合（`12,815.698 + 67.595 + 254.955 = 13,138.248`）、5/5 参数反事实无截断 `basis` 公式、`local_shards_audit.json` 4× 对账（`321.497 card-s` / `0.588×`）、Mistral W2 `rep-1` 标注与 3× 中位 `TPOT MAPE = 3.54%`、以及 Stage A 子上限超支说明上 100% 严丝合缝，全文 **`0` 处 R1 过期旧数残留**。
2. **Stage A/B 冻结资产与环境红线 100% 不可变**：
   - R2 仅改动授权范围内的 `data/phase13/analysis/{ledger.py,reconcile_ledgers.py,budget.json,shared_library_savings.json,local_shards_audit.json,isolation_audit.json}` 与 [report.md](../report.md)；
   - `src/`、`tests/`（`freeze-manifest.json` 登记的 **9/9** 文件 SHA-256 100% 匹配）、`docker/`、`docs/design/`、`AGENTS.md`、`.agents/`、`data/phase13/build/prologue`、冻结三镜像、`freeze-manifest.json`、`sealed/`、`references/`、`verify/`、`releases/`、`store/`、`local-shards-store/` 与 4 个受保护历史目录（`56,505` 文件）均 **`0` 变更**；`0` 新建/孤儿容器、`src/` 下 `0` 测试文件、Worker `0` `git commit`/`push`。
3. **透明历史治理豁免项（移交 Coordinator / 用户显式签发豁免后收官）**：
   - **`G2 (PARTIAL FAIL: 53/54)`**（`qwen3-8b-pd-1p1d / W2 / rep-1` 触发 `alloc_extend_kernel` Triton JIT 装载，诚实判为 `reference_loaded_specializations`，`0` 封印失配、`54/54 separate`，合格 `rep-2/rep-3` `CV = 2.07%`）与 **`G7 (PARTIAL FAIL: +2.81% / +808.96 card-s)`**（实核 `29,608.956 > 28,800.00 card-s`；另 Stage A 实耗 `6,360.934 > 5,600.00` 子上限 `+760.934 card-s`）属 Stage B 不可逆既成物理事实，已在 `isolation_audit.json`（`all_gates_passed: false`）、`budget.json` 与 `report.md` 100% 诚实披露，严禁且未通过重跑 NPU 容器掩盖，符合交由 Coordinator / 用户显式记录治理豁免（waiver）后进入 Phase 14 的全部科学诚实与账本精度要求。

---

## 二、四层质量审计摘要（先审真实运行逻辑，再审代码工艺与实证闭环）

> 注：Stage A 全部生产源码（7 文件）、回归测试（2 文件）、Release 二进制与三镜像工艺已于 [review-r1.md](review-r1.md) §2 通过四层全绿审查且经本轮 SHA-256 核验 `0` 变更；本节聚焦 R2 纯 CPU 账本对账链路到 Phase 14 v1 基准总账下游消费的真实运行逻辑与文档核算质量。

### 第一层（逻辑设计 · 核心）：真实对账工作流与跨账本单一真相 — **PASS**

沿“磁盘 `138` 份 `execution.json` → `reconcile_ledgers.py` → 4 份权威机审 JSON → Phase 14 v1 基准总账与 `report.md`”真实端到端数据流穿透检查 [ledger.py](../../../../data/phase13/analysis/ledger.py) 与 [reconcile_ledgers.py](../../../../data/phase13/analysis/reconcile_ledgers.py)：

1. **物理计费设备归属唯一真相与运行期硬校验（`MF-1`）**：
   - [ledger.py:164](../../../../data/phase13/analysis/ledger.py#L164) 与 [reconcile_ledgers.py:38](../../../../data/phase13/analysis/reconcile_ledgers.py#L38) 统一采用 `inputs.get("physical_devices") or (inputs.get("deployment") or {}).get("physical_devices")`：单卡微探针子会话以自身顶层 `inputs.physical_devices = [0]` 计 `1×`，多卡 `capture run` 顶层无该键时回退到 `inputs.deployment.physical_devices` 计 `N×`。
   - [reconcile_ledgers.py:42-47](../../../../data/phase13/analysis/reconcile_ledgers.py#L42-L47) 从每个容器 `attempts[*].command` 解析 `ASCEND_(RT_)?VISIBLE_DEVICES=` 并强制校验设备集合与基数双等，随后于 [reconcile_ledgers.py:90-91](../../../../data/phase13/analysis/reconcile_ledgers.py#L90-L91) 硬断言覆盖全部 `138` 份 `execution.json`——在真实执行语义上封死设备键写反、漏扫或静默漂移。
   - [reconcile_ledgers.py:57-83](../../../../data/phase13/analysis/reconcile_ledgers.py#L57-L83) 继承既有 `reconciliation_audit.prior_buggy_*` 基线并按 `r.get("prior_buggy_card_s", r["card_s"])` 与重算真值比对，既锁住原始在线漏计总账 `18,962.251 card-s` 与 `runs_corrected = 68` 不被二次运行覆写，又清除 R1 首轮误标在 4 个 `explore` 运行上的 `prior_buggy_card_s`，达成严格幂等。
2. **跨账本单一消费与逐毫闭合不变式（`MF-2` & `MF-3`）**：
   - `reconcile_budget()` 输出的权威 `budget` 直接驱动 `reconcile_savings(budget)` 与 `reconcile_isolation(budget)`，杜绝二次独立口径漂移；
   - [reconcile_ledgers.py:170-173](../../../../data/phase13/analysis/reconcile_ledgers.py#L170-L173) 硬断言 Stage B0 三项拆分之和 `warm_new_total + cold_anchor_total + tp2_delta == stage_b0_total`（`12,815.698 + 67.595 + 254.955 == 13,138.248`）；
   - [reconcile_ledgers.py:244-281](../../../../data/phase13/analysis/reconcile_ledgers.py#L244-L281) 新增 `reconcile_local_shards()` 复用同一 `read_execution_metrics()` 直读 6 份磁盘 `execution.json`，彻底消除 `local_shards_audit.json` 脱轨漏乘 `4×` 的结构断裂（`full_4card_rt_capture_card_s: 80.374 → 321.497`，`card_s_ratio_ls_over_full: 2.353 → 0.588`）。
3. **报告口径诚实对齐（`MF-4` & `Sug-1..3`）**：
   - [report.md](../report.md) 全部表格、汇总段落、Stage B0 闭合注释与 §8.2 建议值与 4 份 JSON 逐位一致；§3.3 清晰区分 `rep-1` 逐请求 TTFT 爬坡序列与 3× 中位 `TPOT MAPE = 3.54%`；§7.1 透明交代真实 Stage A `6,360.93 > 5,600` 子上限超支及与不可变 `freeze-manifest.json` 快照 `5,200.73` 的差额根源。

### 第二层（逻辑设计 · 减法与零历史兼容）— **PASS**

- [reconcile_ledgers.py:211](../../../../data/phase13/analysis/reconcile_ledgers.py#L211) 删除无物理依据的隐式 `min(2.0, ...)` 硬截断，令 5/5 参数反事实条目严格遵循各自 `basis` 线性比例公式，消除了暗黑常量与公式文本自相矛盾；
- `qwen3-8b-tp2` 显式拆分 `performance_cost_reuse_card_s: 0.0`（Phase 11 只读成本库零改动复用）与 `extend_naive_template_delta_card_s: 254.955`（克隆库模板增量），不建平行账本、不留兼容壳；
- 严守 R1 冻结边界：`Sug-3`/`Sug-4` 两项生产 `src/` 微建议均未越界合入 R2，规范移交 Phase 15。

### 第三层（代码实现 · 干净度与清除工程噪音）— **PASS**

- `ledger.py` 仅单行精准修复设备键优先级；`reconcile_ledgers.py` 的全部校验均位于读取磁盘原始 `execution.json` 外部文件与跨账本不变量边界（`ASCEND_(RT_)?VISIBLE_DEVICES` 断言、`exec_verified == 138`、Stage B0 闭合断言），无多余防御与工程噪音；
- `report.md` 全文正则扫描 **`0` 处 R1 过期数值残留**，生产源码树 `src/` 下 `0` 测试文件。

### 第四层（代码实现 · 现代工艺与文档实证严谨性）— **PASS**

- `reconcile_ledgers.py` 控制流自上而下直白优雅（`reconcile_budget` → `reconcile_savings` → `reconcile_local_shards` → `reconcile_isolation`），职责切分清晰，沿用 `datetime.timezone.utc` 兼容宿主机 Python 3.9，纯 CPU 毫秒级幂等收敛；
- `report.md` 表述克制精准，所有指标、路径链接与原始磁盘产物一一对应。

---

## 三、`Must Fix`

无（`0` 项阻塞缺陷）。

---

## 四、`Suggestions`（非阻塞）

无本轮新增建议。

- [review-r1.md](review-r1.md) §4 报告侧 `Sug-1`..`Sug-3` 已全部在本轮 `report.md` 中规范落实；
- [review-r1.md](review-r1.md) §4 生产源码侧 2 项微建议——① `spans.py:451` 在未来 MoE-EP2 `--local-shards` 场景下涵盖 `local_peer_services`（已登记于 [report.md:236](../report.md#L236)）、② `host_calls.py:187` 收敛 `isinstance(context, dict)`——按冻结纪律保留于 Phase 15 分水岭重构蓄水池，本轮零触碰 `src/`。

---

## 五、双审仲裁、独立复核与治理豁免清单

### 5.1 双审交叉仲裁对照表

| 核验维度 | Reviewer A (`p13-rev-a-r2`) | Reviewer B (`p13-rev-b-r2`) | 仲裁核实与裁决 |
| :--- | :---: | :---: | :--- |
| **总体结论与阻塞项** | `PASS`（`0` MF、`0` 新 Sug） | `PASS`（`0` MF、`0` 新 Sug） | **2:0 一致采纳 `PASS`** |
| **`MF-1` 设备优先级、138/138 校验与幂等** | ✅ CLOSED | ✅ CLOSED | **仲裁独立实证 CLOSED**：`0/138` 失配、`4/4` JSON 纯内存重跑幂等、`68` 修正、`18,962.251` 基线保留、`29,608.956 card-s` 精确吻合 |
| **`MF-2` `local_shards_audit.json` 4× 对账** | ✅ CLOSED | ✅ CLOSED | **仲裁独立实证 CLOSED**：6/6 `execution.json` 实核 `321.497 card-s` / `0.588`（`-41.2%`），同负载 `0.643`（`-35.7%`） |
| **`MF-3` `shared_library_savings.json` 截断与闭合** | ✅ CLOSED | ✅ CLOSED | **仲裁独立实证 CLOSED**：移除 `min(2.0)`，5/5 `basis` 吻合（PD `51.40`、累计 `244.31`/`1.87%`），`qwen3-8b-tp2` 拆分 `0.0 + 254.955`，Stage B0 `13,138.248` 精确闭合 |
| **`MF-4` `report.md` 3 处误差与旧数清零** | ✅ CLOSED | ✅ CLOSED | **仲裁独立实证 CLOSED**：表 7.1 墙钟 `3,119.3 s` / `13,578.0 s` 及全部明细精确对齐；§3.3 `rep-1` + 3× 中位 `TPOT MAPE 3.54%` 对齐 `accuracy.json`；§7.1 披露 Stage A `6,360.93 > 5,600` 与 `freeze-manifest` 差额；全文 `0` 过期旧数 |
| **`Sug-1..3` 落实与 `Sug-4` 边界** | ✅ CLOSED | ✅ CLOSED | **仲裁独立实证 CLOSED**：G6 标注、`scheduler_pp_mixin.py:1197`、§8.2 `local_peer_services` 移交注记均已落实，`src/` 零触碰 |
| **全量冻结资产与 4 受保护历史目录不可变性** | ✅ PASS | ✅ PASS | **仲裁独立实证 PASS**：9/9 源码/测试 + 二进制 + 3 镜像 + Stage A/B 资产 + 56,505 历史文件全 0 变更，0 容器 |
| **既成历史偏差移交（`G2 53/54`、`G7 +2.81%`）** | 透明记录，移交豁免 | 透明记录，移交豁免 | **一致采纳**：见 §5.3 显式治理豁免移交表 |

### 5.2 仲裁独立磁盘实证复核清单（全只读、`0 card-s`）

| 复核项 | 仲裁独立实测结果 | 状态 |
| :--- | :--- | :---: |
| **`138/138` `execution.json` 设备真值与 `budget.json`** | 独立遍历 `data/phase13/**/*.json` 共 `138` 份 `execution.json`，按 `inputs.physical_devices` 优先回退 `inputs.deployment.physical_devices` 比对 `ASCEND_(RT_)?VISIBLE_DEVICES` **`0/138` 失配**；`budget.json` 总计 `143` 容器、`13,577.971 s`、**`29,608.956 card-s`**（`stage_a=6,360.934`, `stage_b0=13,138.248`, `stage_b05=1,933.450`, `stage_b2=8,176.324`）；`runs_corrected = 68`（含 `prior_buggy_card_s` 条数恰好 `68`），4 个 `explore` 运行均无 `prior_buggy_card_s`（`1003.505` / `622.737` / `2203.929` / `1063.884`），原始基线 `18,962.251` 完整保留 | ✅ |
| **4 份机审 JSON 纯内存幂等性** | 通过 monkeypatch `Path.read_text`/`write_text` 零落盘运行 `reconcile_ledgers.main()`，剥离 `*_at_utc` 后对比磁盘：`budget.json`、`shared_library_savings.json`、`local_shards_audit.json`、`isolation_audit.json` **4/4 `True`** | ✅ |
| **`local_shards_audit.json` 与 `shared_library_savings.json`** | 6/6 `local-shards` `execution.json` 实测 `full_4card_rt = 321.497 card-s`、`ratio = 0.588`、同负载 `389.508 / 605.402 = 0.643`、`full_4card_rt_all = 321.471`、`q32b = 272.168`；`shared_library_savings.json` 5/5 `basis` 逐项吻合（`tp1=28.86`, `tp4=26.60`, `mistral=73.91`, `pd=51.40`, `moe=63.54`，累计 `244.31 / 13,060.01 = 1.87%`），Mistral 直测 `1,795.35` / 探针 `1,063.884` / 节余 `5.97%` & `3.63%`，`qwen3-8b-tp2` 拆分 `0.0 + 254.955`，Stage B0 精确闭合 `13,138.248` (`closed_exact: true`) | ✅ |
| **`report.md` 逐项交叉核对与过期数清零** | 表 7.1 全部 4 阶段容器数、墙钟（`3,119.3 s` / `5,326.1 s` / `1,451.2 s` / `3,681.4 s` / 总 `13,578.0 s`）及全部分配置卡秒与 `budget.json` 逐位一致（含 `S_pre = 21,432.6`、§8.2 `~6,711 card-s`）；`accuracy.json` 核实 Mistral W2 `tpot_mape_median_pct = 3.535` 与 §3.3 吻合；§7.1 披露 Stage A `6,360.93 > 5,600`（`+760.93`）及与 `freeze-manifest.json`（`5,200.725`）差额 `+1,160.21`；全文扫描 R1 过期旧数 **`0` 命中**（`95.74%` 为 `90/94` Tier 1 节余率，非旧数 `5.74%`） | ✅ |
| **冻结源码、二进制、镜像与实验资产不可变性** | `HEAD = 6c2b693`（`0` 暂存、`0` Worker 提交）；`git diff 6c2b693 -- src/ tests/ docker/ docs/design/ AGENTS.md .agents/` 仅含冻结的 9 个 `src/`/`tests/` 文件且 **9/9 SHA-256** 与 `freeze-manifest.json` 完全一致；`data/phase13/build/prologue` SHA-256 `6506df8786bcc996...`（mtime `05:03:00Z`）匹配；三镜像 ID（`714f7f2cf777`, `bf4d717c7f8f`, `8166e16f3533`）一致；`freeze-manifest.json` (`05:30:55Z`)、`sealed/` (`20`, max `09:27:56Z`)、`references/` (`659`, max `10:30:42Z`)、`verify/` (`55`, max `10:30:59Z`)、`releases/` (`586`, max `09:16:21Z`)、`store/` (`21,556`, max `07:24:37Z`)、`local-shards-store/` (`1,668`, max `09:05:33Z`) 在 R2 全程 `0` 改动 | ✅ |
| **4 个受保护历史目录与环境红线** | 实时调用 `ledger.verify_protected_dirs()` 验证 `data/phase10` (`17,531`)、`data/phase11` (`35,608`)、`data/phase12` (`1,403`)、`data/physics-probing/phase1` (`1,963`) 共 **`56,505` 文件全部 `clean = true`**；`docker ps -a` **`0`** `prologue`/`mf_store`/`phase13` 容器；`src/` 下 **`0`** 测试文件；`.personal/` 与 `docs/note.md` 零触碰 | ✅ |

### 5.3 移交 Coordinator / 用户的透明历史治理豁免项（严禁再跑容器）

| 门禁 | 客观既成事实（已 100% 如实入账，零掩饰） | 科学影响与治理处置建议 |
| :---: | :--- | :--- |
| **`G2` (`53/54`)** | 54 次 `verify autonomous` 达成 **`0` 封印失配、`54/54 separate`（零训练泄漏）**，其中 `53/54` 达成 `compared / qualified / separate / []`；唯 `qwen3-8b-pd-1p1d / p13-w2-mixed-staggered / rep-1` 因 rank 1 首次加载 `sgl_kernel_npu.mem_cache.allocator.alloc_extend_kernel` Triton JIT 被引擎诚实判定为 `reference_loaded_specializations`。合格 `rep-2 / rep-3` 稳定收敛（`CV = 2.07%`，`Emax = 3.44%`）。 | 属不可逆单次参考执行事件；发现时精确卡秒已超硬停线，未补跑第 4 次容器避免二次透支。`isolation_audit.json`（`verify_autonomous_100pct_pass: false`）与 `report.md` 完整透明留档，建议显式签发历史豁免。 |
| **`G7` (`+2.81%`)** | 全阶段经 138/138 `execution.json` 精确重算总耗 **`29,608.956 card-s`**，超出 `28,800.00 card-s` 硬上限 **`+808.956 card-s`（`+2.81%`，`102.81%`）**；其中 Stage A 真实实耗 `6,360.934 card-s` 亦超出其 `5,600.00` 子上限 `+760.934 card-s`（不可变冻结快照 `freeze-manifest.json` 仍保留当时在线账面 `5,200.725`）。4 个历史受保护目录（`56,505` 文件）`0` 变更、`0` 孤儿容器。 | 唯一根因为在线追踪 `ledger.py:164` 漏回退 `inputs.deployment.physical_devices` 导致实时低估；发现后立即停派一切 NPU 容器（R2 严格 `0 card-s`），并已修复追踪与对账工具以防后续 Phase 复发。建议显式签发 `+2.81%` 历史预算超支豁免后正式进入 Phase 14。 |
