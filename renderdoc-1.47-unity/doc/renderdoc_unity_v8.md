# Unity v8：Metal Mesh Viewer VS In / VS Out

日期：2026-11-05，北京时间。仅修改 Unity 环境，捕获格式保持 0x6。

## 原因与实现

原后端 `RenderMesh`、`InitPostVSBuffers`、`GetPostVSBuffers` 是占位实现，`PipeState` 没有 Metal 顶点属性和 VS 反射，所以 Mesh Viewer 的输入、输出数据及图形都不完整。

- **VS In**：从 Metal vertex descriptor 提供属性名称、格式、buffer slot、offset、stride、实例步进；将原始顶点/索引缓冲同步到本环境 GL inspection proxy，沿用 GL 的 Mesh 绘制、相机、线框和高亮路径。没有修改 GL/Vulkan 绘制实现。
- **VS Out**：提取捕获的 AIR 模块，保留原顶点程序计算与资源读取，在返回位置写入真实输出；创建无返回值的临时 vertex capture 入口，以关闭光栅化的原生 Metal 管线执行原 draw。position 放在首列，其他输出紧密排列；half 扩展为 float32，整数按位保存，供通用数据表/GL Mesh Renderer 使用。没有把 VS In 数据当成变换后输出。
- 保留 16/32 位索引、index offset、vertex offset、负 baseVertex、baseInstance、实例数和逐实例输出。输出按实际 vertex/instance ID 地址写入，增加范围检查。Shader function constants 沿用捕获时已序列化的数据，在临时函数上重新特化；格式版本不变。
- 部分回放先停在 draw 之前，继续沿用 v6 的提交前 CPU 上传处理。Metal 的索引缓冲属于 draw 参数，另读取该命令参数，不能依赖 WithoutDraw 之前的 index state。完成后恢复所选事件的完整回放，避免改变 RT/DS。
- 增加事件输出缓存、inspection buffer 读回和 GL proxy buffer 映射。清理 replay cache 时使输出缓存失效；单个 draw 输出上限 256 MiB，稀疏索引按 min/max span 存储。
- `GetPassEvents` 遍历 Unity marker 下的实际绘制，按事件排序，只返回当前 draw **之前**的同 pass 绘制，与 GL/Vulkan 的预览约定一致；支持通用 secondary meshes / instances 的 VSOut 查询。防止 Show Whole Pass 混入未来网格。
- 顶点 shader 现在有输入/输出签名及 AIR 反汇编。顶点单步调试仍未实现，反射不会将其标为可调试；已有 Compute 调试保持原功能。

关键文件：`renderdoc/driver/metal/metal_mesh.cpp`、`metal_debug.cpp/.h`、`metal_replay.cpp/.h`、`metal_function.h`、`metal_library.cpp`、Metal CMakeLists，以及 `renderdoc/api/replay/pipestate.h/.inl`。新增 `metal_mesh_tests.cpp` 与 `scripts/verify-unity-mesh.py`。

## 实际定位过程

第一轮原生验证发现：关闭 rasterization 的 vertex 函数必须返回 void；原 indexed draw 参数又被 WithoutDraw 跳过，导致初次实现没有索引宽度。两处分别通过输出入口变换及读取原 draw 参数补齐。

随后创建库/管线能够成功，但执行时报 `Internal Error (0000010c)`。Metal API Validation 给出明确断言：无附件 RenderPass 没有 sampleCount。设置 `defaultRasterSampleCount=1` 后 GPU 执行及数据对照通过。AIR 处理保留必要的参数别名/非内存属性、处理隐式入口基本块，并隔离所选顶点入口；不能将此前所有失败都归因为 shader 编译器或某个属性。

失败的编译、链接、GPU 与脚本报告均保留在 `doc/logs/2026-11-05-unity-v8-*`。最初全 Metal 测试缺少既有 `RENDERDOC_METAL_TEST_LIBRARY` 环境输入而失败，后续补齐正式输入重跑；未删除或放宽既有测试。诊断脚本初版的相机适配扫描了整个共享 VB，后改为只读取实际被索引的顶点；阴影 pass 没有颜色附件时改校验 DS。

