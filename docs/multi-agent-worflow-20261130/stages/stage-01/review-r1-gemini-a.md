# Stage 1 Step 4 Round 1 独立盲审报告（`reviewer-gemini-a` · 原理与最小性检察官）

- **审查对象**：Stage 1 工作区变更（基于 `refactor/clean-architecture` @ `f296662`，`133` 个修改文件 + `21` 个新增文件）、`/home/prologue/build/clean-stage1/{prologue,prologue_local_graphs,stage1_contracts_test}` 与 `stages/stage-01/build-receipt.md`
- **裁决基准**：`docs/review-contract.md`、`global-blueprint.md`（v2.1 §2.2 / 第三章 / §7.4 / §7.5）、`stages/stage-01/mandate.md`、`stages/stage-01/spec.md`
- **主审维度**：`D1 目标定义`、`D2 能力完备性`、`D3 原理与方案合理性`、`D4 架构与抽象设计`、`D8 可维护性与可演进性` + 最小性/最优性反事实追问
- **Round 1 独立结论**：**`Must Fix = 4` / `Should Improve = 3` / `Nice to Have = 1`｜当前评级 `C`（需修复全部 4 项 `Must Fix` 后复审放行）**

---

## 一、总体评价与正面核验

Stage 1 整体工程骨架扎实、隔离边界清晰：
1. **包 A 编译图与去 OpenSSL 落地干净**：`src/engine/CMakeLists.txt` 清晰拆分 `prologue_contracts`（仅私链静态 `yyjson`）与 `prologue_graph`（仅链 `prologue_contracts`），`core/contracts/` 与 `core/graph/` 公共头实现 `0` 处 `#include <nlohmann/`；OpenSSL 链接彻底移除，自包含 C++23 `Sha256`（`core/contracts/sha256.cpp`）实现简洁准确；`root_view(JsonDocument&&) = delete` 编译负测生效。
2. **包 C 便携静态 ELF 与清理彻底**：实测宿主机 `LC_ALL=C readelf -h -l -d -V` 确认 `prologue`（`8adf2f9a...c79`）与 `prologue_local_graphs`（`bc2b7c91...3d8`）均为 `AArch64` 全静态 ELF（0 `PT_INTERP`、0 `DT_NEEDED`、无动态段/版本表），宿主机直接运行 `--version-json`、`project`、`execute` 正常；全仓 `ModelingCommand`/`ModelingProcess`/`--modeling-image`/`secondary_coarsening`/`parts_ns`/`OpenSSL` 残留检索为 `0`；`/root/.local/bin/ruff check` 全绿。
3. **但在独立穿透源码与实机对抗复现中，发现 4 处实质性正确性/契约破口（其中 3 处已直接用当前构建产物实时复现）**，必须修复后才能封板 Stage 1。

---

## 二、Must Fix 清单（4 项 · 均附精确 `file:line` 与实测证据）

### [MF-1] `D2/D3` · C++ `quoted()` 委托 `yyjson` 输出大写 `\u000B`–`\u001F`，导致 C++/Python Canonical Digest v2 比特分叉

- **精确位置**：
  - `src/engine/core/contracts/json.cpp:88-99`（`quoted()` 调用 `yyjson_mut_val_write_opts(&value, 0, nullptr, &size, &error)`）
  - `third_party/yyjson/yyjson.c:7795-7803, 8186-8191`（`CHAR_ENC_ESC_1` 使用 `esc_hex_char_table`，十六进制字母硬编码大写 `'A'..'F'`）
  - `src/python/prologue/common/io.py:160-171`（`canonical_utf8` 对字符串调用 `json.dumps(item, ensure_ascii=False, allow_nan=False)`，输出小写 `\u000b`..`\u001f`）
  - 权威规范：`global-blueprint.md:633`（“只转义引号、反斜杠和 U+0000–U+001F 控制字符，其中五个短转义固定为 `\b`、`\t`、`\n`、`\f`、`\r`，**其余控制字符用小写 `\u00xx`**”）；`stages/stage-01/spec.md` §1.2（C++/Python 比特级一致）。
