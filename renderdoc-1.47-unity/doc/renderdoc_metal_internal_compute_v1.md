# 内部原生 Metal Compute v1

2026-11-04（北京时间），属于原生后端 v1；环境为 `renderdoc-1.47/`，源码在内层 `renderdoc-1.47/`。主产物为 `build/macos-arm64-make-release/bin/qrenderdoc.app`，GL/Vulkan/Metal均ON。独立Debug为 `build/macos-arm64-metal-internal-debug/`，兄弟GPU trace环境未修改。


**后续更新（2026-11-04-06）**：已新增间接Dispatch及Compute AIR指令调试，section当前0x5，reader兼容0x2～0x5；8cases/24,915断言通过。详见[间接调度与调试 v1](renderdoc_metal_internal_dispatch_debug_v1.md)。本文05记录的0x4及“间接/单步未完成”描述保留为当时历史范围。
## 问题、实现及范围

指定 `/Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS/metal_012_shadering_d.app` 的原始错误已复现并保留：`Metal ObjCBridgeMTLDevice newComputePipelineStateWithFunction:error: not hooked`。程序在初始化计算管线时由原先未实现的桥接主动报Fatal，尚未进入可捕获帧。样例使用两类纹理复制compute shader，每帧有4次Dispatch，后接22次Draw。

本批实现：

- 同步 `newComputePipelineState` 的function、options/reflection和descriptor入口，统一保存ComputePipelineDescriptor/函数依赖；由捕获内容重建原生MTLComputePipelineState。
- `computeCommandEncoder` 普通、dispatch type、descriptor三种创建入口，记录pass dispatch type、命令编码器ID和所属command buffer；回放、提前结束encoder/提交、临时对象生命周期与其他Metal对象一致。
- 单槽及数组Buffer/Texture/Sampler绑定；Buffer offset、inline bytes替换、sampler LOD clamp、threadgroup memory长度；两种直接调用 `dispatchThreadgroups`、`dispatchThreads` 与scope memory barrier。数组调用规范化为单槽命令，不丢资源引用。
- 真实GPU Dispatch回放，Event Browser的Dispatch事件、grid/threads维度和Compute Pass分组；WithoutDraw不提前执行所选Dispatch。切换Compute/Render encoder重置状态。
- 平台无关MetalPipe::State增加计算状态；公用PipeState能查Compute pipeline/函数，描述符查询可见Compute纹理/读写能力及Sampler。ShaderReadWrite纹理描述标记保留；没有把descriptor usage等同完整shader访问反射。
- Pipeline State的独立Compute页：函数/资源跳转，Dispatch方式、grid、threads/group、dispatch type、执行宽度/最大线程、静态/动态线程组内存、Buffer/inline bytes、纹理、采样器。选择Dispatch自动定位CS，选择Draw恢复图形页；沿用Vulkan/GL同类控件和主题。
- 所有可变Buffer参与帧初态准备，修复Shared Buffer只依赖创建chunk和提交时CPU差异记录而使首次Dispatch常量归零的问题。

捕获section升级 **0x4**，新reader保留0x2/0x3旧帧读取；旧二进制应明确拒绝新版本。未实现的GPU命令仍显式报错，没有以透传绕过记录伪装支持。ObjC协议方法已补齐，实现或明确unsupported，不关闭Debug的严格协议检查。

## 详细验收

