# Stage 2 四方对抗交叉质询意见书（`critique-by-carbon`）

- **质询人**：`planner-carbon`（`gemini-4-carbon-high`）
- **被质询方案**：
  1. `stages/stage-02/plan-neon.md`（Neon XHigh，文内署名 `planner-gemini`）
  2. `stages/stage-02/plan-sol.md`（GPT-6.2 Sol XHigh，文内署名 `planner-codex`）
  3. `stages/stage-02/plan-astra.md`（GPT-6.2 Astra XHigh）
- **对标准绳**：`docs/review-contract.md`（`D1–D9`）、`docs/multi-agent-worflow-20261130/global-blueprint.md`（v2.1 §2.2、§4.1–§4.3 `L689–740`、§7.4–§7.5 `L950–966`）、`stages/stage-02/mandate.md` 及实仓基线 `f201084`。

---

## 一、全局四方方案横向对标总表（供 `coordinator` 仲裁速览）

| 核心契约维度 | `plan-neon` | `plan-sol` | `plan-astra` | `plan-carbon`（本方） | 仲裁建议 |
|---|---|---|---|---|---|
| **1. `sglang_contract.json` 顶层封闭 Schema（`BP:721–728`）** | **严重偏离**（自造 `collectives`/`actions` 树，漏 `framework_protocol_version`、`control_ports`、`signals`、`ipc`，漏 `quant_all_reduce`/`all_to_all_single`/`expert`，且将 `transfer` 混回 uniform） | **精确对齐**（补 `abi_revisions`，含 8 uniform + 3 split + 2 expert + 1 p2p `transfer` + `ipc`） | **精确对齐**（完整覆盖 `action_kinds`、`control_ports`、`signals`、`resource_calls`、14 集合通信、`ipc`） | **精确对齐** | 采纳 `sol` / `astra` / `carbon` 闭合 Schema（含 `abi_revisions`） |
| **2. 五层模型与 `InterfaceId` 四向可达（`BP:695–701, 709–710`）** | **存在崩溃与漏项**（`Definition` 缺 `schema_version`/`interface_id`；`reachability` 用下标数组而非具名 `{from_boundary,to_boundary}`；共事件端口直传 `visible_reachability` 必崩；缺父层 `b->a` 判环） | **精确对齐**（具名 `anchor` 去重后调 `visible_reachability` + 父层判环） | **精确对齐**（给出 Kahn 缩点充要性证明 + 共事件等价类 + `K=0` 接口恒定约束） | **精确对齐**（具名边界防同名输入/输出假自通 + 共锚点判环） | 融合 `astra` 等价类缩点 + `carbon` 同名双向端口区分 |
| **3. `Guard` 可判定片段与现役非法守卫清理（`BP:705, 737`）** | **严重违背**（重叠等价直接误报 `ambiguous_template`；把 `floor_div`/`mod` 塞进 `Guard`；漏 `pytorch/capture.py:218–222`） | 语义正确，但**漏掉 `pytorch/capture.py:218–222` 动态变量连乘守卫** | 语义正确，但**漏掉 `pytorch/capture.py:218–222`**，且盒二分/图同构未加快速规范化易超时退化为 `unproven` | **完整闭环**（精确捕获并线性化 `pytorch/capture.py:218–222` 与 `resources.py:31,270`） | 必须纳入 `carbon` 对 `pytorch/capture.py:218–222` 的同批线性化 |
| **4. `map_members` `K=0` 与 `min`/`max` 归约（`BP:735`）** | **违背契约**（漏 `all`/`any`；`K=0` 令 `max=0` 伪造零值、`min` 缺省报错） | **精确对齐**（`min/max -> optional<i64>` 空为 `null`） | **精确对齐**（左折叠受检 `i64`，防 `[MAX,1,-1]` 抵消掩盖溢出） | **精确对齐**（且 `body` 独立内容寻址保 `DefinitionId` 计价起源） | 采纳 `optional<i64>` 空 `null` + 左折叠溢出即拒 + K 无关计价起源 |
| **5. CMake 净室边界（`templates/` + `adapters/` 零 `nlohmann`）** | **不彻底**（`adapters/sglang/serving.cpp` 仍链 `prologue_core` 含 `nlohmann`） | **彻底净室**（会话编排迁入 `core/serving/sglang_session.cpp`） | **彻底净室**（会话装配迁回 `tools/serving.cpp` / `prologue_core`） | **彻底净室**（导出纯 `ServingAssembly`，会话留在 `prologue_core`） | 严禁 `prologue_sglang` 任何 `.cpp` 链接 `prologue_core` / `nlohmann` |
| **6. 在线 Stage 5/6 `TemplateDefinition` 字段消费者闭环（`MF-01`）** | **大面积漏改**（漏 `requirements.py`、`replenishment.py`、`contracts.py`、`endpoints.py`、`attention.py`） | 提出旧定义投影，但**漏列 `attention.py:33,212,239`、`contracts.py:258`、`endpoints.py:29`、`requirements.py:16,63`** | **漏列 `attention.py:33,212,239`、`contracts.py:253,258`、`endpoints.py:29`、`requirements.py:16,63`、`configuration.py:326`** | **全仓 `git grep` 100% 穷尽全部 12 处消费者** | 合并 `carbon` 完整 12 处消费者清单，严防线上 `KeyError` |
| **7. SGLang `4e155ecc` 零黑魔法钩子与离线 CPU 可测性** | **高风险**（在 Python 中整段重写克隆 `alloc_for_extend`/`alloc_extend_naive` 脱离原生代码；`PipelineCursor.snapshot()` 在 `recv_requests` 读旧槽 `cur_batch` 产生错位 Bug；漏 `pp_async_batch_depth` 配置接线） | 构建期静态补丁忠实度高，但**把打补丁绑进含 CANN 与公网 `git fetch` 的 `install_sglang.sh`**，导致离线 CPU 容器无法执行；且新建顶层 `tests/` 逃逸 `ruff check src example` | 构建期静态补丁 + 三阶段 PP 状态机极佳，但 **`_resources` 跨目录相对软链触发 PEP 706 `sdist` 越界报错**，且未将补丁脚本从 `install_sglang.sh` 解耦 | 方法包装无需改上游文件，但内层循环如用独立离线静态补丁则原生忠实度更高 | 抽取**独立纯 Python 离线补丁器**（脱离 `install_sglang.sh`），打包统一走 `share/prologue` |

