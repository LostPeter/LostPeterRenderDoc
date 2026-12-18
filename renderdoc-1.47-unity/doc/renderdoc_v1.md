# RenderDoc 源码修改记录 v1

本文件保存每次源码修改的功能、具体内容、原因、影响和验证结果，按北京时间日期与任务编号追加。每条记录须关联 `doc/renderdoc.md` 中的分析总结。

## 初始化状态（2026-11-03）

当前源码基线为 `renderdoc-1.47/`。本次任务仅建立 `AGENTS.md` 和工作记录文档，未修改源码，暂无源码修改条目。

## 2026-11-03-02｜Mac 本机构建、启动及 2D 图像分析支持

- **对应分析**：`doc/renderdoc.md` 中的 `2026-11-03-02`。
- **功能与目的**：编译 arm64 Mac 原生应用、CLI 与 Python 绑定；修复 Mac OpenGL 4.1 上普通 PNG 进入分析时被错误判为不支持的问题。
- **修改文件与内容**：
  - `renderdoc-1.47/renderdoc/driver/gl/gl_replay.cpp`：在 Apple、普通 2D 纹理且缺少 `ARB_internalformat_query2` 时，使用原生 `GL_PROXY_TEXTURE_2D` 分配查询探测实际格式支持，避免调用兼容实现未处理的 `GL_INTERNALFORMAT_SUPPORTED` / `GL_FRAGMENT_TEXTURE`。检查基础格式、数据类型、代理宽度及 GL 错误；压缩格式暂交由已有图像转换流程处理。
  - `build-renderdoc-macos.sh`：新增可复现 Release 构建入口，固定 Qt 5/Python 3.11，验证定制 SWIG 包的 SHA-256，使用独立架构构建目录并保存日志。最低部署目标默认设为 26.0，与本机 Homebrew Python 运行库要求一致。
  - `open-renderdoc.command`：新增可双击的启动入口，为该应用进程指定配套 MoltenVK ICD，避免继承旧 Vulkan SDK 驱动路径。
  - `scripts/prepare-macos-runtime.py`：复制 Vulkan loader、MoltenVK 及其许可证到构建目录和应用的 `plugins/MoltenVK/`；生成引用同目录 dylib 的 ICD 文件。处理 Homebrew 文件的只读权限，支持重复运行；同步应用 Info.plist 中的最低系统版本到 CMake 配置值。
  - `scripts/analyse-capture.py`：新增捕获/图像元数据和回放检查入口，输出 JSON，支持仅检查元数据及保留本地诊断日志，使用当前构建的 Python 模块。
- **根因依据**：`doc/logs/2026-11-03-image-replay-native.log` 明确记录 OpenGL 4.1、两项未实现的格式查询与标准 sRGB 纹理失败。首次构建的 Quick Look 失败来自沙箱限制，已通过沙箱外构建解决，无需修改上游图标流程。
- **影响范围**：上游源码修复仅影响 Apple 上缺少 query2 扩展时的普通 2D 纹理支持检查；不改变其他平台、启用 query2 的路径、公共接口或 Metal 默认开关。Mac OpenGL 功能仍受底层 4.1 能力限制。
- **验证**：
  - 最终构建 `./build-renderdoc-macos.sh` 退出码为 0，配置与编译日志为 `doc/logs/2026-11-03-131101-configure.log`、`2026-11-03-131101-build.log`。
  - 修复前 `flag_green.png` 文件识别成功但回放失败；修复后同一 16×16 图像的 `OpenCapture` 成功，生成一个事件和一个 `R8G8B8A8_SRGB` 纹理。
  - 最终构建再次分析 `logo.svg.png`（1024×1024），退出码为 0，实际渲染后端为 OpenGL；见 `doc/logs/2026-11-03-final-image-analysis.json` 及对应 native 日志。
  - 通过启动脚本打开应用和示例图像，在实际 UI 中确认 Texture Viewer 正确显示图像、尺寸、格式，状态栏为 `loaded. No problems detected.`；应用保持打开。
  - GUI、CLI、核心 dylib 和 Python 模块均由 `file` 确认为 arm64；应用内核心库与构建输出的 SHA-256 一致，最低系统版本为 26.0。
  - 两个 shell 脚本通过 `bash -n`，两个 Python 辅助脚本通过 `py_compile`；回退补丁通过 `patch --dry-run -R -p1`。
  - 与原始 ZIP 逐文件比较，仅上游 `renderdoc/driver/gl/gl_replay.cpp` 内容改变，未发现缺失文件；见 `doc/logs/2026-11-03-source-diff.json`。
- **遗留问题**：Vulkan 运行时已安装，但当前实例创建返回 `VK_ERROR_INCOMPATIBLE_DRIVER`；尚未证明 Vulkan 捕获/回放可用。未验证 Metal 和真实 `.rdc` 帧。
- **回退方式**：针对上游源码在 `renderdoc-1.47/` 执行 `patch -R -p1 < ../doc/patches/macos-image-proxy.patch`；先核对差异，避免覆盖之后的用户修改。修改前副本保存在 `build/source-backups/gl_replay.cpp.before-macos-image-fix`；辅助脚本可独立移除，原始源码 ZIP 保留。

## 2026-11-03-03｜Mac Vulkan portability 与真实抓帧修复

- **对应分析**：`doc/renderdoc.md` 中的 `2026-11-03-03`。
- **功能与目的**：使 LostPeterVulkan 的 `vulkan_003_texture_d` 在当前 Mac RenderDoc 中正确创建 Vulkan 实例、显示 Vulkan (Active)、启用 Capture，并支持已捕获帧的本地回放。
- **修改文件与具体内容**：
  - `renderdoc-1.47/renderdoc/driver/vulkan/vk_core.cpp`：在扩展支持列表中，按字母排序加入 Apple 专用的 `VK_KHR_portability_enumeration`（使用头文件现有版本宏）和 `VK_KHR_portability_subset`（spec version 1），避免过滤掉 MoltenVK 所需扩展。后者使用名称字符串，因为当前 vendored 头文件没有其名称宏；没有引入或修改第三方头文件。
  - `renderdoc-1.47/renderdoc/driver/vulkan/vk_posix.cpp`：在 Apple 的 `AddRequiredExtensions` 中，仅当实际驱动报告支持时，为回放补齐 portability enumeration 实例扩展和 portability subset 设备扩展，并避免重复添加。
  - `renderdoc-1.47/renderdoc/driver/vulkan/wrappers/vk_device_funcs.cpp`：Apple 回放实例启用了 portability enumeration 扩展时，同时设置 `VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR`，解决仅加载 MoltenVK 时实例 flags 为 0 导致的不兼容驱动错误。
- **配套配置**：通过 RenderDoc 内置 UI 完成用户级 Vulkan 捕获层注册，manifest 位于 `~/.local/share/vulkan/implicit_layer.d/renderdoc_capture.json`，指向本次运行的 `.app/Contents/lib/librenderdoc.dylib`；没有修改目标工程、系统级 loader 配置或 shell 启动文件。
- **根因**：注入和控制连接原本成功，但捕获层未注册；注册后目标实例创建仍因 portability 扩展被过滤而失败，日志记录 `VUID-VkInstanceCreateInfo-flags-06559`。RenderDoc 自身回放也遗漏对应扩展/flags。
- **影响范围**：新增逻辑均由 `RDOC_APPLE` 限定；保留其他平台原有扩展过滤及实例创建行为。此次支持范围为扩展枚举和实例/设备创建参数；未增加 portability subset 可选 feature/property 结构的序列化支持。
- **验证**：完整增量构建退出码 0；真实目标显示 Vulkan (Active)，Capture 可点击并成功捕获帧 1684；UI 能正确回放 2560×1440 画面。独立 Python 回放也退出码 0，读到 Vulkan 后端、5 个根事件、7 个缓冲区、6 个纹理。详细日志和结果路径见对应分析记录。
- **可审阅补丁**：`doc/patches/macos-vulkan-portability.patch`，包含上述三个源码文件的差异。本次未改变上一条 OpenGL 图像修复。
- **差异验证**：补丁反向应用的 dry-run 通过；原 ZIP 对比确认累计只有一个 OpenGL 文件和本次三个 Vulkan 文件改变，没有缺失文件；结果保存到 `doc/logs/2026-11-03-vulkan-source-diff.json`。
- **回退方式**：在 `renderdoc-1.47/` 下先运行 `patch --dry-run -R -p1 -i ../doc/patches/macos-vulkan-portability.patch` 核对，再根据需要应用反向补丁。修改前副本保存在 `build/source-backups/`，文件名以 `.before-macos-capture` 结尾。需要取消用户级注册时只处理对应 manifest，先确认没有其他 RenderDoc 安装依赖它。
- **遗留问题**：已验证当前样例，其他应用和可选 portability 结构需分别验证；保留 MoltenVK 的特性警告，不承诺所有分析功能均可用。

