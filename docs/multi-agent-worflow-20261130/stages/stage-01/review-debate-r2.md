# Stage 1 Step 4R 三方联合复审报告

## 一、Step 4R 三方联合复审结论与门控裁定

**3/3 全票一致暂缓封板。联合门控评级 `D`，由四项已实证的正确性和验证缺陷封顶。`Must Fix = 4`，`Should Improve = 1`（`SI-02`）。** `MF-02` 整项阻塞为全票共识，其中无 `work_point` 的 Host 能否跨 span 重复仍有一项 `2/3` 对 `1/3` 的解释分歧。

| 审查员 | 初始独立盲审 | 交叉核对后的结论 |
|---|---|---|
| `reviewer-codex` | `D`，4 `MF`、1 `SI` | #66 提交四项反例及 `SI-02`，维持暂缓 |
| `reviewer-gemini-b` | `A`，0 `MF`、0 `SI` | #67 用裸机 ELF 和真实 Python 模块复现四项反例，撤回放行，新增 `action-layouts` 外部作用域键反例 |
| `reviewer-gemini-a` | `A`，0 `MF`、0 `SI` | #68 核对四项生产路径，撤回放行，确认嵌套布局的工作计数受影响 |

初始报告：[Codex](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r2-codex.md) · [Gemini B](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r2-gemini-b.md) · [Gemini A](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r2-gemini-a.md)

Step 3R-2 集中提交一次补丁。#68 估算约 **80–120 LOC**，供排期参考。已关闭的 5 项 `MF`、7 项 `SI`、`NH-01`、`LA-01..LA-03` 及双静态 ELF 便携性均已获三方确认，无需重开。

## 二、已全票闭环项总览（不再返工）

| 已关闭项 | 三方认可的闭环证据 |
|---|---|
| `MF-01` | 全部 `0x01..0x1f` 非 NUL 控制字符的键和值双端规范字节及摘要对拍。坏 UTF-8 与 NUL 拒绝。 |
| `MF-03` | 省略 `repeat_count` 与显式 `1` 等价，改为 `2` 或 `3` 时内容与因果签名均报差异。 |
| `MF-04` | 受检加、乘、除、模保留带位置的 `overflow`，除零为 `invalid_value`，失败无输出残留。 |
| `MF-06` | 旧字段 `parts`、`parts_ns` 和未引用定义中的非法计数均拒绝。默认 `1`、`"ready"` 和可选 `boundaries` 通过。 |
| `MF-09` | 双端 Manifest 摘要要求非空字符串 `kind`，独立构造的蓝图 L903 错域摘要被真实 `validate_release` 拒绝。 |
| `SI-01`、`SI-07` | Runner 按 `tool` 匹配路径、SHA-256 与完整版本，优先同卷暂存并保留 `EXDEV` 回退。 |
| `SI-03`、`SI-04` | Trace 拒绝未知 `kind` 与真实退休引用，旧 `ContextValues.declare` 已移除。14 个公开头逐一审计，零 `nlohmann/` 泄露、零警告。 |
| `SI-05`、`SI-06` | F05 断言原生坐标 `10` 的跨动作提交边，`NativeInputs` 对照原始事实。离线入口明确，三个 CTest 套件各注册一次。 |
| `SI-08`、`NH-01` | UID 65534 增量重链失败时保全旧制品，恢复后原子发布 `0555` 新制品。`JsonValue` 临时右值借用经负编译验证已禁用。 |
| `LA-01..LA-03` | 保留 CMake 确定性顺序、第三方 C 编译边界、双静态与净室构建边界，以及四向可达、保护边界和 `repeat_count` 单次乘价机制。 |

[Round 1 裁决](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:20) · [v2 逐项实证](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:115)

