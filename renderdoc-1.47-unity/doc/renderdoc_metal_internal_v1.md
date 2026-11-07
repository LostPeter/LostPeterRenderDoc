# 内部原生 Metal v1：捕获、绘制回放与基础分析

更新：2026-11-04（北京时间）；主 Release 已在用户指定路径启用 Metal，图形化管线页已接入，Compute、间接Dispatch及AIR指令单步已接入（详见05/06记录）。本批于 2026-11-03 开始。源码属于本环境，兄弟 `renderdoc-1.47-metal/` 的 GPU trace / Xcode 流程没有修改。

当前新增子功能与明确边界：[间接 Dispatch / Compute AIR 单步 v1](renderdoc_metal_internal_dispatch_debug_v1.md)。Compute源代码行级、Vertex/Fragment调试仍未实现。下文历史阶段表保留，不作为当前能力声明。

## 当前验收结果

指定 `/Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS/metal_003_texture_d.app` 已完成 **注入 → 原生 Metal RDC → 关闭样例 → 独立进程 Metal GPU 回放 → GUI 查看**。文件是 RenderDoc 自身记录的资源/命令，不依赖 Xcode 执行回放。

- 已留存 `doc/captures/metal_003_texture_d_native_frame8.rdc`，第 8 帧、5,450,558 字节。控制端 API=Metal、supported/presenting=true。
- 4 次 Draw，EID 16/28/32/40，另有 present/end；7 个 Buffer、6 个 Texture，主输出 2560×1440。逐绘制检查真实 readback 字节、输出绑定与图像变化，重复回放 SHA-256 一致；最终图像 `doc/logs/2026-11-03-09-metal-final-verify.png`，样例纹理和 ImGui 文字正常。
- 实验 GUI 的 Event Browser、API Inspector、Texture Viewer 颜色/深度输出缩略图、输入纹理绑定、资源数据读取和分阶段图形化 Metal Pipeline State 已接入。实际验证切换绘制后画面和状态对应；管线页按顶点输入、VS、光栅化、FS、深度模板、渲染附件及 Compute 拆分，显示真实绑定和动态状态。
- 当前真实 GPU 测试：8 cases、24,915 assertions 全通过（包括已有格式测试，不能全部算新增）。常规 Release 的 Vulkan/GL 图像回放成功；实验库新抓 Vulkan 第 7 帧、OpenGL 第 2 帧，并分别独立回放成功。

**这是指定样例及已实现接口子集的完整帧闭环，仍是开发后端，不代表通用 Metal 全 API 或与 Vulkan UI 同等的全部分析能力。**

## 本批已实现

| 部分 | 内容 |
| --- | --- |
| 纹理初态 | GPU blit 读回/恢复 Shared、Private 非 MSAA 纹理；mip、数组层、cube/3D 布局；压缩块行距；D32S8 深度/模板分平面；布局/尺寸校验；replaceRegion 上传命令记录 |
| 不可变状态 | sampler descriptor、depth/stencil descriptor 捕获和重建；front/back stencil、LOD、过滤、address、比较、各向异性、label 等 |
| 绘制命令 | render pass、pipeline、顶点/片段 Buffer/Texture/Sampler、offset、inline bytes、viewport/scissor、cull/winding/fill、depth clip/bias、blend color、stencil ref；普通、instanced、完整参数 indexed draw；编码结束、提交、等待及 present |
| 原生回放 | Metal IReplayDriver 注册、RDC section/version 读取、初态创建/应用、命令对象重建、按 EID 重放及提前结束当前 encoder/提交；纹理/Buffer 读回、资源列表、绘制事件和当前绑定 |
| UI 接入 | GraphicsAPI::Metal、公用 PipeState 输出/深度/顶点/索引绑定、绑定 texture/sampler descriptor 查询；专属阶段流程图/属性表、结构化 MetalPipe::State 与 Python 查询、资源跳转、inline bytes 十六进制查看、HTML 导出及保存布局路由；纹理显示/取样/minmax/histogram 通过 GL 显示代理呈现 Metal readback，绘制本身由 Metal 执行 |
| 稳定性 | metal-cpp 工厂符号隐藏以避免注入覆盖应用而绕开 hook；按调用栈跳过 MoltenVK/GL 内部 Metal；新系统 residency 提示接口透传；原生对象持有清理 token，bridge retain/release 转发真实对象；捕获和回放临时对象/管理器清理 |

