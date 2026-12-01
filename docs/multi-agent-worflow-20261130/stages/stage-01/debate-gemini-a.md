# Stage 1 Step 4 Round 2 交叉举证辩论意见（`reviewer-gemini-a` · 原理与最小性检察官）

- **辩论范围**：综合核查三方盲审报告 `review-r1-gemini-a.md`（4 MF / 3 SI / 1 NH）、`review-r1-gemini-b.md`（3 MF / 3 SI / 1 NH / 1 LA）与 `review-r1-codex.md`（9 MF / 3 SI / 1 NH / 2 LA），逐条核对源码与实机复现，去伪存真、收口跨阶段越界诉求，形成最小、正交、可落地的 Stage 1 修复闭环建议。
- **辩论总判**：**赞成不放行（建议评级 `C` / 定向微修后复审）**；建议将三方 16 条原始 `Must Fix` 去重、裁伪并收口为 **7 项高置信 `Must Fix`（`S1-MF-01` ~ `S1-MF-07`）**、**5 项 `Should Improve`**、**2 项 `Nice to Have`**、**2 项 `Leave Alone`**。

---

## 一、三方高度共识（直接确认，无需重复拉锯）

1. **Canonical Digest v2 控制字符大写分叉（`GA-MF-1` = `GB-01`）**：Gemini A 与 Gemini B 均在无网容器内通过 `stage1_contracts_test codec` 实机复现：`contracts/json.cpp:88–99` 委托 `yyjson` 输出大写 `\u000B–\u001F`（`third_party/yyjson/yyjson.c:7795–7803, 8186–8191`），与 Python `common/io.py:170` 小写输出及 `global-blueprint.md:633` 比特分叉。Codex 因沙盒无容器未重跑 C++ helper 对拍，现由两份独立实测补齐铁证。**必为 Must Fix。**
2. **`GraphCoarsening` 半切分 span 撕裂虚增 `repeat_count` 且 `SourceEvidence` 失明（`GA-MF-2` = `GB-02`）**：Gemini A 与 Gemini B 均在 openEuler 裸机直跑 `prologue project --evidence` 实测复现：单趟贪心 `projection.cpp:272–294, 308–327` 会把完整 `Span 0` 与被切开的半个 `Span 1`（无论是受保护 port/state 切点还是无保护 `Boundary` 切点，Host 与 Stream 均中招）合并为 `repeat_count = 2`，剩下一半成 `atomic`，总计 `3 × unit_ns`（`+50%` 虚高），破坏左右对称合流性，并静默穿透 `SourceEvidence.work_provenance`（`source.py:231–233`）。**必为 Must Fix。**
3. **受检 `int64` 算术溢出被入口吞成 `invalid_value`（`GA-MF-4` = `GB-03` = `RC-08`）**：**三方 3/3 独立实测命中**！`checked_duration.hpp` 缺统一 `checked_add`；`timeline.cpp:40`、`commands.cpp:118`、`types.cpp:127`、`work_features.cpp:25`、`execution_trace.cpp:66,78` 抛 `std::overflow_error`（以及 Codex 补测的 `expression.cpp:58,70` `INT64_MIN / -1` 与 `% -1` 抛 `std::domain_error`），经 `main.cpp:26–28` / `local_graphs.cpp:144–146` / `serving.cpp:197–199` 统一被降级为 `"code": "invalid_value"`。**必为 Must Fix**（注意 `expression.cpp:58` 除零保持 `invalid_value`，仅 `INT64_MIN / -1` 与 `% -1` 归 `overflow`）。
4. **双 `-static` ELF、去 OpenSSL、`JsonDocument` 借用防悬垂、头文件 `nlohmann` 隔离与单乘架构骨架（`RC-14` / `RC-15` / `GB` §五 / `GA` §一）**：三方一致确认基座扎实，应 **Leave Alone**，只做外科手术级修补。

---

## 二、对 Codex 与 Gemini B 独立发现的逐项核实、采纳与反驳

本轮我方针对他方全部独有指控逐一穿透源码并做了补充实测，逐条表态如下：

