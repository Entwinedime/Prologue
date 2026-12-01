# Stage 0 Step 4R-v2.1 独立复审报告（`reviewer-gemini-b`）

- **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，`D5 / D6 / D7 / D9`，严格盲审未阅读同轮他方报告）
- **审查对象**：
  - `docs/multi-agent-worflow-20261130/global-blueprint.md`（v2.1，172,567 字节，975 行，`SHA-256: 9ee594a576fa01e68ef73a48c49fdf17cd1570fa0a4adb11c979cc03c519c9e9`）
  - `docs/multi-agent-worflow-20261130/stages/stage-00/build-receipt.md`（v2.1，72,131 字节，347 行，`SHA-256: ae877a9d7b9cfdd187e3367ce4c25b2379c3f0ea941773f1e79021e8cfe2d0cf`）
- **对照权威基线**：`stages/stage-00/spec.md` §四、`stages/stage-00/rulings-r2.md`、`stages/stage-00/review-debate-r2.md` §五，以及 `refactor/clean-architecture` @ `4bd4bca1aad8aa0ddfb5b59e276e63b1d349eb06` 真实源码。

---

## 一、终审裁决摘要

| 维度 | 结论 |
|---|---|
| **v2.1 四项定向微修核验** | **4/4 Sound（全部无条件闭合）**：`MF-03`、`MF-04`、`MF-06`、`MF-12` 及 `L445` 措辞收窄均已按 `rulings-r2.md` 精确落地，全篇无残留旧措辞或跨章回归。 |
| **分级统计** | **`Must Fix = 0`** / **`Should Improve = 0`** / **`Nice to Have = 0`** / **`Leave Alone = 1`**（Stage 1 实施门提醒，不阻塞 Stage 0）。 |
| **整体定级与放行建议** | **`A（逻辑健全，可立即封板）`** — 建议协调者正式封板 Stage 0 并推进 Stage 1。 |

---

## 二、v2.1 四项微修与 `L445` 逐项语义实证（`D5 / D6 / D9`）

### 1. `MF-03`（服务和守恒与受检 `repeat_count`）— **Sound（已闭合）**
- **核对落点**：`global-blueprint.md:662, 669–670, 672, 674, 678, 684–686, 875`。
- **语义健全性检验**：
  1. **价格无关边界未破**：`GraphWork` 新增的受检正 `i64` `repeat_count >= 1`（默认 1，闭合时受检加法合并）仅记录同 lane、同有效释放/零延迟连续交接、整段内部封闭且完整 `WorkPoint` 相同的独立计价原语次数；Stage 5 拟合价格不回流 Stage 1 粗化决策。
  2. **跨全模型族 0 ns 恒等守恒**：`L875` 明确先将单个完整 `WorkPoint` 的 `estimate` 求值为整数纳秒，再对独立计价同点闭合执行 `checked_mul(repeat_count, estimate(WorkPoint))`。对未闭合原图，每个原子工作各自求得整数 $d = \mathrm{estimate}(w)$ 后递推 $F_k = \max(U, r) + \sum_{i=1}^k d = \max(U, r) + k \cdot d$；逐项舍入后再乘 `repeat_count` 严格规避了“先乘后舍入”的 1 ns 偏差（例如 `b + a*x = 1.4` 时 `2 * round(1.4) = 2` 而 `round(2.8) = 3`），对 0D 常量（`2 × 10 = 20 ns`）、仿射（保留双截距 `2b + 2a·x`）、分段单调、精确点表和 nominal 均实现 **0 ns** 恒等。
  3. **负例与边界完备**：`repeat_count = 2` 配 `estimate = INT64_MAX` 经 `checked_mul` 返回结构化 `overflow` Diagnostic（`L685, L875`）；端到端计时的单一原语固定查价一次（`L662, L672, L875`）；同 `PrimitiveSignature` 但不同 `WorkPoint` 且无独立于拟合价格的守恒证明时严格保留未闭合原子工作（`L672, L686`）。

