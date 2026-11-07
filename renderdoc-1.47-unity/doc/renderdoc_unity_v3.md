# Unity v3：逐 drawcall RT/DS 可视化修复

日期：2026-11-05，北京时间。本轮只修改 `renderdoc-1.47-unity/`。

## 结论与使用

已修复 Unity Metal 帧在中间 drawcall 无法读取 MSAA RT/DS，以及 macOS proxy 无法显示/拾取 stencil 的问题。Release 已重新编译，原 Unity 工程安全退出后用新库重新打开并截帧成功，RenderDoc 已重新打开用户正在检查的 Frame 1934。原有 `.rdc` 可直接重开，不需要为本轮回放修复重新截帧。

- 当前 GUI：`build/macos-arm64-make-release/bin/qrenderdoc.app`；使用 `./open-renderdoc.command <capture.rdc>` 保证环境正确。
- 在 Event Browser 选择 drawcall，右侧 Outputs 选择 RT0 或 DS。MSAA 的 Subresource 可选 Sample 0、Sample 1、Average val。
- DS 的 Depth / Stencil 分别选择对应通道。此 Unity 帧使用接近零的深度值：例如 EID 3311 上限约 0.00979，默认 0–1 范围看起来近黑。点击 Range 右侧自动范围（魔棒）即可看到轮廓；这是显示映射，不改实际深度值。缩略图沿用标准 0–1 范围，深度缩略图因而可能很暗。
- 当前几个 Unity 检查点的 stencil 实际为 0，黑色是其真实内容；新 GPU 测试另写入 53，验证原始字节为 53，显示/拾取值为 53/255，不再因 macOS GL 限制一律返回 0。
- 中间 HDR RT 尚未经历后续绘制和后处理，其颜色/内容会与最终 Game View 不同。

## 问题原因与修复

1. **MSAA 数据入口缺失。** `ReadMetalTexture` 用于普通纹理初态与 blit 读回，明确拒绝 sampleCount != 1。Frame 1934 的 EID 1952、2323、2724，R11G11B10_FLOAT RT 与 D32S8 DS 都是 2× MSAA，GetTextureData 返回 0 字节；最后 resolve 的单采样输出可读，掩盖了中间 draw 缺口。证据 [before.json](logs/2026-11-05-unity-v3-before.json)。
2. **新增回放专用 MSAA 读取。** `metal_texture_readback.cpp` 用原生 Metal compute 按指定 sample 读进 buffer，支持 float/normalized/packed color、integer、depth/stencil 路径与 MSAA array 的实现；本轮 GPU 实测覆盖 2D 2× 的 RGBA8、BGRA8 sRGB、R11G11B10 与 D32S8。浮点 Average 为各 sample 均值，integer/stencil Average 使用 sample 0，沿用 RenderDoc GL 约定。数据恢复成原始格式；保留 sRGB、BGRA、packed HDR 数值和行顺序。需要 shader-read/view usage 的 heap/原生纹理复制到临时 MSAA allocation，不扩张 placement heap 分配。
3. **显示 proxy 和 DS 平面。** 原有 proxy descriptor 未正确区分 MSAA/array；上传单个 sample 时不应让 GL 再选一个 sample。现在原生 metadata 仍报告 MSAA/array，inspection proxy 接收所选 sample 的单采样数据，所有 display/pick/range/histogram 使用对应 proxy subresource。macOS GL 无 ARB_stencil_texturing，D32S8/D24S8/S8 显示专用表示改为两通道 float：R 深度、G stencil/255，原始 GetTextureData 与捕获格式保持不变。
4. **回放保留附件。** 每次选中事件会提前结束 render pass；captured DontCare/resolve-only 或 memoryless 会使原附件不可读。只在 replay 为普通设备创建的 memoryless attachment 使用 private backing，将 discard/resolve-only native store 改为保留/保留并 resolve。动态 store 同样处理；Pipeline State 继续显示捕获的原始 store policy。Capture 路径保持应用原行为。
5. **附件绑定和可视化范围。** 输出/DS descriptor 填写 mip/slice，stencil-only pass 可作为 DS 跟随。GetTexture 正确返回 MSAA/array 类型与 depth/stencil target 分类。macOS GL proxy 无 compute min/max/histogram，增加从原生数据解码的 CPU 计算，保留整数 extrema 位表示、深度/模板规范化语义；自动范围、直方图和像素拾取可使用。
6. **事件缓存。** 缓存同一 replay event 的 sample 数据与原生 reader pipelines，减少面板、缩略图和像素读取的重复 GPU/格式转换。ReplayLog 开始时清空 sample 数据，避免下一 draw 或回退事件仍显示上一次结果。

## 验证结果

