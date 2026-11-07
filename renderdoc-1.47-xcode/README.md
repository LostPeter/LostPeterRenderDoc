# RenderDoc 1.47 Metal GPU trace 与外部分析环境

当前开发版本：**v1：隔离开发环境与 GL/Vulkan 基线合并**。本环境按最新分工负责 GPU trace 采集及 Xcode/Instruments 外部分析流程。上游 RenderDoc 版本仍为 1.47。

```text
renderdoc-1.47-metal/
├── renderdoc-1.47/              # 独立源码，含 GL/Vulkan 修复与现有 Metal 桥接
├── build/macos-arm64-make-release/
├── build/archive/pre-isolation/ # 旧 Metal 模块实验缓存，追溯用
├── build/source-backups/        # 合并前文件与隔离改动备份
├── build/deps/                  # 独立 SWIG 归档
├── runtime/config/
├── runtime/share/vulkan/implicit_layer.d/
├── runtime/tmp/
├── runtime/captures/
├── scripts/
└── doc/
```

在本目录执行：

```sh
./build-renderdoc-macos.sh
./open-renderdoc.command
./run-renderdoc.command --version
./run-renderdoc.command --print-environment
```

窗口标识为 RenderDoc Metal v1，bundle ID 为 org.renderdoc.qrenderdoc.metal。构建、配置、日志、临时捕获和 Vulkan manifest 均位于本目录；不从兄弟原环境链接源码或运行库。Homebrew/Xcode 是系统工具依赖。

当前默认 `ENABLE_METAL=OFF`、`ENABLE_METAL_NATIVE_CAPTURE=ON`，保留已有 Apple GPU trace 捕获 → Xcode 回放的可用入口。`doc/captures/` 中保存此前 Metal 捕获包与回放验证用的 Vulkan 捕获副本。

**RenderDoc 内部原生 Metal 捕获、分析和回放在兄弟 `../renderdoc-1.47/` 实现。** 本目录继续完善 GPU trace 捕获、保存/导出及外部分析工具流程。当前已验证 Xcode Metal GPU Capture/Replay；Instruments 的适用格式和分析/采集步骤须另行验证。现有 .gputrace 封装 RDC 仍不是 RenderDoc 内部回放命令流。

- 分析与进度：`doc/renderdoc_metal.md`
- 开发版本索引：`doc/renderdoc_metal_versions.md`
- v1 功能及修改：`doc/renderdoc_metal_v1.md`
- 迁移前混合记录：`doc/history/`
- 规则：`AGENTS.md`

GPU trace 功能开发只修改本目录。兄弟目录负责 RenderDoc 内部 Metal 后端；两套源码、build 和配置继续独立，需要共同修复时按明确请求审查合并。
