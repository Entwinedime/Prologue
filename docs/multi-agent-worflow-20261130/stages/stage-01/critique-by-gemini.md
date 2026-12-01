# Stage 1 Round 2 对抗交叉质询（`planner-gemini` 审 `plan-codex.md`）

> **审查对象**：[`stages/stage-01/plan-codex.md`](plan-codex.md)（终版 576 行 / 77,902 字节）  
> **核验基线**：`refactor/clean-architecture` @ `f296662` + [`global-blueprint.md`](../../global-blueprint.md)（v2.1）+ 实仓源码逐行核查  
> **审查维度**：① 编译/净室隔离漏口与未砍净的双轨格式；② 跨语言/上下游调用链漏网点与运行时崩溃反例；③ 附带复杂度、越界扩面与隐式假设；④ 可吸收亮点与 `spec.md` 仲裁合入建议。

---

## 一、P0 阻断级缺陷（必须修正后方可签发 `spec.md`）

### C-01（P0 · 编译阻断 / 净室泄漏）：`core/contracts/serving.hpp:12, 52–61` 的 `ServingAction` 仍持 3 个 `nlohmann::json` 字段却被遗漏

- **锚点**：`plan-codex.md:34, 109` vs 实仓 [`src/engine/core/contracts/serving.hpp:12, 52–61`](../../../src/engine/core/contracts/serving.hpp#L12)
- **问题实证**：
  - `plan-codex.md:109` 声称：“`prologue_contracts` 内含 `serving.cpp` 的纯请求、参数契约，`prologue_graph` 只需它”；`L34` 仅提及 `E/core/contracts/{expression,serving}.*` 改为具型读写和请求读取。
  - 然而实仓 `src/engine/core/contracts/serving.hpp:12` 直接 `#include <nlohmann/json.hpp>`，并在 `L52–61` 定义了：
    ```cpp
    struct ServingAction {
        TaskIdentity task;
        std::string name;
        nlohmann::json condition;
        Parameters parameters;
        nlohmann::json work;
        nlohmann::json outputs;
    };
    ```
  - 该结构被至少 6 个归属 Stage 3 的未迁移头文件/源文件直接包含：`core/serving/control.hpp:21,24`、`core/serving/action_graphs.hpp:21`、`core/serving/session.cpp:30`、`core/serving/execution_inputs.hpp:40`、`core/serving/service_times.hpp:38–39`、`adapters/sglang/actions.hpp:23`。
  - `plan-codex.md` 既未将 `ServingAction` 迁出 `core/contracts/serving.hpp`，也未定义其无 `nlohmann` 替代类型。按原规划落地，`prologue_contracts` 将立刻编译失败，或被迫把 `nlohmann_json` 留在 `contracts/` 公共头中违背蓝图 §3.1 `L623` 硬红线。
- **修正要求**：将 `ServingAction` 明确迁出 `core/contracts/serving.hpp` 至 `src/engine/core/serving/action.hpp`（Stage 3 随 `serving/` 净室化一并重构），使 `core/contracts/serving.hpp` 100% 脱离 `nlohmann::json`。

---

### C-02（P0 · 规格自相矛盾）：`context_def` / `context_ref` 缺少代际与退休协议，无法实现蓝图 §3.1 `L627` 与自身测试表 `L553` 的“失效引用”拒绝

- **锚点**：`plan-codex.md:271, 382, 553` vs [`global-blueprint.md:627`](../../global-blueprint.md#L627)
- **问题实证**：
  - 蓝图 §3.1 `L627` 明确规定：“执行 trace 使用先声明后引用的 `context_def{id,value}` 和 `context_ref{id}`，**有界代际及寿命**。Stage 1 同批改写 `src/python/prologue/verification/engine.py:81–89` 的上下文字典读者，拒绝未定义、重定义和**失效引用**”。
  - 但 `plan-codex.md:271, 382` 定义 `context_def` 仅有 `{id, value}`，且整张轨迹记录表（`L379–396`）**既没有 `generation` 代际字段，也没有 `context_retire` / `context_expire` 退休记录或容量窗口淘汰语义**。
  - 结果在其自身 `stage1_graph_trace` 负向表（`L553`）中要求测试 `"context 前向或失效引用"` 时，协议层面根本不存在任何合法事件能让一个已声明的 `context_def` 过期失效！
- **修正要求**：在 `context_def` 中明确代际字段 `{"kind":"context_def","id":i64,"generation":i64,"value":...}` 并增设显式退休记录 `{"kind":"context_retire","generation":i64}`（回收所有 `def.generation <= generation` 的表项）；双端（C++ `ContextTable` 与 Python `TraceReader`/`ContextValues`）统一拒绝未定义、重复 `id` 定义、退休后失效引用及旧 `context_value`/裸整数槽。

---

### C-03（P0 · 违反单代格式红线 + 漏列 12+ Python 生产端）：凭空改写 `Expression` 线格式为 `{literal/parameter/operation, args}`，直接制造双轨并炸毁 `validate_source`

- **锚点**：`plan-codex.md:267` vs [`global-blueprint.md:623, 625`](../../global-blueprint.md#L625) 及实仓 12+ 个 Python 文件
- **问题实证**：
  - 蓝图 §3.1 `L625` 仅要求 `Expression` 采用受检 `int64` 算术并返回 `Diagnostic`，**从未要求更改 `Expression` 的 JSON 线表示**（仓库现有统一表示为 `int | str | [op, arg1, ...]`）。
  - `plan-codex.md:267` 却自行发明新格式：“表达式公开编码用明确 `literal`、`parameter`、`operation` tag 及 `args`… **尚在线模板表达式语法从具型 `Expression` 在模板私有 TU 编解码**”。
  - **两项硬反例**：
    1. **直接制造两套公开格式**：同一制品链内 `CoarseGraph`/`NativeObservation` 用 tag 对象，而 `templates.json` 保留旧 S-expression 数组，公然违背蓝图 `L623`“禁止维护两个公开 schema”。
    2. **大量未迁上游与比较端直接崩溃**：实仓中以下 11 个 Python 文件全部直接产出 `["floor_div", ...]` / `["mul", ...]` 形式表达式，且**均未列入 `plan-codex.md` 的 §1.2 修改清单**：
       - `src/python/prologue/integrations/frameworks/sglang/observation/serving.py:272, 310, 330`
       - `src/python/prologue/integrations/frameworks/sglang/observation/model.py:205, 209`
       - `src/python/prologue/integrations/frameworks/sglang/observation/kv_scopes.py:292`
       - `src/python/prologue/integrations/frameworks/sglang/observation/experts.py:68`
       - `src/python/prologue/integrations/frameworks/sglang/observation/call_ports.py:134, 209`
       - `src/python/prologue/integrations/frameworks/sglang/observation/communications.py:225–340`
       - `src/python/prologue/integrations/runtimes/pytorch/capture.py:102, 120, 148`
       - `src/python/prologue/integrations/platforms/ascend/analysis/{trace.py:91, call_ports.py:167, spans.py:70,77}`
       - 此外，`src/python/prologue/verification/core/actions.py:26–46, 129, 234` 直接拿 `raw["scopes"]`（旧 S-expression）与 `graph["scopes"]` 用同一 `expression_key()` 比对——若 `graph` 换了 tag 对象而 `raw` 未换，`validate_source()` 必 100% 误报差异！
- **修正要求**：在 Stage 1 **保持 `Expression` 现有闭合 S-expression 线表示**（`i64 | string | [op, arg...]`，由严格 `JsonView` 校验类型、operator 白名单、arity 与受检 `i64` 算术，零双轨、零破坏全仓 12+ 上游）。

---

### C-04（P0 · 破坏 `execute` CLI 契约 + 提前引入 Stage 3 Trace 改名却漏切上游导致双形状崩溃）

- **锚点**：`plan-codex.md:371, 377–396` vs [`src/engine/tools/commands.cpp:121–160`](../../../src/engine/tools/commands.cpp#L121)、[`src/python/prologue/verification/core/state_lifetime.py:199, 321, 335`](../../../src/python/prologue/verification/core/state_lifetime.py#L199)、[`src/python/prologue/integrations/frameworks/sglang/observation/resource_history.py:268`](../../../src/python/prologue/integrations/frameworks/sglang/observation/resource_history.py#L268)
- **问题实证**：
  1. **`execute` 契约字段被写丢（`plan-codex.md:371`）**：当前 `commands.cpp:121–160` 中 `prologue execute <coarse> <given-timing.json> <execution>` 严格依赖 `initial_inputs == "ready"`（`L138`）与可选 `boundaries: [{event, begin_ns, end_ns}]`（`L128–135`）。`plan-codex.md:371` 将 v2 写成仅 `{schema_version, work:[{work_id, service_ns}]}` 且允许 `service_ns: null`，却漏掉 `boundaries` 与 `initial_inputs`——当 `service_ns` 为 `null` 进入 `GraphTiming::conditioned()`（`timing.cpp:42–43`）时，无边界条件必然直接抛 `unknown work has no explicit or causal completion bound`！
  2. **越界修改 Stage 3 轨迹格式且漏切 `binding.ranges` 源端（`plan-codex.md:396`）**：`plan-codex.md:396` 将 trace 的 `binding.ranges` 从三元数组 `[page, begin, end]` 改为对象 `{page, begin, end}`；然而 `verification/core/state_lifetime.py:199, 321, 335` 用同一段解包代码 `for page, first, last in binding["ranges"]` 同时消费原生 `resource_history` 与预测 `trace`！实仓中产出 `binding["ranges"]` 为列表的 `src/python/prologue/integrations/frameworks/sglang/observation/resource_history.py:268` 与 `verification/core/state.py:67`、`verification/core/resource_effects.py:126,143,145` 并未被同步切为对象（`resource_history.py` 甚至不在 `plan-codex.md` 清单中！），导致 `StateLifetimes` 瞬间出现原生数组 vs 预测字典双形状崩溃。
- **修正要求**：
  - `execute` 的 `given-timing.json` 必须保留 `initial_inputs: "ready"` 与 `boundaries`（允许按 `event` 指定 `begin_ns`/`end_ns`）；
  - 严守蓝图 `§3.1 L627` 与 `§7.5 L963` 的阶段划分：Stage 1 仅升级 trace 的 `context_def`/`context_retire`/`context_ref` 与内嵌的新 `CoarseGraph`/`ActionLayout` 语义；其余 `execution.jsonl` 帧结构（`header`/`event_def`/`event_bindings`/`services`/`binding.ranges`）留归 Stage 3 随 `serving/` + `tools/` 净室化一次性切换，不在 Stage 1 无故破坏 20+ 个未轮到的验证消费点。

---

### C-05（P0 · 必现运行期崩溃的 2 处漏网调用点）：包 A 漏切 `sampling.py:68`（必炸 `TypeError`）；包 C 漏切 `production.py:95`（必炸 `ENOENT`）

- **锚点**：
  1. `plan-codex.md:40–43, 241` vs [`src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py:9, 68`](../../../src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py#L68)
  2. `plan-codex.md:74, 544` vs [`src/python/prologue/host/acquisition/production.py:94–96`](../../../src/python/prologue/host/acquisition/production.py#L94)
- **问题实证**：
  1. `plan-codex.md:241` 规定 Python `content_id(value, *, domain: DigestDomain)` **无默认域**，但 §1.1 包 A 清单（`L40–43`）漏列了 `src/python/prologue/integrations/frameworks/sglang/acquisition/sampling.py:9, 68`：
     ```python
     queries = sorted((self.points[point] for point in requested), key=content_id)
     ```
     一旦 `content_id` 取消默认域，执行到 `sampling.py:68` 将直接抛出 `TypeError: content_id() missing 1 required keyword-only argument: 'domain'`！同时 `plan-codex.md:241` 漏未给出 `release.py:200`、`templates.py:49,72`、`prediction.py:50,52,54`、`source_cache.py:56,64,70,94`、`sampling.py:68` 的逐一确定域表，易致对同一 `domain` 对象在不同文件混用 `shared` 与 `build-step` 引起查库失配。
  2. `plan-codex.md:74, 544` 列出了 `production.py:206–259` 的容器内路径，却漏掉了 **`src/python/prologue/host/acquisition/production.py:94–96`**：
     ```python
     if self.arguments.product == "templates":
         templates = [f"/production/work/{rank}-templates.json" for rank in self.ranks]
         write_json(draft / "inputs/templates.json", templates)
     ```
     在移除 `modeling` 容器、`link-templates` 改由本机 `NativeEngineRunner` 直接执行后，若未把 `L95` 改为真实宿主机路径 `[str(self.output / f"work/{rank}-templates.json") for rank in self.ranks]`，`prologue link-templates` 读入 `inputs/templates.json` 必报 `ENOENT`！
- **修正要求**：在 `spec.md` 中补全 `sampling.py:68`、全仓 `content_id` 逐调用点精确域映射表，以及 `production.py:95` 宿主机路径修复（并在 `stage1_native_runner` 实测 `link-templates` 路径）。

---

## 二、P1 高风险架构与工程问题（附带复杂度 / 防御缺陷 / 离线阻塞）

### C-06（P1 · 包 C 附带复杂度与真实 Linux 陷阱）：`/proc/self/fd/<fd>` 执行漏 FD、隐式回退旧 `build/coarse-graph/prologue`、未针对本地离线缓存镜像解耦 `scipy`/`sympy`/`ruff`

- **锚点**：`plan-codex.md:462–467, 489–503, 539–540`
- **问题实证**：
  1. **`/proc/self/fd/<fd>` 执行陷阱（`L540`）**：Python `subprocess.Popen(["/proc/self/fd/<fd>", ...], pass_fds=(fd,))` 会显式清除 `FD_CLOEXEC`，导致打开的二进制文件描述符**永久泄漏进子进程 `prologue` 的整个生命周期**（包括长驻 `serve`），同时日志中 `argv[0]` 变成无可读性的 `/proc/self/fd/7`，且在部分容器/安全策略下受阻。`plan-codex.md:540` 自身亦承认“单靠 FD 无法防止已具写权限的同 inode 更新”——可见该技巧既无真实防篡改收益，又平添 FD 泄漏与兼容性风险。正确做法是：受控只读路径 + 执行前 `file_sha256` 校验 + 结合不可变制品根权限与收据审计。
  2. **隐式路径回退违背显式输入原则（`L539`）**：`EngineRunner.resolve()` 默认回退 `build/coarse-graph/prologue`，在 Stage 1 新建构建目录（如 `/build/prologue` 或 `build/stage1`）时极易静默调用历史旧二进制，违背 `docs/design/development.md:41`“程序仅消费显式输入”的红线。应要求显式 `--binary`（或显式 `PROLOGUE_BINARY`），拒绝隐式扫工作树回退。
  3. **静态链接未实证导致过度规划 + 无网缓存镜像脱节（`L462–467, 489–503`）**：
     - 经在 `prologue-modeling:ubuntu24.04` 内实证，现有本地镜像（GCC `13.3.0`）已预装 `libc.a`（5.2 MB）与 `libstdc++.a`（6.9 MB），`g++ -std=c++23 -O2 -static -pthread` 编译 `<expected>` + `<thread>` + `<mutex>` + `<filesystem>` + `AF_UNIX` 一次性 `EXIT=0` 产出 `AArch64` `ABI 3.7.0` 全静态 ELF（0 `PT_INTERP` / 0 `DT_NEEDED`），100% 兼容 openEuler 22.03 内核 `5.10.0`。因此 Stage 1 可直接锚定 `-static` 为唯一交付路径，无需在本阶段搭建 `glibc 2.34 sysroot` 体系。
     - 更关键的是：现有缓存 `prologue-modeling:ubuntu24.04` 仅内置 Python `3.12.3` 标准库，**尚未安装 `scipy`/`sympy`/`ruff`**，而 Step 3 要求 `--network none`。`plan-codex.md:467` 要求离线重建含 `Ruff/SciPy/SymPy` 的三层镜像却未说明无离线 wheelhouse 时如何跑通 Stage 1。`spec.md` 必须明确：`Dockerfile` 同步升级供离线镜像构建；同时 Stage 1 三套确定性 CTest 与 `self-check` 在无网现有 `prologue-modeling:ubuntu24.04` 内**仅依赖 C++23 与 Python 3.12 标准库**即可全绿，Ruff 支持通过 `--ruff` 接入宿主机 `/root/.local/bin/ruff` 或重建后的镜像内 `ruff`。

---

### C-07（P1 · 生产热路径 1100-bit 大整数过度设计 + `coarsen` API 防御纵深不足 + Stage 1 越界扩面）

- **锚点**：`plan-codex.md:238, 275, 346, 367, 432–441`
- **问题实证**：
  1. **C++ 生产热路径自研 1100-bit 多 limb 大整数（`L238`）**：要精确处理 `5e-324`（`2^-1074`）与 `10^324` 的跨界缩放，需要约 18 个 `uint64_t` limb 及手写多精度乘/整除/取余，在每次格式化 `double` 时循环 `n=1..17` 验算，既显著增加缺陷面又拖累高频摘要性能。GCC 13 `std::to_chars(..., double)`（Ryu）与仓内 `third_party/yyjson/yyjson.c:7369`（Schubfach）均已是形式化证明的最短往返 ties-to-even 算法——生产热路径直接使用其 `(C, e)` 经规则 2（`[-0x1p63, +0x1p63)` 精确整数）与规则 4（`-4 <= s < 16`）转写即可；1..17 位精确有理数扫描（Python 标准库 `fractions.Fraction`）作为 **CTest 独立数学预言机** 对拍固定种子与全部边界，才是复杂度与可靠性双优解。
  2. **`coarsen` API 安全边界与证据缺失（`L346, 367, 432–441`）**：
     - `coarsen(Projection, const ProtectedCuts&)` 将必保切点集 `ProtectedCuts` 设计为由调用方外部传入，若调用方误传空集合即可绕过端口/wait/状态访问/F05 出边保护！必须改为 `GraphCoarsening` 在内部强制从已验证原始 DAG 完备推导必保切点集 `P_mandatory`，外部参数仅允许单调**追加** `extra_protected_cuts`（满足 `P_mandatory ⊆ P'` 只会细化而绝不放宽）。
     - `ProjectionEvidence.work_origins`（`L367`）未显式记录 `coarsening_rule` 与合并后的 `repeat_count` 校验字段；且 `L432–441` 向量表漏列了蓝图 §3.4 第 5 组必测向量中的“两 `dequeue` 间零载荷 `Order` 空隙”。
  3. **越界侵入 Stage 2/4 采集端导致改动面无谓膨胀（`L57–62, 275`）**：`plan-codex.md:275` 要求在 Stage 1 就于 `SG/observation/worker_layout.py:176` 裁剪 `hf_config.to_dict()` 并联动修改 60+ 个 Stage 2/4 采集与验证模块（`SG/observation/*`、`AS/analysis/*`、`AS/host/*`、`AS/reference/*`），却又遗漏了 12+ 个同层文件（见 C-03/C-04）。Stage 1 应严格按蓝图 §7.5 `L962–964` 收敛在 `contracts/`、`graph/`、受影响的 `ActionLayout`/上下文/图读者与本机 Runner，避免抢跑 Stage 2（SGLang 合同）与 Stage 4（探针/采集）。

---

## 三、P2 细部补正

1. **`plan-codex.md:239` 规则 4 的多余条件**：原文写“当 `-4 <= s < 16` 且展开不会变成一个越界整数 token，展开定点”。实际上 `s < 16` 蕴含 `|x| < 10^16 < 2^54 << 2^63`，该区间内绝不可能出现越界整数 token；真正易错的是 **Rule 2（`[-0x1p63, +0x1p63)` 精确整数）必须在 Rule 4 之前执行**，保证 `1e16` 输出 `10000000000000000` 而 `+9.223372036854776e18`（`= +2^63`）输出科学计数。
2. **`plan-codex.md:81` 文档范围**：`docs/design/{architecture,engineering_constraints,templates,verification,user_contract}.md` 与 `docs/workflow.md` 中大部分内容归属 Stage 2–6 契约；Stage 1 应聚焦更新 `README.md` 与 `docs/design/development.md` 中工具链构建、便携 ELF、去除 `--modeling-image` 与 `self-check` 段落，避免把尚未交付的 Stage 2–6 语义提前写进设计文档。

---

## 四、对 `plan-codex.md` 值得合入最终 `spec.md` 的优质设计

为便于 `coordinator` 仲裁汇总出最优 `stages/stage-01/spec.md`，建议吸纳 `plan-codex.md` 的以下 6 项扎实设计：

1. **`ctest --show-only=json-v1` 注册防假绿检查**（`L566`）：比解析 `ctest -N` 文本输出更稳健、可机器审计。
2. **`pyproject.toml` 补齐 `verification` 可选依赖**（`L88`）：提前按蓝图 §7.1 `L921` 写入 `[project.optional-dependencies] verification = ["scipy", "sympy"]`。
3. **补全 `example/coarse_graph/acceptance.py:215` 与 `benchmark_speedup.py:348–350, 465–476`**（`L43, 80, 544`）：精准抓出示例脚本中隐蔽的 `content_id` 与直调 `docker run ... /app/prologue`。
4. **独立 `tests/stage1/check_elf.py` 符号审计脚本**（`L92, 503`）：在 `LC_ALL=C` 下机器化验证 `readelf -h -l -d -V` 四组输出并落盘审计 JSON。
5. **可复用的 `visible_reachability(graph, span<NamedBoundary>)`**（`L411`）：在 Stage 1 `graph/` 内即提供全四向（`in->in`/`in->out`/`out->in`/`out->out`）边界可达内核，直接服务 `ActionLayout`/粗化验证与 Stage 2 `InterfaceId`。
6. **`./prologue --version-json` 轻量制品握手**（`L505, 540`）：为 `NativeEngineRunner` 提供结构化 ABI/构建/契约指纹核对（保留常规路径 + 哈希校验，摒弃 `/proc/self/fd` 方案）。
