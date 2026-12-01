# Stage 1 权威命题：C++23 基础契约（`contracts/`）、因果粗图投影与统一粗化内核（`graph/`）及便携 Release Runner 同批重构

## 一、本阶段使命与权威准绳（`0 卡秒` · 纯 CPU 编译与确定性门控）

基于已 3/3 全票封板的全局权威蓝图 [`docs/multi-agent-worflow-20261130/global-blueprint.md`](../../global-blueprint.md)（v2.1，尤其 **§2.2 逐模块去留表、第三章 Stage 1 详细设计契约、§7.4 目标 Release 制品门与 §7.5 前三行 Stage 1 同批切换矩阵 `L962–964`**），对 C++23 基础契约层、因果粗图投影与无损粗化内核、Python 侧共享 IO/图/轨迹读取端，以及便携静态 `prologue` Release 构建与本机 Runner 调用链实施一次性、零双轨残留的净室重构。

> **硬性禁区重申**：严禁触碰 `.personal/`、`docs/note.md`、已冻结的 `docs/windows/` 与历史 `data/`；严禁启动任何 NPU 真机任务（`0 卡秒`）；严禁执行 `git commit` / `git push`（提交权唯一归属 `coordinator`）。

---

## 二、授权同批修改范围（Producer–Consumer Lockstep Closure）

双核规划组（`planner-gemini` × `planner-codex`）必须在规划中精确覆盖以下三大同批切换包，**确保 Stage 1 落地后全仓零编译断链、零悬空消费者、零双套公开格式并存**：

1. **包 A：统一 `yyjson` 严格编解码、自包含 C++23 SHA-256、Canonical Digest v2 与受检 `int64` 时间算术（对应 `global-blueprint.md` §3.1–3.2, `L962`）**
   - **核心生产端**：`CMakeLists.txt`、`src/engine/CMakeLists.txt`、`src/engine/core/contracts/*`、Python `src/python/prologue/common/io.py`（及关联摘要工具）。
   - **关键要求**：
     - **彻底移除 `find_package(OpenSSL)` 与 `OpenSSL::Crypto`（`libcrypto.so.3`）链接**：在 `src/engine/core/contracts/` 内实现自包含 C++23 RFC 6234 / FIPS 180-4 `sha256`（由 NIST 标准向量锁死）；
     - 基于仓内静态 `third_party/yyjson` 构建流式/DOM 编解码层与结构化错误 `Result<T> = std::expected<T, Diagnostic>`（`{code, pointer, detail}`，零异常跨界泄漏、零无类型 `OpaqueJson` 污染领域模型）；严格拦截重复键（即便启用 `YYJSON_READ_NUMBER_AS_RAW` 仍须独立查重）、越界整数、浮点下溢、字符串内嵌 `NUL` 与悬垂切片借用（`SI-01`）；
     - 锁死 C++/Python 双端比特级一致的 **Canonical Digest v2**（UTF-8 原生字节、字典序唯一键、`1.0 -> 1` 与 `-0.0 -> 0`、非整数有限 `double` 最短无损往返十进制表示，登记 `"prologue.template.v2:"`、`"prologue.manifest.v2:"`、`"prologue.release.v2:"` 等显式域前缀）；
     - 提供统一受检 `int64` 时间与计数算术（`checked_add`、`checked_mul`，越界一律返回结构化 `overflow` `Diagnostic`）；
     - **编译边界隔离**：`contracts/` 与 `graph/` 100% 剥离 `nlohmann::json`；尚未轮到净室化的 `templates/`（Stage 2）、`serving/`/`tools/`（Stage 3）、`performance/`（Stage 5）仅允许经 `contracts/` 具型边界接入，严禁把旧 schema 或 `nlohmann::json` 重新泄漏回 `contracts/` / `graph/` 公共头文件。

2. **包 B：100% 原子 `GraphWork`、具名 `ActionLayout`、显式拓扑投影与可证无损 `GraphCoarsening`（对应 `global-blueprint.md` §3.3–3.4, `L963`）**
   - **核心生产端**：`src/engine/core/graph/{types,state,observation,graph,projection,coarsening...}`、`src/engine/tools/execution_trace.cpp`（及相关 `prologue project` / `action-layouts` CLI 入口）。
   - **关键要求**：
     - **100% 原子 `GraphWork`**：单一资源通道、单一起止事件对 `[start, finish]`、单一物理工作声明 + 受检正整数 `repeat_count >= 1`（默认 `1`，严拒 `repeat_count < 1`，满足 `MF-03` 逐项舍入后 `checked_mul(repeat_count, estimate(WorkPoint))` 服务和守恒）；**彻底清除 `parts`、`parts_ns` 与 `secondary_coarsening` 双模态开关**；
     - **具名结构化 `ActionLayout`（`MF-04`）**：废除第 5 槽位位置多态重载，明确区分 `ActionId`、`LayoutId` 与进程内 `EventId`，完整编码 `state_slot` 命名空间 `(owner_scope, state_domain, slot_name)` 与候选动作归属 `(ActionId, ActionKind)`（缺失非法 `state_slot` 有确定性拒绝）；
     - **显式拓扑序投影与 Ruling 1 无损粗化**：先计算显式拓扑序再按资源拓扑位置归组（消除对输入数组顺序或 `EventId` 单调性的隐式依赖）；锁定不可跨越的 **Protected Cuts**，仅执行与价格无关的可证无损闭合——① 封闭可加的同通道紧邻普通 `Host` 段（严格保留驱动 `dequeue` 间的零成本 `Order` 空隙），② 同通道、同有效释放、内部封闭且同完整 `WorkPoint`（或端到端单一测量原语）的闭合段；凡缺乏同有效释放或服务和守恒证明的异步发射段（含 `15 ns vs 12 ns`、`F04` `121 ns vs 102 ns`、`F05` 及异 `WorkPoint` 段）一律保留原始原子 `GraphWork` 节点；
     - **全链消费者同批迁移（零断链）**：同批更新 C++ 下游（`templates/`、`serving/`、`performance/`、`adapters/`、`tools/`）对新 `CoarseGraph` / `ActionLayout` / `GraphWork` 的读写适配，以及 Python 侧全部活跃读取端（含 `src/python/prologue/verification/engine.py:81–89`、`host/libraries/templates.py`、`host/acquisition/production.py`、`sglang/acquisition/readback.py`、`verification/structure/*`、`verification/core/source*`、当时仍在线的验证/示例读取点）。

