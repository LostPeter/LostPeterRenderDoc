# Unity v9：Metal Shader 查看与 VS / FS 指令调试

日期：2026-11-05（北京时间）。仅修改 `renderdoc-1.47-unity/`，不回写原环境或 GPU trace 环境。捕获格式仍为 0x6，已有 Unity 帧可以直接重开。

## 已实现

- Metal Pipeline State 的 Vertex Function / Fragment Function / Compute 页面均增加 **View Shader** 按钮；Function 行也进入通用 Shader Viewer。
- FS 增加 ShaderReflection，PipeState 返回 VS / FS / CS 的反射。VS 保留 v8 的输入/输出签名和 Mesh Viewer 布局。
- 没有源码的离线 metallib 显示 **Metal AIR** 汇编。这是 Apple AIR / LLVM 指令文本，不是 AGX 硬件 ISA。
- 捕获中保存了运行时 MSL，或编译库附带可提取的调试源码时，显示真实 MSL 文件。支持 AIR 中 `llvm_utils.sources` 及链接器分离出的 SARC / bzip2 / tar 源码记录；不反编译生成“原始 MSL”，也不依赖原开发机的源码绝对路径仍然存在。
- 新增 MSL ShaderEncoding，Shader Viewer 使用 C++ 词法显示 Metal 源码。缺少源码时不会伪造源码文件。
- **Debug Vertex / Debug Pixel** 接入通用 Shader Viewer。既有 Mesh Viewer 的顶点调试和 Texture Viewer 的像素调试入口也调用同一后端。
- 图形调试使用实际 GPU AIR 插桩；只在选中 draw 上临时替换 pipeline，保留原始索引、实例、资源绑定、附件和光栅状态，其余 lane 继续执行。GPU 轨迹转为通用 ShaderDebugState，支持单步、反向单步、寄存器查看及现有断点机制；存在行号映射时可在 MSL / AIR 间切换。
- 处理函数常量特化、返回结构体、PHI、隐式入口块、多入口库、half/vector 数值和元数据字符串。新增 trace buffer 选择未占用的 Metal buffer slot；VS 另检查顶点布局冲突。
- 每次图形调试读回后，禁用临时覆盖并执行原始完整回放，恢复应用 buffer / texture / RT / DS，再返回正常分析。Compute 继续使用原有线程追踪，并补齐函数常量创建路径。

## 使用入口

日常 Release App：

```text
/Users/jianweidou/Projects_Codex/RenderDoc/renderdoc-1.47-unity/build/macos-arm64-make-release/bin/qrenderdoc.app
```

打开旧捕获，选中真正的 drawcall，进入 **Pipeline State → VS / FS → View Shader**。捕获末尾等非 draw 事件可能仍显示绑定 Shader，但 Debug 按钮会禁用。

- VS：面板的 Vertex 是本次 draw 内的顶点/索引序号，Instance 从 0 开始；索引 draw 会读取对应索引并应用 baseVertex，后端保留 baseInstance。也可在 Mesh Viewer 表格选择顶点后调试。
- FS：输入 Metal 原生附件坐标 X/Y，点击 Debug Pixel；也可从 Texture Viewer 拾取像素后调试。当前面板默认 sample 0；API / Texture Viewer 能传入 sample。
- 调试窗口：F10 单步、Shift+F10 反向单步，Variable Values 查看 AIR 寄存器；Debug in Assembly / Debug in Source 切换视图。没有可用源码行号时使用 AIR。
- 第一次查看/调试 Shader 需要本机 Apple Metal 编译工具链解析/插桩 AIR，可能有编译等待；解析结果按 Shader 缓存。

运行时已捕获 MSL 的情况，即使原程序没有额外内嵌源码包，也能直接查看该源码。为运行时源码创建行号的追踪编译使用 `-O1 -gline-tables-only -frecord-sources`；离线二进制则保留其原 AIR。现有 newLibraryWithSource 对部分 CompileOptions 的序列化仍不完整，不能扩大为任意宏/编译选项已等价验证。

