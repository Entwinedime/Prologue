# Stage 1 Step 4 Round 2 三方交叉举证辩论报告（`reviewer-gemini-b`）

- **辩论员**：`reviewer-gemini-b`（语义健全度与验证检察官，`D5 / D6 / D7 / D9`）
- **交叉审阅对象**：`stages/stage-01/review-r1-gemini-a.md`（`A-MF-1..4`, `A-SI-1..3`, `A-NH-1`）、`stages/stage-01/review-r1-codex.md`（`RC-01..15`）及本方 `stages/stage-01/review-r1-gemini-b.md`（`GB-01..08`）
- **核验方式**：针对他方提出的每一项增量指控，全部对照 `global-blueprint.md` v2.1、`stages/stage-01/spec.md` 与 `f296662` 工作区真实源码逐行核查，并在宿主机 openEuler 22.03 与无网 `prologue-modeling:ubuntu24.04` 容器中实机运行最小反例复现，严格区分 **证实归并（Concur）**、**部分校准（Calibrate）** 与 **举证反驳（Refute）**。

---

## 一、对 `reviewer-gemini-a` 与 `reviewer-codex` 增量指控的逐条独立核实

| 来源编号 | 核实结论 | 独立实证与规范依据 | 建议最终归类 |
|---|---|---|---|
| `A-MF-1` + `GB-01` | **全票证实（Concur）** | 双方独立在容器内复现：`json.cpp:88–99` 借 `yyjson` 将 `0x0b, 0x0e, 0x0f, 0x1a–0x1f` 共 9 个控制字符转义为大写 `\u00XX`（如 `"\u000e"` C++ 得 `d63f...`、Python 得 `181b...`），直接违反 `global-blueprint.md:633`“小写 `\u00xx`”与双端比特一致契约。 | **`Must Fix`（`MF-S1-01`）** |
| `A-MF-2` + `GB-02` + `RC-01` | **核心证实 + 阶段边界校准（Concur & Calibrate）** | **核心证实**：`A-MF-2` 与 `GB-02` 实机复现 `projection.cpp:308–327` 在 `Host`（未保护 `boundary@15` 与受保护 `state@5`）及 `Stream`（`submission@15`）三组反例中均把半截 span 合并为 `repeat_count=2` 并遗留另一半为 `atomic`（合计 `repeat_count=3`，+50% 过计费且破坏左右对称），且 `SourceEvidence.validate_mapping()`（`source.py:232`）全部误判通过。<br>**对 `RC-01` 的边界校准**：赞同跨 span `*_repeat` 必须仅对完整原生 span 且具备可复核同有效释放证明成立；但 `spec.md:37` 明确将完整 `PrimitiveSignature` 留归 Stage 5，Stage 1 无需提前引入 Stage 5 签名表，亦无需破坏 `timeline.cpp:164–170` 对同流零延迟延续命令的合法建模。 | **`Must Fix`（`MF-S1-02`）** |
| `A-MF-3` | **独立复现证实（Concur）** | 实跑 `GraphContents(g1).snapshot(1, ...)` vs `GraphContents(g2).snapshot(1, ...)`（`repeat_count=1` vs `2`）：`GraphContents.differences` 返回 **`[]`**，`ActionBoundaries.work` 判 **`True`**（`graph_contents.py:344–352`、`action_order.py:50–56` 均漏 `repeat_count`）。结构验证对重复计数失真完全盲视。 | **`Must Fix`（`MF-S1-03`）** |
| `A-MF-4` + `GB-03` + `RC-08` | **三方全票证实（Concur）** | 三方独立实测证实 `timeline.cpp:39`、`commands.cpp:118`、`types.cpp:127`、`expression.cpp:58,70`（`INT64_MIN / -1` 与 `%`）、`work_features.cpp:25` 等抛出 `std::overflow_error`/`std::domain_error`，经 `main.cpp:26–28`、`local_graphs.cpp:144–146`、`serving.cpp:197–199` 全部错报为 `"code":"invalid_value"` 而非 `"overflow"`；`checked_duration.hpp` 缺统一 `checked_add` 且缺 `U=INT64_MAX-1, d=[1,1]` 实测。 | **`Must Fix`（`MF-S1-04`）** |
| `RC-03` | **三点全部实测证实（Concur）** | 独立在宿主机复现全部三处破口：① 稀疏事件 ID `10/11` 喂入 `GraphContents.boundary_event`（`graph_contents.py:244`）直接 **`IndexError: list index out of range`**；② `prologue action-layouts` 对 `events=[{id:10},{id:11}]` 输出 `event_bindings=[{'event_id':0,'event_slot':0},{'event_id':1,'event_slot':1}]`，把外部 wire ID 静默篡改成内部下标（`commands.cpp:225–226`）；③ 非串行资源上两个不可比端口 `pA`/`pB` 交换不透明 ID `(10,20) ↔ (20,10)` 后 `layout_id equal = False`（`ports` 从 `[('pA',0),('pB',1)]` 翻转为 `[('pB',0),('pA',1)]`），违背 `global-blueprint.md:656, 662` 拓扑平局语义锚点公理。 | **`Must Fix`（`MF-S1-05`）** |
| `RC-04` | **独立实测证实（Concur）** | 实跑 `prologue execute` 输入夹带已删旧字段 `work[0]["parts"] = [1, 2]` 与 `timing["parts_ns"] = [[5, 5]]`，命令以 **`rc = 0`** 正常发布 `rp.json`；且 `work_costs.cpp:255–285` 仅在 `points` 引用该定义时才校验 `repeat_count`。直接违背 `spec.md:42` 零双套格式与封闭解码要求。 | **`Must Fix`（`MF-S1-06`）** |
| `RC-09` | **独立实测证实 + 向量校准（Concur）** | 实测 `content_id(DigestDomain.MANIFEST, {})` 返回合法摘要 `baa7aa...`，违背 `global-blueprint.md:638`“manifest 域预映像必含 `kind`”。同步校准 `stage1.py:107`：`global-blueprint.md:903` 的错域负例应直接以 `sha256(b"prologue.manifest.v2:" + canonical_utf8(release))` 伪造错误 `release_id`，同时让双端 `content_id(MANIFEST, ...)` 强制校验声明的 `kind` 并新增缺 `kind` 负测。 | **`Must Fix`（`MF-S1-07`）** |
| `RC-06` + `GB-05` | **证实并升格（Concur & Upgrade）** | 同意将本方 R1 的 `GB-05` 与 `RC-06` 合并升格为 `Must Fix`：`production.py:141, 172` 在 `docker create` 前后两次调 `self.remaining()` 且三处父附着仅留 `+0.1s` 余量（容器宽限实测已需 `5.002s`）；`prediction.py:210–215` 在 `core` 超时/失败时直接跳过 `control` 等待并由 `close()` 立刻 `docker rm --force`；`docker.py:23, 30` 的 `docker ps`/`rm` 无任何 `timeout`。直接违背 `spec.md:63` 与 `global-blueprint.md:913`。 | **`Must Fix`（`MF-S1-08`）** |
| `RC-02` | **部分反驳 + 精准校准（Partial Refute）** | **① 明确反驳“布局 `identity.actions` 缺 `action_id`”**：`global-blueprint.md:656` 白纸黑字规定“`LayoutId` 的预映像包括具名 `action_slot/action_kind` 与父子关系，**排除实际运行的 `ActionId` 和本地 `EventId`**”。`commands.cpp:241–243` 将 `action_id` 放在外层信封而不放进 `layout.identity` 完全合规，若强行塞入将破坏 `LayoutId` 跨运行稳定性。<br>**② 校准 `state_slots` 声明权**：接收端 `execution_inputs.cpp:36–67` 已严格拒绝缺槽与只读槽写入（Sound）；但 `graph.cpp:359–384` 当前确实无法区分声明权限与访问动作（因 `CoarseGraph` 尚未携带 `state_slots` 声明列表）。建议在 `CoarseGraph` 支持可选 `state_slots` 声明，声明存在时 `action_layout()` 严禁从访问反推扩权，且不破坏现有 Stage 1 原生观测兼容。 | **`Should Improve`（`SI-S1-01`，若协调者要求同步验证生产端拒越权可窄修落地）** |
| `RC-05` + `GB-04` + `A-SI-1` | **部分反驳 + 精准归并（Partial Refute & Merge）** | **① 明确反驳“硬链接 + `0555` + `flock` 不可接受”**：该方案正是 `spec.md:62` 仲裁锁定的设计（兼顾零路径掉包、零 `pass_fds` 泄漏、清晰 `argv[0]`），无须推翻重写。<br>**② 证实并归并四项具体缺陷**：`native.py:32` `configure_binary(None)` 硬编码 `"prologue"` 致 `PROLOGUE_BUILD_RECEIPT` 下 `tool="prologue_local_graphs"` 实测崩溃（`GB-04`/`A-SI-1`）；`native.py:167–173` 未按收据逐字段核对 `--version-json`（`build` 仅判非空，`RC-05`）；`reap_process_group` 在 `wait()` 回收后仍发 `killpg`（`A-SI-1`）；宿主机 `/tmp` 为 `tmpfs` 触发每次 `EXDEV` 拷贝 5.8 MiB，优先同卷暂存可消除（`A-SI-1`）。 | **`Should Improve`（`SI-S1-02`，其中 `configure_binary(tool)` 与收据 `version` 核对建议本轮顺手闭合）** |
| `RC-07` | **部分反驳 + 窄点证实（Partial Refute）** | **① 反驳“在 Stage 1 为 C++ 新造完整 JSONL TraceReader”**：当前架构下 C++ 仅生产 trace，消费端是 Python `TraceReader`；C++ 读端 `execution_inputs.cpp:93–99` 已严格检验 `{"context_ref": i64}` 拒绝裸整数与越界，强造无业务调用者的 C++ trace 读端违背最小性。<br>**② 证实两处真实小缺口**：Python `TraceReader`（`verification/engine.py:76–96`）未封闭合法 `kind` 白名单（允许未知 `kind` 混入合法流）；且 `stage1.py:274` 的退休负例 `[first(id=0), retire(gen=0), graph_row(ref=1), end]` 实际引用了从未定义的 `id=1` 而非已退休的 `id=0`（测试断言偏弱）。 | **`Should Improve`（`SI-S1-03`，改动极小建议同批收口）** |
| `RC-10`, `RC-11`, `RC-12`, `A-SI-2`/`GB-06`, `A-SI-3` | **全部证实（Concur）** | ① `RC-10`：逐头独立 `-H` 审计替代聚合 PCH（防前头掩盖后头缺 include）；<br>② `A-SI-2` + `GB-06`：`CMakeLists.txt:97` 增加 `list(SORT engine_inputs)`，并增加 `PRE_LINK rm -f` 防 `chmod a-w` 阻塞增量重编；<br>③ `RC-12`：`README.md` 提供无网工具链直接可跑入口（无需手工建 `cli-bin/prologue-cli`）且 `self_check.py` 校验每套件恰好注册一次；<br>④ `RC-11`：补强 `F05` 具体保留边与 `serving_fixture` 独立断言；<br>⑤ `A-SI-3`：`Dockerfile` 补齐 `python3-scipy`/`python3-sympy`、清理 `verification/engine.py:195–198` 死方法 `ContextValues.declare`。 | **`Should Improve`（`SI-S1-04..07`）** |
| `RC-13`, `GB-07`, `A-NH-1` | **证实（Concur）** | 删除 `legacy/json_io.hpp:24` `JsonValue(const nlohmann::json &&)` 右值构造；`stage1_contracts_test` 可选 `-static -pthread` 便于裸机直接跑 `self-check`；记录 `core/legacy/` 退场与 Stage 5 `PrimitiveSignature` 接力备忘。 | **`Nice to Have`（`NH-S1-01..02`）** |
| `RC-14`, `RC-15`, `GB-08` | **证实（Concur）** | `prologue_contracts`/`prologue_graph` 零 `nlohmann` 隔离、自包含 SHA-256 与去 OpenSSL、`JsonDocument` 左值借用保护、1,516 组有限浮点与 `Fraction` 预言机 0 偏差、双端写一次原子发布、双 `-static` AArch64 ELF 裸机兼容、四向可达与单乘时长骨架均逻辑健全，保留勿动。 | **`Leave Alone`（`LA-S1-01..02`）** |

