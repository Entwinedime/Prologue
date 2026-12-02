# Phase 1 独立审查复核与精修 · p1-review-gemini-r1

> 复核目标：`docs/windows/2026-12-02_physics_modeling_and_modernization/phase1/reviews/review-r1.md`（对 `p1-impl-gpt-r1` 产出的 `phase1/report.md` 及 `/home/prologue/data/physics-probing/phase1/` 的独立评审）
> 复核基线：`physics-modeling-and-modernization` @ `96b518f`（主仓源码闭包 `CMakeLists.txt`、`src/`、`example/`、`docker/`、`third_party/` 相对 `HEAD` 零改动；暂存区为空；`data/physics-probing/phase1/` 处于 `.gitignore` 忽略范围）。
> 路径约定：下文 `scripts/`、`raw/`、`preflight/`、`references/`、`inputs/`、`manifest.json` 均相对 `/home/prologue/data/physics-probing/phase1/`，`phase1/` 相对 `docs/windows/2026-12-02_physics_modeling_and_modernization/`。

---

## 一、核实保留（Confirmed Must Fix）

经逐条直接核对脚本源码、SGLang 源码、原始 JSONL/JSON 观测记录、`host-timing` 运行时/线程活动轨迹与隔离容器内离线复算，**确认保留 `review-r1.md` 全部 6 项 Must Fix**，并补充独立穿透根因与最小可执行修复边界如下：

### 1. 统一 `auxiliary.py` 冷/热对照的计时窗口与队列条件（对应 `review-r1.md` Must Fix #1）
- **独立核实证据**：
  - `scripts/auxiliary.py:17–37` 对 `ew`（`rms`、`add_rms`、`swiglu`）、`rope` 中的 `rms`/`add_rms`（`epsilon=1e-5`）及全部 `embedding` 采用不对称条件：热组 `k=8` + `lead=compute_lead()`（约 `1.85 ms` 的 `6144×6144` GEMM）+ `settle=3`；冷组 `k=1` + `lead=evict`（`512 MiB` D2D copy，约 `0.95 ms`）+ `settle=0`。仅 `op in ("fused", "separate")` 统一为 `k=1`。
  - `raw/embedding/rank-0.jsonl:533–534`（`synthetic/TP8/shard0/M=1/uniform`，相同 `hits=0, unique_rows=1`）复算为热 `283.59 µs`、冷 `26.65 µs`（冷/热比 `0.0940`）。全量 252 对 `tp_local` 样本冷/热中位比 `0.1355`（范围 `[0.0940, 1.0594]`），42 对 `tp1` 样本为 `1.1975`（`[0.9782, 3.6083]`）；`raw/micro-analysis.json` 汇总的 `embedding` 冷/热比为 `0.2001`（`CV 114.05%`）。
  - **独立根因补充**：`tp_local` 单次调用包含 `get_masked_input_and_mask`、`F.embedding` 与 `masked_fill_` 多内核发射（约 `280 µs`/次宿主派发）。`settle=3 + k=8 = 11` 次调用累计派发耗时约 `3.1 ms > 1.85 ms`，导致 `compute_lead()` 在窗口中途排空，热组 `start/end` 事件退化为宿主派发间隙测量；而冷组 `k=1` 在 `evict` 保护下仅发射 1 次，造成 7.4× 倒挂。`raw/ew/stop.txt:1` 已暴露同类现象但仅修复了 `fused`/`separate`。
- **归属与最小修复范围**：
  - 生产者：`scripts/auxiliary.py`、`scripts/analyze.py`、`scripts/report.py`。
  - 最小范围：在 `scripts/auxiliary.py` 统一热/冷组窗口长度（如统一 `k=1` 与足量且匹配的无空档 `lead`，热组显式预热固定地址、冷组 512 MiB 驱逐），验证 `tp_local` 与 `ew` 热组无发射泡后，**仅重跑 `ew`、`rope`（或其 norm 子集）与 `embedding` 三项 NPU 0 微探针**（前次总耗时约 6 分钟），保留旧协议记录或标注新协议，刷新 `micro-analysis.json`、`frozen-coefficients.json`、`decode-reconciliation.json` 与 `phase1/report.md`。

