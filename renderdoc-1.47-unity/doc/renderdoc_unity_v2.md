# Unity v2：Unity Editor 原生 Metal 接入与 test_grass 验证

日期：2026-11-04，北京时间。本记录只属于 `renderdoc-1.47-unity/`。

**最终状态：已安装到实际 test_grass 工程，安全重启后取得原生 Metal `.rdc`，真实场景独立回放、保存重载及 Texture Viewer / Pipeline State 验证通过。以下首轮/第二轮保留为开发过程，最终结果见后文。**

## 目标与实测环境

将本环境原生 Metal 捕获层接入用户工程 `/Users/jianweidou/Projects_UnitySamples/Demo_Grass/test_grass`，以 RenderDoc `.rdc` 捕获、分析与回放；不切换为 Xcode GPU trace。

- Unity 2022.3.62f1（843c3b159cf4），arm64，Metal；URP 14.0.12。
- 已打开的场景：`Assets/Stylized Grass Shader/_Demo/StylizedGrassDemo.unity`。
- 当前实际工程仍在原 Editor 中运行；初期测试使用 `build/unity-probe/test_grass` 完整独立副本（Assets/Packages/ProjectSettings/Library）。未修改实际工程的渲染 API、MSAA、质量或 shader 设置。
- 普通 RenderDoc API 载入成功不等于本后端已支持 Unity。必须逐层验证初始化、真实场景绘制、捕获文件、独立进程回放和图像。

## 接入入口

- `open-unity-metal.command --project /absolute/UnityProject` 调用本环境 `scripts/launch-unity-metal.py`；图形初始化前注入本环境 Release `lib/librenderdoc.dylib`。
- 单独的 project hash profile、捕获目录和 Vulkan 隐式层 manifest 均在本环境 `runtime/` 下。不会重写用户级 manifest，也不会加载兄弟环境构建。
- 检查 UnityLockfile 的实际持有进程；运行中的工程拒绝重复打开。`--wait-pid` 仅等待旧 Editor 退出，不强制结束进程。
- UPM package 源码：`unity-integration/com.renderdoc.metal`，Editor 菜单 `Tools/RenderDoc Metal/Capture Window`。提供重启接入、请求下一帧、等待真实文件、打开捕获；通过 dlsym/dladdr 核实已载入的 dylib 路径，禁止在设备创建后假装热加载成功。
- 当前 UPM 源码已通过该 Unity 安装程序集的离线 C# 编译，尚未据此宣称完整 Unity 截帧通过。

## 首轮实际缺口和修复

1. Unity 启动 x86_64 UnityPackageManager 子进程继承 arm64 注入库，导致 dyld 架构错误。修复 Apple `ResetHookingEnvVars`：原 preload/path 标记存在但值为空时也恢复空值。子进程启动通过。保留原有非空环境值，其他平台逻辑不改。
2. Heap size/alignment、default sample positions 属于纯查询，转发真实设备查询结果。
3. 新增 Heap bridge/资源类型，记录 heap descriptor、自动/placement heap 的 buffer/texture 创建、offset 和资源父依赖；回放创建真实 Heap，资源继续分配到 Heap，沿用 buffer/texture 初态读回和恢复。稀疏 Heap、aliasable/purgeable 生命周期暂未支持，仍明确报错。
4. 新增带最大 command buffer 数量的 command queue 创建与序列化，回放保持该参数。
5. Unity URP 使用 `newFunctionWithName:constantValues:error:`。新增常量 setter/range/copy/reset 跟踪与 shader 特化创建记录；回放恢复常量后调用真实专用化接口。当前支持 scalar bool/char/uchar/short/ushort/half/int/uint/float/long/ulong；其他类型明确报错。

## 证据与未完成项目

- `doc/logs/2026-11-04-unity-v2-release-build*.console.log`：各轮 Release 编译日志（包含失败与修复，按编号区分）。
- `doc/logs/2026-11-04-unity-v2-csharp-compile.log`：Unity C# 编译。
- 原始 Unity 日志在 `build/unity-probe/startup*.log`，仅用于本地定位；日志可能含 Unity 授权/账号信息，不全文复制到文档，不上传。
- 首轮依次实际定位到 Heap 分配、queue 变体、shader constants。后续继续按实际执行缺口开发，不能仅将所有 `METAL_NOT_HOOKED` 降级为 warning。
- 真实工程安装、Editor 重启、完整场景捕获、Save/Load、图像与分析 UI 验收仍待实测；本文件会随验证补充最终结果。

## 备份与隔离

修改前文件：`build/source-backups/unity-metal-integration-v2/files/`。追加修改文件也须先备份。最终补丁、验证记录及原环境隔离检查在本轮结束前保存。

## 第二轮实测进展

以下均在工程副本进行，实际工程尚未安装/重启：

