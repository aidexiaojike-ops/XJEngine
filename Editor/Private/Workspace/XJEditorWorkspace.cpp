#include "Workspace/XJEditorWorkspace.h"
#include "Render/Resource/XJRenderResourceManager.h"

#include "Asset/XJAssetRegistry.h"
#include "Controllers/XJEditorAssetController.h"
#include "Controllers/XJEditorSceneController.h"
#include "Controllers/XJEditorSceneAssetDropController.h"
#include "Controllers/XJEditorTransformToolsController.h"
#include "Controllers/XJGizmoInteractionController.h"
#include "UI/XJEditorDragPayload.h"
#include "UI/XJEditorUIState.h"
#include "ECS/XJScene.h"
#include "ECS/XJEntity.h"
#include "ECS/Component/XJScriptComponent.h"
#include "ECS/Component/XJLightComponent.h"
#include "ECS/Component/XJTransformComponent.h"
#include "Services/XJEditorAssetService.h"
#include "Services/XJEditorSceneService.h"

#include <spdlog/spdlog.h>
#include <utility>

namespace XJ
{
    class XJEditorWorkspace::Impl
    {
        public:
            XJScene* Scene = nullptr;
            XJScene* RuntimeScene = nullptr;
            std::weak_ptr<void> RuntimeSceneLifetime;
            XJEditorSelectionState EditorSelectionBeforePlay;

            uint64_t PublishedRuntimeStructure = 0;
            uint64_t PublishedRuntimeScriptRevision = 0;
            uint64_t PublishedRuntimeAssetEpoch = 0;
            XJEditorEntityId PublishedRuntimeSelection = XJ_INVALID_EDITOR_ENTITY_ID;
        
            // UIState 必须先于持有其引用的 UI Layer 创建，
            // 并晚于 UI Layer 销毁。
            XJEditorUIState UIState;
            XJAssetRegistry* AssetRegistry = nullptr; // 由宿主的 ProjectContext 持有。
        
            XJEditorAssetController AssetController;
            XJEditorSceneController SceneController;
            XJEditorSceneController RuntimeGizmoController{XJEditorSceneController::Target::Runtime};
            XJEditorSceneAssetDropController SceneAssetDropController;
            XJEditorTransformToolsController TransformToolsController;

            std::shared_ptr<XJTexture> DefaultTexture;
            std::shared_ptr<XJSampler> DefaultSampler;
            
            std::filesystem::path ResourceRoot;
            std::filesystem::path RegistryPath;
        
            bool Initialized = false;
            XJEditorWorkspaceMode Mode = XJEditorWorkspaceMode::Edit;
            std::filesystem::path DefaultScenePath;

            XJAssetHandle DefaultSceneHandle = 0;
            XJAssetHandle InitialSceneMeshHandle = 0;
            XJAssetHandle DefaultComponentMeshHandle = 0;

            XJGizmoInteractionController GizmoInteractionController;
            XJRenderResourceManager* Resources = nullptr;
    };

    XJEditorWorkspace::XJEditorWorkspace()
        : mImpl(std::make_unique<Impl>())
    {
    }

    XJEditorWorkspace::~XJEditorWorkspace()
    {
        Shutdown();
    }

    void XJEditorWorkspace::CancelTransformInteraction()
    {
        if (!mImpl)
            return;
    
        mImpl->GizmoInteractionController.Cancel(
            mImpl->UIState,
            mImpl->UIState.RuntimeInspection ? mImpl->RuntimeGizmoController : mImpl->SceneController);
    }

