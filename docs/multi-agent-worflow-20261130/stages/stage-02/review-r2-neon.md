# Stage 2 Step 4R 独立盲审报告 · `reviewer-neon`（原理与最小性检察官）

> **审查角色**：`reviewer-neon`（原理与最小性检察官，模型 `gemini-4-neon-xhigh`，严格只读，未阅任何同行 `review-r2-*.md`）  
> **审查基线**：`refactor/clean-architecture` @ `f201084f3a7b192400c4d9ccda715006491735f3` + Step 3R Wave 1–4 工作区改动（`third_party/sglang` gitlink `4e155ecc31af486c2878af4943a41c8378f69525` 洁净）  
> **审查依据**：`docs/review-contract.md`（主审 `D1`、`D2`、`D3`、`D4`、`D8` + 最小性/最优性反事实与实证反例核验）及 `stages/stage-02/rulings-r1.md`（23 项追责清单 + Wave 4 交付门）  
> **审查结论**：**`Grade: C+`（`Must Fix = 4`，`Should Improve = 2`，`Nice to Have = 0`，`Leave Alone = 1`）** —— Step 3R 高质量闭环了 **19/23 项** 裁决条目及全部 Wave 4 净室构建/性能门（Round 1 全部 6 组裸机反例已转绿），但在独立源码穿透与裸机对抗实证中复现 **4 项小切口、高确定性的新发/遗漏 `Must Fix`**（均无需返工架构，可一次性外科手术式收口至 `Must Fix = 0`）。

---

## 一、执行摘要与总体判定

| 维度 | 结论 | 核心证据 |
| :--- | :---: | :--- |
| **Round 1 23 项裁决闭环度** | **19/23 完全闭环，4 项存在局部缺口** | `J-MF-02/03/05/06/07/09/10/11/12`、`J-SI-02/03/04/05`、`J-NH-01`、`RC-24/26` 及 Wave 4 全部实证闭环；4 项局部缺口对应下方 `MF-R2-01..04`（分别落于 `J-MF-01` 消费侧、`RC-23/J-MF-13`、`J-MF-04`、`J-MF-08`）。 |
| **Wave 4 制品与离线门实证** | **PASS（字节级核验一致）** | 双 `0555` `-static` AArch64 ELF SHA-256 与 `build-receipt.md`（v2）比特一致；`25` 头 + `27` 净室 TU 零 `nlohmann/`/`core/legacy/`/`warning:`；`55/55` 自有 TU 全开五项警告 + `-ffp-contract=off`；两个独立消费者零 `prologue_core`、零 OpenSSL；3 个 C++ 测试二进制累计 **`0.0105s`**（`< 2.0s`）；`prologue self-check` 5/5 通过、外部单调墙钟 **`2.3655s`**（`< 5.0s`）；`cost_families.json` 冻结 `521 B`（`671453e4...`）；Ruff、`git diff --check`、零 `.pyc` 全绿。 |
| **架构最小性与演进性（D3/D4/D8）** | **显著提升** | 消除了 `allocation_branch` 双轨、硬编码路径白名单、观测短路线、遗失 `import_receipts`、宽松分页和守卫等核心隐患；剩余 4 项 `Must Fix` 均为 5–15 行级别局部精确修补，不涉及架构推倒。 |

---

## 二、4 项 `Must Fix` 问题单（均已裸机实证复现）

### `MF-R2-01`（`D2/D4`，对应 `J-MF-01` 消费侧遗漏）：`LibraryRelease.summarize()` 在全部 Stage 2 v2 发布库上必崩 `KeyError: 'definitions'`

- **精确位置**：
  - `src/python/prologue/host/libraries/release.py:229-231`（`TemplateCatalog.select()` 现优先返回 `shard.get("manifest", shard["body"])`，即 v2 寻址清单 `manifests/<key>.json`）
  - `src/python/prologue/host/libraries/release.py:324-332`（`LibraryRelease.summarize()` 直接索引 `read_json(path)["definitions"]`）
  - `src/python/prologue/host/cli/commands/library.py:58-59`（公开 CLI `prologue library inspect <dir>` 直接调用 `LibraryRelease(args.libraries).summarize()`）
- **根因分析**：
  Wave 2 将发布分片升级为 v2 寻址清单并使 `TemplateCatalog.select()` 优先返回 `manifests/<key>.json`。该 v2 顶层键集合为 `{"kind", "schema_version", "sglang_contract_digest", "objects", "entry_index", "bindings", "import_receipts"}`，**无顶层 `"definitions"` 键**。`LibraryRelease.summarize()` 未经 `template_projection()`（或 `objects["definitions"]`）解包，导致 100% 的 Stage 2 新发布库在 `prologue library inspect` 时直接抛出 `KeyError`。
