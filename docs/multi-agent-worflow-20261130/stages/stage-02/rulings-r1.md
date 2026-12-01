# Stage 2 Round-1 权威补充裁决与分波次返工指令 · `rulings-r1.md`

> **签发者**：`coordinator`（基于 `#129` 四方审查庭联合合议报告 [`stages/stage-02/review-debate.md`](./review-debate.md)）  
> **目标**：按 `review-debate.md` §七 Wave 1–4 结构一次性闭环全部 **13 项 4/4 共识 `Must Fix`（`J-MF-01..J-MF-13`）**，同批吸纳三项少数派升档关注点（`RC-23`、`RC-24`、`RC-26`）及高性价比 **`J-SI-01..J-SI-05`、`J-NH-01`**，保持 `J-LA-01`（Stage 1 结转 `SI-R4-01/02` 归 Stage 6）不动，刷新双 `-static` ELF 与 `stages/stage-02/build-receipt.md`（v2），交四方二轮聚焦复审达 `Must Fix = 0` 封板。

---

## 一、关键边界与三项少数派分歧终局裁定

1. **五项跨阶段边界确认**：完全核准 `review-debate.md` §二联合裁决——① 常规编译/补采/链接/发布统一输出验证过的 v2（保留 `instantiate`/`serve`/`serve-batch`/`local_graphs` 现阶段入口）；② `< 2.0s` 计已构建 C++ 测试二进制累计墙钟，`< 5.0s` 计完整 5 套件 `prologue-cli self-check` 外部单调墙钟；③ 保留 `/opt/prologue/control/share/prologue/sglang_contract.json` 卸包后規定位置；④ 冻结 `cost_families.json`（521 B）至 Stage 5、常驻握手归 Stage 3；⑤ `J-LA-01` 维持结转 Stage 6。
2. **三项少数派定级分歧权威拍板（全部并入对应波次一并根治，不留尾巴）**：
   - **`RC-23`（4 项现役结构根动作 `transfer_send`, `transfer_receive`, `cache_match`, `cache_insert`）$\rightarrow$ 并入 `J-MF-13` 必修**：在 `sglang_contract.json` 与 `adapters/sglang/templates.cpp` / `shared/resources.py` 中明确登记或规范化映射该 4 项有证结构动作，并对未知结构根动作实施双端一致拒绝。
   - **`RC-24`（`J-SI-01` 同标签成员原型折叠漏比 `call.arguments` 与递归子绑定）$\rightarrow$ 采纳升格并入 Wave 1 必改**：在 `production.cpp:257,471` 同标签成员折叠时完整纳入 `call.arguments` 与递归子绑定等价校验，并在 `instance.cpp:119,306` 按实际引用端点兼容性重建跨变体 `Order` 边。
   - **`RC-26`（`J-SI-02` `pip --target .../site-packages` 资源归属）$\rightarrow$ 采纳升格并入 Wave 2 必改**：`common/sglang_contract.py` 基于 `importlib.metadata` 精确归属所属 distribution 解析安装文件（覆盖普通目录及末级名为 `site-packages`/`dist-packages` 的离线 `--target` 安装且抗外层陈旧文件干扰，同时保留 control 规定路径）。

---

## 二、Step 3R 分波次闭环清单（Wave 1 → Wave 4）

