# Runtime scenes, scripts and input

**English** | [简体中文](SceneRuntime_CN.md)

[Documentation](README.md) · [Play scheduling](PlayLifecycle.md) · [Standalone startup](AssetPackaging.md)

## Choose the scene entry point

One [XJSceneManager](../Core/Public/Runtime/XJSceneManager.h) manages one active runtime world per host. The project registry, asset and render services must outlive that world. The editor also keeps an edit scene that its tools and viewports borrow.

| Entry point | Input and ownership | Failure behavior |
| --- | --- | --- |
| `LoadScene` | Loads a registered scene handle through the project's CPU cache. The standalone example uses this route. | An invalid handle, failed load or failed startup leaves the active runtime in place. |
| `CloneScene` | Play builds a snapshot of the current edit scene, including unsaved changes and excluding inactive entities. The copy gets its own material scope and entity map. | The editor enters Playing only after the new runtime starts. |
| `InstantiateInto` | Rebuilds a caller-owned scene in place, preserving the scene address for editor tools. It does not start a scheduler. | Inspect `TargetSceneModified`. Validation may fail before replacement, or failure may follow removal of the old entities. Reacquire entity references after a rebuild. |
| `InstantiatePrefab` | [Append a copy](Prefabs.md) between frames. The active scene stays in place and the call returns the new root. | Returns null while busy or without an active scene. A failed append rolls back only that attempt. |

[StartScene](../Core/Private/Runtime/XJSceneManager.cpp) prepares a candidate, validates physics settings and compiled scripts, selects a camera, registers systems and starts the scheduler. Only then does the candidate replace the active world. After a successful switch, query `GetScene()` and `GetCamera()` again. A matching UUID does not extend the lifetime of an old pointer.

Register extension factories before loading or after unloading. During a system callback, a nested load or clone returns false and an unload request is ignored. Record the desired change in the host and apply it between frames. The manager does not queue it for you.

## Application frame lifecycle

[XJApplication](../Core/Private/XJApplication.cpp) owns the window, input collector and render context. It polls events, samples input, publishes frame ID and time, then calls `OnBeginFrame`, `OnUpdate`, `OnEndFrame` and `OnRender` in order. Application-level `bPaused` skips only `OnUpdate`. The editor handles [Play pause](PlayLifecycle.md) separately.

[XJEditorApplication](../Src/XJEditorApplication.cpp) calls `BeginUI` and `EndUI` at the frame boundaries and shuts down the editor in `OnDestroy`. The host releases scenes and render resources before the application destroys the render context and window. The standalone example below drives the scene manager directly.

## Run one frame

This excerpt belongs inside a bool-returning host function with a live GLFW `window`, a loaded registry and initialized `project.Render`. The sample uses default physics settings. To match a configured editor session, pass the same `XJPhysicsSettings` as the third argument to `LoadScene`.

```cpp
XJ::XJSceneManager scenes;
if (!scenes.LoadScene(268435457, project.Render))
    return false;

XJ::XJInput input;
input.SetWindow(&window);
constexpr float dt = 1.0f / 60.0f;
window.PollEvents();
input.Update(dt);
scenes.BeginStatisticsFrame(1);
scenes.PublishScriptInput(input.GetInputState(), true);
scenes.Update(dt);
scenes.UnloadScene();
return true;
```

For a continuous host, keep the input collector and scene manager alive, repeat the polling through update steps with advancing frame IDs, and unload on exit. [XJGameStartup](../Examples/Private/XJGameStartup.cpp) performs one update without a continuous rendering loop. It waits for the device at shutdown, after the world is released.

## Trace a script slot

1. [XJScriptSystem](../Core/Private/ECS/System/XJScriptSystem.cpp) adapts scheduler callbacks to a scene-local [XJScriptManager](../Core/Private/Script/Runtime/XJScriptManager.cpp). Compiled assets can be shared. Each slot keeps independent instance fields.
2. [XJScriptFactory](../Core/Private/Script/Runtime/XJScriptFactory.cpp) checks the reference type and compilation result, initializes bytecode defaults, then applies overrides by nonzero stable public field ID. If a slot fails after a field edit, check the saved ID, field visibility and value type. Reordering fields alone preserves matching IDs.
3. After the regular update pass and each fixed pass, the scheduler's safe point flushes queued entity destruction and synchronizes slots. Synchronize on the main thread outside VM execution. During Pause, the editor synchronizes slots and flushes deletions without stepping simulation.

## Diagnose missing input

- [XJInput](../Core/Private/Input/XJInput.cpp) belongs to the application. Changing windows resets its snapshot. Losing focus clears input and consumes pending scroll. The first focused sample establishes held states without synthesizing press or release edges.
- [Editor input routing](../Editor/Private/Input/XJEditorInputBindings.cpp) requires Game Preview focus and rejects input while text entry, an active ImGui item or a popup captures interaction. Play must also be running. The [script input service](../Core/Public/Script/Host/XJScriptInputSnapshotService.h) resets the snapshot when disabled or unfocused.
- To verify, hold a movement key, switch windows and return. A held state can resume, but a new press should require releasing and pressing again. Also check Pause and a focused text field.

## Regression checks

```powershell
ctest --test-dir build -C Debug -R '^XJ(ScriptSystem|ScriptHostServices|SystemSchedulerPhase|TransformIntegration|PhysicsSystem)Tests$' --output-on-failure --no-tests=error
```

These tests cover the underlying systems. Run the [packaged startup check](AssetPackaging.md) separately. For a host-level failure check, load a valid scene, attempt `LoadScene(0, project.Render)` between frames and confirm that it returns false and the previous scene still updates.