## 验证结果

实际捕获：`runtime/captures/unity/f3abb8b704e7/20261105-102911-976628000/capture_frame568241.rdc`（Unity 2022.3 / URP 14 / test_grass）。

| 事件 | 阶段 / 内容 | GPU 轨迹状态数 | 寄存器变化数 |
| --- | --- | ---: | ---: |
| 3625 | VS，地形 / 实例绘制 | 152 | 116 |
| 4742 | VS，普通 Mesh | 384 | 328 |
| 6994 | VS，Bloom 全屏三角形 | 27 | 22 |
| 6994 | FS，Bloom | 45 | 36 |
| 8204 | VS，最终合成 | 27 | 22 |
| 8204 | FS，最终合成 | 207 | 183 |

Debug / Release 的以上轨迹路径完全一致。每次调试前后逐附件 RT/DS 原生字节哈希一致；反向事件切换、保存为新 RDC 后重新加载，再次追踪路径一致。

- 标准配置完整 Metal 回归：**20 个用例、43,403 条断言通过**。日志 `doc/logs/2026-11-05-unity-v9-metal-tests2.log`。
- 无源码 / 带嵌入 MSL 的离线库：1 个用例、30 条断言，覆盖 VS / FS、完整源码内容、AIR、可调试性、源码行号；日志 `...v9-source-tests2.log`。
- 索引 / 非索引、16 / 32 位索引、实例、VS / FS 调试、恢复和 Mesh 点线图像：676 条断言；带 Metal Validation 的最终独立测试见 `...v9-gpu-final.log`。
- Release GL：原纹理输出、UBO / Shader 反射及重复回放通过，见 `...v9-opengl.json`。
- Release Vulkan：3 个 draw 的 VS / FS 反射、汇编、RT 数据和重复回放通过；最终 RT 哈希与 v8 一致，见 `...v9-vulkan.json`。
- Release Mesh：EID3625 / 4742 / 6994 / 8204 的 VS In / VS Out 点线图像和重复回放通过，见 `...v9-mesh.json`。
- Release 后处理：17 个 draw，13 个完整提交参考比对、非黑检查和重复回放通过，见 `...v9-postprocess.json`。
- 汇总：`doc/logs/2026-11-05-unity-v9-verification.json`。实际 Debug / Release 结果分别为 `...v9-actual-debug3.json` / `...v9-actual-release.json`。

## Qt 界面人工操作验收

通过 CUA 对真实窗口操作，不以脚本成功代替 Qt 验收：

1. 日常 Release 成功载入实际 capture_frame568241.rdc；无捕获加载错误。
2. Debug App：VS 的 View Shader 打开 input.metal，画面可见 `#include <metal_stdlib>`、顶点输入/输出与真实 xlatMtlMain 源码。
3. EID8365：Debug Vertex 打开特化 VS 的调试窗口；F10 后 Variable Values 从 `%rdv4` 扩展到 `%rdv6/%rdv7/%rdv9`，可见 0/1 向量；Shift+F10 撤销 `%rdv9`，恢复上一状态。
4. Find Event 输入6994后，在 Fragment Function 页面可见 View Fragment Shader / Debug Pixel。
5. EID6994：Debug Pixel 的实际输入为 `[0,0]`（CUA 对 QSpinBox 的 setValue 没有改变数值，未把它记成中心像素）；成功打开 Bloom FS。切到 AIR，F10 后出现 `%rdv7=0`、`%rdv8=true`；Shift+F10 移除 `%rdv8`，当前指令高亮退回。
6. AIR 与 MSL 标签均存在。中心像素、更多 shader 与保存重载由上述实际 GPU 脚本另行覆盖。