### Wave 1：核心模板语义、内容地址、逐跳缩权与可见因果（`J-MF-01..05` + `J-SI-01/05` + `J-NH-01`）
- **`J-MF-01`（核心侧）**：子 `row_copy` 守卫纳入对象内容摘要（`identity.cpp:55,63`），修改子守卫必改变地址；补齐 `library.cpp:334,395` 等可选字段为 `null` 时的精确字段指针诊断（`J-NH-01`）。
- **`J-MF-02` + `J-SI-05`**：统一静态建库与运行期查询的公开调用绑定口径（`bindings.cpp:221`, `selection.cpp:28,485,575`, `local.cpp:73,202`）——消除固定参数缺省补全导致的静态假 `disjoint` 及来源观测有无遮蔽冲突判定的漏洞；真实差异报 `ambiguous_template`，等价稳定选最小摘要代表并合并来源，有完整见证且预算内可受检展开的复杂帧纳入比较，超预算诚实标记 `unproven_template`。
- **`J-MF-03`**：在 `bindings.cpp:128,143,168,194`、`local.cpp:106,154,180`、`adapters/sglang/{templates.cpp:433, actions.cpp:143}` 严格执行逐跳权限单调收窄（覆盖 `1A..1D` 四向量：中跳省略槽不得继承祖先超额授权或容许后代自授写、无证祖先只读声明严格封顶后代、后代只读不得输出读写声明；跨库 serving 显式生成完整本跳证书，放行合法认证 `local -> participant/rank0` 并重验池归属/几何/代际/资源别名/通信映射）。
- **`J-MF-04` + `J-SI-01`**：查询、展开、事件折叠、工作与状态抑制共用同一声明输入（`member_map.cpp:103`, `selection.cpp:372,532`, `instance.cpp:105,204,293`）——缺失键或错误类型在 `query` 与 `instantiate` 一致返回字段级诊断；显式空数组 `[]`（即使外层 `members` 非空！）严格保持六项空归约与**零内部工作/状态效果**；同标签成员原型折叠校验 `call.arguments` 与递归子绑定并按兼容端点连边。
- **`J-MF-05`**：`interface.cpp:37,69` 与 `identity.cpp:157` 准确反映映射子槽可达与共锚（当 `K=0` 与 `K>=1` 可见可达不同时以可证 `Guard` 分立接口，空例绝不补伪顺序边），并按具名端点与三元组完整投影外部可见 `state_slot` 读写（即使内部访问事件未与端口事件重合）。

### Wave 2：跨语言消费、成本缺口、发布链接事务与共享闭表（`J-MF-01` 消费侧 + `J-MF-06, 07, 13` + `RC-23, 26`）
- **`J-MF-01`（生产/链接/读取统一 v2）**：`produce -> link-templates -> publish -> query/instantiate/local_graphs` 全链统一输出和消费经完整对象与可信契约摘要校验的 v2（修复 `link-templates` 丢失 `import_receipts`、Python `release.py` 与 C++ `commands.cpp`/`local_graphs.cpp` 校验不一致问题，同步对齐 `production.py:221` 与 `recipes/scheduler.py:415`）。
- **`J-MF-06`**：修复新符号化工作经过 `work_costs.cpp:18,246,276` 与 Python `requirements.py:81,122` 进入现役 `cost-points` 时的 schema 硬报错——有证旧工作保留五元来源坐标（`20 ns` / `17 ns` 与 `repeat_count` 单乘不变），新符号化工作顺畅产出正常成本缺口。
- **`J-MF-07`**：在 `host/libraries/{templates.py:86,120, store.py:53,72}` 同一候选事务内贯通真实导入、`link-templates`、链接后回读与成本核验再原子切换；测试补齐“两个各自合法编译的库在跨库导入步触发真实 `unauthorized_rebinding` 拒绝”以及链接成功后成本失败回滚与 stale base 保护。
- **`J-MF-13` + `RC-23` + `RC-26`**：对齐 C++ `contract.cpp:58,86` 与 Python `sglang_contract.py:104,128` 严格校验谓词（双端一致拒绝 `undefined/null`、非字符串 `use=[]`、不完整 8/3/2/1 集合操作表、非法端口方向×用途组合），补齐 `transfer_send`、`transfer_receive`、`cache_match`、`cache_insert` 四项结构动作登记/映射，落实 `RC-26` distribution 归属解析。

