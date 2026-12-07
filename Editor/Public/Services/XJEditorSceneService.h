#ifndef XJ_EDITOR_SCENE_SERVICE_H
#define XJ_EDITOR_SCENE_SERVICE_H

#include "Asset/XJAsset.h"
#include "Asset/XJAssetRef.h"
#include "UI/XJEditorSceneViewModel.h"
#include "UI/XJEditorSelection.h"
#include "UI/XJEditorComponentTypes.h"
#include "UI/XJEditorTransformGizmoViewModel.h"
#include "UI/XJEditorSelection.h"

#include "Tools/XJEditorTransformEditTypes.h"
#include "Tools/XJTransformGizmoInteractionTypes.h"

#include <functional>
#include <string>
#include <vector>
#include <memory>
#include <glm/glm.hpp>

namespace XJ
{
    struct XJEditorSceneRaycastHit
    {
        XJEditorEntityId Entity = XJ_INVALID_EDITOR_ENTITY_ID;
        float Distance = 0.0f;
        glm::vec3 Position{0.0f};
        glm::vec3 Normal{0.0f};

        bool IsValid() const { return Entity != XJ_INVALID_EDITOR_ENTITY_ID; }
    };

    class XJScene;
    class XJEntity;
    class XJAssetRegistry;
    struct XJSceneInstantiateContext;
    class XJTexture;
    class XJSampler;

    class XJEditorSceneService
    {
        public:
            using ShouldExposeEntityCallback = std::function<bool(XJEditorEntityId id)>;//是否隐藏实体

            static XJEntity* FindEntityById(XJScene& scene, XJEditorEntityId id);//ID找到ecs
            static void ApplyRuntimeInspectorEdit(XJScene& runtimeScene, const XJRuntimeInspectorEdit& edit);
            static bool CanEditRuntimeTransform(XJScene& scene, XJEditorEntityId id);
            static std::vector<XJEditorEntityId> FindEntitiesUsingAsset(XJScene& scene, XJAssetHandle assetHandle);//删除前做引用检查
            static XJAssetHandle GetMeshAssetFromEntity(XJScene& scene, XJEditorEntityId entityId);
            static bool RaycastClosestSceneEntity(
                XJScene& scene,
                const glm::vec3& rayOrigin,
                const glm::vec3& rayDirection,
                float maxDistance,
                XJEditorSceneRaycastHit& outHit);
            static XJEditorEntityId FindClosestMeshEntityFromRay(
                XJScene& scene,
                const glm::vec3& rayOrigin,
                const glm::vec3& rayDirection,
                float maxDistance);
            static void DeleteEntities(XJScene& scene, const std::vector<XJEditorEntityId>& entityIds);//ID是删除

            static XJEditorSceneViewModel BuildSceneViewModel(XJScene& scene, const ShouldExposeEntityCallback& shouldExposeEntity = {});//显示模型

            static XJEditorEntityDetailsView BuildEntityDetailsView(XJScene& scene, XJEditorEntityId entityId, XJAssetRegistry* assetRegistry, const ShouldExposeEntityCallback& shouldExposeEntity);
            static XJEditorTransformView BuildTransformView(XJScene& scene, XJEditorEntityId entityId);//构建变换组件视图
            static void InvalidateMaterialInspectorCache(XJAssetHandle materialHandle);//材质文件被外部恢复后，强制刷新 Inspector 参数快照

            static void RenameEntity(XJScene& scene, XJEditorEntityId entityId, const std::string& name);//通过ID修改名字
            static XJEditorTransformEditResult UpdateTransform(XJScene& scene, const XJEditorUpdateTransformRequest& request);//更改位置
            static void UpdateCamera(XJScene& scene, const XJEditorUpdateCameraRequest& request);//更新摄像机
            static void UpdateLight(XJScene& scene, const XJEditorUpdateLightRequest& request);//更新灯光
            static void UpdateRigidBody(XJScene& scene, const XJEditorUpdateRigidBodyRequest& request);//更新刚体
            static void UpdateCharacter(XJScene& scene, const XJEditorUpdateCharacterRequest& request);
            static void UpdateCollider(XJScene& scene, const XJEditorUpdateColliderRequest& request);//更新碰撞

