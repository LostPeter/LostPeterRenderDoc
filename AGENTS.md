# RenderDoc 独立环境工作规则

## 目录与任务路由

- 工作区现在有三套独立开发环境，禁止将一边的源码、build、CMakeCache、二进制或运行配置链接到另一边。
- `renderdoc-1.47/`：GL/Vulkan 等原始功能及 RenderDoc 内部原生 Metal 捕获、分析、回放的开发环境；源码在 `renderdoc-1.47/renderdoc-1.47/`，构建在其环境根目录的 `build/`。
- `renderdoc-1.47-metal/`：Metal GPU trace 采集及 Xcode/Instruments 外部分析流程的开发环境；源码在 `renderdoc-1.47-metal/renderdoc-1.47/`，构建在其环境根目录的 `build/`。
- `renderdoc-1.47-unity/`：按用户 2026-11-04 要求从 `renderdoc-1.47/` 完整切出的 Unity 独立开发版本；源码在 `renderdoc-1.47-unity/renderdoc-1.47/`，build、runtime、doc、install 归本环境。Unity 后续工作在此进行，未经明确要求不回写兄弟环境。分离不等于 Unity 专用功能已验收。
- 开始任务先阅读目标环境的 `AGENTS.md`、当前开发文档与版本记录。RenderDoc 内部 Metal 回放任务放在 `renderdoc-1.47/`；GPU trace 与 Xcode/Instruments 分析流程任务放在 `renderdoc-1.47-metal/`。按任务职责只修改对应环境，共同修复只有用户明确要求同步时才跨环境合并。
- 各环境均采用 RenderDoc 1.47 源码基线，不自行升级。原始 ZIP 保存在原环境的 `archives/renderdoc-1.47.zip`。

## 记录要求

- 原环境每次分析追加其 `doc/renderdoc.md`；源码/构建脚本修改追加其 `doc/renderdoc_v1.md`。
- Unity 环境同样维护自己的 `doc/renderdoc.md` 和 `doc/renderdoc_v1.md`；独立里程碑从 `doc/renderdoc_unity_v1.md` 开始，索引 `doc/renderdoc_unity_versions.md`，不混用兄弟环境的后续记录。
- Metal 环境每次分析追加其 `doc/renderdoc_metal.md`；源码/构建脚本修改记入当前 `doc/renderdoc_metal_vN.md`，并维护 `doc/renderdoc_metal_versions.md`。GPU trace 环境独立从 v1 开始。
- 内部 Metal 后端的分析与源码修改写入 `renderdoc-1.47/doc/`；GPU trace / 外部分析流程的记录写入 `renderdoc-1.47-metal/doc/`。目录名含 metal 不代表该目录承接所有 Metal 任务。
- 中文沟通和记录，日期使用北京时间；区分静态分析、编译、捕获、回放和 UI 验证。未执行的项目不得写成通过。
- 保留历史、原文件备份、补丁和日志；无 Git 元数据时不得假定可 Git 回滚。迁移前历史中的旧绝对路径以各环境迁移说明为准。

## 构建与运行

- 在选定环境根目录运行 `./build-renderdoc-macos.sh` 与 `./open-renderdoc.command`；各环境脚本各自完整，不引用兄弟目录。
- 使用源码外 CMake 构建，Qt5、Python3.11、Homebrew Metal/Vulkan 依赖须与 arm64 架构一致；沿用已校验的本地 SWIG ZIP，避免把系统 SWIG 当等价替代。
- 移动后的旧 build 缓存仅归档，不继续编译，不手工批量改 CMakeCache 的绝对路径；活跃 build 必须在新位置重新配置。
- 启动器和分析脚本设置每环境独立的 runtime/config、runtime/tmp、runtime/share 及 Vulkan 隐式层 manifest。不得通过重写共享的用户级 manifest 来切换两套环境。
- 环境 `environment.json` 标识 UI 名称和 bundle ID；Python 和命令行也应通过本环境辅助脚本启动，避免读取全局配置或错误的 dylib。
- 修改后验证目标功能及相关 GL/Vulkan 回归；不要修改第三方源或禁用功能来掩盖错误。
- Metal GPU trace → Xcode/Instruments 外部分析流程与 RenderDoc 内部原生 Metal 回放是不同能力，分别由上述两个环境承担。当前实测成功的是 Xcode Metal GPU Capture/Replay；Instruments 对现有捕获的分析或所需单独采集流程须另行验证，不得把 Xcode GPU 回放写成 Instruments 已验证。

## 当前职责优先级

2026-11-03 用户明确修订分工：`renderdoc-1.47/` 实现 RenderDoc 内部 Metal 回放；`renderdoc-1.47-metal/` 负责 GPU trace 与 Xcode/Instruments 外部分析。该规则取代此前“所有后续 Metal 开发只在 renderdoc-1.47-metal”及“原环境不得开发 Metal 后端”的安排。历史记录保留，但不得继续按旧分工执行。
