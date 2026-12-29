# 项目目录、资产与场景

[English](SceneAssets.md) | **简体中文**

[文档首页](README_CN.md) · [下一篇：Play 生命周期](PlayLifecycle_CN.md)

## 先确认正在编辑哪个项目

编辑器按 `--project`、环境变量 `XJ_PROJECT_ROOT`、可执行文件所在目录的顺序选择项目。项目根目录下应当直接包含 `Resource/`。下面两条命令分别打开默认副本和仓库模板，每次只运行一条。

```powershell
.\bin\XJEngine.exe --project (Resolve-Path .\bin).Path
.\bin\XJEngine.exe --project (Get-Location).Path
```

| 位置 | 作用 | 排查时先看什么 |
| --- | --- | --- |
| `Resource/` | 仓库里的模板资产 | 准备共享的源文件、元数据及依赖是否齐全 |
| `bin/Resource/` | 默认项目实际读写的资产 | 保存后修改时间是否变化，是否存在覆盖模板更新的本地版本 |
| `Saved/Config/` | 默认构建的个人设置和 ImGui 布局 | 窗口布局问题看 `imgui.ini`，编辑器 UI 设置看 `EditorUI.json` |

[默认项目同步脚本](../cmake/SeedDefaultProject.cmake) 会补入新文件。模板更新时，只有副本仍与上一版模板一致才会被替换。首次同步保留已有文件，模板删除也不会镜像删除本地文件。清理 `bin/` 前请先备份创作内容。

**打包前先核对输入目录。** 编辑器默认写入 `bin/Resource/`，自动化往返测试使用仓库 `Resource/`。两者的注册表可能不同。按[资产缓存与打包指南](AssetPackaging_CN.md)选择目录，确认其中的源文件、元数据和注册表属于同一项目。

## 项目物理配置

[Physics.json](../Resource/Config/Physics.json) 位于当前项目的 `Resource/Config/`。编辑器初始化时由 [XJPhysicsSettingsService](../Editor/Private/Services/XJPhysicsSettingsService.cpp) 加载。手工编辑前关闭编辑器，防止后续保存碰撞矩阵时用内存中的配置覆盖改动。共享设置时提交模板里的配置文件。

| 字段 | v1 约定 |
| --- | --- |
| `Version`、`Backend` | 版本为 1，后端为 `Jolt`。 |
| `World` | `Gravity` 为三个有限数。物理体、碰撞对、接触约束容量和临时内存字节数均须大于零。`MaterialCombine` 的 0 至 3 依次对应几何平均、算术平均、最小值、最大值。 |
| `Simulation` | `FixedDeltaTime` 为正的有限秒数，`MaxFixedStepsPerFrame` 为正整数。 |
| `Layers` | 省略时使用默认层。写入时使用小写 `version`、`names`、`rows`，版本为 1，含 32 个非空层名和 32 个无符号 32 位掩码。矩阵须对称。 |

文件缺失时使用默认值。格式或校验失败时，加载服务记录诊断并回退到整套默认配置。Edit 模式修改层配对时先原子写入完整配置，成功后再刷新 UI 和预览缓存。配置保存失败时检查项目目录写权限。

## 用一个句柄追踪场景

以 [PlayerMove.xjscene](../Resource/Scenes/PlayerMove.xjscene) 为例。场景的 `asset.handle`、[同名元数据](../Resource/Scenes/PlayerMove.xjscene.xjmeta) 的 `handle` 和[注册表](../Resource/Config/AssetRegistry.json)的键应当一致。注册表的 `source` 相对于当前项目的 `Resource/`。

以下检查只读文件。把第一行换成 `$root = '.\bin\Resource'` 可以对照默认副本。

