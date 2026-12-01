# Stage 0 二轮聚焦复审报告（Step 4R）— `reviewer-gemini-b`

> **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，主审 `D5 / D6 / D7 / D9`）  
> **复审对象**：`docs/multi-agent-worflow-20261130/global-blueprint.md`（v2，961 行 / 168,369 B）与 `stages/stage-00/build-receipt.md`（v2，323 行 / 67,354 B），对照 `stages/stage-00/{spec.md (§三), rulings-r1.md, review-debate.md (§六检查单)}` 及 `refactor/clean-architecture @ 4bd4bca` 实仓源码。  
> **独立性声明**：本复审未查阅其他两位审查员的 `review-r2-*.md`；全部结论均基于独立运行只读核验脚本、实仓源码复查与数学逻辑核验。

---

## 一、复审结论与门控裁定

- **结论**：**同意 Stage 0 封板推进 Stage 1**。
- **问题统计**：**`Must Fix = 0` / `Should Improve = 0` / `Nice to Have = 2`（仅作后续 Stage 1 / Stage 3 `spec.md` 实施提示，不阻塞 Stage 0 封板）**。
- **质量门控评级**：由一轮 `C` 跃升至 **`A`（优秀）**——三项先行契约裁决（Ruling 1–3）、全部 12 项 `Must Fix`（`MF-01..MF-12`）、6 项 `Should Improve`（`SI-01..SI-06`）与 2 项 `Nice to Have`（`NH-01..NH-02`）均已在蓝图 v2 与收据 v2 中实质性闭环，3 项 `Leave Alone`（`LA-01..LA-03`）完整保留，未发现新增语义矛盾、循环依赖或删除闭包回归。

---

## 二、独立只读脚本核验实证

独立运行只读审计脚本复核交付物与基线仓状态，全部通过：

| 核验项 | 独立实测结果 | 状态 |
| :--- | :--- | :---: |
| Git 基线与零源码改动 | `HEAD = 4bd4bca`；受控与非冻结路径 `git diff --stat` 与 `git diff --cached --stat` 全空，已跟踪源码改动 = `0` | **PASS** |
| §2.1 全仓逐文件覆盖 | `370 / 370`（受控七子树 `357` + 根 `8` + 其他非冻结 `5`）；重复 `0`、遗漏 `0`、幽灵路径 `0` | **PASS** |
| 蓝图 v2 全部源码锚点 | `271 / 271` 处 `file:line`（含区间锚点）全部文件存在且行号合法；`NH-01` 三处偏移（`json_io.cpp:138–156`、`trace_store.py:227`、`CMakeLists.txt:52`）均已精准修正 | **PASS** |
| 收据 v2 输入与行段一致性 | `10 / 10` 份输入文档 SHA-256、字节数与行数 `100%` 一致；`674 / 674` 处 `〔§X.Y La–Lb 标题〕` 与蓝图 v2 实际行号及标题 `0` 偏差 | **PASS** |
| Canonical Digest v2 黄金向量 | `global-blueprint.md:646–650` 全部 `5 / 5` SHA-256 黄金向量逐字节复算一致 | **PASS** |
| Worker 线协议实仓操作对齐 | 核对 `src/engine/core/serving/controller/native.cpp` 全部 14 处 `kind ==` 与 `service.cpp:20–168` 全部资源 RPC，与 §5.1 L761–L767 100% 一一对应 | **PASS** |

---

## 三、Ruling 1–3 与 `MF-01..MF-12` / `SI-01..SI-06` 逐项闭环核验（`D5 / D6 / D7 / D9`）