- **裸机实证复现（Probe A）**：
  使用 `LibraryStore.publish()` 发布合法 Stage 2 v2 库后调用 `rel.summarize()`：
  ```text
  summarize() CRASHED: KeyError: KeyError('definitions')
  ```
- **最小修复方案**：
  在 `release.py:328` 对 `read_json(path)` 经 `template_projection(...)` 校验并读取其 `definitions`（对 legacy shard 中的 `{"id", "object"}` 仍取 `object`，对 v2 清单同步校验完整性并计算 `content_id(DigestDomain.TEMPLATE, definition)` 或直接汇总 `objects["definitions"]` 键），并在 `stage2.py` 补测 `before.summarize()` 回归断言。

---

### `MF-R2-02`（`D1/D2`，对应 `RC-23` / `J-MF-13` 遗漏）：活跃 PP 根动作 `transfer_send_wait` 与 `transfer_receive_wait` 未登记于 `sglang_contract.json`，现被 `require_action()` 硬拒绝

- **精确位置**：
  - `src/python/prologue/integrations/frameworks/sglang/observation/tensor_transfers.py:32,121-126`（`TransferWork.wait()` 在 `parent == 0` 根层发射 `role = f"transfer_{self.direction}_wait"`）
  - `src/python/prologue/integrations/frameworks/sglang/control/workers.py:39-43`（`TransferWork.wait()` 提交根动作 `self.scheduler.action(f"transfer_{self.direction}_wait", {}, work)`）
  - `src/python/prologue/integrations/frameworks/sglang/acquisition/host_calls.py:60`（明确归类 `role in {"transfer_send_wait", "transfer_receive_wait", "signal_wait"}`）
  - `src/engine/adapters/sglang/templates.cpp:262-264`（`require_action(info.role)` 对所有根作用域强制查表）
  - `src/engine/adapters/sglang/contract.cpp:175` 与 `src/python/prologue/host/libraries/release.py:104`（加载/校验模板库时同样逐条执行 `require_action`）
  - `src/shared/sglang_contract.json:5-178`（已登记 `transfer_send`/`transfer_receive`，但遗漏 `transfer_send_wait`/`transfer_receive_wait`）
- **根因分析**：
  Step 3R 补齐了 `RC-23` 点名的 4 项动作并开启了双端 `require_action()` 强拒，但全库穷举观测/控制层全部 `parent == 0` / `action=True` 根动作后发现：PP 服务中 `torch.distributed.isend/irecv` 返回句柄的 `.wait()` 会发射并调度 `transfer_send_wait` 与 `transfer_receive_wait` 两个活跃根动作。由于该两项未录入 `sglang_contract.json`，**所有包含 PP 异步传输等待的真实捕获现在都会在 `compile-templates` 阶段硬失败**。
- **裸机实证复现（Probe B）**：
  将 `stage1.py` 基准观测根作用域角色分别设为 `transfer_send`、`transfer_receive`、`transfer_send_wait`、`transfer_receive_wait` 后运行 `build/clean-stage2/prologue compile-templates`：
  ```text
  transfer_send:         rc=0
  transfer_receive:      rc=0
  transfer_send_wait:    rc=1 stderr={"code":"invalid_reference","detail":"unknown SGLang structural action: transfer_send_wait","pointer":"/action"}
  transfer_receive_wait: rc=1 stderr={"code":"invalid_reference","detail":"unknown SGLang structural action: transfer_receive_wait","pointer":"/action"}
  ```
- **最小修复方案**：
  在 `src/shared/sglang_contract.json` 的 `action_kinds` 登记 `transfer_receive_wait` 与 `transfer_send_wait`（如 `role: "communication"`），重新生成嵌入式合约字节并重编双静态 ELF，同时在 `stage2_sglang.cpp` 与 `stage2.py` 补充覆盖断言（注：本轮全仓 grep 确认除此两项外，其余全部根动作均已登记无遗漏）。

---

### `MF-R2-03`（`D3`，对应 `J-MF-04` 泛化完备性/正确性缺陷）：`K = 1` 观测编译的 `map_members` 模板在 `query-template(K = 2)` 声称 `covered`，但 `instantiate(K = 2)` 必崩 `CoarseGraph::validate()`