## 后续记录模板

```markdown
## YYYY-MM-DD-NN｜修改功能名称

- 对应分析：doc/renderdoc.md 中的记录编号。
- 功能与目的：触发场景、原行为和期望行为。
- 修改文件与内容：逐个列出文件路径、关键符号/配置及具体变更。
- 原因与实现：根因、修复方式、关键取舍。
- 影响范围：架构、平台、图形后端、接口及兼容性影响。
- 验证：实际命令、退出码、结果与日志路径；未验证部分如实说明。
- 遗留问题：
- 回退方式：可定位的补丁/提交或具体恢复步骤，保留用户原有修改。
```

## 2026-11-03-04｜RenderDoc Capture 接入 Apple 原生 Metal GPU trace

- **对应分析**：`doc/renderdoc.md` 中 `2026-11-03-04`。
- **功能与目的**：解决目标 Metal 应用已有渲染而 API=None、Capture 禁用的问题；从 RenderDoc 触发真实 Metal 抓帧、保存可迁移的捕获，再交给 Xcode 回放分析。没有注册虚假的 RenderDoc Metal replay provider。
- **文件与具体修改**：
  1. `renderdoc-1.47/CMakeLists.txt`：新增 Apple 默认打开的 `ENABLE_METAL_NATIVE_CAPTURE`，定义 `RENDERDOC_SUPPORT_METAL_NATIVE_CAPTURE`；与未完成的 `ENABLE_METAL` 包装器互斥；配置输出明确写 native GPU trace / Xcode replay。
  2. `renderdoc-1.47/renderdoc/CMakeLists.txt`：仅 Apple native 模式添加 `driver/metal/metal_native_capture.mm`，链接 Metal framework；保留 GL、Vulkan 和旧实验后端代码。
  3. `renderdoc-1.47/renderdoc/driver/metal/metal_native_capture.mm`（新增）：dyld interpose 及 LibraryHook 注册 `MTLCreateSystemDefaultDevice` / `MTLCopyAllDevices`，真实函数指针在 replay 进程也可透传。对实际对象类安装 `newCommandQueue`、`commandBuffer`、`commandBufferWithUnretainedReferences`、三种 `presentDrawable` 方法钩子，保留原 IMP，TLS 防止原生捕获服务内部调用递归进入记录逻辑。按设备跟踪帧号/呈现、注册 IFrameCapturer，复用核心 Tick/ShouldTriggerCapture/Start/End；在命令缓冲区创建前开始 capture，在已呈现缓冲区提交完成后 stopCapture。通过 MTLCaptureManager 的 GPUTraceDocument 获取资源与命令，写入 RDC 自定义 section，明确写入原生格式标记。遵循 FinishCaptureWriting 所有权协议，正确结束捕获；成功/丢弃时回收自建临时目录，打包失败保留原始 trace。检测 replay/MoltenVK 路径后直接透传，避免 Vulkan 叠加捕获。
  4. `renderdoc-1.47/renderdoc/os/posix/posix_process.cpp`：native 模式向目标子进程注入 `MTL_CAPTURE_ENABLED=1`，在设备创建前启用 Apple capture 支持，无须修改目标 Info.plist。
  5. `renderdoc-1.47/renderdoc/core/core.cpp`：允许存在真实 Metal frame capturer 的 native 模式上报 capture supported，不将该状态等同 replay supported；发送“Open captures in Xcode; Metal replay in RenderDoc is unavailable”说明。
  6. `renderdoc-1.47/qrenderdoc/Windows/Dialogs/LiveCapture.cpp`：对已支持且呈现中的 API 也显示提供者的说明文本，让用户在点击 Capture 前可见回放工具限制。
  7. `renderdoc-1.47/qrenderdoc/Code/AppleUtils.mm`：新增 NSFileWrapper 解包辅助函数，采用原始字节与 std::string 接口规避 Cocoa/RenderDoc 公共头类型冲突。校验目录深度/数量/文件名，限制 symlink 为同目录普通文件；原子写入 UUID 临时目录下的 capture.gputrace。
  8. `renderdoc-1.47/qrenderdoc/Windows/MainWindow.cpp`：本地 OpenFile 后识别 Metal native section/version，解包并用 QDesktopServices 打开 Xcode；失败显示具体错误，成功显示 trace 路径；不进入 RenderDoc replay controller 初始化。
  9. `build-renderdoc-macos.sh`：显式配置 `ENABLE_METAL=OFF` 与 `ENABLE_METAL_NATIVE_CAPTURE=ON`，使后续重复构建保留本次能力。
- **实现取舍**：原实验性 Metal 后端所缺的是大量资源/编码器捕获及完整回放架构，不能通过开关或 supported=true 获得。本批使用 Apple 的捕获实现覆盖目标使用的预编译 shader、纹理、采样器和 encoder，RenderDoc 负责启动、控制、保存与打开，分析交给 Xcode；API 捕获支持与 replay 支持分别表达。自定义 RDC 可保存/复制，普通未打补丁 RenderDoc 不会误当成完整 Metal replay 数据。
- **影响范围**：Apple arm64 已验证。非 Apple 不编译新文件/定义；旧实验性 Metal 可独立选择并须关闭 native 开关。GL/Vulkan 选项和此前修复保留，Vulkan 回放路径有实测回归结果。其他目标、架构和 Metal 调用组合尚未验证。
- **验证结果**：最终 `./build-renderdoc-macos.sh` 退出码 0；日志 `2026-11-03-135238-{configure,build}.log`。第 786 帧已保存并从 RDC 解包，在 Xcode 实际回放到 2560×1440 画面、1 个命令缓冲区、2 个 render encoder、4 次 Draw；最终版本同一会话第 1502 / 2817 帧连续抓取通过、成功临时目录回收通过；第 1502 帧副本已归档。Python metadata 的 Metal LocalReplaySupport=Unsupported 为设计结果。原 Vulkan 第 1684 帧 OpenCapture 回归通过。详情及哈希见对应分析记录。
- **限制**：未实现 RenderDoc 内部 Metal 回放/着色器调试/缩略图，其他 Metal 用法仍需分别测试；这批代码不能被描述为全功能 Metal RenderDoc 移植。
- **回退**：本批增量为 `doc/patches/macos-metal-native-capture.patch`，在工作区根目录执行 `patch -p1 -R < doc/patches/macos-metal-native-capture.patch` 可回退本批，执行前核查后续是否有叠加修改。备份在 `build/source-backups/metal-native/`，不得从原 ZIP 全量覆盖而丢失此前 GL/Vulkan 修复。仅停用新功能也可将构建脚本 native 开关改 OFF 并重建，原实验性 ENABLE_METAL 保持 OFF。

## 2026-11-03-06｜原环境整理及运行 profile 隔离

