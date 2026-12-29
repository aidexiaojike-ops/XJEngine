#ifndef XJ_CAMERA_CONTROLLER_H
#define XJ_CAMERA_CONTROLLER_H

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace XJ
{
    class XJEntity;
    struct XJInputState;

    class XJCameraController
    {
    public:
        XJCameraController(
            float mouseSensitivity = 0.25f,
            float cameraMoveSpeed = 0.05f,
            float cameraZoomSpeed = 0.3f,
            float cameraRotateSpeed = 0.25f);

        // 共享相机控制算法：只修改传入 camera entity 的组件，不关心 editor 或 runtime 场景。
        void UpdateCameraControl(float deltaTime, const XJInputState& input, XJEntity* cameraEntity);
        void OnMouseScroll(float yOffset, XJEntity* cameraEntity);
        void SetOrbitPivot(const glm::vec3& worldPosition);
        void ClearOrbitPivot();

        void XJSetMouseSensitivity(float mouseSensitivity) { mMouseSensitivity = mouseSensitivity; }
        void XJSetCameraMoveSpeed(float cameraMoveSpeed) { mCameraMoveSpeed = cameraMoveSpeed; }
        void XJSetCameraZoomSpeed(float cameraZoomSpeed) { mCameraZoomSpeed = cameraZoomSpeed; }
        void XJSetCameraRotateSpeed(float cameraRotateSpeed) { mCameraRotateSpeed = cameraRotateSpeed; }

        float XJGetMouseSensitivity() const { return mMouseSensitivity; }
        float XJGetCameraMoveSpeed() const { return mCameraMoveSpeed; }
        float XJGetCameraZoomSpeed() const { return mCameraZoomSpeed; }
        float XJGetCameraRotateSpeed() const { return mCameraRotateSpeed; }

    private:
        void UpdateFreeCamera(const XJInputState& input, XJEntity* cameraEntity);
        void UpdateOrbitCamera(const XJInputState& input, XJEntity* cameraEntity);

        float mMouseSensitivity = 0.25f;
        float mCameraMoveSpeed = 0.05f;
        float mCameraZoomSpeed = 0.3f;
        float mCameraRotateSpeed = 0.25f;

        bool mFirstMouseDrag = true;
        bool mHasOrbitPivot = false;
        glm::vec3 mOrbitPivot{0.0f};
    };
}

#endif