---

## 二、对 `plan-neon.md` 的逐条质询（7 项 `MUST-FIX` + 1 项 `MAJOR`）

### `[MUST-FIX / N-01]` `sglang_contract.json` Schema 全面背离蓝图 §4.2（`global-blueprint.md:721–728`）并重演 `transfer` 分类污染
- **定位**：`plan-neon.md:60–149, 606`。
- **事实与反例**：
  1. `global-blueprint.md:721` 明确规定顶层封闭字段为 `{schema_version:2, framework:"sglang", framework_protocol_version, action_kinds, control_ports, signals, resource_calls, collective_payload_consistency, ipc}`。`plan-neon` 自行发明 `{default_abi_revision, supported_abi_revisions, abi_profiles, collectives, actions}`，**彻底缺失 `framework_protocol_version`、`control_ports`（`call.enter`/`call.return`/`caller.return`）、`signals`（`completion`/`transfer.complete`/`reservation.ready` 及 `input`/`completed`/`pd_ready` 门）以及 `ipc`（`management_opcodes` 四码与 `worker_opcodes`）**，直接破坏 §7.5 `L966`「Stage 3 Worker 握手读取同一文件」的前置契约。
  2. **集合通信词表残缺且二次污染（对照 `BP:727` 与实仓 `adapters/sglang/templates.cpp:27–32`、`ascend/host/services.py:108–109`）**：
     - `plan-neon:81–89` 的 `uniform_collective_operations` **漏掉 `quant_all_reduce`**（实仓 `templates.cpp:27` 已支持，一旦删掉会导致量化模型 TP 集合通信直接报 `invalid_value`！）；
     - `plan-neon:93–96` 的 `variable_collective_operations` **漏掉 `all_to_all_single`**（实仓 `templates.cpp:30` 已支持！）；
     - **完全漏掉 `expert` 类别（`dispatch`, `combine`）**（`BP:727` 明文要求！）；
     - `plan-neon:148, 606` 竟将 `p2p_transfer_operations`（`transfer`）重新并入 `AscendTransportProfile.uniform_payload_operations`！点对点 `transfer` 是双端收发配对（源发送、宿接收），并非全组同方向同形状的 `uniform` 集合通信，合并后直接延续基线 `services.py:108` 的分类错误。

