# RenderDoc Metal 独立开发分析与进度

> 当前职责（2026-11-03 用户修订）：本目录负责 GPU trace 与 Xcode/Instruments 外部分析；RenderDoc 内部 Metal 捕获/分析/回放由兄弟 `renderdoc-1.47/` 实现。下文早期 v1 条目中的内部后端计划是历史安排，已被文末职责修订取代。

## v1｜2026-11-03｜环境隔离、GL/Vulkan 合并与现有 Metal 桥接迁移

- **目标**：在本环境 `renderdoc-1.47/` 源码、`build/` 构建，按阶段实现 RenderDoc 内部 Metal 捕获/分析/回放；本阶段先完成用户指定的五项环境准备与版本记录要求。
- **版本定义**：开发里程碑 v1，从本文件开始独立记载；上游版本仍为 RenderDoc 1.47。本轮没有实现新的 Metal replay driver，不把环境整理记成完整 Metal 回放成功。
- **已完成**：GL/Vulkan 修复合并；原 Metal GPU trace 桥接迁入本环境；独立依赖归档、build、核心库、Qt App、配置、临时 RDC、Vulkan manifest、启动/CLI/Python 入口；独立 AGENTS、README、分析、版本索引及 v1 修改文档。
- **合并依据**：用户已建立的本环境源码初始是未修改 1.47。合并原环境四个已验证文件：renderdoc/driver/gl/gl_replay.cpp、renderdoc/driver/vulkan/vk_core.cpp、vk_posix.cpp、wrappers/vk_device_funcs.cpp。原 native Metal bridge 所需 CMake/core/posix/UI 文件一并迁移。覆盖前原文件在 build/source-backups/v1-before-merge/，合并前后 SHA 记录 doc/logs/v1-source-merge.json；四个 GL/Vulkan 文件与原环境内容相同、inode 不同，记录 v1-gl-vulkan-merge-verified.json。
- **原环境保护**：原环境先撤回 Metal bridge 并整理目录，仅共同增加三个 profile/窗口识别基础设施文件。其后冻结原源码清单，Metal 编译/捕获验证后所有原源码 SHA 不变，见 doc/logs/v1-original-source-freeze.json 和 v1-original-source-unchanged.json。后续 Metal 功能只写本环境。
- **构建与工具链**：macOS 26.6 arm64、Apple M5 Pro、Xcode 27.1、SDK 27.0、Clang 21、CMake 3.30.9、Qt5.15.19、Python3.11.17。本环境使用独立的 build/deps/swig-renderdoc-modified-7.zip，校验 SHA 与此前一致；不共享生成文件或用旧缓存继续编译。
- **实际编译**：沙箱内第一次全量构建在 Quick Look 图标生成阶段失败，保留 2026-11-03-141814-{configure,build}.log，退出 2；沙箱外重试 ./build-renderdoc-macos.sh 成功，2026-11-03-142336-{configure,build}.log，退出 0。当前 ENABLE_METAL=OFF、ENABLE_METAL_NATIVE_CAPTURE=ON，原始 GL/Vulkan 同时开启。
- **独立运行实现**：core/UI 都支持 RENDERDOC_CONFIG_DIR；启动器设置本环境 runtime/config、runtime/tmp、runtime/share、驱动 ICD 和 VK_IMPLICIT_LAYER_PATH。原与 Metal App 分别使用 org.renderdoc.qrenderdoc.original / org.renderdoc.qrenderdoc.metal；Metal 窗口名 RenderDoc Metal v1。Info.plist 加入对应 LSEnvironment，实际 UI 启动器测试已通过。临时原生 .gputrace 仍由旧桥接使用 macOS UUID 临时目录，成功打包会回收，不写兄弟环境。
- **Vulkan 隔离**：本环境私有 manifest 固定指本环境 App 内 dylib。Python smoke helper 从 build/lib 注入，因此另建一次性的、同环境内的临时 manifest 指向该同一库，避免 GUI 副本与 Python 副本被重复装载；不改 GUI manifest，也不修改全局注册来切换版本。旧全局捕获层注册仅在目录迁移时一次性修正为原环境的新路径。loader 路径 override 依据 [Khronos 官方说明](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md)，已实测样例。
- **验证结果**：
  - Metal 环境重新启动 LostPeterVulkan 指定样例，API=Vulkan、supported/presenting=true，PID 60882，第 4 帧 1,189,752 字节，捕获成功。doc/logs/v1-vulkan-capture.json 及 native/console 日志；捕获归档 doc/captures/v1-vulkan_003_texture_d_frame4.rdc。
  - 新 Vulkan 第 4 帧 OpenCapture 成功，见 doc/logs/v1-fresh-vulkan-replay.json；独立复制的历史第 1684 帧也回放成功，5 个根事件、7 个缓冲区、6 个纹理。
  - OpenGL image viewer 打开本源码 32×32 PNG 成功，实际 local_renderer=OpenGL，纹理 R8G8B8A8_SRGB；通用 image pipeline 字段 D3D11 不作为实际图形后端判断。日志 doc/logs/v1-opengl-image-replay.native.log。本轮没有重新捕获 GL 程序。
  - Metal 桥接从本环境启动指定 metal_003_texture_d.app，PID 62282，API=Metal、supported/presenting=true；第 4 帧 52,725,248 字节，捕获成功。doc/logs/v1-metal-capture.json / .native.log / .console.log；归档 doc/captures/v1-metal_003_texture_d_frame4.rdc。该文件仍为 Apple GPU trace 容器，RenderDoc 自身 Metal replay 不支持。本轮未重新执行 Xcode Replay，迁移前成功证据在 history 和已复制旧日志中。
  - 两套 UI 同时正常启动，分别显示不同窗口标识；core 日志读取各自 config。路径审计确认 CMake_HOME_DIRECTORY/cache/compile_commands/SWIG 包在本环境；App 内核心与 build/lib 一致，SHA-256 bc32db83588491c393dbca1433d37cf21964c58a9fe4d9db42a336ef8f454ba7。详见 doc/logs/v1-isolation-verified.json。
