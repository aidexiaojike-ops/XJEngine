# Asset caching and packaging

**English** | [简体中文](AssetPackaging_CN.md)

[Documentation](README.md) · [Project files](SceneAssets.md) · [Render resources](RenderResources.md)

## Build and verify the sample

Use PowerShell at the repository root with the [Windows prerequisites](../README.md#quick-start). Both switches default to OFF. The [example targets](../Examples/CMakeLists.txt) link Core and have their own entry points. Building XJPack also builds the project's shaders.

```powershell
cmake -S . -B build -DXJ_BUILD_EDITOR=ON -DXJ_BUILD_ASSET_EXAMPLES=ON -DXJ_BUILD_TESTS=ON
cmake --build build --config Debug --parallel 8
ctest --test-dir build -C Debug -R '^XJAssetPackageRoundTrip$' --output-on-failure --no-tests=error
```

The [round-trip test](../Tests/Asset/XJAssetPackageRoundTrip.cmake) runs XJPack and XJPackageCheck in a unique work directory. It removes that directory on success and leaves failures available for inspection. It does not launch a Vulkan window. To keep the output and exercise startup, run the following after a successful build.

```powershell
$work = Join-Path 'build' ('package-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $work | Out-Null
$pak = Join-Path $work 'Game.xjpak'
.\bin\XJPack.exe .\Resource $pak
if ($LASTEXITCODE -ne 0) { throw 'XJPack failed' }
.\bin\XJPackageCheck.exe $pak (Join-Path $work 'Check')
if ($LASTEXITCODE -ne 0) { throw 'XJPackageCheck failed' }
.\bin\XJGameStartup.exe $pak (Join-Path $work 'Startup')
if ($LASTEXITCODE -ne 0) { throw 'XJGameStartup failed' }
```

| Tool | Expected result |
| --- | --- |
| [XJPack](../Examples/Private/XJPack.cpp) | Creates a new archive from **every regular file** under the supplied resource directory, including unregistered files. Inspect the directory for private or temporary files before sharing. Use `bin/Resource` for local editor content. |
| [XJPackageCheck](../Examples/Private/XJPackageCheck.cpp) | Extracts to `Check/Resource` and logs `Package and CPU cache checks passed`. Exercises all six asset readers, cache reuse, dependency invalidation, retry, script diagnostics and registry removal. |
| [XJGameStartup](../Examples/Private/XJGameStartup.cpp) | Extracts to `Startup/Resource`, opens a 640 × 360 GLFW window and initializes Vulkan. It loads `268435457` with `LoadScene`, publishes input, advances one [runtime update](SceneRuntime.md) of 1/60 second and unloads. `Opened scene` reports the post-update entity count, which can include generated model nodes or a fallback camera in addition to source objects. |

The two consumers set the working directory in their own processes. Both use handles from the [sample registry](../Resource/Config/AssetRegistry.json). For a different project, replace the checker fixtures and startup scene ID. A valid archive can fail a sample-specific check.

## Build without the editor

Use a separate build tree with MinGW. Disabling `XJ_BUILD_EDITOR` skips Editor, ImGui, the XJEngine executable, default project seeding and editor-dependent tests. Platform and Core still use GLFW and Vulkan.

```powershell
cmake -S . -B build/standalone -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug -DXJ_BUILD_EDITOR=OFF -DXJ_BUILD_TESTS=ON -DXJ_BUILD_ASSET_EXAMPLES=ON
cmake --build build/standalone --parallel 8
ctest --test-dir build/standalone --output-on-failure --no-tests=error
```

Use `.\build\standalone\bin\` in place of `.\bin\` for the three tools above. The pack input remains `Resource/` and shaders still build into `Resource/Shader/`. To append the [Player prefab](Prefabs.md) from the package, include `Prefabs/Player.xjscene`, its sidecar, the registry and referenced assets.

## Project ownership and revisions

[XJProjectContext](../Core/Public/Runtime/XJProjectContext.h) owns the registry, CPU asset manager and render manager. Load the registry before requesting assets. A CPU-only check can skip `InitRender`. For a rendered world, pass a live device and the Unlit shader path. Release systems, worlds, scopes and viewports before `ShutdownRender()`, then destroy the device.

[The readers](../Core/Private/Asset/XJAssetSource.cpp) supply Texture, Material, Mesh (built-in TJCube), Model (GLB), Script and Scene definitions. [XJAssetManager](../Core/Private/Asset/XJAssetManager.cpp) returns shared, read-only definitions. Serialize calls on the host main thread. Even a const lookup can populate the cache.

| Operation | Observable behavior |
| --- | --- |
| `GetRevision(h)` | Returns zero for an absent handle. Registry metadata changes advance the revision. File mode also checks source availability, modification time and size on lookup. Package mode assumes the extracted tree stays unchanged. |
| `LoadMaterial(h)` | Records texture dependencies in the standard slots and texture-valued parameters. A later revision check detects a changed texture and invalidates the material definition. Tracking covers one level. |
| `Invalidate(h)` / `InvalidateAll()` | Drop cached entries. A later lookup assigns a fresh revision. Existing shared references remain usable. In rendering code, `Render.InvalidateAsset(h)` also evicts matching mesh and texture cache keys. |
| `TrimUnused()` | Releases definitions held only by the cache while retaining revisions and dependency records. `CachedCount()` counts resident CPU definitions. |

A failed read can be retried. A script with compilation errors can return an asset with diagnostics. Check `IsCompiled()` before starting Play. To trace a stale material, compare its revision before and after invalidating a referenced texture, then reacquire it in the same scope. An existing component retains its old reference until rebound.

## Archive contract and failure recovery

Use [XJPAK001](../Core/Private/Asset/XJPackagedAssetSource.cpp) only with trusted projects. Mount extracts files to disk and then uses the file readers. The format stores plain file bytes without compression, encryption or signatures.

- The eight-byte magic precedes a little-endian 32-bit file count. Each sorted entry contains two little-endian 32-bit lengths (path and payload), then the relative path bytes and file bytes. Limits are 50,000 files, 512 MiB per file and 4 GiB of combined payload.
- Paths allow up to 220 ASCII bytes using letters, digits, spaces, underscores, hyphens, dots and forward slashes. Avoid symlinks, reserved Windows device names, case collisions, empty segments and trailing dots or spaces.
- **Missing registered file** — check `Config/AssetRegistry.json`, including nonempty `imported` paths. Pack and mount both validate the registry. The built-in TJCube uses a mesh URI.
- **Output already exists / Destination must be a new directory** — choose a fresh archive outside the resource tree and a distinct nonexistent directory per extraction. Create the parent first. Discard partial output after a failure and rerun with a new work directory.
