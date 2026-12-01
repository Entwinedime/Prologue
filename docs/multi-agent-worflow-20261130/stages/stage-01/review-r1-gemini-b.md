# Stage 1 Step 4 Round 1 独立盲审报告（`reviewer-gemini-b`）

- **审查员**：`reviewer-gemini-b`（语义健全度与验证检察官，`D5 / D6 / D7 / D9`，严格盲审未阅读他方报告）
- **审查对象**：`refactor/clean-architecture` @ `f296662384c4bc4ca3b12bb28bf26311c29310a2` 工作区 Stage 1 全部代码改动（147 项范围清单）、构建制品 `/home/prologue/build/clean-stage1/{prologue,prologue_local_graphs,stage1_contracts_test}` 及 `docs/multi-agent-worflow-20261130/stages/stage-01/build-receipt.md`
- **对照权威基线**：`docs/review-contract.md`、`docs/multi-agent-worflow-20261130/global-blueprint.md`（v2.1）、`stages/stage-01/mandate.md`、`stages/stage-01/spec.md`

---

## 一、盲审总评与分级统计

| 维度 | 结论 |
|---|---|
| **分级统计** | **`Must Fix = 3`** / **`Should Improve = 3`** / **`Nice to Have = 1`** / **`Leave Alone = 1`（已证实 Sound 基座汇总）** |
| **总体判定** | **不放行（需定向修复 3 项 `Must Fix` 并补齐反例回归测试）** |
| **核心肯定** | 架构分层、去 OpenSSL 自包含 SHA-256、双 `-static` AArch64 便携 ELF 裸机实跑、1,516 组有限 `binary64` 与 `Fraction` 预言机零偏差、有界代际 trace 上下文及 `NativeEngineRunner` 防掉包/无 FD 泄漏/进程组回收基座扎实；但独立对抗探针在 **Canonical Digest v2 控制字符转义**、**`GraphCoarsening` 重复计数守恒与 `SourceEvidence` 检验**、以及 **`int64` 时间溢出诊断码** 三处检出可稳定复现的逻辑错误（`Broken`）。 |

---

## 二、`Must Fix`（逻辑错误 / 违反锁定契约，均已实测复现）

### `GB-01`（`D5 Broken` / `D9`）：Canonical Digest v2 跨语言字节分叉 — C++ `yyjson` 将 9 个控制字符转义为大写 `\u00XX`，违背蓝图 §3.2 并导致双端 SHA-256 不一致

- **精确位置**：
  - `src/engine/core/contracts/json.cpp:88–99`（`quoted()` 直接委托 `yyjson_mut_val_write_opts(&value, 0, nullptr, &size, &error)`）
  - `src/python/prologue/common/io.py:170`（`json.dumps(item, ensure_ascii=False, allow_nan=False)` 输出小写 `\u00xx`）
  - `src/engine/tests/stage1.py:97, 125–146`（仅测蓝图含 `"\u0001\n\t"` 的向量，十六进制数字 `1` 无大小写区分，漏检 `a–f`）
- **违反契约**：
  - `global-blueprint.md:633`（§3.2 规则 1）明确规定：“只转义引号、反斜杠和 U+0000–U+001F 控制字符，其中五个短转义固定为 `\b`、`\t`、`\n`、`\f`、`\r`，其余控制字符用**小写 `\u00xx`**。”
  - `stages/stage-01/mandate.md:20` / `spec.md:24`：C++/Python 双端 Canonical Digest v2 必须比特级一致。
- **最小实测反例**（在无网 `prologue-modeling:ubuntu24.04` 容器中直跑 `/workspace/prologue/build/clean-stage1/stage1_contracts_test codec` 对拍 `prologue.common.io`）：
  - 全量枚举 31 个非 NUL 控制字符 `0x01..0x1f`，共 **9 处分叉**：`0x0b` (`\u000B` vs `\u000b`)、`0x0e` (`\u000E` vs `\u000e`)、`0x0f` (`\u000F` vs `\u000f`)、`0x1a`–`0x1f` (`\u001A`..`\u001F` vs `\u001a`..`\u001f`)。
  - 以 `"\u000e"` 为例：
    - C++ `canonical_utf8` = `"\u000E"`，`prologue.template.v2:` SHA-256 = `d63f0fdb86aa931847beb7e03bfac0ac7a9db32ef646a38a1ea19f8415109eaf`
    - Python `canonical_utf8` = `"\u000e"`，`prologue.template.v2:` SHA-256 = `181bc2f4224fad9de4caa6ac1b54e9c2d29c9c75282063883c65b9a37e159278`