- **精确位置**：
  - `src/engine/core/templates/production.cpp:369-384`（`lower_member_calls` 仅从实际观测到的相邻成员对 `to->second == from->second + 1` 生成 `adjacent = true` 的 `member_edges`；当原始样本 `K = 1` 时，`adjacent` 边为空）
  - `src/engine/core/templates/production.cpp:509-512`（对 `prebuilt_map` 省略了 `members`/`input_tokens` 长度守卫，即使 `K = 1` 未观测任何 `adjacent` 顺序边）
  - `src/engine/core/templates/instance.cpp:317-338`（实例化 `Relation::Order` 时仅在 `index == 0` 连接 `call.enter -> member[0]`、仅在 `index + 1 == size` 连接 `member[size-1] -> call.return`；在缺少 `adjacent` 边且 `K >= 2` 时，`member[0].exit` 与 `member[1].enter` 完全断开）
- **根因分析**：
  在真实 PD 解耦解码服务中，单请求预构建批（`K = 1`）是常见常规样本。由 `K = 1` 编译出的 `prebuilt_prepare`/`prebuilt_commit`/`prebuilt_result` 模板虽然 `member_edges` 中没有任何 `adjacent` 边，但 `selection.cpp` 与 `query-template` 仍对 `K = 2` 返回 `status: "covered"`；随后 `instantiate()` 生成的 `CoarseGraph` 中 `member[0]` 与 `member[1]` 之间无序边、在同一串行主机线程上不可比较，触发 `CoarseGraph::validate()` 崩溃。这直接违背了模板系统“**`query-template == covered` 必保证可合法实例化**”的核心正确性契约。
- **裸机实证复现（Probe C / C2）**：
  构造 `K = 1` 的合法 `prebuilt_prepare` 与 `prebuilt_commit` 观测，经 `compile-templates` 编译后再以 `K = 2` 调用 `query-template` 与 `instantiate`：
  ```text
  query-template(K=2) on K=1 template: {'interface_id': 'ff064df1173d5243fe1e802f86fa1ca13cdf061d50e2a58cf06eedd060e87b85', 'status': 'covered'}
  instantiate(K=2) on K=1 prebuilt_prepare: rc=1 stderr={"code":"invalid_value","detail":"serial resource has incomparable or discontinuous event boundaries","pointer":""}
  instantiate(K=2) on K=1 prebuilt_commit:  rc=1 stderr={"code":"invalid_value","detail":"serial resource has incomparable or discontinuous event boundaries","pointer":""}
  ```
- **最小修复方案（第一性原理二选一，推荐选项 A）**：
  - **选项 A（不猜未观测边，最守原则）**：当 `body.map_members` 存在非相邻 `Relation::Order` `member_edges` 但无任何 `adjacent = true` `Order` 边（即仅观测过 `K = 1` 而无相邻成员交互证据）时，在 `selection.cpp:388-397` 拒绝 `expanded.children.size() > 1`（返回 `unmatched_conditions`，诚实触发 `K >= 2` 样本采集），同时在 `instance.cpp` 同步断言防错；与当前 `K = 0` 样本拒接 `K >= 1` 的保守语义完全对称。
  - **选项 B（仅当同串行资源首尾成对时派生）**：若 `member_edges` 存在唯一的 `Order` 入边 `s -> m.in` 与出边 `m.out -> t` 且位于同一串行资源，由编译器/校验器明确构造或拒绝不完整 `adjacent` 边。无论选 A 或 B，都须在 `stage2.py` 补加 `K = 1 -> K = 2` 回归用例。

---

### `MF-R2-04`（`D2/D3`，对应 `J-MF-08` 迟加载模块门禁缺口）：已 `checked = True` 的 `HookTable.gated` 回调及全部 `native_callbacks.*` 入口会绕过迟加载模块的 `verify_loaded()` 核验

- **精确位置**：
  - `src/python/prologue/integrations/frameworks/sglang/abi/hooks.py:83-94`（`HookTable.gated` 在某回调首次执行成功后将局部闭包变量 `checked` 置为 `True`，此后不再调用 `verify_loaded()`）
  - `src/python/prologue/integrations/frameworks/sglang/abi/native_callbacks.py:15-43,70-71`（`prefix_value`、`member_scope`、`allocator_choice`、`prebuilt_member`、`pp_slot` 仅调用 `raise_if_failed()`，从不触发 `verify_loaded()`）
  - `src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:60-110`（`_verify_loaded()` 仅校验当下已在 `sys.modules` 中的模块，对尚未导入的模块直接跳过）
  - 上游真实迟加载事实：`third_party/sglang/python/sglang/srt/model_executor/model_runner_kv_cache_mixin.py:847` 在 `load_plugins()` / `HookRegistry.apply_hooks()` 之后、执行 `build_kv_cache` 期间才延迟导入 `sglang.srt.hardware_backend.npu.allocator_npu`。
