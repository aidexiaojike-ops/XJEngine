# XJEngine developer guides

**English** | [简体中文](README_CN.md)

Start with the [Windows quick start](../README.md#quick-start) to build the editor. These guides follow data from the project on disk through a Play session to GPU cleanup.

| Question | Guide | Try it |
| --- | --- | --- |
| Why is a saved scene missing from Git? How does a model recover its hierarchy? | [Projects, assets and scenes](SceneAssets.md) | Match the PlayerMove handle across three files |
| How do I reuse a selected hierarchy? | [Create and place prefabs](Prefabs.md) | Drop Player twice and check instance isolation |
| How do I build a `.xjpak` and verify startup? | [Asset caching and packaging](AssetPackaging.md) | Pack the sample, check cache behavior and open the default scene |
| Which scene runs during Play? What still runs while paused? | [Play lifecycle and system scheduling](PlayLifecycle.md) | Spawn entities, pause, resume and stop |
| What happens when loading fails or window focus changes? | [Runtime scenes, scripts and input](SceneRuntime.md) | Trace input, scripts and physics through one frame |
| How do I change gravity and the timestep? | [Project physics settings](SceneAssets.md#project-physics-settings) | Compare the active project’s `Physics.json` with the scheduler settings |
| Why won't the door swing? How does a joint find its other endpoint? | [Physics worlds and joints](Physics.md) | Inspect Door, DoorFrame and their collision wireframes |
| Why does a color edit affect another object? Why did a cache lookup miss? | [Render resources and material scopes](RenderResources.md) | Compare instances across two material scopes |
| Why is a light selectable but dark, or a mesh visible only in Wireframe? | [Viewport rendering and lighting](RenderWorld.md) | Compare cameras, draw items and light slots across views |
| When can the renderer release an old viewport texture? | [Vulkan resource retirement](GPUResourceLifetime.md) | Compare timeline serials with queued memory |

## Follow one Play session

1. **Open a scene.** The registry maps asset handles to source files. The scene instantiator builds ECS entities from a snapshot. Check the active project root before investigating a missing reference.
2. **Start Play.** The editor takes a snapshot of the edit scene and builds a separate runtime scene. Scripts and physics operate on that copy. At a breakpoint, check which scene owns the entity.
3. **Stop Play.** The scheduler stops the systems and the editor releases the runtime scene. Submitted draws may still use its resources. Check the device timeline for cleanup progress.

## Run the tests

Run the PowerShell commands in these guides from the repository root. Reuse the generator for an existing build directory. Multi-config generators use Debug below. Single-config generators use the build type selected at configure time.

```powershell
cmake -S . -B build -DXJ_BUILD_EDITOR=ON -DXJ_BUILD_TESTS=ON -DXJ_BUILD_ASSET_EXAMPLES=ON
cmake --build build --config Debug --parallel
ctest --test-dir build -C Debug --output-on-failure --no-tests=error
```

Each guide includes a focused test command. See [Tests/CMakeLists.txt](../Tests/CMakeLists.txt) for target definitions. Check for `Skipped` results, especially on machines without a suitable Vulkan device. Verify window interactions and rendered output in the editor.

To build Core, Platform, examples and tests without the editor, follow [Build without the editor](AssetPackaging.md#build-without-the-editor).

These commands also enable the [asset examples](../Examples/CMakeLists.txt) to register `XJAssetPackageRoundTrip`. Set `-DXJ_BUILD_ASSET_EXAMPLES=OFF` for the regular suite alone.