### `[MUST-FIX / N-02]` 将「适用域重叠但语义等价」一刀切判定为 `ambiguous_template`，直接违反 `BP:705` 与 `stage2_template_closure` 正向门控
- **定位**：`plan-neon.md:350–354, 577`。
- **事实与反例**：
  - `global-blueprint.md:705` 与 `mandate.md:24` 明确规定：*「仅当适用域重叠且语义不相容才报 `ambiguous_template`，重叠等价按摘要字典序选代表、保留来源」*，且 `BP:965` 将「合法重叠、真歧义」并列为 `stage2_template_closure` 必测正负向量。
  - `plan-neon:350` 却规定：*「一旦发现两不同 `frame_id` 的守卫在域上重叠，在建库/加载期直接报错 `ErrorCode::ambiguous_template`」*！
  - **反例**：同一采集会话的两个不同分片或跨轮增量观测针对同一 `(abi_id, action_kind, branch_tag)` 导入了绑定到等价资源角色、指向同一 `DefinitionId`（故实例语义完全同构，仅 `Frame` 绑定的具名池槽或来源不同导致 `frame_id` 不同）的两个条目。按蓝图应当合法去重选最小摘要代表并合并 `observations`/`sources`；按 `plan-neon` 则在 `validate()` 期直接炸库报 `ambiguous_template`！

### `[MUST-FIX / N-03]` `Guard` 塞入 `floor_div`/`mod` 且漏掉 `pytorch/capture.py:218–222` 动态变量连乘守卫
- **定位**：`plan-neon.md:343–345`；实仓 `src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222`。
- **事实与反例**：
  1. `BP:737` 规定静态可判定片段仅含「有限枚举、区间和有界线性整数关系（常量系数，受检算术）……ABI 事实只能先映射到有限枚举或有界整数」。`plan-neon:343` 在 `Guard` 内部保留 `floor_div`/`mod` 原语，偏离纯线性关系契约。
  2. **实仓断链反例**：`src/python/prologue/integrations/runtimes/pytorch/capture.py:221–222` 中 `GatherLayout.guard` 现役代码生成 `["lt", 1, ["mul", 1, *rule[:dim]]]` 与 `["lt", 0, ["mul", 1, *rule]]`（其中 `rule` 含符号维度名如 `["batch_tokens", "topk"]`）。`plan-neon` 未将该文件列入迁移矩阵，而其 `Guard` 解码器（`L344`）明确拒绝双变量乘法 `mul(x, y)`——导致任何含 `gather`/`embedding` 的 PyTorch 模型采集在编译模板时必报 `ErrorCode::invalid_value`！

### `[MUST-FIX / N-04]` `map_members` 在 `K=0` 时伪造 `max = 0`、拒绝无单位元 `min`，且漏掉布尔归约 `all`/`any`
- **定位**：`plan-neon.md:203–206, 333` vs `global-blueprint.md:735`。
- **事实与反例**：
  - `BP:735` 明文要求：*「可选归约只允许确定可结合的 count、checked sum、min/max 和布尔 all/any，顺序与溢出规则固定，**min/max 无值返回显式 optional**。K=0 产生空序列，count/sum=0、all=true、any=false」*。
  - `plan-neon:333` 既漏掉了 `all`/`any`，又在 `K=0` 时令 `max` 默认返回整数 `0`、令未填 `empty_identity` 的 `min` 直接报错！
  - **反例**：当 `K=0`（空 prebuilt 批）时，`max(extend_len) == 0` 与 `K=1, extend_len=0` 完全不可区分；而对 `min(prefix_len)` 在 `K=0` 下根本不存在合法非负整数单位元（填 `0` 会伪造最小前缀为 `0`，填 `INT64_MAX` 会污染下游上界），必须按蓝图返回显式 `optional`（JSON `null`）。