- **当前能力**：可用 GL/Vulkan 基线及原生 Metal 捕获 → Xcode 桥接。280 处未 hooked 占位、MetalReplay/IReplayDriver、资源初始恢复、Draw 回放、公共 Metal pipeline/encoding 和 UI 缺口仍未由 v1 解决；此前评估位于 doc/history/pre-isolation-renderdoc.md 的 2026-11-03-05。
- **源码/脚本修改**：见本环境 doc/renderdoc_metal_v1.md。后续每次分析继续写此文档、源码变更写当前开发版本，并在里程碑变更时建立 v2 等独立文件。

## 历史内部后端计划（已转移到兄弟 renderdoc-1.47 环境）

1. 在本环境收集目标实际 selectors / Metal 命令、shader library 与资源类型清单，区分共用框架代码和真正执行路径；验证 metallib 数据重建、sampler/depth state、纹理初始数据与动态 buffer 写入。
2. 在本环境 build 下建立真正包装器的实验构建，显式 ENABLE_METAL=ON、ENABLE_METAL_NATIVE_CAPTURE=OFF，逐条补齐目标接口；保留当前 native build 作可用参考。该实验模式尚未在新路径完整运行验证。
3. 保存真实 Metal RDC 并实现资源恢复/完整帧 replay provider；验收关闭原程序、重启 RenderDoc 后仍可重建实际 GPU 画面。
4. 建立事件层级、按 Draw 回放与可重入状态恢复，接入 Texture/Buffer Viewer 及真实 Metal Pipeline State。
5. 再扩展其他应用、compute、同步/间接命令和高级调试；shader 单步、Pixel History、post-VS 另列验收，不通过空函数上报支持。

本次完成上述流程的环境准备阶段；后续具体实施再确定 v2 内容，不预先写为已完成。

## v1｜2026-11-03｜用户修订职责：GPU trace 与 Xcode/Instruments 外部分析

- **本目录职责**：记录 Metal GPU trace，完善帧采集、保存/导出、外部工具打开、错误诊断及 Xcode/Instruments 分析流程。
- **内部后端归属**：真正 Metal RDC 命令流、资源初始状态恢复、IReplayDriver、RenderDoc 内部按 Draw 回放及 Texture/Buffer/Pipeline UI，均在兄弟 `renderdoc-1.47/` 的源码、build 和文档中逐步实现。本目录此前安排的内部后端后续计划已失效，不继续在本目录执行。
- **隔离和版本**：两套环境继续独立；本目录 GPU trace 工作保持自己的 build、runtime、doc 和 v1 起的版本记录，内部后端工作不修改本目录。此次仅规则修订，不创建一个虚构的 v2 功能版本。
- **工具验证范围**：已有成功证据对应 Xcode Metal GPU Capture/Replay。用户指定的 Instruments 分析目标纳入本目录流程；尚未验证它对当前 .gputrace 的直接支持、需要的格式或独立采集步骤，后续必须分别核实，不能把 Xcode GPU 回放等同于 Instruments 已通过。
- **本轮变更**：同步根/两环境规则和 README、当前分析/版本索引，给旧计划加历史标记，补充 v1 规则说明。未修改源码、脚本、build 或 profile，未编译或运行新测试。