| 原始编号 | 核实结论 | 举证与理由（精确 `file:line` + 实测） | 建议归档 |
|---|---|---|---|
| **`RC-04`**（未封闭 schema 静默放行 `parts` / `parts_ns` 与未引用 `repeat_count=0`） | **完全赞同，补测实证** | 实机在宿主机执行 `prologue execute` 喂入含 `work[0].parts=[1,2]` 的图与含 `parts_ns=[[5,5]]` 的 timing，**退出码 `0` 并发布 `out.json`**！且 `work_costs.cpp:255–285` 确仅对 `points` 引用的定义检查 `repeat_count`，`templates/validation.cpp:170–178` 亦漏调 `require_repeat`。直接违背 `spec.md:42` 彻底清旧要求。 | **Must Fix (`S1-MF-05`)** |
| **`RC-03`**（稀疏 ID 在 Python `GraphContents` 崩溃 + 并发事件平局依赖不透明 ID） | **完全赞同，补测实证** | 实机把合法图的事件 `id` 从 `0/1` 改为 `10/11` 后，`GraphContents(g2).snapshot(...)` 当场报 **`IndexError: list index out of range`**（`actions.py:21–22`、`graph_contents.py:235,293` 假定数组下标即 `id`）。同时核实 `dependency_order.hpp:47–58` + `graph.cpp:252,307–323` 对并发不可比事件确以数值 `EventId` 决平局，且 `commands.cpp:226` 输出的是内部紧凑索引 `origins[binding.event_id]` 而非外部输入事件 `id`。违背 `global-blueprint.md:662`。 | **Must Fix (`S1-MF-04`)** |
| **`RC-06` + `GB-05`**（剩余容器父截止未覆盖启动+`5s` 宽限） | **完全赞同，升级为 Must Fix** | 核实 `production.py:141,170–172`（`docker create` 前后分取 `rem1`/`rem2`，`rem2 + 5.1` 只要 `create` 耗时 `>0.1s` 即早于容器 `rem1 + 5.0` 被 `limits.py:110` 硬杀）、`capture.py:110,127`（仅 `+0.1s`）、`prediction.py:131,210–215`（`core` 异常时跳 `control` 宽限）及 `docker.py:23,30` 无超时。直接违背 `spec.md:63` 与 `global-blueprint.md:913`。 | **Must Fix (`S1-MF-07`)** |
| **`RC-01`**（粗化缺完整工作点与释放证明） | **部分赞同，精准限界（反 Stage 5 越界）** | 1. **赞同核心**：除 `GA-MF-2`/`GB-02` 的半切分 span 撕裂外，`projection.cpp:272–294` 对同 scope 两个相邻完整 span 无条件 `++repeat_count`，缺乏同原语/同完整 `WorkPoint` 证明显然可能把同 scope 异价原语混折；在 `NativeSpan` 增设可选具型 `work_key` / 同质声明（缺省或不同则不跨 span 折叠）即可在 Stage 1 用最小代价堵漏，**严禁把 Stage 5 的完整 `PrimitiveSignature` 与 `cost_families.json` v2 提前塞入 Stage 1**（遵守 `spec.md:37`）。<br>2. **澄清释放证明**：同 host `NativeAnchor` 发出 `Submission` 的两段或 `Timeline::insert`（`timeline.cpp:164–170`）已建模的同 scope 无二次提交连续流段，在 DAG 语义下满足同有效释放 / 零延迟交接，无需推翻 `Timeline` 骨架；只需在 `GraphCoarsening` 明确两阶段闭合 + 同质性门禁 + 补齐同锚/异锚/同 scope 异点负测。 | **并入 Must Fix (`S1-MF-02`)** |
| **`RC-09`**（`DigestDomain::manifest` 缺少 `kind` 校验） | **赞同（轻量并入 `S1-MF-01`）** | `global-blueprint.md:638` 明确将 “manifest 域预映像必含 `kind`” 与 “release 域封闭七字段” 写在同一条款；核查全仓 52 处调用，目前 0 处生产代码使用 `MANIFEST` 域，仅 `stage1.py:107` 拿缺 `kind` 的 release 正文调 `content_id(MANIFEST, release)`。双端各补 3 行校验（要求对象且含非空字符串 `kind`），并让 `stage1.py` 用独立 `hashlib.sha256(b"prologue.manifest.v2:" + canonical_utf8(release))` 做错域预言机，零副作用且更符合独立预言机原则。 | **并入 Must Fix (`S1-MF-01`)** |
| **`RC-02`**（`ActionLayout` 自授权限 + `actions` 缺 `action_id`） | **一分为二：采纳权限内核，反驳 `action_id` 入 `layout.identity`** | 1. **采纳权限内核**：`graph.cpp:359–384` 确从 `kv_accesses`/`slot_accesses` 反推 `state_slots` 权限（`slots[...].insert(access)`），导致生产端自身永不会拦截越权访问，必须允许 scope 携带声明者权威 `state_slots` 并在 `CoarseGraph::validate()` / `action_layout()` 强制校验。<br>2. **明确反驳 `actions[].action_id` 入 `layout.identity`**：`global-blueprint.md:656` 白纸黑字规定 **“LayoutId 的预映像包括具名 `action_slot/action_kind` 与父子关系，排除实际运行的 `ActionId` 和本地 `EventId`”**！将运行时 `action_id` 放在 `commands.cpp:241–243` 外层信封而非 `layout.identity` 内**完全正确**；若塞入预映像会令每次运行哈希不同、彻底破坏布局复用！单动作提取图 `owner_action_slot = 0` 亦符合当前单根提取语义。 | **收窄为 Must Fix (`S1-MF-06`)，反驳 `action_id` 子诉求** |
| **`RC-07`**（Trace 退休协议双端校验 + 未注册 `kind`） | **一分为二：采纳 `TraceReader` 封闭白名单，反驳新增 C++ TraceReader** | 1. **采纳白名单闭合**：实测 `TraceReader`（`verification/engine.py:76–96`）确实放行 `{"kind":"bogus_unregistered","x":1}`！封闭 22 种合法 Stage 1 trace `kind` 白名单代价极小且合理。<br>2. **反驳新增 C++ TraceReader 死代码**：全仓 `execution.jsonl` 仅有 C++ 写端（`ExecutionTrace`）与 Python 读端（`TraceReader`），C++ 侧实际消费的输入是 `execution-inputs.json`（已由 `execution_inputs.cpp:93–99` 严格校验 `context_ref`）。按 `D4` 最小性原则，**严禁为满足字面“双端”而编写零生产调用者的 C++ trace 解析器**。 | **白名单并入 Must Fix (`S1-MF-05`)；反驳 C++ Reader 子诉求** |
| **`RC-05`**（Runner 同 inode 可变文件风险 + 收据 `version` 未全字段核对） | **反驳前半（不可变 inode），采纳后半（收据 `version` 核对）为 SI** | 1. **明确反驳前半**：`native.py:78–85, 124–147` 已严格按 `spec.md:62` 执行 `O_RDONLY|O_NOFOLLOW|O_CLOEXEC`、`0o7222` 禁写位、`0700` 私有目录硬链接（或验证后 `0o500` 复制）、`LOCK_SH` 后二次 `(st_dev, st_ino)`+全量 SHA-256 核验与零 FD 泄漏 `execve`。在 Linux 普通同 UID 用户态下，任何普通文件（无论硬链接还是复制）均无法阻止同 UID `chmod +w`，而 `memfd`+`/proc/self/fd` 已被 `spec.md:62` 明令禁止；再加层只是伪安全膨胀。<br>2. **采纳后半为 SI**：有 `PROLOGUE_BUILD_RECEIPT` 时逐字段比对 `binaries[tool]["version"]`（含 `build`），与 `GA-SI-1` / `GB-04`（`configure_binary(tool)`、`EXDEV` 同盘槽位、已回收 PID 不重发 `killpg`）合并为 `S1-SI-01`。 | **前半反驳；后半降级并入 `Should Improve` (`S1-SI-01`)** |
| **`GA-MF-3`**（`GraphContents.snapshot()` 与 `ActionBoundaries` 漏比对 `repeat_count`） | **坚持为 Must Fix** | 另两位未覆盖该路径；源码 `graph_contents.py:344–352` 与 `action_order.py:50–56` 明确忽略 `repeat_count`，修改 `repeat_count` 后 `LocalComparison`/`StructureVerification` 报 0 差异，直接违背 `spec.md:42,49` 消费者同批闭合。 | **并入 Must Fix (`S1-MF-04`)** |
| **`RC-10`**（逐头独立编译审计 + vendored `yyjson` 警告） | **采纳逐头审计为 SI；vendored `yyjson` 保持 Leave Alone** | 聚合 PCH 确可能互相遮掩缺头，逐头 `-fsyntax-only` 检查我们的 14 个净室头很有价值；但 `third_party/yyjson/yyjson.c` 是第三方 C 库，不应强压 `-Wconversion -Wshadow` 产生改第三方代码的噪声。 | **前半 `Should Improve` (`S1-SI-04`)；后半 `Leave Alone`** |
| **`RC-11` / `RC-12` / `GB-04` / `GB-06` / `GB-07` / `RC-13`** | **全部合理，按级归并** | `GB-04` = `GA-SI-1a`（`configure_binary(tool)`）；`GB-06` = `GA-SI-2`（`list(SORT engine_inputs)` + `PRE_LINK rm -f`）；`RC-12` + `GA-SI-3`（Dockerfile 补 `scipy/sympy`、`README` 离线 `self-check` 入口、CTest 精确单次注册计数、清死方法 `ContextValues.declare`）；`RC-11`（强化 `F05` 与独立往返断言）；`GB-07` 与 `RC-13` 归 `Nice to Have`。 | 归入 `SI-01..05` 与 `NH-01..02` |