- **实机复现**（在 `prologue-modeling:ubuntu24.04` 内执行当前编译产物 `/workspace/prologue/build/clean-stage1/stage1_contracts_test codec` 对拍 Python `prologue.common.io`）：
  ```text
  RAW='{"k": "\\u000b"}'
    C++ canon='{"k":"\\u000B"}'  tid=d88c65607d9bdb49b38ddafefd1f4bf8e22dc8b7d647ee6ec828c465690c3d28
    Py  canon='{"k":"\\u000b"}'  tid=4414df5c5792924e3cd5f58c5329f21b5df841766dcb58f44c52423be69a1cfa
    MATCH=False
  RAW='{"k": "\\u000e\\u000f\\u001a\\u001b\\u001c\\u001d\\u001e\\u001f"}'
    C++ canon='{"k":"\\u000E\\u000F\\u001A\\u001B\\u001C\\u001D\\u001E\\u001F"}'  tid=cb6734b857a37163d386934fc7a4bab4545d9e430082104ba2c9ace41975f171
    Py  canon='{"k":"\\u000e\\u000f\\u001a\\u001b\\u001c\\u001d\\u001e\\u001f"}'  tid=9055aa13720f2674d45bc0fd83d479768efa1c66bfb0c609db5312cd2210a29c
    MATCH=False
  RAW='{"\\u000b": "\\u001f"}'
    C++ canon='{"\\u000B":"\\u001F"}'  tid=2e2cadb6b77d9a2562616bf11727349d59ace796b00d6b07ced6890a3b7ab10b
    Py  canon='{"\\u000b":"\\u001f"}'  tid=6370447da0c62cd76b51665a27c8feb02771bb0e333d18e81a993c90da76b977
    MATCH=False
  ```
