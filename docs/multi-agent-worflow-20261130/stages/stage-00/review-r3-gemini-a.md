# Stage 0 Step 4R-v2.1 定向终审报告（`reviewer-gemini-a` · 原理与最小性检察官）

- **审查对象**：
  - `docs/multi-agent-worflow-20261130/global-blueprint.md`（v2.1，实测 `172,567` UTF-8 字节，`975` 行，SHA-256 `9ee594a576fa01e68ef73a48c49fdf17cd1570fa0a4adb11c979cc03c519c9e9`）
  - `docs/multi-agent-worflow-20261130/stages/stage-00/build-receipt.md`（v2.1，`347` 行）
- **裁决基准**：`stages/stage-00/rulings-r2.md`、`stages/stage-00/review-debate-r2.md §五`、`stages/stage-00/spec.md §四`
- **独立盲审结论**：**`Must Fix = 0` / `Should Improve = 0` / `Nice to Have = 0`｜评级 `A`（通过，批准 Stage 0 封板并进入 Stage 1）**

---

## 一、四项定向微修与顺带措辞核验（逐项实测）

| 项目 | 蓝图精确落点 | 原理与最小性审查结论 | 判定 |
|---|---|---|---|
| **MF-03** 粗化 `GraphWork` 服务和守恒 | `global-blueprint.md:662, 669-670, 672, 674, 678, 684-686, 875` | `GraphWork` 增加受检正整数 `repeat_count >= 1`（默认 1），严格区分**端到端计时单一原语**（按完整 `WorkPoint` 查价一次）与**同 lane / 同有效释放 / 内部封闭 / 同完整 `WorkPoint` 的独立计价原子闭合**（结构阶段以受检加法累加 `repeat_count`，定价侧 `checked_mul(repeat_count, estimate(WorkPoint))`，i64 溢出返回结构化 `overflow` Diagnostic）。不把 Stage 5 价格反向泄露进 Stage 1 证明，同时彻底消除 0D 合并掉半（10+10=20 ns）与 affine 截距折叠（保留 `2b+2a*x` 逐项舍入语义）两类失真；不同 `WorkPoint` 无价格无关守恒证明则保留独立原子工作。正负向量覆盖完整。 | **CLOSED** |
| **MF-04** 闭合叶 `InterfaceId.causality` 全可见边界有向可达 | `global-blueprint.md:701, 709-710` | `causality` 恢复为闭合模板 DAG 中从全部可见边界端点出发的有向可达对 `{from_boundary,to_boundary}`（覆盖 `in→out`、`out→out`、`in→in`、`out→in` 及间接路径），按 `(from_boundary,to_boundary)` 去重规范排序，与 `src/engine/core/templates/interface.cpp:32-61` 及 `validation.cpp:103` 完全同构。新增叶 A（`i→a→b`）与叶 B（`i→a, i→b`，`a/b` 同为输出）在父层加 `b→a` 时分别成环拒绝与合法组合的判别向量，补全组合正确性的充要边界。 | **CLOSED** |
| **MF-06** `cancelled/stalled` 携带 `poll_margins?` 与零配额 `gap` 内联 `gaps?` | `global-blueprint.md:750, 756, 759, 809, 811-812` | `cancelled/stalled` 终态结果在启用轮询裕度时通过可选 `poll_margins?` 携带清理租约前的快照（清理后源容器为空）；`simulate` 终态在 `status="gap"` 且省略 `gaps_path` 时通过可选 `gaps?` 完整内联带标签 `EvidenceGap` 列表；两类内联载荷均计入协商 `max_frame`（且协商上限须容纳最小错误信封），超限以唯一结构化错误 `frame_too_large` 结束，既无静默截断，也无 `--storage-bytes 0` 下隐式落盘或新增分页/流式后门。L811–812 两条终态向量闭环。 | **CLOSED** |
| **MF-12** `ReleaseBundle` 独立摘要域 `prologue.release.v2:`（方案 A） | `global-blueprint.md:638, 893, 900, 902-903` | 在 §3.2 固定域前缀列表注册 `prologue.release.v2:`，清晰划分三类清单（`prologue.manifest.v2:` + 必含 `kind`）与 `ReleaseBundle.release_id`（`prologue.release.v2:` + §7.1 封闭 7 字段），无多余字段污染，前向发布 DAG 未受扰动。全文件检索确认零残留口径冲突。独立 Python `hashlib.sha256` 逐字节复核 L902 规范 UTF-8 预映像：7 个键严格按 UTF-8 无符号字节序排列且无多余空白，计算得 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`，与蓝图及 `rulings-r2.md` 100% 吻合；错域、额外字段 `kind` 及事后回边三条负例清晰完备。 | **CLOSED** |
| **顺带措辞** `docker/images/sglang/pyproject.toml` | `global-blueprint.md:445` | 收窄为“移除重复包描述，两个运行镜像共享根包元数据”，消除对离线工具链镜像的歧义，最小改动无副作用。 | **CLOSED** |

---

## 二、收据一致性、全局无回归与工作区只读核验

1. **交付物校验与收据区间**：实测 `global-blueprint.md` 大小 `172,567` 字节、`975` 行、SHA-256 `9ee594a576fa01e68ef73a48c49fdf17cd1570fa0a4adb11c979cc03c519c9e9`，与 `build-receipt.md:9-10` 完全一致；`build-receipt.md:338-346` 所列四项精准修改行号与章节跨度经逐行核对零错位；`build-receipt.md:114, 336` 保持独立审查与协调者封板待放行表述，无越权结论。
2. **跨章节关键词扫描**：对 `prologue.release.v2:`、`prologue.manifest.v2:`、`repeat_count`、`poll_margins`、`gaps_path`、`ReleaseBundle`、`InterfaceId`、`causality` 做全文件定位检查，未发现旧 v2 残留表述或新增架构矛盾（净增 `+14` 行，严格符合手术级微修约束）。
3. **Git 只读基线**：独立执行 `git --no-optional-locks diff --stat -- ':!docs/windows' ':!data' ':!.personal' ':!docs/note.md'` 与 `git --no-optional-locks diff --cached --stat`，输出均为空，0 跟踪业务源码改动。

---

## 三、终审结论与后续阶段观察备忘

- **Stage 0 终审表决**：`Must Fix = 0`，评级 **`A`**，同意立即封板 Stage 0 并推进 Stage 1。
- **留待 Stage 1–6 实施门重点盯防（非 Stage 0 阻塞项）**：
  1. Stage 1：openEuler 22.03 aarch64（`glibc 2.34`）便携本机 ELF 的静态/符号表审计与裸机实测、自包含 C++23 SHA-256 及跨语言 Canonical JSON 双端向量对拍、以及 `repeat_count` 累加/乘法溢出与 `WorkPoint` 同质性守恒单测。
  2. Stage 2/3：`InterfaceId.causality` 全边界闭包与父层成环拒绝实测、`cancelled/stalled` 携带 `poll_margins?` + `--storage-bytes 0` 内联 `gaps?` + `frame_too_large` 实测。
  3. Stage 5/6：`cost_families.json` 严格保持 v1 至 Stage 5 原子切换；`ReleaseBundle` 黄金 SHA-256 双端一致性与 `prologue.manifest.v2:` 错域/回边拒绝单测。