| 项目 | 实测结果 | 证据 |
| --- | --- | --- |
| Debug GPU 集成 | 15 tests、42,407 assertions 全部通过 | [metal-tests5](logs/2026-11-05-unity-v3-metal-tests5.console.log) |
| memoryless/discard 的逐 draw 内容 | 同一 pass 第一次绘制与第二次局部混合内容不同；完整 pass 后和回到前一 draw 都符合期望 | 扩展 `metal_frame_tests.cpp`，1×/2× 参数化；测试5 |
| sample / channel 精确数据 | sample 0 红、sample 1 绿、平均各 0.5；depth 0.25 / 0.75 / 0.5；stencil 53；BGRA sRGB 与 HDR、上下行、PickPixel、min/max、histogram、RenderTexture 均校验 | 新 `metal_inspection_tests.cpp`；测试5 |
| 原来显示失败的用户帧 | Frame 1934 全部 705 draw；1,207 次 RT/DS 读取均非空 | [attachments.json](logs/2026-11-05-unity-v3-attachments.json) |
| 实际 Texture Viewer 输出 | 三个 scene checkpoint，RT/Depth/Stencil、sample 0/1/Average，经 ReplayOutput 显示读回，共 27 张 PNG；前后事件回退 SHA256 一致 | 同上 displays 与 repeat_match |
| 原帧保存/重载 | 三个 checkpoint 的 RT/DS 各 sample 原始数据与重载一致 | 同上 saved；[保存帧](captures/2026-11-05-unity-v3-attachments-saved.rdc) |
| GUI | EID 2080 可见中间 RT 与 RT0 thumbnail；EID 3311 DS 自动范围后可见深度轮廓 | [gui-verification](logs/2026-11-05-unity-v3-gui-verification.json) |
| 新库实际 Unity 捕获 | 原工程重启后 Frame 34，637 draws；抽查 16 个 draw 的 30 个 RT/DS，另含 sample 显示、回退及保存重载，全部通过 | [fresh-attachments](logs/2026-11-05-unity-v3-fresh-attachments.json) |
| Release arm64 | 编译与运行时准备成功 | release-build1.console.log |
| GL/Vulkan 回归 | 新截帧成功；GL 纹理/管线/重复/保存重载成功；Vulkan 独立回放成功 | opengl-capture.json / opengl-verify.json / vulkan-capture.json / vulkan-replay.json |
| 兄弟环境 | 12,095 个原环境/trace 环境基线文件，0 变化/缺失 | [isolation](logs/2026-11-05-unity-v3-isolation.json) |

以上简写文件的共同前缀为 `doc/logs/2026-11-05-unity-v3-`。两张显示输出示例（来自真正 ReplayOutput）为 [RT](logs/2026-11-05-unity-v3-attachments-e2724-RGB-s0.png)、[Depth](logs/2026-11-05-unity-v3-attachments-e2724-Depth-s0.png)。

测试包含中间失败与修复，日志不覆盖：测试1在 Debug 链接失败后无 dylib，属于启动失败；测试2暴露原 GL stencil 路径读 0；测试3暴露 GL min/max 无 compute；测试4暴露 regular BGRA 写回顺序缺陷，并发现第二次等深度 draw 被 Less 测试拒绝，随后修正 reader 编码及测试的第二次 depth state；最终测试5通过。不能将这些中间轮次写为通过。

## 复现命令

```sh
./build-renderdoc-macos.sh
./build-metal-internal.sh
RENDERDOC_METAL_INSPECT_CAPTURE="$PWD/runtime/captures/unity/f3abb8b704e7/20261104-203910-335916000/capture_frame1934.rdc"   ./test-metal-internal.sh /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/Assets/Shader/macosx/pos3_color4_tex2_ubo.frag.metallib
/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/verify-unity-attachments.py   runtime/captures/unity/f3abb8b704e7/20261104-203910-335916000/capture_frame1934.rdc   --all-draws --report doc/logs/attachment-check.json --save-as doc/captures/attachment-check-saved.rdc
```

编译前须先安全退出加载相应 dylib 的 Editor/RenderDoc，不更新正在使用的库。验证脚本支持默认按约 16 个 draw 抽样；`--all-draws` 才是全 draw 检查，不能混称。

## 备份、补丁与边界

- 修改前文件备份：`build/source-backups/unity-texture-view-v3/files/`；补丁 `doc/patches/unity-texture-view-v3.patch`，文件哈希清单同名 `.manifest.json`；反向 dry-run 结果在本轮 patch log 中。未修改实际 Unity 工程的包/源码/渲染设置，本轮只更新独立 RenderDoc 环境及正常重启/运行生成的 Unity 缓存。
- 捕获格式仍为 0x6，没有新增文件格式/chunk。旧帧直接验证成功。
- 本轮增加的是回放时附件 inspection，仍未实现任意预存 MSAA/memoryless 内容的捕获初态恢复。测试帧 clear 后重绘，及原生初态不依赖预存 MSAA 的帧有效；不能扩大为任意 Load/MSAA 初态均完整支持。
- MSAA array、其他整数/深度格式路径有实现，未在本轮穷尽所有格式/设备/版本组合；明确区分实现路径与上述已实测覆盖。
- CPU min/max/histogram 为本机 macOS GL 功能缺口的补充，大图计算会有成本；未实现的其他 Metal 高级接口/调试仍沿用 v2 边界。
- 原环境和 GPU trace 环境保持独立，无自动同步。

## 接口参考

[Apple MSAA 示例](https://developer.apple.com/documentation/metal/improving-edge-rendering-quality-with-multisample-antialiasing-msaa) 中的 shader-read multisample texture 与按 sample 读取方式；[Metal capability tables](https://developer.apple.com/metal/capabilities/) 的 MSAA/stencil view 能力。显示侧限制通过本地 GL `ARB_stencil_texturing` / `ARB_compute_shader` 分支和实际 GPU 测试确认。
