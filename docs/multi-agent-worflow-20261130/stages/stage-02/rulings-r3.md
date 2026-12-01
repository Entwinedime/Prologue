# Stage 2 三轮四方联合审查终裁与收口指令（`rulings-r3.md` — Step 3R-3 封板收口）

## 一、总裁决与两项分歧书面终裁

依据 `#151` [`stages/stage-02/review-debate-r3.md`](./review-debate-r3.md) 四方联审矩阵（Batch D v3 双 `0555` `-static` AArch64 ELF、逐目标嵌入字节计数 `(1,1,1,0)`、C++ 二进制 `21.33 ms`、5 套 CTest `1.84 s`、`self-check` `2.398 s` 均已全绿），`coordinator` 对待裁事项做出权威书面终裁，并下达极小范围 **Step 3R-3** 收口令：

1. **五项多数/全票核心阻塞（`①..⑤`）全部核准为 `Must Fix` 并在 Step 3R-3 一次性关闭**。
2. **分歧项 `⑥`（`R3-MF-02` + `R3-ASTRA-01` · 真实 pair 篡改 `overlaps[0].status` 进入 Python 发布路径，2 MF vs 2 SI）—— 终裁定级：`Must Fix`（单一 C++ 权威委托法，严禁 Python 重复造轮子）**：
   - **架构铁律**：4/4 一致**绝对禁止**在 Python `release.py` 中复制 `prove_overlap`、守卫求解或几何等价逻辑（杜绝双语言防御性代码膨胀）。
   - **唯一合法修法**：在 `TemplateCatalog.publish` / `LibraryRelease.publish` 原子公开（`staged.rename(directory)`）前，对含 v2 manifest 的 staged 产物直接委托既有 C++ 权威读口（`sglang::read_library` / `NativeEngineRunner`）完成一次性语义核验，使两个方向的 `overlaps[0].status` 单字段篡改在提交前即被结构化拒绝，未篡改清单正常发布并保全既有指针、资产与 inode。
3. **分歧项 `⑦`（`R3-MF-01` · 33 行不可填满目标的静态 packing 见证，1 MF vs 3 SI）—— 终裁定级：`Should Improve`（随 `④` 顺带合入 3 行无溢出容量必要条件）**：
   - 现有路径已 fail-closed（未产生伪 `covered` 或伪 `equivalent`）；采用多数方（Neon/Carbon/Sol）方案，在 `resolve_tensor` / `RowPacking` 处合入约 3 行基于商余比较、无乘法溢出的容量必要条件 `shape[0] <= count * extent`（妥善处理零行/零行宽），即可干净排除 33 行反例并保留 17 行单侧越界与 16 行正例断言，无需在即将于 Stage 2.5(b) 代数重构的 `selection.cpp` 中堆叠额外复杂见证器。
4. **非阻塞共识项处置**：
   - **顺带合入（极低成本 1–4 行）**：`⑧ R3-MF-05`（`native_patch.py` 固定监视集对 `unwrap` 目标补入 `__code__`/`__module__`/`__defaults__`/`__kwdefaults__`/`__signature__` 可比较 `O(1)` 快照，原地变异后业务调用计数为 `0`）与 `⑨ R3-ASTRA-05`（`host/libraries/templates.py:46–52` 移除域全等过滤，使多 `pp_rank` 初始化后 rank 0/1 均执行回读校验）；可选顺带将 `⑪ C-R3-NH-01` `admitted_members(work)` 提至根候选空桶判断前。
   - **明确延后/结转（严禁在本轮过度发挥）**：`⑩ R3-ASTRA-06`（等价子族记忆化，当前计时 `21.33 ms` 远优于 `<2.0 s`，留待紧随其后的 **Stage 2.5(b)** 模板引擎现代 C++23 重塑一并优雅解决）；`⑫ J-LA-01`（Stage 1 `SI-R4-01/02`、SGLang gitlink `4e155ecc`、521B 冻结 `cost_families.json`、常驻握手归 Stage 3）维持不变。

---

## 二、Step 3R-3 极小定点变更清单（禁止扩散防御样板）