修正既有 `sourceRGBBlendFactor` 误读成 `sourceAlphaBlendFactor`，避免 ImGui 文字成为白色方块。测试还覆盖不同 RGB/Alpha 混合因子的实际像素。捕获 section 当前版本 0x5（新增间接Dispatch命令）；读取支持 0x2/0x3/0x4/0x5，0x3 已包含 D32S8 plane 字段。之前资源阶段 0x1 尚无完整帧，不作为可回放帧兼容承诺。

## 构建与复现

在本环境根目录：

```bash
./build-metal-gui.sh
./open-metal-internal.command doc/captures/metal_003_texture_d_native_frame8.rdc
./test-metal-internal.sh /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/Assets/Shader/macosx/notrans_pos2_color4_tex2.vert.metallib
RENDERDOC_BUILD_DIR=build/macos-arm64-metal-internal-debug /opt/homebrew/bin/python3.11 scripts/verify-metal-replay.py doc/captures/metal_003_texture_d_native_frame8.rdc --report doc/logs/metal-replay-check.json
```

GUI 的 Launch Application 选择上述 app，Working Directory 设为 `/Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS`，启动后等待 API=Metal/presenting 再 Capture。自动捕获复现：

```bash
RENDERDOC_BUILD_DIR=build/macos-arm64-metal-internal-debug /opt/homebrew/bin/python3.11 scripts/smoke-capture.py /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS/metal_003_texture_d.app --cwd /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS --api Metal --report doc/logs/metal-sample-capture.json
```

自动测试仅结束其自身启动的进程；报告记录路径，随后用 verify 脚本分析该路径。GUI 中选择 Draw，Texture Viewer 查看当前输出；Pipeline State 使用下述分阶段图形化页面，点击流程图切换，Go 箭头打开对应资源；API Inspector 展示细节。顶点后处理/Shader 调试等入口尚不能作为已实现功能使用。

实验构建位于 `build/macos-arm64-metal-internal-debug/`，Metal/GL/Vulkan、Qt/Python=ON；自己的 `runtime/{config,tmp,share}`，bundle ID `org.renderdoc.qrenderdoc.original.metal-internal`，窗口 RenderDoc Native Metal。2026-11-04 用户明确主路径后，`build-renderdoc-macos.sh` 已在 `build/macos-arm64-make-release/bin/qrenderdoc.app` 启用 GL/Vulkan/Metal。默认 `open-renderdoc.command` 与直接打开该 App 均用主 Release（RenderDoc GL-Vulkan-Metal）；`open-metal-internal.command` 则保持独立 Debug GUI（RenderDoc Native Metal）。open-gl-vulkan.command 为主 Release 的兼容别名。此前02仅切换脚本的方案已由本次主 Release 集成取代。`build-metal-internal.sh` 是同一实验 build 的 CLI-only 配置，会关闭 Qt/Python；需要 GUI 时重新用 GUI 脚本配置。编译 SDK/Qt 等沿用已记录本机依赖，无第三方源码修改。

## 明确未覆盖及后续顺序

1. Compute 间接 Dispatch、indirect/argument buffer、heap/alias、texture view、MSAA resolve、memoryless、D24S8、counter/同步 fence/event 等接口尚需逐项捕获和回放；多队列时序、不同样例和 GPU/OS 的稳定性需扩展。cube/3D/压缩纹理布局代码已编译，当前新增 GPU 纹理测试重点为 RGBA8 mip/array 与 D32S8，不得写成全部格式逐一实测。
2. shader 源码库 compile options 未完整序列化；完整 shader reflection/disassembly、Shader Debug、Pixel History、PostVS/Mesh、GPU counters、overlay、shader replacement 尚未实现。能力标志不宣称支持 shader debug/pixel history；返回空数据不能视为完成。
3. 专属分阶段 Metal Pipeline State Viewer 已实现；当前展示已捕获的图形接口状态，支持已实现的直接 Compute，但不代表间接 Dispatch/mesh/object/tessellation 已支持。缓冲区数据读取已支持，完整 typed Mesh/constant block 解析需 reflection 后续配合。结构化状态查询当前用于本地回放，尚未加入跨主机 RPC 协议。资源 Usage 信息当前主要覆盖颜色输出，不等同全部资源 hazard/读写关系分析。
4. 纹理显示代理只用于显示 readback；`GetTextureData` 的全部 remap/typeCast 组合、全部代理格式和高级 overlay 未做完整兼容。逐事件回放为恢复初态后重放到目标 EID，性能优化和跨命令队列提交顺序仍需专门验收。
5. 原生对象生命周期已通过 bridge 释放与重复回放测试；并不代表所有异常创建、热插拔、设备/队列并发销毁场景已验证。未实现接口仍可能按现有开发后端策略报告 unsupported/fatal。