    void XJEditorWorkspace::SetRuntimeScene(XJScene* scene)
    {
        if(scene == mImpl->RuntimeScene)
            return;

        CancelTransformInteraction();
        mImpl->RuntimeGizmoController.SetScene(scene);

        if (scene && !mImpl->RuntimeScene)
            mImpl->EditorSelectionBeforePlay = mImpl->UIState.Selection;

        const bool wasRuntime = mImpl->RuntimeScene != nullptr;
        mImpl->RuntimeScene = scene;
        mImpl->RuntimeSceneLifetime = scene ? scene->GetLifetimeToken() : std::weak_ptr<void>{};

        mImpl->PublishedRuntimeStructure = 0;
        mImpl->PublishedRuntimeScriptRevision = 0;
        mImpl->PublishedRuntimeSelection = XJ_INVALID_EDITOR_ENTITY_ID;

        auto& state = mImpl->UIState;
        state.RuntimeInspection = scene != nullptr;
        state.RuntimeScriptRequests.clear();
        state.RuntimeInspectorEdits.clear();
        state.SceneRequests = {};
        state.AssetRequests = {};
        state.SceneView = {};
        state.SelectedEntityDetails = {};
        state.TransformEditFeedback = {};
        state.TransformGizmo = {};

        if (!scene && wasRuntime)
        {
            state.Selection = mImpl->EditorSelectionBeforePlay;
            mImpl->SceneController.InvalidateViewModels();
        }
    }

    XJScene* XJEditorWorkspace::GetRuntimeScene() const
    {
        return mImpl->RuntimeSceneLifetime.expired() ? nullptr : mImpl->RuntimeScene;
    }

    bool XJEditorWorkspace::Init( const XJEditorWorkspaceInitInfo& info)
    {
        Shutdown();

        if (!info.Registry || info.ResourceRoot.empty() ||
            info.RegistryPath.empty() ||
            info.DefaultScenePath.empty() ||
            info.DefaultSceneHandle == 0 ||
            info.InitialSceneMeshHandle == 0 ||
            info.DefaultComponentMeshHandle == 0)
        {
            spdlog::error(
                "Editor workspace configuration is invalid.");
            return false;
        }

        mImpl->AssetRegistry = info.Registry;
        mImpl->ResourceRoot = info.ResourceRoot;
        mImpl->RegistryPath = info.RegistryPath;
        mImpl->DefaultScenePath = info.DefaultScenePath;
        mImpl->DefaultSceneHandle = info.DefaultSceneHandle;
        mImpl->InitialSceneMeshHandle = info.InitialSceneMeshHandle;
        mImpl->DefaultComponentMeshHandle = info.DefaultComponentMeshHandle;

        // 这里只加载已有 Registry，不在 Bootstrap 固定 Handle 注册前运行 Scanner。
        // Registry 不存在时保持空表，AttachScene 中的 Bootstrap 会先注册
        // DefaultScene/Monkey/TJCube，再让 Scanner 为其余资产生成永久 Handle。
        std::error_code registryError;
        const bool registryExists = std::filesystem::exists(mImpl->RegistryPath, registryError);
        if (registryError)
        {
            spdlog::error(
                "Editor workspace failed to inspect asset registry '{}': {}",
                mImpl->RegistryPath.string(),
                registryError.message());
            return false;
        }

        if (registryExists && !mImpl->AssetRegistry->Load(mImpl->RegistryPath))
        {
            spdlog::error(
                "Editor workspace failed to load existing asset registry '{}'.",
                mImpl->RegistryPath.string());
            return false;
        }

        mImpl->UIState.AssetRegistry = mImpl->AssetRegistry;

        mImpl->AssetController.SetAssetRegistry(mImpl->AssetRegistry);
        mImpl->AssetController.SetRegistryPath(mImpl->RegistryPath);
        mImpl->AssetController.SetRootPath(mImpl->ResourceRoot);
        
        mImpl->SceneController.SetAssetRegistry(mImpl->AssetRegistry);
        
        mImpl->Initialized = true;

        return true;
    };

