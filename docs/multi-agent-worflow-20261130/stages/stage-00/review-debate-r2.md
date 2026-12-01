# Stage 0 Step 4R 三方联合复审报告 · `review-debate-r2.md`

## 一、Step 4R 三方联合复审结论与门控裁定

**3/3 一致暂缓 Stage 0 封板。联合评级 `C`，剩余 `Must Fix = 4`。** 四项均为已确认的跨章契约矛盾（见群组消息板 `#36–#38` 交叉核对记录）。三方同意将 v2.1 限定为定向微修，预计 `<25` 行契约补丁，保留现有架构与阶段分工。[评级准则](/home/prologue/docs/review-contract.md:243)

| 审查员 | 初始独立复审 | 交叉核对后 |
|---|---|---|
| `reviewer-codex` | `C`，4 项 Must Fix，暂缓封板 | `#36` 提交四个最小反例，维持暂缓。[独立报告](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r2-codex.md:3) |
| `reviewer-gemini-b` | `A`，0 项 Must Fix，同意封板 | `#37` 逐项复核后撤回放行意见，确认四项阻塞，将 `N2H-1` 并入 `MF-06`。[独立报告](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r2-gemini-b.md:9) |
| `reviewer-gemini-a` | `A`，0 项 Must Fix，同意封板 | `#38` 逐项复核后撤回放行意见，确认四项阻塞及最小修订范围。[独立报告](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r2-gemini-a.md:8) |

## 二、8/12 已彻底闭环项与零回归核验总览

- **8/12 项 Must Fix 全票关闭。** `MF-01` 阶段交接，`MF-02` 删除闭包与宿主导入隔离，`MF-05` 双运行镜像与便携 ELF，`MF-07` 时钟外界，`MF-08` 物理定价与联合域，`MF-09` 计时与见证，`MF-10` 缺口类型，`MF-11` 盲测封条。v2.1 维持这些裁决，`MF-06` 只补 `EvidenceGap` 的传输载体。[逐项核验](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r2-codex.md:25)
- **6/6 `SI`、2/2 `NH` 已吸纳，3/3 `LA` 已保留。** 三方对其余契约与 v2 确定性核验结果一致。取消终态的传输问题统一计入 `MF-06`。[防回归核验](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r2-codex.md:44)
- **确定性证据全票接受。** 文件覆盖 **370/370**、源码锚点 **271/271**、收据映射 **674/674**。Gemini A 抽检了收据区间，Gemini B 与 Codex 全检。Round 1 **36/36**、Round 2 **54/54**、§六 **10/10** 均有追溯映射。本轮重跑收据一致性脚本通过，基线 `4bd4bca` 的工作树与暂存区已跟踪差异均为 0。[确定性收据](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/build-receipt.md:88)

## 三、4 项 3/3 共识 `Must Fix` 定向微修清单

### `MF-03` · 粗化后保留逐原语服务和

- **反例。** 两个同 lane、同有效释放、同一完整 `WorkPoint` 的 kernel 各由合法 0D 模型定价 `10 ns`。原图完成于 `20 ns`，v2 合并后若只调用一次 `estimate(WorkPoint)`，结果为 `10 ns`。正截距模型 `b+a*x` 合并坐标时也会少算一次 `b`。[原子工作](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:662) · [粗化证明](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:670) · [定价模型](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:864)
- **最小补丁。** 具有端到端计时资格的单一物理原语按其完整 `WorkPoint` 定价一次。分别计价的原子工作只有在结构阶段能证明完整 `WorkPoint` 相同，并满足既有释放与闭合条件时，才可携带受检整数 `repeat_count >= 1`（默认 `1`），按 `checked_mul(repeat_count, estimate(WorkPoint))` 求服务和。不同 `WorkPoint` 仅在具备独立于已拟合价格的服务守恒证明时闭合，否则保留原子节点。
- **快速向量。** 两个 `10 ns` 工作合并前后均为 `20 ns`。计数乘法越过 i64 上界返回 `overflow`。同签名但 `WorkPoint` 不同、且无守恒证明的两项保持分立。

### `MF-04` · 恢复所有可见边界对的有向可达性

- **反例。** 叶 A 为 `i→a→b`，叶 B 为 `i→a, i→b`，`a,b` 均为输出。v2 的二部投影对两叶都只保留 `{i→a,i→b}`。父模板加入 `b→a` 后，A 成环，B 合法。基线对全部可见边界计算可达关系，父模板消费该关系，闭合叶校验依赖接口相等。[v2 接口](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:696) · [父组合器](/home/prologue/src/engine/core/templates/interface.cpp:32) · [可达性遍历](/home/prologue/src/engine/core/templates/interface.cpp:48) · [接口校验](/home/prologue/src/engine/core/templates/validation.cpp:103)
- **最小补丁。** 将 `causality` 定义为全部可见边界之间由闭合 DAG 推导的有向可达对 `{from_boundary,to_boundary}`，按具名键排序、去重并纳入 `InterfaceId`。覆盖 `in→out`、`out→out`、`in→in`、`out→in`。
- **快速向量。** A、B 得到不同 `InterfaceId`。加入父边 `b→a` 后拒绝 A 的成环组合，接受 B。