### 2. 拆分 FA3 API 包络与纯设备服务，修正 Decode 对账口径（对应 `review-r1.md` Must Fix #2）
- **独立核实证据**：
  - 复算 `raw/attention-extend/rank-0.jsonl:1–2`（`B=1, q=16, prefix=0, Hq=32, Hkv=8`）：热/冷事件中位 `16112.74 / 16063.83 µs`，冷组 wall `16165.82 µs`；`raw/frozen-coefficients.json` 中 `extend-False` 截距 `16219.31 µs`、`kv_bytes` 系数为 `0.0`，使报告中 `0.52%` 误差被 `16.2 ms` 常数分母严重稀释。
  - 复算 `raw/attention/rank-0.jsonl:178,190`（`B=4, Hq=16, Hkv=4`）：KV 从 `8 MiB` 增至 `64 MiB`，FA3 Decode 中位由 `436.69 µs` 变为 `434.72 µs`（从 `0.5 MiB` 到 `64 MiB` 均平直在 `433.8–445.1 µs`）；仅在大工作集 `B=32, Hq=32, Hkv=8`、`kv >= 128 MiB` 时才脱离平台进入线性带宽区（`256 → 512 → 1024 MiB` 对应 `777.77 → 1356.99 → 2534.82 µs`，斜率 `2.26–2.30 µs/MiB` ≈ `435–442 GB/s`）。同期 `raw/attention-extend/rank-0.jsonl:1035–1036` 的 CANN `_npu_paged_attention` 在 `B=4, ctx=2048` 仅需 `104.31 µs`。`scripts/analyze.py:233–255,295–302` 仅在 `uniform` 上训练/评估 `decode-False`/`decode-True`，且 `decode-True` 两个附加系数均为 `0.0`。
  - **独立穿透根因（来自真机 `host-timing` 轨迹）**：检查 `raw/host/host-prompt-32/.../timing/rank-0/record.json` 及 `runtime`/`activity`：
    - Prefill `model.layers.1.self_attn.attn` 总耗时 `18655.1 µs`，其中线程 `99` 在 `+1205.5 µs` 至 `+18162.3 µs` **连续在核执行 `16.96 ms`（零切出）**，随后执行两次 `aclrtSynchronizeStream + aclrtMemcpy`，直到 `+18419.0 µs` 才发射唯一一次 `halSqTaskSend`；
    - Decode `model.layers.1.self_attn.attn` 总耗时 `876.2 µs`，`flash_attn_npu_3.fwd` 内部执行两次 `aclrtSynchronizeStream + aclrtMemcpy`（`+444.2 µs`、`+567.8 µs`），造成约 `430 µs` 同步宿主+API 地板，完全掩盖 `<= 64 MiB` 的 KV 访存耗时。
  - 复算 `scripts/reconcile.py:87–115,182–207` 及 `raw/decode-reconciliation.json`：首步 `attention` 占宣称 `device_service_us` 的 `55.6%–59.0%`（510 步均值 `55.9%–58.5%`，约 `13.9–16.0 ms/step`，而非 Attention 设备原语合计仅 `11.1–12.2 ms/step`）。
- **归属与最小修复范围**：
  - 生产者：`scripts/compute.py`（可选代表点设备内核剖面）、`scripts/analyze.py`、`scripts/reconcile.py`、`scripts/report.py`。
  - 最小范围：**无需重跑全部 1530 点 FA3 网格**。① 可对 4–6 个代表形状补充 `torch_npu.profiler` / 设备侧内核耗时对照，或直接结合已有 `host-prompt-32`/`host-long` 的 runtime/activity 轨迹与 `kv >= 128 MiB` 高带宽段斜率，明确区分 FA3 API 同步宿主包络（Decode `~430 µs` 地板、Extend `~16.2 ms` CPU 地板）与纯设备核服务边界；② 在 `analyze.py` 与 `report.md` 中诚实标注 `decode-True` 零系数、`uniform` 训练限制及 `extend-False` 分母稀释效应；③ 在 `reconcile.py` 与 `report.md` 第 5 节将非 FA3 纯设备服务（`~11.1–12.2 ms`）与 FA3 API 包络（含内部同步/宿主开销，约 `13.9–16.0 ms`）拆列，并与 `host-long` 实测 `run_batch` 宿主开销对齐解释 `~65 ms` 残差。