    bool XJEditorWorkspace::AttachScene(XJScene& scene)//加载默认场景
    {
        if (!mImpl->Initialized || mImpl->Scene)
            return false;

        mImpl->Scene = &scene;

        mImpl->AssetController.SetScene(&scene);
        mImpl->SceneController.SetScene(&scene);

        mImpl->SceneController.SetCurrentScenePath(
            mImpl->DefaultScenePath);

        mImpl->SceneController.SetDefaultMeshHandle(
            mImpl->DefaultComponentMeshHandle);

        if (!mImpl->SceneController.LoadOrCreateDefaultScene(
                mImpl->UIState,
                mImpl->DefaultSceneHandle,
                mImpl->InitialSceneMeshHandle,
                mImpl->DefaultComponentMeshHandle,
                mImpl->DefaultScenePath,
                mImpl->ResourceRoot,
                mImpl->RegistryPath))
        {
            spdlog::error(
                "Editor default scene initialization failed.");

            mImpl->AssetController.SetScene(nullptr);
            mImpl->SceneController.SetScene(nullptr);
            mImpl->Scene = nullptr;
            return false;
        }

        return true;
    }

    void XJEditorWorkspace::DetachScene(XJScene* scene)
    {

        if (!mImpl->Scene)
            return;

        if (scene && scene != mImpl->Scene)
            return;

        SetRuntimeScene(nullptr); 
        CancelTransformInteraction();

        mImpl->AssetController.SetScene(nullptr);
        mImpl->SceneController.SetScene(nullptr);
        // 普通 scene detach 保留默认资源和 hooks，允许之后重新 AttachScene。
        mImpl->SceneController.ClearSceneReferences();

        mImpl->UIState.Selection = {};
        mImpl->UIState.SceneRequests = {};
        mImpl->UIState.SceneView = {};
        mImpl->UIState.SelectedEntityDetails = {};
        mImpl->UIState.TransformEditFeedback = {};
        mImpl->UIState.TransformGizmo = {};
        mImpl->UIState.TransformToolRequests.clear();

        mImpl->Scene = nullptr;
        mImpl->TransformToolsController.ProcessRequests(mImpl->UIState, false);
    }