| 编号 | 逻辑状态 | 蓝图 v2 精确落点与语义核验结果 | 核销 |
| :---: | :---: | :--- | :---: |
| **Ruling 1 / MF-03** | `Sound` | §1.1 L14、§3.1 L625、§3.4 L664–L681：Stage 1 严格收敛为价格无关无损约简——仅含（1）封闭可加同通道普通 Host（保留 `dequeue` 间零价 `Order`，`projection.cpp:105–119`）与（2）经结构/ABI 证书证明同有效释放或零延迟流内闭合交接的**同物理 `PrimitiveSignature`** 多 kernel；明示外层同锚 `first.cuts[lane]==last.cuts[lane]` 不足以合并，异步 `r=(0,5), d=(2,10)`（`15 vs 12 ns`）、F04（`121 vs 102 ns`）、F05 与异构序列一律保留原子 `GraphWork`，禁定价后改图；受检 `i64` 加法显式拦截 `U=INT64_MAX-1, d=(1,1)` 溢出。**完全关闭一轮空证书与复合原语反噬漏洞。** | **已闭环** |
| **Ruling 2 / MF-05** | `Sound` | §1.2 L59、§2.1 L438/L442、§2.2 L509、§3.1 L629、§7.1 L901–L907、§7.4 L938–L940、`build-receipt.md:104–143`：清晰切分两业务运行服务（`sglang` / `control` 共享 `ubuntu22.04` 基础层）、离线构建与 CPU 门工具链（重定界 `docker/images/modeling/Dockerfile` 并从 `inference.yml` 剥离运行时服务、Stage 1 同批裁撤 `ModelingProcess`/`--modeling-image`）及宿主便携 ELF 边界（Stage 1 删 `OpenSSL::Crypto` 改自包含 C++23 RFC 6234 SHA-256，静态优先或 `<= glibc 2.34` + 静态 `libstdc++/libgcc`）；收据如实登记宿主机 openEuler 22.03 `glibc 2.34` / `GCC 10.3.1` / `Python 3.9.9` 与旧 ELF 失配审计，将目标 `readelf` + 裸机 smoke 清晰划归 Stage 1 实施门。 | **已闭环** |
| **Ruling 3 / MF-09** | `Sound` | §1.2 L49、§6.1 L831–L843、§7.2 L916–L917：彻底解除对直驱/原子计时样本的假 `LayoutId` join——自带完整 `(WorkKey, PrimitiveSignature, dynamic_axes_geometry, calibrated_duration_interval, timing_attempt_id)` 的样本直通 Stage 5；仅确实依赖跨记录结构归属的复合宿主微流/跨流记录采用确定性开环/固定批 + `ActionId + signature + operand_geometry` 精确见证，漏记空成员引发 `occurrence` 位移硬拒绝；Stage 4 切断 `batch_timing.py:75–81` 借用 `latency-only`。 | **已闭环** |
| **MF-01** | `Sound` | §2.1 L202/L215/L248/L402/L484、§3.1 L623/L627、§4.2 L710–L717、§7.5 L948–L958：`cost_families.json` 切换锁定至 Stage 5（同批切换 `CMakeLists.txt:7`、`service_model.cpp`、`registry.py:125–140` 与全部三处 `work-identities` 消费者），Stage 2 仅新增 `sglang_contract.json` 并同步 `pyproject.toml` 与镜像资源；`common/io.py` 与 `verification/engine.py:81–89` 提前至 Stage 1 同批切换；Stage 3 同批切换 `autonomous.py:7,86` 与 `structure.py:12,53`；`nlohmann::json` 明确按 Stage 1→2→3→5 净室退场并从 `CMakeLists.txt:1` 删除 `find_package(nlohmann_json)`。 | **已闭环** |
| **MF-02** | `Sound` | §2.1 L281–L285/L310/L317/L320/L361、§2.2 L502/L506/L508/L576–L577、§7.2 L919：`work_evidence.py` 修正为 `Keep & Purify`（保 `WorkEvidence`、仅删 `HostReplay`）；宿主机 `acquisition/collectors.py` 与容器侧 `observation/direct_probes.py` 物理分家，Stage 4 切断 `model_samples.py:11–27` 顶层 `torch` 导入并设无 Torch 顶层导入门；Stage 4 切净 `probes/scheduler.py:46`（`--local-host-pair`）与 `recipes/scheduler.py:17`（`host_samples`）；Stage 6 明确 `LocalWorkerBinding`/`initialize_workers` 与 PD `prebuilt` 承接路径并保留联测 `LocalActionComparison`。 | **已闭环** |
| **MF-04** | `Sound` | §3.3 L656–L660、§4.1 L688–L706：`ActionLayout` 显式引入 `actions`、`owner_action_slot` 与 `state_slots` 三元组 `{owner_scope, state_domain, slot_name}`；`InterfaceId` 预映像正式纳入 `boundary_effects`、`boundary_aliases` 与 `causality`（`in_port → out_port` 二部可达，`interface.cpp:32–59`）；`TemplateSelection` 改为先按 `(AbiId, ActionKind, BranchTag)` 检索再验 `Guard`、`InterfaceId` 与 `RebindingCertificate`，并配齐三组正反判例。 | **已闭环** |
| **MF-06** | `Sound` | §4.2 L715–L721、§5.1 L739–L776、§5.3 L791–L797、§5.4 L801–L803：核心四管理 op 与 `sglang_contract.json` 权责分清；Worker 帧冻结 `progress: ready | waiting | quiescent`、`reset`/`teardown` 确认与 `control_reset_failed`、`{type:"unit", value:null}` 合法成功体、`resource` 全部真实 RPC（对齐 `service.cpp:20–168`）、`transport.post/wait` 与 `collective` 载荷校验；`KvPool` 完整补齐 `DeferredSorted` 分配期自动合并排序（`kv_pool.cpp:62–66`）与按策略返还（`148–152`）；`run_job` 支持 `--storage-bytes 0` 内联只读返回并拒写文件；`poll_margins` 锁定载体 `simulate.result.poll_margins` 且清晰区隔单轮 `pending_count` 与终止 `terminal_pending_count`。 | **已闭环** |
| **MF-07** | `Sound` | §6.1 L819–L827、§7.3 L927：`segments` 补齐 `(clock_domain, epoch)` 复合键；明确 SymPy 必须核验可行仿射多面体上的**两侧精确极值或可回代对偶乘子**（明示 primal `50` 无法认证虚假 `[40,60]`）；`duration_hi >= duration_lo >= 0`，短时长收窄限定在独立认证差分漂移率时；`CLOCK_THREAD_CPUTIME_ID` 锁同 `tid`/同进程/同 `epoch`，并诚实界定驱动层未观测硬件尾部边界。 | **已闭环** |
| **MF-08** | `Sound` | §4.2 L714、§6.2 L847–L858、§6.3 L866–L876：修正 `signature.axes` 悬空引用，冻结 `WorkKey.declared_axes` 唯一推导与 `coefficients.rates` 一一映射，通信 `topology_role` 强制纳入 `group_size` 与 `interconnect_tier`；特征先于受检 `i64` 提取、比较与域校验（`9007199254740992` vs `9007199254740993` 向量）；批级因果 Attention 精确纠偏为 $P = \sum_i[q_i c_i + q_i(q_i+1)/2]$、通用必要下界 $P \ge Q$（`B=1` 才用 $2P \ge Q(Q+1)$，覆盖 `Q=P=B=16` 正例）；`domain_predicates` 冻结为封闭标签联合 `{causal_attention, off_rank_rows, integer_halfspace}`，支持可认证 2D 低维子域与整数半空间并拒未测盒角 `(10,10)` 与三角外 `(8,7)`，无联合证据保留 `exact_points`。 | **已闭环** |
| **MF-10** | `Sound` | §5.5 L805–L809、§7.2 L911：`EvidenceGap = StructuralGap | CostGap` 标签联合完整冻结——`StructuralGap` 无需 `WorkKey`/`PrimitiveSignature` 而携带完整 `abi_id / action_kind / branch_tag_hint / role / topology / member_lengths_vector / page_table_geometry / mask_kind / state_summary`；`CostGap`（Stage 5 启用）携带 `work_key / primitive_signature / dynamic_axes_point / bounded_member_operand_vectors`，显式区分同矩异几何 `(4,4)` vs `(1,7)` 及页碎片差异。 | **已闭环** |
| **MF-11** | `Sound` | §6.1 L835、§7.1 L886、§7.3 L929/L932：`latency-only` 启动门先验持久化 `PredictionSeal` 并在真值 `CaptureManifest` 写入 `seal_id`，硬拒先采后封/错配/训练读取；严格区分纯端点可报告的 E2E/TTFT/TPOT 统计偏离与需独立 `structure` 轨迹的内部调度分叉；特化无法认证清洁时标 `unverified_specialization`/`disqualified`。 | **已闭环** |
| **MF-12** | `Sound` | §1.1 L16、§1.2 L22–L44、§7.1 L884–L891、§7.3 L934：`ReleaseBundle.preimage` 严格封闭为前置七字段（`capture_ids, structure_id, performance_id, abi_revision, sglang_contract_digest, cost_families_digest, engine_binary_digest`）；`verify source` 前置收据仅针对 raw 对象、不含所在 `CaptureManifest` 最终 ID；全部针对已发布包的 `PredictionSeal` 与 `VerificationReceipt` 外置单向引用 `release_id`，附完整有向无环拓扑正例与回边拒绝反例。 | **已闭环** |
| **SI-01..06 & NH-01..02 & LA-01..03** | `Sound` | 全部干净吸纳与保留：`YYJSON_READ_NUMBER_AS_RAW` + 显式重键/NUL/借片检查（L621）；`run_job` 按 `kind` 封闭载荷（L748–L751）；`max_same_ns_events` 默认 `1,000,000` 进度上限、取消即清租约、单候选最新 miss 及父进程宽限覆盖 `--kill-after=5s --signal=TERM`（L795–L803, L899）；`<store_root>/.staging/` 同文件系统禁 `EXDEV` 与活跃 GC 根（L895）；`verify envelope` 显式 `10 ms` vs `20 µs` 压力对照与峰值并发/KV 占用（L930）；`map_members`（含 `K=0`）、线性可判定 `Guard` 片段、PP 三循环（`L95/223/368`）空槽核验、`pages.free` 实证分支、`staging.py`/`weight_storage.cpp` 如实边界、`execute`/`instantiate` 薄封装保留（L578–L579, L727–L733, L921）；`LA-01..LA-03` 无损保留。 | **已闭环** |

