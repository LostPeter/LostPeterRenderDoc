# 内部 Metal 间接 Dispatch 与 Compute 指令调试 v1

2026-11-04（北京时间），记录编号 **2026-11-04-06**。属于 `renderdoc-1.47/` 的原生后端 v1；源码、主 Release 和独立 Debug 均在本环境。兄弟 `renderdoc-1.47-metal/` 的 GPU trace / Xcode 流程未修改。

## 已实现的功能

### 间接 Dispatch

- ObjC `dispatchThreadgroupsWithIndirectBuffer:indirectBufferOffset:threadsPerThreadgroup:` → 包装层 → 新增序列化 chunk → 原生 Metal GPU 回放；参数 Buffer 和字节偏移完整记录，捕获资源引用保留。
- 原生调用继续从 GPU Buffer 取三个 uint32 线程组数量，支持同一 encoder 中前一个 Compute 写参数、barrier 后间接执行；没有把编码时 CPU 映射内容当作执行参数。
- 加载时逐个间接事件进行 **WithoutDraw 前缀回放，再读参数**，由此得到事件列表和 Pipeline State 的实际三维尺寸。既不能在编码时读，也不能在整帧结束后读：本次用例恰好会由消费者把参数覆写成 0。
- 私有 Buffer、CPU 初始化参数、非零偏移、重复回放、RDC 持久化均测试。事件标记 `Dispatch | Indirect`；CS 页显示 indirect 方法、参数 Buffer、offset、group 数量和 threads/group，可跳转查看参数字节。
- 新 chunk 追加到原有编号之后；FrameCapture section 为 **0x5**，reader 保留 0x2/0x3/0x4/0x5 读取。旧 reader 应拒绝 0x5，而非误读。

### Compute Shader 单步

实现的是 **RenderDoc 内部的 Compute AIR 指令级调试**。从已捕获 metallib 提取经过边界校验的 AIR bitcode，或用 RDC 内保存的运行时 MSL source 生成 AIR，定位实际 kernel 及其参数元数据，再构建插桩 shader。不是外部 GPU trace，也不调用 Xcode 的帧调试器。

- 执行整个 Dispatch，保留其他线程参与 threadgroup barrier、SIMD 和资源操作；仅选定 global invocation 写入指令记录。支持直接 dispatchThreadgroups、非均匀 dispatchThreads，以及已解析尺寸的间接 Dispatch。
- 原 shader 的算术、纹理读取/写入和循环由 GPU 执行。记录 AIR 指令 ID 及数值 SSA 寄存器；CPU 将真实 GPU 记录转为 ShaderDebugTrace / ShaderDebugState，不按 shader 名称预设结果。
- 支持整数、浮点及向量的数值观察；每条记录最多 16 个 32 位字。64 位值使用两个字。指针、opaque texture handle 和尚未展开的 aggregate 不伪造数值；aggregate 的 extractvalue 结果可观察。LLVM 整数没有固有 signedness，当前以无符号数值视图表示。
- PHI 记录安排在完整 PHI 序列之后，保持合法基本块；重命名数值 SSA/基本块以免新增参数破坏编号；恢复捕获 AIR metadata 对应的版本；对未定义/poison lane 的观察使用 freeze，避免新增不合法 store。
- 单独的 trace Buffer 使用 shader 未占用的 Metal Buffer 槽；若找不到空槽则明确拒绝调试。新增完整 uint3 global ID 参数用于精确选择三维线程，也支持原 shader 只声明 uint/uint2 builtin 的情况。
- 插桩必须经过 Apple 编译器实际编译/链接后才将该 shader 标记为 debuggable。缺少 AIR/工具链、未内联的用户函数、部分复杂控制流、编译或 GPU 错误均给出具体 Debug Message，不返回伪造成功轨迹。
- 有界 trace Buffer 约 4.25 MiB，最多 65,536 条执行记录；超限明确失败，不把被截断的轨迹当作完整调试。无效 group/thread 返回无 debugger 的空 trace，遵守 ReplayController 接口约定。
- 调试先恢复事件前资源，再运行插桩 Dispatch；成功、失败和溢出后均重放原事件以恢复资源。ContinueDebug 分批返回有 before/after 的变化，支持反向还原；FreeDebugger 释放独立轨迹。

### UI 和使用方法

主 App：`/Users/jianweidou/Projects_Codex/RenderDoc/renderdoc-1.47/build/macos-arm64-make-release/bin/qrenderdoc.app`。

