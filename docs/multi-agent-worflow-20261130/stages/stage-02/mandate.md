# Stage 2 权威命题：五层参数化模板引擎（`templates/`）、`sglang_contract.json` 单一真源与无黑魔法 SGLang 结构降维层全量重构

## 一、本阶段使命与权威准绳（`0 卡秒` · 纯 CPU 编译与确定性门控）

基于 Stage 1 已封板提交 `f201084` 与全局权威蓝图 [`docs/multi-agent-worflow-20261130/global-blueprint.md`](../../global-blueprint.md)（v2.1，重点 **§2.2 Stage 2 逐文件裁决、第四章 `L689–740` Stage 2 详细设计契约、§7.5 第 4–5 行 `L965–966` 同批切换矩阵**），对 C++23 参数化模板引擎、跨语言共享框架声明 `src/shared/sglang_contract.json`、C++ 框架适配器 `src/engine/adapters/` 以及 Python `sglang/{abi,shared}/` 开展彻底的净室重构与历史嫁接旁路整链删除。

> **硬性禁区重申**：严禁触碰 `.personal/`、`docs/note.md`、`docs/windows/`、`data/`；**严禁在 Stage 2 提前修改 `src/shared/cost_families.json` 或破坏其 Stage 5 读者（`MF-01`）**；严禁启动任何 NPU 真机任务（`0 卡秒`）；严禁执行 `git commit` / `git push`。

---

## 二、授权同批重构、合并与删除范围（Producer–Consumer Lockstep Closure）

双核规划组（`planner-gemini` × `planner-codex`）必须在规划中精确覆盖以下三大同批切换包，确保**成批删除历史冗余文件的同时全仓 100% 零断链编译与测试通过**：

1. **包 A：C++23 五层内容寻址模板引擎净室化 + 旧嫁接旁路整链删除（`global-blueprint.md` §4.1, §4.3, `L156–170`, `L965`）**
   - **整链文件删除与模块合并**：
     - **彻底删除 `src/engine/core/templates/supplement.cpp`（及关联头/声明）**，同步裁撤 `supplement-template`、`template-evidence`、`join-observation` 三个旧嫁接/合并 CLI 命令与 `ObservedBranch` 旁路；
     - **将 `src/engine/core/templates/families.cpp`（及头）合并重写并入 `selection.{hpp,cpp}`**（家族索引与候选选择共用唯一排序、适用域与唯一性判据）；
     - 迁移活跃增量更新消费端（含 `host/libraries/increment.py`、`host/libraries/templates.py`、`host/cli/commands/verify.py`、`tools/commands.cpp` 等）统一走闭合叶导入（`templates/local.cpp`）并强制重验权限；保留 `prologue instantiate` 公开薄单次 CLI 包装（`SI-06`）。
   - **100% 剥离 `nlohmann::json`**：将 `src/engine/core/templates/*` 与 `src/engine/adapters/*` 完全迁移至 Stage 1 净室 `prologue_contracts` / `prologue_graph`（公开头纳入逐头 `-fsyntax-only -H` 零 `<nlohmann/` 审计！）。
   - **五层内容寻址与核心算法契约**：
     - 严格实现 `Definition`、`Interface`、`Frame`、`Entry`、`Library` 五层不可变模型，以 Canonical Digest v2（注册/核对 `template`、`interface`、`frame` 等对应域）寻址，消除 `nlohmann::json` 红黑树键；
     - **`InterfaceId` 全四向可见边界有向可达闭包（`MF-04`, `L701`）**：预映像纳入 `{schema_version, parameters, ports, resource_slots, state_slots, comm_groups, boundary_effects, boundary_aliases, causality}`，复用 Stage 1 `visible_reachability` 生成覆盖 `in->out`、`out->out`、`in->in`、`out->in` 的规范可达对（实测叶 A `i->a->b` vs 叶 B `i->a,i->b` 异摘要及父层 `b->a` 精确拒 A 纳 B）；
     - **候选检索、`Guard` 可判定片段与 `RebindingCertificate`（`L703–705, L737`）**：先按 `(AbiId, ActionKind, BranchTag)` 分桶，求值静态可判定 `Guard`（有限枚举、区间、常量系数受检 `i64` 线性关系，禁任意代码与递归），再核验 `InterfaceId` 可组合性与 `RebindingCertificate`（校验资源/池/通信组/状态读写权限不越界，越权报 `unauthorized_rebinding` 且原库不变；仅当适用域重叠且语义不相容才报 `ambiguous_template`，重叠等价按摘要字典序选代表）；
     - **`map_members` 符号化成员展开 IR（`L735`）**：支持 `map_members{input, member_slot, index_slot, body, results, reductions}`（含 `K = 0` 空序列 `count/sum=0, all=true, any=false` 零伪设备副作用，受检 `count/sum/min/max/all/any` 归约），取代逐 `K` 常量硬编码 `prebuilt_*` 守卫。

2. **包 B：新增 `src/shared/sglang_contract.json` 单一真源并打通双端嵌入与打包（`global-blueprint.md` §4.2, `L966`）**
   - 新建 `src/shared/sglang_contract.json`（`schema_version: 2`），封闭声明 `framework_protocol_version`、`action_kinds`、`control_ports`、`signals`、`resource_calls`、`collective_payload_consistency`（统一锁定 uniform / split / expert / p2p `transfer` 唯一拼写，彻底消除 `src/engine/adapters/sglang/templates.cpp:25–29` 与 `src/python/prologue/integrations/platforms/ascend/host/services.py:104–105` 双写分裂！）以及 `ipc` 操作码清单。
   - **同源字节接入**：CMake 编译期嵌入同一份 `sglang_contract.json` 字节并由 C++ 强类型解码校验；根 `pyproject.toml`、`docker/images/sglang/Dockerfile` 与 `docker/images/control/Dockerfile` 同步打包安装该共享资源，使 C++ 与 Python 读取完全相同的字节与 `shared` 域摘要（**严守 `MF-01`：`src/shared/cost_families.json` 及其解码器原封不动留待 Stage 5**）。

