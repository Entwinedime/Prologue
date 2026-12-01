# Stage 2 四方对抗交叉质询报告（`critique-by-neon`）

> **质询方**：`planner-neon`（`gemini-4-neon-xhigh`）  
> **质询对象**：`stages/stage-02/plan-carbon.md`、`stages/stage-02/plan-sol.md`、`stages/stage-02/plan-astra.md`（同步附自身 `plan-neon.md` 诚实自纠与四方收敛仲裁建议）  
> **核验基线**：主仓 `f201084f3a7b192400c4d9ccda715006491735f3`，`third_party/sglang` 固定提交 `4e155ecc31af486c2878af4943a41c8378f69525`；本文全部反例均经实仓逐行回查验证。

---

## 一、全局核心分歧与最高危设计陷阱总览

四份盲规在五层架构大方向、删除 `supplement.cpp` / 三旧 CLI / `ObservedBranch` / `families.cpp`、`MF-01` 冻结 `cost_families.json` 以及四向 `InterfaceId` 上高度共识，但在 **5 个决定 Stage 2 能否一次通过审查的关键工程抉择** 上出现尖锐分歧或直接错误：

| # | 核心争点 | 受影响方案 | 实仓核验裁决 |
|---|---|---|---|
| **F1** | **是否需要在构建期修改/打补丁 SGLang 源码**（`install_sglang.sh` + `prologue-4e155ecc-callbacks.patch`） | `plan-sol`（§1.3, §4.1–4.2）、`plan-astra`（§5.1–5.2） | **强烈反对（高危过度设计 + 破坏离线与宿主直测）**；实仓 4 个公开方法钩子 + `rev_4e155ecc.py` 显式回调可零补丁覆盖全部场景 |
| **F2** | **`plan-carbon` 严重虚构 `common.py` 与 `paged.py` 上游源码实现** | `plan-carbon`（§5.1 L280–285） | **硬错误（按此实现无法编译/导入）**；`alloc_extend_naive` 是模块级函数且有显式 Python `for` 循环，根本不调 `self.alloc` |
| **F3** | **多载体资源打包策略冲突**（符号链接 vs 错序回退 vs 统一 `share/prologue`） | `plan-carbon`（§4.5 L268–270）、`plan-astra`（§4.2 L253–255） | 拒收 `plan-carbon` 先查 `sys.prefix`（本地开发读脏 wheel）与 `plan-astra` 仓内相对 symlink（`sdist`/容器不移植）；采用统一 `share/prologue` 实体打包 + 源码优先于安装态 |
| **F4** | **CMake 净室边界 & 测试目录碎片化**（循环依赖 vs 拆散 `tests/CMakeLists.txt` vs `serving.cpp` 迁出） | `plan-carbon`（§2.2 L53）、`plan-sol`（§1.4 L80, §5.1 L348） | 拒收 `plan-carbon` 将 `ActionGraphs` 下放 `core/contracts/serving.hpp`（制造 CMake 环）；拒收 `plan-sol` 另建根 `tests/CMakeLists.txt`；采纳 `plan-sol`/`plan-astra` 将旧会话编排迁入 `core/serving/sglang_session.cpp` |
| **F5** | **Stage 5 性能/成本消费端兼容方式与错误码/Schema 命名分裂** | 全四方（`plan-carbon` 改 15 个 Stage 5 文件；`plan-astra` 改写错误码名；`plan-sol` 占 `shared` 域哈希库） | 必须在 `spec.md` 一次性冻结唯一 `ErrorCode` 枚举、唯一 `TemplateDefinition` 顶层投影边界（严禁向 Stage 5 扩散 15 文件改造）与蓝图 §4.2 `sglang_contract.json` 标准键 |

---

## 二、逐方案外科手术式挑刺（实仓 `file:line` 与反例）

### 2.1 对 `plan-carbon.md` 的对抗质询

