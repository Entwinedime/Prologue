# Phase 10 权威执行计划：冷启动最小全链路闭环与物理对齐诊断

> **计划状态**：**`v2`（`AUTONOMOUS` 冻结收口合同 · 2026-12-05 01:20 锁定）**——已承接并固化敏捷阶段 `S01`（[agile-audit.md](agile-audit.md)）、`S02`（四步正交采集重构，[S02-report](sprints/S02-acquisition-workflow-report.md)）、`S03`（纯核 FA3，[S03-report](sprints/S03-fa3-pure-kernel-report.md)）、R1/R2 终审通过并本地提交于 `0554b0c`（`cb76daf` / `5b56696` / `0554b0c`），以及 **`S04` 全栈采集开销最小化**（[S04-plan](sprints/S04-observation-overhead-plan.md) · [S04-report](sprints/S04-observation-overhead-report.md)）与双维度工程规范同步（`HEAD = 0554b0c` 工作区未提交改动）。
> - **本批无人值守入口与出口合同**：入口步 = **`from Review`（跳过 Plan/Impl，直接对 `0554b0c` 之后全部 S04 源码/探针/单测/规范改动执行双独立四层审查 `review-r3.{a,b}.md` → 仲裁 `review-r3.md`）**；若 `REDO` 则挂载双只读顾问按阻塞项闭环修复（限 ≤2 轮）并复验；审查 `PASS` 后**不再补跑 3× 参考或 `p10-diag-c2`**，直接整理 [report.md](report.md)、按 `AUTO_LOCAL_COMMIT_ON_PASS` 显式本地 `git commit`（**严禁 `git push`**），随后无缝转入 **Phase 11（`from Plan`）→ 冻结 SHA/镜像 → Phase 12（`from Plan`）**。
> - **实时模型、预算与护栏**：严格遵循 [../status.md](../status.md)（物理卡 `[0, 1]`、单 Phase 预算上限 `28,800 card-s` / 双卡 4 小时；全程保持 `< 6%` 精度目标与双维度工程约束；主干全程仅用 `gemini-4-neon-xhigh`，配额耗尽立即停机；`Impl` 伴随双只读顾问优先 `claude-opus-5-5-high`、耗尽热切 `gemini-4-neon-xhigh`；中小型机制缺陷可自主走完整 Plan→Impl→Review 闭环，遇重大架构推翻、物理前提不成立或 `REDO > 2` 立即停机；严禁清空 `data/phase10/store/`、`store-s02-clean/`、`store-s03-clean/`、`store-s04-clean/`）。
> - **历史初版记录（v1）**：下方正文原样保留 `699d9d3` 初版规划与双案仲裁记录供追溯。
> **初版制定方式**：独立规划仲裁定稿（`p10-plan-merge` 基于 `699d9d3` 仲裁合入 Draft A 与 Draft B）  
> **所属窗口**：`2026-12-02_physics_modeling_and_modernization`  
> **宏观依据**：[phases/phase-10-cold-start-closure-diagnosis.md](../phases/phase-10-cold-start-closure-diagnosis.md)、[outline.md](../outline.md)、[swarm-workflow.md](../swarm-workflow.md) §4 四层宪法、[phase7b/reviews/review-r3.md](../phase7b/reviews/review-r3.md) §5、[phase1/report.md](../phase1/report.md)  
> **基线与轨道**：分支 `physics-modeling-and-modernization`，`HEAD = 699d9d3`（Phase 1–9 全部 PASS）；**诊断轨**（允许根治 Class 1 代码 Bug 与经拍板的 Class 2 机制问题；严禁触碰 Phase 12–13 盲测留出集；严禁自动 `git commit`/`push`）

---

## 零、双案仲裁摘要（Draft A vs Draft B 实时源码核验裁决）

两份独立草案在宏观双主线、容器化 `run_prologue` 封装（规避宿主机 Python 3.9.9 约束）、`/home/prologue/data/phase10/` 隔离工作区、全链路波次审计、18 原语反演首检与 FA3 双计正面裁决上高度一致。经逐行对照 `699d9d3` 源码与现场环境核验，对以下 **8 处核心分歧** 作出终审裁决：

| 议题 | 裁决结论 | 实时源码与物理依据 |
| :--- | :--- | :--- |
| **1. 诊断负载设计** | **采纳 B（3 组全 `arrival_ns=0` 负载：`p10-short-c1`、`p10-med-c4` 冷启动补库 + 未见留出插值 `p10-diag-c2`）**；淘汰 A 的 `arrival_ns=1.2 s` 错峰负载 | Phase 1 实测 `Qwen3-8B TP2` Prefill ~760 ms、Decode ~100 ms/步，而 `--gap-fallback-ns 100000`（0.1 ms）下整条模拟轨迹 <50 ms 结束；A 的 `1.2 s` 错峰到达会在扫缺与实测之间跨越到达边界触发控制轨迹跳变（见 `performance_io.cpp:504-505` 显式警示），且变并发排队属 Phase 11 范围。B 的三组并发负载轨迹对占位耗时严格不变、覆盖 `M ∈ {1, 4, 64, 256}` 多点物理斜率，并额外以 `p10-diag-c2`（`c=2, M=128`）零补采检验支持域内插值。 |
| **2. `--extrapolation` 策略** | **综合 A/B**：冷启动补库（Step 2）与训练负载预测（Step 3/4）显式使用 **`--extrapolation strict`** + `--gap-fallback-ns 100000`；未见插值靶标 `p10-diag-c2`（Step 4）使用默认 **`--extrapolation controlled`** | `local_recipes.py:472-474,536-537` 在 Wave 0 随模板一并发布单批宽 `host_interval`/`config_residual` 样本；若冷启动用默认 `controlled`，另一批宽会静默常数外推而跳过 Wave 4 Host 斜率采集。`strict` 强制 `p10-short-c1`/`p10-med-c4` 100% 实测覆盖（并配残差 `context_tokens` 爆炸诊断护栏）；`p10-diag-c2` 用 `controlled` 保证稳定出数并由 `ExtrapolationLedger` 诚实披露是否实现 0 外推。 |
| **3. `topology-context.json` `config_id` 与分区键核验** | **修正 B 的字段漂移**：统一 `topology-context.json["attributes"]["config_id"]` 与 `explore-cold.json["configurations"][0]["id"]` 为 **`"qwen3-8b-tp2-p10"`** | 草案 B 两处分别写了 `"qwen3-8b-tp2-p10"` 与 `"qwen3-8b-tp2"`。另已逐一核验 `performance_catalog.json`、`work_features.cpp:135-144,234-242` 与 `primitives.py:178`：`partition_for()` 优先级为 `declared > local > context.attributes`，故 `"timing_basis": "host_wall"` 仅补齐 `host_transfer`，绝不覆盖 `paged_attention` 已声明的 `"fa3_api_envelope"`。 |
| **4. 缓存命中验证口径** | **合并 A + B 为三口径（Step 3A/3B/3C）**：3A 同目录幂等 `basis` 快路径复跑；3B 新目录 `--libraries store --deployment` 实跑引擎 0 缺口；3C 新目录锁死 `$RELEASE_DIR` 无卡 `--details` 纯 CPU 复现 | A 的 2A 仅验证 `outcome.json["basis"]` 跳过引擎，B 的 3.2 才真正驱动引擎在新目录验证空缺口与 0 新增发布；两者互补且总耗时仅数秒零 NPU。另核验 `options.py:30-33`：Step 3C 启用 `--details` 时禁用 `collect_gaps`，**严禁**同时传 `--gap-fallback-ns`。 |
| **5. 封印与参考采集先后顺序** | **采纳 A**：所有目标的离线预测与 `PredictionSeal.create()`（Step 4）**严格先于任何真机参考采集**（含详采、`--host-timing` 与 `--latency-only`） | 贯彻零参考信息泄漏的科学纪律，且 `predict run --execution-trace` 单次产出同时服务于 `verify autonomous --sealed-prediction` 与 Step 7 逐步对账。 |
| **6. `--host-timing` 配对参考与 `cost extract-host`** | **采纳 A 补齐 B 的 Profiler 畸变盲区**：对 `p10-med-c4` 增加一次配对轻量 `--host-timing` 采集（`p10-med-c4-host`，绝不写入 `store/`），经 `prologue work-identities --topology-context` + `cost extract-host` 提取无 CANN Profiler 畸变的逐区间 Host 实测时长 | 详采受 CANN Profiler 插桩影响导致 Host CPU 时长畸变；已现场验证 `HostCostSamples` 与 `PredictionSeal` 均可在 `prologue-modeling:ubuntu24.04` 直接纯 CPU 导入运行，与 `cli.py:270-271` 契约完全吻合。 |
| **7. Class 1/2 镜像重建命令** | **采纳 A，纠正 B**：重建推理/控制镜像**必须使用 `./docker/build_inference.sh`**；并采纳 B 的最小重建分层规则（仅改 `host/` 或 `verification/` 挂载即生效，免重建镜像） | 核验 `docker/images/sglang/Dockerfile:6-9` 与 `docker/build_inference.sh`：`Dockerfile` 强制要求 40 位 hex `ARG SGLANG_REVISION` 且 `control` 须串行继承刚构建的 `sglang-profile`；裸执行 `docker compose build sglang-profile control` 会直接失败。 |
| **8. FA3 双计口径与 Class 2 暂停门槛** | **融合 A + B**：Step 7 表 C 同时量化成分双计上界 $\Delta_{\text{FA3-double}}$ 与关键路径真实墙钟膨胀 $\Delta_{\text{FA3,wall}}$（对比无 Profiler 畸变 `--host-timing`），触发门槛同时检验相对真实 TTFT/TPOT 占比（≥5%）与真机自然波动（>2σ）或高估解释率（≥50%） | 单看成分相加可能高估并行重叠部分，单看详采墙钟会受 CANN Profiler 污染；两指标结合 `execution.jsonl` 关键路径边拓扑可对 FA3 双计给出铁证定性。 |