- **修复建议**：
  - 在 `json.cpp:quoted()` 校验合法 UTF-8（无孤立 surrogate/非法字节序列/NUL）后，按 §3.2 规则显式输出引号、反斜杠、`\b\t\n\f\r` 及**小写** `\u00xx`（`"0123456789abcdef"`），其余合法 UTF-8 字节原样写出（注意同步覆盖对象键与字符串值）。
  - 在 `stage1_codec_digest` 增加 `0x01..0x1f` 全量 31 个控制字符的 C++/Python 规范字节与 SHA-256 双端对拍。

---

### `GB-02`（`D5 Broken` / `D9`）：`GraphCoarsening::merge()` 单趟贪心混用同 span 闭合与跨 span 重复计数，腰斩被切分的原生 span 并虚增 `repeat_count`（+50% 过计费）、破坏对称合流性，且 `SourceEvidence` 独立检验完全失明

- **精确位置**：
  - `src/engine/core/graph/projection.cpp:272–294, 308–327`（`GraphCoarsening::apply` 与 `GraphCoarsening::merge`）
  - `src/python/prologue/verification/core/source.py:212–279`（`SourceEvidence.work_provenance`，尤其 `L231–233` 与 `L262–267`）
  - `src/python/prologue/common/cost.py:69–83`（`WorkCatalog.service_ranges` 将错误切出的半截区间作为独立原语样本喂给拟合端）
- **违反契约**：
  - `global-blueprint.md:666, 672, 674` 与 `spec.md:41–42`：`GraphCoarsening` 必须保持服务和守恒（0 ns 误差）、合流/对称性以及完整原语的 `repeat_count` 守恒；`verify source` 须能独立捕获错误粗化。
- **根因分析**：
  - `projection.cpp:313–326` 在单次从左到右扫描中把“同 span 内部重拼（`HostPrimitive`/`StreamPrimitive`，`repeat_count` 不变）”与“跨 span 重复合并（`HostRepeat`/`StreamRepeat`，`++repeat_count`）”混在一起，**既不先完成同 span 内部闭合，也不检查参与跨 span `*_repeat` 的区间是否覆盖完整原生 span（`begin == span.begin && end == span.end`）**。
  - `source.py:232, 262–267` 仅校验 `repeat == len(ranges) == len(set(spans))` 及 `item["begin"] < item["end"]`，既未校验 `*_repeat` 的每一段等于其完整原生 span `[span["begin"], span["end"]]`，也未禁止同一原生 span 被同时切分进一个 `*_repeat` 工作与另一个 `GraphWork`。
- **三组最小实测反例**（均在 openEuler 宿主机直跑 `/home/prologue/build/clean-stage1/prologue project --evidence` 实证，且 **`SourceEvidence.validate_mapping()` 全部误判 `ACCEPTED`**）：
  1. **反例 2A（未受保护内部边界的左右不对称与 +50% 过计费）**：同 scope 两个紧邻 `Host` span `S0=[0,10]`、`S1=[10,20]`，加入一个零长度 `kind="boundary"` span（与 `stage1.py:325` 同形）：
     - 放于 `order=5`（`S0` 内）：输出 2 项工作，`repeat_count = [1, 1]`（**合计 2**，规则 `['host_primitive', 'atomic']`）；
     - 放于 `order=15`（`S1` 内）：`W0=(S0,0,10)` 与前半段 `W1=(S1,10,15)` 先被贪心合并为 `host_repeat`（`repeat_count=2`），后半段 `W2=(S1,15,20)` 因 `same && repeat_count != 1` 被拒绝合并而遗留为 `atomic`（`repeat_count=1`）→ 输出 `repeat_count = [2, 1]`（**合计 3，仅 2 个原语被按 3 次计价！**），`ranges = [[(S0,0,10),(S1,10,15)], [(S1,15,20)]]`，`SourceEvidence = ACCEPTED`。
  2. **反例 2B（真实受保护 `state` 切点触发同样 +50% 过计费）**：`S0=[0,10]`、`S1=[10,20]`，在 `S0` 中部加入受保护边 `(S0,0) --state--> (S0,5)`：
     - `W0=(S0,0,5)` 保留为 `atomic`（`repeat_count=1`），`S0` 的后半段 `W1=(S0,5,10)` 却与完整 `S1=[10,20]` 合并为 `host_repeat`（`repeat_count=2`）→ 输出 `repeat_count = [1, 2]`（**合计 3**），`ranges = [[(S0,0,5)], [(S0,5,10),(S1,10,20)]]`，`SourceEvidence = ACCEPTED`！`S0` 被完整计费两次！
  3. **反例 2C（同有效释放 `Stream` 同样中招）**：同 scope、同提交源 `H0` 的两个 `Device` span `S1=[0,10]`、`S2=[10,20]`，在 `S2` 内 `order=15` 有一条同源 `Submission`：
     - 输出 `repeat_count = [2, 1]`（**合计 3**，规则 `['stream_repeat', 'atomic']`），`ranges = [[(S1,0,10),(S2,10,15)], [(S2,15,20)]]`，`WorkCatalog.service_ranges()` 将半截区间 `(10, 15)` 当作独立原语采样，`SourceEvidence = ACCEPTED`。