#### [C-1 · 阻断级事实错误] §5.1（L280–285）完全虚构 `third_party/sglang` `common.py` 与 `paged.py` 实现，按此设计无法运行
- **原案主张**：
  - `plan-carbon.md:281` 称 `common.py:454–531` 在 `L504` 调用 `req_to_token_pool.alloc(bs)`、在 `L515–518` 调用 `token_to_kv_pool_allocator.alloc_extend(...)`，并提议通过包装这两个方法和新增 `build_extend_prefix_tensors_4e155ecc(batch)` 替代 `AllocationPrefixes`。
  - `plan-carbon.md:284–285` 称 `paged.py:45–103` 是方法 `PagedTokenToKVPoolAllocator.alloc_extend_naive`，在 `L66–81` 用纯 PyTorch 向量算子计算、在 `L82–84` 调用 `self.alloc(num_pages * self.page_size)`，因此提议通过拦截 `self.alloc(...)` + `decompose_paged_extend_4e155ecc` 替代 `sys.settrace`。
- **实仓逐行反证**：
  1. `third_party/sglang/python/sglang/srt/mem_cache/common.py:477–518`：`alloc_req_slots(...)` 在 **L477**，`last_loc = [(t[-1:] if len(t) > 0 else torch.tensor([-1], device=batch.device)) for t in prefix_tensors]` 在 **L488–491**，`alloc_paged_token_slots_extend(...)` 在 **L492–503**，`write_cache_indices(...)` 在 **L506–518**。`AllocationPrefixes` 的真实职责是把 `L488–491` 中**每一个** `prefix` 的设备切片/建张量操作包裹在独立 `allocation_prefix` 子帧内（`shared/selection.py:102–111`），外围另行构造张量完全无法截获原生执行的每个元素边界。
  2. `third_party/sglang/python/sglang/srt/mem_cache/allocator/paged.py:45–103`：`alloc_extend_naive` 是**模块级自由函数**（`def alloc_extend_naive(prefix_lens, seq_lens, last_loc, free_pages, out_indices, page_size, device):`），**根本不是 `PagedTokenToKVPoolAllocator` 的方法，没有 `self`，也绝不调用 `self.alloc(...)`**（`free_pages` 是外部传入的）！其主体是 `L67–102` 的显式 Python `for i in range(len(prefix_lens)):` 循环与三个分支 `if num1:`（`L75`）、`if num2:`（`L86`）、`if num3:`（`L99`）及两次早退 `continue`（`L80–81, L95–96`）。
- **结论**：必须全盘驳回 `plan-carbon.md:280–285` 的替代方案。

#### [C-2 · 阻断级架构环] §2.2（L53）将 `ActionGraphs` 迁入 `core/contracts/serving.hpp` 会制造 CMake 循环依赖
- **原案主张**：`plan-carbon.md:53` 提出将 `ServingAction`、`ActionGraphs`（`core/serving/action_graphs.hpp:16–25`）迁入 `core/contracts/serving.hpp`。
- **反证**：`core/serving/action_graphs.hpp:9,21` 的 `ActionGraphs::build(...)` 返回值与参数类型依赖 `CoarseGraph`（`core/graph/graph.hpp`）。而在 CMake 依赖链中，`prologue_graph` 依赖 `prologue_contracts`（`src/engine/CMakeLists.txt:28`）。将 `ActionGraphs` 塞入 `core/contracts/` 直接导致 `prologue_contracts -> prologue_graph -> prologue_contracts` 循环依赖，破坏 `D4` 严格单向分层！

#### [C-3 · 打包与优先级 Bug] §4.5（L268–270）路径失配且资源加载顺序会导致本地开发/CTest 静默读脏 wheel
- **实仓反证**：
  1. `docker/images/sglang/Dockerfile:42–64` 与 `docker/images/sglang/pyproject.toml:18` 的构建上下文前缀为 `/tmp/prologue/`（包根为 `python/`），而非 `plan-carbon.md:268` 所写的 `/tmp/prologue-worker/src/shared/...`。
  2. `plan-carbon.md:270` 将 `sys.prefix / "share/prologue/sglang_contract.json"` 排在源码树 `src/shared/sglang_contract.json` **之前**。反例：若开发者或 CI 宿主机曾执行过旧版 `pip install .`，随后修改工作区 `src/shared/sglang_contract.json` 并跑 CTest，`prologue_sglang` 嵌入的是新字节，而 Python 加载器却命中 `sys.prefix` 里的旧副本，导致立即假阳性的跨语言摘要漂移！（对比 `host/performance/registry.py:114–125`，正是先验源码树再验已安装 distribution。）

