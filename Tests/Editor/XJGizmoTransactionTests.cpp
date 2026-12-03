#include "Asset/XJAssetRegistry.h"
#include "Controllers/XJEditorSceneController.h"
#include "Controllers/XJEditorCameraManager.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/XJReservedUUID.h"
#include "ECS/Component/XJTransformComponent.h"
#include "ECS/XJEntity.h"
#include "Services/XJEditorSceneService.h"
#include "UI/XJEditorUIState.h"

#include <spdlog/spdlog.h>

#include <cmath>
#include <cstdlib>
#include <string_view>

namespace
{
    using namespace XJ;

    void Check(bool value, std::string_view message)
    {
        if (!value)
        {
            spdlog::error("FAILED: {}", message);
            std::exit(EXIT_FAILURE);
        }
    }

    bool Near(
        const glm::dvec3& a,
        const glm::dvec3& b)
    {
        return glm::length(a - b) < 1.0e-4;
    }

    XJGizmoRenderedFrame MakeSource(
        XJScene& scene,
        XJEditorUIState& state,
        XJEditorTransformSpace space)
    {
        XJGizmoTransformSnapshot snapshot;

        Check(
            XJEditorSceneService::ReadGizmoTransform(
                scene,
                state.Selection.SelectedEntity,
                snapshot),
            "Read source Transform");

        state.TransformTools.Space = space;
        state.TransformTools.CanChangeSpace = true;

        XJGizmoRenderedFrame source;
        source.Valid = true;

        source.Epoch = state.GizmoEpoch;
        source.EntityId = snapshot.EntityId;

        source.SettingsRevision =
            state.TransformTools.SettingsRevision;

        source.Space = space;
        source.WorldPosition = snapshot.WorldPosition;

        source.Orientation =
            space == XJEditorTransformSpace::Local
                ? snapshot.WorldRotation
                : glm::dquat(1.0, 0.0, 0.0, 0.0);

        return source;
    }

    XJGizmoTransformSnapshot ReadPose(
        XJScene& scene,
        uint64_t id)
    {
        XJGizmoTransformSnapshot snapshot;

        Check(
            XJEditorSceneService::ReadGizmoTransform(
                scene, id, snapshot),
            "Read pose");

        return snapshot;
    }

    void TestHistoryKeepsCurrentPreviewCamera()
    {
        XJScene scene;
        XJAssetRegistry registry;
        XJEditorUIState state;
        XJEditorSceneController controller;
        XJEditorCameraManager cameras;
        controller.SetScene(&scene);
        controller.SetAssetRegistry(&registry);
        controller.SetBeforeOpenSceneCallback([&](bool history) { cameras.ClearAllCameraReferences(history); });
        controller.SetAfterOpenSceneCallback([&](XJScene& s) { cameras.SetupCamerasForScene(&s, XJ_PREVIEW_CAMERA_UUID); });
        auto* game = scene.CreateEntityWithTransform("Game");
        const auto id = game->XJGetUUID();
        game->AddComponent<XJCameraComponent>().XJSetFov(60);
        cameras.SetupCamerasForScene(&scene, XJ_PREVIEW_CAMERA_UUID);
        Check(controller.ExecuteExternalMutation(state, [&] { game->GetComponent<XJCameraComponent>().XJSetFov(80); return true; }), "record game camera edit");
        for (bool redo : {false, true})
        {
            auto* preview = cameras.GetPreviewCamera();
            auto& t = preview->GetComponent<XJTransformComponent>();
            const glm::vec3 pos = redo ? glm::vec3{2,4,8} : glm::vec3{3,6,9};
            t.SetLocalTRSEuler(pos, {15,30,0}, {1,1,1});
            const auto rotation = t.GetLocalRotation();
            preview->GetComponent<XJCameraComponent>().XJSetRadius(17);
            Check(redo ? controller.Redo(state) : controller.Undo(state), "restore game camera history");
            preview = cameras.GetPreviewCamera();
            Check(preview && Near(preview->GetComponent<XJTransformComponent>().GetLocalPosition(), pos) &&
                preview->GetComponent<XJTransformComponent>().GetLocalRotation() == rotation &&
                preview->GetComponent<XJCameraComponent>().XJGetRadius() == 17, "retain current preview viewpoint");
            Check(scene.FindEntityByUUID(id)->GetComponent<XJCameraComponent>().XJGetFov() == (redo ? 80 : 60), "game camera follows history");
        }
    }

