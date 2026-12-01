# Stage 1 权威执行契约（Approved Step Spec）：`contracts/`、`graph/` 与本机便携 Release Runner 全量重构

> **签发者**：`coordinator`（基于 `#49` `plan-gemini.md`/`critique-by-gemini.md` 与 `#50` `plan-codex.md`/`critique-by-codex.md` 双核质询终局仲裁）  
> **权威基线**：`refactor/clean-architecture` @ `f296662` + [`docs/multi-agent-worflow-20261130/global-blueprint.md`](../../global-blueprint.md)（v2.1）  
> **交付要求**：完成 Stage 1 全量代码重构、删旧与同批调用链迁移，通过无网络工具链容器零警告 Release 编译、三大确定性 CTest（`<2s` C++ / `<5s` Stage 1 套件）、`/root/.local/bin/ruff` 静态检查、无环无 Torch 顶层导入核验及宿主机 openEuler 22.03 裸机静态 ELF 实测，落盘 `stages/stage-01/build-receipt.md`。  
> **红线约束**：严禁触碰 `.personal/`、`docs/note.md`、`docs/windows/`、`data/`；严禁执行 `git commit` / `git push`；`0` NPU 卡秒；`PYTHONDONTWRITEBYTECODE=1` 保持源码树洁净。

---

## 一、双核分歧终局裁决（`builder-codex` 必须严格执行的 12 条权威定案）

### 包 A：编译图、严格 `yyjson` Codec、Canonical Digest v2、C++23 SHA-256 与受检 `int64` 算术

1. **CMake 分层目标与头文件 100% 净室隔离（合入 C-01 + F01 + F02）**
   - 保留现有 `prologue_core` 目标承接尚未轮到净室化的 `templates/`、`serving/`、`performance/` 源文件；新建独立静态库目标 **`prologue_contracts`**（仅私链仓内静态 `yyjson`）与 **`prologue_graph`**（仅链接 `prologue_contracts`），**彻底移除 `find_package(OpenSSL)` 与 `OpenSSL::Crypto` 链接**，保留 `service_model.cpp` 的 `-ffp-contract=off` 及全部目标 `-Wall -Wextra -Wpedantic -Wconversion -Wshadow` 零警告要求。
   - **迁出 `ServingAction`（C-01）**：将 `src/engine/core/contracts/serving.hpp:52–61` 中含 `nlohmann::json` 字段的遗留 `ServingAction` 迁入 `src/engine/core/serving/action.hpp`（供 Stage 3 消费），使 `contracts/` 与 `graph/` 公共头文件 **0 处 `#include <nlohmann/`**（通过独立净室头编译单测与预处理器 `-H` include 清单双重核验；遗留 `nlohmann` 转换桥仅限未迁移模块私有 `.cpp`/私有头使用）。
   - **声明顺序与异常边界（F01）**：先完整定义 `ErrorCode`、`Diagnostic{code, pointer, detail}` 与 `Result<T> = std::expected<T, Diagnostic>`，再声明依赖它们的函数；仅在已证无分配/无抛出路径标 `noexcept`；在 `tools/main.cpp`、`serving` 与 `prologue_local_graphs` 最外层统一捕获遗留异常转结构化诊断，失败路径严禁部分提交领域状态。