## 验证结果

真实对象：`runtime/captures/unity/f3abb8b704e7/20261105-102911-976628000/capture_frame568241.rdc`。

| 验证 | 结果 | 证据 |
| --- | --- | --- |
| 新 GPU 测试 | AIR 输出签名/原生管线；原生 void VS 与 AIR 往返；索引/实例/负 baseVertex/循环/迟上传、输入输出点线图像及未来 pass 边界 | mesh-validation3.log、mesh-validation4.log |
| 最终全 Metal | **19 cases / 43,217 assertions 全通过**，带旧 Frame1934 RT/DS 输入；包含 MSAA、Blit、Compute、间接 Dispatch 等既有测试 | metal-tests-final.log |
| Debug 真实 Unity | **33 个 shader、34 次实例数据、118 张点/线输出图像**；事件回退一致、保存重开一致，检查 Mesh 查询前后原 RT/DS 不变 | mesh-debug3.json |
| Release 真实 Unity | 同样 33 个 shader / 34 次实例 / 118 张图像；回退和 Save/Load 通过；34 份 VSOut 原始数据与 Debug 哈希一致 | mesh-release.json |
| 最终 Release 补测 | EID3625（11实例地形）、4742（普通材质网格）、6994（Bloom）、8204（最终合成）；首/末实例、点线、回退和 Save/Load 全通过 | mesh-release-final.json |
| 最终后处理回归 | 17 个后处理 draw 非零，13 个资源的最后写入与完整提交逐字节一致，反向事件重复一致 | postprocess.json |
| OpenGL 回归 | 已有真实 GL 帧的纹理、UBO 反射、重复和 Save/Load 通过 | opengl.json |
| Vulkan 回归 | 旧真实 Vulkan 帧 3 draws；顶点输入、VS 反射、纹理和重复回放通过 | vulkan.json |
| 环境隔离 | 两个兄弟环境原有 **12,095** 个保护文件均无变化 | isolation.json |

表中日志统一加前缀 `doc/logs/2026-11-05-unity-v8-`。完整 33-shader Release 检查后，仅再次修正了 pass 预览的事件范围；最终 GPU 新例明确验证这一边界，最终 Release 又抽查上述 4 个代表事件并保存重载。未将 Debug GUI 或本次新捕获当作已验收项目。

实际顶点输出示例：EID4742，360 个索引、160 个 span 顶点，VSOut stride 100；首列 `mtl_Position`，后续 TEXCOORD/COLOR 输出齐全。EID3625 的 11 个实例验证了第 0 和第 10 实例。程序生成顶点的后处理 VS 没有声明 vertex attributes，VS In 空输入符合 shader 本身，VS Out 仍有真实 position/UV。

脚本的点/线 PNG 通过原生尺寸缓冲、实际 Mesh ReplayOutput 导出；为稳定框选几何，验证脚本采用原始 clip XYZ 的 `unproject=false` 相机适配。这是渲染和数值验证，不能代替 Qt 界面默认 Unproject、相机交互与控件点击的人工检查。

## 构建与部署

现场确认 Unity PID42421 仍直接映射旧 `build/macos-arm64-make-release/lib/librenderdoc.dylib`，因此没有重链或覆盖该文件，也没有退出 Unity 或改工程。

本次新建并全新配置独立 Release：`build/macos-arm64-mesh-release/`。Debug 仍为 `build/macos-arm64-metal-internal-debug/`。最终 Release build4、Debug build19 成功；通过运行时准备脚本部署 App 的原生库、Qt/Python、Vulkan 依赖和独立 profile。确认 GUI 没有进程加载后，把最终 App 部署回日常路径：

`build/macos-arm64-make-release/bin/qrenderdoc.app`