- **对应分析**：本环境 doc/renderdoc.md 的 2026-11-03-06。
- **目的**：原环境保持 GL/Vulkan 开发职责，Metal 工作有独立源码、build 和记录；迁移后重新构建仍可捕获、回放。
- **功能整理**：完整保留 GL 二维 proxy 和三个 Vulkan portability 修复文件；撤回此前本项目 native Metal bridge 在 CMake、core、posix_process、AppleUtils、LiveCapture、MainWindow 的增量，新增 bridge 文件已先迁入 Metal 环境。原实验性 Metal 上游源码保留，开关 OFF。
- **本轮源码**：apple_stringio.cpp 新增绝对路径 RENDERDOC_CONFIG_DIR 覆盖，默认路径行为保持；QRDInterface.cpp 使用同一环境变量分隔 Qt UI 数据；MainWindow.cpp 用 RENDERDOC_WORKSPACE_NAME 标识窗口。两边共同采用这一组环境基础设施，未来 Metal 算法改动不得再触及本环境。
- **脚本/打包**：构建脚本显式 ENABLE_METAL=OFF；本环境 workspace.py/run-renderdoc.py 与 shell 入口、analyse-capture.py 统一本地路径；prepare-macos-runtime.py 同步核心库、设置 bundle ID / LSEnvironment、生成私有 layer manifest；新增 smoke-capture.py，用本环境 Python 库及专用临时 layer manifest 验证真实 API，完成后只结束自身测试进程。
- **目录**：源码、build、脚本、doc 和 ZIP 按本环境 README.local.md 归位。旧活跃缓存仅归档，未直接重用或改写其绝对路径。源码与脚本采用各自普通文件，不链接兄弟环境。
- **验证**：本环境完整重建退出 0，新 Vulkan 第 9 帧捕获与回放成功，OpenGL image viewer 回归成功，原环境 UI 成功；两套独立路径和 core 配置已检查。日志、SHA 和限制见对应分析。
- **备份/补丁**：通用源码修改前文件在 build/source-backups/v1-isolation/；旧混合 build 在 build/archive/pre-isolation/；原 ZIP 在 archives/；本轮及全量源码补丁见 doc/patches/macos-workspace-isolation.patch、macos-original-full-source.patch。不要用旧 Metal 增量补丁覆盖新的目录隔离设置。


## 2026-11-03-08｜内部原生 Metal v1：shader 和 Buffer 资源基础

- **对应分析**：`doc/renderdoc.md` 的 2026-11-03-08；独立路线/版本见 `doc/renderdoc_metal_internal_v1.md`、`doc/renderdoc_metal_internal_versions.md`。
- **功能目的**：开始实现 RenderDoc 自身 Metal 资源记录和重建，先消除二进制 shader 无记录、函数 ID 不匹配、Buffer 初态不能读取/应用等阻塞点；不把该阶段描述成完整 Metal 帧捕获与分析。
- **源码文件和内容**（均在本环境内层源码）：
  - `renderdoc/driver/metal/metal_device.h`、`metal_device_bridge.mm`、`metal_device.cpp`：声明和实现 newLibraryWithData，真实 Metal 调用成功后才包装；映射分段 dispatch_data 并存储二进制，读取 chunk 后重建库、登记捕获 ID 和父资源。跨 C++/Objective-C++ 方法用 void* 传递 dispatch 对象以保持 ABI 一致。初始化 replay 状态与 MetalReplay 描述对象，仅捕获模式注册 frame capturer / FirstFrame；设备创建为空时透传空返回。修正默认库数据读取及自动释放对象所有权，默认/源码库失败不包装空对象。
  - `metal_core.cpp`：分发二进制库读取；无结构化 chunk 上下文时不读取空的 SDFile。
  - `metal_library.cpp`：函数 replay WrapResource 使用捕获 Function ID；失败返回 false/NULL。
  - `metal_resources.h`、`metal_manager.h`：包装器保存资源类型，WrapResource 设置类型；初态对象使用正常 C++ 构造、CPU 数据回收，移除原先 Free 断言。
  - `metal_init_state.cpp`：读取初态后保存字节；Shared/Managed memcpy 和通知，Private 创建 Shared upload buffer 并 blit/wait；缺失初态创建零快照。补尺寸/模式/指针和 Private GPU 读回失败检查；捕获 Shared 基础快照按真实长度调整。
  - `metal_function_bridge.mm`、`metal_render_command_encoder_bridge.mm`：按当前 SDK 的实际弃用范围标注旧 argument reflection / useResource(s) / useHeap(s) 方法，不屏蔽全局警告，也不声称这些入口已实现捕获。
  - `CMakeLists.txt`、新增 `metal_backend_tests.cpp`：开发构建编入两个显式选择的真实 GPU 集成用例，验证真实桥接捕获的创建 chunk、Buffer CPU/GPU 初始数据、重复恢复、目标 metallib 和函数 ID 重建；沿用 Catch 和生产序列化/恢复路径。
- **配套脚本和文档**：新增环境根 `build-metal-internal.sh` / `test-metal-internal.sh`，独立 Debug build/runtime；不改常规 Release 脚本及默认启动器。新增内部 Metal 版本索引和 v1 说明，更新本环境 AGENTS.md / README.local.md；继续按规定维护总分析和总源码记录。未修改兄弟 GPU trace 环境。
- **验证**：最终 Metal 实验编译退出 0；目标顶点和片段库两次真实 GPU 运行各 2720 assertions / 3 cases 全通过（包含上游格式用例）。普通 Release 重建成功，核心及 App 核心哈希未变；已有 Vulkan 帧和 OpenGL image viewer 回归成功。补丁反向 dry-run、脚本 bash -n 通过。日志和限制见对应分析，不能把这些测试写成整帧、UI 或跨进程回放通过。
- **影响与限制**：本批源代码只在 ENABLE_METAL=ON 的实验构建编译；正常 GUI 仍不开启未完成后端。纹理、sampler/depth、目标绘制命令、完整文件读取、IReplayDriver、UI、同步和生命周期等仍需后续实现，Managed 只有编译验证。
- **回退**：源码增量 `doc/patches/macos-metal-internal-v1.patch` 已反向 dry-run 通过，修改前归档在 `build/source-backups/metal-internal-v1/metal-before.tar`。后续要回退时先核对补丁与新增文件，保留新的用户修改；常规构建不依赖新增实验脚本或 build。不要覆盖原 GL/Vulkan 修复，也不要复制兄弟环境的 GPU trace 后端代替内部实现。

## 2026-11-04-01｜内部 Metal v1：原生帧、资源状态、绘制与基础分析 UI