---

## 二、深层根因归并与最终四级分类建议

将三方所有已证实问题按深层根因归并，本方建议联合终裁采纳 **`Must Fix = 8` / `Should Improve = 7` / `Nice to Have = 2` / `Leave Alone = 2`**：

### Must Fix（8 项 · 阻断 Stage 1 封板，须全部修复并复测归零）
1. **`MF-S1-01`（跨语言控制字符转义分叉）**：`json.cpp:88–99` 放弃 `yyjson` 大写 `\u00XX`，实现严格 UTF-8 校验 + 小写 `\u00xx` 规范字符串写出，补 `0x01..0x1f` 全量双端对拍。
2. **`MF-S1-02`（粗化腰斩 span 虚增 `repeat_count` 与证据校验失明）**：`projection.cpp:272–327` 拆为两趟（先同 span 内部闭合，再仅对完整原生 span 执行 `*_repeat` 合并），`source.py:231–267` 校验 `*_repeat` 每段完整覆盖源 span 且无跨工作碎片，补 2A/2B/2C 反例回归。
3. **`MF-S1-03`（结构验证漏比对 `repeat_count`）**：`graph_contents.py:344–352` 与 `action_order.py:50–56` 纳入 `repeat_count`，补 `repeat_count` 篡改必报差异单测。
4. **`MF-S1-04`（受检 `int64` 溢出被错报为 `invalid_value`）**：`checked_duration.hpp` 补齐 `checked_add`/`checked_mul`，贯通 `timeline.cpp:39`、`commands.cpp:117`、`types.cpp:127`、`expression.cpp:58,70`（区分除零与 `INT64_MIN/-1` 溢出），入口边界显式映射 `std::overflow_error -> ErrorCode::overflow`，补 `U=INT64_MAX-1, d=[1,1]` 实测。
5. **`MF-S1-05`（稀疏不透明 ID 崩溃、外部绑定丢失与拓扑平局依赖 ID）**：`graph_contents.py` 与 `commands.cpp:225–226` 正确经显式 ID 映射并保留原始外部 `event_id`；`graph.cpp:240–329` 拓扑与事件槽平局改用稳定语义锚点（而非不透明 ID 大小），补稀疏重编号 + 不可比端口换号 `LayoutId` 不变回归。
6. **`MF-S1-06`（封闭 Schema 漏拦截 `parts`/`parts_ns` 与未引用定义坏计数）**：`graph.cpp:111`、`commands.cpp:126`、`library.cpp:174`、`work_costs.cpp:92–104` 拒绝已删字段 `parts`/`parts_ns` 与未知字段，读入即校验全部定义的 `repeat_count >= 1`。
7. **`MF-S1-07`（`DigestDomain::manifest` 缺必需 `kind` 校验）**：`json.cpp:287` 与 `io.py:195` 对 `MANIFEST` 域强校验声明 `kind`；`stage1.py:107` 改用原域前缀直接散列构造错域负例，并补 `MANIFEST` 缺 `kind` 负测。
8. **`MF-S1-08`（容器父截止早于 `5s` 宽限、`control` 宽限被跳过与清理无超时）**：`production.py:141,172` 锁定单一剩余预算快照，三处容器父截止严格留出充足宽限缓冲（`soft + 6.0s`），`prediction.py:210–244` 保障 `control` 优雅收束窗口，`docker.py:23,30` 为 `docker ps`/`rm` 加有界超时。

