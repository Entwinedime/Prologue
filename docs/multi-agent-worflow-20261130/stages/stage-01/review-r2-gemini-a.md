# Stage 1 Step 4R 二轮聚焦盲审报告 · `reviewer-gemini-a`（原理与最小性检察官）

- **审查员**：`reviewer-gemini-a`（模型锁定 `gemini-4-neon-xhigh`，严格只读盲审，撰写前未阅读任何其他审查员 `review-r2-*.md`）
- **审查范围**：`stages/stage-01/rulings-r1.md`（`BR-01..BR-06`、`MF-01..MF-09`、`SI-01..SI-08`、`NH-01`、`LA-01..LA-03`）、`stages/stage-01/review-debate.md` §六 7 项放行检查单、`stages/stage-01/build-receipt.md`（v2）、全量源码 diff 及 `build/clean-stage1/` Release 制品
- **审查结论**：**`A` 级 · 通过（`Must Fix = 0`，`Should Improve = 0`）**，建议汇总后由 `@coordinator` 封板 Stage 1 并推进 Stage 2。

---

## 一、核心结论与原理/最小性终评（`D1 / D2 / D3 / D4 / D8`）

1. **所有 9 项 `Must Fix`（`MF-01..MF-09`）、8 项 `Should Improve`（`SI-01..SI-08`）与 `NH-01` 全部从根因闭环**，且在无网 Ubuntu 24.04 容器与 openEuler 22.03 AArch64 裸机均通过独立反例实测验证，无新回归。
2. **原理自洽与最小性达标**：
   - 无面向测试集的特例分支或硬编码豁免：`checked_duration.hpp` 统一收口全链路 `i64` 溢出与 `repeat_count` 校验；`require_fields` 统一封闭 JSON 对象字段契约；`GraphCoarsening` 两趟职责（同 span 切片还原 vs 跨完整 span 重复闭合）清晰正交，与 Python `whole_span_ranges` / `SourceEvidence` 形成独立闭环；`StateSlot` 独立权限声明贯穿观测生产端 → 图 → 模板 → 实例化 → 布局 → 执行输入全链路且严格保持 `action_id` 位于 `layout.identity` 之外（严守 `global-blueprint.md:656`）。
   - `core/contracts/` 与 `core/graph/` 保持零 `<nlohmann/` 净室隔离（14/14 公开头逐头 `-fsyntax-only -H` 通过），`core/legacy/` 按计划隔离待 Stage 2 清理，无新增死代码或多余抽象。
   - **唯一非阻塞记录（`Leave Alone` / 已知事实）**：仓内 `docker/images/modeling/Dockerfile:33-34` 已补齐 `python3-scipy` / `python3-sympy`，本地缓存的 `prologue-modeling:ubuntu24.04` 镜像（`2026-11-21`）早于该修改，故该镜像内 `import scipy` 尚缺包，但 `build-receipt.md:53-61` 已诚实披露且 Stage 1 离线 `self-check`（`2.080 s`）不依赖二者、离线 `prologue-control:ubuntu22.04` 已验证 SciPy/SymPy，不构成 Stage 1 阻塞项。

---

## 二、`MF-01..MF-09` 逐项穿透核验表

