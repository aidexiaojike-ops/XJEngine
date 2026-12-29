# Viewport rendering and lighting

**English** | [简体中文](RenderWorld_CN.md)

[Documentation](README.md) · [Render resources](RenderResources.md) · [GPU uploads and retirement](GPUResourceLifetime.md)

## Follow one draw

During Play the Scene viewport can observe the runtime scene through an editor camera while Game uses its own camera. Inspect the target for the affected viewport. Even cameras with identical UUIDs can belong to different scenes.

1. [XJRenderTarget](../Core/Private/Render/XJRenderTarget.cpp) updates the camera aspect ratio in `BeginRenderTarget`. Before dispatching material systems, `RenderMaterialSystem` builds one [XJRenderWorld](../Core/Private/Render/XJRenderWorld.cpp) from the target's scene, camera and mode.
2. The snapshot copies the view and projection matrices, camera position, lights and draw lists. Each [render item](../Core/Public/Render/Material/XJMaterialRenderItem.h) carries a world matrix, submesh index and shared references to its mesh and material. The snapshot retains no ECS pointers. Wireframe allows a null material.
3. During recording, read `target->XJGetRenderWorld()` by const reference. Base, Surface and Wireframe consume the prepared lists. Light gizmos use the light list. Do not keep references to list elements across passes.
4. Ending the render target or setting its scene clears the snapshot and releases its item references while retaining vector capacity. Clearing one viewport leaves the other intact. Vulkan handles can outlive CPU references until the device timeline reaches the retirement marker.

## Why a mesh can appear only in Wireframe

Both paths require an active hierarchy, a readable world matrix and a mesh in a Base or Surface slot.

| Slot | FinalScreen | Wireframe |
| --- | --- | --- |
| Base | Requires a material. The Surface descriptor index check does not apply. | Geometry is enough. |
| Surface | Requires a material with a nonnegative index. | Missing materials and negative indices do not exclude the mesh. |

The [wireframe pass](../Editor/Private/Render/System/XJMeshWireframeMaterialSystem.cpp) draws edges from both lists while filled passes skip this target. If a listed item still does not appear, check its submesh and pipeline.

## Why a light icon can appear without illumination

[XJLightSystem](../Core/Private/Render/System/XJLightSystem.cpp) skips inactive owners and invalid poses. Disabled lights on active entities remain available to [editor gizmos](../Editor/Private/Render/System/XJSceneGizmoMaterialSystem.cpp) and picking.

The renderer populates [XJLightUbo](../Core/Public/Render/XJLightUbo.h) only for a non-wireframe target with Surface items. Disabled lights consume no slots. Check a Lit surface when testing illumination.

| Light | Selection and direction |
| --- | --- |
| Directional | The last enabled directional light encountered fills the single slot. Avoid relying on hierarchy display order. |
| Point | The first eight enabled points contribute. Rotation is unnecessary. |
| Spot | The first eight enabled spots contribute. Inner and outer half-angles in degrees become cosines for the shader. |

Directional and spot directions use the world rotation of local **+X**. Nonuniform parent scale does not skew the direction. The editor light list can exceed GPU capacity.

## Debug and verify

- **View resets or overlays disappear.** Check `HasValidCamera()` before reading matrices. A disabled camera clears the prior view on rebuild. A cleared snapshot has identity matrices and a zero camera position.
- **Light count looks wrong.** Compare `GetLights().size()` with the three counts in `GetLightData()`. Check the view mode and Surface list, then enabled flags and per-type limits.
- **Manual check.** Use Wireframe in Scene and FinalScreen in Game. Disable a point light on an active entity. Verify its icon remains selectable and its contribution disappears from a Lit surface. Deactivate the entity and check that the icon disappears too.

Run the first command for an editor build and the second for a [standalone build](AssetPackaging.md#build-without-the-editor).

```powershell
ctest --test-dir build -C Debug -R '^XJ(MaterialState|TransformIntegration|ViewportDisplay)Tests$' --output-on-failure --no-tests=error
ctest --test-dir build/standalone -C Debug -R '^XJMaterialStateTests$' --output-on-failure --no-tests=error
```

[XJMaterialStateTests](../Tests/Render/XJMaterialStateTests.cpp) covers camera isolation, clearing, light snapshots, cone conversion and limits. [XJTransformIntegrationTests](../Tests/ECS/XJTransformIntegrationTests.cpp) checks world-space direction and picking. These checks do not compare rendered pixels.