1. **`① Docker 仓库根冷建排除子模块 `.git`（`MF-R3-01`）**：
   - 将仓库根 `.dockerignore:1` 的 `.git` 改为 `**/.git`（并顺带确保 `.personal` 列入 `.dockerignore`，防止无关本地目录进入构建上下文），完整保留 `patch_4e155ecc.py` 的 `.git` 路径拦截、6 文件哈希与幂等校验（**不要**在 Dockerfile 中提前 `rm -rf .git` 掩盖 `.dockerignore` 校验）。
   - **离线 `<5s` 真实仓库根冷建验证法（重要！）**：注意 `docker/images/sglang/Dockerfile` 第 18 行 `install_sglang.sh` 含外网 `git fetch` 与 `flash-attention-npu` 编译，不可在无网门控中跑穿全文件；请在 `docker/images/sglang/Dockerfile` 第 1–16 行补丁层设置命名阶段（如 `FROM ${BASE_IMAGE} AS sglang-patched` 并在后续阶段无缝承接，保持完整构建最终产物 100% 等价），然后以**真实仓库根 `/home/prologue` 为构建上下文**执行 `docker build --network none --no-cache --target sglang-patched --build-arg SGLANG_REVISION=4e155ecc31af486c2878af4943a41c8378f69525 -f docker/images/sglang/Dockerfile /home/prologue`，实证根与子模块 `.git` 均被排除、`patch_4e155ecc.py` 6 文件校验在无网真实上下文冷建中 `rc=0` 通过！同时基于已有 `prologue-sglang:ubuntu22.04` 基座复验 collector/control 包装层契约原始字节一致。
2. **`② K >= 2 多成员根因果与混合序列成环闭包（`R3-ASTRA-02` + `R3-MF-04`）**：
   - `src/engine/core/templates/interface.cpp`：与实例化边发射语义对齐，以 `K = 1` 加 `K >= 2` 的有限首/中/末位置闭包（保持活跃分支集 `O(|B|)` 摘要规模，避免任意 `K` 枚举）准确计算根可见因果与混合序列成环（如 `[A, B]` 接父 `out -> in` 成环报 `cycle`；`K=1` 有路径而 `K=2` 失路径无法兑现共享因果时报 `unproven_template` 或按可证 Guard 分立接口；**严禁朴素交集抹除单分支真实路径**）。
3. **`③ 中间持证跳保留祖先 KV 坐标上限（`R3-ASTRA-03`）**：
   - `src/engine/core/templates/bindings.cpp:191–235` + `src/engine/tests/stage2_templates.cpp:658–672`：中间帧持证重绑时，在替换 `effective` 前复用完整 `KvBinding` 切片包含关系校验（本跳无局部坐标时继续携带继承上限），阻断 `[16,32) -> [32,48)` 越权；同步将现有测试中 3 个切片向量的 `token_bytes` 修正为合法的 `64`（满足 `end <= token_bytes`），覆盖导入与实例化 `unauthorized_rebinding` 拒绝及合法同坐标中继通过。
4. **`④ + ⑤ + ⑦ 查询覆盖与实例化几何/串行连续性严格一致（`R3-ASTRA-04` + `R3-MF-03` + `R3-MF-01`）**：
   - `src/engine/core/templates/selection.cpp`：
     - 单候选公布 `covered` 前统一执行受检 copy 几何校验（`width = 2^60` 返回结构化溢出/拒绝而非伪 `covered`，`0` 与 `2^60 - 1` 通过，负值/`INT64_MIN` 拒绝）；
     - 串行资源相邻 `Order` 边校验实际前一成员串行尾界到后一成员实际串行首界的连续性（拒绝 `enter0 -> enter1` 伪相邻边，即使根闭包相等亦单独核对）；
     - 合入 3 行无溢出商余容量必要条件 `shape[0] <= count * extent`。
5. **`⑥ + ⑧ + ⑨`（Python 发布委托 C++ 唯一权威 + ABI 原地默认参数快照 + 多 `pp_rank` 初始化回读）**：按第一节终裁干净落地，严禁在业务深处堆砌多余的防御性 `isinstance` 样板代码。
6. **全套离线重编、回归与 `stages/stage-02/build-receipt.md` v4**：
   - 在无网 `prologue-modeling:ubuntu24.04` 零警告重编双 `0555` `-static` AArch64 ELF，复核 `(1,1,1,0)` 逐目标原始嵌入字节计数、C++ 测试累计 `<2.0 s`、5 套 CTest `5/5 <2.0 s`、`prologue-cli self-check <5.0 s`、openEuler 裸机 smoke、UID `65534` 保全、Ruff 与零 `.pyc`（全程 `0` NPU 卡秒，严禁 `git commit`，**严禁触碰 `docs/multi-agent-worflow-20261130/stages/stage-02.5a/` 及 `.personal/`、`docs/note.md`、`docs/windows/`、`third_party/sglang`、`data/`**）。
   - 落盘 `build-receipt.md` v4 后，唤醒四位审查员执行 **Step 4R-3 终审销号**（`review-r4-{neon,carbon,sol,astra}.md` -> 若全员 `Must Fix == 0` 则由 `reviewer-sol` 直接汇总 `stages/stage-02/review-debate-r4.md` 并唤醒协调者封板 Stage 2！）。