### 3. 修正 Attention `kv_write` 冷标签、`metadata` 相位及 CANN Extend 输入路径（对应 `review-r1.md` Must Fix #3）
- **独立核实证据**：
  - `scripts/compute.py:292–295,392–420` 用全上下文 `kv_bytes` 决定 `kv_write` 轮换份数。`raw/attention/rank-0.jsonl:191`（`B=4, ctx=8192, Hkv=4`）`copies=9`、`update_bytes=8192 B`，实际复写前触达仅 `8 × 8 KiB = 64 KiB` 却标记 `cache="cold"`；`scripts/baseline_summary.py:137` 跳过 `"component" in r` 导致自检漏报，`scripts/reconcile.py:116–117` 直接按冷组消费。
  - `scripts/compute.py:405–409` 在 Decode 阶段执行 `lengths.max().item()`（实测 `decode metadata` 中位 `444.27 µs`），而原生 `third_party/sglang/python/sglang/srt/hardware_backend/npu/attention/ascend_backend.py:1415–1423` 仅在 Extend 执行 `.max().item()`，Decode 路径（同文件 `2585–2604`）不触发该同步。
  - `third_party/sglang/python/sglang/srt/hardware_backend/npu/attention/ascend_backend.py:1461–1479` 向 `_npu_flash_attention_qlens` 传入二维 `query/out`（`(b*q, H_q*128)`），而 `scripts/compute.py:313–314,336–355` 传入三维 `flat/out`（`(b*q, H_q, 128)`）。复核 `raw/attention-extend/rank-0.jsonl:1037–1040`：`B=1, q=64`（`2080` pairs）为 `281.72 µs`，而工作量放大 284× 的 `B=2, q=256, ctx=1280`（`590080` pairs）仅 `283.60 µs`（仅差 `1.88 µs`），且无任何数值等价校验，无法确认该 fallback 调用真实完成了等价注意力计算。（另已核实 `ascend_backend.py:149` 在 BF16 `norm` 模式下 `mask_value=1`，故 `compute.py:355` 的 `mask` 值本身与原生一致，无需误改 `mask`。）
- **归属与最小修复范围**：
  - 生产者：`scripts/compute.py`、`scripts/baseline_summary.py`、`scripts/reconcile.py`、`scripts/report.py`。
  - 最小范围：仅补跑 `kv_write`（显式 512 MiB 驱逐或如实记录 `touched_reuse_bytes` 与缓存标签，并纳入 `baseline_summary.py` 标签核查）、按相位对齐的 `metadata`（Decode 不含 `.max().item()`），以及 2D `query/out` 的 CANN Extend fallback（附 1 个同形状 FA3 vs CANN 输出误差核验，并修正 CANN decode `lead=None` 时误标 `settle_before_event=3` 的元数据；单卡耗时 `< 1` 分钟），更新对账与报告。

### 4. 分离 Grouped GEMM 重复配置与真实路由偏斜（对应 `review-r1.md` Must Fix #4）
- **独立核实证据**：
  - `scripts/compute.py:162–167,196–203` 为合法整数分配截断热点比例，导致 `hot50` 与 `hot80` 各有 `13/55`（23.6%）行与 `uniform` 训练集 `counts` 向量完全相同（如 `raw/moe-direct/rank-0.jsonl:2,4,6` 的 `rows=8, active=1` 均为 `[8,0,...]`）。
  - `scripts/analyze.py:261–266,309–317` 未剔除重复向量，且仅对 `uniform` 线性模型计算无符号相对误差（`4.05% / 4.63%`），掩盖了真实偏斜效应。在 `42` 对不同计数向量中，`rows=4096, active=32`（`raw/moe-direct/rank-0.jsonl:326,328,330`）最大专家负载 `128 / 2048 / 3277`，耗时 `273.43 / 321.39 / 351.90 µs`，`hot50`/`hot80` 相对均匀组分别慢 `+17.54%` 与 `+28.70%`（42 对有符号差值区间分别为 `[-15.33%, +17.54%]` 与 `[-8.21%, +28.70%]`）。
- **归属与最小修复范围**：
  - 生产者：`scripts/analyze.py`、`scripts/report.py`（**纯离线修复，零 NPU 重跑**）。
  - 最小范围：按实际 `counts` 向量拆分 13 对重复性样本与 42 对真实偏斜样本，单列有符号相对延迟差、最大专家负载（`max_expert_load`）影响区间与支持域，更新 `micro-analysis.json` 与 `phase1/report.md`。

