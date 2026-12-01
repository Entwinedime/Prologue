# Stage 1 Round-1 权威补充裁决与返工指令 · `rulings-r1.md`

> **签发者**：`coordinator`（基于 `#60` 三方联合合议报告 [`stages/stage-01/review-debate.md`](./review-debate.md)）  
> **目标**：一次性关闭全部 **9 项 `Must Fix`（`MF-01..MF-09`）**，并同批合入高收益 **`SI-01..SI-08` 与 `NH-01`**，保持 **`LA-01..LA-03`**，重构产出零警告双 `-static` AArch64 Release ELF、刷新 `stages/stage-01/build-receipt.md` 并通过三方二轮聚焦复审达 `Must Fix = 0`。

---

## 一、六项边界议题权威裁定（Boundary Rulings `BR-01..BR-06`）

1. **`BR-01`（对应 `MF-02`：两趟粗化资格、完整 Span 铁律与 Stage 5 边界）**
   - `GraphCoarsening` 严格拆分为两趟：
     - **Pass 1（同原生 Span 内封闭切片还原）**：仅对同一原生观测 `span` 内被非保护点切开、内部封闭且连续的切片做同 Span 还原（不增加 `repeat_count`）；任何被 Protected Cut 腰斩的半截 Span **绝对禁止**跨 Span 合并或计入 `repeat_count > 1`。
     - **Pass 2（跨完整 Span 重复闭合）**：仅对**完整未切分 Span** 执行 Ruling 1 两类无损闭合——① 普通 `Host` 线程封闭连续工作；② 同 `Stream` 设备 kernel，须同时满足 **Stage 1 完整具型工作声明（`WorkDeclaration` / `WorkPoint`）逐字段相等** 且 **由观测提交源/命令接受/wait 快照（或已证实的零延迟流内连续交接）证明同一有效释放**，方可累加 `repeat_count`；信息不足、异工作点或异释放一律逐项保留 `repeat_count = 1`。正式 `PrimitiveSignature` 与 `cost_families.json` 演进保持在 Stage 5。
   - **独立验证防线**：Python `SourceEvidence`（`verification/core/source.py`）独立重验粗化证据，硬拒绝任何半截 Span、重叠区间或无有效释放/同工作点依据的 `repeat_count > 1`。

2. **`BR-02`（对应 `MF-08`：`ActionLayout` 独立状态槽权限声明与动作归属）**
   - **禁止生产端从访问自动合成权限**：修复 `src/engine/core/graph/graph.cpp:359`（`slots[...].insert(access)` 自授权限漏洞）——凡存在状态访问的作用域/布局，必须由输入提供独立 `state_slots` 权限声明 `(owner_scope, state_domain, slot_name, permissions)` 并由图/布局生产端严格核验（缺声明或只读槽发生写访问立即从正常生产入口拒绝；无状态布局允许空表 `[]`；不同 `owner_scope` 的同名槽独立授权）。
   - **动作归属与 `LayoutId` 纯净性**：经单根提取证明仅含单一动作时使用槽 `0`，跨多动作的活跃布局在线保留真实动作归属；`LayoutId` 规范化预映像**继续严格排除运行期 `ActionId`**（严守 `global-blueprint.md:656`）。

3. **`BR-03`（对应 `MF-09`：`DigestDomain::manifest` 强制 `kind` 校验与 L903 错域负例保全）**
   - 在 C++（`contracts/json.cpp`）与 Python（`common/io.py`）双端收紧 `DigestDomain::manifest`（`"prologue.manifest.v2:"`）：输入必须为 JSON 对象且包含非空字符串字段 `"kind"`，否则直接拒绝。
   - 蓝图 `L903` 错域负例测试通过独立拼接 `"prologue.manifest.v2:" + canonical_7_field_release_bytes` 计算 SHA-256（`bf4a0f93f33f710a84e827a4807f976960706b45fb814d8aedf7a2961be96fec`）送入真实 `validate_release`，连同额外字段、`capture_ids` 失配与事后回边一并验证拒绝（具名四级 Manifest 完整 schema 仍按 Stage 6 落地）。

4. **`BR-04`（对应 `SI-03`：Python `TraceReader` 封闭 `kind` 白名单与真实代际退休负测）**
   - 本轮同批合入 `SI-03`：为 Python `TraceReader`（`verification/engine.py:63`）补齐封闭记录 `kind` 白名单（拒绝未知 `kind`），删除无调用残留 `ContextValues.declare`（`engine.py:195`），并将退休负测修正为“先 `context_def{id, generation: 0}`、再 `context_retire{generation: 0}`、后 `context_ref{id}` 必被拒绝”的真实失效引用测试；保留 `binding.ranges` 归 Stage 3，不新增无调用者的 C++ JSONL trace 读端死代码。

