# Unity v7：Bloom 亮度与显示链路复核

日期：2026-11-05，北京时间。仅在 Unity 独立环境开展。本次新增诊断脚本及记录，没有修改 C++、重编译、重启 Unity 或改变 Unity 工程渲染设置。

## 结论

实际新捕获 `capture_frame568241.rdc` 的 Bloom 没有重新出现 v6 修复前的部分回放全黑/条纹。16 个 Bloom 绘制均有非零输出。暗的小层级是低亮度 HDR 数据，叠加 Texture Viewer 的默认 γ override 和 0–1 范围，视觉上接近黑色。关闭 γ、按纹理自动适配显示范围后可以清楚观察模糊亮部。该操作只改变查看映射，不能据此提高实际 Bloom 强度或改变捕获内容。

这里的 γ 按钮是 RenderDoc 的 “Override display of linear data in gamma space”，不是通常图片编辑器的“开启正确的 sRGB 编码”开关。开启时，非 sRGB 纹理的线性数值直接映射为显示字节；关闭时，线性 HDR RGB 经正常 sRGB 显示转换。源码说明见 `renderdoc-1.47/docs/getting_started/faq.rst` 的 Gamma display of linear data，以及 `renderdoc/data/glsl/texdisplay.frag`。本地 URP14.0.12 Bloom.shader 的 FragPrefilter 还会提取超过 threshold/soft-knee 的亮部，所以 Bloom 附件不应与完整场景同样明亮。

## 实际像素证据

对象：`runtime/captures/unity/f3abb8b704e7/20261105-102911-976628000/capture_frame568241.rdc`，Release v6 后端，捕获格式 0x6。

| EID | 阶段/尺寸 | 原生 RGB 最大值 |
| --- | --- | --- |
| 6994 | 首个 Bloom 输出，960×540 | 0.8828125 / 1.109375 / 0.953125 |
| 7744 | 最小 Bloom 层，30×16 | 0.04833984 / 0.07714844 / 0.09960938 |
| 8124 | 最后上采样输出，960×540 | 0.625 / 0.765625 / 0.671875 |

EID7744 的最亮蓝色像素，原生 RGB 与经 GL proxy 的 PickPixel 都是 `(0.030029296875, 0.07421875, 0.099609375)`。默认 γ 开、Range 0–1 的实际输出为 `(8,19,25)`；γ 关时为 `(48,77,89)`。γ 关且自动范围约 `[0.00002098,0.09960938]` 时，该层最大显示 RGB 为 `(185,228,255)`。低分辨率层在窗口 Fit 放大到 4214% 后呈像素块是 30×16 本身的分辨率，并非原先最终合成的条纹错误。

## 验证与产物

- 既有 `scripts/verify-unity-postprocess.py`：新帧 17 个后处理 draw 的 RT 非零，13 个资源最后写入与完整帧提交结果逐字节一致；反向切事件后原始哈希一致。报告 `doc/logs/2026-11-05-unity-v7-frame568241.json`，console 与每 draw PNG 同前缀。该次没有执行 Save/Load，不沿用旧帧结论冒充新帧已测。
- 新增 `scripts/verify-unity-bloom-display.py`：独立按 R11/G11/B10 位域解码；逐层比较原生 min/max、通过 GL proxy 的像素拾取；以原生尺寸和 point sampling 比较实际输出的每个 RGB 字节。包含 γ 开/关、默认/自动范围共 4 种组合，不用“有非零像素”代替显示正确性。
- 16 个 Bloom draw、64 组输出、18,645,840 个 RGB 字节比较全部通过，最大误差 **1/255**；每次显示后原生纹理字节保持不变。报告 `doc/logs/2026-11-05-unity-v7-bloom-display.json`，console 与 64 张 PNG 同前缀。该数值脚本的图像保留原生行顺序，未套用 GUI 的 Unity 相机查看翻转；GUI 方向仍由 v5 策略处理。
- GUI 实测 Frame568241：EID7744，γ 关、魔棒自动范围后可见蓝白色模糊亮部；EID8124，γ 关、Range 0–1，可见正向天空、花草亮部和暗的树干。当前窗口保留 EID8124。EID8204 最终合成导出有完整正向场景，无原先黑屏/横条。
- 原生日志仍出现既有 macOS GL `GLD_TEXTURE_INDEX_1D ... unloadable` 提示；实际受测 Bloom 是 2D，全部像素对照通过。没有将该提示本身认定为本次黑色的根因，也没有宣称修复所有 GL 诊断信息。

执行入口（Unity 环境根目录，需本机 GPU 访问）：

```sh
/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/verify-unity-bloom-display.py \
  runtime/captures/unity/f3abb8b704e7/20261105-102911-976628000/capture_frame568241.rdc \
  --report doc/logs/2026-11-05-unity-v7-bloom-display.json
```

脚本用于当前非恒定、单采样 R11G11B10 Bloom 附件；其他格式、恒定黑场或不同管线会明确停止，需分别检查，不能因此断言其回放错误。

## 查看方法与边界

在 Event Browser 展开 Bloom，选择具体 `drawPrimitives`。观察线性 HDR 时关闭 Channels 右侧 γ；很暗的层点击 Range 右侧魔棒。左键是单次自动范围，右键可切换持续自动范围；切换资源后范围可能恢复为 0–1，需要重新适配。绿箭头恢复 0–1，原始 PickPixel 数值不受显示范围影响。右侧附件缩略图使用自己的默认查看映射，不跟随主视图的临时范围，因此可能仍较暗。

本次结论限此实际捕获及上述显示组合；不是与未注入 RenderDoc 的 Unity 原生输出或 Xcode GPU Capture 做逐像素等价证明。本次未新截帧、未 Save/Load、未重跑 GL/Vulkan/全部 Metal GPU 测试，因为未改捕获/回放/GUI 生产代码和二进制。

原有文档备份：`build/source-backups/unity-bloom-display-v7/files/`。新增脚本及文档增量：`doc/patches/unity-bloom-display-v7.patch`，反向 dry-run 后归档；没有回写两个兄弟环境。
