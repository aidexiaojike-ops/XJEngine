# Projects, assets and scenes

**English** | [简体中文](SceneAssets_CN.md)

[Documentation](README.md) · [Next: Play lifecycle](PlayLifecycle.md)

## Identify the active project

The editor checks `--project`, then `XJ_PROJECT_ROOT`, then the executable directory. The project root must contain `Resource/` directly. Run one command at a time. The first opens the default copy and the second opens the repository template.

```powershell
.\bin\XJEngine.exe --project (Resolve-Path .\bin).Path
.\bin\XJEngine.exe --project (Get-Location).Path
```

| Location | Purpose | What to check |
| --- | --- | --- |
| `Resource/` | Versioned project template | Include the source files, metadata and dependencies you intend to share. |
| `bin/Resource/` | Working assets for the default project | Check modification times after saving. Local edits can prevent a template update from replacing a file. |
| `Saved/Config/` | Personal settings for the default build | Check `imgui.ini` for the window layout and `EditorUI.json` for editor preferences. |

The [default project seeding script](../cmake/SeedDefaultProject.cmake) adds new files. It replaces an existing copy only if it still matches the previous template. The initial sync preserves existing files, and removing a template file leaves the local copy intact. Back up your work before cleaning `bin/`.

**Check the input directory before packaging.** The editor writes to `bin/Resource/` by default. The automated round trip uses the repository’s `Resource/`. Their registries can differ. Follow [Asset caching and packaging](AssetPackaging.md) to select a directory and verify that its sources, sidecars and registry belong to the same project.

## Project physics settings

[Physics.json](../Resource/Config/Physics.json) lives in the active project's `Resource/Config/`. [XJPhysicsSettingsService](../Editor/Private/Services/XJPhysicsSettingsService.cpp) loads it during editor initialization. Close the editor before manual edits so a later matrix save cannot overwrite them with cached settings. Commit the template configuration to share the settings.

| Field | Version 1 contract |
| --- | --- |
| `Version`, `Backend` | Version 1, backend `Jolt`. |
| `World` | `Gravity` contains three finite values. Body, body-pair and contact capacities and temporary allocator bytes must be positive. `MaterialCombine` values 0 through 3 select geometric mean, arithmetic mean, minimum and maximum respectively. |
| `Simulation` | `FixedDeltaTime` is a positive finite number of seconds. `MaxFixedStepsPerFrame` is a positive integer. |
| `Layers` | Omit for the default layers. The encoded object uses lowercase `version`, `names` and `rows` with version 1, 32 nonempty names and 32 unsigned 32-bit masks. The matrix must be symmetric. |

A missing file selects defaults. Parsing or validation errors produce diagnostics and restore the full default configuration. Editing a layer pair in Edit mode writes the complete file atomically before refreshing the UI and preview caches. Check project directory permissions if saving fails.

## Trace a scene by handle

For [PlayerMove.xjscene](../Resource/Scenes/PlayerMove.xjscene), the scene's `asset.handle`, the `handle` in its [sidecar](../Resource/Scenes/PlayerMove.xjscene.xjmeta) and the [registry](../Resource/Config/AssetRegistry.json) key should match. The registry resolves `source` relative to the project's `Resource/` directory.

This read-only check examines the template. Change the first line to `$root = '.\bin\Resource'` to inspect the default copy.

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

Both checks should return `True` and the path should be `Scenes/PlayerMove.xjscene`. If the entry is missing, locate the source file and its original `.xjmeta` together, then use **Content Browser → Refresh** in the target project. Copying the entire registry can introduce references to files that exist only on another machine.

## What a scene preserves

| Data | How it survives a reload |
| --- | --- |
| Scene and entity identity | `asset.handle` identifies the scene file. Entity UUIDs identify objects inside it. Parent links and joint targets use entity UUIDs. Keep these identifiers distinct when copying files. |
| Model instances | In v5, `components.modelInstance` stores the component UUID, model URI and optional material URI. Loading rebuilds generated nodes from the model. |
| Generated nodes | Snapshots omit generated model subtrees. A persistent entity parented to a generated node makes snapshot creation fail. Attach custom objects to the persistent instance root. |
| Physics and rendering | Save joint settings and material references. Body IDs, Vulkan handles and retirement serials belong to their respective runtime instances. |

Follow the data through the [registry scanner](../Core/Private/Asset/Register/XJAssetRegistryScanner.cpp), [scene serializer](../Core/Private/Asset/Serialization/XJSceneAssetSerializer.cpp) and [scene instantiator](../Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp). If the model loads with an unexpected hierarchy, inspect the [GLB importer](../Core/Private/Asset/Importer/XJGltfModelImporter.cpp).

Scene loading resolves asset references through the [render resource manager](RenderResources.md). Cache keys, revisions and material scopes exist only at runtime. When investigating a material undo, verify the restored `.xjmat` before checking the reference used during reinstantiation.

The same `.xjscene` can be a [prefab](Prefabs.md). Opening rebuilds the current scene, while dropping appends a copy. Templates use the Scene type and registry workflow. `Prefabs/` is a folder convention and ordinary scenes can also be appended.

## Restoring entities and cameras

The [editor scene controller](../Editor/Private/Controllers/XJEditorSceneController.cpp) uses `InstantiateInto` to keep the scene address stable while rebuilding entities and their UUID map. Check `TargetSceneModified` after failure to determine whether restoration is needed. See also [runtime scene switching](SceneRuntime.md).

| Operation | Components and identity |
| --- | --- |
| [XJEntityFactory](../Core/Private/ECS/XJEntityFactory.cpp) | `Create` makes an empty entity. `CreateWithTransform` adds a Transform. Use the UUID variants for restoration. The scene registers and destroys entities. The factory holds no ownership. |
| [XJCameraFactory](../Core/Private/Camera/XJCameraFactory.cpp) `Create` | A new camera defaults to local position `(0, 1.5, 3)`, 60° FOV and clip planes 0.1 and 100. Runtime startup uses this path for a fallback `GameCamera` when no primary camera exists. |
| `AddCamera` and `RestoreCamera` | The former keeps the existing Transform or adds one if missing. The latter restores only the camera, including a nonzero saved component UUID, enabled state, mode, target and radius. Both reject duplicate cameras. |

## Regression checks

```powershell
ctest --test-dir build -C Debug -R 'XJ(GltfImporter|ScriptSceneSerialization|PhysicsSerialization)Tests' --output-on-failure --no-tests=error
```

Place a model, save, close and reopen the scene. Check the instance root transform, shared materials and child count. Save again and inspect the diff for duplicate generated subtrees.