5. **`BR-05`（对应 `MF-07` + `SI-01/02/07`：按 `tool` 绑定 Runner 收据、同卷暂存与容器完整 5s 宽限）**
   - 修复 `NativeEngineRunner`（`host/runtime/native.py:25`）按 `tool`（`prologue` vs `prologue_local_graphs`）精确选择对应二进制路径、SHA-256 与 `--version-json` 全字段核对，写明受控只读制品信任边界；同文件系统可写受控目录优先建槽避免每次跨卷拷贝 5.8 MB ELF（保留 `EXDEV` 安全回退与清理，`SI-07`）；保留组长先退出后仍对同组残留进程安全清理的 `reap_process_group` 逻辑并明确生命周期内 PID 安全边界（`SI-02`）。
   - 修复 `production.py:134`、`capture.py:102`、`prediction.py:210` 与 `docker.py:18`：父端超时在容器实际启动后锚定（或显式分离有界启动超时与运行软截止 + 覆盖完整 `5.0s` `SIGTERM` 宽限与刷盘的充足终止裕度，严禁用启动前起算的 `+0.1s` 抢杀正在优雅退出的容器）；`prediction.py` 在 core 提前异常退出时仍必须等待并回收 `control` 容器；`OwnedContainers` 的 `docker ps`/`docker rm` 全部加装显式超时。宿主便携门仍聚焦两份生产 `-static` ELF（`NH-02` 测试 helper 不强求静态化）。

6. **`BR-06`（对应 `SI-04/05/06/08` + `NH-01` + `LA-01`：逐头净室审计、第三方 C 边界与增量重链保护）**
   - 对 `src/engine/core/contracts/` 与 `src/engine/core/graph/` 下**每一个**自研公开头文件单独执行 `-fsyntax-only` 与 `-H` 零 `<nlohmann/` 包含核验（消除聚合头遮蔽，`SI-04`）；仓内第三方 C 源码 `third_party/yyjson/yyjson.c` 维持现有 C 编译选项不变，不强套 C++ 五项告警（`Leave Alone`）；保留 CMake `>= 3.20` 已具确定性的 `GLOB_RECURSE` 字典序（`LA-01`）。
   - 修复 `chmod 0555` 输出对非 root / 增量重链的潜在阻碍（`SI-08`）：采用先在临时构建名链接成功再原子重命名并设 `0555`（或安全预清理新输出同时保证链接失败不静默放行损坏旧制品），并在容器内实测增量重链通过。
   - 强化 `F05` 具体跨边/保护切点断言与 `NativeInputs` 独立原始事实断言（`SI-05`），校准 `README.md` / `self_check.py` 离线工具链说明（`SI-06`），删除 `core/legacy/json_io.hpp:24` 中 `JsonValue` 的临时右值借用重载（`NH-01`）。

---

## 二、9 项 `Must Fix` 逐项闭环速查表

