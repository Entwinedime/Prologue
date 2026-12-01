# Stage 1 Step 4R 独立定向复审报告 — `reviewer-gemini-b`

> **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，主审 `D5 / D6 / D7 / D9`）  
> **复审基线**：`stages/stage-01/rulings-r1.md`、`stages/stage-01/review-debate.md` §六、`stages/stage-01/build-receipt.md`（v2）及 `build/clean-stage1` 产物  
> **盲审声明**：未读取任何同行 `review-r2-*.md` 报告；严格只读，零业务源码修改，零 `.pyc`/`__pycache__` 污染，零 NPU 卡时。  
> **总评结论**：**评级 `A`｜`Must Fix = 0`｜`Should Improve = 0`｜`Nice to Have = 0`｜建议按 `rulings-r1.md` 封板 Stage 1**

---

## 一、执行结论摘要

针对 Round 1 裁决书 `stages/stage-01/rulings-r1.md` 全部 **6 项锁定裁决（`BR-01..BR-06`）**、**9 项 Must Fix（`MF-01..MF-09`）**、**8 项 Should Improve（`SI-01..SI-08`）**、**1 项 Nice to Have（`NH-01`）** 及 `review-debate.md` §六全部 7 项复审清单，本人通过源码逐行审阅 + 宿主机（openEuler 22.03 aarch64 裸机）与离线容器（`prologue-modeling:ubuntu24.04`，`--runtime runc --network none`）双侧独立对抗实证完成核验。

所有 9 项 `MF`、8 项 `SI`、1 项 `NH` 均已**彻底闭合且语义健全（Sound）**，未发现新增逻辑错误、隐式顺序脆弱点或循环自证问题。

---

## 二、裁决闭环逐项实证核验表

### 2.1 Must Fix（`MF-01..MF-09`）— 9/9 Closed (`Sound`)

