# Stage 2 Step 4 独立盲审报告（Round 1 · `reviewer-neon` 原理与最小性检察官）

> **审查员**：`reviewer-neon`（`gemini-4-neon-xhigh`，只读盲审，未查阅其他三位审查员报告）  
> **审查基准**：`docs/review-contract.md` · `global-blueprint.md`（v2.1）· `stages/stage-02/spec.md` · `stages/stage-02/build-receipt.md` · 仓库基线 `f201084` + `third_party/sglang` @ `4e155ecc31af486c2878af4943a41c8378f69525`  
> **审查视角**：`D1 目标定义`、`D2 能力完备性`、`D3 原理与方案合理性`、`D4 架构与抽象设计`、`D8 可维护性与可演进性` + 第一性原理最小性/最优性反事实追问 + 裸机/无网容器实证反例核验  
> **整体门控评级**：**`D`（脆弱 — 存在 7 项证实的 `Must Fix` 正确性/契约/可移植性缺陷与 4 项 `Should Improve`；净室切割与删旧底座扎实，闭环修复上述 7 项后可直达 `A`）**  
> **处置统计**：**`Must Fix = 7`** · **`Should Improve = 4`** · **`Nice to Have = 0`** · **`Leave Alone = 0`**

---

## 一、独立复核实证基线（无网容器 + openEuler 22.03 裸机）

| 核验项 | 独立实测结果 | 状态 |
| :--- | :--- | :---: |
| Git 状态 / 冻结红线 | `HEAD == f201084`，`third_party/sglang == 4e155ecc` 洁净，`cost_families.json` 521 B / SHA `671453e4...298199` 纹丝不动，`git diff --check` 0 错，0 `.pyc`/`__pycache__`，0 NPU 卡秒 | 通过 |
| Ruff / AST 黑魔法扫描 | `/root/.local/bin/ruff check --no-cache src example` 全绿；`src/python` 全量 AST 扫描 `ast`/`compile`/`exec`/`settrace`/`_getframe` 命中 **0** | 通过 |
| 净室头/TU 与链接隔离 | `build/clean-stage2/stage1_headers.hpp.includes` 核验 25 公开头 + 27 净室 TU（0 `nlohmann/`、0 `core/legacy/`、0 `warning:`）；`build.ninja` 确认 `stage2_{templates,sglang}_consumer` 链接链不含 `prologue_core`；55/55 TU 全五告警 + `service_model.cpp` `-ffp-contract=off` + 0 OpenSSL | 通过 |
| 双静态 AArch64 ELF | `build/clean-stage2/{prologue,prologue_local_graphs}` 模式 `0555`，SHA-256 与 `build-receipt.md` 完全一致，`readelf -h -l -d -V` 0 `PT_INTERP`/0 `DT_NEEDED`/0 `DYNAMIC`，`--version-json` 裸机一致 | 通过 |
| 5 套确定性门（无网容器） | `ctest --show-only=json-v1` 精确 5 套件；3 个 C++ 测试二进制总墙钟 **0.0085 s**（`<2.0s`）；`ctest --parallel 5` 首次 2.00 s（wall 2.010 s）/ 二次 1.86 s；`self-check` wall **2.422 s**（`<5.0s`） | 通过（`stage2_template_closure` 逼近 2 s，见 `SI-04`） |
| 裸机 `sglang-contract` 与三旧命令 | 裸机 `prologue sglang-contract` 与 Python `sglang_contract().identity` 字节完全一致（14,150 B，raw SHA `1bd289b4...0f42e`，shared `120cb3f7...6d8f2f`）；`supplement-template`/`template-evidence`/`join-observation` 均报 `unknown command` | 通过 |
| **裸机对抗反例探针（Probes 1–6）** | **6/6 全部复现**：`patch_4e155ecc.py` 硬编码路径拒跑、`InterfaceId` 内部状态读写同摘要、无证父帧读槽被子帧写洗白、`overlap_qualifications` 固定常量误判 `disjoint`、`link-templates` 静默降级丢 `import_receipts`、`prebuilt_commit` 在 `members!=[] ∧ prebuilt_members==[]` 下崩溃 | **触发 7 项 `Must Fix`** |