2. **防悬垂借用生命周期、有界严格编解码与普通传输 vs 摘要投影分离（合入 F03 + F04 + F05 + C-07.1 + P2-1）**
   - **封死临时 `expected::operator->` 悬垂借用（F03）**：禁止在 `JsonDocument` 上暴露可被 `parse(s)->root()` 绕过的成员取根方法；采用只接受具名左值 owner 的静态/自由入口 `root_view(const JsonDocument&)` 并显式 `= delete` 右值重载 `root_view(JsonDocument&&) = delete`（编译负测须同时拦截 `root_view(JsonDocument{...})` 与临时 `Result<JsonDocument>` 取根；修复 `commands.cpp:47,170,198,298` 与 `local_graphs.cpp:75,103` 等临时取根调用）。
   - **有界严格读写（F04, SI-01）**：对 JSON 文档与 JSONL 单行实施读入字节上限、嵌套深度上限与节点/键上限；使用 `YYJSON_READ_NUMBER_AS_RAW` 保留原始数值 token，逐对象按显式解码长度检查内嵌 `NUL` 与重复键；Python `src/python/prologue/common/io.py` 同步通过 `object_pairs_hook` 查重并拒绝内嵌 `NUL`、`parse_constant` 拒绝 `NaN`/`Infinity`，确保 `2^53 + 1`（`9007199254740993`）精确保持 `int64` 而不静默退化为 `9007199254740992.0`，并将 Prologue 自产 JSON 读写入口（含 `common/cost.py`、`verification/engine.py`、`verification/core/source.py`、`verification/structure/local_graphs.py`、`host/acquisition/fitting.py`）接入严格解码。
   - **普通 Wire 序列化与 Canonical Digest v2 投影分离（F05, C-07.1, P2-1）**：
     - 普通 JSON/trace writer 保留 schema 所需的整数 vs 浮点类型区分及 `-0.0`（对齐 `execution_trace.cpp:20–39`）；
     - **Canonical Digest v2** 专用于内容摘要投影：UTF-8 原生字节、排序唯一键、**先执行 Rule 2（`[-0x1p63, +0x1p63)` 精确整数值及 `±0.0` 归约为十进制整数/`0`）**，再对剩余有限非整数 `double` 采用 `std::to_chars(..., chars_format::scientific)` / `yyjson` Schubfach 最短无损往返系数按 `[-4, 16)` 规则展开定点或科学计数（生产热路径不手写 1100-bit 多精度大整数；CTest 使用 Python `fractions.Fraction` 半偶精确有理数区间作为独立数学预言机对拍固定种子与 `±0.0`、`1.0`、`1e16`、`+2^63`、`2^53+1`、`5e-324`、`1e-999`、`DBL_MAX` 等全部边界）。

3. **自包含 C++23 SHA-256、全仓 `content_id` 精确域锁死与写一次原子发布（合入 C-05.1 + F06 + F07）**
   - `Sha256` 累加前受检比特长度上限 `floor(UINT64_MAX / 8)`，锁死单次 `finalize()` 状态机（重复 `update`/`finalize` 返回错误或禁止），通过 NIST `0 / 3("abc") / 55 / 56 / 63 / 64 / 65` 字节及多分块测试向量。
   - **冻结 `DigestDomain` 枚举并零遗漏迁移全仓每一处 `content_id` 调用点（C-05.1, F06）**：覆盖 `release.py:60,83,200`、`templates.py:49,72`、`prediction.py:50,52,54`、`source_cache.py:56,64,70,94`、**`sglang/acquisition/sampling.py:9,68`**、**`example/coarse_graph/{acceptance.py:215, benchmark_speedup.py:96,284, benchmark_stage2.py:37}`** 及 C++ 端对应消费者（确保同一语义对象在生产端与消费端使用完全一致的域前缀，不公开允许绕过 codec 的未校验预编码哈希入口）；锁死蓝图 5 组模板域向量与 637 字节 `"prologue.release.v2:"` 黄金 SHA-256 `67b7ff7a400d02ad320cd9b281115ca63e37b073e97bb0b7d9ae7958284152ae`（拒绝 `"prologue.manifest.v2:"` `bf4a0f93...`、额外字段、事后回边与 `capture_ids` 不一致）。
   - **写一次原子发布（F07）**：同目录独占临时文件全量写盘、校验、文件 `fsync` 后 `link` 原子发布并 `fsync` 父目录；`EEXIST` 仅接受同父目录下非符号链接（`O_NOFOLLOW` 普通文件）且字节完全一致的幂等重放，符号链接或内容不一致一律报冲突错误。

---

### 包 B：闭合具型图契约、无损粗化（Ruling 1 + `repeat_count`）、`ActionLayout` 与全链消费者闭合

