# RenderDoc Native Metal：Unity Editor 接入

面向本机 Unity 2022.3.62f1 arm64 与 RenderDoc Unity 开发版。菜单：`Tools > RenderDoc Metal`。

1. 首次接入选择 `Restart Editor and capture one frame`。捕获层需要在 Metal 设备创建前加载，Editor 会检查并保存/询问未保存场景，然后重启并请求一帧。Play Mode 中应先退出 Play Mode。
2. 后续打开 `Capture Window`，点击 `Capture next Metal frame`；完成后可以 `Open capture in RenderDoc Unity`。捕获期间不会重复排队。
3. 捕获、配置和日志在所选 RenderDoc 环境的 `runtime/` 中；每次启动使用独立捕获子目录。工程专用路径在 `ProjectSettings/RenderDocUnity.json`。
4. 可以从 RenderDoc 环境运行 `./open-unity-metal.command --project /absolute/UnityProject --capture-on-start`。工程已打开时请用菜单重启；启动器不会强制结束现有 Editor。

本包属于正在开发的原生 Metal 后端，支持范围以 RenderDoc 环境中的 `doc/renderdoc_unity_v2.md` 实测记录为准。API 已加载不等于所有 Metal 功能均已实现。卸载接入时移除本嵌入包和专用设置，正常重启 Editor 即可；工程渲染设置无需改动。