---

## 一、目标、范围与红线（Big Picture）

Phase 10 是全仓重建（Phase 2–9）完成后的第一道 **Ascend 910B3 真机实证关口**，在单配置（`Qwen3-8B TP2`，物理卡 `[0, 1]`，同 NUMA 6）、极轻诊断流、**从完全空库目录起步**的受控条件下，同时完成两条诊断主线：

1. **主线 A（功能可用性闭环）**：
   - 基于最新三镜像与隔离构建的 Release `prologue` 二进制，从空 `data/phase10/store` 起步完整跑通 `predict explore --deployment`：Wave 0（worker 初始化与调度/模型动作模板采集）→ `--collect-gaps` 全轨迹缺口扫描 → Waves 1–3（三档 15 原语几何反演 + v2 512 MiB 冷驱逐微探针批量补采）→ Wave 4（Host/残差复用与补采）→ `LocalLibraryIncrement` 池化重拟合与 `.library.lock` / `current.json` 原子发布 → 零死循环收敛至 `complete`；
   - 通过三口径缓存命中复验（同目录 `basis` 命中、新目录库模式 0 补采、新目录锁死发布纯 CPU 复现），并完成离线封印预测 → 独立真机参考 → `verify structure` 与 3× `--latency-only` `verify autonomous --sealed-prediction` 闭环评分。
2. **主线 B（核心机制首检 & FA3 双计裁决）**：
   - 真机首验 `--collect-gaps` → `plan_tiered_gaps` → `LocalPrimitive._invert()` 几何反演 → v2 微探针（`queued_single_v2` / `fa3_api_envelope` / `operand_ready_wall`）→ `LocalLibraryIncrement` 池化发布是否一次消缺、零死循环，并核查是否存在应归 16 类物理原语却泄漏至 `config_residual` 的算子；
   - 正面定量裁决 [phase7b/reviews/review-r3.md](../phase7b/reviews/review-r3.md) §5 遗留风险：逐层拆解 36 层 FA3 `paged_attention`（挂在 `_ZN9SplitFuse7FAInfer` 上的 `fa3_api_envelope`）与同作用域前置 Host 准备段/同步 `aclrtMemcpy` 在 Prefill 与 Decode 关键路径上是否存在系统性双计，并完成 18 原语设备时间 + 因果粗化 Host 时间的逐步物理对账。

### 严格范围与治理红线

- **零触碰后续留出集**：严禁消费或修改保留给 Phase 11–13 的场景与留出参考（`long-decode-c1/c4`、`long-prompt*`、`var-concurrency-*`、`azure-*`、`kv8192`、`qwen8-tp4`、`mistral7-tp2`、`qwen30-tp4-ep4`、PP/PD/MoE-EP）。
- **实验产物严格隔离**：所有 Phase 10 编译目录、编译缓存、空库目录、冻结输入、运行输出、参考录制、验证报告与只读诊断脚本全部落盘于 `.gitignore` 已忽略的 `/home/prologue/data/phase10/`（或容器 `/tmp`）；**严禁提交 `data/` 或 `build/`**，**严禁在 `src/` 下放置测试或诊断脚本**，**严禁读取、修改、暂存或提交 `.personal/` 与 `docs/note.md`**。
- **诚实建模与四层宪法**：严禁硬编码倍率、残差补偿表或看参考误差回调参数；Class 1 缺陷按单一所有权修根因 + 补根 `tests/` 回归单测（零兄弟猜忌防御）；Class 2 抽象/物理问题**立刻暂停**呈报审批，严禁擅改物理口径。

---

## 二、现场核验环境与冻结资产清单（Live-Verified at `699d9d3`）

以下资产、版本、拓扑与挂载路径均已于 `699d9d3` 现场只读实测确认：

