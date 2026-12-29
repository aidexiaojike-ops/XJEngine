# 创建与放置 Prefab

[English](Prefabs.md) | **简体中文**

[文档首页](README_CN.md) · [场景资产](SceneAssets_CN.md) · [运行时场景](SceneRuntime_CN.md)

## 先试用内置 Player

1. 在 Edit 模式打开一个场景，在 **Content Browser** 找到 [Prefabs/Player.xjscene](../Resource/Prefabs/Player.xjscene)。旧版默认项目若看不到它，先确认当前项目中有场景文件和[同名元数据](../Resource/Prefabs/Player.xjscene.xjmeta)，再点击 **Refresh**。
2. 将 Player 两次拖到 **Scene Preview** 的不同位置。每次放置都会选中新根节点。双击资产则会打开该场景。普通场景资产也支持拖入追加。
3. 移动一个根节点，检查另一个实例。撤销并重做放置操作，再保存并重新打开目标场景。副本以普通实体保存，之后修改源模板的层级不会自动更新已放置的副本。两个副本引用的同一份材质等外部资产仍可能发生变化。

Player 引用了 [Monkey.glb](../Resource/Mesh/Monkey.glb)、[LitTest.xjmat](../Resource/Material/LitTest.xjmat) 和 [PlayerPush.xjs](../Resource/Script/PlayerPush.xjs)。加载时会重建模型生成节点，因此运行时实体数可能多于文件里的对象数。

## 导出选中层级

在 **Hierarchy** 选中父实体。在可写的 Content Browser 目录中，右键单击资产，选择 **Create → Prefab from Selection**，或右键单击文件夹后选择 **Create Asset → Prefab from Selection**。[资产服务](../Editor/Private/Services/XJEditorAssetService.cpp) 以 `NewPrefab.xjscene` 为基础生成唯一文件名。可以在编辑器中重命名，共享时应保留对应的元数据和注册记录。

[BuildPrefab](../Core/Private/Asset/Serialization/XJSceneAssetSerializer.cpp) 将选中子树保存为 v5 Scene 资产。导出根节点解除与外部父节点的关系，停用的子实体和局部变换会保留。预览相机和模型生成节点会被排除，也不能作为导出根。若关节指向子树外的实体，导出会失败。可改选包含两个端点的共同父节点，或先断开关节。

## 放置规则和标识

| 输入 | 结果 |
| --- | --- |
| 单根场景 | 返回的根实体带有 Transform，放置位置替换根节点的局部位置。子实体保留相对层级的局部变换。 |
| 多根场景 | 在指定位置新增分组根节点。各原始根节点保留相对于源场景原点的偏移。 |
| 实体、组件、脚本槽 ID | 每次追加都生成新 ID。父子关系和内部关节目标按新映射重建，不依赖文件中实体的排列顺序。 |
| 资产引用与脚本覆盖值 | 保留资产句柄、字段 ID 和覆盖值。每次追加使用独立材质作用域，网格与纹理仍可通过项目缓存共享。 |

## 在帧间追加实例

假设 `XJ::XJSceneManager scenes` 已加载场景，可把下面的片段放到 [XJGameStartup](../Examples/Private/XJGameStartup.cpp) 加载成功之后。示例句柄来自[项目注册表](../Resource/Config/AssetRegistry.json)。新增模板后需重新打包。

```cpp
constexpr XJ::XJAssetHandle player = 1503957021190697477ULL;
auto* a = scenes.InstantiatePrefab(player, {0.0, 0.0, 0.0});
auto* b = scenes.InstantiatePrefab(player, {4.0, 0.0, 0.0});
if (!a || !b || a == b)
    spdlog::error("Could not append two independent Player instances");
```

[InstantiatePrefab](../Core/Private/Runtime/XJSceneManager.cpp) 返回由场景持有的根实体指针，失败返回空指针。管理器必须已有活动场景且处于空闲状态。系统回调中的请求应交给宿主在帧间执行。[AppendPrefab](../Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp) 拒绝空场景、无效层级、非有限坐标和脚本执行期间的调用。中途创建失败时，清理本次追加的实体。前后两次调用各自独立。

## 回归检查

```powershell
ctest --test-dir build -C Debug -R '^XJPrefabTests$' --output-on-failure --no-tests=error
```

测试覆盖子树保存与加载、拒绝外部关节引用、标识重映射、重复放置、部分创建失败回滚、层级环、脚本执行限制、快照恢复和多根分组。拖放位置、自动选中和撤销重做仍需在编辑器中手动检查。