### 5. 补齐满机 8 卡连续负载的稳态对齐测量与同卡基准（对应 `review-r1.md` Must Fix #5）
- **独立核实证据**：
  - `phase1/plan.md:99–101` 明确要求满机连续负载约 30 s 并采样温频、功耗以区分热态、降频与争用。
  - 核查 `scripts/compute.py:464–472,372–391,421–432` 与 `raw/load-full/rank-0.jsonl:1–4`：前 3 行为冷启动短测（GEMM `M=4/1024` 与 FA3），第 4 行仅为 `{"group": "soak", "seconds": 30, "calls": 67488}`，**30 s 连续负载期间与之后均无任何延迟窗口记录**。
  - `scripts/device.py:90–106` 不记录窗口 UTC/Unix 时间戳，`raw/load-full/telemetry.log`（12 次采样跨 `21:27:31–21:28:53`，混入启动空闲 `800 MHz`、soak 稳态 `1800 MHz / 99–107 W / 32–39 °C` 与结束空闲 `800 MHz`）无法与窗口对齐（`phase1/report.md:97` 亦明言“对齐时间戳后才可归因”）。
  - 复算同卡单跑 vs 满机：`load-0` GEMM `M=4/1024` 偏移 `-0.41%/+0.05%`、FA3 `+9.73%`；`load-2` GEMM `+0.56%/+0.29%`、FA3 **`+14.05%`**（`423.98 → 483.55 µs`，报告以卡 0 为分母写作 `1.08` 掩盖真实偏移）；`load-4` GEMM `+0.40%/+0.34%`、FA3 `+10.31%`。另提示：满机下仅宿主同步主导的 FA3 出现 `+9.7%–14.1%` 偏移而纯设备 GEMM `< 0.6%`，且 soak 仅运行低功耗 FA3（`~100 W`），需在补测中留意热态/宿主竞争区分。
- **归属与最小修复范围**：
  - 生产者：`scripts/device.py`、`scripts/compute.py`、`scripts/analyze.py`、`scripts/report.py`。
  - 最小范围：在 `device.py` 为每个采样窗口记录绝对时间戳（`window_start_utc` / `window_end_utc` 或 unix epoch），**仅重跑 `load-full`**（原耗时 77 s）在 30 s 连续负载中/后再次采样 3 个代表算子并与 `telemetry.log` 活动窗对齐频率/温度/功耗，报告中按卡 `0/2/4` 同卡基准和 8 卡分布呈现，未归因偏移保留明确标签。