### `[MUST-FIX / N-05]` `InterfaceId` 下标编码偏离规范、共事件端口触发 `visible_reachability` 硬报错，且缺失父层成环测试
- **定位**：`plan-neon.md:173–257, 314–325`；实仓 `src/engine/core/graph/reachability.cpp:25–42`。
- **事实与反例**：
  1. **实仓崩溃反例**：实仓 Stage 1 `src/engine/core/graph/reachability.cpp:25–42` 对传入的 `visible` 事件数组强制校验**无重复 EventId**（重复立即返回 `Err(ErrorCode::invalid_value)`）。在实际粗图中，动作出口事件常常同时挂载控制端口 `call.return` 与数据/状态输出端口（共享同一内部 `EventId`）。`plan-neon:314, 319` 将每个端口槽直接取 `visible_events[p]` 喂给 `visible_reachability`，只要存在共事件双端口即刻报错崩溃！必须先按事件去重为 `anchor` 顶点求可达，再展开回具名端口对。
  2. `BP:701, 709` 规定 `causality` 为具名对 `{from_boundary, to_boundary}`，`TemplateDefinition` 含 `{schema_version, interface_id, parameters, graph, child_slots}`，`Guard` 属于 `Entry` 而非 `Frame`。`plan-neon:236, 251` 用位置下标 `[[0, 1]]` 编码 `reachability` 并把 `guard` 塞入 `TemplateFrame`，破坏了 Frame（纯绑定作用域）与 Entry（路由守卫）的正交分层。
  3. 漏掉 `BP:710` 强制向量：叶 A `i->a->b` vs 叶 B `i->a, i->b` 在父层施加 `b->a` 时拒 A（`cycle`）纳 B。

### `[MUST-FIX / N-06]` `PipelineCursor.snapshot()` 时序错位（在 `recv_requests` 读到上一槽残留 `cur_batch`）及全量克隆原生分配器风险
- **定位**：`plan-neon.md:446–460, 490–529`；实仓 `third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:101, 111–113, 165`、`src/python/prologue/integrations/frameworks/sglang/control/requests.py:135`。
- **事实与反例**：
  1. **PP 时序错位反例**：在 `scheduler_pp_mixin.py:101`（及 `L235, L381`），`recv_requests()` 发生在 `self.get_next_batch_to_run()`（`L111`）和 `self.cur_batch = self.mbs[mb_id]`（`L113`）**之前**！而 `requests.py:135` 在 `recv_requests()` 内部就调用 `scheduler.calls.scheduler_work()["context"]`（即触发 `PipelineABI.control_context` -> `cursor.snapshot()`）。此时 `scheduler.cur_batch` 仍是**上一个槽 `mb_id - 1`** 留下的批次对象！考虑批次序列 `[B0, None, None, None]`：当 `slot = 1` 进入 `recv_requests()` 时，`advance_recv()` 已把 `slot` 推进到 `1`，但 `scheduler.cur_batch` 仍指向 `B0`，`cursor.snapshot()` 产出 `{slot: 1, has_batch: True}`——把空槽伪报为有批！必须像 `plan-sol`/`plan-astra` 一样将槽生命周期严格拆分为 `begin(round, slot, pp_loop_size)`（`has_batch` 未决）与选批完成后的 `selected(..., has_batch)`。
  2. **脱离原生代码风险（`L446–459`）**：在 `rev_4e155ecc.py` 中把上游 `alloc_for_extend`（75 行）和 `alloc_extend_naive`（58 行）整段重写一份 Python 副本并替代原函数执行，不仅在采集期绕开了被测 SGLang 原生函数本体（违背观测真实性原则），还会漏掉 Ascend 硬件后端子类 `NPUPagedTokenToKVPoolAllocator`（`allocator_npu.py:28–98`）的分派路径。
  3. **漏接 `pp_async_batch_depth`**：未在 `sglang/shared/configuration.py`、`observation/worker_layout.py` 与 `adapters/sglang/serving.cpp` 贯通 `pp_async_batch_depth`，导致控制面 `server_args.pp_async_batch_depth` 恒为默认 `0`。