### Should Improve（7 项 · 逻辑脆弱与工程卫生，建议同轮顺手闭合）
- **`SI-S1-01`（`RC-02` 校准版）**：`CoarseGraph` 支持可选 `state_slots` 声明并在 `action_layout()` 校验访问权限而非无条件从访问合成（保留外层 `action_id` 与 `LayoutId` 预映像分离的正确设计）。
- **`SI-S1-02`（`GB-04` + `A-SI-1` + `RC-05` 校准版）**：`configure_binary(value=None, *, tool="prologue")` 修复 `PROLOGUE_BUILD_RECEIPT` 下 `prologue_local_graphs` 失败；收据存在时逐字段核对 `--version-json`（含 `build`）；修复 `reap_process_group` 在 `wait()` 后仍 `killpg`；优先同卷槽位避免跨 `/tmp` 每次复制 5.8 MiB（维持 `spec.md:62` 硬链接防掉包设计）。
- **`SI-S1-03`（`RC-07` 校准版）**：封闭 Python `TraceReader` 合法 `kind` 白名单，修正 `stage1.py:274` 退休负例使其真正引用已退休 `id=0`（不在 Stage 1 强造无调用者的 C++ JSONL trace 读端）。
- **`SI-S1-04`（`A-SI-2` + `GB-06`）**：`CMakeLists.txt:97` 增加 `list(SORT engine_inputs)`，并增加 `PRE_LINK rm -f` 防 `chmod a-w` 阻塞增量编译。
- **`SI-S1-05`（`RC-10`）**：`header_audit.cmake` 对 14 个 `contracts/` 与 `graph/` 头文件逐一独立编译审计（防聚合 PCH 掩盖缺失 include）。
- **`SI-S1-06`（`RC-12` + `RC-11`）**：`README.md` 给出离线工具链可直接执行的 `self-check` 命令、`self_check.py` 校验每套件恰好注册 1 次；补强 `F05` 与 `serving_fixture` 独立断言。
- **`SI-S1-07`（`A-SI-3`）**：`docker/images/modeling/Dockerfile` 补齐 `python3-scipy`/`python3-sympy`，清理 `verification/engine.py:195–198` 遗留死方法 `ContextValues.declare`。