### 6. 补全 `phase1/report.md` 各原语分组留出、共享域实证依据与外推边界（对应 `review-r1.md` Must Fix #6）
- **独立核实证据**：
  - `phase1/report.md` 是 Phase 1 唯一版本受控的 Phase 2 交接文档（`phase1/plan.md:9,203–210`）。当前版本仅展示聚合或截断视图，多处关键实证被隐藏或丢弃：
    1. **Dense 分组留出与外推边界**：`raw/micro-analysis.json` 中 `fits.dense.moe-tp4.linear.all`（66 点）中位误差高达 `42.47%`、p95 `71.85%` 且 `within_marginal_bounds.n = 0`（权重 `0.5–5 MiB` 低于训练最小 `8 MiB`）；`qwen-tp8` p95 达 `50.33%`（`in_bounds=22/66`）；`repeated_geometry` 相对线性模型为 `7.04%`，但直接复算同 `(N, K)` 的 Mistral/Qwen 冷组实测比值为 `1.0000 [0.9940, 1.0270]`（88 对），证明同形状硬件可重复性极高而跨小权重外推失效。另 `dense` 冷/热比下界 `0.60`（`moe/tp4/o` `M=1..48` 热组 `10.8–13.5 µs` 慢于冷组 `7.7–8.5 µs`）亦未在报告中解释。
    2. **Embedding 可辨识性与实际机制**：`raw/frozen-coefficients.json` 中 `tp_local` 的 `row_bytes` 与 `table_bytes` 系数均为 `0.0`，报告未披露。穿透原始数据 `raw/embedding/rank-0.jsonl` 可见原因：在 `TP>1` Zipf `M=4096` 下，`shard=0`（`hits=3989`）耗时 `245–260 µs`，而尾 rank（`hits=27–132`，近 4000 行被 `masked_fill_` 置零）反而慢至 `392–400 µs`（延迟随 `masked_rows` 增大，与 `row_bytes` 负相关而被 NNLS 截零）；同 `(TP, M, law, shard)` 下 Qwen（151936）与 Mistral（32768）差异仅约 `1%–5%`。且当前报告将 `tp1`/`tp_local` 误差行混排在 Attention 表格内（`phase1/report.md:45–46`）。
    3. **NUMA 搬运与 P2P 遗漏**：`scripts/report.py:331` 仅渲染了驻留页未知（`move_pages` 返回 `-14 = -EFAULT`）的 `pinned + nonblocking` 组，遗漏了已验证物理页驻留的 `pageable` 显著跨 NUMA 惩罚：`raw/copy-0-{6,4,0}/rank-0.jsonl:95`（`64 MiB` 非阻塞 D2H wall）分别为 `2631.29 / 3487.15 / 3452.11 µs`（远端慢 `31%–33%`，`256 MiB` 为 `9.70` vs `13.06–13.08 ms`，而本地 `copy-0-6/2-4/4-0` 高度一致为 `2631/2644/2646 µs`）。`scripts/report.py:319` 筛选条件 `r["key"][2] in (4096, 2**26)` 整组过滤掉了全部 10 行 P2P 数据（`p2p-45`/`p2p-56` 载荷 `{8K, 64K, 512K, 4M, 32M}`，`64 KiB` 最慢 rank 中位 `60.58 / 37.10 µs`）。
    4. **HCCL/EP 拟合、字节语义与 Exp 1D 遗漏**：`phase1/report.md:124–156` 未注明 `all_gather` 的 `64 MiB` 是每 rank 输入分片（TP8 输出 `512 MiB`）而 `reduce_scatter` 是每 rank 输入（TP8 输出 `8 MiB`），极易误导 Phase 2 带宽建模；且完全省略 `transport-analysis.json` 的启动项/分段带宽/同跨 NUMA（`hccl-01` vs `hccl-02`）拟合，以及全部 Exp 1D 数据（`rms/add_rms/swiglu` 线性拟合误差 `18.6%–20.7%`，及 `fused` vs `separate` QK Norm/RoPE 的显著交叉：`M<=16` 融合快 `2.2×–6.4×`，`M=4096` 融合反而慢 `2.3×–2.9×`）。
- **归属与最小修复范围**：
  - 生产者：`scripts/analyze.py`、`scripts/report.py`（**纯离线修复，零 NPU 重跑**）。
  - 最小范围：补充 Dense 分组留出（含 `within_marginal_bounds` 与直接同形状重复性）、Embedding 分模型/首尾 shard/Zipf-Uniform 与零系数说明（并从 Attention 表格拆出）、`pageable` vs `pinned` NUMA 搬运、P2P、HCCL/EP 拟合及字节口径、Exp 1D 线性拟合与融合/分离交叉证据，落成面向 Phase 2 的可执行 Tier 1/2/3 交接表与外推红线。

---

## 二、驳回降级（Rejected / Downgraded）

- **对 `review-r1.md` Must Fix 的驳回/降级项数：0**。经逐行核对脚本、SGLang 源码、原始观测与 `AGENTS.md`，`review-r1.md` 的 6 项 Must Fix 均事实准确（全部行号、数值复算一致）、直指测量/分析/报告生产者（零“兄弟猜忌”防卫膨胀、零风格洁癖误标），故无一驳回或降级。
- **范围收敛说明（防止 Round 2 过度实现）**：
  - 针对 Must Fix #2：不要求改写编译扩展 `flash_attn_npu_3.fwd` 或重跑全部 1530 点 FA3 网格；代表点分解或结合 `host-prompt-32`/`host-long` 轨迹与 `kv >= 128 MiB` 带宽段划清 API 与设备服务边界、并拆分对账口径即可满足要求。
  - 针对 Must Fix #3：已核实 `compute.py:355` 的 BF16 `mask` 与 `ascend_backend.py:149` 一致，仅需对齐 2D `query/out` 并做单形状等价核验，无需改动 `mask` 语义。
