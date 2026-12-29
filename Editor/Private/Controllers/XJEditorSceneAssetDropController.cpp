#include "Controllers/XJEditorSceneAssetDropController.h"
#include "ECS/XJEntityFactory.h"

#include "Asset/XJAssetRegistry.h"
#include "Asset/Instantiation/XJSceneInstantiator.h"
#include "ECS/XJEntity.h"
#include "ECS/XJScene.h"
#include "ECS/Component/Material/XJSurfaceMaterialComponent.h"
#include "ECS/Component/XJSceneAssetComponents.h"
#include "ECS/Component/XJTransformComponent.h"
#include "Render/Resource/XJRenderResourceManager.h"
#include "UI/XJEditorDragPayload.h"
#include "UI/XJEditorUIState.h"

#include <algorithm>
#include <spdlog/spdlog.h>

#include "Geometry/XJRayIntersection.h"
#include "Render/Resource/XJMesh.h"


namespace XJ
{
    bool XJEditorSceneAssetDropController::CreateEntityFromDroppedAsset(
        XJScene& scene,
        const XJAssetDragPayload& payload,
        XJAssetRegistry& assetRegistry,
        XJSceneInstantiateContext& instantiateContext,
        XJEditorUIState& uiState)
    {
        if (payload.Handle == 0 ||
            (payload.Type != XJAssetType::Model && payload.Type != XJAssetType::Mesh &&
             payload.Type != XJAssetType::Scene))
            return false;
                
        const auto metaOpt = assetRegistry.GetMeta(payload.Handle);
        if (!metaOpt || metaOpt->Type != payload.Type)
        {
            spdlog::error("Dropped asset has invalid metadata: handle={}", payload.Handle);
            return false;
        }
        
        auto* resources = instantiateContext.Resources;
        if (!resources || !resources->IsInitialized() || resources->GetRegistry() != &assetRegistry)
        {
            spdlog::error("Asset drop requires the current project's render resources.");
            return false;
        }
        instantiateContext.Registry = &assetRegistry;

        if (payload.Type == XJAssetType::Model || payload.Type == XJAssetType::Scene)
        {
            // 双击打开场景，拖入视口则只追加副本，沿用现有撤销和重做。
            const glm::dvec3 position{CalculateSpawnPositionFromDropRay(scene, payload)};
            auto* root = payload.Type == XJAssetType::Scene
                ? XJSceneInstantiator::AppendPrefab(scene, payload.Handle, position, instantiateContext)
                : XJSceneInstantiator::AppendModelInstance(
                    scene, {payload.Handle, XJAssetType::Model}, position, instantiateContext);

            if (!root)
                return false;
            
            uiState.Selection.SelectedEntity =
                static_cast<XJEditorEntityId>(root->XJGetUUID());
            uiState.Selection.SelectedAsset = 0;
            uiState.Selection.HighlightedEntities.clear();
            return true;
        }
        
        XJEntity* entity = XJEntityFactory::CreateWithTransform(scene, metaOpt->Name);
        if (!entity)
            return false;

        auto& transform = entity->GetComponent<XJTransformComponent>();
        if (transform.TrySetWorldPosition(glm::dvec3{CalculateSpawnPositionFromDropRay(scene, payload)}) !=
            XJTransformStatus::Success)
        {
            scene.DestroyEntity(entity);
            return false;
        }
  
        if (instantiateContext.SourceScene.IsValid())
        {
            auto& sceneRef = entity->AddComponent<XJSceneAssetRefComponent>();
            sceneRef.SourceScene = instantiateContext.SourceScene;
            sceneRef.SourceEntity = entity->XJGetUUID();
        }

        auto& meshRef = entity->AddComponent<XJMeshAssetRefComponent>();
        meshRef.Mesh = { payload.Handle, XJAssetType::Mesh };

        auto gpuMesh = resources->AcquireMesh(payload.Handle);
        if (!gpuMesh)
        {
            spdlog::error("Dropped mesh failed to load; entity creation was rolled back: handle=0x{:016X}", payload.Handle);
            scene.DestroyEntity(entity);
            return false;
        }

        auto material = resources->AcquireDefaultMaterial(instantiateContext.MaterialScope);
        if (!material)
        {
            spdlog::error("Dropped mesh default material creation failed; entity creation was rolled back: handle=0x{:016X}", payload.Handle);
            scene.DestroyEntity(entity);
            return false;
        }

        const uint32_t submeshCount = gpuMesh->GetSubmeshCount();
        if(submeshCount == 0)
        {
            spdlog::error("Dropped mesh has no submeshes; " "entity creation was rolled back.");

            scene.DestroyEntity(entity);
            return false;
        }
        const uint32_t materialSlotCount = gpuMesh->GetMaterialSlotCount();

        if (materialSlotCount == 0)
        {
            spdlog::error(
                "Dropped mesh has no material slots.");
            
            scene.DestroyEntity(entity);
            return false;
        }

        auto& comp = entity->AddComponent<XJSurfaceMaterialComponent>();
        auto& materialRefs = entity->AddComponent<XJMaterialAssetRefComponent>();
        // 新拖入实体使用默认材质，但资产引用槽必须与 Mesh 的 MaterialSlot 对齐。
        materialRefs.Materials.resize(materialSlotCount);

        for(uint32_t submeshIndex = 0; submeshIndex < submeshCount; ++submeshIndex)
        {
            // 拖入新 Mesh 时所有 submesh 暂时使用同一个默认材质
            comp.AddMesh(gpuMesh, material, submeshIndex);
        }

        uiState.Selection.SelectedEntity = static_cast<XJEditorEntityId>(entity->XJGetUUID());
        uiState.Selection.SelectedAsset = 0;
        uiState.Selection.HighlightedEntities.clear();

        return true;
    }

