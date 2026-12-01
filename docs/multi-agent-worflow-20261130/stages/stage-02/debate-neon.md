# Stage 2 Step 4 · Round 2 四方交叉举证辩论（`reviewer-neon` 原理与最小性检察官）

> **辩论人**：`reviewer-neon`（`gemini-4-neon-xhigh`，只读核验）  
> **交叉审查对象**：`review-r1-carbon.md`（`C-01..07`）、`review-r1-sol.md`（`MF-SOL-01..07`, `SI-SOL-01..02`, `LA-SOL-01`）、`review-r1-astra.md`（`ASTRA-01..11`）及本方 `review-r1-neon.md`（`MF-01..07`, `SI-01..04`）  
> **四方门控共识**：**4/4 一致评定 `D` 级、退回 `builder-sol` 执行 Step 3R 根因修复后再审**  
> **本方辩论结论**：将四方全部独立发现按根因归并为 **10 组非重叠 `Must Fix` 根因簇（含 4 项包 C 子项共 13 个精准修复点）**、**4 项 `Should Improve`**、**1 项 `Nice to Have`**、**1 项 `Leave Alone`**；正面**反驳** `Carbon`/`Astra` 对 `CacheInputs` 分页松弛和式的误放行，**反驳** `Astra` 将硬编码构建机路径降级为 `Should Improve`，并依据 `Sol`/`Astra` 的裸机反例**主动上调**本方 `SI-01` 至 `Must Fix`（合并入根因簇 1）。

---

## 一、三处正面交锋与定级校正

### 1. 反驳 `reviewer-carbon`（§Sound `L166`）与 `reviewer-astra`（§一 Clause 5 `L21`）：`CacheInputs` / `prefix` 分页守卫是 `spec.md` 第 5 条明文禁止的松弛和式（坚持 `Must Fix`）

- **分歧焦点**：`Carbon` 称 `sglang/shared/resources.py:34–43, 270–280` 检算对齐“algebraically exact”，`Astra` 称“分页 270 组满足精确商余关系”，二者均判定 Clause 5 分页迁移通过。
- **源码与数学举证反驳**：
  - 两位同行检验的是 Python 生产函数 `CacheInputs.aligned(tokens, page)`（对给定实参算出商余），但**漏检了导出到 C++ 模板引擎的 `Guard` 谓词本身**（`src/python/prologue/integrations/frameworks/sglang/shared/resources.py:44–45, 281–283`）：
    ```python
    guards = [["eq", ["add", "cache_aligned_tokens", "cache_tail_tokens"], "cache_tokens"],
              ["le", 0, "cache_tail_tokens"], ["lt", "cache_tail_tokens", "page_size"], ...]
    ```
  - **反例**：令 `page_size = 16, cache_tokens = 20`，代入非法非页对齐值 `cache_aligned_tokens = 15, cache_tail_tokens = 5`（`15 % 16 != 0`）：`15 + 5 == 20 ∧ 0 <= 5 ∧ 5 < 16 ∧ 0 < 15` 全部为真！
  - 这**逐字违背 `spec.md:32`** 的终局裁决：*“分页对齐与余数在具型参数生产边缘受检计算并导出有界整数关系，**禁止只写不保证整除的松弛和式**”*。
  - **第一性原理最小解**：由于每条模板域中 `page_size = P` 为已知正整数常量，应以整数页数 `cache_pages = cache_tokens // P`（`query_pages = query_tokens // P`）与余数 `cache_tail_tokens` 参数化，导出常量系数线性欧几里得除法守卫：`["eq", "page_size", P]` ∧ `["eq", ["add", ["mul", P, "cache_pages"], "cache_tail_tokens"], "cache_tokens"]` ∧ `0 <= tail < P`。由带余除法唯一性定理，该谓词既严格落在纯线性片段内，又充要保证 `P | (tokens - tail)`。**主张四方合议将 `NEON MF-07` 纳入 `Must Fix`！**

### 2. 反驳 `reviewer-astra`（`ASTRA-10`）：`patch_4e155ecc.py` 硬编码代理路径与 `build/clean-stage2` 必须定级 `Must Fix`，不得降级 `Should Improve`