#### [C-4 · 跨阶段爆炸半径] §2.2（L57）改动 15+ 个 Stage 4/5/6 文件适配 `definition["graph"]`
- **原案主张**：`plan-carbon.md:57` 将 `TemplateDefinition` 的 `work/resources/ports/kv_accesses` 下沉到 `definition["graph"]` 下，随即不得不横跨修改 `work_costs.cpp`、`common/cost.py`、`host/performance/{registry,fitting,requirements}.py`、`host/acquisition/{fitting,replenishment}.py`、`sglang/acquisition/{contracts,endpoints,sampling,recipes/{models,attention}}.py`、`stage1.py` 等十余处 Stage 4/5/6 文件。
- **反证**：Stage 5 尚未重写成本模型，将模板内部字段改名大面积外溢至 15+ 处性能/采样/拟合代码极易引入隐性回归，违反 Stage 2 边界最小化原则。应像 `plan-sol:209` / `plan-astra:42` 那样把旧成本投影严格隔离在单一边界函数内，或在 `TemplateDefinition` 保持清晰结构的同时由唯一边界适配器投影给 Stage 5。

#### [C-5 · PP PD Prefill 选批时机盲区] §5.1（L295）漏掉 `maybe_prepare_mlp_sync_batch`
- **实仓反证**：`third_party/sglang/python/sglang/srt/managers/scheduler_pp_mixin.py:250–255` 在 `event_loop_pp_disagg_prefill` 中，`get_new_batch_prefill()` 返回后还需经 `L251 batch = self.dp_attn_adapter.maybe_prepare_mlp_sync_batch(batch)` 才赋值给 `self.mbs[mb_id]` 和 `self.cur_batch`。若仅挂在 `get_new_batch_prefill()` 上（如 `plan-carbon:290,295` 隐含），DP-sync 构造的 idle batch 会被误报为 `has_batch = False`！

---

### 2.2 对 `plan-sol.md` 与 `plan-astra.md` 共同高危决策的深度质询

