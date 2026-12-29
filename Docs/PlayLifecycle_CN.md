# Play 生命周期与系统调度

[English](PlayLifecycle.md) | **简体中文**

[文档首页](README_CN.md) · [场景数据](SceneAssets_CN.md) · [物理系统](Physics_CN.md)

## 用生成实体的例子观察场景隔离

1. 打开 [SpawnMeshDemo](../Resource/Scenes/SpawnMeshDemo.xjscene)，记下编辑场景中的模板实体，进入 Play。
2. 聚焦 **Game Preview**，点击鼠标左键。[SpawnMesh.xjs](../Resource/Script/SpawnMesh.xjs) 从模板复制直接挂载的 Mesh Renderer 槽，并给新实体添加动态刚体和盒形碰撞体。换用模型实例时，脚本不会复制整个模型层级。
3. 在物体下落时暂停。观察物体位置，再恢复模拟。停止后回到编辑场景，运行时生成的物体应当消失。

[XJEditorPlayController::Start](../Editor/Private/Runtime/XJEditorPlayController.cpp) 检查编辑器状态和项目注册表，再调用 [XJSceneManager::CloneScene](../Core/Private/Runtime/XJSceneManager.cpp)。调试副本创建时从这里进入 `StartScene`。两个场景中相同的 UUID 可以对应不同对象。

## 启动时发生了什么

| 检查点 | 成功时 | 失败时从哪里查 |
| --- | --- | --- |
| `BuildFromScene(editorScene, true)` | 从编辑场景构建内存快照，无需先写盘 | 查看序列化诊断，检查实体父子关系和资产引用 |
| `XJSceneInstantiator::Instantiate` | 候选场景与编辑场景共享项目资源管理器，使用独立的[材质作用域](RenderResources_CN.md)，要求脚本编译成功 | 检查脚本错误、注册表、资源管理器初始化和显式材质引用 |
| 选择相机 | 优先使用主相机，未找到时在副本中创建 `GameCamera` | 如果视角意外变化，检查主相机是否进入快照 |
| 注册系统 | 依次准备物理、脚本和扩展系统，调度器负责启动与停止 | 检查系统工厂是否返回空对象以及注册是否成功 |

Play 和独立启动共用[运行时场景管理器](SceneRuntime_CN.md)。编辑器克隆内存快照，[XJGameStartup](AssetPackaging_CN.md) 从包内注册表按句柄加载。示例也会执行下方的脚本和物理阶段，但只推进一帧。

## 一帧里脚本何时能读到物理结果

[调度器](../Core/Private/ECS/System/XJSystemScheduler.cpp) 先执行一轮 `OnUpdate`，再按累计时间执行零到多轮 `OnFixedUpdate`。每轮都按阶段排序。固定步内可以按下表设置断点。

| 阶段 | 断点和可观察结果 |
| --- | --- |
| `PrePhysics` | [脚本系统](../Core/Private/ECS/System/XJScriptSystem.cpp) 执行固定更新。脚本提交施力等命令，此刻本步还未模拟。 |
| `Physics` | [物理系统](../Core/Private/Physics/XJPhysicsSystem.cpp) 执行队列、步进、写回位姿，并将接触事件交给[脚本物理服务](../Core/Private/Script/Host/XJEcsScriptPhysicsService.cpp)。 |
| `PostPhysics` | 需要在模拟后、默认系统前读取位姿的系统可注册到此阶段。当前接触事件由物理系统在步进后直接交付。 |
| `Default` | 由 Play 系统工厂注册的系统在物理阶段之后运行，可以读取刚写回的 Transform。 |

例如，脚本在固定更新里给门施力，紧接着读取 Transform，读到的仍是步进前的姿态。要检查这次施力的结果，可在 `WriteBackTransforms()` 后观察门的世界位姿。

场景管理器在 Play 启动时从[项目物理配置](SceneAssets_CN.md#项目物理配置)读取步长和单帧步数上限，通过 `SetConfig` 配置调度器并清空累计时间。脚本和物理共用这组参数。运行中或配置无效时，调度器拒绝更改，保留原配置。手工改动文件后需重启编辑器才能重新加载。

[默认调度配置](../Core/Public/ECS/System/XJSystemScheduler.h) 为每秒 60 个固定步，单帧时间上限 0.25 秒，每帧最多补 8 步。若累计器起初为空，某帧耗时 0.2 秒，约有 12 步工作量。调度器最多执行 8 步，丢弃剩余整步时间，保留不足一步的余量。看到 `Fixed update budget exceeded` 时，结合帧耗时和物理固定步耗时判断卡顿来源。

## 暂停、删除与停止

- **延迟删除**。调度器在一轮普通更新后和每轮固定更新后执行安全点。跨安全点保存引用时，重新按当前场景和 UUID 查询实体，避免持有已销毁对象。
- **Pause**。控制器保留运行场景，停止推进调度器，仍同步脚本槽并清空实体销毁队列。因此，暂停时删除实体仍可生效。
- **Stop**。控制器调用 `UnloadScene()`，调度器按创建顺序的逆序停止系统。脚本销毁回调执行时物理世界仍然有效。管理器缓存最后一份脚本统计并释放运行场景，控制器确认场景已卸载后回到 Edit。

## 回归检查

```powershell
ctest --test-dir build -C Debug -R 'XJ(SystemSchedulerPhase|ScriptHostServices|PhysicsSystem)Tests' --output-on-failure --no-tests=error
```

手动连续执行两次 Play → Stop，第二次启动时核对初始实体数量和相机位置。若输入无响应，先确认处于 Playing 状态、应用位于前台且 Game Preview 已获得焦点。
