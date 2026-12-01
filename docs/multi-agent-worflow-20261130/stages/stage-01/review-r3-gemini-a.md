# Stage 1 Step 4R-2 最终聚焦盲审报告 · `reviewer-gemini-a`（原理与最小性检察官）

- **审查员**：`reviewer-gemini-a`（模型锁定 `gemini-4-neon-xhigh`，严格只读盲审，撰写前未阅读任何同行 `review-r3-*.md`）
- **审查基准**：`stages/stage-01/rulings-r2.md`、`stages/stage-01/review-debate-r2.md` §五（5 项放行门槛）、`stages/stage-01/build-receipt.md`（v3）、Step 3R-2 外科 diff 及 `build/clean-stage1/` 最新双静态 ELF
- **终审结论**：**`A` 级 · 通过（`Must Fix = 0`，`Should Improve = 0`）**，建议汇总 `review-debate-r3.md` 后由 `@coordinator` 签发 `verdict.md` 封板 Stage 1 并进入 Stage 2。

---

## 一、4+1 外科补丁逐项穿透核验（源码 + 裸机独立实测）

| 门控 | 源码落点与原理/最小性核验 | openEuler 22.03 裸机独立反例实测 | 结论 |
| :--- | :--- | :--- | :---: |
| **`MF-02`** | `observation.cpp:41-54,101-102` 校验具型 `work_point`、补齐默认 `attributes={}` 并规范化存储 `canonical_utf8`；`projection.cpp:314` 移除 `host \|\|` 特例豁免（`left.work_point && left.work_point == right.work_point`），Pass 1 同 span 还原保持 `repeat_count=1`；`source.py:221,255-281` 在合成删点前先截取 `retained = set(coordinates)`，禁止任何 `rule != "atomic"` 的内部接缝命中 `retained`，双端统一用 `canonical_utf8` 比对 `work_point` | ① 两段省略或显式 `null` `work_point` 的 Host span 均保持 `2` 项独立工作（`repeat_count=1`）并通过 `SourceEvidence`；② 伪造 `host_repeat` 跨越保留保护端口 `mid.cut@order=10` 被 `SourceEvidence` 硬拒（`coarsening crossed a retained native coordinate`）；③ `attributes.offset = -0.0` vs `+0.0` 在 C++ 合并为 `repeat_count=2` 且通过 Python `SourceEvidence` 独立重验 | **CLOSED** |
| **`MF-05`** | `graph.hpp:106,122`、`graph.cpp:79,246-357` 保存 `external_scope_ids_`，`action_layout()` 先基于与 wire ID 无关的 `scope_semantics` 与上下游 DAG 哈希排序事件，再自底向上按 `(scope_semantics, subtree_hash)` 排同级子作用域后才派发 `scope_ids`；`commands.cpp:248` 顶层键导出 `input_scope_id(entry.scope)`；Python 新增极简 `graph_ids.py`（29 行），`actions.py`、`graph_contents.py`、`action_order.py`、`source.py`、`execution_inputs.py` 全面按显式外部 ID 索引，且 `GraphContents.paths()` 同样按语义子树哈希排序同级子作用域 | 同步施加数组全反序（`resources`/`scopes`/`events`/`edges`）+ 稀疏根 `scope 1→5` + 同级异 `site` 子作用域互换 `2↔3`（`alpha`/`beta`）+ 稀疏资源 `{20,10}` + 并发端口互换 `100↔200`：`action-layouts` 顶层导出键精确为 `"5"`、`layout_id` 与 `identity` 逐字节相等、Python `GraphContents.snapshot(5, ...)` 与 `CausalIndex.signature(ActionBoundaries(..., 5))` 均为 **0 差异** | **CLOSED** |
| **`MF-07`** | `docker.py:56-65,78-115` 新增受 `COMMAND_TIMEOUT=5s` 约束的 `OwnedContainers.running()`（`docker ps --format "{{.Names}}"`，不含 `--all`），`OwnedContainers.stop()` 仅对真实运行中容器执行 `docker stop --time 7`（`timeout = 12s`），`finish_container()` 不再以本地 `attach` 进程存活代理远端容器态，已退出容器零额外等待 | 对真实 `PredictionPeers.close()` 注入 `attach rc=125` + 运行中容器，实测精确触发 `docker ps (5s) -> docker stop --time 7 (12s) -> docker ps --all (5s) -> docker rm --force (5s)` 完整宽限序列 | **CLOSED** |
| **`MF-08`** | `entries.{hpp,cpp}` 构造 `EntryExtraction(source, action_roots)`：单动作切分（`combined_==false`）在最近嵌套候选动作边界截断防工作双计，无法合法切分的跨动作依赖以结构化 `DiagnosticError(ErrorCode::invalid_reference, "/actions", ...)` 拒绝；`graph.cpp:246-258,341-357,419-449` 支持 `action_layout(action_roots)` 为多动作切面分配最近外层 `owner_action_slot` 与 `parent_action_slot`（`LayoutId` 继续排除运行期 `ActionId`）；`commands.cpp:248-260` 同步发布切分后单动作布局与 `nested_layout`；`execution_inputs.py:46-55` 按 `source.action_owner(...)` 核验每项原生工作精确归属一次 | 裸机输入父动作 `1` + 嵌套子候选 `2`（`bindings.action=true`）：`action-layouts` 输出 `{"1", "2"}`，单动作工作总数精确守恒（`3 == len(graph["work"])`），`nested_layout.identity.actions` 精确记录 `slot 0 (act)` 与 `slot 1 (sub_act, parent_action_slot=0)`、工作归属覆盖 `{0, 1}` 且 `identity` 不含 `action_id`；注入不可切分跨动作 `control` 边以 `code="invalid_reference", pointer="/actions"` 拒绝且零落盘 | **CLOSED** |
| **`SI-02`** | `native.py:60-111` 引入最小 `_GroupProcess(subprocess.Popen)` 覆写 `poll()`/`_wait()` 使用 `os.waitid(P_PID, pid, WEXITED \| WNOWAIT \| WNOHANG)` 保持已退组长为僵尸态以锁定内核 PGID，直至 `reap_process_group()` 发完最终组信号后再 `os.waitpid(pid, 0)` 彻底回收 | 裸机实测组长早退 + 顽固子进程（`grace=0.15s`）：`p.wait()` 返回 `0` 后 `/proc/<leader>/stat` 仍为僵尸态 `") Z "`，退出上下文后组长与子进程双双彻底消失 | **CLOSED** |