---

## 二、值得保留的优秀设计

1. **严格单向净室 CMake 库链**：`prologue_contracts <- prologue_graph <- prologue_templates <- prologue_sglang` 彻底切断 `templates/` 与 `adapters/` 对 `nlohmann::json` 和 `core/legacy/` 的编译与链接依赖，并辅以独立消费者链接与全头/全 TU `-fsyntax-only -H` 审计，架构边界非常干净。
2. **彻底删旧与零黑魔法清退**：`supplement.cpp`、`families.cpp`、`adapters/sglang/serving.{hpp,cpp}`、`ObservedBranch`、旧 `alternatives`、`release_target_empty` 与三旧命令整链移除；`src/python` 彻底清零 `ast`/`compile`/`exec`/`settrace`/`_getframe`。
3. **数学精确的 `gather_copy_predicate`（`src/python/prologue/integrations/runtimes/pytorch/shared.py:12–29`）**：从第一性原理验证，`gathered.movedim(0, dim).reshape(output_shape)` 复制当且仅当 `numel > 0 ∧ peers > 1 ∧ shape[dim] > 1 ∧ ∃j < dim: shape[j] >= 2`，配合受检 `int64` 溢出断言，以纯线性谓词精确替换了旧乘积非线性守卫。
4. **`src/shared/sglang_contract.json` 九键闭表与零软链实体打包**：完整对齐蓝图 §4.2 8/3/2/1 集合通信分类、`reservation.ready`（`call/begin`）与 `transfer.complete`（`service/end`）及 Stage 3 IPC 词表；通过 `data-files` 规避跨目录软链问题，C++/Python 同源字节一致。
5. **`f201084` 旧成本边界隔离**：`work_costs.cpp` 用 `origin.legacy` 清晰隔离新符号化 `map_members`/`repeat` 工作（产生正常 `unseen_work` 缺口）与旧成本资产精确命中（`[20, 17]`），`cost_families.json` 纹丝不动。

---

## 三、核心问题深度剖析（按根因与严重度排序）

### `MF-01` [`Must Fix` · `D4/D5/D7` · Clause 9] 生产补丁器与 Dockerfile 硬编码代理临时目录 `/tmp/prologue-codex` 与 `build/clean-stage2`

- **位置**：
  - `src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:161–164`
  - `docker/images/sglang/Dockerfile:12–15`
  - `src/engine/tests/stage1.py:1547`
- **现象与实证**：
  - `patch_4e155ecc.py:161–164` 将合法目标路径写死为：
    `allowed_roots = (Path("/tmp/prologue-codex"), Path("/workspace/prologue/build/clean-stage2"), Path("/home/prologue/build/clean-stage2"))`
  - 裸机实测（Probe 1）：将 6 个 SGLang 文件复制到标准临时构建目录 `/tmp/neon-probe-*/sglang-copy` 并调用 `patch_4e155ecc.apply(copy, revision=REVISION)`，立即抛出 `ValueError: SGLang patch target must be a Stage 2 build copy`。
  - `docker/images/sglang/Dockerfile:12–15` 在正式镜像构建脚本中硬编码 `/tmp/prologue-codex/{sglang,patch_4e155ecc.py}` 且未在 `mv` 后清理 `/tmp/prologue-codex`。
- **根因与影响**：用“本机/本阶段/本智能体路径白名单”替代“禁止污染 git 工作树/子模块”的本质不变量。一旦进入 Stage 3（`build/clean-stage3`）、使用蓝图 §7.4 的 `/build/prologue` 路径或换机/CI 构建，`stage2_sglang_contract` 与镜像构建即刻失败。
- **更优方案**：移除机器与阶段硬编码白名单，直接校验本质安全不变量——拒绝 `(tree / ".git").exists()`、拒绝落在 `<repo>/third_party/sglang` 之下（`--repository` 传入时校验）、保留已有的 symlink 与 `st_nlink != 1` 校验；`Dockerfile` 改用中性临时路径（如 `/tmp/prologue-sglang-build`）并在构建层内清理；`stage1.py:1547` 改用默认临时目录或 `build_dir`。

---