- **修复建议**：
  1. 将 `GraphCoarsening::apply` 拆为显式两阶段（均保持价格无关）：
     - **Pass 1（同 span 闭合）**：仅合并满足封闭性与同有效释放条件、且 `last.span == next.span` 的相邻碎片（`HostPrimitive`/`StreamPrimitive`，`repeat_count` 恒为 1）；
     - **Pass 2（完整原语重复合并）**：仅当相邻两段各自覆盖**完整原生 span**（每个参与 span 的起止覆盖 `[span.begin, span.end]`，绝不允许被保护切点截断的半截 span 进入 `*_repeat`！）且满足封闭/同有效释放/同工作声明条件时，方允许跨 span 合并并受检累加 `repeat_count`（`HostRepeat`/`StreamRepeat`）。
  2. 在 `SourceEvidence.work_provenance`（`source.py:231–267`）中强制校验：凡 `*_repeat` 规则，其 `ranges` 中每一项必须覆盖对应完整原生 span `[span["begin"], span["end"]]`（或按原 span 归并后完整覆盖），且任意一个原生 span 不得同时出现在 `*_repeat` 工作与另一个 `GraphWork` 中。
  3. 将反例 2A、2B、2C 全部加入 `stage1_graph_trace`（验证总 `repeat_count == 2`，并验证向 `SourceEvidence` 注入半截 `*_repeat` 证据会被明确拒绝）。

---

### `GB-03`（`D5 Broken` / `D6`）：`Timeline` 与 `replay` 的 `int64` 时间溢出被入口异常适配器静默降级为 `invalid_value`，违背结构化 `overflow` `Diagnostic` 契约且缺失 `checked_add` 公共原语

- **精确位置**：
  - `src/engine/core/contracts/checked_duration.hpp:1–23`（仅提供 `require_repeat` 与 `repeated_duration`，缺少统一的 `checked_add`）
  - `src/engine/core/serving/execution/timeline.cpp:39–42`（`after()` 抛出 `std::overflow_error`）
  - `src/engine/tools/commands.cpp:117–118`（`replay` 抛出 `std::overflow_error`）
  - `src/engine/tools/execution_trace.cpp:66, 78`、`src/engine/core/performance/work_features.cpp:25`（同样抛出 `std::overflow_error`）
  - `src/engine/tools/main.cpp:26–28`、`src/engine/tools/local_graphs.cpp:144–146`、`src/engine/tools/serving.cpp:197–199`（将一切非 `DiagnosticError` 的 `std::exception` 统一映射为 `ErrorCode::invalid_value`）
- **违反契约**：
  - `stages/stage-01/mandate.md:21`：“提供统一受检 `int64` 时间与计数算术（`checked_add`、`checked_mul`，越界一律返回结构化 `overflow` `Diagnostic`）”
  - `global-blueprint.md:683`：`U = INT64_MAX - 1, r = (0, 0), d = (1, 1)` 必须返回显式 `overflow` 诊断；该向量在 `stage1_graph_trace` 中未覆盖。