3. **包 C：零黑魔法 SGLang ABI 钩子与框架结构层提纯（`src/engine/adapters/` + `sglang/{abi,shared}/`, `global-blueprint.md` §4.3, `L966`）**
   - **彻底清除运行期黑魔法**：全仓清退运行期 AST `exec`、`sys.settrace` 与 `sys._getframe`（定位 `sglang/shared/selection.py:90,151`、`sglang/control/requests.py:102` 及关联点，注意与 Stage 3 `control/` 边界干净衔接不破坏现行预测自检），在 `sglang/abi/profiles/rev_4e155ecc.py` 中对固定上游提交 `4e155ecc31af486c2878af4943a41c8378f69525` 注册显式版本化边界回调（不匹配报 `unsupported_abi`）。
   - **PP 循环槽位与异步深度精确对齐（`L733`）**：每轮显式传递 `{round, slot, pp_loop_size, has_batch}`（`pp_loop_size = pp_size + pp_async_batch_depth`，对照 `third_party/sglang/.../scheduler_pp_mixin.py:95,223,368,541`），在标准 PP、PD prefill、PD decode 三条路径上用前/中/尾空槽、连续空轮与 `pp_async_batch_depth > 0` 标本验证槽位与轮次完全一致。
   - **分配器实证分支规则与 `sglang/shared/*` 提纯（`L739`）**：移除 `pages.free` 上人为绑定的瞬态容器空/非空 `release_target_empty` 与 `noop/staged` 伪裂变（除非实证存在不同设备/拷贝原语，保留真实 `page_reuse` 语义与完整成员 `(request_id, prefix_len, extend_len, page_layout)` 向量）；提纯 `sglang/shared/{batches,calls,configuration,disaggregated_calls,expert_layout,kv_layout,metadata_calls,pipeline_calls,resources,selection}.py` 与 C++ `src/engine/adapters/{registry,sglang/*}`。

---

## 三、双核规划与对抗质询必须敲定的工程细节

1. 精确的文件删除清单、合并清单与消费者同批迁移矩阵（逐一追踪 `supplement.cpp`、三旧 CLI、`families.cpp`、`ObservedBranch`、AST/`settrace`/`_getframe`、集合通信双写白名单的全部现役调用点，确保 Stage 2 落地后零悬空引用，包括仍在线至 Stage 3/4/5/6 的模块）；
2. 五层模板库（`TemplateLibrary` v2）与 `sglang_contract.json` v2 的完整闭合 JSON Schema、域前缀（`DigestDomain` 扩展/复用规则）、`map_members` 展开算法、`Guard` 求值器与 `RebindingCertificate` 验证规则；
3. `src/engine/CMakeLists.txt` 目标升级方案（`prologue_templates` / `prologue_sglang` 彻底脱离 `nlohmann::json` 与 `core/legacy/`，逐头 `-fsyntax-only -H` 审计扩展覆盖 `templates/` 与 `adapters/` 全部公开头）；
4. 针对 `third_party/sglang`（`4e155ecc`）的零黑魔法 PP/PD/allocator 钩子替换细节（核查本地 `third_party/sglang` 真实源码行号，确保无需 NPU 即可在纯 CPU 下确定性单测）；
5. 新增确定性 CTest 套件 **`stage2_template_closure`** 与 **`stage2_sglang_contract`** 设计（与既有 `stage1_*` 三套件共同注册于 `prologue-cli self-check`，保持已构建 Release 全套 C++ `< 2.0s`、全量确定性门 `< 5.0s`！）。

---

## 四、交付物与门控标准（四核规划庭 × 四方审查庭）

1. **Step 2（四核盲规 → 四方交叉质询 → `spec.md`）**：
   - `planner-neon`（Neon XHigh）、`planner-carbon`（Carbon High）、`planner-sol`（`gpt-6.2-sol xhigh`）、`planner-astra`（`gpt-6.2-astra xhigh`）互不偷看独立盲出 `stages/stage-02/plan-{neon,carbon,sol,astra}.md`；
   - 四份初稿齐备后并行互审其余三方方案，产出 `stages/stage-02/critique-by-{neon,carbon,sol,astra}.md`，交 `coordinator` 仲裁签发 `stages/stage-02/spec.md`。
2. **Step 3–5（隔离构建 → 四方举证辩论 → 终裁封板）**：
   - `builder-sol`（`gpt-6.2-sol xhigh`）完成重构与删旧，在无网 `prologue-modeling:ubuntu24.04` 容器零警告重建双 `-static` AArch64 ELF，通过 `contracts/ + graph/ + templates/ + adapters/` 逐头零 `<nlohmann/` 审计，跑通 `stage1_*` + `stage2_*` 全套确定性 CTest（`<2.0s` / `<5.0s`）、openEuler 22.03 裸机 smoke、`/root/.local/bin/ruff check --no-cache src example` 与无环无 Torch 顶层导入审计，落盘 `stages/stage-02/build-receipt.md`；
   - 四方审查庭（`reviewer-neon` [Neon XHigh]、`reviewer-carbon` [Carbon High]、`reviewer-sol` [`gpt-6.2-sol xhigh`]、`reviewer-astra` [`gpt-6.2-astra xhigh`]）独立盲审 + 交叉举证辩论达 `Must Fix = 0` 后，由 `coordinator` 签发 `stages/stage-02/verdict.md` 并执行本地 `git commit` 封板，推进 Stage 3。
