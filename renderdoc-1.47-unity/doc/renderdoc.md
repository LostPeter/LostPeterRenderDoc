# RenderDoc 分析与编译记录

本文件保存每次分析、编译、排错和处理后的总结。所有路径相对于工作区根目录，按北京时间日期与任务编号追加，保留历史记录。

## 2026-11-03-01｜建立 macOS 编译与分析规则

- **目标与范围**：以用户指定的 `renderdoc-1.47/` 为源码基线，创建根目录 `AGENTS.md`，规定 macOS 编译分析流程及分析、修改记录的归档要求。
- **环境与源码基线**：工作区为 `/Users/jianweidou/Projects_Codex/RenderDoc`；`renderdoc/api/replay/version.h:96`、`:97` 的版本宏为 1、47。此处文件位于 `renderdoc-1.47/` 内。未联网核查上游最新版本；未检查本机工具链、SDK 或依赖安装情况。
- **分析依据**：阅读源码中的 `README.md`、`docs/CONTRIBUTING/Compiling.md`、`docs/CONTRIBUTING/Dependencies.md`、顶层与相关模块 CMake 文件，以及 `util/buildscripts/scripts/compile_macos.sh` 和 `prepare_deps_macos.sh`。
- **执行操作**：在工作区使用 `pwd`、`ls`、`rg --files`、`rg -n`、`sed`、`cat` 检查目录、规则及构建依据；读取命令均成功。创建 `AGENTS.md`、本文件和 `doc/renderdoc_v1.md`，未执行配置或编译，无编译日志。
- **已确认结论**：
  - 本地 Mac 编译说明标注支持仍处于早期阶段，尚不能用于调试且未获官方支持。
  - 顶层 `CMakeLists.txt:9` 要求 CMake >= 3.23.0，比依赖文档列出的 3.20 更严格；Apple 部署目标默认是 12.00。
  - 本地 Mac 依赖说明列出 Xcode >= 12.2、Qt 5 >= 5.15.2，以及 autoconf、automake、pcre；Qt UI/Python 绑定还涉及 Python 开发组件与定制 SWIG。
  - Apple 配置强制关闭 GLES/EGL，Metal 默认关闭。源码存在相关实现不代表已验证可用。
  - Mac 编译脚本还包含 Android 构建流程，不宜直接作为仅编译 Mac 的通用入口。
- **处理结果**：规则要求每次分析处理后更新本文件；每次源码修改后，同时更新本文件和 `doc/renderdoc_v1.md`，记录功能、具体改动、影响与验证。
- **源码修改**：无。本次仅创建工作规则与记录文档。
- **验证情况**：静态核对版本宏、构建选项与文档内容；未安装依赖、未运行 CMake、未编译、未进行启动或捕获/回放验证。`AGENTS.md` 中的命令是待验证模板。
- **剩余问题与下一步**：实际编译任务开始时，先核查主机/目标架构、Xcode、SDK、CMake、Qt 与 Python 路径及版本，再按独立构建目录执行配置与编译。

## 2026-11-03-02｜本机 Mac 编译、启动与分析验证

- **目标与范围**：在本机编译 `renderdoc-1.47/`，启动 Qt 界面，检查 CLI、Python 绑定和实际 GPU 分析路径。
- **环境**：macOS 26.6（25G72），arm64 原生进程，Xcode 27.1（27A9275），Apple Clang 21.0.0，macOS 27.0 SDK，CMake 3.30.9，Unix Makefiles；GPU 日志识别为 Apple M5 Pro。源码来自 ZIP，无 `.git` 元数据；界面显示 `NO_GIT_COMMIT_HASH_DEFINED` 和 Unstable 属于此基线的默认构建标识。
- **依赖**：本次安装 Qt 5.15.19、Python 3.11.17、autoconf 2.73、automake 1.19、PCRE 8.45、MoltenVK 1.4.2、Vulkan Loader 1.4.363.0 及其 Homebrew 依赖。既有 Python 3.13 保留，构建显式使用 Python 3.11。环境快照位于 `doc/logs/2026-11-03-environment.json`。
- **配置与编译**：初始配置与编译命令分别保存在 `doc/logs/2026-11-03-configure-01.log`、`2026-11-03-build-01.log`。首次核心库、CLI 和绑定构建成功，但 Quick Look 生成图标受沙箱限制导致总退出码为 2；沙箱外重试 `2026-11-03-build-02.log` 退出码为 0，Qt 应用构建成功。
- **部署目标**：上游默认 12.00，但本机 Homebrew Python 库最低要求 macOS 26.0；最终本机构建脚本使用 `CMAKE_OSX_DEPLOYMENT_TARGET=26.0`，不承诺该产物支持 macOS 12。
- **首次运行**：通过 `open` 启动并在实际 UI 中确认主窗口、Event Browser、Texture Viewer、Pipeline State 和 Launch Application。首次 Analytics 对话框选择不收集/提交统计。Python 模块可导入，版本 1.47，格式列表为 `rdc`、`chrome.json`、`xml`、`zip.xml`；CLI 版本查询退出码为 0。
- **分析发现**：
  - 沙箱内不能创建 OpenGL 上下文；沙箱外可创建上下文，随后暴露 query2 兼容层缺失两项查询的问题。普通 16×16 PNG 因此无法创建代理纹理；详细日志在 `doc/logs/2026-11-03-image-replay-native.log`。
  - 本机存在指向旧 Vulkan SDK 1.3.290.0 的 `VK_DRIVER_FILES` / `VK_ICD_FILENAMES`，启动和分析辅助脚本仅为当前进程改用配套 ICD，不修改系统配置。但 Vulkan 实例创建仍返回 `VK_ERROR_INCOMPATIBLE_DRIVER`，尚不能认定该后端可用。
  - OpenGL 4.1 缺少 compute/image load-store 等能力，日志报告直方图、min/max、mesh picking、quad overdraw、2DMS save/load 等功能受限。
  - Release 的 `renderdoccmd test unit` 返回 0 但未执行单元测试：`common/globalconfig.h` 将单元测试绑定到开发构建，`3rdparty/catch/catch.cpp` 的 Release 实现直接返回 0。
- **源码修改**：详见 `doc/renderdoc_v1.md` 中 `2026-11-03-02`；可审阅补丁为 `doc/patches/macos-image-proxy.patch`。
- **最终验证结果**：
  - `./build-renderdoc-macos.sh` 最终退出码为 0，核心库、CLI、Qt UI、Python 模块全部编译完成。最终日志为 `doc/logs/2026-11-03-131101-configure.log` 和 `2026-11-03-131101-build.log`。
  - `renderdoccmd --version` 退出码为 0；其输出中的 `x64` 是上游按指针宽度硬编码的标签，实际 Mach-O 架构为 arm64。架构检查结果保存在 `doc/logs/2026-11-03-final-architectures.log`。
  - 修复后的 16×16 PNG 回放成功；最终构建的 1024×1024 `logo.svg.png` 同样回放成功，返回一个根事件、一个 sRGB 纹理，实际 `local_renderer=OpenGL`。JSON 结果为 `doc/logs/2026-11-03-final-image-analysis.json`，诊断为 `doc/logs/2026-11-03-final-image-analysis-native.log`。图像包装器的 `pipeline=D3D11` 是上游 ImageViewer 的固定占位值，不能据此认定 Mac 支持 Direct3D 回放。
  - 用 `./open-renderdoc.command <示例图像绝对路径>` 启动最终应用，在实际 UI 中核对 Texture Viewer 图像显示、1024×1024 尺寸、sRGB 格式和 `loaded. No problems detected.` 状态，应用保持打开。
  - 应用内的核心 dylib 与 `build/.../lib/` 中的对应库哈希一致；`Info.plist` 最低版本为 26.0。Qt/Python 仍动态依赖本机 Homebrew 安装，本产物是本机开发构建，尚未制作自包含分发包。
  - 辅助脚本通过语法检查，补丁通过反向应用的 dry-run 检查；相对原 ZIP，仅上游 `renderdoc/driver/gl/gl_replay.cpp` 内容有变化，没有缺失文件。
- **排错补充**：最终脚本解决了复制 Homebrew 只读运行库时再次运行失败的问题。开发中一次正在运行的脚本被编辑，导致读取后续内容时出现 EOF 错误；重新运行完整脚本后退出码为 0。原始失败日志保留用于追溯。
- **剩余限制**：实际 `.rdc` 捕获和回放需要目标文件/程序继续验证；Vulkan 实例初始化仍失败，捕获层也未注册，不宣称 Vulkan 可用；Metal 保持默认关闭；PySide2 未安装，嵌入式 Python 中的 Qt 对象访问不可用。OpenGL 高级能力限制见上述日志。Qt 5 对较新 SDK 发出的警告保留，未通过屏蔽警告掩盖。

### 本机使用入口

以下命令从工作区根目录执行。启动脚本也可以在 Finder 中双击。

```sh
# 重新配置、编译并准备运行时（已验证）
./build-renderdoc-macos.sh

# 启动图形界面
./open-renderdoc.command

# 打开捕获文件或图像；请替换为实际存在的文件路径
./open-renderdoc.command /absolute/path/to/capture.rdc

# 使用配套 Python 3.11 分析；未经过 GPU 验证的文件可能返回回放错误
/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/analyse-capture.py \
  /absolute/path/to/capture.rdc --log-file doc/logs/capture-analysis.log

# 仅解析元数据，跳过该文件的 GPU 回放
/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/analyse-capture.py \
  /absolute/path/to/capture.rdc --metadata-only
```

产物位置：`build/macos-arm64-make-release/bin/qrenderdoc.app`、`bin/renderdoccmd`、`lib/librenderdoc.dylib`、`lib/renderdoc.so`（后三项同属该构建目录）。

启动与分析脚本仅对当前进程设置 Vulkan ICD 路径；不修改用户 shell 配置。复制 `.app` 到其他位置之前，应重新检查运行库依赖。分析真实帧时需要提供 `.rdc` 文件路径，或目标程序路径与图形 API。

## 2026-11-03-03｜修复 LostPeterVulkan API None 与 Capture 禁用

