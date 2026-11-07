# RenderDoc 内部功能开发环境

本目录负责 GL/Vulkan 等原始功能，并实现 RenderDoc 内部原生 Metal 捕获、分析和回放。内部 Metal v1 已完成指定纹理样例的原生捕获、独立进程绘制回放和基础分析 UI，仍在扩展接口与高级分析能力。源代码在内部 `renderdoc-1.47/`。原始 ZIP 位于 `archives/renderdoc-1.47.zip`。

```text
renderdoc-1.47/
├── renderdoc-1.47/             # 源码：保留 GL/Vulkan 修复
├── build/macos-arm64-make-release/
├── build/macos-arm64-metal-internal-debug/ # 内部 Metal 实验 GUI、Python、核心和 CLI
├── build/archive/pre-isolation/ # 旧混合 build，追溯用
├── build/deps/                 # 本环境独立 SWIG 归档
├── runtime/config/             # core 与 UI 配置
├── runtime/share/vulkan/implicit_layer.d/
├── runtime/tmp/
├── runtime/captures/
├── scripts/
└── doc/
```

主构建：`./build-renderdoc-macos.sh`；默认启动：`./open-renderdoc.command`，也可直接打开 `build/macos-arm64-make-release/bin/qrenderdoc.app`。这套 Release 现同时启用 GL、Vulkan、内部原生 Metal，App 打包显示名 **RenderDoc GL-Vulkan-Metal**。默认 CLI/Python 也使用此 Release；`open-gl-vulkan.command` 是它的兼容入口，不再指仅含 GL/Vulkan 的版本。`./run-renderdoc.command --version` 查看 CLI 版本。

主 Release 的 bundle ID 为 `org.renderdoc.qrenderdoc.original`；独立 Debug GUI 的 ID 为 `org.renderdoc.qrenderdoc.original.metal-internal`。两者均含内部 Metal，build/profile 分离。GPU trace → 外部工具的桥接仍由兄弟 renderdoc-1.47-metal 环境维护。

内部 Metal 实验 GUI：

```bash
./build-metal-gui.sh
./open-metal-internal.command doc/captures/metal_003_texture_d_native_frame8.rdc
./test-metal-internal.sh /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/Assets/Shader/macosx/notrans_pos2_color4_tex2.vert.metallib
```

实验 GUI 窗口名为 RenderDoc Native Metal，bundle ID 为 `org.renderdoc.qrenderdoc.original.metal-internal`，配置及临时目录位于实验 build 内的 `runtime/`。它保留 GL/Vulkan；open-metal-internal.command 打开独立 Debug GUI；open-renderdoc.command 与直接打开用户指定 App 则使用包含相同 Metal 后端的主 Release。`build-metal-internal.sh` 适用于只编译 CLI；它会关闭同一个实验 build 的 Qt/Python 开关，需要 GUI 时改用 `build-metal-gui.sh` 重新配置。

指定样例已验证：纹理/深度初态、sampler/depth state、普通及索引绘制、ImGui 字体/混合、原生 Metal RDC 和逐事件回放。Texture Viewer 显示颜色与深度输出；Pipeline State 采用与 Vulkan/GL 共用控件的阶段流程图和属性表，拆分顶点输入、VS、光栅化、FS、深度/模板、渲染附件及 Compute；显示 Metal 独立的 Buffer/Texture/Sampler、inline bytes、附件 load/store 和混合参数，随绘制事件更新。资源入口可跳转 Texture/Buffer/Resource Inspector，inline bytes 可查看十六进制；API Inspector 展示实际调用。`metal_012_shadering_d.app` 的直接 Compute 捕获、Dispatch 回放、CS 属性页和 GUI Save/Load 已验证，详细测试见 [Compute v1](doc/renderdoc_metal_internal_compute_v1.md)。高级 shader/mesh 分析及通用 Metal 全接口仍未实现，具体边界及复现命令见 [内部 Metal v1](doc/renderdoc_metal_internal_v1.md)。分析及修改同步记入 `doc/renderdoc.md` 和 `doc/renderdoc_v1.md`。

```bash
RENDERDOC_BUILD_DIR=build/macos-arm64-metal-internal-debug /opt/homebrew/bin/python3.11 scripts/verify-metal-replay.py doc/captures/metal_003_texture_d_native_frame8.rdc --report doc/logs/metal-replay-check.json
```

Python 回放：`/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/analyse-capture.py doc/captures/vulkan_003_texture_d_frame1684.rdc`。脚本自动选择本环境 build/lib 和 profile；直接运行裸二进制或自行导入模块时，也应设置相同环境变量，建议使用随附入口。

2026-11-03 迁移前记录中的工作区根 build/doc/scripts 现在位于本目录；源码路径新增一层 renderdoc-1.47。历史 Metal 捕获包已归入兄弟 Metal 环境的 doc/captures，旧历史仍保留供追溯。迁移时已将旧用户级全局 layer manifest 一次性修正为本原环境新路径；两套启动器分别使用自己的私有 manifest，不通过修改全局注册来切换。

间接 Dispatch 和 Compute AIR 指令单步已接入主 Release：CS页输入Group/Thread后Debug Thread，F10/Shift+F10前后步进、F9断点、F5运行。GPU生成的间接参数/private Buffer/非零offset、新0x5 RDC重载和非零三维线程已实测；MSL源码行级及Vertex/Fragment调试仍未实现。详见 [间接调度与调试 v1](doc/renderdoc_metal_internal_dispatch_debug_v1.md)。
