# Metal 开发版本 v1

- 日期：2026-11-03（北京时间）
- 上游源码基线：RenderDoc 1.47
- 版本目标：建立不影响原 GL/Vulkan 环境的独立 Metal 开发环境，合并通用修复，保留现有抓帧能力，为内部回放后端开发提供基线。
- 状态：环境建立与本轮构建/回归已完成；RenderDoc 内部原生 Metal replay 尚未实现。
- 对应分析：doc/renderdoc_metal.md 的 v1 条目；版本索引 doc/renderdoc_metal_versions.md。

## 修改功能和具体内容

| 类别 | 文件/目录 | 功能与内容 |
| --- | --- | --- |
| GL 修复合并 | renderdoc-1.47/renderdoc/driver/gl/gl_replay.cpp | 沿用普通 2D proxy texture 支持检测，避免 Apple 驱动查询问题 |
| Vulkan 修复合并 | renderdoc-1.47/renderdoc/driver/vulkan/vk_core.cpp、vk_posix.cpp、wrappers/vk_device_funcs.cpp | 沿用 portability enumeration/subset 白名单、回放扩展补齐及 instance flags |
| 已有 Metal 桥接迁移 | 顶层及 renderdoc CMakeLists.txt、core/core.cpp、os/posix/posix_process.cpp、driver/metal/metal_native_capture.mm | native capture 开关与实验包装器互斥；MTL_CAPTURE_ENABLED、真实对象 hook、frame capturer、MTLCaptureManager 和 GPU trace RDC 容器迁入本环境；功能语义未改成内部 replay |
| Metal 打开路径迁移 | qrenderdoc/Code/AppleUtils.mm、Windows/MainWindow.cpp、Windows/Dialogs/LiveCapture.cpp | 沿用 trace 安全解包、打开 Xcode 和 native 支持说明 |
| 配置隔离 | renderdoc/os/posix/apple/apple_stringio.cpp、qrenderdoc/Code/Interface/QRDInterface.cpp | core 和 UI 支持独立绝对路径 RENDERDOC_CONFIG_DIR，无环境变量时保留原行为 |
| 窗口识别 | qrenderdoc/Windows/MainWindow.cpp | 读取 RENDERDOC_WORKSPACE_NAME，将 Metal v1 标记加入标题，便于两套 UI 同时运行 |
| 构建 | build-renderdoc-macos.sh、build/ | 只构建本环境内部源码，在本环境创建活跃缓存/输出；使用独立 SWIG ZIP，默认 experimental OFF/native ON |
| 启动与 CLI | environment.json、open-renderdoc.command、run-renderdoc.command、scripts/workspace.py、run-renderdoc.py | 选择自己的 build、runtime profile、Vulkan ICD/implicit layer；允许打印实际环境方便核查 |
| 打包 | scripts/prepare-macos-runtime.py | 复制本环境 loader/MoltenVK 和 core，生成独立 manifest，写入唯一 bundle ID、显示名和 LSEnvironment；不修改兄弟 build |
| 分析与回归 | scripts/analyse-capture.py、smoke-capture.py | Python 只导入本地 build/lib；真实样例捕获测试使用与注入库匹配的私有测试 manifest，保存报告并结束自身测试进程 |
| 文档与版本 | AGENTS.md、README.md、doc/renderdoc_metal.md、renderdoc_metal_versions.md、本文件 | Metal 从 v1 独立记录；迁移前历史只作为 history 快照，不继续写到原环境 |

## 编译和验证

- 最终构建：./build-renderdoc-macos.sh 退出 0；日志 2026-11-03-142336-configure.log / build.log。第一次沙箱图标生成失败记录保留，没有修改图标生成代码。
- GL/Vulkan 四个修复文件与原环境完全相同、inode 不同；活跃缓存、源路径和 dylib 已审计，无兄弟环境依赖。
- Vulkan 新抓第 4 帧并回放成功；原历史捕获回放成功。
- OpenGL 32×32 image viewer 回放成功，local_renderer=OpenGL；不把它报告为 GL 应用捕获验证。
- Metal 指定样例在本环境新抓第 4 帧成功，52,725,248 字节，API=Metal Active。仍为 Xcode GPU trace 类型，不支持 RenderDoc 内部回放。
- 独立两套 UI 启动通过；本环境 core 配置读取 runtime/config，窗口 Metal v1。App core 与 build/lib SHA 一致。
- 原环境源码冻结前后 SHA 完全相同，证明 Metal 环境验证未改动原源码。详细 JSON 与 native 日志在 doc/logs。

## 文件保留与回退依据

- 合并前目标文件：build/source-backups/v1-before-merge/；合并前后 SHA：doc/logs/v1-source-merge.json。
- 本轮配置隔离修改前文件：build/source-backups/v1-isolation/；源码增量：doc/patches/metal-v1-workspace-isolation.patch。
- 相对上游 ZIP 的完整 Metal v1 源码差异：doc/patches/metal-v1-full-source.patch，包含 GL/Vulkan、已有 native bridge 和配置隔离。
- 迁移前混合文档：doc/history/；旧模块构建缓存：build/archive/pre-isolation/，绝对路径已过时，不作为活跃编译目录。
- 版本文件与脚本均保存于本环境；后续回退先核对新增修改，只恢复相应文件，不能覆盖兄弟环境或直接复用旧 CMakeCache。