- **最小实测反例**（宿主机直跑 `/home/prologue/build/clean-stage1/prologue`）：
  - `prologue execute`（两段工作，`boundaries=[{event:0, begin_ns: 9223372036854775806, end_ns: 9223372036854775806}]`，`work_ns=[1, 1]`）→ 退出码 `1`，stderr 为 `{"code":"invalid_value","detail":"execution time exceeds int64 nanoseconds","pointer":""}`（错误码为 `invalid_value` 而非 `overflow`！）。
  - `prologue execute`（`work_ns=[9223372036854775806, 2]`）→ 同上错报 `"code":"invalid_value"`。
  - `prologue replay`（`delay=9223372036854775806, service=2`）→ 错报 `{"code":"invalid_value","detail":"fixed work delay exceeds int64 nanoseconds","pointer":""}`。
- **修复建议**：
  - 在 `core/contracts/checked_duration.hpp` 补齐 `checked_add(int64_t, int64_t, pointer)`（越界抛 `DiagnosticError{ErrorCode::overflow, ...}`），让 `timeline.cpp:after()`、`commands.cpp:117` 及相关时间/计数加法统一调用；同时在 `main.cpp`、`local_graphs.cpp`、`serving.cpp` 顶层先 `catch (const std::overflow_error &)` 映射为 `ErrorCode::overflow` 兜底。
  - 在 `stage1_graph_trace` 增加蓝图 `U = INT64_MAX - 1, d = [1, 1]` 的 `prologue execute` 实测，显式断言 stderr JSON `code == "overflow"`。

---

## 三、`Should Improve`（逻辑脆弱 / 边界缺陷，建议同批加固）

### `GB-04`（`D5 Fragile`）：`configure_binary()` 硬编码读取构建收据的 `"prologue"` 条目，导致 `PROLOGUE_BUILD_RECEIPT` 模式下无法定位 `prologue_local_graphs`
- **精确位置**：`src/python/prologue/host/runtime/native.py:25–33, 103–115`。
- **实测现象**：设置 `PROLOGUE_BUILD_RECEIPT=/home/prologue/build/clean-stage1/engine-manifest.json` 后调用 `NativeEngineRunner(None, 5, tool="prologue_local_graphs")`，`configure_binary(None)` 硬编码取 `binaries["prologue"]["path"]`（SHA `8adf...`），随后 `L113` 拿 `binaries["prologue_local_graphs"]["sha256"]`（SHA `bc2b...`）比对，必然抛出 `ValueError: native engine SHA-256 does not match the build receipt`。
- **修复建议**：将 `configure_binary(value=None, *, tool="prologue")` 参数化，使 `PROLOGUE_BUILD_RECEIPT` 分支按 `binaries[tool]["path"]` 解析，与 `L113` 对称。

### `GB-05`（`D7 Fragile`）：`production.py` 容器附着超时未锚定同一剩余预算快照且 `0.1s` 余量过薄，可能先于容器 `5s` SIGTERM 宽限硬杀
- **精确位置**：`src/python/prologue/host/acquisition/production.py:141, 170–172`、`src/python/prologue/host/runtime/limits.py:102–111`（另见 `capture.py:127`、`prediction.py:212`）。
- **风险**：`production.py:141` 在 `docker create` 前调用 `self.remaining()` 写入 `--kill-after=5s --signal=TERM {rem1}s`，随后 `L172` 在 `docker create` 返回后再次调用 `self.remaining() + 5.1`。只要 `docker create` 耗时 `> 0.1s`，父进程超时 `rem2 + 5.1` 就会**早于**容器内部 `rem1 + 5.0` 的宽限到期，触发 `limits.py:110` 提前 `process.kill()`，违背蓝图 `L913`“父进程单调 deadline 必须严格覆盖软超时 + 5s + 刷盘缓冲”。
- **修复建议**：在 `create()` 前锁定单一 `soft = self.remaining()` 快照传入容器，并将三处父附着超时余量从 `+ 5.1` 提升至 `+ 6.0`（或 `+ 5.0 + buffer`），确保容器完成完整 5s SIGTERM 宽限与退出回报。

### `GB-06`（`D6 / D7 Fragile`）：`CMakeLists.txt` 构建指纹未对 `GLOB_RECURSE` 排序，且 `POST_BUILD chmod a-w` 会阻塞非 `--clean-first` 增量重编
- **精确位置**：`src/engine/CMakeLists.txt:89–108`。
- **风险**：
  1. `file(GLOB_RECURSE engine_inputs ...)` 未经 `list(SORT engine_inputs)` 即逐文件哈希拼接（`L98–102`），导致 `PROLOGUE_BUILD_ID` 依赖文件系统目录遍历顺序；
  2. `POST_BUILD` 对目标执行 `chmod a-w`（`L107`），若开发者执行普通增量 `cmake --build`（非 `--clean-first`），链接器可能因输出文件 `0555` 不可写而报 `Permission denied`。