- **对应分析/版本**：`doc/renderdoc.md` 同编号；独立路线 `doc/renderdoc_metal_internal_v1.md`、`renderdoc_metal_internal_versions.md`。本批始于 2026-11-03，验收完成于北京时间 2026-11-04；仍为 v1 开发阶段。
- **功能结果**：指定 metal_003_texture_d.app 通过 RenderDoc 自身记录原生 RDC，关闭 app 后独立进程由 Metal 执行资源恢复和绘制，GUI 查看输出、事件、绑定和原生状态；不使用 Xcode GPU trace 代替内部回放。普通 Release 继续 Metal OFF。
- **纹理/资源**：`metal_texture.{h,cpp}`、`metal_texture_bridge.mm`、`metal_manager.h`、`metal_init_state.cpp`、`metal_serialise.cpp`、`metal_core.h` 增加 texture subresource 布局、GPU buffer↔texture 初态往返、mip/array/cube/3D 行距处理、D32S8 分平面、尺寸验证、replaceRegion 上传记录、初态读取和应用。版本0x3添加 plane 字段；v2读取默认plane0。修正 shared Buffer 当前内容快照与创建时 hasData 的语义。
- **sampler/depth-stencil**：新增 `metal_state.{h,cpp}`、`metal_state_bridge.mm`，捕获全部已列 descriptor 字段并重建原生状态对象，登记类型/父资源、支持原生对象 label/device/gpuResourceID 查询；`metal_types.h`、resources、stringise、serialise 等补完整类型及字段反射。LOD bias 用运行时 selector 与 SDK bridge 读取/写入。
- **命令和事件**：`metal_device.*`、command queue/buffer、render/blit encoder 及对应 bridge 创建真实回放对象，补绑定、动态状态、inline bytes、instanced/indexed draw、编码结束和提交等待，记录 ActionDescription/APIEvent 及颜色/深度输出、pass 与当前状态；capture 资源引用包含 sampler/depth/index/texture。command buffer completion/scheduled handler 向应用保持 wrapper 参数。新增部分 residency hints 透传以兼容 MetalKit；未宣称全 blit/compute API 已实现。
- **绘制正确性**：`metal_types.cpp` 的 `sourceRGBBlendFactor` 改为读取同名 RGB getter，修复 ImGui 字体色块；pipeline wrapper 保存 descriptor 供原生状态显示及 vertex stride 查询。
- **生命周期与捕获钩子**：`metal_types.cpp`、`metal_types_bridge.h`、helpers bridge 及所有已包装协议的 bridge 改为真实对象持有清理 token，应用 retain/release/autorelease 转发真实对象；资源保存管理器指针，销毁时只移除同一个 wrapper 的 map 项；重放 transient detach 和设备/manager/dummy 清理。提交列表明确持有 record/真实对象到序列化结束，消除重复释放。Metal CMake 设置 `METALCPP_SYMBOL_VISIBILITY_HIDDEN`，不再抢占客户端 metal-cpp 工厂；hook 按调用栈绕开 MoltenVK/GL 内部设备创建。
- **回放驱动**：`metal_replay.{h,cpp}` 实现 IReplayDriver、Metal provider 注册、RDC 段/版本读取和 structured export、创建/初态/帧命令循环、按 EID 恢复并执行、GPU finish、资源/Buffer/Texture 描述与 readback、纹理显示代理、GetPassEvents、当前绑定 descriptor/sampler 查询、原生 pipeline 文本。先进 API 保持明确 unsupported/capability=false，不以空数据充当已实现。
- **公共 API/UI**：`replay_enums.h` 末尾追加 GraphicsAPI::Metal（保留既有枚举值）、`renderdoc_tostr.inl` 与 core 映射；`pipestate.{h,inl}` 新增 Metal 当前 pipeline/vertex/index/texture-output/depth/topology 的公用查询；`renderdoc_replay.h`、IRemoteDriver、ReplayController 增加默认空的可选 native state 查询和本地 Metal PipeState 填充，不要求其他后端实现。`PipelineStateViewer.{h,cpp}` 增加只读原生 Metal 状态面板、EID 异步更新、持久化布局与首次 showEvent 路由，避免被默认 D3D11 页覆盖。专属阶段式 Metal GUI 与 shader reflection 尚待实现。
- **构建/脚本**：`build-metal-internal.sh` 支持显式 GUI 配置，新增 `build-metal-gui.sh`、`open-metal-internal.command`，保留 CLI-only 入口。workspace、runtime staging、smoke-capture 采用实验 build 自己的 runtime/config/tmp/share 和独立 app 标识。新增 `scripts/verify-metal-replay.py` 自动逐绘制检查 native API、输出绑定、readback 哈希、重复回放和 PNG 导出；`test-metal-internal.sh` 保存本环境捕获产物。正常启动器不切换到实验 app。
- **测试内容**：新增 `metal_frame_tests.cpp`，经生产 RDC 捕获与 IReplayController 打开回放，覆盖纹理 mip/array 初态、D32S8 双平面序列化恢复、bridge retain/release、半透明 indexed GPU 绘制及公用绑定查询。最终6 cases/22,326断言通过（含既有测试）；实际样例 Frame8 捕获/独立逐事件回放/GUI通过；普通和实验 GL/Vulkan 相关回归见分析文档。未对所有 Metal 格式、接口和高级功能做虚假通过声明。
- **影响边界**：核心 Metal 实现仅在 ENABLE_METAL=ON 编译；公共 API/Qt 的增量进入两套本环境构建，已重建相应 Python 绑定和 GUI。无第三方源码改动、无兄弟 GPU trace 环境改动、无共享用户 Vulkan manifest 切换。两套 build/lib 与 App 内核心一致，清单在 `2026-11-04-01-isolation.json`。
- **回退**：完整变更清单52源码文件/12脚本说明文件见隔离报告。源码补丁 `doc/patches/macos-metal-internal-v1-frame.patch` 在内层源码根执行反向 dry-run；环境补丁 `macos-metal-internal-v1-frame-environment.patch` 在环境根执行。两份反向 dry-run 已通过。基线备份在 `build/source-backups/metal-internal-phase2/`；先核查后续改动再回退，不覆盖原 GL/Vulkan 修复。仅停用实验功能可保留源码并使用常规 Release 启动器。

## 2026-11-04-02｜默认 GUI 路由原生 Metal，保留 Release 明确入口

- **问题**：默认启动器仍打开 ENABLE_METAL=OFF 的 Release，用户用 Metal 样例复测得到 API=None/Capture 灰色；正确的 native build 已存在且可用。
- **修改功能/内容**：环境根 `open-renderdoc.command` 默认将 RENDERDOC_BUILD_DIR 设置为本环境 `build/macos-${arch}-metal-internal-debug`，仍尊重用户显式变量；启动前检查 GUI 文件，缺少时给出 build-metal-gui.sh 与 Release 替代入口提示。新增可执行 `open-gl-vulkan.command` 固定选择原 Release build，保留原 GL/Vulkan 基线和独立 profile。open-metal-internal.command 不变。
- **说明同步**：本环境 AGENTS.md、README.local.md 和 doc/renderdoc_metal_internal_v1.md 更新主入口及如何区分两个 GUI，补充本次真实 UI 验收记录；总分析追加对应编号。未修改 C++、Metal 后端、CMakeCache、二进制或兄弟 GPU trace 环境，无需重建。
- **验证**：bash -n 两脚本通过；通过新的默认入口打开 RenderDoc Native Metal PID71070，GUI 启动样例 PID71120，API=Metal (Active)、Capture启用，真实点击截帧收到Frame691（5,457,591字节），GUI打开回放和2560×1440画面成功。记录及限制见总分析。
- **备份/回退**：`build/source-backups/metal-launcher-route/` 保存旧默认入口及改前说明；增量 `doc/patches/macos-metal-launcher-route.patch`（环境根，反向 dry-run）。回退前确认无后续修改；新 Release 入口亦可直接使用，无需删除或覆盖任何 build。

## 2026-11-04-03｜用户指定主 Release 路径接入 Metal

- **问题与目标**：用户直接打开macos-arm64-make-release/bin/qrenderdoc.app，原来未启用Metal；仅改启动脚本指向Debug并未修复该App。本批必须在此确切路径生成并验证含Metal的新Release。
- **修改内容**：build-renderdoc-macos.sh将ENABLE_METAL由OFF改ON并显式保持GL/Vulkan ON；复用本环境Release源码外构建、Qt/Python及打包流程。open-renderdoc.command默认恢复make-release，并更正缺少App时的构建提示；open-gl-vulkan.command注释更新为同一Release兼容入口。environment.json只更新显示名RenderDoc GL-Vulkan-Metal，bundle ID和环境边界保留；旧metal_native_capture=false字段是此前外部trace开关，不用于控制内部ENABLE_METAL，未混同开启。
- **说明与规则**：AGENTS.md、README.local.md、内部v1文档和版本索引更新“主Release已含Metal”及确切路径验收；02的只改默认路由方案现为历史。主Release与Debug仍分别build/profile，不修改兄弟GPU trace环境。
- **编译和验证**：主Release重建退出0，cache为Release+Metal/GL/Vulkan ON，build/lib与App内core哈希相同。直接打开用户指定App，API=Metal (Active)、Capture启用，手动捕获Frame589（5,455,546字节），GUI打开回放显示正确纹理/ImGui。默认Release Python独立逐Draw回放/重复一致性检查成功，Vulkan/GL图像回归成功；详细证据见renderdoc.md同编号。当前直接启动窗口仍沿用旧环境前缀，App打包显示名已更新，但不把窗口标题更新当作实测。
- **影响/回退**：没有改动Metal/C++算法源码，也没有改第三方源码。旧App/core/cache备份build/source-backups/metal-release-integration/release-before.tar；改前脚本/说明在files/。增量doc/patches/macos-metal-release-integration.patch在环境根反向dry-run通过。脚本补丁回退不自动替换二进制，需要审查后决定恢复旧App或重新构建；不可用Debug冒充新Release。


