# Phase 1 独立评审 · p1-review-gpt-r1

## Overall Verdict

**REDO**

八场共 24 次正式 `latency-only` 参考及 35 次 CPU 预检均可由原始记录复核。阻塞项集中在微探针的测量口径、Decode 设备服务对账，以及 Phase 2 采用共享域所需的证据。下文 `phase1/` 指窗口执行目录，`scripts/`、`raw/`、`references/`、`preflight/` 与 `manifest.json` 均相对 `/home/prologue/data/physics-probing/phase1/`。

## Must Fix

### 1. 控制冷热对照的计时条件

- **证据与触发**　`scripts/auxiliary.py:17–37` 的 Embedding、RMSNorm、AddRMSNorm 和 SwiGLU 热组使用 `k=8`、GEMM lead 和三次 settle，冷组使用 `k=1`、拷贝 lead 且无 settle。`scripts/device.py:78–92` 的事件窗口包含循环中的设备空档。`raw/embedding/rank-0.jsonl:533–534` 的相同 `synthetic/TP8/shard0/M=1/uniform`、相同命中数与独立行数，复算为热 `283.59 µs`、冷 `26.65 µs`。252 对 TP-local 样本的冷/热中位比是 `0.1355`，42 对 TP1 样本则为 `1.1975`。历史 `raw/ew/stop.txt:1` 已记录 RoPE 的多调用热窗口受发射限制，`raw/rope/` 的重测只对 fused/separate 统一了窗口长度。
- **影响与归属**　Exp 1D、3A 的冷热差和 Phase 2 的缓存条件不能从这些对照辨识。由 `scripts/auxiliary.py` 的测量生产者统一两组的窗口和排队条件，单独验证发射空档与预置缓存方式对结果的影响。保留现有对照的协议标签，对仍无法分离的结果明确标注缺口，再更新 `raw/micro-analysis.json` 与报告。

### 2. 将 FA3 API 窗口与设备服务分开

- **证据与触发**　`phase1/plan.md:88–93,182–184` 要求分辨 FA3 调用、元数据和 KV 写入，并按串行设备服务对账。`scripts/compute.py:331–334,372–390` 调用整个 FA3 API，Extend 无计时前排队。`raw/attention-extend/rank-0.jsonl:1–2` 的 Q16、单成员、无前缀点为 `16.113/16.064 ms`，冷组 wall 为 `16.166 ms`。镜像内 `flash_attn_npu_v3/flash_attn_interface.py:100–152,1047–1082` 最终进入编译扩展 `flash_attn_npu_3.fwd`，现有记录未分解其发射、等待和核区间。`raw/frozen-coefficients.json` 的 `extend-False` 启动项为 `16219.31 µs`、KV 系数为零。`decode-False` 的启动项为 `429.87 µs`，而 `raw/attention/rank-0.jsonl:178,190` 在同一 `B=4/Hq=16/Hkv=4` 下，KV 从 `8 MiB` 增至 `64 MiB`，API 中位数由 `436.69` 变至 `434.72 µs`。`scripts/analyze.py:233–255,295–302` 的两种 Decode 拟合只训练并检验均匀分布，`decode-True` 的两项附加系数均为零。报告的 `2.67%` 是未见头型下对总窗口的误差。
- **影响与归属**　`phase1/report.md:37–59,108–113` 已提示 Extend 包络，但 Phase 2 仍缺少核服务、因果 pair 与 KV 访存贡献的证据边界。`scripts/reconcile.py:87–115,182–207` 无条件把同类 Decode 窗口逐层加入设备服务。四场首步有 `55.6%–59.0%` 的所谓设备服务来自该项，直接改变 `phase1/report.md:250–266` 的残差口径。由 Attention 探针和分析生产者对代表点补可辨识的核与 API 边界，或保留 API 条件曲线并明确设备服务与物理斜率缺口。由对账生产者按相同边界重列设备与 API 分量、条件区间和剩余项。

### 3. 对齐 Attention 辅助路径和缓存标签

- **证据与触发**　`scripts/compute.py:292–295,392–420` 用 Attention 读全上下文的 `kv_bytes` 决定 KV 写入轮换份数，写入只更新新 token 的 slot。`raw/attention/rank-0.jsonl:191` 的 `B=4,ctx=8192,Hkv=4` 点标为 `cold`，9 份地址、每次逻辑写 `8192 B`，再次访问前的逻辑写入合计仅 `64 KiB`。`scripts/baseline_summary.py:133–143` 排除了这些 `component` 行，`scripts/reconcile.py:116–117` 仍将它们直接读为冷组。该探针还让 Decode 的 `metadata` 调用执行 `lengths.max().item()`，原生该标量读取位于 `ascend_backend.py:1415–1433` 的 Extend 路径，Decode 的 FA3 调用在同文件 `2585–2604` 直接消费既有元数据。
- **影响与归属**　原生 CANN Extend 在 `third_party/sglang/python/sglang/srt/hardware_backend/npu/attention/ascend_backend.py:1461–1479` 传入二维 query/out，`scripts/compute.py:313–314,336–355` 的 fallback 传入三维 query/out。`raw/attention-extend/rank-0.jsonl:202,1038` 的同几何 API 窗口约为 `16258.11` 与 `281.72 µs`，现有 fallback 证据缺少原生张量路径和结果等价核验。由 `scripts/compute.py` 的探针生产者按真实写入或显式驱逐标记缓存条件，按相位对齐元数据与 fallback 输入，并补至少一个同形状结果核验。由对账生产者使用修正后的 KV 写入条件，保留证据缺项。