### `MF-02` [`Must Fix` · `D2/D5` · Clause 9] `AllocationCapture.choice()` 仅在观察态写入 `frame.condition["allocation_branch"]`，导致观察与控制条件键永久失配且跨段泄漏

- **位置**：
  - `src/python/prologue/integrations/frameworks/sglang/shared/selection.py:74–75, 258–262`
  - `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:143–152`
  - `src/python/prologue/integrations/frameworks/sglang/control/resources.py:204–219`
  - `src/python/prologue/integrations/frameworks/sglang/shared/calls.py:70, 256`
- **现象与根因**：
  - `ResourceCalls.allocate`（`resources.py:149–151`）已在观察与控制两端对称设置 `frame.segment_facts["allocation"] = allocator._prologue_allocation.branch(...)`（且 `CallSegments.resume` 在每段清空 `segment_facts`）。
  - 但 `AllocationCapture.choice(pages)`（`selection.py:74–75`）在 `allocator_npu.py` 回调中额外写入 `self.frame.condition["allocation_branch"] = "extend_kernel" if pages < 200 else "extend_naive"`：
    1. **观察/控制双端断链**：控制态 `PageAllocator.alloc_extend`（`control/resources.py:204–219`）完全不调用 `allocator_choice`，因此观察态编译出的 `allocation` 模板 `entry.condition` 必含 `"allocation_branch"`，而控制态提交的 `condition` 永远不含该键——在 `TemplateSelection::select_result` 精确匹配 `roots_.find({action, condition})` 时 100% 触发 `no_declared_candidates` 缺口；
    2. **跨段污染**：`frame.condition` 在 `suspend`/`resume` 间不清空，若 `alloc_extend` 后存在续段则 `"allocation_branch"` 泄漏至无关续段；
    3. **魔数分裂**：硬编码 `200` 而非复用 `AllocationABI.extend_branch(pages)`。
- **更优方案**：删除冗余的 `frame.condition["allocation_branch"]` 键，让 `AllocationCapture.choice(pages)` 统一写入/核验唯一的 `frame.segment_facts["allocation"] = AllocationABI.extend_branch(pages)`（并在 `ResourceCalls.allocate` 中断言与计算分支一致，或在 `PageAllocator.alloc_extend` 中对称触发校验）。

---

### `MF-03` [`Must Fix` · `D2/D5` · Clause 9] `pp_async_batch_depth` 在 C++ 会话与原生控制器链路被静默丢弃，真实仿真永远退化为 `0`