| 编号 | 裁决 | 源码核验证据（`file:line`） | 独立实测结果 | 状态 |
| :--- | :---: | :--- | :--- | :---: |
| **`MF-01`** | `BR-03` | `src/engine/core/contracts/json.cpp:88-129` 自包含 RFC 3629 UTF-8 校验（拒 NUL/过长编码/代理项 `0xed >= 0xa0`/`> U+10FFFF`）+ 规范转义（5 短转义 + 小写 `\u00xx`） | 容器内对拍 `stage1_contracts_test codec` vs Python `canonical_utf8` 覆盖全部 31 个非 NUL 控制字节键值、多字节 UTF-8、`/`、`DEL` 及非法字节：**0 字节分叉，0 SHA 分叉** | **CLOSED** |
| **`MF-02`** | `BR-01` | `src/engine/core/graph/projection.cpp:238-381` 拆为 Pass 1（`restore_spans`，同 span 非保护切片还原且守卫 `!native.spans[last.span].copy`）与 Pass 2（`close_repetitions`，要求 `complete` 完整 span + 具型 `work_point` 相等（Device 必有）+ 同作用域 `submissions` 有效释放）；`src/python/prologue/common/cost.py:40-55`（`whole_span_ranges`）与 `src/python/prologue/verification/core/source.py:211-306` 独立重验 | 裸机实测：① Host 端口切点 `15` 保持 3 段 `repeat_count=1`；② 非保护 `Boundary [15,15]` 经 Pass 1 还原 + Pass 2 闭合为 `host_repeat=2` 并通过 `SourceEvidence` 与 `whole_span_ranges`；③ 伪造半截 `host_repeat` 被 `SourceEvidence` 与 `whole_span_ranges` 双拒；④ Stream 混合同/跨作用域提交切点保持不合并 | **CLOSED** |
| **`MF-03`** | `BR-01` | `src/python/prologue/verification/core/graph_contents.py:346-347`、`action_order.py:56`、`verification/engine.py:221-223,405-416` 全部纳入 `repeat_count`（缺省等价 `1`） | 裸机实测 `repeat_count` `1 -> 2` 时 `GraphContents.differences` 与 `BoundarySignature.differences` 均稳定报差异 | **CLOSED** |
| **`MF-04`** | `MF-04` | `src/engine/core/contracts/checked_duration.hpp:1-35` 统一 `checked_add`/`checked_mul`/`repeated_duration`；`expression.cpp:45-72` 区分 `INT64_MIN / -1`、`% -1`（`overflow`）与除零（`invalid_value`）；`timeline.cpp:41-43`、`commands.cpp:119`、`work_costs.cpp:257,295`、`service_times.cpp:44`、`types.cpp:129`、`state.cpp:168`、`projection.cpp:320`、`execution_trace.cpp:65,77`、`main.cpp:22-25`、`local_graphs.cpp:144-147`、`serving.cpp:195-196` 完整保留 `overflow` 诊断 | 裸机实测 `prologue execute`（`U = INT64_MAX - 1, work_ns = [1, 1]` + `--trace`）返回 `{"code":"overflow","pointer":"/event_time_ns",...}` 且无任何结果/trace 残留文件 | **CLOSED** |
| **`MF-05`** | `BR-02` | `src/engine/core/graph/wire_ids.hpp`、`graph.cpp:111-116,255-312,483-490`、`dependency_order.hpp:62-81`、`commands.cpp:225-230` 及 Python `actions.py:21-25`、`graph_contents.py`、`action_order.py:20-21`、`source.py:41` 全面按外部 wire ID 寻址并导出外部 ID，并列拓扑平局按稳定语义锚点 + 上下游 DAG 哈希排序 | 裸机实测稀疏 ID `{10,11,12,50,60}` 与交换不可比具名并发端口 `alpha/beta`（`50 <-> 60`）后：`layout_id` 与 `identity` 完全一致，`event_bindings` 导出外部 ID，Python `GraphContents.boundary_event` 正确寻址 `50/60` | **CLOSED** |
| **`MF-06`** | `BR-02` | `src/engine/core/contracts/json.hpp:26-33`（`require_fields`）封闭 `observation.cpp:53,88`、`graph.cpp:68,119`、`library.cpp:151-153,178-179`、`work_costs.cpp:18-32,98,277`、`commands.cpp:127` 字段与计数契约 | 裸机实测 `cost-points` 中另一未命中 domain 的 `repeat_count=0` 与 `parts: []` 定义均在发布前以 `code="invalid_value"` 拒绝且零落盘；CTest 覆盖 `parts`/`parts_ns`/`secondary_coarsening` 及 `0/bool/float` 计数 | **CLOSED** |
| **`MF-07`** | `BR-05` | `src/python/prologue/host/runtime/docker.py:9-105` 分离 `STARTUP_TIMEOUT=10s`/`COMMAND_TIMEOUT=5s`/`TERM_GRACE=5s`/`OUTPUT_FLUSH=2s`，`container_deadline` 在 `start_container()` 确认运行后锚定；`OwnedContainers` 全命令有界超时；`production.py:134-193`、`capture.py:100-143`、`prediction.py:128-264` 统一收口且 core 先退仍等待 `control` | CTest `stage1_native_runner`（`runtime_lifecycle`）验证 core 先退等待 control、取消刷盘及 `docker ps/rm` 超时边界；`build-receipt.md:93-94` 记录真 CPU Docker 慢创建与完整 5s TERM 宽限刷盘日志 | **CLOSED** |
| **`MF-08`** | `BR-02` | 彻底移除 `graph.cpp` 自授权限；`StateSlot` 经 `state.{hpp,cpp}` → `types.{hpp,cpp}` → `observation.cpp:80` → `graph.cpp:81,429-451,625-653` → `entries.cpp:40` → `production.cpp:261-262` → `validation.cpp:61-76` → `instance.cpp:188-198` → `execution_inputs.cpp:51-67` 及 SGLang/Ascend 观测端（`call_ports.py:93-97,241-244`、`kv_evidence.py:222-233`、`spans.py:91-92`）全链路独立声明核验；`action_id` 严格位于 `layout.identity` 之外 | 裸机实测缺 `state_slots` 与只读槽写访问在 `prologue project` 与 `prologue action-layouts` 正常入口均以 `code="invalid_reference"` 立即拒绝；授权 `["read","write"]` 通过并准确导出至 `identity.state_slots` | **CLOSED** |
| **`MF-09`** | `BR-03` | `src/engine/core/contracts/json.cpp:322-327` 与 `src/python/prologue/common/io.py:198-201` 双端强制 `DigestDomain::manifest` 须为含非空字符串 `"kind"` 的对象；`stage1.py:129-152` 独立拼接 `"prologue.manifest.v2:"` 构造 L903 错域摘要送入真实 `validate_release` | 容器内实测 11 类非法 manifest（非对象、缺 `kind`、空串、非字符串）在 C++ 与 Python 全部拒绝，合法 manifest 双端摘要一致 | **CLOSED** |

