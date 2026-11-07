# Unity v11：管线纹理缩略图与资源预览

日期：2026-11-05（北京时间）。基于已验收 v9 回放 SDK，仅更新 Qt GUI；不是 v10 MSL 符号功能的完成版本。

## 功能与使用

- Metal VS/FS/CS 的纹理行接入 GL/Vulkan 共用的悬停缩略图路由。
- 单击纹理名称/资源链接，Resource Inspector 直接显示实际纹理图片，列出 Type、尺寸、Format、mip/layer/sample 数。
- Mip 列表含每级尺寸；Array slice、Cube编号/+X/-X/+Y/-Y/+Z/-Z、3D Depth slice 按类型生成。3D换mip后夹紧深度slice，MSAA可选Average或单独Sample。
- View Contents 或管线 Go/双击行打开完整 Texture Viewer 的固定资源页；其中可放大、选mip/slice、通道与保存纹理。Texture Buffer打开原始Buffer Viewer。
- 小图固定180逻辑像素高，离屏640×180 RGB输出保持纵横比；Flip Y只改变当前预览。没有改普通纹理/RT的底层行顺序和既有Unity方向策略；新资源预览默认Flip Y关闭，必要时可手动勾选。
- 切换draw/dispatch会按当前事件重新取图；切资源清旧图、只接收最新请求结果，重复请求可合并。资源列表、创建参数和Usage仍可使用。

## 验证

Release GUI编译通过。构建日志：`logs/2026-11-05-unity-v11-build-release.log`。qmake post-link尝试在既存Homebrew插件软链接内建links时提示Operation not permitted；编译/链接返回成功，私有App既有qtplugins有效，未修改Homebrew。

| 捕获 | 事件 | 资源/子资源 | 结果 |
| --- | --- | --- | --- |
| 实际 test_grass capture_frame285.rdc | 4991 | 15 / 23 | 原始数据、预览读回、重复显示一致 |
| metal_012_shadering_compute_frame3.rdc | 11 | 2 / 2 | CS绑定纹理预览读回一致 |
| unity_v1_opengl_003_texture.rdc | 25 | 5 / 7 | GL回归通过 |
| vulkan_003_texture_d_isolated_frame9.rdc | 21 | 6 / 7 | Vulkan回归通过 |

报告：`logs/2026-11-05-unity-v11-textures-{unity,compute,gl,vulkan}.json`。

实际Qt界面验收：

1. Unity天空盒Texture2801，类型Cube/BC1_SRGB/6 faces；+X云层与+Y天空图像不同，切换立即刷新。
2. Texture2692，BC3_SRGB，11级mip从1024×1024至1×1；mip4显示64×64花卉图案。
3. View Contents打开完整Texture Viewer并显示Cube图像及Slice/Face选择。
4. 关闭Unity帧后加载metal_012_shadering_compute_frame656_saved_api.rdc，EID11自动进入Compute；点击CS Texture156链接显示512×512棋盘纹理。未发生预览output悬挂/关闭崩溃。

悬停弹窗可见验收未完成：当前CUA API无纯move/hover，点击/拖动会收起tooltip，不能把路由修复和读回测试记为弹窗截图已通过。多array、3D、MSAA sample控件本轮未逐项GUI验收；remote replay预览暂不开放。未重新捕获Unity帧，本轮使用已有.rdc。

## 发布与隔离

- 默认App路径：`build/macos-arm64-make-release/bin/qrenderdoc.app`（GUI更新至v11，SDK仍为v9）。
- 独立验收App：`build/macos-arm64-make-release/bin/qrenderdoc-textures-v11.app`。
- 正在运行的旧日常App保留完整目录到`build/source-backups/unity-texture-preview-v11/qrenderdoc-v9-live.app`，目录切换不重写已加载inode；旧窗口仍运行旧GUI，重开默认App才是v11。Unity加载的`make-release/lib/librenderdoc.dylib`保持原文件，不重链。
- GUI构建来源是`build/macos-arm64-mesh-release/qrenderdoc/Makefile`直接make，避免CMake自动重建源码树中的v10原生半成品。公共API/SDK ABI未改。
- SDK SHA256：`a1079da78be8800aa005be3884bc96983099bab08ff57bbdb03ab65379a2dda9`。
- 源码备份manifest、发布SHA256、补丁及反向dry-run见同名v11日志和backup目录。兄弟两套环境未改。


发布后复核：旧用户GUI PID55714仍映射备份目录中原exe inode11286365/SDK inode11286377；Unity PID55642仍映射原build/lib inode11247136。最终v11验收App再次加载frame285，Texture2692的mip0花卉图像和11级列表可见。发布签名普通`codesign --verify --deep`通过；strict模式因开发App既存的绝对Homebrew qtplugins软链接拒绝，不视为可直接分发的独立DMG验收。