- **位置**：
  - `src/python/prologue/integrations/frameworks/sglang/shared/configuration.py:105`
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/target.py:108`
  - `src/engine/core/serving/sglang_session.cpp:80–100`
  - `src/engine/core/serving/controller/native.hpp:40–46`
  - `src/engine/core/serving/controller/native.cpp:49–58`
  - `src/python/prologue/integrations/frameworks/sglang/control/scheduler.py:160`
- **现象与根因**：
  - `NativeConfiguration.settings()` 与 `acquisition/target.py:108` 已将 `pp_async_batch_depth` 写入 `task.json` 的 `instances[*].settings`，`NativeScheduler.control_args()` 也尝试读取 `settings.get("pp_async_batch_depth", 0)`。
  - 然而 `sglang_session.cpp:80–100` 读取 `settings` 时完全忽略 `pp_async_batch_depth`，`NativeInstance`（`native.hpp:40–46`）无该字段，`NativeController`（`native.cpp:49–58`）向 Python 控制进程下发的 `configure.instances[*].settings` 中根本不包含 `pp_async_batch_depth`！
  - 结果：任何 `pp_async_batch_depth > 0` 的真实 `prologue serve` 任务都会静默回落为 `0`，直接违背 `spec.md` 第 9 条“贯通 `pp_async_batch_depth` 配置（`L = pp_size + pp_async_batch_depth`）”。
- **更优方案**：在 `sglang_session.cpp` 读取并校验非负 `pp_async_batch_depth`（含 `pp + depth` 受检 `int64` 溢出）、存入 `NativeInstance` 并经 `native.cpp` 下发至 `configure` 消息，在测试中端到端验证非零 `pp_async_batch_depth` 贯通到达 `NativeScheduler`。

---

### `MF-04` [`Must Fix` · `D2/D5/D9` · Clause 9] 运行期 `native_patch.verify_loaded()` 在采集插件入口未接通、在调用点因延迟导入空转且全套测试零覆盖

- **位置**：
  - `src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:21–83`
  - `src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:40–77`
  - `src/python/prologue/integrations/frameworks/sglang/observation/plugin.py:10–50`
- **现象与根因**：
  1. **主采集路径未调用**：真实 SGLang 采集插件（`observation/plugin.py`）仅调用 `HookTable.install()` 注册钩子，由 SGLang 自身执行 `HookRegistry.apply_hooks()`，从未调用 `HookTable.apply()`，导致 `verify_loaded()` 在主采集链路**完全不执行**；
  2. **延迟导入导致空转**：即使在 `HookTable.apply()`（`hooks.py:62`），`verify_loaded()` 也在 `registry.apply_hooks()` 导入目标模块**之前**运行，而 `native_patch.py:48–83` 全部 6 个模块、patch 标记、owner/alias（`schedule_batch.alloc_for_extend`、`allocator_npu.alloc_extend_naive`）与签名校验全受 `if module is not None:` 守卫——尚未加载的模块全部静默跳过；
  3. **零测试覆检**：`grep` 证实 `verify_loaded` 与 `native_patch` 在 `src/engine/tests/` 中出现 **0 次**，Clause 9 规定的运行期 `unsupported_abi` 校验完全未经验证。
- **更优方案**：在 `HookTable.install()` 中先校验 `patched_source_root()`（修订号与磁盘补丁后 SHA-256），并在 `apply_hooks()` 之后及首个回调激活前对当前模式所需模块强制执行非空加载态校验（补丁标记 + 模块路径 + owner/alias + 签名），失配立报 `ContractError(ErrorCode.UNSUPPORTED_ABI)`；在 `stage2_sglang_contract` 补齐正例及 revision/补丁 ID/来源/alias/签名 5 类 `unsupported_abi` 负例测试。

---

### `MF-05` [`Must Fix` · `D5` · Clause 7] `map_members` 空序列判定错查 `work["members"]` 而非声明的 `map_members.input`，导致 `prebuilt_commit` / `prebuilt_result` 在 `K = 0` 分段直接崩溃

- **位置**：
  - `src/engine/core/templates/instance.cpp:204–216`
  - `src/python/prologue/integrations/frameworks/sglang/shared/resources.py:370–375`
- **现象与实证（Bare-Metal Probe 6）**：
  - `prebuilt_commit` 与 `prebuilt_result` 声明的 `map_members.input` 是 `"prebuilt_members"`，但 `instance.cpp:204` 写死为：
    `const bool empty = definition.empty_members_no_effects && admitted_members(*graph_.scopes.back().info.work).empty();`（仅检查 `work["members"]`！）。
  - 在真实 `process_prebuilt` 中，当 `cache_unfinished_req` 挂起循环前分段时，`work["members"]` 为整个批（非空），而该分段的 `work["prebuilt_members"]` 为 `[]`（`K = 0`）。
  - 裸机实测复现：对 `prebuilt_commit` 模板以 `members=[r0]`、`prebuilt_members=[]` 执行 `prologue instantiate`，因 `empty` 误判为 `false` 未折叠事件边界且无成员边，直接触发 `CoarseGraph::validate()` 崩溃：`rc=1, {"code":"invalid_value","detail":"serial resource has incomparable or discontinuous event boundaries","pointer":""}`。
- **更优方案**：当 `definition.map_members` 存在时，按 `definition.map_members->document().at("input")` 对应数组判空（仅在无 `map_members` 时回退 `admitted_members`），并在 `stage2_template_closure` 补充 `members` 非空且 `prebuilt_members == []` 的回归用例。

---

### `MF-06` [`Must Fix` · `D3/D5` · Clauses 4, 5, 6] 模板核心形式化判据三处同源健全性漏洞（实测全部复现）

以下三处漏洞共享同一根因——**形式化摘要/权限/不交判据依赖局部表层语法匹配，而非语义不变量**，均已在裸机 `build/clean-stage2/prologue` 实证复现：

1. **`MF-06a` · `InterfaceId` `boundary_effects` 内部状态访问盲区（`src/engine/core/templates/identity.cpp:157–176`）**
   - `effect()` 仅在 `port.event.document() == access.start/finish.document()` 时写入 `boundary_effects`。真实 SGLang 作用域的状态读写发生在内部事件（`call.enter -> access.start..access.finish -> call.return`）或子帧中，导致 `boundary_effects` 恒为 `[]`。
   - **裸机实证（Probe 2）**：两个作用域仅在内部事件 `2..8` 上分别执行 `slot_access = read` 与 `slot_access = write`（`state_slots` 均声明 `["read", "write"]`），实测二者 `boundary_effects` 均为 `[]` 且产生**完全相同的 `InterfaceId`**！
   - **修复**：按作用域及其递归子帧的真实 `kv_accesses` / `slot_accesses` 导出语义状态效应（绑定其可见入口/出口边界或声明槽位及读写模式），不得用端口事件语法相等过滤掉内部状态副作用。
2. **`MF-06b` · `verify_rebindings` 漏继承无 `rebinding` 父帧的 `state_slots`，导致子帧越权写洗白（`src/engine/core/templates/bindings.cpp:128–205`）**
   - `verify_rebindings` 仅在 `frame.rebinding` 存在时才更新传入子帧的 `effective` 权限表。观测根帧 `A` 没有 `rebinding`（仅在 `A.state_slots` 声明了只读 `["read"]`），子帧 `B` 携带自宣 `source_delegable=["read","write"], grant=["write"]` 证书并执行 `write` 时，`inherited.find(key)` 为空，校验静默放行！
   - **裸机实证（Probe 3）**：根作用域 `1` 仅持 `state_slots=["read"]`（无 `rebinding`）、子作用域 `2` 自宣 `write` 证书并写槽，执行 `prologue compile-templates` 返回 **`rc=0`**！
   - **同源缺口**：`adapters/sglang/templates.cpp:433`（`link_serving_libraries`）调用 `leaves.add(body, call, *bindings)` 未传 `source.resources`，使 `local.cpp:109` 中 `certified = false`，绕过 `RebindingCertificate` 构造与资源/通信证书校验。
   - **修复**：对无 `rebinding` 的帧（如根帧）也将其 `state_slots` 权限与 `pool_generations` 写入/收窄到 `effective` 后再下传子帧；统一为跨库导入闭合叶生成并校验证书。
3. **`MF-06c` · `overlap_qualifications` 对含 `fixed` 常量的重叠冲突候选误证为 `"disjoint"`（`src/engine/core/templates/selection.cpp:575–606`）**
   - `overlap_qualifications` 默认 `status = "disjoint"` 且仅在 `a.parameters == b.parameters` 时执行证明，忽略了调用方可见参数集是 `parameters \ fixed`（`fixed` 由 `frame.constants` 绑定）。
   - **裸机实证（Probe 4）**：Entry 0（`parameters=["x"], fixed=[], repeat_count=1`）与 Entry 1（`parameters=["c","x"], fixed=["c"], constants={"c":7}, repeat_count=2`）对同一 `(action, condition)` 在调用 `{"x": 1}` 时 `query-template` 明确报 **`ambiguous_template`**，但 `addressed_document` 的 `bindings.overlaps` 却将同一对候选标为 **`"status": "disjoint"`**！
   - **修复**：按调用方可见参数集 `parameters \ fixed` 比较；对可见参数相同但各自绑定不同 `fixed` 常量的候选，先用各自 `constants` 代换各自守卫再联合求交证明；且任何未完成不交证明的情形默认标 `"unproven_template"`，严禁默认标 `"disjoint"`。

---

### `MF-07` [`Must Fix` · `D3/D5` · Clause 5] `CacheInputs` 与 `ResourceCalls.prefix` 仍使用不保证整除的松弛和式守卫

- **位置**：`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:41–52, 275–284`
- **现象与推导**：
  - `spec.md` 第 5 条明确禁止：*"分页对齐与余数在具型参数生产边缘受检计算并导出有界整数关系，**禁止只写不保证整除的松弛和式**"*。
  - 当前实现仅生成：
    `["eq", ["add", "cache_aligned_tokens", "cache_tail_tokens"], "cache_tokens"], ["le", 0, "cache_tail_tokens"], ["lt", "cache_tail_tokens", "page_size"]`（`prefix` 同理）。
  - **数学反例**：令 `page_size = 16, cache_tokens = 20`，非法非对齐值 `cache_aligned_tokens = 15, cache_tail_tokens = 5`（`15 % 16 != 0`）使全部合取项为 `True`！
- **更优方案（第一性原理精确线性表达）**：`page_size = P` 在每条模板作用域中是已知正整数常量（固定于域实现）。以整数页数 `cache_pages = cache_tokens // P`（`query_pages = query_tokens // P`）与余数 `cache_tail_tokens = cache_tokens % P` 参数化，导出常量系数线性欧几里得除法守卫：
  - `["eq", "page_size", P]`
  - `["eq", ["add", ["mul", P, "cache_pages"], "cache_tail_tokens"], "cache_tokens"]`
  - `["le", 0, "cache_tail_tokens"]`, `["lt", "cache_tail_tokens", P]`
  - `["eq", "cache_pages", 0]` 或 `["lt", 0, "cache_pages"]`
  - 由带余除法唯一性定理，该纯线性谓词既 100% 满足 `require_linear_guard` 与 `guard.cpp` 常量系数线性约束，又充要保证 `P | (tokens - tail)`，彻底消除松弛和式伪解。