App 内 `Contents/lib/librenderdoc.dylib` 是 v8；其 SHA-256 为 `58316bea44944067d59e8ffc1860a79ba7a8a54fded0c497915c25caa98ccf06`，与独立 mesh-release 的最终库一致。旧 build/lib 捕获层 SHA-256 保持 `486abef79018454cf3bb9cc58854a7aa53d1d5e43a4d3297c5697b101bafdd0b`。二者是独立文件，不能把 App 更新误写成整个旧 Release build/lib 已升级。Unity 使用旧捕获层仍生成兼容的格式 0x6 数据，Mesh 输出在新 replay 中导出，无需重新截帧。

CLI/Python 使用 v8 时设置：

```sh
export RENDERDOC_BUILD_DIR="$PWD/build/macos-arm64-mesh-release"
/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/verify-unity-mesh.py \
  runtime/captures/unity/f3abb8b704e7/20261105-102911-976628000/capture_frame568241.rdc \
  --events 3625 4742 6994 8204 \
  --report doc/logs/mesh-check.json
```

省略 `--events` 会按全部绘制遍历每个独立 vertex shader；`--save-as` 需要新的、不存在的目标路径。旧默认 CLI/Python build/lib 保留捕获层版本，不应拿它验证 v8 Mesh 功能。今后重新构建旧 build 前仍须检查 Unity 的实际加载路径；不要因这次分开部署而忽略持库规则。

## GUI 状态与查看入口

本次 CUA 返回：`The Mac is locked and automatic unlock could not unlock it.` 已请求用户解锁，尚未取得解锁反馈。因此本次完成了真实 GPU / Mesh ReplayOutput 图像验证，**尚未进行新版 Qt Mesh Viewer 的人工点击验收，也没有启动新版 GUI 后声称界面已通过**。

解锁后使用本环境 `open-renderdoc.command` 或上面的日常 App 路径，打开原帧，选择 EID3625 或4742，打开 Mesh Viewer，分别选择 VS In / VS Out。沿用既有 Wireframe、相机适配、表格行选择和顶点高亮控件；VS Out 的实例选择应可切换。需要继续人工检查：默认投影/Unproject、缩放旋转、表格选中点的高亮、逐事件/实例切换及 Show Whole Pass。

## 支持边界

- 当前实际验证 Unity2022.3 / URP14、33 个 shader 的常规 vertex draw；不能扩大为所有 Metal 管线已覆盖。
- 依赖已安装的 Apple Metal 编译工具链及可提取 AIR 或捕获源码。原始 AIR 不可用、不同返回聚合或不支持的类型会返回明确状态。
- 为防止再次写入应用资源，具有写/读写资源参数的 VS 暂不导出，仍需隔离写绑定的实现；VS In 的声明布局不依赖该输出捕获。
- vertex amplification 的非零 view、patch/tessellation/mesh shader 等高级输出未实现；超大/稀疏输出受 256 MiB 单 draw 上限限制。
- 本次未实现顶点/像素 shader 单步调试。鼠标画布 PickVertex 仍返回未命中，macOS GL proxy 的 compute picking 本身也不可用；不能将表格顶点高亮或 PointList 图像写成鼠标拾取已完成。
- 没有把 Texture Viewer 的 Unity RT 翻转策略套在 Mesh 原生 clip 坐标上。也未与 Xcode 原生 shader 调试数据做逐顶点等价验证。

## 备份与回退

修改前文件：`build/source-backups/unity-mesh-view-v8/files/`；旧日常 App：`qrenderdoc-v7.app`；最终 pass 修正前的 App 程序/库：`app-before-final-pass-fix/`。部署指纹：`doc/logs/2026-11-05-unity-v8-gui-deployment-final.json`。

增量：`doc/patches/unity-mesh-view-v8.patch` 与 manifest，包含源码/测试/脚本/规则/文档，反向 dry-run 后保留。仅回退 Unity 环境；旧 App 可单独恢复，源码回退要审查后续修改。库更新和回退前均需检查实际持库进程。未生成新的 DMG。
