# RenderDoc Unity 独立开发环境

本目录遵循上级 AGENTS.md。用户于 2026-11-04 要求从 `renderdoc-1.47/` 完整切出本环境，作为后续 Unity 相关工作的独立版本。

- 来源：`renderdoc-1.47/` 的同日完整副本，保留当时 GL/Vulkan 修复、内部原生 Metal 捕获/分析/回放、Compute/间接 Dispatch/AIR 调试代码。分离本身不代表新增或验收 Unity Editor/Player 接入能力。
- 源码：本目录的 `renderdoc-1.47/`；Release：`build/macos-arm64-make-release/`；Debug：`build/macos-arm64-metal-internal-debug/`；依赖归档、build、runtime、doc、install 均独立，不链接或加载兄弟环境的文件。
- 默认 `./build-renderdoc-macos.sh` / `./open-renderdoc.command` / `./run-renderdoc.command` 使用本环境 Release，名称 RenderDoc Unity，bundle ID `org.renderdoc.qrenderdoc.unity`。Debug GUI 使用 `./build-metal-gui.sh` / `./open-metal-internal.command`，名称 RenderDoc Unity Native Metal，ID 后缀 `.metal-internal`；Debug profile 在该 build 的 runtime 下。
- `environment.json` 控制独立标识和安装包名称。Unity 安装版名称 RenderDoc Unity，ID 后缀 `.release`；使用本环境 `scripts/package-macos-release.py` 生成 `install/` 下的镜像。旧原版 DMG 仅归档，不把它当 Unity 安装包。
- 每次分析追加 `doc/renderdoc.md`；源码/脚本/构建修改追加 `doc/renderdoc_v1.md`。Unity 环境另从 v1 建立独立里程碑，详细记录 `doc/renderdoc_unity_v1.md`，索引 `doc/renderdoc_unity_versions.md`。继承文档中的旧路径/结论均是分离前历史，不批量改写。
- 复制的旧缓存、App、打包副本和运行配置在 `build/archive/from-original-20261104/`，只作追溯，禁止继续编译旧缓存或运行其中指向原环境的开发 App。活跃 build 必须在 Unity 路径重新配置，不能改写旧 CMakeCache 来迁移。
- 保留 GL include/UBO 反射和 Mac 二维 proxy 修复、Vulkan portability 修复、内部 Metal 功能；修改后做相关回归。Metal GPU trace / Xcode 外部分析仍属于 `../renderdoc-1.47-metal/`，本目录不自动同步其代码。
- Unity 工作只修改本目录；未经用户明确要求不回写 `../renderdoc-1.47/` 或 `../renderdoc-1.47-metal/` 的代码、build、配置和安装包。共享的 Homebrew/Xcode/SDK 仅是系统只读工具依赖。
- 中文记录，北京日期；保留备份、patch、日志。分别报告完整复制、独立配置、编译、捕获、回放和 UI 验证，未测试的 Unity 或其他应用不得宣称通过。

## Unity 接入当前状态

2026-11-04 开始 v2，见 `doc/renderdoc_unity_v2.md`。`open-unity-metal.command` 必须在设备创建前预加载本环境 Release；不得把菜单或 RenderDoc API 可见标为完整截帧成功。先在 `build/unity-probe/test_grass` 副本验证再部署实际工程，保留实际工程设置和未保存工作。原生未覆盖接口保持明确错误，禁止用全局 passthrough 掩盖捕获/回放缺口。

2026-11-04 v2 验收更新：已在副本 Play Mode 与实际 test_grass Editor 验证 Metal 捕获、独立回放、保存重载；真实工程已安装 Editor-only 包及路径设置。入口 Tools > RenderDoc Metal，普通重开 Editor 后须预加载重启；不可设备创建后热加载。Game View 底层写边界、GPU callback 不阻塞、Heap/view 存储所有权及 GL/Vulkan 回归必须保留。支持边界、安装备份和 patch 见 doc/renderdoc_unity_v2.md；不要把这个工程成功扩大为全 Metal / 全 Unity 支持。

2026-11-05 v3：Unity Metal 中间 draw 的 MSAA RT/DS inspection 已修复，详见 doc/renderdoc_unity_v3.md。保留原生 sample/average、BGRA/sRGB/HDR、独立 depth/stencil inspection channels，以及 replay-only backing/store。缓存须在 ReplayLog 时失效。旧 .rdc 可直接重开；任意 MSAA 初态捕获仍未补齐。回归须包含原帧逐 draw RT/DS，不能只验最终 resolve 画面。

2026-11-05 v4：原生纹理行、GL 显示坐标与 Unity 中间 RT 的投影方向须分别验证。SS/MSAA/DS 非对称真实输出测试确认现有 Metal RenderTexture 的 cfg.flipY 取反正确，不应全局移除。Unity 中间 RT 需要时用 Texture Viewer 的 Flip Y 校正观看方向；不要推断所有 RT/普通贴图/最终输出都应翻转。详见 doc/renderdoc_unity_v4.md。

