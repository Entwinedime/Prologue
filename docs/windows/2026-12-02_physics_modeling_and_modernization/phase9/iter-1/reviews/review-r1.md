# Phase 9 Iteration 1（`iter-1`）Round 1 终版权威审查报告

- **仲裁者**：`p9-i1-rev-merge-r1`（独立核验实时源码、完整 `git diff 131efd5` 与隔离容器门禁，仲裁合并 `review-r1.a.md` 与 `review-r1.b.md`）
- **审查范围**：分支 `physics-modeling-and-modernization`，未提交工作树对照基线 `HEAD = 131efd5`（66 个受追踪文件修改 + 11 个新建 `tests/` 文件；8 份 `src/` 遗留测试文件全量迁出并删除）
- **权威依据**：[`AGENTS.md`](../../../../../../AGENTS.md)（§1–§2）· [`swarm-workflow.md`](../../../swarm-workflow.md)（§4 四层宪法）· [`phase-9-repo-quality-polish.md`](../../../phases/phase-9-repo-quality-polish.md) · [`phase9/iter-1/plan.md`](../plan.md) · `.agents/skills/{modern-cpp,python-dev,codebase-design,ponytail}`
- **只读声明**：仲裁过程未改动任何生产源码、测试、CMake、Dockerfile 或设计文档；所有容器验证均采用 `--rm --runtime runc --network none` 与 `:ro` 只读挂载，临时产物隔离于容器 `/tmp`。

---

## 一、总体结论

- **Verdict**：**`PASS`**
- **Must Fix（阻塞项）**：**`0`**
- **Suggestions（非阻塞，交接至 Iter 2 / Iter 3）**：**`5`**（其中 1 条来自 Draft B 的建议经源码核验为误报，已明确驳回）

**权威裁决说明**：本次实现（`p9-1-impl-r1`）完整、克制且零偏差地落定了 `phase9/iter-1/plan.md` 全部 5 个工作包（WP-1 ~ WP-5）与 §5 全部 7 项非目标边界守门。`src/` 生产源码树已 100% 净空遗留测试与空目录，CMake 生产/测试双层分层及无 `nlohmann_json` 探针镜像双模式构建清晰稳健；WP-2 全部 12 项死符号/重复接缝/死依赖清零；WP-3 全部 6 项跨闭包真实缺陷均在单一根因拥有者处精准修复并补齐高信噪比回归快测；WP-4 全仓 Python 3.11 静态类型失准、裸 `AbstractContextManager`、重复导入与文本 I/O UTF-8 编码全部清零；WP-5 全仓排版呼吸感阈值全线达标。Draft A 与 Draft B 独立给出 `PASS / 0 Must Fix` 共识，并经仲裁者对照实时工作树与容器门禁独立复验成立。

---

## 二、双独立审查仲裁摘要（Draft A vs Draft B）

