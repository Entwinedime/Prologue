# Stage 2 四轮终审销号报告（`review-r4-neon.md` · 原理与最小性检察官）

- **审查对象**：Stage 2 Step 3R-3 终裁收口改动（逐项对照 [`rulings-r3.md`](./rulings-r3.md) ①–⑫ 与 [`build-receipt.md`](./build-receipt.md) v4）
- **审查基线**：`HEAD = f201084f3a7b192400c4d9ccda715006491735f3`，`third_party/sglang = 4e155ecc31af486c2878af4943a41c8378f69525`（clean），0 NPU 卡秒，严格盲审（未读取任何同庭 `review-r4-*.md`），未触碰任何禁区或 `stages/stage-02.5a/`
- **独立复验环境**：真实 `/home/prologue` 上下文无网无缓存 Docker 冷建 + 离线无网容器 `prologue-modeling:ubuntu24.04`（`--runtime runc --network none`）+ openEuler 22.03 裸机实测 + 5 组定向反例探针

---

## 一、总评与封板裁决

- **综合评级**：**`A` — 批准 Stage 2 正式封板（SEAL READY）**
- **缺陷计数**：**`Must Fix = 0`**, **`Should Improve = 0`**, **`Nice to Have = 0`**, **`Leave Alone = 2`（`⑩ R3-ASTRA-06` 依裁决留待 Stage 2.5(b)，`⑫ J-LA-01` 依裁决结转 Stage 6）**
- **原理与最小性总评**：
  - `rulings-r3.md` 的全部 **10 项本轮闭环条目（①–⑨ + ⑪）** 均以**最小、代数自洽、零双实现膨胀**的方式彻底关闭，所有反误修护栏（严禁放松 `patch_4e155ecc.py`、严禁朴素交集、严禁在 Python 复制 `prove_overlap`、无溢出容量商余判定、防 `id()` 复用的 `O(1)` 强引用元组快照）100% 严格兑现。
  - v4 制品（双 `0555` 静态 AArch64 ELF、`(1, 1, 1, 0)` 逐目标嵌入字节计数、三条确定性墙钟红线与真实仓库根 Docker `sglang-patched` 冷建）全部独立实测通过。

---

## 二、`rulings-r3.md` ①–⑫ 逐项销号矩阵

