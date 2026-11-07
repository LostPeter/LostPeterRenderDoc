# RenderDoc 内部功能开发环境

本目录遵循上级 AGENTS.md。按用户 2026-11-03 最新分工，本环境负责 GL/Vulkan 等原始功能，以及 **RenderDoc 内部原生 Metal 捕获、分析与回放后端**。

- 源码：`renderdoc-1.47/`；本环境构建：`build/`，当前活跃目录 `build/macos-arm64-make-release/`。
- 当前主构建和默认 GUI：`./build-renderdoc-macos.sh` → `build/macos-arm64-make-release/bin/qrenderdoc.app`，启用 GL/Vulkan/内部原生 Metal；`./open-renderdoc.command`、直接打开该 App、默认 CLI/Python 均使用这套 Release。App 打包显示名 RenderDoc GL-Vulkan-Metal（窗口前缀可能沿用系统缓存的旧环境值）；`open-gl-vulkan.command` 保留为同一 Release 的兼容入口，已不表示 Metal=OFF。`./build-metal-gui.sh`/`./open-metal-internal.command` 仍是独立 Debug build/profile 的开发入口。显式 RENDERDOC_BUILD_DIR 覆盖继续保留。
- Python 检查：`python3.11 scripts/analyse-capture.py <capture>`，只加载本环境 build/lib。
- 每次分析追加 `doc/renderdoc.md`；源码、CMake、脚本、绑定或打包修改追加 `doc/renderdoc_v1.md`，采用日期递增编号。
- GL 二维 proxy texture 修复及 Vulkan portability 修复必须保留；开发内部 Metal 后端时验证这些已有功能不回归。
- 2026-11-04 用户明确指定主 Release App 路径后，已将原生 Metal 接入该构建；此前“Release=OFF、只在 Debug 验证”的安排已过时。每次修复须验证用户实际打开的 App，不能以另一 build 或仅改启动路由代替。GL/Vulkan 必须保持启用并做相关回归。
- 内部 Metal v1 已打通指定 `metal_003_texture_d.app` 的原生 RDC 捕获、独立进程 GPU 绘制回放及分阶段图形化 Metal Pipeline State（顶点输入/VS/光栅化/FS/深度模板/附件/Compute），详见 `doc/renderdoc_metal_internal_v1.md`。用 `./build-metal-gui.sh` 构建实验 GUI/Python，用 `./open-metal-internal.command` 启动；build 和 profile 均在 `build/macos-arm64-metal-internal-debug/`，窗口名 RenderDoc Native Metal，bundle ID 为 `org.renderdoc.qrenderdoc.original.metal-internal`。仅 CLI 可用 `./build-metal-internal.sh`，会关闭该实验 build 的 GUI/Python 开关；随后需要 GUI 时重新运行 GUI 构建脚本。主 Release GUI 同样启用 Metal，并使用 build-renderdoc-macos.sh 构建。
- `./test-metal-internal.sh <macOS.metallib>` 执行真实 GPU 测试；独立验证用 `RENDERDOC_BUILD_DIR=build/macos-arm64-metal-internal-debug /opt/homebrew/bin/python3.11 scripts/verify-metal-replay.py <capture.rdc> --report <report.json>`。所有构建、捕获、分析继续保存日志和补丁。当前已支持直接 Compute Dispatch 和 metal_012_shadering 样例的截帧/保存/加载；仍是特定接口子集的开发后端，间接 Dispatch 与 Compute AIR 指令调试已在06记录中接入；间接绘制/MSAA/argument buffer、完整 shader reflection/MSL源码行级及VS/FS调试、Mesh/PostVS、Pixel History 等未完成；不得写成通用 Metal API 全覆盖。
- Compute 验证：`scripts/verify-metal-compute.py <metal_012_capture.rdc> --report <report.json> [--save-as <new.rdc>]` 检查纹理复制 CPU 参考、事件状态、重复回放和 RDC 保存/重新加载。详见 `doc/renderdoc_metal_internal_compute_v1.md`。FrameCapture section 当前为0x5，reader保留0x2/0x3/0x4兼容；两套环境仍独立。
- 内部 Metal 实现顺序：真实资源/命令捕获 → 资源初始状态恢复 → 完整帧回放 → 事件回放 → Texture/Buffer/Pipeline UI；MSL源码级及其他stage调试等高级能力仍另行验收。不得以 supported=true、空函数或 GPU trace 容器代替真实回放。
- 成功验收须能关闭原应用、重启 RenderDoc，再由 RenderDoc 自身驱动读取 Metal RDC、执行 GPU 命令并显示相应事件与资源；不依赖 Xcode/Instruments 执行回放。
- `../renderdoc-1.47-metal/` 专门负责 GPU trace 采集与 Xcode/Instruments 外部分析；内部 Metal 后端开发不修改其源码、build、profile 或版本记录。明确要求共同修复时再审查合并。
- `build/archive/pre-isolation/` 是旧混合环境构建备份，绝对路径已过时，仅用于追溯；原始 ZIP 在 `archives/renderdoc-1.47.zip`，不得重新解压覆盖已有修复。
- 历史文档的旧职责安排由上级最新规则及本文件取代，已完成的编译/捕获记录保留。
- CMake >=3.23，Qt5 >=5.15.2；本机已用 Qt5.15.19/Python3.11.17/arm64/Xcode27.1。编译前检查工具状态，区分编译、捕获、回放和 UI 验证。

- 间接调度/指令调试：详见 `doc/renderdoc_metal_internal_dispatch_debug_v1.md`。主CS页 Debug Thread 输入Group/Thread；F10前进、Shift+F10后退、F9断点、F5运行。调试是原生GPU AIR插桩记录，须通过实际编译及GPU数值检查；不冒充MSL源码行级或VS/FS调试。当前8个GPU用例/24,915断言通过；`scripts/verify-metal-compute-debug.py`核对已保存metal_012帧。保留工具链不可用/不支持shader/轨迹超限的真实错误。