#### [S/A-1 · 核心架构争论：反对引入构建期 SGLang 源码补丁 `prologue-4e155ecc-callbacks.patch`！]
- **原案主张**：`plan-sol.md:67,313,319,336–337` 与 `plan-astra.md:265,271–274,284` 均提出在 `docker/images/sglang/install_sglang.sh` 中对 `/opt/prologue/sglang` 副本静态打补丁，直接修改 `scheduler_pp_mixin.py`、`mem_cache/common.py`、`mem_cache/allocator/paged.py` 源码插入回调。
- **实仓核验与四重反例**：
  1. **违背离线与宿主机直测前提**：查看 `docker/images/sglang/install_sglang.sh:8–26`，该脚本硬依赖 Ascend NPU 工具链 `/usr/local/Ascend/ascend-toolkit/set_env.sh` 并且在线 `git fetch https://github.com/MinghuasLab/flash-attention-npu.git` 编译 FA3！`plan-astra.md:346` 自己也承认 `"现役 install_sglang.sh 包含外部 fetch，不可把该脚本描述为现成的离线配方"`。因此构建期打补丁会导致：**宿主机无网 CPU 环境与 CI 根本无法复现已打补丁的 SGLang 运行态**，测试被迫在构建目录另拷贝打补丁副本（`plan-astra.md:377`），制造出"未打补丁的 `third_party/sglang` 子模块 + 镜像内打补丁副本 + 测试临时打补丁副本"三轨分裂！
  2. **违背 `mandate.md §二.3` 与 `D8` 最小性**：`mandate.md §二.3` 明确要求 `"在 src/python/prologue/integrations/frameworks/sglang/abi/profiles/rev_4e155ecc.py 中，以显式版本绑定回调替换全仓运行时 AST 改写、exec(...)、sys.settrace 与 sys._getframe"`，并未要求维护一份长期易碎的下游 SGLang 源码补丁。
  3. **三处切点在未修改的 `4e155ecc` 上均有 100% 精确的公开方法钩子，根本无需改 SGLang 源码！**
     - **`alloc_for_extend`（`common.py:454–530`）**：`HookTable.replace(symbols().alloc_for_extend, ...)` 是原生 `HookRegistry` 公开能力；`rev_4e155ecc.py` 中用 25 行显式版本锁定函数调用 `common` 模块上已解析的原生辅助函数，仅在 `L488–491` 逐前缀求值处调用 `observe_prefix`，**零 `ast`、零 `exec`、零 SGLang 源码补丁**。
     - **`alloc_extend_naive`（`paged.py:45–103`）**：`HookTable.around(symbols().paged_alloc_extend_naive, ...)` + `rev_4e155ecc.py` 中 45 行显式版本锁定函数直接运行 `L54–102` 的三分支并调用 `on_member(i)` / `record_part(...)`，**零 `sys.settrace`、零 SGLang 源码补丁**，且可直接在宿主机 CPU 对拍 `third_party/sglang` 原函数！
     - **PP 三条循环 `{round, slot, pp_loop_size, has_batch}`（`scheduler_pp_mixin.py:95,223,368,541`）**：实仓 grep `third_party/sglang/python/sglang/srt/managers/` 已穷尽证实：PP 模式下在**全部三条循环**的每一次 `for mb_id in range(self.pp_loop_size):` 迭代中（无论空槽还是非空槽！）：
       1. `init_pp_loop_state()`（`L540`）初始化 `pp_loop_size = pp_size + pp_async_batch_depth`（公开方法钩子）；
       2. `recv_requests()`（`L101 / L235 / L381`）在每槽首部**无条件精确调用一次** -> 确定性推进 `(round, slot, pp_loop_size)`，此时 `has_batch = None`（未决，不虚构 `False`，完美回应 `plan-sol:328` 与 `plan-astra:288` 的时机担忧！），且 `NativeRequestReceiver.recv_requests()` 直接读 `cursor.slot == 0` 彻底消灭 `sys._getframe`；
       3. 批选择出口**同样无条件每槽调用一次**：标准 PP 为 `get_next_batch_to_run()`（`L111`），PD Prefill 为 `dp_attn_adapter.maybe_prepare_mlp_sync_batch()`（`L251`），PD Decode 为 `get_next_disagg_decode_batch_to_run()`（`L401`） -> 在此处封存本槽精确 `has_batch = (batch is not None)`（并区分 `batch is not None and len(batch.reqs) == 0` 的空 sync 批！）；
       4. 有批时进入 `_pp_launch_batch(mb_id, ...)`（`L129 / L269 / L423`） -> 用原生实参 `mb_id` 硬断言 `cursor.slot == mb_id` 作为运行时漂移自检（不一致立抛异常）！
  4. **异常清理完备**：利用 `try/finally` 与 `ContextVar` 作用域管理，异常退出立即重置游标与回调上下文，与 `plan-sol:315`、`plan-astra:302` 要求一致，且完全在未修改的 `third_party/sglang` `4e155ecc` 上可离线验证！
- **结论**：建议 `spec.md` **否决构建期打补丁方案**，统一采用基于未修改 `4e155ecc` 公开 `HookRegistry` + `rev_4e155ecc.py` 显式版本锁定回调 + `PipelineCursor` 四点公开钩子方案（同时保留 `rev_4e155ecc.py` 在安装时的完整 40-hex SHA、方法存在性与 `inspect.signature` 严格校验，漂移即报 `unsupported_abi`）。

---

### 2.3 对 `plan-sol.md` 的专项质询

#### [S-2 · 构建图碎片化] §1.4（L80）与 §5.1（L348）另建根 `tests/CMakeLists.txt` 割裂 Stage 1 与 Stage 2 测试注册
- **原案主张**：`plan-sol.md:80,348` 提出保留 Stage 1 CTest 在 `src/engine/CMakeLists.txt:135–143`，同时新建顶层 `tests/CMakeLists.txt` 与 `tests/stage2/*` 来注册 Stage 2 的两个 CTest。
- **挑刺**：实仓根本不存在 `tests/` 目录（全部测试与 `header_audit.cmake` 集中在 `src/engine/tests/` 与 `src/engine/CMakeLists.txt:119–144`）。强行拆成两套 CMake 测试目录会导致 `stage2_header_check`、`PROLOGUE_BUILD_ID`、`prologue_templates` 靶标路径在两个 CMakeLists 间来回穿透，徒增复杂度。统一放在 `src/engine/tests/` 与 `src/engine/CMakeLists.txt`（并在全五项上加 `LABELS "deterministic;stageN"`）最简洁一致。