- **根因分析**：
  `rulings-r1.md`（`J-MF-08`）明确要求覆盖“**迟加载模块**在首个实际业务回调执行前完成完整补丁来源、owner、alias 与签名核验”。当某已挂钩回调在 `allocator_npu` 尚未进入 `sys.modules` 时先跑了一次，`checked` 永久变为 `True`；此后若 `allocator_npu`（或其他 6 补丁目标模块）被延迟导入且来源/marker/签名异常，该回调的后续执行以及全部 `native_callbacks.*`（包括 `allocator_choice`）均不会再次触发 `verify_loaded()`，放任未验证的迟加载原生代码运行。
- **裸机实证复现（Probe D2）**：
  先运行一次 `HookTable.gated` 回调使其 `checked = True`，随后向 `sys.modules` 注入未打补丁/篡改路径的迟加载 `sglang.srt.hardware_backend.npu.allocator_npu` 模块：
  ```text
  D2 BUG CONFIRMED: gated callback ran 2 times & native_callbacks ran WITHOUT raising! _failure=None
  D2 direct verify_loaded() catches it: unsupported_abi: loaded module has an unverified patch origin: sglang.srt.hardware_backend.npu.allocator_npu
  ```
- **最小修复方案（$O(1)$ 快路径，既快又无死角）**：
  在 `native_patch.py` 内缓存已验通过的 **受监视模块对象快照**（对固定 8 个 `sglang.srt.*` 模块名取 `tuple(sys.modules.get(name) for name in _WATCHED_MODULES)` 并比较对象身份）：
  1. `verify_loaded()` 快路径先 `raise_if_failed()`，再比对当前 `sys.modules` 快照是否与 `_verified_snapshot` 相同（$O(1)$ 零磁盘 I/O，因 `patched_source_root()` 已 `@lru_cache`）；一旦有新模块迟加载或被替换，立即重新执行 `_verify_loaded()` 并在失败时通过 `remember_failure()` 锁定 `_failure` 并抛出 `ContractError(UNSUPPORTED_ABI)`；
  2. 移除 `hooks.py:84,90-92` 的陈旧局部 `checked` 标志，统一每次调用快路径 `verify_loaded()`；
  3. 将 `native_callbacks.py` 中 `prefix_value`、`member_scope`、`allocator_choice`、`prebuilt_member`、`pp_slot` 入口的 `raise_if_failed()` 升级为快路径 `verify_loaded()`，并在 `stage2.py` 补充迟加载篡改模块回归测试。

---

## 三、`Should Improve` 与 `Leave Alone`（非阻塞）

1. **`SI-R2-01`（`D8` 卫生小修，非阻塞）**：
   `patch_4e155ecc.py` 已彻底去除 `/tmp/prologue-codex` 与 `build/clean-stage2` 硬编码白名单（Probe E 验证任意 `/tmp` 离线目录可用且仍严格拒绝 symlink / hardlink / `third_party/sglang`），`docker/images/sglang/Dockerfile:16` 也在同一 `RUN` 层清理了临时脚本与目录；但 `Dockerfile:12-16` 的暂存目录名及 `src/engine/tests/stage1.py:1547` 仍沿用 `/tmp/prologue-codex` 命名，顺手改为中性名（如 `/tmp/prologue-sglang-build` / `build` 目录）更洁净。
2. **`SI-R2-02`（`D2` 边界对称微调，非阻塞）**：
   - `src/engine/adapters/sglang/contract.cpp:54-89,131-139` 对字符串标识键（如 `action_kinds.id`、`control_ports.id`、`signals.id`、`resource_calls.op`、`worker_opcodes.op`）未检查 `.empty()`，而 Python `sglang_contract.py:62` 拒绝空串 `""`；建议补齐 `.empty()` 检查以达成 100% 谓词对称。
   - `src/engine/core/templates/production.cpp:321` 在同标签成员折叠时已完整比较 `call.arguments` 与归一化递归子绑定，顺手加上 `(bool(first.row) != bool(call.row)) || (first.row && first.row->document() != call.row->document())` 可堵死同标签成员 `row_call` 端口名/深度被篡改的理论缝隙。