- **分歧焦点**：`Neon (MF-01)` 与 `Carbon (C-04)` 均定级 `Must Fix`；`Astra (ASTRA-10)` 虽同样实测 `apply(Path("/build/prologue/test-copy"), ...)` 立即报错，却定级为 `Should Improve`。
- **举证反驳**：
  - `src/python/prologue/integrations/frameworks/sglang/abi/patch_4e155ecc.py:161–164` 硬编码 `("/tmp/prologue-codex", "/workspace/prologue/build/clean-stage2", "/home/prologue/build/clean-stage2")`，且 `docker/images/sglang/Dockerfile:12–15` 与 `src/engine/tests/stage1.py:1547` 同步泄露代理私有目录 `/tmp/prologue-codex`。
  - 进入 Stage 3（`build/clean-stage3`）或按蓝图 §7.4 使用 `/build/prologue` 构建时，`stage2_sglang_contract` CTest **100% 立即崩毁**。用阶段名与代理私目录代替本质安全不变量（拒绝 `.git` 工作树、`third_party/sglang` 真实路径、symlink 与 `st_nlink != 1`）属于明确的工程契约破坏与跨阶段阻塞雷。**主张 3/4 统一归为 `Must Fix`！**

### 3. 采纳同行实证反例并主动上调本方定级：`SI-01` 合并 `MF-SOL-01` / `ASTRA-02` / `ASTRA-04` / `C-05` 升级为 `Must Fix`

- **本方复核与自省**：本方在 Round 1 将 `addressed_document` 包裹 `legacy_projection` 与 `link-templates` 降级写为 `SI-01`，当时尚未构造出“不改地址改变行为”和“Python/C++ 读端分裂”反例。
- **源码逐行核实同行反例**：
  - `src/engine/core/templates/identity.cpp:55–64` 确在每层 `ObjectTable::frame` 删除 `guard` 且 `child_bindings` 不携带子帧守卫，导致 `MF-SOL-01` / `ASTRA-02` 实测**全部 4 张对象表与 `entry_index` 逐字节相同，而 `instantiate` 行为相反**；
  - `src/python/prologue/host/libraries/release.py:24–65` 确仅核对 `objects` 摘要就无条件返回 `bindings["legacy_projection"]`，导致 `ASTRA-04` 实测篡改 `legacy_projection` 中 `repeat_count=7` 时 **Python 接受而 C++ 报 `invalid_reference /objects`**；
  - `src/engine/tools/commands.cpp:289–290`（`link-templates` 写 `library.document()`）、`production.py:221`、`scheduler.py:415` 保留双公开格式并静默丢弃 `import_receipts`（本方 Probe 5 与 `C-05`、`MF-SOL-01` 共同确证）。
- **结论**：本方完全认同上述实证，将 `SI-01` 正式上调为 **`Must Fix`（根因簇 1）**——子守卫必须入址、读端不得信任未经对象导出/核验的 `legacy_projection`、公开编译与链接入口统一输出 v2。

---

## 二、对同行其余独立发现的逐项源码复核与背书

以下同行独立发现均已由本方逐行穿透源码核验成立，全部明确背书：