4. **保持 `Expression` S-expression 单一公开格式，禁止未解析 JSON 字符串冒充具型结构（合入 C-03 + C-07.3 + F08）**
   - **严禁发明第二套 `Expression` 公开格式（C-03）**：`Expression` 保持全仓统一的闭合 S-expression 线表示 `i64 | string | [op, arg...]`，在 `contracts/expression.*` 内完全改用 `yyjson` 严格校验类型、算子白名单、元数及受检 `int64` 求值（零双轨、零冲击 Stage 2/4 的 12+ Python 采集生产端与 `verification/core/actions.py`）。
   - **消除 `canonical_*_utf8` 裸字符串透传且不越界重写 60+ 采集模块（调和 F08 与 C-07.3）**：在 `contracts/` 定义闭合代数 `StructuredValue`（`null | bool | int64_t | double | std::string | Array | SortedObject`，经严格 `yyjson` 解码校验、无 `nlohmann::json`、无未解析 UTF-8 文本黑盒），配合 `graph/` 具名结构字段承载当前阶段尚未收窄的框架环境/工作属性，供 `adapters/sglang/{templates,workers}.cpp` 具型读取（将 `worker_layout.py` 与 `sglang_contract.json` / `PrimitiveSignature` 的框架层收窄严格留在 Stage 2/4/5）。

5. **显式拓扑投影、内部强制 `ProtectedCuts` 与 Ruling 1 无损粗化 + `repeat_count >= 1` 单乘守恒（合入 C-07.2 + F09 + F10 + F11）**
   - **显式身份与证据旁表（F09）**：`NativeObservation`、`CoarseGraph` 与 `ProjectionEvidence` 校验显式唯一身份与引用完整性后再计算拓扑序映射稠密内部索引；串行资源通道仅由工作与显式 `Order` 恢复链序，其余带类型边全量参与 DAG 校验与切点保护；`ProjectionEvidence` 逐 `WorkId` 记录 `{span, begin, end}` 原生区间、粗化规则标签、`repeat_count` 与可独立复核的释放证书，逐事件记录完整原生锚点。
   - **内部强制推导 `P_mandatory` 与 Ruling 1 两类无损闭合（C-07.2, F10）**：`GraphCoarsening` 在内部从已验证 DAG 强制完备推导必保切点集 `P_mandatory`（端口、等待、`rendezvous`、KV/Slot 访问、跨作用域/跨动作边端点及内部顶点上的所有非消去语义边——封死同邻居集误删内部 `State` 边漏洞；外部参数仅允许单调追加 `extra_protected_cuts`）；**驱动 `dequeue` 间的零载荷 `Order` 空隙强制作为硬断段保留为零成本边**；规则 1 仅限普通 `Host` 线程连续封闭工作，规则 2 仅限同 `Stream` 经观测提交源/命令接受/wait 快照证明**同一有效释放（或零延迟无二次释放连续交接）**的合格设备 kernel；任何无证异步段（`15 ns vs 12 ns`、`F04` `121 ns vs 102 ns`、`F05`）一律保留原始原子 `GraphWork`。
   - **`GraphWork` 原子化与 `repeat_count >= 1` 全链路单乘守恒（F11）**：彻底删除 `parts`、`parts_ns` 与 `secondary_coarsening`（注意勿误删 Python `attention.py:57,115` 采样局部切口变量）；`GraphWork` 持有单一完整具型工作声明与受检 `int64_t repeat_count >= 1`（默认 `1`，`< 1` 硬拒）；端到端单一物理原语查价一次，独立计价同完整工作点闭合先求单原语已舍入整数 `ns` 再经 `checked_mul(repeat_count, unit_ns)` **精确乘一次**，完整贯穿 `WorkCosts::timing`、`WorkCosts::evaluate`（`cost-points`）、标量 `given_work_ns` 与模板库读写实例化往返（`library`/`production`/`instance`），而 `execute` 整项给定时长与 trace 已聚合 `work_ns` 直接消费不二次重复相乘！