## 2026-11-04-04｜Metal 图形化管线状态、结构化查询与资源入口

- **功能**：用与 Vulkan/GL 同类的流程图/树形属性表取代 Metal 文本页，按 Vertex Input、Vertex Function、Rasterizer、Fragment Function、Depth/Stencil、Render Attachments 拆分，突出 Metal 独立绑定槽、inline bytes、MTLVertexDescriptor、深度模板、load/store/clear及颜色混合；Compute明确未实现。
- **API与绑定**：新增 `renderdoc/api/replay/metal_pipestate.h` 平台无关结构；`renderdoc_replay.h`、`replay_driver.h`、ReplayController提供默认空的可选GetMetalPipelineState与本地查询转发。CMake注册头，SWIG新增Metal前缀类型映射/数组，元素比较操作满足现有Python数组接口；其他后端无需实现Metal接口。
- **回放状态**：`metal_device.h`缓存结构化动态状态、stage Buffer bindings、depth ID和render pass；`metal_render_command_encoder.cpp`跟踪真实绑定/字节/offset、viewport/scissor、cull/winding/fill/clip/bias、blend constant、stencil refs；SetBytes清理旧Buffer，非索引绘制清理旧索引。`metal_core.cpp`保存实际draw参数且在ReplayRenderPass重置状态；`metal_replay.cpp/.h`按pipeline/pass/depth/sampler descriptor构造完整语义快照，帧开始清理残留；`metal_stringise.cpp`补MTLStencilOperation。
- **Qt UI**：新增 `MetalPipelineStateViewer.{h,cpp}`，注册qmake/MOC；`PipelineStateViewer.{h,cpp}`使用新viewer并接入capture/event/close、资源查询和stage selection。页面异步更新有请求/事件/lifetime guard；复用资源富文本和上下文菜单。Go打开Texture/Buffer/Resource Inspector；inline bytes只读hex窗口；空槽开关、HTML导出、小表格高度自适应及滚动支持。保留其他API viewer路由。
- **验证改动**：`metal_frame_tests.cpp`增加真实GPU回放结构化状态断言（总22,340/6case通过）；`scripts/verify-metal-replay.py`增加逐Draw数量/函数/绑定/附件/动态状态、无残留状态检查和JSON快照。主Release/Debug GUI与Python均重建成功，主App GUI及旧捕获兼容验证、Metal重复回放、Vulkan RDC及OpenGL图像显示回归见分析同编号。
- **限制**：未新增Compute、完整reflection/debug、typed常量/Mesh、Pixel History或MSAA回放，未实现远程RPC传输；HTML文件导出GUI验收尚未单独执行。未修改兄弟环境和第三方代码。
- **回退**：改前文件镜像 `build/source-backups/metal-pipeline-ui/`；源码补丁 `doc/patches/macos-metal-pipeline-ui.patch`（内层源码根反向dry-run）；脚本/说明补丁 `doc/patches/macos-metal-pipeline-ui-environment.patch`（环境根反向dry-run）。通过后审查后续变更再回退；构建产物应重新编译，不覆盖其他环境。


## 2026-11-04-05｜直接Compute捕获/回放、Pipeline State CS与metal_012验收

- **功能/触发**：修复metal_012初始化Compute pipeline的not hooked Fatal，实际支持4次Dispatch后接22次Draw的原生帧。主App真实Capture/Save Capture/重启Load Capture闭环通过；不使用外部GPU trace。
- **新增源码**：`metal_compute.{h,cpp}`定义计算pipeline/encoder包装、12类计算命令序列化与真实回放；`metal_compute_bridge.mm`接入ObjC单槽/数组绑定和Dispatch，元数据合法透传，未支持的GPU入口显式错误；`metal_compute_tests.cpp`真实GPU生产RDC往返/像素/字节/重复回放集成测试。Metal CMake注册4个文件。
- **资源与创建**：metal_types/resources/serialise引入Compute包装类型和对应helper；metal_common追加chunk保持既有编号，metal_stringise补名称和编译期总数校验。device头/实现/桥接支持同步function/options/descriptor pipeline、函数依赖和错误返回；command_buffer头/实现/桥接支持普通/dispatchType/descriptor encoder、归属、记录与回放。
- **状态/执行**：metal_core增加Compute pass重置和RecordDispatch/action维度、ProcessChunk分发、提前结束Compute encoder；metal_device增加计算pipeline/第三阶段绑定、LOD/threadgroup状态和dummy生命周期；metal_replay识别WithoutDraw的Dispatch、生成MetalPipe计算快照、函数Compute类型、公共PipeState计算对象和Compute descriptor/RW纹理查询。Shared/Managed/Private所有Buffer标dirty以捕获帧初态；metal_core.h section升0x4，reader仍支持0x2/0x3。
- **公共API/UI**：metal_pipestate增加computeActive、compute shader、grid/threads/内存/设备限制；pipestate.{h,inl}支持独立Compute pipeline/function查询并清旧值。renderdoc_replay.h修正结构化/文本getter文档归属。MetalPipelineStateViewer增加CS页和真实绑定表、自动定位、阶段启用切换，摘要正确标记MTLComputePipelineState；共用原资源跳转和显示组件。
- **脚本/说明**：新增scripts/verify-metal-compute.py，以样例shader CPU参考、4次Dispatch、common descriptor/state、图形→Compute重复哈希、另存/重载做独立验证；拒绝覆盖既有输出。当前规则/README/内部版本文档更新，新增Compute v1详细验收文档，总分析追加05。
- **验证**：Release/Debug核心、Qt/Python均编译，24,396断言/7GPU用例通过；主GUIFrame656捕获/保存/关闭原程序/重启加载，4,160个CPU参考像素和另存重载一致性、22Draw逐事件、Metal003/VulkanRDC/GL图像回归通过。完整日志/实测范围见renderdoc.md同编号及Compute文档。
- **边界/回退**：仍不支持间接Dispatch/异步pipeline/argument table/完整调试/高级多队列同步，不宣称全部Metal计算功能完成。仅本环境无第三方/兄弟环境修改。改前镜像build/source-backups/metal-compute-v1；源码/环境补丁doc/patches/macos-metal-compute-v1{,-environment}.patch分别反向dry-run通过，回退前核查后续修改并重编译。


## 2026-11-04-06｜间接Dispatch、Compute AIR指令调试和GUI单步

- **功能**：接入dispatchThreadgroupsWithIndirectBuffer的ObjC/包装/序列化/真实GPU回放，保存参数资源引用与offset；每个间接事件前缀回放读参数，生成正确三维尺寸和Dispatch|Indirect事件，避免GPU生成/覆写参数读错。CS页新增间接Buffer/offset、Group/Thread输入与Debug Thread。
- **调试核心**：新增metal_debug.{h,cpp}解析/校验AIR容器、定位kernel/参数/空槽、改写SSA与metadata/PHI、生成GPU记录代码，调用已安装Apple Metal编译器编译/链接；新增metal_shader_debug.cpp将完整Dispatch的所选线程GPU记录转ShaderDebugTrace，处理资源绑定/动态threadgroup memory及前缀/事后恢复。metal_replay提供shader反射/反汇编、ContinueDebug分批、FreeDebugger及诊断；ShaderDebugTrace失败契约修正。源码库/二进制在回放library保留，function记录父library。公用PipeState携带Compute反射/entry；VS/FS等未实现调试返回无debugger空trace及真实错误。
- **格式**：metal_common追加一个chunk，stringise数量校验1242，core版本0x5；reader旧0x2/3/4保留。MetalPipe::State增加indirectBuffer/indirectOffset，其他图形后端保留原路由。新CMake文件注册不修改第三方。
- **测试/脚本**：新增metal_indirect_debug_tests.cpp，扩充metal_compute_tests.cpp非均匀Dispatch真实调试，8case/24,915断言通过；新增verify-metal-compute-debug.py与verify-metal-indirect-debug.py核对实际寄存器、像素/uint参考、反向还原、输出恢复及新RDC另存重载，拒绝覆盖旧另存文件。主Release/Debug核心、Qt、Python构建和GUI前后单步/断点/三维间接调试、旧格式/Vulkan/GL相关回归均通过，详见renderdoc.md同编号及独立调试v1文档。
- **真实范围**：Compute AIR指令级单步已验；MSL源码行级、Vertex/Fragment/Mesh调试、完整资源反射及其他高级Metal接口仍待后续。每shader需实际编译/链接成功才能debuggable，超限/不支持/工具链缺失不伪装成功。
- **回退**：备份build/source-backups/metal-dispatch-debug-v1/files；doc/patches/macos-metal-dispatch-debug-v1{,-environment}.patch分别以源码根/环境根反向dry-run，审查后续修改再回退和重编译。兄弟GPU trace环境没有改动。

