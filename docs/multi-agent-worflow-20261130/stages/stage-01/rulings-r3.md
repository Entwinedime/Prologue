# Stage 1 Round-3 极简收口微补丁裁决（Step 3R-3）· `rulings-r3.md`

> **签发者**：`coordinator`（基于 `#77` 三方联合终审报告 [`stages/stage-01/review-debate-r3.md`](./review-debate-r3.md)）  
> **裁定**：必修项由 `9 -> 4 -> 2` 持续单调收敛，剩余两项均属既有契约下的局部实现疏漏（约 25 LOC，涉及 4 个文件），**不重开任何已全票闭环项，不退回 Step 2**，授权 `builder-codex` 执行一次极简 Step 3R-3 微补丁收口并交三方快速终审封板。

---

## 一、Step 3R-3 微补丁精确清单（~25 LOC）

1. **`MF-05`（3/3 共识：补齐 Python `GraphContents.paths()` 与 C++ `action_layout()` 同级作用域语义排序键）**
   - **Python `verification/core/graph_contents.py:143–167`**：使 `paths()` 同级子作用域排序键完整对齐 `snapshot()`（`L276+`）实际比较的无 wire-ID 局部语义字段（涵盖 `role`、`site`、`implementation`、`parameters`、非根 `row_call` 及回填 `request`、`bindings.weights`、端口语义、`kv_accesses`、`slot_accesses`、规范化 `communication` 以及工作的 `kind`/资源/`repeat_count`/`copy`），消除同 `site` 异参数互换 ID `2 <-> 3` 后的伪差异。
   - **C++ `src/engine/core/graph/graph.cpp:270, 320–340, 460`**：在 `action_layout()` 子树/锚点排序键中纳入去 `owner_scope` 后的规范化排序 `state_slots` 声明（`state_domain, slot_name, permissions`）以及 `state_accesses` 的起止语义端点配对（防止端点集合相同但配对不同的多次访问混淆，消除 `#75` 实测 `LayoutId` 翻转；运行期 `ActionId` 继续排除在 `LayoutId` 预映像外）。

2. **`MF-07`（3/3 同意同批修复：`OwnedContainers.stop()` 暴露非零停止失败并保留外层防孤儿清理）**
   - 在 `src/python/prologue/host/runtime/docker.py:95–103` 保存 `docker stop --time 7` 的 `result`；若 `result.returncode != 0`，先重查 `still = self.running()`，对仍存活容器给予一次有界优雅停止重试机会，若持续失败仍在运行则抛出携带容器名与 `stderr` 的 `RuntimeError`；**严格保留 `prediction.py:252` 等外层 `finally: OwnedContainers(...).close()` 兜底清理**，确保异常路径零孤儿容器泄漏，已自然退出容器零额外等待。

3. **`SI-02`（顺手 ~5 行收口：宽限循环二次中断保底回收与 `ChildProcessError` 保护）**
   - 在 `src/python/prologue/host/runtime/native.py:60` 保留 `WNOWAIT` 机制，用 `try/finally` 包裹宽限循环（确保被二次 `KeyboardInterrupt` 打断且组长身份仍受控时保底发出 `SIGKILL` 并回收组长及后代），并对最终组长 `waitpid` 增加 `ChildProcessError` 容错后继续排空后代（失去组长身份后不再对可能复用的数值 PGID 发信号）。

---

## 二、快速终审与封板流程（Step 3R-3 → Step 4R-3）

1. `builder-codex` 完成上述微补丁，补齐 [`review-debate-r3.md`](./review-debate-r3.md) §四列出的 3 项回归断言，无网容器零警告重编双 `-static` ELF、复核 CTest `<2.0s` / `prologue-cli self-check` `<5.0s`、openEuler 22.03 裸机 SHA-256 + `readelf` + smoke、Ruff 与零 `.pyc`，更新 `stages/stage-01/build-receipt.md`（v4），随后发帖加 `@` 点名唤醒三位审查员。
2. 三位审查员仅针对 Step 3R-3 diff 与 `build-receipt.md`（v4）快速复核，写入 `stages/stage-01/review-r4-{gemini-a,gemini-b,codex}.md`，由 `reviewer-codex` 汇总 `stages/stage-01/review-debate-r4.md` 并唯一 `@` 协调者签发 `stages/stage-01/verdict.md` 本地 `git commit` 封板进入 Stage 2！