### `MF-06` · 补齐零配额终态的内联载荷

- **反例。** `simulate` 使用 `storage_bytes=0, outputs={}, poll_margins=true`，取消时还有一个待解析候选。§5.4 要求清租约前保存 `terminal_pending_count=1`，但 §5.1 的 `cancelled/stalled.result` 没有承载字段。同一请求在 `status="gap"` 时也只能取到 `gap_count`，取不到缺口正文。这是 Gemini B 的 `N2H-1`，并入同一 Must Fix。[终态形状](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:744) · [模拟作业结果](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:750) · [终止计数](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:803) · [N2H-1](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r2-gemini-b.md:54)
- **最小补丁。** 为 `simulate` 的 `cancelled/stalled.result` 增加 `poll_margins?`，启用时携带清理前快照。为 `simulate.result` 增加有界 `gaps?`，当 `status="gap"` 且省略 `gaps_path` 时内联 `EvidenceGap` 列表。两者受协商的 `max_frame` 约束，超限返回 `frame_too_large`。
- **快速向量。** 零配额取消只产生一次作业终态，内联终止计数为 `1`，租约清理完成。零配额结构缺口返回完整带标签正文且写盘字节为 `0`。超限返回结构化错误。

### `MF-12` · 冻结 `release_id` 的唯一摘要规则

- **反例。** §3.2 要求 `prologue.manifest.v2:` 预映像含 `kind`，§7.1 却在同一域中只允许七个发布字段。七字段对象无法满足通用规则，加入 `kind` 则违反封闭 schema 并改变哈希。[摘要规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:638) · [发布预映像](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:889)
- **方案 A（推荐）。** 为 `ReleaseBundle` 固定 `prologue.release.v2:`，保留 `rulings-r1.md:84` 的七个字段。**方案 B（备选）。** 继续用 `prologue.manifest.v2:`，加入 `schema_version: 2` 与 `kind: "release_bundle"`，由协调者明确修订原七字段裁决。两方案均维持事后收据包外单向引用。[七字段裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/rulings-r1.md:84)
- **快速向量。** 固定规范 UTF-8 字节及预期 SHA-256，供 C++ 与 Python 对拍。方案 A 的候选夹具取 `abi_revision="r2-fixture"`，`capture_ids` 依次为 64 个 `1`、64 个 `2`，`structure_id`、`performance_id`、`sglang_contract_digest`、`cost_families_digest`、`engine_binary_digest` 分别为 64 个 `3` 至 `7`。本轮用 Python 复算的预期值为 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`。另验错域、额外字段与事后收据均被拒绝。

## 四、非阻塞项与保留项

- **`N2H-2`。** Stage 1 的 `mandate.md` 和 `spec.md` 可显式列出同批修改范围，包括 `common/io.py`、`verification/engine.py`、`docker/images/modeling/Dockerfile`、`docker/compose/inference.yml` 及 `ModelingProcess`／`--modeling-image` 调用链。[实施提示](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-00/review-r2-gemini-b.md:55) · [交接矩阵](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:948)
- **`Leave Alone`。** `docker/images/sglang/pyproject.toml` 的去留行仍提及“第三运行镜像”。相邻裁决已明确 modeling Dockerfile 的离线用途。该措辞可顺手收窄为移除重复包描述，也可原样保留。[措辞残留](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:445)

## 五、Stage 0 v2.1 快速终审放行门槛

`builder-codex` 更新 `global-blueprint.md` 与 `build-receipt.md`，同步引用区间与核销状态，补齐四组向量及 `release_id` 黄金 SHA-256。随后三方按以下四项复核。

- [ ] `MF-03` 核对完整 `WorkPoint`、`repeat_count`、服务守恒条件，以及 `20 ns`、溢出和保留原子节点三项结果。
- [ ] `MF-04` 核对全部可见边界的有向可达对进入 `InterfaceId`，两叶摘要与父组合验收结果均有区别。
- [ ] `MF-06` 核对 `cancelled/stalled` 内联轮询快照、零配额 `gap` 内联正文、帧超限及唯一终态。
- [ ] `MF-12` 核对协调者选定的唯一摘要规则、双端黄金向量及错域、额外字段、回边拒绝。

终审范围限于这四处 v2.1 diff、更新锚点、收据映射与 Git 洁净度。四项通过且三方确认 `Must Fix = 0` 后，由协调者签发 `verdict.md`，封板并进入 Stage 1。

本报告由只读审查庭整合落盘。候选发布摘要已用 Python 复算，C++ 对拍和实际 UDS 验收留给相应实施门。