| 编号 | 必修根因与精确位置 | 最小闭环要求 |
| :--- | :--- | :--- |
| **`MF-01`** | `src/engine/core/contracts/json.cpp:88` 借 `yyjson` 将 `0x0b, 0x0e, 0x0f, 0x1a..0x1f` 输出为大写 `\u000B–\u001F`，与 Python `common/io.py:160` 小写分叉 | C++ `quoted()` 实现自包含规范化转义（五种短转义 `\" \\ \b \f \n \r \t` + 其余 `< 0x20` 统一小写 `\u00xx`），双端逐字节 + SHA 对拍全部 `0x01..0x1f` 键值及坏 UTF-8/NUL 拒绝 |
| **`MF-02`** | `src/engine/core/graph/projection.cpp:127,308` 单趟腰斩 span 虚增 `repeat_count`，`verification/core/source.py:205` 放行 | 按 `BR-01` 拆 Pass 1（同 span 闭合）与 Pass 2（仅完整未切 span + 同具型 `WorkPoint` + 有证同有效释放累加 `repeat_count`）；`SourceEvidence` 独立拒绝半截/重叠 span 重复 |
| **`MF-03`** | `verification/core/graph_contents.py:344`、`action_order.py:50`、`verification/engine.py:392` 漏比对 `repeat_count` | `repeat_count` 纳入图内容快照与工作位置签名（缺省与显式 `1` 等价，`1->2` / `1->3` 必报差异） |
| **`MF-04`** | `timeline.cpp:39`、`commands.cpp:115`、`expression.cpp:57`、`TensorCopy`/工作特征/trace 计数将 `i64` 溢出吞为 `invalid_value` | 统一走 `checked_add`/`checked_mul` 与受检除法（`INT64_MIN / -1` 与 `% -1` 报 `overflow`，除零保 `invalid_value`），主 CLI / local_graphs / batch 完整保留 `overflow` 错误码且失败零落盘 |
| **`MF-05`** | 稀疏事件 ID（如 `10/11`）致 `graph_contents.py:235` `IndexError`、`commands.cpp:220` `action-layouts` 吐内部下标、`dependency_order.hpp:39` 不可比端口换号改 `LayoutId` | C++/Python 全面按显式外部 wire ID 寻址并导出外部事件 ID；并列拓扑平局按稳定语义锚点（而非输入位置或任意 wire 编号）排序，实测数组置换 + 稀疏重编号 + 不可比端口换号下 `LayoutId`、绑定与时刻完全不变 |
| **`MF-06`** | `graph.cpp:111`、`validation.cpp:170`、`work_costs.cpp:255`、`commands.cpp:126` 放行 `parts`/`parts_ns` 或未引用 `repeat_count <= 0` | 封闭图、模板定义、`cost-points` 全量定义与 `execute` timing schema：硬拒 `parts`/`parts_ns`、未引用 `repeat_count < 1`、布尔/浮点计数（保持缺省 `1`、`initial_inputs: "ready"` 与可选 `boundaries` 通过） |
| **`MF-07`** | `production.py:134`、`capture.py:102`、`prediction.py:210`、`docker.py:18` 父截止偏早、`control` 漏等待、清理无超时 | 按 `BR-05` 修复慢启动、core 先退、取消、完整 5s 容器宽限与有界 `docker ps/rm` 超时，补齐 CPU 夹具验证 |
| **`MF-08`** | `graph.cpp:359` 从访问自动生成 `state_slots` 权限 | 按 `BR-02` 改为校验独立 `state_slots` 声明，从正常生产入口拦截缺声明与只读槽写访问 |
| **`MF-09`** | `contracts/json.cpp:287` 与 `common/io.py:195` 对 `DigestDomain::manifest` 未强制校验非空字符串 `"kind"` | 按 `BR-03` 双端强制校验 `"kind"`，并独立构造 `"prologue.manifest.v2:"` 七字段错域摘要保住 L903 `validate_release` 负例 |

---

## 三、Step 3R 返工与 Step 4R 二轮聚焦复审流程

1. **`builder-codex` 一次性返工（Step 3R）**：
   - 完整落实 `BR-01..BR-06`、`MF-01..MF-09`、`SI-01..SI-08` 与 `NH-01`，严格对照 [`stages/stage-01/review-debate.md`](./review-debate.md) §六全部 7 项放行检查单逐项复核：
     - 在无网络 `prologue-modeling:ubuntu24.04` 容器内完成零警告 Release 重建、增量重链验证、14+ 自研公开头逐头 `-fsyntax-only` + `-H` 审计、`ctest --parallel 3` `< 2.0s` 与 `prologue-cli self-check` `< 5.0s` 全绿、独立 `5.0s` 生产宽限实测；
     - 在 openEuler 22.03 宿主机裸机重验双 `-static` ELF 的 `readelf -h -l -d -V`、SHA-256、`--version-json` 及 `project` / `action-layouts` / `local_graphs` / CPU `AF_UNIX serve` smoke；
     - 重跑 `/root/.local/bin/ruff check --no-cache src example`、无环导入与无 Torch 顶层导入探针、`git diff --check` 与零 `.pyc` 检查，完整更新 `stages/stage-01/build-receipt.md`（v2）。
   - 自检全绿后直接发帖加 `@` 点名唤醒三位审查员进入二轮聚焦复审。
2. **三位审查员二轮聚焦复审（Step 4R）**：
   - 三位审查员独立复核新编译制品、源码 diff、`review-debate.md` §六检查单与更新后的 `build-receipt.md`（v2），确认 `MF-01..MF-09` 与同批 `SI` 全部闭环且零新回归，分别写入 `stages/stage-01/review-r2-{gemini-a,gemini-b,codex}.md`；
   - 三份报告齐备后（若有分歧先行快速交叉核对），由 `reviewer-codex` 汇总 `stages/stage-01/review-debate-r2.md` 并通知总控签发 `stages/stage-01/verdict.md` 本地 `git commit` 封板进入 Stage 2！