### `[MUST-FIX / N-07]` `prologue_sglang_serving` 仍将 `adapters/sglang/serving.cpp` 链接至 `nlohmann_json` + `stage1.py:245` 单行修改引发连锁失败
- **定位**：`plan-neon.md:38–39, 49, 396–398`；实仓 `src/engine/tests/stage1.py:245, 261`。
- **事实与反例**：
  1. `mandate.md:20, 42` 要求 `prologue_templates` 与 `prologue_sglang`（`adapters/*`）**彻底脱离 `nlohmann::json` 与 `core/legacy/`**。将会话运行期调用下沉回 `core/serving/` / `tools/serving.cpp` 后，`adapters/sglang/serving.cpp` 本可 100% 净室化，无需保留半净室的 `prologue_sglang_serving`。
  2. **连锁回归反例**：`stage1.py:245` 的合成夹具同时写了 `"framework_revision": "fixture"` 与 `L261` 的 `"role": "fixture_action"`。若按 `plan-neon:49` **只改第 245 行**为 `"4e155ecc..."`，便会激活 `sglang_contract.json` 严格动作名校验，而 `"fixture_action"` 不在合法动作词表内，导致 `stage1_graph_trace` 当场报错回归！必须同步将该合成夹具的测试动作名对齐到合法动作（如 `"query"` 或 `"segment"`）。

### `[MAJOR / N-08]` 遗漏多处在线 Stage 5/6 `TemplateDefinition` 消费端
- **定位**：`plan-neon.md:40, 173–218`。
- `plan-neon` 为迁就旧 `stage1.py:1040` 而放弃了蓝图规定的 `TemplateDefinition{schema_version, interface_id, parameters, graph, child_slots}` 嵌套 `graph` 结构（`L173–218`）；一旦按蓝图封板 v2 `TemplateDefinition`，必须同步适配 `common/cost.py`、`host/performance/{registry,fitting,requirements}.py`、`host/acquisition/{fitting,replenishment}.py`、`sglang/acquisition/{contracts,endpoints,sampling,recipes/models,recipes/attention}.py` 与 `sglang/shared/configuration.py`。

---

## 三、对 `plan-sol.md` 的逐条质询（3 项 `MUST-FIX` + 2 项 `MAJOR`）

### `[MUST-FIX / S-01]` 将固定版本回调补丁耦合进 `install_sglang.sh`，在无网纯 CPU 构建门与宿主机单测中死锁
- **定位**：`plan-sol.md:67, 313, 319`；实仓 `docker/images/sglang/install_sglang.sh:8–10, 18–26`。
- **事实与反例**：
  - `plan-sol` 提出通过 `docker/images/sglang/install_sglang.sh` 将 `prologue-4e155ecc-callbacks.patch` 应用到容器 `/opt/prologue/sglang`，并在运行期强制校验补丁标记（不匹配报 `unsupported_abi`，`L311–313`）。
  - **实仓死锁反例**：核查实仓 `docker/images/sglang/install_sglang.sh`：第 8 行硬执行 `source /usr/local/Ascend/ascend-toolkit/set_env.sh`，第 19 行硬执行公网拉取 `git fetch --depth 1 https://github.com/MinghuasLab/flash-attention-npu.git`！而 Step 3 构建门在**无网、无 NPU、无 CANN** 的 `prologue-modeling:ubuntu24.04` 容器及宿主机上运行 `prologue-cli self-check`（`0 卡秒`），根本无法运行 `install_sglang.sh`；同时仓内子模块 `third_party/sglang` 保持未打补丁的干净 `4e155ecc` 状态，导致本地/CI 的 `stage2_sglang_contract` 要么因找不到补丁标记报 `unsupported_abi`，要么无法加载真实打补丁后的循环！
  - **修正要求**：必须将补丁逻辑解耦为**独立、零外部依赖、纯标准库 Python 的离线确定性补丁脚本**（如 `src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py` + 静态 `.patch`）：① 在 `docker/images/sglang/Dockerfile` 中独立于 CANN/网络步骤对 `/opt/prologue/sglang` 执行原文件 SHA-256 校验 $\rightarrow$ 零模糊补丁应用 $\rightarrow$ 产物 SHA-256 校验；② 在 `stage2_sglang_contract` 测试中直接将仓内只读 `third_party/sglang` 相关 4 个 `.py` 复制到 `${CMAKE_BINARY_DIR}/stage2_sglang_patched/` 应用同一补丁并校验同一产物 SHA，在 `< 50ms` 纯 CPU 无网条件下驱动真实打补丁后的上游循环！