| 条目 | 状态 | 源码核验与独立实测证据 |
|---|---|---|
| **① `MF-R3-01`**（Docker 根冷建排除子模块 `.git`） | **CLOSED** | [`.dockerignore:1-5`](file:///home/prologue/.dockerignore#L1-L5) 已改为 `**/.git` 并排除 `.personal`/`docs/note.md`/`docs/windows`/`stage-02.5a`；[`docker/images/sglang/Dockerfile:2,18`](file:///home/prologue/docker/images/sglang/Dockerfile#L2) 设立 `AS sglang-patched` 命名阶段且保留 `patch_4e155ecc.py` 严格拦截不动。本机以真实 `/home/prologue` 根上下文实测 `DOCKER_BUILDKIT=1 docker build --network none --no-cache --target sglang-patched --build-arg SGLANG_REVISION=4e155ecc31af486c2878af4943a41c8378f69525 -f docker/images/sglang/Dockerfile /home/prologue`：**`rc=0`，`5.632 s`**。 |
| **② `R3-ASTRA-02` + `R3-MF-04`**（`K>=2` 根因果与混合环闭包） | **CLOSED** | [`interface.cpp:241-359`](file:///home/prologue/src/engine/core/templates/interface.cpp#L241-L359) 以有限首/中/末前沿不动点（至多 `2*|B|` 个前沿、`O(|B|^2)` 转移、零任意 `K` 枚举、零朴素交集）严格对齐 `instance.cpp` 的 `Order` 首末连边与 `adjacent` 边发射语义，合法路径成环抛 `cycle`、多序列因果分歧或非法路径成环抛 `unproven_template`；`stage2_templates_consumer` 实测通过。 |
| **③ `R3-ASTRA-03`**（中间持证跳保留祖先 KV 坐标上限） | **CLOSED** | [`bindings.cpp:135-144,214,240-243`](file:///home/prologue/src/engine/core/templates/bindings.cpp#L135-L144) `constrain()` 在中间持证跳与无证委托跳统一校验完整 `KvBinding` 切片包含关系（含空坐标中继透传与单调收窄）；[`stage2_templates.cpp:718-765`](file:///home/prologue/src/engine/tests/stage2_templates.cpp#L718-L765) 全部修正为合法 `token_bytes = 64` 且覆盖直接/中继拒绝与正例，`stage2_templates_consumer` 通过。 |
| **④ `R3-ASTRA-04`**（单候选 copy 受检几何） | **CLOSED** | [`selection.cpp:205-208,443-444,530`](file:///home/prologue/src/engine/core/templates/selection.cpp#L205-L208) 对非空固定帧与映射成员在公布 `covered` 前统一调用 `require_copy_geometry`。**裸机 Probe ④ 实测**：单候选 `fp16[4, width]` 在 `width = 2^60` 返回 `rc=1`、`code="overflow"`、`pointer="/copy/operand_bytes"`，在 `width = 2^60 - 1` 返回 `status="covered"`。 |
| **⑤ `R3-MF-03`**（串行相邻 `Order` 尾到头连续性） | **CLOSED** | [`interface.cpp:49-57,128-165`](file:///home/prologue/src/engine/core/templates/interface.cpp#L49-L57) + [`selection.cpp:547-557`](file:///home/prologue/src/engine/core/templates/selection.cpp#L547-L557) 提取各成员在串行资源上的唯一 `head`/`tail` 出口并校验 `orders_members` 连接前驱 `tail` 至后继 `head`。**裸机 Probe ⑤ 实测**：伪相邻边 `enter0 -> enter1` 在 `K=2` 被拒绝（不再返回伪 `covered`）。 |
| **⑥ `R3-MF-02` + `R3-ASTRA-01`**（原子发布前单一 C++ 权威委托校验） | **CLOSED** | [`release.py:365-396,439-456`](file:///home/prologue/src/python/prologue/host/libraries/release.py#L365-L396) + [`recording.py:117,148`](file:///home/prologue/src/python/prologue/host/acquisition/recording.py#L117) + [`cli/commands/library.py:48,87`](file:///home/prologue/src/python/prologue/host/cli/commands/library.py#L48) 在 `staged.rename(directory)` 前将每个 staged v2 manifest 唯一委托 C++ `query-template`（即 `sglang::read_library`）核验，**零 Python 复制 `prove_overlap`**。**裸机 Probe ⑥ 实测**：将 `l12.json` 的 `overlaps[0].status` 从 `disjoint` 篡改为 `equivalent` 后，`LibraryRelease.publish(..., model=runner)` 在 `/objects` 拒绝且不泄漏目标目录；未篡改文件发布与 `summarize()` 通过。 |
| **⑦ `R3-MF-01`**（3 行无溢出商余容量必要条件） | **CLOSED** | [`selection.cpp:199-202`](file:///home/prologue/src/engine/core/templates/selection.cpp#L199-L202) 以 `shape[0] / extent > count \|\| (shape[0] / extent == count && shape[0] % extent != 0)` 无乘法溢出核验 `shape[0] <= count * extent`（妥善处理 `shape[0] == 0` 与 `extent == 0`），`stage2_templates_consumer` 通过。 |
| **⑧ `R3-MF-05`**（ABI 原地签名/默认参数 `O(1)` 快照） | **CLOSED** | [`native_patch.py:86,102-119`](file:///home/prologue/src/python/prologue/integrations/frameworks/sglang/abi/native_patch.py#L86) 对 `unwrap(owner)` 采集 `__code__`/`__module__`/`__defaults__`/`__kwdefaults__`/`__signature__`，并同时保存 `(id_tuple, strong_ref_tuple)` 杜绝 GC 后 `id()` 复用且保持 `O(1)` 无磁盘 I/O。**裸机 Probe ⑧ 实测**：原地篡改 `alloc_for_extend.__defaults__` 与 `__kwdefaults__` 均在业务回调前触发 `ContractError(UNSUPPORTED_ABI)`，业务调用计数严格为 `0`。 |
| **⑨ `R3-ASTRA-05`**（多 `pp_rank` 初始化全量回读） | **CLOSED** | [`templates.py:51`](file:///home/prologue/src/python/prologue/host/libraries/templates.py#L51) 移除 `if shard["header"]["domain"] == query["domain"]:` 过滤，覆盖全部已初始化 worker 域的保存版与链接版回读；CTest `stage2_template_closure` 通过。 |
| **⑩ `R3-ASTRA-06`**（等价子族记忆化） | **DEFERRED (Stage 2.5(b))** | 依 `rulings-r3.md` 延后至 Stage 2.5(b)；当前 3 个 C++ 测试累计 `0.0195 s`（`< 2.0 s`）。 |
| **⑪ `C-R3-NH-01`**（`admitted_members(work)` 前置） | **CLOSED** | [`selection.cpp:577`](file:///home/prologue/src/engine/core/templates/selection.cpp#L577) 提至 `roots != roots_.end()` 之前。**裸机 Probe ⑪ 实测**：未知 action 配 `work.members={}` 准确返回 `/work/members` `invalid_value`。 |
| **⑫ `J-LA-01`**（Stage 1 遗留 / 冻结基线） | **CARRIED FORWARD** | `HEAD = f201084`、`third_party/sglang = 4e155ecc` clean、`cost_families.json = 521 B`（`671453e4...`）冻结未动。 |

---

## 三、Batch D v4 独立实测核验表

| 门控项 | 独立实测结果 | 红线 / 收据对照 | 状态 |
|---|---|---|---|
| 双 `0555` 静态 AArch64 ELF | `prologue`（`0555`, `6,228,704 B`, `220d90ca559889f335363b051c61cedf9103c02d8eb8f823bcae875a3caf25da`）与 `prologue_local_graphs`（`0555`, `4,875,912 B`, `f9cf976dc533eab71a09e5dbeb1e818d679357dac6f21f1da3625dd9bd85db7a`）；`readelf -h -l -d -V` 零 `PT_INTERP`/零 `DT_NEEDED`/零动态节/零版本依赖；`--version-json` Build ID `Linux-aarch64-GNU-13.3.0-Release-44bf9dcc84bc9f7300f088a6c7af6e7e801250c8cb47b3bd877b83b6766643bc` | 与 `build-receipt.md` v4 逐比特一致 | **PASS** |
| 逐目标原始嵌入字节计数 | `sglang_contract.json`（`14,585 B`, `9cf2cd05...`, shared `c9e468f0...`）与冻结 `cost_families.json`（`521 B`, `671453e4...`）在两份 ELF 中精确出现 **`(1, 1, 1, 0)`** 次 | `(1, 1, 1, 0)` | **PASS** |
| 离线容器头/编译/链接净室审计 | `stage1_headers.hpp.includes` 零 `nlohmann/`、零 `core/legacy/`、零 `warning:`；`55/55` C++ TU 全开 5 告警 + `service_model.cpp` `-ffp-contract=off`；0 OpenSSL；三独立消费者均不链接 `libprologue_core.a` | 零污染、零告警、独立链接 | **PASS** |
| 3 套已编译 C++ 测试累计墙钟 | **`0.0195 s`**（`stage1_contracts_test` `0.0023 s` + `stage2_templates_consumer` `0.0134 s` + `stage2_sglang_consumer` `0.0038 s`） | `< 2.0 s` | **PASS** |
| 5 套唯一 CTest `--parallel 5` | **`1.9378 s`**（5/5 Passed） | `< 2.0 s` | **PASS** |
| `python3 -m prologue self-check` 外部墙钟 | **`2.4372 s`**（5/5 Passed） | `< 5.0 s` | **PASS** |
| 真实仓库根无网 Docker 冷建 `sglang-patched` | **`rc=0`，`5.632 s`** | `rc=0` | **PASS** |
| 裸机代码与接口卫生 | `git diff --check` 0、`0` `.pyc`/`__pycache__`、Ruff `All checks passed!`、3 条退役 CLI（`supplement-template`/`template-evidence`/`join-observation`）均返回 `unknown command` | 零退化 | **PASS** |
