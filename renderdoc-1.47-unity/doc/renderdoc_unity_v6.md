# Unity v6：后处理黑屏与条纹修复

日期：2026-11-05（北京时间）。仅 Unity 独立环境。

## 结果

已修复选择中间后处理 draw 时的 Bloom 黑屏和最终合成横向条纹。Debug / Release 已编译，当前 Release GUI 已重开 Frame248565 并停在 EID5789，主图和缩略图显示完整正向场景；EID4579 的 Bloom 预过滤也已实见有效 HDR 颜色。Bloom 本来只保留亮部，颜色偏暗与之前全零黑屏不同。

已有 .rdc 可直接重开，不必重新截帧。捕获格式仍为0x6，没有新增chunk或改Unity项目。当前Unity保持运行，旧捕获层继续生成兼容文件。

## 根因证据

Frame94321：EID4600 的输入53989有正常 HDR颜色（最大RGB约1.94/2.59/2），输出54004全零；EID5810的53984呈横向条纹。完整回放并提交后，同一54004出现HDR亮部，53984恢复正确完整场景。

UBO7的1918208偏移在EID4600为全零，帧结束为[1,1,0,0]；1926656偏移在EID5810为旧数据[0,1,0,0]，提交后为[1,-1,0,1]。对应Unity Blit的scale/bias。Unity在编码draw后、commit前填充/flush环形常量；原ReplayLog停在draw后直接FinishReplayCommands，漏掉后续CPU上传，提前把错误常量交给GPU。它是部分回放的提交时序问题，完整帧已有正确的命令和上传数据。

证据：doc/logs/2026-11-05-unity-v6-before-state.json、before.console.log、full-e4600.png、full-e5810.png；原v5的黑屏/条纹截图保留，不改写历史。

## 实现

- MetalReplay::SubmitPartialReplay先结束已经编码的encoder，再沿捕获流扫描到相应原commit。
- 仅应用MTLBuffer::didModifyRange和InternalModifyCPUContents的CPU写入；不执行后续draw、dispatch、Blit、创建encoder、状态修改，也不改变当前事件的管线状态。
- 遇到已编码命令缓冲的commit即提交并等待，按原提交顺序执行。不能先把所有未来CPU写入灌进ring buffer再提交，否则下一提交会覆盖当前draw的常量。
- WrappedMTLCommandBuffer用不序列化的HasReplayEncoder状态排除仅提前创建的空缓冲，避免无关的晚commit延长扫描。
- EndReplayEncoders与FinishReplayCommands拆分；WithoutDraw/OnlyDraw两条路径均使用提交可见的数据。出现读流/GPU错误会返回错误，不隐瞒失败。
- 原有MSAA/DS inspection、缓存失效、GUI方向策略不变。没有改公共Replay API或捕获格式。

涉及源码：metal_replay.cpp/.h、metal_command_buffer.cpp/.h、metal_core.cpp、metal_device.h、metal_frame_tests.cpp。新增验证脚本scripts/verify-unity-postprocess.py。

## 验证

| 项目 | 结果 | 证据 |
| --- | --- | --- |
| 定向原生GPU回归 | 修复前2失败；修复后64断言通过 | repro-before / repro-after.console.log |
| 全Metal GPU回归 | 16 cases / 42,680 assertions通过，含间接Dispatch及GPU产生的参数、MSAA/DS | metal-tests.console.log |
| Frame94321 / Debug | 全17后处理draw非黑，13个最后写入与完整提交逐字节一致；往返/保存重载一致 | debug-frame94321.json |
| Frame248565 / Release | 同上17draw / 13参考，往返/保存重载一致 | release-frame248565.json |
| Release实际GUI | EID4579 Bloom有亮部；5789最终合成正向无条纹，主图/缩略图一致 | CUA观察，verification.json |
| 原Frame1934全draw RT/DS | 全705 draws / 1,207附件读回通过，事件往返/保存重载一致 | all-attachments.json |
| OpenGL旧捕获 | 纹理、最终blit一致、UBO反射、往返及保存重载通过 | opengl-regression.json |
| Vulkan旧捕获 | 独立OpenCapture/回放通过 | vulkan-regression.json |

各日志均在doc/logs/2026-11-05-unity-v6-*。真实帧的后处理检查点全部导出480×270 PNG；最终修复图：release-frame248565-e5789.png。

13个完整提交参考只比较该资源的最后一次绘制；另4次输出后续会被Bloom上采样重写，不拿帧末值冒充它们的中间参考。这4次仍检查非零颜色、重复回放和保存重载的逐字节一致。真实工程的亮场景使用--require-nonblack；任意黑暗场景不应把Bloom为零自动判为错误。

本轮没有新截GL/Vulkan或Unity帧，使用用户已有真实文件回放验证；未测试的全Unity版本/自定义管线/高级Metal API不能扩大为已支持。GUI binding文档检查的既有限制仍见v5，本轮未重跑该完整runner。

## 构建与进程核对偏差

构建前检查发现Unity PID42421实际映射build/macos-arm64-make-release/lib/librenderdoc.dylib，和历史“使用私有副本”的假设不同。检查脚本断言失败，但外层shell缺少set -e，随后构建仍执行；本轮未成功取得构建前旧Release二进制副本。该流程不符合既定持库检查要求，已在AGENTS补充后续必须用独立依赖步骤阻断。

事后现场核对：Unity仍为PID42421，映射inode11237206，新产物inode11247136，链接器采用新文件替换，Unity继续持有旧映射；没有关闭/重启Unity或改项目。证据loaded-before.json（备份目录）、doc/logs/2026-11-05-unity-v6-unity-library-status.json。这是本次的实测结果，不是以后覆盖持库文件的许可。

Release GUI在构建前已退出，构建后执行既有运行时部署流程并恢复独立bundle ID/profile。Debug CLI用于GPU回归；后续build-qrenderdoc目标也成功，并将本轮新库部署至Debug App，独立ID/profile已恢复；未实际启动Debug GUI，不把部署写成GUI实测。

## 追溯和回退

- 原始源码/文档：build/source-backups/unity-postprocess-v6/files/；不含可直接恢复的旧Release库副本。
- 增量patch/manifest：doc/patches/unity-postprocess-v6.patch、unity-postprocess-v6.manifest.json。
- Debug编译：repro-build2.console.log、debug-fix-build.console.log；首次测试源码宏/枚举类型编译错误保留在repro-build.console.log。
- Release编译：release-build.console.log；新库和CLI哈希、兄弟环境保护核对：verification.json。
- 保存验证副本：runtime/captures/unity/v6-validation/frame94321-saved.rdc、frame248565-saved.rdc、frame1934-saved.rdc、opengl-saved.rdc。
- 回退前先安全退出所有持相应库的GUI/Editor，检查后续改动后反向应用patch并重编译、部署；不能仅替换源文件后继续运行新二进制。

最终隔离核对：原有两环境12,095个保护文件均未变化。原Frame1934的705 draws / 1,207附件读回、事件回退和保存重载均通过，报告all-attachments.json。