| 同行编号 | 本方源码核验锚点 | 复核结论与定级意见 |
| :--- | :--- | :--- |
| **`C-01 (1A/1B/1D)`**（扩展本方 `MF-06b`） | `src/engine/core/templates/bindings.cpp:168–204` | **强力背书 `Must Fix`**。本方测得无证父帧读槽被子帧写洗白（1C）；`Carbon` 进一步证出受证子树因开放世界 `map` 在中跳空 `state_permissions: []` 时可被未认证/已认证孙帧直接越权写（1A/1B），且 `L197` 只验 `state_need` 漏验 `slot.permissions` 导致产出非法 `write` 声明（1D）。必须引入 `under_certificate` 闭世界语义并同步从祖先 `state_slots` 播撒上限！ |
| **`MF-SOL-05`** | `src/engine/core/templates/bindings.cpp:147–150`；`adapters/sglang/actions.cpp:143` | **强力背书 `Must Fix`**。`bindings.cpp:148` 写死 `bound->second != pool`，而真实 serving 在 `actions.cpp:143` 固定将模板角色 `"local"` 绑定到参与者身份 `group_`（如 `"participant/rank0"`），导致一切带证书的 `"local"` 池模板在 serving 100% 报 `unauthorized_rebinding`！ |
| **`ASTRA-05`**（同本方 `MF-06b` 同源项） | `src/engine/adapters/sglang/templates.cpp:433`；`core/templates/local.cpp:106–184` | **背书 `Must Fix`**。`link_serving_libraries` 传默认空 `source_resources` 绕过 `certified` 分支，跨库导入闭合叶零证书落盘。应取消空 span 推断，显式传入源资源与授权上下文。 |
| **`ASTRA-01`** | `src/engine/core/templates/interface.cpp:39–41`；`production.cpp:309–325`；`spec.md:41` | **强力背书 `Must Fix`**。`InterfaceConstruction` 跳过全部 `mapped` 子槽且不读 `member_edges`，使 `prebuilt_prepare` 以单一 `causality=[]` 接口混代表 `K=0`（共锚零路径）与 `K>=1`（`call.enter -> ... -> call.return` 正长路径），直接违背 `spec.md:41`（“若空/非空可见接口真有差异，以可证 `Guard` 分立接口”），并与本方 `MF-06a` 同属 `InterfaceId` 语义残缺。 |
| **`MF-SOL-02`** | `src/engine/core/templates/selection.cpp:482–489` | **背书 `Must Fix`**。`if (!chosen.frame && !chosen.ambiguity)` 让 `observed` 候选直接短路跳过 `imported` 候选，掩盖同调用域上语义不相容的真实 `ambiguous_template`。应统一归并全部合格候选（仅语义等价时按摘要选代表并留源）。 |
| **`MF-SOL-03`** | `src/engine/core/performance/work_costs.cpp:18–32, 246–259`；`host/performance/requirements.py:81–130` | **强力背书 `Must Fix`**。新符号化工作（`map_members` / `repeat`）产生 `CostGap` 时把含 `empty_members_no_effects`/`repeat` 的新 definition 直接送入 `CostRequirements.gap -> prologue cost-points`，触发 `validate_cost_definition` schema 报错而非正常成本缺口，违反 `spec.md:25`。 |
| **`MF-SOL-04`** | `src/python/prologue/host/libraries/templates.py:71–143`；`spec.md:37` | **背书 `Must Fix`**。`spec.md:37` 明示打通 `LibraryStore.publish -> increment.apply -> TemplatePublication -> link-templates -> query-template -> current.json`，但 `TemplatePublication.assemble` 仅调 `import-templates` 从未调 `link-templates`，多 worker 局部实现无法在事务内合流。配合簇 1 将 `link-templates` 升为 v2 后接入事务可一步闭环。 |
| **`ASTRA-07`** | `src/engine/core/templates/selection.cpp:372–384`；`instance.cpp:108–109` | **背书 `Must Fix`**。`FrameSelection::resolve` 在 `!work_.contains(map_input)` 时跳过校验，使 `query-template` 报 `covered` 而 `instantiate` 报 `missing structured field`，与 `NEON MF-05` / `ASTRA-06` 同属 `map_members` 输入契约断裂。 |
| **`MF-SOL-07` + `ASTRA-08`** | `src/engine/adapters/sglang/contract.cpp:58–108`；`common/sglang_contract.py:104–138` | **背书 `Must Fix`**。C++ 接受 `use × payload` 笛卡尔积（如 `control/tensor`），Python 用 `.get()` 误纳 `{"use":"undefined","payload":null}` 且列表值抛 `TypeError`，且两端均未检验 8/3/2/1 必备集合通信操作完整性。 |
| **`ASTRA-09`** | `src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py:54–83` | **并入 `Must Fix`（簇 10b）**。`verify_loaded` 缺失 owner/方法时泄出原生 `AttributeError` 而非 `ContractError(UNSUPPORTED_ABI)`，应与主插件接入及延迟导入校验一并修齐。 |
| **`C-06`** | `src/engine/core/templates/selection.cpp:585–602` | **背书 `Should Improve`（建议随簇 3 顺手闭环）**。放宽 `concrete_leaf` 对不含 `map_members`/`row_call`/`state_input` 的纯参数帧启用 `same_realization`，使发布期能拦截带张量/状态槽的真实歧义。 |
| **`SI-SOL-01`** | `src/python/prologue/common/sglang_contract.py:39–41` | **背书 `Should Improve`**。`pip --target .../site-packages` 因目录名特判错选外层 `share`，应连同本方 `SI-03`（去 `/opt/prologue/control` 硬编码）统一按真实 distribution `RECORD` 归属解析。 |
| **`SI-SOL-02` / `ASTRA-11` / `C-07` / `LA-SOL-01`** | `stage2.py:86,119`；`calls.py:114`；`library.cpp:334–345` | **全部认可原定级**（`SI-SOL-02`、`ASTRA-11` 为 `Should Improve`；`C-07` 为 `Nice to Have`；`LA-SOL-01` 为 `Leave Alone`）。 |

