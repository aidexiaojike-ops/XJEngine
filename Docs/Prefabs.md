# Create and place prefabs

**English** | [简体中文](Prefabs_CN.md)

[Documentation](README.md) · [Scene assets](SceneAssets.md) · [Runtime scenes](SceneRuntime.md)

## Try the bundled Player

1. In Edit mode, open a scene and locate [Prefabs/Player.xjscene](../Resource/Prefabs/Player.xjscene) in **Content Browser**. If an older default project does not list it, check that the file and [sidecar](../Resource/Prefabs/Player.xjscene.xjmeta) exist in the active project and click **Refresh**.
2. Drag Player into **Scene Preview** twice at different positions. Each drop selects a new root. Double-clicking the asset opens the scene instead. The same drag operation works with ordinary scene assets.
3. Move one root and inspect the other. Undo and redo the second drop, then save and reopen the destination scene. The copies persist as ordinary entities. Changing the source template later does not propagate hierarchy edits to earlier copies. Referenced assets such as the shared material can still change.

Player references [Monkey.glb](../Resource/Mesh/Monkey.glb), [LitTest.xjmat](../Resource/Material/LitTest.xjmat) and [PlayerPush.xjs](../Resource/Script/PlayerPush.xjs). The model's generated nodes are reconstructed on load, so runtime entity counts can exceed the number of objects in the file.

## Export a selection

Select the parent in **Hierarchy**. In a writable Content Browser folder, open **Create → Prefab from Selection** from an asset’s context menu or **Create Asset → Prefab from Selection** from a folder’s context menu. The [asset service](../Editor/Private/Services/XJEditorAssetService.cpp) chooses a unique name based on `NewPrefab.xjscene`. Rename it in the editor. Keep its sidecar and registry entry together when sharing.

[BuildPrefab](../Core/Private/Asset/Serialization/XJSceneAssetSerializer.cpp) exports the selected subtree as a v5 Scene asset. The exported root loses its external parent. Inactive descendants and their local transforms survive. The preview camera and generated model nodes are excluded and cannot be export roots. A joint targeting an entity outside the selection prevents export. Select a common parent containing both endpoints or disconnect that joint first.

## Placement and identity

| Input | Result |
| --- | --- |
| One root | The returned root has a Transform. Placement replaces its local position. Child transforms remain relative to the copied hierarchy. |
| Multiple roots | A new group is placed at the requested point. Its children retain their offsets from the source scene origin. |
| Entity, component and script slot IDs | Each append allocates fresh IDs. Parent links and internal joint targets follow the new entity map, independent of file order. |
| Asset references and script overrides | Asset handles, field IDs and override values survive. Each append prepares a separate material scope while project caches can share meshes and textures. |

## Append between frames

With a scene already loaded into `XJ::XJSceneManager scenes`, insert this after the successful load in [XJGameStartup](../Examples/Private/XJGameStartup.cpp). The sample handle comes from the [registry](../Resource/Config/AssetRegistry.json). Repack after adding a new template.

```cpp
constexpr XJ::XJAssetHandle player = 1503957021190697477ULL;
auto* a = scenes.InstantiatePrefab(player, {0.0, 0.0, 0.0});
auto* b = scenes.InstantiatePrefab(player, {4.0, 0.0, 0.0});
if (!a || !b || a == b)
    spdlog::error("Could not append two independent Player instances");
```

[InstantiatePrefab](../Core/Private/Runtime/XJSceneManager.cpp) returns a scene-owned root or null. It requires an active, idle manager. Defer requests made during callbacks until the host regains control. [AppendPrefab](../Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp) rejects empty or invalid hierarchies, non-finite positions and calls during script execution. If creation fails partway through, it removes the new entities from that attempt. Two separate calls are independent.

## Regression checks

```powershell
ctest --test-dir build -C Debug -R '^XJPrefabTests$' --output-on-failure --no-tests=error
```

The test covers subtree save/load, external joint rejection, remapped identities, repeated placement, partial rollback, cycles, script execution guards, snapshot restoration and multi-root grouping. Check drag placement, selection and Undo/Redo manually in the editor.