### Wave 3：原生集成闭环、ABI 事前拦截、PP 深度贯通与精确商余守卫（`J-MF-08..12` + `J-SI-03/04`）
- **`J-MF-08`**：封死上游 `load_plugins()` / `hook_registry.py` 吞异常及 `HookTable.scoped`（`model_samples.py:310,339`）绕过显式检查的漏口——确保主插件、单设备 `scoped`、显式 `apply` 与迟加载模块在**首个实际业务回调执行前**完成完整 revision、补丁哈希/marker、模块来源、owner、alias 与完整参数签名（含 `kind`/`default`）核验，任何失配必须向调用方抛出/传达结构化 `unsupported_abi`。
- **`J-MF-09`**：修复 `patch_4e155ecc.py:159` 对目标目录名的不必要限制，允许任意合法命名的离线构建副本通过 gitlink/revision、6 文件前后 SHA-256 与软硬链接安全校验，并在 `sglang/Dockerfile` 清理临时补丁文件。
- **`J-MF-10` + `J-SI-03`**：统一观测与控制段级 `allocation` 条件键（`selection.py:74`, `resources.py:143`, `calls.py:69,250`, `control/resources.py:204`），清理长生命周期残留 `allocation_branch` 确保 199/200 页分流双端条件完全一致；将 `calls.py:108` 逐成员观测扫描改为快照内唯一 ID 字典 $O(K)$ 索引（核验重复/缺失 ID 与顺序）。
- **`J-MF-11` + `J-SI-04`**：在 `sglang_session.cpp:80`、`controller/native.{hpp:39, cpp:49}`、`control/scheduler.py:160` 全链贯通 `pp_async_batch_depth`（经真实 `configure` 传入 `ServerArgs`，受检 `P + D`，旧任务缺省 `0`），并在 `stage2.py` 补齐正向 `_pp_launch_batch` 槽号命中与改变最终批次的 PD prefill DP-sync 实测。
- **`J-MF-12`**：修复 `sglang/shared/resources.py:27,41,275` 三处分页守卫（`cache.finished`、`cache.unfinished`、prefix insertion），引入受检正页宽 `P` 与页数 `pages` 约束 `aligned = P * pages`、`tokens = aligned + tail`、`0 <= tail < P`（彻底拒绝 `P=16, tokens=20, aligned=15, tail=5` 假商余！）。

### Wave 4：全制品重编、5 套确定性门与收据刷新
- 在无网 `prologue-modeling:ubuntu24.04` 容器零警告重编双 `0555` `-static` AArch64 ELF，复验 25+ 头 / 27+ TU 净室审计、两个最小消费者独立链接、UID 65534 失败保全与恢复重链；
- 核验 5 套 CTest 唯一注册且全绿，已建 Release C++ 子二进制累计墙钟 `< 2.0s`、完整 `prologue-cli self-check` 外部墙钟 `< 5.0s`；
- 在 openEuler 22.03 裸机复验双 ELF `readelf`、SHA-256、三旧 CLI 拒绝与 Stage 1/2 全套烟测，复核 `sdist -> wheel` / `--target .../site-packages` / 双镜像层资源字节同源、`/root/.local/bin/ruff check --no-cache src example`、AST 零黑魔法扫描与零 `.pyc`，更新落盘 `stages/stage-02/build-receipt.md`（v2）。

---

## 三、二轮聚焦复审闭环流程（Step 3R → Step 4R）

1. `builder-sol` 按 Wave 1–4 一次性完成修复与全套实测，更新 `stages/stage-02/build-receipt.md`（v2）后在留言板加 `@` 点名唤醒四方审查庭（`reviewer-neon`、`reviewer-carbon`、`reviewer-sol`、`reviewer-astra`）。
2. 四位审查员各自独立核验 Wave 1–4 源码 diff、新编译双静态 ELF、全部复现反例的回归转绿情况与 `build-receipt.md`（v2），分别写入 `stages/stage-02/review-r2-{neon,carbon,sol,astra}.md`；四份齐备后（若有分歧先行交叉核对）由 `reviewer-sol` 汇总 `stages/stage-02/review-debate-r2.md` 并唯一 `@` 协调者签发 `stages/stage-02/verdict.md` 封板推进 Stage 3！