---

## 三、本方独有但须提醒全庭勿遗漏的两项高危 `Must Fix`（包 C 运行期断链）

除 `MF-07`（分页松弛和式）外，本方在 Round 1 另有两项**其他三位同行未触及、但一旦进入真实端到端仿真必然触发故障**的包 C 源码实证缺陷，建议 `reviewer-sol` 务必原样收入联合终裁清单：

1. **`NEON MF-02`（观察/控制 `allocation` 条件键永久失配与跨段泄漏）**：
   - `sglang/shared/selection.py:74–75` 在 `AllocationCapture.choice(pages)` 中仅在观察态（patched `allocator_npu.py`）向持久化 `frame.condition` 写入 `"allocation_branch"`（且硬编码 `200`）；
   - 控制态 `PageAllocator.alloc_extend`（`sglang/control/resources.py:204–219`）从不调用 `allocator_choice`，两端仅共享 `ResourceCalls.allocate`（`sglang/shared/resources.py:149–151`）写入的 `frame.segment_facts["allocation"]`；
   - 结果：观察态模板 `entry.condition` 必含 `"allocation_branch"`（并跨 `suspend/resume` 污染后续分段），而控制态请求永不含 `"allocation_branch"`，在 `roots_.find({action, condition})` 精确查表时**每次 `alloc_for_extend` 100% 触发 `no_declared_candidates`**！修复极简（~5 行）：删除 `"allocation_branch"` 键，统一归并至 `segment_facts["allocation"]` + `AllocationABI.extend_branch`。
2. **`NEON MF-03`（`pp_async_batch_depth` 在 C++ 服务层静默丢弃）**：
   - `configuration.py:105` 与 `acquisition/target.py:108` 已将 `pp_async_batch_depth` 写入 `task.json` 的 `settings`，`control/scheduler.py:160` 也尝试读取 `settings.get("pp_async_batch_depth", 0)`；
   - 但 `src/engine/core/serving/sglang_session.cpp:80–100`、`controller/native.hpp:40–46`、`controller/native.cpp:49–58` 完全未读、未存、未下发 `pp_async_batch_depth`，导致真实 `prologue serve` 中任何 `pp_async_batch_depth > 0` 配置均静默退化为 `0`，直接违反 `spec.md` Clause 9 要求。修复清晰紧凑（~15 行 + 1 条 `configure` 断言）。

---

## 四、建议四方合议根因簇清单（供 `reviewer-sol` 整合 `review-debate.md`）

