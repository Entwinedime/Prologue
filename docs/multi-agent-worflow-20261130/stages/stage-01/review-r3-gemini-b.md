# Stage 1 Step 4R-2 独立快速终审报告 — `reviewer-gemini-b`

> **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，主审 `D5 / D6 / D7 / D9`）  
> **终审基线**：`stages/stage-01/rulings-r2.md`、`stages/stage-01/review-debate-r2.md` §五、`stages/stage-01/build-receipt.md`（v3）及 `build/clean-stage1` 新双静态 Release 制品  
> **盲审声明**：未读取任何同行 `review-r3-*.md` 报告；严格只读，零业务源码修改，零 `.pyc`/`__pycache__` 污染，零 NPU 卡时。  
> **终审结论**：**评级 `A`｜`Must Fix = 0`｜`Should Improve = 0`｜`Nice to Have = 0`｜建议正式封板 Stage 1 并进入 Stage 2**

---

## 一、终审结论摘要

在已全票闭环的 `MF-01/03/04/06/09`、`SI-01/03..08`、`NH-01`、`LA-01..LA-03` 保持零回归的前提下，本人对 Step 3R-2 外科修补的 **4 项残余 `Must Fix`（`MF-02 / MF-05 / MF-07 / MF-08`）**、**1 项顺手改进（`SI-02`）** 以及 `review-debate-r2.md` §五全部 5 项放行门槛完成了逐行代码审查与双侧（openEuler 22.03 aarch64 裸机 + 无网 `prologue-modeling:ubuntu24.04` `runc` 容器）独立对抗实证。

所有 4+1 项补丁均**语义健全（Sound）且完全闭环**，全部 5 项放行门槛 100% 实测通过，无新增逻辑脆弱点或回归。

---

## 二、4+1 外科修补项逐项实证核验

| 编号 | 语义定级 | 源码核验落点 | 独立对抗实证结果 |
| :--- | :---: | :--- | :--- |
| **`MF-02`** | **Sound** | `src/engine/core/graph/observation.cpp:41-54, 101-102`（`canonical_work_point` 封闭 schema + `canonical_utf8`）<br>`src/engine/core/graph/projection.cpp:314`（移除无 `work_point` Host 豁免）<br>`src/python/prologue/verification/core/source.py:221, 255-266, 275-281` | **子点 A**：裸机 `prologue project --evidence` 实测省略/`null` `work_point` 的双 Host span 保持 `[1, 1]`，伪造 `host_repeat` 被 `SourceEvidence` 硬拒（`invalid or missing native work point`）；Pass 1 同 span 无保护切片还原仍正常保持 `host_primitive`、`repeat_count=1`。<br>**子点 B**：保留 `mid.cut@order=10` 端口的伪造 `host_repeat` 被 `SourceEvidence` 硬拒（`coarsening crossed a retained native coordinate`）。<br>**子点 C**：`work_point.attributes.offset` 为 `-0.0` 与 `+0.0` 时，C++ 合并为 `repeat_count=2` 且 Python `SourceEvidence` 独立校验通过（双端完全对齐 Canonical Digest v2）。 |
| **`MF-05`** | **Sound** | `src/python/prologue/verification/core/graph_ids.py:1-29`<br>`src/python/prologue/verification/core/actions.py:16-35`<br>`src/python/prologue/verification/core/graph_contents.py:139-167`<br>`src/python/prologue/verification/structure/execution_inputs.py:44-63`<br>`src/engine/tools/commands.cpp:248`<br>`src/engine/core/graph/graph.cpp:246-357` | 裸机同时注入**数组整体反转 + 根作用域 `1→5` + 同级子作用域互换 `2↔3` + 稀疏资源 `20/10` + 互换端口事件 `100↔200`**：<br>- `prologue action-layouts` 顶层导出外部 scope ID 键 `"5"`（修复先前 `"1"` 遗漏）；<br>- 两图 `LayoutId` 完全一致（`f109b57c828d8aee...`），作用域按无 wire-ID 语义子树键稳定排为 `['act', 'alpha', 'beta']`，外部事件绑定精确置换为 `[10, 11, 200, 100]`；<br>- Python `GraphContents.snapshot(5, "g0")` 无 `IndexError` 且与基准快照 **0 差异**。 |
| **`MF-07`** | **Sound** | `src/python/prologue/host/runtime/docker.py:56-103`（`OwnedContainers.running()`、`stop()` 返回值、`finish_container()`） | 宿主机实测 `PredictionPeers.close()` 注入 `control.poll() == 125` + 容器仍在运行：精确观测到 `docker ps --format`（`timeout=5.0s`）→ `docker stop --time 7`（`timeout=12.0s`）→ `docker ps --all`（`timeout=5.0s`）→ `docker rm --force`（`timeout=5.0s`），保障完整 `5s + 2s` 终止宽限；对已正常退出容器（`running()` 为空）零额外 `stop` 等待。*（注：极微边界下若容器恰于 `finish_container` 调用瞬间退出且 attach 客户端尚未 flush 尾字节，`docker.py:58` 跳过 `OUTPUT_FLUSH`，属非阻塞 `Leave Alone`，正常退出与超时/取消主路径均安全。）* |
| **`MF-08`** | **Sound** | `src/engine/core/templates/entries.cpp:21-48, 227-243, 305-314`<br>`src/engine/core/graph/graph.cpp:246-357, 419-499`<br>`src/engine/tools/commands.cpp:215-263` | 裸机实测合法嵌套候选动作图（父 `1` + 子 `2` 标 `bindings.action=true`）：<br>- 单根提取按最近动作根切分，工作守恒不重计（父 `2` 项 + 子 `1` 项 = 总原生工作 `3` 项）；<br>- `nested_layout` 同时保留 `actions=[{action_slot:0, action_kind:"act"}, {action_slot:1, action_kind:"step", parent_action_slot:0}]`、各作用域与工作的最近 `owner_action_slot`（`0` vs `1`）及跨动作 `relations`；<br>- 改变运行期 `ActionId`（修改 `members`）时 `action_id` 变化而 `layout_id` 与 `nested_layout.layout_id` 均纹丝不动；<br>- 注入不可切分跨动作 `Control` 边被结构化拒绝（`code="invalid_reference"`, `pointer="/actions"`, 零输出残留）。 |
| **`SI-02`** | **Sound** | `src/python/prologue/host/runtime/native.py:60-111`（`_GroupProcess` + `os.waitid(P_PID, WEXITED\|WNOWAIT\|WNOHANG)` + `_group_children` + `reap_process_group`） | 宿主机实测组长提前退出、子进程忽略 `SIGTERM`：在 `proc.wait(timeout=2) == 0` 返回后，实时读 `/proc/<pid>/stat` 确证组长仍保持僵尸态 `) Z `（由内核锁定 PGID 防复用），随后在 `0.151s`（`grace=0.15s`）完成 `SIGKILL` 并将组长与孤儿子进程彻底回收，退出上下文后双 PID 均不存在。 |

