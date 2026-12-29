# 视口渲染与灯光

[English](RenderWorld.md) | **简体中文**

[文档首页](README_CN.md) · [渲染资源](RenderResources_CN.md) · [GPU 上传与回收](GPUResourceLifetime_CN.md)

## 跟踪一次绘制

Play 期间，Scene 视口可以通过编辑器相机观察运行场景，Game 则使用自己的相机。排查时先选对视口的渲染目标。即使两台相机的 UUID 相同，也可能属于不同场景。

1. [XJRenderTarget](../Core/Private/Render/XJRenderTarget.cpp) 在 `BeginRenderTarget` 中更新相机宽高比。`RenderMaterialSystem` 在调用材质系统前，使用该目标的场景、相机和显示模式构建一份 [XJRenderWorld](../Core/Private/Render/XJRenderWorld.cpp)。
2. 快照保存视图与投影矩阵、相机位置、灯光数值和绘制列表。每个[绘制项](../Core/Public/Render/Material/XJMaterialRenderItem.h) 保存世界矩阵、子网格索引以及网格和材质的共享引用。快照不持有 ECS 指针。Wireframe 模式下材质引用可以为空。
3. 录制时通过常量引用读取 `target->XJGetRenderWorld()`。Base、Surface 和线框使用已准备好的列表，灯光辅助图形使用灯光列表。不要跨录制阶段保存列表元素的引用。
4. 结束渲染目标或设置场景时，清空快照并释放绘制项的引用，保留容器容量。清空一个视口不会影响另一个。CPU 引用释放后，Vulkan 句柄仍可留到设备时间线到达回收标记。

## 为什么网格只在线框模式下可见

两条路径都要求实体在层级中处于活动状态、世界矩阵可读，并且 Base 或 Surface 槽位里有网格。

| 槽位 | FinalScreen | Wireframe |
| --- | --- | --- |
| Base | 需要材质，无需检查 Surface 描述符索引。 | 只需网格几何。 |
| Surface | 需要材质且材质索引非负。 | 即使材质缺失或索引为负，也能提取网格。 |

[网格线框系统](../Editor/Private/Render/System/XJMeshWireframeMaterialSystem.cpp) 从两份列表中绘制边，填充绘制跳过当前目标。若快照里已有绘制项但仍看不到网格，继续检查子网格和管线。

## 为什么能看到灯光图标却没有照明

[XJLightSystem](../Core/Private/Render/System/XJLightSystem.cpp) 跳过层级中停用的实体和无法读取位姿的灯。实体保持活动时，关闭灯光组件仍会保留[编辑器辅助图形](../Editor/Private/Render/System/XJSceneGizmoMaterialSystem.cpp)和拾取能力。

只有目标处于非线框模式且存在 Surface 绘制项时，才填充 [XJLightUbo](../Core/Public/Render/XJLightUbo.h)。关闭的灯不占用槽位。验证照明时请使用 Lit 材质。

| 灯光 | 选择与方向规则 |
| --- | --- |
| 方向光 | 遍历时最后一盏启用的方向光写入唯一槽位。不要依赖层级面板的显示顺序。 |
| 点光源 | 取遍历时最先遇到的 8 盏启用点光源，无需读取旋转。 |
| 聚光灯 | 取遍历时最先遇到的 8 盏启用聚光灯。内外锥半角以度表示，传给着色器时转为余弦值。 |

方向光和聚光灯使用世界旋转将局部 **+X** 轴转到世界空间。父节点的非均匀缩放不会扭曲该方向。编辑器灯光列表可以超过 GPU 槽位上限。

## 排查与验证

- **视图重置或辅助图形消失**。读取矩阵前先看 `HasValidCamera()`。禁用相机后重新构建快照，会清除上一次的视图。清空后的矩阵为单位矩阵，相机位置为零向量。
- **灯光计数不符**。比较 `GetLights().size()` 与 `GetLightData()` 的三类计数。先看显示模式及 Surface 列表，再查启用状态和各类型上限。
- **手动检查**。将 Scene 切换为 Wireframe，Game 保持 FinalScreen。关闭一个活动实体的点光源，确认图标仍可拾取，Lit 表面不再受它照亮。再停用实体，确认图标也消失。

编辑器构建运行第一条命令，[无编辑器构建](AssetPackaging_CN.md#关闭编辑器构建)运行第二条。

```powershell
ctest --test-dir build -C Debug -R '^XJ(MaterialState|TransformIntegration|ViewportDisplay)Tests$' --output-on-failure --no-tests=error
ctest --test-dir build/standalone -C Debug -R '^XJMaterialStateTests$' --output-on-failure --no-tests=error
```

[XJMaterialStateTests](../Tests/Render/XJMaterialStateTests.cpp) 覆盖相机隔离、快照重置、灯光快照、锥角换算和数量限制。[XJTransformIntegrationTests](../Tests/ECS/XJTransformIntegrationTests.cpp) 检查世界空间方向与拾取。这些测试不比较画面像素。