- **对 `review-r1.md` 3 条 Suggestions 的逐条核验处置**：
  - **Suggestion 1**（报告中显式补充 C1 `overlaps=0`、C4 排队驱动与 `azure-128-kv8192` `capacity-trial` 主动终止 `rc=137` / `elapsed_ns=788279820`）：核查 `scripts/capacity-budget.sh:9–33`、`raw/reference-analysis.json` 与 `references/azure-128-kv8192/capacity-trial/execution.json` 属实，**维持非阻塞建议**（建议顺手在修改 `report.py` 时一并补齐以完整满足 `plan.md:150` 重叠报告）。
  - **Suggestion 2**（`coverage.json` 摘要注明 `attention`/`ew` 历史 `rc=137` 与 `stop.txt`，报告将 `-14` 写明 `-EFAULT`）：核查 `raw/phase-run.log:2–3`、`raw/attention/stop.txt`、`raw/ew/stop.txt` 属实，**维持非阻塞建议**。
  - **Suggestion 3**（指出 `host-axes.json` 176 个 `run_batch` 组无 `kv_pages` 而子 scope 有值）：该现象属实，但仅触及 Exp 3B 报告交付缺失的冰山一角；经核对 `plan.md:123–125,208` 与 `phase1/report.md:192–249`，Host 区间分布、Decode 批统计与可辨识驱动轴均未交付，**升级并扩展为下方 Missed Blocker #2**。

---

## 三、漏审补充（Missed Blockers）

独立全量穿透核查发现 `review-r1.md` 漏掉了以下 **2 项真实阻塞问题**：

### 1. Exp 2B `d2d` 探针缺失 `lead` 且同址热复用，导致小载荷发射泡倒挂与 64 MiB L2 热缓存幻觉（Missed Blocker #1）
- **文件、行号与实测反例**：
  - `scripts/transport.py:140`：`emit(rank, group="d2d", physical=physical, payload_bytes=n, **sample(lambda _: y.copy_(x)))` 使用默认 `k=8`、`lead=None` 且全程复用固定张量 `(x, y)`，无缓存轮换或驱逐。
  - 复算 `raw/copy-{0-6,2-4,4-0}/rank-0.jsonl` 的全部 D2D 曲线（三卡高度一致，以 `copy-0-6` 为例）：
    - `64 B – 256 KiB` 耗时 **`34.65–39.52 µs`**，到 `1 MiB – 16 MiB` 却**反常腰斩至 `17.37–17.68 µs`**；对比已有队列校准 `raw/cache-queued/rank-0.jsonl`（带 `lead`）：`1 MiB` D2D 实测仅 `4.02 µs`（热）/ `4.41 µs`（冷），`4 MiB` 仅 `5.40 µs`（热）/ `6.93 µs`（冷）。证明 `copy-*` 中 `<= 16 MiB` D2D 被无 `lead` 发射空档及小拷贝路径扭曲了 `3×–9×`。
    - **`64 MiB`（`phase1/report.md:157–173` 唯一展示的 D2D 行）** 耗时仅 **`33.83 µs`**（三卡 `31.56–33.83 µs`），折算双向读写带宽 **`3.97–4.25 TB/s`**（超出 Ascend 910B3 物理 HBM 带宽 2.5×–3.3×），原因正是 `64 + 64 = 128 MiB` 驻留在约 `128–192 MiB` L2 缓存内被 `k=8` 反复热命中；至 `256 MiB`（工作集 `512 MiB` 溢出 L2）骤增 **13×** 至 **`430.27 µs`**（双向 `1.25 TB/s` 真实 HBM 带宽，与 `cache_copy 4 MiB` 冷组 `1.21 TB/s` 吻合）。
- **影响范围与归属**：
  - 直接违背 `phase1/plan.md:60,113` 及 `phases/phase-1-ascend-physics-probing.md:27,44–46`（“误区 2：微探针测出的是‘L2 热缓存幻觉’”），若 Phase 2 采信当前 `copy-*` D2D 曲线作为 Tier 1 本地搬运物理参数，将引入倒挂启动项（`38 µs`）与 3.2× 虚高带宽。
  - 归属生产者：`scripts/transport.py`、`scripts/transport_analysis.py`、`scripts/report.py`。
  - 最小修复范围：在 `transport.py:140` 为 `d2d` 增加 `lead=compute_lead()` 并区分 `hot`（固定地址）与 `cold`（`512 MiB` 轮换/驱逐，对齐 `cache_copy`），仅重跑卡 `0/2/4` 的 `d2d` 子集（耗时 `< 1` 分钟），更新 `transport-analysis.json` 与 `phase1/report.md` 的 D2D 启动项与 HBM 带宽。