## 测试、证据与回退

- 最终 GPU 日志：`doc/logs/2026-11-03-200624-metal-internal-tests.log`。
- 样例捕获：`doc/logs/2026-11-03-09-metal-sample-capture7.{json,native.log,console.log}`。捕获后独立验证：`2026-11-03-09-metal-final-verify.{json,native.log,png}`。
- 2026-11-04 GUI 人工可视核查：重新启动后打开 native_frame8，EID 40 显示正确纹理/ImGui 和 RT0/DS，原生状态页显示 sampler；切到 EID16 显示 LessEqual/写深度/正反面模板及主 pipeline。
- GL/Vulkan 实验库捕获/回放日志：`2026-11-04-01-{gl,vulkan}-experimental-{capture,replay}.*`；常规 Release 回归：`2026-11-03-09-{gl,vulkan}-normal.*`。
- 总分析/源码记录见 `renderdoc.md`、`renderdoc_v1.md` 的 `2026-11-04-01`。本批源码增量 `patches/macos-metal-internal-v1-frame.patch`（在内层源码目录 `patch -R -p1 --dry-run`），脚本/文档增量 `patches/macos-metal-internal-v1-frame-environment.patch`（在环境根目录反向 dry-run）；通过后才考虑回退，不能覆盖后续改动。
- 修改前基线：`../build/source-backups/metal-internal-phase2/before.tar`（Metal 目录与部分 API 头），`files/`（其他公共 API/UI 文件），`environment-before.tar`（脚本），`documentation-before.tar`（说明）。最终隔离/哈希清单 `doc/logs/2026-11-04-01-isolation.json`。


## 2026-11-04-02：默认启动入口修正

用户复测出现 API=None/Capture 灰色，实际运行 PID68305 位于 `build/macos-arm64-make-release/`，Metal=OFF。此前默认入口与实验入口分开而默认入口未切换，是本次根因。`open-renderdoc.command` 现默认打开已验证的 native Metal build，显式 RENDERDOC_BUILD_DIR 仍生效；新增 `open-gl-vulkan.command` 保留原 Release 基线入口，不切换或覆盖两套 build。

本批从修正后的默认入口打开 GUI，实际启动目标 PID71120：API 初始化后显示 **Metal (Active)**，Capture Frame(s) Immediately 可点击。人工点击后收到 **Frame691，5,457,591 字节**；GUI Open 后 Texture Viewer 正确显示2560×1440样例画面，状态为 loaded/No problems detected。验证副本为 `doc/captures/metal_003_texture_d_gui_frame691.rdc`，报告及日志 `doc/logs/2026-11-04-02-gui-metal-capture.{json,native.log}`。已关闭不含 Metal 的旧 GUI，当前保留原生捕获窗口和目标进程供用户继续操作。仅修正脚本与说明，没有重新修改 Metal 源码或 build，也没有跨环境合并。


## 2026-11-04-03：集成用户指定的主 Release App

用户明确要求直接使用 `build/macos-arm64-make-release/bin/qrenderdoc.app`。02只改变启动脚本而未编译此路径的 App，不能解决直接打开该 App 的情况。本批已在 **同一主 Release build 中重新配置、编译和打包 GL/Vulkan/Metal=ON**，默认启动脚本恢复到这个确切路径。Debug build 与兄弟 GPU trace 环境不变。

直接通过该 App 路径启动验证（不靠 Debug 路由）：GUI PID84404，目标PID84506，API=Metal (Active)，Capture按钮启用；手动点击捕获 **Frame589，5,455,546字节**，GUI Open/Texture Viewer显示正确2560×1440画面。副本 `doc/captures/metal_003_texture_d_release_frame589.rdc`。使用主 Release 的 Python 模块独立逐Draw回放并验证重复哈希一致，通过；Vulkan旧帧和OpenGL图像回归也通过。报告 `doc/logs/2026-11-04-03-{release-gui,metal-release,vulkan-release,gl-release}.json`。