| 编号 | 语义定级 | 源码落点核验 | 独立对抗实证结果 |
| :--- | :---: | :--- | :--- |
| **`MF-01`** | **Sound** | `src/engine/core/contracts/json.cpp:88-129`（RFC 3629 完整 UTF-8 校验 + 小写 `\u00xx` 转义） | 容器内对全部 31 个非 NUL 控制字符（`0x01..0x1f`，同时覆盖 key 与 value）及 R1 反例 `"\u000e"` 运行 `stage1_contracts_test codec` 与 Python `io.canonical_utf8`/`encode_json`/`content_id` 交叉比对：**32/32 零差异**；`"\u000e"` 摘要精确匹配 `181bc2f4224fad9de4caa6ac1b54e9c2d29c9c75282063883c65b9a37e159278`；4 组非法 UTF-8（`\xff`、过长 `\xc0\xaf`、代理项 `\xed\xa0\x80`、截断 `\xe2\x82`）全部返回 `ERROR`；UTF-8 状态机逐字节核对边界 `0xC2/0xE0/0xED/0xF0/0xF4` 严密无漏。 |
| **`MF-02`** (`BR-02`) | **Sound** | `src/engine/core/graph/projection.cpp:235-450`（Pass 1 `restore_spans` + Pass 2 `close_repetitions`）<br>`src/python/prologue/common/cost.py:1-105`（`whole_span_ranges`）<br>`src/python/prologue/verification/core/source.py:200-310` | 宿主机裸跑 `build/clean-stage1/prologue project --evidence` 实测 7 组反例：`cut@5` 与 `cut@15` 均先复原整段再闭合为 `reps=[2]`（`host_repeat`，整段 `(0,10),(10,20)`）；`protected_cut@5` 保持 `reps=[1,1,1]`（拒绝半段误计）；`stream_cut15` 保持 `reps=[1,1,1]`；`stream` 无 `work_point` 或异 `work_point` 均保持 `reps=[1,1]`，同 `work_point`+同有效释放闭合为 `reps=[2]`；手工伪造半段 `repeat_count=2` 被 `SourceEvidence` 拒绝（`repeated work requires distinct contiguous whole native spans`）。 |
| **`MF-03`** | **Sound** | `src/python/prologue/verification/core/graph_contents.py`、`action_order.py` | 宿主机实测：`GraphContents` 与 `ActionBoundaries` 均满足省略 `repeat_count` 等价于 `1`，且严格区分 `1 != 2 != 3`。 |
| **`MF-04`** | **Sound** | `src/engine/core/contracts/checked_duration.hpp:1-35`<br>`src/engine/core/contracts/expression.cpp:40-85`<br>`Timeline`/`replay`/`cost-points`/`serve-batch` | 宿主机裸跑 `prologue execute`（边界 `U=INT64_MAX-1` 加 `d=1`、时长 `d=INT64_MAX-1` 加 `2`）与 `prologue replay`（`INT64_MAX-1 + 2`）均返回 `code="overflow"`、非空 `pointer`（`/event_time_ns`、`/work/delay_ns`）且**零输出文件残留**；容器内 `stage1_contracts_test` 默认模式（rc=0）实证 `repeated_duration(2, INT64_MAX)`、`INT64_MIN/-1`（`floor_div`/`mod`）均报 `ErrorCode::overflow`，与除零（`ErrorCode::invalid_value`）清晰区分。 |
| **`MF-05`** (`BR-01`) | **Sound** | `src/engine/core/graph/graph.cpp:60-150, 245-315`<br>`src/engine/tools/commands.cpp:215-247`<br>`src/python/prologue/verification/core/graph_contents.py:235-257` | 宿主机实测稀疏事件 ID `(10,11)`：`GraphContents.boundary_event` 精确返回外部 ID（直选 port 返回 `10`，`resource.exit/` 选择器返回 `11`），`prologue action-layouts` 输出 `event_bindings=[{event_slot:0,event_id:10},{event_slot:1,event_id:11}]`；不可比端口互换 ID `(10,20)` vs `(20,10)` 产生**完全一致的 `layout_id`**（`537807a5bc51c38f...`）并准确记录外部绑定置换；重复/负事件 ID 被 `CoarseGraph::read` 拒绝。`action_id` 依 `BR-01` 保持在 `LayoutId` 原像之外。 |
| **`MF-06`** | **Sound** | `src/engine/core/graph/graph.cpp` / `core/templates/` / `core/performance/` 封闭 schema 校验 | 宿主机实测：`execute` 拒绝粗图 work 中的 `parts` 与 timing 中的 `parts_ns`（rc=1，无输出）；`cost-points` 拒绝未被引用的 `repeat_count=0` 定义（rc=1，无输出）。容器 CTest 同步覆盖 `secondary_coarsening` 与 `repeat_count ∈ {0, True, False, 1.0, 1.5}` 在 `link-templates` 与 `cost-points` 两条路径的拒绝。 |
| **`MF-07`** | **Sound** | `src/python/prologue/host/runtime/docker.py:1-105`<br>`src/python/prologue/host/workflow/prediction.py:120-260`<br>`src/python/prologue/host/acquisition/{production,capture}.py` | 逐条审计 `host/{runtime,workflow/prediction.py,acquisition/{production,capture}.py}` 全部 `subprocess.*` 调用，均已纳入显式超时或有界等待：`STARTUP_TIMEOUT=10`、`COMMAND_TIMEOUT=5`、`TERM_GRACE=5`、`OUTPUT_FLUSH=2`；容器超时截止线于 `start_container` 后起算；`PredictionPeers.wait()` 在 `core` 非零退出时仍先等待 `control` 收敛；`OwnedContainers.{remaining,stop,close}` 均受 `COMMAND_TIMEOUT` 约束（`stage1.py:runtime_lifecycle` 已覆盖实测）。 |
| **`MF-08`** (`BR-01`) | **Sound** | `src/engine/core/graph/graph.cpp:81, 431, 625-653`<br>`core/graph/observation.cpp:80`<br>`core/templates/{entries,production,validation,instance,library,selection}.cpp`<br>`core/serving/execution_inputs.cpp:52` | 宿主机实测 `prologue action-layouts`：`missing_slot` 与 `readonly_slot` 均在**生产端**被拒（`code="invalid_reference"`，零输出）；授权 `write` 槽位通过并在 `identity.state_slots` 中精确透出。额外审查模板实例化 `instance.cpp:176-198` + `graph.cpp:629`：跨层重定位时同源多引用自动去重，而两个不同模板槽位意外别名到同一物理槽位时 fail-closed 报错而非静默合并权限，语义严密。 |
| **`MF-09`** (`BR-06`) | **Sound** | `src/engine/core/contracts/json.cpp:290-349`<br>`src/python/prologue/common/io.py:195-215` | 容器 + 宿主机双侧实证：C++ `content_id(DigestDomain::manifest, ...)` 与 Python `content_id(DigestDomain.MANIFEST, ...)` 均拒绝缺 `kind`、空 `kind`、非字符串 `kind`、非对象输入，合法 `{"kind":"release","schema_version":1}` 双侧哈希逐位一致（`d6977d5b...`）；跨域名伪造 release 摘要 `bf4a0f93f33f710a84e827a4807f976960706b45fb814d8aedf7a2961be96fec` 及附加字段/缺失 capture 闭包在双侧 `validate_release` 均被拒绝（`L903` 闭环）。 |