Debug App 首次启动的 Analytics 弹窗曾被自动审批拦截；用户明确授权后已选择“不收集或提交统计”。该偏好仅作用于 Debug profile。早期 Release 原生文件选择框的自动化连接超时，改用启动时传入捕获绝对路径后载入成功。

## 仍有边界

- 当前是 **GPU AIR 轨迹调试**。源码行号允许源码视图单步，但没有完整 MSL 局部变量 / 结构体 / 指针符号解释、跨非内联函数调用栈等 Xcode 级调试能力；High-level Variables 可能为空，应看 Variable Values。断点复用现有 Shader Viewer，未独立人工覆盖所有断点操作。
- 没有源码记录的 metallib，即使只含行号也无法凭空恢复 MSL，回退 AIR；Apple 工具链不兼容、AIR 不可提取时有明确诊断。
- 不支持的 AIR switch / invoke / 非内联用户函数等会拒绝插桩并给出原因。指针和不支持的聚合寄存器只有指令步骤，不伪造数值。轨迹上限65,536条。
- FS 默认选择指定像素/sample 第一个成功取得追踪权的执行实例；可以通过 DebugPixelInputs 指定 primitive。多个重叠片元的默认结果不等于已实现“最后可见贡献者”识别或 Pixel History。被裁剪/无覆盖等 invocation 会返回无轨迹诊断。
- 向 FS 添加 sample_id 会使用指定 sample 的执行视图；多采样、helper lane / discard / early-depth 等所有组合尚未逐一验收。非零分层视图、vertex amplification、tessellation / mesh 等高级管线未实现。
- 原 Unity 保存帧在全局 `MTL_DEBUG_LAYER=1` 下会触发现有 Deferred StoreAction 断言（初始化已知 StoreAction 后又设置 store），发生在常规回放；本次未改动该附件路径。标准模式的原帧回放 / GPU 调试通过，独立图形追踪用例的 Metal Validation 通过。日志 `...v9-actual-debug1.log`、`...v9-metal-tests1.log` 保留失败证据，不将全帧 Validation 写成通过。

## 构建、部署与回退

- 活跃 Release 构建仍为 `build/macos-arm64-mesh-release/`，Debug 为 `build/macos-arm64-metal-internal-debug/`；两者的 GUI / Python / SDK 已一起重建，增加 MSL 枚举和 PipeState 成员后不能混用旧 GUI。
- 日常 App 的程序和 Contents/lib 均部署 v9；核心 SHA256 `a1079da78be8800aa005be3884bc96983099bab08ff57bbdb03ab65379a2dda9`。部署指纹见 `...v9-gui-deployment.json`。
- Unity PID42421 持有的旧 `build/macos-arm64-make-release/lib/librenderdoc.dylib` 未重链、未替换，文件 SHA256 仍为 `486abef79018454cf3bb9cc58854a7aa53d1d5e43a4d3297c5697b101bafdd0b`。App 内库与该文件不同；已有帧无需重启 Unity 即可用新 replay 查看/调试。
- CLI / Python 要设置 `RENDERDOC_BUILD_DIR="$PWD/build/macos-arm64-mesh-release"`，不要误用保留的旧 make-release/lib。
- 原文件备份 `build/source-backups/unity-shader-debug-v9/files/`；旧日常 App 完整备份 `build/source-backups/unity-shader-debug-v9/qrenderdoc-v8.app`。
- 补丁及哈希清单：`doc/patches/unity-shader-debug-v9.patch`、`unity-shader-debug-v9.manifest.json`；保留所有失败/成功日志。回退或更新前仍须检查实际持库进程。没有生成新 DMG。

实际回归命令示例：

```sh
RENDERDOC_BUILD_DIR="$PWD/build/macos-arm64-mesh-release" \
/opt/homebrew/opt/python@3.11/bin/python3.11 scripts/verify-unity-shaders.py \
  runtime/captures/unity/f3abb8b704e7/20261105-102911-976628000/capture_frame568241.rdc \
  --report doc/logs/shader-check.json
```
