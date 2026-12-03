# Phase 7A 详细执行计划 — Python 公共底座、平台/运行时底层与 SGLang 控制面重建

**状态**：待启动（待 Phase 6 通过裁决后，由 `p7a-plan-gemini` 独立起草 → `p7a-plan-suggest-gpt` 写独立建议 → `p7a-plan-merge-gemini` 精选合入定稿并删建议稿）

**负责的代码闭包**：`common/` + `workers/` + `integrations/{__init__.py,bindings.py,platforms/,runtimes/}` + `integrations/frameworks/sglang/{__init__.py,abi/,shared/,control/}` + `docker/images/control/Dockerfile`  
**宏观指导输入**：[../phases/phase-7a-python-core-platform-control-rebuild.md](../phases/phase-7a-python-core-platform-control-rebuild.md)  
**协作规程**：[../swarm-workflow.md](../swarm-workflow.md)  
**审查归档目录**：`reviews/`