3. **`J-LA-01`（`Leave Alone`，结转 Stage 6）**：
   Stage 1 结转的 `SI-R4-01/02` 按 `rulings-r1.md` 维持不动，留待 Stage 6 收口。

---

## 四、`rulings-r1.md` 23 项逐条核验矩阵

| 波次 | 编号 | 状态 | 独立核验要点与实证摘要 |
| :---: | :--- | :---: | :--- |
| W1 | `J-MF-01`（核心） | **PASS** | `identity.cpp:63-70` 保留 `local_document()["guard"]` 进入 `pool_slots`，子 `row_copy` 守卫变动必变 `frame_id`/`entry_id`（`stage2.py:936-945` 验证）。 |
| W1 | `J-NH-01` | **PASS** | `library.cpp:357-384` 对 `communication`/`allocations`/`state_slots`/`pool_generations`/`rebinding` 为 `null` 返回精确字段指针，保留可空 `state_input`/`writer`。 |
| W1 | `J-MF-02` + `J-SI-05` | **PASS** | `selection.cpp:210-249,486-527,571-641` 统一公开自由参数绑定（覆盖缺省固定常量 16 vs 32 两型），消除 `observed` 遮蔽 `imported`，纳入固定子帧比较，超预算诚实 `unproven_template`。 |
| W1 | `J-MF-03` | **PASS** | `bindings.cpp:120-226`、`local.cpp:106-195`、`adapters/sglang/{templates.cpp:433-439, actions.cpp:143-149}` 完整封死 `1A–1D`、祖先省略、无证祖先封顶、`verified_pool_owners`（`local -> participant/rank0` + 代际重验）及 serving 跨库证书。 |
| W1 | `J-MF-04` + `RC-24` + `J-SI-01` | **PARTIAL (`MF-R2-03`)** | `map_members.input` 诊断一致、外层 `members` 非空且 `prebuilt_members=[]` 零效果零边、`call.arguments` + 递归子绑定折叠与跨变体 `Order` 连边均闭环；**但 `K=1` 样本编译后 `query-template(K=2)` 报 `covered` 而 `instantiate(K=2)` 崩溃（Probe C/C2）**。 |
| W1 | `J-MF-05` | **PASS** | `interface.cpp:62-83,178-179` 与 `instance.cpp:207-215` 精确同步 `K=0` 共锚折叠（无伪边）与 `K>=1` 因果可达，`identity.cpp:151-189,205-211` 完整投影内部可见 `state_slot` `boundary_effects` 并分立 `member_interfaces`。 |
| W2 | `J-MF-01`（消费侧） | **PARTIAL (`MF-R2-01`)** | `compile-templates`/`link-templates`/`import-templates`/`query-template`/`instantiate`/`local_graphs`/`serving`/`production.py`/`recipes/scheduler.py` 及 `import_receipts` 留存（Probe G）与 `template_projection` 分裂校验均闭环；**但 `LibraryRelease.summarize()`（`release.py:328`）读 v2 清单崩溃 `KeyError('definitions')`（Probe A）**。 |
| W2 | `J-MF-06` | **PASS** | `work_costs.cpp:159-166,246-260,277-320` 与 `requirements.py:81-90` 贯通符号化工作 `CostGap -> unseen_work`（无 schema 报错），并保留 `stage2_legacy_cost.json` 旧工作 `20 ns` / `17 ns`。 |
| W2 | `J-MF-07` | **PASS** | `templates.py:71-147` 与 `store.py:48-92` 在同一候选事务内贯通 `import-templates` -> `link-templates` -> 链接后回读 -> `costs`，覆盖跨库 `unauthorized_rebinding` 与成本失败回滚保 inode。 |
| W2 | `J-MF-13` + `RC-23` + `RC-26` + `J-SI-02` | **PARTIAL (`MF-R2-02`)** | 双端闭表校验、`RC-26` `importlib.metadata` RECORD 精确归属（覆盖 `regular`/`site-packages`/`dist-packages` 与 `/opt/prologue/control` 规定路径，Probe F）、`transfer_send/receive`/`cache_match/insert` 均闭环；**但遗漏 PP 活跃根动作 `transfer_send_wait`/`transfer_receive_wait`（Probe B）**。 |
| W3 | `J-MF-08` | **PARTIAL (`MF-R2-04`)** | `gate_registry`、`HookTable.scoped`、`HookTable.apply`、完整 `inspect.Parameter`（`name`/`kind`/`default`）与 `ContractError(UNSUPPORTED_ABI)` 记忆均闭环（Probe D1 证实 `ContractError` 继承 `ValueError` 被正确记忆）；**但 `HookTable.gated` 的 `checked=True` 与 `native_callbacks.*` 会漏放迟加载篡改模块（Probe D2）**。 |
| W3 | `J-MF-09` | **PASS** | `patch_4e155ecc.py:165-191` 去除硬编码目录白名单且保留 `.git`/submodule/symlink/hardlink 防护（Probe E 实测通过）；`sglang/Dockerfile:16` 清理临时补丁文件。 |
| W3 | `J-MF-10` + `J-SI-03` | **PASS** | 全仓零 `allocation_branch`，观测/控制统一段级 `allocation`（199/200 一致、`resume()` 清理）；`calls.py:116-124` 改用快照内唯一 ID 字典 $O(K)$ 索引并跨 `resume()` 保持 `prebuilt_next`。 |
| W3 | `J-MF-11` + `J-SI-04` | **PASS** | `pp_async_batch_depth` 全链贯通 `sglang_session.cpp` -> `native.{hpp,cpp}` -> `control/scheduler.py`（受检 `P+D`、旧任务默认 `0`）；PP 正向 `_pp_launch_batch` 与 PD prefill DP-sync 实测齐备。 |
| W3 | `J-MF-12` | **PASS** | `sglang/shared/resources.py:44-66,290-299` 三处分页守卫实现常系数精确欧几里得商余线性守卫，Probe E 实证 C++ `require_linear_guard` 放行 `(1,16,4)` 并拒绝 `(1,15,5)` / `(0,15,5)` / `page_size=8`。 |
| W4 | 净室构建与全部确定性门 | **PASS** | 全部构建、净室、链接隔离、墙钟、裸机 ELF `readelf`/SHA-256、三旧命令拒绝、Ruff、AST、零 `.pyc` 均由独立复跑比特级印证。 |