---

## 三、`SI-01..SI-08`、`NH-01` 与 `LA-01..LA-03` 复核

- **`SI-01 / SI-02 / SI-07`（`BR-05`）**：`src/python/prologue/host/runtime/native.py:26-43,92-215` 按 `tool` 绑定 `PROLOGUE_BUILD_RECEIPT` / `PROLOGUE_LOCAL_GRAPHS_BINARY`，全字段核验 SHA-256 与 `--version-json`、`0o7222` 权限拒写/特权位、优先同目录 `os.link` 建槽（零跨卷拷贝，保留 `EXDEV` 安全复制回退）及 `(inode, sha256)` 缓存；`README.md:34` 写明受控发布者信任边界；组长先退仍安全回收同组残留进程。裸机实测 `PROLOGUE_BUILD_RECEIPT` 正确解析 `prologue_local_graphs` 并命中同 inode 硬链槽。
- **`SI-03`（`BR-04`）**：`src/python/prologue/verification/engine.py:83-89` 补齐 20 项封闭 `kind` 白名单并删除死代码 `ContextValues.declare`；`stage1.py:326-331` 与裸机独立复测均验证拒绝未知 `kind` 与真实退休 ID `0` 引用；未新增无调用者的 C++ trace 读端。
- **`SI-04`（`BR-06`）**：`src/engine/tests/header_audit.cmake` 与 `src/engine/CMakeLists.txt:121-130` 对 `core/contracts/*.hpp` 与 `core/graph/*.hpp` 全部 14 个公开头逐一 `-fsyntax-only -H` 审计，实核 `build/clean-stage1/stage1_headers.hpp.includes` 14/14 全部命中且 0 `nlohmann/`、0 警告；`third_party/yyjson/yyjson.c` 保持原 C 编译参数。
- **`SI-05`（`BR-06`）**：`stage1.py:631-636` 显式断言 F05 自原生坐标 `10` 发出的跨动作 `Submission` 边，`stage1.py:847-860` 在真实 CPU `AF_UNIX` UDS 往返中核对 `NativeInputs` 绑定与服务时延。
- **`SI-06`（`BR-06`）**：`src/python/prologue/host/cli/self_check.py:13-17` 强制校验 3 项 CTest 注册数严格为 `1`；`README.md` 与 `Dockerfile` 已对齐。
- **`SI-08`（`BR-06`）**：`src/engine/CMakeLists.txt:107-116` 将链接产物写入 `engine-linked/` 再通过 `.new` → `chmod 0555` → 原子 `rename` 发布至 `build/clean-stage1/{prologue,prologue_local_graphs}`，保障非 root 增量重链与失败不毁旧制品。
- **`NH-01`**：`src/engine/core/legacy/json_io.hpp:29` 已显式删除 `JsonValue(const nlohmann::json &&) = delete;`。
- **`LA-01..LA-03`**：CMake 最低版本保持 `3.20`、`GLOB_RECURSE` 确定性顺序、净室边界与四向可达/单次 `repeat_count` 乘法架构完好无退化。

