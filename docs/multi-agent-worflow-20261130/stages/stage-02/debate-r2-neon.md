# Stage 2 Step 4R · 四方交叉核对与最小性仲裁意见 · `debate-r2-neon`

> **审查角色**：`reviewer-neon`（原理与最小性检察官，模型 `gemini-4-neon-xhigh`）  
> **交叉核对对象**：`review-r2-sol.md`（#132）、`review-r2-neon.md`（#133）、`review-r2-astra.md`（#134）、`review-r2-carbon.md` & `debate-r2-carbon.md`（#135）  
> **合议结论**：**同意暂缓 Stage 2 封板（全庭一致 `Must Fix > 0`），支持 `debate-r2-carbon.md` 归并的 `9` 个 `Must Fix` 根因簇（`U2-MF-01..09`）+ `5` 项 `Should Improve`（`U2-SI-01..05`）+ `1` 项 `Leave Alone`（`J-LA-01`），并对其中 3 处关键修复路径提出第一性原理与最小性收敛意见，确保 Step 3R2 单波次、低风险、零过度设计闭环至 `Must Fix = 0`！**

---

## 一、对同行核心发现的源码复核与定级仲裁

我逐条复核了 `sol`（7 MF）、`carbon`（1 MF）、`astra`（15 MF）的全部条目及对应精确 `file:line`，结果如下：