App显示名及Info.plist LSEnvironment已配置为 RenderDoc GL-Vulkan-Metal；本次直接启动的窗口前缀仍沿用系统缓存的 RenderDoc GL-Vulkan，但实际进程、构建开关、目标hook、成功捕获与回放均来自新Release，不应再仅凭旧前缀判断功能开关。需要保留这一观察，不能将未观察到的新窗口前缀写成实测。

构建与启动现在使用 `build-renderdoc-macos.sh` / `open-renderdoc.command`；直接打开指定App同样可用。`open-gl-vulkan.command`仅是相同Release的兼容别名，不再是Metal=OFF基线。旧App/core/cache备份为 `build/source-backups/metal-release-integration/release-before.tar`；脚本/说明增量为 `doc/patches/macos-metal-release-integration.patch`。此前01/02的Release=OFF和入口安排保留为历史，现以本条为准。

## 2026-11-04-04：分阶段图形化 Metal Pipeline State

此前 Metal 管线仅有原生状态文本，缺少 Vulkan/GL 那样的阶段导航、属性分组和资源入口。本批用专属 MetalPipelineStateViewer 取代文本页，复用 PipelineFlowChart、RDTreeWidget、主题、资源富文本和 Go 图标。已编入用户指定主 Release App 和独立 Debug GUI。

| 阶段 | 显示内容 |
| --- | --- |
| Vertex Input | 普通/索引绘制、拓扑、数量/实例、first/base 参数；MTLVertexDescriptor 的属性格式/offset、Buffer slot/stride/step function/rate；索引格式与字节偏移 |
| Vertex Function / Fragment Function | 函数入口和资源；各阶段独立 Buffer/inline bytes、Texture、Sampler 槽；纹理尺寸/格式/mips/layers；sampler 过滤、address、LOD、各向异性、比较与归一化坐标 |
| Rasterizer | cull、正面绕序、填充、depth clip、depth bias/slope/clamp、rasterization 开关、viewport、scissor |
| Depth / Stencil | MTLDepthStencilState、深度比较与写入；正反面模板比较/操作、读写掩码、动态 reference |
| Render Attachments | pipeline sample/alpha 参数、blend constant；颜色/深度/模板 attachment 的 mip/slice/plane、load/store、clear/store options、resolve 字段；各颜色槽独立 RGB/Alpha 混合与 write mask |

顶部流程图/Stage 选择器切换页面；Show Empty Slots 展示已捕获范围内的空槽。小表格按行数收缩，大表格保留滚动；HTML 导出序列化当前所有阶段的属性表。点击 Go 可打开 Texture/Buffer/Resource Inspector，inline bytes 使用独立只读十六进制窗口。Compute 保留禁用的流程节点，选择器中的说明页明确显示后端尚未捕获/回放；没有伪造 shader reflection/source debug。

实现新增平台无关 MetalPipe::State（不暴露 MTL 指针），经 IReplayController::GetMetalPipelineState 与 SWIG/Python 传递。回放逐命令记录 Buffer/inline bytes、动态状态和 draw 参数，结合 pipeline/depth/sampler/pass descriptor 构建结构化快照；修正 SetBytes 后残留 Buffer、非索引绘制残留 index binding、帧开始之前残留 pipeline，避免 UI 显示上个事件的数据。异步刷新校验请求编号、当前事件和对象生命周期。

验证（区分执行范围）：

- 主 Release 与独立 Debug 的核心、Qt GUI、Python 绑定编译成功。主 App 为 `build/macos-arm64-make-release/bin/qrenderdoc.app`，Metal/GL/Vulkan 均 ON。
- 真实 GPU 测试 `doc/logs/2026-11-04-105331-metal-internal-tests.log`：**22,340 assertions / 6 cases 通过**，包含已有格式测试；新增结构化状态断言检查真实绘制绑定、数量、深度、viewport/scissor、采样/纹理、混合及首个 render pass 前的空状态。
- 主 Release 对 Frame589 的独立逐绘制回放、结构化状态、重复图像哈希检查通过；Vulkan 既有 RDC 回放与 OpenGL 32×32 PNG 显示代理回归通过：`doc/logs/2026-11-04-04-{metal,vulkan,gl}-release.*`。本批没有重新捕获 GL/Vulkan 应用。
- 保留用户当前打开的 Frame296 为 `doc/captures/metal_003_texture_d_pipeline_frame296.rdc`（5,457,319 字节），重启确切主 App 后打开旧帧成功。GUI 实测 Vertex Input、VS/FS、光栅化、深度模板、附件页面及事件切换：EID40 fragmentMain/Texture153，EID32 fragment_main/Texture177、VS inline bytes64、scissor28/108/524/1000，EID16 LessEqual/深度写入，EID28 启用 SourceAlpha 混合。纹理跳转及 inline bytes 十六进制查看成功。HTML 导出代码已编译，尚未单独完成文件导出的 GUI 验收。