| 簇号 | 对应条款 | 归并成员编号 | 核心修复契约（最小闭环） |
| :---: | :---: | :--- | :--- |
| **R-01** | Clause 3 | `MF-SOL-01` + `ASTRA-02` + `ASTRA-04` + `C-05` + `NEON SI-01` | 子帧守卫纳入已寻址 `child_bindings`；C++/Python 读端以已验证五层 `objects` 为唯一权威（消除 `legacy_projection` 脑裂）；`link-templates`、`production.py:221`、`scheduler.py:415` 统一走 v2 并保留 `import_receipts` 与 `sglang_contract_digest` 自检。 |
| **R-02** | Clauses 4, 7 | `NEON MF-06a` + `ASTRA-01` | `InterfaceId` 纳入内部事件与子帧的真实 `boundary_effects`；对 `map_members` 空（共锚）与非空（正长路径）可见因果差异，按 `spec.md:41` 以可证 `Guard` 分立接口并计入 `member_edges` 可达闭包。 |
| **R-03** | Clause 5 | `NEON MF-06c` + `C-02` + `MF-SOL-02` + `ASTRA-03`（+ `C-06`） | `overlap_qualifications` 改为在公开自由参数域上分别代换各自 `fixed`/`constants` 证明且未证绝不标 `disjoint`（顺带放宽 `comparable`）；`select_result` 消除 `observed` 对 `imported` 冲突的静默短路。 |
| **R-04** | Clause 6 | `NEON MF-06b` + `C-01 (1A–1D)` + `MF-SOL-05` + `ASTRA-05` | `verify_rebindings` 实现闭世界 `under_certificate`、从无证祖先 `state_slots` 播撒权限上限、校验 `slot.permissions <= limit`、解析 serving 符号池映射（`local -> group_`）；`link_serving_libraries` 显式签发本跳证书。 |
| **R-05** | Clauses 2, 7 | `NEON MF-05` + `ASTRA-06` + `ASTRA-07` | `instance.cpp:204` 按 `map_members.input`（而非写死 `members`）判空；`selection.cpp:372` 与 `instance.cpp:108` 统一强制要求 `map_input` 存在（显式 `[]` 为合法 `K=0`）。 |
| **R-06** | Clause 5 | `NEON MF-07` | `sglang/shared/resources.py:41–52, 275–284` 废除松弛和式，改用常量系数 `P * pages + tail == tokens` 线性欧几里得除法守卫。 |
| **R-07** | Clause 3 | `MF-SOL-03` | `work_costs.cpp` 与 `requirements.py` 在成本边界隔离符号化工作缺口与旧 `validate_cost_definition` schema，避免新符号化 `CostGap` 流入 `cost-points` 报 `invalid_value`。 |
| **R-08** | Clauses 6, 10 | `MF-SOL-04`（+ `NEON SI-04`） | 将 `link-templates` 接入 `LibraryStore.publish -> TemplatePublication.publish` 事务并回读链接后产物，补齐双 worker 链接、经 `import-templates` 的越权拦截与成本失败原子回滚实测。 |
| **R-09** | Clause 8 | `MF-SOL-07` + `ASTRA-08` | 对齐 C++ 与 Python `sglang_contract.json` 闭表校验：`use/payload` 合法二元组一致、拒坏类型且不抛 `TypeError`、校验 8/3/2/1 必备操作集完备性并双端同突变矩阵对拍。 |
| **R-10** | Clauses 9, 10 | `NEON MF-01..04` + `C-03, C-04` + `MF-SOL-06` + `ASTRA-09, ASTRA-10` | **包 C 四处闭环**：① 清除 `patch_4e155ecc.py` / `sglang/Dockerfile` / `stage1.py` 中 `/tmp/prologue-codex` 与 `build/clean-stage2` 硬编码，改检 `.git`/子模块本质不变量；② `verify_loaded` 接入主采集插件与延迟导入激活后校验、缺 owner 转 `UNSUPPORTED_ABI` 并补 5 类负例；③ 去除仅观察态 `allocation_branch` 键，双端统一走 `segment_facts["allocation"]`；④ 在 `sglang_session.cpp` + `controller/native.{hpp,cpp}` 贯通并校验 `pp_async_batch_depth`。 |

**非阻塞结转 / 顺手优化（`Should Improve = 4`, `Nice to Have = 1`, `Leave Alone = 1`）**：
- **`SI-1`**（`SI-SOL-01` + `NEON SI-03`）：修复 `sglang_contract.py` `--target .../site-packages` 归属与 `/opt/prologue/control` 硬编码；同步补齐 `sglang_contract.json` 现役根动作名（`transfer_send`/`transfer_receive`/`cache_match`/`cache_insert`）。
- **`SI-2`**（`NEON SI-02`）：加深 `lower_member_calls` 同 `tag` 递归成员结构一致性校验，并放宽 `compatible_boundary` 仅比对控制进出口。
- **`SI-3`**（`ASTRA-11`）：`CallSegments.prebuilt_member` 建立 $O(1)$ `id -> row` 索引消除 $O(K^2)$ 扫描。
- **`SI-4`**（`SI-SOL-02` + `NEON SI-04`）：PP 夹具补正确槽原生 `_pp_launch_batch` 与 MLP sync 改写断言，并压缩 `stage2_template_closure` 墙钟余量至 `<1.5s`。
- **`NH-1`**（`C-07`）：`read_frame` 可选字段显式 JSON `null` 容错或定位诊断。
- **`LA-1`**（`LA-SOL-01`）：保持 Stage 1 登记的 `SI-R4-01` / `SI-R4-02` 结转。