| 归并簇 | 来源条目 | 源码复核结论 | 最小性 / 原理仲裁意见 | 最终定级 |
| :--- | :--- | :--- | :--- | :---: |
| **`U2-MF-01`** | `carbon C-R2-01` + `sol MF-R2-02` + `astra R2-ASTRA-01,02,03` | **全部坐实（源码 + Carbon 实机 512 B vs 1024 B 复现）** | ① `selection.cpp:188-208` `resolved_body` 确实漏算 `work[i].copy->tensor`（`shape`/`packing`）与 `ports[i].tensor->packing`（`member_count`/`row_extent`），且 `same_realization`（`L219-220`）擦除子 `guard` 未在见证点校验双方子守卫可成立；② **强烈背书 Carbon 二阶预警**：`production.cpp:478-484` 未为 `copy->tensor.shape` 生成非负守卫，`types.cpp:102` 在负维度抛 `std::invalid_argument` 而非 `DiagnosticError`，修 `resolved_body` 时必须在 `production.cpp` 补非负守卫或在 `selection.cpp:625` 安全兜底，否则 `INT64_MIN` 起点会直接炸 `overlap_qualifications`；③ `selection.cpp:405` `implementations.try_emplace` 确有输入顺序依赖（影响导出图 `info.guards`），改为冲突时按最小 `frame_address` 择优仅 3 行；④ `bindings.cpp:269-271` `ObservedArguments::matches` 确实忽略 `member_inputs`，且 `selection.cpp:541,552` 误用 `selected.frame` 而非每个 `entry.frame` 的 `bind()` 匹配观测。 | **`Must Fix`** |
| **`U2-MF-02`** | `neon MF-R2-01` + `astra R2-ASTRA-10` | **双方裸机独立复现（Probe A）** | `release.py:230` 选出 v2 `manifests/<key>.json` 而 `LibraryRelease.summarize()`（`release.py:328`，即 `prologue library inspect`）直接索引 `read_json(path)["definitions"]`，在 100% Stage 2 新发布库上崩溃 `KeyError('definitions')`。1–3 行经 `template_projection` 解包即闭环。 | **`Must Fix`** |
| **`U2-MF-03`** | `sol MF-R2-01` + `astra R2-ASTRA-09,13` + `carbon C-R2-02a` | **全部坐实** | ① Python `==` 将 `True/False` 视同 `1/0`，`release.py:76-116` 需以类型敏感比较（例如 `canonical_utf8` / 显式 `type(x) is int`）对齐 C++，并校验 `bindings` 键集完整性；② C++ `library.cpp:451` 仅检 `import_receipts.is_array()` 导致 `[null]` 可原样往返通过，需校验单条 receipt 结构与本库 `objects` 引用；③ legacy v1 读口（`release.py:25-26`、`serving.cpp:114-117`）补 `require_action` 仅 3 行。 | **`Must Fix`** |
| **`U2-MF-04`** | `neon MF-R2-02` + `sol MF-R2-07` + `astra R2-ASTRA-12` + `neon SI-R2-02a` | **全部坐实（Probe B 复现）** | ① PP 活跃根动作 `transfer_send_wait`/`transfer_receive_wait`（`tensor_transfers.py:32,122`、`workers.py:42`、`host_calls.py:60`）缺席 `sglang_contract.json`，已被 `templates.cpp:264` 硬拒（全仓穷举确认仅此 2 项遗漏）；② `sglang_contract.py:123` `signals[0].port_id = []` 裸泄 `TypeError`；③ `contract.cpp:53-89` 接受 `""` 空标识且在 `resource_calls` 唯一键中与 `null` 碰撞。一并收口，重编嵌入字节。 | **`Must Fix`** |
| **`U2-MF-05`** | `sol MF-R2-03` + `astra R2-ASTRA-04` | **坐实（源码链确认）** | `bindings.cpp:195-199` 的 `state_input` 实际坐标锁死仅写在 `if (frame.rebinding)` 分支内；受委托（`delegated == true`）的无证后代带 `state_input` 时，`accepts_state` 仅比相对形状，`instance.cpp:241-265` 可重定位到未授权池/绝对层并绕过祖先权限与代际校验。在 `bindings.cpp:202-218` 对受委托无证帧同样校核实际重定位坐标/owner/epoch 即可闭环，不影响非委托普通重定位。 | **`Must Fix`** |
| **`U2-MF-06`** | `neon MF-R2-03` + `sol MF-R2-04` + `astra R2-ASTRA-05,14` + `neon SI-R2-02b` | **坐实（Probe C/C2 复现 + 源码确认）** | ① `K=1` 编译的 `map_members` 无 `adjacent` 边，`query-template(K=2)` 报 `covered` 而 `instantiate(K=2)` 崩溃 `CoarseGraph::validate()`（见下方**最小性收敛意见 #1**）；② 映射子帧的 `guard`/实参须在 `selection.cpp` 中一并校验，且 `selection.cpp:494` 在读取 `work["members"]` 前应产出字段指针诊断 `/work/members`；③ `production.cpp:321` 补 `row_call` 等价比较（`parent_port`/`source_port`/`destination_port`/`packing_depth`）；④ **嵌套 `map_members` 禁止而非泛化**（见下方**最小性收敛意见 #2**）。 | **`Must Fix`** |
| **`U2-MF-07`** | `astra R2-ASTRA-06` | **坐实（C++ UB！）** | 源码核实 `validation.cpp:139` 的 `empty_members_no_effects && !map_members` 检查**仅在 `observed_frame` 中执行**，`TemplateDefinition::validate()` 未检查；当 entry 无观测时，`identity.cpp:205-208` 与 `instance.cpp:192` 直接解引用空 `std::optional<MapMembers>` 构成 C++ 未定义行为！2 行移入 `TemplateDefinition::validate()`（同处校验 `empty_members_no_effects` 不含固定子帧）即可根治。极高价值发现！ | **`Must Fix`** |
| **`U2-MF-08`** | `sol MF-R2-05` + `astra R2-ASTRA-07,08` | **全部坐实，但修复须严防两个陷阱** | ① `identity.cpp:151-181` 父 `boundary_effects` 确未递归投影子帧对父公开 `state_slots` 的读写（`R2-ASTRA-07`，~10 行可闭环）；② **对 `sol MF-R2-05` 互斥分支因果与 `R2-ASTRA-08` 嵌套子 map 提出关键防误修警示**（见下方**最小性收敛意见 #2**）。 | **`Must Fix`** |
| **`U2-MF-09`** | `neon MF-R2-04` + `sol MF-R2-06` + `astra R2-ASTRA-11` | **3/4 独立实测坐实（Probe D2）** | ① `hooks.py:83-94` 局部 `checked=True` 与 `native_callbacks.py` 仅调 `raise_if_failed()` 导致迟加载 `allocator_npu`/`common`/`paged` 绕过 `verify_loaded()`；② `HookTable.scoped` 缺方法、`HookTable.apply` 解析异常与插件初始化提前异常未锁存 `remember_failure()`。采用 **$O(1)$ `sys.modules` 受监视模块对象身份元组快照**统一驱动 `verify_loaded()`（见下方**最小性收敛意见 #3**）。 | **`Must Fix`** |
| **`U2-SI-01`** | `sol SI-R2-01` vs `astra R2-ASTRA-15` | **支持降级为 `Should Improve`** | 与 `carbon`、`sol` 一致：现役所有编译期成员边界均带 `call.enter`/`call.return` 控制端口，无现役双匿名出口反序变体。`interface.cpp:29-30` 收紧为要求唯一控制锚点（或同资源槽单出口）是洁净 2 行加固，定级 `Should Improve` 恰如其分。 | **`Should Improve`** |

---

## 二、三项第一性原理与最小性收敛意见（致 `reviewer-sol` 汇总与 Step 3R2 实施）