当前边界：Compute/argument buffer/间接绘制、完整 shader reflection/disassembly/debug、typed 常量结构、PostVS/Mesh、Pixel History 等仍待后续；附件 resolve 字段可展示不表示 MSAA/resolve 回放已覆盖。本批采用现有 RDC 记录，未升级 capture section；旧捕获可直接分析。远程 RPC Metal 结构化状态尚未接入。

备份 `build/source-backups/metal-pipeline-ui/{files,environment}/`；源码补丁 `doc/patches/macos-metal-pipeline-ui.patch`，环境/脚本/说明补丁 `doc/patches/macos-metal-pipeline-ui-environment.patch`，分别在内层源码/环境根执行反向 dry-run。编译、回归、隔离哈希证据见 `doc/logs/2026-11-04-04-*`。仅修改内部环境，兄弟 GPU trace 环境没有改动。

## 2026-11-04-05：Compute 捕获、回放和 Pipeline State

已修复 `metal_012_shadering_d.app` 启动时 `newComputePipelineStateWithFunction:error: not hooked` 的错误，补齐计算管线、编码器、绑定、直接 Dispatch 的真实捕获/原生回放。CS 页面已显示函数、Dispatch grid/线程组、执行宽度/线程数上限、静态/动态 threadgroup memory 和 Buffer/inline/Texture/Sampler；可与图形事件切换。独立详细记录与复现：[内部 Metal Compute v1](renderdoc_metal_internal_compute_v1.md)。

主 Release GUI 实测启动 PID20630：Metal (Active)、Capture启用，点击捕获 **Frame656，65,833,169字节**，通过 Save Capture 保存为 `doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc`。随后关闭该测试样例和RenderDoc，重启主App从磁盘加载成功（No problems detected），选择Dispatch显示Compute/computeMain和真实绑定。没有依赖原程序、Xcode或兄弟GPU trace环境。

7个真实GPU用例 **24,396断言全通过**，包含新增Compute生产RDC往返测试及原6个用例。实际Frame656有4次Dispatch（EID11/19/27/35）与22次Draw：每Dispatch对照1,040个CPU参考像素，2D纹理误差0、4层纹理数组最大误差1/255；图形→Compute切换后重复哈希一致；另存原生RDC、关闭controller、重新打开后计算输出哈希一致；22个Draw和旧Metal样例/Vulkan RDC/GL图像显示回归通过。证据 `doc/logs/2026-11-04-05-*`。

Compute测试发现Shared Buffer未标记dirty，导致帧初态遗漏和首次Dispatch读到零常量；现Shared/Managed/Private Buffer均参与帧初态准备。测试保持固定像素/字节预期，修正后通过。FrameCapture section升0x4，旧0x2/0x3仍可读；旧工具不能读取新Compute帧。异步Compute pipeline创建、间接Dispatch、argument/function table、完整反射/调试、跨队列高级同步等仍未完成，不宣称Compute全API覆盖。

源码/环境补丁 `doc/patches/macos-metal-compute-v1{,-environment}.patch`；改前备份 `build/source-backups/metal-compute-v1/{files,environment}`；隔离/哈希 `doc/logs/2026-11-04-05-isolation.json`。仅内部环境，兄弟环境未修改。

---

以下为第一批历史，保留当时的范围和测试结论；其中“当前未实现”只描述第一批结束状态，最新状态以上文为准。

# 第一批历史：资源重建基础（2026-11-03-08）

2026-11-03 开始。只修改本环境源码、build、文档；不依赖 Xcode 执行资源恢复，不使用 GPU trace 充当原生 Metal RDC。

## 本批实现