1. 打开 Metal RDC，展开 Compute Pass，选中具体 Dispatch。
2. Pipeline State 自动切到 Compute，输入 **Group X/Y/Z、Thread X/Y/Z**，点击 **Debug Thread**。坐标是线程组索引和组内索引；非均匀 grid 的边界线程会再做实际范围检查。
3. 在 AIR 指令列表聚焦后使用 **F10 前进、Shift+F10 后退、F9 切换断点、F5 运行**；也可使用 Execute forwards/backwards 菜单。Variable Values 显示 SSA 数值，Constants & Resources 显示所选 global ID，Callstack 显示 kernel。
4. 原 capture 缺少源码行映射时界面正确显示 Source debugging Unavailable。当前不声称 MSL 源码行级单步。

本机已有 Apple Metal compiler toolchain；程序通过 xcrun/已安装 Metal toolchain 定位，也可用 `RENDERDOC_METAL_COMPILER` 指定已安装的 `metal` 可执行文件。临时编译文件独立创建并清理，不依赖外部样例的源码路径，不下载工具链。捕获/普通回放不要求这条调试编译路径成功。

## 详细测试与证据

| 项目 | 实测结果 |
| --- | --- |
| Debug/Release | 核心、Qt、Python 均构建成功；最终日志 `2026-11-04-06-debug-build16.console.log` / `release-build5.console.log`。GL/Vulkan/Metal 保持 ON |
| GPU 集成 | **8 cases / 24,915 assertions 全通过**；`2026-11-04-133537-metal-internal-tests.log`。包含原有用例，不能全算新增 |
| GPU 生成参数 | makeArgs 写 private Buffer offset16，得到 groups 3×2×2；同 encoder barrier 后 indirect dispatch；消费者覆写参数为0；加载仍正确显示3×2×2 |
| CPU 参数/偏移 | 第二个 indirect 使用 shared Buffer offset20、groups 2×2×2；重复切换/回放检查52个uint、两个间接事件的 flags/维度/offset |
| 三维计算调试 | Group[1,1,1] Thread[2,0,0] → global[6,1,1]，线性gid42；记录循环回边、整数结果3850；所有 before/after 反向应用后寄存器集合清空；输出字节不变 |
| 非均匀 Dispatch | 原 csFill 的 grid7×5、group4×4，Group[1,1,0] Thread[2,0,0]；实际寄存器结果99和写纹理的float4与CPU预期一致；threadgroup barrier真实参与 |
| 超限/错误 | iterations20000 超过65,536条记录，返回无debugger的空trace并报告上限；输出Buffer恢复与调试前完全相同；非法group同样明确失败且可安全释放 |
| 已有 metal_012 RDC | 用旧0x4 Frame656，EID11/19/27/35，运行主Release验证脚本；步数43/43/40/40，AIR指令数56/56/66/66；GPU颜色值量化后与相应像素误差≤1，反向变化还原及调试前后纹理SHA一致；`2026-11-04-06-metal012-debug-release.json` |
| 主 GUI 单步/断点 | 重启确切主Release打开Frame656，F10观察 `%rdv7 = (1024,1024,0,0)`，Shift+F10撤销；F9断点+F5停到后续指令，观察 `%rdv11 = 1024` |
| 主 GUI 非零线程 | EID27，Group[132,134,0] Thread[5,3,0]，global[1061,1075,0]；F5到结束，`%rdv68 = (0.22320,0.21221,0.18437,1)`，与脚本核对一致 |
| 新0x5另存/再加载 | `verify-metal-indirect-debug.py` 独立进程用主Release另存为 `metal_indirect_dispatch_debug_v1_saved_api.rdc`（1,226字节），关闭并重开；两次间接事件50步轨迹、3850结果、反向还原和Buffer哈希完全一致；`2026-11-04-06-indirect-release.json` |
| 新0x5磁盘重载 | GPU测试进程退出、关闭RenderDoc后，主Release独立加载 `2026-11-04-130222-metal-offscreen-indirect-debug_capture.rdc`，No problems detected；EID12显示Indirect、3×2×2、Buffer及offset16 |
| 间接事件 GUI 调试 | 从上述EID12输入Group[1,1,1] Thread[2,0,0]，调试窗口显示global[6,1,1]，F5后 `%rdv26 = 3850`，与独立CPU参考一致 |
| 原输出/持久化回归 | metal_012的4,160个CPU参考像素、22次Draw、重复回放、API另存并重开均通过；`2026-11-04-06-metal012-{compute,draw}-release.json`。新另存文件 `metal012_indirect_debug_v1_saved_api.rdc` |
| 旧0x3回归 | Metal003旧RDC四次Draw/状态及重复哈希通过；`2026-11-04-06-metal003-legacy.json` |
| 其他后端 | Vulkan既有RDC原生回放、OpenGL32×32 PNG显示代理成功；`2026-11-04-06-{vulkan,gl}-release.console.log`。本批没有重新抓GL/Vulkan帧 |