### 2. Exp 3B（Host）交付缺失区间分布（`median/IQR/p95`）、Decode 批统计及可辨识驱动轴证据（Missed Blocker #2）
- **文件、行号与实测反例**：
  - `phase1/plan.md:123–125,208` 明确要求 `phase1/report.md` 交付第 4 项交接物：“按 rank、thread、scope 父子关系与调用/队列边界统计可定位的发射片段数、median/IQR/p95”、“按可归属的调用坐标比较 `members`、新 token、上下文和 `kv_pages`，记录轴共线、可辨识区间和缺失坐标”、“Host 区间的调用/发射碎片统计、可辨识的驱动轴及 Phase 3 可复用的观测边界”。
  - 核查 `scripts/analyze.py:198–224` 与 `scripts/report.py:368–420`：
    1. `host_axes()` 仅聚合 `role == "run_batch"`（该层 `kv_pages` 全部为 `None`），抛弃了携带 `kv_pages` 且未混入 FA3 包络的纯 Host 子 scope（`invocation`、`segment`、`host_read`）；
    2. `report.py:389` 进一步过滤为 `r["phase"] == "prefill"`，将**全部 Decode `run_batch`**（含专门用于长 Decode Host 观察的 `host-long` 63 步 `med=107.5 ms, enqueue=949` 与 `host-members-{1..8}` Decode `103.3–110.6 ms`）整段丢弃，导致 `phase1/report.md:225–245` 唯一展示的 Host 耗时表全为 `context_tokens == 0` 且约 80% 被 FA3 Extend CPU 阻塞主导的 Prefill 包络（`730–969 ms`）；
    3. `phase1/report.md:200–223` 仅列出 scope/发射/队列**总计数**，未给出任何调度区间或 `enqueue`/`dequeue`/`queue_delay`/`halSqTaskSend` 的 `median/IQR/p95` 耗时分布。
  - **已有原始数据可直接支撑交付（零需重跑真机）**：复算 `raw/host-analysis.json` 可得清晰可辨识的驱动轴与碎片分布，例如：
    - `Scheduler.process_batch_result (prefill)` 随 `members=1/2/4/8` 线性增长 `2044.5 → 2330.1 → 2924.5 → 4093.1 µs`（约 `+293 µs/member`），而在单成员 `prompt=32/256/1024/4096` 下基本稳定于 `2055.0 / 2058.4 / 2012.9 / 2223.8 µs`，有效解耦 `members` 与 `new_tokens`；
    - `ScheduleBatch.prepare_for_extend` 随 `members=1..8` 从 `3904.2` 增至 `5822.1 µs`，`prompt=4096` 跳升至 `7002.9 µs`；
    - `ScheduleBatch.prepare_for_decode`（`1484.1–1548.5 µs`）、`HostReads.invoke`（`99.6–116.8 µs`，带 `kv_pages=512`）、`SenderWrapper.send_output`（`153.8–202.9 µs`）在受控扫描内近乎常量；
    - `host-long` rank 0 高频碎片：`runtime/halSqTaskSend` `n=57933, med=0.6 µs (IQR 0.2, p95 1.0)`，`enqueue/aclnnMatmul` `9.7 µs`，`dequeue/aclnnMatmul` `10.6 µs`，`dequeue/HcclAllreduce` `150.9 µs`，`queue_delay/record_event` `143.3 µs`，`auxiliary` `9.8 µs`。
- **影响范围与归属**：
  - 缺失 Phase 1 → Phase 3 关键交接依据（Host 异步突发粗化与调度特征剪枝的量化基线）。
  - 归属生产者：`scripts/analyze.py`、`scripts/report.py`（**纯离线修复，零 NPU 重跑**）。
  - 最小修复范围：扩展 `host_axes()` 覆盖核心 Host 子 scope（保留 `kv_pages`）及队列/发射 `median/IQR/p95` 摘要，并在 `report.py` 渲染 Decode `run_batch`、关键调度/队列区间分布与可辨识驱动轴结论至 `phase1/report.md`。

---

## 四、最终建议裁决（Final Recommended Verdict）

### 裁决建议：**REDO**