| 测试 | 实测结果与证据 |
| --- | --- |
| 启动旧版本复现 | 初始化Compute Pipeline Fatal；`2026-11-04-05-metal012-before.*` |
| 主Release新版本自动捕获 | Frame3、58,090,043字节，之后关闭样例独立回放成功；此帧早于Shared Buffer修正，保留为阶段性证据 |
| 最终主GUI启动/截帧 | PID20630，API=Metal (Active)，Capture可点击；点击收到Frame656、65,833,169字节 |
| GUI Save Capture | Cmd-S打开Save Capture As，保存为 `doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc`；文件存在且标题更新 |
| GUI Load Capture | 关闭本次测试样例，再关闭RenderDoc，重启确切主Release App读取上述磁盘文件；loaded/No problems detected；Compute页显示computeMain、128×128×1、8×8×1、执行宽度32、最大线程1024及实际资源 |
| 计算输出正确性 | Frame656的EID11/19（2D）及27/35（数组）各选1,040点，共4,160点；CPU按捕获的64字节常量、source mip/layer、offset/四象限、sRGB读入/写出规则计算参考；2D最大通道误差0，4层数组最大误差1/255，允许上限2/255；`2026-11-04-05-metal012-compute-final.json` |
| Compute重复回放 | 先访问末Draw再回到各Dispatch，所有输出SHA-256相同，且公用Compute pipeline/函数、RW descriptor可查询 |
| 原生RDC另存/重新打开 | ICaptureFile.Convert保存为 `metal_012_shadering_compute_frame656_saved_api.rdc`（39,234,235字节，重新压缩所以文件大小不同），关闭controller/file后新建再打开；4次Dispatch输出哈希与GUI保存帧相同 |
| 绘制回放 | 22次Draw逐事件图像readback、管线绑定/参数检查通过，回到早期再回末Draw哈希一致；`2026-11-04-05-metal012-draw-final.{json,png,native.log}` |
| 真实GPU集成 | **7 cases / 24,396 assertions全通过**（含原有6个用例）；日志 `2026-11-04-115859-metal-internal-tests.log` |
| 已有功能回归 | Metal003旧0x3帧的4个Draw/重复哈希通过；Vulkan已有RDC打开/原生回放通过；OpenGL 32×32 PNG显示代理通过；`2026-11-04-05-{metal,vulkan,gl}-release.*`。未在本批重新抓取GL/Vulkan应用 |
| 编译 | Release和Debug核心、Qt、Python均成功；最终UI日志 `2026-11-04-05-compute-build6.console.log`、`compute-debug-build5.console.log`。保留Qt SDK和重复libc++等既有提示 |

新增GPU集成用例由生产桥接创建计算shader、两种pipeline和三种encoder，捕获两次Dispatch至RDC并打开回放：第一种128线程覆盖8×8、第二种非整线程组grid7×5，使用64字节动态threadgroup memory及barrier；Buffer slot从对象切为4字节inline，另一个Buffer偏移16字节。三轮回放逐像素检查RGBA和68个uint的准确字节、公共/专属状态、首个pass前空状态。首次失败为Shared常量读成0，保留日志 `compute-gpu-tests1.console.log`；修正初态机制后保持相同固定预期，最终全通过，未降低断言或跳过用例。

## 复现

在本环境根目录执行：

```bash
./build-renderdoc-macos.sh
./open-renderdoc.command doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc
./build-metal-gui.sh
./test-metal-internal.sh /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/Assets/Shader/macosx/notrans_pos2_color4_tex2.vert.metallib
/opt/homebrew/bin/python3.11 scripts/verify-metal-compute.py doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc --report doc/logs/metal012-compute-check.json
/opt/homebrew/bin/python3.11 scripts/verify-metal-replay.py doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc --report doc/logs/metal012-draw-check.json
```

`verify-metal-compute.py` 还可加 `--save-as <新的.rdc路径>` 测试原生另存/重新打开，拒绝覆盖已有文件。GUI启动新捕获时Executable选择指定app，Working Directory设为 `/Users/jianweidou/Projects_Test/LostPeterMetal/Bin/MacOS`，等Metal Active后Capture。Save Capture使用主菜单/快捷键Cmd-S；重新打开磁盘RDC后展开Compute Pass选择Dispatch，CS页自动切换；切到后续Draw即可查看图形阶段和最终输出。

## 边界与回退

本批验收为本机、指定样例及已实现直接Compute接口子集；异步pipeline创建、间接Dispatch、argument buffer/函数表/ray tracing、GPU shader单步调试和完整反射、跨队列fence/event、完整Compute资源Usage/hazard时序仍未实现。显示执行限制和绑定不等于支持所有Metal计算API；shader源库compile options扩展及全部SDK/GPU组合未验收。仅使用MTLDispatchTypeSerial进行实际GPU验证，Concurrent参数已序列化/创建但并发同步语义需单独测试。

改前镜像 `build/source-backups/metal-compute-v1/{files,environment}/`；源码补丁 `doc/patches/macos-metal-compute-v1.patch` 在内层源码根反向dry-run，环境补丁 `macos-metal-compute-v1-environment.patch` 在环境根反向dry-run。两份通过后也须核查后续改动再回退，并重编译本环境；不得用兄弟目录或旧ZIP覆盖。源码分析/修改总记录见renderdoc.md、renderdoc_v1.md的2026-11-04-05。

最终隔离扫描：兄弟目录仅 `build/macos-arm64-make-release/bin/.DS_Store` 的Finder元数据时间更新；排除此元数据后，源码、构建二进制、脚本和文档新增修改数为0。本任务未写入或清理该元数据文件。