---

## 三、构建、门禁、新双静态 ELF 与卫生独立复测

| 检查项 | 执行环境 | 独立实测结果 | 判定 |
| :--- | :--- | :--- | :---: |
| `ctest --show-only=json-v1` | `prologue-modeling:ubuntu24.04` (`runc`, `--network none`) | 精确 3 个套件（`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`），各注册 1 次 | **PASS** |
| `ctest --parallel 3 --output-on-failure` | 同上 | **3/3 PASS**，实测 **`1.610s`**（`< 2.0s`） | **PASS** |
| `python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage1` | 同上 | **rc=0**，实测 **`2.155s`**（`< 5.0s`） | **PASS** |
| `stage1_headers.hpp.includes` | 同上 | **14/14** 自研头独立审计，**`0`** `nlohmann` 泄露，**`0`** warning | **PASS** |
| `compile_commands.json` | 同上 | **51/51** C++ TU 全含五项告警；`service_model.cpp` 含 `-ffp-contract=off`；OpenSSL **0** | **PASS** |
| 双静态 AArch64 ELF 与 v3 收据核对 | openEuler 22.03 裸机 | `prologue`（`5,888,112 B`，`0555`，`749178b621f95946f393953e6a3129ecf84b4732cacadce3a69a30cd533d9362`）与 `prologue_local_graphs`（`5,516,176 B`，`0555`，`6a891469f2fe7c76ebfe4b5b36bc5c24ac996482f11459c82bf713cfa0a702e6`）：均 `0 PT_INTERP` / `0 DT_NEEDED` / 无动态段，`--version-json`（ABI `1`、契约 `2`、后缀 `9abe7f33...6cfe34`）与 `build-receipt.md` v3 及 `engine-manifest.json` 逐位一致 | **PASS** |
| 代码与仓库卫生 | openEuler 22.03 裸机 | `/root/.local/bin/ruff check --no-cache src example` 全绿；`HEAD == f296662384c4bc4ca3b12bb28bf26311c29310a2`；暂存区空；`git diff --check` 洁净；`src/`、`example/` 零 `__pycache__`/`*.pyc`；`build/clean-stage1/` 零残留 `.prologue-native-*`；零残留夹具容器；`0` NPU 卡时 | **PASS** |

---

## 四、最终裁定建议

- **遗留问题数**：`Must Fix = 0`、`Should Improve = 0`、`Nice to Have = 0`。
- **综合评级**：**`A`**（逻辑语义健全、边界约束闭环、无循环自证）。
- **结论**：同意 `review-debate-r2.md` §五全部 5 项门槛达标，建议汇总 `stages/stage-01/review-debate-r3.md` 呈交协调者签发 `verdict.md` 封板 Stage 1，并正式启动 Stage 2。