### 4. 复核 Grouped GEMM 的实际路由偏斜

- **证据与触发**　`scripts/compute.py:162–167,196–203` 为合法路由数截断热点比例，`scripts/analyze.py:261–266,309–317` 按声明标签汇总留出。与 `uniform` 的实际 `counts` 逐组匹配后，`hot50` 与 `hot80` 都有 `13/55` 点与训练组的计数向量完全相同。`raw/moe-direct/rank-0.jsonl:2,4,6` 的 `rows=8,active=1` 三组均为 `[8,0,…]`。同文件 `326,328,330` 的 `rows=4096,active=32` 最大专家负载为 `128/2048/3277`，后两组相对均匀组分别慢 `17.54%/28.70%`。
- **影响与归属**　`phase1/report.md:99–104,111` 的模型残差表将重复配置和实际偏斜混在同一组，无法说明最大专家负载的增量效应。由 `scripts/analyze.py` 和报告生产者按实际计数向量配对，单列重复性、真实偏斜的有符号时延差与支持域。两个热点组各有 42 对不同向量的对照可用于重算。

### 5. 补齐满机负载的稳态对照

- **证据与触发**　`phase1/plan.md:99–101` 要求从偏移中区分热态、降频及可能的争用。`scripts/compute.py:464–472` 先测 GEMM，`:372–391,421–432` 先测 FA3 再做 30 s FA3 soak。`raw/load-full/rank-0.jsonl:1–4` 的前三行依次为两组 GEMM 与 FA3 的窗口，第四行只有 `seconds=30,calls=67488`。`scripts/device.py:90–106` 无绝对窗口时间戳，`raw/load-full/telemetry.log:1,1211,1332` 跨容器期采集，无法与窗口对应。报告的跨卡偏移以卡 0 为分母。可同卡比较的物理卡 2 的 FA3 由单卡 `423.98 µs` 至满机 `483.55 µs`，偏移约 `14.05%`，报告列为相对卡 0 的 `1.08`。
- **影响与归属**　`phase1/report.md:63–97` 当前支持短测多卡偏移与满机遥测范围，满机稳态服务及归因仍缺。由负载探针生产者在连续负载内或预热后采集时间戳对齐的窗口，报告有单卡对照的同卡比值、rank 分布及热态和频率状态。证据不足的偏移保留未归因标签。

### 6. 交接报告应给出各作用域的实测依据与适用范围

- **证据与触发**　`phase1/plan.md:203–210` 要求按原语交付模型族、共享证据及适用范围。`phase1/report.md:24–35,108–120` 只报 Dense 合并留出误差和 Tier 1 候选。`raw/micro-analysis.json` 的 `fits.dense.moe-tp4.linear.all` 为 66 点、中位 `42.47%`、p95 `71.85%`，线性模型的 `within_marginal_bounds.n=0`。同几何 Mistral 的 `repeated_geometry.linear` 为 88 点、中位 `7.04%`。报告 `45–46,61,117` 列 Embedding 聚合误差与 Tier 3，但 `raw/frozen-coefficients.json` 的 `tp_local` 的 `row_bytes` 与 `table_bytes` 系数都为零，且报告未给出这一可辨识性限制。
- **影响与归属**　`phase1/report.md:124–190` 列部分 HCCL 时间及物理页驻留未知的 pinned 对照。可验证的 pageable `64 MiB`、固定 NPU 0、非阻塞 D2H wall 在 NUMA 6/4/0 分别为 `2631.29/3487.15/3452.11 µs`，原值位于 `raw/copy-0-{6,4,0}/rank-0.jsonl:95`。两条 P2P 路径已有直接对照，`64 KiB` 最慢 rank 中位数为 `60.58/37.10 µs`，报告渲染器的筛选省略整组 P2P（`scripts/report.py:316–355`）。由 `scripts/report.py` 的报告生产者引用分组留出及物理条件，将已有的 NUMA、P2P、collective 拟合、Embedding 与融合/分离测量提炼为可执行的 Tier 建议、条件和证据缺口。系数为零、边界外推与独立复测分别写清，避免 Phase 2 将待验证候选直接当成可共享参数。

## Suggestions

