#include "Camera/XJCameraController.h"
#include "Camera/XJCameraMath.h"
#include "Input/XJInput.h"

#include "ECS/XJEntity.h"
#include "ECS/Component/XJCameraComponent.h"
#include "ECS/Component/XJTransformComponent.h"

namespace XJ
{
    namespace
    {
        glm::mat3 BuildCameraBasis(const glm::vec3& forward)
        {
            const glm::vec3 right = CameraMath::BuildRightFromForward(forward);
            const glm::vec3 up = glm::normalize(glm::cross(right, forward));
            return glm::mat3(right, up, forward);
        }

        bool ReadCameraPose(const XJTransformComponent& transform, glm::vec3& position, glm::vec3& forward)
        {
            glm::dquat rotation;
            if (transform.ReadWorldPosition(position) != XJTransformStatus::Success ||
                transform.ReadWorldRotation(rotation) != XJTransformStatus::Success)
                return false;
            forward = glm::vec3{rotation * glm::dvec3{0, 0, -1}};
            return true;
        }

        glm::vec3 DragForward(const glm::vec3& forward, const glm::vec2& delta, float sensitivity)
        {
            // yaw/pitch 仅用于鼠标控制，不存入 Transform 分量。
            const float yaw = glm::degrees(std::atan2(forward.z, forward.x)) + delta.x * sensitivity;
            const float pitch = glm::degrees(std::asin(glm::clamp(forward.y, -1.0f, 1.0f))) + delta.y * sensitivity;
            return CameraMath::BuildForwardFromYawPitch(yaw, pitch);
        }

        bool ApplyOrbit(XJTransformComponent& transform, const XJCameraComponent& camera,
                        const glm::vec3& forward, float radius)
        {
            return transform.TrySetWorldPose(
                glm::dvec3{camera.XJGetTarget()} - glm::dvec3{forward} * static_cast<double>(radius),
                CameraMath::RotationFromForward(forward)) == XJTransformStatus::Success;
        }
    }

    XJCameraController::XJCameraController(
        float mouseSensitivity,
        float cameraMoveSpeed,
        float cameraZoomSpeed,
        float cameraRotateSpeed)
        : mMouseSensitivity(mouseSensitivity),
          mCameraMoveSpeed(cameraMoveSpeed),
          mCameraZoomSpeed(cameraZoomSpeed),
          mCameraRotateSpeed(cameraRotateSpeed)
    {
    }

    void XJCameraController::SetOrbitPivot(const glm::vec3& worldPosition)
    {
        mOrbitPivot = worldPosition;
        mHasOrbitPivot = true;
    }

    void XJCameraController::ClearOrbitPivot()
    {
        mHasOrbitPivot = false;
        mOrbitPivot = glm::vec3(0.0f);
    }

    void XJCameraController::UpdateCameraControl(
        float deltaTime,
        const XJInputState& input,
        XJEntity* cameraEntity)
    {
        if (!cameraEntity || !XJEntity::HasComponent<XJCameraComponent>(cameraEntity))
            return;

        // 两种相机共用本帧位移，拖动开始时跳过第一次移动。
        if (!input.IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !input.IsMouseButtonDown(MOUSE_BUTTON_RIGHT))
        {
            mFirstMouseDrag = true;
            return;
        }

        if (glm::length(input.MouseDelta) < 0.1f)
            return;

        if (mFirstMouseDrag)
        {
            mFirstMouseDrag = false;
            return;
        }

        auto& cameraComp = cameraEntity->GetComponent<XJCameraComponent>();
        CameraMode mode = cameraComp.XJGetCameraMode();

        if (mode == CameraMode::Free)
            UpdateFreeCamera(input, cameraEntity);
        else if (mode == CameraMode::Orbit)
            UpdateOrbitCamera(input, cameraEntity);
    }

