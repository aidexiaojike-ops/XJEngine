# 运行时场景、脚本与输入

[English](SceneRuntime.md) | **简体中文**

[文档首页](README_CN.md) · [Play 调度](PlayLifecycle_CN.md) · [独立启动](AssetPackaging_CN.md)

## 如何选择场景入口

每个宿主通过一个 [XJSceneManager](../Core/Public/Runtime/XJSceneManager.h) 管理一个活动的运行时世界。项目注册表、资产和渲染服务都要比这个世界活得更久。编辑器另外保留一份编辑场景，供工具和视口使用。

| 入口 | 数据来源与所有权 | 失败时的行为 |
| --- | --- | --- |
| `LoadScene` | 通过项目 CPU 缓存读取已注册的场景句柄。独立启动示例使用此入口。 | 句柄无效、加载失败或启动失败时，原运行场景继续保留。 |
| `CloneScene` | Play 从当前编辑场景构建快照，包含未保存的修改，排除停用实体。副本拥有独立的材质作用域和实体映射。 | 新场景启动成功后，编辑器才进入 Playing。 |
| `InstantiateInto` | 在调用方持有的场景中原地重建实体，保留编辑器工具借用的场景地址。该入口不启动调度器。 | 检查 `TargetSceneModified`。失败可能发生在替换前的校验阶段，也可能发生在旧实体已清空之后。重建后要重新获取实体引用。 |
| `InstantiatePrefab` | 在帧间向活动场景[追加模板副本](Prefabs_CN.md)，返回新根节点，不替换原场景。 | 管理器忙碌或没有活动场景时返回空指针。追加失败只清理本次新建的实体。 |

[StartScene](../Core/Private/Runtime/XJSceneManager.cpp) 先准备候选场景，校验物理配置和脚本编译结果，选择相机，再注册系统并启动调度器。全部成功后才替换活动世界。切换成功后重新调用 `GetScene()` 和 `GetCamera()`。即使 UUID 相同，原指针也可能已经失效。

扩展系统工厂应在加载前或卸载后注册。在系统回调中嵌套加载或克隆会返回 false，卸载请求会被忽略。宿主应自行记录切换请求，在帧间执行。管理器不会自动排队重试。

## 应用宿主如何驱动一帧

[XJApplication](../Core/Private/XJApplication.cpp) 持有窗口、输入采集器和渲染上下文。主循环轮询事件、采集输入、写入帧号与时间，再依次调用 `OnBeginFrame`、`OnUpdate`、`OnEndFrame`、`OnRender`。应用级 `bPaused` 只跳过 `OnUpdate`，与编辑器的 [Play 暂停](PlayLifecycle_CN.md) 分开处理。

[XJEditorApplication](../Src/XJEditorApplication.cpp) 在帧首尾调用 `BeginUI`、`EndUI`，并在 `OnDestroy` 中关闭编辑器。宿主释放场景和渲染资源后，应用再销毁渲染上下文和窗口。下面的独立示例直接驱动场景管理器。

## 推进一帧

以下片段用于返回 bool 的宿主函数，假设 GLFW 窗口 `window` 有效，注册表已加载，`project.Render` 已初始化。示例使用默认物理设置。若要复现编辑器项目的模拟参数，将同一份 `XJPhysicsSettings` 作为第三个参数传给 `LoadScene`。

```cpp
XJ::XJSceneManager scenes;
if (!scenes.LoadScene(268435457, project.Render))
    return false;

XJ::XJInput input;
input.SetWindow(&window);
constexpr float dt = 1.0f / 60.0f;
window.PollEvents();
input.Update(dt);
scenes.BeginStatisticsFrame(1);
scenes.PublishScriptInput(input.GetInputState(), true);
scenes.Update(dt);
scenes.UnloadScene();
return true;
```

持续运行时保留输入采集器和场景管理器，逐帧重复从事件轮询到更新的步骤，递增帧号，退出时再卸载。[XJGameStartup](../Examples/Private/XJGameStartup.cpp) 只推进一帧，未建立持续渲染循环。退出时先释放运行世界，再等待设备空闲。

## 追踪一个脚本槽

1. [XJScriptSystem](../Core/Private/ECS/System/XJScriptSystem.cpp) 把调度器回调转交给场景独有的 [XJScriptManager](../Core/Private/Script/Runtime/XJScriptManager.cpp)。多个槽可共享编译后的只读资产，各自保留独立的实例字段。
2. [XJScriptFactory](../Core/Private/Script/Runtime/XJScriptFactory.cpp) 校验引用类型和编译结果，用字节码初始化默认值，再按非零的稳定公开字段 ID 应用覆盖值。修改脚本后若槽位创建失败，检查保存的 ID、字段可见性和值类型。只调整字段顺序且保留 ID 时，覆盖值仍能匹配。
3. 普通更新结束和每个固定步结束后，调度器在安全点先处理实体销毁队列，再同步脚本槽。同步应在主线程、虚拟机未执行时进行。暂停期间编辑器仍会同步槽位并处理删除，但不推进模拟。

## 排查输入失效

- 每个应用独立持有 [XJInput](../Core/Private/Input/XJInput.cpp)。切换绑定窗口会重置快照。失焦时清空输入并消费积累的滚轮量。首次采样和恢复焦点后的首帧只建立按住状态，不会凭空产生按下或释放事件。
- [编辑器输入路由](../Editor/Private/Input/XJEditorInputBindings.cpp) 要求 Game Preview 获得焦点。文字输入、活动的 ImGui 控件或弹窗都会阻止游戏输入，且 Play 必须处于运行状态。输入被禁用或窗口失焦时，[脚本输入服务](../Core/Public/Script/Host/XJScriptInputSnapshotService.h) 会重置快照。
- 手动验证时按住移动键，切到其他窗口再切回。按住状态可以恢复，但应当松开后再次按键才产生新的按下事件。再检查暂停和文本框获得焦点的情况。

## 回归检查

```powershell
ctest --test-dir build -C Debug -R '^XJ(ScriptSystem|ScriptHostServices|SystemSchedulerPhase|TransformIntegration|PhysicsSystem)Tests$' --output-on-failure --no-tests=error
```

这些用例覆盖底层系统。[资产包启动检查](AssetPackaging_CN.md) 需要单独执行。验证宿主切换失败时，先加载有效场景，再在帧间调用 `LoadScene(0, project.Render)`，确认返回 false 且原场景仍可更新。
