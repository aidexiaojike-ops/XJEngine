# 渲染资源与材质作用域

[English](RenderResources.md) | **简体中文**

[文档首页](README_CN.md) · [场景资产](SceneAssets_CN.md) · [Vulkan 资源回收](GPUResourceLifetime_CN.md)

## 从模型文件追到视口

1. [XJProjectContext](../Core/Public/Runtime/XJProjectContext.h) 持有注册表、CPU 资产管理器和 [XJRenderResourceManager](../Core/Private/Render/Resource/XJRenderResourceManager.cpp)。`InitRender` 绑定设备、项目资产服务和默认着色器。[XJEditorRenderResources](../Editor/Public/Render/XJEditorRenderResources.h) 向视口转发请求。初始化与获取 GPU 资源都在渲染线程执行。启动失败时先检查设备和 `Resource/Shader/Unlit.xjshader`。
2. [XJSceneInstantiator](../Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp) 准备模型，按网格索引调用 `AcquireModelMesh`。管理器先检查注册类型和路径，再查询 GPU 网格。多个节点可以共享缓冲区，各自保留独立的变换。
3. 材质槽通过 `ResolveMaterial` 解析。句柄为零时使用当前作用域的默认材质。非零引用必须指向已注册的材质。加载失败时，先核对句柄、类型和源文件，再检查回退纹理。

## 渲染上下文由谁提供

宿主创建 [XJRenderer](../Core/Public/Render/XJRenderer.h) 和 [XJRenderTarget](../Core/Public/Render/XJRenderTarget.h) 时显式传入 `XJRenderContext&`。上下文必须比它们活得更久。目标在材质系统的 `OnInit` 前传入渲染上下文和当前场景。排查设备或场景为空时，先检查目标构造和场景绑定。

每次[追加 Prefab](Prefabs_CN.md) 都使用独立的临时材质作用域。实例可以共享项目缓存中的 GPU 网格和纹理。作用域隔离内存中的材质实例，保存同一份 `.xjmat` 仍会影响后续资产加载。

项目管理器负责复用资源，底层 [GPU 工厂与上传管理器](GPUResourceLifetime_CN.md#创建与首次上传) 负责分配和传输。每个目标在录制时构建独立的[视口渲染快照](RenderWorld_CN.md)，其中的绘制项在录制结束前持有网格和材质。

## 如何选择共享范围

[资源键](../Core/Public/Render/Resource/XJRenderResourceKey.h)记录一次缓存查询的输入。[材质作用域](../Core/Public/Render/Resource/XJMaterialScope.h)决定哪些对象能看到同一次参数修改。

| 获取接口 | 影响结果的因素 |
| --- | --- |
| `AcquireMesh` / `AcquireModelMesh` | 句柄、源路径、项目资产修订号和网格索引。模型准备缓存与 GPU 获取使用相同的修订号。传入的模型修订号过期时，管理器拒绝上传。 |
| `AcquireTexture` | 句柄、修订号和格式。默认格式为 `VK_FORMAT_R8G8B8A8_UNORM`。保留句柄替换文件后，应显式使缓存失效。 |
| `AcquireSampler` | 过滤方式和寻址模式。空键请求线性过滤和重复寻址。编辑器的 `GetDefaultSampler()` 返回最近邻过滤、重复寻址的采样器。 |
| `AcquireMaterial` | 作用域、管理器身份、资产句柄与修订号。每个作用域还持有一份默认材质。作用域交给另一个管理器使用时会清空原有引用。 |

### 验证 Edit 与 Play 隔离

在渲染线程使用已初始化的管理器引用 `resources` 和有效材质资产句柄 `handle`。前两次获取应返回同一实例，第三次获取的材质可以独立调整 BaseColor。

```cpp
XJ::XJMaterialScope editScope, playScope;
auto first = resources.AcquireMaterial(handle, editScope);
auto again = resources.AcquireMaterial(handle, editScope);
auto runtime = resources.AcquireMaterial(handle, playScope);
if (!first || !again || !runtime || first != again || first == runtime)
    spdlog::error("Unexpected material scope behavior");
```

只要后续查询仍需共享已有实例，就要保留作用域。清空作用域会释放其中的引用，仍持有材质的 ECS 组件可以继续使用它。需要独立参数的对象应使用单独的作用域。

## 排查资产未刷新和内存增长

先看[资产修订号](AssetPackaging_CN.md)，再看 GPU 缓存统计。文件模式在查询时检查源文件时间和大小。若替换文件时两者都未变，应显式使缓存失效。`CollectGarbage()` 还会调用 `TrimUnused()` 释放闲置的 CPU 定义，保留修订号。

- **撤销后颜色不对**。[场景历史恢复](../Editor/Private/Controllers/XJEditorSceneController.cpp) 先写回 `.xjmat`，再更新管理器修订号、使作用域条目和 Inspector 缓存失效，最后重建场景。按顺序检查这些步骤。`InvalidateAsset` 影响后续请求，已有组件在替换引用前仍持有原对象。
- **重复获取仍未命中**。[XJRenderResourceCache](../Core/Public/Render/Resource/XJRenderResourceCache.h) 使用弱引用。验证复用时，两次请求之间要保留强引用。条目过期计为未命中。创建失败不会写入缓存，下次可以重试。
- **Stop 后条目仍然很多**。在渲染线程读取 `resources.GetStatistics()`。[缓存统计](../Core/Public/Render/Resource/XJRenderResourceStats.h) 区分总条目、存活条目、命中、未命中和成功插入次数。对比重复加载前后的两份快照，注意默认采样器在初始化时就已插入。缓存计数无法直接换算显存占用。
- **GPU 还有待释放内存**。Stop 后编辑器调用资源管理器的 `CollectGarbage()` 清理过期条目。设备还需等时间线到达完成点，才能销毁已移交的 Vulkan 对象。第二阶段的进度可在视口回收统计中查看。

## 回归检查

```powershell
ctest --test-dir build -C Debug -R 'XJ(MaterialState|GltfImporter|GPUResourceLifetime)Tests' --output-on-failure --no-tests=error
```

缓存测试用测试对象验证键区分、过期、失效和重试。手动检查时放置同一 GLB 两次，观察网格是否复用。进入 Play 后修改运行时材质，Stop 后确认编辑场景的材质保持原值。