    glm::vec3 XJEditorSceneAssetDropController::CalculateSpawnPositionFromDropRay(XJScene& scene, const XJAssetDragPayload& payload)//拖拽资产 生成位置
    {
        if (!payload.HasViewportRay)
             return glm::vec3(0.0f);

         glm::vec3 spawnPosition{0.0f};

         const float rayMaxDistance = std::max(payload.RayMaxDistance, 0.1f);

         if (RaycastSceneWithinDistance(scene, payload.RayOrigin, payload.RayDirection, rayMaxDistance, spawnPosition))
         {
             return spawnPosition;
         }

         // 未命中时仍放在摄像机附近，不直接放到 Far Plane。
         const float fallbackDistance = std::min(5.0f, rayMaxDistance);
         return payload.RayOrigin + glm::normalize(payload.RayDirection) * fallbackDistance;
    }

        //射线距离
    bool XJEditorSceneAssetDropController::RaycastSceneWithinDistance(XJScene& scene, const glm::vec3& rayOrigin, const glm::vec3& rayDirection, float maxDistance, glm::vec3& outSpawnPosition)
    {
        if (maxDistance <= 0.0f)
            return false;

        float closestDistance = maxDistance;
        bool foundHit = false;

        const auto& registry = scene.XJGetEcsRegistry();

        // MeshAssetRef 只有资产 handle，没有 GPU Mesh/Bounds。
        // Runtime material component 才保存真正的 XJMesh。
        auto view = registry.view<XJTransformComponent, XJSurfaceMaterialComponent>();

        view.each([&](auto entity, const XJTransformComponent& transform, const XJSurfaceMaterialComponent& renderComponent)
        {
            (void)entity;

            std::shared_ptr<XJMesh> mesh;

            // 同一个 Mesh 的多个 submesh 会产生多个 draw slot，
            // 这里只需要取得第一个有效 Mesh 并检测整体 Bounds。
            for (const auto& slot : renderComponent.XJGetSlots())
            {
                if (slot.Mesh)
                {
                    mesh = slot.Mesh;
                    break;
                }
            }

            if (!mesh || !mesh->GetBounds().IsValid())
            {
                return;
            }

            glm::mat4 worldMatrix;
            if (transform.ReadWorldMatrix(worldMatrix) != XJTransformStatus::Success) return;
            const XJBoundingBox worldBounds = mesh->GetBounds().Transformed(worldMatrix);

            if (!worldBounds.IsValid())
                return;

            XJRayAABBHit hit;

            if (!XJIntersectRayAABB(
                    rayOrigin,
                    rayDirection,
                    worldBounds,
                    closestDistance,
                    hit))
            {
                return;
            }

            if (!hit.Hit || hit.Distance >= closestDistance)
            {
                return;
            }

            closestDistance = hit.Distance;
            foundHit = true;

            // 稍微沿表面法线推出，避免新物体原点正好落入旧物体内部。
            outSpawnPosition = hit.Position + hit.Normal * 0.05f;
        });

        return foundHit;
    }

}