6. **具名 `ActionLayout`、四向可见边界可达与有界代际 `context_def` / `context_retire` / `context_ref` 全链闭合（合入 C-02 + C-04 + F12 + F13 + F14）**
   - **`ActionLayout` 与四向边界可达（F12）**：废除第 5 槽位置多态，具名编码候选动作归属 `(ActionId, ActionKind)`、由声明者生产的 `state_slots` `(owner_scope, state_domain, slot_name)`（接收端严格校验访问种类与读写权限，严禁静默合成缺失槽声明！）及具名 `event_bindings[{event_slot, event_id}]`；在 `graph/` 提供可复用的全可见边界四向有向可达闭包 `visible_reachability`（覆盖 `in->out`、`out->out`、`in->in`、`out->in`，对齐 `templates/interface.cpp:32–61`），实测叶 A（`i->a->b`）vs 叶 B（`i->a, i->b`）异摘要及父层 `b->a` 拒 A 纳 B。
   - **保留 `execute` 完整输入并收敛 Stage 1 Trace 改动面（C-02, C-04, F13）**：
     - `prologue execute` 的 `given-timing.json` 完整保留 `initial_inputs: "ready"` 与可选 `boundaries`；
     - Stage 1 升级 `execution_trace.cpp` 与 Python `verification/engine.py:81–89` 的有界代际上下文字典协议：`{"kind":"context_def","id":i64,"generation":i64,"value":...}`、`{"kind":"context_retire","generation":i64}`（仅在记录边界、确认下一条记录全部引用可同时驻留活跃窗口后再推进退休，单档 `id` 单调不复用）与 schema 指定槽位的 `{"context_ref":i64}`，双端严格拒绝未定义、重复定义、已退休失效引用、裸整数及缺唯一 `end` 的截断流；**不越界改动 `binding.ranges` 等归属 Stage 3 的其余 trace 负载形状**（保护 `state_lifetime.py` 与 `resource_history.py` 单形状一致）。
   - **Python 与 C++ 活跃消费者零断链闭合（F14）**：同批更新全部活跃图/布局/证据/轨迹读端（C++ `templates/`、`serving/`、`performance/`、`adapters/`、`tools/`；Python `common/cost.py`、`host/libraries/templates.py`、`host/acquisition/production.py`、`sglang/acquisition/readback.py`、`ascend/reference/{recording,work_evidence}.py`、`verification/engine.py`、`verification/core/source*`、`verification/structure/*`、仍在线至 Stage 4 的 `verification/fixed/*` 及 `example/*`），并用真实 C++ 产图/布局/模板/trace -> Python 生成 `execution-inputs` -> 真实 C++ `prologue serve --execution-inputs` 经 CPU Unix socket peer 跑通端到端往返验证！

---

### 包 C：离线构建工具链、双 `-static` 便携 ELF 与统一 `NativeEngineRunner`