| 仲裁议题 | Draft A（`p9-i1-rev-a-r1`） | Draft B（`p9-i1-rev-b-r1`） | 仲裁者实时源码核验与最终裁决 |
| :--- | :--- | :--- | :--- |
| **1. 总体结论与 `Must Fix`** | `PASS`（`0` Must Fix） | `PASS`（`0` Must Fix） | **采纳共识（`PASS` / `0` Must Fix）**：全量核对 `git diff 131efd5` 及 8 份迁移测试逐行差异，无断言流失、无越界改动、无兄弟猜忌防御膨胀，Gate 1–5 全绿。 |
| **2. 精确行号与统计口径对齐** | `CMakeLists.txt:26-34`、`trace_store.py:31,41`、`observers.py:239,405,423`、`communications.py:400`；未计块头空行注释总数 | `CMakeLists.txt:26-33`、`trace_store.py:32,39`、`observers.py:239,405,424`、`communications.py:402`；记 `src/python/` 块头空行接注释 81 处 | **按实时工作树统一纠偏**：精确锚点为 `CMakeLists.txt:26-33`（全文件 33L）、`trace_store.py:33,40`、`observers.py:239,405,423-424`、`communications.py:401-402`；全仓 `:\n\n    # ...` 经独立扫描共 **86** 处（全部位于 `src/python/`）；`control/Dockerfile` 26 条 COPY 映射 36 个非 `third_party` 文件（24 模块导入 0 `torch_npu`），`sglang/Dockerfile` 29 条 COPY 映射 82 个非 `third_party` 文件（0 测试/host 泄漏）。 |
| **3. `tests/engine/test_support.hpp` 呼吸感** | Sug #1（`≤30L` 压缩省略空行与三元 `throw`，建议 Iter 2 放宽至 ~34L） | Sug #1（同类建议，~33L + `if (!ok) throw ...`） | **合并吸收为 Sug #1**：实时核验 `tests/engine/test_support.hpp:1-30` 确因贴近 `≤30L` 约束省略 3 处常规空行且 L8 用 `ok ? void() : throw ...`，不阻塞本轮，交接 Iter 2 润色。 |
| **4. 块头后空行接注释 & 生产 C++ 紧凑段** | Sug #2（5 处示例）+ Sug #3（`selection.cpp:222-254` 33L） | Sug #3（81 处统计）+ Sug #2（列出 5 处 32–33L C++ 文件） | **合并吸收为 Sug #2、Sug #3**：前者精确更新为 86 处，后者保留完整 5 处锚点，均符合 `plan.md` §5.6 边界，留归 Iter 2/3。 |
| **5. `host/cli.py:120-124` 单独传 `--storage-bytes`** | 未提 | Sug #4：认为无 `--deployment` 单传 `--storage-bytes` 静默无效果，建议 Iter 2 考虑纳入报错 | **明确驳回（事实核验不成立）**：实读 [`exploration.py:39,52-53`](../../../../../../src/python/prologue/host/workflow/exploration.py#L39-L53) 证实，无 `--deployment` 时单独传入 `--storage-bytes`（要求 `>= 1`）是**刻意支持的离线工作空间存储上限功能**（`OperationLimit(self.root, args.storage_bytes)`）。若按 Sug #4 纳入拒收将直接破坏既有功能，严禁在 Iter 2 误改。 |
| **6. `development.md:21` `bash -lc` 与 `PROLOGUE_SANITIZER` 双份 CMake** | Sug #4（记录 `CMakeLists.txt` 与 `tests/probes/CMakeLists.txt` 12L sanitizer 重复，符合 `ponytail` 暂不抽） | Sug #5（`development.md:21` `bash -lc` vs `README.md:17` `bash -c`） | **分别吸收为 Sug #4、Sug #5**：核实 `modeling/Dockerfile` 无 `ENV LD_PRELOAD`，`development.md:21` 仅属文档风格差异，Iter 2 可统一为 `bash -c`；sanitizer 12L 重复仅两处，维持现状并在未来出现第三个独立入口时再抽象。 |

---

## 三、四层宪法质量审计摘要与全仓净变化

### 第一层（高层概念）：顶层架构、构建解耦与物理/业务主线正确性（PASS）