2026-11-05 v5 取代 v4 的手动临时处理：Unity Metal 相机绘制附件由 TextureViewer 按 action 来源默认应用查看翻转，并同步缩略图；普通纹理、LUT、Editor UI、Present 输出不全局翻转。原生行顺序与 MetalReplay 转换保持不变。当前仅实测 Unity 2022.3 / URP；未带识别 marker 或自定义投影的捕获保留手动 Flip Y，不能宣称自动覆盖所有 Unity 管线。详见 doc/renderdoc_unity_v5.md。

2026-11-05 v6：部分 Metal 回放须补齐选中 draw/dispatch 所在已编码命令的提交前 CPU 上传，并按原 commit 顺序提交；不能把后续 GPU 命令或下一提交的 ring-buffer 覆盖带入检查点。保留 didModifyRange 与 InternalModifyCPUContents 两条路径及空命令缓冲边界回归。详见 doc/renderdoc_unity_v6.md。

构建前必须现场检查加载路径，不能沿用“Unity 使用私有副本”的历史假设。当前 Unity PID42421 曾直接映射本环境 build/lib/librenderdoc.dylib。路径检查与构建必须分成依赖的工具步骤，或显式 set -e；检查失败后不得继续执行构建。本轮已记录一次检查失败但 shell 继续构建的偏差，旧映射 inode 与新文件不同、Unity 保持运行；该结果不是以后更新已加载库的许可。


2026-11-05 v8：Metal Mesh Viewer 补齐 VS In 布局/反射、GL proxy 点线绘制和真实 AIR 顶点输出捕获；保留索引、实例、baseVertex/baseInstance 与提交前上传。VSOut 是 GPU 执行原顶点程序的结果，不能用 VSIn 冒充；无返回值捕获入口的无附件 RenderPass 必须设 defaultRasterSampleCount=1。多入口元数据、别名属性、隐式基本块、边界检查及 position 首列/紧密输出布局须保留。主动写应用资源的 VS、patch/vertex amplification 等仍有限制，见 doc/renderdoc_unity_v8.md。

为避开 Unity 直接加载旧 Release build/lib，本次新建并全新配置 build/macos-arm64-mesh-release；最终 App 已部署到默认 build/macos-arm64-make-release/bin/qrenderdoc.app，App 内 Contents/lib 是 v8。旧 build/lib 捕获库未更新，当前 Unity 继续使用旧捕获层（格式0x6兼容）；CLI/Python 验证 v8 应设置 RENDERDOC_BUILD_DIR 指向 mesh-release。不要误把 App 内库与旧 build/lib 当同一文件，或在 Unity 运行时重链旧 build/lib。源码/旧 App/中间 SDK 有独立备份。锁屏期间的 GPU/实际 ReplayOutput 验证不等于 Qt 界面已人工验收；最终状态以 v8 文档为准。


2026-11-05 v9：日常 App 已更新 Metal Shader Viewer 与 VS/FS GPU AIR 轨迹调试。MSL 只来自真实捕获或嵌入源码，离线 metallib 的 SARC 也需解析；没有源码时显示 AIR，不伪造原始 MSL。保留 v8 Mesh 签名、所有函数隐式入口块/PHI、元数据字符串及聚合类型修正。图形插桩只能应用选中事件，结束必须恢复原始回放；索引/实例/特化/RT/DS回归须保留。完整符号调试、重叠片元最后贡献者、所有MSAA/高级管线尚未覆盖，不夸大范围。GUI/SDK/Python因MSL枚举和PipeState布局已一起重建。日常App内库v9，旧make-release/lib仍不动，CLI使用mesh-release。已验Qt VS/FS正反向单步与实际帧保存重载；原帧全局MTL_DEBUG_LAYER有既存StoreAction断言，不能把独立用例Validation通过扩大为原帧Validation通过。详见doc/renderdoc_unity_v9.md。


2026-11-05 v11：Metal纹理悬停须同时保留公共PipelineStateViewer::hasThumbnail和updateThumbnail中的Metal分支。Resource Inspector预览用小尺寸离屏ReplayOutput读取RGB图片，避免新Cocoa原生预览窗口空白；保留异步去重、请求代号、切资源清图、关闭前回放队列排空和output释放。mip/array/cube/3D/sample按真实TextureDescription生成。v11只更新GUI，保留v9 SDK；v10符号源码仍是未验收半成品，不能因全量构建自动带入已发布SDK。旧运行App用整目录备份、切换新目录，不覆盖已加载文件；Unity当前build/lib仍不重链。界面验证范围与悬停工具限制见doc/renderdoc_unity_v11.md。
