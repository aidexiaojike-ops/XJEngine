# Play lifecycle and system scheduling

**English** | [简体中文](PlayLifecycle_CN.md)

[Documentation](README.md) · [Scene data](SceneAssets.md) · [Physics](Physics.md)

## Observe scene isolation with spawned entities

1. Open [SpawnMeshDemo](../Resource/Scenes/SpawnMeshDemo.xjscene), locate the template entity in the edit scene and enter Play.
2. Focus **Game Preview** and click the left mouse button. [SpawnMesh.xjs](../Resource/Script/SpawnMesh.xjs) copies Mesh Renderer slots attached directly to the template, then adds a dynamic rigid body and box collider to each new entity. A model instance's full hierarchy stays on the template.
3. Pause while the objects fall. Check their positions, resume, then stop. The spawned entities should disappear when the editor returns to the edit scene.

[XJEditorPlayController::Start](../Editor/Private/Runtime/XJEditorPlayController.cpp) checks the editor state and registry identity, then calls [XJSceneManager::CloneScene](../Core/Private/Runtime/XJSceneManager.cpp). Step into `StartScene` to inspect the candidate. The same UUID can identify different objects in each scene.

## Startup checkpoints

| Checkpoint | Expected result | Where to investigate |
| --- | --- | --- |
| `BuildFromScene(editorScene, true)` | Builds an in-memory snapshot without requiring a save to disk | Check serialization diagnostics, parent links and asset references. |
| `XJSceneInstantiator::Instantiate` | The candidate shares the project resource manager with Edit, uses a separate [material scope](RenderResources.md) and requires compiled scripts | Check script errors, registry entries, manager initialization and explicit material references. |
| Camera selection | Uses the primary camera or creates a fallback `GameCamera` in the copy | If the view changes unexpectedly, verify that the primary camera survived the snapshot. |
| System registration | Prepares physics, scripts and extension systems in order. The scheduler starts and stops them. | Look for a factory returning null or a failed registration. |

Play and standalone startup share the [runtime scene manager](SceneRuntime.md). The editor clones an in-memory snapshot. [XJGameStartup](AssetPackaging.md) loads a handle from the packaged registry and runs the script and physics phases below for one frame.

## When scripts can observe physics results

The [scheduler](../Core/Private/ECS/System/XJSystemScheduler.cpp) runs one `OnUpdate` pass followed by zero or more `OnFixedUpdate` passes as accumulated time allows. Each pass follows phase order. Use these checkpoints during a fixed step.

| Phase | What to observe |
| --- | --- |
| `PrePhysics` | The [script system](../Core/Private/ECS/System/XJScriptSystem.cpp) runs fixed updates. Scripts queue commands such as forces before simulation advances. |
| `Physics` | The [physics system](../Core/Private/Physics/XJPhysicsSystem.cpp) executes commands, steps the world, writes back poses and delivers contacts to the [script physics service](../Core/Private/Script/Host/XJEcsScriptPhysicsService.cpp). |
| `PostPhysics` | Register systems here to read poses before the default phase. The physics system itself delivers contacts after stepping. |
| `Default` | Systems registered by Play system factories can now read the updated transforms. |

For example, a script that pushes a door and immediately reads its Transform sees the pose from before the step. Inspect the door's world pose after `WriteBackTransforms()` to see the effect of the force.

Before Play starts, the scene manager applies the timestep and step budget from [project physics settings](SceneAssets.md#project-physics-settings) through `SetConfig`, resetting the accumulator. Scripts and physics share this schedule. The scheduler rejects changes while running or when settings are invalid, preserving the previous configuration. Restart the editor after manual file edits.

The [default configuration](../Core/Public/ECS/System/XJSystemScheduler.h) uses 60 fixed steps per second, caps frame delta at 0.25 seconds and allows up to eight steps per frame. Starting with an empty accumulator, a 0.2-second frame produces about 12 steps of work. The scheduler runs eight at most, discards excess whole steps and retains the fractional remainder. If you see `Fixed update budget exceeded`, compare frame time with physics step time to locate the slowdown.

## Pause, deletion and shutdown

- **Deferred deletion.** The scheduler runs a safe point after the regular update pass and after each fixed pass. Resolve entities by scene and UUID again after a safe point to avoid stale pointers.
- **Pause.** The controller keeps the runtime scene and suspends scheduler updates. It still synchronizes script slots and flushes queued entity deletions.
- **Stop.** The controller calls `UnloadScene()`. The scheduler stops systems in reverse creation order, keeping physics available during script teardown. The manager caches the final script statistics and releases the runtime. The controller returns to Edit once the scene is gone.

## Regression checks

```powershell
ctest --test-dir build -C Debug -R 'XJ(SystemSchedulerPhase|ScriptHostServices|PhysicsSystem)Tests' --output-on-failure --no-tests=error
```

Run Play → Stop twice. Compare initial entity counts and camera positions on the second run. If input is unresponsive, check the Playing state, foreground application and Game Preview focus.