### Nice to Have（2 项）
- **`NH-S1-01`（`RC-13`）**：删除 `core/legacy/json_io.hpp:24` `JsonValue(const nlohmann::json &&)` 右值构造。
- **`NH-S1-02`（`GB-07` + `A-NH-1`）**：可选为 `stage1_contracts_test` 启用 `-static -pthread` 使裸机 openEuler 直接可跑 `self-check`；坚持 Stage 2/3/5 按序退场 `core/legacy/` 并在 Stage 5 接入 `PrimitiveSignature` 跨 span 校验。

### Leave Alone（2 项）
- **`LA-S1-01`（`RC-14` + `GB-08`）**：保持净室 CMake 目标隔离、自包含 SHA-256、`JsonDocument` 左值借用与 1,516 组 `Fraction` 对拍通过的浮点规范化及原子发布核心。
- **`LA-S1-02`（`RC-15` + `GB-08`）**：保持四向 `visible_reachability`、`ProtectedCuts` 推导框架、时长单乘链及双 `-static` AArch64 便携 ELF 架构。

---

## 三、复审放行条件建议

请 `builder-codex` 在修复上述 8 项 `Must Fix`（并按需纳入 `SI-S1-01..07`）后，在无网 `prologue-modeling:ubuntu24.04` 容器重跑零警告 Release 编译、`ctest --parallel 3`（`<2.0s`）、`prologue-cli self-check`（`<5.0s`），并在 openEuler 22.03 宿主机重跑双 `-static` ELF `readelf`/SHA-256 核对、裸机烟测与 Ruff/导入检查，更新 `stages/stage-01/build-receipt.md` 后送三方复审。
