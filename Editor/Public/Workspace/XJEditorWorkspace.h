#ifndef XJ_EDITOR_WORKSPACE_H
#define XJ_EDITOR_WORKSPACE_H

#include "UI/XJEditorSelection.h"
#include "Workspace/XJEditorWorkspaceMode.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <vector>

namespace XJ
{
    class XJScene;
    struct XJAssetDragPayload;
    struct XJEditorUIState;
    class XJTexture;
    class XJSampler;
    class XJRenderResourceManager;
    class XJAssetRegistry;

    struct XJEditorWorkspaceInitInfo
    {
        XJAssetRegistry* Registry = nullptr;
        std::filesystem::path ResourceRoot = "Resource";
        std::filesystem::path RegistryPath =
            "Resource/Config/AssetRegistry.json";
        std::filesystem::path DefaultScenePath =
            "Resource/Scenes/Default.xjscene";

        XJAssetHandle DefaultSceneHandle = 0;
        XJAssetHandle InitialSceneMeshHandle = 0;
        XJAssetHandle DefaultComponentMeshHandle = 0;
    };

    struct XJEditorWorkspaceSceneHooks
    {
        std::function<void(
            XJScene&,
            const std::vector<XJEditorEntityId>&)>
            BeforeDelete;

        std::function<void(bool restoringHistory)> BeforeOpen;
        std::function<void(XJScene&)> AfterOpen;
        std::function<void()> AfterMutation;

        std::function<bool(XJEditorEntityId)> CanDeleteEntity;
        std::function<bool(XJEditorEntityId)> ShouldExposeEntity;
    };

    class XJEditorWorkspace
    {
        public:
            XJEditorWorkspace();
            ~XJEditorWorkspace();

            XJEditorWorkspace(const XJEditorWorkspace&) = delete;
            XJEditorWorkspace& operator=(const XJEditorWorkspace&) = delete;

            bool Init(const XJEditorWorkspaceInitInfo& info);
            bool AttachScene(XJScene& scene);
            void DetachScene(XJScene* scene);

            void Update();
            void Shutdown();
            void SetMode(XJEditorWorkspaceMode mode);
            XJEditorWorkspaceMode GetMode() const;
            bool CanMutateScene() const;

            XJEditorUIState& GetUIState();
            const XJEditorUIState& GetUIState() const;
            
            void SetRenderResources(XJRenderResourceManager& resources);
            void SetSceneHooks(XJEditorWorkspaceSceneHooks hooks);
            void ClearSceneHooks();
            bool HandleSceneAssetDrop(const XJAssetDragPayload& payload);
            void SelectEntityFromViewportRay(
                const glm::vec3& rayOrigin,
                const glm::vec3& rayDirection,
                float maxDistance);

            void SetRuntimeScene(XJScene* scene);// 设置运行时场景指针
            XJScene* GetRuntimeScene() const;// 获取运行时场景指针

            void CancelTransformInteraction();//取消交变化
        private:
            class Impl;
            std::unique_ptr<Impl> mImpl;
    };
}

#endif