- **修复建议**：在 `L97` 前增加 `list(SORT engine_inputs)`，并添加 `PRE_LINK` 的 `${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE:${executable}>"`，兼顾可复现构建指纹、只读产物与正常增量编译。

---

## 四、`Nice to Have`

### `GB-07`（`D9`）：`stage1_contracts_test` 动态链接与 Stage 5 跨 span 原语签名对齐备注
- `src/engine/CMakeLists.txt:82, 122` 未对 `stage1_contracts_test` 应用 `-static -pthread`，宿主机 openEuler 实测直跑报 `GLIBCXX_3.4.32 not found`（仅能在 Ubuntu 24.04 容器内运行）。虽然 `spec.md:74` 允许在工具链容器内运行 CTest，但若同步为 `stage1_contracts_test` 启用 `-static -pthread`，可令 `prologue-cli self-check` 在裸机 openEuler 上同样一键可用。
- **Stage 5 演进备忘**：当前 Stage 1 `NativeSpan` 仅持 `(scope, resource, kind, copy)` 尚未引入 `PrimitiveSignature`（按 `spec.md:37` 留归 Stage 5）；进入 Stage 5 后，`GraphCoarsening` 的 Pass 2 必须补充 `PrimitiveSignature` 与完整 `WorkPoint` 等价校验，防止同 scope 内异构算子被误归并。

---

## 五、已独立复核确认 `Sound` 的核心交付项（`Leave Alone`）

在宿主机 openEuler 22.03 与无网 `prologue-modeling:ubuntu24.04` 容器中独立复核以下全部项目均 **PASS**：
- **Git 洁净度与范围**：`HEAD = f296662384c4bc4ca3b12bb28bf26311c29310a2`，0 staged/commit，`git diff --check` 通过，`src/` 与 `example/` 下 0 `.pyc`/`__pycache__`，`/root/.local/bin/ruff check` 全绿，零残留 `OpenSSL::Crypto` / `secondary_coarsening` / `parts_ns` / `ModelingCommand` / `ModelingProcess` / `--modeling-image` / `/app/prologue`。
- **头文件隔离与编译门**：`contracts/` 与 `graph/` 公共头 0 `#include <nlohmann/`，`stage1_headers.hpp.includes` 0 泄漏，全部 51 个 `.cpp` 编译命令均带 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow`，`service_model.cpp` 保留 `-ffp-contract=off`。
- **双 `-static` AArch64 ELF 与裸机实测**：`prologue`（`8adf2f9a...c79`）与 `prologue_local_graphs`（`bc2b7c91...d38`）均为 `0555`、`AArch64`、0 `PT_INTERP`、0 `DT_NEEDED`、0 动态库依赖，裸机执行 `project` / `execute` / `replay` 正常。
- **浮点与摘要基座**：独立构造 1,516 组有限 `binary64`（含 `±0.0`、`5e-324`、`1e-4` 邻域、`1e16` 邻域、`2^53`、`±2^63`、`DBL_MAX` 及随机位型），C++ `canonical_utf8`、Python `canonical_utf8` 与 `Fraction` 精确有理数预言机 **1,516/1,516 全一致**；`2.4e-324`、`2.4703282292062327e-324`、`{"\u000b":1,"\u000B":2}`、`{} 1`、孤立 surrogate、越界整数等负例双端一致拒绝；全仓 52 处 Python `content_id` 与 C++ `DigestDomain` 生产/消费域匹配。
- **既有 CTest 与自检预算**：无网容器独立重跑 `ctest --parallel 3` **1.298s**（`<2.0s`）、`prologue-cli self-check` **1.802s**（`<5.0s`）全绿。
- **`ActionLayout`、`visible_reachability`、有界代际上下文与 `NativeEngineRunner`**：四向可达已接入 `templates/interface.cpp`，具名 `state_slots` 越权与缺槽在 `execution_inputs.cpp:36–67` 硬拒绝，`context_def/retire/ref` 边界与 `production.py:93–94` 宿主路径修复均落实，可写二进制（`0755`）被 `NativeEngineRunner` 拒绝。