1. **生产/测试彻底物理分层（WP-1）**：
   - `src/` 下 8 份遗留测试全部迁入 `tests/{engine,probes,python}/`，原路径及空目录（`src/probes/ascend/tests/`、`src/python/prologue/integrations/platforms/ascend/abi/`）全部清零，`src/` 100% 回归纯净生产源码。
   - [`CMakeLists.txt:26-33`](../../../../../../CMakeLists.txt#L26-L33)、[`src/engine/CMakeLists.txt`](../../../../../../src/engine/CMakeLists.txt) 与 [`src/probes/ascend/CMakeLists.txt`](../../../../../../src/probes/ascend/CMakeLists.txt) 完整剥离测试耦合与 `PROLOGUE_PROBE_TESTS_ONLY`；`src/probes/ascend/CMakeLists.txt:8-11` 对空 `PROLOGUE_ASCEND_INCLUDE_DIR` 明确 `FATAL_ERROR`，生产 `libprologue_ascend_observer.so` 正常导出 `T dlsym`，`libprologue_ascend_weights.so` 正常注册 `torch.ops.prologue_ascend.move_weight_`，[`docker/images/sglang/Dockerfile`](../../../../../../docker/images/sglang/Dockerfile) 零改动即完全兼容且不再夹带测试源码。
   - [`tests/probes/CMakeLists.txt`](../../../../../../tests/probes/CMakeLists.txt)（63L）清晰实现双模式构建（无 `nlohmann_json` 的 GCC 11.4 镜像独立配置 vs 根工程引入继承），测试专用库 `test_ascend_observer` 独立绑定 `{ local: dlsym; };` 版本脚本兼容三套 Sanitizer，CTest 命令以 `env LD_PRELOAD=` 隔离镜像默认预加载。
2. **跨闭包真实缺陷精准收口（WP-3）**：
   - **WP-3.1（[`contracts.py:41-47,143-160,175-186,249-256`](../../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/contracts.py#L41-L47)、[`primitive_recipes.py:19,30-31`](../../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L30-L31)）**：单源 `is_physical_primitive()` 消除重复判定；`check_local_placement` 先拦截 `work == "collective"` 物理 peer 不足再对物理原语提前返回，使少卡 `full` 部署可为多卡目标补采单卡/适卡物理原语，同时超卡 peer 仍由 L146 与 `LocalPrimitive.session_key` 严格拦为 `missing_physical_peers`；`LocalCut.workers` 与 `LocalRule.physical_card` 补齐卡数不足时的 `EvidenceGap("missing_physical_workers")`，彻底闭合物理原语无法反演回退时可能泄漏未捕获 `ValueError` 的缺口。
   - **WP-3.2（[`primitive_recipes.py:125-126`](../../../../../../src/python/prologue/integrations/frameworks/sglang/acquisition/primitive_recipes.py#L125-L126)）**：`_norm()` 补 `implicit_head` 回退并保护 `model.get("num_attention_heads")`，避免缺键 `KeyError`。
   - **WP-3.3（[`increment.py:195`](../../../../../../src/python/prologue/host/libraries/increment.py#L195)）**：`fitted["primitive_sources"]` 改为与 `merge_fitted_costs` 输出取并集，防止覆盖历史保留来源。
   - **WP-3.4（[`cli.py:117-136`](../../../../../../src/python/prologue/host/cli.py#L117-L136)）**：`predict_explore` 在 `read_json(args.input)` 前即完成 `--deployment` 与预算选项一致性校验，非法组合立即退出码 `2`。
   - **WP-3.5（[`structure.py:196-202`](../../../../../../src/python/prologue/verification/structure.py#L196-L202)）**：采用 `trace.complete or returned in trace_values`，精确匹配引擎先写 `completion` 后由控制 peer 异步回传 `action_values`/`state_query` 的因果时序。
   - **WP-3.6（[`commands.cpp:189-198`](../../../../../../src/engine/tools/commands.cpp#L189-L198)）**：`join_observation` 统一改走 `std::unexpected(Json{...})`，保持退出码 `1` 与 `stderr` JSON 契约逐字节一致。

### 第二层（高层概念）：功能冗余、死代码与历史兼容清理（PASS）

- WP-2 全部 12 项均 100% 清理且全仓检索 0 残留：
  - C++：`ScopeInfo::admits_row_of`、3 条未用标准头（`performance_io.cpp` `<type_traits>`、`service_model.cpp` `<type_traits>`、`timeline.cpp` `<limits>`）、`performance_io.cpp` 前向声明与多余第二段匿名 `namespace`、`timeline.hpp:41` 孤立注释及 3 处头/声明空行；
  - Python：`CostRequirements.reported_reasons`、`WorkerDomain.local_environment`、`HostCostSamples.external_work`（连带 `CapturedWorkers` 导入）、`NativeConfiguration.batch_capacity`、`ActionIdentity.group`（`structure.py:68` 直接取 `self.case.groups[rank]`）、`compare_boundary_order` 未用 `contexts` 形参；`verification/{autonomous,structure}.py` 统一复用 `prologue.host.workflow.prediction.PredictionAdapter` 并清理 `if TYPE_CHECKING: SGLangTask` 过渡壳；`verification/common.py` 复导权威 `JsonObject` 并删 `Any`/`TypeAlias`；
  - 示例/文档/镜像：`example/coarse_graph/run.py` 清除冲突 `--deployment` 转发，`README.md:31` 明确指向 `prologue-cli predict explore --deployment ...`；`docker/images/modeling/Dockerfile` 移除死包 `libssl-dev`；`PROLOGUE_PROBE_TESTS_ONLY` 全仓 0 命中。
- §5 非目标守门 100% 遵守：`.clang-format`、`third_party/`、`docker/images/{base/sglang,sglang,control}/Dockerfile` 零改动，`PredictionSession` 与 `serve-batch` 完好保留，无越界重构或提前打包 Iter 2/3。

### 第三层（底层实现）：代码精简度、防御噪音与量化净变化（PASS）

经仲裁者在 `prologue-modeling:ubuntu24.04` 只读容器内独立复测（与 `plan.md` §2 `HEAD = 131efd5` 基线对照）：

| 区域 | 文件数（前→后） | 总 LOC（前→后） | 非空 SLOC（前→后） | `throw` | `raise` | `isinstance` | `type() is` | `from __future__` | 未标注函数 | MaxNB（前→后） |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `CMakeLists.txt` + `pyproject.toml` | 2 → 2 | 69 → 69 | 54 → 54 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | — | 9 |
| `src/shared/` | 2 → 2 | 484 → 487 | 465 → 465 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | 0/3 | 30 → **12** |
| `src/engine/`（生产） | 84 → 84 | 15,465 → 15,434 | 13,613 → 13,592 | 166 → **165** | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | — | 33 → 33 |
| `src/engine/`（遗留测试） | **4 → 0** | 1,834 → **0** | 1,712 → **0** | 11 → **0** | 0 | 0 | 0 | 0 | — | 34 → — |
| `src/probes/`（生产） | 14 → 14 | 1,550 → 1,524 | 1,337 → 1,311 | 4 → 4 | 0 → 0 | 0 → 0 | 0 → 0 | 0 → 0 | — | 27 → 27 |
| `src/probes/ascend/tests/`（遗留测试） | **3 → 0** | 285 → **0** | 251 → **0** | 2 → **0** | 0 | 0 | 0 | 0 | — | 25 → — |
| `src/python/`（生产） | 131 → 131 | 29,467 → 29,423 | 24,511 → 24,487 | 0 | 316 → **318\*** | 51 → 51 | 0 → 0 | 0 → 0 | 0/1,783 | 43 → **27** |
| `src/python/`（遗留测试） | **1 → 0** | 168 → **0** | 146 → **0** | 0 | 0 | 0 | 0 | 0 | — | 16 → — |
| `tests/engine/`（含 CMake + `test_support.hpp`） | 0 → **6** | 0 → 1,833 | 0 → 1,703 | — → **4** | 0 | 0 | 0 | 0 | — | — → **26** |
| `tests/probes/`（含 CMake） | 0 → **4** | 0 → 383 | 0 → 337 | — → **2** | 0 | 0 | 0 | 0 | — | — → **25** |
| `tests/python/` | 2 → **3** | 1,420 → 1,779 | 1,306 → 1,614 | 0 | 1 → 1 | 0 → 0 | 0 → 0 | 0 → 0 | 0/60 | 59 → **28** |
| `example/` + `docker/` + `docs/design/` + `README.md` | 20 → 20 | 1,499 → 1,493 | 1,178 → 1,172 | 0 | 5 → 5 | 0 → 0 | 0 → 0 | 0 → 0 | 0/4 | 11 |

> \* `src/python/` `raise` 净增 `+2` 全部来自 `plan.md` §5.5 明确授权的 WP-3.1 真实物理部署边界转换（`contracts.py:177,253` `EvidenceGap("missing_physical_workers")`）；引擎生产 `throw` 净减 1（`166 → 165`），引擎测试 `throw` 借 `test_support.hpp` 净减 7（`11 → 4`），零兄弟猜忌防御或畸形负例测试膨胀。
> 实施者同步为 [`trace_store.py:33,40`](../../../../../../src/python/prologue/integrations/platforms/ascend/trace_store.py#L33-L40) 两处 CSV `.open()` 补齐 `encoding="utf-8"`，使全仓文本文件 I/O 达到 `no_utf8 = 0`。

### 第四层（底层实现）：现代代码质量、类型精度、测试治理与视觉呼吸感（PASS）

- **静态类型与导入（WP-4）**：`unann = 0/1,783`、`future = 0`、`type_cmp = 0`、`bare_acm = 0`、`dup_shared = 0`、`no_utf8 = 0`；12 处签名修正、4 处 `AbstractContextManager[...]` 参数化及 4 处 `sglang/shared/` 重复导入合并经逐行核对与真实调用方完全一致。
- **正式测试治理（WP-1）**：全部 10 份正式测试零断言流失，满足 CWD 无关（`/tmp` 下全通过）、无 `/tmp` 泄漏（`TempDir` + `~Capture` + `main()` `try/catch`）及干净检出优雅跳过（`test_sglang_primitives.py:140,769` `@skipUnless` 实测有 `data/` 时执行、无 `data/` 时准确跳过），98 个 C++ 文件 0 `clang-format` 告警，3 份 Python 测试 `ruff format --check` 全过。
- **排版呼吸感（WP-5）**：18 处块头后接代码多余空行与 `budget.py:50` 全部清零（`blank_after_colon_before_code = 0`、`indent_db = 0`），`solver.py:284`、`fitting.py:331`、`control.py:22` 修齐；所有区域 `MaxNB` 全部达标（生产 Python `27 ≤ 27`、`src/shared` `12 ≤ 27`、`tests/python` `28 ≤ 30`、`tests/engine` `26 ≤ 28`、`tests/probes` `25 ≤ 28`）。

---

## 四、Must Fix（阻塞项）

无（**0 项**）。

---

## 五、Suggestions（非阻塞，交接至 Iter 2 / Iter 3）

1. **`tests/engine/test_support.hpp` 行间呼吸感与表达微调（第四层）**：[`tests/engine/test_support.hpp:1-30`](../../../../../../tests/engine/test_support.hpp#L1-L30) 为卡紧 `≤30L` 省略了 `#pragma once` 后、`namespace prologue::test {` 后与 `expect_throw`/`run_tests` 间常规空行，且 L8 采用 `ok ? void() : throw ...` 三元表达式。Iter 2 可放宽至约 34 行，补齐 3 处空行并将 L8 改写为直白的 `if (!ok) throw std::runtime_error(std::string(message));`。
2. **`src/python/` 块头后隔空行接注释风格统一（第四层）**：本轮已清零所有块头后接代码的多余空行；全仓 `src/python/` 仍存在 **86** 处 `:\n\n    # comment` 写法（如 `deployment.py:84,96`、`observers.py:257,320`、`staging.py:173`、`timing.py:279`、`flow.py:110,117,151`），可在 Iter 2/3 全局风格统一时一并评估收紧。
3. **生产 C++ 剩余 32–33L 紧凑段评估（第四层）**：全仓 `src/engine/` 现有 32–33L 连续段位于 `core/templates/{selection.cpp:222-254, template_io.cpp:586-617, families.cpp:63-94}` 与 `core/serving/{serving_io.cpp:356-387, resources/service.hpp:50-81}`，按 `plan.md` §5.6 留归 Iter 2 引擎内部提纯时顺手分段。
4. **`docs/design/development.md:21` 构建示例命令一致性（第四层）**：[`docs/design/development.md:21`](../../../../../../docs/design/development.md#L21) 对 `prologue-modeling:ubuntu24.04` 使用 `bash -lc`（因 `modeling` 镜像无 `ENV LD_PRELOAD` 故无运行缺陷），与 [`README.md:17`](../../../../../../README.md#L17) 的 `bash -c` 略有差异；Iter 2 文档润色时可统一为 `bash -c` 并视需要在 `README.md` 补充 `ctest` 提示。
5. **`PROLOGUE_SANITIZER` CMake 逻辑轻度重复提示（第二层，暂不动作）**：[`CMakeLists.txt:11-24`](../../../../../../CMakeLists.txt#L11-L24) 与 [`tests/probes/CMakeLists.txt:10-22`](../../../../../../tests/probes/CMakeLists.txt#L10-L22) 各保留 12 行相同的 sanitizer 选项处理以维持探针测试独立构建。当前仅两处且极短，维持现状符合 `ponytail` 原则；仅在未来出现第三个独立 CMake 入口时再抽为公共模块。

---

## 六、验证复核台账（Verification Ledger）

以下 Gate 1–5 核心验证均由仲裁者在 `--rm --runtime runc --network none` + `/home/prologue:ro` + 容器 `/tmp` 隔离环境下亲自复测（其中 Gate 5 中 `join-observation`、`12 子命令 --help`、`verify structure`、`verify autonomous` 为 Draft A 与 Draft B 各自独立复现并交叉吻合）：

| 门禁 | 环境与复核内容 | 实测精确结果 | 状态 |
| :--- | :--- | :--- | :---: |
| **Gate 1：源码树洁净、格式、Lint 与 AST/死符号** | 宿主机 + `prologue-modeling:ubuntu24.04`（Py3.12.3，仲裁者直测）：<br/>• `find src -iname '*test*'` & `find src -type d -empty`<br/>• `git diff --exit-code .clang-format` & `git diff --check`<br/>• 98 个 C++ 文件 `clang-format --dry-run --Werror`<br/>• `ruff check --target-version py311` & `ruff format --check tests/python`<br/>• 全仓 AST + MaxNB + 死符号扫描 | • `src/` 测试文件 **0**、空目录 **0**；`.clang-format` 零改动；`git diff --check` 0 错<br/>• **98/98** 个 C++ 生产+测试文件 `clang-format` **0 告警**<br/>• `ruff check`: `All checks passed!`；`ruff format --check tests/python`: `3 files already formatted`<br/>• `unann=0/1,783`、`future=0`、`type_cmp=0`、`bare_acm=0`、`dup_shared=0`、`blank_after_colon_before_code=0`、`indent_db=0`、`no_utf8=0`；`MaxNB`：`src/python=27`、`src/shared=12`、`tests/python=28`、`tests/engine=26`、`tests/probes=25`；`src/engine` 生产 `throw=165`；全部已删死符号、 `PROLOGUE_PROBE_TESTS_ONLY` 与 `modeling/Dockerfile` `libssl-dev` 均为 **0 命中** | **PASS** |
| **Gate 2：GCC 13.3 引擎 Release / ASan+UBSan / TSan + `ldd` + 33/33 零 JSON 核心头** | `prologue-modeling:ubuntu24.04`（GCC 13.3.0，TSan 加 `--security-opt seccomp=unconfined`，仲裁者直测）：<br/>• Release / `asan_ubsan` / `tsan` 三套完整构建与 `ctest`<br/>• `ldd /tmp/b-release/prologue`<br/>• 33 个非 `*_io.hpp` 核心头 `g++ -std=c++23 -E` 扫描 `nlohmann` | • **Release**：**0 warnings**，**5/5 CTest PASS**（0.07s）<br/>• **ASan+UBSan**：**0 warnings**，**5/5 CTest PASS**（6.16s）<br/>• **TSan**：**0 warnings**，**5/5 CTest PASS**（0.40s）<br/>• `ldd` **0 `ssl`/`crypto`**；**33/33** 核心头 **0** 处 `nlohmann` 泄漏 | **PASS** |
| **Gate 3：GCC 11.4 探针纯生产 + 独立 `tests/probes`（none / asan_ubsan / tsan）** | `prologue-phase3-probes:local`（GCC 11.4.0，`bash -c` 保留默认 `LD_PRELOAD=/opt/prologue/lib/libprologue_ascend_observer.so:/opt/prologue/lib/libprologue_gloo.so`，仲裁者直测 + A/B 权重库加载复核） | • 缺 `PROLOGUE_ASCEND_INCLUDE_DIR` 精确触发 `FATAL_ERROR`<br/>• 纯生产 `ascend`（**0 warnings**）：`libprologue_ascend_observer.so` 导出 `0000000000004844 T dlsym`；`libprologue_ascend_weights.so` 注册 `torch.ops.prologue_ascend.move_weight_`；纯生产 `pytorch`（**0 warnings**）产出 `libprologue_gloo.so`<br/>• 独立 `tests/probes`：`none` **0 warnings / 2/2 PASS**（0.08s）、`asan_ubsan` **0 warnings / 2/2 PASS**（10.56s）、`tsan` **0 warnings / 2/2 PASS**（0.41s）；`/tmp` 残留临时目录 **0** | **PASS** |
| **Gate 4：Py3.12 / Py3.11 双运行时编译、三镜像隔离、Wheel 与全量单测** | 1) `prologue-modeling:ubuntu24.04`（Py3.12.3，`/tmp` 工作目录，仲裁者直测）<br/>2) `prologue-modeling:ubuntu24.04`（`--tmpfs /repo/data:ro` 模拟干净检出，仲裁者直测）<br/>3) `prologue-phase3-sglang:local`（Py3.11.15，`bash -c` 保留 `LD_PRELOAD`，`/tmp` 工作目录，仲裁者直测）<br/>4) `prologue-control:stage2-qualified-hooks`（Py3.11.15，仲裁者直测） | • **Py3.12**：`compileall -q` rc=0；`unittest discover` **Ran 36 tests in 2.113s — OK (skipped=3)**（仅 3 项 PyTorch-skip，2 项 `data/physics-probing` 用例实跑通过）；62 个非 torch 模块导入 **0 `torch`/`torch_npu`**；`prologue_collection-0.0.0-py3-none-any.whl` 137 项含 **0** 份测试文件<br/>• **无 `data/` 模拟检出**：**Ran 36 tests in 1.432s — OK (skipped=9)**，数据依赖用例准确跳过不崩溃<br/>• **Py3.11（sglang）**：`compileall -q` rc=0；**Ran 36 tests in 10.262s — OK (skipped=5)**（仅 5 项 binary-skip，3 项 PyTorch 用例实跑通过；两环境合计 **36/36** 全绿）；`sglang/Dockerfile` 29 条 COPY（82 非 `third_party` 文件）0 缺失、0 测试/host 泄漏<br/>• **Py3.11（control）**：`control/Dockerfile` 26 条 COPY（36 非 `third_party` 文件）0 缺失、0 测试/host 泄漏；24 模块导入 **0 `torch_npu`** | **PASS** |
| **Gate 5：离线核心主线、CLI 与文档完整性** | 仲裁者直测 `run.py --help`、`azure_workload.py --help`、`predict explore` 不存在 `--input` 两条前置拒收、8 份文档相对链接审计；Draft A & B 双独立复核 12 子命令 `--help`、`prologue join-observation` 错误契约及 `verify structure --compare-only` / `verify autonomous --sealed-prediction` | • `run.py --help` 确认无 `--deployment`；`azure_workload.py --help` 无 `PYTHONPATH` rc=0；`predict explore` 两条非法组合前置拒收均立即退出码 **`2`**<br/>• 8 份 Markdown 文档（`README.md` + `docs/design/*.md`）**29** 条相对链接 **0 断链、0 跨窗口引用**<br/>• 双审一致复核：12/12 CLI 子命令 `--help` 全 rc=0；`prologue join-observation` 不可绑定资源退出码 **`1`** 且 `stderr` 输出合法 `unbound_evidence_resource` JSON；离线 `verify structure --compare-only` 返回 `actions_matched`（`actions_compared=1102`, `counts={}`）；离线 `verify autonomous --sealed-prediction` 返回 `status=compared`（`training=separate`, `reference_status=qualified`） | **PASS** |