- 已进入 Play Mode，并从 UI 观察到完整草地场景正常绘制。捕获窗口识别 Metal，确认本环境 API 已加载。
- 增补动态 color/depth/stencil Store Action 及 options、带 reflection 的 RenderPipeline 创建、批量 vertex/fragment sampler 绑定。
- 捕获 debug group/signpost 并恢复 Event Browser 的分组层级；Blit encoder 不再显示上一个 render/compute pipeline 的残留状态。
- 增补三种 texture view（完整格式、mip/slice 子范围、swizzle）；回放创建真正的父纹理 view，统一跟踪底层存储初态，保持 view 和 Heap 子资源的存储所有权。
- macOS drawable 的 residency set 以前收到了包装对象，导致 `IOGPUMetalResidencySet commit` 崩溃。现在用 residency bridge 解包 allocations/sets，查询返回应用侧资源身份；保留真实的 residency 请求、提交和队列关联。该对象属于执行时驻留管理，回放持有已创建的真实资源；未据此声称支持 Metal 4 的显式驻留/命令系统。
- Unity 通过 drawable 的 `present`（由 Metal scheduled callback 执行）呈现，绕过已有 commandBuffer.presentDrawable 帧边界。新增直接呈现跟踪并去重。实测线程采样确认：在该回调中执行初态读回会与 completion 通知队列自等待。修复为回调只通知，下一次应用 command buffer 编码点处理捕获边界，GPU 同步不在 driver callback 内执行；捕获启动 drain 产生的历史通知不会结束新捕获。
- 已实测生成原生文件 `runtime/captures/unity/a5ede4d10192/capture_frame1634.rdc`，约 44 MB。它是第一份中间验证文件，独立加载发现 Blit 回放和资源引用记录不完整；不将其标为回放成功。
- 正在补齐 Blit buffer/texture 拷贝、mip/slice/range、fill、generateMipmaps、同步与 labels 的回放和引用记录；修正 buffer copy 误写 endEncoding 及纹理 copy 参数把 sourceLevel 写成 sourceSlice 的旧缺陷。旧文件缺少资源创建记录，需要重新截帧验证。
- 已通过的最近完整 GPU 集成测试：11 个测试、25,157 个断言（Heap、shader constants、view 父资源释放、动态 store 的部分回放、residency 等）。后续新增 Blit 数据测试首先抓到了 mip 参数补丁未落入实际分支，已修正并重跑；失败日志与修复后的结果分别保留，不覆盖历史。
- 本环境捕获格式版本提升到 `0x6`，仍可读继承的 `0x2`–`0x5`；新增 chunk 仅追加，未重排旧编号。开发中生成的不完整文件不作为稳定兼容基线。

验证证据：`build/unity-probe/gui*.log`（原始 Unity 日志仅本地保留）、`gui9.sample.txt`（自等待线程栈）、`doc/logs/2026-11-04-unity-v2-metal-gpu-tests*.console.log`、`grass-replay*.json` 与相应 `.native.log`。

## 完成的捕获和回放链路

- 完成 Blit 六类 buffer/texture copy（含区域、mip/slice/range/options）、fill、generateMipmaps、同步和 labels，记录源读/目标写引用与初态 dirty。新增 GPU 数据测试验证非零 source mip、所有路径及保存重载，避免只有 API 名称而没有实际数据。
- 完成 command buffer descriptor / unretained 变体；保持 retainedReferences/errorOptions 与 queue 最大数量；尚未支持的 shader log descriptor 明确拒绝。
- 记录 command buffer/render/compute/blit debug groups 与 signpost；在间接 dispatch 参数恢复后建立 action 层级。
- Unity Game View 使用离屏 texture，不能用任意 Editor 窗口 drawable 的 present 作为目标输出。Editor 包在 render thread 同步后通过 `Texture.GetNativeTexturePtr()` 取得该 Metal texture，用 `RENDERDOC_Metal_SetCaptureOutputTexture` 选择它。底层存储写引用决定捕获开始/结束，捕获输出保持强引用，避免只截到 Editor 工具栏/UI 更新而没有场景 mesh。直接 drawable 通知仍只排队，GPU 初态同步在应用编码线程处理。
- Editor 的 Edit Mode/暂停视图通过 QueuePlayerLoopUpdate 与 Game View.Repaint 驱动捕获，30 秒等待实际完成文件；不把 TriggerCapture 返回当作完成。命令行自动捕获等待编译/导入结束。
- 每次 Editor 启动分配唯一捕获子目录；同进程不同帧文件不会覆盖。API 表获取缓存，避免 Editor update 反复调用 GetAPI。
- 修复 Metal 纹理导出 remap 与 BGRA proxy 的通道顺序：支持常规/packed 格式到 RGBA8/16F/32F，包含 BGRA sRGB、R11G11B10_FLOAT 的正确转换。保留原始数据顺序，Texture Viewer 与 PickPixel 使用一致方向。压缩纹理走现有 proxy fallback。GPU 测试覆盖格式、通道、行方向和 PickPixel。
- 带 function constants 的 shader 可捕获和原生特化回放；不把未特化 AIR 当作专用化 shader 的单步调试。未知常量类型仅在被包装的 Metal library 真正使用时明确拒绝，避免影响 GL/Vulkan 内部原生 Metal 客户端。

