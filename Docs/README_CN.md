# XJEngine 开发文档

[English](README.md) | **简体中文**

第一次运行项目，请先按[中文 README](../README_CN.md#快速开始) 配置 Windows 构建环境。这里从具体问题出发，说明编辑器如何保存数据、运行场景和释放资源。

| 想查的问题 | 从哪里读 | 可以动手验证的例子 |
| --- | --- | --- |
| 保存了场景，为什么 Git 看不到？模型重载时如何恢复层级？ | [项目目录、资产与场景](SceneAssets_CN.md) | 用 PlayerMove 的句柄核对三个文件 |
| 怎样把选中的层级保存为模板并重复放置？ | [创建与放置 Prefab](Prefabs_CN.md) | 拖入两次 Player 并检查实例隔离 |
| 如何生成 `.xjpak` 并验证独立启动？ | [资产缓存与打包](AssetPackaging_CN.md) | 打包示例项目，检查缓存并打开默认场景 |
| 点击 Play 后哪份场景在运行？暂停时还会执行什么？ | [Play 生命周期与系统调度](PlayLifecycle_CN.md) | 生成一批实体，再暂停、恢复和停止 |
| 加载新场景失败会怎样？为什么切回窗口后按键没触发？ | [运行时场景、脚本与输入](SceneRuntime_CN.md) | 跟踪一帧输入、脚本与物理更新 |
| 如何调整重力和固定步？为什么改动没有生效？ | [项目物理配置](SceneAssets_CN.md#项目物理配置) | 对照当前项目的 `Physics.json` 与调度器参数 |
| 门为什么不转？关节如何找到另一端？ | [物理世界与关节](Physics_CN.md) | 对照 Door、DoorFrame 和碰撞线框 |
| 材质改色影响了其他对象？缓存为何未命中？ | [渲染资源与材质作用域](RenderResources_CN.md) | 对比两个作用域中的材质实例 |
| 为什么灯光能选中却不照亮物体？为什么只有线框可见？ | [视口渲染与灯光](RenderWorld_CN.md) | 对照两个视口的相机、绘制项与灯光槽位 |
| 视口缩放后旧纹理何时释放？ | [Vulkan 资源回收](GPUResourceLifetime_CN.md) | 对照时间线序号和待释放内存 |

## 用一次 Play 串起各个模块

1. **打开场景**。项目注册表把资产句柄映射到源文件，场景实例化器根据快照构建 ECS 实体。先确认当前项目根目录，再检查引用。
2. **启动模拟**。编辑器从编辑场景生成快照，创建独立运行场景。脚本和物理系统操作这份副本。查运行时状态时，先确认断点拿到的是哪一个场景。
3. **停止模拟**。调度器停止系统，编辑器释放运行场景。GPU 可能还在使用已提交的绘制资源，回收进度要看设备时间线。

## 运行文档中的测试

以下 PowerShell 命令均从仓库根目录执行。已有构建目录时沿用原生成器。多配置生成器使用 Debug，单配置生成器使用配置阶段选定的构建类型。

```powershell
cmake -S . -B build -DXJ_BUILD_EDITOR=ON -DXJ_BUILD_TESTS=ON -DXJ_BUILD_ASSET_EXAMPLES=ON
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure --no-tests=error
```

各专题末尾提供了筛选命令。测试目标见 [Tests/CMakeLists.txt](../Tests/CMakeLists.txt)。检查输出里的 `Skipped`，尤其是依赖 Vulkan 设备的用例。窗口交互和画面仍需在编辑器内核对。

只构建 Core、Platform、示例和非编辑器测试时，使用[关闭编辑器的构建命令](AssetPackaging_CN.md#关闭编辑器构建)。

上面的命令同时启用[资产示例](../Examples/CMakeLists.txt)，以便运行 `XJAssetPackageRoundTrip`。仅构建常规测试时可以设置 `-DXJ_BUILD_ASSET_EXAMPLES=OFF`。