```powershell
$root = '.\Resource'
$path = Join-Path $root 'Scenes/PlayerMove.xjscene'
$scene = Get-Content -LiteralPath $path -Raw -Encoding UTF8 | ConvertFrom-Json
$meta = Get-Content -LiteralPath "$path.xjmeta" -Raw -Encoding UTF8 | ConvertFrom-Json
$registry = Get-Content (Join-Path $root 'Config/AssetRegistry.json') -Raw -Encoding UTF8 | ConvertFrom-Json
$key = [string]$meta.handle
$entry = $registry.PSObject.Properties[$key].Value
[pscustomobject]@{
    Handle = $key
    SceneMatches = ([string]$scene.asset.handle -eq $key)
    RegistryMatches = ($null -ne $entry -and [string]$entry.handle -eq $key)
    Source = $entry.source
}
```

两个检查都应为 `True`，路径应为 `Scenes/PlayerMove.xjscene`。若缺少注册项，先确认源文件和原始 `.xjmeta` 成对存在，再在目标项目的 **Content Browser → Refresh** 重新扫描。手工复制整个注册表可能带入另一台机器独有的条目。

## 场景中哪些数据会保留

| 数据 | 保存和恢复方式 |
| --- | --- |
| 场景资产与实体 | `asset.handle` 标识场景文件。实体 UUID 标识场景中的对象，父子关系和关节目标引用实体 UUID。复制文件时要区分这两种标识。 |
| 模型实例 | v5 的 `components.modelInstance` 保存组件 UUID、模型 URI 和可选材质 URI。加载时根据模型重建生成节点。 |
| 生成节点 | 快照跳过自动生成的模型子树。持久实体若以生成节点为父，构建快照会失败。需要挂载自定义对象时，选择持久化的实例根。 |
| 物理与渲染 | 保存关节设置、材质引用等可重建数据。物理体 ID、Vulkan 句柄和回收序号只在对应运行实例内有效。 |

排查时沿数据流阅读 [注册表扫描](../Core/Private/Asset/Register/XJAssetRegistryScanner.cpp) → [场景序列化](../Core/Private/Asset/Serialization/XJSceneAssetSerializer.cpp) → [场景实例化](../Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp)。如果模型文件可解析但层级异常，再检查 [GLB 导入](../Core/Private/Asset/Importer/XJGltfModelImporter.cpp)。

加载场景时，资产引用通过[渲染资源管理器](RenderResources_CN.md)解析。缓存键、修订号和材质作用域只在运行时使用。撤销材质编辑时，先核对 `.xjmat` 是否恢复，再检查重新实例化时使用的材质引用。

同一份 `.xjscene` 也可作为 [Prefab 模板](Prefabs_CN.md)。打开会重建当前场景，拖入则只追加副本。模板沿用 Scene 类型和注册流程，`Prefabs/` 是目录约定，普通场景也能追加。

## 实体与相机如何恢复

[编辑器场景控制器](../Editor/Private/Controllers/XJEditorSceneController.cpp) 使用 `InstantiateInto` 保留场景地址，重建实体时重新建立 UUID 映射。若加载失败，先检查 `TargetSceneModified` 再决定是否需要恢复。另见[运行场景的切换流程](SceneRuntime_CN.md)。

| 操作 | 组件与身份 |
| --- | --- |
| [XJEntityFactory](../Core/Private/ECS/XJEntityFactory.cpp) | `Create` 创建空实体，`CreateWithTransform` 附加 Transform。恢复时使用带 UUID 的版本。场景负责注册和销毁，工厂不持有实体。 |
| [XJCameraFactory](../Core/Private/Camera/XJCameraFactory.cpp) 的 `Create` | 新相机默认局部位置为 `(0, 1.5, 3)`，视野 60°，近远裁剪面为 0.1 和 100。运行时没有主相机时用它创建 `GameCamera`。 |
| `AddCamera` 与 `RestoreCamera` | 前者保留已有 Transform，缺失时补建。后者只按存档恢复相机，包含非零组件 UUID、启用状态、模式、目标和半径。两者都拒绝重复添加相机。 |

## 回归检查

```powershell
ctest --test-dir build -C Debug -R 'XJ(GltfImporter|ScriptSceneSerialization|PhysicsSerialization)Tests' --output-on-failure --no-tests=error
```

在编辑器中放置模型、保存、关闭并重开场景。核对实例根的变换、共享材质和子节点数量。再次保存后检查文件差异，确认没有重复写入生成子树。