    void XJEditorWorkspace::Update()
    {
        if (mImpl->UIState.GizmoInteraction.Dragging)
        {
           mImpl->UIState.TransformToolRequests.clear();
        }

        mImpl->UIState.TransformGizmo = {};
        //是否处于编辑模式下
        const bool runtimeTransform = GetRuntimeScene() && XJEditorSceneService::CanEditRuntimeTransform(*GetRuntimeScene(), mImpl->UIState.Selection.SelectedEntity);
        const bool canChangeTransformSpace = mImpl->Initialized && mImpl->Scene && (mImpl->Mode == XJEditorWorkspaceMode::Edit || runtimeTransform);
        mImpl->TransformToolsController.ProcessRequests(mImpl->UIState, canChangeTransformSpace);

        if (!mImpl->Initialized || !mImpl->Scene)//拖动期间不处理 Local/World 切换
        {
            CancelTransformInteraction();
            return;
        }

        if (mImpl->Mode != XJEditorWorkspaceMode::Edit)
        {
            auto& state = mImpl->UIState;
            // EditorScene 请求在 Play 中不能执行。
            // 只读期间丢弃请求，防止 Stop 后一次性执行 Play 期间积压的编辑操作。
            state.SceneRequests = {};
            state.AssetRequests = {};

            if(!mImpl->RuntimeScene || mImpl->RuntimeSceneLifetime.expired())
            {
                state.RuntimeInspectorEdits.clear();
                state.SceneView = {};
                state.SelectedEntityDetails = {};
                return;
            }

            XJScene& scene = *mImpl->RuntimeScene;
            mImpl->GizmoInteractionController.Process(state, mImpl->RuntimeGizmoController);
            for (const auto& edit : state.RuntimeInspectorEdits)
                XJEditorSceneService::ApplyRuntimeInspectorEdit(scene, edit);
            state.RuntimeInspectorEdits.clear();
            const uint64_t structure = scene.GetStructureRevision();
            const bool structureChanged = structure != mImpl->PublishedRuntimeStructure;

            if (structureChanged)
                state.SceneView = XJEditorSceneService::BuildSceneViewModel(scene);

            XJEntity* selected = scene.FindEntityByUUID(XJUUID{state.Selection.SelectedEntity});

            if (!selected)
            {
                state.Selection.SelectedEntity = XJ_INVALID_EDITOR_ENTITY_ID;
                state.SelectedEntityDetails = {};
            }

            const uint64_t scriptRevision =
                selected && selected->HasComponent<XJScriptComponent>()
                ? selected->GetComponent<XJScriptComponent>().GetRuntimeRevision()
                : 0;

            if (structureChanged ||
                state.Selection.SelectedEntity != mImpl->PublishedRuntimeSelection ||
                scriptRevision != mImpl->PublishedRuntimeScriptRevision ||
                state.AssetDetailEpoch != mImpl->PublishedRuntimeAssetEpoch)
            {
                state.SelectedEntityDetails = selected
                    ? XJEditorSceneService::BuildEntityDetailsView(
                        scene,
                        state.Selection.SelectedEntity,
                        state.AssetRegistry,
                        {})
                    : XJEditorEntityDetailsView{};
            }
             // Transform 是运行数据，每帧更新已有快照，不重建材质/资产详情。
            if (selected && selected->HasComponent<XJTransformComponent>())
            {
                state.SelectedEntityDetails.Transform = XJEditorSceneService::BuildTransformView(scene, state.SelectedEntityDetails.Id);
            }


            if (selected && selected->HasComponent<XJLightComponent>())
                state.SelectedEntityDetails.Light.Intensity = selected->GetComponent<XJLightComponent>().XJGetIntensity();

            mImpl->PublishedRuntimeStructure = structure;
            if (runtimeTransform)
                state.TransformGizmo = XJEditorSceneService::BuildTransformGizmoView(scene, state.Selection.SelectedEntity, state.TransformTools.Space);
            mImpl->PublishedRuntimeSelection = state.Selection.SelectedEntity;
            mImpl->PublishedRuntimeScriptRevision = scriptRevision;
            mImpl->PublishedRuntimeAssetEpoch = state.AssetDetailEpoch;
            return;
        }

        if (mImpl->UIState.SceneRequests.RequestOpenScene)
        {
           const std::filesystem::path scenePath =
               mImpl->UIState.SceneRequests
                   .RequestedScenePath;
        
           const XJAssetHandle sceneHandle =
               mImpl->UIState.SceneRequests
                   .RequestedSceneHandle;
        
           mImpl->UIState.SceneRequests.RequestOpenScene = false;
           mImpl->UIState.SceneRequests.RequestedScenePath.clear();
           mImpl->UIState.SceneRequests.RequestedSceneHandle = 0;

           mImpl->UIState.TransformEditFeedback = {};
           mImpl->UIState.TransformGizmo = {};

           CancelTransformInteraction();

           mImpl->SceneController.OpenSceneAsset(
               mImpl->UIState,
               scenePath,
               sceneHandle);
        }

        auto& interactionState = mImpl->UIState;

        if (interactionState.GizmoInteraction.Dragging &&
            (interactionState.SceneRequests.RequestUndo ||
             interactionState.SceneRequests.RequestRedo))
        {
            CancelTransformInteraction();
        
            // 本次快捷键只取消当前拖动。
            // 不额外执行上一条历史操作。
            interactionState.SceneRequests = {};
            interactionState.AssetRequests = {};
            interactionState.TransformToolRequests.clear();
        }


        const bool gizmoOwnedFrame =
            mImpl->GizmoInteractionController.Process(
                mImpl->UIState,
                mImpl->SceneController);        

        if (gizmoOwnedFrame)
        {
            // 丢弃拖动期间产生的普通修改请求。
            // 不积压到松开之后执行。
            mImpl->UIState.SceneRequests = {};
            mImpl->UIState.AssetRequests = {};
            mImpl->UIState.TransformToolRequests.clear();
        }

        mImpl->AssetController.ProcessRequests(mImpl->UIState, mImpl->SceneController.GetCurrentScenePath());
        mImpl->SceneController.ProcessRequests(mImpl->UIState);

        // 所有请求完成后统一创建一次 UI 快照。
        mImpl->SceneController.RefreshViewModels(
            mImpl->UIState);

        auto& state = mImpl->UIState;

        if (state.SelectedEntityDetails.Valid)
        {
            state.SelectedEntityDetails.Transform =
                XJEditorSceneService::BuildTransformView(
                    *mImpl->Scene,
                    state.SelectedEntityDetails.Id);
        }

        if (state.TransformEditFeedback.EntityId != state.Selection.SelectedEntity)
        {
            state.TransformEditFeedback = {};
            state.TransformGizmo = {};
        }

        mImpl->TransformToolsController.RefreshGizmo(state, mImpl->Scene, mImpl->Mode == XJEditorWorkspaceMode::Edit);

    }