- 最终错误路径检查：default library回放保留捕获二进制，间接尺寸前缀回放出错时立即传播错误；debug-build16/release-build5是该小修后的最终产物。真实bundle默认库捕获未另做专项验收。


## 2026-11-04-07｜GL Texture Viewer 最终输出缺图修复 v1

- **行为变化**：在 Mac OpenGL 4.1 捕获带 named-string include 的 GLSL program 时，捕获前设置的 Uniform Block 绑定现在进入初始状态，最终全屏复制 Draw 能恢复完整纹理和 ImGui，而非只显示背景色。旧捕获若已漏记初态，需要重新截帧。
- **源码**：`renderdoc/driver/shaders/spirv/glslang_compile.{h,cpp}` 新增可选 ShaderIncludeResolver 与 glslang Includer 适配，include 文本寿命持续至 releaseInclude；无 resolver 调用保留原编译路径。`renderdoc/driver/gl/wrappers/gl_shader_funcs.cpp` 增加 GL named string 查找、路径搜索和显式长度处理，补齐 glCompileShaderIncludeARB 捕获侧 ProcessCompilation，回放尊重已序列化的长度；规范化路径后序列化，chunk 布局未变。附加 GL include/reflection 单测，第三方源码未修改，原 GL 二维 proxy、Vulkan portability、Metal 功能保留。
- **验证脚本**：新增 `scripts/verify-opengl-texture.py`，面向 opengl_003_texture：逐 Draw 读取纹理、防空画面、最终 blit 与完整场景逐字节相等、查询实际 UBO 常量、切换事件重复回放、PNG 导出、可选 RDC 另存后新 controller 重开与哈希对比。不会覆盖已有保存目标。
- **实测**：指定样例真实捕获、主 Release Texture Viewer、API 保存/重新加载、独立进程重开及像素一致性通过。新帧 CopyBlitObjectConstants UBO offset=(0,0)、scale=(2,2)；最终 Backbuffer Color 与场景完成纹理 SHA256=`19a8ca2aa76595b247c39ad0479e6f32b9406c643f2ce78b3c5eb0969d947995`。完整 GL reflection 回归 2 cases/1,033 断言通过；Metal012 Compute 数值/重复回放、Vulkan RDC 回放、GL PNG proxy 均通过。测试范围和失败探测详见同编号分析记录及日志，未把 API 保存冒充 GUI 保存按钮验收。
- **编译/产物**：`./build-renderdoc-macos.sh` → `build/macos-arm64-make-release/bin/qrenderdoc.app`；最终日志 `2026-11-04-07-release-build3.console.log`。独立 Debug GUI/测试 build2 也成功，单测最终日志 `2026-11-04-07-gl-reflection-unit-final.log`。主核心与 App 内核心相同，SHA256=`fa7a38bc1f1c6a16722c3d7b9bd3ceffc45c2f6df76bff482e5d18211c138461`。不更换原生 Metal 和兄弟 trace 环境职责。
- **复测命令**（在本环境根目录）：`/opt/homebrew/bin/python3.11 scripts/verify-opengl-texture.py doc/captures/opengl_003_texture_2026-11-04-07_saved_api.rdc --report doc/logs/gl-texture-recheck.json`；新捕获使用 `scripts/smoke-capture.py` 指定样例与 Bin/MacOS 工作目录。GPU/GUI 需在可访问本机图形会话的环境执行。
- **备份/补丁**：`build/source-backups/gl-texture-includes-v1/files/`；`doc/patches/macos-gl-texture-includes-v1.patch` 在内层源码根、`...-environment.patch` 在环境根反向 dry-run 通过。环境补丁包括验证脚本与本次文档追加；实际回退前审查后续改动，回退源码后重新编译。本次未改兄弟环境；清单见 `2026-11-04-07-isolation.json`。


## 2026-11-04-08｜Mac Arm64 Release 安装包 v1

- **修改功能**：新增本环境 `scripts/package-macos-release.py`，将本环境现有 arm64 Release 打成可迁移、可共存的 DMG。仅修改打包脚本与文档，未修改 RenderDoc C++ 源码、构建缓存或原 App；开发功能版本仍保持本环境当前 v1。
- **脚本内容**：staging 拷贝；部署 Qt/Python/Vulkan/MoltenVK；递归重定位依赖、检测遗漏 @rpath；压缩 Python 标准库以避免缓存破坏签名；内置真实解释器生成当前安装位置的私有 Vulkan manifest；安装版独立 ID/profile；ad-hoc 重签、137 个 Mach-O 架构/依赖/symlink 审计；hdiutil 镜像创建/校验与 SHA-256。支持 `--stage-only` 分开做运行检查、`--image-from-stage --tag <同一tag>` 封装已签名副本；不覆盖已有 DMG。
- **最终安装文件**：`install/RenderDoc-1.47-GL-Vulkan-Metal-macOS-arm64-20261104.dmg`，47.51 MiB，SHA-256 `6aa48e848b66b1b6b9c48a9db94e2f1f6e16327fb1228e75b8653a7255c78e9f`。内部 stage5 是本次打包迭代号，不是 RenderDoc 功能 v5。最终文件名已整理为日期命名；中间 manifest 移到 build/packages/manifests，install 仅保留最终镜像、校验和说明。
- **验证**：只读镜像挂载/198文件哈希对比、启动前后完整签名、内置 Python/依赖与私有 Vulkan 层、GUI捕获加载和纹理显示通过；具体对象/边界见分析记录。本机没有 Developer ID 身份，未公证；最低 macOS26.0/Apple Silicon。未重新编译 C++ 或重跑全部功能测试，不把打包验收当成新增后端能力。
- **复打包**：在本环境根执行 `python3 scripts/package-macos-release.py`（需要当前 Release、Homebrew Qt5/Python3.11 部署输入、macOS codesign/hdiutil；终端须具备镜像设备访问权限）。安装后的 App 已内置所需运行库，不要求安装 Homebrew。备份与增量 patch 同本批分析记录。


## 2026-11-04-09｜Unity 独立环境切分 v1