1. 在参考表旁直接展示 C1 三次正式试次提交未重叠，以及 C4 的实测批宽和排队驱动因素。`raw/reference-analysis.json` 已保留 overlap，`raw/scheduling-diagnostics.json` 已保留首次批次时间。Azure-128 的 `kv8192` 首次试次可标明主动终止、容器 `137` 和 `elapsed_ns=788279820`，与 `capacity-trial-retry` 的完成记录并列。证据见 `scripts/capacity-budget.sh:9–33` 和 `references/azure-128-kv8192/capacity-trial/execution.json:871–875`。
2. 保留矩阵行数检查，并在 `raw/coverage.json` 的摘要展示分阶段退出和替代采样路径。`raw/phase-run.log:2–3` 的 `attention` 与 `ew` 已保留原有 `137` 和对应 `stop.txt`。后继 `attention-extend` 和 `rope` 完成，当前 `complete` 只表示采纳行数达到预期。Pinned `move_pages` 的逐页 `-14` 可明确写为 `-EFAULT`，这些页的位置未确定。[Linux move_pages(2)](https://man7.org/linux/man-pages/man2/move_pages.2.html)
3. Host 交接可列出可复用的坐标级例子。`raw/host-axes.json` 的 176 个受控 `run_batch` 分组均无 `kv_pages` 值，部分子 scope 有值。按线程调度区间积分得到的是线程在核运行时间，适合与 enqueue/dequeue、包络和控制轴一起查阅。

## Verification Summary

- **仓库边界**　实际运行 `git branch --show-current`、`git rev-parse --short HEAD`、`git status --short`、`git diff --name-status HEAD -- src example docker CMakeLists.txt third_party`、`git diff --cached --name-only`、`git check-ignore -v data/physics-probing/phase1/manifest.json` 及 `git ls-files -- data/physics-probing/phase1`。分支为 `physics-modeling-and-modernization`，HEAD `96b518f`。主仓闭包相对 HEAD 无改动，暂存区无改动，`/data/` 被忽略且 Phase 1 数据无跟踪文件。起始工作树有七份 `plan.md` 和 `swarm-workflow.md` 的已有编辑，与 `raw/git-before.txt` 一致，交付快照相对起始快照仅多 `phase1/report.md`。相对 `4bd4bca` 的 `src/engine`、`src/probes`、`src/shared` 无差异。未打开 `.personal/` 或 `docs/note.md` 内的文件。
- **资产与命令**　`sha256sum -c raw/baseline.sha256` 验证引擎、计划和三份模型配置。`docker image inspect` 核对三份镜像 ID。逐项核对 `manifest.json` 的 76 个输入哈希和 1360 个证据文件，以及报告的 67 个目标路径。Azure 32、128、256 的归档输入哈希和请求记录一致。`bash -n`、`ruff check --no-cache --target-version py311 --extend-ignore B023` 通过。隔离容器运行 `report.py`，输出与已有报告逐字节一致。
- **预检与正式参考**　在挂载只读的 `prologue-modeling:ubuntu24.04` 上用 `--runtime runc --network none` 执行内联 `python3 -B`。核对 35 个 `scenario/release` 的输入哈希、`given_work_ns=100000` 和产物，确认覆盖 6、模板缺口 9、执行失败 20，并查看首缺口及 Stage 4 `core.log`。对八场各三次逐一读取 `execution.json`、`result.json`、`capture.json`、`session.json`、`request-delivery.json` 与原始 `latency.json`。24 个不同容器、共 73413 个输出 token，均为 `latency-only`、`--runtime ascend`、空 `LD_PRELOAD` 与空 `specialization_loads`，请求和输出完整。独立复算 TTFT、scheduler TTFT、nearest-rank p95、TPOT、最后发布、吞吐、三次 median/min/max/CV，与 `raw/reference-analysis.json` 一致。另核对容量对照的启动终止和成功补录记录。
- **原始探针与派生量**　从 `raw/*/rank-*.jsonl` 独立复算 6685 个设备样本行的 median、p10、p90 和 CV，核对 Dense TP2 GateUp 的 `105.06 → 161.21 µs`、FA3/CANN 代表点、同形状 Embedding 冷热、MoE 实际分组、NUMA 代表点及 HCCL 最慢 rank（TP2 `4 KiB` AllReduce 为 `38.09 µs`）。读取 `raw/cache-queued/`、`raw/load-full/`、`raw/ep-0123/`、`raw/p2p-*/`、`raw/copy-*/`、`raw/host/` 与 `raw/batch-timing/`。在同一只读容器以内存接收脚本输出，重放并比对 `frozen-coefficients.json`、`micro-analysis.json`、`host-analysis.json`、`host-axes.json`、`transport-analysis.json`、`scheduling-diagnostics.json` 和 `decode-reconciliation.json`。四场诊断各 510 步，独立按请求重算的残差 `62.57–71.62`、`64.81–68.81`、`64.37–74.63`、`52.12–59.66 ms` 与报告一致，物理口径见阻塞项 2–3。
- **复核范围**　仅做静态、原始记录与隔离离线复算。新 NPU 采集、CPU 预测重跑及引擎重建未执行。
