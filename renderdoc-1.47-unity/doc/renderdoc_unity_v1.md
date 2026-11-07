# RenderDoc Unity 独立开发 v1

来源：2026-11-04 的 renderdoc-1.47 完整快照。本版本是独立环境切分，不是 Unity 专用功能验收。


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

## 当前入口

- Release：`./open-renderdoc.command`
- Debug：`./open-metal-internal.command`
- 重编译：`./build-renderdoc-macos.sh`、`./build-metal-gui.sh`
- 后续打包：`python3 scripts/package-macos-release.py`
