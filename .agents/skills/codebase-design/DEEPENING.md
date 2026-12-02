# Deepening Shallow Modules

How to merge a cluster of shallow pass-through modules into one deep module safely, using the vocabulary in [SKILL.md](./SKILL.md).

## Dependency Categories

Classify every dependency of the cluster before deepening:

1. **In-process pure computation** (graph transforms, feature extraction, math fitting, timeline logic):
   - Always deepenable. Merge shallow files/classes into one cohesive module and test directly through its interface. No adapter needed.
2. **Local-substitutable I/O** (library store directory, trace files, temporary workspaces):
   - Deepen the core algorithm separately from disk I/O (pure core + thin filesystem shell). Test the core in memory; cover the thin shell with a temp directory test.
3. **Cross-process / owned runtime** (native SGLang controller, engine binary, container runner):
   - Place a clean typed **seam** at the process/protocol edge. Keep simulation/workflow logic in a deep module; inject the runtime runner as an **adapter** so offline tests run in-process without Docker.
4. **True external hardware / environment** (physical Ascend NPU, host OS syscalls):
   - Keep the hardware/probe adapter thin and well-guarded at the real external boundary; feed recorded offline traces/samples into the deep analysis and modeling modules.

## Seam & Test Discipline

- **One adapter = hypothetical seam; two adapters = real seam.** Never keep an abstract seam or dynamic registry that only has one concrete implementation.
- **Internal seams stay private**: do not widen a module's public interface just to expose internals to tests.
- **Replace, don't layer tests**: when shallow modules are merged into a deep module, delete obsolete unit tests targeting the dissolved helpers and keep concise behavioral tests at the new deep interface.
- **Drop redundant sibling checks when merging**: merging two modules collapses their internal boundary; remove duplicate validations that only existed because the modules used to be split.