---

### `SI-01` [`Should Improve` · `D3/D4/D8` · Clause 3 & Blueprint §7.5] 消除双模板格式并存、`link-templates` 静默降级与 `addressed_document` 包裹全量 `legacy_projection` 空壳

- **位置**：`src/engine/tools/commands.cpp:289–290, 394–395`、`src/engine/core/templates/library.cpp:411–424`、`src/engine/core/templates/identity.cpp:69, 209`、`src/python/prologue/host/libraries/release.py:24–65, 98–126`、`src/python/prologue/host/acquisition/production.py:221`、`src/python/prologue/integrations/frameworks/sglang/acquisition/recipes/scheduler.py:415`。
- **现象与实证（Bare-Metal Probe 5）**：
  1. `link-templates`（`commands.cpp:290`）输出 `library.document()`（旧 v1 格式），将输入的 `schema_version: 2`、`objects`、`sglang_contract_digest` 与 `import_receipts` 静默剥离丢失；
  2. `production.py:221` 与 `scheduler.py:415` 仍调用旧命令 `prologue templates` 而非 `prologue compile-templates`，同一制品保留两套公开 CLI/文件格式；
  3. `addressed_document` 在 `bindings.legacy_projection` 内原样复制整份旧 v1 库，`TemplateLibrary::read()` 仅从 `legacy_projection` 反序列化而不真正从 5 层 `objects` 解码，且未在 `TemplateLibrary::read()` 内部自检 `sglang_contract_digest`；`objects.frames.*.pool_slots` 把整份 `frame.local_document()` 塞入 `pool_slots` 键下，语义名不副实。
