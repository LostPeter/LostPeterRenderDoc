# RenderDoc Unity 开发版本索引

| 版本 | 日期 | 范围 | 记录 |
| --- | --- | --- | --- |
| v1 | 2026-11-04 | 从原环境完整分离；独立源码/build/profile/标识/打包入口与回归 | [v1记录](renderdoc_unity_v1.md) |
| v2 | 2026-11-04 | Unity Editor 原生 Metal 接入；实际 test_grass 捕获、分析、回放、保存重载；实验后端 | [v2记录](renderdoc_unity_v2.md) |
| v3 | 2026-11-05 | 每 drawcall MSAA RT/DS 显示；深度/模板、sample、回退、保存重载与全 draw 检查 | [v3记录](renderdoc_unity_v3.md) |
| v4 | 2026-11-05 | 中间 RT 查看方向校正；SS/MSAA/Depth/Stencil 真实输出方向回归，保留正确的底层坐标转换 | [v4记录](renderdoc_unity_v4.md) |
| v5 | 2026-11-05 | Unity Metal 相机 RT/DS 默认方向、逐事件切换及缩略图同步；替代 v4 的临时手动处理 | [v5记录](renderdoc_unity_v5.md) |
| v6 | 2026-11-05 | 部分 Metal 回放补齐提交前 CPU 上传；修复 Bloom 黑屏、最终合成条纹，重复/保存重载与回归 | [v6记录](renderdoc_unity_v6.md) |
| v7 | 2026-11-05 | 新帧 Bloom 原生数值/像素拾取/γ/显示范围复核；新增逐字节显示验证，无生产代码变更 | [v7记录](renderdoc_unity_v7.md) |
| v8 | 2026-11-05 | Metal Mesh Viewer VS In 布局、GL 点线绘制和真实 GPU VS Out；索引/实例/回退/保存重载；GUI 人工验收待解锁 | [v8记录](renderdoc_unity_v8.md) |
| v9 | 2026-11-05 | Metal VS/FS/CS Shader 查看、AIR/MSL、图形 GPU 指令追踪与源码行号；真实 Unity/保存重载及 Qt 正反向单步验证 | [v9记录](renderdoc_unity_v9.md) |
| v10 | 2026-11-05 | MSL完整调试符号，部分源码已写入，中断且未验收/未发布 | [v10状态](renderdoc_unity_v10.md) |
| v11 | 2026-11-05 | Metal Pipeline纹理悬停路由、Resource Inspector图片与子资源选择；沿用v9 SDK | [v11记录](renderdoc_unity_v11.md) |

当前默认App GUI为v11，SDK仍为v9。已运行的旧窗口需重开才能使用新版；v10尚未完成。详细发布和验证边界见v11。

以下为v9历史状态：

当前日常 App 为 v9，旧 make-release/lib 捕获库保持原文件；CLI/Python 使用 mesh-release。v9 完成 Shader 查看与 VS/FS Qt 单步验收。当前能力是 AIR 轨迹与有限源码映射，完整 MSL 符号和高级管线仍有边界，见 v9。

以下为 v8 部署时的历史状态：

当前日常 App 的 replay 为 v8，捕获层旧 build/lib 保持 v6、格式0x6兼容；方向策略保留 v5，Bloom 亮度复核见 v7。v8 完成 Mesh GPU/出图验证，Qt 界面人工验收因锁屏待继续。构建和部署路径区别见 v8；通用捕获/高级API边界仍见 v2/v3。