---

## 二、构建、双静态 ELF、计时门与卫生独立复核（`review-debate-r2.md` §五第 5 项）

- **离线容器门（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）**：
  - `ctest --show-only=json-v1`：精确 `['stage1_codec_digest', 'stage1_graph_trace', 'stage1_native_runner']` 各注册 1 次。
  - `ctest --parallel 3 --output-on-failure`：**3/3 Passed**，CTest `1.66 s` / 墙钟 **`1.690 s`**（`< 2.0 s`）。
  - `python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage1`：**3/3 Passed**，墙钟 **`2.153 s`**（`< 5.0 s`）。
  - `build/clean-stage1/stage1_headers.hpp.includes`：**14/14** 独立公开头 `-fsyntax-only -H` 全绿，零 `nlohmann/`、零 `warning:`。
- **openEuler 22.03 LTS AArch64 裸机核验（与 `build-receipt.md` v3 逐位一致）**：
  - `build/clean-stage1/prologue`：`mode=0555`，`5,888,112` B，SHA-256 `749178b621f95946f393953e6a3129ecf84b4732cacadce3a69a30cd533d9362`，静态 AArch64 ELF（0 `PT_INTERP` / 0 `DT_NEEDED` / 0 `libcrypto`/`libstdc++.so`/`libgcc_s.so`）。
  - `build/clean-stage1/prologue_local_graphs`：`mode=0555`，`5,516,176` B，SHA-256 `6a891469f2fe7c76ebfe4b5b36bc5c24ac996482f11459c82bf713cfa0a702e6`，静态 AArch64 ELF。
  - 双 `--version-json`：`abi_revision=1`、`contract_revision=2`、`build="Linux-aarch64-GNU-13.3.0-Release-9abe7f33acebcd317906f31f0057ca8fe10f9d58cc3241dd0913a6a7086cfe34"`。
- **代码与仓库卫生**：`/root/.local/bin/ruff check --no-cache src example`（`All checks passed!`）、`git --no-optional-locks diff --check`（exit 0）、`HEAD == f296662384c4bc4ca3b12bb28bf26311c29310a2`（0 提交）、`src/` 与 `example/` 零 `__pycache__`/`.pyc`、`0` NPU 卡秒、`.personal/` 与 `docs/note.md` 零触碰。

---

## 三、原理与最小性终评

Step 3R-2 补丁严格控制在裁决范围内，未触动已关闭的 5 项 `MF` 与 7 项 `SI`，未引入 Stage 2 嵌套模板引擎膨胀或特例补丁；`canonical_utf8` 单真源比较、无 wire-ID 语义排序、有界 `OwnedContainers.running()`、最近动作根切分 + `nested_layout` 与 `WNOWAIT` 组长占位均简洁自洽。

- **残余 `Must Fix`**：**0**
- **残余 `Should Improve`**：**0**
- **终审评级**：**`A`** — 推荐封板 Stage 1，进入 Stage 2。
