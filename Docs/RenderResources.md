# Render resources and material scopes

**English** | [简体中文](RenderResources_CN.md)

[Documentation](README.md) · [Scene assets](SceneAssets.md) · [Vulkan retirement](GPUResourceLifetime.md)

## Trace a model from disk to the viewport

1. [XJProjectContext](../Core/Public/Runtime/XJProjectContext.h) owns the registry, CPU asset manager and [XJRenderResourceManager](../Core/Private/Render/Resource/XJRenderResourceManager.cpp). `InitRender` binds the device, project asset services and default shader. [XJEditorRenderResources](../Editor/Public/Render/XJEditorRenderResources.h) forwards viewport requests. Initialize and acquire GPU resources on the render thread. Check the device and `Resource/Shader/Unlit.xjshader` if startup fails.
2. [XJSceneInstantiator](../Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp) prepares the model and requests each indexed mesh through `AcquireModelMesh`. The manager checks the registered type and path before looking up the GPU mesh. Nodes can share buffers while keeping distinct transforms.
3. Material slots resolve through `ResolveMaterial`. A zero handle selects the scope's default material. A nonzero reference must identify a registered material. If loading fails, check the handle, type and source file before investigating the fallback textures.

## Who supplies the render context?

The host passes an explicit `XJRenderContext&` to [XJRenderer](../Core/Public/Render/XJRenderer.h) and [XJRenderTarget](../Core/Public/Render/XJRenderTarget.h). The context must outlive both. The target supplies its context and current scene to material systems before `OnInit`. Check target construction and scene binding when a device or scene is missing.

Each [prefab append](Prefabs.md) uses a fresh temporary material scope. Instances can share project-cached GPU meshes and textures. Scopes isolate in-memory materials, while edits saved to the same `.xjmat` still affect later loads.

The project manager handles reuse. The [GPU factory and upload manager](GPUResourceLifetime.md#creation-and-initial-upload) allocate and transfer resources. Each target builds its own [render snapshot](RenderWorld.md) whose items hold mesh and material references until recording ends.

## Choose what to share

[Resource keys](../Core/Public/Render/Resource/XJRenderResourceKey.h) describe immutable inputs to a cache lookup. A [material scope](../Core/Public/Render/Resource/XJMaterialScope.h) controls who can observe changes to mutable parameters.

| Lookup | What changes the result |
| --- | --- |
| `AcquireMesh` / `AcquireModelMesh` | Handle, source path, project asset revision and mesh index. The model preparation cache and GPU lookup share a revision. The manager rejects uploads with a stale model revision. |
| `AcquireTexture` | Handle, revision and format. The default format is `VK_FORMAT_R8G8B8A8_UNORM`. Explicitly invalidate after replacing a file under the same handle. |
| `AcquireSampler` | Filter and address mode. An empty key requests linear filtering with repeat addressing. `GetDefaultSampler()` returns the editor's nearest-filtered repeat sampler. |
| `AcquireMaterial` | Scope, manager identity, asset handle and revision. A scope also owns one default material. Reusing a scope with a different manager clears its old references. |

### Check Edit and Play isolation

Run this on the render thread with an initialized manager reference `resources` and a valid material asset `handle`. The first two requests should share an instance. The third can change its BaseColor independently.

```cpp
XJ::XJMaterialScope editScope, playScope;
auto first = resources.AcquireMaterial(handle, editScope);
auto again = resources.AcquireMaterial(handle, editScope);
auto runtime = resources.AcquireMaterial(handle, playScope);
if (!first || !again || !runtime || first != again || first == runtime)
    spdlog::error("Unexpected material scope behavior");
```

Keep a scope alive for as long as new lookups should share its instances. Clearing a scope releases its references. ECS components that hold a material can continue using it. Use a dedicated scope for an object that needs independent parameters.

## Diagnose stale assets and memory growth

Check the [asset revision](AssetPackaging.md) before GPU cache statistics. File mode checks source timestamps and sizes at lookup. Explicitly invalidate replacements that preserve both. `CollectGarbage()` also calls `TrimUnused()` to release unused CPU definitions while preserving revisions.

- **Undo shows the wrong color.** [Scene history restoration](../Editor/Private/Controllers/XJEditorSceneController.cpp) writes the saved `.xjmat` first, invalidates the manager revision, scope entry and Inspector cache, then rebuilds the scene. Check those steps in order. `InvalidateAsset` affects future requests. Existing component references retain the previous object until replaced.
- **A lookup keeps missing.** [XJRenderResourceCache](../Core/Public/Render/Resource/XJRenderResourceCache.h) holds weak references. Keep a strong reference across requests when testing reuse. An expired entry counts as a miss. A failed creation leaves no cached result, allowing a retry.
- **Entry counts stay high after Stop.** Read `resources.GetStatistics()` on the render thread. [Cache statistics](../Core/Public/Render/Resource/XJRenderResourceStats.h) separate total entries from live entries, hits, misses and successful insertions. Compare two snapshots around a repeated load. The default sampler is inserted during initialization. Cache counts do not measure VRAM.
- **GPU memory is still pending.** The editor calls the resource manager's `CollectGarbage()` after Stop to prune expired entries. The device separately waits for timeline completion before destroying retired Vulkan objects. Check the viewport retirement counters for this second stage.

## Regression checks

```powershell
ctest --test-dir build -C Debug -R 'XJ(MaterialState|GltfImporter|GPUResourceLifetime)Tests' --output-on-failure --no-tests=error
```

The cache tests exercise key separation, expiry, invalidation and retry using test objects. For an editor check, place the same GLB twice, inspect mesh reuse, enter Play and change a runtime material. Stop and confirm that the edit material retains its original value.
