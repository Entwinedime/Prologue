# Phase 4：C++23 仿真引擎全核心收口闭包

**代码闭包（Closure C）**：`src/engine/core/{contracts,templates,serving}/` + `src/engine/{adapters,tools}/` + `CMakeLists.txt` / `src/engine/CMakeLists.txt`（全闭包 76 个文件 / 约 10,751 行；加上 Phase 2–3 后即达成 **100% C++ 源码完整梳理**）

---

## 一、问题背景与为什么走这一步

经过 Phase 2（`core/performance/`）与 Phase 3（`core/graph/` + `src/probes/`），C++ 侧还剩下最核心的模板编译、在线仿真会话、资源/时间线执行器、SGLang 引擎适配器与 CLI 工具这 76 个文件。此前源码审计暴露出本闭包的四大核心痛点：

1. **离线编译期元数据与在线运行期执行图混装**：`CoarseGraph` 里有 7 个纯编译期模板字段（常量表、父子参数映射、逐行拆分、行打包、持久缓存声明、分支守卫、符号形状规则）在整个在线仿真层引用次数全为 0，却在每次在线动作实例化时反复构造携带；每层嵌套 Scope 还在层层复制同一份配置参数与整块裸 JSON；
2. **`nlohmann::json` 深度渗入核心与异常滥用**：基线统计 C++ 核心出现超过千次 JSON 引用与字符串键 `.at("...")` 查找、近五百处 `throw` 将业务缺口、外部输入错与内部逻辑违约混为一谈，且对同仓 Python 产出的内部文件反复执行二次防御检查；
3. **缺少低开销的全缺口批量收集能力**：预测引擎目前遇首个性能缺口即中止，无法一次扫描整条目标流的全部缺口供上层批量补采；同时残留若干引擎会话边界缺陷；
4. **原生探针尚未纳入统一构建视野**：顶层构建配置未接管 `src/probes/`，导致探针变更长期缺乏自动编译与 sanitizer 守门。

本阶段集中把整座 C++23 仿真引擎彻底梳理干净，一次性完成 **100% C++ 代码的架构解耦、现代化升级、去防御清理与能力补齐**。

---

## 二、核心架构与双重改造逻辑

### 1. 剥离“编译期模板图”与“运行期执行图”（根治执行结构冗杂）
- **厘清两个生命周期**：
  - *离线编译期（`core/templates/`）*：负责从原生观测构建、链接、补充和参数化模板，持有分支守卫、符号形状、常量映射、行打包等编译期规则；
  - *在线运行期（`core/serving/`）*：每次动作实例化只需产出极度精干的执行骨架——**轨道资源、事件与因果边、同步锚点（流等待/会合/信号/跨动作存储绑定）、KV/Slot 物理状态冲突、以及粗化后带干净语义特征的计费工作块**。
- **消除嵌套重复抄写**：不再把整块模型配置大 JSON 和不变的系统容量参数在 7 层嵌套 Scope 里层层复制，大幅减轻热路径内存分配与拷贝开销。

### 2. 补齐引擎能力与修复边界缺陷
- **低开销全缺口批量收集（`--collect-gaps`）**：在引擎预测入口新增一次性全缺口扫描模式，遇到缺失性能模型时仅记录精简的缺口原语与特征摘要（绝不做整图深拷贝），继续推进或收集完整缺口清单，为 Phase 6 宿主批量补采奠定引擎底座。
- **引擎边界缺陷与历史旁路清理**：修复实测条件字段缺失、控制会话异常重置等已核实缺陷；审视仅服务于历史旧验证轨的旁路接口（如不必要的固定图逐事件对齐负担），能收敛则收敛、能删则删。

### 3. 全闭包 C++23 现代化、去防御与构建收口（76 个文件无遗漏）
- **核心头文件彻底零 JSON**：将剩余 `core/contracts/`、`core/templates/`、`core/serving/` 中的 JSON 序列化/反序列化全部收拢到独立边缘 I/O 模块，核心领域头文件只表达纯净 C++23 类型。
- **现代 C++23 惯用法落地（严格兼容 GCC 13.3 / libstdc++）**：
  - 优先值语义、标准容器、强类型枚举与 `std::span` / `std::string_view` 非拥有视图；
  - 小闭集多态改用 `std::variant` + `std::visit` 靠编译器穷举消除运行时防御分支；
  - 热路径消除字符串键动态查找，改用紧凑索引或枚举映射；
  - 错误语义彻底三分：预期业务结果（缺口、匹配失败等）用 `std::expected` / `std::optional` 返回，外部 CLI / 用户文件错误在边界清晰退出，同仓内部逻辑违约直接 fail-fast。