3. **包 C：离线构建工具链重定界、便携 `aarch64` Release ELF 与全仓剥离每步 `ModelingProcess` 容器包装（对应 `global-blueprint.md` §7.1, §7.4, `L964`）**
   - **核心范围**：`docker/images/modeling/Dockerfile`、`docker/compose/inference.yml`、`src/python/prologue/host/runtime/docker.py` 及全仓所有 `ModelingCommand` / `ModelingProcess` / `--modeling-image` 调用点（`host/acquisition/*`、`host/workflow/*`、`host/cli/*`、`integrations/*/acquisition/*`、`verification/*`、`example/*`、`docs/design/development.md` 相关段落）。
   - **关键要求**：
     - 将 `docker/images/modeling/Dockerfile` 重定界为纯离线 C++23 + Python `>= 3.10` 构建与 CPU 门控工具链镜像（显式 `--runtime runc --network none`，补齐验证所需的确定性 Python 依赖如 `ruff`、`scipy`、`sympy` 或复用仓内环境），从 `docker/compose/inference.yml` 的运行时推理服务中解耦第 3 运行镜像定位；
     - 构建便携 `aarch64` Release `prologue` 二进制（优先 `-static` 全静态链接以彻底消除动态解释器与 `GLIBC_2.38`/`GLIBCXX_3.4.32` 依赖；若受静态库限制走动态 fallback，则必须严格满足 `<= glibc 2.34` 且零 `libcrypto.so.3` / `libstdc++.so.6` / `libgcc_s.so.1` 动态依赖）；
     - 全仓清除每次调用派生容器的 `ModelingCommand` / `ModelingProcess` 与 `--modeling-image` 参数，统一收归单一哈希锁定的本机原生二进制 Runner（预测入口在 Stage 3 切换常驻协议前暂由同一本机 Runner 承接现有公开 CLI 行为）。

---

## 三、双核规划与对抗质询必须敲定的工程细节

1. 精确的文件增删改清单（C++ 头文件/源文件拆分、CMake 目标与编译选项、Python 同批迁移文件逐一列出，确保无漏网调用者）；
2. `contracts/` 的精确 C++23 类型签名（`Diagnostic`、`Result<T>`、`yyjson` RAII 包装、Canonical JSON Writer、`sha256`、受检 `i64` 算术）及与未迁移 C++ 模块的最小具型适配边界；
3. `CoarseGraph` / `GraphWork` / `ActionLayout` / 执行 `trace` 的精确新 JSON 契约字段表（C++ ↔ Python 双向严格对齐）及 `GraphCoarsening` 拓扑分段算法复杂度与不变量；
4. 便携静态 `-static` Release ELF 在 `prologue-modeling:ubuntu24.04` 内的实际链接可行性核查（`libc.a` / `libstdc++.a` / `pthread` / `AF_UNIX`）及宿主机 openEuler 22.03 `aarch64`（`glibc 2.34`）裸机直接运行 `./prologue project ...` smoke 验收流程；
5. Stage 1 必过确定性 CTest 套件（`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner`）的测试架构与 `<2s` C++ / `<5s` Stage 1 CPU 门执行入口设计（严禁测试直接调用被测生产函数充当期望预言机）。

---

## 四、交付物与门控标准

1. **Step 2（双核盲规 → 交叉质询 → `spec.md`）**：
   - `planner-gemini` 独立盲出 `stages/stage-01/plan-gemini.md`；
   - `planner-codex`（`gpt-6.2-sol xhigh`）独立盲出 `stages/stage-01/plan-codex.md`；
   - 双核互审产出 `stages/stage-01/critique-by-gemini.md` 与 `stages/stage-01/critique-by-codex.md`，交 `coordinator` 仲裁签发 `stages/stage-01/spec.md`。
2. **Step 3–5（隔离构建 → 三方举证辩论 → 终裁封板）**：
   - `builder-codex`（`gpt-6.2-sol xhigh`）按 `spec.md` 完成重构，在无网络工具链容器内完成 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 零警告 Release 编译、`ctest`（`stage1_codec_digest`、`stage1_graph_trace`、`stage1_native_runner` `<2s`/`<5s` 全绿）、Ruff 与无环导入检查，并在宿主机 openEuler 22.03 裸机实测通过 `readelf -h -l -d -V` 与 `./prologue project` smoke，落盘 `stages/stage-01/build-receipt.md`；
   - 三方审查庭独立盲审 + 交叉辩论达 `Must Fix = 0` 后，由 `coordinator` 签发 `stages/stage-01/verdict.md` 并执行本地 `git commit` 封板，推进 Stage 2。
