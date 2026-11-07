# Metal GPU trace 与外部分析环境

本目录遵循上级 AGENTS.md。按用户 2026-11-03 最新分工，本环境负责 **记录 Metal GPU trace，以及供 Xcode/Instruments 分析的帧和外部工具流程**。RenderDoc 内部原生 Metal 后端在兄弟 `../renderdoc-1.47/` 实现。

- 源码：`renderdoc-1.47/`；构建：`build/`；运行数据：`runtime/`，不与兄弟环境共享可写文件。
- 构建和启动使用本目录 `./build-renderdoc-macos.sh`、`./open-renderdoc.command`、`./run-renderdoc.command`，不得从旧共享 build 加载 dylib。
- 分析记录：`doc/renderdoc_metal.md`；版本索引：`doc/renderdoc_metal_versions.md`；当前版本 v1，源码和构建变更记录 `doc/renderdoc_metal_v1.md`。后续里程碑建立 v2/v3 文件，保留历史。
- 开发范围包括 GPU trace 采集触发、帧边界、保存/导出、资源完整性、错误诊断、外部工具打开与分析流程，以及相应 UI 和回归。
- 已有 `ENABLE_METAL_NATIVE_CAPTURE=ON` 的 MTLCaptureManager 桥接属于本环境。GL/Vulkan 基线修复保留；跨环境同步必须依据明确请求审查合并。
- 本环境不承接完整 IReplayDriver、RenderDoc 内部逐 Draw 回放或 Metal Pipeline State 等内部后端开发；这些任务和文档归入 `../renderdoc-1.47/`。
- 两套环境继续独立。GPU trace 功能开发不修改兄弟源码、脚本、build、profile 或记录；内部 Metal 后端开发同样不修改本环境。
- 当前已验证的是 Xcode Metal GPU Capture/Replay；Instruments 对现有 .gputrace 的直接使用、所需格式或独立采集流程尚未验证，须单独核实和记录，不得混写为已通过。
- 版本 v1 的环境建立和测试事实保留；其中把内部 Metal 后端安排在本目录的旧计划已被最新分工取代。`doc/history/` 仅作历史参考。
- 每次改动保留补丁/备份，分开报告编译、捕获、Xcode GPU 回放、Instruments 分析和 RenderDoc 自身回放结果。