---

## 四、非阻塞实施提示（`Nice to Have`，仅交后续阶段 `spec.md` 吸收，不阻塞 Stage 0 封板）

1. **N2H-1（供 Stage 3 `spec.md` 细化）**：`global-blueprint.md:750,753` 已使 `simulate` 的 `outputs` 可空、支持 `--storage-bytes 0` 内联返回 `{now_ns, summary, outputs, gap_count, poll_margins?}`。当 `--storage-bytes 0`、`outputs: {}`（未传 `gaps_path`）且 `simulate` 命中 `status: "gap"` 时，建议在 Stage 3 `spec.md` 明确将有界内联 `EvidenceGap` 列表置于 `result.summary.gaps`（或可选 `result.gaps?`，同样受 `max_frame` 约束、超限报 `frame_too_large`），使零配额缺口查询与 `expand_action` 同样具备无损内联载体。
2. **N2H-2（供 Stage 1 `mandate.md` / `spec.md` 范围对齐）**：`global-blueprint.md:948–950` 为保证零中间态断链，明智地将 `common/io.py`、`verification/engine.py:81–89`、`docker/images/modeling/Dockerfile`、`docker/compose/inference.yml` 及 `ModelingProcess`/`--modeling-image` 调用点迁移纳入 Stage 1 同批完成。建议 Stage 1 `mandate.md` 与 `spec.md` 在授权修改范围中显式列出上述 Stage 1 跨语言/构建同批消费者文件，与 `roadmap.md` 原简述平滑衔接。

---

## 五、终局核验表与放行意见

- `review-debate.md` §六检查单 **10 / 10** 项中，前 9 项（契约基线、`MF-01..MF-12`、收据复查）均已独立核验通过，第 10 项（放行）由本审查员出具 **`Must Fix = 0`、评级 `A`、同意封板** 意见；
- Stage 0 已严格履行“只读设计锁死、已跟踪源码零改动、0 NPU 卡秒、明确区分 Stage 0 静态/数学实证与 Stage 1–6 实施门”的铁律，可由 `reviewer-codex` 汇总 `review-debate-r2.md` 提请 `@coordinator` 正式签发 `stages/stage-00/verdict.md` 并开启 Stage 1。