            static XJEditorEntityId CreateEmptyEntity(XJScene& scene, const std::string& name, XJEditorEntityId parentId);//创建一个空的实体
            static bool AddComponent(XJScene& scene, XJEditorEntityId entityId, XJEditorComponentType componentType, const XJAssetRef& sourceScene);//添加组件
            static bool DeleteComponent(XJScene& scene, XJEditorEntityId entityId, XJEditorComponentType componentType);//删除组件
            static bool AddScriptSlot(XJScene& scene, XJEditorEntityId entityId, XJAssetHandle scriptAsset, XJAssetRegistry& assetRegistry);
            static bool RemoveScriptSlot(XJScene& scene, XJEditorEntityId entityId, uint64_t slotId);
            static bool SetScriptSlotEnabled(XJScene& scene, XJEditorEntityId entityId, uint64_t slotId, bool enabled);
            static bool AddMeshRendererComponent(XJScene& scene, XJEditorEntityId entityId, XJAssetHandle defaultMeshAsset, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler);//添加mesh组件
            static bool SetMeshRendererMesh(XJScene& scene, XJEditorEntityId entityId, XJAssetHandle meshAsset, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler);//设置mesh
            static bool SetMeshRendererMaterial(XJScene& scene, XJEditorEntityId entityId, uint32_t slotIndex, XJAssetHandle materialAsset, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler);//设置材质
            static bool ResetMeshRendererMaterialToDefault(XJScene& scene, XJEditorEntityId entityId, uint32_t slotIndex, XJAssetRegistry& assetRegistry, XJSceneInstantiateContext& instantiateContext, const std::shared_ptr<XJTexture>& defaultTexture, const std::shared_ptr<XJSampler>& defaultSampler);//重载材质

            static bool ReadMovePosition(XJScene& scene, XJEditorEntityId entityId, glm::vec3& localPosition, glm::dvec3& worldPosition);//读取移动位置
            static bool RestoreMovePosition(XJScene& scene, XJEditorEntityId entityId, const glm::vec3& localPosition);//恢复移动位置
            
            static bool ReadGizmoTransform(XJScene& scene, XJEditorEntityId entityId, XJGizmoTransformSnapshot& snapshot);//读取工具变化
            static bool RestoreGizmoTransform(XJScene& scene, const XJGizmoTransformSnapshot& snapshot);//恢复坐标变化

            static XJEditorTransformGizmoViewModel BuildTransformGizmoView(XJScene& scene, XJEditorEntityId entityId, XJEditorTransformSpace space);//构建变换控件视图模型
            static XJEditorTransformEditResult ApplyGizmoPreview(XJScene& scene, XJEditorEntityId entityId, const XJGizmoPreviewValue& value);//引用变化控件
            
            static bool UpdateJoint(XJScene& scene, const XJEditorUpdateJointRequest& request);//更新关节组件参数请求


            static bool SetMaterialParameter(//设置材质参数
                        XJScene& scene,
                        XJEditorEntityId entityId,
                        uint32_t slotIndex,
                        XJAssetHandle materialAsset,
                        const std::string& parameterName,
                        const XJEditorMaterialParameterValue& value,
                        XJAssetRegistry& assetRegistry,
                        XJSceneInstantiateContext& instantiateContext,
                        const std::shared_ptr<XJTexture>& defaultTexture,
                        const std::shared_ptr<XJSampler>& defaultSampler);

            static bool ResetMaterialParameter(//重置材质参数
                        XJScene& scene,
                        XJEditorEntityId entityId,
                        uint32_t slotIndex,
                        XJAssetHandle materialAsset,
                        const std::string& parameterName,
                        XJAssetRegistry& assetRegistry,
                        XJSceneInstantiateContext& instantiateContext,
                        const std::shared_ptr<XJTexture>& defaultTexture,
                        const std::shared_ptr<XJSampler>& defaultSampler);

    };
}

#endif
