# Metal 独立开发版本索引

上游源码版本：RenderDoc 1.47。以下 v1/v2 是本目录 GPU trace / Xcode/Instruments 外部分析流程的开发里程碑，与上游版本号分开。内部 Metal 回放开发归入兄弟 renderdoc-1.47 环境。

| 开发版本 | 日期 | 范围 | 记录 |
| --- | --- | --- | --- |
| v1 | 2026-11-03 | 独立环境、GL/Vulkan 修复合并、原生 GPU trace 桥接迁移、构建与回归 | [v1 修改记录](renderdoc_metal_v1.md) |

当前版本：v1。验证结果见当前版本文档末尾及 `doc/logs/`，不可将环境准备等同于 RenderDoc 内部 Metal 回放完成。

按最新分工，后续里程碑聚焦 GPU trace 采集可靠性、帧和资源完整性、保存/导出、Xcode/Instruments 工具流程及诊断。实际实施再建立 v2、v3 文件，不预先标记成功；完整 IReplayDriver 和 RenderDoc 内部分析 UI 不在本目录实施。

2026-11-04：v1 新增独立 Mac Arm64 Release DMG 打包与可迁移运行依赖部署，详见 v1 文档同日记录；仍为 GPU trace / Xcode 外部分析版本，未增加 RenderDoc 内部 Metal 回放。
