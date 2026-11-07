# RenderDoc Unity 独立环境

本目录于 2026-11-04 从 `renderdoc-1.47/` 完整复制，作为后续 Unity 工作的独立版本；v1 保留 GL/Vulkan 及内部原生 Metal 功能；v2 已接入本机 Unity 2022.3.62f1 Metal Editor，并验证 test_grass 的真实帧捕获、独立回放与保存重载。

- 源码：`renderdoc-1.47/`
- Release：`build/macos-arm64-make-release/bin/qrenderdoc.app`，RenderDoc Unity
- Debug：`build/macos-arm64-metal-internal-debug/bin/qrenderdoc.app`，RenderDoc Unity Native Metal
- 配置/缓存/捕获：本环境 `runtime/`，Debug 使用自己的 build/runtime
- 原环境历史副本：`build/archive/from-original-20261104/`，其中旧 CMakeCache 和 App 不作为当前入口
- 安装包：`install/`；打包器已使用 Unity 独立名称/ID，历史原版 DMG 保存在上述归档中

```sh
./build-renderdoc-macos.sh
./open-renderdoc.command
./run-renderdoc.command --print-environment
./build-metal-gui.sh
./open-metal-internal.command
```

分离来源、验证与边界见 `doc/renderdoc_unity_v1.md`；日常分析/修改仍写 `doc/renderdoc.md` 和 `doc/renderdoc_v1.md`。两个兄弟环境继续独立，后续不自动合并。

## Unity Metal 使用

实际工程 `/Users/jianweidou/Projects_UnitySamples/Demo_Grass/test_grass` 已安装 Editor 包。菜单 `Tools > RenderDoc Metal > Capture Window`；正常重开 Unity 后应先 `Restart Editor and capture one frame`，随后可直接 `Capture next Metal frame`。不能在 Metal 设备创建后热加载。Play Mode 中先退出再重启。

```sh
./open-unity-metal.command --project /Users/jianweidou/Projects_UnitySamples/Demo_Grass/test_grass --capture-on-start
./open-renderdoc.command doc/captures/2026-11-04-unity-v2-real-grass-saved.rdc
```

命令行启动前须关闭该工程现有 Editor，或通过包菜单安全重启。完整安装、使用、回滚、测试证据和限制见 [Unity v2](doc/renderdoc_unity_v2.md)。这是实验后端，对其他 Unity/Metal 工程需继续验证。
