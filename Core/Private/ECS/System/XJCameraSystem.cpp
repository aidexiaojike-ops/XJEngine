#include "ECS/System/XJCameraSystem.h"

namespace XJ
{
    XJCameraSystem::XJCameraSystem(
        float mouseSensitivity,
        float cameraMoveSpeed,
        float cameraZoomSpeed,
        float cameraRotateSpeed)
        : mController(mouseSensitivity, cameraMoveSpeed, cameraZoomSpeed, cameraRotateSpeed)
    {
    }

    void XJCameraSystem::UpdateCameraControl(
        float deltaTime,
        const XJInputState& input,
        XJEntity* cameraEntity)
    {
        mController.UpdateCameraControl(deltaTime, input, cameraEntity);
    }

    void XJCameraSystem::OnMouseScroll(float yOffset, XJEntity* cameraEntity)
    {
        mController.OnMouseScroll(yOffset, cameraEntity);
    }
}