- **彻底清理兄弟猜忌防御**：保留外部输入（如 CLI 参数、用户提供的独立任务文件）的一次性边界校验；果断删掉 `core/contracts/`、`core/templates/`、`core/serving/` 与 `adapters/` 之间对同仓上游产物的重复字段存在性、重复排序/唯一性与二次范围检查。
- **构建体系收口**：整理 `CMakeLists.txt` 与 `src/engine/CMakeLists.txt`，在保持严格警告选项的基础上把 `src/probes/` 接入常规编译校验（条件化处理纯 CPU 容器下的 SDK 依赖，确保自有探针逻辑常年可编可扫），并支持便捷的 ASan/UBSan 构建验证。

---

## 三、关键风险、误区与应对思路

- **风险 1：拆分编译期与运行期图结构导致模板实例化语义偏移**
  - *应对*：保持单一因果语义与 KV/Slot 资源账本行为不变，每次调整结构后立即在多拓扑仿真与 Phase 1 真实长流标尺上做结果一致性对照。
- **风险 2：误用 GCC 13.3 尚不支持的 C++23/26 特性**
  - *应对*：严格遵循 `modern-cpp` 技能基线（不使用 `std::print`、`std::flat_map`、deducing `this` 及 C++26 特性），每批改动在 `prologue-modeling:ubuntu24.04` 真实编译通过且零警告。
- **风险 3：过度合并或拆分导致 `core/serving/` 可读性倒退**
  - *应对*：遵循深模块原则——合并毫无信息隐藏价值的薄转发壳，同时保持 `controller`、`execution`、`resources` 三大内聚职责边界清晰平直。

---

## 四、期望达成的逻辑效果与阶段交接

- **期望达成的逻辑效果**：
  - **全仓 100% C++ 代码（`src/engine/` + `src/probes/`）彻底现代化收官**：核心领域头文件零 JSON 渗透、在线执行图轻薄无编译期包袱、内部重复防御大幅清零、编译与 ASan/UBSan 全绿；
  - 在线动作实例化内存占用与仿真吞吐进一步改善，长流（百级请求）运行更加轻快；
  - 引擎侧 `--collect-gaps` 轻量全缺口扫描就绪，等待上层宿主工作流对接。
- **交接给 Phase 5**：
  - 交付彻底清朗、稳定、快速的 C++23 仿真核心与清晰的跨语言边界契约；
  - Phase 5 与 Phase 6 随后逐闭包完成全部 Python 代码的现代化、瘦身与彻底去防御。

---

## 五、施行前探索

起草 `phase4/plan.md` 前，重点核查以下具体源码锚点：

- **编译期 vs 运行期字段审计复核**：沿 [core/templates/](../../../../src/engine/core/templates)（15 文件 / 3,375 行，特别是 `instance.cpp`、`library.cpp`、`production.cpp`、`selection.cpp`）与 [core/serving/](../../../../src/engine/core/serving)（25 文件 / 4,195 行，特别是 `session.cpp`、`service_times.cpp`、`execution/timeline.cpp`、`execution/dependencies.cpp`、`execution/communication.cpp`、`controller/native.cpp`、`resources/kv_pool.cpp`）核对每个字段的真实读写点，锁定精确拆分层级。
- **核心边界与重复防御清理清单**：核查 [core/contracts/serving.cpp](../../../../src/engine/core/contracts/serving.cpp)（与 Python `workload.py` 的双端重复校验）、[core/contracts/json_io.cpp](../../../../src/engine/core/contracts/json_io.cpp)、[core/serving/execution_inputs.cpp:L188](../../../../src/engine/core/serving/execution_inputs.cpp#L188)（`measured_timing` 边界及是否需要为旧固定图保留）、[adapters/sglang/](../../../../src/engine/adapters/sglang)（1,124 行）与 [tools/](../../../../src/engine/tools)（1,145 行命令分发与 `--collect-gaps` 入口）。
- **构建与头文件检查**：统计当前剩余包含 `nlohmann/json.hpp` 的全部头文件清单，规划由底向上的迁移顺序，并检查 [CMakeLists.txt](../../../../CMakeLists.txt) 与 [src/engine/CMakeLists.txt](../../../../src/engine/CMakeLists.txt) 接入 `src/probes/` 语法/sanitizer 检查的最简方式。