#### [S-3 · DigestDomain 语义混用] §2.2（L190–191）复用 `DigestDomain::shared` 给 `TemplateEntry` 与 `TemplateLibrary` 算哈希
- **原案主张**：`plan-sol.md:190–191` 将 `TemplateEntry` 和 `TemplateLibrary` 的摘要放进 `DigestDomain::shared`。
- **挑刺**：`DigestDomain::shared` 在 Stage 1 / 蓝图 §3.2 专用于跨语言共享声明文件（`sglang_contract.json`、`cost_families.json`）。将模板条目/库指纹塞进 `shared` 域语义混杂；若确需为 `Entry`/`Library` 赋内容摘要，`plan-astra.md:132` 使用已有 `DigestDomain::manifest`（带必填非空 `"kind"` 字段，正好符合 Stage 1 `io.py:198–201` 与 `json.cpp` 的 manifest 约束！）远比混用 `shared` 域合理；更优的是严格遵循蓝图 §4.1：仅对三层不可变核心对象（`Definition` -> `template_definition`、`Interface` -> `interface`、`Frame` -> `template_frame`）与 `sglang_contract.json`（`shared`）做内容寻址，库级收据用 `manifest`（`kind: "template_library"`）。

#### [S-4 · 遗漏 `pytorch/capture.py:218–222` 非线性守卫源]
- `plan-sol.md:229` 明确禁止 Guard 内变量相乘，但全文未盘点到 `src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222` 的 `GatherLayout.guard` 正在生产 `["mul", 1, *rule[:dim]]`！若不在 Stage 2 同批将其线性化（如 `plan-carbon:191` 所示），严格化的 Guard 解码器会在采集/编译包含 `all_gather` 的图时直接拒绝合法守卫。

#### [S-5 · `ErrorCode` 缺失 `cycle` 与 `template_gap`]
- `plan-sol.md:179` 仅新增 4 个 `ErrorCode`（`unsupported_abi`、`unsupported_version`、`ambiguous_template`、`unauthorized_rebinding`），未对模板组合环路（如 `i->a->b` + 父 `b->a`）和结构缺口给出独立 `ErrorCode` 映射，易与一般 `invalid_value` 混同。

---

### 2.4 对 `plan-astra.md` 的专项质询

#### [A-2 · 打包反例：仓内相对符号链接 `src/python/prologue/_resources/sglang_contract.json` 不具备跨打包形态移植性]
- **原案主张**：`plan-astra.md:253–255` 提出在 git 仓内创建 `src/python/prologue/_resources/sglang_contract.json -> ../../../shared/sglang_contract.json` 符号链接，并在 `docker/images/sglang/Dockerfile` 中用实体 COPY 覆盖该符号链接。
- **反例与维护隐患**：
  1. `pyproject.toml:39` 已用标准 `[tool.setuptools.data-files] "share/prologue" = ["src/shared/cost_families.json"]` 打包共享资产；另起炉灶搞一套 `_resources` 相对符号链接，与 `cost_families.json` 机制分裂。
  2. 指向包根之外（`../../../shared/`）的符号链接在 `sdist` 归档与非 POSIX / Docker build context 子目录拷贝中极易变成悬空链接（`plan-astra.md:254` 自己也不得不在 Dockerfile 里手工覆写为实体拷贝以绕开断链）。
  3. **更优替代**：沿用 `pyproject.toml:39` 与 `docker/images/sglang/pyproject.toml` 的 `[tool.setuptools.data-files] "share/prologue"` 打包实体 `src/shared/sglang_contract.json`，在 `docker/images/control/Dockerfile` 卸载 collector 后显式 `COPY src/shared/sglang_contract.json /opt/prologue/control/share/prologue/sglang_contract.json`，并由 `prologue/common/sglang_contract.py` 按「源码树配对路径 $\rightarrow$ control 容器固定路径 $\rightarrow$ `importlib.metadata` 已安装 distribution」加载（严禁依赖 `cwd`，严禁硬编码回退）。