    void XJCameraController::OnMouseScroll(float yOffset, XJEntity* cameraEntity)
    {
        if (!std::isfinite(yOffset)) return;
        if (!cameraEntity || !XJEntity::HasComponent<XJCameraComponent>(cameraEntity))
            return;

        auto& cameraComp = cameraEntity->GetComponent<XJCameraComponent>();
        CameraMode mode = cameraComp.XJGetCameraMode();

        if (mode == CameraMode::Free)
        {
            if (!XJEntity::HasComponent<XJTransformComponent>(cameraEntity))
                 return;
                    
             auto& transformComp = cameraEntity->GetComponent<XJTransformComponent>();
                    
              glm::vec3 position, forward;
              if (!ReadCameraPose(transformComp, position, forward)) return;
              transformComp.TrySetWorldPosition(glm::dvec3{position} +
                  glm::dvec3{forward} * static_cast<double>(yOffset * mCameraMoveSpeed * 10.0f));
        }
        else if (mode == CameraMode::Orbit)
        {
            float radius = cameraComp.XJGetRadius() + yOffset * -mCameraZoomSpeed;
            if (radius < 0.1f)
                radius = 0.1f;

            if (!XJEntity::HasComponent<XJTransformComponent>(cameraEntity)) return;
            auto& transform = cameraEntity->GetComponent<XJTransformComponent>();
            glm::vec3 position, forward;
            if (ReadCameraPose(transform, position, forward) && ApplyOrbit(transform, cameraComp, forward, radius))
                cameraComp.XJSetRadius(radius);
        }
    }

    void XJCameraController::UpdateFreeCamera(
        const XJInputState& input,
        XJEntity* cameraEntity)
    {
        if (!XJEntity::HasComponent<XJTransformComponent>(cameraEntity))
            return;

        auto& transformComp = cameraEntity->GetComponent<XJTransformComponent>();

        const glm::vec2 mouseDelta = input.MouseDelta;
        if (input.IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        {
            glm::vec3 position, oldForward;
            if (!ReadCameraPose(transformComp, position, oldForward)) return;
            const glm::vec3 newForward = DragForward(oldForward, mouseDelta, mMouseSensitivity);

            if (mHasOrbitPivot)
            {
                const glm::mat3 rotationDelta =
                    BuildCameraBasis(newForward) * glm::transpose(BuildCameraBasis(oldForward));
                position = mOrbitPivot + rotationDelta * (position - mOrbitPivot);
            }

            transformComp.TrySetWorldPose(glm::dvec3{position}, CameraMath::RotationFromForward(newForward));
        }

        if (input.IsMouseButtonDown(MOUSE_BUTTON_RIGHT))
        {
            glm::vec3 position, forward;
            if (!ReadCameraPose(transformComp, position, forward)) return;
                    
            const glm::vec3 right = CameraMath::BuildRightFromForward(forward);
            const glm::vec3 up = glm::normalize(glm::cross(right, forward));
                    
            const glm::vec3 moveVector =
                (right * -mouseDelta.x + up * mouseDelta.y) * mCameraMoveSpeed;
                    
            if (transformComp.TrySetWorldPosition(glm::dvec3{position} + glm::dvec3{moveVector}) ==
                XJTransformStatus::Success && mHasOrbitPivot)
                mOrbitPivot += moveVector;
        }
    }

    void XJCameraController::UpdateOrbitCamera(
        const XJInputState& input,
        XJEntity* cameraEntity)
    {
        if (!XJEntity::HasComponent<XJTransformComponent>(cameraEntity))
            return;

        auto& cameraComp = cameraEntity->GetComponent<XJCameraComponent>();
        auto& transformComp = cameraEntity->GetComponent<XJTransformComponent>();

        const glm::vec2 mouseDelta = input.MouseDelta;
        if (input.IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        {
            glm::vec3 position, forward;
            if (!ReadCameraPose(transformComp, position, forward)) return;
            ApplyOrbit(transformComp, cameraComp, DragForward(forward, mouseDelta, mMouseSensitivity),
                       cameraComp.XJGetRadius());
        }

        if (input.IsMouseButtonDown(MOUSE_BUTTON_RIGHT))
        {
            float radius = cameraComp.XJGetRadius() + mouseDelta.y * -mCameraZoomSpeed;
            if (radius < 0.1f)
                radius = 0.1f;

            glm::vec3 position, forward;
            if (ReadCameraPose(transformComp, position, forward) && ApplyOrbit(transformComp, cameraComp, forward, radius))
                cameraComp.XJSetRadius(radius);
        }
    }
}