7. **重定界离线工具链镜像并默认 `-static` 实建双 AArch64 ELF（合入 C-06.3 + F15 + P2-2）**
   - 更新 `docker/images/modeling/Dockerfile` 为纯离线构建/CPU 验证工具链定义（从 `docker/compose/inference.yml` 移除第 3 运行服务，或仅留显式 build profile；根 `pyproject.toml` 补齐 `[project.optional-dependencies] verification = ["scipy", "sympy"]`；同步更新 `README.md` 与 `docs/design/development.md` Stage 1 相关段落，不提前改写 Stage 2–6 设计文档）。
   - 在现有本地镜像 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`，GCC `13.3.0`，`libc.a` + `libstdc++.a`）中默认以 **`-static -pthread` 同时构建 `prologue` 与 `prologue_local_graphs` 两份 Release ELF**，并为二者提供 `--version-json` 输出构建/ABI/契约身份；
   - 使用独立脚本在 `LC_ALL=C` 下对两份最终 ELF 执行 `readelf -h -l -d -V` 审计（确认 `AArch64`、无 `PT_INTERP`、无 `DT_NEEDED`、零 `OpenSSL`/`libstdc++.so`/`libgcc_s.so`），并在 **openEuler 22.03 宿主机裸机**校验同一 SHA-256 后实跑 `project`、`action-layouts`、`prologue_local_graphs actions|expand` 及真实 CPU `AF_UNIX` `serve` smoke！

8. **无 FD 泄漏的防替换 `NativeEngineRunner`、宿主机路径修复与进程组回收（合入 C-05.2 + C-06.1/2 + F16 + F17）**
   - **全链清除每步 `ModelingCommand` / `ModelingProcess`、`--modeling-image`、直接 `docker run ... /app/prologue`（含 `benchmark_speedup.py:348–350,465–476`）及冗余二进制复制**，统一收归单一显式配置的 `NativeEngineRunner`（要求显式 `--binary` / `PROLOGUE_BINARY` 或构建收据清单，禁止隐式回退旧 `build/coarse-graph/prologue`）。
   - **消除验哈希窗口且绝不向子进程泄漏 FD（调和 C-06.1 与 F16）**：禁止使用 `pass_fds` 清除 `FD_CLOEXEC` 的 `/proc/self/fd/<fd>` 启动方式；改为以 `O_RDONLY | O_NOFOLLOW | O_CLOEXEC` 打开校验普通文件摘要与 `(st_dev, st_ino)`，并在作业受控只读运行位点硬链接/锁定同一不可变 inode 后以可读路径 `execve`（兼顾零路径掉包窗口、零子进程 FD 泄漏与清晰 `argv[0]`），同时核对 `--version-json` 指纹。
   - **完整承接现役调用面与 `link-templates` 内嵌路径修复（C-05.2, F16, F17）**：Runner 完整支持全部单次文件命令、UDS `serve`、有界 stdio `serve-batch`（支撑 `prediction.py` 至 Stage 3）及 `prologue_local_graphs actions|expand`（支撑至 Stage 6）；**修复 `src/python/prologue/host/acquisition/production.py:94–96` 将 `inputs/templates.json` 内嵌路径改为真实宿主机路径**并经真实 `link-templates` 验收；本机子进程一律启用独立进程组 `start_new_session=True`，超时按 `killpg(SIGTERM) -> grace -> killpg(SIGKILL) -> wait` 完整回收子孙进程，剩余运行容器（`sglang`/`control`）统一改为 `--kill-after=5s --signal=TERM` 且父截止覆盖完整宽限。

---

### CTest 架构与 `<2s` / `<5s` 确定性门控

9. **三大必过 CTest 与 `prologue-cli self-check` 统一门（合入 F18 + F19 + C-06.3）**
   - 在 CMake `BUILD_TESTING` 下注册且必须包含唯一命名的三套确定性测试（通过 `ctest --show-only=json-v1` 机器校验防零例假绿）：
     1. **`stage1_codec_digest`**：覆盖头文件净室隔离与借用悬垂编译负测、NIST SHA-256 与边界长度、`SI-01` 重复键/内嵌 NUL/越界整数/`2^53+1`/下溢拒绝、普通 wire vs Canonical Digest v2 分离、Python `Fraction` 独立有理数预言机对拍、5 组模板向量与 637B `"prologue.release.v2:"` 正负向量、同目录写一次原子发布与 symlink 拒绝；
     2. **`stage1_graph_trace`**：覆盖显式拓扑置换同构、内部强制 `P_mandatory`、Ruling 1 九组粗化与 `repeat_count` 单乘守恒向量（同释 `12ns`、`10+10=20ns`、异步 `15/12ns`、`F04` `121/102ns`、`F05`、两 `dequeue` 零成本 `Order` 硬断段、同邻居异 `State` 边保护、`2 * INT64_MAX` 溢出拒绝、异点分立）、具名 `ActionLayout` 缺槽/越权拒绝、四向可见边界可达（叶 A/B + 父边 `b->a` 拒环）、有界代际 `context_def`/`context_retire`/`context_ref` 正负例，以及 **真实 C++ 产图/布局/模板/trace -> Python 生成 `execution-inputs` -> 真实 C++ `serve` CPU UDS 端到端往返**；
     3. **`stage1_native_runner`**：覆盖 `readelf -h -l -d -V` 双静态 ELF 机器审计、`--version-json`/摘要失配/symlink 掉包拒绝、子进程零泄漏 FD 校验、真实 `project`/`action-layouts`/`link-templates`（含 `production.py:95` 内嵌宿主路径）/有界 `serve-batch`/`prologue_local_graphs actions|expand`，以及可配置短宽限（如 `0.15s`）顽固进程组 `SIGTERM -> SIGKILL -> reap` 实测。
   - **严格预算与收据分账（F18）**：在已构建 Release 上，C++ 确定性测试实测 `< 2.0s`、三套全量确定性门（`prologue-cli self-check --build-dir <dir>`）实测 `< 5.0s`（仅依赖 C++23 与无网 `prologue-modeling:ubuntu24.04` 内置 Python 3.12 标准库即可全绿）；另单独执行并记入 `stages/stage-01/build-receipt.md`：① 生产默认 `5.0s` 宽限顽固进程组实测；② openEuler 22.03 宿主机裸机双静态 ELF SHA 核对与 `project`/`action-layouts`/`local_graphs`/`serve` smoke；③ 宿主机 `/root/.local/bin/ruff check` 全绿、Python 导入无环及 `prologue.{common,host,verification}` 无顶层 Torch/设备 SDK 导入实测。

---

## 二、Round-1 三方审查后的权威补充裁决（`rulings-r1.md`）

经 `#60` `stages/stage-01/review-debate.md` 三方实机对抗审计，`coordinator` 已签发补充裁决书 [`stages/stage-01/rulings-r1.md`](./rulings-r1.md)，锁定 `BR-01..BR-06` 边界并要求一次性闭环全部 `MF-01..MF-09` 及同批 `SI-01..SI-08`、`NH-01`（含 C++ `quoted()` 小写 `\u00xx` 控制字符对齐、两趟粗化严禁半截 span 混入 `repeat_count` + `SourceEvidence` 独立拒收、`GraphContents`/`ActionBoundaries` 比对 `repeat_count`、全链受检 `i64` 保真 `overflow`、稀疏外部事件 ID 与不可比端口稳定拓扑平局、封闭 schema 拒绝 `parts`/`parts_ns` 与未引用坏计数、剩余容器完整 `5s` 宽限与 `control` 必等待、`ActionLayout` 独立 `state_slots` 权限校验、双端 `DigestDomain::manifest` 必填 `"kind"`、按 `tool` 绑定 Runner 收据及逐头净室 `-fsyntax-only -H` 审计）。