#### [A-3 · 错误码命名偏离蓝图 §3.1，易造成 C++/Python 契约分裂]
- **原案主张**：`plan-astra.md:136` 新增 `unsupported_schema`、`digest_mismatch`、`unproven_template`，而省略了蓝图 §3.1/§4.1 中的 `unsupported_version`、`cycle`、`template_gap`；且把 Stage 2 模板组合成环继续混在 `invalid_value` 中。
- **挑刺**：在多阶段演进中，`unsupported_version`（版本不兼容）与 `invalid_value`（普通语法错）语义截然不同；`cycle`（组合环）与普通值错误也应可由机器测试精确区分（同时保留 Stage 1 `reachability.cpp:17` 对 Stage 1 `stage1_graph_trace` 的既有错误码不动，仅在 Stage 2 模板组合层将环路映射为 `ErrorCode::cycle`）。

#### [A-4 · 遗漏 `pytorch/capture.py:218–222` 非线性守卫源]
- 与 `plan-sol` 相同：`plan-astra.md:193` 禁止变量相乘（并正确指出了 `resources.py:241` 起对齐页长问题），但遗漏了 `src/python/prologue/integrations/runtimes/pytorch/capture.py:218–222` 的 `GatherLayout.guard` 动态乘法表达式，须在 `spec.md` 补齐。

#### [A-5 · 过度复杂的图同构后备与多维整数搜索风险]
- `plan-astra.md:198–201` 设计了含阶乘复杂度标签图同构后备的静态等价搜索器。虽然数学上严谨，但在 `stage2_template_closure` C++ 核 `<= 0.10s` 与 `D6` 最小实现约束下，应明确将搜索器预算（如 `max_branch_nodes = 4096`、`max_isomorphism_perms = 256`）写死为受控常数，超预算确定性产出 `unverified_disjointness` 而绝不引入无界运行时间风险。

---

## 三、诚实自纠：吸纳三方同行精华，补齐 `plan-neon.md` 的 7 处不足

经逐行对照实仓与三方同行盲规，以下 **7 处同行真知灼见**直接指出了我方 `plan-neon.md` 的缺陷，我方**全部诚实认领并强烈建议写入 `stages/stage-02/spec.md`**：

1. **集体通信白名单实仓纠偏（`plan-carbon:25`, `plan-sol:292`, `plan-astra:240` 命中，已核验 `templates.cpp:27–29`）**：
   - `src/engine/adapters/sglang/templates.cpp:27–29` 现役 7 元 `uniform` 数组实际含 `"quant_all_reduce"` 而缺 `"reduce"`！`plan-neon.md` 漏掉了 `"quant_all_reduce"` 且把 `"transfer"` 归进了 `uniform_payload_operations`。
   - **修正**：采纳蓝图 §4.2 四规则唯一表：`uniform`（8 项，同含 `quant_all_reduce` 与 `reduce`）、`split`（`all_to_all` / `all_to_all_single` / `all_to_all_v`）、`expert`（`dispatch` / `combine`）、`p2p`（`transfer`）；`ascend/host/services.py` 查表 `rule in {"uniform", "p2p"}`，不再把 `transfer` 误标为 `uniform`。
2. **`sglang_contract.json` 顶层 Schema 全面对齐蓝图 §4.2 `L721–727`（`plan-carbon:243–264`, `plan-sol:284–294`, `plan-astra:222–234` 命中）**：
   - `plan-neon.md` 遗漏了蓝图 §4.2 明确要求的 `framework_protocol_version`、`action_kinds`、`control_ports`、`signals`、`resource_calls`、`collective_payload_consistency`、`ipc`（含 4 条管理码与 worker 词表）。应全部按蓝图 §4.2 闭表落地（同时补入 `abi_revisions`）。