    XJEditorUIState& XJEditorWorkspace::GetUIState()
    {
        return mImpl->UIState;
    }

    const XJEditorUIState&
    XJEditorWorkspace::GetUIState() const
    {
        return mImpl->UIState;
    }

    void XJEditorWorkspace::SetMode(XJEditorWorkspaceMode mode)
    {
        if (!mImpl)
            return;

        mImpl->Mode = mode;
        mImpl->UIState.TransformGizmo = {};
        mImpl->UIState.WorkspaceReadOnly = mode != XJEditorWorkspaceMode::Edit;

        if (mImpl->UIState.WorkspaceReadOnly)
        {
            mImpl->UIState.SceneRequests = {};
            mImpl->UIState.AssetRequests = {};
            mImpl->UIState.TransformToolRequests.clear();
        }
        mImpl->TransformToolsController.ProcessRequests(
            mImpl->UIState,
            mImpl->Initialized &&
            mImpl->Scene != nullptr &&
            mode == XJEditorWorkspaceMode::Edit);
    }

    XJEditorWorkspaceMode XJEditorWorkspace::GetMode() const
    {
        return mImpl ? mImpl->Mode : XJEditorWorkspaceMode::Edit;
    }

    bool XJEditorWorkspace::CanMutateScene() const
    {
        return mImpl && mImpl->Mode == XJEditorWorkspaceMode::Edit;
    }

    void XJEditorWorkspace::Shutdown()
    {
        
        SetRuntimeScene(nullptr);
        ClearSceneHooks();
        
        DetachScene(nullptr);
        
        if (!mImpl)
            return;

        auto& context = mImpl->SceneController.GetInstantiateContext();
        context.MaterialScope.Clear();
        context.ModelCache.clear();
        context.PreparedMeshes.clear();
        context.Resources = nullptr;
        context.Registry = nullptr;
        mImpl->Resources = nullptr;
        mImpl->SceneController.SetDefaultResources(nullptr, nullptr);
        mImpl->UIState.AssetRegistry = nullptr;
        mImpl->SceneController.SetAssetRegistry(nullptr);
        mImpl->AssetController.SetAssetRegistry(nullptr);
        mImpl->AssetRegistry = nullptr;
        mImpl->ResourceRoot.clear();
        mImpl->RegistryPath.clear();
        mImpl->DefaultScenePath.clear();
        mImpl->DefaultSceneHandle = 0;
        mImpl->InitialSceneMeshHandle = 0;
        mImpl->DefaultComponentMeshHandle = 0;
        mImpl->Initialized = false;
        mImpl->Mode = XJEditorWorkspaceMode::Edit;
        mImpl->UIState.WorkspaceReadOnly = false;
        mImpl->TransformToolsController.Reset(mImpl->UIState);
        mImpl->DefaultSampler.reset();
        mImpl->DefaultTexture.reset();
    }