- `newLibraryWithData:error:` 接入 Objective-C 桥接和真实 Metal 库创建；用 `dispatch_data_create_map` 复制可分段的二进制数据，写入既有 Metal chunk。读取 chunk 后通过 Metal 驱动重建库，按捕获 ID 登记资源，不再依赖原 shader 文件路径。
- 函数重建使用捕获时的函数 ID，避免后续绑定找不到函数；原生库/函数创建失败时保留空返回，避免包装空对象。
- Buffer 初态反序列化后保存在资源管理器。Shared 直接恢复 CPU 内存，Managed 通知修改范围，Private 通过 Shared 暂存和 GPU blit 上传。支持重复恢复；无初始数据的 Buffer 创建确定性零快照。对尺寸不符、未知类型和不支持的存储模式报错。
- 初态容器回收 CPU 字节数据，避免原先 `Free` 断言；包装器保留资源类型供回放使用。回放设备明确初始化状态、资源描述器，避免注册成捕获设备或启动自动捕获；允许无结构化导出上下文的资源测试。
- 修正默认 metallib 读取中的 dispatch_data/NSData 错误转换及自动释放字符串的多余 release。为 SDK 27 的几个既有过时入口补齐弃用标注，保持 Debug 的 `-Werror`。

## 编译与测试

在本环境根目录运行：

```bash
./build-metal-internal.sh
./test-metal-internal.sh /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/Assets/Shader/macosx/notrans_pos2_color4_tex2.vert.metallib
./test-metal-internal.sh /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/Assets/Shader/macosx/notrans_pos2_color4_tex2.frag.metallib
```

实验输出为 `build/macos-arm64-metal-internal-debug/{lib/librenderdoc.dylib,bin/renderdoccmd}`，GL/Vulkan 同时编译。此阶段不生成 Qt GUI 或 Python 模块，测试用独立的 `build/.../runtime/{config,tmp}`。常规 `build-renderdoc-macos.sh` 继续生成原 Release GUI，Metal 开关保持 OFF。

真实 GPU 测试经过应用使用的 metal-cpp → Objective-C bridge → 包装器调用路径，读取真实捕获记录中的创建 chunk 后重建对象。Buffer 为 4096 字节，覆盖 Shared/Private；Shared 在 GPU 清零后由 CPU 改写，Private 由 GPU 写入初始图案。初始数据经过序列化读取后，分别执行三轮 GPU 改写 → 恢复 → 独立 GPU readback，并逐字节比较。Shader 使用目标样例的真实 macOS 顶点/片段 metallib，输入拆成两段 dispatch_data；重建库后验证函数数量、函数重建及其资源 ID 和类型。

测试结果与限制、具体日志见总分析记录 `renderdoc.md` 的 `2026-11-03-08`。`[metal]` 还会运行上游已有格式用例，不能把全部断言数都记为新集成测试。

## 第一批结束时的未完成项（由下述最新验收进展部分替代）

| 阶段 | 验收内容 | 当前状态 |
| --- | --- | --- |
| 资源基础 | 二进制 shader 库、函数 ID、Shared/Private Buffer 创建及初态往返 | 本批完成基础测试；不代表整个资源系统完成 |
| 样例接口覆盖 | 纹理上传与初态、采样器、深度状态、render pass、资源绑定和索引绘制 | 下一步；目前仍有未捕获入口 |
| 离线完整帧 | Metal RDC 读取、命令重建、离屏绘制；关闭原应用并重启工具后重现画面 | 未实现；没有可用的 IReplayDriver/完整帧读取循环 |
| 按事件分析 | Event Browser、指定 Draw 回放、Texture/Buffer/Pipeline State UI | 未实现 |
| 稳定化 | 多队列同步、资源生命周期与销毁、错误传播、格式兼容及回归 | 未完成 |

对 `LostPeterMetal` 的接口清单来自源码静态分析，未在本批完成目标运行时接口全量跟踪。Managed 恢复代码已编译，但本机 GPU 测试只验 Shared/Private。默认库读取修复未做真实 App bundle 用例测试；源码库的编译选项仍未完整序列化。初态测试在已同步的队列上执行，尚不保证任意应用多队列时序。测试在同一进程的两套资源管理器之间重建，不等同关闭应用、重启 RenderDoc 的完整帧验收。

当前常规 GUI 不能直接分析或回放指定 Metal 应用的原生 RDC；不得将 Capture supported、空事件或外部 trace 当作完成。后续继续沿本表推进，不修改兄弟 GPU trace 环境。

## 记录与回退

- 总分析：`renderdoc.md` → `2026-11-03-08`。
- 源码修改：`renderdoc_v1.md` → `2026-11-03-08`。
- 源码增量：`patches/macos-metal-internal-v1.patch`；修改前 Metal 目录归档：`../build/source-backups/metal-internal-v1/metal-before.tar`。
- 先在内层源码目录执行补丁反向 dry-run，核查后续修改再决定回退；不要用旧 ZIP 或另一环境覆盖。
