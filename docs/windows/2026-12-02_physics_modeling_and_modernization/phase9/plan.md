# Phase 9 详细执行索引 — 全仓库串行独立代码质量优化（≥3 轮，Phase 5–8 收尾总结）

**状态**：待启动（待 Phase 8 PASS 后按至少 3 轮串行推进：`iter-1/` → `iter-2/` → `iter-3/`，每轮独立规划、由 `gemini-4-carbon-high` 实施、双独立 Gemini 审查与仲裁并显式 `commit + push`）

**范围**：完整仓库（`src/` + `example/` + `CMakeLists.txt` + `docker/` + `docs/design/`）  
**宏观指导输入**：[../phases/phase-9-repo-quality-polish.md](../phases/phase-9-repo-quality-polish.md)  
**协作规程**：[../swarm-workflow.md](../swarm-workflow.md)（Phase 9 特例：Step 3 Impl 使用 `gemini-4-carbon-high`）  
**轮次目录**：`iter-1/`、`iter-2/`、`iter-3/`（每轮独立 `plan.md` + `reviews/`），收官总账落盘 `summary.md`
