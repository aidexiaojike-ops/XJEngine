#ifndef XJ_EDITOR_CAMERA_MANAGER_H
#define XJ_EDITOR_CAMERA_MANAGER_H

#include "UI/XJEditorSelection.h"

#include <cstdint>
#include <optional>
#include <glm/gtc/quaternion.hpp>
#include <vector>



namespace XJ
{
    class XJEditorCameraController;
    class XJEntity;
    class XJGamePreview;
    class XJGlfwWindow;
    class XJRenderTarget;
    class XJScene;
    class XJScenePreview;

    class XJEditorCameraManager
    {
        public:
            void BindViewports(XJScenePreview* scenePreview, XJGamePreview* gamePreview, XJRenderTarget* renderTarget); //绑定视口 
            void BindCameraController(XJEditorCameraController* cameraController);  //绑定相机控制
            XJEntity* EnsurePreviewCamera(XJScene* scene, uint64_t previewCameraEntityId);  //确保编辑器窗口
            void SetupCamerasForScene(XJScene* scene, uint64_t previewCameraEntityId);  //更新摄像机和场景
            void ClearAllCameraReferences(bool preservePreviewView = false);
            void ClearIfDeleted(XJScene& scene, const std::vector<XJEditorEntityId>& ids);  //清理摄像机 卸载
            void ValidateCameraPointers();  //验证摄像机
            void OnMouseScroll(float yOffset);  //控制
            void SetPreviewOrbitPivotFromRay(
                const glm::vec3& rayOrigin,
                const glm::vec3& rayDirection,
                float maxDistance);
            void UpdatePreviewCameraControl(float deltaTime, XJGlfwWindow* window); //更新编辑器摄像机
            void SetGameCameraLock(bool locked);   // Play 态锁定 GamePreview 相机，避免被编辑器相机覆盖
            
            XJEntity* GetPreviewCamera() const;//获取编辑器摄像机
            XJEntity* GetGameCamera() const;    //获取游戏摄像机
            bool IsPreviewCamera(XJEditorEntityId id) const;
            bool IsProtectedEditorCamera(XJEditorEntityId id) const;

        private:
            struct PreviewView
            {
                glm::vec3 Position, Scale, OrbitTarget;
                glm::quat Rotation;
                float Radius, Fov, Aspect, Near, Far;
                bool Orbit;
            };
            std::optional<PreviewView> mPendingView;
            void ApplyCameraBindings(); 
            XJEntity* ResolveEntity(XJEditorEntityId id) const;
            //窗口
            XJScene* mScene = nullptr;
            XJScenePreview* mScenePreview = nullptr;
            XJGamePreview* mGamePreview = nullptr;
            XJRenderTarget* mRenderTarget = nullptr;
            XJEditorCameraController* mCameraController = nullptr;  
            //摄像机ecs
            XJEditorEntityId mPreviewCameraId = XJ_INVALID_EDITOR_ENTITY_ID;
            XJEditorEntityId mGameCameraId = XJ_INVALID_EDITOR_ENTITY_ID;
            bool mGameCameraLocked = false; // Play 态锁定 GamePreview 相机，避免被编辑器相机覆盖
    }; 


}

#endif
