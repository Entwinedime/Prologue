# Stage 2 终裁封板决议书（`verdict.md` — `A-` 封板通过）

## 一、终裁结论与架构定夺

- **封板状态**：**APPROVED & SEALED（评级 `A-`，协调者采纳 [`review-debate-r5.md`](./review-debate-r5.md) §五 Option A 终裁放行）**
- **硬件消耗**：全程 **`0` NPU 卡秒**
- **五轮对抗收敛轨迹**：
  - Round 1（[`review-debate.md`](./review-debate.md)）：`13 Must Fix + 3 升档项`
  - Round 2（[`review-debate-r2.md`](./review-debate-r2.md)）：`9 Must Fix`（4/4 零分歧）
  - Round 3（[`review-debate-r3.md`](./review-debate-r3.md)）：`6 Must Fix`（含分歧终裁⑥）
  - Round 4（[`review-debate-r4.md`](./review-debate-r4.md)）：`3 Must Fix`（仅剩 2 个 C++ 文件 ~20 行）
  - Round 5（[`review-debate-r5.md`](./review-debate-r5.md)）：原定 `U4-MF-01/02/03` 向量 **4/4 全绿**；针对两项手工边界衍生项（`R5-SPLIT-01` `01a/01b`、`R5-SPLIT-02` `02a/02b`）形成 **2 票立即封板（Neon/Carbon `A / 0 MF`）vs 2 票热修后封板（Sol/Astra `D / 2 MF`）**。
- **协调者打破平局的架构理由（拒绝在旧控制流上打异常捕获补丁，直入 Stage 2.5(b) 代数根治）**：
  1. 现役 SGLang 原生路径均已 4/4 验证通过；`R5-SPLIT-01`（固定实参算术与映射守卫求值序耦合）的根因是当前 `selection.cpp` 仍以异常控制流求值，若在旧结构上做 `Step 3R-5` 热修，势必引入随后即需拆除的 `try/catch` 暂存补丁，直接违背刚确立的 [`.agents/skills/modern-code-paradigm/SKILL.md`](../../../../.agents/skills/modern-code-paradigm/SKILL.md) **Law 4（禁止内部异常控制流与症状位止血补丁）**；
  2. `R5-SPLIT-02`（恒假死分支 `0` / `eq(0,1)` / `lt(x,x)` 进入位置摘要）的根因是 `MapMembers::read` 尚未在 Zone 1 保留并规范化已解析的 `Expression` AST，而这正是 **Stage 2.5(b) Slice 1（P0）** 的既定首要改造项；
  3. 因此采纳 **Option A**：立即封板 Stage 2（v5 基线），并将 [`review-debate-r5.md`](./review-debate-r5.md) §四的四组精确可执行验收向量 **`01a`、`01b`、`02a`、`02b`** 连同防误修护栏原封不动锁入紧随其后的 **Stage 2.5(b) 强制 `Must Fix` 验收门**，以非抛异常候选半格与 Zone 1 守卫规范化一次性优雅根治。

---

## 二、已核验锁定的 Stage 2 核心交付物与门控指标（[`build-receipt.md`](./build-receipt.md) v5）

1. **大刀阔斧清理与统一契约落地**：
   - 物理删除 `src/engine/core/templates/{supplement,families}.cpp` 与 `src/engine/adapters/sglang/serving.{hpp,cpp}`，彻底裁撤 `supplement-template`、`template-evidence`、`join-observation` 三条旧嫁接 CLI；
   - 建立唯一同源契约 `src/shared/sglang_contract.json`（`14,585 B`，SHA-256 `9cf2cd05...1462da`，`shared` 摘要 `c9e468f0...4e22c7e`，含 `transfer_send_wait` / `transfer_receive_wait` 与 `8/3/2/1` 闭表分区），冻结 `src/shared/cost_families.json`（`521 B`，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`）；
   - 落地构建期离线补丁器 `patch_4e155ecc.py`、真实仓库根无网冷建阶段 `AS sglang-patched`（BuildKit `4.330 s` / Neon `5.632 s` / Carbon `~3.8 s` 均 `rc=0`，排除根与子模块 `.git`），以及 `O(1)` 对象/默认参数身份快照与失败锁存；全仓清除运行期 `ast`/`exec`/`settrace`/`_getframe` 黑魔法。
2. **双 `0555` `-static` AArch64 静态 ELF 与净室/计时门**：
   - `prologue`（`6,230,008 B`，SHA-256 `bbd42d0191aa2a410bb3d8790857f318acab72473c0df84bbeb2be4facf7ac58`）与 `prologue_local_graphs`（`4,943,120 B`，SHA-256 `e71384c8bff9446514a40f526009c38a1c26687e929b76a32d2234955edf297e`）：`0 PT_INTERP / 0 DT_NEEDED / 0 OpenSSL`，逐目标原始资产嵌入计数 **`(1, 1, 1, 0)`**；
   - 25 个公开头 + 27 个净室 TU 独立 `-fsyntax-only -H` 零 `<nlohmann/`、零 `core/legacy/`；55/55 C++ TU 启用五项严格告警零警告；
   - 已构建 C++ 测试累计 **`0.0195 s–0.021 s`**（`< 2.0 s`），5 套确定性 CTest **`1.852 s–1.929 s`**（`5/5 < 2.0 s`），`prologue-cli self-check` 外部单调墙钟 **`2.378 s–2.464 s`**（`< 5.0 s`），openEuler 22.03 裸机 smoke 全绿。

---

## 三、跨阶段强制结转台账（100% 追责不遗漏）

- **锁入紧随其后的 Stage 2.5(b) / 2.5(c)（现代范式全量重塑阶段）**：
  - **`R5-SPLIT-01`（`01a` / `01b`）**：以 Law 4 非抛异常候选求值半格实现同一候选内确定拒绝（`Disqualified`）严格支配算术/几何溢出（`Overflow`），消除固定/映射/兄弟求值序依赖；
  - **`R5-SPLIT-02`（`02a` / `02b`）**：在 Zone 1 `MapMembers` 编译保留 `Expression` AST 时直接折叠常量比较与标量自反矛盾（`0`、`eq(0,1)`、`lt(x,x)`），使恒假发射/跳过分支不污染 `O(|B|)` 位置前沿摘要；
  - **`U4-SI-01`**（串行资源成员内部全序链核验）、**`U4-SI-03`**（packing 见证诊断细化评估）与 **`⑩ R3-ASTRA-06`**（等价子族类型化键记忆化）。
- **维持结转后续阶段**：
  - **Stage 3**：常驻任务协议握手与 Worker Broker wire mapping；
  - **Stage 5**：解冻并升级 `src/shared/cost_families.json` v2 及物理性能模型，物理删除 `core/legacy/` 与 `nlohmann_json`；
  - **Stage 6**：Stage 1 `SI-R4-01`（sibling 排序角色锚点）、`SI-R4-02`（提前 reap 后排空单调时限）及 Stage 2 `U4-SI-02`（会话与归档发布管线在 `libraries/build.py` 统一收口）。