测试中的间接捕获：`doc/captures/2026-11-04-130222-metal-offscreen-indirect-debug_capture.rdc`。这是明确数值预期的小型GPU用例，不冒称为LostPeter样例新增了间接调用。

保留所有失败阶段日志。曾发现并修复：AIR metadata 正则花括号转义、select结果类型识别、ReplayController要求失败时返回空trace而非NULL；三维用例的MSL builtin必须同为uint3、Catch诊断宏括号。这些失败没有通过降低GPU数值预期规避。GUI一次系统Open File选择器超时，采样显示NSSavePanel→getxattr，取消后恢复；使用Recent Captures或启动参数成功完成加载，不把它记为Metal GPU错误或宣称已修复系统选择器。

## 复现命令

在本环境根目录执行：

```bash
./build-renderdoc-macos.sh
./open-renderdoc.command doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc
./build-metal-gui.sh
./test-metal-internal.sh /Users/jianweidou/Projects_Test/LostPeterMetal/Bin/Assets/Shader/macosx/standard_compute_texcopy_tex2d.comp.metallib
/opt/homebrew/bin/python3.11 scripts/verify-metal-compute-debug.py doc/captures/metal_012_shadering_compute_frame656_saved_gui.rdc --report doc/logs/metal012-debug-check.json
/opt/homebrew/bin/python3.11 scripts/verify-metal-indirect-debug.py doc/captures/2026-11-04-130222-metal-offscreen-indirect-debug_capture.rdc --report doc/logs/indirect-debug-check.json
```

调试测试应在允许访问真实GPU的本机进程中运行。需要测试Debug时设置绝对路径 `RENDERDOC_BUILD_DIR=.../build/macos-arm64-metal-internal-debug`；不要链接到兄弟环境。

## 当前边界和回退

- 本批完成 Compute AIR 指令单步；**Vertex/Fragment/Mesh 调试、MSL源码行映射及局部变量、完整资源反射/访问历史、指针和aggregate展开**仍未实现。已有通用调试窗口里的采样/NaN条件运行入口本批未专项接入/验收；基本前后单步、断点和运行已验证。
- 不支持任意Metal接口全覆盖。间接绘制/IndirectCommandBuffer、argument buffer/函数表/ray tracing、异步pipeline、复杂跨队列同步和全部SDK组合仍在原边界内。测试使用有明确barrier的Serial encoder，不能推断并发数据竞争有确定结果。
- AIR插桩为当前编译器可处理的kernel子集；不支持的调用/控制流或编译失败按shader禁用debuggable并给原因。源码库compile options的完整序列化是既有未完成项。default library回放也保留捕获二进制供AIR调试；真实App bundle的default-library捕获流程本批未专项验收。
- 加载含多个间接事件的帧需要逐事件前缀回放解析，正确性优先，加载耗时随事件数增加；后续可增加GPU参数快照优化。
- 改前镜像：`build/source-backups/metal-dispatch-debug-v1/files/` 和manifest。源码/环境补丁：`doc/patches/macos-metal-dispatch-debug-v1.patch`、`macos-metal-dispatch-debug-v1-environment.patch`，分别在内层源码根/环境根反向dry-run核验；回退前审查后续修改并重新编译，不能覆盖兄弟环境。
- 分析与源码修改总记录：`renderdoc.md`、`renderdoc_v1.md` 的2026-11-04-06；构建哈希、变更清单、UI观察记录、隔离扫描位于同编号日志。

最终复核：debug-build16/release-build5后再跑8cases/24,915断言、独立0x5间接RDC调试及metal_012指令调试全部成功（final-checks.json）。最终主App已重新加载Frame656，停在EID27的Compute页，Debug Thread可用。
