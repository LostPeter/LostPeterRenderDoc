# LostPeterRenderDoc
LostPeter's RenderDoc customized version !

# RenderDoc 1.47 独立开发环境

| 环境 | 用途 | 源码 | 构建 |
| --- | --- | --- | --- |
| `renderdoc-1.47/` | GL/Vulkan 及 RenderDoc 内部原生 Metal 捕获、分析与回放 | `renderdoc-1.47/renderdoc-1.47/` | `renderdoc-1.47/build/` |
| `renderdoc-1.47-metal/` | Metal GPU trace 采集与 Xcode/Instruments 外部分析 | `renderdoc-1.47-metal/renderdoc-1.47/` | `renderdoc-1.47-metal/build/` |
| `renderdoc-1.47-unity/` | 从原生环境完整切出的 Unity 独立开发版本 | `renderdoc-1.47-unity/renderdoc-1.47/` | `renderdoc-1.47-unity/build/` |

分别进入选定环境运行：

```sh
./build-renderdoc-macos.sh
./open-renderdoc.command
./run-renderdoc.command --print-environment
```

三套源码、build、App 标识、运行配置、临时目录、Vulkan 私有层和文档均独立。Homebrew/Xcode/SDK 是共同的系统只读工具依赖；不跨环境链接可写文件，不自动同步后续修改。

原环境当前已有内部 Metal 捕获/回放及 Compute/AIR 指令调试子集，具体边界见其文档；外部 GPU trace 环境已验证 Xcode GPU Capture/Replay，Instruments 流程仍需单独验证。Unity 环境完整继承分离时的原生功能，但本次分离不宣称新增 Unity Editor/Player 专用支持。

- 原环境说明与记录：`renderdoc-1.47/README.local.md`、`renderdoc-1.47/doc/renderdoc.md`
- GPU trace 说明与版本：`renderdoc-1.47-metal/README.md`、`renderdoc-1.47-metal/doc/renderdoc_metal_versions.md`
- Unity 说明与独立 v1：`renderdoc-1.47-unity/README.local.md`、`renderdoc-1.47-unity/doc/renderdoc_unity_v1.md`

复制或迁移的旧 CMakeCache 只归档，不能直接续编；活跃 build 应在各自路径重新配置。


### <各种定制工具> LostPeterRenderDoc，MacOS系统下定制的RenderDoc工具集
https://zhuanlan.zhihu.com/p/592157267

![image](https://github.com/LostPeter/LostPeterRenderDoc/blob/main/Images/renderdoc-1.47-xcode.png)
![image](https://github.com/LostPeter/LostPeterRenderDoc/blob/main/Images/renderdoc-1.47-metal-OpenGL.png)
![image](https://github.com/LostPeter/LostPeterRenderDoc/blob/main/Images/renderdoc-1.47-metal-Vulkan.png)
![image](https://github.com/LostPeter/LostPeterRenderDoc/blob/main/Images/renderdoc-1.47-metal-Metal.png)
![image](https://github.com/LostPeter/LostPeterRenderDoc/blob/main/Images/renderdoc-1.47-unity.png)