---

## 三、Round-2 复审后的外科补丁定案（`rulings-r2.md`）

经 `#69` `stages/stage-01/review-debate-r2.md` 二轮复审（5/9 项 `MF` 与便携双静态 ELF 已全票闭环），`coordinator` 签发 [`stages/stage-01/rulings-r2.md`](./rulings-r2.md) 锁定最后 4+1 处外科补丁：① `MF-02` 采纳 2/3 多数双端移除跨 span 重复中的无 `work_point` Host 豁免（缺声明保持 `repeat_count = 1`），`SourceEvidence` 在合成已删坐标前拦截命中保留坐标的内部接缝，双端统一按 `canonical_utf8` 比较 `work_point`；② `MF-05` Python 建立 `scope_by_id`/`resource_by_id`、C++ `action-layouts` 顶层还原外部 scope ID、同级子作用域按无 wire-ID 依赖语义键排序；③ `MF-07` 新增 `OwnedContainers.running()` 确保 `attach` 提前退出（如 `rc=125`）时仍走满 `5s+2s` `stop()` 宽限；④ `MF-08` 支持最近外层 `owner_action_slot` 归属并显式切分/结构化拒绝单根重叠子候选动作防双重计工；⑤ 顺手合入 `SI-02` `WNOWAIT` 滞后 reap 组长。

---

## 四、Round-3 终审后的极简微补丁收口（`rulings-r3.md`）

经 `#77` `stages/stage-01/review-debate-r3.md` 复核（7/9 项 `MF` 已全票闭环），`coordinator` 签发 [`stages/stage-01/rulings-r3.md`](./rulings-r3.md) 授权 ~25 LOC 收口：① `MF-05` Python `GraphContents.paths()` 补齐对齐 `snapshot()` 的无 wire-ID 局部比较键，C++ `action_layout()` 排序键纳入去 `owner_scope` 的规范 `state_slots` 与 `state_accesses` 起止端点配对；② `MF-07` `OwnedContainers.stop()` 检查 `returncode != 0` 与 `running()`（有界重试一次后抛 `RuntimeError`，严格保留外层 `finally: close()` 防孤儿）；③ `SI-02` `native.py` 宽限循环补 `try/finally` 与 `waitpid` `ChildProcessError` 容错。