3. **`visible_reachability` 拒收重复可见事件 & 同名输入输出端口消歧（`plan-sol:213`, `plan-astra:146`, `plan-carbon:166` 命中，已核验 `reachability.cpp:19–22`）**：
   - `src/engine/core/graph/reachability.cpp:20` 显式拒绝重复 `visible` 事件！`plan-neon.md` 未说明共锚点（co-anchored）端口的去重归一。必须先按唯一事件 `anchor` 去重再调用 `visible_reachability`，再投影回 `(direction, name)` 端口边界对，且对同名入/出端口消歧。
4. **`pytorch/capture.py:218–222` `GatherLayout.guard` 线性化 & 去除 `resources.py:31–38,270–272` 的 `floor_div`/`mod`（`plan-carbon:23,191–192`, `plan-astra:193` 命中，已核验 `capture.py:218–222`）**：
   - `plan-neon.md` 漏掉了 `capture.py:218–222` 的动态乘法守卫，并放宽了 Guard 语法以迁就 `floor_div`/`mod`。采纳 `plan-carbon:191–192` 的代数线性化（`GatherLayout.guard` 转为区间合取/析取；`CacheInputs` / `prefix` 在参数层直接导出受检有界整数 `aligned_tokens` / `tail_tokens` 并用常系数线性等式约束），使 `Guard` 严格落在纯有限枚举 + 闭区间 + 常系数受检 `i64` 线性关系的极简可判定片段内！
5. **`map_members` 空序列（`K=0`）`min`/`max` 返回 `null`（`std::optional<int64_t>`），而非 `0`（`plan-carbon:234`, `plan-sol:275`, `plan-astra:177,392` 命中）**：
   - `plan-neon.md` 默认 `max([]) = 0` 会污染比较语义；统一为 `count=0, sum=0, all=true, any=false, min=null, max=null` 且 `sum` 强制左折叠受检 `checked_add_i64`（`[INT64_MAX, 1, -1]` 必报 `overflow`）。
6. **重叠候选区分「实例语义等价（选最小摘要并保留双来源）」vs「真歧义（`ambiguous_template`）」vs「超预算未证（`unverified`）**（`plan-carbon:202–204`, `plan-sol:231–233`, `plan-astra:198–202` 命中），并采纳 `plan-astra:38` 对 `local.cpp:39–41` 原 `closed_leaf` 盲拒一切 KV/slot 访问的修正（改为由 `RebindingCertificate` 权限公式 $N_s \subseteq C_s \subseteq S_s \cap T_{f(s)}$ 精准授权）。
7. **彻底迁出 `adapters/sglang/serving.cpp` 中的 Stage 3 会话编排至 `core/serving/sglang_session.cpp`（`plan-sol:65,107`, `plan-astra:324,332` 命中）**，使 `src/engine/adapters/` 下**全部 `.hpp` 与 `.cpp`** 100% 物理剥离 `nlohmann_json` 与 `core/legacy/`；同时补齐 `source.py:441–450` `template_matches` 同步改造与 `NativeConfiguration` 的 `pp_async_batch_depth` 贯通！

---

## 四、致总控协调者的 `stages/stage-02/spec.md` 收敛裁决建议

建议 `spec.md` 以最小复杂度、零历史包袱、100% 可离线验证为原则，锁定以下 **8 条最终仲裁结论**：