## 实际工程安装与使用

实际目录：`/Users/jianweidou/Projects_UnitySamples/Demo_Grass/test_grass`。安装记录 [real-project-install.json](logs/2026-11-04-unity-v2-real-project-install.json)，备份 `build/unity-integration-backups/f3abb8b704e7-20261104-203457/manifest.json`。

仅安装嵌入包 `Packages/com.renderdoc.metal` 的四个文件及专用 `ProjectSettings/RenderDocUnity.json`。不改 manifest、场景、URP renderer、shader、Quality/MSAA；Unity 自身正常生成的缓存/meta/lock 按其导入流程管理。包只参与 Editor 程序集，不进入 Player。

1. 工程菜单 `Tools > RenderDoc Metal > Capture Window`。首次或正常重开 Editor 后，选择 `Restart Editor and capture one frame`。它调用 Unity 保存场景提示，允许取消；保存 Assets 后退出旧 Editor，启动器等待其退出再打开同一工程，不强杀进程。Play Mode 中请先退出 Play Mode。
2. 截帧前确认 Graphics API 为 Metal，提示 API 来自当前环境；输出为 Game View 1080×1920（本机工程布局）。后续菜单 `Capture next Metal frame` 可再次截帧。窗口中的打开按钮调用本环境启动脚本，也可直接用下列命令打开文件。
3. 捕获与报告位于 `runtime/captures/unity/f3abb8b704e7/<session>/` 和 `runtime/unity-editor/f3abb8b704e7/logs/capture-<session>.json`；最新报告包含完整路径，Unity 原始日志只保存在本机，不对外复制。

```sh
# 工程未打开时启动；已打开时用上述菜单安全重启
./open-unity-metal.command --project /Users/jianweidou/Projects_UnitySamples/Demo_Grass/test_grass --capture-on-start
# 独立分析保存的真实工程帧
./open-renderdoc.command doc/captures/2026-11-04-unity-v2-real-grass-saved.rdc
# 预览/安装到其他工程，安装自动备份被替换的文件
python3 scripts/install-unity-metal.py --project /absolute/UnityProject --dry-run
python3 scripts/install-unity-metal.py --project /absolute/UnityProject
```

卸载：退出注入的 Editor，按安装备份 manifest 恢复 existed=true 的文件；对于本次新增 existed=false 的专用包/设置，仅移除这些本包文件并正常重开 Unity。实际渲染设置无需回退。不要批量恢复整个工程或覆盖用户后续工作。启动前始终从这个环境加载 dylib，不能用兄弟环境或旧归档 App 替代。

## 验收证据

| 项目 | 实际结果 | 证据 |
| --- | --- | --- |
| Release arm64 / Debug CLI 构建 | 最终构建均成功 | release-build29 / debug-build18.console.log |
| Editor 包编译 | 实际 Unity 程序集离线编译及工程导入成功 | csharp-compile3.log；实际工程菜单/窗口 |
| Metal GPU 集成 | 13 个测试、26,688 个断言通过 | [metal-gpu-tests9](logs/2026-11-04-unity-v2-metal-gpu-tests9.console.log) |
| 完整副本 Play Mode | 472 draws、242 scene mesh draws；默认输出 1080×1920；独立/重复/保存重载通过 | [grass-verify5](logs/2026-11-04-unity-v2-grass-verify5.json) |
| 实际工程 Edit Mode，菜单安全重启自动捕获 | Frame 40，800 actions、600 draws、355 scene mesh draws，56 buffers / 86 textures；默认输出 1080×1920 BGRA sRGB | [real-grass-verify](logs/2026-11-04-unity-v2-real-grass-verify.json) |
| 实际工程再次手动截帧 | 菜单 Capture next Metal frame 得到 Frame 134；802 actions、600 draws、355 scene mesh draws，默认 1080×1920；重复回放及保存重载通过 | [real-grass-repeat-verify](logs/2026-11-04-unity-v2-real-grass-repeat-verify.json) |
| 实际工程独立回放 / Save Capture / Load Capture | 重新打开保存的 RDC，解析 Metal pipeline；两个 1080×1920 resolved color 的原始数据 SHA256 与重复回放、保存重载一致 | 同上 source / saved.replay |
| Texture Viewer / Pipeline State | CUA 实见草地完整纵向图像；EID 1840 为 URP/Terrain/Lit、indexed 1536、7 instances；Vertex Input 属性/布局/Index Buffer 可见，Stage 包含 Vertex/Fragment、Rasterizer、Depth/Stencil、Attachments、Compute | [gui-verification](logs/2026-11-04-unity-v2-gui-verification.json) |
| GL 原功能回归 | 新截帧、texture/UBO/pipeline、重复回放与保存重载通过 | opengl-capture.json / [opengl-verify](logs/2026-11-04-unity-v2-opengl-verify.json) |
| Vulkan 原功能回归 | 新截帧与独立 GPU 回放成功 | vulkan-capture.json / [vulkan-replay](logs/2026-11-04-unity-v2-vulkan-replay.json) |
| 兄弟环境隔离 | 原环境与 GPU trace 环境基线 12,095 个文件，0 修改/缺失 | [isolation](logs/2026-11-04-unity-v2-isolation.json) |