- **内容**：完整复制原环境；归档复制的旧 build/运行配置/原版安装包；重新建立 Unity Release/Debug 与 profile；不改 RenderDoc 内层 C++ 源码，不自动同步兄弟环境后续改动。
- **修改文件**：environment.json 增加 Unity 名称、bundle ID、debug_name、package_name/package_stem；scripts/workspace.py、scripts/prepare-macos-runtime.py 读取独立 Debug 名称；scripts/package-macos-release.py 使用 Unity 安装包名称。AGENTS.md、README.local.md、install/README.md 说明当前路径与历史归档；工作区根规则/README 增加第三环境。日常分析/修改留在本环境 doc/，另建 Unity v1 里程碑与索引。
- **产物**：本环境 `build/macos-arm64-make-release/bin/qrenderdoc.app`（RenderDoc Unity，org.renderdoc.qrenderdoc.unity）；`build/macos-arm64-metal-internal-debug/bin/qrenderdoc.app`（RenderDoc Unity Native Metal，org.renderdoc.qrenderdoc.unity.metal-internal）。两个 build 均全新配置并成功构建，GL/Vulkan/Metal/Qt/Python ON；原 build 未重用。旧原版 DMG 保留于历史归档，本次未新打 Unity DMG。
- **验证**：34,121 文件完整复制及无共享 inode；6,049 源文件哈希一致；12,095 原环境受保护文件未变；新活动目录无跨环境 symlink/绝对路径。GL 实际捕获、逐 Draw/UBO/最终像素/保存重载通过，Metal Compute CPU参考/重复回放、Vulkan读取回放通过，GL反射2cases/1,033断言通过。Unity Release GUI 纹理显示正确，独立 Debug GUI 本批未启动。未新增或验收 Unity Editor/Player 接入能力。
- **记录与备份**：详见 doc/renderdoc_unity_v1.md、doc/logs/2026-11-04-unity-v1-* 与 build/source-backups/unity-isolation-v1/；脚本/规则增量 patch 反向 dry-run 后保留，回退须审查后续修改。

## 2026-11-04 Unity v2：Editor 接入与 Metal 资源补齐（进行中）

仅修改本 Unity 环境：新增独立 Editor 启动器及 UPM 捕获窗口；Apple 注入环境恢复空值；纯设备查询；真实 Heap/子资源/offset 创建与回放序列化；带容量队列；shader constants 跟踪及特化创建回放。新增 Heap GPU 集成测试。保留原文件备份，不回写原始/trace 两环境。具体文件、限制与验证更新到 [Unity v2](renderdoc_unity_v2.md)，未完成的 Unity 场景截帧不记为通过。

### Unity v2：资源 view、residency、直接呈现与 Blit

新增 texture view/底层存储引用和生命周期跟踪、residency 对象解包、debug markers 分组、动态 Store Action、reflection pipeline、批量 sampler、drawable 直接 present 通知及编码线程处理。新增真实 Blit GPU 数据回归，补齐各拷贝/填充/mipmap 路径的序列化分派与引用。捕获格式版本 `0x6`。所有源文件改动限本 Unity 环境；具体成败与限制见独立 v2 记录，原始失败日志保留。

## 2026-11-04 Unity v2 完成记录

仅本环境增补 Heap/资源所有权、function constants、command buffer descriptor、动态 store、sampler 数组、三类 texture view、residency 解包、drawable 呈现去重与回调安全边界、Game View 输出选择/写引用捕获边界、Blit 全链路与纹理 remap/proxy 格式修复。格式版本 0x6，新增 chunk 追加。新增 Editor-only UPM 包、独立预加载启动器、安装备份脚本、Unity 回放验证脚本；安装真实 test_grass 工程，菜单安全重启后成功截帧、分析和保存重载。源码备份与补丁见 [v2 记录](renderdoc_unity_v2.md)。Release build29、Debug build18 通过；13 GPU tests / 26,688 assertions 通过，GL/Vulkan 回归通过。当前高级接口/任意 MSAA 初态/部分调试仍有限制，详见 v2。

实际工程第二次手动菜单截帧 Frame 134 也通过独立/重复回放与保存重载：802 actions、600 draws、355 scene mesh draws，默认 Game View 1080×1920；报告 `doc/logs/2026-11-04-unity-v2-real-grass-repeat-verify.json`。

## 2026-11-05 Unity v3：逐 draw RT/DS 显示

新增 `metal_texture_readback.cpp`，MSAA sample/平均值 native compute 读回及格式重打包；inspection proxy 单采样上传、DS 两通道 float 显示规避 macOS stencil 限制；修复纹理类型和输出/DS mip/slice；仅回放提升 memoryless backing、保留 discard/resolve-only native store，保留捕获描述。加入 per-event 数据缓存、CPU min/max/histogram；扩展逐 draw/回退/memoryless GPU 测试及新的颜色/深度/模板精确测试，增加实际 Unity 全 draw 与 ReplayOutput 验证脚本。最终 Release build1 / Debug build9 通过，15 tests / 42,407 assertions 通过；旧帧 705 draw / 1,207 RT/DS 读取、回退及保存重载通过，新帧抽查和 GL/Vulkan 回归通过。源码原件、补丁、限制和详细报告见 [v3](renderdoc_unity_v3.md)。捕获格式 0x6 不变，实际工程渲染设置不变，未回写兄弟环境。

## 2026-11-05 Unity v4：显示方向检查与回归测试

- 当前视图：使用已有 Flip Y 校正 Frame 1495 / EID 2435 的中间 RT 查看方向；捕获内容与像素原值不变。不是修改所有纹理的默认方向。
- 测试源码：metal_frame_tests.cpp 增加 SS BGRA/sRGB/HDR 的实际输出行顺序及手动翻转逐字节检查；metal_inspection_tests.cpp 生成非对称深度/模板数据，验证 MSAA sample/平均的显示方向、拾取、min/max 和 histogram。
- metal_replay.cpp 的全局翻转删除试验已完全撤回，当前与备份逐字节一致；无生产后端改动。Debug 重新编译，15 tests / 42,616 assertions 通过；Release 本批没有重建，无需重启或重新截帧。
- 备份 build/source-backups/unity-texture-orientation-v4/files/；补丁 doc/patches/unity-texture-orientation-v4.patch；详见 [v4](renderdoc_unity_v4.md)。

## 2026-11-05 Unity v5：逐绘制默认方向与缩略图同步

- 修改 TextureViewer.cpp / .h：Metal + Unity 相机 draw 来源识别，RT/DS 默认显示翻转；区分普通贴图、Editor UI、LUT、Present；每事件/资源切换恢复；手动覆盖按资源保存，关闭捕获清除；缩略图同向。QSignalBlocker 防止程序化 setChecked 被当成手动覆盖。
- 不修改 MetalReplay、纹理原始数据、捕获格式或 Unity 项目。只重新构建 Debug/Release GUI；Release 后端库哈希未变，Unity 保持运行。
- 新 Catch 方向用例 2 / 31 assertions 通过；合并既有 helpers 的 Catch 部分 3 / 31 通过。完整 GUI unittest runner 因现存 Metal binding 文档检查失败而 exit 1，明确保留该限制。
- Release GUI 重开 Frame 94321 后 EID 3003 / 2994 主视图与缩略图均自动正向，未手动点 Flip Y。未把 DS 人工切换、所有 draw GUI、后处理黑屏/条纹记为通过。
- 备份 build/source-backups/unity-texture-orientation-v5/files/，补丁 doc/patches/unity-texture-orientation-v5.patch 与 manifest；详见 [v5](renderdoc_unity_v5.md)。

## 2026-11-05 Unity v6：后处理部分回放的提交前上传

- metal_replay.cpp/.h：新增 SubmitPartialReplay；结束已编码 encoder 后，只扫描未来的 CPU 上传和对应 commit，补齐 didModifyRange / InternalModifyCPUContents，并按捕获提交顺序提交已编码的命令。跳过未来绘制/调度/Blit，保留选中事件管线状态；WithoutDraw 跳过当前 draw 后同样应用提交可见的常量。
- metal_command_buffer.cpp/.h：标记真实建立过回放 encoder 的命令缓冲，排除仅提前创建的空缓冲对扫描终点的干扰。该标记不序列化。
- metal_core.cpp / metal_device.h：拆出 EndReplayEncoders，区分结束 encoder 与提交命令。
- metal_frame_tests.cpp：新增原生 GPU 对照测试，覆盖编码后上传、共享内存自动快照、显式 flush、后续提交覆盖相同 UBO、提前创建空命令缓冲和事件往返。修复前 2 失败；修复后单项 64 assertions 通过，全部 Metal 16 cases / 42,680 assertions 通过。
- 新 scripts/verify-unity-postprocess.py：逐后处理输出、完整提交参考、反向事件重复、Save/Load、实际显示导出。Frame94321 Debug、Frame248565 Release 各17后处理draw、13个最后写入参考通过，重复和保存重载通过。
- Release/Debug 后端已编译，Release GUI已重开当前 Frame248565，EID4579 Bloom有有效颜色、EID5789最终合成完整正向且无条纹。捕获格式仍0x6，已有帧直接重开，无需重截；没有改Unity项目或重启Unity。
- GL纹理/UBO/重复/保存重载、Vulkan旧帧独立回放通过。原帧逐draw RT/DS回归最终结果及完整限制见 [v6](renderdoc_unity_v6.md)。
- 原始源码备份 build/source-backups/unity-postprocess-v6/files/，增量补丁 doc/patches/unity-postprocess-v6.patch 与 manifest。本轮未成功取得构建前旧Release二进制副本，不能把源码原件或Unity旧映射当作二进制备份；回退需安全退出持库进程后审查patch并重编译。