---

### 2.2 Should Improve & Nice to Have（`SI-01..SI-08`, `NH-01`）— 9/9 Closed (`Sound`)

| 编号 | 核验结论 | 证据摘要 |
| :--- | :---: | :--- |
| **`SI-01`** | **Closed** | 宿主机加载 `build/clean-stage1/engine-manifest.json`（`PROLOGUE_BUILD_RECEIPT`），`NativeEngineRunner(None, 5, tool=...)` 正确选择并核验 `prologue` 与 `prologue_local_graphs` 两个工具的 SHA-256 及完整 `version` 字典（`json.dumps(..., sort_keys=True)` 严格拒绝类型漂移如 `1.0` 与多余字段），并按 `(*inode, sha256)` 缓存 `verified_version`。 |
| **`SI-02`** (`BR-03`) | **Closed** | `native.py:141-171` 优先在 `self.binary.parent` 同卷建槽并硬链接，遇 `EROFS/EACCES/EPERM` 回退系统临时目录、遇 `EXDEV/EACCES/EPERM` 从已打开 fd 复制 + `fchmod(0o500)` + `fsync`，随后 `flock` + 二次 `_identity` 核验。 |
| **`SI-03`** (`BR-04`) | **Closed** | 宿主机实测 `TraceReader` 拒绝未注册 `kind="unregistered_bogus"`（`unknown execution trace record kind`）及真实已退休 `id=0`（`invalid, undefined or retired context`）。 |
| **`SI-04`** | **Closed** | 独立核验 `build/clean-stage1/stage1_headers.hpp.includes`（4,571 行）：`core/{contracts,graph}/*.hpp` 全部 **14/14** 头文件完成逐头独立 `-fsyntax-only -H` 审计，**`0` 条 `nlohmann` 泄露，`0` 条编译器 warning**。 |
| **`SI-05`** | **Closed** | `src/python/prologue/host/cli/self_check.py:8-20` 先解析 `ctest --show-only=json-v1` 断言 3 个套件各精确注册 1 次，再以 `--parallel 3` 执行。 |
| **`SI-06`** | **Closed** | `README.md:14-35` 与 `docs/design/development.md:29-35` 均已统一至 `build/clean-stage1`、`self-check`、`PROLOGUE_BUILD_RECEIPT` 及 `PROLOGUE_LOCAL_GRAPHS_BINARY`。 |
| **`SI-07`** | **Closed** | 宿主机实测 `hasattr(ContextValues, "declare") == False`，死代码已清除。 |
| **`SI-08`** | **Closed** | `src/engine/CMakeLists.txt` 先链接到可写目录 `build/clean-stage1/engine-linked/`（`0755`），再经 `.new` → `chmod 0555` → 原子 `rename` 发布到顶层 `0555`，实测两处文件字节大小与 SHA-256 完全一致，规避非 root 增量重链 `EACCES`。 |
| **`NH-01`** | **Closed** | `core/legacy/json_io.hpp:29` 声明 `JsonValue(const nlohmann::json &&) = delete;`；容器内 `g++ -std=c++23 -fsyntax-only` 编译 `JsonValue v(nlohmann::json::object())` 实测以 `error: use of deleted function` 拒绝。 |