日志表中省略的共同前缀为 `doc/logs/2026-11-04-unity-v2-`。真实工程保存帧 [real-grass-saved.rdc](captures/2026-11-04-unity-v2-real-grass-saved.rdc)；输出图片 [Game View PNG](logs/2026-11-04-unity-v2-real-grass-verify-2672.png)，HDR resolve PNG 同前缀 `-2722.png`。保留开发失败日志，不能将 gui12（只有 UI）或测试8（回放测试程序未注册全局 capturer）写作通过；相应帧边界修复后由 gui13、真实工程及测试9验证。

## 当前边界

- 已验证 Unity 2022.3.62f1 arm64、URP 14.0.12 的本机草地工程及复制工程 Play Mode；其他 Unity 版本/工程/Player 尚未验收。Game View target 通过 Unity 2022.3 私有字段反射取得，其他版本可能需适配。
- 保留工程原始 MSAA 2×。测试帧先 clear 再绘制/resolve，结果有效；任意预存的 per-sample MSAA/memoryless 初态尚未完整读回。日志保留相关 warning，不据此宣称所有 MSAA 用法都受支持。
- Mesh Viewer、Pixel History、vertex/pixel shader 调试仍存在后端限制；专用化 function-constant shader 不支持 AIR 单步。继承的非专用化 compute AIR/间接 dispatch 由 GPU 测试继续覆盖。
- Sparse Heap、aliasable/purgeable 语义、argument buffers、间接绘制及部分高级 Metal API 还需开发。未实现接口仍明确报错；本次 residency bridge 不等于 Metal 4 支持。
- 捕获区间可能包含 Editor UI/多个 camera 的工作；选择 Game View 的底层写边界确保所选帧含真实场景和正确输出，事件列表保留区间内已提交工作。不是仅录制一个 camera 的 RenderDoc CaptureScope。
- 新捕获版本 0x6；仍接受已有 0x2–0x5，新增 chunk 追加，不重新编号。本环境后续发展不自动合并到两套兄弟环境。

## 修改与回退材料

本轮原文件备份 `build/source-backups/unity-metal-integration-v2/files/`；v2 patch 及文件哈希清单见 `doc/patches/unity-metal-integration-v2.patch` 和同名 `.manifest.json`。补丁包含本轮源代码、脚本、包及文档，不包含 Unity 原始日志、账号信息、build/runtime 或捕获二进制。应用或反向补丁前必须先关闭加载对应 dylib 的 Editor/RenderDoc，再核对备份与当前修改，不自动覆盖用户后续变更。

## 接口依据

- [Unity 2022.3 RenderDoc 集成说明](https://docs.unity3d.com/2022.3/Documentation/Manual/RenderDocIntegration.html)：官方既有集成说明不能替代本分支 Metal 实测。
- [Unity 原生插件接口](https://docs.unity3d.com/2022.3/Documentation/Manual/NativePluginInterface.html)。
- [Texture.GetNativeTexturePtr](https://docs.unity3d.com/2022.3/Documentation/ScriptReference/Texture.GetNativeTexturePtr.html)：Metal 纹理句柄与 render thread 同步语义。
- [Unity 2022.3 PlayModeView 源码](https://raw.githubusercontent.com/Unity-Technologies/UnityCsReference/2022.3/Editor/Mono/PlayModeView/PlayModeView.cs)：定位 Game View target 字段；实现仅反射获取，不复制 Unity 源码。

最终备份审计发现 `metal_texture.cpp` 缺少当时的修改前副本，已从 SHA256 与分离前基线完全相符的原环境只读源码重建 before-image；v1 的 6,049 源码文件复制审计为零差异。此项是事后基线恢复，不冒称当时备份，依据保存在 `build/source-backups/unity-metal-integration-v2/reconstructed-baseline.json`。其他已修改原生文件均有本轮 before-image。
