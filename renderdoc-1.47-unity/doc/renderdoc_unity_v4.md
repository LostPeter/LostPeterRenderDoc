# Unity v4：Texture Viewer 显示方向检查

日期：2026-11-05（北京时间）。范围仅 renderdoc-1.47-unity。

## 结论与操作

当前打开的 capture_frame1495.rdc，EID 2435，RT 53988（R11G11B10_FLOAT，1920×1080，2×MSAA）原先显示上下倒置。已在 Texture Viewer 的 Zoom 百分比右侧打开 Flip Y，主画面地形在下、树干直立；γ 保持开启。无需重新截帧。

真实输出测试证明默认显示行顺序与原生 GetTextureData / PickPixel 一致；因此保留现有 Metal→GL 坐标转换。结合中间附件的用途，当前倒置判断来自 Unity 中间 RT 的投影/内容方向，而非原生读回行错乱。本次未逐项还原 Unity shader 投影矩阵，不将判断当作自动翻转所有 Unity 纹理的依据。

Flip Y 是已有的查看选项，不改变捕获文件、原始纹理或渲染命令。当前 UI.config 的 TextureViewer_PerTexYFlip=false，Flip Y 随当前查看状态使用，并非跨会话保存的单纹理修复；遇到普通贴图或已完成方向校正的最终输出，应按其内容切换。缩略图仍展示默认的原始方向，不随主视图 Flip Y 改变。本批未改缩略图行为。

## 检查过程与源码范围

1. 原有测试只验证原始读回/拾取，补充真实 RenderTexture→FlipOutputWindow→GetOutputWindowData 非对称输出行检查。
2. 保留原实现时两项定向用例通过：450 assertions / 2 cases。试验移除 cfg.flipY = !cfg.flipY 后，两项输出方向测试失败，证实该移除方案错误。
3. 将 metal_replay.cpp 完整恢复为 v3 备份，最终逐字节一致；没有生产后端/UI 源码修改。
4. metal_frame_tests.cpp：SS BGRA8、sRGB、R11G11B10 输出上/下行及手动 Flip Y 精确反转。
5. metal_inspection_tests.cpp：上下不同深度/模板值，MSAA samples 0/1/average 的颜色、深度、模板输出方向，以及原始读回、拾取、min/max、histogram。

## 验证及边界

- Debug 最终构建成功；全部 Metal GPU 测试 15 cases / 42,616 assertions 通过。
- GUI 实见当前 RT 主视图正常朝向，Flip Y=1、γ=1，保持 EID 2435。GUI 未逐项重验 DS；GPU 方向测试覆盖 DS。
- 原始数据/拾取一致性通过 GPU 测试；未单独在 GUI 做手动像素对比。
- Release 无生产代码改动，未重新编译；现有 Release 直接使用其已有显示选项。没有关闭/重启 Unity 或改项目渲染设置。
- 没有新增捕获或重跑本批无关的 GL/Vulkan 测试；不能将上一版回归当作本批重新执行。
- 兄弟环境受保护基线核对见 verification.json。

## 追溯

- 原件：build/source-backups/unity-texture-orientation-v4/files/。
- 补丁：doc/patches/unity-texture-orientation-v4.patch，配套 manifest；可在环境根做反向 dry-run，实际回退前审查后续改动。
- 初始通过：doc/logs/2026-11-05-unity-v4-orientation-before.console.log。
- 否定全局删除翻转方案：doc/logs/2026-11-05-unity-v4-orientation-probe.console.log（失败属试验预期，方案已撤回）。
- 最终编译/测试：doc/logs/2026-11-05-unity-v4-debug-final-build.console.log、2026-11-05-unity-v4-metal-final-tests.console.log。
- 验证汇总：doc/logs/2026-11-05-unity-v4-verification.json。