## 2026-11-05 Unity v7：Bloom 显示验证脚本与查看记录

新增 scripts/verify-unity-bloom-display.py：对当前单采样R11G11B10 Bloom输出独立位域解码、min/max/GL像素拾取、原生尺寸的γ开关和默认/自动范围真实输出逐字节对照，显示前后原始数据哈希不变。Frame568241全部16层/64种输出通过，最大误差1/255。保留现有捕获/回放/GUI生产源码和Release/Debug二进制；没有本次编译或新帧Save/Load验收。GUI关闭γ并适配暗层范围后可见亮部，当前停在EID8124。

独立记录 doc/renderdoc_unity_v7.md，索引已更新。原文档备份 build/source-backups/unity-bloom-display-v7/files/；增量 doc/patches/unity-bloom-display-v7.patch。详细统计、查看方法和验证限制见 [v7](renderdoc_unity_v7.md)。


## 2026-11-05 Unity v8：Metal Mesh Viewer VS In / VS Out

- 新metal_mesh.cpp实现输入格式/布局反射、原始/inspection buffer同步与GL Mesh绘制、AIR顶点输出GPU执行、输出缓存与逐实例索引查询；metal_debug增加顶点AIR处理，void入口、position首列、half/整数输出、缓冲别名/控制流/边界和单入口元数据。
- metal_function/library保留已经序列化的function constants用于replay临时函数；metal_replay接通vertex反射/反汇编、MeshBuffer读回、cache及GetPassEvents前序事件边界；pipestate.h/.inl补Metal输入属性与VS反射。格式保持0x6，不改GL/Vulkan后端实现。
- 新GPU用例和scripts/verify-unity-mesh.py；最终全Metal19cases/43,217assert通过，Debug/Release实帧33shader/34实例/118图、往返和保存重载通过，GL/Vulkan及后处理回归通过。
- 独立Release构建build/macos-arm64-mesh-release，最终App部署回默认原路径；App库v8，Unity加载的旧build/lib不覆盖。锁屏阻止Qt人工验收，已明确记录待继续，未把GUI按钮/鼠标拾取/顶点单步调试写为完成。
- 备份build/source-backups/unity-mesh-view-v8/files及旧App，增量doc/patches/unity-mesh-view-v8.patch。完整范围、证据、查看方式、部署区别和限制见 [v8](renderdoc_unity_v8.md)。


## 2026-11-05 Unity v9：Metal Shader Viewer 与图形阶段调试

仅本Unity环境。MetalPipelineStateViewer增加ViewShader和VS/FS调试坐标入口，Function行打开ShaderViewer；FS PipeState反射和MSL编码贯通GUI/SDK/Python。metal_debug共享图形AIR插桩、源码/行号解析，解码SARC/bzip2/tar；CMake新增系统bz2链接。metal_shader_debug共享轨迹解码，支持函数常量和选中draw临时pipeline/tracebuffer；encoder按event应用覆盖并在结束后回放原始状态。Mesh输入/输出签名保留。新增离线源码模式用例、索引/实例VS/FS GPU断言和verify-unity-shaders.py实际帧/恢复/保存重载验证。标准20例43403断言、实际Qt VS/FS正反向单步、GL/Vulkan/Mesh/后处理通过；全帧MetalValidation现有StoreAction限制如实记录。日常App更新v9，Unity正在加载的旧build/lib未动。详见renderdoc_unity_v9.md及独立patch/manifest；原文件与旧App备份unity-shader-debug-v9。


## 2026-11-05 Unity v11：纹理查看入口完善

- PipelineStateViewer.cpp：补 Metal 资源缩略图路由，显式提交缩略图 Display。
- MetalPipelineStateViewer.cpp：VS/FS/CS纹理增加Type列；Texture Buffer走格式化Buffer Viewer。
- ResourceInspector.h/.cpp：新增离屏预览、mip/array/cube face/3D slice/sample选择、Flip Y；事件变化重新绘制，切资源清旧图，异步请求去重和代号防旧图回写；关闭时释放output。
- scripts/verify-texture-previews.py：实际捕获的绑定纹理/子资源与重复预览读回验证。
- 原文件/旧App保留在 build/source-backups/unity-texture-preview-v11；补丁 doc/patches/unity-texture-preview-v11.patch。详细验证与限制见 doc/renderdoc_unity_v11.md。未改兄弟环境和已加载的捕获库。
- 补记 v10 状态：先前 pragma/MSL 调试符号源码工作中断、未完整测试/验收，本轮保持不发布；不能把 v11 的纹理预览版本当作 v10 完成。


## 2026-12-18-01｜Mac arm64 Release 构建与安装包

- **发布基线控制（源码/脚本修改）**：遵循本环境“v10 未验收不得因全量构建带入发布 SDK”要求，新增 `scripts/prepare-release-source.py`、`unity-release-v9-native.patch/json`，默认 Release 先复制本环境源码到 `build/release-source-v11-v9/`。从同一 Unity 环境历史 `unity-msl-symbols-v10/files` 经原 manifest SHA-256 核验，生成 11 个原生文件的 v9→v10 增量；仅在发布副本反向应用（fuzz=0）并逐文件核对 v9 SHA-256，移除副本的两个 v10 新文件。原开发源码/v10 工作保留不改；v11 Qt 界面保持当前源码。发布副本和开发树指纹记录 `build/release-source-v11-v9.json`，后续源变化会明确要求审查/归档旧 build，避免静默复用缓存。`build-renderdoc-macos.sh` 仅将 Release 的 `cmake -S` 改为此副本；Debug 开发入口未变。这里是重新编译 v9 源码基线，不是复用旧 v9 SDK 二进制。`nm` 确认本次 core 不含未发布 RENDERDOC_Metal_SetShaderDebugSymbols 导出。
- **功能/回归**：Compute CPU 参考、重复回放、保存重载通过（`logs/2026-12-18-unity-compute.json`）；GL 纹理/UBO、最终 blit、重复回放、保存重载通过（`logs/2026-12-18-unity-gl.json`）。Vulkan EID21 6 纹理/7 子资源与真实 Unity frame285 EID4991 的15纹理/23子资源，原始纹理和640×180离屏预览重复读回一致（`logs/2026-12-18-unity-{vulkan,textures}.json`）。未重新捕获 Unity、未更新实际工程/Editor 包，v10 完整符号调试仍未完成。

- **产物**：`install/RenderDoc-1.47-Unity-macOS-arm64-20261218.dmg`，SHA-256 `dbf008a07e0353bf39200730bb5482935bac347c77005fdfe1d9908def48dd95`；macOS 26.0+ / Apple Silicon / ad-hoc，未公证。
- **验证**：全新 Release 编译、137 个 Mach-O 审计、strict 签名、DMG 校验、只读镜像198文件/37链接比对和迁移后 Qt/内置 Python/真实 GPU 回放通过。测试范围/失败记录/日志及备份见本环境分析文档同日条目。完整交互 UI、新应用捕获、全 API 覆盖均未验收。