- **建议**：在 Stage 2 先将 `link-templates` 与 `production.py` / `scheduler.py` 统一切至 v2 `addressed_document`（保留 `import_receipts` 与 `sglang_contract_digest`），在 `TemplateLibrary::read()` 显式校验 `sglang_contract_digest`，并在 Stage 3/6 演进清单中彻底拆除 `legacy_projection`、实现 5 层对象直接解码。

---

### `SI-02` [`Should Improve` · `D2/D5` · Clause 7] `lower_member_calls` 同分支一致性校验过浅，且 `compatible_boundary` 跨分支连边受限于全端口一致

- **位置**：`src/engine/core/templates/production.cpp:263–266`、`src/engine/core/templates/instance.cpp:306–312`。
- **问题**：同 `tag` 的多个成员仅比较了 `definition`/`resources`/`state`/`guard`，未比对嵌套 `children`、`constants`、`state_slots`、`communication` 与 `call.arguments`；而实例化时 `compatible_boundary` 要求两成员分支 `source.ports == target.ports`，若不同分支的成员携带不同数据端口，异序排列时会静默丢失 `Order` 边。
- **建议**：在 `lower_member_calls` 递归比对完整成员帧结构（剔除局部成员位置后一致），并在 `instance.cpp` 按控制进出口边界兼容性连接相邻 `Order` 边而非要求非控制数据端口全同。