### 2. `MF-04`（`InterfaceId.causality` 全可见边界有向可达闭包）— **Sound（已闭合）**
- **核对落点**：`global-blueprint.md:701, 709–710`，对齐真实源码 `src/engine/core/templates/interface.cpp:32–61` 与 `src/engine/core/templates/validation.cpp:103`。
- **源码与图论核实**：
  1. 实读 `src/engine/core/templates/interface.cpp:48–61` 确认现行构造器以 `pending = successors_[origin]` 从全部 `result_.boundaries` 出发求非平凡传递可达闭包（覆盖 `in→out`、`out→out`、`in→in`、`out→in` 及间接路径），`validation.cpp:103` 以接口相等校验闭合叶替换。
  2. `global-blueprint.md:701` 已将 `causality` 改为从全部可见边界端点求得的有向可达对 `{from_boundary, to_boundary}`（按 `(from_boundary, to_boundary)` 去重并规范排序进入摘要），`L709` 同步采用新键名。
  3. 独立图闭包反例复算（`L710`）：对公共边界 `{i, a, b}`（`a, b` 均为输出），叶 A（`i→a→b`）闭包为 `[(a,b), (i,a), (i,b)]`，叶 B（`i→a, i→b`）闭包为 `[(i,a), (i,b)]`；父层加入 `b→a` 后拓扑检环对 A 检出环 `a→b→a`（拒绝）而对 B 无环（可组合）。

### 3. `MF-06`（终态 `poll_margins?` 与零配额 `simulate` 有界内联 `gaps?`）— **Sound（已闭合）**
- **核对落点**：`global-blueprint.md:750, 756, 759, 809, 811–812`。
- **协议与不变量核实**：
  1. `cancelled/stalled` 结果载体 `{diagnostic, cleanup_confirmed, partial_outputs}` 为启用 `poll_margins` 的 `simulate` 增补可选 `poll_margins?`（`L750, L809`），快照在租约清理前采集、清理后源容器为空，满足 `L811` 终态向量（`storage_bytes=0`、`terminal_pending_count=1`、`cleanup_confirmed=true`、写盘 0 字节、唯一终态）。
  2. `simulate` 在 `status="gap"` 且省略 `gaps_path` 时，通过 `simulate.result.gaps?` 内联完整带标签 `EvidenceGap` 列表且禁止静默截断（`L756, L812`）。
  3. 有界性闭环（`L759, L812`）：内联 `poll_margins` 与 `gaps` 均计入完整 UTF-8 JSON 响应的协商 `max_frame` 限额（协商上限须容纳最小错误信封），超限时以唯一结构化 `frame_too_large` 错误结束，不自动落盘，与零配额不变量无冲突。

