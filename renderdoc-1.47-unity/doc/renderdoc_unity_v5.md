# Unity v5：逐绘制 Texture Viewer 方向

日期：2026-11-05（北京时间）。仅修改 Unity 独立环境。

## 原因与结果

v4 只打开当前窗口的 Flip Y，重新截帧/重开文件后并不形成自动默认值，右侧缩略图也不采用主图的翻转。它没有完成用户需要的逐绘制查看修正。

新 Frame 94321 的 RT53988（1920×1080、2×MSAA）及 DS53998 原始内容倒置，原生 row0/GetTextureData/PickPixel 的一致性正确；Editor 输出89767原生正向。不能删除 MetalReplay 现有的坐标转换，也不能翻转所有 Metal 纹理。

本次在 GUI 为 Unity 相机的渲染附件建立默认显示方向，并同时处理主图与缩略图。已重建并启动 Release，重开用户当前的 Frame 94321，EID3003 的主图与 RT 缩略图无需手动点击即可正向；后续只读观察 EID2994 仍正向。Unity 没有重启，原 .rdc 不需要重新截帧。

## 实现

文件：renderdoc-1.47/qrenderdoc/Windows/TextureViewer.cpp、TextureViewer.h。

- 仅 Metal 捕获启用。通过 Unity RenderLoop/URP/HDRP marker 确认来源，再收集 Camera.Render/明确相机子树中 draw 的 outputs/depthOut，不依赖帧号、资源 ID、文件名或固定分辨率。
- 排除 ColorGradingLUT 和 Present 目标，过滤 cubemap、非二维和 SwapBuffer。普通导入贴图与相机外的 Editor UI 不采用该默认翻转。
- 每次纹理/事件选择更新时应用默认方向，因此重新打开捕获、切换 RT/DS 不再依赖上一次全局按钮状态。
- 手动 Flip Y 覆盖按纹理保存于当前捕获会话；切换其他纹理不继承该覆盖。关闭捕获清空，重开重新计算默认值。程序化恢复用 QSignalBlocker 防止被识别为手动修改。
- 缩略图 RGB888 读回按同一默认值/覆盖交换行；宽度无需按四字节对齐，空/截断数据不处理。手动变更时刷新该资源的缩略图。
- 主图仍通过既有 TextureDisplay.flipY 驱动绘制和像素拾取映射，不修改原始纹理数据/捕获文件。

这是依据 Unity 相机约定的显示策略，不是逐 shader 解析投影矩阵。已实测 Unity 2022.3.62f1、URP14 test_grass；仅识别到 HDRP marker 的代码不等于 HDRP 已验收。无 marker、特殊自定义投影或同一资源在不同写入中改变方向仍需手动覆盖，不能宣称全 Unity/任意纹理自动识别。

## 编译、测试与实际验证

- Debug：重新开启 GUI 配置后构建 build-qrenderdoc 成功。第一次 QSet<ResourceId> 因缺少 qHash 编译失败，改用 std::set 后成功，失败日志保留。
- Release：build-qrenderdoc 成功；执行现有 prepare-macos-runtime.py 恢复独立标识/profile。Release build/lib 和 App/Contents/lib 的 librenderdoc.dylib SHA-256 均与修改前一致，只有 GUI 可执行文件变化。
- 构建有既有 Qt SDK 提示和 qtplugins/plugins 链接提示；当前 Release GUI 已实际成功打开、加载和渲染。没有因此宣称安装包签名/公证验收通过。
- Catch 新方向用例：2 cases / 31 assertions 通过，覆盖相机 RT/DS、后处理附件、Editor UI、Present、LUT、GL/Vulkan 不启用、缺少 Unity 来源、缩略图逐行精确反转/二次复原/截断数据。
- Catch 加既有 helpers：3 cases / 31 assertions 通过。
- 完整 --unittest 命令仍 exit 1：Catch 之后的 Python binding consistency 报告 Metal 绑定既有文档缺失；本批没有修改该 API/binding，不把整条命令记成通过。
- GUI 实测仅列已观察事件：Frame94321，EID3003/2994，RT53988，Flip Y=1，主图/缩略图一致。用户随后在窗口切换事件，未继续强制接管其选择。DS 自动分类有单测，未逐项人工验证 DS/手动覆盖/全部事件。
- 原始 Metal 数据与像素读回本批未修改，前版 GPU 方向回归保留；未将 v4 的 15 GPU tests 当作 v5 重新运行。GL/Vulkan 的显示策略分支通过单测，本批未重新捕获它们。
- 未改 Unity 项目、未新捕获、未重跑 Save/Load；GUI 默认值在打开现有捕获时直接生效。

## 另行记录的问题

诊断 Frame94321 时，后处理输出 EID4600/4675/5730 为黑色，EID5810 呈横向条纹，Editor 最终 UI 目标则可见正常场景。本次方向默认值不修复这些既有回放内容问题；未把这些检查点记成画面验收成功。证据见 probe JSON/PNG。

## 追溯与回退

- 原件和旧 Release GUI：build/source-backups/unity-texture-orientation-v5/files/。
- 修改前后后端/GUI哈希：release-before.json（备份目录）、doc/logs/2026-11-05-unity-v5-verification.json。
- 补丁/manifest：doc/patches/unity-texture-orientation-v5.patch、unity-texture-orientation-v5.manifest.json。反向 dry-run 后保存；实际回退前检查后续改动。
- 编译：doc/logs/2026-11-05-unity-v5-debug-gui-build.console.log、debug-gui-build2.console.log、release-gui-build.console.log。
- 测试：doc/logs/2026-11-05-unity-v5-orientation-unit-tests.console.log、gui-tests.console.log。
- 原生检查：build/unity-orientation-probe-v5.py；doc/logs/2026-11-05-unity-v5-probe.json 及同前缀 PNG。
- 保护文件隔离核对：verification.json；没有回写兄弟环境的源码、build 或安装包。

后续状态（2026-11-05）：上述后处理黑屏/条纹已在 [Unity v6](renderdoc_unity_v6.md) 修复，原失败记录保留用于追溯。