---

## 五、独立验证命令摘要（全部原始复跑）

1. **离线容器审计与门禁**（`docker run --rm --runtime runc --network none ... prologue-modeling:ubuntu24.04`）：
   - `stage1_headers.hpp.includes`：`audited_headers=25`、`audited_sources=27`、`forbidden_matches=0`。
   - `build.ninja`：`stage2_templates_consumer` 与 `stage2_sglang_consumer` 均不链接 `prologue_core`，全图 `openssl=0`。
   - `compile_commands.json`：`our_tus=55`、`missing_warning_flags=0`、`fp_contract_off=1`。
   - 直接执行 3 个 C++ 测试二进制：`stage1_contracts_test` `0.0020s` + `stage2_templates_consumer` `0.0049s` + `stage2_sglang_consumer` `0.0037s` = **`0.0105s`**（`< 2.0s`）。
   - `ctest --show-only=json-v1`：唯一注册 5 套（`stage1_{codec_digest,graph_trace,native_runner}`, `stage2_{template_closure,sglang_contract}`）。
   - `python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage2`：5/5 Passed，CTest `1.82s`，外部单调墙钟 **`2.3655s`**（`< 5.0s`）。
2. **裸机 openEuler 22.03 制品、卫生与对抗探针（Probes A–G）**：
   - `prologue`（`0555`, `6,158,632 B`, `334930a4...`）与 `prologue_local_graphs`（`0555`, `4,872,128 B`, `a7de391d...`）：`ELF64 AArch64 EXEC`、`PT_INTERP/DYNAMIC = 0`、`abi_revision=1, contract_revision=2`。
   - `sglang_contract.json`（`14,428 B`, `4265bfb8...`）、`cost_families.json`（`521 B`, `671453e4...`）。
   - 3 项退役命令均报 `unknown command`；`git diff --check`、`/root/.local/bin/ruff check --no-cache src example`、`pyc_count=0`、AST 零 `exec/eval/compile/exec_module/__subclasses__/__globals__/inspect.getsource`。
   - 对抗探针：**Probe A** 复现 `MF-R2-01`（`KeyError('definitions')`）；**Probe B** 复现 `MF-R2-02`（`transfer_send_wait`/`transfer_receive_wait` 遭拒）；**Probe C/C2** 复现 `MF-R2-03`（`K=1` 模板在 `K=2` `query-template=covered` 而 `instantiate` 崩溃）；**Probe D2** 复现 `MF-R2-04`（迟加载未补丁 `allocator_npu` 绕过已 `checked` 回调及 `native_callbacks`）；**Probes D1/E/F/G** 全部证实通过。
