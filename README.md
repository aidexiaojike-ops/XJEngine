# XJEngine

<div align="center">

**English** &nbsp;&nbsp;|&nbsp;&nbsp; **[简体中文](README_CN.md)**

</div>

[![License](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Platform-Windows-brightgreen)](https://github.com/aidexiaojike-ops/XJEngine)
[![C++](https://img.shields.io/badge/C++-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![Vulkan](https://img.shields.io/badge/Renderer-Vulkan-orange.svg)](https://www.vulkan.org/)
[![CMake](https://img.shields.io/badge/CMake-3.28+-yellow.svg)](https://cmake.org/)

XJEngine is an experimental C++20 game engine and editor built on Vulkan and EnTT. It includes a schema-driven material pipeline, asset and scene persistence, a built-in scripting language, and an ImGui editor.

**Current build path: Windows.** The SDK setup and runtime DLL handling expect a Windows Vulkan SDK layout; Linux and macOS are not ready-to-build targets. Transform Gizmos support **handle picking, hover highlighting and transactional single-axis move, rotate and scale dragging**; plane/free movement, snapping and operation switching are not implemented yet.

## Contents

- [Features](#features)
- [Quick Start](#quick-start)
- [Developer guides](Docs/README.md)
- [Build Configuration](#build-configuration)
- [Editor Workflow](#editor-workflow)
  - [Create and place prefabs](Docs/Prefabs.md)
  - [Import and place GLB models](#import-and-place-glb-models)
  - [Viewport render modes and wireframes](#viewport-render-modes-and-wireframes)
- [Architecture](#architecture)
- [Project Structure](#project-structure)
- [API Examples](#api-examples)
- [Tests](#tests)
- [Performance and Diagnostics](#performance-and-diagnostics)
- [Current Limitations](#current-limitations)
- [Roadmap](#roadmap)
- [Development and Contributions](#development-and-contributions)
- [License](#license)

## Features

| Area | Implemented capabilities |
|------|--------------------------|
| **Vulkan rendering** | Off-screen Scene/Game targets, depth buffers, GLSL-to-SPIR-V builds, swapchain acquire/present and resize handling, deferred GPU resource release with live counters |
| **ECS and transforms** | EnTT entities/components, stable UUID lookup, hierarchy-aware local/world transforms, checked quaternion/TRS edits |
| **Materials and lighting** | JSON shader schemas, SPIR-V reflection, Unlit/Lit surface materials, directional/point/spot lights, material and pipeline caches |
| **Assets and scenes** | Separate Model, Mesh and GPU resources; binary glTF (`.glb`) node hierarchy and shared mesh data; `.xjmeta` metadata and `.xjscene` v5 model references |
| **Built-in scripting** | `.xjs` lexer/parser/compiler, bytecode verification, execution limits, typed values, host services, ECS lifecycle and live slot synchronization |
| **Editor panels** | Hierarchy, Inspector, Content Browser, Console, Scene/Game Preview, docking and detached ImGui windows |
| **Local/World editing** | Scene toolbar space switch, Inspector numeric editing, rejection feedback, snapshot-based Undo/Redo |
| **Transform Gizmo interaction** | Nine-part Local/World Gizmo with approximately constant screen size, handle picking, hover/active highlights and single-axis move, rotate and scale dragging with one-shot commit/cancel and Undo |
| **Scene helpers** | Adaptive world grid, light and camera wireframes, selected-mesh outline, AABB + triangle and camera-wireframe picking, picked-surface orbit pivot |
| **Viewport display** | Independent FinalScreen and mesh Wireframe modes for Scene/Game Preview; separate collision wireframe, performance stats and frame-time graph controls |
| **Play mode** | Runtime scene cloning, Play/Pause/Resume/Stop, runtime inspection and script-slot mutations without editing the source scene |
| **Physics** | Jolt simulation in Play; scene-persisted rigid bodies, compound colliders, character controllers and joints; Inspector authoring for Fixed, Hinge, Point and Distance joints; editable shapes, render-mesh collision, 32-layer collision matrix, queries, contact events and collision wireframes |
| **Diagnostics** | spdlog-backed Console, viewport performance snapshots, frame history and material upload statistics |

## Quick Start

### Prerequisites

- Windows 10/11 x64 with a Vulkan **1.2 or newer** loader and a GPU driver exposing Vulkan **1.2 or newer** with `timelineSemaphore` support.
- A C++20 compiler. Visual Studio 2022 with **Desktop development with C++** is the recommended setup for the commands below.
- **CMake 3.28 or newer**. The top-level file still declares 3.10, but the bundled EnTT dependency requires 3.28.
- A Windows Vulkan SDK, or network access for CMake's automatic SDK download. Other dependencies, including Jolt Physics 5.7.0, are included under `ThirdParty/`.

Run these commands in PowerShell from the directory where you want to clone the project:

```powershell
git clone https://github.com/aidexiaojike-ops/XJEngine.git
cd XJEngine
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\bin\XJEngine.exe
```

If `build/` already uses another generator, keep that generator or choose a different build directory instead of reusing an incompatible CMake cache. For Visual Studio's multi-configuration generator, select Release with `--config Release`, not `CMAKE_BUILD_TYPE`.

The first configure may download a large Vulkan SDK installer and take several minutes. The SDK does not replace the GPU vendor's graphics driver.

## Build Configuration

### Vulkan SDK resolution

[`cmake/SetupVulkanSDK.cmake`](cmake/SetupVulkanSDK.cmake) searches in this order:

1. A valid SDK at the `VULKAN_SDK` environment variable.
2. The local cache at `ThirdParty/VulkanSDK` (overridable with `XJ_VULKAN_SDK_LOCAL_DIR`).
3. Download and local installation of the Windows LunarG Vulkan SDK **1.3.283.0**.

The resolved SDK must contain `Include/vulkan/vulkan.h`, `Lib/vulkan-1.lib`, `Bin/glslc.exe`, and `Dll/vulkan-1.dll`. For offline builds, install a complete SDK first and set `VULKAN_SDK` or the local-cache path.

| Setting | Purpose | Default |
|---------|---------|---------|
| `XJ_BUILD_EDITOR` | Build Editor, ImGui and XJEngine and seed the editable default project | `ON` |
| `XJ_JOLT_OPTIMIZE_DEBUG` | Apply `-O2` only to Jolt in Debug builds with GCC or Clang outside MSVC mode. Turn off to [step through Jolt](Docs/Physics.md#regression-checks). | `ON` |
| `XJ_BUILD_TESTS` | Build and register first-party CTest tests | `OFF` |
| `XJ_BUILD_ASSET_EXAMPLES` | Build `XJPack`, `XJPackageCheck` and `XJGameStartup`. Enable tests too for the package round trip. | `OFF` |
| `XJ_VULKAN_SDK_LOCAL_DIR` | Local Windows SDK cache | `ThirdParty/VulkanSDK` |
| `XJ_VULKAN_SDK_URL` | SDK installer/archive download URL | Windows SDK 1.3.283.0 installer |
| `XJ_VULKAN_DOWNLOAD_TIMEOUT` | Download timeout in seconds | `1800` |

For example, increase the download timeout with:

```powershell
cmake -S . -B build -DXJ_VULKAN_DOWNLOAD_TIMEOUT=3600
```

`XJ_BUILD_EXAMPLES`, `XJ_ENABLE_VALIDATION`, and `XJ_USE_IMGUI` are **not** current project build options.

### Output and project paths

The table assumes the default editor build. With `-DXJ_BUILD_EDITOR=OFF`, executables and runtime libraries go to `bin/` inside the build directory. Editor tests and default project seeding are skipped. See [Build without the editor](Docs/AssetPackaging.md#build-without-the-editor).

| Path | Purpose |
|------|---------|
| `bin/XJEngine.exe` | Editor executable; Debug and Release share `bin/` |
| `Resource/` | Version-controlled project template |
| `Resource/Shader/*.spv` | Shader build output alongside source GLSL and shader assets |
| `bin/Resource/` | Editable assets for the default project |
| `bin/Resource/Config/AssetRegistry.json` | Default project's asset registry |
| `bin/Resource/Scenes/Default.xjscene` | Default project's starting scene |
| `bin/Resource/.xj-project-initialized` | Source hashes used for template synchronization |
| `Resource/Config/EditorUI.json` | Source template for initial editor UI settings |
| `Resource/Config/Physics.json` | Project physics settings for the world, fixed timestep, step budget and collision matrix |
| `Saved/Config/EditorUI.json` | Per-user editor UI state |
| `Saved/Config/imgui.ini` | Per-user ImGui layout |

The `PrepareDefaultProject` build target runs after shader compilation and seeds `bin/Resource/` from `Resource/`. It copies new template files and updates an existing copy only if it still matches the previous template version. The first sync preserves any files already present. Later builds preserve modified copies and do not mirror deletions. Back up content authored in `bin/Resource/`; edits there do not update the repository template.

The editor resolves its project root in this order: `--project` > `XJ_PROJECT_ROOT` environment variable > executable directory. Pass the directory **containing `Resource/`**, not `Resource/` itself:

```powershell
.\bin\XJEngine.exe --project "E:\Projects\MyXJProject"
```

For the default build, UI state lives in `Saved/Config/` beside `bin/`. On first launch the editor uses the previous layout if present, otherwise the project's `Resource/Config/` templates. Other explicitly selected projects use their own `Saved/Config/`.

#### Share assets created in the default project

`bin/` is ignored by Git. Scripts, scenes and materials saved with the default launch stay in `bin/Resource/`. Rebuilding does not copy them back into the repository.

1. Save your work in the editor. Copy only the assets you intend to share, along with any assets they depend on, from `bin/Resource/` to the corresponding paths under the repository's `Resource/`. Keep each asset beside its `.xjmeta` file so references can retain their handles.
2. Launch the editor with `--project` pointing to the repository root. Use **Content Browser → Refresh** to rescan that project's assets and save its registry. Open the copied scene in this project and verify that its scripts, materials and models still resolve.
3. Commit the selected source assets, their `.xjmeta` files and any related changes to `Resource/Config/AssetRegistry.json`. Do not copy the registry wholesale from `bin/Resource/`: it can contain entries for assets that are only on your machine.

### Package and check the sample project

Run these commands from the repository root. The test packs the repository's `Resource/` tree into a `.xjpak`, extracts it to a fresh directory and checks the registry, six asset types and CPU caching. Edits under the default editor project's `bin/Resource/` stay outside this test.

```powershell
cmake -S . -B build -DXJ_BUILD_EDITOR=ON -DXJ_BUILD_ASSET_EXAMPLES=ON -DXJ_BUILD_TESTS=ON
cmake --build build --config Debug --parallel 8
ctest --test-dir build -C Debug -R '^XJAssetPackageRoundTrip$' --output-on-failure --no-tests=error
```

See [Asset caching and packaging](Docs/AssetPackaging.md) for commands and format limits. Run `XJGameStartup` separately to verify Vulkan initialization, scene loading and one frame of script and physics updates. It logs the runtime entity count and unloads the scene without starting a continuous game loop.

## Editor Workflow

### Scene and asset editing

1. Select entities in **Hierarchy** or click scene geometry or a camera wireframe in **Scene Preview**. Geometry picking uses world-space AABB filtering followed by CPU ray-triangle tests.
2. Use **Inspector** for component values, material parameters, cameras, lights and script slots. Hierarchy supports entity creation, deletion, renaming and toggling an entity's active state. Parent inactivity affects descendants, and inactive entities are omitted from the Play clone.
3. Use **Content Browser** for asset operations. Drag a Mesh into Scene Preview for a single mesh entity, or drag a Model to create a model instance. External file drops are handled separately by the import controller.
4. Save scenes as `.xjscene`. Scene and material edits participate in snapshot-based Undo/Redo, with up to 100 history entries.

### Create and place prefabs

1. Select a hierarchy root in Edit mode. Right-click the destination folder in **Content Browser** and choose **Create Asset → Prefab from Selection**. Export uses the v5 `.xjscene` format. Disconnect joints targeting entities outside the subtree or select a common parent.
2. Drag [Player.xjscene](Resource/Prefabs/Player.xjscene) or another scene asset into **Scene Preview** to append a copy at the drop point. Double-click to open the scene. Multiple roots get a new group that preserves their relative positions.
3. Each append assigns new entity, component and script slot IDs and redirects internal joints to the copied endpoints. Saved copies are independent of subsequent template hierarchy edits. At runtime, call `XJSceneManager::InstantiatePrefab` between frames. See [examples and rollback behavior](Docs/Prefabs.md).

### Import and place GLB models

1. Import a `.glb` into the project or place it under `Resource/` and refresh the registry. In Content Browser it appears as **Model**, even if the file lives under `Resource/Mesh/`. The bundled Cube, Monkey and Plane GLBs are examples.
2. In Edit mode, drag the Model from **Content Browser** into **Scene Preview**. The editor creates and selects an instance root at the drop position. To use an existing entity, use **Select Mesh or Model** in its **Mesh Renderer** inspector or drag the asset onto **Drop Mesh or Model Here**.
3. Move, rotate or scale the instance root to edit the whole model. Picking any generated mesh node selects that root; the selection outline covers the instance meshes. The root exposes one optional engine material override shared by all its submeshes. Generated nodes are hidden from the authoring hierarchy and are not separately editable.
4. Save and reopen the scene, or enter Play. The engine rebuilds the generated node hierarchy from the referenced GLB. [`TestSwitchScene.xjscene`](Resource/Scenes/TestSwitchScene.xjscene) contains multiple instances of the same model. Keep the `.glb`, its `.xjmeta` and the scene references together when moving project assets.

When deleting assets in Content Browser, the editor checks the current editing scene and registered saved scenes for references. The Console reports the scene, entity and field when a reference blocks deletion. Texture deletion also checks material parameters, including schema-defined texture parameters; an unreadable dependency blocks deletion rather than being treated as unused.

### Local/World Transform editing

- Click **Local/World** in the Scene toolbar to switch Gizmo orientation and, in Edit mode, the Inspector coordinate space. The switch is available for editable runtime selections too, but their Inspector fields stay local. Switching is disabled during a Gizmo drag and changes neither scene data nor Undo history.
- Transform snapshots use double precision. Field-specific requests preserve untouched local components.
- World rotation is composed from normalized quaternions independently of scale. World scale is non-negative **lossy scale** (world matrix axis lengths), not signed local scale; world-scale edits preserve local reflection signs.
- Services validate a temporary candidate before applying an edit. Rejected edits show an entity/space-specific reason and leave the scene, dirty flag and Undo/Redo history unchanged. No-op edits also create no history entry.
- Component copy/paste always uses **Local TRS**. During Play/Pause, entities without a Rigid Body, Collider or Character Controller can be moved, rotated and scaled with the Scene Gizmo or edited in the Inspector's local Transform fields. Light intensity can also be adjusted at runtime. These changes affect only the runtime clone and do not enter editor Undo/Redo history.

### Transform Gizmo interaction

Selecting an entity with a valid Transform in an editable scene displays a unified nine-part Gizmo in **Scene Preview**:

- Three move arrows, three rotation rings and three scale boxes, colored by X/Y/Z axis.
- The origin follows the entity's **world position**. **Local** uses its pure world rotation; **World** aligns with global XYZ axes. Object scale does not distort the Gizmo geometry.
- Projection and viewport dimensions determine a uniform world scale, targeting an approximately **110-pixel screen radius** rather than a fixed world-space size.
- Solid, unlit, double-sided triangles render without depth testing or depth writes, so scene geometry does not occlude the Gizmo.
- During Play/Pause, it is shown only for runtime entities whose Transform is editable. Invalid selections or frame/projection inputs skip drawing. It is not added to Game Preview.

To edit the selected entity:

1. Choose **Local** or **World**, then hover a handle: the hovered part turns **yellow**.
2. Hold the **left mouse button** on a handle and drag; the active handle turns **orange**. Start without Alt or the right/middle mouse buttons held, which are reserved for camera gestures.
3. Release to commit. In Edit mode, one drag produces at most **one Undo entry** and marks the scene dirty only if the final local pose changed. Intermediate previews do not add history or dirty the scene. Runtime drags never create editor history.
4. Press **Escape** to cancel and restore the original local TRS without adding history or changing the dirty flag. Application focus loss, popups, invalid pointer/image/button state, selection/settings mismatches, a parent or hierarchy change, or camera/image-region changes also cancel. **Undo/Redo shortcuts during a drag cancel that drag** and are consumed instead of applying history. Scene switching/detachment and entering Play cancel the interaction before proceeding.

Operation behavior:

- **Move** follows a single arrow and computes a world-space position target. **Rotate** follows a single ring; each target is a normalized quaternion built from the initial orientation around the Local or World ring axis. Sampling accumulates the **unwrapped** delta angle, so passing ±180° stays continuous. **Scale** follows a single axis box with a positive exponential factor derived from drag distance, clamped to `1e-4`–`1e4`, so scaling never crosses zero; Local edits the local axis and World edits the non-negative lossy world scale, preserving local reflection signs.
- A ring nearly edge-on to the view, or a move/scale axis nearly facing the camera, cannot start a drag; change the viewing angle as prompted. A temporarily invalid ray intersection keeps the last valid result, and release still commits it.
- Dragging freezes the starting camera/projection, the chosen handle and its constraint, and always recomputes from the start snapshot rather than accumulating deltas. The drag records the complete local TRS plus world pose and the nearest transformed ancestor's matrix/rotation and structure revision; a mismatch cancels the drag instead of applying a stale preview.
- Gizmo input capture blocks scene selection, camera controls and viewport asset drops. Ordinary scene/asset/space-change requests during a captured gesture are discarded, not queued for release; saving is blocked while a preview is active. If the original pose cannot be restored on cancellation, the editor logs a warning and marks the scene dirty rather than reporting a clean scene.
- Editing is single-handle and single-entity. Plane/free movement, multi-axis handles, snapping, numeric entry during a drag, a Move/Rotate/Scale operation switch and multi-selection editing are not implemented.

### World grid and viewport display

- Scene Preview draws a world grid with adaptive **1/2/5-series spacing**, at least **1 meter**, X/Z coordinate labels, ticks, spacing text and edge fading.
- The grid uses depth testing but does not write depth. Layout follows the camera and viewport; invalid camera poses skip the grid rather than reuse a cached view.
- Grid, light and camera wireframes, the selected-mesh outline and Transform Gizmos are Scene-only helpers; Game Preview renders without these editor passes. Hierarchy can create an empty entity or a Camera entity.

### Viewport render modes and wireframes

Open **Display → Rendering Mode** in **Scene Preview** or **Game Preview**. The mode is set per viewport, so you can inspect mesh topology in Scene while keeping the shaded view in Game, or switch only Game to Wireframe during Play. This is a display setting; it does not change materials, mesh assets, the saved scene or simulation.

| Control | What it shows | When to use it |
|---------|---------------|----------------|
| **FinalScreen** (render mode) | Normal shaded rendering through the Base and Surface material systems | Check materials and lighting, or return to the default view |
| **Wireframe** (render mode) | Edges of render-mesh triangles, including internal triangulation; replaces the normal filled mesh draws in that viewport | Inspect imported topology, triangulation and submeshes |
| **Collision wireframe** (separate checkbox) | Physics shapes, not the render mesh; can be overlaid in either render mode | Compare colliders with the visible geometry, or inspect live collision shapes in Game during Play |

**Quick check:** Open a scene with a mesh, such as [`SpawnMeshDemo.xjscene`](Resource/Scenes/SpawnMeshDemo.xjscene). Switch Scene to **Wireframe** and leave Game on **FinalScreen**. Look for triangle diagonals on the mesh; Game should remain shaded. To compare shapes, open [`PlayerMove.xjscene`](Resource/Scenes/PlayerMove.xjscene), enable **Collision wireframe** in Game and enter Play. A collider and the corresponding mesh need not have the same edges. Select **FinalScreen** again to restore filled draws; uncheck the collision overlay separately.

Scene grid, selection outlines, light/camera helpers and Transform Gizmos remain separate passes and can still be visible in Wireframe mode. The mesh pass depth-tests its lines against existing depth but does not write depth or draw a filled mesh depth prepass. Back-side edges can therefore remain visible; this is a topology view, not hidden-line rendering or a silhouette-only view. **BaseColor**, **LinearDepth**, **WorldNormal** and **Lighting** are still disabled.

### Play mode and scripts

- Play clones the editing scene into a runtime scene; Pause/Resume control simulation and Stop restores the editor selection.
- Runtime Hierarchy/Inspector read runtime snapshots. Script components/slots can be added or removed, enabled/disabled and replaced through runtime requests; synchronization occurs at scheduler safe points, including while paused.
- Script input requires **Playing**, focused Game and application windows, and no active UI control, text input or popup. Press/release edges are Update-only and suppressed on focus acquisition.
- Saving `.xjs` source reports the save result and compiler diagnostics to Content Browser. A successful disk save can still contain compile errors; Play preflight rejects invalid scripts. The script editor clears its dirty state only after a successful save response.

### Physics setup and demos

- In Edit mode, add **Collider** in Inspector (a box by default). Use **Add Shape** to build a compound collider from boxes, spheres or capsules, with per-shape offsets and rotations and a shared sensor flag. **Render Mesh** uses the entity's mesh as triangles for static/kinematic bodies or a convex hull for dynamic bodies. A collider alone creates a static body; add **Rigid Body** to configure motion, mass, damping, gravity, friction, restitution, sleep, CCD and axis locks.
- Use **Collision Layer** on a collider to select a layer or leave it on **Automatic**. In **Game Preview → Collision Layers → Project collision matrix**, edit which of the 32 layers interact. The symmetric matrix is saved to [`Resource/Config/Physics.json`](Resource/Config/Physics.json) and applied on the next Play.
- Add **Character Controller** for a capsule driven by `Character.Move` from script. It supplies its own collision shape and cannot be combined with a Rigid Body on the same entity. Open [`PlayerMove.xjscene`](Resource/Scenes/PlayerMove.xjscene), enter Play, focus **Game Preview**, and use WASD or the arrow keys to move and push dynamic bodies with [`PlayerPush.xjs`](Resource/Script/PlayerPush.xjs).
- Save rigid bodies, colliders, character controllers and joints in `.xjscene`. Play simulates a clone at 60 Hz by default: scripts run `OnFixedUpdate`, physics applies queued commands, steps Jolt, writes poses back to Transform and publishes contacts. On Stop, script teardown runs before the physics world is released.
- Use **Display → Collision wireframe** in Scene or Game Preview to inspect collision shapes. Scene Preview displays the authored shapes; Game Preview displays live physics during Play. **Display → Performance stats** in Game Preview shows total and active bodies, character count, and last/peak fixed-step time.
- Open [`SpawnMeshDemo.xjscene`](Resource/Scenes/SpawnMeshDemo.xjscene), enter Play, focus **Game Preview**, then left-click. [`SpawnMesh.xjs`](Resource/Script/SpawnMesh.xjs) copies a direct Mesh Renderer's slots, not a Model instance hierarchy, and adds a dynamic rigid body with a box collider. Edit the script slot's `count`, `interval`, `mass`, `spawnPosition` and `halfExtent` fields to vary the result. Stop discards the spawned entities.

#### Configure project physics

The editor loads [Physics.json](Resource/Config/Physics.json) from the active project at startup. A default launch uses `bin/Resource/Config/Physics.json`. Close the editor before manual changes, then relaunch and enter Play. Each scene stores its own entity components and shares these project settings.

| Field | Template values and usage |
| --- | --- |
| `World` | Gravity defaults to `[0, -9.81, 0]`. Set capacities for bodies, body pairs and contact constraints, temporary allocator bytes, worker count and material combination here. |
| `Simulation` | `FixedDeltaTime` is in seconds and defaults to about 1/60. `MaxFixedStepsPerFrame` defaults to 8. Scripts and physics share a timestep. The scheduler drops excess whole steps beyond the budget. |
| `Layers` | The template omits this optional field and uses the default matrix. Editing a pair in Edit mode saves the complete configuration atomically. Previews refresh only after a successful save. |

For 120 Hz, set `Simulation.FixedDeltaTime` to `0.008333333333333333`. With an eight-step budget, a frame can simulate up to about 67 ms. If `Fixed update budget exceeded` recurs, compare frame time with physics step time.

#### Physics joints

1. In Edit mode, select entity A and choose **Inspector → Add Component → Physics Joint**. Leave **Enabled** checked, choose **Fixed**, **Hinge**, **Point** or **Distance**, and select the second entity in **Other entity (B)**. Both entities must be active and produce physics bodies in Play. A Collider without a Rigid Body can serve as a static endpoint. **Not connected** creates no constraint; it does not attach the joint to the world. At least one endpoint must be non-static.
2. Set **Local anchor A** and **Local anchor B** relative to their respective entities. The anchors are transformed into world space using each entity's full world transform, including scale.
3. For **Hinge**, set **Hinge axis (A)** and **Reference direction (A)** in A's local space. Neither vector can be zero, and they cannot be parallel. The Inspector uses degrees: `-180° ≤ min ≤ 0° ≤ max ≤ 180°`, with `min < max`. For **Distance**, each bound accepts a nonnegative distance or `-1` to use the anchor separation at creation. When both bounds are explicit, the minimum must not exceed the maximum.
4. Save the scene and enter Play to test the constraint. To try the included example, open [`PlayerMove.xjscene`](Resource/Scenes/PlayerMove.xjscene), enter Play, focus **Game Preview**, and hold **A/D** or the **Left/Right Arrow** keys. [`Door.xjs`](Resource/Script/Door.xjs) applies force along world Z while the dynamic `Door` swings about the local Y axis against the static `DoorFrame`, with limits of ±60°. These keys also move the player in this scene. Stop discards the simulated poses and returns to the authored scene.

## Architecture

```text
Application -> Scene / ECS -> Camera and Material Systems
            -> Off-screen Render Targets -> Editor Frame Renderer -> Swapchain

UI View -> Request -> Controller / Service -> ECS or render state
        <- ViewModel snapshots <-----------+

File / extracted package -> XJAssetManager (CPU) -> XJRenderResourceManager -> GPU
```

### ECS, transforms and cameras

- `XJEntity` validates scene lifetime tokens; scenes maintain UUID-to-EnTT lookup and reject duplicate UUIDs. Engine/editor entities use a reserved UUID range.
- `XJTransformComponent` keeps local TRS private, normalizes quaternion rotation and exposes degree-based XYZ Euler accessors (`Rx * Ry * Rz`). Checked setters return `XJTransformStatus`; failed writes are atomic.
- World evaluation checks parent chains for cycles and non-finite values. GPU and picking consumers check float representability after double-precision evaluation.
- Cameras use world position/rotation, local forward `-Z` and up `+Y`. View-matrix reads do not mutate ECS or orbit settings; Free/Orbit controllers submit checked world-pose changes.
- The scene writer emits **v5**, including model instance references. The reader accepts v2–v5; v2/v3 camera migration still converts legacy yaw/pitch poses to parent-relative transforms. Reading an older scene version does not convert old GLB Mesh references to Model instances.
- [XJSceneManager](Core/Private/Runtime/XJSceneManager.cpp) manages runtime worlds for Play and standalone startup. `CloneScene` includes unsaved edits. `LoadScene` resolves an asset handle. Both replace the active world only after successful startup. The editor uses `InstantiateInto` for in-place reconstruction. See [Runtime scenes, scripts and input](Docs/SceneRuntime.md).
- `XJEntityFactory` creates empty entities or entities with a Transform. `XJCameraFactory` separates new camera creation, attachment to an existing entity and restoration from scene data.
- `XJSystemScheduler` provides transactional Start/Stop, fixed-step updates with a per-frame cap, and safe-point callbacks for deferred runtime mutations. `XJInput` exposes keyboard/mouse held/pressed/released snapshots and axis queries.
- Each application owns its `XJInput` collector. Losing focus clears the snapshot and consumes pending scroll. The first sample after focus returns treats held keys as a baseline without generating fresh presses.
- The scheduler runs updates in `PrePhysics → Physics → PostPhysics → Default` order, preserving registration order within each phase. Creation still follows registration order and teardown reverses it.

### Physics

- `XJPhysicsSystem` synchronizes ECS state. Each scene has an `XJPhysicsManager` that owns objects created through `XJPhysicsFactory`. Call `MarkPhysicsDirty` after changing mass, shapes or character dimensions. The next fixed step automatically picks up changes to enabled flags, body world scale and joint settings.
- [XJPhysicsDescBuilder](Core/Private/Physics/XJPhysicsDescBuilder.cpp) converts components and world transforms into descriptors. [XJPhysicsManager](Core/Private/Physics/XJPhysicsManager.cpp) maps UUIDs to runtime objects and calls [XJPhysicsFactory](Core/Private/Physics/XJPhysicsFactory.cpp) for validation and creation. Edit previews use a separate temporary world.
- Rebuilds prepare a replacement first. Failed creation or motion restoration leaves the old body intact. Dynamic-to-dynamic replacements inherit velocities with locked components zeroed. Successful swaps trigger joint rebinding. Deleting an entity during contact delivery defers body and stale contact cleanup to the next fixed step.
- `XJPhysicsQueryService` exposes layer-filtered ray casts, sphere sweeps and sphere overlaps. Cast hits include entity UUID, point, normal and distance; overlaps return deduplicated UUIDs in sorted order.
- Core also supports convex hulls, triangle meshes and heightfields through C++. `.xjscene` v5 stores `XJPhysicsJointComponent` under `components.physicsJoint`, including component and target entity UUIDs, enabled state, type, local anchors, hinge frame and limits. Hinge limits are stored in radians. Invalid settings, self-references and missing targets are rejected; an unconnected joint is valid.
- In Edit mode, deleting a target entity or its parent disconnects surviving joints that reference the deleted subtree; Undo restores those links. If Play cloning skips an inactive target, only the runtime copy is disconnected. During Play, `XJPhysicsSystem` creates Jolt constraints when both bodies are available. It removes or rebinds constraints when an endpoint body is no longer available, the target reference changes, or the joint component is replaced.
- Contacts are reported after a fixed step as `Enter`, `Stay` or `Exit` for entity pairs, with a sensor flag. Compound collider shapes are grouped by entity pair rather than reported separately.

### Rendering and materials

- The Vulkan platform layer separates acquire/present success, swapchain recreation and device-lost states. Instance API selection supports up to Vulkan 1.3 and is passed to ImGui; samplers use RAII ownership.
- `XJBaseMaterialSystem` uses dynamic uniform buffers. `XJSurfaceMaterialSystem` renders schema-driven `XJSurfaceMaterialComponent` items through cached pipeline runtimes.
- JSON `.schema` / `.xjshader` assets define parameters and bindings. Validation, cross-stage SPIR-V reflection and descriptor-layout builders connect assets to runtime parameter blocks and texture bindings.
- `Unlit.schema` and `Lit.schema` share the surface runtime. Lit supports base color/albedo texture, specular strength and shininess with forward directional/point/spot lighting; this is not a full PBR renderer.
- Shared `XJFrameUbo` and `XJLightUbo` carry camera/frame data and **one directional, up to eight point and eight spot lights**. Lights persist type, enabled state, color, intensity, range and cone angles.
- Each target builds a separate [XJRenderWorld](Core/Private/Render/XJRenderWorld.cpp) before recording material draws. Scene and Game can use different cameras and modes. Material systems read the camera, draw lists and lights from the snapshot. Recording completion releases the item references.
- [XJLightSystem](Core/Private/Render/System/XJLightSystem.cpp) keeps disabled lights on active entities available to editor tools. Shading uses the last enabled directional light encountered and the first eight enabled points and spots of each type. See [Viewport rendering and lighting](Docs/RenderWorld.md).
- Material instance IDs and parameter/resource revisions drive per-frame-slot uploads. Descriptor pools grow on demand. The material factory reuses expired instance slots.

#### Project render resources and material scopes

[XJProjectContext](Core/Public/Runtime/XJProjectContext.h) owns the registry, [XJAssetManager](Core/Private/Asset/XJAssetManager.cpp) and [XJRenderResourceManager](Core/Private/Render/Resource/XJRenderResourceManager.cpp) for one project. The editor loads read-only CPU assets through `FromFiles()` and binds the device and default shader via `InitRender`. `XJEditorRenderResources` forwards viewport requests. Edit and Play share project services and use separate [XJMaterialScope](Core/Public/Render/Resource/XJMaterialScope.h) instances.

| Resource | Reuse rules |
| --- | --- |
| Mesh / Model | Reuse depends on handle, source path, mesh index and project asset revision. File-backed lookups check modification time and size. Extracted package files are assumed stable. |
| Texture / Sampler | Textures use the handle, revision and creation format. Samplers share by filter and address mode. The manager owns white, black and normal fallback textures and a default sampler. |
| Surface material | A scope reuses one mutable instance per handle and revision. An empty reference selects that scope's default material. Explicit references with a missing asset or incorrect type fail resolution. |

Mesh, texture and sampler caches hold weak references. `InvalidateAsset(handle)` advances the revision for future lookups. Existing components retain their objects. The manager's `CollectGarbage()` removes expired cache entries. The device timeline below controls Vulkan handle destruction.

#### GPU resource lifetime

[XJGPUResourceFactory](Platform/Public/Graphic/XJGPUResourceFactory.h) creates buffers, images, samplers and framebuffers on the render thread. [XJGPUUploadManager](Platform/Private/Graphic/XJGPUUploadManager.cpp) stages initial uploads of static geometry and RGBA8 textures. The caller can release CPU source data after successful submission. The timeline tracks GPU completion. See [upload requirements and troubleshooting](Docs/GPUResourceLifetime.md#creation-and-initial-upload).

The device owns an [XJGPUResourceLifetimeManager](Platform/Public/Graphic/XJGPUResourceLifetimeManager.h). A texture or buffer can go out of scope while submitted draws still use it. The manager keeps the Vulkan handles alive until the graphics queue reaches a completion marker.

1. **Hand off ownership.** Workers can enqueue cleanup callbacks. Capture the handles by value and keep callbacks `noexcept` and independent of the original C++ object. The manager takes ownership of an upload command buffer only after submission succeeds.
2. **Mark the batch.** After updating ImGui platform windows, [XJEditorFrameRenderer](Editor/Private/Render/XJEditorFrameRenderer.cpp) calls `SubmitPendingReleases()`. Each nonempty batch signals a new timeline semaphore value on the graphics queue.
3. **Collect completed work.** At the start of a later frame, `CollectGarbage()` polls the timeline without blocking. The render thread releases completed batches in order. Within a batch, framebuffers precede image views, views precede images, and buffers and images precede their memory.

Presentation has a separate lifetime. [XJRenderer](Core/Private/Render/XJRenderer.cpp) reuses a present semaphore when the same swapchain image is acquired again. A graphics fence alone cannot confirm that presentation consumed the signal. Swapchain recreation and shutdown can still wait for the device to become idle.

#### Mesh Wireframe render path

1. The Display menu submits a viewport request. [`XJEditorViewportDisplayController`](Editor/Private/Controllers/XJEditorViewportDisplayController.cpp) checks the target's capabilities and applies the mode through `XJRenderViewOptions`; Scene and Game advertise Wireframe independently.
2. Base and Surface skip filled draws for a Wireframe target. [XJMeshWireframeMaterialSystem](Editor/Private/Render/System/XJMeshWireframeMaterialSystem.cpp) reads meshes, submesh indices and world matrices from both target draw lists. Wireframe extraction accepts a missing material, so mesh edges may still appear when a material is invalid.
3. The first draw for a source mesh in a viewport builds indexed line geometry from CPU positions and triangle indices. It removes self-edges and deduplicates undirected edges **within each submesh** (not across submesh boundaries or between distinct vertex indices at the same position). The viewport's wireframe system caches the generated mesh without keeping the source mesh alive.
4. [`XJEditorLineMaterialSystem`](Editor/Private/Render/System/XJEditorLineMaterialSystem.cpp) supplies the shared Vulkan `LINE_LIST` pipeline for mesh edges and Scene light/camera gizmos, using the existing `EditorLightGizmo` shaders. It passes the per-draw MVP and line color as push constants. This path does not switch polygon rasterization to `LINE` or require `fillModeNonSolid` for the wireframe.

### Assets and editor ownership

- Assets are CPU-side data; factories create GPU meshes, textures and materials. `.xjmeta` sidecars preserve asset handles/type/importer data, and the registry separates persistent from runtime-generated handles.
- [`XJModelAsset`](Core/Public/Asset/XJModelAsset.h) keeps parent links, node-local TRS, shared mesh references and model-space bounds. Import uses the GLB's default scene (or its first scene when none is marked default). Each imported mesh keeps triangle primitive ranges and CPU position/index copies for picking and Wireframe. Multiple nodes that reference the same source mesh reuse the imported mesh data.
- `XJJsonIO` provides shared JSON readers and atomic writes. Scene serializers and instantiators convert between `.xjscene` assets and live ECS hierarchies.
- `Src/main.cpp` creates `XJEditorApplication`; `XJEditorRuntime` owns workspace, play controller, viewport system, frame renderer, input bindings and UI host.
- Views read ViewModels and submit requests/input snapshots. Controllers/Services apply mutations. `XJEditorTransformToolsController` publishes space settings and `XJEditorTransformGizmoViewModel`; the Gizmo render system consumes this display snapshot and publishes the actual `XJGizmoRenderedFrame` for interaction.
- `XJGizmoInteractionController` validates the rendered frame's epoch, entity, space and settings revision before using it, then picks the operation-specific constraint. CPU picking tests double-sided triangles in reverse draw order, preferring exact hits with nearby pixel samples for thin handles. Move uses a frozen axis/drag plane, rotate accumulates unwrapped ring angles around the selected axis, and scale maps axis distance to a positive exponential factor. Every target goes through the scene controller/service's checked `XJGizmoTransformSnapshot` preview, which verifies entity, structure revision and parent pose before applying local or world TRS values, with one commit or rollback per drag.
- `XJViewportRenderSurface` owns off-screen render targets and defers descriptor release on resize. `XJEditorLog` bridges spdlog into revision-based Console snapshots with clipped single-line rendering.

#### Model persistence contract

- A v5 scene stores the authored root Transform and `components.modelInstance` with the component UUID, a persistent `asset://7/<handle>` Model reference and an optional material reference. An ordinary Mesh Renderer still uses a Mesh reference (`asset://1/<handle>`). A Model root is not saved as a flattened Mesh Renderer.
- [`XJSceneInstantiator`](Core/Private/Asset/Instantiation/XJSceneInstantiator.cpp) prepares model geometry and instantiates generated ECS children for scene load and Play. Generated nodes are excluded from scene snapshots and do not have persistent identities. Parent authored entities to the instance root, not to generated nodes.
- For older project scenes that referenced a `.glb` as a Mesh, reassign it as a Model in the Inspector or recreate the instance from Content Browser. The bundled GLB metadata and scene references have been updated together. Changing only the scene version does not repair an `asset://1/...` reference to a reclassified GLB.

### Built-in scripting

- Pipeline: lexer -> parser -> semantic analyzer -> compiler -> bytecode verifier -> runtime. Execution uses instruction budgets, call-depth limits, type/overflow checks, fault isolation, stack traces and re-entrancy protection.
- `XJScriptValue` supports bool/int/float/string, `Vec3` and `EntityRef`. Vectors support arithmetic, scalar multiplication/division, writable components, compound assignment and prefix/postfix updates.
- `XJScriptSystem` forwards scheduler callbacks to a scene-local `XJScriptManager`. `XJScriptFactory` creates a separate instance per slot, initializes bytecode defaults and applies overrides by stable public `[[FieldId("...")]]`. Scripts support `OnCreate`, `OnUpdate`, `OnFixedUpdate` and `OnDestroy`.
- `XJScriptHostNativeInvoker` injects entity, transform, input, physics and logging services with owner/slot/frame/phase context. Scripts can raycast with `Physics.Raycast`, enumerate sphere overlaps with `Physics.OverlapSphere` and `Physics.OverlapEntityAt`, and queue force, impulse, teleport and linear velocity commands through `RigidBody`.
- `Physics.ContactEventCount` and `Physics.ContactEventAt` read the script owner's latest fixed-step contact inbox. `ContactEventAt` returns the other entity, not the contact phase or geometry.
- `Scene.Spawn`, `Entity.AddComponent`, `MeshRenderer.CopyFrom`, `Collider.SetBox` and `RigidBody.SetMass` support runtime object setup. `Input.WasLeftClicked` detects a left-click edge. Each slot can use `Timer.Delay`, `Timer.Repeat`, `Timer.Ready` and `Timer.Cancel`; the spawn demo uses a repeating timer for timed batches.
- Transform APIs read/write local position/Euler angles/scale and read world values; `TrySetWorldPosition`, `TrySetWorldEulerAngles` and `TrySetWorldScale` report rejected writes without partial changes. Calls support the owner or an explicit `EntityRef`; `Transform.RotateY` rotates about local Y.
- `Scene.FindByUUID` accepts decimal or `0x` hexadecimal strings. `Entity.Self`, `Entity.IsValid` and `Entity.GetUUID` use session-scoped handles with stale/cross-session protection; a valid UUID with no match returns null.
- The native signature catalogue is shared by compilation, verification and dispatch. Typed value serialization rejects non-finite numbers; `EntityRef` cannot be persisted, exposed as a public field or stored as a non-null bytecode constant.
- Script assets are compiled/cached and scene files retain slot IDs, enabled state, references and field overrides. `Log.Info`/`Warn`/`Error` use spdlog with per-slot/global quotas.

## Project Structure

```text
XJEngine/
├── Core/                    # ECS, camera, input, geometry, assets, scripting, rendering, physics
│   ├── Public/              # Public interfaces
│   └── Private/             # Implementations
├── Docs/                    # English and Chinese developer guides
├── Editor/                  # ImGui editor and MVVM application services
├── Examples/                # Optional packaging, check and startup tools
│   ├── Public/Controllers/  # Scene, asset, camera, transform and display controllers
│   ├── Public/Services/     # Scene/asset/display services
│   ├── Public/Tools/        # Transform types, grid layout, Gizmo geometry and interaction math
│   ├── Public/UI/           # ViewModels, requests, panels and viewports
│   └── Private/             # Controllers, services, UI and editor render systems
├── Platform/                # Vulkan, GLFW, events and platform wrappers
├── Src/                     # main.cpp and XJEditorApplication
├── Resource/                # Initial assets for the default project
│   ├── Shader/              # GLSL, generated SPIR-V, .schema and .xjshader
│   ├── Mesh/                # Model assets
│   ├── Texture/             # Texture assets
│   ├── Material/            # .xjmat materials
│   ├── Script/              # .xjs examples and metadata
│   ├── Scenes/              # .xjscene scenes
│   ├── Prefabs/             # Reusable .xjscene templates
│   └── Config/              # Asset registry and initial UI template
├── Tests/                   # First-party CTest targets
├── ThirdParty/              # Bundled dependencies; optional local Vulkan SDK cache
├── cmake/                   # SDK setup, shader compilation and dependency configuration
├── bin/                     # Generated executable and runtime DLLs
├── Saved/                   # Local UI settings and layout for the default project
└── build/                   # Generated build tree
```

## API Examples

These are integration snippets, not standalone programs. Use a valid scene and initialized render context; keep GPU resources within the render host's lifetime. For the application entry and editor lifecycle, see [`Src/main.cpp`](Src/main.cpp) and [`Src/XJEditorApplication.cpp`](Src/XJEditorApplication.cpp).

### Create an entity and edit its Transform

```cpp
auto* entity = scene.CreateEntityWithTransform("Cube");
auto& transform = entity->GetComponent<XJ::XJTransformComponent>();

const auto status = transform.SetLocalTRSEuler(
    glm::dvec3(0.0), glm::dvec3(0.0, 45.0, 0.0), glm::dvec3(1.0));
if (status != XJ::XJTransformStatus::Success)
    spdlog::error("Cube transform could not be applied");
```

### Create a schema-initialized Surface material

Assume `resources` is an initialized `XJ::XJRenderResourceManager&` on the render thread, `mesh` is valid and `entity` has no Surface material component. A dedicated scope lets this entity turn red without changing the scene’s shared default material.

```cpp
XJ::XJMaterialScope scope;
auto material = resources.AcquireDefaultMaterial(scope);

if (material && material->SetParameterValue(
        "BaseColor", glm::vec4(1.0f, 0.0f, 0.0f, 1.0f)))
{
    auto& component = entity->AddComponent<XJ::XJSurfaceMaterialComponent>();
    for (uint32_t submesh = 0; submesh < mesh->GetSubmeshCount(); ++submesh)
        component.AddMesh(mesh, material, submesh);
}
else
{
    spdlog::error("Surface material runtime parameters are unavailable");
}
```

`AcquireDefaultMaterial` initializes the Unlit parameter layout and fallback bindings. Use `resources.AcquireMaterial(handle, scope)` for a `.xjmat` asset. Reuse one scope when edits should propagate across objects. The component keeps the material alive after the local scope goes out of scope.

### Script example

This is **`.xjs` syntax**, not a C++ translation unit:

```cpp
class Rotate : ScriptBehaviour
{
    public:
        [[FieldId("1000000001")]]
        float speed = 180.0f;

        void OnUpdate(float dt)
        {
            Transform.RotateY(speed * dt);
        }
};
```

[`Resource/Script/`](Resource/Script/) also includes `PlayerMove.xjs` (keyboard movement), `MoveTarget.xjs` (UUID lookup and cross-entity movement), `WorldPosition.xjs` / `WorldScale.xjs` (checked world writes), and `Lifecycle.xjs`.

## Tests

From the repository root, enable tests, build, then run CTest:

```powershell
cmake -S . -B build -DXJ_BUILD_TESTS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Coverage includes:

- Script language, compiler, bytecode verifier/runtime, native contracts, typed values, asset compilation/loading, serialization and editor script operations.
- ECS script lifecycle, live slot synchronization, deferred destruction, entity session isolation, host transforms, input focus/phase rules and log quotas.
- Quaternion/TRS math, parent inheritance, failed-write atomicity, camera controls/read-only queries, world lighting/picking/bounds and scene v2/v3-to-v4 migration.
- Local/World acceptance behavior, field isolation, reflected/lossy scale, rejection feedback and Undo/Redo preservation.
- [XJPrefabTests](Tests/Asset/XJPrefabTests.cpp) covers subtree export, repeated placement, joint remapping, script slot isolation, partial rollback and multi-root grouping.
- [XJMaterialStateTests](Tests/Render/XJMaterialStateTests.cpp) checks material uploads, cache hits, weak-reference expiry, invalidation, distinct model mesh and texture keys, and retries after sampler creation fails.
- Rendering regressions also cover distinct cameras sharing a UUID across views, reset after camera disablement, light limits and spot cone conversion. Editor `XJTransformIntegrationTests` checks world-space light direction and picking a disabled light.
- [XJGPUResourceLifetimeTests](Tests/Render/XJGPUResourceLifetimeTests.cpp) holds back GPU completion to check for premature release, then verifies release order, upload ownership, concurrent producers and final cleanup. It enables the Khronos validation layer when available. CTest reports exit code 77 as skipped if no suitable Vulkan environment is available.
- `XJViewportDisplayTests` checks that both viewports receive the same device counters and that a Game Wireframe request leaves the Scene mode unchanged.
- `XJGltfImporterTests` covers accessor buffer boundaries and overflow, hierarchy and mesh sharing, transformed bounds, cyclic graph rejection, bundled GLB metadata/loading and omission of generated nodes from snapshots. Editor tests also cover the model renderer Inspector view and dependency checks before deleting assets.
- CPU-only world-grid layout and Transform Gizmo geometry/frame calculations: nine unique handles, finite/non-degenerate triangle lists, geometry bounds, perspective scaling and invalid viewport height.
- `XJTransformGizmoGeometryTests` also checks X-axis handle picking, invalid-frame rejection and drag math: X-axis motion, non-accumulating repeated calculations, view-aligned axis rejection, rotated Local X following its world direction, and continuous rotation unwrap across ±180°.
- `XJGizmoTransactionTests` exercises the controller/service preview without a GPU: cancel restores the full pose with no history or dirty state, a committed scale drag creates exactly one Undo and Redo restores the final scale, a no-op commit preserves the existing Redo chain, World lossy scale preserves local reflection signs, and a negative World scale is rejected without history.
- `XJOutlineNormalsTests` checks the CPU-generated smooth normals used by selected-mesh outlines, including vertices shared by position.
- `XJPhysicsWorldTests` drives `XJPhysicsWorld` without a GPU: a dynamic box falls onto a static plane, settles at the expected height without X/Z drift, comes to rest and sleeps; repeated initialize/shutdown rounds reuse the process-wide Jolt runtime; and invalid input (creation before init, double initialize, zero/negative delta time, zero half extent, negative mass, zero plane normal) is rejected.
- `XJPhysicsSystemTests` covers creation, world isolation, failed rebuilds, joint rebinding, character transitions, deferred destruction and startup rollback. `XJPhysicsSettingsTests` checks the round trip of world settings, fixed steps and collision layers. Related regressions check that invalid timesteps preserve the saved configuration, the running scheduler rejects reconfiguration and contact callbacks can request entity removal safely.
- `XJPhysicsSerializationTests` checks physics component round trips and legacy scenes without physics. `XJSystemSchedulerPhaseTests` checks phase order and lifecycle rollback. `XJPhysicsQueryTests` covers layer filtering, casts, overlaps and compound-hit deduplication. `XJPhysicsContactTests` covers entity-pair contact transitions, sensors and the script inbox. `XJScriptSystemTests` also compiles `SpawnMesh.xjs`.
- Physics regressions also cover disabled layer pairs, sleep/wake counts, wireframe collection and cleanup, edit-time character wireframes, and character controller serialization. Gizmo regressions cover runtime edits without editor history and preserving the Scene camera across Undo/Redo.
- Joint regressions cover v5 save/load in `XJPhysicsSerializationTests`, runtime rebinding and a rotated door hinge in `XJPhysicsSystemTests`, and deleting and undoing a target subtree in `XJTransformIntegrationTests`.

These tests do not replace manual Vulkan validation or visual viewport checks. Preview transactions are covered at controller/service level; viewport input capture, cancellation triggers and lifecycle paths still need manual integration checks.

**Wireframe visual checklist:** Switch each viewport independently in Edit and Play, return to FinalScreen, and toggle Collision wireframe separately. Check a multi-submesh mesh, an inactive entity, and a viewport resize. Expect mesh edges only for the active mesh in the chosen Wireframe viewport, Fill restored on FinalScreen, and no change to collider visibility unless the collision toggle changes.

## Performance and Diagnostics

### Reading the GPU counters

Open **Display → Performance stats** in Scene or Game. Both show the same [device snapshot](Platform/Public/Graphic/XJGPUResourceLifetimeStats.h). Count it once when comparing the two views.

| Overlay | How to read it |
| --- | --- |
| GPU done/submitted, lag | Completed and submitted release batch serials. Their difference counts outstanding batches. Several frames can pass without a new batch. |
| Uploads pending/total | Upload commands awaiting cleanup and cumulative successful submissions. |
| Pending/in flight, Freed last/total | Cleanup actions awaiting a marker, actions waiting for GPU completion, and actions executed in the latest collection and overall. |
| Pending/in flight MiB, Peak, batches | Tracked bytes awaiting release, their high-water mark and cumulative timeline submissions. Live assets and allocations outside the release queue are excluded. |

**Quick check.** Resize a viewport repeatedly, then stop and let frames continue. Watch whether completed serials catch up and queued MiB fall. Peak values can stay high. If the backlog keeps growing, check whether submitted serials advance and look for submission or device errors in the Console.

### Frame and rendering diagnostics

- Viewport overlays show completed-frame time/FPS, script CPU time and active instances, draw calls and material uploads, with a **128-sample frame history**. These snapshots are not GPU timing measurements or a performance guarantee.
- Existing optimizations include UUID indexing, revision-based ViewModel/Console refresh, material/texture/pipeline reuse, per-frame-slot upload tracking and reusable script execution scratch storage.
- Wireframe can incur CPU edge generation and a buffer upload on first use in each viewport. Repeated draws reuse cached line geometry. Use **Display → Performance stats** to compare draw calls in the same view; fewer material draws do not imply lower GPU time.
- If no mesh lines appear, check that the viewport has a valid camera and an active mesh with triangle indices and a Base/Surface slot. To isolate the issue, turn off **Collision wireframe**, switch back to **FinalScreen**, and confirm the mesh is visible there. If neither view draws as expected, check the Console and the generated shader files, including `EditorLightGizmo.vert.spv` and `EditorLightGizmo.frag.spv`.
- Diagnostics use **spdlog** and the editor Console. Normal statistics collection does not rely on per-frame info/debug logging.
- For startup/resource failures, check SDK resolution, GPU drivers, project-root selection and generated `.spv` files. For script input, check Game/application focus and Play state first.

## Current Limitations

- Gizmo editing is limited to one handle and one entity per drag. Plane/free movement, multi-axis handles, snapping, numeric entry during a drag, a Move/Rotate/Scale operation switch and multi-selection editing are not implemented. Rotation requires a sufficiently visible ring, and nearly view-aligned move/scale axes require a different viewing angle. Scale factors stay positive, so drag-scaling cannot cross zero or flip local reflection signs.
- The editor simulates physics only during Play. Physics joints are configured in Edit mode and require two entity-backed bodies. Inspector does not author raw geometry for convex hulls, triangle meshes or heightfields. Static planes are available through the C++ world API, not as ECS collider shapes; sphere sweeps are C++-only.
- FinalScreen and mesh Wireframe are available in Scene/Game Preview. Wireframe does not perform solid-surface occlusion or render non-triangle primitives; BaseColor, LinearDepth, WorldNormal and Lighting are not implemented as viewport modes.
- The Windows SDK/DLL build setup still needs platform-specific adaptation for Linux/macOS.
- Lit is basic forward lighting; full PBR, shadows, post-processing and skeletal animation are not implemented.
- Model import supports binary `.glb` and static triangle geometry. It does not evaluate skins, morph targets or animation, import embedded glTF materials as editable engine materials, or support per-generated-node material overrides. Matrices that cannot be represented as local TRS, such as shear, are rejected. Physics `Render Mesh` and script `MeshRenderer.CopyFrom` use geometry on the entity itself; they do not merge a Model root's generated descendants.
- The editor still requires the selected project's `Resource/` directory and does not yet offer one-click project export. The [XJPack command-line tool](Docs/AssetPackaging.md) can package that directory into a `.xjpak` asset archive.
- Resource ownership and larger-scene behavior still need continued validation. No fixed entity-count, loading-concurrency or frame-rate guarantees are made.

## Roadmap

Status, not a release schedule:

- [x] Editor panels, asset operations, scene persistence and Undo/Redo
- [x] Verified scripting pipeline, host services and runtime slot synchronization
- [x] Unified quaternion transforms, scene v4 migration and Local/World numeric editing
- [x] Adaptive world grid and Transform Gizmo visualization
- [x] Gizmo handle picking/highlights and Local/World single-axis move, rotate and scale dragging with commit/cancel
- [x] Scene-persisted physics components, Play queries and contacts, and scripted rigid-body spawning
- [x] Per-shape Collider editing, project collision matrix, character controller and collision diagnostics
- [x] Independent mesh Wireframe mode in Scene and Game Preview
- [x] Hierarchical GLB Model instances, v5 scene references and asset deletion checks
- [x] Inspector joint authoring, v5 scene persistence and a playable door hinge demo
- [ ] Gizmo plane/free movement, snapping, operation switching and multi-selection editing
- [ ] BaseColor, LinearDepth, WorldNormal and Lighting viewport modes
- [ ] PBR, shadows and post-processing
- [ ] Animation and broader core/render integration tests
- [x] Command-line `.xjpak` asset packaging, extraction checks and a standalone scene startup example for trusted projects
- [ ] One-click project export from the editor
- [ ] Standalone game loop and non-Windows build support
- [ ] Continued ownership review, profiling and API documentation

## Development and Contributions

- Add ECS components under `Core/Public/ECS/Component/` and implementations under `Core/Private/ECS/Component/`.
- Derive render systems from [`XJMaterialSystem`](Core/Public/Render/System/XJMaterialSystem.h); implement `OnInit` / `OnRender` / `OnDestroy` and register them with the render target or viewport host.
- Keep new editor Views limited to ViewModel reads and request submission. Apply ECS/render mutations through Controllers/Services; preserve existing render-host lifecycle interfaces.
- Put GLSL and shader assets in `Resource/Shader/`. Reconfigure CMake after adding shader files so the build-time shader list is refreshed.
- Follow surrounding naming/include-guard conventions. Log diagnostics with `spdlog::`; when propagation is required, log and then throw a standard exception.
- Submit focused pull requests with relevant tests and matching English/Chinese documentation. Report reproduction steps, build configuration and logs through [GitHub Issues](https://github.com/aidexiaojike-ops/XJEngine/issues).

Dependencies include GLFW, EnTT, GLM, spdlog, stb_image, tinyobjloader, tinygltf, Dear ImGui, nlohmann/json, SPIRV-Reflect, Jolt Physics 5.7.0 and the Vulkan SDK. Jolt is built as a private static library by [`cmake/JoltPhysics.cmake`](cmake/JoltPhysics.cmake) and linked to Core without exposing Jolt headers in public engine APIs. Thanks to their authors and maintainers; see `ThirdParty/` for the bundled projects.

## License

XJEngine is open source under the [MIT License](LICENSE). Anyone may use, modify and redistribute it, including for commercial purposes, subject to retaining the copyright and permission notices as required by the license.

License texts: [English (authoritative)](LICENSE) | [简体中文（参考译文）](LICENSE_CN.md). The Chinese translation is provided for convenience; the English original prevails if interpretations differ.

**Legal compliance reminder (not an additional license condition):** Use must comply with applicable laws. The MIT License does not authorize unlawful conduct or exempt users from legal liability. Users are responsible for their own use.

Third-party dependencies retain their own licenses; the project's MIT License does not replace their terms.