### 4. `MF-12`（`ReleaseBundle.release_id` 独立域前缀 `prologue.release.v2:`）— **Sound（已闭合）**
- **核对落点**：`global-blueprint.md:638, 893, 900, 902–903`。
- **跨章一致性与黄金向量独立重算**：
  1. `L638` 正式注册 `prologue.release.v2:`，明确划分 `CaptureManifest` / `StructureManifest` / `PerformanceManifest` 使用 `prologue.manifest.v2:`（预映像必含 `kind`），`ReleaseBundle.release_id` 单独使用 `prologue.release.v2:` 与封闭 7 字段 `preimage`；全篇检索确认 `L893`、`L900`、`L902–903` 全部一致，零残留冲突描述。
  2. 独立用 Python `json.dumps(..., sort_keys=True, separators=(",", ":"), ensure_ascii=False)` + `hashlib.sha256` 重算 `L902` 封闭 7 字段黄金向量：
     - 规范 UTF-8 预映像字节与 `L902` 逐字节一致；
     - `prologue.release.v2:` 域下 SHA-256 为 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`（与 `L902` 及 `rulings-r2.md` 精确匹配）；
     - 同一 7 字段误用 `prologue.manifest.v2:` 得 `bf4a0f93f33f710a84e827a4807f976960706b45fb814d8aedf7a2961be96fec`（明确域分离）；
     - `L903` 完整锁定三类负向向量（错域、额外 `kind` 字段、同包事后收据回边）。

### 5. 附带收窄：`global-blueprint.md:445` — **Sound**
- `docker/images/sglang/pyproject.toml` 行已收窄为 `移除重复包描述，两个运行镜像共享根包元数据。`，与 Ruling 2（两运行镜像 + 一离线构建/CPU 门工具链）完全一致。

---

## 三、全量只读确定性自动化审计结果（`D9`）

在 `/home/prologue` 以只读脚本独立复核 v2.1 交付物与真实仓库（严守禁区路径排除，零写入业务源码）：

| 审计项 | 实测结果 | 判定 |
|---|---|---|
| Git 工作树与索引洁净度（排除 `.personal/`、`docs/note.md`、`docs/windows/`、`data/`） | `HEAD = 4bd4bca1aad8aa0ddfb5b59e276e63b1d349eb06`；`git diff --stat` 为空、`git diff --cached --stat` 为空；已跟踪文件修改数 `0` | **PASS** |
| 交付物元数据自洽（`build-receipt.md:9–11`） | `global-blueprint.md` `172,567` 字节 / `975` 行 / SHA-256 精确吻合；`build-receipt.md` `72,131` 字节 / `347` 行精确吻合 | **PASS** |
| `§2.1` 全仓去留覆盖 | `370/370`（受控七子树 `357` + 根 `8` + 其余非冻结 `5`）；`missing=0, extra=0, dup=0, invalid_disposition=0` | **PASS** |
| 全部 `file:line[-line]` 源码锚点 | `272` 处锚点横跨 `131` 个真实文件（含新增 `interface.cpp:32–61`、`validation.cpp:103`），`broken = 0` | **PASS** |
| `build-receipt.md` 12 份治理输入元数据表（`L17–28`） | `12/12` 文件大小、行数与 SHA-256 精确匹配 | **PASS** |
| `build-receipt.md` 全量 `〔§X.Y La–Lb Title〕` / `〔章N La–Lb Title〕` 区间 | `700/700` 标题与起止非空行精确匹配（末尾 `L975` 为文件尾空行，`L974` 为 `§7.5` 末有效行），`L310–347` 微修行号全部在界 | **PASS** |
| `§3.2` Canonical Digest v2 黄金向量（`L646–650`） | `5/5` 模板域 SHA-256 精确复现且与 `prologue.work.v2:` 域严格分离 | **PASS** |
| `MF-12` ReleaseBundle 黄金向量（`L902`）与 `MF-03`/`MF-04` 算术/图闭包反例 | `67b7ff7a...152ae` 精确复现；`checked_mul` 与仿射逐项舍入守恒通过；叶 A/B 闭包与 `b→a` 检环通过 | **PASS** |
| `Stage 0` vs `Stage 1–6` 证据边界诚实性 | `build-receipt.md:30–36, 114, 336, 347` 严格区分 Stage 0 CPU 静态/数学核验与 Stage 1–6 真实实施门，未偷换概念 | **PASS** |

---

## 四、非阻塞实施备注（`Leave Alone`）

- **`LA-R3-01`（Stage 1 实施门提醒，不阻塞 Stage 0）**：保留二轮备注，待 Stage 1 编写 `mandate.md`/`spec.md` 时将 `MF-03` 的 `repeat_count` 序列化/反序列化正整数校验（`repeat_count < 1` 拒绝、`checked_add` 溢出拒绝）与 `MF-05` 的 `OpenSSL::Crypto` 彻底剥离 + openEuler `glibc <= 2.34` `readelf`/裸机 smoke 直接纳入必测清单。

---

## 五、总结论

Stage 0 `global-blueprint.md`（v2.1）与 `stages/stage-00/build-receipt.md`（v2.1）已通过全部逻辑健全性、跨章自洽性与只读实证审计（**`Must Fix = 0`**，总体评级 **`A`**），无任何未闭环缺陷。同意封板 Stage 0，并交由 `@reviewer-codex` 汇总三方终审结论后呈交 `@coordinator`。
