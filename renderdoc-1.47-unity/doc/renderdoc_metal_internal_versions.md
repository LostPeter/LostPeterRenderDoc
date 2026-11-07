# RenderDoc 内部原生 Metal 开发版本

本索引属于 `renderdoc-1.47/` 内部后端，GPU trace / Xcode 流程在兄弟环境单独维护。

| 版本 | 开始日期（北京时间） | 当前范围 | 状态 |
| --- | --- | --- | --- |
| [v1](renderdoc_metal_internal_v1.md) | 2026-11-03 | 资源初态、sampler/depth、绘制命令、原生 RDC、独立进程回放、分阶段图形化 Metal Pipeline State/资源分析、直接/间接 Compute Dispatch、AIR指令调试 | 开发中；指定纹理样例捕获/回放/UI 已验证，已集成用户指定主 Release，新增图形化管线阶段、结构化查询、metal_012 Compute 截帧/保存/加载；间接参数/三维线程调试/断点已验证，MSL源码行级与VS/FS调试待续（2026-11-04） |

Compute 子功能及详细测试记录：[内部 Metal Compute v1](renderdoc_metal_internal_compute_v1.md)，属于本索引的原生后端 v1。

间接 Dispatch / Compute AIR 指令调试详细实现和验收：[v1](renderdoc_metal_internal_dispatch_debug_v1.md)，对应2026-11-04-06。