## 2026-11-04-01｜Mac Arm64 Release DMG 打包

- **任务/产物**：为本环境的Metal GPU trace / Xcode 外部分析 Release 生成独立安装镜像，`install/RenderDoc-1.47-Metal-GPU-Trace-macOS-arm64-20261104.dmg`，49,171,949 字节（46.89 MiB）；SHA-256 `10d25167c53acdfdd97a2ad3a548b1330b23f29e2a91be1f522e1d1bf5e2721d`。同目录提供 `.dmg.sha256`、`package-info.json`、`安装说明.md`；镜像内有 App、Applications 拖放链接与中文说明。
- **输入**：使用当前 `build/macos-arm64-make-release/` 的现有 Release（CMake Release、arm64、macOS deployment target 26.0）；本批未重新编译 RenderDoc C++/Qt 主程序，未升级源码功能或向另一环境同步 GL/Metal 修复。打包前核心 SHA-256 `bc32db83588491c393dbca1433d37cf21964c58a9fe4d9db42a336ef8f454ba7`，完成后仍一致，原 build App 未改。
- **独立部署**：打包副本内置 Qt5 Frameworks/所需插件、Python3.11 framework/压缩标准库/动态模块/独立解释器、Vulkan loader、MoltenVK 及其动态依赖；递归修正 Homebrew 绝对依赖与 @rpath 缺失，137 个 Mach-O 均包含 arm64，无外部 Homebrew 运行依赖或 App 内越界 symlink。复制品位于 `build/packages/20261104-release5/`，不链接另一套环境。
- **配置/可移动性**：安装版 bundle ID 为 `org.renderdoc.qrenderdoc.metal.release`，与开发版及另一安装版分开。去掉开发 App 的 LSEnvironment 绝对路径；启动包装器使用用户 Application Support/Caches 独立目录，按当前 App 位置生成专用 Vulkan manifest。保留 JSON pretty 格式及未转义斜杠，兼容既有 CheckVulkanLayer 的前 1KiB 文本解析。没有重写共享的用户级 Vulkan manifest；镜像从新的只读挂载路径启动后 NeedVulkanLayerRegistration(None)=false。
- **运行验证**：两套打包副本实际启动，并从界面加载 GL/Vulkan 捕获；本环境最终只读 DMG 挂载后再次实际启动，加载 `v1-vulkan_003_texture_d_frame4.rdc`，GUI 显示 No problems detected 且 Texture Viewer 画面可见。原生环境打包副本另验证 GL 修复后的完整石像与 ImGui。内置 Python 实测 json/ssl/sqlite3/zlib/lzma/ctypes/encodings/renderdoc 导入成功，sys.prefix、标准库均来自 App 内，未回退 Homebrew。日志 `2026-11-04-01-dmg-python.json`。
- **镜像和签名**：hdiutil create（UDZO/HFS+）与 verify 成功；只读挂载后 198 个普通文件逐个 SHA-256 与 staging 一致；codesign --verify --deep --strict 在启动前后均通过。测试挂载点已卸载，没有安装到 /Applications。本机无 Developer ID signing identity，使用 ad-hoc 签名，未做 Apple 公证；要求 Apple Silicon/macOS26.0+，未在其他 Mac 或旧系统验收。
- **打包问题处理**：保留 stage1～5 日志/副本。初版将 dylib 自身 install ID 当依赖，随后修正；实际启动发现 macdeployqt 漏带 Brotli/SharpYUV 的 @rpath 间接依赖，补齐并增加校验。Python 写 __pycache__ 会破坏签名，改为 zip 标准库，启动后签名保持。独立解释器须取 Python.app 内真实程序，不能复制 Homebrew bin 的二次启动器；最终 stage5 对此做定点替换、重签并实测，通过后才制作 DMG。
- **边界**：本批验收打包、依赖、架构、签名、可移动启动及既有捕获加载/画面显示；未重新运行所有采集/Shader Debug GPU 用例，未新验收 Instruments、Developer ID、公证、网络证书或其他机器。Metal GPU trace 版仍依赖外装 Xcode 做外部 GPU 回放；原生 Metal 指令调试仍需 Apple Metal 编译器，没有把开发工具链打进 DMG。
- **备份/回退**：改前文档在 `build/source-backups/macos-dmg-v1/files/`；新增本环境独立 `scripts/package-macos-release.py`。增量补丁 `doc/patches/macos-release-dmg-v1.patch` 以环境根反向 dry-run；后续审查再回退脚本/文档，安装产物独立保留。最终报告/文件哈希在 `2026-11-04-01-dmg-verified.json` 和 `...-dmg-file-manifest.json`。