- **目标**：修复通过 RenderDoc 启动 `/Users/jianweidou/Projects_Test/LostPeterVulkan/Bin/MacOS/vulkan_003_texture_d` 后 API 显示 None、Capture 按钮不可用的问题，并验证真实 Vulkan 帧的捕获和回放。
- **环境与范围**：沿用上一条的 arm64 Mac 构建。目标为 arm64，链接 Vulkan SDK 1.3.290.0 的 loader dylib 及 Vulkan framework；RenderDoc 使用本机已准备的 MoltenVK 运行时。本次未修改目标项目源码或其二进制文件。
- **根因与证据**：
  1. 原始注入日志中已出现 `Registering Vulkan hooks` 和 target control handshake，说明 RenderDoc 注入及控制连接成功；但用户级捕获层 manifest 尚未注册，界面明确提示 Vulkan capture is not configured。
  2. 在 RenderDoc UI 中选择注册捕获层，并选择用户级安装后，manifest 写入 `~/.local/share/vulkan/implicit_layer.d/renderdoc_capture.json`，准确指向当前 `.app/Contents/lib/librenderdoc.dylib`。该位置属于 [LunarG 文档列出的 macOS 层发现目录](https://vulkan.lunarg.com/doc/view/latest/mac/LoaderLayerInterface.html#macos-layer-discovery)。未进行系统级安装。
  3. 重新启动后，目标日志明确报 `VUID-VkInstanceCreateInfo-flags-06559`：目标设置了 `VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR`，但启用扩展中缺少 `VK_KHR_portability_enumeration`。RenderDoc 的扩展过滤列表未包含 portability 扩展，导致应用枚举时看不到该扩展并在实例创建阶段失败，尚未进入可捕获的 Present 阶段。
  4. 本地源码确认 RenderDoc 回放实例创建时 flags 固定为 0，同样不满足 MoltenVK 的 portability 枚举要求。相关规则见 [MoltenVK 官方说明](https://github.com/KhronosGroup/MoltenVK#using-moltenvk-with-the-vulkan-loader)。
- **修复内容**：仅在 Apple 分支允许枚举 `VK_KHR_portability_enumeration` 和 `VK_KHR_portability_subset`；回放时按实际驱动支持补齐所需实例/设备扩展，并在启用 enumeration 扩展时设置对应实例 flags。源码详见修改记录 `2026-11-03-03` 和 `doc/patches/macos-vulkan-portability.patch`。
- **构建**：执行 `./build-renderdoc-macos.sh`，退出码 0；配置及编译日志为 `doc/logs/2026-11-03-131953-configure.log`、`2026-11-03-131953-build.log`。应用内核心库与 `build/.../lib/` 中核心库 SHA-256 一致：`4864f577de3b77b811fb48824dcecf6bf2d6cc47f2b9aec7887473eb61101028`。
- **差异核查**：Vulkan 补丁的反向应用 dry-run 通过；相对原始 ZIP，工作区累计仅修改上次的一个 OpenGL 文件及本次三个 Vulkan 文件，没有缺失源文件，详见 `doc/logs/2026-11-03-vulkan-source-diff.json`。
- **实际验证结果**：
  - 重启修复后的 RenderDoc，使用上述可执行文件路径，工作目录设为其所在的 `Bin/MacOS`，正常 Launch。
  - 会话 PID 12285 显示 `Established API: Vulkan (Active)`，立即抓帧、延时抓帧和指定帧按钮均可点击。
  - 实际点击 Capture，获得第 1684 帧，大小 1,189,381 字节。捕获流程日志包含 `Starting capture`、`Finished capture`、`Written to disk`。
  - 将捕获文件保留为 `doc/captures/vulkan_003_texture_d_frame1684.rdc`，SHA-256 为 `5feb73ebc3900405cd4172231df58144f2f406a8db63b2354da2698c0abc434d`。
  - 在 Qt UI 中打开捕获，事件列表包含 render pass、command buffer 和 `vkQueuePresentKHR`；状态栏显示 `loaded. No problems detected.`；Texture Viewer 显示目标的实际纹理画面，交换链输出为 2560×1440、`B8G8R8A8_SRGB`。
  - 独立执行 Python 回放检查：`/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/analyse-capture.py doc/captures/vulkan_003_texture_d_frame1684.rdc --log-file doc/logs/2026-11-03-vulkan-frame1684-replay-native.log`，退出码 0；`OpenFile` / `OpenCapture` 均成功，`pipeline` 与 `local_renderer` 均为 Vulkan，读到 5 个根事件、7 个缓冲区和 6 个纹理。结果位于 `doc/logs/2026-11-03-vulkan-frame1684-analysis.json`。
- **保留日志**：`doc/logs/2026-11-03-capture-before.log`、`2026-11-03-target-before.log` 是修复前证据；`2026-11-03-target-capture-fixed.log`、`2026-11-03-vulkan-capture-and-ui-replay.log` 是成功启动、捕获和 UI 回放证据；Python native 日志另存。
- **结论与适用范围**：本条更新此前 `2026-11-03-02` 中“Vulkan 实例初始化失败、真实 .rdc 未验证”的状态：当前目标已完成真实 Vulkan 捕获和回放验证，API None / Capture 禁用问题已解决。应用及目标会话保持打开，便于继续分析。
- **剩余限制**：MoltenVK 仍会对部分调试辅助管线、primitive restart、整数附件混合、可选特性等输出警告；日志保留，没有通过屏蔽警告来宣称所有调试功能完整可用。本次未实现 portability subset 可选 feature/property 结构的额外序列化，也未验证其他 Vulkan 程序或 Metal 原生捕获。

后续复现：运行 `./open-renderdoc.command`，在 Launch Application 中选取同一可执行文件并设置其工作目录，再点击 Launch；捕获层注册为用户级持久配置，当前安装路径不变时无需重复注册。若更换或移动 RenderDoc 安装路径，需要重新检查注册文件的 library_path。

## 2026-11-03-04｜原生 Metal API None / Capture 禁用：实现 GPU trace 捕获

- **目标**：让 `/Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS/metal_003_texture_d.app` 从 RenderDoc 启动并可点击 Capture，获得可分析的 Metal 捕获。
- **环境与基线**：RenderDoc 1.47 本地源码，无 Git 元数据；macOS 26.6、原生 arm64、Apple M5 Pro；沿用前条的 Xcode 27.1 / SDK 27、Apple Clang 21、CMake 3.30.9、Qt 5.15.19、Python 3.11.17。目标二进制为 arm64，使用 Metal/MetalKit 和 LostPeterMetal 动态库。本次没有修改目标应用、Info.plist 或目标项目源码。
- **已确认根因**：原有构建关闭 `ENABLE_METAL`，因而没有原生 Metal 设备/呈现的捕获提供者。1.47 中已有实验性 Metal 包装代码，但 `metal_replay.h` 没有完整 `IReplayDriver`，多项接口仍为 `METAL_NOT_HOOKED()`；目标使用的预编译 `newLibraryWithData:error:` 等接口也不完整。单纯打开开关并不能提供完整的 RenderDoc Metal 捕获/回放。
- **独立编译实验**：在 `build/macos-arm64-make-metal-release/` 配置实验性 `ENABLE_METAL=ON`，并执行 `cmake --build build/macos-arm64-make-metal-release --target rdoc_metal --parallel 8`，配置与模块编译退出码均为 0。日志 `doc/logs/2026-11-03-metal-configure-01.log`、`2026-11-03-metal-driver-build-01.log`。这只证明实验模块可编译，不代表回放可用。当前两个 Metal 后端互斥，重新配置该实验目录须传 `-DENABLE_METAL_NATIVE_CAPTURE=OFF`。
- **实现选择与范围**：增加独立的原生 Metal GPU trace 捕获后端 `ENABLE_METAL_NATIVE_CAPTURE=ON`，保持原实验性 `ENABLE_METAL=OFF`。从 RenderDoc 的 Capture 按钮调用 Apple `MTLCaptureManager`，以 `.gputrace` 捕获真实 GPU 命令和资源。Metal 的回放、纹理/管线/命令分析由 Xcode 执行。**没有实现 RenderDoc 自身的 Metal RDC 回放驱动**，UI 明确显示这一限制，Python 元数据仍如实返回 `local_replay_support=Unsupported`。
- **依据**：Apple 官方 [Capturing a Metal workload programmatically](https://developer.apple.com/documentation/xcode/capturing-a-metal-workload-programmatically) 与 [MTLCaptureManager](https://developer.apple.com/documentation/metal/mtlcapturemanager)，查询日期 2026-11-03。macOS 14 及以上可在设备创建前设置 `MTL_CAPTURE_ENABLED=1`；抓取范围要求命令缓冲区在 start 后创建、stop 前提交。本实现于下一帧 commandBuffer 创建前开始，下一次呈现后的 commandBuffer 创建前等待已提交缓冲区完成并结束。
- **具体处理**：注入子进程环境设置 `MTL_CAPTURE_ENABLED=1`；拦截设备枚举及常用 queue/buffer/present 接口，同时传回真实 Metal 对象；发现实际呈现后注册 Metal frame capturer、上报 `Metal (Active)` 并启用 Capture。回放进程与检测到 MoltenVK 的目标只透传 Metal 调用，保留 Vulkan 层和回放路径。
- **保存格式**：将 Apple GPU trace 目录的 `NSFileWrapper` 序列化数据放入 RDC 自定义 section `metal/native-gputrace-filewrapper`，版本 1，LZ4 压缩；RDC 要求首个 section 为 FrameCapture，因此先写入 `RDOC_NATIVE_METAL_TRACE_V1` 标记。这是原生 trace 的运输容器，不是标准 Metal replay 命令流。RenderDoc 的 Save 保存完整容器；Open 解包为 `.gputrace` 并用系统文件关联打开 Xcode。解包验证文件名、深度和链接，只允许指向包内同级普通资源文件的相对链接。成功打包后移除本次生成的临时 trace；失败时保留原件并记录位置。
- **编译排错**：初次 UI 编译遇到 Objective-C 的 NSView/CALayer 与公共 replay 头类型冲突，改用原始字节与 `std::string` 跨 Objective-C++ 边界；首次启动修复了 replay 进程跳过 RegisterHooks 时真实 Metal 函数指针未初始化的问题；首次捕获修复了 RDC 首 section 要求及 `FinishCaptureWriting` 已取得文件对象所有权造成的重复释放；首次打开修复 Apple trace 包内合法相对链接被拒绝的问题。早期失败日志保留，不计为成功验证。
- **最终构建**：执行 `./build-renderdoc-macos.sh`，退出码 0，日志 `doc/logs/2026-11-03-135238-configure.log`、`2026-11-03-135238-build.log`。产物仍为 `build/macos-arm64-make-release/bin/qrenderdoc.app`；核心 dylib 为 arm64，构建目录及 App 内核心库 SHA-256 一致：`db7f90c18d7b104826968c07ddb8aefbe084410340540572d594d35d3abf4cab`。已有 Qt SDK 警告和插件符号链接权限提示仍保留，应用启动、解包和真实 GPU 回放已实际通过。
- **实际捕获验证**：
  - 通过 Launch Application 选择原 `.app` 路径；工作目录为其所在 `Bin/MacOS`。PID 23090 显示 `Established API: Metal (Active)`；Capture、延时、指定帧按钮启用。
  - 点击 Capture 保存第 786 帧，RDC 大小 52,729,001 字节，原生序列化 payload 为 90,919,140 字节。保存副本位于 `doc/captures/metal_003_texture_d_frame786.rdc`，SHA-256 `8fd8a4a397310c815de2e7fddf5add3b0e2873613ceb9829028ce4da380d9b60`。
  - 使用修复后的 RenderDoc 打开该 RDC，状态栏确认已解包并交给 Xcode。Xcode 27.1 中点击 Replay 后进入 `Debugging GPU Workload`，看到实际目标纹理画面及 2560×1440、RGBA8Unorm 输出；有 1 个 Command Buffer、2 个 Render Encoder、4 次 Draw、0 个 Compute/Dispatch，资源内存 114.92 MiB。原生包保留为 `doc/captures/metal_003_texture_d_frame786.gputrace`，可直接用 Xcode 打开。
  - 最终构建重新启动目标 PID 25240，再次抓取第 1502 帧并在同一会话继续抓取第 2817 帧，均完成写盘并出现在 Captures collected，程序继续呈现，按钮保持可用；成功打包后的临时 GPU trace 目录已回收。第 1502 帧保留为 `doc/captures/metal_003_texture_d_frame1502.rdc`，52,735,387 字节，SHA-256 `1269337d648f480d65d48aa8c807472a2bb7fe25a3ea66b28ea109c45162afad`。
  - 元数据检查命令：`/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/analyse-capture.py doc/captures/metal_003_texture_d_frame786.rdc --metadata-only --log-file doc/logs/2026-11-03-metal-frame786-metadata-native.log`，退出码 0，OpenFile 成功、driver=Metal、LocalReplaySupport=Unsupported，与本次能力一致。
  - Vulkan 回归：在沙箱外执行原 Python 回放命令加载 `doc/captures/vulkan_003_texture_d_frame1684.rdc`，退出码 0，OpenCapture 成功、pipeline/local_renderer=Vulkan，5 个根事件、7 个缓冲区、6 个纹理。日志 `doc/logs/2026-11-03-metal-vulkan-regression-native.log`。沙箱内尝试返回 VK_ERROR_INCOMPATIBLE_DRIVER，重试沙箱外后成功，不能把该失败归为源码回归。GL 本轮没有重新抓取或回放，原 GL 源码修改和构建选项保留。
- **证据与补丁**：`doc/logs/2026-11-03-metal-frame786-validation.json` 记录 UI 回放观测；`doc/logs/2026-11-03-metal-RenderDoc_2026.11.03_13.47.42.log` 为第 786 帧成功记录，`doc/logs/2026-11-03-metal-final-capture.log` 为最终连续捕获记录。源码补丁 `doc/patches/macos-metal-native-capture.patch` 仅包含本批增量，反向 dry-run 通过；原文件备份 `build/source-backups/metal-native/`，保留此前 GL/Vulkan 修改。
- **源码修改**：对应 `doc/renderdoc_v1.md` 的 `2026-11-03-04`。
- **使用方式**：运行 `./open-renderdoc.command`，Launch 原 Metal `.app`，工作目录设为其 `Bin/MacOS`；出现 `Metal (Active)` 后点击 Capture，选取条目 Save 保存 RDC，Open 将进入 Xcode；Xcode 如显示 Replay 按钮，点击后查看命令、纹理与管线。也可直接打开上述归档 `.gputrace`。
- **剩余限制**：这是本机指定目标验证过的原生捕获桥接，不是完整 Metal 包装/回放实现；当前不提供 RenderDoc Metal Event Browser、Mesh Viewer、shader debugger、Python replay controller 或 RenderDoc overlay/缩略图。RDC 列表没有缩略图会产生 QImage 空图警告，不影响 GPU trace 数据。多设备、多窗口、跨帧/跨队列任务、其他 queue 构造接口、无 present 的离屏计算、从启动第 0 帧抓取尚未验证，不应据此宣称所有 Metal 程序均可用。Xcode 自身显示的 transient render target storage mode 优化提示属于目标资源使用建议，并未修改目标应用来消除。

## 2026-11-03-05｜RenderDoc 内部原生 Metal 捕获、分析与回放可行性评估

### 结论和本轮范围

**技术上可行，工程上属于新增并完成原生 Metal 后端；当前仅有实验框架，无法通过启用开关或把 `.gputrace` 包装成 `.rdc` 获得完整能力。** 建议先针对 `metal_003_texture_d.app` 做 Apple Silicon / 本机 GPU / 常规 render+blit 的最小闭环，再扩大覆盖。

本轮是静态源码评估与官方资料核查，未修改源码、未重编译、未执行新的捕获/回放测试；保留 `2026-11-03-04` 的可用 Apple GPU trace → Xcode 方案。无需增加 `doc/renderdoc_v1.md` 源码修改条目。前条的 Xcode 成功结果不构成 RenderDoc 内部 Metal replay 已实现的证据。

### 已确认的本地实现状态

以下路径相对于工作区根目录，行号为本次阅读时的一基行号。

| 模块 | 可复用的部分 | 关键缺口与依据 |
| --- | --- | --- |
| 注入与对象包装 | 已有 Objective-C bridge、Metal resource ID、command queue/buffer、部分 render/blit 序列化；本项目已有 macOS 注入和窗口基础 | `renderdoc-1.47/renderdoc/driver/metal/metal_hook_bridge.mm:45` 的实验入口只列 MTLCreateSystemDefaultDevice；其他枚举入口、对象身份/引用计数/回调和未捕获对象的混用仍需审计 |
| 资源创建 | buffer、texture descriptor、部分 library/function/pipeline 有代码 | `metal_device_bridge.mm:255` 附近 depth state、`303` 附近 sampler 及后续 library data/file/url 为未接入路径；`metal_texture_bridge.mm:302` 起 replaceRegion 仍未 hooked。目标共用 MetalWindow.mm:4467 / 4554 使用 metallib 数据创建 library，采样器和 depth state 也在相同框架中创建 |
| 资源初始状态 | `metal_init_state.cpp:39` 起已有 Shared/Managed/Private buffer 读回思路 | 当前主要处理 buffer，texture 初始内容没有相应完整分支；`:161` Create_InitialState、`:166` Apply_InitialState 均未实现，不能在重开文件或切换事件时恢复 GPU 输入 |
| 真实命令回放 | 已有部分 chunk 和资源反序列化片段 | `metal_render_command_encoder.cpp:249` 的 Serialise_drawPrimitives 在读取回放分支中为空，setFragmentBuffer/Texture 等也为空；`metal_core.cpp:77` 后大量 chunk 未处理。结构中有函数名和序列化宏，不代表已经执行相应 GPU 命令 |
| 事件与资源管理 | 可复用 RenderDoc ActionDescription、ResourceManager、RDC 容器基础 | `metal_core.cpp:65 / 70` 的 AddAction/AddEvent 未实现；`metal_manager.cpp:28` 的 ResourceTypeRelease 未实现。需要事件号、pass/encoder/command buffer 层级、resource usage、生命周期和捕获引用闭包 |
| 回放驱动 | `metal_replay.h:28` 已有 MetalReplay 名称和 GetResourceDesc | 没有继承/实现 `IReplayDriver`，未形成可注册的完整 replay provider；`renderdoc/replay/replay_driver.h:134` 的 IRemoteDriver 和 `:255` 的 IReplayDriver 要求资源枚举、ReplayLog、数据读回、输出窗口、纹理显示等完整接口合同 |
| 公共 API / 绑定 | 通用资源与事件结构可复用 | `api/replay/replay_enums.h:1985` 的 GraphicsAPI 只有 D3D11/D3D12/OpenGL/Vulkan；`:2055` 的 ShaderEncoding 无 MSL/metallib。`api/replay/pipestate.h:54` 起和 replay_driver.h:163 附近的管线状态接口只有现有四类。需要扩展枚举、反射/序列化、controller、Python/SWIG 和必要的 proxy 协议 |
| Qt UI 与显示 | Event Browser、资源列表、Texture Viewer 的通用 UI 可复用 | `qrenderdoc/Windows/PipelineState/PipelineStateViewer.cpp:226` 只分派现有四个后端；需要 Metal pipeline 数据模型及 viewer。Texture Viewer 的 UI 可以复用，但底层 RenderTexture、readback、PickPixel、输出窗口仍须有真实 Metal 实现 |

文本扫描排除 `official/`、本项目新建 `metal_native_capture.mm` 和宏定义行，发现 **280 处 METAL_NOT_HOOKED 调用、5 处 METAL_NOT_IMPLEMENTED、7 处 METAL_CAPTURE_NOT_IMPLEMENTED，以及 198 行未处理 chunk 分派**。`metal_common.h:308` 中 NOT_HOOKED 默认会调用 RDCFATAL。这些是静态占位调用点计数，不能等同 280 个独立缺失 API，也不能据此计算完成百分比。统计记录为 `doc/logs/2026-11-03-metal-backend-assessment.json`。

### 建议采用的实现路线

1. **独立的真实 Metal 命令捕获模式。** 在实验包装器基础上按实际调用路径补齐，保存 resource IDs、对象创建描述、shader library 字节、初始 GPU 数据、CPU 更新、render/blit 命令和同步关系。使用独立构建目录进行开发，保留当前 native GPU trace 版本作可用入口和参考。两种模式明确选择，避免同时包装或重复记录。
2. **实现 IReplayDriver 与 Metal replay provider。** 初始化本机 Metal 设备，重建 library/function/pipeline/sampler/depth state、buffer、texture、render pass；将捕获 drawable 映射为离屏纹理。回放不依赖原 app 窗口或它仍在运行。首次只支持本机 GPU、常用格式和所需接口，遇到未支持命令应明确失败并报告，防止静默漏 draw。
3. **先完成完整一帧，再实现按事件重放。** 完整帧正确之后，建立 AddAction/AddEvent 和资源使用表，实现从初始状态重置并执行到选中的 Draw。切换事件需要重新创建 encoder、恢复 attachment 与资源状态并处理 load/store、depth/stencil、resolve 和提交同步；不能把“最终帧可画出”当成“任意事件都可回放”。
4. **接入 RenderDoc UI 的分析数据。** 新增真实 GraphicsAPI::Metal、Metal 管线状态、shader encoding/metadata 和必要的绑定支持；将资源枚举、GetBufferData/GetTextureData、RenderTexture、像素读取和 output window 接到现有 UI。第一版显示输入绑定、render targets、blend/depth/raster/viewport/scissor、shader entry point 和资源内容。普通输入 mesh 查看与 post-VS mesh 提取分别安排。
5. **后续再做高级调试。** 先扩展多样例和常见 graphics/compute，再研究 post-VS 数据、着色器源码调试、shader replacement、Pixel History、GPU counters。每项应有独立验收，无法支持的能力通过 capability 和明确消息表达，不能用空实现声称已支持。

关键数据流为：`Metal 应用 → 对象/命令捕获与资源快照 → 真正的 Metal RDC → Metal IReplayDriver → ReplayController → RenderDoc Event/Texture/Buffer/Pipeline UI`。当前 `.gputrace` 封装 RDC 仍走前条的 Xcode 打开路径；新驱动不能直接把其 payload 当作本方案的命令流，已有文件不会自动升级为 RenderDoc 可回放文件，原则上需要重新捕获。

### 目标样例适合作为第一阶段，但仍需包含 UI 绘制

前条实测场景含一个 command buffer、两个 render encoder、四次 draw，使用预编译 shader、纹理、采样器和缓冲区，范围相对清楚；应用还绘制 ImGui，因此至少要检查它使用的 indexed draw、scissor、setBytes/动态 buffer 等实际接口。共用框架文件包含的 API 不一定全部在此样例执行，第一步应在运行时采集 selector/命令及资源类型清单，结合调用栈确定范围。

建议首版覆盖：设备/queue/buffer、常用 Shared/Private buffer 更新与读回、2D 纹理及 mip 初始内容、sampler/depth state、metallib/function、render pipeline 与 render pass、viewport/scissor、vertex/fragment 的 buffer/texture/sampler 绑定、direct/indexed draw、所需 blit、present、顺序提交。首版暂不承诺 argument buffer/heap aliasing、indirect command buffer、跨队列异步同步、tile/mesh shader、ray tracing、Metal 4 新命令模型、跨 GPU/跨 OS 兼容。

### 为什么基本回放与 shader 单步调试可以分开

目标在 MetalWindow.mm 中把二进制 shader 内容传入 newLibrary。Apple 官方 [Functions and Libraries](https://developer.apple.com/library/archive/documentation/Miscellaneous/Conceptual/MetalProgrammingGuide/Prog-Func/Prog-Func.html) 说明编译库可用 newLibraryWithData 创建；函数源码未必在运行时可取得，pipeline 创建时可请求反射信息。因此可先保存 `.metallib` 字节、函数入口/常量和 pipeline 描述，在回放设备重新创建对象；这条路线不要求先反编译回 MSL。当前源码的 Serialise_newDefaultLibrary 已有保存二进制数据并重建 library 的局部实现，可作为参考，但目标使用的 newLibraryWithData 路径仍需补齐。

反射和资源绑定检查不等同于 shader 源码行号、寄存器/变量状态或单步执行。完整 shader debugging、可靠反汇编和 post-VS 提取需要额外的格式/调试信息/插桩研究；不能因为 Xcode 能完成，就推断存在可直接接入 RenderDoc 的公开回放调试接口。本轮没有验证 Apple GPU trace 的第三方完整解析/回放 API；以未验证的 `.gputrace` 转换器为主路线存在较高格式依赖和维护风险，故建议直接记录自身 Metal 命令流。

MoltenVK 的常规方向是 Vulkan 调用经 Metal 执行，它不能直接替代 Metal 应用的捕获器或将现有 Metal 调用逆向变成 Vulkan replay 数据。本项目已经成功的 Vulkan 回放可用于回归验证和显示实现参考，原生 Metal 后端仍要记录 Metal 自身状态。

### 实施规模估计（工程判断，不是已验证进度或交付承诺）

以下为 **1 名熟悉 RenderDoc、Objective-C++、Metal 的开发者全职投入**、仅 Apple Silicon 本机、限定接口、现有依赖可用的人工规划区间；阶段时间为从开始实施起的累计量，不能相加。实际 agent 的运行时长/吞吐量不能按此保证。3–5 个工作日的技术验证完成后，应根据真实缺陷和接口清单重新估算。

| 阶段 | 累计估计 | 可验收成果 |
| --- | --- | --- |
| 风险验证 | 3–5 个工作日 | 目标运行时 API 清单、一个 metallib 重建和含 CPU 写入的 texture/buffer 初始数据往返验证；锁定首版格式与接口 |
| 指定样例完整帧原型 | 3–6 周 | 真正 RDC 捕获；关闭原程序、重启 RenderDoc 后由自身 Metal 驱动完整重绘离屏帧；还不承诺完整的事件分析 UI |
| 指定样例可用分析版 | 8–14 周 | Event Browser、按 Draw 回放、Texture/Buffer 查看、基础 Metal Pipeline State；相关回归与错误处理；此阶段才满足本次“在 RenderDoc 分析和回放”的最小完整目标 |
| 扩展到多种常见 Metal 应用 | 6–12 人月以上 | 扩展常见 graphics/compute、格式和同步，建立多样例测试及版本兼容；范围增加会显著影响估计 |
| 对齐成熟后端的高级功能 | 单独立项，暂不承诺工期 | Shader debugger、Pixel History、post-VS、高级间接/光追/Metal 4 等分别研究，不能用上一个阶段的估计覆盖 |

主要不确定性在对象包装兼容、CPU/GPU 写入时序、纹理格式/存储模式、跨 encoder 的 attachment 恢复，以及公共 API/序列化/绑定变更的连锁影响。现有实验代码可以节省基础设施工作，但必须逐项审查已存在的 replay 分支，不能按文件行数或 TODO 数预估剩余完成比例。

### 建议的最小验收标准

- 在真实 Metal 命令捕获模式下生成 RDC，不依赖 MTLCaptureManager 或 Xcode 来执行回放。
- 退出目标进程并重启 RenderDoc 后，OpenCapture 成功，报告正确 Metal API；重建 shader 和资源不需要原 app 的 asset 文件。
- RenderDoc Event Browser 中有实际 pass/encoder/Draw/Present 层级，选择不同 draw 后能看到对应中间输出；反复前后切换事件不会受上一次回放的数据污染。
- Texture Viewer 显示该场景的 2560×1440 最终纹理，能检查输入纹理、颜色和 depth；Buffer Viewer 与 pipeline binding 显示正确资源、offset/stride/slot。
- 用确定性小样例验证 Clear、triangle、indexed draw、动态 CPU buffer、Private texture/blit、depth/stencil 和两 pass；与原执行结果做格式/颜色空间匹配后的像素对比。实际纹理样例的帧时间文字等动态 UI 需固定或在参考比较中单独处理。
- 未支持能力有明确错误/禁用状态，现有 GL/Vulkan 捕获与回放继续通过回归。

### 外部依据、记录和后续建议

2026-11-03 核查的 [RenderDoc 官方 README](https://github.com/baldurk/renderdoc/blob/v1.x/README.md) 未把 Metal/macOS 列为已支持的调试组合；本地 Compiling.md 也注明 Mac 支持仍处早期阶段。这佐证应按独立后端开发来安排，不能将现有原型视作成熟开关。Apple 库重建依据链接见上文；归档文档用于基本库语义，现代 SDK 的反射细节实施时应按本机头文件和当前 API 重新验证。

**建议以“针对当前样例的最小 Metal 后端”为第一目标，将 shader 单步调试等独立排期，完成风险验证后再决定扩展范围。** 本轮仅提供评估与记录，没有开始新后端实施，也没有改变当前可用构建。

## 2026-11-03-06｜整理 GL/Vulkan 原环境并建立独立 Metal 开发环境

- **用户要求与结果**：建立两个同级环境根目录。当前原环境为 `renderdoc-1.47/`，其源码在内部 `renderdoc-1.47/`，活跃构建在 `build/macos-arm64-make-release/`；Metal 环境为兄弟目录 `renderdoc-1.47-metal/`，同样拥有自己的源码、build、脚本、runtime 和 doc。后续 Metal 开发只修改 Metal 环境。
- **旧路径迁移**：旧工作区根目录的 `build/`、`doc/`、`scripts/`、构建/启动脚本移到本环境；原源码整体移到本环境的 `renderdoc-1.47/`；原 ZIP 移到 `archives/renderdoc-1.47.zip`。先前 01–05 记录中的旧绝对路径保持历史原文，以本条和 `README.local.md` 的新目录映射为准。
- **源码功能整理**：保留 GL 的普通 2D proxy texture 检查修复及 Vulkan portability 枚举/回放修复。将此前新增的 native Metal → Xcode 桥接复制到 Metal 环境后，从原环境反向应用该批增量补丁，恢复原有 core/UI/CMake/posix_process 行为并移除新增 metal_native_capture.mm；原实验 ENABLE_METAL 仍为 OFF。相对原 ZIP，原环境只有四个 GL/Vulkan 修复文件及三个配置隔离文件发生变化，没有新增 native Metal 后端。
- **构建整理**：旧混合 `build/macos-arm64-make-release` 移到 `build/archive/pre-isolation/`，只作追溯，不继续编译其中旧绝对路径缓存；旧 Metal 模块实验缓存移到 Metal 环境 `build/archive/pre-isolation/`。本环境在新位置重新配置和编译；SWIG ZIP 各环境持有独立副本，不共享编译输出。
- **运行隔离**：新增每环境 `environment.json`、`scripts/workspace.py`、`scripts/run-renderdoc.py`、`run-renderdoc.command`；重写启动器，Python 分析也选择本环境 build/lib。core 的 apple_stringio.cpp 支持 RENDERDOC_CONFIG_DIR，Qt 的 QRDInterface.cpp 支持同名配置目录覆盖；MainWindow 根据 RENDERDOC_WORKSPACE_NAME 标记窗口。未设置这些变量时保留原先默认行为，因此推荐使用本环境入口，裸 CLI/手工 Python 导入须自行设置 profile。
- **App 与 Vulkan 层**：原 App bundle ID 为 `org.renderdoc.qrenderdoc.original`，窗口为 `RenderDoc GL-Vulkan | RenderDoc ...`；Metal App 使用独立 ID。打包脚本向 Info.plist 写入独立路径的 LSEnvironment，并同步对应核心 dylib。每边在 runtime/share/vulkan/implicit_layer.d 写各自的 manifest；启动器同时设置 XDG_DATA_HOME / VK_IMPLICIT_LAYER_PATH，避免捕获层选中另一环境。该 override 的语义依据 [Khronos Vulkan Loader 文档](https://github.com/KhronosGroup/Vulkan-Loader/blob/main/docs/LoaderLayerInterface.md)，且两边真实 Vulkan 抓帧已验证。迁移前用户级全局 manifest 指向旧 build，已保存 `doc/logs/2026-11-03-06-global-layer-before.json` 并一次性改指本原环境 App 内 dylib；Metal 不靠修改该全局文件切换环境。
- **环境复核**：macOS 26.6 (25G72)、arm64、Xcode 27.1 (27A9275)、SDK MacOSX27.0、Apple Clang 21.0.0、CMake 3.30.9、Qt 5.15.19、Python 3.11.17，与迁移前一致。本轮重新执行了对应版本检查。
- **编译**：第一次在沙箱内运行新构建，核心/绑定完成，但 Quick Look 生成 .icns 被沙箱拒绝，退出码 2，日志 `2026-11-03-141813-{configure,build}.log`。随后沙箱外执行 `./build-renderdoc-macos.sh`，退出码 0，日志 `2026-11-03-142332-{configure,build}.log`；未修改第三方图标生成代码绕过失败。运行时与独立 manifest 已生成。`renderdoccmd --version` 的既有 x64 字样表示该实现的 64-bit 标签，实际产物与 Python 架构检查为 arm64。
- **实际验证**：
  - 原环境新抓 Vulkan 目标 PID 60328、第 9 帧，1,190,062 字节，API=Vulkan、supported/presenting=true；测试只关闭自身启动的进程。副本 `doc/captures/vulkan_003_texture_d_isolated_frame9.rdc`，控制和 native 日志 `doc/logs/2026-11-03-06-vulkan-capture{.json,.native.log}`。
  - 新第 9 帧的 Python OpenCapture 成功；结果 `doc/logs/2026-11-03-06-fresh-vulkan-replay.json`。历史第 1684 帧回放也成功，仍读到 5 个根事件、7 个缓冲区、6 个纹理。
  - 用本环境资源 page_white_stack@2x.png 验证 OpenGL image viewer，OpenCapture 成功，local_renderer=OpenGL，32×32 RGBA8 sRGB。image viewer 通用 pipeline 字段为 D3D11，不能把该字段误写成实际 D3D11 回放。本轮未重新捕获一个 GL 应用。
  - 两套 UI 同时启动并显示各自名称；core 日志分别读取各自 runtime/config/renderdoc.conf。原环境首次启动已选择不收集/提交统计数据。LaunchServices 的 LSEnvironment 已写入，实际 UI 测试通过本环境启动器执行。
  - 源码四个 GL/Vulkan 修复文件在两边 SHA-256 相同但 inode 不同；活跃 CMake_HOME_DIRECTORY、cache、compile_commands、SWIG 包和 runtime manifest 均指本环境。App 内 dylib 与 build/lib 相同，SHA-256 `0dbe619a8dfd852bc991cd8b56f1f004a81212950681794f8ec2fa5d0de8f0f4`。证据 `doc/logs/2026-11-03-06-isolation-verified.json`。
- **源码修改记录**：对应本环境 `doc/renderdoc_v1.md` 的 `2026-11-03-06`。补丁 `doc/patches/macos-workspace-isolation.patch` 为本轮通用源码增量；`macos-original-full-source.patch` 为相对原 ZIP 的最终源码差异。
- **后续边界**：原环境后续专注原始功能；Metal 的新分析与版本记录只写兄弟 Metal 环境 `doc/renderdoc_metal.md` / `renderdoc_metal_vN.md`。本次属于环境拆分，不表示 RenderDoc 内部 Metal replay 已完成。现有系统 Homebrew/Xcode/SDK 是共同工具依赖，源码和可写构建/profile 不共享。

## 2026-11-03-07｜用户修订两套环境的 Metal 职责

- **最新规则**：`renderdoc-1.47/` 保留 GL/Vulkan 等已有功能，并在本环境内部源码与 build 实现 RenderDoc 自身的原生 Metal 捕获、分析及回放；`renderdoc-1.47-metal/` 负责 Metal GPU trace 记录及供 Xcode/Instruments 外部工具分析的帧和流程。
- **取代的旧安排**：2026-11-03-06 及此前文档中“后续所有 Metal 开发只在 renderdoc-1.47-metal”“原环境只做 GL/Vulkan”的职责限制不再适用。历史已完成的编译、捕获和隔离验证保留，未来任务以本条及 AGENTS.md 为准。
- **继续遵守的隔离**：两套源码、build、runtime/profile、启动器及开发记录独立。内部后端改动写本环境，GPU trace 改动写兄弟环境；共同修复按明确请求审查同步。
- **记录路由**：内部 Metal 后端分析继续写本环境 doc/renderdoc.md，源码变更写 doc/renderdoc_v1.md；GPU trace 环境继续维护其独立分析、版本索引和 v1 起的开发版本文件。
- **当前能力与目标分开**：当前原环境 Metal 后端仍未实现，ENABLE_METAL=OFF 是当前构建状态而非禁止未来开发。兄弟环境现有桥接已验证 Xcode Metal GPU Capture/Replay；Instruments 对现有捕获的适用格式、分析或另行采集流程须单独验证。
- **本轮处理与验证**：更新根目录及两环境 AGENTS.md、README 和 trace 环境的当前路线/版本说明，检查现行规则不再保留相反分工。仅修改规则和文档，未修改源码、构建脚本、build 或运行配置，未执行编译或捕获测试，无新增源码修改记录。


## 2026-11-03-08｜内部原生 Metal v1 开始：资源捕获与初态恢复

- **任务与环境**：按用户最新指示，在本 `renderdoc-1.47/` 开始 RenderDoc 内部 Metal 后端。源码修改限定在内层 `renderdoc-1.47/renderdoc/driver/metal/`；兄弟 GPU trace 环境未修改。本批不是完整 Metal 帧回放交付。
- **检查结论**：上游 Metal 实验模块没有可用的 `IReplayDriver` / 完整帧读取循环，`newLibraryWithData:error:` 未捕获，Buffer 初态读取和应用为空；回放设备状态未初始化，函数重建使用了新 ID 而非捕获 ID。这些必须先处理，不能靠开启 ENABLE_METAL 或上报 supported 获得回放功能。
- **样例接口静态清单**：LostPeterMetal 的 MetalWindow.mm 使用设备/队列/commandBuffer、newLibrary(dispatch_data_t)、newFunction、纹理创建与 replaceRegion、sampler/depth state、render pass、顶点/片段资源绑定、索引绘制及 present/commit。样例 metal_003_texture.mm 指定 `notrans_pos2_color4_tex2.{vert,frag}.metallib`。本批未对整个应用进行运行时接口全量跟踪，也没有运行它的完整帧捕获。
- **本批实现**：二进制库真实捕获及 chunk 读取后重建；函数 ID 修正；回放设备状态与资源描述初始化；Buffer 初态反序列化存储和 Shared/Managed/Private 应用；CPU 字节初态释放；回放时可直接查询的资源类型。另修正默认库二进制读取和空库/函数处理，为 SDK 27 旧接口补正确弃用标注，保留 Debug 严格检查。源码细节见同编号修改记录及独立 `renderdoc_metal_internal_v1.md`。
- **构建隔离**：新增 `build-metal-internal.sh`，配置 `build/macos-arm64-metal-internal-debug/`，Debug + Metal/GL/Vulkan=ON，Qt GUI/Python=OFF，仅构建核心与 CLI。新增 `test-metal-internal.sh` 用这个 build 内部的 config/tmp。原 Release 构建脚本和默认启动器不变，继续 ENABLE_METAL=OFF。本批没有把原型暴露为常规 GUI 的已完成后端。
- **编译过程**：首次配置因新增测试文件尚未落盘失败；随后 Debug 编译发现旧桥接缺失弃用标注（SDK 27）、测试输出对 enum 的字符串化链接依赖、dispatch_data_t 在 C++/Objective-C++ 的符号类型不一致，已分别补标注、使用数值比较和公共桥接 void*。没有关闭 -Werror 或修改第三方代码。最终构建 `2026-11-03-153758-metal-internal-{configure,build}.log` 退出 0；产物均 arm64。保留 CMake 最低版本和 ld 重复 libc++ 警告。
- **真实 GPU 验证**：
  - 首次沙箱内 Metal 设备返回 null，新增用例明确失败（日志 151759）；经授权在沙箱外执行，真实 GPU 用例成功，没有用跳过测试掩盖设备不可用。
  - 最终顶点库运行 `2026-11-03-153900-metal-internal-tests.log`、片段库运行 `2026-11-03-154155-metal-internal-tests.log` 均退出 0：2720 assertions / 3 test cases，包括上游已有 Metal formats 用例及新增两个 GPU 集成用例。
  - Buffer 创建经过真实 Objective-C 桥接并产生资源记录；读取创建 chunk 后由生产序列化函数在另一资源管理器重建 Shared/Private buffer。Shared 在 GPU 清零后由 CPU 写入图案，Private 由 GPU 写入。准备初态、序列化读取后，在目标 buffer 上进行三轮 GPU 改写再恢复，独立 GPU readback 逐字节相等；测试还确认改写后数据确实不同，并验证无初态时生成零快照。
  - 顶点/片段 shader 使用目标真实 macOS metallib。输入分成两段 dispatch_data，经应用实际使用的 metal-cpp/ObjC 桥接捕获库和函数创建；清除输入字节后，使用捕获记录中的 chunk 重建库与全部函数，验证数量、捕获 ID 和函数类型。此项没有绘制样例整帧，也没有 shader 单步调试。
- **GL/Vulkan 回归**：常规 `./build-renderdoc-macos.sh` 退出 0，日志 `2026-11-03-151735-{configure,build}.log`，Qt 仍有既有 SDK 自检警告。沙箱内两种 API 都无法建立 GPU 上下文，保留失败日志并经授权在沙箱外重试：Vulkan 第 9 帧 OpenCapture 成功，5 根事件、7 buffer、6 texture；OpenGL image viewer 成功，32×32 RGBA8 sRGB。结果为 `2026-11-03-08-{vulkan,opengl}-replay-unrestricted.json` 和对应 native.log。图像通用 pipeline 字段仍为 D3D11，但实际 local_renderer 是 OpenGL。未重新抓取 GL/Vulkan 应用，也未在实验 Debug 库上完成 GL/Vulkan 注入回归。
- **隔离证据**：`2026-11-03-08-isolation.json` 记录兄弟源码/build/scripts/doc 没有比本批备份更新的文件；原 Release 核心与 App 内核心 SHA-256 仍均为 `0dbe619a8dfd852bc991cd8b56f1f004a81212950681794f8ec2fa5d0de8f0f4`。新实验核心为 `92f71b78901e2dec54fce1114a90a31c2410c67e30924d8a594ad7d92b10c3e3`，CMake 源码路径和输出均在本环境。
- **记录与补丁**：修改记录 `renderdoc_v1.md` 同编号；独立内部 Metal 版本索引 `renderdoc_metal_internal_versions.md`，当前 v1 文档 `renderdoc_metal_internal_v1.md`。修改前 Metal 目录归档 `build/source-backups/metal-internal-v1/metal-before.tar`；12 个源码文件增量与新增测试见 `doc/patches/macos-metal-internal-v1.patch`，反向 dry-run 通过。构建/测试脚本 bash -n 通过。
- **明确限制与后续**：本批资源重建发生在同一测试进程，不能替代关闭原应用并重启 RenderDoc 的离线完整帧验收；尚未接入 Texture 初态、采样/深度状态、索引绘制等目标接口和 IReplayDriver、事件/Pipeline/Texture UI。Managed 恢复只编译未运行验证，默认 bundle 库读取修复未做 bundle 用例，源码 shader options 未完整序列化；多队列同步、生命周期和销毁及错误状态传播还需完善。下一批先补目标纹理上传/初态与 sampler/depth state，再完成绘制命令和离屏整帧重建，不以空回放或外部 GPU trace 替代。

## 2026-11-04-01｜内部原生 Metal v1：指定样例完整帧捕获、绘制回放与基础 UI

本批从 2026-11-03 持续到 2026-11-04（北京时间）。此前内部 Metal 只完成 shader/Buffer 资源基础；本批目标为纹理初态、sampler/depth、绘制命令，以及指定应用的原生 RDC → 关闭原程序 → RenderDoc 独立回放/查看闭环。所有改动均位于本原环境，兄弟 GPU trace 环境没有修改。

- **已实现**：非 MSAA 纹理初态 GPU 读回和恢复（mip/array、D32S8 分平面及布局校验）、replaceRegion、sampler/depth-stencil descriptor、render pass 与图形管线、顶点/片段资源和 inline bytes、动态光栅/深度/模板/混合状态、普通/instanced/indexed draw、提交/等待/present；原生 Metal IReplayDriver、RDC 读取和逐事件执行、Buffer/Texture 数据、资源/事件列表。详情与边界见 `renderdoc_metal_internal_v1.md`。
- **API=None 实际根因与处理**：早期目标没有进入 Metal 工厂 hook；不是设置 supported 标志可以解决。注入库导出的 metal-cpp `MTL::CreateSystemDefaultDevice` 被客户端使用，而 dyld 不对 interposer 自身调用进行相同重定向，绕开包装。通过项目 CMake 设置官方支持的 `METALCPP_SYMBOL_VISIBILITY_HIDDEN`，避免导出覆盖客户端；没有修改第三方 metal-cpp 文件。按真实调用栈跳过 MoltenVK/OpenGL 内部创建，取代“加载过 MoltenVK 就跳过”的过宽判断。
- **目标运行时兼容**：新 MetalKit 调用 `newResidencySetWithDescriptor:error:` 及 queue residency hints，补合法透传，不把这些 allocation hints 当作绘制命令。目标会在启动时重建窗口，原 bridge 自己的 NSObject 引用计数与真实 Metal 对象脱节，留下已释放 wrapper 关联，导致 malloc 崩溃；改为真实对象持有 cleanup token，桥接 retain/release/autorelease 转发真实对象。资源管理器缓存避免销毁时经设备悬空指针查找。重复回放清除临时对象、detach token，并在 Shutdown 回收 replay 设备/管理器及 dummy 对象。
- **可视化发现的正确性问题**：首个样例回放图像的 ImGui 字体成为方块，定位到既有 RenderPipelineColorAttachmentDescriptor 将 RGB source factor 错读成 Alpha source factor；修正后重新捕获，第 8 帧图像文字正常。新增实际半透明绘制像素测试，避免只校验 descriptor 字段。
- **初态格式版本与测试修复**：D32S8 拆为 depth/stencil 两平面，捕获 section 升到 0x3，reader 支持 0x2/0x3。初态单元测试先因未设置 ReadSerialiser 版本导致结构错读，明确设置当前版本后通过；这与 GPU 数据错误区分记录。恢复临时资源清理时发现捕获结束原逻辑已释放 CommandBuffer，新增 Clear 再释放造成双重释放，通过 NSZombie 定位并统一放到序列化完成后的 Clear 释放。修复后测试和真实捕获均重新通过。
- **最终真实 GPU 测试**：`doc/logs/2026-11-03-200624-metal-internal-tests.log`：**22,326 assertions / 6 cases 全通过**，包含上游已有格式测试。新增场景为 RGBA8 17×9 的 2 数组层/3 mip 初态序列化、Private 恢复并逐像素检查；19×11 D32S8 clearDepth=0.375/stencil=0x37，经序列化两次恢复检查两平面；128 次应用侧 retain/release 释放资源；RGBA8+Depth32Float+sampler+索引绘制经生产 RDC 写入/打开/回放，半透明 RGB 与 Alpha 因子分离并逐像素比较，公用输出/索引/纹理绑定检查。
- **真实目标捕获**：`metal_003_texture_d.app`，工作目录为该 app 的父目录。本批最终成功 PID 53301、Frame 8、API=Metal，supported/presenting=true，**5,450,558 字节**；测试只结束自身启动进程。报告 `doc/logs/2026-11-03-09-metal-sample-capture7.json` 和对应 native/console 日志。副本 `doc/captures/metal_003_texture_d_native_frame8.rdc`；此前 capture1～4/6 失败的日志保留诊断，不能作为验收。
- **独立进程逐事件回放**：目标关闭后运行 `scripts/verify-metal-replay.py`，pipeline/localRenderer 均为 Metal；4 个绘制（EID16/28/32/40）、7 Buffer、6 Texture。逐 Draw 读回 14,745,600 字节颜色数据并比较绑定、图像变化，切回早期 Draw 再重放末 Draw 的 SHA-256 一致；最终 PNG 为 2560×1440，正确显示原纹理与 ImGui 字体。证据 `doc/logs/2026-11-03-09-metal-final-verify.{json,native.log,png}`。早期离屏捕获也已独立进程打开成功；这次目标验证才是实际 app 的完整闭环。
- **GUI 实测**：新增实验 GUI/Python 构建及独立启动器。2026-11-04 重启 RenderDoc Native Metal，打开 native_frame8，Texture Viewer 显示画面及 RT0/DS 输出；API Inspector 显示真实 render pass、绑定和绘制 chunk。Pipeline State 原生文本页能随 EID40/16 切换显示 sampler、函数、Buffer/Texture、深度 LessEqual/写入、模板掩码和混合参数。修正持久化布局和 showEvent 默认回落 D3D11 的问题。最终 GUI 仍停留在此捕获供检查。Shader Debug/Pixel History 按 capability 禁用；专属图形化 Metal 管线页和高级分析不在已完成范围。
- **GL/Vulkan 回归**：常规 Release 重建成功，Metal OFF；旧 Vulkan 帧与 GL 32×32 图像回放成功，日志 `2026-11-03-09-{vulkan,gl}-normal.*`。实验库 Metal/GL/Vulkan ON，新抓 Vulkan Frame7（1,189,958 字节）和 OpenGL Frame2（1,566,115 字节），随后独立回放成功，分别 5/3 个根事件。日志 `2026-11-04-01-{vulkan,gl}-experimental-{capture,replay}.*`。GL 仍输出既有 `gldCopyBufferSubData: NEEDS IMPLEMENTATION` 提示，未将其写成没有任何驱动限制；新回归未做 GL/VK 最终图像逐像素比较。
- **构建/隔离**：实验 Qt/Python 构建 `build/macos-arm64-metal-internal-debug/`，runtime 在其内部，独立 bundle ID `org.renderdoc.qrenderdoc.original.metal-internal`；正常 Release GUI 的 build/profile 分离。`2026-11-04-01-isolation.json` 记录两个 build 的 flags/源码路径及 build/lib 与 App 内 core 相同的 SHA；兄弟源码/build/scripts/doc 中比本批基线更新的文件数 **0**。正常和实验构建均退出0，Qt 仍有既有 SDK 版本提示，沙箱内 qmake 的 qtplugins 冗余 ln 提示不影响最终运行验证；未禁用警告掩盖源码错误。最终 GUI 路由修复后两套 GUI 均重新构建。
- **明确限制**：Compute、indirect/argument buffer、heap/texture view、MSAA/memoryless、完整同步和跨队列、多 GPU/OS、全部纹理格式仍待后续；shader compile options 未完整保存，reflection/disassembly/debug、PostVS/Mesh、Pixel History、counter、overlay/替换 shader 等未实现。当前 UI 以原生状态文本和公共资源界面为主，Usage 主要覆盖颜色输出。纹理呈现使用 GL 显示代理，但原生绘制和 readback 由 Metal 执行；不得称为与全部现有 API 同等完整的 Metal 支持。
- **备份/补丁**：52 个源码文件增量 `doc/patches/macos-metal-internal-v1-frame.patch`、12 个脚本/说明文件增量 `macos-metal-internal-v1-frame-environment.patch`，两者反向 dry-run 均退出0，日志 `2026-11-04-01-{source,environment}-patch-check.log`。备份 `build/source-backups/metal-internal-phase2/{before.tar,files/,environment-before.tar,documentation-before.tar}`；回退前核查叠加改动，不从 ZIP 或兄弟源码覆盖。

## 2026-11-04-02｜API=None/Capture 灰色复查：启动了 Metal=OFF 的 Release

- **根因证据**：用户复测使用的 GUI 是 PID68305，窗口 RenderDoc GL-Vulkan，实际进程 `build/macos-arm64-make-release/bin/qrenderdoc.app/Contents/MacOS/qrenderdoc`。启动日志明确为 Release，并加载普通 runtime/config；该 build 的 CMakeCache 为 ENABLE_METAL=OFF。之前通过测试的 Metal 实现在 `macos-arm64-metal-internal-debug`，并未进入用户启动的 Release。默认 `open-renderdoc.command` 仍路由 Release 是此次混淆来源，不是用改按钮 enabled 属性即可解决的问题。
- **处理**：修改本环境默认 GUI 启动器选择 native Metal build，保留显式 RENDERDOC_BUILD_DIR；缺少 native GUI 时明确提示用 build-metal-gui.sh 构建。新增 open-gl-vulkan.command 作为原 Release 的明确入口。open-metal-internal.command 继续作为 native 构建明确入口。正常/实验源码、build、profile 都保留，不修改兄弟 GPU trace 环境或共享 Vulkan manifest；未重编译 C++。
- **GUI 实际验证**：通过修正后的 `./open-renderdoc.command` 启动 RenderDoc Native Metal PID71070，在 Launch Application 填入用户指定 app，Working Directory 为 `/Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS`。GUI 启动目标 PID71120，刚建立连接时短暂 API=None，图形初始化完成后变为 **Metal (Active)**，Capture Frame(s) Immediately/After Delay/Specific Frames 均启用。实际点击 Immediately，收到 **Frame691（5,457,591 字节，约5.46MB）**。
- **捕获可用性**：从 GUI 捕获列表 Open 新帧成功，Event Browser 有完整绘制/present/end，Texture Viewer 显示2560×1440原纹理与ImGui，状态 loaded/No problems detected。已关闭未启用 Metal 的旧 GUI，保留正确的原生窗口和这次启动的目标进程供用户继续截帧。
- **产物/日志**：捕获写入系统临时目录 `.../T/RenderDoc/metal_003_texture_d_2026.11.04_01.15.59_frame691.rdc`，复制留档为 `doc/captures/metal_003_texture_d_gui_frame691.rdc`。`doc/logs/2026-11-04-02-gui-metal-capture.json` 保存 PID、字节数、SHA-256 及 UI 验证记录；对应 native.log 是 GUI/目标合并日志。错误构建日志留存 `2026-11-04-02-wrong-release-gui.native.log`。原生保存面板把在名称栏直接填入的绝对路径当文件名、转换为冒号而失败，已取消该次保存并通过文件复制保存原始捕获；不声称该保存交互已成功。
- **校验/边界**：启动脚本 bash -n 通过；默认入口实际启动了正确路径的 GUI并成功捕获/打开回放。保留的 Release 入口只调整脚本选择，没有编译或 API 代码变更，不重复此前 GPU 全套测试。补丁 `doc/patches/macos-metal-launcher-route.patch`，备份 `build/source-backups/metal-launcher-route/`；详细源码/脚本记录见 renderdoc_v1.md 同编号。此前01记录里“默认入口是Release”属于当时状态，现由本条更新。

## 2026-11-04-03｜将 Metal 编入用户明确指定的主 Release App

- **范围修正**：用户直接打开 `/Users/jianweidou/Projects_Codex/RenderDoc/renderdoc-1.47/build/macos-arm64-make-release/bin/qrenderdoc.app`。02只把默认启动器改向Debug，并未更新此App，因此未覆盖用户真正的启动方式。本次按用户指定路径集成，不能再以另一build测试替代。
- **构建修改与结果**：`build-renderdoc-macos.sh` 显式启用 ENABLE_METAL/GL/VULKAN=ON，在现有 `macos-arm64-make-release` 以Release重新配置、编译和打包，退出0；日志 `doc/logs/2026-11-04-03-metal-release-build.console.log` 及同次时间戳 configure/build.log。保留Qt SDK提示和既有Metal未使用函数等Release警告，没有通过禁用GL/Vulkan或改第三方代码掩盖问题。未修改本批Metal算法源码。
- **统一入口/打包**：open-renderdoc.command默认回到用户指定Release，保留显式RENDERDOC_BUILD_DIR；open-gl-vulkan.command保留为同一Release兼容入口。environment.json显示名改RenderDoc GL-Vulkan-Metal，Info.plist已写入同名显示名及本环境LSEnvironment。两个core文件（build/lib、App/Contents/lib）SHA-256相同；独立Debug build/profile和兄弟GPU trace环境不改。该次直接启动的窗口前缀仍为旧RenderDoc GL-Vulkan（系统保留旧环境值），不把显示名前缀更新宣称为实测；实际Metal能力由以下捕获验证。
- **直接App GUI验证**：从用户给出的完整App路径启动，GUI PID84404，目标PID84506（用户指定metal_003_texture_d.app，cwd为其父目录）。连接后的短暂API=None在图形初始化后变为 **Metal (Active)**，Capture Immediately/Delay/Specific均可用；人工点击Immediately，成功收到 **Frame589，5,455,546字节**。GUI Open新帧成功，Texture Viewer显示2560×1440原纹理和ImGui，状态loaded/No problems detected。最后停留在连接着该目标的捕获页，Capture可继续点击。
- **独立Release GPU验证**：默认Python模块现取主Release。`verify-metal-replay.py`对这次新帧逐绘制恢复/执行/读取输出并检查重复回放哈希，退出0、success/repeat_match=true；证据 `2026-11-04-03-metal-release.{json,native.log,png,console.log}`。同一Release回归旧Vulkan Frame9成功（5根事件、7Buffer、6Texture），OpenGL图像回放成功（32×32，renderer=OpenGL；image通用pipeline仍为D3D11），分别 `2026-11-04-03-{vulkan,gl}-release.*`。本批没有重跑Debug的6用例或将其当成Release单元测试结果。
- **证据**：`doc/logs/2026-11-04-03-release-gui.json`保存确切App路径、构建开关、PID、Capture按钮状态、帧字节数和core哈希；GUI/目标日志为同名前缀native.log。捕获副本 `doc/captures/metal_003_texture_d_release_frame589.rdc`，原始文件由真实App写入系统临时目录后复制留存。
- **备份/补丁/记录**：旧App、core及cache完整保存在 `build/source-backups/metal-release-integration/release-before.tar`，修改前脚本/说明在其 `files/`。本批增量 `doc/patches/macos-metal-release-integration.patch`，反向dry-run通过，日志 `2026-11-04-03-patch-check.log`。本批规则取代此前主Release必须Metal=OFF的实现选择，历史记录保留；高级Metal接口与分析限制仍按内部v1文档，不因Release集成而虚报完成。


## 2026-11-04-04｜Metal Pipeline State 分阶段图形化界面

- **问题与结论**：此前 Metal 专属页只是原生状态文本，没有 Vulkan/GL 那样的阶段导航、属性表和资源入口。不能直接套用 Vulkan descriptor set 语义；Metal 的 Buffer/Texture/Sampler 各自独立槽、inline bytes、MTLVertexDescriptor、MTLDepthStencilState 和 render pass load/store 需分别呈现。
- **本批实现**：新增 MetalPipelineStateViewer，复用既有 PipelineFlowChart/RDTreeWidget/主题/资源链接，分 Vertex Input、VS、Rasterizer、FS、Depth/Stencil、Render Attachments 六页；Compute 节点禁用并明确未实现。各页字段、操作及限制见独立内部 v1 的04记录。资源入口可跳转 Texture/Buffer/Resource Inspector，inline bytes 可看十六进制；支持捕获范围空槽开关和 HTML 属性导出。
- **数据路径**：新增平台无关 MetalPipe::State 与可选 GetMetalPipelineState，经本地 ReplayController 和 Python/SWIG 返回。按真实回放命令更新资源槽/offset/inline bytes、光栅、深度模板、blend constant 和 draw 参数，结合原生不可变 descriptor 与 render pass 形成快照；首次 pass 前清空 pipeline，SetBytes 替换 Buffer，非索引绘制清空 index binding。UI 异步更新校验事件/请求编号和生命周期，防止旧请求覆盖新事件。未升级 RDC section。
- **编译**：主 Release 和独立 Debug GUI/Python 全部成功；最终主日志 `2026-11-04-04-metal-pipeline-build7.console.log`，Debug 日志 `2026-11-04-04-metal-pipeline-debug-build3.console.log`。过程中修正缺少 API 头、StencilOperation 字符串化、SWIG 同名类/数组比较、Qt QWidget::mask 命名冲突和 QChar 构造问题；没有改第三方或关闭严格检查。Qt SDK 及 qmake 冗余 ln 既有提示保留。
- **真实 GPU 测试**：`2026-11-04-105331-metal-internal-tests.log`：22,340 assertions / 6 cases 通过（含既有格式测试），新增真实 RDC 绘制状态查询断言。最终 UI 布局微调仅改变 Qt 表格高度，不修改 GPU 数据路径。
- **回放回归**：主 Release Frame589 的4个 Draw 均成功读取结构化状态、图像数据及重复哈希一致；首个 render pass 前无残留管线。主 Release Vulkan 既有 RDC 回放和 OpenGL 32×32 PNG 显示代理均通过，证据 `2026-11-04-04-{metal,vulkan,gl}-release.{json,native.log,console.log}`；没有重新捕获 GL/Vulkan。
- **主 App GUI 实测**：用户当前 Frame296 先保存副本（5,457,319字节），再重启确切 `build/macos-arm64-make-release/bin/qrenderdoc.app`，窗口显示 RenderDoc GL-Vulkan-Metal，打开旧捕获成功。验证六个图形阶段及事件切换：EID40/32 函数/纹理绑定更新，EID32 inline64 与 scissor28/108/524/1000，EID16深度LessEqual/写入，EID28 SourceAlpha混合；纹理跳转和inline bytes十六进制查看成功。HTML导出代码编译通过，尚未单独做导出文件的GUI验收。保存副本 `doc/captures/metal_003_texture_d_pipeline_frame296.rdc`，未结束用户目标程序。
- **范围与隔离**：仅改本环境；GL/Vulkan 保持 ON，独立 Debug/Release/profile 保持隔离，兄弟 GPU trace 环境未修改。Compute、完整shader reflection/debug、typed常量结构、Mesh/PostVS、Pixel History等仍未实现；resolve字段展示不能作为MSAA回放验收。结构化查询目前未加入远程RPC。
- **记录/回退**：`renderdoc_v1.md`同编号、独立内部v1和版本索引同步。修改前镜像 `build/source-backups/metal-pipeline-ui/{files,environment}`；源码/环境补丁 `macos-metal-pipeline-ui{,-environment}.patch` 各自反向dry-run；最终哈希与文件隔离清单 `2026-11-04-04-isolation.json`。回退前须审查叠加改动，不从原ZIP或兄弟目录覆盖。


## 2026-11-04-05｜metal_012 Compute Shader 捕获、回放、CS UI与保存/加载验收

- **根因复现**：主Release启动指定metal_012_shadering_d.app在`newComputePipelineStateWithFunction:error:`触发not hooked Fatal，未创建可用Compute pipeline；完整日志`2026-11-04-05-metal012-before.*`。样例每帧4次直接Dispatch（2类纹理复制）与22次Draw，不能只透传初始化或只启用UI。
- **实现**：新增Compute pipeline/encoder包装与ObjC桥接、同步创建variants、资源/初态引用、Buffer/Texture/Sampler独立槽和数组规范化、offset/inline/LOD/threadgroup memory、两种直接Dispatch及scope barrier；生产RDC序列化/原生GPU回放、提前结束/提交和临时对象清理、Dispatch事件/维度、通用Compute pipeline/函数/descriptor查询。Compute图形化页接入真实状态并随事件切换；未实现命令仍明确报错，未关闭Debug检查。
- **测试发现并修正**：小型GPU用例的常量17在首次Dispatch读为0，确认Shared Buffer未参与dirty初态，提交时CPU差异chunk又晚于所选Dispatch。将全部可变Buffer纳入帧初态准备，保留固定像素/字节断言后通过。capture section升0x4，新reader兼容旧0x2/0x3；旧0x3 Metal003回归通过。
- **详细测试**：新GPU用例覆盖两种Dispatch、三种encoder创建、同步function/descriptor pipeline、64字节动态threadgroup memory、barrier、Buffer偏移16、对象→inline替换，三轮逐像素/68uint字节检查及公共/专属状态。最终`2026-11-04-115859-metal-internal-tests.log`：**24,396 assertions / 7 cases通过**，包括原有用例。首次失败日志保留，不降低预期。
- **GUI端到端**：确切主App启动测试PID20630，Metal(Active)/Capture启用，点击捕获Frame656（65,833,169字节），Cmd-S Save Capture为`doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc`，文件存在/标题更新。关闭该测试样例和RenderDoc，重启主App从磁盘Load Capture成功，No problems detected；CS页computeMain、128×128×1/8×8×1、执行宽度32/上限1024和实际绑定可见。后续GUI由用户操作，未继续强行改动其窗口。
- **独立正确性与持久化**：Frame656 EID11/19/27/35各1,040 CPU参考像素，2D误差0、数组最大1/255；图形→Compute切换重复哈希一致。API另存RDC为39,234,235字节，关闭并新建controller/file重新加载，全部Compute输出哈希一致；22个Draw逐事件回放及末Draw重复哈希通过。报告`2026-11-04-05-metal012-{compute-final,draw-final}.*`，另有初始Frame3阶段性捕获/报告保留。
- **回归/编译**：Release与独立Debug核心/Qt/Python均成功，最终日志compute-build6/compute-debug-build5。Metal003旧帧逐Draw/重复一致性、Vulkan既有RDC回放、OpenGL32×32 PNG显示代理均通过（`2026-11-04-05-{metal,vulkan,gl}-release.*`）；未重新捕获GL/Vulkan。SDK/重复libc++/qmake冗余ln既有提示保留，没有改第三方。
- **范围**：本机指定样例和直接Compute子集验收通过；异步pipeline、间接Dispatch、argument/function table、完整reflection/debug、跨队列高级同步、完整Usage/hazard仍待后续。Concurrent参数已接入但本批GPU用例为Serial。不将局部成功写成全Metal API覆盖。
- **文档与隔离**：独立`renderdoc_metal_internal_compute_v1.md`包含详细字段/测试表/命令/边界；内部v1、索引、AGENTS和README更新。仅本环境，兄弟GPU trace环境未修改。备份`build/source-backups/metal-compute-v1/`；补丁`macos-metal-compute-v1{,-environment}.patch`分源码/环境反向dry-run；哈希/隔离清单`2026-11-04-05-isolation.json`。


## 2026-11-04-06｜间接 Dispatch 与 Compute AIR 单步调试

- **原因与实现选择**：原间接入口为METAL_NOT_HOOKED；GetShader/DisassembleShader/DebugThread/ContinueDebug均无实现。间接参数可能由前一个GPU命令写入、又被消费者覆盖，因此编码时CPU读取或整帧后读都不正确；新增原生间接执行并用事件前缀回放解析尺寸。调试采用Apple编译器解出捕获AIR、生成GPU插桩kernel，仅记录所选invocation，整个Dispatch仍参与barrier/纹理/循环，接入RenderDoc原调试窗口。不是兄弟环境外部trace路线。
- **完成范围**：CPU/shared和GPU/private间接参数、offset、Indirect事件、三维尺寸/参数Buffer的CS显示；Compute AIR反汇编/数值SSA、分批状态、before/after及反向还原、F10/Shift+F10、F9断点/F5运行。编译工具链/空槽/不支持指令或函数/无效线程/65,536步超限都按真实错误处理；失败返回空trace而非NULL，防止ReplayController解引用崩溃。shader只在插桩实际编译链接成功后标为debuggable。
- **源码与格式**：新增metal_debug.{h,cpp}、metal_shader_debug.cpp、metal_indirect_debug_tests.cpp；包装/桥接/新chunk、资源元数据保留、GetShader/公共PipeState反射、CS坐标和Debug Thread入口同步接入。section 0x5，reader范围0x2～0x5，原chunk编号保持。指针/opaque/aggregate不捏造值；完整uint3筛选覆盖原shader标量/uint2 builtin，PHI插桩顺序与undef/poison观察也处理。
- **真实GPU测试**：最终2026-11-04-133537-metal-internal-tests.log：**8cases / 24,915assertions全通过**。GPU生产private参数offset16得到3×2×2，消费者覆盖参数0后仍正确解析；CPU参数offset20得到2×2×2；52个uint准确值、循环回边、三维线程global[6,1,1]结果3850、前后变化还原及输出恢复。直接非均匀grid7×5的整数99/float4颜色和barrier也验证；iterations20000超限后报告失败且输出恢复，非法group安全释放。
- **独立主Release验证**：旧0x4 Frame656的4个Dispatch AIR轨迹43/43/40/40步，写入值量化与实际纹理像素误差≤1，前后变化还原、纹理调试前后SHA相同；2026-11-04-06-metal012-debug-release.json。4,160个CPU参考像素、22Draw、重复回放和另存重载继续通过。新0x5间接RDC独立进程/API另存1226字节并重开，两事件50步轨迹、3850和输出哈希一致（indirect-release.json）。旧0x3 Metal003四Draw、Vulkan既有RDC、OpenGL32×32 PNG代理回归通过；没有重新抓GL/Vulkan帧。
- **主GUI验收**：重启用户确切Release App读取Frame656，F10出现rdv7=(1024,1024,0,0)，Shift+F10撤销；F9断点/F5停至rdv11=1024。EID27输入Group[132,134,0]/Thread[5,3,0]，global[1061,1075,0]，运行后rdv68=(0.22320,0.21221,0.18437,1)。关闭工具并加载新0x5间接RDC，No problems detected，EID12 CS页显示3×2×2、Indirect、参数Buffer、offset16；三维线程调试显示global[6,1,1]和rdv26=3850。GUI观察详情在同编号gui-verification.json。
- **失败与修正**：保留编译/测试失败日志：metadata正则花括号、select类型和空trace接口契约均修复；测试自身MSL mixed scalar/vector builtin及Catch宏诊断修正后维持相同数值断言。GUIOpen File选择器一次超时，采样为NSSavePanel/getxattr，取消恢复，Recent Captures和启动参数成功；不当作Metal回放错误也不宣称修复系统选择器。
- **产物/边界**：Release最终release-build5、Debug最终debug-build16均成功，核心/App内core哈希一致，GL/Vulkan/Metal、Qt/Python ON。当前为**Compute AIR指令级**；MSL源码行级/局部变量、VS/FS/Mesh调试、完整反射/指针展开、argument buffer/间接绘制/复杂多队列等仍未完成。依赖已安装Apple Metal编译器；不能把shaderDebugging=true单独当作支持证据。无工具链普通捕获/回放仍可用，调试明确禁用。
- **记录与隔离**：新增独立子功能v1文档和两份Python独立检查，更新当前AGENTS/README/索引，不重写历史结论。改前备份build/source-backups/metal-dispatch-debug-v1/files，增量patch及反向dry-run、哈希/变更清单保存doc/patches与doc/logs/2026-11-04-06-*。兄弟14,282个文件按本批源码备份时间扫描，没有更新项；未记录预先全量hash，因此仅报告时间扫描证据。

- 最终错误路径检查同步修正default-library的调试元数据保留和间接尺寸前缀错误传播；最终构建日志debug-build16/release-build5。默认库的真实bundle捕获本批未另做专项验收。

最终复核：debug-build16/release-build5后再跑8cases/24,915断言、独立0x5间接RDC调试及metal_012指令调试全部成功（final-checks.json）。最终主App已重新加载Frame656，停在EID27的Compute页，Debug Thread可用。


## 2026-11-04-07｜Mac OpenGL 截帧后 Texture Viewer 最终画面丢失

- **复现**：使用主 Release 注入用户指定的 `/Users/jianweidou/Projects_Test/LostPeterOpenGL/Bin/MacOS/opengl_003_texture_d`，工作目录为其 `Bin/MacOS`，成功识别 OpenGL/Active 并截取 Frame 2。修复前 EID25 的场景纹理和 EID60/63 的 ImGui 绘制正常，最终 EID103 `glDrawElements(6)` 的 Backbuffer Color 却只有背景色；因此是实际捕获/回放状态缺失，不能只改 Texture Viewer 的显示选项。
- **根因**：本机 Apple OpenGL 4.1 缺少 ARB_program_interface_query，RenderDoc 使用 glslang 反射。glslang 未接入 ARB_shading_language_include 的 named string 空间，`/glsl_common.glsl` include 失败；同时 glCompileShaderIncludeARB 捕获分支未像 glCompileShader 那样执行 ProcessCompilation。最终复制管线顶点 shader 的 CopyBlitObjectConstants 未被反射，program initial states 遗漏捕获前设置的 Uniform Block 绑定。Shader 本身由原生驱动编译成功，不代表 RenderDoc 的反射和初始状态完整。
- **修复**：反射编译器增加可选 include resolver，GL 通过 glIsNamedStringARB/glGetNamedStringivARB/glGetNamedStringARB 查询当前上下文的 named strings；绝对路径、嵌套双引号相对路径、尖括号搜索路径由真实预处理器解析。glCompileShaderIncludeARB 在捕获与回放均维护路径并按能力执行反射，尊重显式路径长度；捕获前转换为有终止符的路径再序列化，旧流读取仍沿用原格式。不改第三方、不读取主机文件来猜 include、不硬编码样例绑定。路径语义参考 [Khronos ARB_shading_language_include](https://registry.khronos.org/OpenGL/extensions/ARB/ARB_shading_language_include.txt)。
- **新捕获实测**：修复后同程序 Frame 2，1,566,062 字节，存档 `doc/captures/opengl_003_texture_2026-11-04-07_after.rdc`。4 次 Draw 均有有效画面；EID63 场景完成与 EID103 默认 backbuffer 的全部 14,745,600 字节逐字节一致，SHA256 均为 `19a8ca2aa76595b247c39ad0479e6f32b9406c643f2ce78b3c5eb0969d947995`。最终顶点 shader 有 CopyBlitObjectConstants，实际 UBO Resource197，offset=(0,0)、scale=(2,2)。不再出现 include 编译/Shader attached reflection 失败。重复切换首 Draw→末 Draw 的纹理哈希稳定。
- **保存和加载**：API 另存 `doc/captures/opengl_003_texture_2026-11-04-07_saved_api.rdc`，1,152,792 字节；销毁 controller/file 后重开，4 Draw 的事件、字节数和像素哈希全部一致；最终构建再以独立 Python 进程加载也通过。默认 framebuffer 的 ResourceId 为每个 replay controller 动态分配，跨 controller 对比像素哈希而非临时资源编号。
- **主 GUI 验证**：用户确切路径 `build/macos-arm64-make-release/bin/qrenderdoc.app` 重启加载已保存 RDC，Texture Viewer 的 Cur Output 0 - Backbuffer Color（2560×1440，R8G8B8A8_SRGB）显示完整石像纹理与 ImGui，输出缩略图正确；Go to Previous Action 可切至 EID103。最终重新打包后又打开同一帧并观察显示，保留在主 App 中。GUI 状态栏仍显示 4 条 issues，本批未逐条验收这些提示，未宣称所有高级分析功能可用；本批未做 GUI Save Capture 按钮专项测试，保存/重开由 API 检查完成。
- **旧帧限制**：修复前存档 `..._before.rdc` 用新 backend 打开仍在 EID103 仅有 1 种颜色，独立验证故意失败并记录在 opengl-old-capture.json。丢失的初态不能从旧帧可靠还原，需使用新 App 重新捕获。没有对旧文件猜测绑定或篡改资源。
- **测试/回归**：Debug 的 include 单测 17 项断言，覆盖非 NUL 终止显式长度、绝对/相对/嵌套/尖括号/顺序路径、缺失头文件与 #if 0、实际 glslang UBO 反射；完整 GL reflection 筛选 **2 cases / 1,033 assertions** 全通过（gl-reflection-unit-final.log）。Release 单测命令无测试输出，不计入通过证据。Metal012 旧帧 4 Dispatch 的 4,160 个 CPU 参考像素及重复回放通过；Vulkan 既有 RDC 本机回放、GL 32×32 PNG proxy 路径通过。本批重新捕获 GL，未重新捕获 Vulkan/Metal，也未重跑全部 Metal 调试用例。
- **编译/诊断**：最终主 Release build3、独立 Debug build2 成功。初次编译因 rdcstr find_last_of 不接受 char 而失败，改为字符串参数；测试脚本初版常量顺序和动态 framebuffer ID 比较已按真实 API 修正，保留探测日志，不当作产品缺陷。驱动仍输出 gldCopyBufferSubData NEEDS IMPLEMENTATION，但本批 VBO/UBO 数值与最终像素验证正常，没有据此改动 buffer-copy 路径。SDK、重复 libc++ 及 Mac GL 不支持 Compute/直方图等既有提示保留。
- **记录/隔离**：原文件备份 `build/source-backups/gl-texture-includes-v1/files/`；源码和环境补丁 `doc/patches/macos-gl-texture-includes-v1{,-environment}.patch` 均反向 dry-run 通过。`2026-11-04-07-isolation.json` 记录源码/脚本及核心哈希，App 内核心与 build/lib 核心 SHA256 相同；兄弟 GPU trace 环境 14,282 文件前后 size/mtime 清单相同，未改其源码、build、配置或文档。日志、PNG 和验证报告均以 `doc/logs/2026-11-04-07-` 开头。


## 2026-11-04-08｜Mac Arm64 Release DMG 打包

- **任务/产物**：为本环境的原生 GL/Vulkan/Metal Release 生成独立安装镜像，`install/RenderDoc-1.47-GL-Vulkan-Metal-macOS-arm64-20261104.dmg`，49,816,886 字节（47.51 MiB）；SHA-256 `6aa48e848b66b1b6b9c48a9db94e2f1f6e16327fb1228e75b8653a7255c78e9f`。同目录提供 `.dmg.sha256`、`package-info.json`、`安装说明.md`；镜像内有 App、Applications 拖放链接与中文说明。
- **输入**：使用当前 `build/macos-arm64-make-release/` 的现有 Release（CMake Release、arm64、macOS deployment target 26.0）；本批未重新编译 RenderDoc C++/Qt 主程序，未升级源码功能或向另一环境同步 GL/Metal 修复。打包前核心 SHA-256 `fa7a38bc1f1c6a16722c3d7b9bd3ceffc45c2f6df76bff482e5d18211c138461`，完成后仍一致，原 build App 未改。
- **独立部署**：打包副本内置 Qt5 Frameworks/所需插件、Python3.11 framework/压缩标准库/动态模块/独立解释器、Vulkan loader、MoltenVK 及其动态依赖；递归修正 Homebrew 绝对依赖与 @rpath 缺失，137 个 Mach-O 均包含 arm64，无外部 Homebrew 运行依赖或 App 内越界 symlink。复制品位于 `build/packages/20261104-release5/`，不链接另一套环境。
- **配置/可移动性**：安装版 bundle ID 为 `org.renderdoc.qrenderdoc.original.release`，与开发版及另一安装版分开。去掉开发 App 的 LSEnvironment 绝对路径；启动包装器使用用户 Application Support/Caches 独立目录，按当前 App 位置生成专用 Vulkan manifest。保留 JSON pretty 格式及未转义斜杠，兼容既有 CheckVulkanLayer 的前 1KiB 文本解析。没有重写共享的用户级 Vulkan manifest；镜像从新的只读挂载路径启动后 NeedVulkanLayerRegistration(None)=false。
- **运行验证**：两套打包副本实际启动，并从界面加载 GL/Vulkan 捕获；本环境最终只读 DMG 挂载后再次实际启动，加载 `metal_012_shadering_compute_frame656_saved_gui.rdc`，GUI 显示 No problems detected 且 Texture Viewer 画面可见。原生环境打包副本另验证 GL 修复后的完整石像与 ImGui。内置 Python 实测 json/ssl/sqlite3/zlib/lzma/ctypes/encodings/renderdoc 导入成功，sys.prefix、标准库均来自 App 内，未回退 Homebrew。日志 `2026-11-04-08-dmg-python.json`。
- **镜像和签名**：hdiutil create（UDZO/HFS+）与 verify 成功；只读挂载后 198 个普通文件逐个 SHA-256 与 staging 一致；codesign --verify --deep --strict 在启动前后均通过。测试挂载点已卸载，没有安装到 /Applications。本机无 Developer ID signing identity，使用 ad-hoc 签名，未做 Apple 公证；要求 Apple Silicon/macOS26.0+，未在其他 Mac 或旧系统验收。
- **打包问题处理**：保留 stage1～5 日志/副本。初版将 dylib 自身 install ID 当依赖，随后修正；实际启动发现 macdeployqt 漏带 Brotli/SharpYUV 的 @rpath 间接依赖，补齐并增加校验。Python 写 __pycache__ 会破坏签名，改为 zip 标准库，启动后签名保持。独立解释器须取 Python.app 内真实程序，不能复制 Homebrew bin 的二次启动器；最终 stage5 对此做定点替换、重签并实测，通过后才制作 DMG。
- **边界**：本批验收打包、依赖、架构、签名、可移动启动及既有捕获加载/画面显示；未重新运行所有采集/Shader Debug GPU 用例，未新验收 Instruments、Developer ID、公证、网络证书或其他机器。Metal GPU trace 版仍依赖外装 Xcode 做外部 GPU 回放；原生 Metal 指令调试仍需 Apple Metal 编译器，没有把开发工具链打进 DMG。
- **备份/回退**：改前文档在 `build/source-backups/macos-dmg-v1/files/`；新增本环境独立 `scripts/package-macos-release.py`。增量补丁 `doc/patches/macos-release-dmg-v1.patch` 以环境根反向 dry-run；后续审查再回退脚本/文档，安装产物独立保留。最终报告/文件哈希在 `2026-11-04-08-dmg-verified.json` 和 `...-dmg-file-manifest.json`。


## 2026-11-04-09｜从原环境完整分离 Unity 独立环境 v1

- **请求与目录**：按用户要求从 `../renderdoc-1.47/` 完整复制为本环境 `renderdoc-1.47-unity/`，不只复制源码或创建源码链接。复制 34,121 个普通文件、193 个符号链接、3,713,595,100 字节，拷贝约 12.9 秒；源/目标普通文件 inode 均不共享。源码、依赖 ZIP、build、运行数据、捕获、文档和原安装包均保留在本环境。
- **功能基线**：6,049 个内层源码文件 SHA-256 与分离时的原环境完全相同；保留 GL include/UBO 与 proxy texture 修复、Vulkan portability、内部原生 Metal 捕获/绘制/Compute/间接 Dispatch/AIR 指令调试现有代码。只分离环境，未新增或验证 Unity Editor/Player 专用接口，也不宣称 Metal 全接口支持。
- **旧数据处理**：复制的两个活动 build、packages、probes、旧 runtime 和原版 install 放入 `build/archive/from-original-20261104/`；旧 CMakeCache/旧开发 App 只用于历史追溯，没有批量改绝对路径或直接续编。活跃 runtime/config/tmp/share 新建，旧捕获另做独立副本保留，避免 UI recent captures/启动配置继续引用原环境。原版 DMG 在归档中保留，不冒充 Unity 安装包。
- **独立标识/脚本**：environment.json 设为 RenderDoc Unity / `org.renderdoc.qrenderdoc.unity`；Release 使用本环境根 runtime，Debug 名称 RenderDoc Unity Native Metal / `.unity.metal-internal`，profile 在 Debug build/runtime。workspace.py 与 prepare-macos-runtime.py 支持本环境 debug_name；package-macos-release.py 使用 Unity 的 package_name/package_stem，后续安装版为 `.unity.release`。启动入口均相对本环境解析；自有 Vulkan manifest 指向自有 App 内核心，不重写共享 manifest。
- **重新构建**：在本环境路径全新配置/编译 Release 和 Debug（GL/Vulkan/Metal/Qt/Python ON、arm64、deployment26.0），最终日志 unity-v1-release-build2 / debug-build2 均成功。首次在图标生成时被沙箱拒绝；获准在沙箱外完成构建，未改第三方或绕过图标步骤。两个 build 的 CMake_HOME_DIRECTORY、compile_commands 均指向 Unity 新源码；App 内核心分别与本 build/lib 哈希一致。CLI 的既有通用 x64 文案不作为架构判断，实际 Mach-O 为 arm64。
- **真实捕获与回放**：Unity Release 的 Python 从自己的 build/lib 注入指定 opengl_003_texture_d，API OpenGL、supported/presenting=true，新截 Frame2（1,566,072 字节）；目标测试 PID28863 已由脚本停止。独立归档 `doc/captures/unity_v1_opengl_003_texture.rdc`，4 Draw 逐事件回放，最终 backbuffer 与完整场景逐字节一致，UBO offset=(0,0)/scale=(2,2)；API 另存 unity_v1_opengl_003_texture_saved.rdc，关闭 controller 后重开，哈希一致、重复回放通过。
- **回归**：Metal012 旧帧 4 Dispatch、4,160 个 CPU 参考像素和 22 Draw、重复回放通过；复制的 Vulkan 既有 RDC OpenCapture 成功。Unity 新 Debug 的 GL reflection 测试 2cases/1,033 断言全通过。未重新捕获 Vulkan/Metal，未重跑所有 AIR 调试 GPU 测试，没有把这些未执行项写成通过。
- **GUI**：新 Release App 的窗口前缀 RenderDoc Unity，加载本环境刚保存的 GL 帧；Texture Viewer / Backbuffer Color 2560×1440 R8G8B8A8_SRGB 显示石像和 ImGui、输出缩略图正确。当前保留此窗口。状态栏有4条既有GL issues提示，未逐条重新验收。Debug App 完成编译/标识/配置与CLI单测验证，本批未启动其GUI。
- **隔离证据**：对原有两环境 12,095 个源码与关键 build/安装文件核对，均未变化；Unity 活跃源码/build/scripts/runtime 无跨环境 symlink，活动 cache/compile_commands/Info.plist 无兄弟环境路径。系统 Homebrew/Xcode/SDK 仍为共享只读工具依赖，不把这一点当作跨环境可写链接。详细 `2026-11-04-unity-v1-isolation.json`，复制报告/原文件指纹在备份目录。
- **文档/版本**：本环境 AGENTS、README、environment 和三处辅助脚本独立维护；根 AGENTS/README 改为三环境路由，原环境仅追加分离分析记录。Unity 独立版本从 `doc/renderdoc_unity_v1.md` 开始，索引 `doc/renderdoc_unity_versions.md`；继承历史文档不批量改写。本批没有创建 Unity 专用 DMG，install/README 说明历史镜像归档和本环境打包入口。
- **保留/回退**：改前脚本/规则/文档在 `build/source-backups/unity-isolation-v1/files/`，根规则备份在同目录 workspace/，protected-originals.json 保存原环境指纹。增量 `doc/patches/unity-v1-environment.patch` 以 Unity 环境根反向 dry-run，根规则 patch 以工作区根反向 dry-run；不需要通过修改原环境来回退新环境。旧 build 归档不可直接重新启用。

## 2026-11-04 Unity v2：test_grass 接入分析（进行中）

实际检测 Unity 2022.3.62f1 arm64/Metal、URP14.0.12。在完整工程副本上预加载本环境捕获层，依次实测定位到：辅助 x86_64 子进程继承 arm64 dylib、Heap 资源创建、queue 容量变体、shader function constants。正在补齐本环境原生后端；不将 API 载入与真实截帧混为一谈。实际打开的用户工程暂未改动。接入入口、缺口、逐项验证与状态详见 [Unity v2](renderdoc_unity_v2.md)。

### Unity v2：真实帧边界和首次文件验证

副本已正常运行草地场景并生成约 44 MB 原生 `.rdc`。定位并修复了 drawable residency 包装对象传入驱动的问题，以及 Unity scheduled callback 直接 present 导致帧边界遗漏/捕获自等待的问题（线程采样确认）。独立加载首次捕获进一步暴露 Blit 回放及引用缺口，正在补齐后重新捕获；不能把首次文件生成标记为完整回放通过。最新状态与测试数见 `renderdoc_unity_v2.md`。

## 2026-11-04 Unity v2 最终分析与实际工程验收

Unity 原生 Metal 接入的主要阻断依次是 Heap/queue/descriptor/function constants、texture views 与初态所有权、residency 包装身份、scheduled callback 的 GPU 自等待、Blit 命令/引用缺失，以及 Editor drawable 与 Game View 离屏输出不一致。按实际运行补齐后，真实工程菜单安全重启，Frame 40 有 600 draws / 355 场景 mesh draws，默认 1080×1920；独立与重复回放、保存重载数据一致。Texture Viewer 实见草地，Pipeline State EID 1840 显示 URP/Terrain/Lit、1536 indices / 7 instances。保留 MSAA 2× 设置，任意 MSAA 初态及高级 Metal API 仍有限制。详情、失败过程、截图导出和报告见 [Unity v2](renderdoc_unity_v2.md)。

最终 GPU 集成 13 tests / 26,688 assertions；GL 新捕获+纹理/管线/保存重载，Vulkan 新捕获+回放通过。12,095 个兄弟环境受保护基线文件均未变化。实际工程仅安装专用 Editor 包/路径设置，保留备份，不改渲染配置。

实际工程第二次手动菜单截帧 Frame 134 也通过独立/重复回放与保存重载：802 actions、600 draws、355 scene mesh draws，默认 Game View 1080×1920；报告 `doc/logs/2026-11-04-unity-v2-real-grass-repeat-verify.json`。

## 2026-11-05 Unity v3：中间 drawcall 的 RT/DS 显示问题（处理中）

使用实际工程最新 `capture_frame1934.rdc` 复现：EID 1952/2323/2724 的 1080×1920 R11G11B10_FLOAT RT、D32S8 DS 均为 2× MSAA，GetTextureData 返回 0 字节；非 MSAA 附件可读。根因是通用 ReadMetalTexture 明确拒绝 sampleCount != 1，最终 resolve 输出通过不能证明每次 draw 的附件可视化已通过。另检查到 proxy 类型未区分 MSAA/array，输出描述未填写附件 mip/slice，以及回放沿用 discard/resolve-only store 会丢失原附件。正在补逐 sample/平均读回、D/S 解包与单采样 inspection proxy，回放专用保留 store 和附件子资源跟随。修复前证据 `doc/logs/2026-11-05-unity-v3-before.json`。源码备份 `build/source-backups/unity-texture-view-v3/files/`；只修改 Unity 环境。

### 2026-11-05 Unity v3 验证完成

根因和修复见 [v3](renderdoc_unity_v3.md)：补齐 MSAA sample 读回、macOS GL 无 stencil texturing 的 DS 显示表示、回放附件保留与 memoryless backing、输出 mip/slice、CPU min/max/histogram。Release/Debug 成功；原用户 Frame 1934 全部 705 draws / 1,207 次附件读回通过，显示输出 sample/深度/模板、事件回退和 Save/Load 通过；新截 Frame 34 抽查通过；15 GPU tests / 42,407 assertions 通过，GL/Vulkan 回归通过。GUI 已见 EID 2080 RT 和 EID 3311 深度，DS 原值约 0..0.00979，需自动范围才能清楚观察；实际 stencil 全 0 的检查点保持真实黑色。兄弟环境基线不变。

## 2026-11-05 Unity v4：Texture Viewer 上下方向检查（处理中）

检查发现 MetalReplay::RenderTexture 在上传原始纹理行之后强制反转 cfg.flipY，而 GL texture display 已执行自身默认坐标转换；当前测试只校验 GetTextureData/PickPixel 行顺序，未校验实际输出 top/bottom。现增加非对称 SS/MSAA RT、Depth、Stencil 输出行方向和手动 Flip Y 的 GPU 验证，再据失败结果修复。备份 `build/source-backups/unity-texture-orientation-v4/files/`，只修改 Unity 环境。

方向对比修正：新增真实输出 top/bottom 测试在原实现通过（450 assertions / 2 cases）；试验去掉 cfg.flipY 取反后两项输出方向测试均失败。因此保留原生行与 GL 坐标转换，不将 Unity 中间 RT 的倒置投影误判为全局显示 bug。当前用户 Frame 1495、EID 2435、RT 53988，Flip Y 未开启；将以该纹理的显示翻转设置校正查看方向，同时验证源数据/拾取不变。

### Unity v4 验证完成：校正当前查看方向

真实输出测试排除了底层多翻一次的假设，MetalReplay::RenderTexture / PickPixel 与 v3 完全一致。当前 Frame 1495 / EID 2435 / 1920×1080、2×MSAA RT 53988，在 Texture Viewer 的 Zoom 右侧打开 Flip Y 后，主视图地形在下、树干直立，γ 保持原来的开启状态。结合该附件为 Unity 场景中间 RT，判断倒置来自中间 RT 的渲染投影/内容方向；本次未逐项还原 Unity shader 投影矩阵，不能把这一判断扩大为所有 Unity RT 自动翻转的规则。

Debug 最终构建成功，15 Metal tests / 42,616 assertions 通过；新增真实输出方向检查覆盖 SS BGRA/sRGB/HDR、MSAA sample/平均、depth、stencil 和手动 Flip Y。试验删除底层 cfg.flipY 取反导致两项失败的日志保留，仅用于否定该方案，未进入交付。没有修改 Release 后端、重建 Release、重启 Unity、重新截帧或改用户工程。本批仅增加测试源码，未另跑 GL/Vulkan；其后端没有变化。兄弟环境隔离结果见 doc/logs/2026-11-05-unity-v4-verification.json。完整记录见 [v4](renderdoc_unity_v4.md)。

## 2026-11-05 Unity v5：跨捕获、逐绘制的默认方向修复（处理中）

用户新 Frame 94321 复现：此前 Flip Y 是当前查看状态，重新打开捕获仍为 false；缩略图路径始终 false，上一轮未实现自动方向。原始行顺序保持正确，但 Unity 相机附件的查看约定没有映射到 GUI。当前在 TextureViewer 中按 Metal + Unity 相机绘制来源识别附件，默认翻转相机 RT/DS，排除 LUT、Editor UI 和 Present 输出；主图/缩略图一致，手动覆盖按纹理保存。仅改 Unity GUI，不改捕获/回放数据。真实帧方向导出显示 RT53988 与 DS53998 均倒置，Editor UI 输出89767原生正常，不能全局翻转所有纹理。新帧后处理输出另有黑色/条纹，暂不将其认定为方向验收通过。源码备份 build/source-backups/unity-texture-orientation-v5/files/。

### Unity v5 完成：显示层自动方向

根因补充：v4 只手动切换了当前查看状态，没有实现捕获重开后的默认方向，且缩略图 DrawThumbnail 始终按 flipY=false。v5 在 TextureViewer 按 Metal API、Unity marker、相机子树内 draw 的 outputs/depthOut 建立附件集合；排除 ColorGradingLUT、Present，过滤非 2D/cubemap/SwapBuffer。每次 UI 选择/事件变化采用该纹理的默认方向，手动覆盖按资源保留到当前捕获关闭；程序化恢复不会误写覆盖。RGB 缩略图按同一方向交换行，原始 GPU 数据与像素坐标通过现有 m_TexDisplay.flipY 逻辑保持一致。

Debug/Release GUI 构建成功，最终 Release 库与构建前 SHA-256 一致；没有重新编译 Metal 捕获/回放实现，也未重启 Unity。部署后恢复独立 bundle ID/Profile。当前 Frame 94321 重开后 EID 3003 的主图与缩略图自动正向，随后 EID 2994 再确认仍正向；UI 期间观察到用户在切换事件，后续仅只读观察，没有继续覆盖用户的当前选择。DS 的自动目标分类有单测，未再人工操作用户窗口验证 DS 切换/手动覆盖。新方向 Catch 测试 2 cases / 31 assertions 通过；加既有 helpers 的 Catch 部分 3 cases / 31 assertions 通过。整条 --unittest 命令最终 exit 1，原因是后续 Python binding consistency 检查报告既有 Metal API 缺少文档，不得把完整 runner 写成通过。

本批对原有两环境的保护文件核对结果在 verification.json。未另做新捕获、Save/Load 或所有绘制的 GUI 检查；后处理已有的黑色/条纹问题仍另列未解决，不因方向修复认定通过。详细记录 [Unity v5](renderdoc_unity_v5.md)。

## 2026-11-05 Unity v6：后处理黑屏/条纹分析（处理中）

Frame94321 在 EID4600 的输入53989颜色正常而输出54004全黑；EID5810输出53984横向条纹。对比同一资源在完整帧提交后：Bloom54004有 HDR 非零颜色，53984恢复完整正确场景。相同 UBO7 的1918208/1926656等偏移在中间事件为零或旧数据，完整提交后变为正确的 BlitScaleBias。根因是 CPU 在编码后、提交前上传/flush 常量，而部分 ReplayLog 停在 draw 时提前 FinishReplayCommands，遗漏后续上传。修复应只补齐已编码的待提交命令所需 CPU 写入，不能执行后续绘制或导入下一次提交的覆盖数据。备份 build/source-backups/unity-postprocess-v6/files/。

### Unity v6 后处理修复验证完成

已补齐部分回放在原commit前的CPU上传，并按捕获顺序提交已编码命令，跳过后续GPU命令。新GPU用例修复前2失败，修复后64断言通过；全Metal16 tests / 42,680 assertions通过。Debug Frame94321及Release Frame248565各17后处理draw、13个最后写入与完整提交一致，往返和保存重载一致。当前Release GUI已实见Frame248565 EID4579 Bloom亮部、EID5789完整正向最终合成，无原横向条纹，主图/缩略图一致；保留最终事件供用户查看。

原Frame1934全705 draws / 1,207 RT/DS读取、事件回退、保存重载通过；OpenGL纹理/UBO/重复/保存重载通过；Vulkan旧捕获独立回放通过。12,095个兄弟环境保护文件不变。Release/Debug均完成构建/部署，Debug GUI未启动实测；没有新捕获、改Unity项目或重启Unity，格式0x6保持。完整源码范围、测试证据和持库路径检查偏差见 [v6](renderdoc_unity_v6.md)，v5中后处理待办已关闭。


## 2026-11-05 Unity v7：新捕获 Bloom 接近黑色的显示复核

实际新 Frame568241 的 17 个后处理 draw 均有非零输出，13 个最后写入与完整提交逐字节一致，反向切事件原始哈希一致。独立解码 R11G11B10 后，16 个 Bloom draw 的 min/max、GL proxy 像素拾取一致；4 种 γ/范围组合共64张实际输出、18,645,840个 RGB 字节与 CPU 参考比较，最大误差1/255。没有复现 v6 前的部分回放丢数据。

最暗的30×16层 EID7744 最大RGB约(0.04834,0.07715,0.09961)，默认 γ override 开、Range 0–1 时最大显示仅(13,20,25)，因此近黑。关闭 γ 并用魔棒自动范围约0.00002–0.09961后，GUI可见蓝白色模糊亮部；EID8124最终Bloom输出γ关、0–1可见天空/花草亮部，当前窗口保留在此；EID8204完整合成导出正常。Bloom本身是阈值提取后的亮部，小层级很暗不代表缺失。主视图范围不会同步到右侧默认映射缩略图。

本次新增诊断脚本和文档，没有修改生产 C++/二进制、Unity工程或重编译/重启/新捕获；本帧本次未Save/Load、未另跑GL/Vulkan。详细证据、γ按钮真实含义、查看步骤、支持边界和备份见 [Unity v7](renderdoc_unity_v7.md)。


## 2026-11-05 Unity v8：Mesh Viewer VS In / VS Out（处理中）

Metal RenderMesh / InitPostVSBuffers / GetPostVSBuffers 为占位实现，通用 PipeState 也没有提供 Metal 顶点属性和 VS 反射，因此输入/输出 Mesh 均为空。计划复用已验证的 GL proxy 点线渲染，补齐输入布局，并在原生 Metal 上对顶点 AIR 输出插桩读回真实 VSOut。保持实例、索引、baseVertex/baseInstance 及提交前上传语义。当前 Unity 直接持有 Release build/lib 旧 inode；构建先用现场检查无持库进程的 Debug，不能重链被 Unity 使用的 Release。备份 build/source-backups/unity-mesh-view-v8/files/。


### Unity v8：Mesh GPU 验证、Release 部署完成，GUI 人工验收待解锁

已补齐 Metal VS In 属性/缓冲描述，复用 GL proxy 点线绘制；通过 AIR 插桩在原生 GPU 上执行原顶点程序并导出 VSOut。覆盖索引宽度/偏移、负 baseVertex、baseInstance、实例、输出 position 首列及 tight stride；保留 v6 提交前 CPU 上传和原事件 RT/DS。无附件 RenderPass 缺 defaultRasterSampleCount 导致的 GPU Internal Error 已通过 Metal Validation 定位修复。Show Whole Pass 仅收集当前事件之前的同 pass 绘制，避免未来网格。

最终全Metal19 cases / 43,217 assertions通过。Debug和Release各验证Frame568241的33个shader/34次实例/118张实际点线图像，反向事件及Save/Load一致；34份VSOut跨构建哈希相同。最终Release抽查EID3625、4742、6994、8204及保存重载通过。17个后处理draw、13个完整提交参考和重复通过；GL纹理/UBO/保存重载、Vulkan3draw顶点输入/反射/纹理重复通过；兄弟环境12,095个保护文件未变。

为保护Unity PID42421加载的旧Release build/lib，新建build/macos-arm64-mesh-release并全新配置编译；最终App部署到原日常build/macos-arm64-make-release/bin/qrenderdoc.app，App内库为v8，旧build/lib捕获层哈希不变。CLI/Python用新build验证，不应误用旧build/lib。未改Unity工程或重启Unity，格式0x6兼容旧帧。

CUA确认Mac锁屏且自动解锁失败，已请求解锁但未获反馈，因此尚未启动新版GUI进行Qt面板人工验收；不得用原生ReplayOutput出图代替这一项。支持边界、鼠标拾取/高级shader输出限制、查看入口、备份及补丁见 [Unity v8](renderdoc_unity_v8.md)。


## 2026-11-05 Unity v9 Shader 查看与图形调试分析

VS/FS Function 行仅进入 Resource Inspector；FS GetShader 返回空，PipeState 只有 VS/CS 反射。DebugVertex/DebugPixel 为空实现。计划共享 AIR 指令追踪，选中 draw 临时绑定插桩 pipeline，完整回放后恢复。捕获源码/内嵌源码真实存在时显示 MSL，无源码时 AIR；不伪造反编译源码。现场 Unity PID42421 持有旧 make-release/lib，独立 mesh-release 和 Debug 无持有者。


### Unity v9 分析与验证结果

已补齐 VS/FS/CS View Shader、FS 反射、真实 MSL / AIR 显示和 VS/FS GPU 指令轨迹。源码可由运行时捕获、AIR 元数据或 metallib SARC 提供；链接器会将 -frecord-sources 从 AIR 独立存储，不能只查 bitcode。隐式基本块须覆盖同模块所有函数，描述寄存器类型时须排除返回聚合及调试元数据。真实地形/普通Mesh/Bloom/最终合成共6条轨迹，Debug/Release、反向切换和保存重载一致，RT/DS恢复一致。Qt 验证真实 VS 和 Bloom FS 的 MSL/AIR 及 F10/Shift+F10 寄存器变化；不是完整 MSL 符号调试。标准20个Metal用例43403断言通过，GL/Vulkan/Mesh/后处理回归通过。原Unity帧全局MetalValidation有既存StoreAction断言，独立图形追踪Validation通过。完整边界、日志、部署和回退见 renderdoc_unity_v9.md。


## 2026-11-05 Unity v10：自定义 Metal pragma 与 MSL 调试符号

Unity2022.3只原生识别enable_d3d11_debug_symbols；官方列出的生成符号平台不包括Metal。方案：Editor包通过ShaderUtil.UpdateShaderAsset在内存编译副本中转换自定义pragma，不修改磁盘Shader/GUID；对标记Shader注册策略。Native按Unity pipeline label匹配，离线编译实际MSL的全调试版本，将符号库写入独立RDC section；新replay使用该库提取AIR、MSL行号及变量符号。捕获格式主体0x6保持兼容。当前用户Unity42421持旧build/lib，GUI33232持日常App的v9 SDK，均不可覆盖；v10使用独立symbols-release构建和空闲Debug构建。


## 2026-11-05 Unity v11：Pipeline 纹理悬停与 Resource Inspector 预览

- 仅修改 Unity 独立环境。公共 PipelineStateViewer::hasThumbnail / updateThumbnail 两处漏掉 Metal GetResource 分支，导致 VS/FS/CS 纹理没有悬停小图。SetupResourceView 的右键路由已有 Metal，不能仅检查该方法就认为预览已接入。
- 名称上的资源链接打开 Resource Inspector；此面板原来仅显示创建参数、关系与 Usage，需再次 View Contents 才打开完整 Texture Viewer。新增直接图片、类型/尺寸/格式/mip/layer/sample 信息和子资源选择，Go / 双击仍用 Texture Viewer 的锁定资源 tab。Texture Buffer 按 GL/Vulkan 方式打开 Buffer Viewer。
- 原型使用新增 CustomPaintWidget 原生窗口，实测元数据正常但预览空白；最终采用 640×180 离屏 ReplayOutput + RGB 读回 + QLabel 图片，避免 Cocoa 窗口图层与标签切换问题。未改 Metal 捕获/回放后端。最终实现保留异步去重、请求代号、关闭前排空回放队列及 output 释放。
- Release Qt 单独 make 构建，SDK 保持已验收 v9（SHA256 a1079da78be8800aa005be3884bc96983099bab08ff57bbdb03ab65379a2dda9）。源码树中先前 v10 调试符号半成品保留；本轮不把它链接或部署到日常程序。
- 实际 UI 已验：Unity frame285 的 Texture2801 cube +X→+Y 图像变化、Texture2692 BC3_SRGB 11级 mip 列表及 mip4 64×64 图像、View Contents 完整 Texture Viewer；关闭旧帧加载 compute_frame656_saved_api 后，EID11 的 CS 纹理链接显示 Texture156 黑白棋盘图像。
- 回放验证脚本 verify-texture-previews.py：Unity EID4991 为15纹理/23子资源，Compute frame3 EID11 为2/2，GL EID25 为5/7，Vulkan EID21 为6/7，合计28资源/39子资源；所有原始数据非空、640×180 RGB读回长度正确且重复显示逐字节相同。日志在 doc/logs/2026-11-05-unity-v11-textures-*.json。GL驱动有既存 unloadable 1D sampler / CopyBufferSubData 提示，不能把读回成功扩大为全格式像素正确。
- 边界：本轮 GUI 工具没有纯鼠标移动/悬停接口，点击/拖动后 tooltip 会被鼠标按键收起，因此悬停弹窗仅完成路由修复及编译，未取得弹窗可见的 UI 验收证据。array/3D/sample 控件已实现，实际 GUI 本轮验收覆盖2D/mip/cube，未单独验收3D和多array、多sample。remote replay 保持不显示本地预览。


## 2026-12-18-01｜迁移目录全新 Release 编译与 Mac 安装包

- **规则与路径核对**：阅读上级和本环境 AGENTS.md、README、当前版本索引与最新开发记录。旧上级文档仍有迁移前目录名；本次以实际 `renderdoc-1.47-unity/`、本环境 AGENTS.md 和 environment.json 为依据。三套源码、构建、运行配置和安装包均独立；未链接兄弟环境的源码/build/运行库，也未修改共享用户级 Vulkan manifest。
- **现场工具链**：Apple Silicon arm64，macOS 26.6，Xcode 27.1（27A9275），CMake 3.30.9，Qt 5.15.19，Python 3.11.17，PCRE 8.45，MoltenVK 1.4.2，Vulkan loader 1.4.363.0。最低部署 macOS 26.0，Release，GL/Vulkan 和 GUI/Python 开启。编译前独立执行进程及 lsof 检查，未发现本工作区目标库被 Unity/RenderDoc 占用。
- **独立构建**：当前目录没有旧 build，使用 `./build-renderdoc-macos.sh` 从头配置/编译。每环境保留自己的 SWIG ZIP 实体副本，复用历史已校验的归档内容，SHA-256 为 `9d7e5013ada6c42ec95ab167a34db52c1cc8c09b89c8e9373631b1f10596c648`；没有使用系统 SWIG，也没有下载/升级 RenderDoc。
- **构建结果**：Release 成功，App 为 `build/macos-arm64-make-release/bin/qrenderdoc.app`，core/App 内库架构为 arm64。构建与恢复日志：`logs/2026-12-18-unity-build-driver.log`。Quick Look 在工具沙盒内生成图标时失败；保留失败日志，仅在获准的系统权限下执行各自 CMake 已生成的图标目标，再按原构建流程完成，未禁用功能或修改第三方源码。
- **打包**：现有 `scripts/package-macos-release.py --stage-only --tag 20261218` 部署私有依赖、重定位并 ad-hoc 签名；`--image-from-stage --tag 20261218` 创建镜像。137 个 Mach-O 架构与依赖审计通过，无 Homebrew/其他环境绝对依赖和外部 App 链接；`codesign --verify --deep --strict` 通过。
- **安装包**：`install/RenderDoc-1.47-Unity-macOS-arm64-20261218.dmg`，49,934,672 字节（47.62 MiB）；SHA-256 `dbf008a07e0353bf39200730bb5482935bac347c77005fdfe1d9908def48dd95`。对应 `.dmg.sha256`、`package-20261218.json`、`verification-20261218.json`、`安装说明.txt` 均在本环境 install。未做 Developer ID 签名/Apple 公证。
- **镜像验收**：`hdiutil verify` 通过；只读挂载、逐文件 SHA-256 和链接目标比对（198 普通文件/37 符号链接）通过。直接从挂载的新路径启动打包内 Qt 程序与嵌入 Python，标准库定位在 App 内；运行库检查无 Homebrew/兄弟目录加载。回放 gl, vulkan, compute, unity 历史帧，事件切换后的纹理重复读回逐字节一致。启动前后 strict 签名均通过，镜像已卸载。详细报告 `logs/2026-12-18-unity-packaged-smoke.json`、`logs/2026-12-18-unity-mounted-smoke.json`；对应测试脚本/进程日志保留同目录。
- **测试配置**：首次 Qt 启动停在 Analytics 首次设置对话框，采样证实为等待对话框；随后仅在本环境 `runtime/package-smoke/config/UI.config` 中关闭统计和自动更新后测试成功，没有改用户正式 profile 或发布默认值。测试启动真实 QApplication、嵌入 Python 和回放器，但未进行完整人工交互 UI 验收。
- **历史与范围**：回放夹具独立复制到 `doc/captures/release-20261218/`，来源/哈希保存在 fixtures.json；未新增应用捕获，不能把历史帧回放等同于重新验收所有应用。GL 有既存 CopyBufferSubData/1D sampler 日志，未将本轮通过扩大为全 GL API 覆盖。原文档/脚本备份 `build/source-backups/macos-release-20261218/`，记录增量 `doc/patches/macos-release-20261218.patch`。
- **发布基线控制（源码/脚本修改）**：遵循本环境“v10 未验收不得因全量构建带入发布 SDK”要求，新增 `scripts/prepare-release-source.py`、`unity-release-v9-native.patch/json`，默认 Release 先复制本环境源码到 `build/release-source-v11-v9/`。从同一 Unity 环境历史 `unity-msl-symbols-v10/files` 经原 manifest SHA-256 核验，生成 11 个原生文件的 v9→v10 增量；仅在发布副本反向应用（fuzz=0）并逐文件核对 v9 SHA-256，移除副本的两个 v10 新文件。原开发源码/v10 工作保留不改；v11 Qt 界面保持当前源码。发布副本和开发树指纹记录 `build/release-source-v11-v9.json`，后续源变化会明确要求审查/归档旧 build，避免静默复用缓存。`build-renderdoc-macos.sh` 仅将 Release 的 `cmake -S` 改为此副本；Debug 开发入口未变。这里是重新编译 v9 源码基线，不是复用旧 v9 SDK 二进制。`nm` 确认本次 core 不含未发布 RENDERDOC_Metal_SetShaderDebugSymbols 导出。
- **功能/回归**：Compute CPU 参考、重复回放、保存重载通过（`logs/2026-12-18-unity-compute.json`）；GL 纹理/UBO、最终 blit、重复回放、保存重载通过（`logs/2026-12-18-unity-gl.json`）。Vulkan EID21 6 纹理/7 子资源与真实 Unity frame285 EID4991 的15纹理/23子资源，原始纹理和640×180离屏预览重复读回一致（`logs/2026-12-18-unity-{vulkan,textures}.json`）。未重新捕获 Unity、未更新实际工程/Editor 包，v10 完整符号调试仍未完成。