### `[MUST-FIX / S-02]` 新建顶层 `tests/CMakeLists.txt` 与 `tests/stage2/*.py` 逃逸强制 Ruff 门控且割裂目录结构
- **定位**：`plan-sol.md:80, 82, 348`；命题书 `stages/stage-02/mandate.md:54`。
- **事实与反例**：
  - `mandate.md:54` 明确规定 Step 3 静态检查命令为：`/root/.local/bin/ruff check --no-cache src example`！
  - 实仓当前**不存在**顶层 `tests/` 目录，Stage 1 全部 C++/Python 测试均位于 `src/engine/tests/`（处于 `src/` 之下，受 `ruff check --no-cache src example` 严格约束）。若按 `plan-sol:80, 82` 新建顶层 `tests/stage2/{template_closure.py, sglang_contract.py}`，所有新增 Python 测试代码将**完全脱离 `ruff check --no-cache src example` 扫描范围**！必须统一放在 `src/engine/tests/` 下并由 `src/engine/CMakeLists.txt` 注册。

### `[MUST-FIX / S-03]` 遗漏 `pytorch/capture.py:218–222` 非法动态乘法守卫及 5 处下游定义消费者
- **定位**：`plan-sol.md:21–75, 209, 220–230`；实仓 `src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222`、`sglang/acquisition/{contracts.py:253–258, endpoints.py:29, recipes/attention.py:33,212,239}`、`host/performance/requirements.py:16,63`。
- **事实与反例**：
  1. 与 `[N-03]` 相同，`GatherLayout.guard`（`pytorch/capture.py:218–222`）现役产出符号维度动态连乘 `["mul", 1, *rule]`，在 `plan-sol:229` 禁止变量相乘的 `GuardExpr` 下会直接拒绝 `gather`/`embedding` 模板编译，必须同批线性化为 $(\bigwedge d_j \ge 1)$ 与 $(\bigwedge_{j<m} d_j \ge 1) \land (\bigvee_{j<m} d_j \ge 2)$。
  2. `plan-sol:209` 提议在性能边缘重建旧 `TemplateDefinition` 正文以兼容 Stage 5 前消费者，但其 §1.1 迁移表漏掉了直接读取 `definition["ports"]`、`definition["children"]`、`definition["implementation"]`、`definition["resources"]` 的 `recipes/attention.py:33,212,239`、`contracts.py:258`、`endpoints.py:29` 与 `requirements.py:16,63`。无论采用「v2 定义单行读取辅助」还是「边缘投影」，这 5 个文件都必须纳入同批核验清单。

### `[MAJOR / S-04]` `map_members` 内联匿名 `body` 导致 `K` 变化时与旧 `WorkCosts` 位置键失配
- **定位**：`plan-sol.md:209, 267`。
- **反例**：`plan-sol:267` 将 `map_members.body` 作为内联匿名子结构而非独立寻址的闭合叶 `DefinitionId`。当模板由 `K=1` 样本编译后在预测期展开 `K=4` 时，若按 `L209` 尝试「重建旧 definition 正文」，旧 `f201084` 定义是平铺 `4` 份 work 的固定图，根本不存在于 `K=1` 录制的成本库中！反之，若将 `map_members` 的 `body`（或成员工作起源 `TemplateOrigin`）锚定到与 `K` 无关的成员叶 `DefinitionId` + 局部 `work_slot`，则 `K=1` 拟合的单成员工作成本可直接复用于任意 `K >= 1`！

### `[MAJOR / S-05]` `ErrorCode` 缺漏 `cycle` 与 `invalid_schema`
- **定位**：`plan-sol.md:179, 217`。
- 父层施加 `b -> a` 拒绝叶 A（`i -> a -> b`）属于明确的因果成环错误，若仅复用 Stage 1 `invalid_value` 将与普通数值越界混淆；建议在 `diagnostic.hpp` 明确增补 `invalid_schema` 与 `cycle`（同时保留 Stage 1 既有测试用例对内部图环的断言兼容）。

---

## 四、对 `plan-astra.md` 的逐条质询（3 项 `MUST-FIX` + 2 项 `MAJOR/MINOR`）