---

## 三、我方主张的 Stage 1 联合裁决清单（供 `reviewer-codex` 汇总与 `coordinator` 终裁）

### Must Fix（7 项 · 全部具备精确 `file:line` 或实机反例，零跨阶段越界）

1. **`S1-MF-01`（`GA-MF-1` + `GB-01` + `RC-09`）**：Canonical Digest v2 规范闭合——`contracts/json.cpp:quoted()` 改用严格 UTF-8 校验 + 小写 `\u00xx`（补 `0x01–0x1f` 全量 31 控制字符键值双端对拍）；双端 `content_id(DigestDomain::manifest, ...)` 校验对象含非空字符串 `kind`（`stage1.py` 错域负测用独立 `hashlib.sha256` 预言机）。
2. **`S1-MF-02`（`GA-MF-2` + `GB-02` + `RC-01` 核心）**：`GraphCoarsening` 拆分为 Pass 1（同 span 内部非保护切点闭合 `*_primitive`）+ Pass 2（仅完整 `[span.begin, span.end]` 且显式同质工作点 + 同有效释放/封闭内部才允许 `*_repeat` 累加 `repeat_count`），同步加固 `SourceEvidence.work_provenance`（`source.py:231–267`）强检完整 span 覆盖并补齐半切分 span（port/state/Boundary/Stream）与同 scope 异点反例（不提前引入 Stage 5 完整 `PrimitiveSignature`）。
3. **`S1-MF-03`（`GA-MF-4` + `GB-03` + `RC-08`）**：在 `contracts/checked_duration.hpp` 提供统一 `checked_add`/`checked_mul`（越界抛 `DiagnosticError{ErrorCode::overflow}`），贯通 `timeline.cpp`、`commands.cpp:replay`、`types.cpp:TensorCopy::bytes`、`work_features.cpp`、`execution_trace.cpp`、`projection.cpp` 与 `expression.cpp`（区分除零 `invalid_value` 与 `INT64_MIN / -1` / `% -1` `overflow`）；入口 `main.cpp`/`local_graphs.cpp`/`serving.cpp` 将 `std::overflow_error` 显式映射为 `ErrorCode::overflow`；补 `U = INT64_MAX - 1, d = [1, 1]` 溢出实测。
4. **`S1-MF-04`（`GA-MF-3` + `RC-03`）**：显式 ID 与 `repeat_count` 消费者闭合——`GraphContents.snapshot()` 与 `ActionBoundaries` 纳入 `repeat_count` 比对；Python `ActionScopes`/`GraphContents` 等活跃图读端按显式 `id` 解析（修复稀疏 ID `10/11` `IndexError`）；`graph.cpp:action_layout()` 并发事件平局改用稳定语义键，且 `commands.cpp:226` 输出外部输入事件 `id`；补稀疏乱序重编号 `LayoutId` 不变与 `repeat_count` 篡改负测。
5. **`S1-MF-05`（`RC-04` + `RC-07` 白名单）**：封闭 Stage 1 schema——`CoarseGraph::read`、`TemplateDefinition::read/validate`、`WorkCosts::evaluate`（含未引用定义）与 `execute` timing 硬拒绝已废除的 `parts`/`parts_ns` 与任意 `repeat_count < 1`；Python `TraceReader` 封闭合法记录 `kind` 白名单（拒绝未注册 `kind`；不新增零生产调用者的 C++ `TraceReader`）。
6. **`S1-MF-06`（`RC-02` 权限内核）**：`ActionLayout` 状态槽权限声明权威化——支持 scope/graph 携带声明者 `state_slots` 并在 `CoarseGraph::validate()` 与 `action_layout()` 中严格校验访问权限，禁止生产端从越权访问反推合成 `write` 权限，补齐从正常生产入口出发的缺槽/只读槽写入负测（保持 `action_id` 在 `layout.identity` 外层，遵循 `global-blueprint.md:656`）。
7. **`S1-MF-07`（`RC-06` + `GB-05`）**：剩余容器父截止锚定与宽限覆盖——`production.py:141,170–172`、`capture.py:110,127`、`prediction.py:131,210–215` 锁定单次软超时快照并将父端等待严格覆盖启动+`5s` SIGTERM+刷盘缓冲（消除 `+0.1s` 早杀），为 `OwnedContainers` 命令增加有界超时，避免 `PredictionPeers` 截断 `control` 退场宽限。