1. **包 C 零补丁决策**：否决 `plan-sol`/`plan-astra` 的构建期 SGLang 补丁（避免 `install_sglang.sh` 离线不可构建与三轨源码分裂），采用**未修改 `4e155ecc` + 公开 `HookRegistry` + `rev_4e155ecc.py` 显式版本绑定回调（含完整 SHA 与 `inspect.signature` 校验）+ `PipelineCursor` 四公开钩子（`init_pp_loop_state`、`recv_requests`、三条循环各自选批出口含 `maybe_prepare_mlp_sync_batch`、`_pp_launch_batch(mb_id)` 自检）**；完全零 `ast`/`exec`/`settrace`/`_getframe`。
2. **CMake 与头文件净室边界**：采纳 `prologue_contracts -> prologue_graph -> prologue_templates -> prologue_sglang` 纯净室单向静态库链；将旧会话装配迁至 `core/serving/sglang_session.cpp`（在 `prologue_core` 内），`adapters/sglang/serving.{hpp,cpp}` 只产纯数据计划，**不将 `ActionGraphs` 下放 `core/contracts/`**；所有测试统一留在 `src/engine/CMakeLists.txt` 与 `src/engine/tests/`；逐头 `-fsyntax-only -H`（不传 `nlohmann` 路径）覆盖 `contracts/ + graph/ + templates/ + adapters/` 全部公开头，加源码静态洁净断言。
3. **单一真源与打包**：`src/shared/sglang_contract.json` 严格采用蓝图 §4.2 闭表（含 4 类集体通信共 14 项标准拼写、4 管理码 + worker 词表、`abi_revisions`）；CMake 用 `file(READ ... HEX)` 生成私有字节数组并纳入 `CMAKE_CONFIGURE_DEPENDS` 与 `engine_inputs`；Python/wheel/SGLang 镜像沿用 `share/prologue` 实体 `data-files`（零 symlink），control 镜像卸载 collector 后显式拷贝至 `/opt/prologue/control/share/prologue/sglang_contract.json`；加载顺序严格「源码树配对 $\rightarrow$ control 固定路径 $\rightarrow$ 已安装 distribution」（防读脏 wheel）；`src/shared/cost_families.json` 原始 SHA-256 `671453e4faad5240c268606666fd61295527c3386cf5cf0165b8c94900298199` 零改动（`MF-01`）。
4. **五层模型与 Stage 5 隔离**：五层对象严格按 `TemplateDefinition`（`template_definition`）、`TemplateInterface`（`interface`）、`TemplateFrame`（`template_frame`）、`TemplateEntry`、`TemplateLibrary` 落地；在 `work_costs.cpp` / `work-identities` 边缘提供唯一集中投影保持 Stage 5 资产和 `stage1.py` 零回归，不向 15 个 Stage 5 Python 文件扩散 `definition["graph"]` 改造；同步更新 `verification/core/source.py:441` `template_matches` 与 `host/libraries/{templates,release,increment}.py`（删除 `join-observation` 改走 `link-templates` 闭合导入）。
5. **四向 `InterfaceId`**：按唯一事件 `anchor` 去重后调用 Stage 1 `visible_reachability`，产出 `in->out`、`out->out`、`in->in`、`out->in` 全四向可达与同名入/出端口消歧，完整覆盖 §4.1 全部 4 组黄金向量。
6. **纯线性可判定 `Guard` 与三态候选裁决**：同步线性化 `pytorch/capture.py:218–222` `GatherLayout.guard` 与 `sglang/shared/resources.py:31–38,270–272` 对齐参数，Guard 严限有限枚举 + 闭区间 + 常系数受检 `i64` 线性关系；有界搜索器区分「证明互斥」「重叠且语义等价（确定最小摘要 + 并来源）」「重叠且差异见证（`ambiguous_template`）」「超预算（`unverified`）」。
7. **`RebindingCertificate` 与 `map_members`**：用 $N_s \subseteq C_s \subseteq S_s \cap T_{f(s)}$ 替换旧 `local.cpp:39–41` 盲禁状态槽的 `closed_leaf`，失败原子回滚原库零变化；`map_members` 支持 `K=0`（`count=0, sum=0, all=true, any=false, min=null, max=null`，零内部工作/状态效果，外层真实批级操作显式保留）与左折叠受检归约，彻底删除 `prebuilt_*` 的 `eq(members, K)` 硬守卫与 `pages.free` 的 `release_target_empty` 伪分支（同时保留 `allocator_npu.py:139–155` 的真实 CPU 往返拷贝与 `page_reuse` 语义）。
8. **统一 `ErrorCode` 与 5 项门禁**：`ErrorCode` 在 Stage 1 八码之外统一增补 `unsupported_version`、`unsupported_abi`、`cycle`、`template_gap`、`ambiguous_template`、`unauthorized_rebinding`（Stage 1 现有 `stage1.py` 仅将 `L245` `"fixture"` 对齐为 `"4e155ecc31af486c2878af4943a41c8378f69525"`，生产零后门）；`self_check.py` 注册并校验全部 5 项 `deterministic` CTest（C++ `< 2.0s`、全门禁 `< 5.0s`）。