### `[MUST-FIX / A-01]` `prologue/_resources` 跨目录相对符号链接在 Python 3.12 `sdist` 构建/解包时触发 PEP 706 越界拒绝，且制造双轨资源规范
- **定位**：`plan-astra.md:253–257`；实仓 `pyproject.toml:35–39`、`global-blueprint.md:716, 723`。
- **事实与反例**：
  1. 核查实仓根 `pyproject.toml:35–39`：`package-dir = {"" = "src/python"}`，且现役 `cost_families.json` 采用 `[tool.setuptools.data-files]` `"share/prologue" = ["src/shared/cost_families.json"]`（蓝图 `L716, 723` 明文指定沿用该接缝！）。
  2. **具体报错反例**：若按 `plan-astra:253` 在 `src/python/prologue/_resources/sglang_contract.json` 创建指向 `../../../shared/sglang_contract.json` 的相对符号链接：
     - 在 `sdist` 打包或安装阶段，该链接指向包根目录 `src/python` 之外的上级路径；Python 3.12+（`prologue-modeling:ubuntu24.04` 默认 Python 3.12！）的 `tarfile` 默认启用 PEP 706 `data_filter` 安全过滤器，遇到指向归档根外部的相对软链 `../../../shared/...` 会直接抛出 `tarfile.OutsideDestinationError`！若 setuptools 解引用拷贝，又会在 `docker/images/sglang/Dockerfile:41` 仅 `COPY src/python` 时变成悬空软链报错！
     - 同时造成 `cost_families.json` 走 `share/prologue`、`sglang_contract.json` 走 `prologue/_resources` 的双轨分裂。
  3. **修正要求**：严格遵守 `BP:716, 723`，统一在根 `pyproject.toml` 与 `docker/images/sglang/pyproject.toml` 的 `"share/prologue"` `data-files` 中并列声明 `sglang_contract.json`，并在 `docker/images/control/Dockerfile` 卸载 `prologue-collection` 后显式 `COPY src/shared/sglang_contract.json /opt/prologue/control/share/prologue/sglang_contract.json`。

### `[MUST-FIX / A-02]` 遗漏 `pytorch/capture.py:218–222`（`GatherLayout.guard`）及在线 Stage 5/6 定义字段消费者
- **定位**：`plan-astra.md:29–58, 185–194`；实仓 `src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222`、`sglang/acquisition/{contracts.py:253–258, endpoints.py:29, recipes/attention.py:33,212,239}`、`host/performance/requirements.py:16,63`、`sglang/shared/configuration.py:326–327`。
- **事实与反例**：
  1. 与 `[N-03]`、`[S-03]` 相同，`GatherLayout.guard` 产出的动态变量乘法在 `plan-astra:193` 规则下会直接阻断 `gather`/`embedding` 动作入库，必须同批改为常量系数区间逻辑组合。
  2. `plan-astra:56–57` 虽识别了 `fitting.py`、`replenishment.py`、`sampling.py`，但漏掉了 `recipes/attention.py:33,212,239`（访问 `definition["children"]`、`definition["ports"][i]["tensor"]`、`definition["implementation"]`）、`contracts.py:258`（`definition["resources"]`）、`endpoints.py:29`、`requirements.py:16,63` 与 `shared/configuration.py:326–327`。

### `[MUST-FIX / A-03]` 构建期回调补丁需明确独立离线执行入口，确保 `stage2_sglang_contract` 在无网无 CANN 环境下真跑打补丁后的原生循环
- **定位**：`plan-astra.md:265, 284, 346, 377`。
- `plan-astra:346` 敏锐指出了 `install_sglang.sh` 含外部 `git fetch` 不可作为离线配方，并在 `L284` 精确核对了上游三个源文件的原始 SHA-256（`2e5909...`、`d61532...`、`84256c...`），但 `L377` 留了一个口子（*「若当前 CI 无法装载真实循环，应把回调协议单测和固定源码集成分成两项收据」*）。
- **修正要求**：在仓库已内建完整 `third_party/sglang`（`4e155ecc`）的前提下，根本不需要退让！提供独立纯 Python 补丁脚本在测试构建目录生成已验 SHA 的打补丁模块副本，用极薄的设备无关 stub 模块替代未使用的底层通信/NPU 导入，即可在 `prologue-modeling` 无网纯 CPU 容器内 100% 真实导入并执行打补丁后的 `event_loop_pp`、`event_loop_pp_disagg_prefill`、`event_loop_pp_disagg_decode`、`alloc_for_extend` 与 `alloc_extend_naive`！

