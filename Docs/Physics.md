# Physics worlds and joints

**English** | [简体中文](Physics_CN.md)

[Documentation](README.md) · [Play scheduling](PlayLifecycle.md) · [Scene persistence](SceneAssets.md)

## Inspect a hinged door

Open [PlayerMove](../Resource/Scenes/PlayerMove.xjscene), select `Door` in Edit mode and inspect **Inspector → Physics Joint**. Enter Play, focus Game Preview and hold A/D or the left/right arrow keys. The door should swing relative to the frame. The character responds to the same keys.

| Setting | What to look for |
| --- | --- |
| A and B | A is the dynamic `Door` and B is the static `DoorFrame`. An entity with only a Collider can supply a static endpoint. `Not connected` leaves the joint uncreated. |
| Local anchor A/B | Each anchor uses its own entity's local space. The system applies the full world transform including scale. If the door pivots around its center, check that the anchors lie along the edge. |
| Hinge axis / Reference direction | Both directions use A's local space. The example rotates around local Y. Use nonzero, nonparallel vectors in the Inspector. |
| Angle and force | The Inspector displays ±60°. The scene stores radians. [Door.xjs](../Resource/Script/Door.xjs) applies force along world Z during fixed updates. |

## Persistent settings and runtime state

Scene v5 stores the component UUID, target entity UUID, enabled flag, type, local anchors and constraint parameters in `components.physicsJoint`. [XJPhysicsSystem](../Core/Private/Physics/XJPhysicsSystem.cpp) uses its manager to map entity UUIDs to bodies in the current world. `SyncJoints()` can create the constraint once both endpoints have valid bodies. At least one endpoint must be non-static.

- Deleting B or its parent in Edit disconnects joints targeting the deleted subtree. Undo restores the links. If the Play snapshot filters out an inactive B, only the runtime copy loses the connection.
- When a body becomes invalid, the target changes or the joint component is replaced, check constraint cleanup and rebinding. Resolve fresh body IDs for each Play session.
- Fixed locks the relative pose, Point brings the anchors together, Hinge allows rotation around an axis and Distance limits anchor separation. Either Distance limit can use `-1` for the separation at creation. Two explicit nonnegative limits must be in ascending or equal order.

## Troubleshoot a fixed step

| Symptom | Checkpoint |
| --- | --- |
| Missing door collision wireframe | Enable **Display → Collision wireframe** in Game Preview. Check entity activation, Collider and the result of `XJPhysicsDescBuilder::BuildBody`. The edit preview alone cannot confirm runtime creation. |
| Door falls freely | In `SyncJoints`, inspect both mappings and the target UUID. Verify that B exists in the runtime scene and the endpoints are distinct. |
| Joint exists but input has no effect | Inspect Horizontal in `DoorPush.OnFixedUpdate`, then the AddForce entry in `PendingCommands`. Confirm that the target is dynamic. |
| Body moves but the view stays still | Check the result of `Manager.Step`, the runtime Transform after `WriteBackTransforms` and `FailedWriteBacks`. After a failed rebuild, write-back follows the actual motion type in the manager. |
| Missing contacts | Check the layer pair, `TakeRawContacts`, `ProcessContacts` and the script inbox. Conversion to Enter, Stay and Exit requires the entity mappings to remain valid. |

## From ECS components to the physics world

1. `XJPhysicsSystem::Impl::SyncStructure` processes pending removals and checks component identity, enabled flags and body world scale. A difference greater than `1e-4` on any axis from the last recorded scale requests a rebuild. Call `MarkPhysicsDirty(entity)` after directly editing mass, shapes or character dimensions.
2. [XJPhysicsDescBuilder](../Core/Private/Physics/XJPhysicsDescBuilder.cpp) reads components and world transforms to build body, character or joint descriptors. [XJPhysicsBuildResult](../Core/Public/Physics/XJPhysicsCreationTypes.h) distinguishes skipped or disabled objects from missing dependencies and invalid settings. A character controller and a rigid body on the same entity cause a component conflict.
3. [XJPhysicsManager](../Core/Private/Physics/XJPhysicsManager.cpp) maintains entity mappings per physics world. For a joint, it resolves the two entity UUIDs to body IDs in the current world. Edit previews use a temporary manager separate from Play.
4. [XJPhysicsFactory](../Core/Private/Physics/XJPhysicsFactory.cpp) validates descriptors before calling [XJPhysicsWorld](../Core/Public/Physics/XJPhysicsWorld.h). Use the checks below to distinguish invalid input from backend creation failure.

| API | Selected requirements |
| --- | --- |
| `CreateWorld` | The output pointer must be empty. Ownership transfers after successful initialization. |
| `ValidateBody` | Provide at least one shape, a finite pose, a normalized quaternion and nonzero scale on each axis. Dynamic bodies require positive mass. Triangle meshes and height fields require static bodies. |
| `ValidateCharacter` | The position must be finite and the character settings must be enabled and valid. |
| `ValidateJoint` | Supply two distinct, valid, resolved body IDs. At this layer the hinge directions must be orthogonal. |

Descriptor validation and backend creation are separate operations. Check the creation result before using the output ID even if validation succeeded.

## Rebuilding and deferred destruction

- **Replace a dynamic body.** Create a candidate before restoring motion. Dynamic-to-dynamic replacements retain linear and angular velocity except on locked axes. Disabling sleep forces activation. If creation or restoration fails, the old body survives. Correct the input and mark the entity dirty again to retry.
- **Restore joints.** Only a successful replacement removes the old object and its constraints. After body synchronization, `SyncJoints` rebinds replaced endpoints even when joint settings are unchanged.
- **Delete during contact delivery.** The callback schedules physics removal. The next fixed step clears commands targeting the entity, related joints and the object, then filters stale contacts. If a breakpoint shows the previous body count, advance one fixed step and check again.

## Regression checks

In Debug builds, GCC and Clang outside MSVC mode compile Jolt with `-O2` by default. Debug symbols and assertions remain available, but the debugger may skip lines or hide local variables. To step through Jolt, run `cmake -S . -B build -DXJ_JOLT_OPTIMIZE_DEBUG=OFF` and rebuild with `cmake --build build --config Debug`. Set the option back to `ON` and rebuild to restore the default. This option leaves Core and Editor compiler flags unchanged.

```powershell
ctest --test-dir build -C Debug -R 'XJPhysics(Settings|World|System|Serialization|Query|Contact)Tests' --output-on-failure --no-tests=error
```

Record the initial door pose, push it to both limits and stop. Verify that the original pose returns. In a copy of the scene, delete DoorFrame in Edit, confirm disconnection, undo and enter Play again to check the restored link.