    void XJEditorWorkspace::SetRenderResources(XJRenderResourceManager& resources)
    {
        if (!mImpl ||
            !resources.IsInitialized() || resources.GetRegistry() != mImpl->AssetRegistry)
        {
            return;
        }


        mImpl->Resources = &resources;


        // 保留已有 Editor Service 的参数接口。
        mImpl->DefaultTexture =
            resources.GetDefaultTexture();

        mImpl->DefaultSampler =
            resources.GetDefaultSampler();


        mImpl->SceneController.SetDefaultResources(
            mImpl->DefaultTexture,
            mImpl->DefaultSampler);


        auto& context =
            mImpl->SceneController.GetInstantiateContext();


        context.Registry =
            mImpl->AssetRegistry;

        context.Resources =
            &resources;
    }

    void XJEditorWorkspace::SetSceneHooks(XJEditorWorkspaceSceneHooks hooks)
    {
        mImpl->SceneController.SetBeforeDeleteCallback(
            std::move(hooks.BeforeDelete));

        mImpl->SceneController.SetBeforeOpenSceneCallback(
            std::move(hooks.BeforeOpen));

        mImpl->SceneController.SetAfterOpenSceneCallback(
            std::move(hooks.AfterOpen));

        mImpl->SceneController.SetAfterMutationCallback(
            std::move(hooks.AfterMutation));

        mImpl->SceneController.SetCanDeleteEntityCallback(
            std::move(hooks.CanDeleteEntity));

        mImpl->SceneController.SetShouldExposeEntityCallback(
            std::move(hooks.ShouldExposeEntity));
    }

    void XJEditorWorkspace::ClearSceneHooks()
    {
        mImpl->SceneController.SetBeforeDeleteCallback({});
        mImpl->SceneController.SetBeforeOpenSceneCallback({});
        mImpl->SceneController.SetAfterOpenSceneCallback({});
        mImpl->SceneController.SetAfterMutationCallback({});
        mImpl->SceneController.SetCanDeleteEntityCallback({});
        mImpl->SceneController.SetShouldExposeEntityCallback({});
    }
    bool XJEditorWorkspace::HandleSceneAssetDrop(const XJAssetDragPayload& payload)
    {

        if (mImpl->UIState.GizmoInteraction.Dragging)
            return false;

        if (!mImpl->Initialized || !mImpl->Scene || !mImpl->DefaultTexture || !mImpl->DefaultSampler || !CanMutateScene())
        {
            return false;
        }

        // 视口拖放不经过 SceneRequests，仍要通过 SceneController
        // 的外部修改入口记录 Undo/Redo 快照。
        return mImpl->SceneController.ExecuteExternalMutation(
            mImpl->UIState,
            [this, &payload]()
            {
                return mImpl->SceneAssetDropController
                        .CreateEntityFromDroppedAsset(
                        *mImpl->Scene,
                        payload,
                        *mImpl->AssetRegistry,
                        mImpl->SceneController
                            .GetInstantiateContext(),
                        mImpl->UIState);
            });
    }

    void XJEditorWorkspace::SelectEntityFromViewportRay(
        const glm::vec3& rayOrigin,
        const glm::vec3& rayDirection,
        float maxDistance)
    {
        if (mImpl->UIState.GizmoInteraction.Dragging)
            return;

        if (!mImpl->Initialized || !mImpl->Scene)
            return;

        auto* displayed = mImpl->Mode == XJEditorWorkspaceMode::Edit ? mImpl->Scene : GetRuntimeScene();
        if (!displayed) return;
        const XJEditorEntityId selectedEntity =
            XJEditorSceneService::FindClosestMeshEntityFromRay(
                *displayed,
                rayOrigin,
                rayDirection,
                maxDistance);

        if (mImpl->UIState.Selection.SelectedEntity != selectedEntity)
        {
            mImpl->UIState.Selection.SelectedEntity = selectedEntity;
            mImpl->UIState.SelectedEntityDetails = {};
        }
        mImpl->UIState.Selection.SelectedAsset = 0;
        mImpl->UIState.Selection.HighlightedEntities.clear();
    }

}