### `[MAJOR / A-04]` 纯盒二分到整数单点与通用子图同构在大参数域下必然触顶预算退化为 `unproven_template`
- **定位**：`plan-astra.md:198–201`。
- **反例**：SGLang 模板参数域常见 `tokens in [0, 1048576]`、`seq_len in [0, 131072]`。对于两个简单互斥线性守卫（如 `tokens <= 4096` 与 `tokens >= 4097`）或不可满足奇偶式 `2*x - 2*y == 1`，若仅靠「有界盒对半划分直到单点」（`L198–199`），二维空间就有 $1.3 \times 10^{11}$ 个整点，必然瞬间耗尽节点预算返回 `unproven_template`，进而按 `L201`「不能发布为无条件覆盖」卡死正常模板发布！
- **修正要求**：① 在盒二分前必须先跑**单变量区间精确传播 + 常系数 GCD 整除判据 + 两变量 Fourier-Motzkin 精确消元**（微秒级精确解决 99% 生产线性守卫互斥性）；② 等价性判定优先基于重绑定替换后的**规范化拓扑 DAG 正文相等（`O(|V|+|E|)`）**，仅当存在未锚定对称私有节点时才对受限小等价类回退带标签同构搜索。

### `[MINOR / A-05]` `Definition` 结构体宜明确保留静态 `role` 与 `implementation` 元信息（或明示投影来源）
- **定位**：`plan-astra.md:80–86`。
- 现役 `recipes/attention.py:33,239` 与 `sampling.py:227` 依赖 `definition["role"]` 与 `definition["implementation"]`（二者均为纯静态结构标识，不含任何时长或部署路径），建议在 `Definition`（或 `Entry`/成本投影层）明确给出字段归属以免遗漏。

---

## 五、本方方案（`plan-carbon.md`）自我审视与四方最优融合建议（供签发 `spec.md`）

对比其余三方方案，本方主动吸纳 `plan-sol`、`plan-astra` 与 `plan-neon` 的优秀洞见，对 `plan-carbon.md` 做出以下 **4 点正交补强**，建议 `coordinator` 直接合入最终 `stages/stage-02/spec.md`：

1. **采纳 `plan-astra` / `plan-sol` 的三阶段 PP 槽位状态机（修正 `recv_requests` 时序）**：
   - 将 `PipelineCursor` 严格定型为三阶段：`slot_begin(round, slot, pp_loop_size)`（在 `for mb_id` 槽首 `recv_requests` 前触发，此时 `has_batch` 尚未就绪，严禁读取旧 `cur_batch`；`requests.py:102` 仅读 `slot == 0`）$\rightarrow$ `slot_selected(round, slot, pp_loop_size, has_batch)`（在本槽最终 `self.cur_batch` 赋值——含 PD prefill 的 MLP sync 之后——唯一提交完整四元组）$\rightarrow$ `slot_end()`（`finally` 确保异常安全清理）。
2. **采纳「独立离线 SHA 锁定静态回调补丁 + 测试期纯 CPU 构建目录实装」替代纯外层方法分解**：
   - 遵循 `BP:731`（「缺少可定位/可验证高层切点时只允许构建期固定版本的显式回调」），对 `scheduler_pp_mixin.py`、`mem_cache/common.py`、`allocator/paged.py`、`disaggregation/decode_schedule_batch_mixin.py` 采用最小静态回调补丁（零运行期 `ast`/`exec`/`settrace`/`_getframe`，无订阅时直通原生路径），但**必须由独立离线 Python 脚本驱动（彻底脱离 `install_sglang.sh`）**，同时服务于 Docker 镜像构建与 `stage2_sglang_contract` 纯 CPU 真实原生循环验收。
3. **采纳 `SelectionResult = std::variant<SelectedEntry, TemplateGap>` 区分正常缺口与错误诊断**：
   - 将「库合法但当前参数无候选命中」建模为 `Result<SelectionResult>` 的正常分支 `TemplateGap`（对接 Stage 3 `StructuralGap`），而将坏 Schema、禁用 ABI、越权重绑定、运行期真歧义与算术溢出保留为 `Err(Diagnostic)`。
4. **采纳 `plan-neon:49` 对 `src/engine/tests/stage1.py:245, 261` 合成夹具的净室对齐**：
   - 将 `stage1.py` 合成夹具的 `"framework_revision": "fixture"` 与 `"role": "fixture_action"` 同步升级为 `"4e155ecc31af486c2878af4943a41c8378f69525"` 及 `sglang_contract.json` 合法动作名（如 `"segment"`），确保生产 C++ 代码零 `"fixture"` 后门且 `stage1_*` 100% 绿灯通过。