---

### `SI-03` [`Should Improve` · `D2/D4` · Clause 8] `sglang_contract.json` `action_kinds` 尚未完全覆盖现役根动作名，且 `sglang_contract.py` 硬编码 `/opt/prologue/control`

- **位置**：`src/shared/sglang_contract.json:5–162`、`src/engine/adapters/sglang/templates.cpp:262–286`、`src/python/prologue/common/sglang_contract.py:23–24`。
- **问题**：现役 `NativeTemplates::describe` / `resources.py` / `tensor_transfers.py` 产出的根动作名（如 `transfer_send`、`transfer_receive`、`cache_match`、`cache_insert`）未登记在 `sglang_contract.json` 的 `action_kinds` 中，且 C++ 编译端尚未用 `sglang::contract()` 校验根动作名；`sglang_contract.py:23` 硬编码 `Path("/opt/prologue/control")` 而非对非 `site-packages` 目录通用检查 `(package_root / SHARE).is_file()`。
- **建议**：在 Stage 3 Worker 握手启用严格词表核验前补齐并校验全部现役根动作词表，泛化 `sglang_contract.py` 打包路径探测。

---

### `SI-04` [`Should Improve` · `D5/D7/D9` · Clauses 6, 10] `LibraryStore.publish` 越权回滚测试未触达 `import-templates` 路径，且 `stage2_template_closure` 墙钟贴近 2 s 上限

- **位置**：`src/engine/tests/stage2.py:878–888`。
- **问题**：`stage2.py:878–888` 构造的 `denied` 含非法内部委托，在 `TemplatePublication.observe` 调 `compile-templates` 时即失败，未真正触达 `TemplatePublication.assemble -> import-templates` 跨库导入越权拒绝及事务回滚；同时 `stage2_template_closure` 多次冷启进程使无网 `ctest --parallel 5` 首次达 2.00 s（二次 1.86 s），余量偏紧。
- **建议**：增加“合法单库闭合叶写观察导入至仅授读目标库”用例覆盖 `import-templates` 拦截回滚，并复用夹具中间产物将 CTest 稳定压至 `<1.5s`。

---

## 四、九维质量评估总表

| 维度 | 评级 | 核心证据与短板摘要 |
| :--- | :---: | :--- |
| **D1 目标与问题定义** | `A` | 严格紧扣 Stage 2 三大净室包与零黑魔法降维目标，未引入伪需求 |
| **D2 能力与功能完备性** | `C` | `pp_async_batch_depth` 在 C++ 服务层断裂（`MF-03`）、`verify_loaded()` 主采集入口未接通（`MF-04`）、`allocation_branch` 观察/控制错位（`MF-02`） |
| **D3 原理与方案合理性** | `C` | `gather_copy_predicate` 与离线 SHA 锁定回调方向优秀，但 `CacheInputs` 仍用非整除松弛和式（`MF-07`）、模板形式判据存在三处语义漏洞（`MF-06`）、v2 暂挂全量 `legacy_projection`（`SI-01`） |
| **D4 架构与抽象设计** | `B` | 净室四库单向链与头文件隔离优秀，但存在机器路径硬编码入库（`MF-01`）与双格式/静默降级残留（`SI-01`） |
| **D5 逻辑与语义正确性** | `D` | 6 项实测复现的逻辑错误/边界崩溃/权限绕过/条件失配（`MF-01`–`MF-07`） |
| **D6 代码实现质量** | `B` | 代码整体清晰紧凑、五告警零警告、Ruff 全绿；局部存在浅层比对与冗余条件键 |
| **D7 非功能性质量** | `C` | 双静态 AArch64 ELF 裸机便携性优秀，但 `patch_4e155ecc.py` 路径白名单直接破坏跨目录/跨阶段可移植性（`MF-01`） |
| **D8 可维护性与可演进性** | `C` | 删旧干净，但硬编码 `clean-stage2` 会在 Stage 3 立即炸毁测试；`legacy_projection` 需防固化为永久技术债 |
| **D9 验证与可信度** | `C` | 离线/裸机/双镜像验证框架扎实，但漏测 `verify_loaded()`、`pp_async_batch_depth` 端到端、`allocation` 控制对拍、非 `clean-stage2` 路径及 `prebuilt_members=[]` |