| 类别 | 现场核验事实 |
| :--- | :--- |
| **Git 基线** | 分支 `physics-modeling-and-modernization`，`HEAD = 699d9d3`（工作树除未追踪 `.personal/` 外完全洁净） |
| **冻结三镜像与 ABI** | `prologue-sglang:ubuntu22.04`（ID `20b39fbb50e7`，15.6 GB，Py 3.11.15）；`prologue-control:ubuntu22.04`（ID `50df75df3211`，15.6 GB，Py 3.11.15）；`prologue-modeling:ubuntu24.04`（ID `714f7f2cf777`，970 MB，Py 3.12.3 / GCC 13.3.0 / CMake 3.28.3 / clang-format 18.1.3）；基础参考镜像 `prologue-sglang-env:ubuntu22.04`（`717468ba134a`）。两推理/控制镜像 `org.prologue.sglang.revision` 均为 `4e155ecc31af486c2878af4943a41c8378f69525`，与 [`abi/symbols.py:8`](../../../../src/python/prologue/integrations/frameworks/sglang/abi/symbols.py#L8) 完全一致。 |
| **宿主机工具约束** | 宿主机 `/usr/bin/python3` 为 **Python 3.9.9**（无原生 Py 3.11+），`ruff` 位于 `/root/.local/bin/ruff`，Docker 为 `24.0.7`。**全部 `python3 -m prologue` 宿主机 CLI 必须经由下方已实测通过的 `data/phase10/run_prologue.sh`（基于 `prologue-modeling:ubuntu24.04` Py 3.12.3）执行。** |
| **物理 NPU 与 NUMA 绑定** | 8× Ascend 910B3（65,536 MiB HBM/卡，Driver `25.3.rc1`），8 卡均空闲（0 进程）。`WorkerPlacement.select([0, 1])` 实测返回：卡 `0` → **NUMA 6 / CPUs `144–155`**，卡 `1` → **NUMA 6 / CPUs `156–167`**；卡 `0/1` 构成同 NUMA HCCS 对（`topology_link = "same_numa"`）。 |
| **模型与驱动路径** | `/models/Qwen3-8B/config.json` 核验：`Qwen3ForCausalLM`、`bfloat16`、36 层、`hidden_size=4096`、`intermediate_size=12288`、`num_attention_heads=32`、`num_key_value_heads=8`、`head_dim=128`、`rms_norm_eps=1e-06`、`vocab_size=151936`（TP2 单卡 `hq=16, hkv=4, head_dim=128` → `head_geometry="16:4:128"`，本地 FFN `6144`，词表分片 `75,968` 行/rank；运行期自动 `load_format="dummy"` + `skip_tokenizer_init=True`）。`/usr/local/Ascend/driver`、`/etc/ascend_install.info`、`/etc/hccn.conf` 均存在可读；根分区余量 **1.1 TiB**，`/tmp` 余量 **226 GiB**。 |

### 容器化宿主 CLI 封装（`data/phase10/run_prologue.sh`，已实测通过）

> 机制核验：`prologue-modeling:ubuntu24.04` 以 `--runtime runc --network none` 运行，宿主机同路径绑定 `/home/prologue`、`/models:ro`、Ascend 只读驱动路径及 `/var/run/docker.sock`；已实测 `WorkerPlacement.select([0, 1])`、`docker --version`、`HostCostSamples` / `PredictionSeal` 导入以及 `--workdir /home/prologue` 对 `prologue-sglang:ubuntu22.04` 均 100% 正常。所有 CPU 建模/控制子容器自动使用 `--runtime runc --network none`，真机采集子容器由 `AscendDeployment` 显式使用 `--runtime ascend`。

```bash
#!/usr/bin/env bash
set -euo pipefail
exec docker run --rm --init --runtime runc --network none \
  -v /usr/bin/docker:/usr/bin/docker:ro \
  -v /var/run/docker.sock:/var/run/docker.sock \
  -v /usr/local/Ascend/driver:/usr/local/Ascend/driver:ro \
  -v /etc/ascend_install.info:/etc/ascend_install.info:ro \
  -v /etc/hccn.conf:/etc/hccn.conf:ro \
  -v /models:/models:ro \
  -v /home/prologue:/home/prologue \
  -w /home/prologue \
  -e PYTHONPATH=/home/prologue/src/python \
  -e PYTHONDONTWRITEBYTECODE=1 \
  prologue-modeling:ubuntu24.04 \
  python3 -m prologue "$@"
```

---

## 三、隔离工作区布局与精确输入 Schema（100% 对照源码核验）

### 3.1 目录契约（`/home/prologue/data/phase10/`）

```text
data/phase10/
├── run_prologue.sh                       # 宿主 CLI 容器封装（chmod +x，不入库）
├── build/                                # CMake Release 隔离编译目录 → prologue + prologue.sha256
├── compiler-cache/                       # Triton 缓存绝对路径（须先 mkdir -p，否则 Docker bind 报错）
├── store/                                # 完全空起步的可写双库目录（.library.lock / releases/ / current.json）
├── inputs/                               # 冻结输入 JSON + inputs.sha256
│   ├── deployment.json
│   ├── topology-context.json
│   ├── explore-cold.json
│   ├── target-p10-short-c1.json          # 单目标预测输入（含 prefixes: []）
│   ├── target-p10-med-c4.json
│   ├── target-p10-diag-c2.json
│   ├── capture-p10-short-c1.json         # = target-*.json + observe_all_workers: true
│   ├── capture-p10-med-c4.json
│   └── capture-p10-diag-c2.json
├── runs/
│   ├── 01-explore-cold/                  # Step 2 空库冷启动闭环 & Step 3A 同目录幂等复跑
│   ├── 02a-explore-store-hit/            # Step 3B 新目录库模式 --deployment 零补采复跑
│   └── 02b-explore-readonly/             # Step 3C 新目录锁死 $RELEASE_DIR 无卡 --details 复跑
├── sealed/                               # Step 4 离线预测 + SHA-256 封印（先于全部参考采集）
│   ├── p10-short-c1/                     # prediction/{result.json,execution.jsonl} + seal.json
│   ├── p10-med-c4/                       # prediction/{result.json,execution.jsonl} + seal.json
│   └── p10-diag-c2/                      # prediction/{result.json,execution.jsonl} + seal.json
├── references/                           # Step 5 独立 910B3 真机参考（绝不写入 store/）
│   ├── p10-med-c4-detailed/              # 详采（供 verify structure 与 Step 7 对账）
│   ├── p10-med-c4-graphs/                # capture project --product graphs --keep-intermediates
│   ├── p10-med-c4-host/                  # 配对 --host-timing 轻参考（供 Step 7 无 Profiler 畸变 Host 提取）
│   ├── p10-short-c1-latency/rep-{1,2,3}/ # 3× 无插桩 --latency-only 参考
│   ├── p10-med-c4-latency/rep-{1,2,3}/   # 3× 无插桩 --latency-only 参考
│   └── p10-diag-c2-latency/rep-{1,2,3}/  # 3× 无插桩 --latency-only 参考
├── verify/
│   ├── structure-p10-med-c4/
│   └── autonomous/{p10-short-c1,p10-med-c4,p10-diag-c2}/rep-{1,2,3}/
└── analysis/                             # Step 7 只读分析脚本、work-identities、host-samples、reconciliation.json
```

### 3.2 诊断负载矩阵（与 Phase 11–13 零重叠）

| 负载 ID | 角色 | 请求规格 | 物理与机制覆盖目的 |
| :--- | :--- | :--- | :--- |
| **`p10-short-c1`** | 冷启动补库 + 缓存命中 + 3× 自主验证 | 1 条：`arrival_ns=0, prompt=64, output=16` | `M=64` Prefill、`M=1` Decode（15 步），构成低端物理锚点 |
| **`p10-med-c4`** | 冷启动补库 + 缓存命中 + **`verify structure`** + **配对 `--host-timing`** + **3× 自主验证** + **Step 7 深度对账** | 4 条并发：`arrival_ns=0, prompt=64, output=24` | `M=256` Prefill（跨 `M=128` Dense GEMM 区间）、`M=4` Decode（23 步）、触发 `LocalSchedulerBatch.calibration_cuts()`、跨 target 缺口去重合并与 36 层 FA3/Host 逐步拆解 |
| **`p10-diag-c2`** | **留出插值靶标**（不进冷启动探索）+ 3× 自主验证 | 2 条并发：`arrival_ns=0, prompt=64, output=20` | `M=128` Prefill、`M=2` Decode（19 步），严格位于 `[1, 4]` 成员、`[64, 256]` 令牌与 `[64, 344]` KV 上下文包络内，检验零补采泛化与 `ExtrapolationLedger` 诚实度 |

> **轨迹不变性保证**：三组均满足 `arrival_ns=0`、总 prompt `≤ 256 ≤ max_prefill_tokens(512)`、并发数 `≤ max_running_requests(4)`，确保 `--collect-gaps` 占位耗时下的控制轨迹与真实代价下的执行轨迹严格一致。

### 3.3 权威 JSON 输入规范

#### 1. `data/phase10/inputs/deployment.json`（核验 [`deployment.py:26-50`](../../../../src/python/prologue/integrations/platforms/ascend/host/deployment.py#L26-L50)）
```json
{
  "acquisition_mode": "full",
  "physical_devices": [0, 1],
  "compiler_cache": "/home/prologue/data/phase10/compiler-cache"
}
```

#### 2. `data/phase10/inputs/topology-context.json`（核验 [`work_features.cpp:135-144,192-242,349-357`](../../../../src/engine/core/performance/work_features.cpp#L135-L144) 与 [`performance_io.cpp:334-352`](../../../../src/engine/core/performance/performance_io.cpp#L334-L352)）
```json
{
  "topology_links": [
    {
      "members": [0, 1],
      "topology_link": "same_numa"
    }
  ],
  "attributes": {
    "hardware": "Ascend910B3",
    "config_id": "qwen3-8b-tp2-p10",
    "cache_regime": "cold",
    "memory_kind": "pageable",
    "numa_locality": "same_numa",
    "sync_mode": "blocking",
    "timing_basis": "host_wall"
  }
}
```
> **分区键精确核验**：`partition_for()` 按 `declared (step.partition) > local > context.attributes` 查找；缺失任一必需键将导致该工作区间静默回退为 `config_residual`。上表完备覆盖全部 16 类物理原语所需外部上下文（`local_d2d` 取 `cache_regime="cold"`，`hccl_*` 经 `topology_links` 绑定 `[0, 1] -> "same_numa"`，`host_transfer` 取 `pageable/same_numa/blocking/host_wall` 且通过 `primitive_probes.py:68-71` 校验，`paged_attention` 已声明 `timing_basis="fa3_api_envelope"` 优先胜出不被覆盖，`config_id` 与 `explore-cold.json` 严格同名）。

#### 3. `data/phase10/inputs/explore-cold.json`（核验 [`exploration.py:32-49`](../../../../src/python/prologue/host/workflow/exploration.py#L32-L49) 与 [`configuration.py:19-48`](../../../../src/python/prologue/integrations/frameworks/sglang/shared/configuration.py#L19-L48)）
```json
{
  "framework": "sglang",
  "model": {
    "path": "/models/Qwen3-8B",
    "dtype": "bfloat16"
  },
  "configurations": [
    {
      "id": "qwen3-8b-tp2-p10",
      "instances": [
        {
          "id": "serving",
          "mode": "null",
          "configuration": {
            "tp": 2,
            "page_size": 16,
            "attention_backend": "ascend",
            "max_running_requests": 4,
            "max_total_tokens": 8192,
            "max_prefill_tokens": 512,
            "prefill_chunk_tokens": 0
          }
        }
      ]
    }
  ],
  "workloads": [
    {
      "id": "p10-short-c1",
      "prefixes": [],
      "requests": [
        {"id": "c1-r1", "arrival_ns": 0, "prompt_tokens": 64, "output_tokens": 16}
      ]
    },
    {
      "id": "p10-med-c4",
      "prefixes": [],
      "requests": [
        {"id": "c4-r1", "arrival_ns": 0, "prompt_tokens": 64, "output_tokens": 24},
        {"id": "c4-r2", "arrival_ns": 0, "prompt_tokens": 64, "output_tokens": 24},
        {"id": "c4-r3", "arrival_ns": 0, "prompt_tokens": 64, "output_tokens": 24},
        {"id": "c4-r4", "arrival_ns": 0, "prompt_tokens": 64, "output_tokens": 24}
      ]
    }
  ]
}
```

#### 4. 单目标预测输入与参考采集输入派生契约（核验 [`target.py:35`](../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/target.py#L35) 与 [`verification/common.py:93-116`](../../../../src/python/prologue/verification/common.py#L93-L116)）
- 为 `p10-short-c1`、`p10-med-c4`、`p10-diag-c2` 各派生一对输入：
  - `inputs/target-<name>.json`：仅含 `{"model", "instances", "workload"}` 三顶层键，字段与 `explore-cold.json` 逐字节一致（均显式保留 `"prefixes": []`）；
  - `inputs/capture-<name>.json`：`target-<name>.json` + `"observe_all_workers": true`（保证 `ReferenceRecording.input_difference()` 与 `session_difference()` 零差异）。
- `p10-diag-c2` 的 `workload`：
  ```json
  {
    "id": "p10-diag-c2",
    "prefixes": [],
    "requests": [
      {"id": "c2-r1", "arrival_ns": 0, "prompt_tokens": 64, "output_tokens": 20},
      {"id": "c2-r2", "arrival_ns": 0, "prompt_tokens": 64, "output_tokens": 20}
    ]
  }
  ```

---

## 四、分步执行手册（Step-by-Step Runbook）

### Step 0：隔离工作区初始化、环境自检与冻结输入落盘（零 NPU）

1. 核对 `git rev-parse --short HEAD`（应为 `699d9d3`）、`git status --short`、`npu-smi info`（卡 0/1 空闲）、`docker ps`（无残留 `prologue-*` 容器）与三镜像 ID。
2. 初始化隔离目录（**确保 `data/phase10/store` 为空目录且 `data/phase10/compiler-cache` 已存在**）：
   ```bash
   mkdir -p data/phase10/{build,compiler-cache,inputs,runs,sealed,references,verify/autonomous,analysis}
   rm -rf data/phase10/store && mkdir -p data/phase10/store
   ```
3. 写入 `data/phase10/run_prologue.sh`（见 §二）并 `chmod +x data/phase10/run_prologue.sh`；写入 §3.3 全部 9 份冻结输入 JSON 到 `data/phase10/inputs/`，并执行 `sha256sum data/phase10/inputs/*.json > data/phase10/analysis/inputs.sha256`。

---

### Step 1：Release C++23 引擎隔离构建与全量离线基线门禁（零 NPU）

严格使用 `--runtime runc --network none` 及源仓只读挂载 `/repo:ro` 编译 Release 二进制，并跑通 CTest、lint 与双容器 `tests/python`：

```bash
docker run --rm --runtime runc --network none \
  -v "$PWD:/repo:ro" -v "$PWD/data/phase10/build:/build" \
  prologue-modeling:ubuntu24.04 bash -lc \
  'cmake -S /repo -B /build -DCMAKE_BUILD_TYPE=Release && cmake --build /build --parallel 8 && ctest --test-dir /build --output-on-failure && sha256sum /build/prologue > /build/prologue.sha256'

/root/.local/bin/ruff check --target-version py311 --no-cache src example tests
/root/.local/bin/ruff format --check --no-cache tests/python

docker run --rm --runtime runc --network none \
  -v "$PWD:/repo:ro" \
  -e PYTHONPATH=/repo/src/python -e PYTHONDONTWRITEBYTECODE=1 \
  -e PROLOGUE_BINARY=/repo/data/phase10/build/prologue \
  prologue-modeling:ubuntu24.04 python3 -m unittest discover -s /repo/tests/python -v

docker run --rm --runtime runc --network none \
  -v "$PWD:/repo:ro" \
  -e PYTHONPATH=/repo/src/python -e PYTHONDONTWRITEBYTECODE=1 \
  prologue-sglang:ubuntu22.04 python3 -m unittest discover -s /repo/tests/python -v
```
- **验收**：0 编译告警、CTest 全绿、`ruff check/format` 0 告警、双容器 `tests/python` 0 失败（建模容器 PyTorch 项按预期 skip，SGLang 默认 `LD_PRELOAD` 容器二进制项按预期 skip），留存 `data/phase10/build/prologue.sha256`。

---

### Step 2：完全空库冷启动全链路闭环（`predict explore --deployment`）

从空 `data/phase10/store` 起步，启用 `--extrapolation strict` 与 `--gap-fallback-ns 100000`（未传 `--details` 且有 `--deployment` 时 `ExplorationTask` 自动启用 `--collect-gaps`）：

```bash
data/phase10/run_prologue.sh predict explore \
  --input /home/prologue/data/phase10/inputs/explore-cold.json \
  --libraries /home/prologue/data/phase10/store \
  --output /home/prologue/data/phase10/runs/01-explore-cold \
  --binary /home/prologue/data/phase10/build/prologue \
  --timeout 600 \
  --topology-context /home/prologue/data/phase10/inputs/topology-context.json \
  --extrapolation strict \
  --gap-fallback-ns 100000 \
  --deployment /home/prologue/data/phase10/inputs/deployment.json \
  --card-budget-seconds 5400 \
  --postprocessing-budget-seconds 2400 \
  --attempt-limit 45 \
  --storage-bytes 10737418240 \
  --prediction-workers 1 \
  --control-image prologue-control:ubuntu22.04 \
  --modeling-image prologue-modeling:ubuntu24.04 \
  --source-image prologue-sglang:ubuntu22.04
```

#### Step 2 必查遥测与收敛审计清单
1. **终态与波次**：核查 `runs/01-explore-cold/result.json`（确认 `status == "complete"`、两目标均 `predicted`、汇总 `usage.{native_attempts, card_ns, postprocessing_ns, published_bytes}`），遍历 `targets/{0,1}/attempts/*`（`template-gap.json` → `cost-gaps.json` → `result.json`），核实**零死循环、0 条 `unplanned` 缺口、0 条 `published_evidence_did_not_resolve_query`**。
2. **Wave 0–4 分档会话明细**：遍历 `runs/01-explore-cold/acquisition/sessions/*/demand.json` 与 `session/result.json`：
   - **Wave 0**：核实 `LocalWorkerBinding` 与 `LocalSchedulerBatch`（含 `calibration_cuts`）全部 `qualified`；
   - **Waves 1–3（`LocalPrimitive`）**：核实 `plan_tiered_gaps` 将 Tier 1（单卡 `[0]`）、Tier 2 HCCL（双卡 `[0, 1]`）、Tier 3（`paged_attention`/`embedding`，单卡 `[0]`）合并为极少数 `--primitive-probe` 会话，检查全部活跃原语反演是否 100% 无 `unbound_primitive_geometry` 且 512 MiB 冷驱逐微探针一次消缺；
   - **Wave 4（残差/Host）**：核实 `reuse_measurements()`、`LocalHostWork` / `PairedHostService` / `LocalDeviceWork` 的命中与收敛。**特别护栏**：若 `--extrapolation strict` 下发现某个 `config_residual`（例如挂载在含 `kv_accesses` 作用域上的未归类设备核）因 `batch.context_tokens` 逐 decode 步变化引发大量 `LocalDeviceWork` 单独采集，立即中止并按 §五 Class 1/2 归因（查明是物理原语泄漏至残差还是残差轴机制问题，严禁盲目加大预算或跳过）。
3. **原子发布与库摘要**：
   ```bash
   data/phase10/run_prologue.sh library inspect \
     --libraries /home/prologue/data/phase10/store \
     > data/phase10/analysis/library-inspect.json
   ```
   - 核实 `data/phase10/store/.library.lock` 存在、`releases/.staging-*` 残留为 **0**、`current.json` 有效，并锁定最终发布路径：
     ```bash
     RELEASE_REL=$(python3 -c 'import json; print(json.load(open("data/phase10/store/current.json"))["release"])')
     RELEASE_DIR="/home/prologue/data/phase10/store/${RELEASE_REL}"
     ```
   - 核查 `$RELEASE_DIR/performance/costs.json` 中 `schema_version == 2`、三档模型形态、支持域范围与 `primitive_training[*].provenance.native_recording` 溯源完整性。

---

### Step 3：三口径缓存命中与零漂移复验（零新增 NPU 消耗）

1. **3A — 同目录幂等 `basis` 快路径复跑**：
   - 记录复跑前 `store/current.json`、`releases/` 列表与 `runs/01-explore-cold/result.json` 中的 `usage`。
   - 原命令原 `--output` 重跑 Step 2 命令；验收：退出码 `0`、`status == "complete"`、`targets/{0,1}/attempt.json` 编号不变、`native_attempts` / `card_ns` / `releases/` **增量均为 0**。
2. **3B — 新目录库模式 `--deployment` 零补采复跑（验证实跑引擎 0 缺口）**：
   ```bash
   data/phase10/run_prologue.sh predict explore \
     --input /home/prologue/data/phase10/inputs/explore-cold.json \
     --libraries /home/prologue/data/phase10/store \
     --output /home/prologue/data/phase10/runs/02a-explore-store-hit \
     --binary /home/prologue/data/phase10/build/prologue \
     --timeout 300 \
     --topology-context /home/prologue/data/phase10/inputs/topology-context.json \
     --extrapolation strict \
     --gap-fallback-ns 100000 \
     --deployment /home/prologue/data/phase10/inputs/deployment.json \
     --card-budget-seconds 600 \
     --postprocessing-budget-seconds 300 \
     --attempt-limit 5 \
     --storage-bytes 1073741824 \
     --prediction-workers 1 \
     --control-image prologue-control:ubuntu22.04 \
     --modeling-image prologue-modeling:ubuntu24.04 \
     --source-image prologue-sglang:ubuntu22.04
   ```
   - 验收：`status == "complete"`、`usage.native_attempts == 0`、`usage.card_ns == 0`、`store/current.json` 指向的 `release` ID 不变、预测指标相对 `01-explore-cold` **0 ns 漂移**。
3. **3C — 新目录锁死 `$RELEASE_DIR` 无卡 `--details` 纯 CPU 复跑**（**注意不传 `--gap-fallback-ns` 与 `--deployment`**）：
   ```bash
   data/phase10/run_prologue.sh predict explore \
     --input /home/prologue/data/phase10/inputs/explore-cold.json \
     --libraries "$RELEASE_DIR" \
     --output /home/prologue/data/phase10/runs/02b-explore-readonly \
     --binary /home/prologue/data/phase10/build/prologue \
     --timeout 300 \
     --topology-context /home/prologue/data/phase10/inputs/topology-context.json \
     --extrapolation strict \
     --details \
     --control-image prologue-control:ubuntu22.04 \
     --modeling-image prologue-modeling:ubuntu24.04
   ```
   - 验收：退出码 `0`、零真机容器启动、`status == "complete"`、`targets/{0,1}/attempts/0/execution.jsonl` 落盘且预测值与冷启动 0 ns 一致。

---

### Step 4：离线预测与密码学封印（严格先于全部真机参考采集）

基于 `$RELEASE_DIR` 为全部 3 个靶标执行带 `--execution-trace` 的无卡自主预测并落盘 `seal.json`（`p10-short-c1`/`p10-med-c4` 用 `--extrapolation strict`，留出插值靶标 `p10-diag-c2` 用 `--extrapolation controlled` 以诚实披露 `ExtrapolationLedger`）：

```bash
for spec in "p10-short-c1:strict" "p10-med-c4:strict" "p10-diag-c2:controlled"; do
  name="${spec%%:*}"
  policy="${spec##*:}"

  data/phase10/run_prologue.sh predict run \
    --input "/home/prologue/data/phase10/inputs/target-${name}.json" \
    --libraries "$RELEASE_DIR" \
    --output "/home/prologue/data/phase10/sealed/${name}/prediction" \
    --binary /home/prologue/data/phase10/build/prologue \
    --timeout 300 \
    --topology-context /home/prologue/data/phase10/inputs/topology-context.json \
    --extrapolation "$policy" \
    --execution-trace \
    --control-image prologue-control:ubuntu22.04 \
    --modeling-image prologue-modeling:ubuntu24.04

  docker run --rm --runtime runc --network none \
    -v /home/prologue:/home/prologue \
    -w /home/prologue \
    -e PYTHONPATH=/home/prologue/src/python -e PYTHONDONTWRITEBYTECODE=1 \
    prologue-modeling:ubuntu24.04 python3 -c "
from pathlib import Path
from prologue.common.io import read_json, write_json
from prologue.host.libraries.release import LibraryRelease
from prologue.verification.autonomous import PredictionSeal

seal = PredictionSeal.create(
    Path('/home/prologue/data/phase10/inputs/target-${name}.json'),
    read_json(Path('/home/prologue/data/phase10/inputs/deployment.json')),
    LibraryRelease(Path('${RELEASE_DIR}')),
    Path('/home/prologue/data/phase10/sealed/${name}/prediction/result.json'),
)
write_json(Path('/home/prologue/data/phase10/sealed/${name}/seal.json'), seal, indent=2)
"
done
```
> 若 `p10-diag-c2` 在 `controlled` 下意外触发 `cost_gap`（如某残差轴未观测），如实保留其 `cost-gap.json` 并按 §五归类（严禁补采该留出目标）。

---

### Step 5：独立 910B3 真机参考采集与粗图投影（物理卡 `[0, 1]`）

1. **5A — `p10-med-c4` 独立详采 + 保留证据粗图投影**（**必传 `--keep-intermediates`**，见 `production.py:213,231`，`verify structure` 与 Step 7 依赖 `work/{0,1}-{facts,graph}.json` 及 `work/{0,1}-sdk/trace.json`）：
   ```bash
   data/phase10/run_prologue.sh capture run \
     --input /home/prologue/data/phase10/inputs/capture-p10-med-c4.json \
     --deployment /home/prologue/data/phase10/inputs/deployment.json \
     --output /home/prologue/data/phase10/references/p10-med-c4-detailed \
     --timeout 600 --budget-seconds 1200 --attempt-limit 2 \
     --source-image prologue-sglang:ubuntu22.04

   data/phase10/run_prologue.sh capture project \
     --capture /home/prologue/data/phase10/references/p10-med-c4-detailed \
     --output /home/prologue/data/phase10/references/p10-med-c4-graphs \
     --binary /home/prologue/data/phase10/build/prologue \
     --modeling-image prologue-modeling:ubuntu24.04 \
     --source-image prologue-sglang:ubuntu22.04 \
     --product graphs --keep-intermediates --budget-seconds 900
   ```
2. **5B — `p10-med-c4` 配对轻量 `--host-timing` 参考**（专用于 Step 7 剥离 CANN Profiler Host 畸变，**绝不写入 `store/`**）：
   ```bash
   data/phase10/run_prologue.sh capture run \
     --input /home/prologue/data/phase10/inputs/capture-p10-med-c4.json \
     --deployment /home/prologue/data/phase10/inputs/deployment.json \
     --output /home/prologue/data/phase10/references/p10-med-c4-host \
     --timeout 600 --budget-seconds 900 --attempt-limit 2 \
     --source-image prologue-sglang:ubuntu22.04 \
     --host-timing
   ```
3. **5C — 3 靶标 × 3 重复独立无插桩 `--latency-only` 参考**（建立真实自然波动 `median [min, max]` 与 `CV%`）：
   ```bash
   for name in p10-med-c4 p10-short-c1 p10-diag-c2; do
     for rep in 1 2 3; do
       data/phase10/run_prologue.sh capture run \
         --input "/home/prologue/data/phase10/inputs/capture-${name}.json" \
         --deployment /home/prologue/data/phase10/inputs/deployment.json \
         --output "/home/prologue/data/phase10/references/${name}-latency/rep-${rep}" \
         --timeout 600 --budget-seconds 900 --attempt-limit 2 \
         --source-image prologue-sglang:ubuntu22.04 \
         --latency-only
     done
   done
   ```

---

### Step 6：执行结构验证与封印自主预测解封评分（纯 CPU）

1. **6A — `verify structure`（`p10-med-c4`，注意此子命令不接受 `--topology-context`）**：
   ```bash
   data/phase10/run_prologue.sh verify structure \
     --capture /home/prologue/data/phase10/references/p10-med-c4-detailed \
     --reference /home/prologue/data/phase10/references/p10-med-c4-graphs \
     --libraries "$RELEASE_DIR" \
     --input /home/prologue/data/phase10/inputs/target-p10-med-c4.json \
     --output /home/prologue/data/phase10/verify/structure-p10-med-c4 \
     --binary /home/prologue/data/phase10/build/prologue \
     --modeling-image prologue-modeling:ubuntu24.04 \
     --control-image prologue-control:ubuntu22.04 \
     --timeout 600
   ```
   - 验收：`result.json` 中 `status == "structure_matched"`、`training.status == "separate"`、`comparison_status == "actions_matched"`；`comparison/actions.json` 中 `counts == {}`。
2. **6B — `verify autonomous --sealed-prediction`（3 靶标 × 3 重复 = 9 场解封评分）**：
   ```bash
   for name in p10-med-c4 p10-short-c1 p10-diag-c2; do
     for rep in 1 2 3; do
       data/phase10/run_prologue.sh verify autonomous \
         --capture "/home/prologue/data/phase10/references/${name}-latency/rep-${rep}" \
         --libraries "$RELEASE_DIR" \
         --input "/home/prologue/data/phase10/inputs/target-${name}.json" \
         --output "/home/prologue/data/phase10/verify/autonomous/${name}/rep-${rep}" \
         --sealed-prediction "/home/prologue/data/phase10/sealed/${name}/seal.json"
     done
   done
   ```
   - 验收：每场已产出预测的 `result.json` 均满足 `status == "compared"`、`training.status == "separate"`、`reference_status == "qualified"`、`native.specialization_loads == []`；按靶标汇总 3× 参考 `median [min, max]`、`CV%`、预测 TTFT / TPOT MAPE、P95 TTFT 偏差、Tokens/s 偏差与 `extrapolation` 账本。

---

### Step 7：18 原语、Host 因果粗化与 FA3 双计定量物理对账（纯 CPU）

1. **提取无 CANN Profiler 畸变的逐区间 Host 实测样本**（Rank 0 & Rank 1，写入 `data/phase10/analysis/`）：
   ```bash
   for rank in 0 1; do
     docker run --rm --runtime runc --network none \
       -v /home/prologue:/home/prologue \
       prologue-modeling:ubuntu24.04 \
       /home/prologue/data/phase10/build/prologue work-identities \
         "/home/prologue/data/phase10/references/p10-med-c4-graphs/work/${rank}-graph.json" \
         "/home/prologue/data/phase10/analysis/p10-med-c4-work-r${rank}.json" \
         --topology-context /home/prologue/data/phase10/inputs/topology-context.json

     data/phase10/run_prologue.sh cost extract-host \
       --detailed /home/prologue/data/phase10/references/p10-med-c4-detailed \
       --host /home/prologue/data/phase10/references/p10-med-c4-host \
       --facts "/home/prologue/data/phase10/references/p10-med-c4-graphs/work/${rank}-facts.json" \
       --trace "/home/prologue/data/phase10/references/p10-med-c4-graphs/work/${rank}-sdk/trace.json" \
       --graph "/home/prologue/data/phase10/references/p10-med-c4-graphs/work/${rank}-graph.json" \
       --work-identities "/home/prologue/data/phase10/analysis/p10-med-c4-work-r${rank}.json" \
       --output "/home/prologue/data/phase10/analysis/p10-med-c4-host-samples-r${rank}.json"
   done
   ```
2. **编写并运行离线只读分析脚本** `data/phase10/analysis/reconcile_phase10.py`（于 `prologue-modeling:ubuntu24.04` 运行，**严禁放入 `src/` 或 `tests/`**），联合读取 `$RELEASE_DIR/performance/{costs.json,primitive-samples/*.json}`、`references/p10-med-c4-graphs/work/{0,1}-{facts,graph}.json`、`references/p10-med-c4-host/`、`analysis/p10-med-c4-host-samples-r{0,1}.json`、`sealed/{p10-med-c4,p10-short-c1}/prediction/{result.json,execution.jsonl}` 及 `verify/autonomous/` 全部评分结果，输出 `data/phase10/analysis/reconciliation.json` 并生成四张定量对账表写入 `phase10/report.md`：
   - **表 A（18 原语覆盖、反演、微探针与残差泄漏总账）**：逐一列出 `src/shared/performance_catalog.json` 全部 18 原语（活跃原语统计反演点、波次、样本数、拟合形态 `constant`/`affine`/`piecewise_affine`、支持域与中位拟合误差/相对 MAD；MoE/EP/P2P 诚实标 `N/A`），明确核查是否存在本应归 16 类物理原语却泄漏至 `config_residual` 的设备核。
   - **表 B（Prefill 步与典型 Decode 步分量对账）**：对 `p10-med-c4` 与 `p10-short-c1` 按 Tier 1 计算/访存、Tier 2 HCCL/搬运、Tier 3 `paged_attention`/`embedding`、粗化后 `host_interval`（分列 FA3 作用域内 vs 非 FA3 调度/发射/后处理）与 `config_residual` 拆解单步预测耗时，同时从 `execution.jsonl` 完成事件恢复**关键路径串行耗时**与**Host–Device 并行重叠掩盖量**，与详采实测及 3× `--latency-only` 真实 TTFT / TPOT 对照。
   - **表 C（FA3 `fa3_api_envelope` 双计专题定量裁决表，Prefill + Decode，36 层汇总 + 单层中位，Rank 0/1）**：
     1. $T_{\text{FAInfer,dev}}$：详采 `facts.json` / `sdk/trace.json` 中纯 `_ZN9SplitFuse7FAInfer` 设备核时长；
     2. $T_{\text{attn}}^{\text{real,host}}$：无 CANN Profiler 畸变的 `p10-med-c4-host` 录制中每个 `paged_attention` 作用域实测墙钟耗时（`raw_interval`）；
     3. $T_{\text{FA3,host+copy}}^{\text{meas}}$ 与 $T_{\text{FA3,host+copy}}^{\text{pred}}$：同 `paged_attention` 作用域内前置 Host 准备段、同步后 CPU 派发及同步 `aclrtMemcpy` 的实测（`host-samples`）与预测时长；
     4. $T_{\text{FA3,env}}^{\text{pred}}$：性能库在 `stream` 车道对 `_ZN9SplitFuse7FAInfer` 给出的 `fa3_api_envelope` 预测时长；
     5. $T_{\text{attn}}^{\text{pred}}$：`execution.jsonl` 中同一 `paged_attention` 作用域实际仿真墙钟（`call.enter -> call.return`）及关键路径 `submission`/`wait` 拓扑检查；
     6. **双指标净量计算**（36 层总和）：
        $$\Delta_{\text{FA3-double}} = \min\!\left(\sum_{l=0}^{35}\big(T_{\text{FA3,env}}^{\text{pred}}(l) - T_{\text{FAInfer,dev}}(l)\big),\; \sum_{l=0}^{35} T_{\text{FA3,host+copy}}^{\text{pred}}(l)\right), \qquad \Delta_{\text{FA3,wall}} = \sum_{l=0}^{35}\big(T_{\text{attn}}^{\text{pred}}(l) - T_{\text{attn}}^{\text{real,host}}(l)\big)$$
        对照 $\Delta_{\text{FA3-double}}$ 与 $\Delta_{\text{FA3,wall}}$ 占真实 TTFT / TPOT 的百分比、占 3× `--latency-only` 自然标准差倍数，以及对端到端总偏差（`predicted - native_median`）的解释占比。
   - **表 D（Host 因果粗化压缩与非设备残差审计）**：从 `work/{0,1}-graph.json` 的 `evidence.{work_bursts,folded_events}` 统计 Host 粗化前后区间数/事件数压缩比；列出 Top-10 `host_interval` 与 `config_residual` 耗时项（按 `site`/`role`/`implementation`），对照 Phase 1 ~64–70 ms Decode 非设备残差基线核查是否漏轴。

---

## 五、动态问题三分类处置与强制暂停协议（Class 1 / 2 / 3）

Phase 10 暴露的任何异常、缺口或显著偏差须先明确归类、再按对应通道闭环：

| 分类 | 判定范围与显式触发判据 | 强制处置流程 |
| :--- | :--- | :--- |
| **Class 1：代码实现 Bug** | 仅涉及实现缺漏或接线失配，不改变物理假设与顶层抽象契约。例如：① `LocalPrimitive._invert()` 漏字段或整除误报；② 分区键透传或物理算子误漏入 `config_residual`；③ 容器挂载/CLI/schema/`PredictionSeal` 失配；④ 缓存 `basis` 误失效；⑤ `LocalLibraryIncrement` 池化重拟合或 `verify structure/autonomous` 缺陷。 | 1. 反向追溯定位**单一所有权根因**，遵循四层宪法做最小完整修复（修生产者、不加兄弟猜忌防御）；<br>2. 在仓库根 `tests/`（`tests/engine/`、`tests/probes/` 或 `tests/python/`）补齐高信噪比回归单测；<br>3. 按改动范围精准重建产物：<br>   - 仅改 `host/` 或 `verification/` → 挂载即生效，免重建 NPU 镜像；<br>   - 改 `src/engine/` → 重编 `data/phase10/build/prologue` 并跑 `ctest`；<br>   - 改 `sglang/{abi,shared,observation,control}`、`platforms/ascend/{runtime,analysis,spec,trace_store,clock,placement}`、`runtimes/pytorch/`、`workers/`、`common/`、`src/shared/` 或 `src/probes/` → **必须执行 `./docker/build_inference.sh`** 重建推理与控制镜像并更新镜像 ID 台账；<br>4. 跑通 Step 1 全部离线门禁（含改动 C++ 的 `clang-format --dry-run --Werror`）；<br>5. **清空 `data/phase10/store` 及下游 `runs/sealed/verify/` 目录，从空库原地完整重跑 Step 2–7 确认根治**。 |
| **Class 2：抽象逻辑 / 物理机制问题** | 涉及物理计时口径、粗图投影抽象或模型结构假设本身。**显式暂停触发器**：<br>① **FA3 双计坐实**：Prefill 或 Decode 实测证实 `execution.jsonl` 关键路径上 `fa3_api_envelope` 与同作用域前置 Host/copy 叠加计费，且 $\Delta_{\text{FA3,wall}} > 0$（与 $\Delta_{\text{FA3-double}}$ 印证）**同时满足**：相对 3× `--latency-only` 中位 TTFT 或 TPOT **≥ 5%** 且 **> 2× 自然波动标准差**（或解释 **≥ 50%** 的系统性高估偏差）；<br>② **Host 粗化/残差漏轴**：非 FA3 残差或 Host 预测系统性偏离实测 **> 15%** 且超出 **3×** 自然波动带，经拆解指向 Host 粗化漏物理驱动轴或因果同步语义偏差；<br>③ **模板抽象机制缺陷**：`verify structure` 报真实结构/布局差异（非接线 Bug），或基础 TP2 空库补采落入不可收敛的模板/成本环。 | **立刻暂停自动推进（`Status: PAUSED_FOR_CLASS2_DECISION`）——严禁 Impl 单方面修改物理/抽象机制代码！**<br>1. 保持已落盘证据完好，在 `phase10/report.md` 写清完整量化证据、逐步对账表与根因分析；<br>2. 提出 **2 套具体、克制、零造假的架构备选方案 + 优劣/改动面/后续影响对比**，经留言板 `@coordinator` 转用户审批；<br>   - *FA3 双计预设 2 套候选方案*（承接 `phase7b/reviews/review-r3.md` §5）：<br>     - **方案 2A（纯设备核拆分口径：`device_event`）**：为 `SplitFuse::FAInfer` 建立纯设备核 `device_event` 计时口径，保持 `paged_attention` 前置 Host 准备段、同步 `aclrtMemcpy` 与同步栅栏在线程通道各自独立计费，并将 `_ZN9SplitFuse7FAInfer` 收敛至 `abi/symbols.py`；物理最纯粹，代价是需补纯设备微探针或轻量核时长提取；<br>     - **方案 2B（包络吸收作用域去重口径：`fa3_api_envelope` 去重）**：维持现有 v2 `fa3_api_envelope` 探针与共享库契约不变，在投影/分析层对同 `paged_attention[fa3]` 作用域内已被包络完整覆盖的前置 Host 准备段与同步 `aclrtMemcpy` 显式去重（避免在 `thread`/`stream` 两侧重复计费），同步将 `_ZN9SplitFuse7FAInfer` 收敛至 `abi/symbols.py`；改动面最小且零探针协议改动，代价是包络仍包含部分同步宿主耗时。<br>3. **仅获用户明确拍板后**再按获批方案实施干净小改造、补测试、按需重建镜像，并清空 `store/` 完整重跑闭环复验。 |
| **Class 3：真实物理 / 能力边界** | 硬件客观自然波动（CV ~1%–3%）、`ExtrapolationLedger` 诚实披露的合理外推、或已声明系统边界（如 `ep_alltoall` 单 rank 无法反演完整矩阵、小权重冷/热抖动、明确搁置的跨未见分支模板泛化）。 | **严禁硬打补丁或调经验倍率**；核实错误状态与外推账本披露诚实准确后，原样归档至 `phase10/report.md` 系统边界清单。 |

---

## 六、最终交付物 `phase10/report.md` 结构契约

Step 3 须在 `docs/windows/2026-12-02_physics_modeling_and_modernization/phase10/report.md` 产出客观、可复核的中文一手实证报告，包含以下 **7 个必选章节**（所有数字附对应 `data/phase10/...` 实测文件路径）：

1. **总体结论与门禁状态**：明确标明 `CLOSED` 或 `PAUSED_FOR_CLASS2_DECISION`，给出 Gate 0–6 逐项通过状态与核心结论摘要。
2. **实证基线与资产指纹**：Git SHA（含若发生 Class 1 修复后的改动范围）、Release `prologue` SHA-256、三镜像完整 ID 与 SGLang revision、卡 0/1 NUMA 绑定、冻结输入 SHA-256 及零盲测留出集触碰声明。
3. **主线 A：空库冷启动全链路与三口径缓存命中实录**：
   - Wave 0–4 逐波次收敛台账（轮次、缺口类型与唯一数、调用规则、卡组、样本/资产产物、卡时/后处理耗时、发布 Release ID）；
   - `library inspect` 最终摘要与 `.staging-*` 零残留核验；
   - Step 3A / 3B / 3C 三口径零新增采集、零漂移、指针不变核验表。
4. **主线 A：`verify structure` 与离线封印 `verify autonomous` 对照总表**：
   - `verify structure` 结论（`structure_matched`、`training.status`、`actions_compared`、`counts`）；
   - `p10-med-c4`、`p10-short-c1`、`p10-diag-c2` 各 3× `--latency-only` 参考 `median [min, max]` + `CV%` vs 封印预测值（TTFT、P95 TTFT、TPOT、Tokens/s、相对误差 %、`ExtrapolationLedger` 外推查询数与最大倍率）。
5. **主线 B：18 原语覆盖、逐步物理对账与 FA3 双计裁决**：完整交付 Step 7 的 **表 A、表 B、表 C、表 D**，引用 `data/phase10/analysis/reconciliation.json` 并给出 FA3 双计坐实或证伪的明确量化结论。
6. **Class 1 / Class 2 / Class 3 问题分类台账**：逐条记录现象、实测证据、归类依据与处置状态（Class 1 附根因/改动文件/回归单测/镜像 ID/空库重跑证明；Class 2 附暂停汇报与 2 套备选方案对比；Class 3 附诚实边界说明）。
7. **出口门禁复核与面向 Phase 11 的动态交接建议**：基于 Phase 10 一手实测，提出 Phase 11 复杂调度、长流压力、Host 粗化与 `--performance-timing` 轻量探针的优先观察点。

---

## 七、可复现验收门禁（Verification Gates）

| 门禁 | 核查命令 / 产物 | 通过标准 |
| :--- | :--- | :--- |
| **Gate 0：离线构建与代码质量基线** | Release `cmake --build` + `ctest`；`ruff check --target-version py311 --no-cache src example tests`；`ruff format --check --no-cache tests/python`；若有 C++ 改动则改动文件 `clang-format --dry-run --Werror`；建模容器（含 `PROLOGUE_BINARY`）与默认 `LD_PRELOAD` SGLang 容器双跑 `unittest discover -s /repo/tests/python -v` | 0 编译告警、0 失败、0 lint 告警；无 `src/` 散落测试或多余内部防御 |
| **Gate 1：空库冷启动零死循环闭环** | `runs/01-explore-cold/result.json`、`acquisition/sessions/*`、`store/{.library.lock,current.json,releases/}` | `status == "complete"`；两目标均 `predicted`；0 条 `unplanned` / `published_evidence_did_not_resolve_query`；`releases/.staging-*` 为空；`current.json` 有效 |
| **Gate 2：三口径缓存命中与无卡确定性** | Step 3A（`01-explore-cold` 复跑）、Step 3B（`02a-explore-store-hit`）、Step 3C（`02b-explore-readonly`） | 3A 增量 0 尝试/0 卡秒；3B `native_attempts == 0`、`card_ns == 0`、`current.json` 不变；3C 纯 CPU 无卡 `status == "complete"`；三者预测值相对冷启动 **0 ns 漂移** |
| **Gate 3：执行结构因果对齐** | `verify/structure-p10-med-c4/{result.json,comparison/actions.json}` | `status == "structure_matched"`、`training.status == "separate"`、`comparison_status == "actions_matched"`、`counts == {}` |
| **Gate 4：先封存后解封自主预测评分** | `verify/autonomous/{p10-med-c4,p10-short-c1,p10-diag-c2}/rep-{1,2,3}/result.json` | 全部已产出预测目标均满足 `status == "compared"`、`training.status == "separate"`、`reference_status == "qualified"`、`native.specialization_loads == []`、SHA-256 封印校验通过 |
| **Gate 5：18 原语、FA3 与三分类闭环** | `data/phase10/analysis/reconciliation.json` 与 `phase10/report.md` 表 A–D + 问题台账 | 18 原语反演/拟合、逐步对账、Host 压缩比与 FA3 双计完整量化；Class 1 根治并空库重验；Class 2 严格按阈值暂停呈报 2 套方案（绝无擅改或造假）；Class 3 诚实归档 |
| **Gate 6：仓库洁净与红线守恒** | `git status --short` 与 `git diff --check` | 仅包含 `phase10/report.md` 及经确认的 Class 1/2 源码与根 `tests/` 改动；`data/`、`build/`、临时脚本、`.personal/`、`docs/note.md` 零污染；未触碰 Phase 12–13 留出集；Impl 未执行 `git commit`/`push` |