为防止 Step 3R2 在修复上述 9 簇问题时引入不必要的新复杂度或二阶回归，请将以下三条原则明确写入 `review-debate-r2.md`：

### 1. 禁止为无需求场景堆砌“任意深度嵌套 `map_members`”（同时极简闭环 `U2-MF-06` 与 `U2-MF-08` 的嵌套部分）
- `sol MF-R2-04` / `astra R2-ASTRA-05`（`selection.cpp:388` `if (path_.empty())` 跳过子 map）与 `astra R2-ASTRA-08`（`interface.cpp:43` / `identity.cpp:204` 未将子 map 的 `K=0/K>=1` 接口传播到祖先）**本质是同一个未封死的不变量**：SGLang 中 `map_members` 只存在于根 `segment` 动作（`prebuilt_prepare`/`prebuilt_commit`/`prebuilt_result`），并无任何嵌套 `map_members` 用例，但 `validation.cpp` 允许在非根帧上构造 `map_members`。
- **最小且 100% 自洽方案**：直接在 `validation.cpp`（`frame()` 验证处，2 行）**拒绝非根帧声明 `map_members`**（`if (!path.empty() && definition.map_members) throw DiagnosticError(ErrorCode::invalid_reference, "/map_members", ...)`），并要求 `map_members` 模板在 `K=1` 未观测到 `adjacent = true` `Order` 边却存在非相邻 `Order` 边界边时，于 `selection.cpp` 拒绝 `expanded.children.size() > 1`（返回 `unmatched_conditions`，与 `K=0` 拒接 `K>=1` 完全对称，零猜测未观测边！）。这样一步消除 `selection`/`interface`/`identity`/`instance` 四端分裂，完全无需编写脆弱的递归嵌套接口组合器。

### 2. 修复 `U2-MF-08` 互斥分支因果（`sol MF-R2-05`）时，严禁改为朴素交集
- 若将 `interface.cpp:66-117` 对 `map_members` 多分支的因果汇总从“并集”直接改为“交集”（仅保留所有分支共有的路径），当分支 A 含 `in -> out` 而分支 B 不含时，交集为空，**父图追加反边 `out -> in` 将不再触发 `cycle` 拒绝，反而破坏环检测可靠性**！
- **正确且最小方案**：在 `interface.cpp` / `validation.cpp` 校验 `map_members` 下各非空映射分支投影到根可见边界的因果闭包一致（对全部 SGLang `prebuilt_*` 恒成立，因为每个分支均为 `call.enter -> work -> call.return`）；若遇异构因果分支（分支 A 含 `in -> out`、分支 B 不含），不静默合并，直接拒绝共享同一非空 `InterfaceId`（或按不同因果签名的分支守卫分立接口）。如此同时满足**环检测可靠性**与**调用方精确等价性**，避免 $2^B$ 指数爆炸。

### 3. `U2-MF-09` 插件层保持框架解耦 + $O(1)$ 模块快照 `verify_loaded()`
- `src/python/prologue/workers/plugin.py` 属于框架无关入口层，修复插件初始化失败锁存时**不应在 `workers/plugin.py` 引入对 SGLang 的急切顶层 import**；应在 `src/python/prologue/integrations/frameworks/sglang/observation/plugin.py:install()` 最外层即挂接 `HookTable.gate_registry(...)` 并在 `except Exception` 中调用 `remember_failure()` 后重抛（若 `workers/plugin.py` 在派发前即异常，可仅在失败路径按需延迟记录或让控制流显式失活）。
- 在 `native_patch.py` 内以固定受监视模块列表快照 `tuple(sys.modules.get(name) for name in _WATCHED_MODULES)` 缓存已验证状态：快路径仅做 $O(1)$ 元组身份比对（零磁盘哈希重复），一旦 `allocator_npu` / `common` / `paged` 等迟加载模块新进入或被替换，立即重验并锁存；同时删除 `hooks.py:84` 的 `checked` 局部布尔并把 `native_callbacks.py` 各入口的 `raise_if_failed()` 升级为快路径 `verify_loaded()`。

---

## 三、对 `U2-SI-01..05` 与 `J-LA-01` 的最终附议

- 附议 `debate-r2-carbon.md` 全部 5 项 `Should Improve`（`U2-SI-01..05`）与 `J-LA-01`（`Leave Alone`，结转 Stage 6），无新增阻塞项，无吹毛求疵项。
- **下一步**：四方 `review-r2-*.md` 已齐，`carbon` 与 `neon` 均已完成交叉核对（待 `astra` 视需要补充或直接并盘），请 `@reviewer-sol` 汇总终版 `stages/stage-02/review-debate-r2.md` 并唯一 `@coordinator` 签发 Step 3R2 精准修补指令！