- **根因**：蓝图第 5 组黄金向量只包含 `\u0001`（数字 `1` 无大小写之分），测试未覆盖 `0x0b/0x0e/0x0f/0x1a–0x1f`，掩盖了 `yyjson` 大写十六进制转义与规范及 Python 的分叉。
- **最小修复**：在 `src/engine/core/contracts/json.cpp:quoted()` 中直接执行严格 UTF-8 scalar 校验并手写 20 行规范 JSON 字符串写出器（`"`、`\`、`\b\t\n\f\r`，其余 `0x01–0x1f` 固定小写 `\u00xx`，拒绝 `\0` 与非法 UTF-8/孤立代理），并在 `src/engine/tests/stage1.py:codec_digest` 补齐 `0x01–0x1f` 全控制字符（键与值）双端对拍。

---

### [MF-2] `D3`（Ruling 1 / MF-03 原理破口）· `GraphCoarsening::merge()` 将被切分的半个 `NativeSpan` 误并入前序 span 充当 `repeat_count++`，破坏完整 `WorkPoint` 守恒与计价

- **精确位置**：
  - `src/engine/core/graph/projection.cpp:272-294, 308-327`（`GraphCoarsening::apply` 与 `merge`）
  - `src/python/prologue/verification/core/source.py:226-238`（`SourceEvidence.work_provenance` 同步漏检完整 span 覆盖）
  - `src/python/prologue/common/cost.py:69-83`（`WorkCatalog.service_ranges` 直接将 `proof["ranges"]` 逐项当作完整独立原语样本）
  - 权威规范：`global-blueprint.md:672`（“独立计价工作须同 lane、同有效释放、整段内部封闭，且结构阶段证实其**完整 WorkPoint**相同，方可闭合”）；`stages/stage-01/spec.md` §1.5。
- **缺陷机理**：
  `projection.cpp:308-327` 在 `last.span != next.span` 时仅检查 `last.end == next.begin` 与 `provenance.ranges.size() == prior.repeat_count`，**从未校验 `last` 与 `next` 是否各自覆盖其所属 `NativeSpan` 的完整 `[span.begin, span.end]`**。当相邻两个同 scope 的 span 中任一个被内部受保护切点（如端口/wait/状态访问）或未受保护切点（如 `Boundary`）切开时，算法会把**完整 Span 0 + 半个 Span 1**硬合并成 `repeat_count = 2`，并把另一半 Span 1 留作独立 `atomic` 工作（`repeat_count = 1`）：
  1. 原先 `2` 个原语被错编为 `repeat_count = 2` + `repeat_count = 1`，定价期按 `3 × unit_ns` 计费（`+50%` 虚高）；
  2. 样本采集期 `WorkCatalog.service_ranges` 把半截 `[10, 15]` 当成一次完整原语样本喂给拟合器；
  3. 即使 Span 1 中间只是无保护的 `Boundary [15, 15]`，顺序贪心也会先合并 `[0,10]+[10,15]` 成 `repeat_count=2`，再因 `same && prior.repeat_count != 1` 拒绝并入 `[15,20]`，直接把原本无受保护切点的 2-span 序列撕裂成 3 倍计费！
- **实机复现**（在 openEuler 宿主机裸机运行 `/home/prologue/build/clean-stage1/prologue project --evidence`）：
  - 输入：同 scope、同 Host 线程，`Span 0 = [0, 10]`（完整），`Span 1 = [10, 20]` 且在 `order = 15` 有受保护输出端口 `mid.mark`；
  - 实测输出：
    - `work[0]`: `repeat_count = 2`, `rule = "host_repeat"`, `ranges = [{span:0, begin:0, end:10}, {span:1, begin:10, end:15}]`
    - `work[1]`: `repeat_count = 1`, `rule = "atomic"`, `ranges = [{span:1, begin:15, end:20}]`
    - `SourceEvidence(facts, g, None, set()).validate_mapping()` **同样静默通过**！
- **最小修复**：
  1. 将 `GraphCoarsening::apply` 清晰分为两步（或携带各 `NativeSpan` 的 `[begin, end]`）：先只做**同 span 内部非保护切点闭合**（合并成完整 `*_primitive`，`repeat_count = 1`），再仅当相邻两项**各自完整覆盖其源 `NativeSpan` 的 `[span.begin, span.end]`** 时才允许进入 `*_repeat` 累加 `repeat_count`（半切分 span 禁止跨 span 折叠）；
  2. 在 `SourceEvidence.work_provenance`（`source.py:231-233`）对 `*_repeat` 强校验每条 range 满足 `(item["begin"], item["end"]) == (span["begin"], span["end"])`；
  3. 在 `stage1.py:project_coarsening` 补齐“Span 1 含受保护端口切点”和“Span 1 含非保护 `Boundary` 切点”两条防撕裂测试（覆盖 Host 与 Stream）。

---

### [MF-3] `D2`（Stage 1 消费者同批闭合）· `GraphContents.snapshot()` 与 `ActionBoundaries` 漏比对 `repeat_count`，结构验证对重复计数失真盲视

- **精确位置**：
  - `src/python/prologue/verification/core/graph_contents.py:344-352`：`snapshot()` 构造 `work` 计数键 `service = {"kind": item["kind"], "resource": self.resource(item["resource"])}`（另含可选 `copy`），随后 `work[...] += 1`，**完全忽略 `item.get("repeat_count", 1)`**；
  - `src/python/prologue/verification/core/action_order.py:50-56`：`ActionBoundaries` 中 `identity = (path, work["kind"], resource)` 同样未记录 `repeat_count`；
  - 权威规范：`stages/stage-01/spec.md` §1.5 & §1.6（F11 + F14 要求 `repeat_count` 贯穿全部活跃图验证读端）。
- **具体影响**：当某 scope 在实测粗图中含 1 项 `repeat_count = 2` 的工作，而模板实例化/预测图误将其编为 `repeat_count = 1`（或 `3`）且起止边界一致时，`LocalComparison`（`verification/structure/local_graphs.py`）与 `StructureVerification`（`verification/structure/structure.py`）将报告 `contents_matched` 与 `dependencies_matched` 零差异，彻底漏检结构与倍数计价错误。
- **最小修复**：在 `GraphContents.snapshot()` 的 `service` 字典中纳入 `repeat_count`（例如 `service["repeat_count"] = item.get("repeat_count", 1)`）并在 `ActionBoundaries` 工作身份中纳入 `work.get("repeat_count", 1)`，同时补充 `repeat_count` 篡改必报差异的确定性单测。

---

### [MF-4] `D3/D4`（统一受检时间算术与诊断边界）· `int64` 时间推进溢出被 CLI 边界吞为 `invalid_value` 而非 `overflow`，且 `checked_duration.hpp` 缺少统一 `checked_add` 与时间溢出测试

- **精确位置**：
  - `src/engine/core/contracts/checked_duration.hpp:1-23`：仅实现 `require_repeat` 与 `repeated_duration`，未提供契约要求的统一 `checked_add`（对比 `stages/stage-01/mandate.md:21`、“提供统一受检 `int64` 时间与计数算术（`checked_add`、`checked_mul`，越界一律返回结构化 `overflow` `Diagnostic`）”）；
  - `src/engine/core/serving/execution/timeline.cpp:39-42`（`after()`）、`src/engine/tools/commands.cpp:118`（`replay`）、`src/engine/tools/execution_trace.cpp:66, 78`、`src/engine/core/graph/types.cpp:127`（`TensorCopy::bytes`）、`src/engine/core/performance/work_features.cpp:25` 均抛出 `std::overflow_error`；
  - 全部三个入口异常边界 `src/engine/tools/main.cpp:26-28`、`src/engine/tools/local_graphs.cpp:144-146`、`src/engine/tools/serving.cpp:197-199` 未单独捕获 `std::overflow_error`，统一回退为 `ErrorCode::invalid_value`；
  - `global-blueprint.md:683` 明确要求的 `U = INT64_MAX - 1, r = (0, 0), d = (1, 1)` 时间推进溢出向量在 `stage1.py` / `stage1_contracts.cpp` 中均缺失。
- **实机复现**（宿主机裸机运行 `/home/prologue/build/clean-stage1/prologue execute`，边界 `event 0` 置为 `INT64_MAX - 1`，两段工作 `work_ns = [1, 1]`）：
  ```text
  exit: 1 stderr: {"code":"invalid_value","detail":"execution time exceeds int64 nanoseconds","pointer":""}
  ```
  预期应为 `{"code":"overflow",...}`。
- **最小修复**：
  1. 在 `core/contracts/checked_duration.hpp` 补齐受检 `checked_add(int64_t, int64_t)`（与 `checked_mul`），越界抛出 `DiagnosticError({ErrorCode::overflow, ...})` 并统一替换 `timeline.cpp:39`、`commands.cpp:117`、`types.cpp:127`、`projection.cpp:319` 的分散手写检查；
  2. 在 `tools/main.cpp`、`tools/local_graphs.cpp`、`tools/serving.cpp` 边界对遗留 `std::overflow_error` 显式映射为 `ErrorCode::overflow`（而非 `invalid_value`）；
  3. 在 `stage1.py:graph_trace` 补充 `U = INT64_MAX - 1, d = (1, 1)` 实测，断言非零退出且诊断码为 `"overflow"`。

---

## 三、Should Improve 清单（3 项 · 最小性与工程健壮性）

### [SI-1] `D4/D8` · `NativeEngineRunner`：`configure_binary` 硬编码 `prologue` 键、跨文件系统默认 `/tmp` 引发每次 5.8 MiB 复制、以及 `reap_process_group` 对已回收 PID 再发 `killpg`
- **精确位置**：
  - `src/python/prologue/host/runtime/native.py:25-33, 103-115`：`configure_binary(value=None)` 硬编码 `read_json(path)["binaries"]["prologue"]["path"]`，当通过 `PROLOGUE_BUILD_RECEIPT` 且 `binary=None` 构造 `NativeEngineRunner(None, ..., tool="prologue_local_graphs")` 时会拿错路径并在 L113-115 必然报 SHA-256 失配；应改为 `configure_binary(value=None, *, tool="prologue")`。
  - `src/python/prologue/host/runtime/native.py:124-147`：宿主机实测 `/tmp` 为 `tmpfs`、`/home/prologue` 为 `ext4`。调用方若未手动设 `TMPDIR`，每次 `runner.run()` 的 `os.link` 均触 `EXDEV`，退化为每次完整复制 `5.8 MiB` 静态 ELF + `fsync` + 重复 2 次 SHA-256 + 额外起一次 `--version-json` 子进程。建议优先在 `self.binary.parent` 同卷建立私有临时槽位（目录不可写时再回退 `TemporaryDirectory()`），并在实例内缓存该 `(inode, sha256)` 已验证的版本指纹。
  - `src/python/prologue/host/runtime/native.py:61-75, 163-166, 181-190`：`run()` / `_version()` 在 `process.wait()` 已回收子进程（释放 PID）后，退出 `with` 仍于 `finally` 调用 `reap_process_group()` 执行 `os.killpg(process.pid, SIGTERM)`，存在理论 PID 复用误杀风险。应仅在 `process.poll() is None` 或尚有未回收子进程时发信号，并先 `killpg` 再 `wait`。

### [SI-2] `D4/D8` · `CMakeLists.txt` 构建指纹未排序导致跨环境不确定性
- **精确位置**：`src/engine/CMakeLists.txt:89-102`。
- **问题**：`file(GLOB_RECURSE engine_inputs ...)` 后直接遍历计算 `PROLOGUE_BUILD_ID`，未调用 `list(SORT engine_inputs)`；不同文件系统或目录项顺序会令同一份源码树产出不同的 `build` 指纹。建议在 L96 前增加 `list(SORT engine_inputs)`。

### [SI-3] `D2/D8` · `docker/images/modeling/Dockerfile` 工具链依赖与 `verification/engine.py` 死方法清理
- **精确位置**：
  - `docker/images/modeling/Dockerfile:8-38`：已移除 `libssl-dev`，建议按 `global-blueprint.md:918` 补齐 `python3-scipy` 与 `python3-sympy`（与 `pyproject.toml:12` 对齐），确保后续离线重建工具链镜像时一次闭环。
  - `src/python/prologue/verification/engine.py:195-198`：`ContextValues.declare(self, record)` 系旧 `context_value` 协议遗留死方法（全仓 0 处调用，现由 `TraceContexts.declare` 承担），建议删除保持最小性。

---

## 四、Nice to Have / 跨阶段演进观察（1 项）

### [NH-1] `D4` · `core/legacy/` 过渡桥退场纪律与 Stage 2/5 `WorkPoint` 签名接力
- 当前 `src/engine/core/legacy/{json_io.*,serving_io.cpp,context_values.hpp}` 成功将 `nlohmann::json` 限制在 `prologue_core`（未迁移的 Stage 2/3/5 模块），保住了 `prologue_contracts` / `prologue_graph` 的零污染净室编译边界，属于合理的阶段过渡设计；需严格遵循“Stage 2 迁完 `templates/` → Stage 3 迁完 `serving/` 与 `tools/` → Stage 5 迁完 `performance/` 后整目录删除 `core/legacy/`”，绝不允许长期化。
- 同步提醒 Stage 2/5：在 Stage 1 修复 MF-2（禁止半切分 span 参与 `*_repeat`）后，同一 `scope` 下若存在多个相邻完整 `NativeSpan` 仍因当前 `NativeSpan` 尚无每工作 `PrimitiveSignature` 字段而按同 scope 视为同质工作；进入 Stage 2/5 引入具型 `PrimitiveSignature` / 完整 `WorkPoint` 后，跨 span 的 `*_repeat` 闭合必须同步接入“完整 `WorkPoint` 精确相等”校验，防止异构多 kernel 在同一 scope 内被误折为 `repeat_count`。

---

## 五、结论与下一步

- **Round 1 盲审定级**：**`C`**（**`Must Fix = 4`**：`MF-1` Canonical Digest v2 控制字符大写分叉、`MF-2` `GraphCoarsening` 撕裂半切分 span 误并入 `repeat_count`、`MF-3` `GraphContents`/`ActionBoundaries` 漏比对 `repeat_count`、`MF-4` 时间溢出诊断被吞为 `invalid_value`；**`Should Improve = 3`**；**`Nice to Have = 1`**）。
- 待另两位审查员完成独立盲审后进入 Round 2 三方交叉举证辩论。
