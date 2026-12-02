# Phase 1 独立审查报告（Round 2 定稿） · p1-review-gemini-r2 / p1-rev-merge-gemini-r2

> **审查目标**：Round 2 交付物 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase1/report.md`（616 行）与 `/home/prologue/data/physics-probing/phase1/`（脚本、定向补采原始数据、派生分析 JSON、`manifest.json`、预检与正式参考）
> **基线与权限**：`physics-modeling-and-modernization` @ `96b518f`；Step 5 独立审查与 Step 7 独立核验合稿均仅写入本审查报告（并在定稿后删除临时建议文件 `review-r2.gpt-suggestions.md`），未修改任何源码、脚本、原始数据、计划或报告，未执行 `git add`/`commit`/`push`，全程未读取或触碰 `.personal/` 与 `docs/note.md`。
> **路径约定**：下文 `scripts/`、`raw/`、`inputs/`、`preflight/`、`references/`、`manifest.json` 均相对 `/home/prologue/data/physics-probing/phase1/`，`phase1/` 相对 `docs/windows/2026-12-02_physics_modeling_and_modernization/`。

---

## 1. 总体结论（Overall Verdict）

### **PASS**

Round 2 实现（`p1-impl-gpt-r2`）严格按 `phase1/reviews/review-audit-r1.md` 的 8 项确认阻塞项（6 项 Confirmed Must Fix + 2 项 Missed Blockers）完成了定向 NPU 补采与全链路离线重算，且保留了全部已验证完好的 Round 1 资产（24/24 正式无重型插桩参考、35/35 CPU 模板预检与主计算/通信扫描）。经只读隔离容器（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）内全量复算与端到端离线脚本重放（10/10 派生 JSON 与 `report.py` 输出均与磁盘产物逐字节一致），确认 **8/8 项 Round 1 阻塞项均已真实闭环，无新增阻塞缺陷，主仓代码闭包与 Git 边界保持零污染**，可以签收并进入 Phase 2。

- **Must Fix（阻塞项）**：`0`
- **Suggestions（非阻塞建议）**：`5`（主要为面向 Phase 2/3 消费方的建模口径提示、原生 LM Head 路径留出补证与报表细化建议）

---

## 2. Round 1 阻塞项逐条闭环核验（Round 1 Blocker Closure Verification）

下表及分条核验对照 `phase1/reviews/review-audit-r1.md` 中的全部 8 项阻塞项（Confirmed Must Fix #1–#6 与 Missed Blockers #1–#2）：

| 编号 | Round 1 阻塞项 | 修复方式 | 核验状态 | 独立复核关键证据 |
| :--- | :--- | :--- | :--- | :--- |
| **MF-1** | `auxiliary.py` 冷/热对照窗口与队列条件不对称 | 定向 NPU 重跑 + 离线重算 | **CLOSED** | `r2-ew` (196)、`r2-rope` (224)、`r2-embedding` (585) + `r2-embedding-queue-retry` (3) 全部 `queued_single_v2`、`k=1`、32/32 队列有效；`tp_local` 冷/热中位比由 `0.1355` 恢复为 `1.0701 [0.9585, 1.1585]` |
| **MF-2** | FA3 API 包络混入 Decode 纯设备服务对账 | 离线分解与口径重构 | **CLOSED** | `raw/fa3-host-evidence.json` 从 `host-prompt-32` 实证提取同步与在核时长；`decode-reconciliation.json` 与 `report.md:505-524` 拆列非 FA3 设备 (`11.09–12.22 ms`)、FA3 API 包络 (`14.02–16.39 ms`) 与残差 (`52.10–74.61 ms`) |
| **MF-3** | Attention `kv_write` 冷标签、`metadata` 相位与 CANN Extend 路径失配 | 定向 NPU 重跑 + 数值核验 | **CLOSED** | `r2-attention` 132 行 `kv_write` 全部 512 MiB 驱逐且队列有效，132 行 `metadata` 仅 Extend 含 `.max().item()`；`r2-cann` 2D 输入在 `page_size=128` 通过 FA3/SDPA 等价核验 (`max_abs=0.0/0.000488`)，`page_size=16` 全零失败诚实标为缺口 |
| **MF-4** | Grouped GEMM 偏斜留出混入 13/55 训练集重复向量 | 纯离线重算 | **CLOSED** | `analyze.py:415-445` 按精确 `counts` 拆分 13 对 `duplicates` 与 42 对 `distinct`，`report.md:96-103` 单列有符号 Δ 区间（`hot50 -15.33…17.54%`、`hot80 -8.21…28.70%`）与 `max_expert_load` |
| **MF-5** | 满机 8 卡缺稳态对齐测量、窗口时间戳与同卡基准 | 定向 8 卡重跑 + 离线重算 | **CLOSED** | `r2-load-full` 5 段 × 6 s 混合重负载（累计 30.01–30.02 s，202–330 W，39–61 °C，活动窗每卡 5–6 个遥测点均为 `1800.0 MHz`，采样中未观测到降频），Unix 纳秒时间戳对齐遥测（`during` 中位/最大间隔 `1311.96 / 2970.13 ms`），按卡 `0/2/4` 同卡基准报告偏移 |
| **MF-6** | `phase1/report.md` 缺失分组留出、共享域实证与外推边界 | 纯离线重构报告 | **CLOSED** | 补齐 Dense 7 组留出与 `within_marginal_bounds`、88 对同形状比 `1.0000`、Exp 1D 线性拟合与融合/分离交叉、Embedding 拆节与零系数/首尾 shard、HCCL/EP/P2P 拟合与字节口径、`pageable`/`pinned` NUMA 搬运及 Tier 1/2/3 交接表 |
| **MB-1** | Exp 2B D2D 缺 `lead` 与热复用致发射泡倒挂及 64 MiB L2 幻觉 | 定向 3 卡 D2D 重跑 + 离线重算 | **CLOSED** | `r2-d2d-{0,2,4}`（每卡 24 行、768/768，三卡共 2304/2304 窗口队列有效）消除小载荷发射泡（`≤256 KiB` 六组中位 `0.76–0.83 µs`、逐载荷中位 `0.70–1.18 µs`），冷组 64/256 MiB HBM 实测 `1201–1255 GB/s`（拟合 `1232–1271 GB/s`，留出 `<1.9%`），旧 `copy-*` D2D 已剔除 |
| **MB-2** | Exp 3B Host 缺区间 `median/IQR/p95`、Decode `run_batch` 与驱动轴 | 纯离线重算与报告重构 | **CLOSED** | `host-axes.json` 扩展至 4 类 `HOST_ROLES`（756 `scope_phase` / 4150 坐标桶）；`report.md:390-503` 交付受控 Prefill/Decode `run_batch`、关键子 scope（含 `kv_pages=512`）与 `host-long` 发射/队列碎片 `median/IQR/p95` 及驱动轴辨识结论 |

### 逐项独立核验细节

1. **MF-1（`auxiliary.py` 冷/热统一协议）**
   - 代码核对：`scripts/device.py:62-134` 新增 `verify_queue=True`（在 `lead()` 后记录 `queued` 事件，于 `end.record()` 后检查 `not queued.query()` 确保计时调用提交时队列未排空，并记录 `window_start_unix_ns` / `window_end_unix_ns`）；`scripts/auxiliary.py:19-39,216-241` 将 `ew`、`rope`、`embedding` 统一为 `k=1`、`lead=compute_lead(repeats=2)`、热组 `prepare=calls[0]`、冷组 `prepare=evict`（`512 MiB` 独立读/写搬运）。
   - 原始数据复算：`r2-ew`（196 行）、`r2-rope`（224 行）、`r2-embedding`（588 行中 585 行 `32/32` 通过，3 行分别为 `qwen/TP4/M=4/zipf/shard0/hot` `30/32`、`mistral/TP2/M=4/zipf/shard0/cold` `31/32`、`mistral/TP8/M=1024/zipf/shard0/hot` `31/32`）与 `r2-embedding-queue-retry`（补测上述精确 3 行，均 `32/32` 通过、`rejected_queue_windows=0`）。`analyze.py:482-513` 合并后精确得到 `588` 个唯一键、零重复。
   - 冷/热分布复算：`r2-ew` 98 对中位比 `1.1101 [0.9890, 1.7495]`（CV `14.45%`）；`r2-rope` 112 对中位比 `1.0766 [0.9367, 1.5370]`（CV `8.51%`）；`r2-embedding` `tp1` 42 对中位比 `1.1227 [0.9965, 4.5939]`（峰值 `4.59×` 对应 `synthetic/TP1/M=4096/uniform` 热组 L2 命中 `16.40 µs` vs 驱逐后 HBM `75.34 µs`，物理机制合理）；`tp_local` 252 对中位比 `1.0701 [0.9585, 1.1585]`（CV `4.43%`），彻底消除 R1 的 `0.1355`（最低 `0.0940`）倒挂。

2. **MF-2（FA3 API 包络与纯设备服务拆分）**
   - 轨迹与系数核对：独立重读 `raw/host/host-prompt-32/.../timing/rank-0/record.json` 复核 `raw/fa3-host-evidence.json`，确认 `prefill` `scope=52`（`model.layers.1.self_attn.attn`）耗时 `18655.10 µs`、线程 99 最长连续在核 `16956.78 µs`、含 14 次同步/拷贝/发射调用；`decode` `scope=241` 耗时 `876.18 µs`、线程 99 最长连续在核 `490.00 µs`、于 `+444.23 / +567.82 µs` 触发 `aclrtSynchronizeStream + aclrtMemcpy`。`frozen-coefficients.json` 中 `decode-False`/`decode-True`/`extend-False`/`extend-True` 均标记 `observation="fa3_api_envelope"` 与 `uniform` 口径；`phase1/report.md:63-75` 明确说明零系数、常数截距稀释与大工作集 `≥256 MiB` 的 `2.26–2.30 µs/MiB` 带宽斜率。
   - 对账复算：独立核验 `decode-reconciliation.json` 与 `reconcile.py:143-284`，四场均 510 Decode 步、零缺项，拆列结果与 `report.md:509-512` 完全一致：
     - `long-decode-c1`（6 条）：非 FA3 设备 `11.67–11.70 ms`、FA3 API 包络 `15.99–16.39 ms`、扣两项后残差 `62.54–71.60 ms`；
     - `long-decode-c4`（24 条）：`12.19–12.22 ms` / `15.77–16.02 ms` / `64.78–68.78 ms`；
     - `qwen8-tp4-long-decode-c4`（24 条）：`11.29–11.32 ms` / `15.89–16.19 ms` / `64.36–74.61 ms`；
     - `mistral7-tp2-long-decode-c4`（24 条）：`11.09–11.09 ms` / `14.02–14.24 ms` / `52.10–59.64 ms`。

3. **MF-3（Attention `kv_write`、`metadata` 与 CANN Extend）**
   - `r2-attention/rank-0.jsonl`（268 行）中有效 `kv_write` 132 行（`cache="cold"`、`eviction_read_bytes=536870912`、`k=1`、`lead=True`、`lead_pending=32/32`）与 `metadata` 132 行（Decode `q_length_host_sync=False` 中位 `250.55 µs`；Extend `q_length_host_sync=True` 中位 `741.48 µs`），末尾 4 行首次尝试的 CANN decode 由 `analyze.py:485-486` 正确排除。`reconcile.py:116-117` 实际消费修正后的 `kv_write`（Decode `b=1` `2.16–2.81 µs`、`b=4` `2.30–2.47 µs`），`baseline_summary.py:138-161` 已纳入自检。
   - `r2-cann/rank-0.jsonl`（12 行，`exit_code=0`）：CANN Decode `lead=False, settle_before_event=0`（冷组 `70.06 / 106.33 µs`）；CANN Extend 使用 2D `[b*q, H_q*128]` 并与 FA3 及 CPU FP32 SDPA 逐元素校验，实测 `page_size=16` 输出首 token 全零（`max_abs=1.0 / 0.0869`、`equivalent=False`），`page_size=128` 通过核验（`max_abs=0.0 / 0.000488`、对 FP32 SDPA `0.002589 / 0.000330`、冷组 `151.80 / 218.63 µs` 随工作量正常增长）。`report.md:78-92,615` 如实披露 `page_size=16` 覆盖缺口与首次尝试退出日志，科学诚实度高。

4. **MF-4（Grouped GEMM 偏斜分离）**
   - 核验 `analyze.py:415-445`、`micro-analysis.json["fits"]["moe-skew"]` 与 `report.md:96-103`：`hot50` 与 `hot80` 各准确拆分 13 对 `duplicates`（Δ `-1.22…0.32%` / `-1.56…0.23%`）与 42 对 `distinct`（Δ `-15.33…17.54%` / `-8.21…28.70%`，单专家最大行 `4–2048` / `5–3277`，均在训练轴范围内 `42/42`），并明确指出峰值负载偏斜效应及当前样本不足以辨识独立峰值系数。

5. **MF-5（满机 8 卡稳态对齐负载与同卡基准）**
   - 核验 `r2-load-full/run.log`（8 rank 物理卡 `0–7`、绑核与 `MPOL_BIND` NUMA 映射全部精确匹配 `WorkerPlacement`）、`r2-load-full/rank-{0..7}.jsonl`（208 行）与 `r2-load-full/telemetry.log`（2106 行，含 `card_start_unix_ns` / `card_end_unix_ns`）。
   - 逐段复核 Card 0 时间轴：`before` (`40.95..41.51 s`) 后执行 5 段各约 6 s 混合重负载（每段约 `24.3k–24.5k` 次 GEMM M=4/1024 + FA3 混合调用；卡 0 五段 `soak` 累计 `30.009 s`，起止跨度 `32.101 s`，段间含同步与 `during` 采样窗口）并在每段末同步采样 `during`（`seg 1..5`），随后紧接 `after`（`74.13..74.65 s`）。活动窗内 8 卡每卡捕获 `5–6` 个顺序遥测采样点（`during` 窗口距最近遥测中位/最大间隔 `1311.96 / 2970.13 ms`），温度由空闲 `33–41 °C` 升至 `39–61 °C`、功耗由 `~90 W` 升至 `202–330 W`，所有活动窗遥测点均为 `1800.0 MHz`，采样中未观测到降频。
   - 5 个 `during` 段延迟跨段稳定（8 卡中位：`M=4` `93.26–93.28 µs`、`M=1024` `474.10–474.17 µs`、`FA3` `468.03–474.95 µs`）；同卡单跑对比（卡 `0/2/4`）在 `report.md:197-207` 完整呈现（GEMM 偏移 `-1.52%..+0.98%`，FA3 API `+0.11%..+11.84%` 且诚实标注未独立归因）。

6. **MF-6（`phase1/report.md` 交接完整度）**
   - 逐节复核 `phase1/report.md` 与底层 JSON：Dense 7 子组×4 模型（含 `within_marginal_bounds`、`moe-tp4` 全越界 `0/66`、88 对同 `(N, K)` 实测比 `1.0000 [0.9940, 1.0270]`；`mistral-tp2` 51 点含 44 个投影点与 7 个 `F.linear` LM Head 点，原生 `torch.matmul` LM Head 留出与等价性补证见 §4 建议 #5）、Exp 1D 线性拟合与 Qwen/Mistral `separate/fused` 交叉（`M=16` `6.98×/3.47×` vs `M=4096` `0.48×/0.53×`）、Embedding 独立成节（`tp1`/`tp_local` 留出、零系数披露、28 组相对 Qwen 比值与 12 行 `TP8, M=4096` 首尾 shard 机制）、HCCL 字节语义与 12 组分段拟合（同/跨 NUMA 分列）+ 5 组 EP/P2P 拟合 + 全部 10 行 P2P 原值、H2D/D2H `pageable`（远端 D2H `+31–33%`）vs `pinned`（`-14 = -EFAULT` 标注），以及第 3 节 9 类原语 Tier 1/2/3 交接表与外推边界均已齐全且数值准确。

7. **MB-1（Exp 2B D2D 排队与冷/热重测）**
   - 核验 `r2-d2d-{0,2,4}/rank-0.jsonl`（每卡 24 行、768/768，三卡共 72 行、2304/2304 窗口队列有效，全部 `k=1`、`lead=compute_lead(repeats=2)`、`verify_queue=True`）：三卡结果高度一致，`64 B–256 KiB` 逐载荷中位降至 `0.70–1.18 µs`（六组冷/热汇总中位 `0.76–0.83 µs`，无小载荷发射泡与倒挂），`64 MiB` 热/冷分别为 `28.33–30.40 µs`（L2 命中）vs `108.64–111.78 µs`（HBM `1201–1235 GB/s`），`256 MiB` 热/冷均溢出 L2 收敛至 `427.62–430.55 µs`（HBM `1247–1255 GB/s`），冷组大载荷拟合启动 `2.80–3.05 µs`、带宽 `1232–1271 GB/s`（`16/256 MiB` 留出误差 `0.01%–1.90%`）。旧 `copy-*` D2D 行已排除。

8. **MB-2（Exp 3B Host 分布、Decode `run_batch` 与驱动轴）**
   - 核验 `host-analysis.json`（22 rank 记录）、`host-axes.json`（4150 坐标桶 / 756 `scope_phase` 摘要）与原始 `record.json` 抽样复算（`host-long` r0 Decode `run_batch` 63 步中位 `107.52 ms`、t148 `halSqTaskSend` 57933 次中位 `0.64 µs`；`host-members-{1..8}` 与 `host-prompt-{32..4096}` `process_batch_result` 与 `prepare_for_extend` 逐点精确一致）。`report.md:355-503` 完整交付 Prefill/Decode `run_batch`、关键纯 Host 子 scope（含父子角色与 `kv_pages=512`）、`host-long` 双 rank 高频发射/队列分布（`median/IQR/p95`）及可辨识驱动轴结论与 Phase 3 观测边界。
   - 附：Round 1 的两项非阻塞建议（C1 `overlaps=0` / C4 排队 / `azure-128-kv8192` `capacity-trial` `rc=137` 与 `elapsed_ns=788279820`、`coverage.json` `historical_stops` 及 `-14 = -EFAULT` 说明）亦已一并合入。

---

## 3. Must Fix（阻塞项）

无（`0` 项）。

---

## 4. Suggestions（非阻塞建议）

以下 5 项不构成阻塞、无需触发 Round 3 重做，沉淀供 Phase 2/3 设计参考或后续文档微调：

1. **D2D `large_copy_fit` 的 2 点训练集与 `1 MiB` 过渡档说明**（`scripts/transport_analysis.py:101-103`、`phase1/report.md:314-323`）
   - `large_copy_fit` 选取 `payload >= 4 MiB`（仅 `4/16/64/256 MiB` 4 个点）并按 `rows[::2]` 交替切分，因此单段拟合实际仅用 `[4 MiB, 64 MiB]` 2 个点。冷组受 L2 驱逐保护，在 `[16, 256] MiB` 留出误差仅 `0.01%–1.90%`（斜率 `1232–1271 GB/s` 可信）；但热组两点均落于 L2 内，导致表中热组 `大载荷拟合 GB/s` 显示 `5088–5565 GB/s`，而其在 L2 溢出的 `256 MiB` 留出误差达 `74.4%–76.5%`（记录于 `transport-analysis.json` 但未展示在表旁）。另 `256 KiB`（`1.16 µs`）至 `1 MiB`（热 `4.24` / 冷 `4.85 µs`）存在明显核启动跳变。建议 Phase 2 消费 D2D 曲线时仅采信冷组 HBM 斜率，并关注 `256 KiB → 1 MiB` 的启动阶梯。
2. **HCCL 低载荷段弱可辨识斜率、近平台边界与算法字节口径提醒**（`scripts/transport_analysis.py:19-41`、`phase1/report.md:287-300`）
   - 交替训练切分下，`hccl-02 all_gather` 在 `split=16384` 的低段仅含 2 个训练点（`4 KiB = 39.91 µs`、`16 KiB = 51.70 µs`）得出 `1.04 GB/s`，`hccl-02 reduce_scatter` 低段平台抖动（`46–58 µs`）得出 `100.77 GB/s`；高载荷段则稳定得多（留出中位误差 `0.85%–6.35%`）。同时 `hccl-01234567 reduce_scatter` 高段 `131.49 GB/s` 系按每 rank 64 MiB **输入**口径折算（对应 8 MiB 输出分片约 `16.4 GB/s`）。报告已注明分片字节口径，建议 Phase 2 建模集合通信时统一换算为算法有效传输字节，并**按操作、卡组与载荷窗口区分处理**：仅对实测近平台的低载荷段（如 `hccl-0123 all_gather`/`reduce_scatter` 首尾比 `0.96×`/`1.03×`、`hccl-02 reduce_scatter` `1.10×`）采用常数启动项，而对低段内已具显著载荷依赖的曲线（如 `hccl-01 all_reduce` 在 `4→64→256 KiB` 间由 `38.09 → 54.38 → 94.18 µs` 上升 `2.47×`，`hccl-01 reduce_scatter` 在 `≤1 MiB` 间上升 `3.03×`）保留载荷依赖斜率。
3. **Decode 残差对照句的场景口径与负载差异对齐**（`scripts/report.py:782-795`、`phase1/report.md:523`）
   - 第 5 节正文将 `host-long`（Qwen3-8B TP2 c4，36 层）与“正式参考中扣除两栏后的请求残差区间中心中位 `67.43 ms`”并列；独立复算该 `67.43 ms` 为四场共 78 条请求×重复的中位数（混入了 32 层的 Mistral `56.07 ms`；同构 `long-decode-c4` 24 条的中心中位为 `67.99 ms`，两者仅差 `0.56 ms`）。同时即使替换至同构的 `long-decode-c4`，两套负载在上下文与到达形态上仍有差异：`host-long` 为 4 条同到达 `prompt=64, output=64` 请求（`--host-timing` 插桩，63 个 Decode 批总历史上下文 `256–504 tokens`），而 `long-decode-c4` 为 8 条错峰 `prompt=64–256, output=256` 请求（`--latency-only`，独立批诊断 510 批总历史上下文 `400–1656 tokens`）。不改变任何定性结论，Phase 3 开展 Host 量化归因时宜直接取同构场景并在对应批次坐标下对齐同一负载。
4. **归档 Host 样本（`refreshed-host` / `azure-long-anchors`）分布表的查阅索引**（`scripts/report.py:625-714`、`raw/host-axes.json`）
   - `raw/host-axes.json` 与 `raw/host-analysis.json` 已完整落盘 `refreshed-host`（68 条 `scope_phase`）与 `azure-long-anchors`（72 条 `scope_phase`）的 `median/IQR/p95` 分布，`report.md` 第 4 节渲染了全部 22 rank 的碎片计数以及 9 组受控扫描的详细分布表，未再单列两份旧归档的明细分布表。考虑到受控扫描控制变量更清晰且归档明细已通过链接可查，此处仅提醒 Phase 3 按需直接读取 `raw/host-axes.json`。
5. **Dense Tier 1 交接单列原生 `torch.matmul` LM Head 留出与 API 等价证据**（`scripts/analyze.py:284-289`、`phase1/report.md:26-41,226`、`raw/logits/rank-0.jsonl`）
   - `phase1/report.md:226` 在 Dense Tier 1 交接中并列 `F.linear / torch.matmul（LM Head）`，但 `scripts/analyze.py:285` 将 `campaign == "logits"`（原生 `torch.matmul`，对应 `logits_processor.py:902-904`）排除在拟合与留出汇总之外，因此 `report.md:38-41` 中 `mistral-tp2` 的 51 个留出点由 44 个投影点与 7 个 `F.linear` LM Head 点组成。独立复算冻结 `dense.linear` 系数在 Mistral TP2 7 个冷组 `torch.matmul` LM Head 测点上的表现：全部 `7/7` 落在轴向支持域内，绝对相对误差中位 **`3.03%`**、p95 **`16.55%`**（`split_low` 中位 `4.94%`、p95 `11.23%`）；Qwen TP2/4 的 14 个原生测点与训练几何重合；三个配置共 21 对同形状冷组 `torch.matmul / F.linear` 实测比值中位 **`1.0020 [0.9731, 1.0108]`**（Decode 对账已直接使用 `logits` 测值）。Phase 2 落地 Dense/LM Head 共享域时可直接引用上述原生路径留出与 API 等价实证。

---

## 5. 验证复核摘要（Verification Summary）

以下所有核验均以只读方式实际执行并记录结果：

- **仓库与边界完整性**
  - `git branch --show-current` → `physics-modeling-and-modernization`；`git rev-parse --short HEAD` → `96b518f`。
  - `git diff --name-status HEAD -- CMakeLists.txt src example docker third_party` → 空（主仓源码闭包零改动）；`git diff --cached --name-only` → 空（暂存区干净）。
  - `git check-ignore -v data/physics-probing/phase1/manifest.json` → 匹配 `.gitignore:23:/data/`；`git ls-files -- data/physics-probing/phase1` → 空（无误跟踪数据文件）。
  - `sha256sum -c raw/baseline.sha256` → 5/5 OK（引擎 `build/baseline-4bd4bca/prologue`、`phase1/plan.md` 与三份模型 `config.json`）；`sha256sum -c raw/r2-boundary.sha256` → 8/9 OK，唯一差异为 `swarm-workflow.md`，`raw/r2-workflow-checksum.diff` 透明记录了 Round 2 执行期间 `coordinator` 对 `swarm-workflow.md` 的并发流程更新，与本阶段实现边界无冲突。全程未读取或触碰 `.personal/` 与 `docs/note.md`。
- **代码静态检查与端到端离线重放**（隔离容器 `prologue-modeling:ubuntu24.04`，`--runtime runc --network none`，`/home/prologue:ro`）
  - `cmp -s raw/report-rendered.md phase1/report.md` 与 `diff -u phase1/report.md <(python3 -B scripts/report.py)` → 均逐字节一致。
  - `bash -n scripts/*.sh`、`ruff check --no-cache --target-version py311 --extend-ignore B023 scripts/`、`ruff format --check --no-cache --target-version py311 scripts/` → 全部通过（14 个 Python 脚本格式与 lint 均无告警）。
  - 在只读容器内通过内存拦截 `write` 完整重放 `analyze.host_evidence(False)`、`analyze.micro_summary()`、`transport_analysis.main()`、`reconcile.main()`、`baseline_summary.main()`、`coverage.main()`，确认磁盘上全部 **10/10 份派生 JSON**（`host-analysis.json`、`host-axes.json`、`fa3-host-evidence.json`、`frozen-coefficients.json`、`micro-analysis.json`、`transport-analysis.json`、`decode-reconciliation.json`、`scheduling-diagnostics.json`、`reference-analysis.json`、`coverage.json`）与当前脚本输出 **EXACT MATCH（0 diffs）**。
- **Round 2 原始数据集与日志核查**
  - 逐行检查 `r2-{ew,rope,embedding,embedding-queue-retry,attention,cann,d2d-0,d2d-2,d2d-4,load-full}/rank-*.jsonl` 共 `1571` 原始行中的全部 `1527` 个计时行（另含 40 行 `r2-load-full` `soak` 记录与 4 行 `r2-cann` 等价核验记录），独立重算 `median_us` 全部精确一致；其中 **`1520` 个计时行被分析采纳**（`analyze.py:485-488` 剔除 3 条队列检查未满的 `r2-embedding` 原行——已由 `r2-embedding-queue-retry` 补测——以及 4 条 `r2-attention` 首次尝试 CANN Decode 行——已由 `r2-cann` 替换）。逐一核对全部 Round 2 `run.log` 的物理卡 ID、CPU 亲和（12 核 `WorkerPlacement` 分片）、`MPOL_BIND` NUMA 内存节点、随机种子 `20261202` 与 `torch_npu 2.10.0`。
  - 核对 SGLang 源码 `third_party/sglang/python/sglang/srt/hardware_backend/npu/attention/ascend_backend.py`（mask 构造、FA3 Extend `.max().item()` 与 CANN `_npu_flash_attention_qlens` 2D 输入路径），交叉确认 `r2-attention` 与 `r2-cann` 的实现与发现。
  - 独立核验 `r2-ew`/`r2-rope` 同 `H=4096` 下 `epsilon=1e-6` 与 `1e-5` 的一致性（比值 `0.986–1.012`）、`r2-d2d-{0,2,4}` 全 12 档载荷曲线、`r2-load-full` 5 段混合负载时间轴与遥测对齐，以及 `hccl-{01,02,01234567}` 原始延迟曲线。
- **完好 Round 1 资产与索引链路复核**
  - 独立重验 **24/24 正式 `latency-only` 参考**（全部 `steady=True, complete=True, status_code=0`、`specialization_loads == []`、累计 `73413` output tokens、输入 SHA-256 一致）及 **35/35 CPU 预检**（`template_covered: 6`、`template_gap: 9`、`execution_failure: 20`，全部 `given_work_ns=100000` 与输入 SHA-256 一致）。
  - 逐项核验 `manifest.json`（76 份 `input_sha256`、27 份 `round2.raw_sha256`、3 份 `azure_provenance` SHA-256、1430 个 `evidence` 文件全部存在且一致，`card_seconds.probes = 5947` 复算一致）与 `phase1/report.md` 全部 84 处（81 个唯一）本地绝对路径链接（`missing=0`）。
- **Step 7 独立核验与建议处置摘要（`p1-rev-merge-gemini-r2`）**
  - 在只读隔离容器（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`，`/home/prologue:ro`）内逐条复算并核验 `review-r2.gpt-suggestions.md` 中的全部 5 条非阻塞建议（0 条新增阻塞项，均建议维持 **PASS**），按 `swarm-workflow.md` §4.2 处置如下：
    - **全量吸收（4 条）**：① 原生 `torch.matmul` LM Head 留出（Mistral TP2 `7/7` 轴内中位误差 `3.03%`、p95 `16.55%`；21 对 `torch.matmul / F.linear` 比值 `1.0020 [0.9731, 1.0108]`）新增为 §4 建议 #5 并回注 MF-6；② HCCL 常数启动项建议收窄至实测近平台低段，补录 `hccl-01 all_reduce` 低段 `2.47×` 载荷依赖反例（合入 §4 建议 #2）；③ 补充 `host-long`（`256–504 tokens`、`--host-timing`）与 `long-decode-c4`（`400–1656 tokens`、`--latency-only`）负载差异（合入 §4 建议 #3）；④ 将满机频率表述严格限定到活动窗实际采样点（每卡 5–6 点均为 `1800.0 MHz`，卡 0 soak 累计 `30.009 s` / 跨度 `32.101 s`，合入 §2 MF-5）。
    - **部分吸收 / 舍弃细枝末节（1 条）**：⑤ 吸收对本审查报告的精确计数修订（D2D 每卡 `768/768` / 三卡 `2304/2304` 窗口、小拷贝六组中位 `0.76–0.83 µs` vs 逐载荷 `0.70–1.18 µs`、Round 2 `1527` 计时行中 `1520` 采纳行）；**舍弃**针对 gitignored 索引文件 `manifest.json:572-585` 单行 `round2.protocol` 摘要措辞范围的微调要求（各原始 JSONL、`report.md` 及本报告 §2 均已按战役精确记录各自计时协议，不构成面向后续 Phase 的实质交接缺口）。
  - 终稿完成后已删除临时文件 `phase1/reviews/review-r2.gpt-suggestions.md`，维持最终结论 **PASS**。
