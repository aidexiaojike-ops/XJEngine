#include "Controllers/XJEditorCameraController.h"

namespace XJ
{
    XJEditorCameraController::XJEditorCameraController(
        float mouseSensitivity,
        float cameraMoveSpeed,
        float cameraZoomSpeed,
        float cameraRotateSpeed)
        : mController(mouseSensitivity, cameraMoveSpeed, cameraZoomSpeed, cameraRotateSpeed)
    {
    }

    void XJEditorCameraController::UpdateCameraControl(
        float deltaTime,
        const XJInputState& input,
        XJEntity* cameraEntity)
    {
        mController.UpdateCameraControl(deltaTime, input, cameraEntity);
    }

    void XJEditorCameraController::OnMouseScroll(float yOffset, XJEntity* cameraEntity)
    {
        mController.OnMouseScroll(yOffset, cameraEntity);
    }

    void XJEditorCameraController::SetOrbitPivot(const glm::vec3& worldPosition)
    {
        mController.SetOrbitPivot(worldPosition);
    }

    void XJEditorCameraController::ClearOrbitPivot()
    {
        mController.ClearOrbitPivot();
    }
}