---

## 三、D7 / D9 门禁、产物指纹与验证可信度审计

### 3.1 自动化门禁与基线卫生独立复现

| 检查项 | 执行环境 | 独立实测结果 | 门槛判定 |
| :--- | :--- | :--- | :---: |
| `ctest --show-only=json-v1` | `prologue-modeling:ubuntu24.04` (`runc`, `--network none`) | 精确 3 个套件（`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`），各注册 1 次 | **PASS** |
| `ctest --parallel 3 --output-on-failure` | 同上 | **3/3 PASS**，实测耗时 **`1.546s`**（`< 2.0s`） | **PASS** |
| `python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage1` | 同上 | **rc=0**，实测耗时 **`2.065s`**（`< 5.0s`） | **PASS** |
| `/root/.local/bin/ruff check --no-cache src example` | openEuler 宿主机 | `All checks passed!` | **PASS** |
| `compile_commands.json` 审计 | openEuler 宿主机 | 51/51 个 C++ TU 全部携带 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`；`service_model.cpp` 携带 `-ffp-contract=off`；OpenSSL 引用 **0** | **PASS** |
| 静态 AArch64 ELF 与收据指纹核对 | openEuler 宿主机 | `prologue`（`5,890,272 B`，`0555`，`57b51bc11466d2fab6d250b89c50f56016188612a0ea49744b0538979ad79c0f`）与 `prologue_local_graphs`（`5,514,496 B`，`0555`，`1652f3ad92ed9cedbb83a7097d4369374ffc0f563e5f1c41e5a2895599ae950a`）均无 `INTERP`/`NEEDED`/dynamic section，与 `build-receipt.md` v2 及 `engine-manifest.json` 逐位一致 | **PASS** |
| 仓库洁净度 | openEuler 宿主机 | `HEAD == f296662384c4bc4ca3b12bb28bf26311c29310a2`；暂存区空；`git diff --check` 0 异常；`src/` 与 `example/` 零 `__pycache__`/`*.pyc`；`build/clean-stage1/` 零残留 `.prologue-native-*` 目录 | **PASS** |

### 3.2 `D9` 验证可信度（L1–L8 反循环自证评估）

经审阅 `src/engine/tests/stage1.py`（1,189 行）与 `src/engine/tests/stage1_contracts.cpp`（124 行）：
- **独立预言机**：浮点规范化对照基于精确有理数 `fractions.Fraction` 的独立实现 `rational_oracle()`（`stage1.py:76-113`），5 组模板向量直接从 `global-blueprint.md` 读取并交叉校验 C++ 与 Python 双实现；SHA-256 对照标准 `hashlib.sha256` 与 NIST 增量向量；`release_id` 硬编码 `FINGERPRINT` (`67b7ff7a...`) 与负样本 `wrong_domain` (`bf4a0f93...`)。
- **真实集成路径**：直接执行静态 `prologue` 与 `prologue_local_graphs` 产物、真实 UDS `serve`/`serve-batch`、真实 `g++ -fsyntax-only` 编译拒绝、真实进程组 `SIGKILL` 回收（含首领提前退出子进程孤儿回收）与真实 `readelf` 静态链接校验。
- **结论**：未发现“同源循环自证（Circular Verification）”或放水断言；所有新增负面用例（控制字符、非法 UTF-8、半段合并、整数溢出、`state_slots` 越权、跨域名伪造 release、Docker 悬挂）均直击真实边界。

---

## 四、最终复审结论

- **遗留问题数**：`Must Fix = 0`、`Should Improve = 0`、`Nice to Have = 0`。
- **总体评级**：**`A`**（逻辑语义健全、实现边界严密、非功能与验证体系可信）。
- **建议**：通过 Stage 1 Step 4R 复审，可汇总后提交总控封板 Stage 1，并进入 Stage 2。