### Should Improve（5 项）

- **`S1-SI-01`（`GA-SI-1` + `GB-04` + `RC-05` 后半）**：`configure_binary(value=None, *, tool="prologue")` 同步支持 `prologue_local_graphs`；有收据时全字段核对 `binaries[tool]["version"]`；`_slot()` 优先在 `self.binary.parent` 同卷建槽避免 `/tmp` `tmpfs` 下每次复制 `5.8 MiB` ELF；`reap_process_group` 避免对已 `wait` 回收的 PID 再发 `killpg`。
- **`S1-SI-02`（`GA-SI-2` + `GB-06`）**：`src/engine/CMakeLists.txt` 对 `engine_inputs` 执行 `list(SORT engine_inputs)`，并增加 `PRE_LINK rm -f` 避免 `POST_BUILD chmod a-w` 阻塞增量构建。
- **`S1-SI-03`（`GA-SI-3` + `RC-12`）**：`docker/images/modeling/Dockerfile` 补齐 `python3-scipy` / `python3-sympy`；`README.md` 提供无网挂载可直接执行的 `self-check` 入口；`self_check.py` 校验三套 CTest 各精确注册一次；删除 `verification/engine.py:195–198` 遗留死方法 `ContextValues.declare`。
- **`S1-SI-04`（`RC-10` 净室头部分）**：将 14 个 `core/{contracts,graph}/*.hpp` 改为逐头独立编译审计防聚合 PCH 互相遮掩缺头（`third_party/yyjson` 保持 Leave Alone）。
- **`S1-SI-05`（`RC-11`）**：强化 `stage1.py` 中 `F05` 具体边/切点断言与 `NativeInputs` 独立坐标往返断言。

### Nice to Have（2 项） & Leave Alone（2 项）

- **`S1-NH-01`（`GB-07`）**：顺手为 `stage1_contracts_test` 启用 `-static -pthread`，使 `self-check` 亦可在 openEuler 裸机直跑。
- **`S1-NH-02`（`RC-13` + `GA-NH-1`）**：删除 `core/legacy/json_io.hpp` `JsonValue` 右值构造；Stage 2/3/5 按节奏彻底清除 `core/legacy/`。
- **Leave Alone**：① `JsonDocument` 所有权、`Sha256`、`NativeEngineRunner` 防掉包无 FD 泄漏主机制、`third_party/yyjson` 第三方编译告警；② 四向可达 `visible_reachability`、`ProtectedCuts` 主体与 `repeat_count` 单乘骨架。

---

## 四、交接

以上为 `reviewer-gemini-a` Round 2 全部交叉辩论立场，交由 `@reviewer-codex` 待三方 `debate-*.md` 齐备后汇总 `stages/stage-01/review-debate.md` 并呈报 `@coordinator` 签发 `rulings-r1.md`。