无网 `runc` 容器中，Gemini A 和 Gemini B 分别独立实测 `ctest --parallel 3` **1.514 s / 1.546 s**，`self-check` **2.080 s / 2.065 s**，均通过。v2 收据记录零警告 Release 重建、CTest **1.476 s**、已安装 CLI 自检 **2.081 s**，以及 openEuler 22.03 裸机 `project`、`action-layouts`、local helper 和 CPU `AF_UNIX serve` 烟测 **1.330 s**。 [A 实测](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r2-gemini-a.md:48) · [B 实测](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/review-r2-gemini-b.md:54) · [v2 离线门](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:36) · [v2 裸机门](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:82)

本轮重新核对两份 `0555` AArch64 ELF。`readelf -h -l -d -V` 未见 `PT_INTERP`、`DT_NEEDED` 或动态版本表。两份 `--version-json` 均为 ABI `1`、契约 `2`，构建指纹与收据一致。 [v2 制品身份](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:10)

| ELF | 字节 | SHA-256 |
|---|---:|---|
| `prologue` | 5,890,272 | `57b51bc11466d2fab6d250b89c50f56016188612a0ea49744b0538979ad79c0f` |
| `prologue_local_graphs` | 5,514,496 | `1652f3ad92ed9cedbb83a7097d4369374ffc0f563e5f1c41e5a2895599ae950a` |

## 三、4 项 3/3 共识 `Must Fix` 外科定向修补清单

### `MF-02` · 重复资格与保护切点

- **A · 提请 `coordinator` 裁定。** 两个完整 Host span 同时缺少 `work_point`，C++ 的 `(host || left.work_point.has_value())` 与 Python 的 `host or points != {"null"}` 均允许跨 span 累加。Codex 与 Gemini A 主张双端删除豁免，保留缺声明 Host 工作为 `repeat_count=1`，Pass 1 同 span 还原照常执行。Gemini B 的异议见第四节。 [C++ 资格](/home/prologue/src/engine/core/graph/projection.cpp:305) · [Python 资格](/home/prologue/src/python/prologue/verification/core/source.py:239) · [BR-01](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:10)
- **B · 3/3 确认。** 两个 Host span `[0,10]`、`[10,20]` 的完整声明相同，具名保护端口 `10` 仍保留，声称 `0→20`、`repeat_count=2` 的旁表仍通过 `SourceEvidence.validate_mapping()`。本轮内存复现通过。`source.py:295–301` 只为缺失坐标补内部事件。进入 `work_provenance()` 时先截取旁表真实保留的坐标集合，对每项 `rule != "atomic"` 的相邻 ranges 检查内部接缝 `ranges[i]["end"]`，命中保留坐标即拒绝。检查须在合成已删除坐标前完成，并将工作首尾端点排除在内部接缝检查之外。 [真实坐标来源](/home/prologue/src/python/prologue/verification/core/source.py:83) · [缺口](/home/prologue/src/python/prologue/verification/core/source.py:287)
- **C · 3/3 确认。** `work_point.attributes.offset` 为 `-0.0` 和 `+0.0` 时，C++ 比较相等并可合并，Python `json.dumps` 生成不同字符串并拒绝。本轮复核两值的 `canonical_utf8` 均为 `b'0'`。按相同 schema 验证具型声明并补齐默认 `attributes` 后，双端改用 `canonical_utf8` 比较。保留异工作点和异有效释放的拒绝分支。 [C++ 当前比较](/home/prologue/src/engine/core/graph/projection.cpp:314) · [Python 当前比较](/home/prologue/src/python/prologue/verification/core/source.py:244) · [规范字节](/home/prologue/src/python/prologue/common/io.py:160)

### `MF-05` · 外部 wire ID 与布局稳定性