    void TestRuntimeGizmo()
    {
        XJScene scene;
        auto* entity = scene.CreateEntityWithTransform("Runtime target");
        XJEditorSceneController runtime(XJEditorSceneController::Target::Runtime);
        runtime.SetScene(&scene);
        XJEditorUIState state;
        state.WorkspaceReadOnly = state.RuntimeInspection = true;
        state.Selection.SelectedEntity = static_cast<uint64_t>(entity->XJGetUUID());
        const auto frame = MakeSource(scene, state, XJEditorTransformSpace::Local);
        XJGizmoTransformSnapshot original;
        Check(runtime.BeginTransformPreview(state, frame, XJTransformGizmoHandle::ScaleX, original), "start runtime scale");
        XJGizmoPreviewValue scale;
        scale.Operation = XJTransformGizmoOperation::Scale;
        scale.Space = XJEditorTransformSpace::Local;
        scale.Scale = {2, 1, 1};
        Check(runtime.PreviewTransform(state, scale) && runtime.EndTransformPreview(state, true), "commit runtime scale");
        Check(Near(ReadPose(scene, state.Selection.SelectedEntity).LocalScale, scale.Scale), "runtime scale applied");
        Check(runtime.BeginTransformPreview(state, frame, XJTransformGizmoHandle::MoveX, original), "start runtime move");
        XJGizmoPreviewValue move;
        move.Operation = XJTransformGizmoOperation::Move;
        move.Space = XJEditorTransformSpace::World;
        move.Position = {4, 0, 0};
        Check(runtime.PreviewTransform(state, move) && runtime.EndTransformPreview(state, true), "commit runtime move");
        Check(Near(ReadPose(scene, state.Selection.SelectedEntity).WorldPosition, move.Position) && !runtime.CanUndo() && !runtime.IsSceneDirty(), "runtime move without editor history");
    }

    void TestCancelAndHistory()
    {
        XJScene scene;
        XJAssetRegistry registry;

        auto* entity =
            scene.CreateEntityWithTransform("Gizmo target");

        const uint64_t id =
            static_cast<uint64_t>(entity->XJGetUUID());

        Check(
            entity->GetComponent<XJTransformComponent>()
                .SetLocalTRSEuler(
                    {1, 2, 3},
                    {12, 24, 36},
                    {-2, 3, 4}) ==
                XJTransformStatus::Success,
            "Initial reflected pose");

        XJEditorSceneController controller;
        controller.SetScene(&scene);
        controller.SetAssetRegistry(&registry);

        XJEditorUIState state;
        state.Selection.SelectedEntity = id;

        const auto initial = ReadPose(scene, id);

        auto source =
            MakeSource(
                scene,
                state,
                XJEditorTransformSpace::Local);

        XJGizmoTransformSnapshot original;

        Check(
            controller.BeginTransformPreview(
                state,
                source,
                XJTransformGizmoHandle::RotateY,
                original),
            "Begin rotation preview");

        XJGizmoPreviewValue value;
        value.Operation = XJTransformGizmoOperation::Rotate;
        value.Space = XJEditorTransformSpace::Local;

        value.Rotation =
            glm::dquat(original.LocalRotation) *
            glm::angleAxis(
                glm::radians(45.0),
                glm::dvec3(0.0, 1.0, 0.0));

        Check(
            controller.PreviewTransform(state, value),
            "Preview rotation");

        Check(
            !controller.IsSceneDirty() &&
            !controller.CanUndo(),
            "Preview has no Dirty or history");

        Check(
            controller.EndTransformPreview(state, false),
            "Cancel rotation");

        const auto cancelled = ReadPose(scene, id);

        Check(
            Near(cancelled.LocalPosition, initial.LocalPosition) &&
            Near(cancelled.LocalScale, initial.LocalScale) &&
            glm::length(
                cancelled.WorldRotation *
                glm::dvec3(1, 0, 0) -
                initial.WorldRotation *
                glm::dvec3(1, 0, 0)) < 1.0e-5,
            "Cancel restores complete pose");

        Check(
            !controller.IsSceneDirty() &&
            !controller.CanUndo(),
            "Cancel preserves clean history");

        source =
            MakeSource(
                scene,
                state,
                XJEditorTransformSpace::Local);

        Check(
            controller.BeginTransformPreview(
                state,
                source,
                XJTransformGizmoHandle::ScaleX,
                original),
            "Begin scale preview");

        value = {};
        value.Operation = XJTransformGizmoOperation::Scale;
        value.Space = XJEditorTransformSpace::Local;
        value.Scale = glm::dvec3(original.LocalScale);

        value.Scale.x *= 2.0;

        Check(
            controller.PreviewTransform(state, value),
            "First scale preview");

        value.Scale.x =
            double(original.LocalScale.x) * 3.0;

        Check(
            controller.PreviewTransform(state, value),
            "Second scale preview");

        Check(
            controller.EndTransformPreview(state, true),
            "Commit scale");

        Check(
            controller.IsSceneDirty() &&
            controller.CanUndo(),
            "Commit creates history");

        Check(
            Near(ReadPose(scene, id).LocalScale, {-6, 3, 4}),
            "Local scaling preserves reflection");

        const uint64_t previousEpoch = state.GizmoEpoch;

        Check(controller.Undo(state), "Undo scale");

        // Undo 重建场景，必须重新通过 ID 查询。
        Check(
            Near(ReadPose(scene, id).LocalScale, {-2, 3, 4}),
            "One Undo restores entire drag");

        Check(
            !controller.CanUndo() &&
            controller.CanRedo(),
            "Only one history entry was created");

        Check(
            state.GizmoEpoch != previousEpoch &&
            !state.GizmoRendered.Valid &&
            !state.GizmoInteraction.Dragging,
            "Undo invalidates Gizmo input");

        Check(controller.Redo(state), "Redo scale");

        Check(
            Near(ReadPose(scene, id).LocalScale, {-6, 3, 4}),
            "Redo restores final scale");

        // 先 Undo 得到有效 Redo 链。
        Check(controller.Undo(state), "Undo before no-op");

        source =
            MakeSource(
                scene,
                state,
                XJEditorTransformSpace::Local);

        Check(
            controller.BeginTransformPreview(
                state,
                source,
                XJTransformGizmoHandle::ScaleX,
                original),
            "Begin no-op scale");

        value = {};
        value.Operation = XJTransformGizmoOperation::Scale;
        value.Space = XJEditorTransformSpace::Local;
        value.Scale = glm::dvec3(original.LocalScale);

        Check(
            controller.PreviewTransform(state, value),
            "No-op preview");

        Check(
            controller.EndTransformPreview(state, true),
            "End no-op preview");

        Check(
            !controller.CanUndo() &&
            controller.CanRedo(),
            "No-op preserves existing Redo chain");
    }