---

## 四、`review-debate.md` §六 7 项放行检查单独立实证

1. **裁决与范围**：`HEAD` 仍为 `f296662384c4bc4ca3b12bb28bf26311c29310a2`（0 新增提交），`0` NPU 卡秒，`.personal/`、`docs/note.md`、`docs/windows/`、`data/` 零触碰。
2. **`stage1_codec_digest`**：容器 CTest `1.09 s` PASS + 独立 31 控制字符/坏 UTF-8/11 非法 manifest 对拍 PASS。
3. **`stage1_graph_trace`**：容器 CTest `1.48 s` PASS + 裸机独立反例（`MF-02/03/04/05/06/08`、`SI-03`）全部 PASS。
4. **`stage1_native_runner` 与容器生命周期**：容器 CTest `1.18 s` PASS + 裸机 `PROLOGUE_BUILD_RECEIPT` 双工具同 inode 建槽验证 PASS；`build-receipt.md` v2 记录 5.0 s 顽固进程组及 CPU Docker 慢创建/完整宽限实测。
5. **离线 Release 与计时门**：`ctest --show-only=json-v1` 精确 3 项各注册 1 次；`ctest --parallel 3` 实测 `1.514 s`（CTest `1.48 s`，`< 2.0 s`）；`python3 -m prologue self-check --build-dir /workspace/prologue/build/clean-stage1` 实测 `2.080 s`（`< 5.0 s`）；14/14 独立头审计零 `nlohmann/` 零警告。
6. **openEuler 22.03 裸机实证**：
   - `prologue`：`mode=0555`，`5,890,272` B，SHA-256 `57b51bc11466d2fab6d250b89c50f56016188612a0ea49744b0538979ad79c0f`，静态 AArch64 ELF（无 `PT_INTERP`/`DT_NEEDED`/`libcrypto`/`libstdc++.so`/`libgcc_s.so`）。
   - `prologue_local_graphs`：`mode=0555`，`5,514,496` B，SHA-256 `1652f3ad92ed9cedbb83a7097d4369374ffc0f563e5f1c41e5a2895599ae950a`，静态 AArch64 ELF。
   - 双 `--version-json`（`build = Linux-aarch64-GNU-13.3.0-Release-456a2c5f79e03829ae48d6ac640c8f1b320c6c049f1ae369ece50aad48312584`）与 `build-receipt.md` v2 逐字节一致。
7. **卫生**：`/root/.local/bin/ruff check --no-cache src example`（`All checks passed!`）、`git --no-optional-locks diff --check`（exit 0）、`src/` 与 `example/` 零 `__pycache__`/`.pyc`。

---

## 五、最终意见

- **阻断项（`Must Fix`）**：**0**
- **改进项（`Should Improve`）**：**0**
- **建议动作**：待 `reviewer-gemini-b` 与 `reviewer-codex` 二轮复审齐备并合议出 `stages/stage-01/review-debate-r2.md` 后，建议 `@coordinator` 签发 `stages/stage-01/verdict.md` 封板 Stage 1，进入 Stage 2。