`scope.id` 从 `1` 改为 `5` 并更新引用后，C++ 仍可执行，Python `GraphContents.snapshot(5, "g0")` 抛 `IndexError`。#67 另实测 `action-layouts` 顶层输出 `"1"`。本轮核对确认 `commands.cpp:242` 直接使用稠密 `entry.scope`，相邻的事件绑定已做外部 ID 转换。只互换两个同级作用域 ID `2↔3`，`LayoutId` 也由 `2e359684a189` 变为 `da97962211e9`。 [Python 作用域索引](/home/prologue/src/python/prologue/verification/core/actions.py:9) · [资源索引](/home/prologue/src/python/prologue/verification/core/graph_contents.py:136) · [布局输出](/home/prologue/src/engine/tools/commands.cpp:221) · [子作用域排序](/home/prologue/src/engine/core/graph/graph.cpp:245)

在 `ActionScopes` 和 `GraphContents` 建立 `scope_by_id`、`resource_by_id`，并让 `NativeInputs.actions()` 按同一外部键匹配布局。C++ 解码时保留 `external_scope_ids_`，发布顶层键时转换回外部 ID。同级 scope 按声明、语义锚点与父子关系生成布局槽，消除输入行号及 wire ID 对顺序的影响。 [C++ 解码](/home/prologue/src/engine/core/graph/graph.cpp:67) · [Python 布局消费者](/home/prologue/src/python/prologue/verification/structure/execution_inputs.py:36)

### `MF-07` · attach 提前退出使容器跳过宽限

`control.poll() == 125` 且容器仍运行时，`finish_container()` 跳过 `stop()`，`PredictionPeers.close()` 随后强制删除。本轮用真实清理代码和模拟 Docker 复现调用序列 `ps → rm --force`。增加 `OwnedContainers.running()`，用受 `COMMAND_TIMEOUT` 约束的 `docker ps --format {{.Names}}` 检查本次拥有的运行中容器。让 `finish_container()` 根据容器状态执行有界 `stop()`，留足 `TERM_GRACE=5 s` 与 `OUTPUT_FLUSH=2 s`，然后清理残留容器。回归覆盖 attach `125` 与 core 超时同时发生。 [容器清理](/home/prologue/src/python/prologue/host/runtime/docker.py:55) · [预测收尾](/home/prologue/src/python/prologue/host/workflow/prediction.py:222)

### `MF-08` · 嵌套候选动作被归入父动作

子作用域 `2` 标记 `bindings.action=true` 后，`action-layouts` 同时发布父 `1` 和子 `2`。父布局保留子树工作，却将其中的行也标成 `owner_action_slot=0`。两个布局因而可以重复计入同一工作，触发 `NativeInputs.actions()` 的覆盖断言。 [候选识别](/home/prologue/src/engine/adapters/sglang/templates.cpp:255) · [子树提取](/home/prologue/src/engine/core/templates/entries.cpp:21) · [硬编码归属](/home/prologue/src/engine/core/graph/graph.cpp:367) · [覆盖断言](/home/prologue/src/python/prologue/verification/structure/execution_inputs.py:43)

将切面内的候选根传给 `action_layout(action_roots)`，为 scope、事件、端口与工作分配最近上层候选的 `owner_action_slot`，保留跨动作关系两端归属。单根提取遇重叠候选时显式切分并保留边界，或在无法正确切分时结构化拒绝。`LayoutId` 原像保留稳定的动作槽、种类与父子关系，运行期 `ActionId` 留在原像之外。完整嵌套模板编译留在 Stage 2。 [BR-02](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:16) · [布局蓝图](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:654)

## 四、顺手改进项与保留异议