    void TestWorldScaleAndFailure()
    {
        XJScene scene;
        XJAssetRegistry registry;

        auto* parent =
            scene.CreateEntityWithTransform("Parent");

        auto* child =
            scene.CreateEntityWithTransform("Child");

        parent->XJAddChild(child);

        Check(
            parent->GetComponent<XJTransformComponent>()
                .SetLocalScale({2, 3, 4}) ==
                XJTransformStatus::Success,
            "Parent scale");

        Check(
            child->GetComponent<XJTransformComponent>()
                .SetLocalScale({-1, 2, -3}) ==
                XJTransformStatus::Success,
            "Child reflection");

        const uint64_t id =
            static_cast<uint64_t>(child->XJGetUUID());

        XJEditorSceneController controller;
        controller.SetScene(&scene);
        controller.SetAssetRegistry(&registry);

        XJEditorUIState state;
        state.Selection.SelectedEntity = id;

        auto source =
            MakeSource(
                scene,
                state,
                XJEditorTransformSpace::World);

        XJGizmoTransformSnapshot original;

        Check(
            controller.BeginTransformPreview(
                state,
                source,
                XJTransformGizmoHandle::ScaleY,
                original),
            "Begin World scale");

        XJGizmoPreviewValue value;
        value.Operation = XJTransformGizmoOperation::Scale;
        value.Space = XJEditorTransformSpace::World;
        value.Scale = original.WorldScale;
        value.Scale.y *= 2.0;

        Check(
            controller.PreviewTransform(state, value),
            "Preview World scale");

        const auto scaled = ReadPose(scene, id);

        Check(
            Near(scaled.WorldScale, value.Scale) &&
            scaled.LocalScale.x < 0.0f &&
            scaled.LocalScale.z < 0.0f,
            "World lossy target preserves local signs");

        Check(
            controller.EndTransformPreview(state, false),
            "Cancel World scale");

        Check(
            Near(
                ReadPose(scene, id).LocalScale,
                original.LocalScale),
            "Cancel restores reflected Local scale");

        source =
            MakeSource(
                scene,
                state,
                XJEditorTransformSpace::World);

        Check(
            controller.BeginTransformPreview(
                state,
                source,
                XJTransformGizmoHandle::ScaleX,
                original),
            "Begin invalid World scale test");

        value.Scale = original.WorldScale;
        value.Scale.x = -1.0;

        Check(
            !controller.PreviewTransform(state, value),
            "Negative World scale is rejected");

        Check(
            controller.EndTransformPreview(state, false),
            "Cancel rejected preview");

        Check(
            !controller.IsSceneDirty() &&
            !controller.CanUndo(),
            "Rejected and cancelled preview has no history");
    }
}

int main()
{
    TestCancelAndHistory();
    TestHistoryKeepsCurrentPreviewCamera();
    TestRuntimeGizmo();
    TestWorldScaleAndFailure();

    spdlog::info("XJGizmoTransactionTests passed.");
    return EXIT_SUCCESS;
}
