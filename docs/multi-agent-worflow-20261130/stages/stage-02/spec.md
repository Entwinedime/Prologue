# Stage 2 权威执行契约（Approved Step Spec）：五层模板引擎、`sglang_contract.json` 单一真源与无黑魔法 SGLang 结构降维重构

> **签发者**：`coordinator`（基于 `#109–#112` 四核规划庭 `plan-{neon,carbon,sol,astra}.md` 与 `critique-by-{neon,carbon,sol,astra}.md` 交叉质询终局仲裁）  
> **权威基线**：`refactor/clean-architecture` @ `f201084` + `third_party/sglang` @ `4e155ecc31af486c2878af4943a41c8378f69525` + [`global-blueprint.md`](../../global-blueprint.md)（v2.1）  
> **交付要求**：完成包 A/B/C 全量重构与历史嫁接/黑魔法整链裁撤，零警告重编双 `-static` AArch64 ELF，跑通 5 套确定性 CTest（C++ 子门 `<2.0s`、全量 `prologue-cli self-check` `<5.0s`）、openEuler 22.03 裸机 smoke、双镜像/wheel/sdist 资源同源验证、`/root/.local/bin/ruff check --no-cache src example` 与逐头/逐库净室审计，落盘 `stages/stage-02/build-receipt.md`。  
> **红线约束**：严禁触碰 `.personal/`、`docs/note.md`、`docs/windows/`、`data/`；**严禁修改 `src/shared/cost_families.json`（521 B，SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199`）**；严禁改动 `third_party/sglang` 子模块工作树；严禁 `git commit` / `git push`；`0` NPU 卡秒；`PYTHONDONTWRITEBYTECODE=1`。

---

## 一、四核分歧终局裁决（`builder-sol` 必须严格执行的 10 条权威定案）

### 包 A：净室 CMake 切割、五层内容寻址模板引擎、逐跳权限与旧嫁接整链裁撤

1. **单向净室 CMake 链与会话装配下沉（融合 Carbon + Astra + Sol F01）**
   - 建立严格单向净室静态库链：`prologue_contracts <- prologue_graph <- prologue_templates <- prologue_sglang`；`prologue_core` 继续承载尚未净室化的 `serving/`、`performance/`、`legacy/`。
   - **彻底切断 `adapters/` 对 `prologue_core` / `nlohmann` / `legacy` 的一切依赖**：将 `src/engine/adapters/sglang/serving.cpp` 中的运行期会话装配与 `adapters/registry.{hpp,cpp}` 的 `serve` 函数指针迁至消费侧遗留 TU（如 `core/serving/sglang_session.{hpp,cpp}` / `tools/serving.cpp`），使 `src/engine/core/templates/*` 与 `src/engine/adapters/*` **全部 `.hpp` 与 `.cpp` 零 `<nlohmann/`、零 `core/legacy/`**。
   - **双重净室硬门**：扩展 `src/engine/tests/header_audit.cmake`（用单行 `#include` 包装 `.cpp` 避免 `#pragma once in main file` 误警）覆盖 `contracts/ + graph/ + templates/ + adapters/` 全部公开头 `-fsyntax-only -H`；新增两个最小消费者编译测试分别**独立链接** `prologue_templates` 与 `prologue_sglang`（不链 `prologue_core`），从链接层封死隐藏反向符号引用。所有新增测试统一置于 `src/engine/tests/` 与 `src/engine/CMakeLists.txt`（禁止新建逃逸 `ruff check src example` 的顶层 `tests/` 目录）。

2. **整链删除旧嫁接/分支旁路与错误码统一（融合四方共识 + Sol F02 + Astra §七.1）**
   - **物理删除** `src/engine/core/templates/supplement.cpp`（及头）与 `src/engine/core/templates/families.cpp`（职责合并入唯一 `selection.{hpp,cpp}`）；彻底裁撤 `supplement-template`、`template-evidence`、`join-observation` 三个旧 CLI 命令（真实 ELF 对三旧名须报未知命令）、`ObservedBranch` 及模板旧 `alternatives` 树编解码/递归选择/校验；保留 `prologue instantiate` 薄公开包装、`prologue_local_graphs actions|expand` 与 `serve`/`serve-batch`。
   - **统一 `ErrorCode` 扩充**：在 `contracts/diagnostic.hpp` 与 Python 侧统一补齐 `unsupported_abi`、`unsupported_version`、`ambiguous_template`、`unauthorized_rebinding`、`cycle`（保持 Stage 1 既有 `reachability` 测试兼容，Stage 2 模板父子组合成环明确报 `cycle`）；正常候选未命中采用具型缺口返回（如 `SelectionResult = std::variant<SelectedEntry, TemplateGap>`），对接现役 `missing_root` / `rules.py:50–53` 补采链。

3. **五层模型、内容寻址域与 `MF-01` 旧成本精确投影隔离（融合 Astra + Sol F03/F08 + Carbon N-08）**
   - 严格按 `global-blueprint.md:695–701` 落地 `TemplateDefinition`（`DigestDomain::template_def` / `template`）、`TemplateInterface`（`DigestDomain::interface`）、`TemplateFrame`（`DigestDomain::template_frame`）、`TemplateEntry` 与 `TemplateLibrary`（后两层如需稳定摘要，统一采用 `DigestDomain::manifest` 封闭 `{"kind":"template_entry"|"template_library", ...}`，保持 Stage 1 黄金向量不变）。
   - **`MF-01` 旧成本键精确投影与 Python 定义读端全覆盖**：在 `core/performance/` 边缘提供唯一受验证的旧定义投影（保留来源绑定对应的 `(domain, legacy_definition_body, interval, phase, operand)`，不靠排序反猜，用固定 `f201084` 旧成本资产实测模型命中、不同 `interval` 异价与 `repeat_count` 单乘）；对于无旧对应证据的新符号化工作产生正常成本缺口；同步核验并适配全部现役 Python 定义字段消费者（含 `common/cost.py`、`host/performance/{registry,fitting,requirements}.py`、`host/acquisition/{fitting,replenishment,costs,production}.py`、`sglang/acquisition/{contracts,endpoints,sampling,readback,recipes/models,recipes/attention}.py`、`sglang/shared/configuration.py`、`verification/core/source.py:441` 及 `src/engine/tests/stage1.py` 合成夹具对齐合法 revision/动作名）。

4. **`InterfaceId` 共锚点去重四向可达与完整子边界映射（融合 Astra + Sol F04 + Carbon）**
   - 构造 `InterfaceId`（9 字段封闭预映像）时：先将共享同一内部 `EventId` 的可见端口聚为共锚等价类，以**唯一化事件列表**调用 Stage 1 `visible_reachability`（避免 `[7,7]` 重复事件报错），再投影回结构化具名端口对 `{from_boundary, to_boundary}`（区分同名异向输入/输出端口，覆盖 `in->out / out->out / in->in / out->in`；真实正长度路径粘合成自环必拒，禁止基线 `interface.cpp:45–48` 找不到子端点时静默丢边！）。
   - 必过黄金向量：同端口异 `i->o`、叶 A `i->a->b` vs 叶 B `i->a,i->b` 加父边 `b->a` 拒 A（`cycle`）纳 B、跨 scope 未声明 `state_slot` 拒绝、共事件双端口正常求闭包。

5. **纯线性可判定 `Guard`、现役非线性守卫同批迁移与语义差异见证歧义判据（融合 Carbon + Astra + Sol F05）**
   - `Guard` 严格限定为有限枚举、闭区间与常量系数受检 `int64` 线性关系布尔树（禁止动态变量乘法、`floor_div`/`mod`、任意代码或递归）；**同批迁移现役两处超片段生产端**：① `src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222`（`GatherLayout.guard`，在保留前置几何非负与乘积不溢出受检断言下，转为各维 `>=1` 与存在维 `>=2` 的线性组合）；② `sglang/shared/resources.py:31–38, 270–272`（分页对齐与余数在具型参数生产边缘受检计算并导出有界整数关系，禁止只写不保证整除的松弛和式）。
   - **四态重叠裁决**：在有界预算内结合单变量区间传播/GCD 整除/双变量消元排除假交（如 `x,y in {0,1}` 下 `x=y` vs `x+y=1` 整数空交），对共同合法调用见证比对展开实例的可观察语义——① 证明不相交；② 交域语义等价（如 `x=1` 上 `repeat=x` 与 `repeat=1` 等价：按最小摘要选代表并完整保留双来源）；③ 存在同一合法调用语义差异见证 $\rightarrow$ `ambiguous_template`；④ 超预算未证 $\rightarrow$ 标记 `unproven_template`（不伪装为无条件已证）。

6. **逐跳权限衰减 `RebindingCertificate` 与端到端原子增量事务（融合 Astra + Sol F06）**
   - 修正旧 `local.cpp:39–41` 一刀切禁读状态槽与同 worker 免审合并漏洞：所有闭合叶导入与递归 `child_bindings` 统一强制校验完整三元组 `state_slot` 权限公式 **`need <= certificate <= source_delegable ∩ target_grant`**（沿调用跳逐层取交集收窄，防止 `A->B` 授读、`B` 本地可写、`B->C` 洗白为写；资源按 alias class 双射，重验池代际、通信组实际成员/角色/方向）；越权报 `unauthorized_rebinding`。
   - 打通 `LibraryStore.publish -> increment.apply -> TemplatePublication -> link-templates -> query-template -> current.json` 完整事务，实测授权只读叶通过、跨跳越权写拒绝、过期 `expected` base 冲突、以及“结构导入成功后成本步骤失败”原子回滚且原库与硬链接字节纹丝不动。

7. **`map_members` 有条件成员分支、`K = 0` 空序列不变量与去逐 `K` 守卫（融合 Astra + Sol F07 + Carbon）**
   - 落地 `map_members{input, member_slot, index_slot, body, results, reductions}`：`body` 支持显式有限逐成员条件分支与独立 per-member 状态/子绑定及成本 origin（覆盖 `decode_schedule_batch_mixin.py:117–138` 异构成员互换 `grammar.accept_token` 与异常置 `to_finish` 释放请求），彻底清除 `prebuilt_*` 逐 `K` 硬编码守卫。
   - **`K = 0` 严格不变量**：归约固定输出 `count=0, sum=0, all=true, any=false, min=null, max=null`（左折叠受检 `checked_add`，`[INT64_MAX, 1, -1]` 必报 `overflow`）；零隐式内部设备/状态副作用，**严禁在 `K=0` 凭空补内部 `entry -> exit` 保序边污染父图因果**（若空/非空可见接口真有差异，以可证 `Guard` 分立接口）。

---

### 包 B：`src/shared/sglang_contract.json` 九键闭表与全制品同源字节验证

8. **冻结九键闭表与 `data-files` 单一真源打包（融合 Astra + Sol F09–F11 + Carbon A-01）**
   - 新建唯一真源 `src/shared/sglang_contract.json`：顶层严格采用蓝图 §4.2 **九键闭表** `{schema_version: 2, framework: "sglang", framework_protocol_version, action_kinds, control_ports, signals, resource_calls, collective_payload_consistency, ipc}`（固定 `4e155ecc` ABI 留在 `abi/profiles/rev_4e155ecc.py`）：
     - **集合通信 8 / 3 / 2 / 1 唯一分类**：`uniform` 8 项（含 `quant_all_reduce` 与 `reduce`）、`split` 3 项（`all_to_all`, `all_to_all_single`, `all_to_all_v`）、`expert` 2 项（`dispatch`, `combine`）、`p2p` 1 项（`transfer`，严禁再混入 `uniform`；保留 `ascend/host/services.py:198–201` HCCL 方向与 operand 解释）；
     - **真实信号与动作/IPC 分层**：`reservation.ready` 锚定具名端口与 call **begin**（`kv_scopes.py:93`），`transfer.complete` 锚定具名端口与最末 service **end**（`kv_evidence.py:248`）；严格区分结构层 `action_kinds`（如 `kv_reservation`）、现役 Broker 消息映射与 Stage 3 `ipc.worker_opcodes` 登记对拍表，四管理码归引擎核心。
   - **零软链实体打包与防脏 wheel 遮蔽**：CMake 以 HEX 字节数组嵌入并加入 `CMAKE_CONFIGURE_DEPENDS` 与 `PROLOGUE_BUILD_ID` 输入；根 `pyproject.toml` 与 `docker/images/sglang/pyproject.toml` 统一经 `[tool.setuptools.data-files] "share/prologue"` 打包实体文件（**禁止建跨目录相对 symlink 触发 Python 3.12 PEP 706 `sdist` 报错**），`docker/images/sglang/Dockerfile` 对齐构建上下文拷贝，`docker/images/control/Dockerfile` 在 `pip uninstall prologue-collection` 后显式安装同一 `src/shared/sglang_contract.json` 至 `/opt/prologue/control/share/prologue/sglang_contract.json`；Python 单一加载器在源码/editable 下精确绑定所属 checkout，安装态精确绑定所属 distribution（绝不被陈旧全局 `sys.prefix` 遮蔽，且在仓库外空目录可正常读取）。

---

### 包 C：独立离线 SHA 锁定静态回调补丁与零黑魔法 PP / 分配器契约

9. **彻底清退 AST/`exec`/`settrace`/`_getframe`，采用“独立纯 Python 离线补丁器 + 原生三阶段 PP”方案（融合 Carbon S-01 + Sol F12–F14 + Astra + Neon 槽号自检）**
   - 全仓清零运行期 `ast`/`compile`/`exec`、`sys.settrace` 与 `sys._getframe`（清理 `sglang/shared/selection.py:90,151`、`sglang/control/requests.py:102` 及关联点，严禁在 Prologue 内整段复制重写上游函数本体）。
   - **独立离线静态回调补丁器（脱离在线/CANN `install_sglang.sh`）**：编写零第三方依赖的纯标准库工具（如 `sglang/abi/patch_4e155ecc.py` + 固定补丁描述），对**构建副本**（绝不污染 `third_party/sglang` git 子模块工作树！）校验父仓 gitlink `4e155ecc31af486c2878af4943a41c8378f69525` 与源文件原始 SHA-256 $\rightarrow$ 在真实内层切点插入极薄无订阅直通回调 $\rightarrow$ 校验补丁后 SHA-256；运行期首个业务 hook 前强制校验完整 revision、补丁 ID、已加载模块来源、owner/alias（含 `schedule_batch.py:88,2051` 与 `allocator_npu.py:7,84`）与函数签名，失配立报 `unsupported_abi`：
     - **PP 三阶段槽位状态机（`scheduler_pp_mixin.py:95,223,368,541`）**：贯通 `pp_async_batch_depth` 配置（`L = pp_size + pp_async_batch_depth`）；每槽在 `recv_requests` 前发 `slot_begin(round, slot, pp_loop_size)`（此时 `requests.py` 仅读 `slot == 0`，不读上槽残留 `cur_batch`！），在本槽最终 `cur_batch` 确定后（PD prefill 必须在 `maybe_prepare_mlp_sync_batch` **之后**！）发 `slot_selected(..., has_batch, is_empty_sync)`，有批进入 `_pp_launch_batch(mb_id)` 时交叉断言 `slot == mb_id`，槽尾 `finally` 发 `slot_end` 并精确记录空槽上 `next_mb_id` 旧批退休与异常清理；
     - **分配器与 `pages.free` 实证规则**：在 `common.py:488–491` 逐 prefix 构造、`paged.py:67,75,86,99` 逐成员三分支（保留两处 `continue` 早退完整闭合成员 scope）及 `allocator_npu.py:54–98` `<200`/`>=200` 分流点取证；同批从生产与消费两端（含 `service.cpp:159–168` / `kv_pool` 瞬态空容器布尔与 `sglang/shared/resources.py`）清除 `release_target_empty` 伪分支，同时完整保留 `returned_pages` 计数、`page_reuse`、`group flush` 及 `allocator_npu.py:139–155` 非空未分组时的真实 D2H/CPU `unique`/H2D 拷贝证据。

---

### 五套确定性 CTest 与全制品门控

10. **扩展至 5 套确定性 CTest 并严守 `<2.0s` / `<5.0s` 墙钟预算（融合 Sol F15–F16 + Astra §七.9）**
    - 在 `src/engine/CMakeLists.txt` 与 `src/python/prologue/host/cli/self_check.py` 注册并唯一核验全部 5 套 `deterministic` 测试：
      - 保持 `stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner` 全绿无退化；
      - 新增 **`stage2_template_closure`**：独立小图 BFS 预言机核验四向可达、共锚双端口、缺子边界、叶 A/B + 父 `b->a` 拒环、`K=0/1/2/4` 与异构成员分支/溢出、整数空交 `(x=y vs x+y=1)`、交域等价 vs 真歧义 vs 超预算 `unproven_template`、逐跳缩权 `A->B->C` 拒写、三旧命令报 unknown command、`f201084` 旧成本资产精确命中，以及真实 `LibraryStore.publish -> increment.apply` 成本失败回滚与过期 base 拒绝；
      - 新增 **`stage2_sglang_contract`**：C++/Python/editable/仓库外空目录读取 `sglang_contract.json` 原始字节长度、raw SHA 与 `shared` 摘要一致（尾换行变异仅改 raw SHA）、`cost_families.json` 521B SHA 冻结校验、8/3/2/1 通信与信号时点正负例、`GatherLayout`/分页守卫受检迁移，以及在构建目录对 `third_party/sglang` 4 文件副本离线执行 `patch_4e155ecc.py` 后**真跑三条原生 PP 循环**（`P=2,D=1` 前/中/尾空槽、连续两轮全空、旧批退休、`D=0`）与 `alloc_for_extend` / `alloc_extend_naive` / `allocator_npu` 分支对拍！
    - **墙钟与制品门**：已构建 Release 下 C++ 测试二进制累计墙钟 `< 2.0s`，完整 5 套 `prologue-cli self-check` 外部单调墙钟 `< 5.0s`；另外在 `stages/stage-02/build-receipt.md` 独立实测登记：`sdist -> wheel -> 干净环境` 与陈旧 wheel 抗遮蔽核验、collector/control 最终安装路径实读验证（如本地已具备基座镜像还可执行离线层验证）、双 `0555` `-static` AArch64 ELF `readelf` + openEuler 22.03 裸机 smoke、`/root/.local/bin/ruff check --no-cache src example` 全绿、零 `ast`/`exec`/`settrace`/`_getframe` 残留扫描及零 `.pyc`。

---

## 二、Round-1 四方联合审查后的权威补充裁决（`rulings-r1.md`）

经 `#129` `stages/stage-02/review-debate.md` 四方审查庭实机穿透审计，`coordinator` 已签发补充裁决书 [`stages/stage-02/rulings-r1.md`](./rulings-r1.md)，确认保留双静态 ELF、单向净室 CMake 链与三旧嫁接 CLI 裁撤等正向资产，并指令按 **Wave 1–4** 一次性闭环全部 `J-MF-01..J-MF-13`、三项升档并入项（`RC-23` 补齐 4 项现役结构根动作、`RC-24` 同标签成员折叠校验 `call.arguments`/递归绑定、`RC-26` `importlib.metadata` distribution 归属防 `--target .../site-packages` 遮蔽）及 `J-SI-01..05`、`J-NH-01`（维持 `J-LA-01` 结转 Stage 6）。

---

## 三、Round-2 四方联合审查后的收口裁决（`rulings-r2.md`）

经 `#139` `stages/stage-02/review-debate-r2.md` 四方审查庭 **4/4 零分歧共识**复审，`coordinator` 已签发二轮收口裁决书 [`stages/stage-02/rulings-r2.md`](./rulings-r2.md)，确认 Wave 1–4 双静态 ELF 制品与性能门全绿，指令 `builder-sol` 在 **Step 3R-2** 按 **Batch A–D** 与五条防误修护栏（Guardrail 1–5）一次性闭环剩余 **9 项 `Must Fix`（`U2-MF-01..09`）** 与 **5 项 `Should Improve`（`U2-SI-01..05`）**（维持 `J-LA-01` 结转 Stage 6），随后交四方审查庭执行 **Step 4R-2** 封板复审。

---

## 四、Round-3 四方联合审查后的终裁收口令（`rulings-r3.md`）

经 `#151` `stages/stage-02/review-debate-r3.md` 三轮联审，`coordinator` 已签发终裁收口书 [`stages/stage-02/rulings-r3.md`](./rulings-r3.md)：对分歧项 `⑥` 裁定为 `Must Fix`（复用 C++ 唯一权威读口，严禁在 Python 复制 `prove_overlap`），对分歧项 `⑦` 裁定为 `Should Improve`（随 `④` 合入 3 行无溢出商余容量条件），指令 `builder-sol` 在 **Step 3R-3** 极小范围闭环 `①..⑥` 及 `⑦/⑧/⑨`、验证真实仓库根 `--network none --no-cache --target sglang-patched` 冷建与 v4 收据，交四方审查庭 **Step 4R-3** 销号封板（随后衔接 **Stage 2.5(a/b/c)** 现代编码范式重构）。

---

## 五、Round-4 四方联合审查后的极简封板令（`rulings-r4.md`）

经 `#171` `stages/stage-02/review-debate-r4.md` 四轮联审确认 Python/Docker/构建配置与 ①③⑤⑦⑧⑨⑪ 全部闭环，`coordinator` 已签发极简封板令 [`stages/stage-02/rulings-r4.md`](./rulings-r4.md)：采纳 3/4 多数意见维持 `U4-SI-01/02/03` 非阻塞，指令 `builder-sol` 在 **Step 3R-4** 仅改动 `selection.cpp` 与 `interface.cpp`（约 15–25 行 C++ + 3 项回归）闭环 `U4-MF-01..03` 并落盘 v5 收据，交四方审查庭 **Step 4R-4** 快速销号封板。