---

## 五、问题处置分级汇总表

| 编号 | 级别 | 维度 | 精准位置 | 一句话根因与收敛动作 |
| :--- | :---: | :---: | :--- | :--- |
| **`MF-01`** | **应当修复** | `D4/D5/D7` | `patch_4e155ecc.py:161–164`; `sglang/Dockerfile:12–15`; `stage1.py:1547` | 移除 `/tmp/prologue-codex` 与 `build/clean-stage2` 硬编码白名单，改检 `.git`/子模块本质不变量并清理 Dockerfile 临时路径 |
| **`MF-02`** | **应当修复** | `D2/D5` | `sglang/shared/selection.py:74–75`; `control/resources.py:204–219` | 移除仅观察态写入且跨段泄漏的 `frame.condition["allocation_branch"]`，统一走双端对称的 `segment_facts["allocation"]` + `AllocationABI.extend_branch` |
| **`MF-03`** | **应当修复** | `D2/D5` | `sglang_session.cpp:80–100`; `controller/native.{hpp,cpp}:40–58` | 贯通读取、校验并下发 `pp_async_batch_depth` 至 Python `NativeScheduler`，补齐端到端测试 |
| **`MF-04`** | **应当修复** | `D2/D5/D9` | `abi/native_patch.py:21–83`; `abi/hooks.py:40–77`; `observation/plugin.py` | 接通主采集插件与钩子后运行期非空模块校验（revision/patch ID/路径/alias/签名），在 `stage2.py` 补全 `unsupported_abi` 正负例 |
| **`MF-05`** | **应当修复** | `D5` | `core/templates/instance.cpp:204–216` | `empty_members_no_effects` 改按 `map_members.input`（而非写死 `members`）判空，消除 `prebuilt_members=[]` 实例化崩溃 |
| **`MF-06`** | **应当修复** | `D3/D5` | `identity.cpp:157–176`; `bindings.cpp:128–205`; `selection.cpp:575–606`; `adapters/sglang/templates.cpp:433` | 补齐内部/子帧状态访问进 `boundary_effects`；根/无证帧 `state_slots` 下传 `effective` 并为跨库导入签发证书；`overlap_qualifications` 按 `parameters \ fixed` 判定且未证默认 `unproven_template` |
| **`MF-07`** | **应当修复** | `D3/D5` | `sglang/shared/resources.py:41–52, 275–284` | 用常量系数 `P * pages + tail == tokens` 线性欧几里得除法守卫替换不保证整除的松弛和式 |
| **`SI-01`** | **建议改进** | `D3/D4/D8` | `commands.cpp:289–290,394–395`; `library.cpp:411–424`; `production.py:221`; `scheduler.py:415` | `link-templates` 保持 v2 输出与 `import_receipts`、统一生产/采样调用 `compile-templates`、`read()` 内自检合约摘要并规划拆除 `legacy_projection` |
| **`SI-02`** | **建议改进** | `D2/D5` | `production.cpp:263–266`; `instance.cpp:306–312` | 加深 `lower_member_calls` 同 tag 成员帧递归一致性校验；放宽 `compatible_boundary` 仅比对控制进出口 |
| **`SI-03`** | **建议改进** | `D2/D4` | `sglang_contract.json:5–162`; `sglang_contract.py:23–24` | 对齐现役根动作词表（`transfer_send`/`transfer_receive`/`cache_match`/`cache_insert`）并泛化非 `site-packages` 路径探测 |
| **`SI-04`** | **建议改进** | `D5/D7/D9` | `src/engine/tests/stage2.py:878–888` | 补充经 `import-templates` 路径的跨库写越权回滚测试，优化夹具复用以扩大 CTest `<2.0s` 余量 |