- **裁决依据**：基于 **6 项 Confirmed Must Fix + 2 项 Missed Blockers（共 8 项确认阻塞问题）**，当前 Phase 1 存在冷/热对照协议倒挂（Embedding `tp_local` `0.1355`）、FA3 同步宿主包络混入 Decode 纯设备服务对账（占 `56%–59%`）、`kv_write`/Decode `metadata`/CANN Extend 路径失配、MoE 偏斜留出含 23.6% 训练集重复、满机 8 卡缺稳态对齐测量与同卡比值、D2D 缺 `lead` 叠加 64 MiB L2 热幻觉（`4 TB/s`），以及唯一版本受控交付物 `phase1/report.md` 遗漏多项 Phase 2/3 核心实证依据。以上均属于实测物理诚实性与核心交接契约问题，必须修复后再签收进入 Phase 2。
- **已独立验证完好、Round 2 严禁浪费重跑的资产**：
  - **24/24 次正式无重型插桩 `latency-only` 参考**（全部 73,413 output tokens 完整、`--runtime ascend`、空 `LD_PRELOAD`、`specialization_loads == []`、Azure 32/128/256 归档哈希一致）及容量对照；
  - **35/35 次 CPU 模板可达性预检**（6 覆盖 / 9 缺口 / 20 Stage 4 失败，全部 `given_work_ns=100000` 与输入 SHA-256 核验通过）；
  - 微探针 `cache-queued`、`dense`、`logits`、`moe-direct`、`attention`（FA3 Decode 主矩阵）、`attention-extend`（FA3 Extend 主矩阵）、`hccl-*`、`ep-0123`、`p2p-*`、`copy-*`（H2D/D2H 组）、9 组受控 `host-timing` 与 5 组 `batch-timing` 诊断记录；
  - 仓库边界完全干净（`CMakeLists.txt`、`src/`、`example/`、`docker/`、`third_party/` 零改动，`sha256sum -c raw/baseline.sha256` 全部 OK）。
- **Round 2 最小修复估算**：仅需小规模定向 NPU 补采（`auxiliary.py` 的 `ew`/`rope`/`embedding`、`compute.py` 的 `kv_write`/`metadata`/CANN fallback 及可选 FA3 代表点核剖面、`load-full` 带时间戳稳态重跑、`transport.py` 仅 `d2d` 冷/热队列重跑，合计约 8–10 分钟机时）+ 纯离线更新 `analyze.py`、`transport_analysis.py`、`reconcile.py`、`baseline_summary.py`、`manifest.py` 与 `report.py` 重新渲染 `phase1/report.md`。

---

## 附：独立核验清单摘要

- **仓库与基线边界**：实跑 `git branch --show-current`（`physics-modeling-and-modernization`）、`git rev-parse --short HEAD`（`96b518f`）、`git status --short`、`git diff --name-status HEAD -- CMakeLists.txt src example docker third_party`（空）、`git diff --cached --name-only`（空）、`git check-ignore -v data/physics-probing/phase1/manifest.json`（匹配 `.gitignore:23:/data/`）、`sha256sum -c data/physics-probing/phase1/raw/baseline.sha256`（5/5 OK）；全程未读取或触碰 `.personal/` 与 `docs/note.md`。
- **脚本与框架源码穿透**：逐行通读 `scripts/{device,auxiliary,compute,analyze,fit,reconcile,transport,transport_analysis,report,baseline_summary,coverage,manifest,workloads,reference_matrix}.py`、`scripts/{ascend,probe-matrix,finalize,capacity-budget,run-phase}.sh`，核对 `third_party/sglang/.../{ascend_backend,qwen3,llama,mistral,logits_processor}.py` 与镜像内 `flash_attn_npu_v3/flash_attn_interface.py`（只读 `runc --network none`）。
- **原始数据与离线复算**：在 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`、`/home/prologue:ro`）内独立复算全部 Embedding/EW/RoPE 冷热配对、Dense 冷热与分组/重复几何比值、FA3 Decode/Extend 标度与 CANN fallback、MoE 计数向量精确去重与有符号差值、`load-full` 逐时刻遥测与同卡偏移、`copy-*` D2D 与 pageable/pinned NUMA 曲线、P2P/HCCL/EP 统计、`host-prompt-32`/`host-long` 运行时及线程切换轨迹、`decode-reconciliation.json` 分量占比，以及全部 24/24 参考与 35/35 预检完整性。