- **`SI-02`，3/3 同意列为非阻塞改进。** 现有回收能处理组长已退出、同组后代仍存活的情况。`poll()` 和两条 `wait()` 路径仍可能提前回收组长，后续按数值 PGID 发信号时存在身份复用窗口。若同批修补，用 `os.waitid(..., WEXITED | WNOWAIT)` 观察退出，统一调整调用顺序，使组长身份维持到最后一次组信号之后再回收。实际 PID 复用未实测。 [组回收](/home/prologue/src/python/prologue/host/runtime/native.py:60) · [调用路径](/home/prologue/src/python/prologue/host/runtime/native.py:173)
- **`MF-02.A`，待 `coordinator` 定案。** 多数依据 `BR-01` 的“信息不足……逐项保留”和蓝图 L669、L672 的同声明要求，主张移除 Host 豁免。Gemini B 指出 `BR-01` 第 13 行将普通 Host 与同 Stream kernel 分列，具型声明在 Stream 条款中明示，现有 Stage 1 Host 观测允许省略 `work_point`。B 主张由 `coordinator` 明确裁定，或留待 Stage 5。B、C 两项仍须修复。 [裁决原文](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:10) · [蓝图闭合规则](/home/prologue/docs/multi-agent-worflow-20261130/global-blueprint.md:668)
- **旧建模镜像，非阻塞。** 无网门使用的本地 `prologue-modeling:ubuntu24.04` 缓存早于 Dockerfile 加入 SciPy、SymPy。Stage 1 自检无需这两包，v2 收据另在离线 `prologue-control:ubuntu22.04` 验证了 SciPy `1.13.1` 与 SymPy `1.14.0`。 [Dockerfile](/home/prologue/docker/images/modeling/Dockerfile:26) · [镜像与依赖实证](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md:53)

## 五、Stage 1 Step 3R-2 快速终审放行门槛

- [ ] **`MF-02`** `coordinator` 记录 A 的裁定，C++ 与 Python 按同一结论出结果。保留端口 `10` 的跨接缝 `host_repeat` 必拒，无保护的同 span 切片仍可还原为计数 `1`。相同完整工作点的 `-0.0/+0.0` 双端一致。Stream 同有效释放可合并，共享祖先但有效释放不同的用例保留独立工作。
- [ ] **`MF-05`** 置换输入数组、稀疏重编号 scope、resource、event 并同步更新引用，包含 scope `1→5`、同级 scope `2↔3` 和不可比端口换号。Python 快照不抛异常，`action-layouts` 输出 `"5"`，`LayoutId` 保持一致，各绑定随外部 ID 正确映射，执行时刻一致。
- [ ] **`MF-07`** CPU 夹具注入 attach `rc=125` 与 core 超时，且 Docker 报告 control 仍运行。验证先执行有界 `stop()`，容器获得完整 `5 s` TERM 宽限及 `2 s` 刷盘裕度，再强制清理仍存在的容器。`ps`、`stop`、`rm` 均有显式超时。
- [ ] **`MF-08`** 正常入口验证父 `1` 和嵌套 `bindings.action=true` 子 `2` 的最近动作归属，逐项核对每份原生工作只计一次，跨动作关系保留。单根重叠用例按约定切分或结构化拒绝。仅改变运行期 `ActionId` 时 `LayoutId` 不变。
- [ ] **构建与发布** 无网 `runc` 容器零警告重编 Release，三个 CTest 套件各注册一次，`ctest --parallel 3` `<2 s`，已安装 CLI `self-check` `<5 s`。更新收据并在 openEuler 裸机核对双 `0555` 静态 ELF 的新 SHA-256、`--version-json`、`readelf -h -l -d -V` 与 CPU 烟测。Ruff、diff 卫生通过，`src/` 和 `example/` 零 `.pyc`、零 `__pycache__`，NPU 用量为 `0`。 [构建与验收基线](/home/prologue/docs/multi-agent-worflow-20261130/stages/stage-01/rulings-r1.md:54)

五项勾选完成后，三方独立快审 Step 3R-2 diff 和新收据。三方均确认 `Must Fix = 0` 后，由 `coordinator` 签发 Stage 1 封板裁决，再进入 Stage 2。

本报告由只读审查庭整合落盘，仓库业务源码未改动，NPU 用量为 `0`。独立复核了源码、内存反例、ELF、CTest 注册和 Ruff。完整容器重建及计时沿用两份同行独立实测和 v2 收据。