## 原下一阶段计划（已由最新职责规则取代）

在本环境开展真实 Metal backend 的 API/资源清单及初始状态验证，实际形成下一里程碑时再建立 v2 文档。v1 不宣称完成 shader 单步调试、逐 Draw replay、Metal Pipeline State 或完整 IReplayDriver。

## 职责规则补充｜2026-11-03

用户最新指定：本目录负责 GPU trace 采集及 Xcode/Instruments 外部分析；RenderDoc 内部 Metal 回放后端改在兄弟 `renderdoc-1.47/` 实现。本文保留 v1 已完成的迁移、构建和验证事实；此前把内部后端安排在本目录的未来计划不再执行。

当前已验证 Xcode Metal GPU Capture/Replay；Instruments 的分析/采集流程须独立验证。本次只更新规则和文档，未新增源码功能或重建产物，开发版本仍为 v1。后续本目录 v2/v3 里程碑围绕 GPU trace 和外部分析工具流程记录。


## 2026-11-04-01｜Mac Arm64 Release 安装包 v1

- **修改功能**：新增本环境 `scripts/package-macos-release.py`，将本环境现有 arm64 Release 打成可迁移、可共存的 DMG。仅修改打包脚本与文档，未修改 RenderDoc C++ 源码、构建缓存或原 App；开发功能版本仍保持本环境当前 v1。
- **脚本内容**：staging 拷贝；部署 Qt/Python/Vulkan/MoltenVK；递归重定位依赖、检测遗漏 @rpath；压缩 Python 标准库以避免缓存破坏签名；内置真实解释器生成当前安装位置的私有 Vulkan manifest；安装版独立 ID/profile；ad-hoc 重签、137 个 Mach-O 架构/依赖/symlink 审计；hdiutil 镜像创建/校验与 SHA-256。支持 `--stage-only` 分开做运行检查、`--image-from-stage --tag <同一tag>` 封装已签名副本；不覆盖已有 DMG。
- **最终安装文件**：`install/RenderDoc-1.47-Metal-GPU-Trace-macOS-arm64-20261104.dmg`，46.89 MiB，SHA-256 `10d25167c53acdfdd97a2ad3a548b1330b23f29e2a91be1f522e1d1bf5e2721d`。内部 stage5 是本次打包迭代号，不是 RenderDoc 功能 v5。最终文件名已整理为日期命名；中间 manifest 移到 build/packages/manifests，install 仅保留最终镜像、校验和说明。
- **验证**：只读镜像挂载/198文件哈希对比、启动前后完整签名、内置 Python/依赖与私有 Vulkan 层、GUI捕获加载和纹理显示通过；具体对象/边界见分析记录。本机没有 Developer ID 身份，未公证；最低 macOS26.0/Apple Silicon。未重新编译 C++ 或重跑全部功能测试，不把打包验收当成新增后端能力。
- **复打包**：在本环境根执行 `python3 scripts/package-macos-release.py`（需要当前 Release、Homebrew Qt5/Python3.11 部署输入、macOS codesign/hdiutil；终端须具备镜像设备访问权限）。安装后的 App 已内置所需运行库，不要求安装 Homebrew。备份与增量 patch 同本批分析记录。


## 2026-12-18-01｜Mac arm64 Release 构建与安装包

- **功能/回归**：`ENABLE_METAL=OFF`、`ENABLE_METAL_NATIVE_CAPTURE=ON`，GL/Vulkan 保留。`scripts/analyse-capture.py` 的 OpenGL/Vulkan GPU 加载回放通过（`logs/2026-12-18-xcode-{gl,vulkan}.json`）；安装 App 内同样完成事件切换/纹理重复读回。初次误调用本环境不存在的 verify-opengl-texture.py 的日志保留，之后改用本环境已有分析脚本并通过；不把该失败标为通过。本次没有 C++/构建/打包代码修改，也未重新采集 trace、执行 Xcode GPU 回放或 Instruments 分析；不宣称新增内部 Metal 后端能力。

- **产物**：`install/RenderDoc-1.47-Metal-GPU-Trace-macOS-arm64-20261218.dmg`，SHA-256 `40eaf4c88c7b404454d0fd117c4a8d3d876fe9d171b602ae80396d606f7ce9c9`；macOS 26.0+ / Apple Silicon / ad-hoc，未公证。
- **验证**：全新 Release 编译、137 个 Mach-O 审计、strict 签名、DMG 校验、只读镜像198文件/37链接比对和迁移后 Qt/内置 Python/真实 GPU 回放通过。测试范围/失败记录/日志及备份见本环境分析文档同日条目。完整交互 UI、新应用捕获、全 API 覆盖均未验收。
